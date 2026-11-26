// Demo 2: the screen.
// Draws colour bars to check the colours are right, then a status screen with
// uptime and a counter for BOOT button presses.
#include <Arduino.h>
#include "board.h"
#include "dongle_lcd.h"

DongleLcd lcd;
unsigned presses = 0;

static void colourBars() {
  // If the bars don't read red, green, blue, white from left to right,
  // the colour order or inversion is wrong.
  const uint16_t colours[] = {ST77XX_RED, ST77XX_GREEN, ST77XX_BLUE, ST77XX_WHITE};
  for (int i = 0; i < 4; i++) lcd.fillRect(i * 40, 0, 40, 80, colours[i]);
  lcd.setTextColor(ST77XX_BLACK);
  lcd.setCursor(5, 36);
  lcd.print("R    G    B    W");
}

static void drawStatic() {
  lcd.fillScreen(ST77XX_BLACK);
  lcd.fillRect(0, 0, 160, 14, ST77XX_BLUE);
  lcd.setTextSize(1);
  lcd.setTextColor(ST77XX_WHITE);
  lcd.setCursor(4, 3);
  lcd.print("Pocket-Dongle-S3");

  lcd.setTextColor(ST77XX_CYAN);
  lcd.setCursor(4, 22);
  lcd.print("Uptime");
  lcd.setCursor(4, 48);
  lcd.print("BOOT presses");
}

static void drawValues() {
  // Printing with a background colour overwrites the old digits in place,
  // which avoids the flicker of clearing the screen each time.
  lcd.setTextSize(2);
  lcd.setTextColor(ST77XX_YELLOW, ST77XX_BLACK);
  lcd.setCursor(4, 31);
  lcd.printf("%lus   ", millis() / 1000);
  lcd.setTextColor(ST77XX_GREEN, ST77XX_BLACK);
  lcd.setCursor(4, 57);
  lcd.printf("%u   ", presses);
}

void setup() {
  Serial.begin(115200);
  pinMode(BUTTON_PIN, INPUT_PULLUP);

  lcd.begin();
  colourBars();
  delay(2500);
  drawStatic();
  drawValues();
  Serial.println("display demo running");
}

void loop() {
  static unsigned long lastDraw = 0;
  static bool wasPressed = false;

  bool pressed = digitalRead(BUTTON_PIN) == LOW;
  if (pressed && !wasPressed) {
    presses++;
    drawValues();
  }
  wasPressed = pressed;

  if (millis() - lastDraw >= 1000) {
    lastDraw = millis();
    drawValues();
  }
  delay(20);
}
