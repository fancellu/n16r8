// Pin map for the Pocket-Dongle-S3 (ESP32-S3 N16R8, 0.96" LCD, microSD).
// Taken from the vendor's TFT_eSPI User_Setup.h and SD example in
// https://github.com/ronenkr/Pocket-Dongle-S3 (the LilyGO T-Dongle-S3 pins differ).
#pragma once

// 0.96" 80x160 IPS LCD, ST7735 controller, SPI. Backlight is always on.
#define LCD_SCLK 10
#define LCD_MOSI 11
#define LCD_CS   12
#define LCD_DC   13
#define LCD_RST  14
// The 80x160 panel sits inside the controller's 132x162 memory, so drawing
// has to be shifted. These offsets apply in landscape (rotation 1).
#define LCD_X_OFF 1
#define LCD_Y_OFF 26

// microSD slot, on its own SPI bus
#define SD_SCLK 17
#define SD_MISO 16
#define SD_MOSI 18
#define SD_CS   47

// BOOT button: reads LOW when pressed. Holding it while plugging in
// enters download mode; after boot it's a normal input.
#define BUTTON_PIN 0
