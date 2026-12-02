#pragma once
#include <stdint.h>

// BMP280 compensation (Bosch datasheet, floating point version). Kept free
// of Arduino code so it can be checked on a PC.
struct Bmp280Calib {
  uint16_t t1; int16_t t2, t3;
  uint16_t p1; int16_t p[8]; // p[0] = dig_P2 ... p[7] = dig_P9
};

static inline void bmp280Compensate(const Bmp280Calib &c, int32_t adcT, int32_t adcP,
                                    float &tempC, float &pressPa) {
  double v1 = (adcT / 16384.0 - c.t1 / 1024.0) * c.t2;
  double v2 = adcT / 131072.0 - c.t1 / 8192.0;
  v2 = v2 * v2 * c.t3;
  double tFine = v1 + v2;
  tempC = (float)(tFine / 5120.0);

  v1 = tFine / 2.0 - 64000.0;
  v2 = v1 * v1 * c.p[4] / 32768.0;
  v2 = v2 + v1 * c.p[3] * 2.0;
  v2 = v2 / 4.0 + c.p[2] * 65536.0;
  v1 = (c.p[1] * v1 * v1 / 524288.0 + c.p[0] * v1) / 524288.0;
  v1 = (1.0 + v1 / 32768.0) * c.p1;
  if (v1 == 0.0) { pressPa = 0; return; }
  double p = 1048576.0 - adcP;
  p = (p - v2 / 4096.0) * 6250.0 / v1;
  v1 = c.p[7] * p * p / 2147483648.0;
  v2 = p * c.p[6] / 32768.0;
  pressPa = (float)(p + (v1 + v2 + c.p[5]) / 16.0);
}
