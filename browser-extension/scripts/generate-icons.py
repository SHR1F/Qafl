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

APP_SVG = REPO_DIR / "docs" / "design" / "qafl-logo" / "qafl-app.svg"
APP_SMALL_SVG = REPO_DIR / "docs" / "design" / "qafl-logo" / "qafl-app-small.svg"
LOCKED_SVG = REPO_DIR / "docs" / "design" / "qafl-logo" / "qafl-tray-dark-locked.svg"


def make_disconnected_svg(source: Path, dest: Path) -> Path:
    text = (
        source.read_text(encoding="utf-8")
        .replace("#0B7F63", "#5B6765")
        .replace("#0b7f63", "#5B6765")
        .replace(
            "</svg>",
            '<circle cx="202" cy="202" r="48" fill="#FFFFFF" fill-opacity="0.96"/>'
            '<circle cx="202" cy="202" r="34" fill="#C23434"/></svg>',
        )
    )
    dest.write_text(text, encoding="utf-8")
    return dest


rsvg = os.environ.get("RSVG_CONVERT") or shutil.which("rsvg-convert") or "rsvg-convert"
disc_svg = make_disconnected_svg(APP_SVG, OUT_DIR / "_tmp_disconnected.svg")
disc_small_svg = make_disconnected_svg(APP_SMALL_SVG, OUT_DIR / "_tmp_disconnected_small.svg")

try:
    for size in (16, 32, 48, 128):
        app_source = APP_SMALL_SVG if size <= 24 else APP_SVG
        disc_source = disc_small_svg if size <= 24 else disc_svg
        subprocess.run(
            [rsvg, "-w", str(size), "-h", str(size), str(app_source), "-o", str(OUT_DIR / f"qafl-{size}.png")],
            check=True,
        )
        subprocess.run(
            [rsvg, "-w", str(size), "-h", str(size), str(LOCKED_SVG), "-o", str(OUT_DIR / f"qafl-locked-{size}.png")],
            check=True,
        )
        subprocess.run(
            [rsvg, "-w", str(size), "-h", str(size), str(disc_source), "-o", str(OUT_DIR / f"qafl-disconnected-{size}.png")],
            check=True,
        )
finally:
    disc_svg.unlink(missing_ok=True)
    disc_small_svg.unlink(missing_ok=True)

print(f"Generated {len(list(OUT_DIR.glob('*.png')))} PNG icons in {OUT_DIR}")
