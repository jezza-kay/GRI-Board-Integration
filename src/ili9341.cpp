#include "ili9341.h"

ILI9341::ILI9341(PinName mosi, PinName miso, PinName sck,
                 PinName cs, PinName dc, PinName rst)
    : Adafruit_GFX(ILI9341_TFTWIDTH, ILI9341_TFTHEIGHT),
      _spi(mosi, miso, sck), _cs(cs), _dc(dc), _rst(rst) {
    _spi.format(8,0);          // 8 bits per frame, mode 0
    _spi.frequency(10000000);  // 10 MHz — safe for F439ZI (APB2/16)
}

void ILI9341::setRotation(uint8_t m) {
    rotation = m % 4;  // Keep it in [0..3]

    writeCommand(0x36); // MADCTL register

    switch (rotation) {
    case 0: // Portrait
        writeData(0x48);
        _width  = ILI9341_TFTWIDTH;
        _height = ILI9341_TFTHEIGHT;
        break;

    case 1: // Landscape
        writeData(0x28);
        _width  = ILI9341_TFTHEIGHT;
        _height = ILI9341_TFTWIDTH;
        break;

    case 2: // Portrait inverted
        writeData(0x88);
        _width  = ILI9341_TFTWIDTH;
        _height = ILI9341_TFTHEIGHT;
        break;

    case 3: // Landscape inverted
        writeData(0xE8);
        _width  = ILI9341_TFTHEIGHT;
        _height = ILI9341_TFTWIDTH;
        break;
    }
}


void ILI9341::writeCommand(uint8_t cmd) {
    _cs = 0;
    _dc = 0;
    _spi.write(cmd);
    _cs = 1;
}

void ILI9341::writeData(uint8_t data) {
    _cs = 0;
    _dc = 1;
    _spi.write(data);
    _cs = 1;
}

void ILI9341::writeData16(uint16_t data) {
    writeData(data >> 8);
    writeData(data & 0xFF);
}

void ILI9341::init() {
    _rst = 0;
    ThisThread::sleep_for(20ms);
    _rst = 1;
    ThisThread::sleep_for(150ms);

    writeCommand(ILI9341_SWRESET);
    ThisThread::sleep_for(150ms);

    writeCommand(ILI9341_SLPOUT);
    ThisThread::sleep_for(120ms);

    writeCommand(ILI9341_COLMOD);
    writeData(0x55); // 16-bit color

    writeCommand(ILI9341_DISPON);
    ThisThread::sleep_for(100ms);

    // Default dimensions
    _width  = ILI9341_TFTWIDTH;
    _height = ILI9341_TFTHEIGHT;
}

void ILI9341::setAddrWindow(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1) {
    writeCommand(ILI9341_CASET);
    writeData16(x0);
    writeData16(x1);

    writeCommand(ILI9341_PASET);
    writeData16(y0);
    writeData16(y1);

    writeCommand(ILI9341_RAMWR);
}

void ILI9341::fillScreen(uint16_t color) {
    setAddrWindow(0, 0, _width - 1, _height - 1);
    _cs = 0; _dc = 1;
    for (uint32_t i = 0; i < (uint32_t)_width * _height; i++) {
        _spi.write(color >> 8);
        _spi.write(color & 0xFF);
    }
    _cs = 1;
}

void ILI9341::drawPixel(int16_t x, int16_t y, uint16_t color) {
    if ((x < 0) || (y < 0) || (x >= _width) || (y >= _height)) return;
    setAddrWindow(x, y, x, y);
    writeData16(color);
}

void ILI9341::drawChar(int16_t x, int16_t y, unsigned char c,
                       uint16_t color, uint16_t bg, uint8_t size)
{
    if (!gfxFont) {
        // Built-in font — use base class (already fast via fillRect per cell)
        Adafruit_GFX::drawChar(x, y, c, color, bg, size);
        return;
    }

    // Custom font fast path: render entire glyph bounding box in one SPI burst.
    // Replaces the slow per-pixel drawPixel loop in the base class.
    uint8_t first = gfxFont->first;
    if (c < first || c > gfxFont->last) return;

    c -= first;
    const GFXglyph* glyph  = &gfxFont->glyph[c];
    const uint8_t*  bitmap = gfxFont->bitmap;

    uint16_t bo = glyph->bitmapOffset;
    uint8_t  w  = glyph->width,  h  = glyph->height;
    int8_t   xo = glyph->xOffset, yo = glyph->yOffset;

    if (w == 0 || h == 0) {
        // Space / blank glyph — fill the advance column with bg to erase any previous character
        if (bg != color) {
            uint8_t xa = glyph->xAdvance * size;
            uint8_t ya = gfxFont->yAdvance * size;
            int16_t y0 = y - ya + (int16_t)(size * 4);
            if (y0 < 0) y0 = 0;
            setAddrWindow(x, y0, x + xa - 1, y0 + ya - 1);
            _cs = 0; _dc = 1;
            for (uint32_t n = 0; n < (uint32_t)xa * ya; n++) {
                _spi.write(bg >> 8);
                _spi.write(bg & 0xFF);
            }
            _cs = 1;
        }
        return;
    }

    if (size == 1) {
        // Single SPI burst covering the glyph bounding box only.
        // The caller is responsible for clearing the full value area with fillRect
        // before drawing a string, so no per-character advance-column clear is needed here.
        int16_t x0 = x + xo, y0 = y + yo;
        setAddrWindow(x0, y0, x0 + w - 1, y0 + h - 1);
        _cs = 0; _dc = 1;
        uint8_t bits = 0, bit = 0;
        for (uint8_t yy = 0; yy < h; yy++) {
            for (uint8_t xx = 0; xx < w; xx++) {
                if (!(bit++ & 7)) bits = bitmap[bo++];
                uint16_t px = (bits & 0x80) ? color : bg;
                _spi.write(px >> 8);
                _spi.write(px & 0xFF);
                bits <<= 1;
            }
        }
        _cs = 1;
    } else {
        // Scaled path: each glyph pixel becomes size×size block — one burst per row block
        int16_t x0 = x + (int16_t)xo * size;
        int16_t y0 = y + (int16_t)yo * size;
        uint8_t bits = 0, bit = 0;
        for (uint8_t yy = 0; yy < h; yy++) {
            for (uint8_t xx = 0; xx < w; xx++) {
                if (!(bit++ & 7)) bits = bitmap[bo++];
                uint16_t px = (bits & 0x80) ? color : bg;
                // fillRect is already fast (burst write internally via drawRect override)
                int16_t px0 = x0 + xx * size, py0 = y0 + yy * size;
                setAddrWindow(px0, py0, px0 + size - 1, py0 + size - 1);
                _cs = 0; _dc = 1;
                for (uint8_t s = 0; s < (uint8_t)(size * size); s++) {
                    _spi.write(px >> 8);
                    _spi.write(px & 0xFF);
                }
                _cs = 1;
                bits <<= 1;
            }
        }
    }
}

void ILI9341::drawStringBurst(int16_t ax, int16_t ay, int16_t aw, int16_t ah,
                               int16_t cx, int16_t baseline,
                               const char* str, uint16_t color, uint16_t bg,
                               const GFXfont* font)
{
    if (!font || !str) return;

    // Static pixel buffer — lives in BSS, not the stack.
    // Sized for the widest area we ever call with (top-box half = 132 px wide, 28 tall).
    static uint16_t buf[140 * 32];

    if (aw > 140) aw = 140;
    if (ah > 32)  ah = 32;

    // 1. Fill buffer with background colour
    const int32_t total = (int32_t)aw * ah;
    for (int32_t i = 0; i < total; i++) buf[i] = bg;

    // 2. Composite each glyph's set-bits into the buffer
    uint8_t first = font->first, last = font->last;
    int16_t px = cx;

    for (const char* p = str; *p; p++) {
        uint8_t c = (uint8_t)*p;
        if (c < first || c > last) { continue; }
        c -= first;
        const GFXglyph* glyph  = &font->glyph[c];
        const uint8_t*  bitmap = font->bitmap;

        uint16_t bo = glyph->bitmapOffset;
        uint8_t  gw = glyph->width, gh = glyph->height;
        int8_t   xo = glyph->xOffset, yo = glyph->yOffset;

        uint8_t bits = 0, bit = 0;
        for (uint8_t yy = 0; yy < gh; yy++) {
            for (uint8_t xx = 0; xx < gw; xx++) {
                if (!(bit++ & 7)) bits = bitmap[bo++];
                if (bits & 0x80) {
                    int16_t bx = px + xo + xx - ax;
                    int16_t by = baseline + yo + yy - ay;
                    if (bx >= 0 && bx < aw && by >= 0 && by < ah)
                        buf[by * aw + bx] = color;
                }
                bits <<= 1;
            }
        }
        px += glyph->xAdvance;
    }

    // 3. Blast the finished buffer to the display in one SPI transaction — no flash
    setAddrWindow(ax, ay, ax + aw - 1, ay + ah - 1);
    _cs = 0; _dc = 1;
    for (int32_t i = 0; i < total; i++) {
        _spi.write(buf[i] >> 8);
        _spi.write(buf[i] & 0xFF);
    }
    _cs = 1;
}

void ILI9341::drawRGBBitmap(int16_t x, int16_t y, const uint16_t *bitmap, int16_t w, int16_t h) {
    setAddrWindow(x, y, x + w - 1, y + h - 1);
    _cs = 0; _dc = 1;
    for (int32_t i = 0; i < (int32_t)w * h; i++) {
        _spi.write(bitmap[i] >> 8);
        _spi.write(bitmap[i] & 0xFF);
    }
    _cs = 1;
}

void ILI9341::drawRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color) {
    setAddrWindow(x, y, x+w-1, y+h-1);
    _cs = 0; _dc = 1;
    for (uint32_t i = 0; i < (uint32_t)w*h; i++) {
        _spi.write(color >> 8);
        _spi.write(color & 0xFF);
    }
    _cs = 1;
}
