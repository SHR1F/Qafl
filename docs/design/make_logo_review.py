"""Compose docs/design/qafl-logo-review.png from real rasterized pixels.

Inputs (in <scratch_dir>): win-<size>.png = qafl.ico frames as decoded by Windows (WIC),
qafl-tray-<bar>-<state>-<size>.png and qafl-wordmark-<bar>-440.png (render_svg_sizes.py).
Labels use the system Segoe UI font; the logo itself contains no font.

Usage: python -I docs/design/make_logo_review.py <scratch_dir>
"""
import os
import sys

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
BARS = {"light": (243, 243, 243), "dark": (28, 28, 28)}
INK = {"light": (26, 29, 31), "dark": (231, 233, 234)}
APP_SIZES = [16, 20, 24, 32, 40, 48]
ZOOM_SIZES = [16, 20, 24, 32]
TRAY_SIZES = [16, 20, 24]
Z = 6


def font(size, bold=False):
    path = os.path.join(os.environ.get("WINDIR", r"C:\Windows"), "Fonts", "segoeuib.ttf" if bold else "segoeui.ttf")
    return ImageFont.truetype(path, size)


def on(bg, im):
    t = Image.new("RGBA", im.size, bg + (255,))
    t.alpha_composite(im.convert("RGBA"))
    return t.convert("RGB")


def main(s):
    W, pad = 1180, 24
    sheet = Image.new("RGB", (W, 2000), (246, 247, 247))
    d = ImageDraw.Draw(sheet)
    y = pad
    d.text((pad, y), "Qafl logo: final direction (B app icon · A tray)", font=font(26, True), fill=(26, 29, 31)); y += 40
    d.text((pad, y), "Every icon below is the real qafl.ico frame as decoded by Windows (WIC), "
           "shown at 1:1 and zoomed ×6. 16-24px use the hand-tuned small master.",
           font=font(15), fill=(89, 97, 103)); y += 36

    big = Image.open(os.path.join(s, "win-256.png"))
    for bar, bg in BARS.items():
        # 1:1 taskbar strip
        d.rectangle((pad, y, W - pad, y + 64), fill=bg)
        d.text((pad + 14, y + 22), f"{bar} taskbar · 1:1", font=font(14), fill=INK[bar])
        x = pad + 190
        for size in APP_SIZES:
            sheet.paste(on(bg, Image.open(os.path.join(s, f"win-{size}.png"))), (x, y + 32 - size // 2))
            d.text((x, y + 50), str(size), font=font(11), fill=INK[bar])
            x += size + 26
        # tray glyphs 1:1 (A padlock)
        x += 30
        d.line((x, y + 14, x, y + 50), fill=INK[bar], width=1); x += 24
        for size in TRAY_SIZES:
            for state in ("locked", "unlocked"):
                g = Image.open(os.path.join(s, f"qafl-tray-{bar}-{state}-{size}.png"))
                sheet.paste(on(bg, g), (x, y + 32 - size // 2)); x += size + 10
            x += 14
        d.text((x, y + 22), "tray: locked / unlocked", font=font(13), fill=INK[bar])
        y += 76

    y += 8
    d.text((pad, y), "Zoom ×6 (real pixels)", font=font(18, True), fill=(26, 29, 31)); y += 30
    for bar, bg in BARS.items():
        rowh = max(ZOOM_SIZES) * Z + 24
        d.rectangle((pad, y, W - pad, y + rowh), fill=bg)
        x = pad + 12
        for size in ZOOM_SIZES:
            im = on(bg, Image.open(os.path.join(s, f"win-{size}.png"))).resize((size * Z, size * Z), Image.NEAREST)
            sheet.paste(im, (x, y + 12)); x += size * Z + 18
        x += 10
        for size in TRAY_SIZES[:2]:
            for state in ("locked", "unlocked"):
                g = on(bg, Image.open(os.path.join(s, f"qafl-tray-{bar}-{state}-{size}.png")))
                sheet.paste(g.resize((size * Z, size * Z), Image.NEAREST), (x, y + 12)); x += size * Z + 10
        y += rowh + 10

    y += 8
    d.text((pad, y), "App icon 256px and wordmark (Latin + Arabic, hand-drawn, no font)", font=font(18, True),
           fill=(26, 29, 31)); y += 34
    sheet.paste(on((246, 247, 247), big), (pad, y))
    wx = pad + 256 + 24
    for i, (bar, bg) in enumerate([("light", (255, 255, 255)), ("dark", (21, 23, 25))]):
        wm = Image.open(os.path.join(s, f"qafl-wordmark-{bar}-440.png"))
        wm = wm.crop(wm.getbbox())
        box_h = 116
        d.rounded_rectangle((wx, y + i * (box_h + 24), W - pad, y + i * (box_h + 24) + box_h), 8, fill=bg,
                            outline=(228, 231, 233))
        scale = (box_h - 40) / wm.height
        wm = wm.resize((int(wm.width * scale), box_h - 40), Image.LANCZOS)
        sheet.paste(on(bg, wm), (wx + 24, y + i * (box_h + 24) + 20))
    y += 256 + 24
    d.text((pad, y), "All logo shapes are original geometry (make_logo_sheet.py / qafl-logo/tools/build_brand_assets.py). "
           "No fonts, no third-party artwork.", font=font(13), fill=(89, 97, 103)); y += 30

    out = os.path.join(HERE, "qafl-logo-review.png")
    sheet.crop((0, 0, W, y)).save(out)
    print("wrote", out)


if __name__ == "__main__":
    main(sys.argv[1])
