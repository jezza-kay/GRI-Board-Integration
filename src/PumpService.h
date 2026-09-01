#ifndef PUMPSERVICE_H
#define PUMPSERVICE_H

#include "mbed.h"

class PumpService
{
public:
    explicit PumpService(PinName gatePin);

    void initialize(osPriority_t prio = osPriorityNormal);
    void start();
    void stop();
    void setBPM(int bpm);

    // Maps the Systolic / Diastolic pot readings (mmHg) onto duty cycles.
    void setPressures(float sysMmHg, float diaMmHg);

    // Feed the current fluid temperature (°C) so run() can compensate for
    // viscosity-driven pressure drop. Call once per main loop using g_temp0
    // (A4, the probe genuinely in contact with circulating fluid) — the
    // compensation coefficients were derived from that sensor, so it's the
    // correct input. Values outside [10, 55] °C are silently ignored so a
    // disconnected or steam-saturated sensor can't produce runaway duty.
    void setTemperature(float tempC);

    void setConstantFlow(float duty);
    void setPulsatile();

    // Swap in a model's duty→pressure calibration (see ModelProfiles.h). Call
    // once at boot after the user picks a model, before initialize()/start()
    // so the worker thread never observes a half-written set.
    void setCalibration(float sysFloor, float sysCeil, float diaFloor, float diaCeil);

    bool  isRunning()       const { return _running;           }
    bool  isConstantFlow()  const { return _constantDuty >= 0.0f; }
    int   getBPM()          const { return _bpm;               }
    float getDutySys()      const { return _dutySys;           }
    float getDutyDia()      const { return _dutyDia;           }
    float getConstantDuty() const { return _constantDuty;      }

private:
    PwmOut _gate;
    Thread _worker;
    volatile bool _running;
    volatile int _bpm;
    volatile float _dutySys;      // systolic peak duty    — set via setPressures()
    volatile float _dutyDia;      // diastolic floor duty  — set via setPressures()
    volatile float _tempC;        // fluid temperature     — set via setTemperature()
    volatile float _constantDuty; // >= 0 → constant flow mode; -1 → pulsatile

    static constexpr float DUTY_OFF      = 0.00f;
    // Restored 0.55 → 0.80 (2026-07-31) after the 12 V MIN/MAX recalibration
    // landed in ModelProfiles. Mode 1 never approaches this (sys ceil 0.312 +
    // full 40 °C temp comp ≈ 0.40); it exists to bound Mode 3 constant flow
    // and any future calibration mistake. CAUTION: 0.80 constant duty at 12 V
    // is more pump than this rig has ever run — advance the Mode 3 knob
    // gradually on first use.
    static constexpr float DUTY_HARD_CAP = 0.80f;

    // ── Calibration anchors ────────────────────────────────────────────────────
    // FLOOR/CEIL are anchored at BPM=100 because the BPM correction tables in
    // run() are normalised to zero at BPM=100. At BPM=100 no correction is
    // applied, so FLOOR/CEIL directly encode the duty→pressure relationship and
    // are BPM-agnostic — the tables correct all other BPMs automatically.
    // Rule: NEVER anchor to a specific test BPM; doing so bakes that BPM's
    // correction into the constants and breaks every other BPM.
    //
    // Values are per-model (see ModelProfiles.h / MODEL_PROFILES) and are
    // pushed in at boot via setCalibration() once the user picks a model on
    // the startup screen. Defaults below are the Circle-of-Willis (cow model)
    // values as of 2026-07-09, so behaviour is unchanged if setCalibration()
    // is never called.
    float _sysFloor = 0.280f;  // BPM=100 → 80 mmHg
    float _sysCeil  = 0.415f;  // BPM=100 → 160 mmHg
    float _diaFloor = 0.156f;  // BPM=100 → 50 mmHg
    float _diaCeil  = 0.217f;  // BPM=100 → 100 mmHg

    // Physiological ABP envelope, ported verbatim (shape) from
    // CygnusMed's abpCleanEnvelope: fast upstroke, exponential decay,
    // dicrotic notch, diastolic bump.
    static float envelope(float phase);

    void run();
};

#endif // PUMPSERVICE_H
