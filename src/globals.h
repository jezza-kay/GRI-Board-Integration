#ifndef GLOBALS_H
#define GLOBALS_H
#pragma once

#include "NTC_Sens.h"
#include "TempService.h"
#include "PumpService.h"
#include "HeaterService.h"
#include "FlowSensor.h"
#include "LedControl.h"
#include "SerialManager.h"
#include "font5x7.h"
#include "adafruit_gfx.h"
#include "gfxfont.h"
#include "ili9341.h"
#include "screen.h"
#include "ModelProfiles.h"

// ── Global service instances ───────────────────────────────────────────────────
extern TempService    tempService;   // Dual NTC: A0 (inlet) + A5 (outlet)
extern FlowSensor     flow;          // SEN-HZ06K on D4
extern PumpService    pumpService;   // MOSFET gate on D6
extern HeaterService  heaterService; // Relay on D1
extern LedControl     leds;          // LED2 = heater, LED3 = pump

// ── Shared state ───────────────────────────────────────────────────────────────
extern volatile bool    running;
extern volatile bool    pumpEnabled;
extern volatile uint8_t pumpMode;

// Physical model chosen on the startup screen (see ModelProfiles.h) — set
// once in main() before the pump/heater services start, read thereafter.
extern volatile uint8_t g_activeModel;

// ── Live temperature readings (written by TempService callback) ────────────────
extern volatile float g_temp0;  // NTC1 (A0) — inlet
extern volatile float g_temp1;  // NTC2 (A5) — outlet

#endif // GLOBALS_H
