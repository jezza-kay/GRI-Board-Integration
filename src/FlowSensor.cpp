#include "FlowSensor.h"

FlowSensor::FlowSensor(PinName pin, float pulsesPerLitre)
    : _input(pin), _pulseCount(0), _pulsesPerLitre(pulsesPerLitre),
      _lastCount(0), _lastFlowRate(0.0f), _emaFlow(0.0f),
      _rateHist{0.0f, 0.0f, 0.0f}, _lastPulseUs(0), _gateOpen(false) {}

void FlowSensor::start() {
    _input.rise(callback(this, &FlowSensor::_pulseISR));
    _timer.start();
}

void FlowSensor::reset() {
    _pulseCount   = 0;
    _lastCount    = 0;
    _lastFlowRate = 0.0f;
    _emaFlow      = 0.0f;
    _rateHist[0] = _rateHist[1] = _rateHist[2] = 0.0f;
    _lastPulseUs  = 0;
    _timer.reset();
}

void FlowSensor::setGate(bool open) {
    if (open == _gateOpen) return;
    _gateOpen = open;
    // Opening: discard everything counted while closed (mains hum). Closing:
    // reset too, so the reading snaps to zero immediately instead of decaying
    // through the EMA.
    reset();
}

void FlowSensor::_pulseISR() {
    if (!_gateOpen) return;
    uint32_t now = us_ticker_read();
    // 5 ms debounce — rejects >200 Hz coupling from pump PWM (490 Hz on D6).
    // Real pulses at max expected flow (~1000 mL/min) arrive ~14 ms apart, well above this floor.
    if ((now - _lastPulseUs) >= 5000u) {
        _pulseCount++;
        _lastPulseUs = now;
    }
}

uint32_t FlowSensor::readPulses() {
    return _pulseCount;
}

float FlowSensor::readFlowRate() {
    if (!_gateOpen) return 0.0f;

    // Auto-zero: if no pulse has arrived for 6 seconds, there is no flow.
    // This fixes stale readings when the pump stops or an airlock develops —
    // _lastFlowRate would otherwise hold the last valid value indefinitely.
    // (_lastPulseUs == 0 means no pulse ever received since start/reset.)
    if (_lastPulseUs == 0 || (us_ticker_read() - _lastPulseUs) > 6000000u) {
        _emaFlow      = 0.0f;
        _lastFlowRate = 0.0f;
        _rateHist[0] = _rateHist[1] = _rateHist[2] = 0.0f;
        _lastCount    = _pulseCount;
        _timer.reset();
        return 0.0f;
    }

    float elapsed = chrono::duration_cast<chrono::milliseconds>(
                        _timer.elapsed_time()).count() / 1000.0f;

    if (elapsed >= 3.0f) {
        uint32_t diff = _pulseCount - _lastCount;
        _lastCount    = _pulseCount;
        _timer.reset();

        float raw = (diff / _pulsesPerLitre) * (60000.0f / elapsed); // mL/min

        // Median-of-3 over window rates: a single hum-corrupted window (an
        // intermittent-crimp burst adds up to ~700 mL/min for its duration)
        // cannot drag the output. Sustained hum while running still passes —
        // only the D4 re-crimp can fix that.
        _rateHist[2] = _rateHist[1];
        _rateHist[1] = _rateHist[0];
        _rateHist[0] = raw;
        float a = _rateHist[0], b = _rateHist[1], c = _rateHist[2];
        float lo  = (a < b) ? a : b;
        float hi  = (a < b) ? b : a;
        float med = (c < lo) ? lo : ((c > hi) ? hi : c);

        // Light EMA (alpha=0.25) softens remaining jump between windows
        _emaFlow      = _emaFlow + 0.25f * (med - _emaFlow);
        _lastFlowRate = _emaFlow;
    }

    return _lastFlowRate;
}
