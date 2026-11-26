// Demo 4: animated GIFs.
// Plays every .gif in the root folder of the SD card, looping each one.
// BOOT (or any key in the serial monitor) skips to the next GIF.
// With no card, or no GIFs on it, it plays the demo GIF built into the firmware.
//
// GIFs look best at 160x80 or smaller. Bigger ones are centred and cropped.
// Each GIF is loaded whole into PSRAM, so files up to a few MB are fine.
#include <Arduino.h>
#include <AnimatedGIF.h>
#include <SD.h>
#include <SPI.h>
#include <vector>
#include "board.h"
#include "builtin_gif.h"
#include "dongle_lcd.h"

static const int SCREEN_W = 160, SCREEN_H = 80;
static const size_t MAX_GIF_BYTES = 4 * 1024 * 1024;

DongleLcd lcd;
SPIClass sdSpi(HSPI);
AnimatedGIF gif;

std::vector<String> playlist;  // SD paths; empty means "use the built-in GIF"
size_t current = 0;
uint8_t *gifData = nullptr;     // GIF file loaded from SD (in PSRAM)
int offsetX = 0, offsetY = 0;   // centres the GIF on the screen
unsigned long nextFrameAt = 0;
unsigned framesShown = 0, fps = 0;

// Called by AnimatedGIF once per line of each frame. Converts the line's
// palette indices to colours and sends them to the screen.
static void drawLine(GIFDRAW *d) {
  int y = offsetY + d->iY + d->y;
  if (y < 0 || y >= SCREEN_H) return;

  uint8_t *src = d->pPixels;
  int width = d->iWidth;
  int x0 = offsetX + d->iX;

  // "Restore to background" frames: transparent pixels become the background colour.
  if (d->ucDisposalMethod == 2) {
    for (int i = 0; i < width; i++)
      if (src[i] == d->ucTransparent) src[i] = d->ucBackground;
    d->ucHasTransparency = 0;
  }

  static uint16_t line[SCREEN_W];
  lcd.startWrite();
  // Walk the line in runs, skipping transparent pixels so the previous frame
  // shows through them, and cropping anything off the edge of the screen.
  int i = 0;
  while (i < width) {
    if (d->ucHasTransparency && src[i] == d->ucTransparent) { i++; continue; }
    int start = i, n = 0;
    while (i < width && !(d->ucHasTransparency && src[i] == d->ucTransparent)) {
      int x = x0 + i;
      if (x >= 0 && x < SCREEN_W) line[n++] = d->pPalette[src[i]];
      i++;
    }
    if (n) {
      int x = max(x0 + start, 0);
      lcd.setAddrWindow(x, y, n, 1);
      lcd.writePixels(line, n);
    }
  }
  lcd.endWrite();
}

static void findGifs() {
  playlist.clear();
  sdSpi.begin(SD_SCLK, SD_MISO, SD_MOSI, SD_CS);
  if (!SD.begin(SD_CS, sdSpi, 20000000)) {
    Serial.println("No SD card, using the built-in GIF.");
    return;
  }
  File root = SD.open("/");
  for (File f = root.openNextFile(); f; f = root.openNextFile()) {
    String name = f.name();
    String lower = name;
    lower.toLowerCase();
    // Skip folders and the hidden "._name.gif" files macOS leaves on cards.
    if (!f.isDirectory() && lower.endsWith(".gif") && !name.startsWith("."))
      playlist.push_back("/" + name);
    f.close();
  }
  root.close();
  Serial.printf("Found %u GIF(s) on the SD card.\n", (unsigned)playlist.size());
  if (playlist.empty()) Serial.println("Using the built-in GIF.");
}

static void titleCard(const String &text) {
  lcd.fillScreen(ST77XX_BLACK);
  lcd.setTextSize(1);
  lcd.setTextColor(ST77XX_CYAN);
  lcd.setCursor(4, 36);
  lcd.print(text);
  delay(800);
  lcd.fillScreen(ST77XX_BLACK);
}

// Opens the GIF at playlist[current], or the built-in one. Returns false on failure.
static bool openCurrent() {
  gif.close();
  free(gifData);
  gifData = nullptr;

  if (playlist.empty()) {
    if (!gif.open((uint8_t *)builtin_gif, builtin_gif_len, drawLine)) return false;
    Serial.println("Playing: built-in demo");
  } else {
    const String &path = playlist[current];
    File f = SD.open(path);
    size_t size = f ? f.size() : 0;
    if (!f || size == 0 || size > MAX_GIF_BYTES) {
      Serial.printf("Skipping %s (missing, empty or over 4 MB)\n", path.c_str());
      return false;
    }
    gifData = (uint8_t *)ps_malloc(size);
    bool ok = gifData && f.read(gifData, size) == size;
    f.close();
    if (!ok || !gif.open(gifData, size, drawLine)) {
      Serial.printf("Couldn't load %s\n", path.c_str());
      return false;
    }
    Serial.printf("Playing %u/%u: %s (%u bytes)\n", (unsigned)current + 1,
                  (unsigned)playlist.size(), path.c_str(), (unsigned)size);
    titleCard(String(current + 1) + "/" + playlist.size() + "  " + path.substring(1));
  }

  offsetX = (SCREEN_W - gif.getCanvasWidth()) / 2;
  offsetY = (SCREEN_H - gif.getCanvasHeight()) / 2;
  lcd.fillScreen(ST77XX_BLACK);
  nextFrameAt = millis();
  return true;
}

static void next() {
  if (playlist.empty()) {  // only the built-in GIF: nothing to switch to
    Serial.println("Only the built-in GIF is available. Copy .gif files to the SD card root.");
    return;
  }
  // Try each GIF at most once, so a card full of broken files can't hang us.
  for (size_t tries = 0; tries < playlist.size(); tries++) {
    current = (current + 1) % playlist.size();
    if (openCurrent()) return;
  }
  Serial.println("No playable GIFs on the card, using the built-in GIF.");
  playlist.clear();
  openCurrent();
}

void setup() {
  Serial.begin(115200);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  lcd.begin();
  gif.begin(GIF_PALETTE_RGB565_LE);

  findGifs();
  current = playlist.size() - 1;  // so next() starts at the first one
  if (playlist.empty()) openCurrent();
  else next();
}

void loop() {
  static bool wasPressed = false;
  bool pressed = digitalRead(BUTTON_PIN) == LOW;
  bool skip = pressed && !wasPressed;
  wasPressed = pressed;
  if (Serial.available()) {
    while (Serial.available()) Serial.read();
    Serial.printf("%s, %u frames/s\n",
                  playlist.empty() ? "built-in GIF" : playlist[current].c_str(), fps);
    skip = true;
  }
  if (skip) {
    next();
    return;
  }

  // Draw the next frame when its time comes. Timing is kept here rather than
  // inside the library so the button stays responsive during long frames.
  if ((long)(millis() - nextFrameAt) >= 0) {
    int delayMs = 0;
    int result = gif.playFrame(false, &delayMs);
    if (result < 0) {  // decode error
      Serial.println("GIF decode error, skipping.");
      next();
      return;
    }
    // After the last frame the library starts again from the first, so GIFs loop.
    // Schedule from when this frame was due, not from now, so decode time
    // doesn't slow the animation. If we've fallen far behind, catch up.
    // Like web browsers, treat delays under 20 ms (including 0, which still
    // images report) as 100 ms.
    if (delayMs < 20) delayMs = 100;
    nextFrameAt += delayMs;
    if ((long)(millis() - nextFrameAt) > 200) nextFrameAt = millis();
    framesShown++;
  }

  // Once a second, note the frame rate (printed when you press a key).
  static unsigned long lastStat = 0;
  if (millis() - lastStat >= 1000) {
    lastStat = millis();
    fps = framesShown;
    framesShown = 0;
  }
  delay(1);
}
