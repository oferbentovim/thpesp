// ESP32-C3 SuperMini (built-in 0.42" OLED) + I2C temperature / humidity /
// pressure sensor. Shows T, H, P and the IP on the OLED, remembers several
// WiFi networks, and serves a dashboard. See README.md and wiring.svg.

#include <Wire.h>
#include "config.h"
#include "sensor.h"
#include "display.h"
#include "storage.h"
#include "history.h"
#include "web_dashboard.h"
#include "wifi_setup.h"

static const unsigned long SENSOR_INTERVAL_MS = 2000;
static unsigned long s_lastSensorRead = 0;

void setup() {
  setCpuFrequencyMhz(80); // plenty for this job, and less heat near the sensor
  Serial.begin(115200);

  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN); // shared by the OLED and the sensor
  displayInit();
  sensorInit();
  storageInit();
  historyInit();

  wifiConnect();
  webserverInit();
}

void loop() {
  wifiTick();
  webserverHandle();
  displayTick();

  unsigned long now = millis();
  if (now - s_lastSensorRead >= SENSOR_INTERVAL_MS) {
    s_lastSensorRead = now;

    Reading r;
    bool ok = sensorRead(r);
    bool outOfBound = ok && (r.tempC < storageGetTempMin() || r.tempC > storageGetTempMax());

    webserverUpdateReading(r, ok);
    displaySetReading(r, ok, outOfBound);

    if (ok) {
      historyRecord(r);
      Serial.printf("T: %.1f C  H: %.0f %%  P: %.1f hPa  IP: %s\n",
                    r.tempC, r.humidity, r.pressure, wifiIp().c_str());
    } else {
      Serial.println("Sensor not found or read failed - check the 4 wires.");
    }
  }
}
