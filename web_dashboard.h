#pragma once
#include "sensor.h"

// The dashboard: live readings, history graphs and CSV download, temperature alert limits and
// the list of remembered WiFi networks.

void webserverInit();

// Call every loop() iteration.
void webserverHandle();

// Call after every sensor read.
void webserverUpdateReading(const Reading &r, bool ok);
