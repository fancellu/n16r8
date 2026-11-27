// Demo 5: PC system monitor.
// tools/sysmon.py on the PC sends one line of stats about 5 times a second:
//   S cpu=23.4 ram=18.2/63.7 gpu=7 gt=40 vram=3.1/24.0 rx=12345 tx=6789
// This draws them as a dashboard with rolling sparklines. BOOT cycles through
// three views: CPU/RAM, GPU/VRAM and network.
#include <Arduino.h>
#include <math.h>
#include "board.h"
#include "dongle_lcd.h"

static const int W = 160, H = 80;
static const int TEXT_W = 56;            // left column: label and value
static const int SPARK_W = W - TEXT_W;   // one pixel per sample
static const int SPARK_H = 36;
static const unsigned long STALE_MS = 3000;

DongleLcd lcd;
GFXcanvas16 canvas(W, H);  // draw here, then send the whole frame at once (no flicker)

// ---- colours (RGB565) ----
static constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}
static const uint16_t GREY = rgb(120, 120, 120), DARK = rgb(40, 40, 40);
static const uint16_t GREEN = rgb(60, 220, 90), AMBER = rgb(255, 180, 0), RED = rgb(255, 60, 50);
static const uint16_t CYAN = rgb(0, 200, 255), MAGENTA = rgb(230, 80, 255);

// Green below 60%, amber below 85%, red above.
static uint16_t levelColour(float level) {
  return level < 0.6f ? GREEN : level < 0.85f ? AMBER : RED;
}
static uint16_t dim(uint16_t c) {  // a quarter of the brightness, for sparkline fill
  return ((c >> 2) & 0x39E7);
}

// ---- history ----
enum Metric { M_CPU, M_RAM, M_GPU, M_GPU_TEMP, M_VRAM, M_RX, M_TX, M_CPU_TEMP, M_METRICS };
float latest[M_METRICS];
float ramTotal = NAN, vramTotal = NAN;
float history[M_METRICS][SPARK_W];
int samples = 0, head = 0;  // head = slot for the next sample
unsigned long lastSampleAt = 0;
bool everReceived = false;

static float hist(Metric m, int i) {  // i = 0 oldest .. samples-1 newest
  int idx = (head - samples + i + SPARK_W) % SPARK_W;
  return history[m][idx];
}

static void pushSample() {
  for (int m = 0; m < M_METRICS; m++) history[m][head] = latest[m];
  head = (head + 1) % SPARK_W;
  if (samples < SPARK_W) samples++;
}

// ---- parsing ----
// "a" -> a, "a/b" -> a and b.
static void parsePair(const char *s, float &a, float *b) {
  char *end;
  a = strtof(s, &end);
  if (b && *end == '/') *b = strtof(end + 1, nullptr);
}

static bool parseLine(char *line) {
  char *tok = strtok(line, " ");
  if (!tok || strcmp(tok, "S") != 0) return false;
  for (int m = 0; m < M_METRICS; m++) latest[m] = NAN;  // missing field = not available
  while ((tok = strtok(nullptr, " "))) {
    char *eq = strchr(tok, '=');
    if (!eq) continue;
    *eq = 0;
    const char *k = tok, *v = eq + 1;
    if (!strcmp(k, "cpu")) parsePair(v, latest[M_CPU], nullptr);
    else if (!strcmp(k, "ram")) parsePair(v, latest[M_RAM], &ramTotal);
    else if (!strcmp(k, "gpu")) parsePair(v, latest[M_GPU], nullptr);
    else if (!strcmp(k, "gt")) parsePair(v, latest[M_GPU_TEMP], nullptr);
    else if (!strcmp(k, "vram")) parsePair(v, latest[M_VRAM], &vramTotal);
    else if (!strcmp(k, "rx")) parsePair(v, latest[M_RX], nullptr);
    else if (!strcmp(k, "tx")) parsePair(v, latest[M_TX], nullptr);
    else if (!strcmp(k, "ct")) parsePair(v, latest[M_CPU_TEMP], nullptr);
    // anything else: from a newer sysmon.py, ignore
  }
  return true;
}

// Reads whatever serial data has arrived. Returns true when a full sample was parsed.
static bool pollSerial() {
  static char buf[256];
  static size_t len = 0;
  bool got = false;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n') {
      buf[len] = 0;
      if (parseLine(buf)) {
        pushSample();
        lastSampleAt = millis();
        everReceived = true;
        got = true;
      }
      len = 0;
    } else if (c != '\r') {
      if (len < sizeof(buf) - 1) buf[len++] = c;
      else len = 0;  // overlong line: junk, drop it
    }
  }
  return got;
}

// ---- drawing ----
int view = 0;
static const int VIEWS = 3;

// Sparkline for one metric in the right-hand part of a row.
// maxValue <= 0 means "scale to the largest value shown".
static void sparkline(int y, Metric m, float maxValue, uint16_t colour) {
  int x0 = TEXT_W, top = y + 2, bottom = top + SPARK_H - 1;
  canvas.drawFastHLine(x0, bottom, SPARK_W, DARK);
  if (maxValue <= 0) {
    for (int i = 0; i < samples; i++) {
      float v = hist(m, i);
      if (!isnan(v) && v > maxValue) maxValue = v;
    }
    if (maxValue <= 0) return;
  }
  uint16_t fill = dim(colour);
  for (int i = 0; i < samples; i++) {
    float v = hist(m, i);
    if (isnan(v)) continue;
    int h = (int)lroundf(constrain(v / maxValue, 0.0f, 1.0f) * (SPARK_H - 2));
    int x = x0 + SPARK_W - samples + i;
    if (h > 0) canvas.drawFastVLine(x, bottom - h, h, fill);
    canvas.drawPixel(x, bottom - h, colour);
  }
}

// Left-hand text: small label, big value, small note underneath.
static void rowText(int y, const char *label, const String &value, uint16_t colour,
                    const String &note) {
  canvas.setTextSize(1);
  canvas.setTextColor(GREY);
  canvas.setCursor(2, y + 2);
  canvas.print(label);
  canvas.setTextSize(2);
  canvas.setTextColor(colour);
  canvas.setCursor(2, y + 12);
  canvas.print(value);
  canvas.setTextSize(1);
  canvas.setTextColor(GREY);
  canvas.setCursor(2, y + 30);
  canvas.print(note);
}

static String num(float v, int decimals) {
  return isnan(v) ? String("n/a") : String(v, decimals);
}

// Bytes/s as a short number plus a unit, e.g. "12.3" "MB/s".
static void rate(float bps, String &value, String &unit) {
  if (isnan(bps)) { value = "n/a"; unit = ""; return; }
  const char *units[] = {"B/s", "KB/s", "MB/s", "GB/s"};
  int u = 0;
  while (bps >= 1000 && u < 3) { bps /= 1024; u++; }
  value = String(bps, bps < 10 && u > 0 ? 1 : 0);
  unit = units[u];
}

static void percentRow(int y, const char *label, float pct, Metric m, uint16_t colour) {
  rowText(y, label, isnan(pct) ? String("n/a") : String((int)lroundf(pct)) + "%",
          isnan(pct) ? GREY : levelColour(pct / 100), "");
  sparkline(y, m, 100, colour);
}

static void memoryRow(int y, const char *label, float used, float total, Metric m,
                      uint16_t colour) {
  float level = (isnan(used) || isnan(total) || total <= 0) ? NAN : used / total;
  rowText(y, label, num(used, 1), isnan(level) ? GREY : levelColour(level),
          isnan(total) ? String("") : "/" + String(total, 0) + " GB");
  sparkline(y, m, isnan(total) ? 0 : total, colour);
}

static void drawView() {
  canvas.fillScreen(ST77XX_BLACK);
  canvas.drawFastHLine(0, 40, W, DARK);

  if (view == 0) {
    String label = "CPU";
    if (!isnan(latest[M_CPU_TEMP])) label += " " + String((int)lroundf(latest[M_CPU_TEMP])) + "C";
    percentRow(0, label.c_str(), latest[M_CPU], M_CPU, GREEN);
    memoryRow(40, "RAM", latest[M_RAM], ramTotal, M_RAM, CYAN);
  } else if (view == 1) {
    float t = latest[M_GPU_TEMP];
    percentRow(0, "GPU", latest[M_GPU], M_GPU, GREEN);
    if (!isnan(t)) {  // colour the temperature by how hot it is (90C = red)
      canvas.setTextSize(1);
      canvas.setTextColor(levelColour(t / 90));
      canvas.setCursor(2 + 4 * 6, 2);
      canvas.print(String((int)lroundf(t)) + "C");
    }
    memoryRow(40, "VRAM", latest[M_VRAM], vramTotal, M_VRAM, MAGENTA);
  } else {
    String value, unit;
    rate(latest[M_RX], value, unit);
    rowText(0, "DOWN", value, CYAN, unit);
    sparkline(0, M_RX, 0, CYAN);
    rate(latest[M_TX], value, unit);
    rowText(40, "UP", value, AMBER, unit);
    sparkline(40, M_TX, 0, AMBER);
  }

  // View indicator: three dots, the current one lit.
  for (int i = 0; i < VIEWS; i++)
    canvas.fillCircle(W - 14 + i * 5, 4, 1, i == view ? ST77XX_WHITE : DARK);

  bool stale = !everReceived || millis() - lastSampleAt > STALE_MS;
  if (stale) {
    canvas.fillRect(8, 24, W - 16, 32, ST77XX_BLACK);
    canvas.drawRect(8, 24, W - 16, 32, AMBER);
    canvas.setTextSize(1);
    canvas.setTextColor(AMBER);
    canvas.setCursor(38, 30);
    canvas.print("Waiting for PC");
    canvas.setTextColor(GREY);
    canvas.setCursor(26, 42);
    canvas.print("run tools/sysmon.py");
  }

  lcd.drawRGBBitmap(0, 0, canvas.getBuffer(), W, H);
}

void setup() {
  Serial.begin(115200);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  lcd.begin();
  for (int m = 0; m < M_METRICS; m++) latest[m] = NAN;
  drawView();
}

void loop() {
  bool redraw = pollSerial();

  static bool wasPressed = false;
  bool pressed = digitalRead(BUTTON_PIN) == LOW;
  if (pressed && !wasPressed) {
    view = (view + 1) % VIEWS;
    redraw = true;
  }
  wasPressed = pressed;

  // While no data is coming, redraw once a second so the "Waiting" box appears.
  static unsigned long lastDraw = 0;
  if (millis() - lastDraw >= 1000) redraw = true;

  if (redraw) {
    drawView();
    lastDraw = millis();
  }
  delay(5);
}
