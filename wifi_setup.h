#pragma once
#include <Arduino.h>

// Remembers several WiFi networks and connects to the strongest one in
// range. Networks come from config.h plus up to WIFI_MAX_SAVED stored on
// the device (added in the setup portal or on the dashboard).

static const int WIFI_MAX_SAVED = 5;

// Tries all known networks. If none works, opens the setup portal for 3
// minutes; after that the device carries on without WiFi and keeps trying.
void wifiConnect();

// Call every loop(). Reconnects after the WiFi drops.
void wifiTick();

bool wifiIsConnected();
String wifiIp();

// Networks stored on the device.
int wifiSavedCount();
String wifiSavedSsid(int index);

// Adds a network, or updates its password if already known. Returns false
// when the list is full or the values are not valid.
bool wifiSave(const String &ssid, const String &password);
void wifiForget(const String &ssid);

// Forgets every stored network and restarts (opens the setup portal,
// unless config.h has a network that is in range).
void wifiResetAndRestart();
