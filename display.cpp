#include "display.h"
#include <U8g2lib.h>
#include "config.h"
#include "wifi_setup.h"

static U8G2_SSD1306_72X40_ER_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE, I2C_SCL_PIN, I2C_SDA_PIN);

static Reading s_r;
static bool s_started = false;
static bool s_ok = false;
static bool s_outOfBound = false;

static unsigned long s_lastDraw = 0;
static bool s_flashOn = false;
static const unsigned long REDRAW_MS = 500;

// One line per value: temperature, humidity, pressure, IP.
static void drawReadings() {
  char line[20];
  u8g2.setFont(u8g2_font_6x10_tr);

  if (s_ok) {
    snprintf(line, sizeof(line), "T:%.1fC", s_r.tempC);
    u8g2.drawStr(0, 8, line);
    if (isnan(s_r.humidity)) snprintf(line, sizeof(line), "H:--");
    else snprintf(line, sizeof(line), "H:%.0f%%", s_r.humidity);
    u8g2.drawStr(0, 18, line);
    snprintf(line, sizeof(line), "P:%.1fhPa", s_r.pressure);
    u8g2.drawStr(0, 28, line);
  } else {
    u8g2.drawStr(0, 8, "No sensor");
    u8g2.drawStr(0, 18, "check wires");
  }

  String ip = wifiIsConnected() ? wifiIp() : String("No WiFi");
  u8g2.setFont(u8g2_font_5x7_tr);
  if (u8g2.getStrWidth(ip.c_str()) > u8g2.getDisplayWidth()) {
    u8g2.setFont(u8g2_font_4x6_tr); // 15-character IPs only fit in this one
  }
  u8g2.drawStr(0, 39, ip.c_str());
}

void displayInit() {
  u8g2.begin();
  u8g2.setContrast(80);
  displayShowMessage("Starting...");
}

void displayShowMessage(const char *l1, const char *l2, const char *l3, const char *l4) {
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_5x7_tr);
  u8g2.drawStr(0, 8, l1);
  u8g2.drawStr(0, 18, l2);
  u8g2.drawStr(0, 28, l3);
  u8g2.drawStr(0, 38, l4);
  u8g2.sendBuffer();
}

void displaySetReading(const Reading &r, bool ok, bool outOfBound) {
  s_r = r;
  s_ok = ok;
  s_outOfBound = outOfBound;
  s_started = true;
}

void displayTick() {
  unsigned long now = millis();
  if (!s_started || now - s_lastDraw < REDRAW_MS) return;
  s_lastDraw = now;
  s_flashOn = s_outOfBound && !s_flashOn;

  u8g2.clearBuffer();
  drawReadings();
  if (s_flashOn) {
    u8g2.setDrawColor(2); // XOR: inverts the screen, values stay readable
    u8g2.drawBox(0, 0, u8g2.getDisplayWidth(), u8g2.getDisplayHeight());
    u8g2.setDrawColor(1);
  }
  u8g2.sendBuffer();
}
