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
    print(f"{dst.name}: {size}x{size}, {len(frames)} frames, {dst.stat().st_size} bytes")


def main():
    save_scaled(RES / "deepseek-normal.gif", OUT / "normal.gif", 132)
    save_scaled(RES / "deepseek-expend.gif", OUT / "decrease.gif", 132)
    save_scaled(RES / "deepseek-expend.gif", OUT / "decrease-big.gif", 360)
    save_scaled(RES / "deepseek-charge.gif", OUT / "increase.gif", 132)
    save_scaled(RES / "deepseek-charge.gif", OUT / "increase-big.gif", 360)


if __name__ == "__main__":
    main()
