#!/usr/bin/env python3
"""Render Qafl Browser extension PNG icons (16/32/48/128 px) from repo brand SVGs."""
import os
import shutil
import subprocess
from pathlib import Path

EXT_DIR = Path(__file__).resolve().parent.parent
REPO_DIR = EXT_DIR.parent
OUT_DIR = EXT_DIR / "public" / "icons"
OUT_DIR.mkdir(parents=True, exist_ok=True)

LOGO = REPO_DIR / "docs" / "design" / "qafl-logo"
SMALL_MAX = 24
RED = "#C23434"


def artwork(state: str, size: int) -> str:
    """The logo file for this size. Browsers draw toolbar buttons on light and dark bars, so the
    locked icon is the tray's version with a rim; a grey tile with a red dot means not connected."""
    small = size <= SMALL_MAX
    if state == "locked":
        return (LOGO / ("qafl-tray-light-locked.svg" if small else "qafl-app-locked.svg")).read_text(encoding="utf-8")
    text = (LOGO / ("qafl-app-small.svg" if small else "qafl-app.svg")).read_text(encoding="utf-8")
    if state == "disconnected":
        text = text.replace("#0B7F63", "#5B6765").replace("#7CF0D0", "#C9D2D0")
        text = text.replace(
            "</svg>",
            '<circle cx="200" cy="200" r="56" fill="#FFFFFF"/>'
            f'<circle cx="200" cy="200" r="40" fill="{RED}"/></svg>',
        )
    return text


rsvg = os.environ.get("RSVG_CONVERT") or shutil.which("rsvg-convert") or "rsvg-convert"
for state, stem in (("ready", "qafl"), ("locked", "qafl-locked"), ("disconnected", "qafl-disconnected")):
    for size in (16, 32, 48, 128):
        subprocess.run(
            [rsvg, "-w", str(size), "-h", str(size), "-o", str(OUT_DIR / f"{stem}-{size}.png")],
            input=artwork(state, size).encode("utf-8"),
            check=True,
        )

print(f"Generated {len(list(OUT_DIR.glob('*.png')))} PNG icons in {OUT_DIR}")
