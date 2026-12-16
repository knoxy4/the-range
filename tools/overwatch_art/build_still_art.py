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

OUT_DIR = Path(ROOT) / "Content" / "Overwatch" / "Art"
OUT_DIR.mkdir(parents=True, exist_ok=True)
UI_FONTS = Path(ROOT) / "Content" / "Overwatch" / "UI" / "Fonts"


# Point-mass G7 solver, line for line with site/solver.js and Source/TheRange/OverwatchBallistics.cpp,
# so the printed card can never drift from the dope strip under the scope again.
_G7 = [(0, .1198), (.05, .1197), (.1, .1196), (.15, .1194), (.2, .1193), (.25, .1194), (.3, .1194), (.35, .1194),
       (.4, .1193), (.45, .1193), (.5, .1194), (.55, .1193), (.6, .1194), (.65, .1197), (.7, .1202), (.725, .1207),
       (.75, .1215), (.775, .1226), (.8, .1242), (.825, .1266), (.85, .1306), (.875, .1368), (.9, .1464), (.925, .166),
       (.95, .2054), (.975, .2993), (1, .3803), (1.025, .4015), (1.05, .4043), (1.075, .4034), (1.1, .4014),
       (1.125, .3987), (1.15, .3955), (1.2, .3884), (1.25, .381), (1.3, .3732), (1.35, .3657), (1.4, .358), (1.5, .344),
       (1.55, .3376), (1.6, .3315), (1.65, .326), (1.7, .3209), (1.75, .316), (1.8, .3117), (1.85, .3078), (1.9, .3042),
       (1.95, .301), (2, .298), (2.05, .2951), (2.1, .2922), (2.15, .2892), (2.2, .2864), (2.25, .2835), (2.3, .2807),
       (2.35, .2779), (2.4, .2752), (2.45, .2725), (2.5, .2697), (2.6, .267), (2.7, .2643), (2.8, .2615), (2.9, .2588),
       (3, .2561)]


def _cd(m: float) -> float:
    if m <= _G7[0][0]:
        return _G7[0][1]
    if m >= _G7[-1][0]:
        return _G7[-1][1]
    for (m0, c0), (m1, c1) in zip(_G7, _G7[1:]):
        if m0 <= m < m1:
            return c0 + (c1 - c0) * (m - m0) / (m1 - m0)
    return _G7[-1][1]


def _integrate(mv, bc, sg, dir_xz, stop):
    air, vs, dt, g = 1.05, 336.0, 0.002, 9.80665
    k = air * math.pi / (8 * max(bc, 0.05) * 703.0696)
    px = pz = 0.0
    vx, vz = dir_xz[0] * mv, dir_xz[1] * mv
    t = 0.0
    while t < 12:
        sp = math.hypot(vx, vz)
        a = k * _cd(sp / vs) * sp
        vx -= vx * a * dt
        vz -= (vz * a + g) * dt
        px += vx * dt
        pz += vz * dt
        t += dt
        if stop(px, pz):
            break
    spin = 1.25 * (sg + 1.2) * max(t, 0) ** 1.83 * 0.0254
    return px, pz, t, spin


def solve_dope(rng_m: float, angle_deg: float, mv=820.0, bc=0.40, sg=1.8, zero=100.0):
    """Elevation (mil above the zero), spin drift (mil), time of flight (s) for a shot at angle_deg."""
    zx, zz, _, _ = _integrate(mv, bc, sg, (1, 0), lambda x, z: x >= zero)
    z0 = math.atan2(-zz, zero)
    a = math.radians(angle_deg)
    los, up = (math.cos(a), math.sin(a)), (-math.sin(a), math.cos(a))

    def shot(th):
        d = (los[0] * math.cos(th) + up[0] * math.sin(th), los[1] * math.cos(th) + up[1] * math.sin(th))
        x, z, t, spin = _integrate(mv, bc, sg, d, lambda x, z: x * los[0] + z * los[1] >= rng_m)
        return x * up[0] + z * up[1], t, spin

    lo, hi = 0.0, math.radians(6)
    for _ in range(40):
        mid = 0.5 * (lo + hi)
        if shot(mid)[0] < 0:
            lo = mid
        else:
            hi = mid
    th = 0.5 * (lo + hi)
    _, tof, spin = shot(th)
    return (th - z0) * 1000.0, spin / rng_m * 1000.0, tof


def load_font(size: int, bold: bool = False, mono: bool = False) -> ImageFont.FreeTypeFont:
    """The game's own UI faces (IBM Plex, bundled under Content/Overwatch/UI/Fonts), then Windows fonts."""
    bundled = UI_FONTS / (("IBMPlexMono-SemiBold.ttf" if bold else "IBMPlexMono-Regular.ttf") if mono
                          else ("IBMPlexSansCondensed-SemiBold.ttf" if bold else "IBMPlexSansCondensed-Medium.ttf"))
    if bundled.exists() and bundled.stat().st_size > 1024:   # not an LFS pointer
        return ImageFont.truetype(str(bundled), size)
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
    f_row = load_font(21, bold=True, mono=True)
    f_sm = load_font(18, bold=False, mono=True)

    draw.text((76, 40), "OVERWATCH // .338 NM 300gr BALLISTIC DOPE", fill=(224, 210, 178, 255), font=f_title)
    draw.text((76, 82), "MV 820 m/s  |  G7 BC 0.40  |  ZERO 100 m  |  HIDE +200 m  |  0.1 MIL TURRETS", fill=(196, 162, 96, 245), font=f_sub)

    # Left section: Validated Range Table
    tx0, ty0, tx1, ty1 = 42, 130, 710, 560
    draw.rectangle([tx0, ty0, tx1, ty1], outline=ink, width=3)
    draw.rectangle([tx0, ty0, tx1, ty0 + 44], fill=(42, 44, 38, 225))
    draw.text((tx0 + 14, ty0 + 10), "VALIDATED DROP / DRIFT TABLE (NO WIND)", fill=(224, 210, 178, 255), font=f_hdr)

    cols = [
        ("RANGE", 100),
        ("LOS", 100),
        ("ANG", 110),
        ("ELEV MIL", 125),
        ("SPIN", 115),
        ("TOF", 118),
    ]
    y_col = ty0 + 44
    draw.rectangle([tx0, y_col, tx1, y_col + 42], fill=(176, 158, 124, 220), outline=ink, width=2)
    cx = tx0
    for label, col_w in cols:
        draw.text((cx + 10, y_col + 9), label, fill=ink, font=f_hdr)
        cx += col_w
        if cx < tx1:
            draw.line([(cx, y_col), (cx, ty1)], fill=ink, width=2)

    hide_m = 200.0
    rows = []
    tofs = {}
    for r in (1000, 1200, 1400, 1500, 1650, 1800):
        ang = -math.degrees(math.atan2(hide_m, r))
        elev, spin, tof = solve_dope(float(r), ang)
        tofs[r] = tof
        rows.append((f"{r} m", f"{math.hypot(r, hide_m):.0f} m", f"{ang:.1f}°", f"{elev:.1f}", f"{spin:.2f} R", f"{tof:.2f} s"))
    ry = y_col + 42
    row_h = (ty1 - ry) // len(rows)
    for idx, row in enumerate(rows):
        if idx % 2 == 1:
            draw.rectangle([tx0 + 2, ry, tx1 - 2, ry + row_h], fill=(186, 168, 134, 125))
        draw.line([(tx0, ry), (tx1, ry)], fill=ink_soft, width=1)
        cx = tx0
        for j, (val, (_, col_w)) in enumerate(zip(row, cols)):
            color = accent if j == 3 else ink
            tw = draw.textlength(val, font=f_row)
            draw.text((cx + col_w - 14 - tw, ry + 16), val, fill=color, font=f_row)   # right-aligned, inside its cell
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
    # Clock values: 12/6 none, 1-5-7-11 half, 2-3-4 and 8-9-10 full. Labels sit in the quadrants, clear of the lines.
    for deg, txt, col in ((30, "½", ink), (60, "1", accent), (120, "1", accent), (150, "½", ink),
                          (210, "½", ink), (240, "1", accent), (300, "1", accent), (330, "½", ink)):
        a = math.radians(deg - 90)
        lx = ccx + (rad - 34) * math.cos(a)
        ly = ccy + (rad - 34) * math.sin(a)
        tw = draw.textlength(txt, font=f_sm)
        draw.text((lx - tw / 2, ly - 11), txt, fill=col, font=f_sm)
    f_xs = load_font(15, bold=True, mono=True)
    draw.text((wx0 + 14, wy1 - 72), "FLAG ANGLE / 9 = m/s", fill=ink, font=f_xs)
    draw.text((wx0 + 14, wy1 - 48), "BOIL=CALM | FLAT=5+ m/s", fill=ink_soft, font=f_xs)

    # Bottom section: Cosine Angle Cheat Sheet + Lead Notes
    bx0, by0, bx1, by1 = 42, 582, cw - 42, ch - 42
    draw.rectangle([bx0, by0, bx1, by1], outline=ink, width=3)
    draw.rectangle([bx0, by0, bx1, by0 + 38], fill=(42, 44, 38, 225))
    draw.text((bx0 + 14, by0 + 7), "COSINE ANGLE CORRECTION (HORIZ = LOS × COS ANGLE)   //   MOVER LEAD", fill=(224, 210, 178, 255), font=f_hdr)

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
    lead = " | ".join(f"{r}m ~{1.4 * tofs[r]:.1f}m" for r in (1200, 1500))   # lead = speed x time of flight
    draw.text((cx + 18, by0 + 82), lead, fill=ink_soft, font=f_xs)
    draw.text((cx + 18, by0 + 108), "DIAL ELEV · HOLD WIND", fill=accent, font=f_hdr)

    # Composite rounded card onto dark backdrop
    mask = Image.new("L", (cw, ch), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, cw, ch], radius=16, fill=255)
    bg.paste(card, (mx, my), mask)

    # Olive gaffer tape strips at all 4 corners
    tape_color = (96, 102, 74, 225)
    corners = [
        (mx + 4, my + 2, -38),
        (mx + cw - 4, my + 2, 38),
        (mx + 4, my + ch - 2, 38),
        (mx + cw - 4, my + ch - 2, -38),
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
    import sys
    if "--dope-only" in sys.argv:
        print(f"Generated: {build_dope_card()}")
        return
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
