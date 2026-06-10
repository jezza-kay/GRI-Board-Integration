// TempService.h  (fixed)
#pragma once
#include "mbed.h"
#include <atomic>
#include "NTC_Sens.h"

class TempService {
public:
    using TempCallback      = mbed::Callback<void(float)>;
    using TempPairCallback  = mbed::Callback<void(float, float)>;
    using ErrorCallback     = mbed::Callback<void(const char*)>;

    TempService(PinName analogPin0, PinName analogPin1,
                const NTC_Sens::Config& cfg);

    void start();
    void stop();
    void set_period_ms(uint32_t ms);

    void set_on_new_temp(TempCallback cb);
    void set_on_new_pair(TempPairCallback cb);
    void set_on_error(ErrorCallback cb);

private:
    void run();

    NTC_Sens          sensor0;
    NTC_Sens          sensor1;
    rtos::Thread      worker;
    std::atomic<bool> running{false};
    uint32_t          period_ms{1000};

    TempCallback      on_new_temp{nullptr};
    TempPairCallback  on_new_pair{nullptr};
    ErrorCallback     on_error{nullptr};
};
