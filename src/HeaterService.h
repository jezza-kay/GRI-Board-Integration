#ifndef HEATERSERVICE_H
#define HEATERSERVICE_H

#include "mbed.h"

class HeaterService {
public:
    // Pulses relay at on_ms/off_ms duty until setpoint is reached, then relay off.
    // Within near_threshold_c of setpoint, uses near_off_ms/near_on_ms instead
    // (longer gap, shorter pulse) to reduce thermal overshoot.
    // near_on_ms < 0 defaults to on_ms (same pulse width in both zones).
    HeaterService(PinName heaterPin,
                  int     on_ms            = 1000,
                  int     off_ms           = 24000,
                  int     near_off_ms      = 49000,
                  float   near_threshold_c = 1.5f,
                  int     near_on_ms       = -1);

    void  start();
    void  stop();
    void  setTarget(float tempC);
    // near_threshold_c < 0 leaves the current NEAR-band threshold unchanged.
    // on_ms < 0 leaves the current FAR pulse width unchanged.
    // near_on_ms < 0 leaves the current NEAR pulse width unchanged.
    void  setDutyCycle(int off_ms, int near_off_ms, float near_threshold_c = -1.0f,
                        int on_ms = -1, int near_on_ms = -1);

    // Called by TempService callback with the control reading. Readings
    // outside the plausibility window (5–60 °C: open/short NTC reads as an
    // extreme-but-finite temperature with this divider) are REJECTED — they
    // do not update the control value or refresh the freshness timestamp, so
    // a broken sensor lands in the stale-temperature inhibit instead of
    // commanding runaway heat.
    void  updateTemperature(float currentTemp);

    // Feed the thermoblock surface temperature (element NTC, mounted on the
    // block 2026-07-28). SAFETY ONLY — never a control input: the block runs
    // far hotter than the fluid with fast dynamics. Latches a fault if the
    // block exceeds ELEMENT_MAX_C (catches local boiling / dry-fire that
    // fluid probes cannot see — e.g. the 187 °C incident of 2026-07-28).
    // Readings outside a broad sanity band are ignored (open/short probe).
    void  updateElementTemp(float tempC);
    float getElementTemp() const { return _elementC; }

    // Called once per main loop with the current flow reading and pump state.
    // The relay is only allowed to fire when the pump is running AND flow has
    // been ≥ FLOW_MIN_MLMIN continuously for FLOW_ESTABLISH_MS. A dip below
    // the threshold shorter than FLOW_LOSS_GRACE_MS is tolerated; longer loss
    // re-arms the establishment requirement.
    void  setFlowStatus(float mlMin, bool pumpRunning);

    // Clear a latched safety fault (deliberate user action: long-press OFF).
    void  clearFault();

    // Restart the flow-establishment window. Call on EVERY mode transition:
    // an OFF→ON bounce faster than one main-loop tick (~250 ms) never shows
    // the heater a stopped pump via setFlowStatus(), so the previous run's
    // established-flow status would otherwise carry over (observed: heater
    // re-allowed 64 ms after a mode entry, bench 2026-07-27).
    void  rearmFlowGate() { _flowOkSinceMs = 0; _flowLowSinceMs = 0; }

    float getCurrentTemp() const { return _current; }
    float getTargetTemp()  const { return _target;  }
    bool  isRunning()      const { return _running;  }
    bool  isOn()           const { return _relayOn;  }
    bool  isFaulted()      const { return _faulted;  }
    bool  isInhibited()    const { return _inhibited; }

private:
    // ── Safety thresholds ──────────────────────────────────────────────────
    static constexpr float    TEMP_PLAUSIBLE_MIN_C = 5.0f;
    static constexpr float    TEMP_PLAUSIBLE_MAX_C = 60.0f;
    static constexpr uint32_t TEMP_STALE_MS        = 3000;   // TempService period is 200 ms
    static constexpr float    FLOW_MIN_MLMIN       = 10.0f;
    static constexpr uint32_t FLOW_ESTABLISH_MS    = 3000;   // flow must hold this long before heat
    static constexpr uint32_t FLOW_LOSS_GRACE_MS   = 10000;  // dip tolerated while already heating
    // No-rise watchdog: if this many FAR-zone pulses fire without the control
    // temperature rising WD_MIN_RISE_C above the LOWEST value seen in the
    // window, latch a fault (detached probe, dry element, no thermal
    // coupling). Progress is measured against the windowed minimum, not the
    // starting value: a genuine cold slug drags the reading down for minutes,
    // and any 0.2 °C rebound off the trough then proves the heater works —
    // a dead sensor stays flat off its own minimum and still trips. Bench
    // 2026-07-27: a real no-heat fault tripped in 12 pulses; a real cold-slug
    // transient earlier reached 10 of 12 with the old start-anchored check,
    // hence min-tracking + the wider 20-pulse limit (~8 min in Mode 1).
    static constexpr int      WD_MAX_PULSES        = 20;
    // Raised 0.2 → 0.35 (2026-08-06): with the NTC's ~±0.3 °C noise band and
    // pump self-heating, ordinary excursions off the tracked trough counted
    // as "progress" and reset the counter — three cold-cal runs saw 50+ dead
    // pulses without a latch (design target is 20). Genuine FAR heating
    // (~1 °C / 3 min) and cold-slug rebounds (~1 °C) still clear 0.35
    // comfortably; noise does not.
    static constexpr float    WD_MIN_RISE_C        = 0.35f;
    // FAR-phase control signal: ROLLING MINIMUM over ~20 s (100 samples at
    // the 200 ms TempService period). At elevated FAR duty the arch probe
    // reads hot block-outlet slugs; an EMA follows a sustained slug up (the
    // 2026-07-28 11% run merely halved the oscillation), but a slug can
    // never lower the MINIMUM, and between pulses the arch relaxes to
    // well-mixed bulk — so the rolling min tracks bulk with no invented lag
    // (both boost runs' troughs matched bulk). NEAR/HOLD use the raw reading.
    static constexpr int      FMIN_WINDOW_N        = 100;
    // Thermoblock overtemperature latch. Provisional 70 °C lowered to 55 °C
    // (2026-07-29): characterized normal block peaks are 38 °C at 4% duty and
    // 42-50 °C at 11-20%, while relay weld #2 (2026-07-28 20:19) peaked at
    // 63.2 °C and slipped UNDER the 70 °C latch. 55 clears the false-trip bar
    // and still catches short weld events.
    static constexpr float    ELEMENT_MAX_C        = 55.0f;
    static constexpr float    ELEMENT_SANE_MIN_C   = 0.0f;    // outside = broken probe,
    static constexpr float    ELEMENT_SANE_MAX_C   = 150.0f;  // reading ignored

    DigitalOut _heater;
    Thread     _worker;
    bool       _running;
    bool       _relayOn;
    volatile float _target;
    volatile float _current;
    int        _on_ms;
    int        _off_ms;
    int        _near_off_ms;
    int        _near_on_ms;
    float      _near_threshold_c;

    // ── Safety state ───────────────────────────────────────────────────────
    volatile bool     _faulted;
    volatile bool     _inhibited;
    volatile float    _elementC;      // thermoblock surface temp (element NTC)
    volatile float    _currentMin;    // rolling ~20 s min of _current (FAR control)
    float             _minRing[FMIN_WINDOW_N];
    int               _minRingIdx;
    int               _minRingCount;
    volatile uint32_t _lastTempMs;    // ms tick of last PLAUSIBLE reading; 0 = none yet
    volatile bool     _pumpOn;
    volatile float    _flowMlMin;
    volatile uint32_t _flowOkSinceMs; // 0 = flow not established
    volatile uint32_t _flowLowSinceMs;
    bool   _wdActive;
    int    _wdPulses;
    float  _wdMinTemp;   // lowest control temp seen in the current window
    const char* _lastInhibitReason;   // for change-only serial logging

    const char* inhibitReason() const; // nullptr = clear to heat
    void  latchFault(const char* why);
    void  relayOff();

    void run();
};

#endif // HEATERSERVICE_H
