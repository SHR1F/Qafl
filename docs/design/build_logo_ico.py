"""Render every Windows app icon size from the one approved Qafl SVG.

Requires rsvg-convert and Pillow; set RSVG_CONVERT if it is not on PATH.
Usage: python -I docs/design/build_logo_ico.py <scratch_dir>
"""
import os
from pathlib import Path
import shutil
import subprocess
import sys

from PIL import Image

LOGO = Path(__file__).resolve().parent / "qafl-logo"
SIZES = (16, 20, 24, 32, 40, 48, 64, 128, 256)


def main(scratch):
    renderer = os.environ.get("RSVG_CONVERT") or shutil.which("rsvg-convert")
    if not renderer:
        raise SystemExit("rsvg-convert is required to build the Qafl ICO.")
    scratch = Path(scratch).resolve()
    scratch.mkdir(parents=True, exist_ok=True)
    frames = {}
    for size in SIZES:
        frame = scratch / f"qafl-app-{size}.png"
        subprocess.run(
            [renderer, "-w", str(size), "-h", str(size), "-o", str(frame), str(LOGO / "qafl-app.svg")],
            check=True,
        )
        with Image.open(frame) as rendered:
            frames[size] = rendered.convert("RGBA")

    ico = LOGO / "qafl.ico"
    frames[SIZES[-1]].save(
        ico,
        format="ICO",
        sizes=[(s, s) for s in SIZES],
        append_images=[frames[s] for s in SIZES[:-1]],
    )
    with Image.open(ico) as check:
        assert check.info["sizes"] == {(s, s) for s in SIZES}
        for size, expected in frames.items():
            check.size = (size, size)
            check.load()
            assert check.convert("RGBA").tobytes() == expected.tobytes(), f"mismatched {size}px frame"
    print(f"Verified {len(SIZES)} ICO frames against the approved Qafl SVG.")


if __name__ == "__main__":
    main(sys.argv[1])
