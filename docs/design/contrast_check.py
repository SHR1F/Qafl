#!/usr/bin/env python3
"""
Qafl design tokens: WCAG 2.1 contrast checker.

Single source of truth for the color tokens in DESIGN.md. Run:
    python docs/design/contrast_check.py
Exits non-zero if any required pair fails.

Thresholds (WCAG 2.1):
  text  = 4.5:1  (SC 1.4.3, normal-size text)
  ui    = 3.0:1  (SC 1.4.11, control boundaries, focus indicators, icons that carry meaning)
Disabled text and purely decorative dividers are exempt (WCAG) and are reported as info only.
"""
import sys

THEMES = {
    "light": {
        "bg.window": "#F6F7F7",
        "bg.surface": "#FFFFFF",
        "bg.surface-alt": "#F9FAFA",
        "bg.elevated": "#FFFFFF",
        "bg.control": "#F0F2F3",
        "bg.control-hover": "#E7EAEC",
        "border.subtle": "#E4E7E9",
        "border.strong": "#CDD2D6",
        "border.input": "#80898F",
        "text.primary": "#1A1D1F",
        "text.secondary": "#596167",
        "text.placeholder": "#687076",
        "text.disabled": "#B3B9BE",
        "icon.disabled": "#9AA1A7",
        "accent.default": "#0B7F63",
        "accent.hover": "#096B54",
        "accent.on": "#FFFFFF",
        "accent.subtle": "#E3F3EE",
        "accent.subtle-text": "#075A46",
        "accent.selected": "#C8E7DC",
        "chip.bg": "#D6EEE6",
        "danger": "#C23434",
        "warning": "#8F5B00",
        "warning.icon": "#B87500",
        "info": "#1F6FB2",
        "banner.danger": "#FBEAEA",
        "banner.warning": "#FBF2DE",
        "banner.info": "#E6F0F9",
    },
    "dark": {
        "bg.window": "#151719",
        "bg.surface": "#1C1F21",
        "bg.surface-alt": "#1F2224",
        "bg.elevated": "#24282B",
        "bg.control": "#262A2D",
        "bg.control-hover": "#2E3337",
        "border.subtle": "#2A2F32",
        "border.strong": "#3A4044",
        "border.input": "#6C747A",
        "text.primary": "#E7E9EA",
        "text.secondary": "#9CA4A9",
        "text.placeholder": "#8A9297",
        "text.disabled": "#4F565B",
        "icon.disabled": "#4F565B",
        "accent.default": "#3FBF94",
        "accent.hover": "#5CCFA8",
        "accent.on": "#04261C",
        "accent.subtle": "#173A31",
        "accent.subtle-text": "#A7F0D6",
        "accent.selected": "#173A31",
        "chip.bg": "#1B4438",
        "danger": "#F47C7C",
        "warning": "#F2C14E",
        "warning.icon": "#F2C14E",
        "info": "#6CB2F0",
        "banner.danger": "#3A1F20",
        "banner.warning": "#3B2A14",
        "banner.info": "#1A2C3D",
    },
}

TILE_COLORS = {
    "light": {
        "teal": ("#DBF1EB", "#10594E"),
        "blue": ("#DEECFA", "#194D7F"),
        "indigo": ("#E5E9FC", "#393E88"),
        "violet": ("#EFE4FA", "#593485"),
        "pink": ("#F8E3EF", "#822F63"),
        "red": ("#FAE5E4", "#8A3736"),
        "orange": ("#FAEAD8", "#80460F"),
        "green": ("#E4F1E0", "#345E2C"),
    },
    "dark": {
        "teal": ("#1C3B36", "#A6E7D6"),
        "blue": ("#22384C", "#B2D9FD"),
        "indigo": ("#2B3153", "#C6CEFF"),
        "violet": ("#3C2C4B", "#E2C4F7"),
        "pink": ("#492D41", "#F4BCD9"),
        "red": ("#4B302F", "#F5C1BE"),
        "orange": ("#493521", "#F5D0A3"),
        "green": ("#303E29", "#C9E6BD"),
    },
}
for theme, colors in TILE_COLORS.items():
    for hue, (bg, fg) in colors.items():
        THEMES[theme][f"tile.{hue}.bg"] = bg
        THEMES[theme][f"tile.{hue}.fg"] = fg

# Dark accent: B ("soft", #3FBF94) chosen by the owner 2026-11-27 over A ("bright", #2DD4A0).

TEXT, UI, INFO = 4.5, 3.0, 0.0
BGS_MAIN = ["bg.window", "bg.surface", "bg.surface-alt", "bg.elevated"]
BGS_ALL = BGS_MAIN + ["bg.control", "bg.control-hover"]

PAIRS = []  # (fg, bg, min, label)
for bg in BGS_ALL:
    PAIRS.append(("text.primary", bg, TEXT, "body text"))
    PAIRS.append(("text.secondary", bg, TEXT, "secondary text"))
for bg in ["bg.surface", "bg.surface-alt", "bg.window"]:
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
    ("accent.on", "accent.default", TEXT, "primary button label"),
    ("accent.on", "accent.hover", TEXT, "primary button label (hover)"),
    ("accent.subtle-text", "accent.subtle", TEXT, "selected row text"),
    ("text.primary", "accent.subtle", TEXT, "selected row secondary-free text"),
    ("text.secondary", "accent.subtle", TEXT, "selected row metadata"),
    # Batch 2 (owner feedback): stronger row selection + leading accent bar; tag chips; toggles.
    ("text.primary", "accent.selected", TEXT, "selected row text"),
    ("accent.subtle-text", "accent.selected", TEXT, "selected row accent text"),
    ("text.secondary", "accent.selected", TEXT, "selected row metadata"),
    ("accent.default", "accent.selected", UI, "selection bar on selected row"),
    ("text.primary", "chip.bg", TEXT, "tag chip label"),
    ("accent.subtle-text", "chip.bg", TEXT, "tag chip delete x (small glyph, held to text level)"),
    ("accent.subtle-text", "accent.subtle", TEXT, "toggle button (on) label"),
    ("accent.default", "accent.subtle", UI, "toggle button (on) border"),
    ("danger", "banner.danger", TEXT, "error banner text"),
    ("warning", "banner.warning", TEXT, "warning banner text"),
    ("info", "banner.info", TEXT, "info banner text"),
    ("text.primary", "banner.danger", TEXT, "error banner body"),
    ("text.primary", "banner.warning", TEXT, "warning banner body"),
    ("text.primary", "banner.info", TEXT, "info banner body"),
    ("text.disabled", "bg.surface", INFO, "disabled text (exempt)"),
    ("icon.disabled", "bg.window", INFO, "disabled toolbar icon (exempt)"),
    ("border.subtle", "bg.surface", INFO, "divider (decorative, exempt)"),
    ("border.strong", "bg.surface", INFO, "container outline (decorative, exempt)"),
]
for hue in TILE_COLORS["light"]:
    PAIRS.append((f"tile.{hue}.fg", f"tile.{hue}.bg", TEXT, "letter tile"))


def lum(hexc):
    h = hexc.lstrip("#")
    out = []
    for i in (0, 2, 4):
        c = int(h[i:i + 2], 16) / 255
        out.append(c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4)
    r, g, b = out
    return 0.2126 * r + 0.7152 * g + 0.0722 * b


def ratio(a, b):
    la, lb = lum(a), lum(b)
    hi, lo = max(la, lb), min(la, lb)
    return (hi + 0.05) / (lo + 0.05)


def check(name, tokens):
    fails = 0
    print(f"\n=== {name} ===")
    for fg, bg, need, label in PAIRS:
        r = ratio(tokens[fg], tokens[bg])
        if need == INFO:
            status = "info"
        elif r >= need:
            status = "PASS"
        else:
            status = "FAIL"
            fails += 1
        print(f"  {status:4}  {r:5.2f}:1  (need {need or '-':>3})  {fg:<20} {tokens[fg]} on {bg:<17} {tokens[bg]}  {label}")
    return fails


def main():
    total = 0
    for name, toks in THEMES.items():
        total += check(name, toks)
    print(f"\n{'ALL PASS' if total == 0 else f'{total} FAILURE(S)'}")
    return 1 if total else 0


if __name__ == "__main__":
    sys.exit(main())
