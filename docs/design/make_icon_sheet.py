#!/usr/bin/env python3
"""
Generate the Qafl icon review pages.

    python docs/design/make_icon_sheet.py <lucide-static>/icons               -> icons-contact-sheet.html
    python docs/design/make_icon_sheet.py <lucide-static>/icons --stroke-test -> icons-stroke-test.html
    python docs/design/make_icon_sheet.py <lucide-static>/icons --key-strip   -> icons-key-strip.html

Reads docs/design/icon-map.json, the upstream icons in share/icons/application/scalable,
Lucide SVGs and docs/design/qafl-custom-icons/. Colors come from the Qafl tokens
(docs/design/contrast_check.py). Strokes: stroke_width_16px at <=16px, stroke_width above.
A custom icon "<name>.badge.svg" is a second layer painted in the `warning.icon` token color.
"""
import html
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DESIGN = os.path.join(ROOT, "docs", "design")
MAP = os.path.join(DESIGN, "icon-map.json")
CUSTOM = os.path.join(DESIGN, "qafl-custom-icons")
UPSTREAM = os.path.join(ROOT, "share", "icons", "application", "scalable")

# theme: (surface bg, text.primary, border.subtle, warning)
THEMES = {
    "light": ("#FFFFFF", "#1A1D1F", "#E4E7E9", "#B87500"),
    "dark": ("#1C1F21", "#E7E9EA", "#2A2F32", "#F2C14E"),
}

CSS = """
body{font-family:"Segoe UI Variable","Segoe UI",system-ui,sans-serif;margin:24px;color:#1A1D1F;background:#F6F7F7}
h1{font-size:20px;font-weight:600;margin:0 0 4px} p{margin:0 0 16px;color:#596167;font-size:13px}
.ok{display:inline-block;background:#E3F3EE;color:#075A46;border-radius:6px;padding:2px 8px;font-weight:600}
table{border-collapse:collapse;font-size:12px} th{font-weight:600;text-align:left;padding:6px 10px;color:#596167;border-bottom:1px solid #CDD2D6}
td{border-bottom:1px solid #E4E7E9;padding:6px 10px} td.n{white-space:nowrap}
td.ic{text-align:center;width:44px} td.ic span{display:inline-block;vertical-align:middle} td.ic svg{width:100%;height:100%;display:block}
th.dk{background:#151719;color:#9CA4A9}
"""


def clean(svg):
    svg = re.sub(r"<!--.*?-->", "", svg, flags=re.S)
    svg = re.sub(r"<\?xml.*?\?>", "", svg, flags=re.S)
    return svg.strip()


def inner(svg):
    return re.sub(r"^<svg[^>]*>|</svg>$", "", svg.strip(), flags=re.S).strip()


def upstream_svg(cat, name):
    with open(os.path.join(UPSTREAM, cat, name + ".svg"), encoding="utf-8") as f:
        s = clean(f.read())
    # upstream icons are filled glyphs; paint them with currentColor like Icons.cpp recolors them
    return re.sub(r"<svg\b", '<svg fill="currentColor"', s, count=1)


def new_svg(lucide_dir, spec, stroke):
    """Return (label, svg). Badge layers use fill:var(--warn) so each cell can set the warning color."""
    if isinstance(spec, dict) and "custom" in spec:
        name, folder, label = spec["custom"], CUSTOM, spec["custom"] + " (Qafl custom)"
    else:
        name = spec["icon"] if isinstance(spec, dict) else spec
        folder, label = lucide_dir, name
    with open(os.path.join(folder, name + ".svg"), encoding="utf-8") as f:
        s = clean(f.read())
    s = re.sub(r'stroke-width="[\d.]+"', f'stroke-width="{stroke}"', s)
    s = re.sub(r'\s(width|height)="24"', "", s)
    s = re.sub(r'\sclass="[^"]*"', "", s)
    badge = os.path.join(folder, name + ".badge.svg")
    if folder == CUSTOM and os.path.exists(badge):
        with open(badge, encoding="utf-8") as f:
            b = inner(clean(f.read())).replace('fill="currentColor"', 'style="fill:var(--warn)"')
        s = s.replace("</svg>", b + "</svg>")
        label += " + warning badge"
    if isinstance(spec, dict) and spec.get("mirror"):
        s = re.sub(r"<svg\b", '<svg style="transform:scaleX(-1)"', s, count=1)
    return label, s


def cell(svg, size, theme):
    bg, fg, _, warn = THEMES[theme]
    return (f'<td class="ic" style="background:{bg};color:{fg};--warn:{warn}">'
            f'<span style="width:{size}px;height:{size}px">{svg}</span></td>')


def write(name, doc):
    out = os.path.join(DESIGN, name)
    with open(out, "w", encoding="utf-8") as f:
        f.write(doc)
    return out


def contact_sheet(lucide_dir, m):
    s20, s16 = m["stroke_width"], m["stroke_width_16px"]
    rows, n_rep, n_kept, n_added = [], 0, 0, 0
    for cat in ("actions", "status", "categories", "apps"):
        for name, spec in m[cat].items():
            qafl_only = isinstance(spec, dict) and spec.get("qafl_only", False)
            old = "" if qafl_only else upstream_svg(cat, name)
            if spec is None:
                label, new20, new16 = "(kept)", old, old
                n_kept += 1
            else:
                label, new20 = new_svg(lucide_dir, spec, s20)
                new16 = new_svg(lucide_dir, spec, s16)[1]
                n_added += qafl_only
                n_rep += not qafl_only
            cells = "".join(cell(svg, size, t) for t in THEMES for svg, size in ((old, 20), (new20, 20), (new16, 16)))
            mirror = " ↔" if isinstance(spec, dict) and spec.get("mirror") else ""
            rows.append(f'<tr><td class="n">{html.escape(cat)}/<b>{html.escape(name)}</b></td>'
                        f'<td class="n">{html.escape(label)}{mirror}</td>{cells}</tr>')
    status = m.get("approved")
    stamp = f'<span class="ok">Approved {html.escape(status)}</span> ' if status else ""
    doc = f"""<!doctype html><html><head><meta charset="utf-8"><title>Qafl icon contact sheet</title><style>{CSS}</style></head><body>
<h1>Qafl icon contact sheet</h1>
<p>{stamp}Lucide {html.escape(m["lucide_version"])}; stroke {s16}px at 16px, {s20}px at 20px+. {n_rep} replaced, {n_added} added, {n_kept} kept (brand icons).
↔ = mirrored. Badges use the <code>warning.icon</code> token. Generated by docs/design/make_icon_sheet.py from docs/design/icon-map.json.</p>
<table><thead><tr><th>Upstream icon</th><th>New</th>
<th>Before 20px</th><th>After 20px</th><th>After 16px</th>
<th class="dk">Before 20px</th><th class="dk">After 20px</th><th class="dk">After 16px</th></tr></thead>
<tbody>{"".join(rows)}</tbody></table></body></html>"""
    print("wrote", write("icons-contact-sheet.html", doc), f"({n_rep} replaced, {n_added} added, {n_kept} kept)")


def stroke_test(lucide_dir, m):
    """1x-scale test page: the same icons at 16px with several stroke widths, light and dark."""
    names = ["database-change-key", "passkey", "password-copy", "lock", "database-lock-all", "lock-open-alert",
             "entry-new", "entry-edit", "username-copy", "url-copy", "system-search", "configure", "totp",
             "password-generator", "remote-sync", "getting-started"]
    rows = []
    for t, (bg, fg, _, warn) in THEMES.items():
        for st in (1.5, 1.75, 2.0):
            cells = "".join(f'<span class="i">{new_svg(lucide_dir, m["actions"][n], st)[1]}</span>' for n in names)
            rows.append(f'<div class="r" style="background:{bg};color:{fg};--warn:{warn}"><span class="l">{t} {st}px</span>{cells}</div>')
    doc = f"""<!doctype html><html><head><meta charset="utf-8"><style>
body{{margin:0;font:12px "Segoe UI",sans-serif}} .r{{display:flex;align-items:center;gap:12px;padding:6px 10px;height:20px}}
.l{{width:80px}} .i{{width:16px;height:16px;display:inline-block}} .i svg{{width:16px;height:16px;display:block}}
</style></head><body>{"".join(rows)}</body></html>"""
    print("wrote", write("icons-stroke-test.html", doc))


def key_strip(lucide_dir, m):
    """Passkey candidates next to the other key icons, 16px and 20px, light and dark."""
    items = [
        ("change master key", m["actions"]["database-change-key"]),
        ("copy password", m["actions"]["password-copy"]),
        ("passkey: was key-square", "key-square"),
        ("passkey A: shield-keyhole (stock Lucide)", "shield-keyhole"),
        ("passkey B: shield + key (Qafl custom)", {"custom": "passkey-shield-key"}),
        ("HIBP (shield-alert), for comparison", m["actions"]["hibp"]),
        ("security-high (shield-check), for comparison", m["status"]["security-high"]),
    ]
    strip(lucide_dir, m, items, "icons-key-strip.html", "Qafl key icons")


def shield_strip(lucide_dir, m):
    """All shield-shaped icons side by side, 16px and 20px, light and dark."""
    items = [
        ("passkey", m["actions"]["passkey"]),
        ("hibp (Have I Been Pwned)", m["actions"]["hibp"]),
        ("lock-question", m["actions"]["lock-question"]),
        ("security-high", m["status"]["security-high"]),
        ("— Reports sidebar neighbours —", None),
        ("health", m["actions"]["health"]),
        ("statistics", m["actions"]["statistics"]),
        ("— entry list neighbours —", None),
        ("lock", m["actions"]["lock"]),
        ("object-unlocked", m["actions"]["object-unlocked"]),
    ]
    strip(lucide_dir, m, items, "icons-shield-strip.html", "Qafl shield icons")


def strip(lucide_dir, m, items, out, title):
    rows = []
    for label, spec in items:
        if spec is None:
            rows.append(f'<tr><td class="n" colspan="5" style="color:#596167">{html.escape(label)}</td></tr>')
            continue
        c = "".join(cell(new_svg(lucide_dir, spec, m["stroke_width_16px"] if size <= 16 else m["stroke_width"])[1], size, t)
                    for t in THEMES for size in (16, 20))
        rows.append(f'<tr><td class="n">{html.escape(label)} <span style="color:#596167">({html.escape(new_svg(lucide_dir, spec, 1)[0])})</span></td>{c}</tr>')
    doc = f"""<!doctype html><html><head><meta charset="utf-8"><title>{title}</title><style>{CSS}</style></head><body>
<table><thead><tr><th>Icon</th><th>16px</th><th>20px</th><th class="dk">16px</th><th class="dk">20px</th></tr></thead>
<tbody>{"".join(rows)}</tbody></table></body></html>"""
    print("wrote", write(out, doc))


def main():
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    lucide_dir = sys.argv[1]
    m = json.load(open(MAP, encoding="utf-8"))
    mode = sys.argv[2] if len(sys.argv) == 3 else ""
    {"--stroke-test": stroke_test, "--key-strip": key_strip, "--shield-strip": shield_strip}.get(mode, contact_sheet)(lucide_dir, m)


if __name__ == "__main__":
    main()
