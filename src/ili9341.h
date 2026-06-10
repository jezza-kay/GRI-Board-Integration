#ifndef ILI9341_H
#define ILI9341_H

#include "mbed.h"
#include "adafruit_gfx.h"

#define ILI9341_TFTWIDTH   240
#define ILI9341_TFTHEIGHT  320

// ILI9341 Commands
#define ILI9341_SWRESET 0x01
#define ILI9341_SLPOUT  0x11
#define ILI9341_DISPON  0x29
#define ILI9341_CASET   0x2A
#define ILI9341_PASET   0x2B
#define ILI9341_RAMWR   0x2C
#define ILI9341_MADCTL  0x36
#define ILI9341_COLMOD  0x3A

// Color definitions (RGB565)
#define ILI9341_BLACK   0x0000
#define ILI9341_BLUE    0x001F
#define ILI9341_RED     0xF800
#define ILI9341_GREEN   0x07E0
#define ILI9341_CYAN    0x07FF
#define ILI9341_MAGENTA 0xF81F
#define ILI9341_YELLOW  0xFFE0
#define ILI9341_WHITE   0xFFFF


/*

STM32F439ZI    →   ILI9341 TFT
---------------------------------
D11 (MOSI)     →   MOSI
D12 (MISO)     →   MISO
D13 (SCK)      →   SCK
D10 (any GPIO) →   CS
D9  (any GPIO) →   DC
D8  (any GPIO) →   RESET
3V3            →   VCC
GND            →   GND

*/
class ILI9341 : public Adafruit_GFX {
public:
    ILI9341(PinName mosi, PinName miso, PinName sck,
            PinName cs, PinName dc, PinName rst);

    void init();
    void setRotation(uint8_t m);

    // Required overrides for Adafruit_GFX
    void drawPixel(int16_t x, int16_t y, uint16_t color) override;
    void fillScreen(uint16_t color) override;

    // Fast glyph burst-write — eliminates the per-pixel drawPixel sweep for custom fonts
    void drawChar(int16_t x, int16_t y, unsigned char c, uint16_t color,
                  uint16_t bg, uint8_t size) override;

    // Optional helpers
    void drawRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);
    void drawRGBBitmap(int16_t x, int16_t y, const uint16_t *bitmap, int16_t w, int16_t h);

    // Flash-free string render: composites into a RAM buffer then blasts in one SPI burst.
    // area_* defines the pixel rect to update; cx/baseline is the string origin.
    // Max area: 140 x 32 px.
    void drawStringBurst(int16_t ax, int16_t ay, int16_t aw, int16_t ah,
                         int16_t cx, int16_t baseline,
                         const char* str, uint16_t color, uint16_t bg,
                         const GFXfont* font);

private:
    SPI _spi;
    DigitalOut _cs, _dc, _rst;

    void writeCommand(uint8_t cmd);
    void writeData(uint8_t data);
    void writeData16(uint16_t data);
    void setAddrWindow(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1);
};

#endif
