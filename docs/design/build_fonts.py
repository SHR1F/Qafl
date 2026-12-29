"""Build the fonts Qafl ships (share/fonts/qafl) from the Google Fonts originals.

    python -I docs/design/build_fonts.py <folder with the four variable fonts>
    python -I docs/design/build_fonts.py --web        only the browser extension's copies

All four are under the SIL Open Font License 1.1 and none reserves the name we would clash with, so
they may be changed and renamed. The new names keep a copy of the same font that is installed on the
computer from being picked instead, with other metrics. What changes, and nothing else:

* one static file per weight (Qt, Android and the installer all handle those the same way);
* the family name;
* line metrics, so a line is exactly as tall as it was with IBM Plex (1.3 em) and capitals sit in its
  middle: rows, buttons and fields keep their height, and Arabic letters below the line are not cut;
* the Arabic font keeps only what the Latin one lacks, so digits and Latin always come from one place;
* hinting for low-resolution screens (ttfautohint), so stems and the x-height land on whole pixels
  at 100 % scaling, where a password manager's 13 px text needs it most.

Needs fontTools, ttfautohint-py and brotli.
"""
import hashlib
import io
import os
import shutil
import sys

from fontTools.subset import Options, Subsetter
from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
OUT = os.path.join(ROOT, "share", "fonts", "qafl")
WEIGHTS = {"Regular": 400, "Medium": 500, "SemiBold": 600}

# source file, sha256 of the original, our family, file stem, weights, (ascent, descent) in em, fixed axes, script
FONTS = [
    ("Figtree[wght].ttf", "26ad3db9b31ff7dde67a91ff515d022d2f495cd506590699cf264f0bfe6fb714", "Qafl UI", "QaflUI", ("Regular", "Medium", "SemiBold"), (1.0, 0.3), {}, "latin"),
    ("Vazirmatn[wght].ttf", "696249a2c74b39ffdef55de4df2809c5b639d3ff80d618d8160a095d2fd49dca", "Qafl Arabic", "QaflArabic", ("Regular", "Medium", "SemiBold"), (1.0, 0.45), {}, "arabic"),
    ("ReadexPro[HEXP,wght].ttf", "268bba7e1e8f3b14d798b3fb0e40ebaa3fc39308c9ac0020e2faf6df181cc30e", "Qafl Display", "QaflDisplay", ("Medium", "SemiBold"), (1.06, 0.36), {"HEXP": 0}, None),
    ("AtkinsonHyperlegibleMono[wght].ttf", "5ce8b1698d1ded7dff2178c1a3ad159470085a58ea239e8b2cb88f4fb4a6f646", "Qafl Code", "QaflCode", ("Regular", "Medium", "SemiBold"), None, {}, None),
]
CREDIT = {
    "Qafl UI": "Built from Figtree. https://github.com/erikdkennedy/figtree",
    "Qafl Arabic": "Built from Vazirmatn. https://github.com/rastikerdar/vazirmatn",
    "Qafl Display": "Built from Readex Pro. https://github.com/ThomasJockin/readexpro",
    "Qafl Code": "Built from Atkinson Hyperlegible Mono. https://github.com/googlefonts/atkinson-hyperlegible-next-mono",
}


def arabic_only(font):
    keep = [c for c in font.getBestCmap()
            if 0x0600 <= c <= 0x06FF or 0x0750 <= c <= 0x077F or 0x08A0 <= c <= 0x08FF
            or 0xFB50 <= c <= 0xFDFF or 0xFE70 <= c <= 0xFEFC or c in (0x20, 0xA0, 0x200C, 0x200D, 0x200E, 0x200F, 0x25CC)]
    options = Options()
    options.layout_features = ["*"]
    options.name_IDs = ["*"]
    options.notdef_outline = True
    options.glyph_names = False
    subsetter = Subsetter(options)
    subsetter.populate(unicodes=keep)
    subsetter.subset(font)


def set_metrics(font, metrics):
    upem = font["head"].unitsPerEm
    ascent, descent = (round(value * upem) for value in metrics)
    hhea, os2 = font["hhea"], font["OS/2"]
    hhea.ascent, hhea.descent, hhea.lineGap = ascent, -descent, 0
    os2.sTypoAscender, os2.sTypoDescender, os2.sTypoLineGap = ascent, -descent, 0
    os2.usWinAscent, os2.usWinDescent = ascent, descent
    os2.fsSelection |= 1 << 7  # use the typographic metrics


def rename(font, family, style):
    name = font["name"]
    copyright_line = name.getDebugName(0)
    licence, licence_url = name.getDebugName(13), name.getDebugName(14)
    name.names = []
    regular = style == "Regular"
    ps = f"{family.replace(' ', '')}-{style}"
    records = {
        0: copyright_line,
        1: family if regular else f"{family} {style}",
        2: "Regular",
        3: f"1.0;{ps}",
        4: f"{family} {style}",
        5: "Version 1.000",
        6: ps,
        10: CREDIT[family],
        13: licence,
        14: licence_url,
    }
    if not regular:
        records[16], records[17] = family, style
    for name_id, text in records.items():
        if text:
            name.setName(text, name_id, 3, 1, 0x409)
    os2 = font["OS/2"]
    os2.usWeightClass = WEIGHTS[style]
    os2.fsSelection = (os2.fsSelection & ~0b1100001) | 0b1000000
    font["head"].macStyle = 0


def hinted(font, script):
    from ttfautohint import ttfautohint

    data = io.BytesIO()
    font.save(data)
    options = {"in_buffer": data.getvalue(), "no_info": True, "increase_x_height": 0}
    if script == "arabic":
        options.update(default_script="arab", fallback_script="arab")
    return ttfautohint(**options)


def main(source):
    os.makedirs(OUT, exist_ok=True)
    for file, digest, family, stem, styles, metrics, axes, script in FONTS:
        path = os.path.join(source, file)
        with open(path, "rb") as handle:
            raw = handle.read()
        actual = hashlib.sha256(raw).hexdigest()
        if digest and actual != digest:
            sys.exit(f"{file}: not the version these fonts were built from ({actual})")
        for style in styles:
            font = TTFont(io.BytesIO(raw), recalcTimestamp=False)
            font = instantiateVariableFont(font, {"wght": WEIGHTS[style], **axes})
            if "STAT" in font:
                del font["STAT"]
            if script == "arabic":
                arabic_only(font)
            rename(font, family, style)
            if metrics:
                set_metrics(font, metrics)
            result = hinted(font, script)
            target = os.path.join(OUT, f"{stem}-{style}.ttf")
            with open(target, "wb") as handle:
                handle.write(result)
            print(f"{stem}-{style}.ttf  {len(result) // 1024} KB  {actual[:12] if style == styles[0] else ''}")


WEB = ["QaflUI-Regular", "QaflUI-Medium", "QaflUI-SemiBold", "QaflArabic-Regular", "QaflArabic-Medium",
       "QaflArabic-SemiBold", "QaflCode-Regular", "QaflCode-SemiBold", "QaflDisplay-SemiBold"]


def web():
    """The browser extension's copies: the same files, compressed as WOFF2 (needs the brotli package)."""
    target = os.path.join(ROOT, "browser-extension", "public", "fonts")
    os.makedirs(target, exist_ok=True)
    for stem in WEB:
        font = TTFont(os.path.join(OUT, f"{stem}.ttf"), recalcTimestamp=False)
        font.flavor = "woff2"
        font.save(os.path.join(target, f"{stem}.woff2"))
    shutil.copyfile(os.path.join(OUT, "LICENSE.OFL.txt"), os.path.join(target, "LICENSE.OFL.txt"))


if __name__ == "__main__":
    if sys.argv[1:] != ["--web"]:
        main(sys.argv[1])
    web()
