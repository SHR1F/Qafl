#!/usr/bin/env python3
"""Render Qafl Browser extension PNG icons (16/32/48/128 px) from repo brand SVGs."""
import subprocess
from pathlib import Path

EXT_DIR = Path(__file__).resolve().parent.parent
REPO_DIR = EXT_DIR.parent
OUT_DIR = EXT_DIR / "public" / "icons"
OUT_DIR.mkdir(parents=True, exist_ok=True)

APP_SVG = REPO_DIR / "docs" / "design" / "qafl-logo" / "qafl-app.svg"
LOCKED_SVG = REPO_DIR / "docs" / "design" / "qafl-logo" / "qafl-tray-dark-locked.svg"

app_text = APP_SVG.read_text(encoding="utf-8")
disc_text = (
    app_text.replace("#0B7F63", "#5B6765")
    .replace("#0b7f63", "#5B6765")
    .replace(
        "</svg>",
        '<circle cx="202" cy="202" r="48" fill="#FFFFFF" fill-opacity="0.96"/>'
        '<circle cx="202" cy="202" r="34" fill="#C23434"/></svg>',
    )
)
disc_svg = OUT_DIR / "_tmp_disconnected.svg"
disc_svg.write_text(disc_text, encoding="utf-8")

try:
    for size in (16, 32, 48, 128):
        subprocess.run(
            ["rsvg-convert", "-w", str(size), "-h", str(size), str(APP_SVG), "-o", str(OUT_DIR / f"qafl-{size}.png")],
            check=True,
        )
        subprocess.run(
            [
                "rsvg-convert",
                "-w",
                str(size),
                "-h",
                str(size),
                str(LOCKED_SVG),
                "-o",
                str(OUT_DIR / f"qafl-locked-{size}.png"),
            ],
            check=True,
        )
        subprocess.run(
            [
                "rsvg-convert",
                "-w",
                str(size),
                "-h",
                str(size),
                str(disc_svg),
                "-o",
                str(OUT_DIR / f"qafl-disconnected-{size}.png"),
            ],
            check=True,
        )
finally:
    disc_svg.unlink(missing_ok=True)

print(f"Generated {len(list(OUT_DIR.glob('*.png')))} PNG icons in {OUT_DIR}")
