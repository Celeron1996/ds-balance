"""Apply the LVGL GIF turbo patch to managed_components.

LVGL 9.6's lv_gif widget does not enable AnimatedGIF's turbo decoder, and the
AnimatedGIF turbo decoder only feeds the "cooked" draw callback. This patch:
  - allocates/frees GIFIMAGE.pTurboBuffer in lv_gif.c;
  - adds the GIF_DRAW_RAW callback loop to DecodeLZWTurbo in gif.c,
    which is what the LVGL GIF widget uses.

Run this once after a fresh `idf.py reconfigure` has downloaded LVGL 9.6.0~1
(managed_components is not committed). Then rebuild.

Usage: python tools/apply_gif_turbo_patch.py
"""

from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "patches" / "lvgl_gif_turbo"
LVGL = ROOT / "managed_components" / "lvgl__lvgl" / "src"

TARGETS = {
    "lv_gif.c": LVGL / "widgets" / "gif" / "lv_gif.c",
    "gif.c": LVGL / "libs" / "gif" / "gif.c",
}


def main():
    if not SRC.is_dir():
        raise SystemExit(f"patch sources not found: {SRC}")

    for name, dst in TARGETS.items():
        src = SRC / name
        if not src.exists():
            raise SystemExit(f"missing patch file: {src}")
        if not dst.exists():
            raise SystemExit(f"target not found (run idf.py reconfigure first): {dst}")
        dst.write_bytes(src.read_bytes())
        print(f"patched {dst}")

    print("GIF turbo patch applied; rebuild with idf.py build")


if __name__ == "__main__":
    main()
