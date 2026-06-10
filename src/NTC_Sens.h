// NTC_Sens.h
#ifndef NTC_SENS_H
#define NTC_SENS_H

#include "mbed.h"
#include <cstdint>
#include <cmath>

class NTC_Sens {
public:
    enum class Topology : uint8_t { PULLUP, PULLDOWN };

    struct Config {
        float    r25_ohm      = 10000.0f;
        float    beta_K       = 3984.0f;
        float    r_series_ohm = 10000.0f;
        Topology topology     = Topology::PULLDOWN;
        uint16_t smooth_n     = 4;
        float    v_ref_scale  = 1.0f;
        float    clip_min_v   = 0.002f;
        float    clip_max_v   = 0.998f;
    };

    explicit NTC_Sens(PinName analog_pin);
    NTC_Sens(PinName analog_pin, const Config& cfg);

    bool  read_temperature_c(float& t_c);
    bool  read_temperature_f(float& t_f);

    void  set_r25(float ohm);
    void  set_beta(float betaK);
    void  set_r_series(float ohm);
    void  set_topology(Topology t);
    void  set_smoothing(uint16_t n);
    void  set_adc_scale(float s);

    float read_node_voltage();
    float compute_resistance(float v);

private:
    AnalogIn _ain;
    Config   _cfg;

    float    _accum_v = 0.0f;
    uint16_t _accum_n = 0;

    float smooth_voltage_sample();
    static float kelvin_to_c(float T_K) { return T_K - 273.15f; }
    static float c_to_f(float T_C) { return (T_C * 9.0f / 5.0f) + 32.0f; }
};

#endif
