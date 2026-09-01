#include "mbed.h"
#include "globals.h"
#include "fmt_utils.h"

// ── Potentiometers ─────────────────────────────────────────────────────────────
// Matches APHU V1.0.6 layout
AnalogIn pot_pulse(A0);   // BPM / pulse rate
AnalogIn pot_sys(A1);     // Systolic pressure (mmHg display)
AnalogIn pot_dia(A2);     // Diastolic pressure (mmHg display)
AnalogIn pot_temp(A3);    // Temperature setpoint

// ── Filtered analog channel helper ────────────────────────────────────────────
// Clamps noisy ADC edges, normalises, scales, and applies exponential smoothing.
struct AnalogChannel
{
    AnalogIn& pin;
    float     minVal;
    float     maxVal;
    float     filtered;
    float     alpha;

    AnalogChannel(AnalogIn& p, float minV, float maxV, float a = 0.1f)
        : pin(p), minVal(minV), maxVal(maxV), filtered(minV), alpha(a) {}

    float read()
    {
        pin.read();                      
        ThisThread::sleep_for(1ms);

        float raw = pin.read();          // 0.0 – 1.0

        // Clamp noisy rail artefacts
        if (raw < 0.05f) raw = 0.05f;
        if (raw > 0.95f) raw = 0.95f;
        raw = (raw - 0.05f) / 0.90f;    // normalise back to 0–1

        float scaled = minVal + raw * (maxVal - minVal);
        filtered = filtered + alpha * (scaled - filtered);
        return filtered;
    }
};


// min/max are swapped so clockwise rotation increases the value

AnalogChannel ch_pulse(pot_pulse, 100.0f,  50.0f, 0.3f); // BPM
AnalogChannel ch_sys  (pot_sys,   160.0f,  80.0f); // mmHg systolic
AnalogChannel ch_dia  (pot_dia,   100.0f,  50.0f); // mmHg diastolic — floor raised from 40 to 50
AnalogChannel ch_temp (pot_temp,   50.0f,  20.0f); // °C setpoint

// ── Button + event queue ───────────────────────────────────────────────────────
// Mode toggle (short press while running): 1 ↔ 3 (OFF not in rotation)
//   Mode 0: OFF
//   Mode 1: Pulsatile
//   Mode 3: Constant flow — BPM pot maps [50,100] → duty [0.3, 0.9]
//   (Mode 2, pulsatile + micropump, retired 2026-07-29 — hardware removed)
// Long press (≥800 ms) from any running mode → OFF immediately.
// LED1 (green): off = Mode 0 | solid = Mode 1 | blink = Mode 3
InterruptIn  userBtn(BUTTON1);
DigitalOut   modeLed(LED1);
EventQueue   queue;
Thread       eventThread;
Ticker       debounce;
Ticker       modeLedTicker;
volatile bool debounceLock = false;
static Timer  pumpTimer;
static Timer  btnTimer;
static volatile bool btnDown = false;

// ── Startup model picker ─────────────────────────────────────────────────────
// Shown once after the logo, before userBtn's ISRs are attached — polls the
// button directly (InterruptIn also works as a plain DigitalIn) since the
// event queue/thread used for the running-mode button isn't started yet.
uint8_t selectModel(Screen& screen)
{
    // Map the BPM pot onto MODEL_COUNT equal bands. The pot is wired inverted
    // (clockwise lowers the raw ADC value — see ch_pulse min/max swap), so
    // flip it here to make clockwise move the highlight DOWN the list.
    auto readBand = []() -> uint8_t {
        pot_pulse.read();               // dummy read — settles ADC mux
        ThisThread::sleep_for(1ms);
        float raw = 0.0f;
        for (int i = 0; i < 4; ++i) raw += pot_pulse.read();
        raw *= 0.25f;
        uint8_t band = (uint8_t)((1.0f - raw) * MODEL_COUNT);
        if (band >= MODEL_COUNT) band = MODEL_COUNT - 1;
        return band;
    };

    // Read the knob BEFORE the first draw so the initial frame already shows
    // the correct highlight (no immediate second repaint).
    uint8_t sel = readBand();
    screen.drawModelSelect(sel);

    // The user button's idle level differs between Nucleo board revisions
    // (active-low vs active-high). Sample it now, before the user touches
    // anything, and treat any deviation from idle as a press — assuming the
    // wrong polarity here made the old version block forever in the
    // "wait for release" loop and killed live knob updates.
    const int idleLevel = userBtn.read();

    while (true) {
        uint8_t newSel = readBand();
        if (newSel != sel) {
            sel = newSel;
            screen.drawModelSelect(sel);
        }

        if (userBtn.read() != idleLevel) {
            ThisThread::sleep_for(30ms); // debounce
            if (userBtn.read() != idleLevel) {
                while (userBtn.read() != idleLevel) // wait for release
                    ThisThread::sleep_for(10ms);
                break;
            }
        }
        ThisThread::sleep_for(50ms);
    }
    return sel;
}

void modeLedBlinkISR() { modeLed = !modeLed; }

void setModeLed(int mode)
{
    modeLedTicker.detach();
    modeLed = (mode == 1 || mode == 2) ? 1 : 0;
    if (mode == 3) { modeLedTicker.attach(modeLedBlinkISR, 400ms); }
}

void enterMode(int newMode)
{
    const ModelProfile& profile = MODEL_PROFILES[g_activeModel];

    // Every transition re-proves flow before the heater may fire again —
    // see HeaterService::rearmFlowGate().
    heaterService.rearmFlowGate();

    if (newMode == 0) {
        pumpService.stop();
        pumpEnabled = false;
        running     = false;
        pumpMode    = 0;
        flow.reset();
        pumpTimer.stop();
        pumpTimer.reset();
        pumpService.setPulsatile();
        // Revert to the active model's single-pump cycle
        heaterService.setDutyCycle(profile.heaterFarOff, profile.heaterNearOff,
                                    profile.heaterNearThreshold, 1000, profile.heaterNearOn);
        // Long-press OFF is the deliberate operator action that clears a
        // latched heater safety fault.
        heaterService.clearFault();
        setModeLed(0);
        SerialManager::getInstance().print("[Mode] → OFF\r\n");
        return;
    }

    if (!pumpService.isRunning()) {
        pumpService.start();
        pumpEnabled = true;
        running     = true;
        pumpTimer.reset();
        pumpTimer.start();
        // Discard pulses counted while OFF — with no flow the D4 line picks up
        // ~50 Hz mains hum (bad crimp, see pending re-crimp item), which would
        // otherwise pollute the first 3 s flow window after starting.
        flow.reset();
    }

    switch (newMode) {
    case 1:
        pumpService.setPulsatile();
        heaterService.setDutyCycle(profile.heaterFarOff, profile.heaterNearOff,
                                    profile.heaterNearThreshold, 1000, profile.heaterNearOn);
        break;
    // Mode 2 (micropump) retired 2026-07-29, code stripped 2026-08-04 — an
    // explicit request for it falls through to default and is ignored.
    case 3:
        pumpService.setConstantFlow(0.25f); // main loop updates via BPM pot
        heaterService.setDutyCycle(profile.heaterFarOff, profile.heaterNearOff,
                                    profile.heaterNearThreshold, 1000, profile.heaterNearOn);
        break;
    default:
        return;
    }
    pumpMode = newMode;
    setModeLed(newMode);
    const char* names[] = {"OFF", "pulsatile", "(retired)", "const-flow"};
    SerialManager::getInstance().print("[Mode] → Mode %d (%s)\r\n", newMode, names[newMode]);
}

void btnFallISR()
{
    if (debounceLock) return;
    debounceLock = true;
    btnDown = true;
    btnTimer.reset();
    btnTimer.start();
    debounce.attach(callback([] { debounceLock = false; }), 50ms);
}

void btnRiseISR()
{
    if (!btnDown) return;
    btnDown = false;
    btnTimer.stop();
    auto durUs = btnTimer.elapsed_time().count(); // microseconds

    // Re-arm the same 50 ms lock the fall ISR uses: contact bounce on RELEASE
    // otherwise registers as a fresh press+release pair. Bench 2026-07-27: a
    // bouncy long-press release fired OFF→Mode1→Mode2→Mode3 chains, undoing
    // the operator's shutdown. The lock rejects bounce falls; the duration
    // floor below swallows any bounce rise that slips through.
    debounceLock = true;
    debounce.attach(callback([] { debounceLock = false; }), 50ms);
    if (durUs < 30000) return; // <30 ms is bounce, not a human press

    if (!pumpService.isRunning()) {
        queue.call(enterMode, 1);
    } else if (durUs >= 800000) {
        queue.call(enterMode, 0);
    } else {
        // Short press toggles between the two remaining running modes
        // (1 <-> 3). Mode 2 retired 2026-07-29: the micropump was removed
        // from the hardware when the circuit went single-pump, so its
        // calibration tables reference a pump that no longer exists. OFF
        // stays long-press only.
        int next = ((int)pumpMode == 1) ? 3 : 1;
        queue.call(enterMode, next);
    }
}

// ── Main ───────────────────────────────────────────────────────────────────────
int main()
{
    // TFT screen 
    // MOSI=D38, MISO=D3, SCK=D39, CS=D5, DC=D65, RST=D2
    Screen screen(D38, D3, D39, D5, D65, D2);
    screen.showStartup();

    // ── Model selection (BPM knob to cycle, button to confirm) ─────────────────
    g_activeModel = selectModel(screen);
    const ModelProfile& profile = MODEL_PROFILES[g_activeModel];
    screen.showModelConfirmed(profile.name);
    screen.drawVitalsLayout();

    SerialManager::getInstance().init(USBTX, USBRX, 115200);
    SerialManager::getInstance().print("\r\n=== GRI Board ready ===\r\n");
    SerialManager::getInstance().print(
        "  Model : %s\r\n", profile.name);
    SerialManager::getInstance().print(
        "  Pump  : D6 (MOSFET gate)  |  Heater : D1 (relay)\r\n");
    SerialManager::getInstance().print(
        "  Flow  : D4 (SEN-HZ06K)   |  FLUID(control/display): A4  ELEMENT(safety-only): A5\r\n");
    SerialManager::getInstance().print(
        "  Pots  : A0=BPM A1=Sys A2=Dia A3=Temp\r\n");
    SerialManager::getInstance().print("========================\r\n\r\n");

    // ── TempService callbacks ──────────────────────────────────────────────────
    tempService.set_on_new_pair([](float t0, float t1)
    {
        // Store individual readings for serial logging
        g_temp0 = t0;
        g_temp1 = t1;

        // NTC ROLES CORRECTED 2026-09-02 (bench-verified 2026-09-01 with a
        // probe-in-cold-water control test): A4 (t0) is genuinely in
        // contact with the circulating fluid — sole control/display probe
        // for every model. A5 (t1) is mounted ON the thermoblock as a
        // dedicated element-overtemperature sensor and must NEVER feed
        // temperature control — safety-only, kept as a background
        // comparison signal during bench testing while pre-production.
        // (Previously swapped: A4 was fed to updateElementTemp() and A5 to
        // updateTemperature(), which meant the TFT/control loop was
        // actually tracking the element, not the fluid, and the safety
        // latch was watching the fluid probe instead of the element.) The
        // per-model ntc1OnlyControl flag in ModelProfiles is obsolete under
        // this architecture (kept in the struct for now, ignored here).
        heaterService.updateTemperature(t0);
        heaterService.updateElementTemp(t1);
    });

    tempService.set_on_error([](const char* msg)
    {
        SerialManager::getInstance().print("[TempService] ERROR: %s\r\n", msg);
    });

    tempService.set_period_ms(200);
    tempService.start();

    // ── Start services ─────────────────────────────────────────────────────────
    heaterService.setDutyCycle(profile.heaterFarOff, profile.heaterNearOff,
                                profile.heaterNearThreshold, 1000, profile.heaterNearOn);
    heaterService.setTarget(35.0f);
    heaterService.start();

    flow.start();

    pumpService.initialize(osPriorityNormal);
    pumpService.setCalibration(profile.sysFloor, profile.sysCeil, profile.diaFloor, profile.diaCeil);
    pumpService.setPulsatile();

    eventThread.start(callback(&queue, &EventQueue::dispatch_forever));
    userBtn.fall(&btnFallISR);
    userBtn.rise(&btnRiseISR);

    // ── Periodic serial logging setup ──────────────────────────────────────────
    Timer logTimer;
    logTimer.start();

    // ── Main loop (200 ms) ─────────────────────────────────────────────────────
    while (true)
    {
        // Read filtered potentiometers
        float pulse_val = ch_pulse.read();  // BPM
        float sys_val   = ch_sys.read();    // mmHg
        float dia_val   = ch_dia.read();    // mmHg
        float temp_set  = ch_temp.read();   // °C


        if (pulse_val < 50.0f)  pulse_val = 50.0f;
        if (pulse_val > 100.0f) pulse_val = 100.0f;
        if (sys_val   < 80.0f)  sys_val   = 80.0f;
        if (sys_val   > 160.0f) sys_val   = 160.0f;
        if (dia_val   < 50.0f)  dia_val   = 50.0f;
        if (dia_val   > 100.0f) dia_val   = 100.0f;

        // Push setpoints to services
        pumpService.setBPM((int)pulse_val);
        if (pumpMode == 3) {
            // Constant flow: map BPM pot [50,100] → duty [0.3, 0.9].
            // PURGE POSITION: knob at the very bottom (≤51) stops the main
            // pump entirely while keeping Mode 3 active. The flow gate stays
            // open (PumpService still counts as running), so micropump-only
            // circulation is visible on the TFT during priming — with the
            // gate keyed on the main pump, micropump flow used to read 0.0
            // in Mode 0. NOTE: with the main pump stopped, D4 mains hum can
            // contaminate the reading again until the re-crimp — a real
            // micropump flow keeps the auto-zero from engaging either way.
            float constDuty = (pulse_val <= 51.0f)
                                  ? 0.0f
                                  : 0.3f + (pulse_val - 50.0f) / 50.0f * 0.6f;
            pumpService.setConstantFlow(constDuty);
        } else {
            pumpService.setPressures(sys_val, dia_val);
        }
        // Viscosity comp uses the fluid probe (A4/g_temp0) — A5 is the
        // element sensor and would massively over-report fluid temperature.
        pumpService.setTemperature(g_temp0);
        heaterService.setTarget(temp_set);

        // Read sensors. The flow sensor is gated on pump state at the source
        // (FlowSensor::setGate): with no flow the D4 line picks up ~50 Hz
        // mains hum (measured 706 mL/min "flow" ≡ 49.9 Hz with the pump
        // idle), which the 5 ms ISR debounce can't reject because 50 Hz is
        // inside the legitimate flow band. Gating in the ISR (rather than
        // masking the display value here) means the safety interlock and the
        // screen see the same, hum-free number.
        // NOTE: while running, sustained hum still adds to the real signal
        // until the D4 crimp/ground is fixed; the median filter only rejects
        // short bursts.
        flow.setGate(pumpService.isRunning());
        float flowRate = flow.readFlowRate();

        // Feed the heater safety interlock: relay is blocked unless the pump
        // is running with established flow (also closes the old Mode 0 hole
        // where the heater kept pulsing into stagnant water).
        heaterService.setFlowStatus(flowRate, pumpService.isRunning());
        float fluidT   = g_temp0;   // A4 — circulating fluid (control probe)
        float elementT = g_temp1;   // A5 — thermoblock surface (safety-only)

        bool heaterOn  = heaterService.isOn();
        float targetT  = heaterService.getTargetTemp();

        // ── Serial log every 5 seconds ─────────────────────────────────────────
        auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
                           logTimer.elapsed_time()).count();
        if (elapsed >= 5) {
            int pumpSec = (int)std::chrono::duration_cast<std::chrono::seconds>(
                              pumpTimer.elapsed_time()).count();
            char fs[10], es[10], fls[10], tgts[10];
            SerialManager::getInstance().print(
                "[Temp]   t=%ds  FLUID:%s C  ELEMENT:%s C\r\n",
                pumpSec,
                fmt_f(fs, sizeof(fs), fluidT, 2),
                fmt_f(es, sizeof(es), elementT, 2));
            char dss[8], dds[8];
            const char* modeNames[] = {"OFF", "pulsatile", "(retired)", "const-flow"};
            if (pumpMode == 3) {
                SerialManager::getInstance().print(
                    "[Pump]   BPM:%d  ConstDuty:%s  Mode:3(const-flow)\r\n",
                    (int)pulse_val,
                    fmt_f(dss, sizeof(dss), pumpService.getConstantDuty(), 3));
            } else {
                SerialManager::getInstance().print(
                    "[Pump]   BPM:%d  Sys:%d mmHg (duty %s)  Dia:%d mmHg (duty %s)  Mode:%d(%s)\r\n",
                    (int)pulse_val, (int)sys_val,
                    fmt_f(dss, sizeof(dss), pumpService.getDutySys(), 3),
                    (int)dia_val,
                    fmt_f(dds, sizeof(dds), pumpService.getDutyDia(), 3),
                    (int)pumpMode,
                    modeNames[pumpMode < 4 ? pumpMode : 0]);
            }
            SerialManager::getInstance().print(
                "[Flow]   %s mL/min\r\n",
                fmt_f(fls, sizeof(fls), flowRate, 2));
            SerialManager::getInstance().print(
                "[Heat]   Target:%s C  State:%s\r\n",
                fmt_f(tgts, sizeof(tgts), targetT, 1),
                heaterService.isFaulted()   ? "FAULT"
                : heaterService.isInhibited() ? "INHIBIT"
                : heaterOn                  ? "ON" : "OFF");
            logTimer.reset();
        }

        // ── Update TFT screen ──────────────────────────────────────────────────
        // currentT shown on screen is the fluid probe (A4) — the element
        // probe (A5) would mislead the operator if shown here.
        screen.updateVitals(
            pulse_val,
            sys_val,
            dia_val,
            flowRate,
            fluidT,
            targetT,
            heaterOn,
            heaterService.isFaulted(),
            (int)pumpMode);

        ThisThread::sleep_for(50ms);
    }
}
