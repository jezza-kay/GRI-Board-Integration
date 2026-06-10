#ifndef LEDCONTROL_H
#define LEDCONTROL_H

#include "mbed.h"

class LedControl {
public:
    LedControl(PinName ledHeater, PinName ledPump);

    void heaterOn();
    void heaterOff();
    void pumpOn();
    void pumpOff();

private:
    DigitalOut _ledHeater;
    DigitalOut _ledPump;
};

#endif
