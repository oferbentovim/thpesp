#pragma once

// =======================================================================
// EDIT THIS FILE with your own settings.
// =======================================================================

// ---------- Device name ----------
// Dashboard address: http://<name>.local/   Give each device its own name
// (thpesp1, thpesp2, ...) if you build more than one. Letters/digits/- only.
#define DEVICE_NAME "thpesp"

// ---------- WiFi networks (optional) ----------
// You do NOT have to fill these in: networks added from the setup portal
// or the dashboard are remembered on the device (up to 5 of them).
// Networks typed here are used in addition to those. Leave "" if unused.
struct KnownWifiNetwork {
  const char *ssid;
  const char *password;
};
static const KnownWifiNetwork KNOWN_WIFI_NETWORKS[] = {
  { "", "" },   // network 1
  { "", "" },   // network 2
  { "", "" },   // network 3
};
static const int KNOWN_WIFI_NETWORKS_COUNT = sizeof(KNOWN_WIFI_NETWORKS) / sizeof(KNOWN_WIFI_NETWORKS[0]);

// ---------- I2C pins ----------
// Fixed by the board: the built-in OLED sits on these two pins, and the
// sensor shares them (the ESP32-C3 has only one I2C bus). Do not change.
#define I2C_SDA_PIN 5
#define I2C_SCL_PIN 6

// ---------- Calibration ----------
// Starting temperature correction. Normally leave it at 0 and calibrate from
// the dashboard instead (that value is saved on the device and wins).
#define TEMP_OFFSET_C 0.0f

// 0 = show the real pressure at the device. Set your altitude in meters to
// show sea-level pressure instead (the number weather forecasts use).
#define ALTITUDE_M 0.0f

// ---------- Default alert thresholds (editable later on the dashboard) ----------
#define DEFAULT_TEMP_MIN 18.0f
#define DEFAULT_TEMP_MAX 30.0f
