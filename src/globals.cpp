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
TempService    tempService(A4, A5, ntcCfg); // NTC1 = inlet (A4), NTC2 = outlet (A5)
FlowSensor     flow(D4);                    // SEN-HZ06K pulse input
PumpService    pumpService(D6);             // MOSFET gate (moved from D5)
HeaterService  heaterService(D1, 0.5f);     // Relay (kept on D1) — 0.5 °C asymmetric hysteresis
LedControl     leds(LED2, LED3);            // LED2 = heater, LED3 = pump

// ── Shared state ───────────────────────────────────────────────────────────────
volatile bool    running     = false;
volatile bool    pumpEnabled = false;
volatile uint8_t pumpMode    = 0;

// ── Live temperature values ────────────────────────────────────────────────────
volatile float g_temp0 = 0.0f;
volatile float g_temp1 = 0.0f;
