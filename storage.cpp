#include "storage.h"
#include <Preferences.h>
#include "config.h"

static Preferences prefs;
static const char *NAMESPACE = "cfg";

void storageInit() {
  prefs.begin(NAMESPACE, false);

  // First boot: seed with the defaults from config.h.
  if (!prefs.isKey("tempMin")) {
    prefs.putFloat("tempMin", DEFAULT_TEMP_MIN);
  }
  if (!prefs.isKey("tempMax")) {
    prefs.putFloat("tempMax", DEFAULT_TEMP_MAX);
  }
  // Left over from the removed temperature calibration.
  if (prefs.isKey("tempOffset")) prefs.remove("tempOffset");
}

float storageGetTempMin() {
  return prefs.getFloat("tempMin", DEFAULT_TEMP_MIN);
}

float storageGetTempMax() {
  return prefs.getFloat("tempMax", DEFAULT_TEMP_MAX);
}

void storageSetTempMin(float value) {
  prefs.putFloat("tempMin", value);
}

void storageSetTempMax(float value) {
  prefs.putFloat("tempMax", value);
}
