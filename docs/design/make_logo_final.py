"""Qafl app icon masters (the letter ق).

Wordmark, tray, .kdbx and installer art come from docs/design/qafl-logo/tools/build_brand_assets.py.

Writes docs/design/qafl-logo/*.svg:
  qafl-app.svg              main app icon (used at 32px and up)
  qafl-app-small.svg        hand-tuned on the 16px pixel grid (used at 16-24px)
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


def app_small():
    """ق on a 16x16 pixel grid: 2px strokes, a 1px hole in the head loop, two separate 2px dots.
    Every straight edge sits on a pixel boundary so 16px is crisp (and 32px, at exactly 2x)."""
    rx = TILE_RX * 16 / 256
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 16 16">'
            f'<rect width="16" height="16" rx="{rx:.2f}" fill="{TEAL}"/>'
            f'<g fill="{WHITE}">'
            f'<rect x="8" y="2" width="2" height="2" rx=".5"/>'          # dots
            f'<rect x="11" y="2" width="2" height="2" rx=".5"/>'
            f'<path fill-rule="evenodd" d="M8 7.5 A2.5 2.5 0 0 1 13 7.5 V10 H8 Z '
            f'M10 7 H11 V8 H10 Z"/>'                                        # head loop with 1px hole
            f'</g>'
            f'<path d="M12 10 A3 3 0 0 1 9 13 H7 A3 3 0 0 1 4 10 V8" fill="none" '
            f'stroke="{WHITE}" stroke-width="2" stroke-linecap="round"/>'  # bowl, rising tail
            f'</svg>')


def main():
    os.makedirs(OUT, exist_ok=True)
    files = {
        "qafl-app.svg": app_main(),
        "qafl-app-small.svg": app_small(),
    }
    for name, svg in files.items():
        with open(os.path.join(OUT, name), "w", encoding="utf8", newline="\n") as f:
            f.write(svg)
    print("wrote", len(files), "files to", OUT)


if __name__ == "__main__":
    main()
