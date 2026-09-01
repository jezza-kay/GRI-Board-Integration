#ifndef MODELPROFILES_H
#define MODELPROFILES_H

#include <cstdint>

// Selectable physical models — chosen on the startup screen, applied once at
// boot to PumpService's calibration and HeaterService's duty cycle.
enum ModelId : uint8_t {
    MODEL_ENDOVASCULAR_2D  = 0,
    MODEL_CATHPOD          = 1,
    MODEL_CIRCLE_OF_WILLIS = 2,
    MODEL_COUNT            = 3
};

struct ModelProfile
{
    const char* name;       // full name, used in serial log / confirmation screen
    const char* shortName;  // used on the mode-select cards

    // Pump duty calibration, BPM=100-anchored — see PumpService::setCalibration()
    float sysFloor, sysCeil, diaFloor, diaCeil;

    // Heater duty cycle
    int   heaterFarOff;         // FAR-zone OFF gap, ms
    int   heaterNearOff;        // NEAR-zone OFF gap, ms
    float heaterNearThreshold;  // NEAR-zone band, °C below setpoint
    int   heaterNearOn;         // NEAR-zone ON pulse width, ms

    // true  => control heater & pump viscosity comp off NTC1 alone (in-model
    //          probe); NTC2 sits in a passive/unheated reservoir and is ignored.
    // false => heater uses avg(NTC1,NTC2); pump viscosity comp uses NTC2.
    bool  ntc1OnlyControl;
};

extern const ModelProfile MODEL_PROFILES[MODEL_COUNT];

#endif // MODELPROFILES_H
