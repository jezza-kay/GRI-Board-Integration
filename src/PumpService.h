#ifndef PUMPSERVICE_H
#define PUMPSERVICE_H

#include "mbed.h"

// GRI Board pump driver — MOSFET gate (PwmOut), NOT Servo.
// Generates the lub-dub pulsatile waveform at the requested BPM.
// PWM runs at 20 kHz (inaudible); duty cycle controls stroke power
// so the motor holds a stable speed rather than back-EMF fading.
// Thread is started once via initialize(); start()/stop() gate the waveform.
class PumpService {
public:
    explicit PumpService(PinName gatePin);

    void initialize(osPriority_t prio = osPriorityNormal);
    void start();
    void stop();
    void setBPM(int bpm);

    bool isRunning() const { return _running; }
    int  getBPM()    const { return _bpm;     }

private:
    PwmOut        _gate;
    Thread        _worker;
    volatile bool _running;
    volatile int  _bpm;

    // Duty cycle constants
    static constexpr float DUTY_OFF  = 0.00f; // gate fully off
    static constexpr float DUTY_KICK = 1.00f; // 50 ms full-power kick-start
    static constexpr float DUTY_LUB  = 0.80f; // systolic stroke (80%)
    static constexpr float DUTY_DUB  = 0.70f; // diastolic stroke (70%)

    void run();
};

#endif // PUMPSERVICE_H
