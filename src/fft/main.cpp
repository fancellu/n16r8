// Demo 6: PC audio spectrum analyser.
// tools/fft.py captures what the PC is playing and sends 32 band levels about
// 60 times a second: 0xFF, then 32 bytes of 0..254 (low to high frequency).
// This draws them as colour bars with falling peak-hold dots.
// BOOT cycles the colour scheme and briefly shows the frame rates.
#include <Arduino.h>
#include "board.h"
#include "dongle_lcd.h"

static const int W = 160, H = 80;
static const int BANDS = 32, BAR_W = 4, PITCH = 5;  // 32 x 5 px = 160
static const uint8_t SYNC = 0xFF;
static const unsigned long FRAME_MS = 16;            // ~60 fps
static const unsigned long STALE_MS = 2000;
static const float FALL = 3.0f;                       // bar release, px per frame
static const unsigned long PEAK_HOLD_MS = 400;
static const float GRAVITY = 0.15f;                   // peak dot acceleration, px per frame^2

DongleLcd lcd;
GFXcanvas16 canvas(W, H);

static constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}
static const uint16_t GRID = rgb(28, 28, 28), GREY = rgb(120, 120, 120);
static const uint16_t AMBER = rgb(255, 180, 0);

// ---- colour schemes ----
enum Scheme { HEIGHT, RAINBOW, MONO, SCHEMES };
int scheme = HEIGHT;
uint16_t heightLut[H];       // colour by row: green at the bottom, yellow, red at the top
uint16_t rainbowLut[BANDS];  // colour by band

static uint16_t hsv(float h, float s, float v) {  // h 0..360
  float c = v * s, x = c * (1 - fabsf(fmodf(h / 60, 2) - 1)), m = v - c;
  float r, g, b;
  if (h < 60) r = c, g = x, b = 0;
  else if (h < 120) r = x, g = c, b = 0;
  else if (h < 180) r = 0, g = c, b = x;
  else if (h < 240) r = 0, g = x, b = c;
  else if (h < 300) r = x, g = 0, b = c;
  else r = c, g = 0, b = x;
  return rgb((r + m) * 255, (g + m) * 255, (b + m) * 255);
}

static void buildLuts() {
  for (int y = 0; y < H; y++) {
    float up = 1.0f - (float)y / (H - 1);  // 0 at the bottom, 1 at the top
    heightLut[y] = hsv(120 * (1 - up), 1, 1);  // green -> yellow -> red
  }
  for (int i = 0; i < BANDS; i++) rainbowLut[i] = hsv(300.0f * i / (BANDS - 1), 1, 1);
}

// ---- state ----
uint8_t target[BANDS];      // latest levels from the PC, 0..254
float bar[BANDS];           // displayed bar height, px
float peak[BANDS], peakVel[BANDS];
unsigned long peakAt[BANDS];
unsigned long lastFrameAt = 0;
bool everReceived = false;
unsigned rxCount = 0, drawCount = 0, rxFps = 0, drawFps = 0;
unsigned long showStatsUntil = 0;

// Byte-wise frame parser: wait for SYNC, then collect BANDS bytes.
static void pollSerial() {
  static uint8_t buf[BANDS];
  static int pos = -1;  // -1 = waiting for SYNC
  while (Serial.available()) {
    uint8_t c = Serial.read();
    if (c == SYNC) { pos = 0; continue; }  // also restarts a cut-short frame
    if (pos < 0) continue;
    buf[pos++] = c;
    if (pos == BANDS) {
      memcpy(target, buf, BANDS);
      pos = -1;
      lastFrameAt = millis();
      everReceived = true;
      rxCount++;
    }
  }
}

static void step() {
  unsigned long now = millis();
  bool stale = !everReceived || now - lastFrameAt > STALE_MS;
  if (stale) memset(target, 0, sizeof(target));
  for (int i = 0; i < BANDS; i++) {
    float h = target[i] * (float)H / 254;
    bar[i] = h > bar[i] ? h : max(h, bar[i] - FALL);  // instant attack, steady release
    if (bar[i] >= peak[i]) {
      peak[i] = bar[i];
      peakVel[i] = 0;
      peakAt[i] = now;
    } else if (now - peakAt[i] > PEAK_HOLD_MS) {
      peakVel[i] += GRAVITY;
      peak[i] = max(bar[i], peak[i] - peakVel[i]);
    }
  }
}

static void draw() {
  canvas.fillScreen(ST77XX_BLACK);
  for (int y = H - 10; y > 0; y -= 10) canvas.drawFastHLine(0, y, W, GRID);

  for (int i = 0; i < BANDS; i++) {
    int x = i * PITCH;
    int h = (int)(bar[i] + 0.5f);
    for (int y = H - h; y < H; y++) {
      uint16_t c = scheme == HEIGHT ? heightLut[y] : scheme == RAINBOW ? rainbowLut[i]
                                                                       : rgb(0, 200, 255);
      canvas.drawFastHLine(x, y, BAR_W, c);
    }
    int py = H - 1 - (int)(peak[i] + 0.5f);
    if (peak[i] >= 1 && py >= 0) canvas.drawFastHLine(x, py, BAR_W, ST77XX_WHITE);
  }

  unsigned long now = millis();
  if (now < showStatsUntil) {
    char s[24];
    snprintf(s, sizeof(s), "%ufps rx%u", drawFps, rxFps);
    canvas.fillRect(0, 0, strlen(s) * 6 + 3, 10, ST77XX_BLACK);
    canvas.setTextSize(1);
    canvas.setTextColor(ST77XX_WHITE);
    canvas.setCursor(1, 1);
    canvas.print(s);
  }
  if (!everReceived || now - lastFrameAt > STALE_MS) {
    canvas.fillRect(8, 24, W - 16, 32, ST77XX_BLACK);
    canvas.drawRect(8, 24, W - 16, 32, AMBER);
    canvas.setTextSize(1);
    canvas.setTextColor(AMBER);
    canvas.setCursor(38, 30);
    canvas.print("Waiting for PC");
    canvas.setTextColor(GREY);
    canvas.setCursor(35, 42);
    canvas.print("run tools/fft.py");
  }
  lcd.drawRGBBitmap(0, 0, canvas.getBuffer(), W, H);
  drawCount++;
}

void setup() {
  Serial.begin(115200);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  lcd.begin();
  lcd.setSPISpeed(40000000);  // a full frame in ~6 ms instead of ~13 ms at the default 16 MHz
  buildLuts();
}

void loop() {
  pollSerial();

  static bool wasPressed = false;
  bool pressed = digitalRead(BUTTON_PIN) == LOW;
  if (pressed && !wasPressed) {
    scheme = (scheme + 1) % SCHEMES;
    showStatsUntil = millis() + 2000;
  }
  wasPressed = pressed;

  static unsigned long nextFrame = 0;
  unsigned long now = millis();
  if ((long)(now - nextFrame) >= 0) {
    nextFrame += FRAME_MS;
    if ((long)(now - nextFrame) > 100) nextFrame = now;  // fell far behind: resync
    step();
    draw();
  }

  static unsigned long lastStat = 0;
  if (now - lastStat >= 1000) {
    lastStat = now;
    drawFps = drawCount;
    rxFps = rxCount;
    drawCount = rxCount = 0;
  }
  delay(1);
}
