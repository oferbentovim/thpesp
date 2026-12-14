#pragma once

// Persists the alert thresholds in flash (NVS) so they survive reboots
// and power loss, even after being changed from the web page.

void storageInit();

float storageGetTempMin();
float storageGetTempMax();

void storageSetTempMin(float value);
void storageSetTempMax(float value);
