#include "history.h"
#include <Preferences.h>

static const uint16_t HISTORY_SIZE = 96; // 24h at 15-minute steps
static const unsigned long INTERVAL_SEC = 15UL * 60UL;
static const int16_t NO_VALUE = INT16_MIN;

// Values are stored x10 in 16 bits.
struct HistoryData {
  int16_t temp[HISTORY_SIZE];
  int16_t hum[HISTORY_SIZE];
  int16_t press[HISTORY_SIZE];
  uint16_t writeIndex;
  uint16_t count;
};

static HistoryData s_data;
static Preferences s_prefs;
static unsigned long s_lastSampleAt = 0;
static bool s_sampledSinceBoot = false;

static int16_t pack(float v) {
  return isnan(v) ? NO_VALUE : (int16_t)lroundf(v * 10.0f);
}

void historyInit() {
  s_prefs.begin("history", false);
  if (s_prefs.getBytes("data", &s_data, sizeof(s_data)) != sizeof(s_data) ||
      s_data.count > HISTORY_SIZE || s_data.writeIndex >= HISTORY_SIZE) {
    memset(&s_data, 0, sizeof(s_data));
  }
}

void historyRecord(const Reading &r) {
  unsigned long now = millis();
  if (s_sampledSinceBoot && now - s_lastSampleAt < INTERVAL_SEC * 1000UL) return;
  s_lastSampleAt = now;
  s_sampledSinceBoot = true;

  s_data.temp[s_data.writeIndex] = pack(r.tempC);
  s_data.hum[s_data.writeIndex] = pack(r.humidity);
  s_data.press[s_data.writeIndex] = pack(r.pressure);
  s_data.writeIndex = (s_data.writeIndex + 1) % HISTORY_SIZE;
  if (s_data.count < HISTORY_SIZE) s_data.count++;

  s_prefs.putBytes("data", &s_data, sizeof(s_data));
}

static void appendArray(String &json, const char *name, const int16_t *values) {
  uint16_t start = (s_data.writeIndex + HISTORY_SIZE - s_data.count) % HISTORY_SIZE;
  json += ",\"";
  json += name;
  json += "\":[";
  for (uint16_t i = 0; i < s_data.count; i++) {
    int16_t v = values[(start + i) % HISTORY_SIZE];
    if (i > 0) json += ',';
    if (v == NO_VALUE) json += "null";
    else json += String(v / 10.0f, 1);
  }
  json += ']';
}

String historyGetJson() {
  String json;
  json.reserve(2300);
  json += "{\"intervalSec\":";
  json += INTERVAL_SEC;
  json += ",\"ageSec\":";
  json += s_sampledSinceBoot ? (millis() - s_lastSampleAt) / 1000UL : 0UL;
  appendArray(json, "temp", s_data.temp);
  appendArray(json, "hum", s_data.hum);
  appendArray(json, "press", s_data.press);
  json += '}';
  return json;
}
