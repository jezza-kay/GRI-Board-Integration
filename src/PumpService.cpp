#include "globals.h"
#include <cmath>

PumpService::PumpService(PinName gatePin)
    : _gate(gatePin), _running(false), _bpm(60),
      _dutySys(0.31f), _dutyDia(0.165f), _tempC(25.0f),
      _constantDuty(-1.0f)
{
    
    _gate.period_us(2040); // ~490 Hz
    _gate.write(DUTY_OFF);
}

void PumpService::initialize(osPriority_t prio)
{
    _worker.start(callback(this, &PumpService::run));
    _worker.set_priority(prio);
}

void PumpService::start()
{
    if (!_running) {
        _running = true;
        leds.pumpOn();
    }
}

void PumpService::stop()
{
    _running = false;
    _gate.write(DUTY_OFF);
    leds.pumpOff();
}

void PumpService::setBPM(int bpm)
{
    if (bpm < 50)  bpm = 50;
    if (bpm > 100) bpm = 100;
    _bpm = bpm;
}

void PumpService::setTemperature(float tempC)
{
    if (tempC >= 10.0f && tempC <= 55.0f)
        _tempC = tempC;
}

void PumpService::setConstantFlow(float duty)
{
    if (duty < 0.0f)        duty = 0.0f;
    if (duty > DUTY_HARD_CAP) duty = DUTY_HARD_CAP;
    _constantDuty = duty;
}

void PumpService::setPulsatile()
{
    _constantDuty = -1.0f;
}

void PumpService::setCalibration(float sysFloor, float sysCeil, float diaFloor, float diaCeil)
{
    _sysFloor = sysFloor;
    _sysCeil  = sysCeil;
    _diaFloor = diaFloor;
    _diaCeil  = diaCeil;
}

void PumpService::setPressures(float sysMmHg, float diaMmHg)
{
    auto mapClamp = [](float v, float inLo, float inHi, float outLo, float outHi) {
        if (v < inLo) v = inLo;
        if (v > inHi) v = inHi;
        return outLo + (v - inLo) * (outHi - outLo) / (inHi - inLo);
    };

    float sys = mapClamp(sysMmHg, 80.0f, 160.0f, _sysFloor, _sysCeil);
    float dia = mapClamp(diaMmHg, 50.0f, 100.0f, _diaFloor, _diaCeil);

    if (sys > DUTY_HARD_CAP) sys = DUTY_HARD_CAP;
    if (dia > DUTY_HARD_CAP) dia = DUTY_HARD_CAP;

    // Keep Dia meaningfully below Sys so the waveform shape can't invert.
    // Lowered from 0.03 — at the new, narrower Sys range this would
    // otherwise clamp Dia upward and disturb the value just confirmed
    // good above.
    const float MIN_PULSE_DELTA = 0.015f;
    if (dia > sys - MIN_PULSE_DELTA) dia = sys - MIN_PULSE_DELTA;
    if (dia < 0.0f) dia = 0.0f;

    _dutySys = sys;
    _dutyDia = dia;
}

// Ported verbatim from CygnusMed's abpCleanEnvelope.
float PumpService::envelope(float p)
{
    if (p < 0.0f) p = 0.0f;
    if (p > 1.0f) p = 1.0f;

    const float upEnd    = 0.070f;
    const float shoulder = 0.20f;
    const float notchPos = 0.38f;
    const float bumpPos  = 0.48f;

    float y;
    if (p < upEnd) {
        float x = p / upEnd;
        y = x * x * (3.0f - 2.0f * x);
    } else {
        float x = (p - upEnd) / (1.0f - upEnd);
        y = std::exp(-4.2f * x);
    }

    if (p > upEnd && p < shoulder) {
        float x = (p - upEnd) / (shoulder - upEnd);
        y *= 1.0f - 0.04f * (x * x * (3.0f - 2.0f * x));
    }

    y -= 0.08f * std::exp(-std::pow((p - notchPos) / 0.035f, 2.0f));
    y += 0.05f * std::exp(-std::pow((p - bumpPos)  / 0.050f, 2.0f));

    if (y < 0.0f) y = 0.0f;
    if (y > 1.0f) y = 1.0f;
    return y;
}

namespace {
// BPM-dependent pressure error, measured separately at the MIN (80/50) and
// MAX (160/100) Sys/Dia settings — APHU GRI fine tuning (v4).xlsx, BPM
// Influence Test (rows 43-49) and BPM Influence Test (MAX) (rows 59-65),
// run with the old flat correction disabled so these are raw, uncorrected
// (measured - target) mmHg errors. Each table is normalised to read zero
// at BPM=100, since setPressures()'s calibration was anchored there — so
// this only has to capture the *additional* drift as BPM drops from 100,
// not re-encode the base calibration too.
//
// The MIN-only flat correction this replaced (a single curve added
// regardless of where Sys/Dia was set) flattened the MIN-end error but did
// almost nothing at the MAX end, where the BPM-driven error is much larger
// in absolute mmHg (e.g. +45 mmHg at BPM 50 vs MIN's +29) — the error
// scales with the Sys/Dia operating point, so a single curve can't capture
// it. Instead, interpolate between the two measured curves based on where
// the current Sys/Dia setting sits between MIN and MAX.
const float BPM_PTS[7]        = {50.0f, 60.0f, 70.0f, 75.0f, 80.0f, 90.0f, 100.0f};

// BPM error tables — back-calculated from BPM influence sweep #2 (full
// circuit, 12 V supply, heater OFF, fluid 22-23 °C). Each entry is the TRUE
// raw pump deviation from BPM=100 with no correction applied, derived as:
//   raw = measured - current_correction_effect, then normalised to BPM=100.
// current_correction_effect = -(prev_err / 813.1) * 813.1 = -prev_err mmHg.
// Cold fluid (< T_REF) means no temperature compensation was active, so
// these are clean BPM-only characteristics.
// BPM=75 SYS_ERR_MIN (16.1) exceeds BPM=70 (12.0) — genuine pump hump at
// 75 BPM (previously under-corrected, causing the +8 mmHg spike there).
const float SYS_ERR_MIN[7]    = { 24.8f, 17.9f, 12.0f, 16.1f,  8.7f,  5.3f, 0.0f};
const float SYS_ERR_MAX[7]    = { 30.5f, 23.4f, 18.7f, 16.9f, 13.2f,  8.0f, 0.0f};
const float DIA_ERR_MIN[7]    = { -9.4f, -9.2f, -6.1f, -4.6f, -4.6f, -2.8f, 0.0f};
const float DIA_ERR_MAX[7]    = { -7.9f, -8.2f, -4.1f, -4.6f, -3.0f, -1.8f, 0.0f};

// NOTE: corrections are converted from mmHg to duty inside run() using the
// slope implied by the ACTIVE calibration set (80 mmHg over the sys span,
// 50 mmHg over the dia span) — the fixed SYS_SLOPE/DIA_SLOPE constants that
// used to live here (623.9/830.6, measured on the 2D-endo no-micropump
// circuit) were up to 2.4x wrong on other model/mode combinations (worst:
// Circle of Willis Mode 2 sys, span 0.054 duty → true slope ~1482).

// Temperature compensation — PER-PUMP coefficients. Re-derived 2026-07-28
// for the REPLACEMENT GRI pump fitted that day (2D-endo acceptance run,
// cold 28 °C vs warm 35 °C, sag −10.6/−7.4 mmHg with the previous pump's
// 3.9/1.45 comp active → true sensitivity ≈ 5.5/2.55 mmHg/°C). History:
// the original pump measured 3.9/1.45 (2026-07-27). The two pumps differ
// by 40-75% — treat these numbers as a property of the individual pump and
// RE-MEASURE after any pump swap (or retire this model entirely once
// closed-loop pressure feedback lands).
const float T_REF          = 25.0f;   // °C — calibration reference temperature
// MEASUREMENT BUILD (2026-08-06): coefficients ZEROED for the 12 V warm
// MIN/MAX characterization run — warm deliveries must be raw pump behavior.
// The old 5.5/2.55 were measured on the 9 V suction-side layout (part of
// that "sensitivity" was likely vapor formation, not viscosity) and are not
// trusted at 12 V. Restore with freshly measured values after the run.
const float SYS_TEMP_COEFF = 0.0f;    // mmHg/°C — was 5.5 (9 V-era)
const float DIA_TEMP_COEFF = 0.0f;    // mmHg/°C — was 2.55 (9 V-era)

// Compensation caps, in mmHg (converted to duty via the active slope in
// run()). Sized to what the coefficients demand at 40 °C — the top of the
// working range — so compensation stays LINEAR everywhere the rig operates.
// Resize whenever the coefficients change: cap ≈ coeff × 15 °C, rounded up.
const float SYS_TEMP_CAP_MMHG = 85.0f;  // 5.5 × 15 °C ≈ 82.5
const float DIA_TEMP_CAP_MMHG = 40.0f;  // 2.55 × 15 °C ≈ 38.3

float interpBpmError(float bpm, const float* errs)
{
    if (bpm <= BPM_PTS[0]) return errs[0];
    if (bpm >= BPM_PTS[6]) return errs[6];
    for (int i = 0; i < 6; ++i) {
        if (bpm <= BPM_PTS[i + 1]) {
            float t = (bpm - BPM_PTS[i]) / (BPM_PTS[i + 1] - BPM_PTS[i]);
            return errs[i] + t * (errs[i + 1] - errs[i]);
        }
    }
    return errs[6];
}
} // namespace

void PumpService::run()
{
    Timer t;
    t.start();
    auto lastUs = t.elapsed_time().count();
    float beatPhase  = 0.0f;
    float lastDuty    = 0.0f;
    bool  justStarted = true;

    // Output rate limiter. At 99 BPM the upstroke occupies ~42 ms (7% of
    // 0.606 s beat). With temperature compensation active the duty range
    // from dia to sys is ~0.166. The smoothstep upstroke peaks at rate:
    //   1.5 × range / (upEnd × beat_period) = 1.5 × 0.166 / 0.0424 ≈ 5.88 duty/s
    // The slew must exceed this or the duty lags the peak and systole is
    // truncated. 20/255/0.015 = 5.23/s < 5.88/s — confirmed causing ~5 mmHg
    // systolic shortfall. Raised to 32/255/0.015 = 8.37/s (42% headroom).
    const float SLEW_RATE = (32.0f / 255.0f) / 0.015f; // duty/sec

    // Priming kick — breaks the motor's static friction/breakaway torque
    // on every start. The calibrated steady-state duty range (~0.07-0.32)
    // is too low to reliably get this motor moving from a standstill —
    // confirmed when the pump sat for >2 minutes without starting at
    // that range, with the gate PWM signal demonstrably toggling the
    // whole time (LED blinking) but not enough torque to break stiction.
    // CygnusMed's own SAFE_START_PWM (0.086) is even lower than our
    // steady-state range and wouldn't help here — this kick uses a
    // duty level previously confirmed to reliably move this exact motor.
    // A long (10s), moderate (0.55) kick still took 93s total to start
    // reliably — sustained moderate power isn't breaking stiction
    // quickly. Switching strategy: a brief, much stronger jolt close to
    // the new hard cap, aiming to break free within the pulse itself
    // rather than wearing the friction down gradually.
    // Trimmed for the 12 V supply revert (2026-07-29): 0.50 duty at 12 V is
    // roughly the same average voltage as the old 0.75 at 9 V, and 5 s was
    // ample in every pressure-fed-layout start (flow established in <15 s).
    const float KICK_DUTY    = 0.50f;
    const int   KICK_MS      = 5000;

    while (true) {
        if (_running) {
            if (justStarted) {
                _gate.write(KICK_DUTY);
                ThisThread::sleep_for(KICK_MS);
                lastDuty    = KICK_DUTY;
                justStarted = false;
                lastUs = t.elapsed_time().count(); // don't count the kick as elapsed beat time
                continue;
            }

            auto nowUs = t.elapsed_time().count();
            float dt = (nowUs - lastUs) / 1000000.0f;
            lastUs = nowUs;
            if (dt < 0.0f)   dt = 0.0f;
            if (dt > 0.035f) dt = 0.035f; // clamp in case of a scheduling stall

            const int bpm = _bpm;
            beatPhase += (bpm / 60.0f) * dt;
            while (beatPhase >= 1.0f) beatPhase -= 1.0f;

            float env = envelope(beatPhase);
            env = std::pow(env, 0.70f);

            // BPM correction — blends MIN- and MAX-anchored error curves based
            // on where the current Sys/Dia duty sits between the active
            // calibration endpoints.
            const float floorSys = _sysFloor;
            const float ceilSys  = _sysCeil;
            const float floorDia = _diaFloor;
            const float ceilDia  = _diaCeil;

            float fracSys = (_dutySys - floorSys) / (ceilSys - floorSys);
            float fracDia = (_dutyDia - floorDia) / (ceilDia - floorDia);
            if (fracSys < 0.0f) fracSys = 0.0f;
            if (fracSys > 1.0f) fracSys = 1.0f;
            if (fracDia < 0.0f) fracDia = 0.0f;
            if (fracDia > 1.0f) fracDia = 1.0f;

            float sysErr = interpBpmError((float)bpm, SYS_ERR_MIN) * (1.0f - fracSys)
                         + interpBpmError((float)bpm, SYS_ERR_MAX) * fracSys;
            float diaErr = interpBpmError((float)bpm, DIA_ERR_MIN) * (1.0f - fracDia)
                         + interpBpmError((float)bpm, DIA_ERR_MAX) * fracDia;

            // Duty→pressure slope of the ACTIVE calibration set (mmHg per unit
            // duty). Both mmHg-denominated corrections divide by this, so they
            // scale correctly for every model and mode automatically.
            const float sysSlope = 80.0f / (ceilSys - floorSys);
            const float diaSlope = 50.0f / (ceilDia - floorDia);

            const float sysBpmCorrection = -sysErr / sysSlope;
            const float diaBpmCorrection = -diaErr / diaSlope;

            // Temperature compensation — adds duty when fluid is hotter than
            // the 25 °C calibration reference to offset the viscosity-driven
            // pressure drop. Computed in mmHg, capped in mmHg (linear across
            // the whole working range, caps only bind above 40 °C), then
            // converted to duty via the active slope. _tempC is clamped in
            // setTemperature() so a steam-saturated or disconnected NTC can't
            // produce runaway duty here.
            float tempC = _tempC;
            if (tempC < 10.0f) tempC = 10.0f;
            if (tempC > 55.0f) tempC = 55.0f;
            // Only correct upward — cold fluid (< T_REF) reads fine at
            // calibration duty; clamping avoids reducing duty below the
            // calibrated floor when reservoir is at normal tap-water temp.
            float tempDelta = tempC - T_REF;
            if (tempDelta < 0.0f) tempDelta = 0.0f;
            float sysTempMmHg = tempDelta * SYS_TEMP_COEFF;
            float diaTempMmHg = tempDelta * DIA_TEMP_COEFF;
            if (sysTempMmHg > SYS_TEMP_CAP_MMHG) sysTempMmHg = SYS_TEMP_CAP_MMHG;
            if (diaTempMmHg > DIA_TEMP_CAP_MMHG) diaTempMmHg = DIA_TEMP_CAP_MMHG;
            float sysTempCorr = sysTempMmHg / sysSlope;
            float diaTempCorr = diaTempMmHg / diaSlope;

            float dutySys = _dutySys + sysBpmCorrection + sysTempCorr;
            float dutyDia = _dutyDia + diaBpmCorrection + diaTempCorr;
            if (dutySys < 0.0f) dutySys = 0.0f;
            if (dutyDia < 0.0f) dutyDia = 0.0f;
            if (dutySys > DUTY_HARD_CAP) dutySys = DUTY_HARD_CAP;
            if (dutyDia > dutySys - 0.015f) dutyDia = dutySys - 0.015f;
            if (dutyDia < 0.0f) dutyDia = 0.0f;

            const float cd = _constantDuty;
            float targetDuty = (cd >= 0.0f) ? cd
                                             : dutyDia + (dutySys - dutyDia) * env;

            float maxStep = SLEW_RATE * dt;
            float diff = targetDuty - lastDuty;
            if (diff > maxStep)  diff = maxStep;
            if (diff < -maxStep) diff = -maxStep;
            float duty = lastDuty + diff;
            lastDuty = duty;

            if (duty > DUTY_HARD_CAP) duty = DUTY_HARD_CAP;
            if (duty < 0.0f) duty = 0.0f;

            _gate.write(duty);

            ThisThread::sleep_for(2ms);
        } else {
            _gate.write(DUTY_OFF);
            beatPhase   = 0.0f;
            lastDuty    = 0.0f;
            justStarted = true;
            lastUs = t.elapsed_time().count();
            ThisThread::sleep_for(50ms);
        }
    }
}
