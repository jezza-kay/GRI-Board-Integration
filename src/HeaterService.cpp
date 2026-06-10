#include "globals.h"
#include "fmt_utils.h"

HeaterService::HeaterService(PinName heaterPin,
                             float hyst_c, int on_ms, int off_ms,
                             float near_threshold_c, int near_on_ms, int near_off_ms)
    : _heater(heaterPin),
      _running(false), _relayOn(false),
      _target(30.0f),  _current(0.0f),
      _hyst_c(hyst_c), _on_ms(on_ms), _off_ms(off_ms),
      _near_threshold_c(near_threshold_c),
      _near_on_ms(near_on_ms), _near_off_ms(near_off_ms)
{
    _heater = 0;
}

void HeaterService::setTarget(float tempC)      { _target  = tempC; }
void HeaterService::updateTemperature(float t)  { _current = t;     }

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
    _heater  = 0;
    _relayOn = false;
    leds.heaterOff();
}

void HeaterService::run()
{
    while (_running) {
        const float sp  = _target;
        const float cur = _current;

        if (cur < sp - _near_threshold_c) {
            // ── FAR zone — full duty cycle, heat up quickly ───────────────────
            _heater  = 1;
            _relayOn = true;
            leds.heaterOn();
            { char ss[10], cs[10];
              SerialManager::getInstance().print(
                "[Heater] SP:%s C  T:%s C  [FAR - ON]\r\n",
                fmt_f(ss,sizeof(ss),sp,1), fmt_f(cs,sizeof(cs),cur,1)); }

            ThisThread::sleep_for(_on_ms);

            _heater  = 0;
            _relayOn = false;
            leds.heaterOff();
            SerialManager::getInstance().print("[Heater] [OFF gap]\r\n");

            ThisThread::sleep_for(_off_ms);

        } else if (cur < sp) {
            // ── NEAR zone — trickle pulses, minimise thermal overshoot ────────
            _heater  = 1;
            _relayOn = true;
            leds.heaterOn();
            { char ss[10], cs[10];
              SerialManager::getInstance().print(
                "[Heater] SP:%s C  T:%s C  [NEAR - trickle]\r\n",
                fmt_f(ss,sizeof(ss),sp,1), fmt_f(cs,sizeof(cs),cur,1)); }

            ThisThread::sleep_for(_near_on_ms);

            _heater  = 0;
            _relayOn = false;
            leds.heaterOff();

            ThisThread::sleep_for(_near_off_ms);

        } else {
            // ── SATISFIED — relay off ─────────────────────────────────────────
            _heater  = 0;
            _relayOn = false;
            leds.heaterOff();
            { char ss[10], cs[10];
              SerialManager::getInstance().print(
                "[Heater] SP:%s C  T:%s C  [HOLD]\r\n",
                fmt_f(ss,sizeof(ss),sp,1), fmt_f(cs,sizeof(cs),cur,1)); }

            ThisThread::sleep_for(1000);
        }
    }
}
