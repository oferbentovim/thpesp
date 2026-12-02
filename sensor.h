#pragma once

struct Reading {
  float tempC;
  float humidity; // %, NAN if the sensor has no humidity (plain BMP280)
  float pressure; // hPa
};

// Finds the sensor on the I2C bus. Supported, detected automatically:
//   - BME280          (address 0x76 or 0x77)
//   - AHT20 + BMP280  (combo board, 0x38 + 0x76/0x77)
//   - BMP280 alone    (temperature and pressure only, no humidity)
// Wire must already be started.
void sensorInit();

// Returns true and fills r on success. If no sensor is connected it looks
// for one again on every call, so it can be plugged in later.
bool sensorRead(Reading &r);

// Name of the detected sensor, for the dashboard.
const char *sensorName();
