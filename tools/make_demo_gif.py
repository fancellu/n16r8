"""Draw the built-in demo animation (160x80, the dongle's screen size).

    python tools/make_demo_gif.py            -> writes assets/demo.gif

A rainbow sine wave scrolls under a title while a dot rides the wave. Mostly
black background with few colours, so it compresses small.
Then embed it in the firmware with tools/gif_to_header.py.
"""
import colorsys
import math
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

W, H = 160, 80
FRAMES = 36
FRAME_MS = 40
OUT = Path(__file__).resolve().parent.parent / "assets" / "demo.gif"


def rainbow(t):
    r, g, b = colorsys.hsv_to_rgb(t % 1.0, 0.85, 1.0)
    return int(r * 255), int(g * 255), int(b * 255)


def wave_y(x, phase):
    return 48 + 18 * math.sin(x / 160 * 2 * math.pi * 1.5 + phase)


def frame(i):
    phase = -2 * math.pi * i / FRAMES
    img = Image.new("RGB", (W, H), (0, 0, 0))
    d = ImageDraw.Draw(img)

    # dim grid, like an oscilloscope
    for x in range(0, W, 20):
        d.line([(x, 16), (x, H - 1)], fill=(0, 40, 30))
    for y in range(18, H, 15):
        d.line([(0, y), (W - 1, y)], fill=(0, 40, 30))

    # title
    font = ImageFont.load_default()
    d.text((4, 2), "Pocket-Dongle-S3", font=font, fill=(255, 255, 255))

    # rainbow wave, 3 px thick
    prev = None
    for x in range(W):
        y = wave_y(x, phase)
        if prev:
            d.line([prev, (x, y)], fill=rainbow(x / W + i / FRAMES), width=3)
        prev = (x, y)

    # a white dot travelling along the wave
    bx = (i / FRAMES) * W
    by = wave_y(bx, phase)
    d.ellipse([bx - 4, by - 4, bx + 4, by + 4], fill=(255, 255, 255))
    return img.quantize(colors=32, method=Image.Quantize.MEDIANCUT)


def main():
    frames = [frame(i) for i in range(FRAMES)]
    OUT.parent.mkdir(exist_ok=True)
    frames[0].save(OUT, save_all=True, append_images=frames[1:], duration=FRAME_MS,
                   loop=0, optimize=True, disposal=1)
    print(f"wrote {OUT} ({OUT.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
