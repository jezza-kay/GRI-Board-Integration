#include "TempService.h"
#include "SerialManager.h"

TempService::TempService(PinName analogPin0, PinName analogPin1,
                         const NTC_Sens::Config& cfg)
    : sensor0(analogPin0, cfg),
      sensor1(analogPin1, cfg) { }

void TempService::start() {
    if (running.load()) return;
    running.store(true);
    worker.start(callback(this, &TempService::run));
}

void TempService::stop() {
    running.store(false);
}

void TempService::set_period_ms(uint32_t ms) {
    period_ms = (ms < 50) ? 50 : ms;
}

void TempService::set_on_new_temp(TempCallback cb)    { on_new_temp = cb; }
void TempService::set_on_new_pair(TempPairCallback cb){ on_new_pair = cb; }
void TempService::set_on_error(ErrorCallback cb)      { on_error = cb; }

void TempService::run() {
    using namespace std::chrono;

    while (running.load()) {
        float t0C = NAN, t1C = NAN;
        bool ok0 = sensor0.read_temperature_c(t0C);
        bool ok1 = sensor1.read_temperature_c(t1C);

        if (!ok0 || !ok1) {
            const char* msg =
                (!ok0 && !ok1) ? "Temp read failed: both sensors"
                : (!ok0)       ? "Temp read failed: sensor0"
                               : "Temp read failed: sensor1";

            if (on_error) on_error(msg);
        } else {
            if (on_new_pair) on_new_pair(t0C, t1C);
            if (on_new_temp) on_new_temp(t0C);
        }

        ThisThread::sleep_for(milliseconds(period_ms));
    }
}