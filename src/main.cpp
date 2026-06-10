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
        pin.read();                      // dummy read — settles ADC mux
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
AnalogChannel ch_pulse(pot_pulse, 130.0f,  40.0f); // BPM
AnalogChannel ch_sys  (pot_sys,   140.0f,  80.0f); // mmHg systolic
AnalogChannel ch_dia  (pot_dia,   100.0f,  50.0f); // mmHg diastolic
AnalogChannel ch_temp (pot_temp,   50.0f,  20.0f); // °C setpoint

// ── Button + event queue ───────────────────────────────────────────────────────
InterruptIn userBtn(BUTTON1);
EventQueue  queue;
Thread      eventThread;
Ticker      debounce;
volatile bool debounceLock = false;

void togglePumpHandler()
{
    if (pumpService.isRunning()) {
        pumpService.stop();
        pumpEnabled = false;
        running     = false;
        pumpMode    = 0;
    } else {
        pumpService.start();
        pumpEnabled = true;
        running     = true;
        pumpMode    = 1;
    }
}

void togglePumpISR()
{
    if (debounceLock) return;
    debounceLock = true;
    queue.call(callback(togglePumpHandler));
    debounce.attach(callback([] { debounceLock = false; }), 200ms);
}

// ── Main ───────────────────────────────────────────────────────────────────────
int main()
{
    // TFT screen 
    // MOSI=D38, MISO=D3, SCK=D39, CS=D5, DC=D65, RST=D2
    Screen screen(D38, D3, D39, D5, D65, D2);
    screen.showStartup();
    screen.drawVitalsLayout();

    SerialManager::getInstance().init(USBTX, USBRX, 115200);
    SerialManager::getInstance().print("\r\n=== GRI Board ready ===\r\n");
    SerialManager::getInstance().print(
        "  Pump  : D6 (MOSFET gate)  |  Heater : D1 (relay)\r\n");
    SerialManager::getInstance().print(
        "  Flow  : D4 (SEN-HZ06K)   |  NTC1   : A4  NTC2 : A5\r\n");
    SerialManager::getInstance().print(
        "  Pots  : A0=BPM A1=Sys A2=Dia A3=Temp\r\n");
    SerialManager::getInstance().print("========================\r\n\r\n");

    // ── TempService callbacks ──────────────────────────────────────────────────
    tempService.set_on_new_pair([](float t0, float t1)
    {
        // Store individual readings for serial logging
        g_temp0 = t0;
        g_temp1 = t1;

        // Feed averaged temperature to HeaterService
        heaterService.updateTemperature(0.5f * (t0 + t1));
    });

    tempService.set_on_error([](const char* msg)
    {
        SerialManager::getInstance().print("[TempService] ERROR: %s\r\n", msg);
    });

    tempService.set_period_ms(200);
    tempService.start();

    // ── Start services ─────────────────────────────────────────────────────────
    heaterService.setTarget(30.0f);
    heaterService.start();

    flow.start();

    pumpService.initialize(osPriorityNormal);

    eventThread.start(callback(&queue, &EventQueue::dispatch_forever));
    userBtn.fall(&togglePumpISR);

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

        // Push setpoints to services
        pumpService.setBPM((int)pulse_val);
        heaterService.setTarget(temp_set);

        // Read sensors
        float flowRate = flow.readFlowRate();
        float t0       = g_temp0;
        float t1       = g_temp1;
        float avgTemp  = 0.5f * (t0 + t1);

        bool heaterOn  = heaterService.isOn();
        float targetT  = heaterService.getTargetTemp();

        // ── Serial log every 5 seconds ─────────────────────────────────────────
        auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
                           logTimer.elapsed_time()).count();
        if (elapsed >= 5) {
            char t0s[10], t1s[10], avgs[10], fls[10];
            SerialManager::getInstance().print(
                "[Temp]   NTC1(inlet):%s C  NTC2(outlet):%s C  Avg:%s C\r\n",
                fmt_f(t0s,sizeof(t0s),t0,2),
                fmt_f(t1s,sizeof(t1s),t1,2),
                fmt_f(avgs,sizeof(avgs),avgTemp,2));
            SerialManager::getInstance().print(
                "[Pump]   BPM:%d  running:%s\r\n",
                (int)pulse_val, running ? "YES" : "NO");
            SerialManager::getInstance().print(
                "[Flow]   %s mL/min\r\n",
                fmt_f(fls,sizeof(fls),flowRate,2));
            logTimer.reset();
        }

        // ── Update TFT screen ──────────────────────────────────────────────────
        // currentT shown on screen is the average of both NTCs
        screen.updateVitals(
            pulse_val,
            sys_val,
            dia_val,
            flowRate,
            avgTemp,
            targetT,
            heaterOn,
            running);

        ThisThread::sleep_for(50ms);
    }
}
