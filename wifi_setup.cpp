#include "wifi_setup.h"
#include <WiFiManager.h>
#include <WiFiMulti.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include "display.h"
#include "config.h"

static const char *PORTAL_SSID = "THPESP-Setup";
static const unsigned long PORTAL_TIMEOUT_SEC = 180;
static const unsigned long DROP_GRACE_MS = 20000; // let the WiFi stack recover by itself first
static const unsigned long RETRY_MS = 30000;

static WiFiManager wm;
static WiFiMulti s_multi;
static Preferences s_prefs;

static String s_ssid[WIFI_MAX_SAVED];
static String s_pass[WIFI_MAX_SAVED];
static int s_count = 0;

static bool s_wasConnected = false;
static bool s_mdnsStarted = false;
static unsigned long s_downSince = 0;
static unsigned long s_lastTry = 0;

// ---------- Stored list ----------

static void loadList() {
  s_prefs.begin("wifilist", false);
  s_count = 0;
  for (int i = 0; i < WIFI_MAX_SAVED; i++) {
    String key = "s" + String(i);
    if (!s_prefs.isKey(key.c_str())) break;
    s_ssid[s_count] = s_prefs.getString(key.c_str(), "");
    s_pass[s_count] = s_prefs.getString(("p" + String(i)).c_str(), "");
    if (s_ssid[s_count].length() > 0) s_count++;
  }
}

static void storeList() {
  s_prefs.clear();
  for (int i = 0; i < s_count; i++) {
    s_prefs.putString(("s" + String(i)).c_str(), s_ssid[i]);
    s_prefs.putString(("p" + String(i)).c_str(), s_pass[i]);
  }
}

static void removeAt(int index) {
  for (int i = index; i < s_count - 1; i++) {
    s_ssid[i] = s_ssid[i + 1];
    s_pass[i] = s_pass[i + 1];
  }
  s_count--;
}

int wifiSavedCount() { return s_count; }
String wifiSavedSsid(int index) { return s_ssid[index]; }

bool wifiSave(const String &ssid, const String &password) {
  // WPA passwords are 8-63 characters; empty means an open network.
  if (ssid.length() == 0 || ssid.length() > 32) return false;
  if (password.length() > 63 || (password.length() > 0 && password.length() < 8)) return false;

  int slot = -1;
  for (int i = 0; i < s_count; i++) {
    if (s_ssid[i] == ssid) slot = i;
  }
  if (slot < 0) {
    if (s_count >= WIFI_MAX_SAVED) return false;
    slot = s_count++;
  }
  s_ssid[slot] = ssid;
  s_pass[slot] = password;
  storeList();
  return true;
}

void wifiForget(const String &ssid) {
  for (int i = s_count - 1; i >= 0; i--) {
    if (s_ssid[i] == ssid) removeAt(i);
  }
  storeList();
}

// ---------- Connecting ----------

// Scans and tries up to maxAttempts known networks, strongest first.
static bool tryKnownNetworks(int maxAttempts) {
  s_multi.APlistClean();
  int known = 0;
  for (int i = 0; i < s_count; i++) {
    s_multi.addAP(s_ssid[i].c_str(), s_pass[i].c_str());
    known++;
  }
  for (int i = 0; i < KNOWN_WIFI_NETWORKS_COUNT; i++) {
    if (KNOWN_WIFI_NETWORKS[i].ssid[0] == '\0') continue;
    s_multi.addAP(KNOWN_WIFI_NETWORKS[i].ssid, KNOWN_WIFI_NETWORKS[i].password);
    known++;
  }
  if (known == 0) return false;

  for (int i = 0; i < maxAttempts; i++) {
    // A network that fails is skipped by the next run().
    if (s_multi.run(10000) == WL_CONNECTED) return true;
  }
  return false;
}

static void onConnected() {
  s_wasConnected = true;
  // Power saving keeps the board cooler, so it warms the sensor less. Change
  // to false if phones have trouble finding the device.
  WiFi.setSleep(true);
  Serial.println("WiFi connected to " + WiFi.SSID() + ", IP: " + wifiIp());
  if (!s_mdnsStarted && MDNS.begin(DEVICE_NAME)) {
    MDNS.addService("http", "tcp", 80);
    s_mdnsStarted = true;
  }
  // Real clock for the history (UTC; the browser shows local time). It is
  // set again every hour while connected and keeps running if WiFi drops.
  static bool clockStarted = false;
  if (!clockStarted) {
    configTime(0, 0, "pool.ntp.org", "time.google.com");
    clockStarted = true;
  }
}

static void onPortalStart(WiFiManager *) {
  Serial.printf("WiFi setup: join \"%s\" and open http://192.168.4.1\n", PORTAL_SSID);
  displayShowMessage("WiFi setup", "join network:", PORTAL_SSID, "192.168.4.1");
}

void wifiConnect() {
  loadList();
  WiFi.setHostname(DEVICE_NAME);
  WiFi.mode(WIFI_STA);
  Serial.println("MAC address: " + WiFi.macAddress());

  displayShowMessage("Connecting", "to WiFi...");
  bool connected = tryKnownNetworks(3);

  if (!connected) {
    wm.setAPCallback(onPortalStart);
    wm.setConfigPortalTimeout(PORTAL_TIMEOUT_SEC);
    wm.setConnectTimeout(20);
    connected = wm.startConfigPortal(PORTAL_SSID);
    if (connected) {
      // Remember the new network; if the list is full the oldest one goes.
      String ssid = WiFi.SSID(), pass = WiFi.psk();
      if (!wifiSave(ssid, pass) && s_count >= WIFI_MAX_SAVED) {
        removeAt(0);
        wifiSave(ssid, pass);
      }
    } else {
      WiFi.mode(WIFI_STA);
    }
  }

  if (connected) {
    onConnected();
    displayShowMessage("Connected to", WiFi.SSID().c_str(), "IP:", wifiIp().c_str());
    delay(1500);
  } else {
    Serial.println("No WiFi - running offline, will keep trying known networks.");
    s_downSince = s_lastTry = millis();
  }
}

void wifiTick() {
  unsigned long now = millis();

  if (wifiIsConnected()) {
    if (!s_wasConnected) onConnected();
    return;
  }
  if (s_wasConnected) {
    s_wasConnected = false;
    s_downSince = now;
    Serial.println("WiFi lost.");
  }
  if (now - s_downSince < DROP_GRACE_MS || now - s_lastTry < RETRY_MS) return;

  WiFi.disconnect();
  tryKnownNetworks(2);
  s_lastTry = millis();
}

bool wifiIsConnected() { return WiFi.status() == WL_CONNECTED; }
String wifiIp() { return WiFi.localIP().toString(); }

void wifiResetAndRestart() {
  s_count = 0;
  storeList();
  wm.resetSettings();
  delay(500);
  ESP.restart();
}
