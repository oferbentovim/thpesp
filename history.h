#pragma once
#include <Arduino.h>
#include "sensor.h"

// 24 hours of readings, one every 15 minutes, kept in flash (NVS) so they
// survive reboots. Samples have no timestamps: the newest one is "ageSec"
// old and the others are 15 minutes apart, so time the device spent powered
// off is not shown as a gap.

void historyInit();

// Call on every reading; stores one only when 15 minutes have passed.
void historyRecord(const Reading &r);

// {"intervalSec":900,"ageSec":N,"temp":[..],"hum":[..],"press":[..]}
// oldest first, null where a value is missing.
String historyGetJson();
