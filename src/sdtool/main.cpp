// SD tool: lets the PC read and write the SD card over USB serial.
// Pair it with tools/sdtool.py on the PC, e.g.
//     python tools/sdtool.py put assets/demo.gif
//
// Protocol: the PC sends one text command per line; every command ends with a
// reply line starting "OK" or "ERR <reason>". File data travels as raw bytes.
//   ping                     -> OK pong
//   info                     -> OK <type> <card MB> <used MB> <total MB>
//   ls <dir>                 -> "D <name>" / "F <size> <name>" lines, then OK
//   put <size> <path>        -> READY, then the PC sends the bytes in 4 KB chunks
//                               and waits for "A" after each; finally OK <crc32>
//   get <path>               -> SIZE <n>, then n raw bytes, then OK <crc32>
//   rm <path>, mkdir <path>, rmdir <path> -> OK
// Uploads are written to "<path>.part" and renamed when complete, so a failed
// upload never leaves a half-written file under the real name.
#include <Arduino.h>
#include <SD.h>
#include <SPI.h>
#include "board.h"
#include "dongle_lcd.h"

static const size_t CHUNK = 4096;
static const uint32_t DATA_TIMEOUT_MS = 5000;

DongleLcd lcd;
SPIClass sdSpi(HSPI);
bool cardOk = false;
static uint8_t buf[CHUNK];

// ---- CRC-32, same as Python's zlib.crc32 ----
static uint32_t crc32Update(uint32_t crc, const uint8_t *data, size_t len) {
  crc = ~crc;
  while (len--) {
    crc ^= *data++;
    for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320 & -(crc & 1));
  }
  return ~crc;
}

// ---- screen ----
static void status(const char *line1, const String &line2 = "", uint16_t colour = ST77XX_GREEN) {
  lcd.fillRect(0, 0, 160, 14, colour);
  lcd.setTextSize(1);
  lcd.setTextColor(ST77XX_BLACK);
  lcd.setCursor(4, 3);
  lcd.print("SD tool");
  lcd.fillRect(0, 14, 160, 66, ST77XX_BLACK);
  lcd.setTextColor(ST77XX_WHITE);
  lcd.setCursor(4, 24);
  lcd.print(line1);
  lcd.setTextColor(ST77XX_CYAN);
  lcd.setCursor(4, 40);
  lcd.print(line2.length() > 26 ? "..." + line2.substring(line2.length() - 23) : line2);
}

// ---- helpers ----
static bool mountCard() {
  SD.end();
  cardOk = SD.begin(SD_CS, sdSpi, 20000000);
  return cardOk;
}

static String normalise(String path) {
  path.trim();
  if (!path.startsWith("/")) path = "/" + path;
  while (path.length() > 1 && path.endsWith("/")) path.remove(path.length() - 1);
  return path;
}

static void makeParents(const String &path) {
  for (int i = path.indexOf('/', 1); i > 0; i = path.indexOf('/', i + 1)) {
    String dir = path.substring(0, i);
    if (!SD.exists(dir)) SD.mkdir(dir);
  }
}

static bool readLine(String &line, uint32_t timeoutMs) {
  line = "";
  unsigned long start = millis();
  while (millis() - start < timeoutMs) {
    while (Serial.available()) {
      char c = Serial.read();
      if (c == '\n') return true;
      if (c != '\r') line += c;
      if (line.length() > 512) line = "";  // junk, not a command
    }
    delay(1);
  }
  return false;
}

// ---- commands ----
static void cmdInfo() {
  const char *type = "unknown";
  switch (SD.cardType()) {
    case CARD_MMC:  type = "MMC"; break;
    case CARD_SD:   type = "SDSC"; break;
    case CARD_SDHC: type = "SDHC"; break;
  }
  Serial.printf("OK %s %llu %llu %llu\n", type, SD.cardSize() >> 20, SD.usedBytes() >> 20,
                SD.totalBytes() >> 20);
}

static void cmdLs(const String &path) {
  File dir = SD.open(path);
  if (!dir || !dir.isDirectory()) {
    Serial.println("ERR not a folder");
    return;
  }
  for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
    if (f.isDirectory()) Serial.printf("D %s\n", f.name());
    else Serial.printf("F %u %s\n", (unsigned)f.size(), f.name());
    f.close();
  }
  dir.close();
  Serial.println("OK");
}

static void cmdPut(const String &args) {
  int space = args.indexOf(' ');
  long size = space > 0 ? args.substring(0, space).toInt() : -1;
  String path = space > 0 ? normalise(args.substring(space + 1)) : "";
  if (size < 0 || path.length() < 2) {
    Serial.println("ERR usage: put <size> <path>");
    return;
  }
  String part = path + ".part";
  makeParents(path);
  File f = SD.open(part, FILE_WRITE);
  if (!f) {
    Serial.println("ERR can't create file");
    return;
  }
  status("Receiving...", path, ST77XX_YELLOW);
  Serial.println("READY");

  uint32_t crc = 0;
  size_t remaining = size;
  bool ok = true;
  while (remaining) {
    size_t want = min(remaining, CHUNK);
    size_t got = Serial.readBytes(buf, want);
    if (got != want) {
      ok = false;
      break;
    }
    if (f.write(buf, got) != got) {
      ok = false;
      break;
    }
    crc = crc32Update(crc, buf, got);
    remaining -= got;
    Serial.println("A");  // ask for the next chunk
  }
  f.close();

  if (!ok) {
    SD.remove(part);
    Serial.println("ERR transfer failed (timeout or card full)");
    status("Upload FAILED", path, ST77XX_RED);
    return;
  }
  if (SD.exists(path)) SD.remove(path);
  if (!SD.rename(part, path)) {
    Serial.println("ERR rename failed");
    return;
  }
  Serial.printf("OK %08lx\n", (unsigned long)crc);
  status("Received", path);
}

static void cmdGet(const String &path) {
  File f = SD.open(path);
  if (!f || f.isDirectory()) {
    Serial.println("ERR no such file");
    return;
  }
  status("Sending...", path, ST77XX_YELLOW);
  Serial.printf("SIZE %u\n", (unsigned)f.size());
  uint32_t crc = 0;
  size_t n;
  while ((n = f.read(buf, CHUNK)) > 0) {
    // write() can send less than asked if the PC stops reading; the PC
    // notices the short or bad data from the size and CRC.
    size_t sent = 0;
    while (sent < n) {
      size_t w = Serial.write(buf + sent, n - sent);
      if (w == 0) break;
      sent += w;
    }
    if (sent < n) break;
    crc = crc32Update(crc, buf, n);
  }
  f.close();
  Serial.printf("OK %08lx\n", (unsigned long)crc);
  status("Sent", path);
}

static void handle(const String &line) {
  int space = line.indexOf(' ');
  String cmd = space < 0 ? line : line.substring(0, space);
  String args = space < 0 ? "" : line.substring(space + 1);

  if (cmd == "ping") {
    Serial.println("OK pong");
    return;
  }
  if (!cardOk && !mountCard()) {
    Serial.println("ERR no SD card");
    status("No SD card!", "Insert one and retry", ST77XX_RED);
    return;
  }
  if (cmd == "info") cmdInfo();
  else if (cmd == "ls") cmdLs(normalise(args));
  else if (cmd == "put") cmdPut(args);
  else if (cmd == "get") cmdGet(normalise(args));
  else if (cmd == "rm") Serial.println(SD.remove(normalise(args)) ? "OK" : "ERR can't remove");
  else if (cmd == "mkdir") Serial.println(SD.mkdir(normalise(args)) ? "OK" : "ERR can't create");
  else if (cmd == "rmdir") Serial.println(SD.rmdir(normalise(args)) ? "OK" : "ERR can't remove (not empty?)");
  else Serial.println("ERR unknown command");

  // A failed command may mean the card was pulled out: re-mount next time.
  if (cmd != "info" && SD.cardType() == CARD_NONE) cardOk = false;
}

void setup() {
  // Incoming bytes are dropped if this buffer fills up, which is why the PC
  // sends one chunk at a time and waits for "A".
  Serial.setRxBufferSize(CHUNK * 2);
  Serial.setTxTimeoutMs(1000);
  Serial.begin(115200);
  Serial.setTimeout(DATA_TIMEOUT_MS);
  lcd.begin();
  sdSpi.begin(SD_SCLK, SD_MISO, SD_MOSI, SD_CS);
  if (mountCard()) status("Ready", "python tools/sdtool.py");
  else status("No SD card!", "Insert one and retry", ST77XX_RED);
}

void loop() {
  String line;
  if (readLine(line, 100)) {
    line.trim();
    if (line.length()) handle(line);
  }
}
