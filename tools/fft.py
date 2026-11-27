"""Stream the PC's audio spectrum to the dongle's fft firmware over USB serial.

Captures whatever Windows is playing (WASAPI loopback), splits it into 32 bands
and sends them about 60 times a second.

    pio run -e fft -t upload
    python tools/fft.py               # Ctrl+C to stop
    python tools/fft.py --print       # preview the bars in the terminal, no dongle needed
    python tools/fft.py --list        # show the loopback devices; pick one with --device N

Each frame is 33 bytes: 0xFF, then 32 band levels from 0 to 254 (low to high
frequency). Levels map --floor..--ceil dB onto 0..254. --tilt boosts the high
bands (dB per octave above 1 kHz), as music has less energy up there.

This holds the COM port, so stop it before using sdtool.py, the serial monitor,
or uploading firmware. If the dongle is unplugged or reflashed, it reconnects.
"""
import argparse
import sys
import threading
import time

import numpy as np
import pyaudiowpatch as pa
import serial

from sdtool import ToolError, find_port

BANDS = 32
FFT_SIZE = 2048
LOW_HZ, HIGH_HZ = 40, 16000
SYNC = 0xFF


class Capture:
    """Keeps the latest FFT_SIZE mono samples from a loopback device."""

    def __init__(self, device=None):
        self.p = pa.PyAudio()
        info = (self.p.get_device_info_by_index(device) if device is not None
                else self.p.get_default_wasapi_loopback())
        self.name = info["name"]
        self.rate = int(info["defaultSampleRate"])
        self.channels = max(1, info["maxInputChannels"])
        self.buf = np.zeros(FFT_SIZE, np.float32)
        self.lock = threading.Lock()
        self.fed_at = 0.0
        self.stream = self.p.open(format=pa.paFloat32, channels=self.channels, rate=self.rate,
                                  input=True, input_device_index=info["index"],
                                  frames_per_buffer=512, stream_callback=self._feed)

    def _feed(self, data, frames, time_info, status):
        mono = np.frombuffer(data, np.float32).reshape(-1, self.channels).mean(axis=1)
        with self.lock:
            self.buf = np.concatenate((self.buf, mono))[-FFT_SIZE:]
            self.fed_at = time.monotonic()
        return None, pa.paContinue

    def latest(self):
        """The newest samples, or None if nothing is playing (loopback sends nothing then)."""
        with self.lock:
            if time.monotonic() - self.fed_at > 0.1:
                return None
            return self.buf.copy()


class Analyser:
    def __init__(self, rate, floor, ceil, tilt):
        self.window = np.hanning(FFT_SIZE).astype(np.float32)
        self.scale = 2 / self.window.sum()  # a full-scale sine reads 1.0 (0 dB)
        freqs = np.fft.rfftfreq(FFT_SIZE, 1 / rate)
        edges = np.geomspace(LOW_HZ, HIGH_HZ, BANDS + 1)
        self.bins = []
        for lo, hi in zip(edges[:-1], edges[1:]):
            idx = np.nonzero((freqs >= lo) & (freqs < hi))[0]
            if idx.size == 0:  # low bands are narrower than one FFT bin
                idx = np.array([np.argmin(np.abs(freqs - np.sqrt(lo * hi)))])
            self.bins.append(idx)
        centres = np.sqrt(edges[:-1] * edges[1:])
        self.tilt_db = tilt * np.log2(centres / 1000)
        self.floor, self.ceil = floor, ceil

    def levels(self, samples):
        if samples is None:
            return bytes(BANDS)
        mag = np.abs(np.fft.rfft(samples * self.window)) * self.scale
        rms = np.array([np.sqrt(np.mean(mag[i] ** 2)) for i in self.bins])
        db = 20 * np.log10(rms + 1e-9) + self.tilt_db
        level = (db - self.floor) / (self.ceil - self.floor) * 254
        return bytes(np.clip(level, 0, 254).astype(np.uint8))


def preview(levels):
    blocks = " ▁▂▃▄▅▆▇█"
    bars = "".join(blocks[v * 8 // 254] for v in levels)
    print(f"\r|{bars}|", end="", flush=True)


def run(args):
    cap = Capture(args.device)
    an = Analyser(cap.rate, args.floor, args.ceil, args.tilt)
    print(f"listening to {cap.name} ({cap.rate} Hz)")
    period = 1 / args.fps
    port = None
    next_at = time.monotonic()
    while True:
        try:
            if not args.print and port is None:
                name = args.port or find_port()
                port = serial.Serial(name, 115200, timeout=1, write_timeout=1)
                print(f"sending to {name} at {args.fps:g} fps (Ctrl+C to stop)")
            levels = an.levels(cap.latest())
            if args.print:
                preview(levels)
            else:
                port.write(bytes([SYNC]) + levels)
        except (ToolError, serial.SerialException, OSError) as e:
            if port is not None:
                print(f"lost the dongle ({e}), retrying...")
                try:
                    port.close()
                except Exception:
                    pass
                port = None
            time.sleep(2)
            next_at = time.monotonic()
            continue
        next_at += period
        delay = next_at - time.monotonic()
        if delay > 0:
            time.sleep(delay)
        else:
            next_at = time.monotonic()


def list_devices():
    p = pa.PyAudio()
    wasapi = p.get_host_api_info_by_type(pa.paWASAPI)
    loop_default = p.get_default_wasapi_loopback()["index"]
    mic_default = wasapi["defaultInputDevice"]

    def show(d, default):
        mark = "*" if d["index"] == default else " "
        print(f"{mark} {d['index']:3d}  {d['name']}  ({int(d['defaultSampleRate'])} Hz)")

    print("What the PC plays (loopback):")
    for d in p.get_loopback_device_info_generator():
        show(d, loop_default)
    print("Microphones:")
    for i in range(wasapi["deviceCount"]):
        d = p.get_device_info_by_host_api_device_index(wasapi["index"], i)
        if d["maxInputChannels"] > 0 and not d.get("isLoopbackDevice"):
            show(d, mic_default)
    print("* = Windows default. Use --device N to pick one.")


def main():
    p = argparse.ArgumentParser(description="Stream the PC's audio spectrum to the dongle.")
    p.add_argument("--port", help="serial port, e.g. COM3 (default: auto-detect)")
    p.add_argument("--fps", type=float, default=60, help="frames per second (default 60)")
    p.add_argument("--floor", type=float, default=-60, help="dB shown as an empty bar (default -60)")
    p.add_argument("--ceil", type=float, default=-6, help="dB shown as a full bar (default -6)")
    p.add_argument("--tilt", type=float, default=3,
                   help="dB per octave added above 1 kHz, removed below (default 3)")
    p.add_argument("--device", type=int, help="loopback device index (see --list)")
    p.add_argument("--list", action="store_true", help="list loopback devices and exit")
    p.add_argument("--print", action="store_true", help="preview in the terminal instead of sending")
    a = p.parse_args()
    a.fps = min(max(a.fps, 1), 120)
    try:
        if a.list:
            list_devices()
        else:
            run(a)
    except KeyboardInterrupt:
        print()


if __name__ == "__main__":
    sys.exit(main())
