"""Build docs/design/qafl-logo/qafl.ico from the two app-icon masters and verify every frame.

16-24px frames come from qafl-app-small.svg (hand-tuned on the pixel grid); 32px and up come
from qafl-app.svg. Each frame is rasterized by Edge at its exact size (render_svg_sizes.py),
packed into one .ico, then read back and compared pixel-for-pixel with its source.

Usage: python -I docs/design/build_logo_ico.py <scratch_dir>
"""
import os
import sys

from PIL import Image, ImageChops

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from render_svg_sizes import render  # noqa: E402

LOGO = os.path.join(HERE, "qafl-logo")
SMALL = [16, 20, 24]
LARGE = [32, 40, 48, 64, 128, 256]


def main(scratch):
    render(scratch, SMALL, [os.path.join(LOGO, "qafl-app-small.svg")])
    render(scratch, LARGE, [os.path.join(LOGO, "qafl-app.svg")])
    frames = {s: Image.open(os.path.join(scratch, f"qafl-app-small-{s}.png")).convert("RGBA") for s in SMALL}
    frames.update({s: Image.open(os.path.join(scratch, f"qafl-app-{s}.png")).convert("RGBA") for s in LARGE})

    sizes = sorted(frames)
    ico = os.path.join(LOGO, "qafl.ico")
    big = frames[sizes[-1]]
    big.save(ico, format="ICO", sizes=[(s, s) for s in sizes],
             append_images=[frames[s] for s in sizes[:-1]])

    # Read back and verify every frame is present and identical to its source rendering.
    check = Image.open(ico)
    found = sorted(w for w, h in check.info["sizes"])
    ok = found == sizes
    for s in sizes:
        check.size = (s, s)
        check.load()
        diff = ImageChops.difference(check.convert("RGBA"), frames[s]).getbbox()
        status = "identical" if diff is None else f"DIFFERENT {diff}"
        ok = ok and diff is None
        src = "small master" if s in SMALL else "main master"
        print(f"  {s:>3}px  {src:<12}  {status}")
    print(f"qafl.ico: {os.path.getsize(ico)} bytes, frames {found} -> {'OK' if ok else 'FAILED'}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
