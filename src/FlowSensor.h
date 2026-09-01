#ifndef FLOWSENSOR_H
#define FLOWSENSOR_H

#include "mbed.h"

class FlowSensor {
public:
    FlowSensor(PinName pin, float pulsesPerLitre = 4242.0f);

    void start();
    void reset();              // snap EMA and reading to zero (call when pump stops)

    // Gate the sensor on pump state. While closed (pump off) the ISR discards
    // all pulses and readFlowRate() reports 0 — the D4 line picks up ~50 Hz
    // mains hum through a bad crimp (~706 mL/min phantom flow), which
    // otherwise keeps the auto-zero from ever engaging. Opening the gate
    // resets the counters so hum accumulated while closed can't pollute the
    // first real measurement window.
    void setGate(bool open);

    float readFlowRate();      // mL/min — 3-second window, median-of-3, EMA; 0 while gated
    uint32_t readPulses();     // raw total pulse count

private:
    InterruptIn _input;
    volatile uint32_t _pulseCount;
    float _pulsesPerLitre;

    Timer    _timer;
    uint32_t _lastCount;
    float    _lastFlowRate;
    float    _emaFlow;
    float    _rateHist[3];           // recent window rates for the median filter
    volatile uint32_t _lastPulseUs;  // us_ticker timestamp of last debounce-accepted pulse
    volatile bool _gateOpen;

    void _pulseISR();
};

#endif
