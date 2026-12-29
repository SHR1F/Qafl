#!/usr/bin/env python3
"""Build every Qafl brand asset from one set of shapes. This file is the only source of the logo's geometry.

Writes (paths relative to the repo root):
  docs/design/qafl-logo/qafl-app.svg               the app tile, above 24 px
  docs/design/qafl-logo/qafl-app-small.svg         the app tile for 16 to 24 px, drawn on the 16 px grid
  docs/design/qafl-logo/qafl-app-locked[-small].svg  the same tile with the bolt closed over the two dots
  docs/design/qafl-logo/qafl-app-mono.svg          one colour, for places that tint the logo themselves
  docs/design/qafl-logo/qafl-wordmark-{light,dark}[-english|-arabic].svg
  docs/design/qafl-logo/qafl-tray-{light,dark}-{locked,unlocked}.svg
      "light"/"dark" = glyph colour. Icons::trayIcon() picks "light" when the taskbar is dark.
  docs/design/qafl-logo/kdbx/qafl-kdbx-{256,48,32,16}.svg  + docs/design/qafl-logo/qafl-kdbx.ico
  docs/design/qafl-logo/installer/*.svg  + share/windows/qafl-wix-{banner,dialog}.bmp, qafl-nsis-wizard.bmp
  copies in docs/site/assets and share/icons/application (packaging finds those by their upstream names)
  mobile/android/app/src/main/res: qafl_logo, qafl_logo_small, qafl_logo_locked, ic_launcher_foreground, ic_qs_tile

After a change also run docs/design/build_logo_ico.py and browser-extension/scripts/generate-icons.py.
Code that draws the logo itself (QaflMark.cpp, shared/ui.ts) copies the numbers; its tests compare them with the files.

Raster files need rsvg-convert (MSYS2: pacman -S mingw-w64-ucrt-x86_64-librsvg) and Pillow.
Set RSVG_CONVERT if rsvg-convert is not on PATH. Run with --svg-only to skip rasters.
"""
import io
import os
import shutil
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", ".."))
LOGO = os.path.join(ROOT, "docs", "design", "qafl-logo")
WINDOWS = os.path.join(ROOT, "share", "windows")

TEAL = "#0B7F63"        # app tile
ACCENT = "#007866"      # UI accent (document tile)
DARK_INK = "#3FBF94"    # wordmark ink on dark backgrounds
NIGHT = "#0D1919"
SAND = "#F7F4EE"
BRASS = "#CDB27A"
MONO_DARK = "#1A1D1F"   # tray glyph for light taskbars

# ---------------------------------------------------------------- shared shapes (256-unit box)
# The mark is a lock: the ring is the cylinder, the bowl is the body, and the two dots of the ق are the
# pins. Open, the pins stand free. Locked, a bolt closes over them. Pins and bolt are always mint.
#
# MASTER: the two dots together are exactly as wide as the ring under them, and the whole glyph is
# centred in the tile. SMALL: every stroke, dot and gap is a whole number of 16-unit cells, so at 16 px
# the edges land on pixels: two 2 px dots, 1 px apart, over a 5 px ring in a 10 px bowl.
MINT = "#7CF0D0"        # the pins, on the brand green
BOLT = "#5FE0BD"        # the bolt, on the locked tile
LOCKED = "#0A4A40"      # locked tile
LOCKED_RIM = "#2F8F78"  # keeps the locked tile visible on a dark taskbar

MASTER = dict(rx=58, stroke=28, ring=(165, 119, 27), bowl="M192 119V146A64 64 0 0 1 64 146V127",
              dots=((141, 51), (189, 51)), dot=17, bolt=(106, 32, 118, 38), hole=8.5)
SMALL = dict(rx=52, stroke=32, ring=(168, 120, 24), bowl="M192 120V144A64 64 0 0 1 64 144V124",
             dots=((144, 48), (192, 48)), dot=17, bolt=(112, 32, 112, 32), hole=0)

def letter(g, color):
    x, y, r = g["ring"]
    return (f'<circle cx="{x}" cy="{y}" r="{r}" fill="none" stroke="{color}" stroke-width="{g["stroke"]}"/>'
            f'<path d="{g["bowl"]}" fill="none" stroke="{color}" stroke-width="{g["stroke"]}" stroke-linecap="round"/>')

def pins(g, color):
    return "".join(f'<circle cx="{x}" cy="{y}" r="{g["dot"]}" fill="{color}"/>' for x, y in g["dots"])

def bolt(g):
    x, y, w, h = g["bolt"]
    holes = "".join(f'<circle cx="{cx}" cy="{cy}" r="{g["hole"]}" fill="{LOCKED}"/>' for cx, cy in g["dots"]) if g["hole"] else ""
    return f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{h / 2:g}" fill="{BOLT}"/>' + holes

def qaf(color, dots=MINT):
    """The ق of the app tile, in a 256 box."""
    return letter(MASTER, color) + pins(MASTER, dots)

def placed(inner, x, y, size):
    return f'<g transform="translate({x} {y}) scale({size / 256:.6g})">{inner}</g>'

def _tile(g, fill, inner):
    return f'<rect width="256" height="256" rx="{g["rx"]}" fill="{fill}"/>' + inner

def _file(body):
    return f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 256 256">{body}</svg>\n'

TILE = _tile(MASTER, TEAL, qaf("#FFFFFF"))
APP = {
    "qafl-app.svg": _file(TILE),
    "qafl-app-small.svg": _file(_tile(SMALL, TEAL, letter(SMALL, "#FFFFFF") + pins(SMALL, MINT))),
    "qafl-app-locked.svg": _file(_tile(MASTER, LOCKED, letter(MASTER, "#FFFFFF") + bolt(MASTER))),
    "qafl-app-locked-small.svg": _file(_tile(SMALL, LOCKED, letter(SMALL, "#FFFFFF") + bolt(SMALL))),
    "qafl-app-mono.svg": _file(qaf(MONO_DARK, MONO_DARK)),
}

def lattice(pid, color):
    """L1 turned-wood lattice, 24-unit cell drawn at 32 px."""
    return (f'<pattern id="{pid}" width="32" height="32" patternUnits="userSpaceOnUse">'
            f'<g transform="scale(1.3333)" fill="none" stroke="{color}" stroke-width="1">'
            '<path d="M0 12H24M12 0V24"/><circle cx="12" cy="12" r="2.6"/>'
            '<ellipse cx="6" cy="12" rx="2.2" ry="1.4"/><ellipse cx="18" cy="12" rx="2.2" ry="1.4"/>'
            '<ellipse cx="12" cy="6" rx="1.4" ry="2.2"/><ellipse cx="12" cy="18" rx="1.4" ry="2.2"/></g></pattern>')

# ---------------------------------------------------------------- wordmark
def latin(ink):
    """'Qafl', local baseline y=123. Q tail is a flick outside the ring."""
    return (f'<g fill="none" stroke="{ink}" stroke-width="22" stroke-linecap="round" stroke-linejoin="round">'
            '<circle cx="66" cy="65" r="54"/>'
            '<path d="M80 121 C100 123 116 129 132 142"/>'
            '<circle cx="193" cy="88" r="35"/><path d="M228 53V123"/>'
            '<path d="M277 123V34Q277 10 301 10h10M260 54h43"/>'
            '<path d="M342 10V123"/></g>')
LATIN_W = 353

def _head(cx):
    """Arabic loop (ق/ف head): flat on the joining line, pointed shoulder up-left."""
    p = [(-7, 0), (-34, 0), (-34, -46), (-9, -50), (16, -55), (27, -36), (25, -21), (23, -5), (9, 0), (-7, 0)]
    q = [(cx + dx, 105 + dy) for dx, dy in p]
    f = lambda a: f"{a[0]} {a[1]}"
    return (f"M{f(q[0])} C{f(q[1])} {f(q[2])} {f(q[3])} C{f(q[4])} {f(q[5])} {f(q[6])} "
            f"C{f(q[7])} {f(q[8])} {f(q[9])} Z")

def arabic(ink):
    """'قفل', local joining line y=105."""
    return (f'<g fill="none" stroke="{ink}" stroke-width="21" stroke-linecap="round" stroke-linejoin="round">'
            '<path d="M82 105H221"/>'
            f'<path d="{_head(228)}"/><path d="{_head(145)}"/>'
            '<path d="M82 10V105C82 132 62 148 43 148C21 148 4 130 4 105V92"/></g>'
            f'<g fill="{ink}"><circle cx="141" cy="22" r="12"/>'
            '<circle cx="208" cy="22" r="12"/><circle cx="240" cy="22" r="12"/></g>')
AR_LEFT, AR_RIGHT = -6.5, 265.5

GAP = 36
LAT_X = 304
DIV_X = LAT_X + LATIN_W + GAP
AR_X = DIV_X + GAP - AR_LEFT
PAD = 12
TOP, BOTTOM = -PAD, 256 + PAD   # the ل bowl ends at 240.5, inside the box

def _svg(body, x0, x1):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{x0 - PAD} {TOP} {x1 - x0 + 2 * PAD} {BOTTOM - TOP}">'
            f'{body}</svg>\n')

def lockup(ink, divider, opacity):
    body = (TILE + f'<g transform="translate({LAT_X} 64)">{latin(ink)}</g>'
            f'<path d="M{DIV_X} 66V206" stroke="{divider}" stroke-opacity="{opacity}" stroke-width="5" stroke-linecap="round"/>'
            f'<g transform="translate({AR_X} 82)">{arabic(ink)}</g>')
    return _svg(body, 0, AR_X + AR_RIGHT)

def english(ink):
    return _svg(TILE + f'<g transform="translate({LAT_X} 64)">{latin(ink)}</g>', 0, LAT_X + LATIN_W)

def arabic_only(ink):
    ax = -AR_LEFT
    tile_x = ax + AR_RIGHT + 48
    return _svg(f'<g transform="translate({ax} 82)">{arabic(ink)}</g><g transform="translate({tile_x} 0)">{TILE}</g>',
                0, tile_x + 256)

# Divider: teal @45% on light (1.9:1 on white). On dark, pale mint @50% (3.6:1 on #0D1919);
# teal-on-night measured 2.6:1 but read as invisible because its hue matched the background.
WORDMARKS = {
    "qafl-wordmark-light.svg": lockup(TEAL, TEAL, ".45"),
    "qafl-wordmark-dark.svg": lockup(DARK_INK, "#A8DCC9", ".5"),
    "qafl-wordmark-light-english.svg": english(TEAL),
    "qafl-wordmark-dark-english.svg": english(DARK_INK),
    "qafl-wordmark-light-arabic.svg": arabic_only(TEAL),
    "qafl-wordmark-dark-arabic.svg": arabic_only(DARK_INK),
}

# ---------------------------------------------------------------- tray (the small tile; the bolt says locked)
def _rim(color):
    return f'<rect x="4" y="4" width="248" height="248" rx="48" fill="none" stroke="{color}" stroke-width="8"/>'

def tray_unlocked(dark_taskbar):
    return _file(_tile(SMALL, TEAL, letter(SMALL, "#FFFFFF") + pins(SMALL, MINT)))

def tray_locked(dark_taskbar):
    rim = _rim(LOCKED_RIM) if dark_taskbar else ""
    return _file(_tile(SMALL, LOCKED, rim + letter(SMALL, "#FFFFFF") + bolt(SMALL)))

TRAY = {
    "qafl-tray-light-locked.svg": tray_locked(True),
    "qafl-tray-light-unlocked.svg": tray_unlocked(True),
    "qafl-tray-dark-locked.svg": tray_locked(False),
    "qafl-tray-dark-unlocked.svg": tray_unlocked(False),
}

# ---------------------------------------------------------------- .kdbx document icon
PAGE = "M48 16 H170 L216 62 V228 a12 12 0 0 1 -12 12 H48 a12 12 0 0 1 -12 -12 V28 a12 12 0 0 1 12 -12Z"

def kdbx(tile_x, tile_y, tile, radius, band, small=False):
    defs = ""
    band_svg = ""
    if band:
        defs = f'<defs>{lattice("lat", ACCENT)}<clipPath id="pg"><path d="{PAGE}"/></clipPath></defs>'
        band_svg = '<rect x="36" y="70" width="180" height="56" fill="url(#lat)" opacity=".22" clip-path="url(#pg)"/>'
    return ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 256 256">' + defs +
            f'<path d="{PAGE}" fill="#FBF8F2" stroke="#BFB29C" stroke-width="6"/>'
            '<path d="M170 16 V50 a12 12 0 0 0 12 12 H216" fill="#E8E1D5" stroke="#BFB29C" stroke-width="6" stroke-linejoin="round"/>'
            + band_svg +
            f'<rect x="{tile_x}" y="{tile_y}" width="{tile}" height="{tile}" rx="{radius}" fill="{ACCENT}"/>'
            + placed(letter(SMALL, "#FFFFFF") + pins(SMALL, MINT) if small else qaf("#FFFFFF"), tile_x, tile_y, tile)
            + '</svg>\n')

# Each tier is hand-sized for its pixel range: the tile grows as the icon shrinks, the lattice only shows at 48 px+.
KDBX = {
    256: kdbx(76, 118, 100, 24, True),
    48: kdbx(70, 112, 112, 26, True),
    32: kdbx(62, 104, 128, 30, False, small=True),
    16: kdbx(52, 92, 152, 34, False, small=True),
}
ICO_SIZES = {16: 16, 20: 16, 24: 32, 32: 32, 40: 48, 48: 48, 64: 48, 128: 256, 256: 256}

# ---------------------------------------------------------------- installer
def _brand_panel(w, h):
    """Night-teal panel with lattice, brass-ringed crest and the bilingual wordmark (no fonts needed)."""
    cx = w / 2
    lat_scale, ar_scale = 0.2, 0.17
    return (f'<rect width="{w}" height="{h}" fill="{NIGHT}"/>'
            f'<rect width="{w}" height="{h}" fill="url(#latD)" opacity=".2" mask="url(#fadeMask)"/>'
            f'<rect x="{cx - 35}" y="72" width="70" height="70" rx="17" fill="none" stroke="{BRASS}" stroke-width="1.5"/>'
            f'<rect x="{cx - 32}" y="75" width="64" height="64" rx="15" fill="{TEAL}"/>'
            + placed(qaf("#FFFFFF"), cx - 32, 75, 64) +
            f'<g transform="translate({cx - LATIN_W * lat_scale / 2:.2f} 162) scale({lat_scale})">{latin("#EAF2EF")}</g>'
            f'<g transform="translate({cx - (AR_LEFT + AR_RIGHT) * ar_scale / 2:.2f} 202) scale({ar_scale})">{arabic("#EAF2EF")}</g>')

def _panel_defs():
    return ('<defs>' + lattice("latD", "#2FC9A0") +
            '<radialGradient id="fadeC" cx=".5" cy=".42" r=".75"><stop offset="0" stop-color="#fff" stop-opacity="0"/>'
            '<stop offset=".5" stop-color="#fff" stop-opacity=".55"/><stop offset="1" stop-color="#fff" stop-opacity="1"/></radialGradient>'
            '<mask id="fadeMask" maskContentUnits="objectBoundingBox"><rect width="1" height="1" fill="url(#fadeC)"/></mask>'
            '<linearGradient id="fadeR" x1="0" x2="1"><stop offset="0" stop-color="#fff" stop-opacity="0"/>'
            '<stop offset="1" stop-color="#fff" stop-opacity="1"/></linearGradient>'
            '<mask id="fadeRMask" maskUnits="userSpaceOnUse" x="300" y="0" width="193" height="58">'
            '<rect x="300" width="193" height="58" fill="url(#fadeR)"/></mask>'
            + lattice("latL", ACCENT) + '</defs>')

# WiX dialog: 493x312; WiX writes the Welcome/Finish text on the white right part (x >= 164).
WIX_DIALOG = ('<svg xmlns="http://www.w3.org/2000/svg" width="493" height="312" viewBox="0 0 493 312">' + _panel_defs() +
              '<rect width="493" height="312" fill="#FFFFFF"/>'
              '<svg width="164" height="312" viewBox="0 0 164 312">' + _brand_panel(164, 312) + '</svg></svg>\n')
# NSIS welcome/finish bitmap: 164x314, the same panel.
NSIS_WIZARD = ('<svg xmlns="http://www.w3.org/2000/svg" width="164" height="314" viewBox="0 0 164 314">' + _panel_defs() +
               _brand_panel(164, 314) + '</svg>\n')
# WiX banner: 493x58; WiX writes the page title on the left, so the art stays right of x=300.
WIX_BANNER = ('<svg xmlns="http://www.w3.org/2000/svg" width="493" height="58" viewBox="0 0 493 58">' + _panel_defs() +
              f'<rect width="493" height="58" fill="{SAND}"/>'
              '<rect x="300" width="193" height="58" fill="url(#latL)" opacity=".28" mask="url(#fadeRMask)"/>'
              f'<rect x="440" y="11" width="36" height="36" rx="8.5" fill="{TEAL}"/>' + placed(qaf("#FFFFFF"), 440, 11, 36) +
              '</svg>\n')
# Inno Setup 6 interior header small bitmap: 55x55, white background with emerald-teal ق tile.
INNO_SMALL = ('<svg xmlns="http://www.w3.org/2000/svg" width="55" height="55" viewBox="0 0 256 256">'
              '<rect width="256" height="256" fill="#FFFFFF"/>'
              f'<rect x="16" y="16" width="224" height="224" rx="50" fill="{TEAL}"/>'
              + placed(qaf("#FFFFFF"), 16, 16, 224) + '</svg>\n')
INSTALLER = {
    "wix-dialog.svg": WIX_DIALOG,
    "wix-banner.svg": WIX_BANNER,
    "nsis-wizard.svg": NSIS_WIZARD,
    "inno-small.svg": INNO_SMALL,
}
BMP_OUT = {
    "wix-dialog.svg": ("qafl-wix-dialog.bmp", 493, 312),
    "wix-banner.svg": ("qafl-wix-banner.bmp", 493, 58),
    "nsis-wizard.svg": ("qafl-nsis-wizard.bmp", 164, 314),
    "inno-small.svg": ("qafl-inno-small.bmp", 55, 55),
}

# ---------------------------------------------------------------- Android vector drawables
GPL = """<?xml version="1.0" encoding="utf-8"?>
<!--
    Copyright (C) 2026 Qafl contributors

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 2 or (at your option)
    version 3 of the License.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
-->
"""

def _disc(x, y, r):
    return f"M{x - r:g},{y:g} a{r:g},{r:g} 0 1,0 {2 * r:g},0 a{r:g},{r:g} 0 1,0 {-2 * r:g},0 Z"

def _pill(x, y, w, h, r):
    return (f"M{x + r:g},{y:g} H{x + w - r:g} A{r:g},{r:g} 0 0,1 {x + w:g},{y + r:g} V{y + h - r:g} "
            f"A{r:g},{r:g} 0 0,1 {x + w - r:g},{y + h:g} H{x + r:g} A{r:g},{r:g} 0 0,1 {x:g},{y + h - r:g} "
            f"V{y + r:g} A{r:g},{r:g} 0 0,1 {x + r:g},{y:g} Z")

def _fill(data, color):
    return f'<path\n    android:fillColor="{color}"\n    android:pathData="{data}" />\n'

def _line(data, color, width):
    return (f'<path\n    android:pathData="{data}"\n    android:strokeColor="{color}"\n'
            f'    android:strokeWidth="{width}"\n    android:strokeLineCap="round" />\n')

def _indent(text, by):
    return "".join(" " * by + line + "\n" for line in text.splitlines())

def vd_mark(g, color, dots, locked=False):
    x, y, r = g["ring"]
    body = _line(_disc(x, y, r), color, g["stroke"]) + _line(g["bowl"], color, g["stroke"])
    if locked:
        bx, by, bw, bh = g["bolt"]
        body += _fill(_pill(bx, by, bw, bh, bh / 2), BOLT)
        if g["hole"]:
            body += "".join(_fill(_disc(cx, cy, g["hole"]), LOCKED) for cx, cy in g["dots"])
        return body
    return body + "".join(_fill(_disc(cx, cy, g["dot"]), dots) for cx, cy in g["dots"])

def vd(note, dp, body, viewport=256):
    return (GPL + f"<!-- {note}\n     Written by docs/design/qafl-logo/tools/build_brand_assets.py: change the shapes there. -->\n"
            '<vector xmlns:android="http://schemas.android.com/apk/res/android"\n'
            f'    android:width="{dp}dp"\n    android:height="{dp}dp"\n'
            f'    android:viewportWidth="{viewport}"\n    android:viewportHeight="{viewport}">\n'
            + _indent(body, 4) + "</vector>\n")

def vd_group(attrs, body):
    return "<group\n" + "\n".join(f'    android:{k}="{v}"' for k, v in attrs) + ">\n" + _indent(body, 4) + "</group>\n"

def vd_tile(g, fill, mark):
    return _fill(_pill(0, 0, 256, 256, g["rx"]), fill) + mark

ANDROID = {
    "qafl_logo.xml": vd("The Qafl logo above 24 dp, path for path from qafl-app.svg.", 96,
                        vd_tile(MASTER, TEAL, vd_mark(MASTER, "#FFFFFF", MINT))),
    "qafl_logo_small.xml": vd("The Qafl logo for 16 to 24 dp, path for path from qafl-app-small.svg.", 24,
                              vd_tile(SMALL, TEAL, vd_mark(SMALL, "#FFFFFF", MINT))),
    "qafl_logo_locked.xml": vd("The Qafl logo with the bolt closed, path for path from qafl-app-locked.svg.", 96,
                               vd_tile(MASTER, LOCKED, vd_mark(MASTER, "#FFFFFF", MINT, locked=True))),
    # The launcher's visible 72 dp shows the master tile exactly: 256 units to 72 dp at an 18 dp inset.
    # The monochrome layer uses this file too; the system only reads its shape.
    "ic_launcher_foreground.xml": vd("The mark of qafl-app.svg without its tile, inside the 66 dp safe zone.", 108,
        vd_group([("scaleX", "0.28125"), ("scaleY", "0.28125"), ("translateX", "18"), ("translateY", "18")],
                 vd_mark(MASTER, "#FFFFFF", MINT)), viewport=108),
    "ic_qs_tile.xml": vd("Quick Settings tile: the small mark alone. The system draws the tile and tints this.", 24,
        vd_group([("pivotX", "128"), ("pivotY", "128"), ("scaleX", "1.2"), ("scaleY", "1.2")],
                 vd_mark(SMALL, "#FFFFFF", "#FFFFFF"))),
}

# ---------------------------------------------------------------- copies under other names
def copies():
    hicolor = os.path.join(ROOT, "share", "icons", "application", "scalable")
    site = os.path.join(ROOT, "docs", "site", "assets")
    return {
        os.path.join(site, "qafl-logo.svg"): APP["qafl-app.svg"],
        os.path.join(site, "qafl-logo-small.svg"): APP["qafl-app-small.svg"],
        os.path.join(hicolor, "apps", "keepassxc.svg"): APP["qafl-app.svg"],
        os.path.join(hicolor, "apps", "keepassxc-locked.svg"): TRAY["qafl-tray-dark-locked.svg"],
        os.path.join(hicolor, "apps", "keepassxc-unlocked.svg"): TRAY["qafl-tray-dark-unlocked.svg"],
        os.path.join(hicolor, "apps", "keepassxc-monochrome-dark.svg"): TRAY["qafl-tray-dark-unlocked.svg"],
        os.path.join(hicolor, "apps", "keepassxc-monochrome-dark-locked.svg"): TRAY["qafl-tray-dark-locked.svg"],
        os.path.join(hicolor, "apps", "keepassxc-monochrome-light.svg"): TRAY["qafl-tray-light-unlocked.svg"],
        os.path.join(hicolor, "apps", "keepassxc-monochrome-light-locked.svg"): TRAY["qafl-tray-light-locked.svg"],
        os.path.join(hicolor, "mimetypes", "application-x-keepassxc.svg"): KDBX[256],
    }

# ---------------------------------------------------------------- output
def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)

def rsvg():
    exe = os.environ.get("RSVG_CONVERT") or shutil.which("rsvg-convert")
    if not exe:
        sys.exit("rsvg-convert not found; set RSVG_CONVERT or run with --svg-only")
    return exe

def render(exe, svg_path, w, h):
    from PIL import Image
    png = subprocess.run([exe, "-w", str(w), "-h", str(h), svg_path], check=True, capture_output=True).stdout
    return Image.open(io.BytesIO(png)).convert("RGBA")

def main():
    for name, text in {**APP, **WORDMARKS, **TRAY}.items():
        write(os.path.join(LOGO, name), text)
    for path, text in copies().items():
        write(path, text)
    for name, text in ANDROID.items():
        write(os.path.join(ROOT, "mobile", "android", "app", "src", "main", "res", "drawable", name), text)
    for size, text in KDBX.items():
        write(os.path.join(LOGO, "kdbx", f"qafl-kdbx-{size}.svg"), text)
    for name, text in INSTALLER.items():
        write(os.path.join(LOGO, "installer", name), text)
    if "--svg-only" in sys.argv:
        return
    exe = rsvg()
    images = [render(exe, os.path.join(LOGO, "kdbx", f"qafl-kdbx-{tier}.svg"), px, px) for px, tier in ICO_SIZES.items()]
    images[-1].save(os.path.join(LOGO, "qafl-kdbx.ico"), format="ICO",
                    sizes=[(s, s) for s in ICO_SIZES], append_images=images[:-1])
    from PIL import Image
    for name, (out, w, h) in BMP_OUT.items():
        img = render(exe, os.path.join(LOGO, "installer", name), w, h)
        flat = Image.new("RGB", img.size, "#FFFFFF")
        flat.paste(img, mask=img.split()[3])
        flat.save(os.path.join(WINDOWS, out), format="BMP")
    print("brand assets written")

if __name__ == "__main__":
    main()
