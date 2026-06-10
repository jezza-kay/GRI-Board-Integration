#include "LedControl.h"

LedControl::LedControl(PinName ledHeater, PinName ledPump)
    : _ledHeater(ledHeater), _ledPump(ledPump) {
    _ledHeater = 0;
    _ledPump = 0;
}

void LedControl::heaterOn() { _ledHeater = 1; }
void LedControl::heaterOff() { _ledHeater = 0; }
void LedControl::pumpOn() { _ledPump = 1; }
void LedControl::pumpOff() { _ledPump = 0; }
