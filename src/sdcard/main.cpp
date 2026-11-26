// Demo 3: what's on the SD card? (read-only)
// Mounts the microSD card, prints the full file tree over serial and shows a
// summary on the screen. Press BOOT, or any key in the serial monitor, to scan
// again (e.g. after swapping cards).
// Nothing is written to the card.
#include <Arduino.h>
#include <FS.h>
#include <SD.h>
#include <SPI.h>
#include "board.h"
#include "dongle_lcd.h"

DongleLcd lcd;
SPIClass sdSpi(HSPI);  // the SD slot has its own SPI bus, separate from the LCD

struct Totals {
  unsigned files = 0, dirs = 0;
  uint64_t bytes = 0;
};

static void listDir(File dir, int depth, Totals &t) {
  for (File entry = dir.openNextFile(); entry; entry = dir.openNextFile()) {
    for (int i = 0; i < depth; i++) Serial.print("  ");
    if (entry.isDirectory()) {
      t.dirs++;
      Serial.printf("%s/\n", entry.name());
      if (depth < 8) listDir(entry, depth + 1, t);
    } else {
      t.files++;
      t.bytes += entry.size();
      Serial.printf("%-40s %10llu\n", entry.name(), (unsigned long long)entry.size());
    }
    entry.close();
  }
}

static const char *cardTypeName(uint8_t type) {
  switch (type) {
    case CARD_MMC:  return "MMC";
    case CARD_SD:   return "SDSC";
    case CARD_SDHC: return "SDHC/SDXC";
    default:        return "unknown";
  }
}

static void header(uint16_t colour, const char *text) {
  lcd.fillScreen(ST77XX_BLACK);
  lcd.fillRect(0, 0, 160, 14, colour);
  lcd.setTextSize(1);
  lcd.setTextColor(ST77XX_BLACK);
  lcd.setCursor(4, 3);
  lcd.print(text);
  lcd.setTextColor(ST77XX_WHITE);
}

static void scan() {
  header(ST77XX_YELLOW, "SD card: scanning...");
  SD.end();
  if (!SD.begin(SD_CS, sdSpi, 20000000)) {
    Serial.println("\nNo SD card found (or it couldn't be mounted).");
    header(ST77XX_RED, "SD card: not found");
    lcd.setCursor(4, 24);
    lcd.print("Insert a card,");
    lcd.setCursor(4, 36);
    lcd.print("then press BOOT.");
    return;
  }

  uint8_t type = SD.cardType();
  Serial.printf("\nCard: %s, %llu MB, filesystem used %llu of %llu MB\n",
                cardTypeName(type), SD.cardSize() >> 20, SD.usedBytes() >> 20,
                SD.totalBytes() >> 20);
  Serial.println("----- file tree -----");
  Totals t;
  File root = SD.open("/");
  listDir(root, 0, t);
  root.close();
  Serial.printf("----- %u files, %u folders, %llu bytes -----\n", t.files, t.dirs,
                (unsigned long long)t.bytes);

  header(ST77XX_GREEN, "SD card");
  lcd.setCursor(4, 20);
  lcd.printf("%s  %llu MB", cardTypeName(type), SD.cardSize() >> 20);
  lcd.setCursor(4, 32);
  lcd.printf("Used %llu MB", SD.usedBytes() >> 20);
  lcd.setCursor(4, 44);
  lcd.printf("%u files, %u folders", t.files, t.dirs);
  lcd.setTextColor(ST77XX_CYAN);
  lcd.setCursor(4, 62);
  lcd.print("Full list: serial");
}

void setup() {
  Serial.begin(115200);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  lcd.begin();
  sdSpi.begin(SD_SCLK, SD_MISO, SD_MOSI, SD_CS);

  // The serial listing from this first scan is usually missed because the
  // monitor isn't connected yet. Press BOOT or any key to scan again.
  scan();
}

void loop() {
  static bool wasPressed = false;
  bool pressed = digitalRead(BUTTON_PIN) == LOW;
  if (pressed && !wasPressed) scan();
  wasPressed = pressed;

  if (Serial.available()) {
    while (Serial.available()) Serial.read();
    scan();
  }
  delay(20);
}
