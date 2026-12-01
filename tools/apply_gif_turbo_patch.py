"""Apply or verify the LVGL GIF turbo patch in managed_components.

LVGL 9.6's lv_gif widget does not enable AnimatedGIF's turbo decoder, and the
AnimatedGIF turbo decoder only feeds the "cooked" draw callback. This patch:
  - allocates/frees GIFIMAGE.pTurboBuffer in lv_gif.c;
  - adds the GIF_DRAW_RAW callback loop to DecodeLZWTurbo in gif.c,
    which is what the LVGL GIF widget uses.

Usage:
  python tools/apply_gif_turbo_patch.py            # apply
  python tools/apply_gif_turbo_patch.py --check    # fail when not applied
  python tools/apply_gif_turbo_patch.py --check --warn  # warn only (build hook)

`managed_components` is not committed, so run this after a fresh
`idf.py reconfigure` (which downloads LVGL) and before `idf.py build`.
"""

from __future__ import annotations

import argparse
import hashlib
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "patches" / "lvgl_gif_turbo"
LVGL = ROOT / "managed_components" / "lvgl__lvgl" / "src"
LVGL_COMPONENT = ROOT / "managed_components" / "lvgl__lvgl"
EXPECTED_LVGL_VERSION = "9.6.0~1"

TARGETS = {
    "lv_gif.c": LVGL / "widgets" / "gif" / "lv_gif.c",
    "gif.c": LVGL / "libs" / "gif" / "gif.c",
}


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def installed_lvgl_version() -> str | None:
    manifest = LVGL_COMPONENT / "idf_component.yml"
    if not manifest.exists():
        return None
    match = re.search(r"^version:\s*(\S+)\s*$", manifest.read_text(encoding="utf-8"), re.M)
    return match.group(1) if match else None


def check() -> list[str]:
    """Return a list of problems; an empty list means the patch is applied."""
    problems: list[str] = []

    version = installed_lvgl_version()
    if version is None:
        problems.append("LVGL component not found (run 'idf.py reconfigure' first)")
    elif version != EXPECTED_LVGL_VERSION:
        problems.append(
            f"LVGL version is {version}, patch was made for {EXPECTED_LVGL_VERSION}; "
            "review patches/lvgl_gif_turbo before applying"
        )

    for name, dst in TARGETS.items():
        src = SRC / name
        if not src.exists():
            problems.append(f"missing patch source: {src}")
            continue
        if not dst.exists():
            problems.append(f"missing target: {dst} (run 'idf.py reconfigure' first)")
            continue
        if sha256(src) != sha256(dst):
            problems.append(f"not applied: {dst}")

    return problems


def apply() -> None:
    if not SRC.is_dir():
        raise SystemExit(f"patch sources not found: {SRC}")

    for name, dst in TARGETS.items():
        src = SRC / name
        if not src.exists():
            raise SystemExit(f"missing patch file: {src}")
        if not dst.exists():
            raise SystemExit(f"target not found (run 'idf.py reconfigure' first): {dst}")
        dst.write_bytes(src.read_bytes())
        print(f"patched {dst}")

    print("GIF turbo patch applied; rebuild with idf.py build")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--check",
        action="store_true",
        help="verify the patch instead of applying it",
    )
    parser.add_argument(
        "--warn",
        action="store_true",
        help="with --check: print warnings but always exit 0",
    )
    args = parser.parse_args()

    if not args.check:
        apply()
        return 0

    problems = check()
    if not problems:
        print(f"GIF turbo patch OK (LVGL {EXPECTED_LVGL_VERSION})")
        return 0

    message = "; ".join(problems)
    if args.warn:
        print(f"WARNING: GIF turbo patch: {message}")
        print("         run: python tools/apply_gif_turbo_patch.py")
        return 0

    print(f"ERROR: GIF turbo patch: {message}", file=sys.stderr)
    print("Run: python tools/apply_gif_turbo_patch.py", file=sys.stderr)
    return 1


if __name__ == "__main__":
    sys.exit(main())
