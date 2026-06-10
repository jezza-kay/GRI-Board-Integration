#ifndef FLOWSENSOR_H
#define FLOWSENSOR_H

#include "mbed.h"

class FlowSensor {
public:
    FlowSensor(PinName pin, float pulsesPerLitre = 4242.0f);

    void start();
    float readFlowRate();    // mL/min — 3-second window + EMA, stable on pulsatile flow
    uint32_t readPulses();   // raw total pulse count

private:
    InterruptIn _input;
    volatile uint32_t _pulseCount;
    float _pulsesPerLitre;

    Timer    _timer;
    uint32_t _lastCount;
    float    _lastFlowRate;  // holds last valid reading between window updates
    float    _emaFlow;       // exponential moving average output

    void _pulseISR();
};

#endif
