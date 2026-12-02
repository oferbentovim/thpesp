#pragma once
#include "sensor.h"

// The dashboard: live readings, 24h graphs, temperature alert limits and
// the list of remembered WiFi networks.

void webserverInit();

// Call every loop() iteration.
void webserverHandle();

// Call after every sensor read.
void webserverUpdateReading(const Reading &r, bool ok);
