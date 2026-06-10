#include "SerialManager.h"

SerialManager &SerialManager::getInstance() {
    static SerialManager instance;
    return instance;
}

void SerialManager::init(PinName tx, PinName rx, int baud) {
    serial = new UnbufferedSerial(tx, rx, baud);
    serial->set_blocking(true);   // block until written
}

void SerialManager::print(const char *fmt, ...) {
    if (!serial) return;

    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(tx_buffer, sizeof(tx_buffer), fmt, args);
    va_end(args);

    if (n > 0) {
        serial->write(tx_buffer, n);
    }
}
