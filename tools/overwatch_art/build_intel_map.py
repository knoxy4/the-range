"""
Intel map for the Intel tab (Content/Overwatch/Art/overwatch_intel_map.png, 1280x720), drawn to scale from the
same numbers the game builds the valley from (OverwatchGame.h / OverwatchGame.cpp): the hide at the origin, the plate
bays, the compound and its track, the small compounds, the wadi. Range rings are centred on the hide. Form lines are
schematic (a valley-wall model, not the shipped heightfield). Run: python tools/overwatch_art/build_intel_map.py
"""

from __future__ import annotations

import math
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "Content" / "Overwatch" / "Art" / "overwatch_intel_map.png"
FONTS = ROOT / "Content" / "Overwatch" / "UI" / "Fonts"

W, H = 1280, 720
X0, X1 = -150.0, 2000.0          # metres downrange (world +X)
PPM = (W - 80) / (X1 - X0)       # pixels per metre, one scale for both axes
OX = 40 - X0 * PPM               # pixel x of the hide
OY = H / 2 + 20                  # pixel y of the plate line (world Y = 0); +Y (shooter's right) is down the page

BG = (17, 21, 26)
GRID = (30, 36, 42)
GOLD = (214, 170, 92)
DIM = (120, 102, 70)
INK = (226, 214, 190)
RED = (214, 82, 62)

# OverwatchGame.h / .cpp, in metres
COMPOUND = (1480.0, 210.0)
SMALL = [(1180.0, 470.0), (1760.0, -520.0), (2050.0, 380.0)]
PLATES = [(r, (i - 1.5) * 24.0) for i, r in enumerate((1000, 1200, 1500, 1800))]
MOVERS = [(550.0, 0.0), (1050.0, -12.0)]


def font(size: int, bold: bool = False, mono: bool = False) -> ImageFont.FreeTypeFont:
    name = ("IBMPlexMono-SemiBold.ttf" if bold else "IBMPlexMono-Regular.ttf") if mono else (
        "IBMPlexSansCondensed-SemiBold.ttf" if bold else "IBMPlexSansCondensed-Medium.ttf")
    p = FONTS / name
    if p.exists() and p.stat().st_size > 1024:
        return ImageFont.truetype(str(p), size)
    raise SystemExit(f"{p} is missing or an LFS pointer: run git lfs pull first")


def px(x: float, y: float) -> tuple[float, float]:
    return OX + x * PPM, OY + y * PPM


def wadi_y(x_m: float) -> float:
    x = x_m * 100.0
    return (-25000.0 + 5000.0 * math.sin(x / 38000.0) + 2200.0 * math.sin(x / 13000.0 + 1.3)) / 100.0


def track(t: float) -> tuple[float, float]:
    cx, cy = COMPOUND[0] * 100.0, COMPOUND[1] * 100.0
    x = 24000.0 + t * (cx - 6000.0 - 24000.0)
    y = -9000.0 + (cy + 9000.0) * t * t + 2800.0 * math.sin(t * 9.0)
    return x / 100.0, y / 100.0


def height(x: float, y: float) -> float:
    """Schematic valley: the hide's ridge behind, a floor that widens downrange, spurs and side canyons on both walls."""
    half = 300.0 + 0.12 * max(x, 0.0) + 70.0 * math.sin(x / 210.0 + (1.7 if y > 0 else 0.0))
    side = max(0.0, abs(y - 40.0) - half)
    ridge = max(0.0, 110.0 - x) * 1.8
    far = max(0.0, x - 1880.0) * 1.2
    rough = 18.0 * math.sin(x / 260.0 + y / 190.0) + 11.0 * math.sin(x / 120.0 - y / 150.0)
    up = side + ridge + far
    return up * 0.9 + (rough * min(1.0, up / 40.0))


def main() -> None:
    img = Image.new("RGB", (W, H), BG)
    d = ImageDraw.Draw(img)

    # 100 m grid
    for xm in range(-100, 2001, 100):
        d.line([px(xm, -700)[0], 0, px(xm, -700)[0], H], fill=GRID, width=1)
    for ym in range(-600, 601, 100):
        d.line([0, px(0, ym)[1], W, px(0, ym)[1]], fill=GRID, width=1)

    # Form lines every 20 m of the schematic height: a pixel is ink where it sits close to a contour level.
    pix = img.load()
    step = 20.0
    for j in range(H):
        ym = (j - OY) / PPM
        for i in range(W):
            xm = (i - OX) / PPM
            h0 = height(xm, ym)
            if h0 <= 1.0:
                continue
            gx = height(xm + 1.0 / PPM, ym) - h0
            gy = height(xm, ym + 1.0 / PPM) - h0
            g = math.hypot(gx, gy) + 1e-6
            f = (h0 % step)
            dist = min(f, step - f) / g
            if dist < 0.7:
                major = int(round(h0 / step)) % 5 == 0
                pix[i, j] = (92, 78, 52) if major else (64, 56, 42)

    # The wadi and the track
    wadi = [px(x, wadi_y(x)) for x in range(250, 2001, 10)]
    d.line(wadi, fill=(70, 96, 92), width=3)
    trk = [px(*track(t / 70.0)) for t in range(71)]
    d.line(trk, fill=(150, 126, 84), width=4)

    # Range rings, centred on the hide, horizontal distance
    f_ring = font(15, bold=True, mono=True)
    for r in (500, 1000, 1200, 1500, 1800):
        cx, cy = px(0, 0)
        rr = r * PPM
        d.arc([cx - rr, cy - rr, cx + rr, cy + rr], -20, 20, fill=DIM if r == 500 else GOLD, width=1)
        lx, ly = cx + rr * math.cos(math.radians(14)), cy + rr * math.sin(math.radians(14))
        d.text((lx + 6, ly - 8), f"{r}M", fill=DIM if r == 500 else GOLD, font=f_ring)

    # Plate bays on their lines from the hide
    f_lbl = font(15, bold=True, mono=True)
    for r, y in PLATES:
        x0, y0 = px(r, y)
        d.line([px(0, 0), (x0, y0)], fill=(70, 62, 46), width=1)
        d.rectangle([x0 - 4, y0 - 4, x0 + 4, y0 + 4], outline=INK, width=2)
    d.text((px(1000, -36)[0] - 52, px(1000, -36)[1] - 28), "STEEL", fill=INK, font=f_lbl)

    for x, y in MOVERS:
        mx, my = px(x, y)
        d.line([mx, my - 6, mx, my + 6], fill=INK, width=2)
        d.line([mx - 5, my, mx + 5, my], fill=INK, width=2)
    d.text((px(550, 0)[0] + 8, px(550, 0)[1] + 4), "MOVER", fill=INK, font=f_lbl)
    d.text((px(1050, -12)[0] + 8, px(1050, -12)[1] + 4), "MOVER", fill=INK, font=f_lbl)

    # Compounds
    cx, cy = px(*COMPOUND)
    hw, hh = 33.0 * PPM, 26.0 * PPM
    d.rectangle([cx - hw, cy - hh, cx + hw, cy + hh], outline=RED, width=2)
    d.rectangle([cx - hw + 5, cy - hh + 5, cx - 2, cy + 2], fill=(92, 52, 44))
    d.rectangle([cx + 4, cy - 4, cx + hw - 6, cy + hh - 6], fill=(92, 52, 44))
    d.text((cx - 70, cy + hh + 6), "COMPOUND  1480 M", fill=RED, font=f_lbl)
    for x, y in SMALL:
        sx, sy = px(x, y)
        if x <= X1 - 40:
            s = 18.0 * PPM
            d.rectangle([sx - s, sy - s, sx + s, sy + s], outline=(168, 92, 76), width=2)

    # The hide
    hx, hy = px(0, 0)
    d.ellipse([hx - 9, hy - 9, hx + 9, hy + 9], outline=GOLD, width=3)
    d.ellipse([hx - 3, hy - 3, hx + 3, hy + 3], fill=GOLD)
    d.text((hx - 30, hy + 14), "HIDE", fill=GOLD, font=f_lbl)
    d.text((hx - 30, hy + 32), "+200 M", fill=DIM, font=f_lbl)

    # Header
    f_title = font(34, bold=True)
    f_sub = font(15, bold=True, mono=True)
    d.rectangle([24, 20, 470, 96], outline=DIM, width=2)
    d.text((40, 26), "AO RECON // VALLEY SECTOR", fill=INK, font=f_title)
    d.text((40, 68), "HIDE +200 M  |  STEEL 1000-1800 M", fill=GOLD, font=f_sub)

    # Wind (the session wind rolls; ow.WindDir's default carries it toward +Y, the shooter's right) and a scale bar
    f_sm = font(14, bold=True, mono=True)
    wx, wy = 60, H - 92
    d.line([wx, wy, wx, wy + 40], fill=INK, width=3)
    d.polygon([(wx, wy + 50), (wx - 8, wy + 34), (wx + 8, wy + 34)], fill=INK)
    d.text((wx + 16, wy + 4), "PREVAILING WIND", fill=INK, font=f_sm)
    d.text((wx + 16, wy + 24), "LEFT TO RIGHT", fill=DIM, font=f_sm)

    sx0, sy0 = W - 40 - 500 * PPM, H - 46
    for k in range(5):
        a = sx0 + k * 100 * PPM
        d.rectangle([a, sy0, a + 100 * PPM, sy0 + 8], fill=GOLD if k % 2 == 0 else BG, outline=GOLD)
    d.text((sx0 - 4, sy0 - 22), "0", fill=GOLD, font=f_sm)
    d.text((sx0 + 500 * PPM - 34, sy0 - 22), "500 M", fill=GOLD, font=f_sm)
    d.text((sx0, sy0 + 14), "FORM LINES 20 M, SCHEMATIC", fill=DIM, font=f_sm)

    d.rectangle([8, 8, W - 9, H - 9], outline=(60, 56, 48), width=2)
    img.save(OUT)
    print(f"Generated: {OUT}")


if __name__ == "__main__":
    main()
