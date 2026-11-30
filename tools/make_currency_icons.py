"""Render the CNY/USD currency symbols as small RGB565 icons.

The built-in LVGL Montserrat fonts only cover ASCII (plus symbols), so the
yuan sign (U+00A5) is not available. The amount row uses a small icon plus
the numeric label instead of a text currency code.

Output: main/currency_cny.bin, main/currency_usd.bin
  RGB565 little-endian, 32x52, white background, DeepSeek blue glyph.
"""

from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "main"

W, H = 32, 52
COLOR = (0x1D, 0x4E, 0xD8)
FONT_CANDIDATES = [
    Path(r"C:\Windows\Fonts\arialbd.ttf"),
    Path(r"C:\Windows\Fonts\segoeuib.ttf"),
    Path(r"C:\Windows\Fonts\arial.ttf"),
]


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


def make_icon(ch: str, path: Path):
    font_path = next((p for p in FONT_CANDIDATES if p.exists()), None)
    if font_path is None:
        raise SystemExit("No usable TrueType font found")

    font = ImageFont.truetype(str(font_path), 48)
    left, top, right, bottom = font.getbbox(ch)
    gw, gh = right - left, bottom - top

    glyph = Image.new("RGBA", (gw, gh), (0, 0, 0, 0))
    ImageDraw.Draw(glyph).text((-left, -top), ch, font=font, fill=COLOR + (255,))

    canvas = Image.new("RGB", (W, H), (255, 255, 255))
    canvas.paste(glyph, ((W - gw) // 2, (H - gh) // 2), glyph)
    path.write_bytes(rgb565_bytes(canvas))
    print(f"{path.name}: {path.stat().st_size} bytes")


def main():
    make_icon("\u00a5", OUT / "currency_cny.bin")
    make_icon("$", OUT / "currency_usd.bin")


if __name__ == "__main__":
    main()
