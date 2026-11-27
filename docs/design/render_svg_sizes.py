"""Rasterize SVGs at exact pixel sizes with headless Edge (transparent background).

Usage: python -I docs/design/render_svg_sizes.py <out_dir> <size,size,...> <file.svg> [<file.svg> ...]
Writes <out_dir>/<svg-stem>-<size>.png for every SVG and size. Windows only (uses Microsoft Edge).
Each SVG is drawn by the browser at its target size, the same way an app would draw it, so small
sizes show the real anti-aliasing (no downscaling from a big image).
"""
import os
import subprocess
import sys
import tempfile

from PIL import Image

EDGE = os.path.join(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)"),
                    r"Microsoft\Edge\Application\msedge.exe")


def render(out_dir, sizes, svgs):
    os.makedirs(out_dir, exist_ok=True)
    gap = 8
    width = sum(s + gap for s in sizes)
    height = max(sizes)
    for svg in svgs:
        stem = os.path.splitext(os.path.basename(svg))[0]
        url = "file:///" + os.path.abspath(svg).replace("\\", "/")
        x = 0
        imgs = []
        for s in sizes:
            imgs.append(f'<img src="{url}" width="{s}" height="{s}" '
                        f'style="position:absolute;left:{x}px;top:0">')
            x += s + gap
        with tempfile.TemporaryDirectory() as tmp:
            page = os.path.join(tmp, "p.html")
            shot = os.path.join(tmp, "p.png")
            with open(page, "w", encoding="utf8") as f:
                f.write("<html><body style='margin:0;background:transparent'>" + "".join(imgs) + "</body></html>")
            subprocess.run([EDGE, "--headless=new", "--disable-gpu", "--allow-file-access-from-files",
                            "--force-device-scale-factor=1", "--hide-scrollbars",
                            "--default-background-color=00000000",
                            f"--window-size={width + 20},{height + 20}", f"--screenshot={shot}",
                            "file:///" + page.replace("\\", "/")],
                           check=True, capture_output=True, timeout=60)
            im = Image.open(shot).convert("RGBA")
            x = 0
            for s in sizes:
                im.crop((x, 0, x + s, s)).save(os.path.join(out_dir, f"{stem}-{s}.png"))
                x += s + gap


if __name__ == "__main__":
    render(sys.argv[1], [int(v) for v in sys.argv[2].split(",")], sys.argv[3:])
