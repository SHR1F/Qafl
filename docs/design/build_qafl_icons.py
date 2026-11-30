"""Build the Qafl icon theme (share/icons/qafl/) from lucide-static and docs/design/icon-map.json.

    python docs/design/build_qafl_icons.py <path to the extracted lucide-static package>

The package must be the pinned version (icon-map.json "lucide_version"; npm integrity is recorded
in DESIGN.md section 6). Every run rewrites share/icons/qafl/ completely, so the output always
matches the map. Changes to the Lucide SVGs are limited to:
  - stroke-width 2 -> 1.75 (16x16 folder) or 1.5 (scalable folder), DESIGN.md section 6;
  - currentColor -> #000000 (Icons.cpp recolors every icon at runtime anyway);
  - width/height/class attributes removed, a one-line license comment instead of Lucide's;
  - "mirror": true wraps the drawing in a horizontal flip (RTL variants).
Qafl custom icons come from docs/design/qafl-custom-icons/ (derived from Lucide, ISC). A custom
icon's "<name>.badge.svg" layer goes to badges/<upstream name>.svg; Icons.cpp paints it in the
warning.icon color (src/gui/styles/qafl/QaflIcons.cpp).
"""
import json
import os
import re
import shutil
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DESIGN = os.path.join(ROOT, "docs", "design")
CUSTOM = os.path.join(DESIGN, "qafl-custom-icons")
OUT = os.path.join(ROOT, "share", "icons", "qafl")
CONTEXTS = {"actions": "Actions", "apps": "Applications", "categories": "Categories", "status": "Status"}


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


def body(svg):
    """Drawing elements of an SVG, without comments, the XML header or the <svg> wrapper."""
    svg = re.sub(r"<!--.*?-->", "", svg, flags=re.S)
    svg = re.sub(r"<\?xml.*?\?>", "", svg, flags=re.S)
    m = re.search(r"<svg\b[^>]*>(.*)</svg>", svg, flags=re.S)
    if not m:
        raise SystemExit("not an SVG")
    lines = [ln.strip() for ln in m.group(1).strip().splitlines() if ln.strip()]
    return "\n".join("  " + ln for ln in lines)


def stroke_svg(src_svg, stroke, mirror, note):
    if 'stroke-width="2"' not in src_svg:
        raise SystemExit("expected stroke-width=\"2\" in the source icon")
    drawing = body(src_svg).replace("currentColor", "#000000")
    if mirror:
        inner = "\n".join("  " + ln for ln in drawing.splitlines())
        drawing = f'  <g transform="matrix(-1 0 0 1 24 0)">\n{inner}\n  </g>'
    return (f"<!-- {note} -->\n"
            '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="#000000" '
            f'stroke-width="{stroke}" stroke-linecap="round" stroke-linejoin="round">\n{drawing}\n</svg>\n')


def add_database_icons(pkg, files):
    """Register the approved database icon map and reuse identical scalable artwork."""
    map_name = "database-icon-map.json"
    mapping = json.loads(read(os.path.join(DESIGN, map_name)))["icons"]
    if [icon["index"] for icon in mapping] != list(range(69)) or mapping[13]["lucide"] != "key":
        raise SystemExit("unexpected database icon map")

    def drawing(svg):
        return body(svg).replace("currentColor", "#000000")

    existing = {}
    for path in sorted(files):
        if path.startswith("scalable/"):
            existing.setdefault(drawing(read(os.path.join(OUT, path))), path)

    resources = [f'        <file alias="qafl/database/{map_name}">../../docs/design/{map_name}</file>']
    for name in sorted({icon["lucide"] for icon in mapping}):
        source = os.path.join(pkg, "icons", name + ".svg")
        path = existing.get(drawing(read(source)))
        if path:
            resources.append(f'        <file alias="qafl/database/{name}.svg">qafl/{path}</file>')
        else:
            path = f"database/{name}.svg"
            destination = os.path.join(OUT, path)
            os.makedirs(os.path.dirname(destination), exist_ok=True)
            shutil.copyfile(source, destination)
            resources.append(f"        <file>qafl/{path}</file>")
    return resources


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    pkg = sys.argv[1]
    m = json.loads(read(os.path.join(DESIGN, "icon-map.json")))
    version = json.loads(read(os.path.join(pkg, "package.json")))["version"]
    if version != m["lucide_version"]:
        raise SystemExit(f"lucide-static {version} found, the map is pinned to {m['lucide_version']}")
    lucide = os.path.join(pkg, "icons")

    if os.path.isdir(OUT):
        shutil.rmtree(OUT)
    files = []
    sizes = [("16x16", m["stroke_width_16px"]), ("scalable", m["stroke_width"])]
    for ctx, mapping in ((c, m[c]) for c in CONTEXTS if c in m):
        for name, spec in sorted(mapping.items()):
            if spec is None:
                continue  # kept: the upstream icon is used through Inherits=application
            mirror = isinstance(spec, dict) and spec.get("mirror", False)
            if isinstance(spec, dict) and "custom" in spec:
                src = os.path.join(CUSTOM, spec["custom"] + ".svg")
                note = f"Qafl custom icon {spec['custom']}, derived from Lucide (ISC). See LICENSE."
                badge = os.path.join(CUSTOM, spec["custom"] + ".badge.svg")
                if os.path.exists(badge):
                    rel = f"badges/{name}.svg"
                    write(os.path.join(OUT, rel),
                          "<!-- Qafl badge layer, painted in the warning.icon color. Derived from Lucide (ISC). -->\n"
                          '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24">\n'
                          + body(read(badge)).replace("currentColor", "#000000") + "\n</svg>\n")
                    files.append(rel)
            else:
                icon = spec["icon"] if isinstance(spec, dict) else spec
                src = os.path.join(lucide, icon + ".svg")
                note = f"Lucide {icon} (lucide-static {version}, ISC), Qafl stroke width. See LICENSE."
            for folder, stroke in sizes:
                rel = f"{folder}/{ctx}/{name}.svg"
                write(os.path.join(OUT, rel), stroke_svg(read(src), stroke, mirror, note))
                files.append(rel)

    dirs = [f"{folder}/{ctx}" for folder, _ in sizes for ctx in CONTEXTS if ctx in m]
    theme = ["[Icon Theme]", "Name=qafl", "Comment=Qafl icon theme (Lucide). Icons not listed here come from the KeePassXC theme.",
             "Inherits=application", "", "Directories=" + ",".join(dirs), ""]
    for d in dirs:
        folder, ctx = d.split("/")
        theme += [f"[{d}]"]
        # 16x16 is listed first, so Qt's loader picks it for 16px requests (DESIGN.md section 6).
        theme += ["Size=16", "Type=Fixed"] if folder == "16x16" else ["Size=24", "Type=Scalable", "MinSize=1", "MaxSize=256"]
        theme += [f"Context={CONTEXTS[ctx]}", ""]
    write(os.path.join(OUT, "index.theme"), "\n".join(theme))
    write(os.path.join(OUT, "LUCIDE_VERSION"), f"lucide-static {version}\n")
    shutil.copyfile(os.path.join(pkg, "LICENSE"), os.path.join(OUT, "LICENSE"))

    qrc = ["<!DOCTYPE RCC>", '<RCC version="1.0">', '    <qresource prefix="/icons">', "        <file>qafl/index.theme</file>"]
    qrc += [f"        <file>qafl/{f}</file>" for f in sorted(files)]
    qrc += add_database_icons(pkg, files)
    qrc += ["    </qresource>", "</RCC>", ""]
    write(os.path.join(OUT, "..", "qaflicons.qrc"), "\n".join(qrc))
    print(f"{len(files)} files written to {OUT}")


if __name__ == "__main__":
    main()
