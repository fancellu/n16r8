"""Send PC stats to the dongle's sysmon firmware over USB serial.

Flash the firmware once, then leave this running:
    pio run -e sysmon -t upload
    python tools/sysmon.py              # Ctrl+C to stop
    python tools/sysmon.py --print      # just print what would be sent (no dongle needed)

Each sample is one text line, for example:
    S cpu=23.4 ram=18.2/63.7 gpu=7 gt=40 vram=3.1/24.0 rx=12345 tx=6789
RAM and VRAM are in GB, temperatures in degrees C, rx/tx in bytes per second.
A field that can't be read is left out. GPU stats need an NVIDIA card (NVML).

This holds the COM port, so stop it before using sdtool.py, the serial monitor,
or uploading firmware. If the dongle is unplugged or reflashed, it reconnects.
"""
import argparse
import sys
import time

import psutil
import serial

from sdtool import ToolError, find_port

GB = 1024 ** 3


class Gpu:
    """First NVIDIA GPU via NVML, or nothing if there isn't one."""

    def __init__(self):
        self.h = None
        try:
            import pynvml
            pynvml.nvmlInit()
            self.nv = pynvml
            self.h = pynvml.nvmlDeviceGetHandleByIndex(0)
        except Exception:
            pass

    def fields(self):
        if not self.h:
            return []
        nv = self.nv
        try:
            util = nv.nvmlDeviceGetUtilizationRates(self.h).gpu
            temp = nv.nvmlDeviceGetTemperature(self.h, nv.NVML_TEMPERATURE_GPU)
            mem = nv.nvmlDeviceGetMemoryInfo(self.h)
        except Exception:
            return []
        return [f"gpu={util}", f"gt={temp}", f"vram={mem.used / GB:.1f}/{mem.total / GB:.1f}"]


class Sampler:
    def __init__(self):
        self.gpu = Gpu()
        psutil.cpu_percent(interval=None)  # first call primes the counter
        self.net = psutil.net_io_counters()
        self.t = time.monotonic()

    def line(self):
        now = time.monotonic()
        net = psutil.net_io_counters()
        dt = max(now - self.t, 1e-3)
        rx = (net.bytes_recv - self.net.bytes_recv) / dt
        tx = (net.bytes_sent - self.net.bytes_sent) / dt
        self.net, self.t = net, now
        vm = psutil.virtual_memory()
        fields = [f"cpu={psutil.cpu_percent(interval=None):.1f}",
                  f"ram={vm.used / GB:.1f}/{vm.total / GB:.1f}"]
        fields += self.gpu.fields()
        fields += [f"rx={max(rx, 0):.0f}", f"tx={max(tx, 0):.0f}"]
        return "S " + " ".join(fields)


def run(args):
    sampler = Sampler()
    period = 1 / args.rate
    port = None
    next_at = time.monotonic()
    while True:
        try:
            if not args.print and port is None:
                name = args.port or find_port()
                port = serial.Serial(name, 115200, timeout=1, write_timeout=1)
                print(f"sending to {name} at {args.rate} Hz (Ctrl+C to stop)")
            text = sampler.line()
            if args.print:
                print(text, flush=True)
            else:
                port.write(text.encode() + b"\n")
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


def main():
    p = argparse.ArgumentParser(description="Send PC stats to the dongle's sysmon firmware.")
    p.add_argument("--port", help="serial port, e.g. COM3 (default: auto-detect)")
    p.add_argument("--rate", type=float, default=5, help="samples per second, 1-10 (default 5)")
    p.add_argument("--print", action="store_true", help="print lines instead of sending them")
    a = p.parse_args()
    a.rate = min(max(a.rate, 1), 10)
    try:
        run(a)
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    sys.exit(main())
