#!/usr/bin/env python3
"""
Qafl design tokens: WCAG 2.1 contrast and CIE76 tile separation.

Single source of truth for the color tokens in DESIGN.md. Run:
    python docs/design/contrast_check.py
Exits non-zero if any required pair fails.

Thresholds (WCAG 2.1):
  text  = 4.5:1  (SC 1.4.3, normal-size text)
  ui    = 3.0:1  (SC 1.4.11, control boundaries, focus indicators, icons that carry meaning)
Disabled text and purely decorative dividers are exempt (WCAG) and are reported as info only.
High contrast themes require 7:1 for text (including disabled text) and 4.5:1 for UI.
"""
from pathlib import Path
import re
import sys

THEMES = {
    "cool light": {
        "bg.window": "#F6F7F7",
        "bg.shell": "#F9FAFA",
        "bg.surface": "#FFFFFF",
        "bg.surface-alt": "#F9FAFA",
        "bg.surface2": "#F9FAFA",
        "bg.elevated": "#FFFFFF",
        "bg.control": "#F0F2F3",
        "bg.control-hover": "#E7EAEC",
        "border.subtle": "#E4E7E9",
        "border.strong": "#CDD2D6",
        "border.input": "#80898F",
        "text.primary": "#1A1D1F",
        "text.secondary": "#596167",
        "text.selected-secondary": "#596167",
        "text.placeholder": "#687076",
        "text.disabled": "#B3B9BE",
        "icon.disabled": "#9AA1A7",
        "accent.default": "#007866",
        "accent.hover": "#00695A",
        "accent.on": "#FFFFFF",
        "accent.subtle": "#DDF3EC",
        "accent.subtle-text": "#0A5C4E",
        "accent.selected": "#C6E6DA",
        "chip.bg": "#D6EEE6",
        "danger": "#C23434",
        "warning": "#8F5B00",
        "warning.icon": "#B87500",
        "info": "#1F6FB2",
        "banner.danger": "#FBEAEA",
        "banner.warning": "#FBF2DE",
        "banner.info": "#E6F0F9",
        "success": "#007866",
        "banner.success": "#E3F3EE",
        "success.text": "#0A5C4E",
        "favorite.star": "#007866",
        "brass": "#8A6A28",
        "pw.letter": "#1B1814",
        "pw.digit": "#0E5FA8",
        "pw.symbol": "#A8336F",
        "logo.plate": "#FFFFFF",
        "logo.plate-border": "#DFD8CC",
    },
    "cool dark": {
        "bg.window": "#151719",
        "bg.shell": "#181A1C",
        "bg.surface": "#1C1F21",
        "bg.surface-alt": "#1F2224",
        "bg.surface2": "#1F2224",
        "bg.elevated": "#24282B",
        "bg.control": "#262A2D",
        "bg.control-hover": "#2E3337",
        "border.subtle": "#2A2F32",
        "border.strong": "#3A4044",
        "border.input": "#6C747A",
        "text.primary": "#E7E9EA",
        "text.secondary": "#9CA4A9",
        "text.selected-secondary": "#B3BBC0",
        "text.placeholder": "#8A9297",
        "text.disabled": "#4F565B",
        "icon.disabled": "#4F565B",
        "accent.default": "#2CC9A0",
        "accent.hover": "#49D8B2",
        "accent.on": "#04261C",
        "accent.subtle": "#16382F",
        "accent.subtle-text": "#A7F0D6",
        "accent.selected": "#1D4A3E",
        "chip.bg": "#1B4438",
        "danger": "#F47C7C",
        "warning": "#F2C14E",
        "warning.icon": "#F2C14E",
        "info": "#6CB2F0",
        "banner.danger": "#3A1F20",
        "banner.warning": "#3B2A14",
        "banner.info": "#1A2C3D",
        "success": "#2CC9A0",
        "banner.success": "#173A31",
        "success.text": "#2CC9A0",
        "favorite.star": "#2CC9A0",
        "brass": "#CDB27A",
        "pw.letter": "#ECF3F1",
        "pw.digit": "#8EC5FF",
        "pw.symbol": "#F4A6CC",
        "logo.plate": "#F7F5F0",
        "logo.plate-border": "#2A3E3E",
    },
}

THEMES["warm light"] = {
    **THEMES["cool light"],
    "bg.window": "#F7F4EE",
    "bg.shell": "#F8F5EE",
    "bg.surface": "#FFFDF9",
    "bg.surface-alt": "#F5F1E9",
    "bg.surface2": "#F5F1E9",
    "bg.elevated": "#FFFDF9",
    "bg.control": "#EFE9DF",
    "bg.control-hover": "#E6DED1",
    "border.subtle": "#E8E1D5",
    "border.strong": "#D3C8B6",
    "border.input": "#857B6C",
    "text.primary": "#1F1B16",
    "text.secondary": "#5E574D",
    "text.selected-secondary": "#5E574D",
    "text.placeholder": "#6B6357",
    "accent.default": "#007866",
    "accent.hover": "#00695A",
    "accent.subtle": "#DDF1E9",
    "accent.selected": "#CDE9DE",
    "danger": "#A6261C",
    "banner.danger": "#FBE4E1",
    "warning": "#7A4B00",
    "banner.warning": "#FBEFD3",
    "warning.icon": "#A86C00",
    "favorite.star": "#8A6A28",
    "brass": "#8A6A28",
}
THEMES["night dark"] = {
    **THEMES["cool dark"],
    "bg.window": "#0D1919",
    "bg.shell": "#0F1C1C",
    "bg.surface": "#122121",
    "bg.surface-alt": "#182A2A",
    "bg.surface2": "#182A2A",
    "bg.elevated": "#182A2A",
    "bg.control": "#1E3333",
    "bg.control-hover": "#284141",
    "border.subtle": "#223737",
    "border.strong": "#2E4545",
    "border.input": "#6F837F",
    "text.primary": "#E6EEEC",
    "text.secondary": "#9DB1AD",
    "text.selected-secondary": "#B4C7C3",
    "text.placeholder": "#8FA39F",
    "accent.default": "#2CC9A0",
    "accent.hover": "#49D8B2",
    "accent.on": "#04261C",
    "accent.subtle": "#16382F",
    "accent.selected": "#174337",
    "danger": "#F6A29A",
    "banner.danger": "#3A1D1B",
    "banner.warning": "#33290F",
    "warning": "#F2C14E",
    "warning.icon": "#F2C14E",
    "info": "#6CB7F5",
    "favorite.star": "#CDB27A",
    "brass": "#CDB27A",
}

ACCENT_PRESETS = {
    "light": {
        "teal": {
            "accent.default": "#007866",
            "accent.hover": "#00695A",
            "accent.on": "#FFFFFF",
            "accent.subtle": "#DDF1E9",
            "accent.subtle-text": "#0A5C4E",
            "accent.selected": "#CDE9DE",
            "chip.bg": "#D6EEE6",
        },
        "blue": {
            "accent.default": "#1B5EB8",
            "accent.hover": "#154D99",
            "accent.on": "#FFFFFF",
            "accent.subtle": "#EFF6FE",
            "accent.subtle-text": "#124385",
            "accent.selected": "#CDE2FB",
            "chip.bg": "#D6E8FC",
        },
        "indigo": {
            "accent.default": "#4A46B8",
            "accent.hover": "#3C389C",
            "accent.on": "#FFFFFF",
            "accent.subtle": "#F4F3FE",
            "accent.subtle-text": "#36328E",
            "accent.selected": "#DCDCF9",
            "chip.bg": "#E0DFF9",
        },
        "slate": {
            "accent.default": "#435361",
            "accent.hover": "#34424E",
            "accent.on": "#FFFFFF",
            "accent.subtle": "#E4E9ED",
            "accent.subtle-text": "#2C3843",
            "accent.selected": "#D8E0E6",
            "chip.bg": "#DEE4E9",
        },
    },
    "dark": {
        "teal": {
            "accent.default": "#2CC9A0",
            "accent.hover": "#49D8B2",
            "accent.on": "#04261C",
            "accent.subtle": "#16382F",
            "accent.subtle-text": "#A7F0D6",
            "accent.selected": "#174337",
            "chip.bg": "#1B4438",
        },
        "blue": {
            "accent.default": "#6BB0FF",
            "accent.hover": "#8CC3FF",
            "accent.on": "#081E38",
            "accent.subtle": "#122642",
            "accent.subtle-text": "#BFE0FF",
            "accent.selected": "#1C3B5E",
            "chip.bg": "#1A3757",
        },
        "indigo": {
            "accent.default": "#9B96FF",
            "accent.hover": "#B3AFFF",
            "accent.on": "#141142",
            "accent.subtle": "#262352",
            "accent.subtle-text": "#D5D3FF",
            "accent.selected": "#302C66",
            "chip.bg": "#2B285C",
        },
        "slate": {
            "accent.default": "#9EB3C4",
            "accent.hover": "#B6C8D6",
            "accent.on": "#121B22",
            "accent.subtle": "#24313B",
            "accent.subtle-text": "#D2E0EB",
            "accent.selected": "#2D3D4A",
            "chip.bg": "#293844",
        },
    },
}

LIGHT_TILES = {
    "lagoon": ("#CBE6EE", "#0F5566"),
    "blue": ("#D8E8F9", "#194D7F"),
    "indigo": ("#E0E5FB", "#393E88"),
    "violet": ("#EEE5FA", "#5B3A8A"),
    "pink": ("#F8E3EF", "#822F63"),
    "red": ("#FADCD8", "#8A2E28"),
    "orange": ("#FCDFC6", "#7A3D0C"),
    "green": ("#DCEFD6", "#2F5A26"),
}
TILE_COLORS = {
    "cool light": LIGHT_TILES,
    "warm light": {**LIGHT_TILES, "red": ("#FADAD6", "#8A2E28")},
    "cool dark": {
        "lagoon": ("#1D4A5A", "#B9E6F5"),
        "blue": ("#22384C", "#B2D9FD"),
        "indigo": ("#2B3153", "#C6CEFF"),
        "violet": ("#3C2C4B", "#E2C4F7"),
        "pink": ("#492D41", "#F4BCD9"),
        "red": ("#4B302F", "#F5C1BE"),
        "orange": ("#493521", "#F5D0A3"),
        "green": ("#303E29", "#C9E6BD"),
    },
}
TILE_COLORS["night dark"] = {
    **TILE_COLORS["cool dark"],
    "blue": ("#1F3B55", "#B2D9FD"),
    "violet": ("#382D52", "#DCC8FF"),
    "red": ("#4A2A2A", "#F6B8B2"),
    "green": ("#2F4526", "#C9E6BD"),
}
for theme, colors in TILE_COLORS.items():
    for hue, (bg, fg) in colors.items():
        THEMES[theme][f"tile.{hue}.bg"] = bg
        THEMES[theme][f"tile.{hue}.fg"] = fg

# The lock's own colours (QaflTokens.h BrandTokens): text and marks on the door, in both themes.
BRAND_PAIRS = [
    ("#D5F2E7", "#0A4A40", 4.5, "text on the door"), ("#D5F2E7", "#12604F", 4.5, "text on a raised door part"),
    ("#D5F2E7", "#0B3D35", 4.5, "text on the door, dark"), ("#D5F2E7", "#14564A", 4.5, "raised door part, dark"),
    ("#5FE0BD", "#0A4A40", 4.5, "bolt and countdown on the door"), ("#5FE0BD", "#0B3D35", 4.5, "the same, dark"),
    ("#FFC94D", "#0A4A40", 3.0, "a pin that is up"), ("#7CF0D0", "#0B7F63", 3.0, "the logo's pins on its tile"),
    ("#FFFFFF", "#0B7F63", 4.5, "the logo's letter on its tile"),
]

TILE_SEPARATION = {"bg.window": 11, "bg.surface": 11, "accent.subtle": 7}
TEXT, UI, INFO = 4.5, 3.0, 0.0
BGS_MAIN = ["bg.window", "bg.shell", "bg.surface", "bg.surface-alt", "bg.surface2", "bg.elevated"]
BGS_ALL = BGS_MAIN + ["bg.control", "bg.control-hover"]

PAIRS = []  # (fg, bg, min, label)
for bg in BGS_ALL:
    PAIRS.append(("text.primary", bg, TEXT, "body text"))
    PAIRS.append(("text.secondary", bg, TEXT, "secondary text"))
for bg in ["bg.surface", "bg.surface-alt", "bg.surface2", "bg.window"]:
    PAIRS.append(("text.placeholder", bg, TEXT, "placeholder"))
for bg in BGS_ALL:
    PAIRS.append(("warning.icon", bg, UI, "warning icon badge (graphic)"))
for bg in BGS_MAIN:
    PAIRS.append(("accent.default", bg, TEXT, "link / accent text"))
    PAIRS.append(("accent.default", bg, UI, "focus ring / checked control"))
    PAIRS.append(("border.input", bg, UI, "input/checkbox boundary"))
    for s in ["danger", "warning", "info"]:
        PAIRS.append((s, bg, TEXT, f"{s} text"))
PAIRS += [
    ("brass", "bg.window", UI, "About crest border"),
    ("accent.on", "accent.default", TEXT, "primary button label"),
    ("accent.on", "accent.hover", TEXT, "primary button label (hover)"),
    ("accent.subtle-text", "accent.subtle", TEXT, "selected row text"),
    ("text.primary", "accent.subtle", TEXT, "selected row secondary-free text"),
    ("text.selected-secondary", "accent.subtle", TEXT, "selected row metadata"),
    # Batch 2 (owner feedback): stronger row selection + leading accent bar; tag chips; toggles.
    ("text.primary", "accent.selected", TEXT, "selected row text"),
    ("accent.subtle-text", "accent.selected", TEXT, "selected row accent text"),
    ("text.selected-secondary", "accent.selected", TEXT, "selected row metadata"),
    ("accent.default", "accent.selected", UI, "selection bar on selected row"),
    ("text.primary", "chip.bg", TEXT, "tag chip label"),
    ("accent.subtle-text", "chip.bg", TEXT, "tag chip delete x (small glyph, held to text level)"),
    ("accent.subtle-text", "accent.subtle", TEXT, "toggle button (on) label"),
    ("accent.default", "accent.subtle", UI, "toggle button (on) border"),
    ("danger", "banner.danger", TEXT, "error banner text"),
    ("warning", "banner.warning", TEXT, "warning banner text"),
    ("info", "banner.info", TEXT, "info banner text"),
    ("success.text", "banner.success", TEXT, "success badge text"),
    ("text.primary", "banner.danger", TEXT, "error banner body"),
    ("text.primary", "banner.warning", TEXT, "warning banner body"),
    ("text.primary", "banner.info", TEXT, "info banner body"),
    ("text.disabled", "bg.surface", INFO, "disabled text (exempt)"),
    ("icon.disabled", "bg.window", INFO, "disabled toolbar icon (exempt)"),
    ("border.subtle", "bg.surface", INFO, "divider (decorative, exempt)"),
    ("border.strong", "bg.surface", INFO, "container outline (decorative, exempt)"),
    # Item card hairline (v1.1): border.subtle in Light, border.strong in Dark, both on bg.elevated.
    ("border.subtle", "bg.elevated", INFO, "item card hairline, light (decorative, exempt)"),
    ("border.strong", "bg.elevated", INFO, "item card hairline, dark (decorative, exempt)"),
]
for role in ("letter", "digit", "symbol"):
    PAIRS.append((f"pw.{role}", "bg.surface", TEXT, "password syntax"))
for hue in TILE_COLORS["warm light"]:
    PAIRS.append((f"tile.{hue}.fg", f"tile.{hue}.bg", TEXT, "letter tile"))

# Keep this list in the order of the Tokens fields. Check the shipped high contrast
# values directly so a palette edit cannot leave the CI check testing a stale copy.
HIGH_CONTRAST_KEYS = """
bg.window bg.shell bg.surface bg.surface-alt bg.surface2 bg.elevated bg.control bg.control-hover bg.tooltip
border.subtle border.strong border.input
text.primary text.secondary text.selected-secondary text.placeholder text.disabled
accent.default accent.hover accent.on accent.subtle accent.subtle-text
accent.selected chip.bg
danger warning warning.icon info
banner.danger banner.warning banner.info
success banner.success
success.text
health.critical health.bad health.weak health.ok health.excellent
icon.disabled
favorite.star brass
pw.letter pw.digit pw.symbol
logo.plate logo.plate-border
""".split()
HIGH_CONTRAST_SURFACES = BGS_ALL + [
    "bg.tooltip", "accent.subtle", "accent.selected", "chip.bg",
    "banner.danger", "banner.warning", "banner.info", "banner.success",
]
HIGH_CONTRAST_TEXT = (
    "text.primary", "text.secondary", "text.selected-secondary", "text.placeholder", "text.disabled",
    "accent.default", "accent.hover", "accent.subtle-text", "danger", "warning", "info", "success", "success.text",
)
HIGH_CONTRAST_UI = (
    "border.subtle", "border.strong", "border.input", "accent.default", "warning.icon", "icon.disabled",
    "favorite.star", "brass", "health.critical", "health.bad", "health.weak", "health.ok", "health.excellent",
)


def load_high_contrast_themes():
    header = Path(__file__).resolve().parents[2] / "src/gui/styles/qafl/QaflTokens.h"
    source = header.read_text(encoding="utf-8")
    for scheme in ("Light", "Dark"):
        name = f"high contrast {scheme.lower()}"
        match = re.search(rf"constexpr Tokens HighContrast{scheme}Tokens\{{(.*?)\n\s*\}};", source, re.S)
        if not match:
            raise ValueError(f"Missing {name} tokens")
        block = re.sub(r"//[^\n]*", "", match[1])
        colors = ["#" + value for value in re.findall(r"0x([\da-fA-F]{6})\b", block)]
        hues = TILE_COLORS["warm light"]
        keys = HIGH_CONTRAST_KEYS + [f"tile.{hue}.{role}" for hue in hues for role in ("bg", "fg")]
        if len(keys) != len(colors):
            raise ValueError(f"Unexpected token count in {name}")
        THEMES[name] = dict(zip(keys, colors))
        TILE_COLORS[name] = {hue: (THEMES[name][f"tile.{hue}.bg"], THEMES[name][f"tile.{hue}.fg"]) for hue in hues}


def logo_plate_pairs(name, is_dark=None):
    need = 4.5 if name.startswith("high contrast ") else INFO
    yield "logo.plate-border", "logo.plate", need, "logo plate outline"
    dark = name.endswith("dark") if is_dark is None else is_dark
    edge = "logo.plate" if dark else "logo.plate-border"
    yield edge, "bg.surface", need, "logo plate separation"


def high_contrast_pairs():
    # Cover the existing checks at the higher thresholds, plus the surfaces used by
    # disabled controls, tooltips, badges, banners, checked controls and focus rings.
    yield from ((fg, bg, 7.0 if need == TEXT or fg == "text.disabled" else 4.5, label)
                for fg, bg, need, label in PAIRS)
    for bg in HIGH_CONTRAST_SURFACES:
        yield from ((fg, bg, 7.0, "high contrast text") for fg in HIGH_CONTRAST_TEXT)
        yield from ((fg, bg, 4.5, "high contrast UI") for fg in HIGH_CONTRAST_UI)
    for bg in ("accent.default", "accent.hover"):
        yield "accent.on", bg, 4.5, "focus ring on filled control"


def linear_rgb(hexc):
    h = hexc.lstrip("#")
    out = []
    for i in (0, 2, 4):
        c = int(h[i:i + 2], 16) / 255
        out.append(c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4)
    return out


def lum(hexc):
    r, g, b = linear_rgb(hexc)
    return 0.2126 * r + 0.7152 * g + 0.0722 * b


def ratio(a, b):
    la, lb = lum(a), lum(b)
    hi, lo = max(la, lb), min(la, lb)
    return (hi + 0.05) / (lo + 0.05)


def lab(hexc):
    r, g, b = linear_rgb(hexc)
    # sRGB to XYZ, normalized to the D65 reference white.
    xyz = (
        (0.4124564 * r + 0.3575761 * g + 0.1804375 * b) / 0.95047,
        0.2126729 * r + 0.7151522 * g + 0.0721750 * b,
        (0.0193339 * r + 0.1191920 * g + 0.9503041 * b) / 1.08883,
    )
    d = 6 / 29
    x, y, z = (v ** (1 / 3) if v > d ** 3 else v / (3 * d ** 2) + 4 / 29 for v in xyz)
    return 116 * y - 16, 500 * (x - y), 200 * (y - z)


def delta_e(a, b):
    return sum((x - y) ** 2 for x, y in zip(lab(a), lab(b))) ** 0.5


def check(name, tokens, tile_key=None, is_dark=None):
    fails = 0
    print(f"\n=== {name} ===")
    pairs = high_contrast_pairs() if name.startswith("high contrast ") else PAIRS
    for fg, bg, need, label in (*pairs, *logo_plate_pairs(name, is_dark=is_dark)):
        r = ratio(tokens[fg], tokens[bg])
        if need == INFO:
            status = "info"
        elif r >= need:
            status = "PASS"
        else:
            status = "FAIL"
            fails += 1
        print(f"  {status:4}  {r:5.2f}:1  (need {need or '-':>3})  {fg:<20} {tokens[fg]} on {bg:<17} {tokens[bg]}  {label}")
    for hue, (tile, _) in TILE_COLORS[tile_key or name].items():
        for bg, need in TILE_SEPARATION.items():
            distance = delta_e(tile, tokens[bg])
            passed = distance >= need
            fails += not passed
            status = "PASS" if passed else "FAIL"
            print(f"  {status:4}  {distance:5.2f}    (need {need:>3})  tile.{hue + '.bg':<15} {tile}"
                  f" vs {bg:<17} {tokens[bg]}  CIE76")
    return fails


def main():
    load_high_contrast_themes()
    total = 0
    for name, toks in THEMES.items():
        if name.startswith("high contrast "):
            total += check(name, toks)
            continue
        is_dark = name.endswith("dark")
        polarity = "dark" if is_dark else "light"
        # Check base theme (default) plus all 4 accent presets (16 combinations total).
        total += check(name, toks, tile_key=name, is_dark=is_dark)
        for accent_name, accent_toks in ACCENT_PRESETS[polarity].items():
            merged = {**toks, **accent_toks}
            total += check(f"{name} + {accent_name}", merged, tile_key=name, is_dark=is_dark)
    print("\n== the lock's own colours ==")
    for fg, bg, need, label in BRAND_PAIRS:
        got = ratio(fg, bg)
        total += got < need
        print(f"  {'ok  ' if got >= need else 'FAIL'} {got:5.2f}:1 (need {need})  {fg} on {bg}  {label}")
    print(f"\n{'ALL PASS' if total == 0 else f'{total} FAILURE(S)'}")
    return 1 if total else 0


if __name__ == "__main__":
    sys.exit(main())
