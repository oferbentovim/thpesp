#include "sensor.h"
#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_BME280.h>
#include "bmp280.h"
#include "config.h"
#include "storage.h"

enum SensorKind { KIND_NONE, KIND_BME280, KIND_BMP280 };

static const uint8_t AHT_ADDR = 0x38;

static SensorKind s_kind = KIND_NONE;
static uint8_t s_addr = 0;
static bool s_hasAht = false;
static Adafruit_BME280 s_bme;
static Bmp280Calib s_cal;

static bool present(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

static bool readRegs(uint8_t addr, uint8_t reg, uint8_t *buf, uint8_t len) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  if (Wire.endTransmission() != 0) return false;
  if (Wire.requestFrom(addr, len) != len) return false;
  for (uint8_t i = 0; i < len; i++) buf[i] = Wire.read();
  return true;
}

// ---------- BMP280 ----------

static bool bmpInit() {
  uint8_t b[24];
  if (!readRegs(s_addr, 0x88, b, sizeof(b))) return false;
  auto u16 = [&](int i) { return (uint16_t)(b[i] | (b[i + 1] << 8)); };
  s_cal.t1 = u16(0);
  s_cal.t2 = (int16_t)u16(2);
  s_cal.t3 = (int16_t)u16(4);
  s_cal.p1 = u16(6);
  for (int i = 0; i < 8; i++) s_cal.p[i] = (int16_t)u16(8 + 2 * i);
  return true;
}

static bool bmpRead(float &tempC, float &pressPa) {
  Wire.beginTransmission(s_addr);
  Wire.write(0xF4);
  Wire.write(0x2D); // temperature x1, pressure x4, one forced measurement
  if (Wire.endTransmission() != 0) return false;
  delay(20);
  uint8_t b[6];
  if (!readRegs(s_addr, 0xF7, b, sizeof(b))) return false;
  int32_t adcP = ((int32_t)b[0] << 12) | (b[1] << 4) | (b[2] >> 4);
  int32_t adcT = ((int32_t)b[3] << 12) | (b[4] << 4) | (b[5] >> 4);
  bmp280Compensate(s_cal, adcT, adcP, tempC, pressPa);
  return true;
}

// ---------- AHT20 ----------

static void ahtInit() {
  delay(40);
  Wire.beginTransmission(AHT_ADDR);
  Wire.write(0xBE);
  Wire.write(0x08);
  Wire.write(0x00);
  Wire.endTransmission();
  delay(10);
}

static bool ahtRead(float &tempC, float &humidity) {
  Wire.beginTransmission(AHT_ADDR);
  Wire.write(0xAC);
  Wire.write(0x33);
  Wire.write(0x00);
  if (Wire.endTransmission() != 0) return false;
  delay(85);
  uint8_t d[6];
  if (Wire.requestFrom(AHT_ADDR, (uint8_t)6) != 6) return false;
  for (int i = 0; i < 6; i++) d[i] = Wire.read();
  if (d[0] & 0x80) return false; // still busy
  uint32_t rawH = ((uint32_t)d[1] << 12) | ((uint32_t)d[2] << 4) | (d[3] >> 4);
  uint32_t rawT = ((uint32_t)(d[3] & 0x0F) << 16) | ((uint32_t)d[4] << 8) | d[5];
  humidity = rawH * 100.0f / 1048576.0f;
  tempC = rawT * 200.0f / 1048576.0f - 50.0f;
  return true;
}

// ---------- Calibration ----------

// Water vapour pressure of saturated air (Magnus formula).
static float saturation(float tempC) {
  return expf(17.62f * tempC / (243.12f + tempC));
}

// The board's heat warms the sensor. Correcting the temperature means the
// humidity must be corrected too: the same water in cooler air is a higher %.
static void applyOffset(Reading &r) {
  float offset = storageGetTempOffset();
  if (offset == 0) return;
  float corrected = r.tempC + offset;
  if (!isnan(r.humidity)) {
    r.humidity = constrain(r.humidity * saturation(r.tempC) / saturation(corrected), 0.0f, 100.0f);
  }
  r.tempC = corrected;
}

// ---------- Public ----------

void sensorInit() {
  s_kind = KIND_NONE;
  for (uint8_t addr = 0x76; addr <= 0x77; addr++) {
    uint8_t id = 0;
    if (!present(addr) || !readRegs(addr, 0xD0, &id, 1)) continue;
    s_addr = addr;

    if (id == 0x60 && s_bme.begin(addr, &Wire)) {
      // One measurement at a time keeps the sensor from heating itself.
      s_bme.setSampling(Adafruit_BME280::MODE_FORCED, Adafruit_BME280::SAMPLING_X1,
                        Adafruit_BME280::SAMPLING_X4, Adafruit_BME280::SAMPLING_X1,
                        Adafruit_BME280::FILTER_OFF);
      s_kind = KIND_BME280;
    } else if (id >= 0x56 && id <= 0x58 && bmpInit()) {
      s_kind = KIND_BMP280;
      s_hasAht = present(AHT_ADDR);
      if (s_hasAht) ahtInit();
    } else {
      continue;
    }
    Serial.printf("Sensor: %s at 0x%02X\n", sensorName(), addr);
    return;
  }
}

bool sensorRead(Reading &r) {
  r.tempC = r.humidity = r.pressure = NAN;

  if (s_kind != KIND_NONE && !present(s_addr)) s_kind = KIND_NONE; // unplugged
  if (s_kind == KIND_NONE) sensorInit();
  if (s_kind == KIND_NONE) return false;

  float pressPa = NAN;
  if (s_kind == KIND_BME280) {
    if (!s_bme.takeForcedMeasurement()) return false;
    r.tempC = s_bme.readTemperature();
    r.humidity = s_bme.readHumidity();
    pressPa = s_bme.readPressure();
  } else {
    if (!bmpRead(r.tempC, pressPa)) return false;
    // Look for the humidity chip again if it was missed or stopped answering.
    if (!s_hasAht && present(AHT_ADDR)) {
      s_hasAht = true;
      ahtInit();
    }
    if (s_hasAht && !ahtRead(r.tempC, r.humidity)) {
      s_hasAht = false;
      return false;
    }
  }

  // Reject glitches (sensor limits).
  if (isnan(r.tempC) || r.tempC < -40 || r.tempC > 85) return false;
  if (isnan(pressPa) || pressPa < 30000 || pressPa > 110000) return false;

  r.pressure = pressPa / 100.0f / powf(1.0f - ALTITUDE_M / 44330.0f, 5.255f);
  applyOffset(r);
  return true;
}

const char *sensorName() {
  if (s_kind == KIND_BME280) return "BME280";
  if (s_kind == KIND_BMP280) return s_hasAht ? "AHT20+BMP280" : "BMP280 (no humidity)";
  return "not found";
}
