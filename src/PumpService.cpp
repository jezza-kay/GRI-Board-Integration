#include "globals.h"
#include <algorithm>

PumpService::PumpService(PinName gatePin)
    : _gate(gatePin), _running(false), _bpm(60)
{
    _gate.period_us(50);   // 20 kHz — above audible range, safe for MOSFET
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
    if (bpm < 20)  bpm = 20;
    if (bpm > 120) bpm = 120;
    _bpm = bpm;
}

void PumpService::run()
{
    while (true) {
        if (_running) {
            // ── Lub-dub waveform ──────────────────────────────────────────────
            // Timings are fixed ratios of the cycle period; only BPM changes.
            const int bpm     = _bpm;
            const int cycle   = 60000 / bpm;
            const int lub     = (int)(cycle * 0.175f);  // first peak (~systole)
            const int gap_ms  = (int)(cycle * 0.093f);  // brief dip
            const int dub     = (int)(cycle * 0.140f);  // second peak (~diastole)
            const int rest    = cycle - lub - gap_ms - dub; // diastolic pause

            // 50 ms full-power kick-start, then cruise at controlled duty
            // cycle so the motor holds a stable speed and doesn't back-EMF
            // fade mid-stroke. Kick time subtracted to keep cycle accurate.
            static constexpr int KICK_MS = 50;

            // ── Lub (systolic) ────────────────────────────────────────────────
            _gate.write(DUTY_KICK); ThisThread::sleep_for(KICK_MS);
            _gate.write(DUTY_LUB);  ThisThread::sleep_for(std::max(0, lub - KICK_MS));

            // ── Gap ───────────────────────────────────────────────────────────
            _gate.write(DUTY_OFF);  ThisThread::sleep_for(gap_ms);

            // ── Dub (diastolic) ───────────────────────────────────────────────
            _gate.write(DUTY_KICK); ThisThread::sleep_for(KICK_MS);
            _gate.write(DUTY_DUB);  ThisThread::sleep_for(std::max(0, dub - KICK_MS));

            // ── Rest ──────────────────────────────────────────────────────────
            _gate.write(DUTY_OFF);  ThisThread::sleep_for(rest);
        } else {
            _gate.write(DUTY_OFF);
            ThisThread::sleep_for(50ms);
        }
    }
}
