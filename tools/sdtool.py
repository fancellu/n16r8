"""Read and write the dongle's SD card from the PC over USB serial.

The dongle must be running the sdtool firmware first:
    pio run -e sdtool -t upload

Then, with the venv active:
    python tools/sdtool.py info                  card type and space
    python tools/sdtool.py ls [folder]           list a folder (default: card root)
    python tools/sdtool.py put FILE... [--to d]  upload files (default: card root)
    python tools/sdtool.py get path [LOCAL]      download a file
    python tools/sdtool.py rm path               delete a file
    python tools/sdtool.py mkdir path            make a folder
    python tools/sdtool.py rmdir path            delete an empty folder

Card paths are relative to the card root: "gifs/cat.gif" means /gifs/cat.gif.
A leading slash is fine in PowerShell and cmd, but in Git Bash leave it off:
Git Bash turns "/gifs" into "C:/Program Files/Git/gifs" before Python sees it.

The port is found automatically (Espressif USB ID 303A). Use --port COM3 to choose.
Every transfer is checked with a CRC-32.
"""
import argparse
import re
import sys
import time
import zlib
from pathlib import Path

import serial
from serial.tools import list_ports

CHUNK = 4096  # must match the firmware
WINDOW = 2    # chunks in flight; the firmware's receive buffer is CHUNK * 2


class ToolError(Exception):
    pass


def card_path(p):
    """Turn a user-typed card path into an absolute one like /gifs/cat.gif."""
    if re.match(r"^[A-Za-z]:[/\\]", p):
        raise ToolError(f"{p!r} looks like a Windows path, not a card path. In Git Bash, "
                        "write card paths without the leading slash (e.g. gifs/cat.gif).")
    return "/" + p.replace("\\", "/").strip("/")


def find_port():
    ports = [p.device for p in list_ports.comports() if p.vid == 0x303A]
    if not ports:
        raise ToolError("no Espressif device found. Is the dongle plugged in?")
    return ports[0]


class Dongle:
    def __init__(self, port):
        self.s = serial.Serial(port, 115200, timeout=5)
        time.sleep(0.1)
        self.s.reset_input_buffer()
        # Resync: a newline ends any half-sent command, then check it's the sdtool firmware.
        self.s.write(b"\n")
        time.sleep(0.1)
        self.s.reset_input_buffer()
        if self.command("ping") != "OK pong":
            raise ToolError("the dongle didn't answer. Is the sdtool firmware flashed? "
                            "(pio run -e sdtool -t upload)")

    def line(self):
        while True:
            raw = self.s.readline()
            if not raw.endswith(b"\n"):
                raise ToolError("timed out waiting for the dongle")
            text = raw.decode(errors="replace").rstrip("\r\n")
            # Skip stray log lines from the Arduino core, e.g. "[  8567][E][vfs_api.cpp:105] ..."
            if not re.match(r"^\[\s*\d+\]\[[A-Z]\]", text):
                return text

    def command(self, cmd):
        self.s.write(cmd.encode() + b"\n")
        return self.line()

    @staticmethod
    def check(reply):
        if reply.startswith("ERR"):
            raise ToolError(reply[4:] or "error")
        return reply

    # ---- operations ----
    def ls(self, path):
        self.s.write(f"ls {path}\n".encode())
        entries = []
        while True:
            reply = self.check(self.line())
            if reply.startswith("OK"):
                return entries
            kind, rest = reply.split(" ", 1)
            if kind == "D":
                entries.append((rest, None))
            else:
                size, name = rest.split(" ", 1)
                entries.append((name, int(size)))

    def put(self, local, remote):
        data = Path(local).read_bytes()
        self.check(self.command(f"put {len(data)} {remote}"))  # READY
        start = time.time()
        # Keep at most WINDOW chunks unacknowledged. The dongle's receive buffer
        # holds exactly that much; any more and it silently drops bytes.
        offsets = list(range(0, len(data), CHUNK))
        sent = acked = 0
        while acked < len(offsets):
            while sent < len(offsets) and sent - acked < WINDOW:
                off = offsets[sent]
                self.s.write(data[off:off + CHUNK])
                sent += 1
            reply = self.line()
            if reply != "A":
                self.check(reply)
                raise ToolError(f"unexpected reply: {reply}")
            acked += 1
            progress(min(acked * CHUNK, len(data)), len(data), start)
        reply = self.check(self.line())
        want = f"OK {zlib.crc32(data):08x}"
        if reply != want:
            raise ToolError(f"checksum mismatch (dongle said {reply!r}, expected {want!r})")
        return len(data), time.time() - start

    def get(self, remote, local):
        reply = self.check(self.command(f"get {remote}"))
        size = int(reply.split()[1])
        start = time.time()
        data = bytearray()
        while len(data) < size:
            chunk = self.s.read(min(CHUNK, size - len(data)))
            if not chunk:
                raise ToolError("timed out during download")
            data += chunk
            progress(len(data), size, start)
        reply = self.check(self.line())
        if reply != f"OK {zlib.crc32(data):08x}":
            raise ToolError("checksum mismatch, download corrupted")
        Path(local).write_bytes(data)
        return size, time.time() - start


def progress(done, total, start):
    if total < 64 * 1024:
        return
    if not sys.stderr.isatty():  # don't fill logs with progress updates
        return
    rate = done / max(time.time() - start, 1e-6) / 1024
    print(f"\r  {done * 100 // total:3d}%  {rate:6.0f} KB/s", end="", file=sys.stderr, flush=True)
    if done == total:
        print("\r" + " " * 24 + "\r", end="", file=sys.stderr)


def human(n):
    for unit in ("B", "KB", "MB", "GB"):
        if n < 1024 or unit == "GB":
            return f"{n:.0f} {unit}" if unit == "B" else f"{n:.1f} {unit}"
        n /= 1024


def main():
    p = argparse.ArgumentParser(description="Read and write the dongle's SD card over USB serial.")
    p.add_argument("--port", help="serial port, e.g. COM3 (default: auto-detect)")
    sub = p.add_subparsers(dest="cmd", required=True)
    sub.add_parser("info")
    sub.add_parser("ls").add_argument("path", nargs="?", default="")
    sp = sub.add_parser("put")
    sp.add_argument("files", nargs="+")
    sp.add_argument("--to", default="", help="folder on the card (created if missing)")
    sp = sub.add_parser("get")
    sp.add_argument("path")
    sp.add_argument("local", nargs="?")
    for name in ("rm", "mkdir", "rmdir"):
        sub.add_parser(name).add_argument("path")
    a = p.parse_args()

    try:
        d = Dongle(a.port or find_port())
        if a.cmd == "info":
            kind, card, used, total = d.check(d.command("info")).split()[1:]
            print(f"{kind} card, {card} MB. Filesystem: {used} MB used of {total} MB.")
        elif a.cmd == "ls":
            entries = d.ls(card_path(a.path))
            for name, size in sorted(entries, key=lambda e: (e[1] is not None, e[0].lower())):
                print(f"{'<dir>':>10}  {name}/" if size is None else f"{human(size):>10}  {name}")
            if not entries:
                print("(empty)")
        elif a.cmd == "put":
            folder = card_path(a.to).rstrip("/")
            for f in a.files:
                remote = folder + "/" + Path(f).name
                size, secs = d.put(f, remote)
                print(f"{f} -> {remote}  ({human(size)}, {size / max(secs, 1e-6) / 1024:.0f} KB/s)")
        elif a.cmd == "get":
            remote = card_path(a.path)
            local = a.local or Path(remote).name
            size, secs = d.get(remote, local)
            print(f"{remote} -> {local}  ({human(size)}, {size / max(secs, 1e-6) / 1024:.0f} KB/s)")
        else:
            d.check(d.command(f"{a.cmd} {card_path(a.path)}"))
            print("done")
    except (ToolError, serial.SerialException, OSError) as e:
        sys.exit(f"error: {e}")


if __name__ == "__main__":
    main()
