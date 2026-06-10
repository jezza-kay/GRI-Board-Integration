#ifndef SERIAL_MANAGER_H
#define SERIAL_MANAGER_H

#include "mbed.h"

class SerialManager {
public:
    static SerialManager &getInstance();

    void init(PinName tx, PinName rx, int baud = 115200);

    // Print formatted string (printf-style)
    void print(const char *fmt, ...);

private:
    SerialManager() : serial(nullptr), tx_done(true) {}

    void tx_cb(int events);
    void send_async(const char *msg);

    UnbufferedSerial *serial;
    char tx_buffer[256];
    volatile bool tx_done;
};

#endif
