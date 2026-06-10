#ifndef HEATERSERVICE_H
#define HEATERSERVICE_H

#include "mbed.h"

class HeaterService {
public:
    // ── Far zone (temp < target - near_threshold_c) ────────────────────────
    //   on_ms / off_ms   : full duty cycle — heat up quickly (default 1s/3s)
    //
    // ── Near zone (target - near_threshold_c <= temp < target - hyst_c) ───
    //   near_on_ms / near_off_ms : trickle duty — minimise thermal overshoot
    //                              (default 200 ms on / 9800 ms off ≈ 2%)
    //
    // ── Satisfied (temp >= target) ─────────────────────────────────────────
    //   relay off
    HeaterService(PinName heaterPin,
                  float   hyst_c            = 0.5f,
                  int     on_ms             = 1000,
                  int     off_ms            = 3000,
                  float   near_threshold_c  = 4.0f,
                  int     near_on_ms        = 200,
                  int     near_off_ms       = 9800);

    void  start();
    void  stop();
    void  setTarget(float tempC);

    // Called by TempService callback with the averaged reading
    void  updateTemperature(float currentTemp);

    float getCurrentTemp() const { return _current; }
    float getTargetTemp()  const { return _target;  }
    bool  isRunning()      const { return _running;  }
    bool  isOn()           const { return _relayOn;  }

private:
    DigitalOut _heater;
    Thread     _worker;
    bool       _running;
    bool       _relayOn;
    float      _target;
    float      _current;
    float      _hyst_c;
    int        _on_ms;
    int        _off_ms;
    float      _near_threshold_c;
    int        _near_on_ms;
    int        _near_off_ms;

    void run();
};

#endif // HEATERSERVICE_H
