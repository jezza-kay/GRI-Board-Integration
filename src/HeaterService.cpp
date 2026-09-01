#include "globals.h"
#include "fmt_utils.h"

static inline uint32_t nowMs() { return (uint32_t)Kernel::get_ms_count(); }

HeaterService::HeaterService(PinName heaterPin, int on_ms, int off_ms,
                             int near_off_ms, float near_threshold_c, int near_on_ms)
    : _heater(heaterPin),
      _running(false), _relayOn(false),
      _target(30.0f),  _current(0.0f),
      _on_ms(on_ms), _off_ms(off_ms),
      _near_off_ms(near_off_ms),
      _near_on_ms(near_on_ms >= 0 ? near_on_ms : on_ms),
      _near_threshold_c(near_threshold_c),
      _faulted(false), _inhibited(false), _elementC(0.0f), _currentMin(0.0f),
      _minRingIdx(0), _minRingCount(0),
      _lastTempMs(0), _pumpOn(false), _flowMlMin(0.0f),
      _flowOkSinceMs(0), _flowLowSinceMs(0),
      _wdActive(false), _wdPulses(0), _wdMinTemp(0.0f),
      _lastInhibitReason(nullptr)
{
    _heater = 0;
}

void HeaterService::setTarget(float tempC)      { _target  = tempC; }

void HeaterService::updateTemperature(float t)
{
    if (t < TEMP_PLAUSIBLE_MIN_C || t > TEMP_PLAUSIBLE_MAX_C) {
        // Implausible — most likely an open/short NTC. Don't refresh the
        // freshness timestamp; the stale-temperature inhibit takes over.
        return;
    }
    // Rolling ~20 s minimum for FAR-phase control (see header).
    _minRing[_minRingIdx] = t;
    _minRingIdx = (_minRingIdx + 1) % FMIN_WINDOW_N;
    if (_minRingCount < FMIN_WINDOW_N) _minRingCount++;
    float mn = _minRing[0];
    for (int i = 1; i < _minRingCount; ++i)
        if (_minRing[i] < mn) mn = _minRing[i];
    _currentMin = mn;
    _current    = t;
    _lastTempMs = nowMs();
}

void HeaterService::updateElementTemp(float t)
{
    if (t < ELEMENT_SANE_MIN_C || t > ELEMENT_SANE_MAX_C) return; // broken probe
    _elementC = t;
    if (t >= ELEMENT_MAX_C && !_faulted) {
        relayOff();
        latchFault("thermoblock overtemperature");
    }
}

void HeaterService::setFlowStatus(float mlMin, bool pumpRunning)
{
    _pumpOn    = pumpRunning;
    _flowMlMin = mlMin;

    const uint32_t now = nowMs();
    if (!pumpRunning) {
        _flowOkSinceMs  = 0;
        _flowLowSinceMs = 0;
    } else if (mlMin >= FLOW_MIN_MLMIN) {
        if (_flowOkSinceMs == 0) _flowOkSinceMs = now ? now : 1;
        _flowLowSinceMs = 0;
    } else {
        if (_flowLowSinceMs == 0) _flowLowSinceMs = now ? now : 1;
        // Short dips ride through on the established-flow status; a sustained
        // loss re-arms the establishment requirement.
        if (_flowOkSinceMs != 0 && (now - _flowLowSinceMs) > FLOW_LOSS_GRACE_MS)
            _flowOkSinceMs = 0;
    }
}

void HeaterService::setDutyCycle(int off_ms, int near_off_ms, float near_threshold_c,
                                  int on_ms, int near_on_ms)
{
    _off_ms      = off_ms;
    _near_off_ms = near_off_ms;
    if (near_threshold_c >= 0.0f) {
        _near_threshold_c = near_threshold_c;
    }
    if (on_ms >= 0) {
        _on_ms = on_ms;
    }
    if (near_on_ms >= 0) {
        _near_on_ms = near_on_ms;
    }
}

void HeaterService::start()
{
    if (!_running) {
        _running = true;
        _worker.start(callback(this, &HeaterService::run));
    }
}

void HeaterService::stop()
{
    _running = false;
    relayOff();
}

void HeaterService::relayOff()
{
    _heater  = 0;
    _relayOn = false;
    leds.heaterOff();
}

void HeaterService::latchFault(const char* why)
{
    _faulted = true;
    relayOff();
    SerialManager::getInstance().print(
        "[Heater] !! SAFETY FAULT LATCHED: %s — heater disabled until long-press OFF\r\n", why);
}

void HeaterService::clearFault()
{
    _wdActive = false;
    if (_faulted) {
        _faulted = false;
        SerialManager::getInstance().print("[Heater] Safety fault cleared\r\n");
    }
}

const char* HeaterService::inhibitReason() const
{
    const uint32_t now = nowMs();
    if (_lastTempMs == 0 || (now - _lastTempMs) > TEMP_STALE_MS)
        return "no valid temperature reading";
    if (!_pumpOn)
        return "pump not running";
    if (_flowOkSinceMs == 0 || (now - _flowOkSinceMs) < FLOW_ESTABLISH_MS)
        return "no established flow";
    return nullptr;
}

void HeaterService::run()
{
    while (_running) {
        // ── Safety gate — evaluated before every relay decision ───────────
        const char* why = _faulted ? "fault latched" : inhibitReason();
        if (why) {
            relayOff();
            _wdActive  = false;
            _inhibited = true;
            if (why != _lastInhibitReason) { // log transitions only, not every loop
                SerialManager::getInstance().print("[Heater] inhibited: %s\r\n", why);
                _lastInhibitReason = why;
            }
            ThisThread::sleep_for(500);
            continue;
        }
        if (_lastInhibitReason != nullptr) {
            SerialManager::getInstance().print("[Heater] inhibit cleared — heating allowed\r\n");
            _lastInhibitReason = nullptr;
        }
        _inhibited = false;

        const float sp   = _target;
        const float raw  = _current;
        const float filt = _currentMin;
        // FAR decides on the rolling-min (bulk-representative) reading so a
        // hot block-outlet slug can't fake an early setpoint; NEAR/HOLD use
        // the raw reading for the crisp landing tuned on this model.
        const bool  farPhase = (sp - filt) > _near_threshold_c;
        const float cur = farPhase ? filt : raw;
        const float err = sp - cur;

        if (err > 0.0f) {
            // ── HEATING — switch to longer gap within near_threshold_c of setpoint
            const bool near  = (err <= _near_threshold_c);
            const int  gap   = near ? _near_off_ms : _off_ms;
            const int  pulse = near ? _near_on_ms  : _on_ms;

            _heater  = 1;
            _relayOn = true;
            leds.heaterOn();
            { char ss[10], cs[10];
              SerialManager::getInstance().print(
                "[Heater] SP:%s C  T:%s C  [ON%s]\r\n",
                fmt_f(ss,sizeof(ss),sp,1), fmt_f(cs,sizeof(cs),cur,1),
                near ? "/NEAR" : ""); }

            ThisThread::sleep_for(pulse);

            relayOff();
            SerialManager::getInstance().print("[Heater] [OFF gap]\r\n");

            // ── No-rise watchdog (FAR zone only — NEAR/HOLD plateau by design).
            // Catches a detached control probe, a dry element, or lost thermal
            // coupling: pulses keep firing but the control temperature never
            // moves, which with a mispositioned NTC would otherwise heat
            // forever.
            // Watchdog runs on the FILTERED reading — a transient outlet slug
            // must not count as heating progress.
            if (!near) {
                if (!_wdActive) {
                    _wdActive  = true;
                    _wdMinTemp = filt;
                    _wdPulses  = 0;
                }
                if (_currentMin >= _wdMinTemp + WD_MIN_RISE_C) {
                    _wdMinTemp = _currentMin;   // progress — restart the window
                    _wdPulses  = 0;
                } else {
                    if (_currentMin < _wdMinTemp) _wdMinTemp = _currentMin; // track the trough
                    if (++_wdPulses >= WD_MAX_PULSES) {
                        latchFault("no temperature rise after repeated heat pulses");
                        continue;
                    }
                }
            } else {
                _wdActive = false;
            }

            ThisThread::sleep_for(gap);

        } else {
            // ── SATISFIED — relay off ─────────────────────────────────────────
            relayOff();
            _wdActive = false;
            { char ss[10], cs[10];
              SerialManager::getInstance().print(
                "[Heater] SP:%s C  T:%s C  [HOLD]\r\n",
                fmt_f(ss,sizeof(ss),sp,1), fmt_f(cs,sizeof(cs),cur,1)); }

            ThisThread::sleep_for(1000);
        }
    }
}
