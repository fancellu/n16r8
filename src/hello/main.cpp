// Demo 1: hello serial.
// Prints chip, flash and PSRAM info over USB serial, then a heartbeat every
// two seconds. Press the BOOT button to see it reported.
// Proves the toolchain, flashing and serial monitor all work.
#include <Arduino.h>
#include "board.h"

static void printChipInfo() {
  Serial.println();
  Serial.println("=== Pocket-Dongle-S3: hello ===");
  Serial.printf("Chip:     %s rev %d, %d cores @ %lu MHz\n", ESP.getChipModel(),
                ESP.getChipRevision(), ESP.getChipCores(), ESP.getCpuFreqMHz());
  Serial.printf("Flash:    %lu MB\n", ESP.getFlashChipSize() / (1024 * 1024));
  Serial.printf("PSRAM:    %lu KB total, %lu KB free\n", ESP.getPsramSize() / 1024,
                ESP.getFreePsram() / 1024);
  Serial.printf("Heap:     %lu KB total, %lu KB free\n", ESP.getHeapSize() / 1024,
                ESP.getFreeHeap() / 1024);
  // The MAC comes back as a 64-bit number with the first byte lowest.
  uint64_t mac = ESP.getEfuseMac();
  Serial.print("MAC:      ");
  for (int i = 0; i < 6; i++) Serial.printf(i ? ":%02X" : "%02X", (int)((mac >> (8 * i)) & 0xFF));
  Serial.println();
  Serial.printf("SDK:      %s\n", ESP.getSdkVersion());
  Serial.println();
}

void setup() {
  Serial.begin(115200);
  pinMode(BUTTON_PIN, INPUT_PULLUP);

  // This banner is usually lost: the board starts printing before the serial
  // monitor has opened the port. Press BOOT or any key to print it again.
  printChipInfo();
}

void loop() {
  static unsigned long lastBeat = 0;
  static bool wasPressed = false;

  bool pressed = digitalRead(BUTTON_PIN) == LOW;
  if (pressed && !wasPressed) {
    Serial.println("Button pressed!");
    printChipInfo();
  }
  wasPressed = pressed;

  if (Serial.available()) {
    while (Serial.available()) Serial.read();
    printChipInfo();
  }

  if (millis() - lastBeat >= 2000) {
    lastBeat = millis();
    Serial.printf("uptime %lus, free heap %lu KB, free PSRAM %lu KB"
                  "  (press BOOT or any key for chip info)\n",
                  millis() / 1000, ESP.getFreeHeap() / 1024, ESP.getFreePsram() / 1024);
  }
  delay(20);  // also debounces the button
}
