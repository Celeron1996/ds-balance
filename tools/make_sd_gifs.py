"""Build display-sized GIFs for the five TF-card slots.

The LVGL GIF decoder decodes every frame at the GIF's native resolution.
The original 500x500 mascot GIFs are far larger than the 132x132 mascot or
the 360x360 full-screen area and make the animation very slow on the ESP32-S3.
These prescaled, white-background GIFs keep the same 30 ms frame delay and
play smoothly while looking identical on the white UI.

Output (resource/optimized/):
  normal.gif        132x132  from deepseek-normal.gif
  decrease.gif      132x132  from deepseek-expend.gif
  increase.gif      132x132  from deepseek-charge.gif
  decrease-big.gif  360x360  from deepseek-expend.gif
  increase-big.gif  360x360  from deepseek-charge.gif

Upload them from the device web page (the five optional GIF inputs), or copy
them to /sdcard/<slot>/ and keep only one GIF per folder.
"""

from pathlib import Path

from PIL import Image, ImageSequence

ROOT = Path(__file__).resolve().parents[1]
RES = ROOT / "resource"
OUT = RES / "optimized"
WHITE = (255, 255, 255, 255)


def load_frames(path: Path):
    im = Image.open(path)
    frames = []
    durations = []
    for frame in ImageSequence.Iterator(im):
        rgba = frame.convert("RGBA")
        bg = Image.new("RGBA", rgba.size, WHITE)
        bg.alpha_composite(rgba)
        frames.append(bg.convert("RGB"))
        durations.append(frame.info.get("duration", 30))
    return frames, durations


def ensure_local_palettes(path: Path):
    """Give every frame a local color table.

    Pillow writes the first frame with the global color table and later frames
    with local tables. AnimatedGIF/LVGL fails to restart such a GIF after the
    first loop. The original DeepSeek GIFs use a local table for every frame,
    which loops correctly. Copy the global table into the first frame as its
    local table (the LZW indices stay valid).
    """
    data = bytearray(path.read_bytes())
    if len(data) < 13 or data[:3] != b"GIF":
        return

    packed = data[10]
    if not (packed & 0x80):
        return  # already no global table; leave as is

    size_bits = packed & 0x07
    gct_len = (1 << (size_bits + 1)) * 3
    gct_start = 13
    gct = bytes(data[gct_start:gct_start + gct_len])
    if len(gct) != gct_len:
        return

    out = bytearray(data[:gct_start]) + gct
    pos = gct_start + gct_len

    while pos < len(data):
        block = data[pos]

        if block == 0x3B:  # trailer
            out.append(block)
            pos += 1
            break

        if block == 0x21:  # extension: label + sub-blocks
            start = pos
            pos += 2
            while pos < len(data) and data[pos] != 0:
                pos += data[pos] + 1
            pos += 1
            out += data[start:pos]
            continue

        if block == 0x2C:  # image descriptor
            desc = bytearray(data[pos:pos + 10])
            pos += 10
            packed_img = desc[9]
            if not (packed_img & 0x80):
                desc[9] = (packed_img & 0x40) | 0x80 | size_bits
                out += desc
                out += gct
            else:
                out += desc
                lct_len = (1 << ((packed_img & 0x07) + 1)) * 3
                out += data[pos:pos + lct_len]
                pos += lct_len

            start = pos  # LZW minimum code size + sub-blocks
            pos += 1
            while pos < len(data) and data[pos] != 0:
                pos += data[pos] + 1
            pos += 1
            out += data[start:pos]
            continue

        out += data[pos:]
        break

    path.write_bytes(out)


def save_scaled(src: Path, dst: Path, size: int):
    frames, durations = load_frames(src)
    frames = [f.resize((size, size), Image.LANCZOS) for f in frames]
    dst.parent.mkdir(parents=True, exist_ok=True)
    frames[0].save(
        dst,
        save_all=True,
        append_images=frames[1:],
        duration=durations,
        loop=0,
        disposal=1,
        optimize=True,
    )
    ensure_local_palettes(dst)
    print(f"{dst.name}: {size}x{size}, {len(frames)} frames, {dst.stat().st_size} bytes")


def main():
    save_scaled(RES / "deepseek-normal.gif", OUT / "normal.gif", 132)
    save_scaled(RES / "deepseek-expend.gif", OUT / "decrease.gif", 132)
    save_scaled(RES / "deepseek-expend.gif", OUT / "decrease-big.gif", 360)
    save_scaled(RES / "deepseek-charge.gif", OUT / "increase.gif", 132)
    save_scaled(RES / "deepseek-charge.gif", OUT / "increase-big.gif", 360)


if __name__ == "__main__":
    main()
