"""Qafl logo concept sheet generator.

Writes original SVG concepts (app icon tile, monochrome tray glyphs in locked/unlocked states,
hand-drawn wordmark) to docs/design/logo-concepts/ and an HTML review sheet next to them.
No fonts and no third-party artwork are used: every shape is drawn here from basic geometry.

Usage: python -I docs/design/make_logo_sheet.py
"""
import os

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "logo-concepts")

TEAL = "#0B7F63"          # accent (light); white on it = 5.0:1 (see contrast_check.py)
TILE_RX = 58              # Windows 11-style rounded square at 256
WHITE = "#FFFFFF"

TASKBAR = {"light taskbar": "#F3F3F3", "dark taskbar": "#1C1C1C"}
TRAY_FG = {"light taskbar": "#1A1D1F", "dark taskbar": "#FFFFFF"}


def circle_path(cx, cy, r):
    """A circle as a path (so it can be combined with evenodd cut-outs)."""
    return f"M{cx - r} {cy} a{r} {r} 0 1 0 {2 * r} 0 a{r} {r} 0 1 0 {-2 * r} 0 Z"


def scaled(body, s, cx=128, cy=128):
    return f'<g transform="translate({cx} {cy}) scale({s}) translate({-cx} {-cy})">{body}</g>'


# ---------------------------------------------------------------------------------------------
# Concepts. Each returns SVG markup in a 256x256 box, drawn in `c` (a color), for a state.
# ---------------------------------------------------------------------------------------------

def concept_a(c, state="locked"):
    """A - Qaf bowl lock: padlock whose body is the bowl of ق; the keyhole is ق's two dots."""
    if state == "locked":
        shackle = "M90 118 V92 A38 38 0 0 1 166 92 V118"
    else:
        shackle = "M90 118 V70 A38 38 0 0 1 166 70 V86"   # lifted, right leg free
    body = ("M52 110 H204 V140 A76 76 0 0 1 52 140 Z "
            + circle_path(128, 136, 14) + " " + circle_path(128, 176, 14))
    return (f'<path d="{shackle}" fill="none" stroke="{c}" stroke-width="26"/>'
            f'<path d="{body}" fill="{c}" fill-rule="evenodd"/>')


def concept_b(c, state="locked"):
    """B - The letter ق: its head loop doubles as a shackle ring; dots above, bowl below."""
    if state == "locked":
        head = f'<circle cx="166" cy="104" r="28" fill="none" stroke="{c}" stroke-width="26"/>'
    else:  # head loop opened at the top-left, like an open shackle
        head = (f'<path d="M140 92 A28 28 0 1 0 172 76" fill="none" stroke="{c}" '
                f'stroke-width="26" stroke-linecap="round"/>')
    bowl = (f'<path d="M194 104 V146 A66 66 0 0 1 62 146 V128" fill="none" stroke="{c}" '
            f'stroke-width="28" stroke-linecap="round"/>')
    dots = (f'<circle cx="140" cy="44" r="16" fill="{c}"/>'
            f'<circle cx="184" cy="44" r="16" fill="{c}"/>')
    return scaled(head + bowl + dots, 0.86, cy=134)


# Square-Kufi ق on a 16x16 grid (one cell = one pixel at 16px), so the 16px icon is pixel-exact.
KUFI_QAF = [  # (x, y, w, h) in grid cells
    (7, 3, 2, 2), (11, 3, 2, 2),              # two dots
    (7, 6, 6, 2), (7, 8, 2, 2), (7, 10, 6, 2),  # head ring (left side) ...
    (11, 8, 2, 2),                            # ... right side, continues into the bowl
    (11, 12, 2, 2), (3, 12, 8, 2),            # bowl bottom
    (3, 8, 2, 4),                             # bowl left side, rising tail
]
KUFI_QAF_OPEN = [r for r in KUFI_QAF if r != (7, 8, 2, 2)]   # unlocked: head ring opened


def concept_c(c, state="locked"):
    """C - Square-Kufi ق: Arabic geometric script on the pixel grid; crisp at 16px."""
    cells = KUFI_QAF if state == "locked" else KUFI_QAF_OPEN
    rects = "".join(f'<rect x="{x*16}" y="{y*16}" width="{w*16}" height="{h*16}"/>' for x, y, w, h in cells)
    return f'<g fill="{c}" shape-rendering="crispEdges">{rects}</g>'


concept_c.tray_scale = 1.0   # keep the pixel grid intact in the tray


def concept_d(c, state="locked"):
    """D - Latin Q + lock (comparison): a round padlock ring whose tail makes it a Q. No keyhole."""
    if state == "locked":
        shackle = "M100 112 V90 A28 28 0 0 1 156 90 V112"
    else:
        shackle = "M100 112 V68 A28 28 0 0 1 156 68 V84"
    body = (f'<path d="{shackle}" fill="none" stroke="{c}" stroke-width="24"/>'
            f'<circle cx="128" cy="150" r="50" fill="none" stroke="{c}" stroke-width="30"/>'
            f'<path d="M150 200 H200" stroke="{c}" stroke-width="30" stroke-linecap="round"/>')
    return scaled(body, 0.9, cy=140)


CONCEPTS = [
    ("A", "Qaf bowl lock", concept_a,
     "Padlock. The body is the bowl of ق; its two dots, stacked, are cut out as the keyhole."),
    ("B", "The letter ق", concept_b,
     "The letter itself. Its head loop doubles as a shackle ring; unlocked opens the loop."),
    ("C", "Square-Kufi ق", concept_c,
     "ق in square Kufi, a traditional geometric Arabic style, built on the 16px pixel grid so it stays crisp."),
    ("D", "Latin Q + lock", concept_d,
     "Comparison: a round padlock whose flat tail turns it into a Q. No keyhole (avoids 1Password)."),
]


def app_icon(fn):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 256 256">'
            f'<rect width="256" height="256" rx="{TILE_RX}" fill="{TEAL}"/>'
            f'{fn(WHITE)}</svg>')


def tray_icon(fn, color, state):
    # Tray glyphs have no tile, so the glyph is drawn larger to fill the 16px square.
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 256 256">'
            f'{scaled(fn(color, state), getattr(fn, "tray_scale", 1.22))}</svg>')


# ---------------------------------------------------------------------------------------------
# Wordmark: hand-drawn monoline letters (no font). Latin "Qafl" and Arabic "قفل" share a
# baseline (y=100), cap/ascender height (y=0) and stroke. Both words end in a tall l / ل.
# ---------------------------------------------------------------------------------------------

def wordmark_latin(c, sw=13):
    s = f'fill="none" stroke="{c}" stroke-width="{sw}" stroke-linecap="round" stroke-linejoin="round"'
    return (f'<g {s}>'
            f'<circle cx="50" cy="50" r="46"/>'                       # Q
            f'<path d="M74 74 L100 100"/>'                            # Q tail
            f'<circle cx="152" cy="68" r="30"/>'                      # a bowl
            f'<path d="M182 38 V100"/>'                               # a stem
            f'<path d="M218 100 V28 A26 26 0 0 1 244 2 H250"/>'       # f
            f'<path d="M204 42 H238"/>'                               # f bar
            f'<path d="M272 0 V100"/>'                                # l
            f'</g>')


def wordmark_arabic(c, sw=13):
    """قفل in a geometric Kufi-like monoline, drawn right to left. Origin box 0..256 wide."""
    s = f'fill="none" stroke="{c}" stroke-width="{sw}" stroke-linecap="round" stroke-linejoin="round"'
    return (f'<g {s}>'
            f'<path d="M232 100 H88"/>'                               # baseline joining the letters
            f'<circle cx="222" cy="78" r="22"/>'                      # ق head (initial form)
            f'<circle cx="150" cy="78" r="22"/>'                      # ف head (medial form)
            f'<path d="M88 0 V100 A38 38 0 0 1 12 100 V88"/>'         # ل final: tall stem + bowl
            f'</g>'
            f'<circle cx="208" cy="30" r="9" fill="{c}"/>'            # ق two dots
            f'<circle cx="236" cy="30" r="9" fill="{c}"/>'
            f'<circle cx="150" cy="30" r="9" fill="{c}"/>')           # ف one dot


def wordmark_svg(fn_icon, color, tile=True):
    """Icon + Qafl + قفل on one line. Height 150 units (descender of ل included)."""
    icon = (f'<g transform="translate(0 -4) scale(0.5)">'
            f'<rect width="256" height="256" rx="{TILE_RX}" fill="{TEAL}"/>{fn_icon(WHITE)}</g>'
            if tile else "")
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="-6 -10 772 160">'
            f'{icon}'
            f'<g transform="translate(156 12)">{wordmark_latin(color)}</g>'
            f'<g transform="translate(464 0)"><path d="M0 -6 V118" stroke="{color}" stroke-opacity=".25" stroke-width="3"/></g>'
            f'<g transform="translate(500 12)">{wordmark_arabic(color)}</g>'
            f'</svg>')


def write(name, svg):
    with open(os.path.join(OUT, name), "w", encoding="utf8", newline="\n") as f:
        f.write(svg)
    return f"logo-concepts/{name}"


def main():
    os.makedirs(OUT, exist_ok=True)
    rows = []
    for key, title, fn, note in CONCEPTS:
        app = write(f"{key}-app.svg", app_icon(fn))
        cells = []
        for bg_name, bg in TASKBAR.items():
            fg = TRAY_FG[bg_name]
            tag = "light" if "light" in bg_name else "dark"
            lk = write(f"{key}-tray-{tag}-locked.svg", tray_icon(fn, fg, "locked"))
            un = write(f"{key}-tray-{tag}-unlocked.svg", tray_icon(fn, fg, "unlocked"))
            cells.append(f"""
            <div class="bar" style="background:{bg};color:{fg}">
              <span class="lbl">{bg_name}</span>
              <img src="{app}" width="16" height="16"><img src="{app}" width="32" height="32">
              <span class="sep"></span>
              <img src="{lk}" width="16" height="16"><img src="{un}" width="16" height="16">
              <span class="lbl">tray: locked · unlocked</span>
            </div>""")
        rows.append(f"""
        <section class="concept">
          <div class="big"><img src="{app}" width="256" height="256"></div>
          <div class="info">
            <h2>{key} · {title}</h2>
            <p>{note}</p>
            {''.join(cells)}
          </div>
        </section>""")

    wm = []
    for key, title, fn, _ in CONCEPTS:
        light = write(f"{key}-wordmark-light.svg", wordmark_svg(fn, TEAL))
        dark = write(f"{key}-wordmark-dark.svg", wordmark_svg(fn, WHITE))
        wm.append(f"""
        <div class="wm"><span class="wmk">{key}</span>
          <div style="background:#FFFFFF"><img src="{light}" height="56"></div>
          <div style="background:#151719"><img src="{dark}" height="56"></div>
        </div>""")

    html = f"""<!doctype html><html><head><meta charset="utf-8"><title>Qafl logo concepts</title>
<style>
 body{{margin:0;padding:24px;background:#F6F7F7;color:#1A1D1F;font:14px "Segoe UI",sans-serif;width:940px}}
 h1{{font-size:22px;margin:0 0 4px}} .sub{{color:#596167;margin:0 0 18px}}
 .concept{{display:flex;gap:24px;background:#fff;border:1px solid #E4E7E9;border-radius:8px;padding:16px;margin-bottom:14px}}
 .big img{{display:block}} .info{{flex:1}} h2{{font-size:17px;margin:2px 0 4px}} p{{margin:0 0 12px;color:#596167}}
 .bar{{display:flex;align-items:center;gap:14px;height:48px;padding:0 14px;border-radius:6px;margin-bottom:8px}}
 .bar img{{image-rendering:auto}} .lbl{{font-size:12px;opacity:.7}} .sep{{width:1px;height:24px;background:currentColor;opacity:.25}}
 .wm{{display:flex;align-items:center;gap:10px;margin-bottom:8px}} .wm>div{{padding:12px 18px;border-radius:8px;border:1px solid #E4E7E9}}
 .wmk{{font-weight:600;width:16px}} .foot{{color:#596167;font-size:12px;margin-top:14px}}
</style></head><body>
<h1>Qafl logo concepts</h1>
<p class="sub">App icon: white symbol on a teal ({TEAL}) rounded tile. Shown at 256, 32 and 16px on light and dark taskbars,
plus the monochrome tray icon (locked · unlocked) at 16px.</p>
{''.join(rows)}
<h1 style="margin-top:22px">Wordmark: Qafl + قفل</h1>
<p class="sub">Each row pairs a concept's icon with the same wordmark. Both words end in a tall l / ل.</p>
{''.join(wm)}
<p class="foot">All shapes are original geometry drawn in make_logo_sheet.py. No fonts are used in the logo or wordmark
(the labels on this sheet use the system font only). Avoided on purpose: keyhole-in-a-circle (1Password),
shields (Bitwarden), key-in-a-circle (KeePassXC).</p>
</body></html>"""
    with open(os.path.join(HERE, "logo-concepts.html"), "w", encoding="utf8", newline="\n") as f:
        f.write(html)
    print("wrote", OUT, "and logo-concepts.html")


if __name__ == "__main__":
    main()
