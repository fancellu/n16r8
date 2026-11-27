# ESP32-S3 N16R8 USB dongle

<p align="center">
  <img src="docs/image.png" alt="Pocket-Dongle-S3-0.96: a clear USB stick case, the bare board with its 0.96 inch screen, and the back of the board showing the BOOT button and microSD slot" width="420">
  <br>
  <sub>Product photo from the AliExpress listing.</sub>
</p>

Notes on a USB-stick ESP32-S3 board bought from
[AliExpress](https://www.aliexpress.com/item/1005008896509314.html). It's a **Pocket-Dongle-S3**
(also sold as "Dongle-S3-0.96"). It looks almost the same as the
[LilyGO T-Dongle-S3](https://wiki.lilygo.cc/products/t-dongle-series/t-dongle-s3/), but the
**pins are different**. Firmware made for the LilyGO board leaves this one's screen blank and
its SD slot dead.

It has a 0.96" colour LCD, a microSD slot and one button (BOOT). Unlike the LilyGO board, it has
no RGB LED.

## The device

Checked with `esptool flash-id`:

| | |
| --- | --- |
| Chip | ESP32-S3 (QFN56), revision v0.2 |
| CPU | Dual core + LP core, 240 MHz |
| Radio | Wi-Fi, Bluetooth 5 (LE) |
| Flash | 16 MB, quad SPI, 3.3 V (JEDEC manufacturer `0x20`, device `0x4018`) |
| PSRAM | 8 MB embedded (AP_3v3) |
| Crystal | 40 MHz |
| USB | Native USB-Serial/JTAG, `VID_303A` / `PID_1001` |
| MAC | `3c:0f:02:d9:6c:1c` |

So it's an **N16R8**: 16 MB flash and 8 MB PSRAM.

On Windows it shows up as **USB Serial Device (COMx)** (COM3 on this PC) and also as a
**USB JTAG/serial debug unit**. The chip's own USB port talks to the PC directly, with no
CH340 or CP210x bridge chip, so no extra driver is needed.

See also [docs/ESP32-S3-N16R8_User_Guide.pdf](docs/ESP32-S3-N16R8_User_Guide.pdf) and the
vendor schematic,
[ESP32-S3-0.96LCD.pdf](https://github.com/ronenkr/Pocket-Dongle-S3/blob/main/Schematics/ESP32-S3-0.96LCD.pdf).

### Pins

These come from the vendor's `TFT_eSPI` `User_Setup.h` and SD example in
[ronenkr/Pocket-Dongle-S3](https://github.com/ronenkr/Pocket-Dongle-S3). They're also in
[include/board.h](include/board.h).

| Part | Signal | GPIO |
| --- | --- | --- |
| LCD (ST7735, 80×160 IPS, SPI) | SCLK / MOSI / CS / DC / RST | 10 / 11 / 12 / 13 / 14 |
| | Backlight | always on, no pin |
| microSD (SPI, own bus) | SCLK / MISO / MOSI / CS | 17 / 16 / 18 / 47 |
| BOOT button | reads LOW when pressed | 0 |
| Native USB | D− / D+ | 19 / 20 (leave alone) |

**Getting the screen right:** the 80×160 panel sits inside the controller's 132×162 memory,
so drawing has to be offset. With Adafruit_ST7735, use `initR(INITR_MINI160x80_PLUGIN)`,
rotation 1, and an origin of x=1, y=26. [lib/dongle_lcd](lib/dongle_lcd/dongle_lcd.h) wraps
all of that. If you use TFT_eSPI instead, the settings are `ST7735_GREENTAB160x80`,
`TFT_INVERSION_ON` and `TFT_RGB_ORDER TFT_BGR`.

## Setup

A Python venv in `.venv/` holds the tools (esptool and PlatformIO). The versions are pinned in
[requirements.txt](requirements.txt).

```sh
python -m venv .venv
source .venv/Scripts/activate      # Git Bash
# .venv\Scripts\Activate.ps1       # PowerShell
pip install -r requirements.txt
```

To find the COM port:

```powershell
Get-PnpDevice -PresentOnly | Where-Object { $_.InstanceId -match 'VID_303A' }
```

## esptool basics

### `flash-id`: identify the chip and its flash (read-only)

```sh
esptool --port COM3 flash-id
```

What it does:

1. **Resets the chip into its ROM bootloader** by toggling DTR/RTS. That bootloader is in
   mask ROM, so it can't be erased, which is why it's very hard to brick an ESP32 by flashing it.
2. **Reads the chip details** (type, revision, features, crystal, MAC) from eFuses, which are
   one-time-programmable bits set at the factory.
3. **Uploads the "stub" flasher** into RAM (not flash) and runs it. The stub is faster and
   has more features than the ROM loader.
4. **Sends the JEDEC Read ID command (`0x9F`)** to the external SPI flash:
   - Manufacturer `0x20`: usually XMC, or Micron, which XMC clones.
   - Device `0x4018`: the `18` means 2²⁴ bytes, so **16 MB**.
5. **Hard-resets** the chip so the firmware runs again.

Nothing is written. The only side effect is a reboot. On clone boards it's a quick way to
check that the connection works and that the flash really is the size the seller claimed.

### Back up the factory firmware (do this before flashing anything)

**Already done:** the factory firmware is saved in `backup/factory_backup.bin`. Keep that file
somewhere safe.

```sh
esptool --port COM3 -b 921600 read-flash 0 ALL backup/factory_backup.bin
```

This reads all 16 MB, which takes about 3 minutes. To restore the backup later:

```sh
esptool --port COM3 write-flash 0 backup/factory_backup.bin
```

### If esptool can't connect

Some firmware turns off or takes over the native USB port, for example firmware that makes
the dongle act as a keyboard or mass-storage device. If that happens, you have to put the
chip into download mode by hand: **hold the BOOT button while plugging the dongle in**, then
let go. The COM port number may change while the chip is in download mode. After flashing,
unplug and replug the dongle so it starts normally.

## Demos

This is one PlatformIO project with one environment per demo. Each demo's source is in
`src/<name>/`. The board settings are in [platformio.ini](platformio.ini): ESP32-S3, 16 MB
flash, octal PSRAM, and `Serial` over native USB.

| Demo | What it does |
| --- | --- |
| [hello](src/hello/main.cpp) | Prints chip, flash, PSRAM and MAC info over serial, plus a heartbeat. Shows that building, flashing and the serial monitor all work. |
| [display](src/display/main.cpp) | Shows colour bars (they should read R, G, B, W from left to right), then uptime and a BOOT press counter. |
| [sdcard](src/sdcard/main.cpp) | Mounts the SD card read-only and lists every file over serial, with a summary on screen. |
| [sdtool](src/sdtool/main.cpp) | Not a demo as such: lets the PC read and write the SD card over USB. See [SD tool](#sd-tool-readwrite-the-card-over-usb). |
| [gif](src/gif/main.cpp) | Plays every `.gif` in the SD card's root folder, looping each one. BOOT skips to the next. With no card or no GIFs, it plays a demo GIF built into the firmware. Runs at 25 frames/s. |
| [sysmon](src/sysmon/main.cpp) | A mini PC dashboard: CPU, RAM, GPU, VRAM and network with rolling sparklines, fed by [tools/sysmon.py](tools/sysmon.py). See [System monitor](#system-monitor). |
| [fft](src/fft/main.cpp) | A 32-band audio spectrum of whatever the PC is playing, at 60 frames/s with peak-hold dots, fed by [tools/fft.py](tools/fft.py). See [Audio spectrum](#audio-spectrum). |

With the venv active:

```sh
pio run -e hello -t upload      # build and flash a demo (the first build downloads the toolchain, ~6 min)
pio device monitor              # serial monitor, Ctrl+C to quit
```

**Serial tip:** the board starts printing before the monitor has opened the port, so startup
messages are usually lost. In `hello` and `sdcard`, press BOOT or any key in the monitor to
print the info again.

The platform is pinned to `espressif32@7.1.3`, which uses the Arduino-ESP32 2.0.17 core
(ESP-IDF 4.4).

### SD tool: read/write the card over USB

[tools/sdtool.py](tools/sdtool.py) on the PC talks to the
[sdtool firmware](src/sdtool/main.cpp) on the dongle, so you can manage the card without
taking it out. Flash the firmware once, then:

```sh
pio run -e sdtool -t upload

python tools/sdtool.py info                     # card type and free space
python tools/sdtool.py ls                       # list the root (or: ls gifs)
python tools/sdtool.py put a.gif b.gif          # upload to the root
python tools/sdtool.py put *.gif --to gifs      # upload into a folder (created if needed)
python tools/sdtool.py get gifs/a.gif           # download
python tools/sdtool.py rm gifs/a.gif            # also: mkdir, rmdir
```

Afterwards, flash whatever demo you want to run, e.g. `pio run -e gif -t upload`.

- **Git Bash and paths:** write card paths without a leading slash (`gifs/a.gif`). Git Bash
  rewrites `/gifs` into `C:/Program Files/Git/gifs` before Python sees it. The tool spots
  this and says so. PowerShell and cmd don't have this problem.
- **Safety:** every transfer is checked with a CRC-32. Uploads go to `name.part` first and are
  renamed only when complete, so a failed upload never leaves a broken file.
- **Speed:** about 115 KB/s up and 200 KB/s down, so a 1 MB file takes about 9 s to upload.
  The limit is how the Arduino core receives USB serial data (it drops bytes if its buffer
  overflows), which is also why the PC sends 4 KB chunks and waits for acknowledgements.
- **Port:** found automatically. Use `--port COM3` to pick one.

### GIFs

- **Size:** the screen is 160×80. GIFs that size or smaller are centred; bigger ones are
  cropped, not scaled, so resize them first with [tools/fit_gif.py](tools/fit_gif.py). It
  keeps animations and also takes PNG or JPEG:

  ```sh
  python tools/fit_gif.py photo.gif               # whole image, black bars -> photo_160x80.gif
  python tools/fit_gif.py photo.gif --mode fill   # fill the screen, crop the edges
  python tools/fit_gif.py photo.gif --rotate 90   # portrait photo, dongle held on its side
  ```

  Each file is loaded into PSRAM, so up to 4 MB per GIF works.
- **From the SD card:** put `.gif` files in the card's root folder, either with a card reader
  or over USB with the [SD tool](#sd-tool-readwrite-the-card-over-usb). Then press BOOT to step
  through them. In the serial monitor, any key also skips to the next GIF and prints the frame
  rate.
- **Built-in GIF:** [tools/make_demo_gif.py](tools/make_demo_gif.py) draws
  [assets/demo.gif](assets/demo.gif). [tools/gif_to_header.py](tools/gif_to_header.py)
  turns any GIF into `src/gif/builtin_gif.h`, which gets built into the firmware:

  ```sh
  python tools/gif_to_header.py path/to/your.gif
  pio run -e gif -t upload
  ```

The vendor's own GIF example uses LVGL with TFT_eSPI. This demo uses the lighter
[AnimatedGIF](https://github.com/bitbank2/AnimatedGIF) library, drawing through
[lib/dongle_lcd](lib/dongle_lcd/dongle_lcd.h).

### System monitor

[tools/sysmon.py](tools/sysmon.py) sends the PC's stats to the
[sysmon firmware](src/sysmon/main.cpp) five times a second, and the dongle shows them with
about 20 seconds of history as sparklines. BOOT cycles through three views:

| View | Top row | Bottom row |
| --- | --- | --- |
| 1 | CPU load % | RAM used / total GB |
| 2 | GPU load % and temperature | VRAM used / total GB |
| 3 | Download rate | Upload rate (sparklines scale to the busiest moment shown) |

Values turn amber above 60% and red above 85%. GPU temperature turns amber at 54 °C and red
at 77 °C (60% and 85% of 90 °C).

```sh
pio run -e sysmon -t upload
python tools/sysmon.py              # keep it running; Ctrl+C to stop
python tools/sysmon.py --print      # show what it would send, no dongle needed
python tools/sysmon.py --rate 10    # samples per second, 1-10
```

- **Stats sources:** psutil for CPU, RAM and network. GPU stats come from NVML, so they
  need an NVIDIA card. Without one, that view shows "n/a".
- **No CPU temperature:** Windows only gives it to admin programs with a kernel driver
  (e.g. LibreHardwareMonitor). The firmware shows it if the daemon sends a `ct=` field.
- **The daemon holds the COM port.** Stop it before using the SD tool, the serial monitor or
  uploading firmware. If the dongle is unplugged or reflashed, the daemon reconnects by itself.
- **No data for 3 seconds:** the dongle shows "Waiting for PC".
- **Protocol:** one text line per sample, e.g.
  `S cpu=23.4 ram=18.2/63.7 gpu=7 gt=40 vram=3.1/24.0 rx=12345 tx=6789`. Unknown fields are
  ignored, so it's easy to extend.

### Audio spectrum

[tools/fft.py](tools/fft.py) captures whatever Windows is playing (WASAPI loopback, so any
app, no microphone), splits it into 32 bands from 40 Hz to 16 kHz, and sends them to the
[fft firmware](src/fft/main.cpp) 60 times a second. The dongle draws colour bars with
peak-hold dots that hang for a moment, then fall.

```sh
pio run -e fft -t upload
python tools/fft.py               # keep it running; Ctrl+C to stop
python tools/fft.py --print       # preview the bars in the terminal, no dongle needed
python tools/fft.py --list        # audio devices and their numbers
python tools/fft.py --device 12   # e.g. a microphone, to see claps and voices
```

- **BOOT** cycles the colours (by height, rainbow across the bands, plain cyan) and shows the
  frame rates for 2 seconds: drawn frames, and frames received from the PC.
- **Levels:** `--floor -60` and `--ceil -6` set the dB range from an empty bar to a full one.
  `--tilt 3` boosts the high bands by 3 dB per octave above 1 kHz (and cuts the low ones),
  because music has much less energy up there. Set it to 0 for a flat response.
- **Protocol:** each frame is 33 bytes: `0xFF`, then 32 levels from 0 to 254. Levels never
  reach 255, so the dongle can always find the start of a frame. That's about 2 KB/s, far
  below the USB serial limit.
- **Smoothness:** the dongle animates bars falling and peaks dropping by itself at 60 fps, so
  it stays smooth even if the PC is a little late. The screen's SPI clock is raised to
  40 MHz to make room for this.
- Like the system monitor, **the daemon holds the COM port** and reconnects by itself.

### Editor setup (clangd)

To stop VS Code's clangd extension flagging false errors, generate its config with the venv
active:

```sh
python tools/gen_compiledb.py
```

This writes `compile_commands.json` (compile flags for every demo) and `.clangd` (tells clangd
how to read code for this chip). Both depend on this machine, so they aren't committed. Re-run
the script after adding a demo or a library. Then run **clangd: Restart language server** in VS
Code. See [tools/gen_compiledb.py](tools/gen_compiledb.py) for how it works.

## Firmware projects for this hardware

- [ronenkr/Pocket-Dongle-S3](https://github.com/ronenkr/Pocket-Dongle-S3): vendor schematic, configured libraries, examples and factory images
- [DanielZhely/USBArmyKnife-For-Pocket-Dongle-S3](https://github.com/DanielZhely/USBArmyKnife-For-Pocket-Dongle-S3)
- [poorDevMan/ESP32_S3_Typer](https://github.com/poorDevMan/ESP32_S3_Typer): a small Arduino USB-keyboard project, and where the screen offsets in this project came from
