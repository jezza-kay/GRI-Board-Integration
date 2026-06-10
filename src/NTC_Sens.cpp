#include "NTC_Sens.h"

static constexpr float T0_K = 273.15f + 25.0f;

NTC_Sens::NTC_Sens(PinName analog_pin)
    : NTC_Sens(analog_pin, Config{}) {}

NTC_Sens::NTC_Sens(PinName analog_pin, const Config &cfg)
    : _ain(analog_pin), _cfg(cfg)
{
    if (_cfg.smooth_n == 0)
        _cfg.smooth_n = 1;
}

float NTC_Sens::read_node_voltage()
{
    float v = _ain.read();
    v *= _cfg.v_ref_scale;
    if (v < _cfg.clip_min_v) v = _cfg.clip_min_v;
    if (v > _cfg.clip_max_v) v = _cfg.clip_max_v;
    return v;
}

float NTC_Sens::smooth_voltage_sample()
{
    float v = read_node_voltage();
    _accum_v += v;
    _accum_n++;

    if (_accum_n >= _cfg.smooth_n) {
        float out = _accum_v / static_cast<float>(_accum_n);
        _accum_v = 0.0f;
        _accum_n = 0;
        return out;
    }
    return _accum_v / static_cast<float>(_accum_n);
}

float NTC_Sens::compute_resistance(float v)
{
    const float Rser = _cfg.r_series_ohm;
    if (_cfg.topology == Topology::PULLUP)
        return Rser * (v / (1.0f - v));
    else
        return Rser * ((1.0f / v) - 1.0f);
}

bool NTC_Sens::read_temperature_c(float &t_c)
{
    float v    = smooth_voltage_sample();
    float r_ntc = compute_resistance(v);

    if (!std::isfinite(r_ntc) || r_ntc <= 0.0f)
        return false;

    float ln_ratio = std::log(r_ntc / _cfg.r25_ohm);
    float invT     = (1.0f / T0_K) + (ln_ratio / _cfg.beta_K);

    if (!std::isfinite(invT) || invT <= 0.0f)
        return false;

    t_c = kelvin_to_c(1.0f / invT);
    return std::isfinite(t_c);
}

bool NTC_Sens::read_temperature_f(float &t_f)
{
    float c;
    if (!read_temperature_c(c)) return false;
    t_f = c_to_f(c);
    return true;
}

void NTC_Sens::set_r25(float ohm)        { _cfg.r25_ohm      = ohm; }
void NTC_Sens::set_beta(float betaK)     { _cfg.beta_K       = betaK; }
void NTC_Sens::set_r_series(float ohm)   { _cfg.r_series_ohm = ohm; }
void NTC_Sens::set_topology(Topology t)  { _cfg.topology     = t; }
void NTC_Sens::set_smoothing(uint16_t n) { _cfg.smooth_n     = (n == 0) ? 1 : n; }
void NTC_Sens::set_adc_scale(float s)    { _cfg.v_ref_scale  = s; }
