// Small wrapper around Adafruit_ST7735 that knows this dongle's screen offsets.
#pragma once

#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include <SPI.h>
#include "board.h"

class DongleLcd : public Adafruit_ST7735 {
public:
  DongleLcd() : Adafruit_ST7735(&SPI, LCD_CS, LCD_DC, LCD_RST) {}

  // Call once from setup(). Leaves a black 160x80 landscape screen.
  void begin() {
    SPI.begin(LCD_SCLK, -1, LCD_MOSI, LCD_CS);
    initR(INITR_MINI160x80_PLUGIN);  // IPS 80x160, inverted colours
    setRotation(1);                   // landscape (use 3 to flip it 180 degrees)

    // Clear the whole controller memory, including the hidden border,
    // so no leftover noise shows at the edges.
    static const int16_t origins[4][2] = {{0, 0}, {2, 0}, {0, 52}, {2, 52}};
    for (auto &o : origins) {
      setOrigin(o[0], o[1]);
      fillScreen(ST77XX_BLACK);
    }
    setOrigin(LCD_X_OFF, LCD_Y_OFF);
    fillScreen(ST77XX_BLACK);
    setTextWrap(false);
  }

private:
  void setOrigin(int16_t x, int16_t y) { _xstart = x; _ystart = y; }
};
