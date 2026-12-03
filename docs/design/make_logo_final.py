"""Qafl app icon master (the letter ق).

Wordmark, tray, .kdbx and installer art come from docs/design/qafl-logo/tools/build_brand_assets.py.

Writes docs/design/qafl-logo/*.svg:
  qafl-app.svg              the original app icon at all sizes
All shapes are original geometry (no fonts). Usage: python -I docs/design/make_logo_final.py
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_logo_sheet import TEAL, TILE_RX, WHITE, concept_b  # noqa: E402

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "qafl-logo")


def app_main():
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 256 256">'
            f'<rect width="256" height="256" rx="{TILE_RX}" fill="{TEAL}"/>{concept_b(WHITE)}</svg>')



def main():
    os.makedirs(OUT, exist_ok=True)
    files = {
        "qafl-app.svg": app_main(),
    }
    for name, svg in files.items():
        with open(os.path.join(OUT, name), "w", encoding="utf8", newline="\n") as f:
            f.write(svg)
    print("wrote", len(files), "files to", OUT)


if __name__ == "__main__":
    main()
