"""Resize a GIF (or any image) to the dongle's 160x80 screen, keeping animation.

    python tools/fit_gif.py photo.gif                  -> photo_160x80.gif
    python tools/fit_gif.py photo.gif --rotate 90      hold the dongle on its side
    python tools/fit_gif.py photo.gif --mode fill      fill the screen, crop the overflow
    python tools/fit_gif.py in.gif -o out.gif

Modes:
  fit   (default) the whole image is visible, with black bars where it doesn't fill.
  fill  the image covers the whole screen, and whatever sticks out is cropped.

--rotate 90 / 270 turns the image so a portrait picture fills the screen when you
hold the dongle vertically. Try both to see which way round suits how you hold it.

Then copy it to the card:  python tools/sdtool.py put photo_160x80.gif
"""
import argparse
from pathlib import Path

from PIL import Image, ImageSequence

W, H = 160, 80


def fit_frame(frame, mode, rotate):
    img = frame.convert("RGB")
    if rotate:
        img = img.rotate(rotate, expand=True)
    w, h = img.size
    scale = (min if mode == "fit" else max)(W / w, H / h)
    size = (max(1, round(w * scale)), max(1, round(h * scale)))
    img = img.resize(size, Image.Resampling.LANCZOS)
    canvas = Image.new("RGB", (W, H), (0, 0, 0))
    canvas.paste(img, ((W - size[0]) // 2, (H - size[1]) // 2))  # centres, or crops for "fill"
    return canvas


def main():
    p = argparse.ArgumentParser(description="Resize a GIF or image for the dongle's 160x80 screen.")
    p.add_argument("input")
    p.add_argument("-o", "--output", help="output file (default: <input>_160x80.gif)")
    p.add_argument("--mode", choices=["fit", "fill"], default="fit")
    p.add_argument("--rotate", type=int, choices=[0, 90, 180, 270], default=0,
                   help="degrees anticlockwise")
    a = p.parse_args()

    src = Path(a.input)
    out = Path(a.output) if a.output else src.with_name(f"{src.stem}_160x80.gif")
    im = Image.open(src)

    frames, durations = [], []
    for frame in ImageSequence.Iterator(im):
        # Pillow hands back each frame already combined with the ones before it.
        rgb = fit_frame(frame, a.mode, a.rotate)
        frames.append(rgb.quantize(colors=256, method=Image.Quantize.MEDIANCUT,
                                   dither=Image.Dither.FLOYDSTEINBERG))
        durations.append(frame.info.get("duration") or im.info.get("duration") or 100)

    save = dict(optimize=True)
    if len(frames) > 1:
        save.update(save_all=True, append_images=frames[1:], duration=durations, loop=0,
                    disposal=1)
    frames[0].save(out, **save)
    print(f"{src} ({im.size[0]}x{im.size[1]}, {len(frames)} frame(s)) -> {out} "
          f"({out.stat().st_size // 1024} KB)")


if __name__ == "__main__":
    main()
