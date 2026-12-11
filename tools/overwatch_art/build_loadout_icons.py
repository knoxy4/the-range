"""
OVERWATCH Loadout Tile Icon Generator (Zero-Quota RGBA Tactical Stencils).

Generates crisp 512x512 RGBA icons matching every OverwatchLoadout::EIcon entry
into Content/Overwatch/Art/Loadout/, plus a 4x4 preview contact sheet:
  Scope, Can, Brake, Hider, Bare, Barrel, Bipod, Bag, Mag, Round, Spotting, Lrf, Kestrel, Book
"""

from __future__ import annotations

import math
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont
import os as _os
ROOT = _os.path.dirname(_os.path.dirname(_os.path.dirname(_os.path.abspath(__file__))))  # repo root

OUT_DIR = Path(ROOT + r"\Content\Overwatch\Art\Loadout")
OUT_DIR.mkdir(parents=True, exist_ok=True)

CREAM = (232, 224, 206, 255)
STEEL = (176, 184, 192, 255)
AMBER = (224, 178, 96, 255)
DARK = (32, 38, 44, 255)
OLIVE = (154, 168, 122, 255)
BRASS = (218, 176, 86, 255)
COPPER = (196, 118, 72, 255)


def new_tile() -> tuple[Image.Image, ImageDraw.ImageDraw]:
    im = Image.new("RGBA", (512, 512), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    # Subtle tactical corner brackets
    b = 26
    ln = 44
    w = 6
    col = (224, 178, 96, 120)
    for (x, y, dx, dy) in [
        (b, b, 1, 1),
        (512 - b, b, -1, 1),
        (b, 512 - b, 1, -1),
        (512 - b, 512 - b, -1, -1),
    ]:
        d.line([(x, y), (x + dx * ln, y)], fill=col, width=w)
        d.line([(x, y), (x, y + dy * ln)], fill=col, width=w)
    return im, d


def draw_scope(d: ImageDraw.ImageDraw) -> None:
    # Main tube
    d.rounded_rectangle([140, 234, 345, 278], radius=8, fill=CREAM)
    # Objective bell (right)
    d.polygon([(335, 234), (378, 210), (446, 210), (446, 302), (378, 302), (335, 278)], fill=CREAM)
    d.rectangle([432, 210, 448, 302], fill=AMBER)
    # Ocular bell (left)
    d.polygon([(148, 234), (118, 222), (66, 222), (66, 290), (118, 290), (148, 278)], fill=CREAM)
    d.rectangle([118, 220, 134, 292], fill=AMBER)
    # Turret saddle + elevation turret
    d.rounded_rectangle([226, 220, 274, 290], radius=6, fill=STEEL)
    d.rounded_rectangle([232, 174, 268, 222], radius=5, fill=AMBER)
    for y in range(182, 218, 8):
        d.line([(234, y), (266, y)], fill=DARK, width=3)
    # Scope rings
    for rx in (176, 302):
        d.rounded_rectangle([rx, 224, rx + 22, 310], radius=4, fill=STEEL)
        d.rectangle([rx + 4, 286, rx + 18, 312], fill=AMBER)


def draw_can(d: ImageDraw.ImageDraw) -> None:
    # Diagonal suppressor cylinder (drawn horizontal then looks super clean centered)
    d.rounded_rectangle([96, 206, 424, 306], radius=14, fill=CREAM)
    # QD mount collar on left
    d.rounded_rectangle([76, 216, 118, 296], radius=6, fill=AMBER)
    for y in range(224, 292, 12):
        d.line([(80, y), (114, y)], fill=DARK, width=4)
    # Weld / baffle seam rings
    for x in (168, 232, 296, 360):
        d.line([(x, 208), (x, 304)], fill=DARK, width=6)
    # End cap bevel
    d.rounded_rectangle([414, 216, 436, 296], radius=6, fill=STEEL)


def draw_brake(d: ImageDraw.ImageDraw) -> None:
    # Rear thread collar
    d.rounded_rectangle([88, 222, 146, 290], radius=6, fill=STEEL)
    # Heavy angular 3-port brake body
    d.rounded_rectangle([140, 200, 424, 312], radius=10, fill=CREAM)
    # 3 slanted exhaust ports
    for px in (174, 250, 326):
        d.polygon([(px, 216), (px + 44, 216), (px + 30, 296), (px - 14, 296)], fill=DARK)
    # Top gas vents
    for px in (188, 264, 340):
        d.rectangle([px, 198, px + 24, 208], fill=AMBER)


def draw_hider(d: ImageDraw.ImageDraw) -> None:
    # Base collar
    d.rounded_rectangle([96, 214, 186, 298], radius=8, fill=STEEL)
    d.rectangle([162, 214, 184, 298], fill=AMBER)
    # 3 prominent prongs
    d.rounded_rectangle([180, 206, 424, 232], radius=6, fill=CREAM)
    d.rounded_rectangle([180, 244, 412, 268], radius=6, fill=STEEL)
    d.rounded_rectangle([180, 280, 424, 306], radius=6, fill=CREAM)


def draw_bare(d: ImageDraw.ImageDraw) -> None:
    # Barrel end section
    d.rounded_rectangle([72, 214, 338, 298], radius=6, fill=CREAM)
    # Fluting grooves
    for y in (232, 256, 280):
        d.line([(86, y), (312, y)], fill=DARK, width=7)
    # Precision muzzle threads
    d.rounded_rectangle([338, 224, 418, 288], radius=4, fill=AMBER)
    for x in range(348, 412, 10):
        d.line([(x, 224), (x - 4, 288)], fill=DARK, width=4)
    # Crown face
    d.rectangle([416, 232, 428, 280], fill=STEEL)


def draw_barrel(d: ImageDraw.ImageDraw) -> None:
    # Full precision fluted barrel diagonal
    pts = [(74, 348), (424, 150), (442, 182), (92, 380)]
    d.polygon(pts, fill=CREAM)
    # Chamber shank (thicker bottom-left)
    d.polygon([(64, 342), (146, 296), (170, 338), (88, 384)], fill=STEEL)
    # Fluting highlight stripe
    d.line([(166, 308), (402, 174)], fill=AMBER, width=8)
    # Muzzle collar
    d.polygon([(412, 156), (432, 145), (450, 177), (430, 188)], fill=AMBER)


def draw_bipod(d: ImageDraw.ImageDraw) -> None:
    # Rail clamp mount
    d.rounded_rectangle([206, 122, 306, 174], radius=8, fill=AMBER)
    d.rounded_rectangle([194, 168, 318, 206], radius=8, fill=STEEL)
    # Left & Right splayed legs
    d.line([(228, 198), (118, 386)], fill=CREAM, width=22)
    d.line([(284, 198), (394, 386)], fill=CREAM, width=22)
    # Tension springs
    d.line([(238, 204), (176, 304)], fill=AMBER, width=7)
    d.line([(274, 204), (336, 304)], fill=AMBER, width=7)
    # Rubber feet
    d.rounded_rectangle([92, 378, 144, 408], radius=8, fill=STEEL)
    d.rounded_rectangle([368, 378, 420, 408], radius=8, fill=STEEL)


def draw_bag(d: ImageDraw.ImageDraw) -> None:
    # Rear squeeze shooting bag (organic rounded pillow shape)
    d.rounded_rectangle([108, 166, 404, 356], radius=68, fill=OLIVE)
    # Saddle dip on top
    d.ellipse([186, 140, 326, 212], fill=(0, 0, 0, 0))
    # Cordura stitch seams
    d.rounded_rectangle([126, 186, 386, 338], radius=54, outline=DARK, width=6)
    # Webbing grab strap across side
    d.rounded_rectangle([140, 248, 372, 280], radius=6, fill=AMBER)
    d.line([(190, 248), (190, 280)], fill=DARK, width=5)
    d.line([(322, 248), (322, 280)], fill=DARK, width=5)


def draw_mag(d: ImageDraw.ImageDraw) -> None:
    # Detachable .338 box magazine (slight forward rake)
    d.polygon([(176, 102), (332, 102), (356, 386), (198, 386)], fill=CREAM)
    # Feed lips notch
    d.polygon([(194, 102), (314, 102), (308, 128), (200, 128)], fill=DARK)
    # Ribbed witness channels
    d.line([(228, 152), (244, 356)], fill=DARK, width=10)
    d.line([(292, 152), (308, 356)], fill=DARK, width=10)
    # Extended rubber floorplate
    d.rounded_rectangle([188, 374, 366, 412], radius=8, fill=AMBER)


def draw_round(d: ImageDraw.ImageDraw) -> None:
    # Single .338 NM cartridge (vertical centered, bold silhouette)
    # Rim & extractor groove
    d.rounded_rectangle([208, 396, 304, 424], radius=5, fill=BRASS)
    d.rectangle([218, 384, 294, 398], fill=DARK)
    # Brass case body
    d.polygon([(210, 384), (302, 384), (294, 232), (218, 232)], fill=BRASS)
    # Shoulder + neck
    d.polygon([(218, 232), (294, 232), (276, 198), (236, 198)], fill=AMBER)
    d.rectangle([236, 168, 276, 200], fill=BRASS)
    # Boat-tail copper match bullet
    d.polygon([(237, 168), (275, 168), (268, 118), (256, 78), (244, 118)], fill=COPPER)
    # Specular highlight strip
    d.line([(234, 240), (230, 372)], fill=CREAM, width=6)


def draw_spotting(d: ImageDraw.ImageDraw) -> None:
    # Main optical body + bell
    d.polygon([(148, 224), (314, 186), (336, 266), (168, 286)], fill=OLIVE)
    # Objective hood rim
    d.polygon([(304, 186), (332, 180), (354, 260), (326, 266)], fill=AMBER)
    # Angled eyepiece
    d.polygon([(164, 240), (112, 174), (140, 152), (192, 218)], fill=CREAM)
    # Tripod mount + splayed legs
    d.rounded_rectangle([216, 274, 266, 304], radius=5, fill=STEEL)
    d.line([(240, 300), (164, 412)], fill=CREAM, width=14)
    d.line([(240, 300), (240, 418)], fill=STEEL, width=12)
    d.line([(240, 300), (316, 412)], fill=CREAM, width=14)
    # Subtle laser/range arcs
    for r in (44, 78):
        d.arc([346 - r // 2, 222 - r, 346 + r, 222 + r], start=-34, end=34, fill=AMBER, width=7)


def draw_lrf(d: ImageDraw.ImageDraw) -> None:
    # Armored compact handheld rangefinder body
    d.rounded_rectangle([108, 168, 404, 344], radius=28, fill=CREAM)
    # Rubber grip side band
    d.rounded_rectangle([108, 216, 156, 296], radius=10, fill=STEEL)
    # Dual recessed front lenses (receiver + laser emitter)
    d.ellipse([180, 198, 284, 302], fill=DARK, outline=AMBER, width=10)
    d.ellipse([204, 222, 260, 278], fill=(42, 98, 84, 255))
    d.ellipse([302, 216, 378, 292], fill=DARK, outline=STEEL, width=8)
    d.ellipse([322, 236, 358, 272], fill=(42, 98, 84, 255))
    # Top fire button
    d.rounded_rectangle([296, 148, 356, 172], radius=6, fill=AMBER)


def draw_kestrel(d: ImageDraw.ImageDraw) -> None:
    # Handheld pocket weather/wind meter (vertical)
    d.rounded_rectangle([168, 88, 344, 424], radius=28, fill=OLIVE)
    # Top impeller fan housing
    d.ellipse([204, 114, 308, 218], fill=DARK, outline=AMBER, width=8)
    # 3 fan blades
    cx, cy = 256, 166
    for ang in (0, 120, 240):
        a = math.radians(ang)
        x2 = cx + int(38 * math.cos(a))
        y2 = cy + int(38 * math.sin(a))
        d.line([(cx, cy), (x2, y2)], fill=CREAM, width=10)
    d.ellipse([cx - 10, cy - 10, cx + 10, cy + 10], fill=AMBER)
    # Recessed dark LCD display
    d.rounded_rectangle([196, 240, 316, 316], radius=8, fill=DARK, outline=STEEL, width=4)
    d.line([(212, 264), (272, 264)], fill=AMBER, width=6)
    d.line([(212, 288), (296, 288)], fill=CREAM, width=5)
    # 3 tactile buttons below screen
    for bx in (212, 256, 300):
        d.ellipse([bx - 12, 344, bx + 12, 368], fill=CREAM)
    d.rounded_rectangle([226, 384, 286, 402], radius=6, fill=AMBER)


def draw_book(d: ImageDraw.ImageDraw) -> None:
    # Weathered tan spiral DOPE logbook
    d.rounded_rectangle([136, 108, 366, 404], radius=14, fill=CREAM)
    # Spiral wire rings along left spine
    for y in range(132, 392, 28):
        d.rounded_rectangle([114, y, 154, y + 12], radius=5, fill=AMBER)
    # Table lines on cover
    d.rectangle([176, 144, 332, 180], fill=DARK)
    for y in range(208, 368, 28):
        d.line([(176, y), (332, y)], fill=DARK, width=5)
    d.line([(254, 208), (254, 360)], fill=DARK, width=4)
    # Clipped tactical pen on right edge
    d.rounded_rectangle([358, 134, 386, 378], radius=8, fill=STEEL)
    d.polygon([(358, 374), (386, 374), (372, 408)], fill=AMBER)


ICONS = [
    ("scope", draw_scope),
    ("can", draw_can),
    ("brake", draw_brake),
    ("hider", draw_hider),
    ("bare", draw_bare),
    ("barrel", draw_barrel),
    ("bipod", draw_bipod),
    ("bag", draw_bag),
    ("mag", draw_mag),
    ("round", draw_round),
    ("spotting", draw_spotting),
    ("lrf", draw_lrf),
    ("kestrel", draw_kestrel),
    ("book", draw_book),
]


def main() -> None:
    sheet = Image.new("RGBA", (4 * 256, 4 * 256), (20, 24, 28, 255))
    sd = ImageDraw.Draw(sheet)

    for idx, (name, fn) in enumerate(ICONS):
        im, d = new_tile()
        fn(d)
        out = OUT_DIR / f"icon_loadout_{name}.png"
        im.save(out)
        # Paste into 4x4 contact preview sheet
        r, c = divmod(idx, 4)
        thumb = im.resize((256, 256), Image.LANCZOS)
        sheet.alpha_composite(thumb, (c * 256, r * 256))
        sd.rectangle([c * 256, r * 256, (c + 1) * 256 - 1, (r + 1) * 256 - 1], outline=(42, 48, 56, 255), width=2)
        print(f"Saved {out}")

    sheet_path = OUT_DIR / "overwatch_loadout_icons_sheet.png"
    sheet.save(sheet_path)
    print(f"Saved contact sheet: {sheet_path}")


if __name__ == "__main__":
    main()
