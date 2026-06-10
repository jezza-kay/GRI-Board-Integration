#ifndef SCREEN_H
#define SCREEN_H

#include "mbed.h"
#include "ILI9341.h"

// ---------------- Color definitions ----------------
#define BLACK       0x0000
#define WHITE       0xFFFF
#define RED         0xF800
#define GREEN       0x07E0
#define BLUE        0x001F
#define CYAN        0x07FF
#define MAGENTA     0xF81F
#define YELLOW      0xFFE0
#define DARKGREY    0x7BEF
#define LIGHTGREY   0xC618

/**
 * @brief Handles all TFT screen operations for the SurgeonsLab Advanced Pump System
 */
class Screen {
public:
    /**
     * @brief Construct a new Screen object
     * 
     * @param mosi SPI MOSI pin
     * @param miso SPI MISO pin
     * @param sck  SPI SCK pin
     * @param cs   Chip Select pin
     * @param dc   Data/Command pin
     * @param rst  Reset pin
     */
    Screen(PinName mosi, PinName miso, PinName sck, PinName cs, PinName dc, PinName rst);

    /**
     * @brief Initialize and display the startup screen
     */
    void showStartup();

    /**
     * @brief Draw the static vitals layout (called once after startup)
     */
    void drawVitalsLayout();

    /**
     * @brief Update only the changing vitals (dynamic text fields)
     */
    void updateVitals(float pulse_val,
                      float sys_val,
                      float dia_val,
                      float flowRate,
                      float currentT,
                      float targetT,
                      bool heaterOn,
                      bool pumpRunning);

    // Fast LED-only update — call every loop tick for minimal relay lag
    void updateLEDs(bool heaterOn, bool pumpRunning);

private:
    ILI9341 _tft;

    // Last-rendered value cache — updateVitals skips sections that haven't changed
    int   _d_pulse, _d_sys, _d_dia;
    float _d_targetT, _d_currentT, _d_flowRate;
    bool  _d_heaterOn, _d_pumpRunning;
};

#endif // SCREEN_H
