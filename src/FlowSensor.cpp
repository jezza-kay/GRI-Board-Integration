#include "FlowSensor.h"

FlowSensor::FlowSensor(PinName pin, float pulsesPerLitre)
    : _input(pin), _pulseCount(0), _pulsesPerLitre(pulsesPerLitre),
      _lastCount(0), _lastFlowRate(0.0f), _emaFlow(0.0f) {}

void FlowSensor::start() {
    _input.rise(callback(this, &FlowSensor::_pulseISR));
    _timer.start();
}

void FlowSensor::_pulseISR() {
    _pulseCount++;
}

uint32_t FlowSensor::readPulses() {
    return _pulseCount;
}

float FlowSensor::readFlowRate() {
    float elapsed = chrono::duration_cast<chrono::milliseconds>(
                        _timer.elapsed_time()).count() / 1000.0f;

    // 3-second window — spans multiple pump cycles so pulsatile
    // bursts average out rather than dominating a single reading
    if (elapsed >= 3.0f) {
        uint32_t diff = _pulseCount - _lastCount;
        _lastCount    = _pulseCount;
        _timer.reset();

        float raw = (diff / _pulsesPerLitre) * (60000.0f / elapsed); // mL/min

        // Light EMA (alpha=0.25) softens remaining jump between windows
        _emaFlow      = _emaFlow + 0.25f * (raw - _emaFlow);
        _lastFlowRate = _emaFlow;
    }

    // Always return last valid reading — never flash zero between windows
    return _lastFlowRate;
}
