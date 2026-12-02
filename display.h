#pragma once
#include <Arduino.h>
#include "sensor.h"

// Built-in 0.42" OLED (SSD1306, 72x40, I2C).

void displayInit();

// Up to four short lines (14 characters each).
void displayShowMessage(const char *l1, const char *l2 = "", const char *l3 = "", const char *l4 = "");

void displaySetReading(const Reading &r, bool ok, bool outOfBound);

// Call every loop(). Redraws, and flashes the screen while out of bound.
void displayTick();
