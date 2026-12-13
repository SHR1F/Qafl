#!/usr/bin/env python3
"""Build every Qafl brand asset from one set of shapes.

Writes (paths relative to the repo root):
  docs/design/qafl-logo/qafl-wordmark-{light,dark}[-english|-arabic].svg
  docs/design/qafl-logo/qafl-tray-{light,dark}-{locked,unlocked}.svg
  docs/design/qafl-logo/qafl-app-small.svg   (the app tile for 16 to 24 px; also copied to docs/site/assets)
      "light"/"dark" = glyph colour. Icons::trayIcon() picks "light" when the taskbar is dark.
  docs/design/qafl-logo/kdbx/qafl-kdbx-{256,48,32,16}.svg  + docs/design/qafl-logo/qafl-kdbx.ico
  docs/design/qafl-logo/installer/*.svg  + share/windows/qafl-wix-{banner,dialog}.bmp, qafl-nsis-wizard.bmp

Raster files need rsvg-convert (MSYS2: pacman -S mingw-w64-ucrt-x86_64-librsvg) and Pillow.
Set RSVG_CONVERT if rsvg-convert is not on PATH. Run with --svg-only to skip rasters.

The app tile (qafl-app.svg and its generated qafl.ico) is not changed here;
TILE below copies its geometry so the wordmark matches it.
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
def qaf(color):
    """The ق glyph of the app tile, in a 256 box."""
    return (f'<g transform="translate(128 134) scale(0.86) translate(-128 -134)">'
            f'<circle cx="166" cy="104" r="28" fill="none" stroke="{color}" stroke-width="26"/>'
            f'<path d="M194 104 V146 A66 66 0 0 1 62 146 V128" fill="none" stroke="{color}" stroke-width="28" stroke-linecap="round"/>'
            f'<circle cx="140" cy="44" r="16" fill="{color}"/><circle cx="184" cy="44" r="16" fill="{color}"/></g>')

def placed(inner, x, y, size):
    return f'<g transform="translate({x} {y}) scale({size / 256:.6g})">{inner}</g>'

TILE = f'<rect width="256" height="256" rx="58" fill="{TEAL}"/>' + qaf("#FFFFFF")

# The small version of the app tile, for 16 to 24 px (title bar, taskbar list, favicon, ICO frames 16/20/24).
# Same shape and colours; the glyph is drawn a little larger with heavier strokes and dots, so the bowl
# stays open and the two dots stay apart at 16 px, where the master's 22 px strokes blur to 1.4 px.
def qaf_small(color):
    return (f'<g transform="translate(128 134) scale(0.92) translate(-128 -134)">'
            f'<circle cx="166" cy="104" r="28" fill="none" stroke="{color}" stroke-width="32"/>'
            f'<path d="M194 104 V146 A66 66 0 0 1 62 146 V128" fill="none" stroke="{color}" stroke-width="34" stroke-linecap="round"/>'
            f'<circle cx="139" cy="44" r="19" fill="{color}"/><circle cx="185" cy="44" r="19" fill="{color}"/></g>')

APP_SMALL = ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 256 256">'
             f'<rect width="256" height="256" rx="56" fill="{TEAL}"/>' + qaf_small("#FFFFFF") + '</svg>\n')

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

# ---------------------------------------------------------------- tray (emerald-teal ق tile + crisp lock badge)
def tray_unlocked(dark_taskbar):
    """Full emerald-teal ق app tile for the system tray, with a subtle mint rim on dark taskbars."""
    rim = '<rect x="8" y="8" width="240" height="240" rx="56" fill="none" stroke="#2FC9A0" stroke-opacity=".42" stroke-width="6"/>' if dark_taskbar else ''
    return ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 256 256">'
            f'<rect x="8" y="8" width="240" height="240" rx="56" fill="{TEAL}"/>'
            + rim + placed(qaf("#FFFFFF"), 8, 8, 240) + '</svg>\n')

def tray_locked(dark_taskbar):
    """Emerald-teal ق tile with a high-contrast warm-amber lock badge at bottom-right (crisp at 16–32 px)."""
    rim = '<rect x="8" y="8" width="240" height="240" rx="56" fill="none" stroke="#2FC9A0" stroke-opacity=".42" stroke-width="6"/>' if dark_taskbar else ''
    ring_color = "#0D1919" if dark_taskbar else "#FFFFFF"
    badge = (f'<circle cx="196" cy="196" r="60" fill="{ring_color}"/>'
             '<circle cx="196" cy="196" r="46" fill="#E8A317"/>'
             '<path d="M180 192 v-9 a16 16 0 0 1 32 0 v9" fill="none" stroke="#1A1D1F" stroke-width="10" stroke-linecap="round"/>'
             '<rect x="172" y="191" width="48" height="34" rx="8" fill="#1A1D1F"/>')
    return ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 256 256">'
            f'<rect x="8" y="8" width="240" height="240" rx="56" fill="{TEAL}"/>'
            + rim + placed(qaf("#FFFFFF"), 8, 8, 240) + badge + '</svg>\n')

TRAY = {
    "qafl-tray-light-locked.svg": tray_locked(True),
    "qafl-tray-light-unlocked.svg": tray_unlocked(True),
    "qafl-tray-dark-locked.svg": tray_locked(False),
    "qafl-tray-dark-unlocked.svg": tray_unlocked(False),
}

# ---------------------------------------------------------------- .kdbx document icon
PAGE = "M48 16 H170 L216 62 V228 a12 12 0 0 1 -12 12 H48 a12 12 0 0 1 -12 -12 V28 a12 12 0 0 1 12 -12Z"

def kdbx(tile_x, tile_y, tile, radius, band):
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
            + placed(qaf("#FFFFFF"), tile_x, tile_y, tile) + '</svg>\n')

# Each tier is hand-sized for its pixel range: the tile grows as the icon shrinks, the lattice only shows at 48 px+.
KDBX = {
    256: kdbx(76, 118, 100, 24, True),
    48: kdbx(70, 112, 112, 26, True),
    32: kdbx(62, 104, 128, 30, False),
    16: kdbx(52, 92, 152, 34, False),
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
    for name, text in {**WORDMARKS, **TRAY, "qafl-app-small.svg": APP_SMALL}.items():
        write(os.path.join(LOGO, name), text)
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
