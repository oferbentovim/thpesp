#pragma once
#include <Arduino.h>
#include "sensor.h"

// Up to 2 years of readings, one every 15 minutes (the average of that
// quarter hour), kept as files in the board's flash so they survive reboots.
// One file per month; months older than 2 years are deleted. Readings are
// stored only once the clock has been set from the internet.

void historyInit();

// Call on every reading.
void historyRecord(const Reading &r);

// True once the real time is known.
bool historyClockSet();

// The readings from "from" (Unix time, UTC) on, as 10-byte records, oldest
// first: uint32 time, int16 temperature x10, int16 humidity x10, int16
// pressure x10, little-endian; -32768 means no value. Whole months are sent,
// so the first records may be older than "from".
uint32_t historyBytes(uint32_t from);
void historyStream(uint32_t from, void (*send)(const uint8_t *data, size_t len));
