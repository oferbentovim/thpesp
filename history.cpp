#include "history.h"
#include <LittleFS.h>
#include <Preferences.h>
#include <time.h>
#include <vector>
#include <algorithm>

static const uint32_t STEP_SEC = 15 * 60;
static const int KEEP_MONTHS = 24;               // current month + 23 before it
static const time_t CLOCK_VALID = 1700000000;    // any time before 2023 = not set
static const int16_t NO_VALUE = INT16_MIN;
static const char *DIR = "/h";

// On flash: the quarter hour within the month, then the values x10.
struct __attribute__((packed)) Stored {
  uint16_t slot;
  int16_t temp, hum, press;
};
// Sent to the browser: full Unix time instead of the slot.
struct __attribute__((packed)) Sent {
  uint32_t time;
  int16_t temp, hum, press;
};

static bool s_fsOk = false;

// Sums of the readings in the current quarter hour.
static uint32_t s_step = 0;
static float s_sum[3];
static uint16_t s_n[3];

// ---------- Months ----------

static int monthIndex(int year, int month) { return year * 12 + month - 1; }

static int monthIndexOf(time_t t) {
  struct tm tm;
  gmtime_r(&t, &tm);
  return monthIndex(tm.tm_year + 1900, tm.tm_mon + 1);
}

// "202612.bin" -> month index, or -1.
static int monthIndexOfFile(const String &name) {
  int y, m;
  if (sscanf(name.c_str(), "%4d%2d.bin", &y, &m) != 2 || m < 1 || m > 12) return -1;
  return monthIndex(y, m);
}

// Unix time of the first second of a month (UTC).
static uint32_t monthStart(int index) {
  int y = index / 12, m = index % 12 + 1;
  // Days since 1970-01-01 (H. Hinnant's days_from_civil).
  y -= m <= 2;
  int era = y / 400, yoe = y - era * 400;
  int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5;
  int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return (uint32_t)(era * 146097 + doe - 719468) * 86400UL;
}

static String pathOf(const String &name) { return String(DIR) + "/" + name; }

static std::vector<String> listFiles() {
  std::vector<String> names;
  File dir = LittleFS.open(DIR);
  if (!dir) return names;
  for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
    String name = f.name();
    int slash = name.lastIndexOf('/');
    if (slash >= 0) name = name.substring(slash + 1);
    if (monthIndexOfFile(name) >= 0) names.push_back(name);
  }
  std::sort(names.begin(), names.end());
  return names;
}

// Deletes months older than 2 years, and the oldest ones if flash runs low.
static void prune(int currentMonth) {
  std::vector<String> names = listFiles();
  for (size_t i = 0; i + 1 < names.size(); i++) {
    bool tooOld = monthIndexOfFile(names[i]) <= currentMonth - KEEP_MONTHS;
    bool lowSpace = LittleFS.totalBytes() - LittleFS.usedBytes() < 32 * 1024;
    if (!tooOld && !lowSpace) break;
    LittleFS.remove(pathOf(names[i]));
  }
}

// ---------- Recording ----------

static int16_t pack(float v) {
  return isnan(v) ? NO_VALUE : (int16_t)lroundf(v * 10.0f);
}

static void save(uint32_t t, const float avg[3]) {
  struct tm tm;
  time_t tt = t;
  gmtime_r(&tt, &tm);
  prune(monthIndex(tm.tm_year + 1900, tm.tm_mon + 1));

  Stored s;
  s.slot = ((tm.tm_mday - 1) * 24 * 60 + tm.tm_hour * 60 + tm.tm_min) / 15;
  s.temp = pack(avg[0]);
  s.hum = pack(avg[1]);
  s.press = pack(avg[2]);

  char path[20];
  snprintf(path, sizeof(path), "%s/%04d%02d.bin", DIR, tm.tm_year + 1900, tm.tm_mon + 1);
  File f = LittleFS.open(path, FILE_APPEND);
  if (!f || f.write((const uint8_t *)&s, sizeof(s)) != sizeof(s)) {
    Serial.println("History: could not write to flash.");
  }
}

void historyInit() {
  s_fsOk = LittleFS.begin(true); // prepares the storage on first start
  if (!s_fsOk) {
    Serial.println("History: flash storage not available.");
    return;
  }
  LittleFS.mkdir(DIR);

  // Free the space the old 7-day history used in the settings memory.
  Preferences old;
  if (old.begin("history", true)) {
    old.end();
    old.begin("history", false);
    old.clear();
    old.end();
  }
}

bool historyClockSet() { return time(nullptr) > CLOCK_VALID; }

void historyRecord(const Reading &r) {
  if (!s_fsOk || !historyClockSet()) return;
  uint32_t step = (uint32_t)time(nullptr) / STEP_SEC;

  if (step != s_step) {
    // A new quarter hour: store the average of the last one.
    if (s_step != 0 && (s_n[0] || s_n[1] || s_n[2])) {
      float avg[3];
      for (int i = 0; i < 3; i++) avg[i] = s_n[i] ? s_sum[i] / s_n[i] : NAN;
      save(s_step * STEP_SEC, avg);
    }
    s_step = step;
    for (int i = 0; i < 3; i++) { s_sum[i] = 0; s_n[i] = 0; }
  }

  const float v[3] = { r.tempC, r.humidity, r.pressure };
  for (int i = 0; i < 3; i++) {
    if (!isnan(v[i])) { s_sum[i] += v[i]; s_n[i]++; }
  }
}

// ---------- Sending ----------

uint32_t historyBytes(uint32_t from) {
  if (!s_fsOk) return 0;
  int first = monthIndexOf(from);
  uint32_t total = 0;
  for (const String &name : listFiles()) {
    if (monthIndexOfFile(name) < first) continue;
    File f = LittleFS.open(pathOf(name));
    if (f) total += f.size() / sizeof(Stored) * sizeof(Sent);
  }
  return total;
}

void historyStream(uint32_t from, void (*send)(const uint8_t *data, size_t len)) {
  if (!s_fsOk) return;
  static Stored in[200];
  static Sent out[200];
  int first = monthIndexOf(from);
  for (const String &name : listFiles()) {
    int month = monthIndexOfFile(name);
    if (month < first) continue;
    uint32_t start = monthStart(month);
    File f = LittleFS.open(pathOf(name));
    size_t n;
    while (f && (n = f.read((uint8_t *)in, sizeof(in)) / sizeof(Stored)) > 0) {
      for (size_t i = 0; i < n; i++) {
        out[i].time = start + in[i].slot * STEP_SEC;
        out[i].temp = in[i].temp;
        out[i].hum = in[i].hum;
        out[i].press = in[i].press;
      }
      send((const uint8_t *)out, n * sizeof(Sent));
      delay(1); // lets the WiFi and idle tasks run
    }
  }
}
