"""
OVERWATCH Procedural PBR Texture Set & Intel Recon Map Generator (Zero-Quota).

Generates 1024x1024 seamless PBR texture maps (Albedo _D, Normal _N, Roughness _R)
into Content/Overwatch/Textures/ for Blender FBX + Unreal Engine 5 import:
  - T_OW_CerakoteFDE_{D,N,R}.png     Matte FDE Cerakote with micro-speckle & subtle wear
  - T_OW_AnodizedBlack_{D,N,R}.png   Brushed anodized aluminum with machining grain
  - T_OW_GunmetalSteel_{D,N,R}.png   Parkerized dark gunmetal steel
  - T_OW_OlivePolymer_{D,N,R}.png    Stippled olive-drab tactical armor polymer
  - T_OW_Cordura_{D,N,R}.png         1000D woven coyote-tan Cordura / burlap fabric
  - T_OW_DopeCover_{D,N,R}.png       Weathered tan waterproof DOPE notebook cover
  - T_OW_KestrelLCD_D.png            Crisp tactical ballistic wind-meter LCD display
And 1280x720 overhead valley recon map:
  - Content/Overwatch/Art/overwatch_intel_map.png
"""

from __future__ import annotations

import math
import random
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter, ImageFont
import os as _os
ROOT = _os.path.dirname(_os.path.dirname(_os.path.dirname(_os.path.abspath(__file__))))  # repo root

TEX_DIR = Path(ROOT + r"\Content\Overwatch\Textures")
ART_DIR = Path(ROOT + r"\Content\Overwatch\Art")
TEX_DIR.mkdir(parents=True, exist_ok=True)
ART_DIR.mkdir(parents=True, exist_ok=True)


def load_font(size: int, bold: bool = False, mono: bool = False) -> ImageFont.FreeTypeFont:
    win_fonts = Path(r"C:\Windows\Fonts")
    names = (
        (["consolab.ttf", "lucon.ttf"] if bold else ["consola.ttf", "lucon.ttf"])
        if mono
        else (["bahnschrift.ttf", "arialbd.ttf"] if bold else ["bahnschrift.ttf", "arial.ttf"])
    )
    for n in names:
        p = win_fonts / n
        if p.exists():
            return ImageFont.truetype(str(p), size)
    return ImageFont.load_default()


def height_to_normal(height_img: Image.Image, strength: float = 2.0) -> Image.Image:
    """Convert a grayscale heightmap image to a tangent-space normal map (OpenGL/UE compatible)."""
    w, h = height_img.size
    hp = height_img.load()
    norm = Image.new("RGB", (w, h))
    np = norm.load()
    for y in range(h):
        ym = (y - 1) % h
        yp = (y + 1) % h
        for x in range(w):
            xm = (x - 1) % w
            xp = (x + 1) % w
            dx = (hp[xp, y] - hp[xm, y]) / 255.0 * strength
            dy = (hp[x, yp] - hp[x, ym]) / 255.0 * strength
            nx, ny, nz = -dx, -dy, 1.0
            inv = 1.0 / math.sqrt(nx * nx + ny * ny + nz * nz)
            np[x, y] = (
                int((nx * inv * 0.5 + 0.5) * 255),
                int((ny * inv * 0.5 + 0.5) * 255),
                int((nz * inv * 0.5 + 0.5) * 255),
            )
    return norm


def make_noise_surface(
    name: str,
    base_rgb: tuple[int, int, int],
    grain: int,
    streak_x: float,
    rough_base: int,
    rough_var: int,
    norm_strength: float,
    seed: int,
    size: int = 512,
    weave: bool = False,
) -> None:
    rng = random.Random(seed)
    alb = Image.new("RGB", (size, size))
    hgt = Image.new("L", (size, size))
    rgh = Image.new("L", (size, size))
    ap, hp, rp = alb.load(), hgt.load(), rgh.load()

    # Precompute row streaks for brushed metal if requested
    row_bias = [rng.uniform(-1.0, 1.0) * streak_x for _ in range(size)]
    for y in range(size):
        rb = row_bias[y]
        for x in range(size):
            n = rng.uniform(-1.0, 1.0)
            if weave:
                # 1000D Cordura basket weave
                wx = math.sin(x * 0.78) * math.cos(y * 0.78)
                wy = math.sin((x + y) * 0.39) * 0.4
                val = (wx + wy) * 0.55 + n * 0.35
            else:
                val = n * 0.75 + rb
            delta = int(val * grain)
            ap[x, y] = (
                max(0, min(255, base_rgb[0] + delta)),
                max(0, min(255, base_rgb[1] + delta)),
                max(0, min(255, base_rgb[2] + delta)),
            )
            hp[x, y] = max(0, min(255, int(128 + val * 72)))
            rp[x, y] = max(0, min(255, int(rough_base - val * rough_var)))

    if streak_x > 0.2:
        alb = alb.filter(ImageFilter.GaussianBlur(0.6))
        hgt = hgt.filter(ImageFilter.GaussianBlur(0.6))

    nrm = height_to_normal(hgt, strength=norm_strength)
    alb.save(TEX_DIR / f"{name}_D.png")
    nrm.save(TEX_DIR / f"{name}_N.png")
    rgh.save(TEX_DIR / f"{name}_R.png")
    print(f"Generated PBR set: {name}_{{D,N,R}}.png")


def build_dope_cover_texture() -> None:
    """Weathered tan waterproof tactical notebook cover texture for SM_OW_DopeBook."""
    rng = random.Random(404)
    w, h = 1024, 1024
    alb = Image.new("RGB", (w, h), (168, 148, 114))
    hgt = Image.new("L", (w, h), 128)
    ap, hp = alb.load(), hgt.load()

    for y in range(h):
        for x in range(w):
            # Subtle waterproof canvas grain
            wv = math.sin(x * 0.55) * math.cos(y * 0.55) * 6 + rng.randint(-7, 7)
            nx = (x / w - 0.5) * 2.0
            ny = (y / h - 0.5) * 2.0
            vig = 1.0 - 0.16 * (nx * nx + ny * ny)
            ap[x, y] = (
                max(0, min(255, int(168 * vig + wv))),
                max(0, min(255, int(148 * vig + wv))),
                max(0, min(255, int(114 * vig + wv))),
            )
            hp[x, y] = max(0, min(255, int(128 + wv * 4)))

    d = ImageDraw.Draw(alb)
    ink = (28, 30, 26)
    f_big = load_font(64, bold=True)
    f_mid = load_font(36, bold=True, mono=True)
    f_sm = load_font(26, bold=True, mono=True)

    # Frame & tactical header
    d.rounded_rectangle([64, 64, w - 64, h - 64], radius=16, outline=ink, width=8)
    d.rectangle([96, 110, w - 96, 224], fill=(32, 35, 30))
    d.text((130, 134), "OVERWATCH // DOPE", fill=(216, 198, 162), font=f_big)

    d.text((112, 264), "CALIBER: .338 NM 300 GR", fill=ink, font=f_mid)
    d.text((112, 314), "ZERO: 100 M  |  0.1 MIL", fill=ink, font=f_mid)
    d.line([(104, 376), (w - 104, 376)], fill=ink, width=5)

    # Mini range table printed on cover
    rows = [
        ("1000 M", " 9.15 MIL", "0.21 R", "1.56 S"),
        ("1200 M", "11.98 MIL", "0.27 R", "1.95 S"),
        ("1500 M", "17.07 MIL", "0.37 R", "2.63 S"),
        ("1800 M", "23.48 MIL", "0.50 R", "3.44 S"),
    ]
    y = 410
    for rng_s, el, dr, tof in rows:
        d.rectangle([108, y, w - 108, y + 66], outline=ink, width=3)
        d.text((126, y + 18), f"{rng_s}   {el}   {dr}   {tof}", fill=ink, font=f_sm)
        y += 82

    # Bottom stamp
    d.rectangle([108, 770, w - 108, 888], outline=ink, width=5)
    d.text((138, 796), "ALL-WEATHER BALLISTIC LOG", fill=ink, font=f_mid)
    d.text((138, 842), "DIAL ELEVATION · HOLD WIND", fill=(128, 42, 28), font=f_sm)

    nrm = height_to_normal(hgt, strength=1.4)
    rgh = Image.new("L", (w, h), 195)
    alb.save(TEX_DIR / "T_OW_DopeCover_D.png")
    nrm.save(TEX_DIR / "T_OW_DopeCover_N.png")
    rgh.save(TEX_DIR / "T_OW_DopeCover_R.png")
    print("Generated PBR set: T_OW_DopeCover_{D,N,R}.png")


def build_kestrel_lcd() -> None:
    """Crisp dark olive-green backlit ballistic weather meter LCD readout."""
    w, h = 512, 384
    im = Image.new("RGB", (w, h), (34, 48, 36))
    d = ImageDraw.Draw(im)
    fg = (178, 224, 152)
    dim = (96, 132, 86)
    f_big = load_font(86, bold=True, mono=True)
    f_mid = load_font(34, bold=True, mono=True)
    f_sm = load_font(24, bold=True, mono=True)

    d.rectangle([14, 14, w - 14, h - 14], outline=dim, width=4)
    d.text((34, 28), "WIND SPD   CROSS 09:00", fill=dim, font=f_sm)
    d.line([(28, 66), (w - 28, 66)], fill=dim, width=2)
    d.text((34, 86), "4.2", fill=fg, font=f_big)
    d.text((214, 128), "m/s", fill=fg, font=f_mid)
    d.line([(28, 204), (w - 28, 204)], fill=dim, width=2)
    d.text((34, 224), "ALT   1,420 m", fill=fg, font=f_mid)
    d.text((34, 274), "BARO  1012 hPa", fill=fg, font=f_mid)
    d.text((34, 324), "TEMP  27.4 C   DA +380", fill=dim, font=f_sm)
    im.save(TEX_DIR / "T_OW_KestrelLCD_D.png")
    print("Generated LCD texture: T_OW_KestrelLCD_D.png")


def build_intel_recon_map() -> None:
    """Generate a 1280x720 overhead tactical topo recon map for the INTEL tab."""
    rng = random.Random(1337)
    w, h = 1280, 720
    im = Image.new("RGB", (w, h), (18, 22, 26))
    d = ImageDraw.Draw(im)

    # Subtle grid
    for x in range(0, w, 64):
        d.line([(x, 0), (x, h)], fill=(28, 34, 40), width=1)
    for y in range(0, h, 64):
        d.line([(0, y), (w, y)], fill=(28, 34, 40), width=1)

    # Topographic elevation contour rings (ridge on left, valley floor center, far hills right)
    contour_centers = [
        (170, 360, 140, 290, 9),   # Overwatch ridge
        (1060, 210, 190, 150, 7),  # North canyon wall
        (1080, 560, 210, 160, 7),  # South canyon wall
        (680, 120, 160, 100, 5),
        (690, 620, 180, 110, 5),
    ]
    for cx, cy, rx, ry, rings in contour_centers:
        for i in range(1, rings + 1):
            t = i / rings
            col = (58 + int(28 * (1 - t)), 50 + int(22 * (1 - t)), 36 + int(10 * (1 - t)))
            d.ellipse(
                [cx - int(rx * t), cy - int(ry * t), cx + int(rx * t), cy + int(ry * t)],
                outline=col,
                width=2 if i % 3 == 0 else 1,
            )

    # Winding dirt track through the valley
    track = [(180, 540), (380, 490), (580, 420), (790, 390), (960, 360), (1180, 310)]
    d.line(track, fill=(92, 82, 62), width=6)
    d.line(track, fill=(138, 120, 88), width=2)

    # Distance range arcs from the Hide (1000m, 1200m, 1500m, 1800m)
    hx, hy = 175, 360
    amber = (218, 172, 92)
    amber_dim = (112, 92, 56)
    f_hdr = load_font(22, bold=True, mono=True)
    f_sm = load_font(16, bold=True, mono=True)
    f_title = load_font(34, bold=True)

    for dist_m, rad in [(1000, 420), (1200, 540), (1500, 720), (1800, 900)]:
        d.arc([hx - rad, hy - rad, hx + rad, hy + rad], start=-38, end=38, fill=amber_dim, width=2)
        d.text((hx + rad - 26, hy - 220), f"{dist_m}M", fill=amber, font=f_sm)

    # Line-of-fire firing cone
    d.line([(hx, hy), (1140, 170)], fill=(140, 114, 68), width=1)
    d.line([(hx, hy), (1140, 550)], fill=(140, 114, 68), width=1)

    # Hide marker
    d.ellipse([hx - 14, hy - 14, hx + 14, hy + 14], outline=amber, width=3)
    d.ellipse([hx - 4, hy - 4, hx + 4, hy + 4], fill=amber)
    d.text((hx - 54, hy + 22), "HIDE (+200M)", fill=amber, font=f_sm)

    # Mud compound footprint at ~1500m
    cx, cy = 895, 355
    d.rectangle([cx - 44, cy - 34, cx + 44, cy + 34], outline=(204, 72, 58), width=3)
    d.rectangle([cx - 28, cy - 18, cx - 4, cy + 8], fill=(82, 44, 38))
    d.rectangle([cx + 8, cy - 22, cx + 32, cy + 20], fill=(82, 44, 38))
    d.text((cx - 56, cy - 58), "COMPOUND // 1500M", fill=(224, 92, 76), font=f_sm)

    # Target patrol diamonds
    for tx, ty, lbl in [(610, 375, "STEEL 1000"), (735, 345, "PATROL A"), (965, 325, "VEHICLE"), (1045, 395, "OVERLOOK 1800")]:
        d.polygon([(tx, ty - 9), (tx + 9, ty), (tx, ty + 9), (tx - 9, ty)], outline=(224, 182, 102), width=2)
        d.text((tx + 14, ty - 8), lbl, fill=(210, 202, 184), font=f_sm)

    # Top-left & bottom-right tactical dossier headers
    d.rectangle([24, 20, 445, 96], fill=(14, 17, 20), outline=amber_dim, width=2)
    d.text((40, 30), "AO RECON // VALLEY SECTOR", fill=(232, 224, 206), font=f_title)
    d.text((40, 68), "ELEV DROP: -200 M  |  BAND: 1000-1800 M", fill=amber, font=f_sm)

    # Wind direction compass bottom-left
    wx, wy = 92, 628
    d.ellipse([wx - 42, wy - 42, wx + 42, wy + 42], outline=amber_dim, width=2)
    d.line([(wx, wy - 48), (wx, wy + 48)], fill=amber_dim, width=1)
    d.line([(wx - 48, wy), (wx + 48, wy)], fill=amber_dim, width=1)
    d.text((wx - 6, wy - 64), "N", fill=amber, font=f_sm)
    d.text((wx + 56, wy - 10), "PREVAILING CROSSWIND", fill=(184, 176, 158), font=f_sm)

    # Frame border
    d.rectangle([10, 10, w - 10, h - 10], outline=(68, 64, 52), width=2)

    out = ART_DIR / "overwatch_intel_map.png"
    im.save(out)
    print(f"Generated Intel recon map: {out}")


def main() -> None:
    make_noise_surface("T_OW_CerakoteFDE", (142, 124, 92), grain=11, streak_x=0.05, rough_base=168, rough_var=26, norm_strength=1.4, seed=11)
    make_noise_surface("T_OW_AnodizedBlack", (34, 37, 42), grain=8, streak_x=0.45, rough_base=110, rough_var=24, norm_strength=1.2, seed=22)
    make_noise_surface("T_OW_GunmetalSteel", (62, 66, 72), grain=10, streak_x=0.65, rough_base=88, rough_var=28, norm_strength=1.5, seed=33)
    make_noise_surface("T_OW_OlivePolymer", (74, 84, 58), grain=12, streak_x=0.05, rough_base=178, rough_var=22, norm_strength=1.8, seed=44)
    make_noise_surface("T_OW_Cordura", (152, 134, 100), grain=16, streak_x=0.0, rough_base=220, rough_var=20, norm_strength=2.4, seed=55, weave=True)
    build_dope_cover_texture()
    build_kestrel_lcd()
    build_intel_recon_map()


if __name__ == "__main__":
    main()
