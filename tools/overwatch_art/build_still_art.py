"""
OVERWATCH Zero-Quota Tactical Still-Art & UI Asset Generator.

Generates high-resolution, gameplay-accurate 2D art assets into Content/Overwatch/Art/:
  - overwatch_dope_card_real.png   (1200x900)  Real .338 NM 300gr solver dope card
  - overwatch_scope_glass_rgba.png (2048x2048) Transparent optical glass vignette & micro-dust overlay
  - icon_ow_sniper.png             (512x512)   RGBA minimalist tactical sniper emblem
  - icon_ow_spotter.png            (512x512)   RGBA minimalist tactical spotter emblem
  - icon_ow_confirmed.png          (512x512)   RGBA confirmed kill marker emblem
  - icon_ow_civ_fail.png           (512x512)   RGBA non-combatant fail emblem
  - stamp_ow_complete.png          (720x200)   RGBA weathered AAR mission-complete rubber stamp
  - stamp_ow_failed.png            (720x200)   RGBA weathered AAR mission-failed rubber stamp
  - Patches 'SILHOUEITE' -> 'SILHOUETTE' in overwatch_spotter_ref_card.png
"""

from __future__ import annotations

import math
import os
import random
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter, ImageFont
import os as _os
ROOT = _os.path.dirname(_os.path.dirname(_os.path.dirname(_os.path.abspath(__file__))))  # repo root

OUT_DIR = Path(ROOT + r"\Content\Overwatch\Art")
OUT_DIR.mkdir(parents=True, exist_ok=True)


def load_font(size: int, bold: bool = False, mono: bool = False) -> ImageFont.FreeTypeFont:
    """Load a crisp Windows system font with graceful fallback."""
    candidates: list[str] = []
    if mono:
        candidates = (
            ["consolab.ttf", "lucon.ttf", "courbd.ttf"]
            if bold
            else ["consola.ttf", "lucon.ttf", "cour.ttf"]
        )
    else:
        candidates = (
            ["bahnschrift.ttf", "arialbd.ttf", "segoeuib.ttf", "impact.ttf"]
            if bold
            else ["bahnschrift.ttf", "arial.ttf", "segoeui.ttf"]
        )
    win_fonts = Path(r"C:\Windows\Fonts")
    for name in candidates:
        p = win_fonts / name
        if p.exists():
            return ImageFont.truetype(str(p), size)
    return ImageFont.load_default()


def build_dope_card() -> Path:
    """Render a weather-worn, laminated tan .338 NM 300gr ballistic dope card with real solver data."""
    rng = random.Random(338)
    w, h = 1200, 900
    bg = Image.new("RGBA", (w, h), (18, 22, 26, 255))

    # Card bounds
    mx, my = 72, 66
    cw, ch = w - 2 * mx, h - 2 * my

    # Drop shadow
    shadow = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    sd = ImageDraw.Draw(shadow)
    sd.rounded_rectangle([mx + 8, my + 12, mx + cw + 8, my + ch + 12], radius=18, fill=(0, 0, 0, 185))
    shadow = shadow.filter(ImageFilter.GaussianBlur(14))
    bg.alpha_composite(shadow)

    # Base weathered tan card surface
    card = Image.new("RGBA", (cw, ch), (206, 188, 152, 255))
    px = card.load()
    for y in range(ch):
        for x in range(cw):
            # Subtle vignette + organic paper grain
            nx = (x / cw - 0.5) * 2.0
            ny = (y / ch - 0.5) * 2.0
            vig = 1.0 - 0.14 * (nx * nx + ny * ny)
            n = rng.randint(-9, 9)
            r = max(0, min(255, int(204 * vig) + n))
            g = max(0, min(255, int(186 * vig) + n))
            b = max(0, min(255, int(149 * vig) + n))
            px[x, y] = (r, g, b, 255)

    # Faint desert dust smudges
    smudge = Image.new("RGBA", (cw, ch), (0, 0, 0, 0))
    smd = ImageDraw.Draw(smudge)
    for _ in range(18):
        sx = rng.randint(40, cw - 40)
        sy = rng.randint(40, ch - 40)
        sr = rng.randint(45, 160)
        smd.ellipse([sx - sr, sy - sr, sx + sr, sy + sr], fill=(118, 96, 66, rng.randint(8, 20)))
    smudge = smudge.filter(ImageFilter.GaussianBlur(28))
    card.alpha_composite(smudge)

    draw = ImageDraw.Draw(card)
    ink = (26, 28, 25, 235)
    ink_soft = (56, 54, 46, 210)
    accent = (138, 42, 28, 235)

    # Outer tactical border
    draw.rounded_rectangle([18, 18, cw - 18, ch - 18], radius=10, outline=ink, width=4)
    draw.rounded_rectangle([26, 26, cw - 26, ch - 26], radius=6, outline=ink_soft, width=1)

    # Header bar
    draw.rectangle([26, 26, cw - 26, 108], fill=(32, 34, 30, 235))
    f_title = load_font(38, bold=True)
    f_sub = load_font(20, bold=True, mono=True)
    f_hdr = load_font(22, bold=True, mono=True)
    f_row = load_font(24, bold=True, mono=True)
    f_sm = load_font(18, bold=False, mono=True)

    draw.text((76, 40), "OVERWATCH // .338 NM 300gr BALLISTIC DOPE", fill=(224, 210, 178, 255), font=f_title)
    draw.text((76, 82), "MV 820 m/s  |  G7 BC 0.40  |  ZERO 100 m  |  HIDE +200 m  |  0.1 MIL TURRETS", fill=(196, 162, 96, 245), font=f_sub)

    # Left section: Validated Range Table
    tx0, ty0, tx1, ty1 = 42, 130, 710, 560
    draw.rectangle([tx0, ty0, tx1, ty1], outline=ink, width=3)
    draw.rectangle([tx0, ty0, tx1, ty0 + 44], fill=(42, 44, 38, 225))
    draw.text((tx0 + 14, ty0 + 10), "VALIDATED DROP / DRIFT TABLE (NO WIND)", fill=(224, 210, 178, 255), font=f_hdr)

    cols = [
        ("RANGE", 105),
        ("LOS", 105),
        ("ANG", 95),
        ("ELEV", 125),
        ("SPIN", 115),
        ("TOF", 123),
    ]
    y_col = ty0 + 44
    draw.rectangle([tx0, y_col, tx1, y_col + 42], fill=(176, 158, 124, 220), outline=ink, width=2)
    cx = tx0
    for label, col_w in cols:
        draw.text((cx + 10, y_col + 9), label, fill=ink, font=f_hdr)
        cx += col_w
        if cx < tx1:
            draw.line([(cx, y_col), (cx, ty1)], fill=ink, width=2)

    rows = [
        ("1000 m", "1020 m", "-11.3°", " 9.15 mil", "0.21 R", "1.56 s"),
        ("1200 m", "1217 m", " -9.5°", "11.98 mil", "0.27 R", "1.95 s"),
        ("1400 m", "1414 m", " -8.1°", "15.25 mil", "0.34 R", "2.39 s"),
        ("1500 m", "1513 m", " -7.5°", "17.07 mil", "0.37 R", "2.63 s"),
        ("1650 m", "1662 m", " -6.9°", "20.10 mil", "0.43 R", "3.02 s"),
        ("1800 m", "1811 m", " -6.3°", "23.48 mil", "0.50 R", "3.44 s"),
    ]
    ry = y_col + 42
    row_h = (ty1 - ry) // len(rows)
    for idx, row in enumerate(rows):
        if idx % 2 == 1:
            draw.rectangle([tx0 + 2, ry, tx1 - 2, ry + row_h], fill=(186, 168, 134, 125))
        draw.line([(tx0, ry), (tx1, ry)], fill=ink_soft, width=1)
        cx = tx0
        for j, (val, (_, col_w)) in enumerate(zip(row, cols)):
            color = accent if j == 3 else ink
            draw.text((cx + 8, ry + 14), val, fill=color, font=f_row)
            cx += col_w
        ry += row_h

    # Right section: Wind-Clock Compass
    wx0, wy0, wx1, wy1 = 734, 130, cw - 42, 560
    draw.rectangle([wx0, wy0, wx1, wy1], outline=ink, width=3)
    draw.rectangle([wx0, wy0, wx1, wy0 + 44], fill=(42, 44, 38, 225))
    draw.text((wx0 + 16, wy0 + 10), "WIND-CLOCK VALUE", fill=(224, 210, 178, 255), font=f_hdr)

    ccx = (wx0 + wx1) // 2
    ccy = wy0 + 205
    rad = 112
    draw.ellipse([ccx - rad, ccy - rad, ccx + rad, ccy + rad], outline=ink, width=3)
    draw.ellipse([ccx - rad // 2, ccy - rad // 2, ccx + rad // 2, ccy + rad // 2], outline=ink_soft, width=1)
    for deg in range(0, 360, 30):
        a = math.radians(deg - 90)
        x_in = ccx + int((rad - 12) * math.cos(a))
        y_in = ccy + int((rad - 12) * math.sin(a))
        x_out = ccx + int(rad * math.cos(a))
        y_out = ccy + int(rad * math.sin(a))
        draw.line([(x_in, y_in), (x_out, y_out)], fill=ink, width=2)
    # Crosshair
    draw.line([(ccx - rad, ccy), (ccx + rad, ccy)], fill=ink_soft, width=2)
    draw.line([(ccx, ccy - rad), (ccx, ccy + rad)], fill=ink_soft, width=2)
    draw.text((ccx - 10, ccy - rad - 28), "12", fill=ink, font=f_hdr)
    draw.text((ccx - 6, ccy + rad + 6), "6", fill=ink, font=f_hdr)
    draw.text((ccx + rad + 10, ccy - 12), "3", fill=accent, font=f_hdr)
    draw.text((ccx - rad - 24, ccy - 12), "9", fill=accent, font=f_hdr)
    draw.text((ccx - 36, ccy - 68), "0.0x", fill=ink_soft, font=f_sm)
    draw.text((ccx + 18, ccy - 44), "0.5x", fill=ink, font=f_sm)
    draw.text((ccx + 26, ccy - 8), "1.0x", fill=accent, font=f_sm)
    draw.text((ccx - 74, ccy - 8), "1.0x", fill=accent, font=f_sm)

    f_xs = load_font(15, bold=True, mono=True)
    draw.text((wx0 + 14, wy1 - 72), "FLAG ANGLE / 4 = MPH", fill=ink, font=f_xs)
    draw.text((wx0 + 14, wy1 - 48), "BOIL=CALM | FLAT=5+ m/s", fill=ink_soft, font=f_xs)

    # Bottom section: Cosine Angle Cheat Sheet + Lead Notes
    bx0, by0, bx1, by1 = 42, 582, cw - 42, ch - 42
    draw.rectangle([bx0, by0, bx1, by1], outline=ink, width=3)
    draw.rectangle([bx0, by0, bx1, by0 + 38], fill=(42, 44, 38, 225))
    draw.text((bx0 + 14, by0 + 7), "COSINE ANGLE CORRECTION (HORIZ = LOS × COS θ)   //   MOVER LEAD", fill=(224, 210, 178, 255), font=f_hdr)

    cos_vals = [
        ("10°", "0.98"),
        ("15°", "0.97"),
        ("20°", "0.94"),
        ("25°", "0.91"),
        ("30°", "0.87"),
        ("35°", "0.82"),
    ]
    cx = bx0 + 16
    for ang, mult in cos_vals:
        draw.rectangle([cx, by0 + 52, cx + 92, by0 + 128], outline=ink_soft, width=2, fill=(188, 170, 136, 130))
        draw.text((cx + 22, by0 + 60), ang, fill=ink, font=f_hdr)
        draw.text((cx + 18, by0 + 92), f"×{mult}", fill=accent, font=f_hdr)
        cx += 98

    draw.line([(cx + 6, by0 + 48), (cx + 6, by1 - 12)], fill=ink, width=2)
    draw.text((cx + 18, by0 + 52), "WALK (1.4 m/s):", fill=ink, font=f_hdr)
    draw.text((cx + 18, by0 + 82), "1200m ~2.2m | 1500m ~2.5m", fill=ink_soft, font=f_xs)
    draw.text((cx + 18, by0 + 108), "DIAL ELEV · HOLD WIND", fill=accent, font=f_hdr)

    # Composite rounded card onto dark backdrop
    mask = Image.new("L", (cw, ch), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, cw, ch], radius=16, fill=255)
    bg.paste(card, (mx, my), mask)

    # Olive gaffer tape strips at all 4 corners
    tape_color = (96, 102, 74, 225)
    corners = [
        (mx + 25, my + 20, -38),
        (mx + cw - 25, my + 20, 38),
        (mx + 25, my + ch - 20, 38),
        (mx + cw - 25, my + ch - 20, -38),
    ]
    for tx, ty, angle in corners:
        strip = Image.new("RGBA", (180, 56), (0, 0, 0, 0))
        std = ImageDraw.Draw(strip)
        std.rectangle([8, 6, 172, 50], fill=tape_color, outline=(68, 74, 52, 240), width=2)
        for lx in range(14, 170, 6):
            std.line([(lx, 7), (lx, 49)], fill=(80, 86, 60, 70), width=1)
        rot = strip.rotate(angle, expand=True, resample=Image.BICUBIC)
        bg.alpha_composite(rot, (tx - rot.width // 2, ty - rot.height // 2))

    out = OUT_DIR / "overwatch_dope_card_real.png"
    bg.save(out)
    return out


def build_scope_glass_overlay() -> Path:
    """Create a 2048x2048 true RGBA optical glass overlay (clear center, AR edge tint, micro-dust, vignette)."""
    rng = random.Random(2060)
    size = 2048
    img = Image.new("RGBA", (size, size), (0, 0, 0, 0))

    # Build radial vignette + subtle emerald/amber anti-reflective edge ring at 512 then upscale smoothly
    s = 512
    rad_layer = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    px = rad_layer.load()
    half = s * 0.5
    for y in range(s):
        dy = (y - half) / half
        for x in range(s):
            dx = (x - half) / half
            r = math.hypot(dx, dy)
            if r < 0.72:
                continue
            elif r < 0.94:
                # Subtle optical anti-reflective green/amber coating tint near tube rim
                t = (r - 0.72) / 0.22
                tint_a = int(28 * (t ** 2.2))
                # Top-left warm amber bounce, bottom-right emerald AR coating
                if dx + dy < 0:
                    px[x, y] = (140, 108, 62, tint_a)
                else:
                    px[x, y] = (32, 92, 74, tint_a)
            elif r < 1.0:
                # Crisp soft optical shadow ring inside tube edge
                t = (r - 0.94) / 0.06
                a = int(28 + 210 * (t ** 1.6))
                px[x, y] = (8, 10, 12, min(255, a))
            else:
                px[x, y] = (4, 5, 6, 255)

    rad_up = rad_layer.resize((size, size), Image.BICUBIC)
    img.alpha_composite(rad_up)

    # Micro-dust specks & faint glass smudge near perimeter (keep center 0..0.55 crystal clear)
    dust = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    dd = ImageDraw.Draw(dust)
    c = size // 2
    for _ in range(160):
        ang = rng.uniform(0, math.tau)
        dist = rng.uniform(0.56, 0.93) * c
        x = int(c + dist * math.cos(ang))
        y = int(c + dist * math.sin(ang))
        rad = rng.randint(1, 3)
        alpha = rng.randint(18, 62)
        dd.ellipse([x - rad, y - rad, x + rad, y + rad], fill=(220, 212, 196, alpha))
    dust = dust.filter(ImageFilter.GaussianBlur(0.8))
    img.alpha_composite(dust)

    out = OUT_DIR / "overwatch_scope_glass_rgba.png"
    img.save(out)
    return out


def build_emblems_and_stamps() -> list[Path]:
    """Generate crisp transparent tactical stencil emblems and weathered AAR rubber stamps."""
    saved: list[Path] = []
    amber = (224, 178, 96, 255)
    cream = (232, 224, 206, 255)
    crimson = (198, 56, 44, 255)
    olive = (134, 168, 106, 255)

    def new_icon() -> tuple[Image.Image, ImageDraw.ImageDraw]:
        im = Image.new("RGBA", (512, 512), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        # Outer stencil ring with 4 tactical breaks
        for start in (12, 102, 192, 282):
            d.arc([32, 32, 480, 480], start=start, end=start + 66, fill=amber, width=14)
        return im, d

    # 1. Sniper icon: precision mil-dot crosshair + .338 bullet silhouette
    im, d = new_icon()
    d.line([(256, 72), (256, 196)], fill=cream, width=10)
    d.line([(256, 316), (256, 440)], fill=cream, width=10)
    d.line([(72, 256), (196, 256)], fill=cream, width=10)
    d.line([(316, 256), (440, 256)], fill=cream, width=10)
    for off in (110, 145, 180):
        for sgn in (-1, 1):
            d.line([(256 + sgn * off, 244), (256 + sgn * off, 268)], fill=amber, width=5)
            d.line([(244, 256 + sgn * off), (268, 256 + sgn * off)], fill=amber, width=5)
    d.ellipse([246, 246, 266, 266], fill=amber)
    p = OUT_DIR / "icon_ow_sniper.png"
    im.save(p)
    saved.append(p)

    # 2. Spotter icon: angled spotting scope + LRF range arcs
    im, d = new_icon()
    # Scope body polygon
    d.polygon([(140, 260), (310, 224), (326, 294), (156, 312)], fill=cream)
    # Angled eyepiece
    d.polygon([(156, 272), (108, 212), (132, 194), (178, 254)], fill=amber)
    # Tripod legs
    d.line([(230, 304), (175, 405)], fill=cream, width=12)
    d.line([(230, 304), (230, 412)], fill=cream, width=10)
    d.line([(230, 304), (285, 405)], fill=cream, width=12)
    # LRF emission arcs
    for r in (56, 92, 128):
        d.arc([330 - r // 3, 256 - r, 330 + r, 256 + r], start=-38, end=38, fill=amber, width=8)
    p = OUT_DIR / "icon_ow_spotter.png"
    im.save(p)
    saved.append(p)

    # 3. Confirmed Kill emblem
    im, d = new_icon()
    d.ellipse([148, 148, 364, 364], outline=cream, width=12)
    d.line([(168, 168), (344, 344)], fill=crimson, width=18)
    d.line([(344, 168), (168, 344)], fill=crimson, width=18)
    p = OUT_DIR / "icon_ow_confirmed.png"
    im.save(p)
    saved.append(p)

    # 4. Civilian Fail warning emblem
    im, d = new_icon()
    d.polygon([(256, 108), (404, 372), (108, 372)], outline=crimson, width=16)
    d.line([(256, 184), (256, 292)], fill=crimson, width=22)
    d.ellipse([242, 316, 270, 344], fill=crimson)
    p = OUT_DIR / "icon_ow_civ_fail.png"
    im.save(p)
    saved.append(p)

    # 5 & 6. Weathered AAR Rubber Stamps
    rng = random.Random(909)
    for fname, text, color in [
        ("stamp_ow_complete.png", "MISSION COMPLETE", olive),
        ("stamp_ow_failed.png", "MISSION FAILED", crimson),
    ]:
        st = Image.new("RGBA", (720, 200), (0, 0, 0, 0))
        sd = ImageDraw.Draw(st)
        sd.rounded_rectangle([18, 22, 702, 178], radius=14, outline=color, width=10)
        sd.rounded_rectangle([32, 36, 688, 164], radius=8, outline=color, width=3)
        fnt = load_font(62, bold=True)
        bbox = sd.textbbox((0, 0), text, font=fnt)
        tw, th = bbox[2] - bbox[0], bbox[3] - bbox[1]
        sd.text(((720 - tw) // 2, (200 - th) // 2 - 8), text, fill=color, font=fnt)
        # Subtle rubber-stamp ink grit
        spx = st.load()
        for _ in range(9500):
            gx = rng.randint(0, 719)
            gy = rng.randint(0, 199)
            r, g, b, a = spx[gx, gy]
            if a > 0:
                spx[gx, gy] = (r, g, b, int(a * rng.uniform(0.25, 0.75)))
        st = st.rotate(-4, expand=False, resample=Image.BICUBIC)
        out_p = OUT_DIR / fname
        st.save(out_p)
        saved.append(out_p)

    return saved


def fix_spotter_ref_typo() -> Path | None:
    """Cleanly patch 'SILHOUEITE' -> 'SILHOUETTE' in overwatch_spotter_ref_card.png."""
    p = OUT_DIR / "overwatch_spotter_ref_card.png"
    if not p.exists():
        return None
    im = Image.open(p).convert("RGB")
    draw = ImageDraw.Draw(im)
    # Sample local weathered card background near the header (top-left panel)
    bg_sample = im.getpixel((38, 36))
    # Cover just the first line of header text in the left card half
    draw.rectangle([28, 34, 218, 52], fill=bg_sample)
    f = load_font(12, bold=True)
    draw.text((34, 36), "ARMED INSURGENT SILHOUETTE", fill=(26, 28, 24), font=f)
    im.save(p)
    return p


def main() -> None:
    dope = build_dope_card()
    glass = build_scope_glass_overlay()
    extras = build_emblems_and_stamps()
    fixed = fix_spotter_ref_typo()
    print("Generated:")
    for item in [dope, glass, *extras]:
        print(f"  {item}")
    if fixed:
        print(f"Patched typo in: {fixed}")


if __name__ == "__main__":
    main()
