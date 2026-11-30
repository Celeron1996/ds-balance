"""Convert the DeepSeek mascot GIFs into raw RGB565 frame files.

Output (little-endian RGB565, white background, no header):
  main/deepseek_normal_frames.bin   132x132 x 32 frames
  main/deepseek_charge_frames.bin   132x132 x 32 frames
  main/deepseek_expend_frames.bin   132x132 x 32 frames
  main/deepseek_charge_big.bin      360x360 x 1 frame (first frame)
  main/deepseek_expend_big.bin      360x360 x 1 frame (first frame)

Usage: python tools/gif_to_rgb565.py
"""

from pathlib import Path

from PIL import Image, ImageSequence

ROOT = Path(__file__).resolve().parents[1]
RES = ROOT / "resource"
OUT = ROOT / "main"

GIF_SIZE = 132
BIG_SIZE = 360
FRAMES = 32
WHITE = (255, 255, 255, 255)


def rgb565_bytes(img: Image.Image) -> bytes:
    img = img.convert("RGB")
    px = img.load()
    out = bytearray(img.width * img.height * 2)
    i = 0
    for y in range(img.height):
        for x in range(img.width):
            r, g, b = px[x, y]
            v = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
            out[i] = v & 0xFF
            out[i + 1] = v >> 8
            i += 2
    return bytes(out)


def frame_rgb(rgba: Image.Image, size: int) -> Image.Image:
    bg = Image.new("RGBA", rgba.size, WHITE)
    bg.alpha_composite(rgba)
    return bg.convert("RGB").resize((size, size), Image.LANCZOS)


def convert(name: str):
    src = RES / f"deepseek-{name}.gif"
    im = Image.open(src)

    buf = bytearray()
    big = None
    count = 0
    # ImageSequence.Iterator reuses the same Image object (it just seeks), so
    # every frame must be converted immediately instead of being collected.
    for frame in ImageSequence.Iterator(im):
        rgba = frame.convert("RGBA")
        if big is None:
            big = rgb565_bytes(frame_rgb(rgba, BIG_SIZE))
        buf += rgb565_bytes(frame_rgb(rgba, GIF_SIZE))
        count += 1

    if count != FRAMES:
        raise SystemExit(f"{src}: expected {FRAMES} frames, got {count}")

    dst = OUT / f"deepseek_{name}_frames.bin"
    dst.write_bytes(buf)
    print(f"{dst.name}: {len(buf)} bytes")

    if name != "normal":
        dst = OUT / f"deepseek_{name}_big.bin"
        dst.write_bytes(big)
        print(f"{dst.name}: {len(big)} bytes")


def main():
    for name in ("normal", "charge", "expend"):
        convert(name)


if __name__ == "__main__":
    main()
