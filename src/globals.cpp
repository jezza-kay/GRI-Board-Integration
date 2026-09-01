#include "globals.h"

// ── NTC configuration (shared by both sensors) ────────────────────────────────
static NTC_Sens::Config ntcCfg = [] {
    NTC_Sens::Config c;
    c.r25_ohm      = 10000.0f;
    c.beta_K       = 3984.0f;
    c.r_series_ohm = 10000.0f;
    c.topology     = NTC_Sens::Topology::PULLDOWN;
    c.smooth_n     = 8;
    return c;
}();

// ── Service instances ──────────────────────────────────────────────────────────
TempService    tempService(A4, A5, ntcCfg); // A4 = circulating fluid (control + display probe)
                                            // A5 = thermoblock element (safety-only, see main.cpp)
FlowSensor     flow(D4);                    // SEN-HZ06K pulse input
PumpService    pumpService(D6);             // MOSFET gate (moved from D5)
// Default duty cycle (overridden per model via setDutyCycle() at model select):
//   FAR  (>1.5°C): 1000ms ON / 24000ms OFF =  4% duty, 25 s cycle.
//   NEAR (≤1.5°C): 1000ms ON / 49000ms OFF =  2% duty, 50 s cycle.
HeaterService  heaterService(D1, 1000, 24000, 49000, 1.5f);
LedControl     leds(LED2, LED3);            // LED2 = heater, LED3 = pump

// ── Shared state ───────────────────────────────────────────────────────────────
volatile bool    running      = false;
volatile bool    pumpEnabled  = false;
volatile uint8_t pumpMode     = 0;
volatile uint8_t g_activeModel = MODEL_CIRCLE_OF_WILLIS; // overwritten by the startup selection screen

// ── Live temperature values ────────────────────────────────────────────────────
volatile float g_temp0 = 0.0f;
volatile float g_temp1 = 0.0f;
