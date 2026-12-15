#!/usr/bin/env python3
"""Generate a night F1 circuit scene and export assets for the OpenGL lab loader.

Can be run either inside Blender:
  blender --background --python generate_f1_scene.py
or directly with Python 3:
  python3 generate_f1_scene.py
"""
import json
import math
import os
import random
import re
import struct
import zlib
from bisect import bisect_right
from pathlib import Path

try:
    import bpy
    HAS_BPY = True
except ImportError:
    bpy = None
    HAS_BPY = False

try:
    from PIL import Image, ImageDraw, ImageFont
    HAS_PIL = True
except ImportError:
    HAS_PIL = False

ROOT = Path(__file__).resolve().parent
OUT = ROOT / "models" / "f1_circuit"
TEX_SIZE = 512
TRACK_HALF = 7.0
CURB_WIDTH = 1.5
BARRIER_OFFSET = 10.0
WALL_HEIGHT = 1.4

CAR_BODY_NAMES = ["car_body"] + [f"car_body_{i}" for i in range(2, 21)]

# key: (diffuse png, specular png, Kd, Ks, Ns)
MATERIALS = {
    "gravel": ("gravel.png", "asphalt_specular.png", (.85,.79,.68), (.16,.16,.16), 8),
    "track": ("asphalt.png", "asphalt_specular.png", (0.34, 0.34, 0.36), (0.85, 0.85, 0.85), 96),
    "curbs": ("curb.png", "curb.png", (0.90, 0.90, 0.90), (0.08, 0.08, 0.08), 32),
    "barriers": ("concrete.png", "concrete.png", (0.72, 0.72, 0.70), (0.12, 0.12, 0.12), 24),
    "pit_building": ("concrete.png", "concrete.png", (0.66, 0.66, 0.64), (0.10, 0.10, 0.10), 24),
    "grandstand": ("concrete.png", "concrete.png", (0.78, 0.78, 0.76), (0.10, 0.10, 0.10), 24),
    "start_bridge": ("concrete.png", "concrete.png", (0.55, 0.57, 0.60), (0.35, 0.35, 0.35), 64),
    "light_poles": ("concrete.png", "concrete.png", (0.50, 0.52, 0.55), (0.40, 0.40, 0.40), 64),
    "ground": ("grass.png", "grass.png", (0.55, 0.55, 0.55), (0.02, 0.02, 0.02), 8),
    **{
        name: (f"{name}.png", "car_body_specular.png", (0.92, 0.92, 0.92), (0.90, 0.90, 0.90), 128)
        for name in CAR_BODY_NAMES
    },
    "wheels": ("wheel_tire.png", "wheel_tire_specular.png", (0.85, 0.85, 0.85), (0.35, 0.35, 0.35), 48),
    "pine_forest": ("pine_forest.png", "pine_forest_specular.png", (0.25, 0.45, 0.20), (0.02, 0.02, 0.02), 8),
}

EXPORTS = [
    "track", "curbs", "barriers", "pit_building", "grandstand", "start_bridge",
    "light_poles", "gravel", "ground", *CAR_BODY_NAMES,
    "wheel_fl", "wheel_fr", "wheel_rl", "wheel_rr",
]

WHEEL_POSITIONS = {
    "wheel_fl": (1.5, 0.95, 0.36),
    "wheel_fr": (1.5, -0.95, 0.36),
    "wheel_rl": (-1.5, 0.95, 0.36),
    "wheel_rr": (-1.5, -0.95, 0.36),
}


def _png(path, pixel):
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    raw = bytearray()
    for y in range(TEX_SIZE):
        raw.append(0)
        for x in range(TEX_SIZE):
            raw.extend(pixel(x, y))
    path.write_bytes(
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", TEX_SIZE, TEX_SIZE, 8, 6, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(bytes(raw), 9))
        + chunk(b"IEND", b"")
    )


def _hash01(x, y, seed):
    n = (x * 374761393 + y * 668265263 + seed * 1442695041) & 0xFFFFFFFF
    n = ((n ^ (n >> 13)) * 1274126177) & 0xFFFFFFFF
    return ((n ^ (n >> 16)) & 0xFFFF) / 65535.0


def _grid(seed, cells):
    rng = random.Random(seed)
    return [[rng.random() for _ in range(cells)] for _ in range(cells)]


def _smooth(grid, x, y):
    cells = len(grid)
    gx, gy = x * cells / TEX_SIZE, y * cells / TEX_SIZE
    x0, y0 = int(gx), int(gy)
    fx, fy = gx - x0, gy - y0
    fx, fy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
    x1, y1 = (x0 + 1) % cells, (y0 + 1) % cells
    x0, y0 = x0 % cells, y0 % cells
    a = grid[y0][x0] * (1 - fx) + grid[y0][x1] * fx
    b = grid[y1][x0] * (1 - fx) + grid[y1][x1] * fx
    return a * (1 - fy) + b * fy


def _clamp(v):
    return max(0, min(255, int(v)))


def _load_font(size):
    if not HAS_PIL:
        return None
    for path in (
        "DejaVuSans-Bold.ttf",
        "LiberationSans-Bold.ttf",
        "NotoSans-Bold.ttf",
    ):
        try:
            return ImageFont.truetype(path, size)
        except OSError:
            continue
    return ImageFont.load_default()


def gen_car_and_wheel_textures():
    """Generate 20 per-driver 2026 F1 car liveries (car_body.png .. car_body_20.png)
    across 10 teams + car_body_specular.png + wheel_tire.png & wheel_tire_specular.png."""
    W = H = TEX_SIZE

    def v_rect(u0, u1, v0, v1):
        x0 = int(round(u0 * W))
        x1 = int(round(u1 * W))
        y0 = int(round((1.0 - v1) * H))
        y1 = int(round((1.0 - v0) * H))
        return [x0, y0, max(x0 + 1, x1), max(y0 + 1, y1)]

    team_palettes = {
        "ferrari": {
            "body_main": (205, 16, 26), "body_dark": (145, 10, 18),
            "stripe_1": (248, 248, 250), "stripe_2": (250, 210, 15),
            "wing_main": (25, 26, 30), "wing_flap": (215, 20, 30), "wing_tip": (245, 245, 248),
            "wing_text": "FERRARI", "text_color": (255, 255, 255),
        },
        "mclaren": {
            "body_main": (255, 124, 10), "body_dark": (28, 32, 38),
            "stripe_1": (0, 195, 235), "stripe_2": (248, 248, 250),
            "wing_main": (24, 28, 34), "wing_flap": (255, 124, 10), "wing_tip": (0, 195, 235),
            "wing_text": "MCLAREN", "text_color": (255, 255, 255),
        },
        "redbull": {
            "body_main": (18, 28, 64), "body_dark": (12, 18, 42),
            "stripe_1": (230, 18, 36), "stripe_2": (255, 208, 0),
            "wing_main": (16, 24, 52), "wing_flap": (225, 18, 36), "wing_tip": (255, 208, 0),
            "wing_text": "RED BULL", "text_color": (255, 255, 255),
        },
        "mercedes": {
            "body_main": (172, 180, 188), "body_dark": (24, 28, 32),
            "stripe_1": (0, 210, 190), "stripe_2": (235, 240, 245),
            "wing_main": (22, 26, 30), "wing_flap": (0, 210, 190), "wing_tip": (185, 192, 200),
            "wing_text": "PETRONAS", "text_color": (18, 22, 28),
        },
        "aston": {
            "body_main": (10, 108, 82), "body_dark": (6, 62, 48),
            "stripe_1": (196, 236, 32), "stripe_2": (244, 248, 246),
            "wing_main": (12, 54, 44), "wing_flap": (10, 108, 82), "wing_tip": (196, 236, 32),
            "wing_text": "ARAMCO", "text_color": (255, 255, 255),
        },
        "williams": {
            "body_main": (14, 66, 178), "body_dark": (10, 28, 82),
            "stripe_1": (0, 188, 245), "stripe_2": (245, 165, 20),
            "wing_main": (12, 34, 96), "wing_flap": (0, 188, 245), "wing_tip": (245, 248, 252),
            "wing_text": "WILLIAMS", "text_color": (255, 255, 255),
        },
        "alpine": {
            "body_main": (22, 118, 218), "body_dark": (18, 34, 62),
            "stripe_1": (242, 92, 168), "stripe_2": (248, 248, 252),
            "wing_main": (22, 28, 38), "wing_flap": (242, 92, 168), "wing_tip": (22, 118, 218),
            "wing_text": "ALPINE", "text_color": (255, 255, 255),
        },
        "racingbulls": {
            "body_main": (34, 84, 226), "body_dark": (20, 26, 44),
            "stripe_1": (248, 248, 252), "stripe_2": (228, 30, 48),
            "wing_main": (24, 30, 46), "wing_flap": (248, 248, 252), "wing_tip": (228, 30, 48),
            "wing_text": "VCARB", "text_color": (255, 255, 255),
        },
        "haas": {
            "body_main": (226, 228, 232), "body_dark": (24, 26, 30),
            "stripe_1": (218, 24, 36), "stripe_2": (30, 32, 36),
            "wing_main": (24, 26, 30), "wing_flap": (218, 24, 36), "wing_tip": (235, 238, 242),
            "wing_text": "HAAS F1", "text_color": (18, 20, 24),
        },
        "audi": {
            "body_main": (184, 188, 194), "body_dark": (22, 24, 28),
            "stripe_1": (235, 38, 28), "stripe_2": (30, 32, 36),
            "wing_main": (22, 24, 28), "wing_flap": (235, 38, 28), "wing_tip": (196, 200, 206),
            "wing_text": "AUDI F1", "text_color": (18, 20, 24),
        },
    }

    # 2026 F1 10-team / 20-driver grid (excluding Cadillac):
    # (team_key, driver_number, sidepod_label, helmet_rgb)
    driver_specs = [
        ("ferrari",     "16", "LECLERC #16 • FERRARI",     (230, 26, 32)),
        ("ferrari",     "44", "HAMILTON #44 • FERRARI",    (248, 224, 24)),
        ("mclaren",      "1", "NORRIS #1 • MCLAREN",       (165, 245, 24)),
        ("mclaren",     "81", "PIASTRI #81 • MCLAREN",     (255, 130, 20)),
        ("redbull",      "3", "VERSTAPPEN #3 • RED BULL",  (255, 118, 12)),
        ("redbull",      "6", "HADJAR #6 • RED BULL",      (38, 118, 240)),
        ("mercedes",    "63", "RUSSELL #63 • MERCEDES",    (32, 120, 235)),
        ("mercedes",    "12", "ANTONELLI #12 • MERCEDES",  (0, 210, 190)),
        ("aston",       "14", "ALONSO #14 • ASTON MARTIN", (36, 168, 240)),
        ("aston",       "18", "STROLL #18 • ASTON MARTIN", (16, 136, 94)),
        ("williams",    "55", "SAINZ #55 • WILLIAMS",      (220, 32, 36)),
        ("williams",    "23", "ALBON #23 • WILLIAMS",      (24, 92, 225)),
        ("alpine",      "10", "GASLY #10 • ALPINE",        (242, 92, 168)),
        ("alpine",      "43", "COLAPINTO #43 • ALPINE",    (90, 185, 248)),
        ("racingbulls", "30", "LAWSON #30 • RACING BULLS", (240, 60, 120)),
        ("racingbulls", "41", "LINDBLAD #41 • RACING BULLS", (245, 245, 250)),
        ("haas",        "87", "BEARMAN #87 • HAAS F1",     (225, 32, 42)),
        ("haas",        "31", "OCON #31 • HAAS F1",        (240, 52, 46)),
        ("audi",        "27", "HULKENBERG #27 • AUDI F1",  (235, 38, 28)),
        ("audi",         "5", "BORTOLETO #5 • AUDI F1",    (38, 188, 68)),
    ]

    liveries = [
        {
            **team_palettes[team_key],
            "file": f"{CAR_BODY_NAMES[idx]}.png",
            "number": number,
            "sponsor": sponsor,
            "helmet": helmet,
        }
        for idx, (team_key, number, sponsor, helmet) in enumerate(driver_specs)
    ]

    f_num = _load_font(44)
    f_spon = _load_font(20)
    f_wing = _load_font(30)

    for cfg in liveries:
        img = Image.new("RGBA", (W, H), (28, 30, 34, 255))
        d = ImageDraw.Draw(img)

        # Zone 1 (v in [0.00, 0.22]): Carbon fiber weave
        d.rectangle(v_rect(0.0, 1.0, 0.0, 0.22), fill=(30, 32, 36, 255))

        # Zone 2 (v in [0.22, 0.58]): Main F1 body livery
        d.rectangle(v_rect(0.0, 1.0, 0.22, 0.58), fill=cfg["body_main"] + (255,))
        d.rectangle(v_rect(0.0, 1.0, 0.22, 0.30), fill=cfg["body_dark"] + (255,))
        d.rectangle(v_rect(0.0, 1.0, 0.38, 0.43), fill=cfg["stripe_1"] + (255,))
        d.rectangle(v_rect(0.0, 1.0, 0.43, 0.46), fill=cfg["stripe_2"] + (255,))
        # Nose & sidepod graphic blocks
        d.rectangle(v_rect(0.08, 0.26, 0.30, 0.55), fill=cfg["stripe_2"] + (255,))
        d.rectangle(v_rect(0.10, 0.24, 0.32, 0.53), fill=(250, 250, 252, 255))

        if HAS_PIL and f_num and f_spon:
            rx0, ry0, rx1, ry1 = v_rect(0.10, 0.24, 0.32, 0.53)
            d.text(((rx0 + rx1) / 2, (ry0 + ry1) / 2), cfg["number"], font=f_num, anchor="mm", fill=(18, 20, 24, 255))
            sx0, sy0, sx1, sy1 = v_rect(0.28, 0.96, 0.46, 0.56)
            d.text((sx0 + 6, (sy0 + sy1) / 2), cfg["sponsor"], font=f_spon, anchor="lm", fill=cfg["text_color"] + (255,))

        # Zone 3 (v in [0.58, 0.78]): Front & Rear Wings, Endplates & Shark Fin
        d.rectangle(v_rect(0.0, 1.0, 0.58, 0.78), fill=cfg["wing_main"] + (255,))
        d.rectangle(v_rect(0.0, 1.0, 0.65, 0.74), fill=cfg["wing_flap"] + (255,))
        d.rectangle(v_rect(0.0, 0.18, 0.58, 0.78), fill=cfg["wing_tip"] + (255,))
        d.rectangle(v_rect(0.82, 1.0, 0.58, 0.78), fill=cfg["wing_tip"] + (255,))
        if HAS_PIL and f_wing:
            wx0, wy0, wx1, wy1 = v_rect(0.26, 0.78, 0.64, 0.75)
            d.text(((wx0 + wx1) / 2, (wy0 + wy1) / 2), cfg["wing_text"], font=f_wing, anchor="mm", fill=(255, 255, 255, 255))

        # Zone 4 (v in [0.78, 1.00]): Helmet (u in [0.00, 0.46]), Visor/Cockpit (u in [0.46, 0.86]), Rain Light (u in [0.88, 1.00])
        d.rectangle(v_rect(0.00, 0.46, 0.78, 1.00), fill=cfg["helmet"] + (255,))
        d.rectangle(v_rect(0.00, 0.46, 0.86, 0.90), fill=cfg["stripe_1"] + (255,))
        d.rectangle(v_rect(0.46, 0.88, 0.78, 1.00), fill=(18, 22, 28, 255))
        # Rain / ERS Rear Light Matrix in u in [0.88, 1.00], v in [0.88, 1.00]
        d.rectangle(v_rect(0.88, 1.00, 0.88, 1.00), fill=(255, 24, 18, 255))
        d.rectangle(v_rect(0.91, 0.97, 0.91, 0.97), fill=(255, 110, 90, 255))

        # Subtle carbon weave & metallic grain
        px = img.load()
        for y in range(H):
            v_gl = 1.0 - (y / H)
            for x in range(W):
                r, g, b, a = px[x, y]
                if v_gl < 0.22:
                    weave = 10 if ((x // 4 + y // 4) % 2 == 0) else -8
                    px[x, y] = (_clamp(r + weave), _clamp(g + weave), _clamp(b + weave), a)
                else:
                    n = int((_hash01(x, y, 71) - 0.5) * 8)
                    px[x, y] = (_clamp(r + n), _clamp(g + n), _clamp(b + n), a)

        img.save(OUT / cfg["file"], "PNG")

    # Specular map for car body: glossy clearcoat on paint/visor, matte on carbon
    spec = Image.new("RGBA", (W, H), (210, 210, 210, 255))
    ds = ImageDraw.Draw(spec)
    ds.rectangle(v_rect(0.0, 1.0, 0.0, 0.22), fill=(70, 70, 70, 255))
    ds.rectangle(v_rect(0.88, 1.00, 0.88, 1.00), fill=(255, 255, 255, 255))
    spec.save(OUT / "car_body_specular.png", "PNG")

    # Wheel & Tire texture (wheel_tire.png, 512x512):
    # - u in [0.00, 0.50]: Tire rubber tread (dark rubber luma < 0.25 with subtle tread grooves)
    # - u in [0.50, 1.00], v in [0.00, 1.00]: Radial wheel face & tire sidewall
    #   - r_norm in [0.00, 0.18]: Bright central wheel lock nut (luma > 0.75 -> tinted by tire compound!)
    #   - r_norm in [0.18, 0.58]: Dark metallic multi-spoke wheel rim (luma < 0.28)
    #   - r_norm in [0.58, 0.66]: Rim outer lip
    #   - r_norm in [0.66, 0.82]: Bright Pirelli P-Zero sidewall compound stripe (luma > 0.82 -> tinted by tire compound!)
    #   - r_norm in [0.82, 1.00]: Tire shoulder rubber (dark rubber luma < 0.22)
    w_diff = Image.new("RGBA", (W, H), (36, 36, 38, 255))
    w_spec = Image.new("RGBA", (W, H), (40, 40, 40, 255))
    pd = w_diff.load()
    ps = w_spec.load()

    cx_wheel = int(0.75 * W)
    cy_wheel = int(0.50 * H)
    max_r = 0.23 * W

    for y in range(H):
        for x in range(W):
            n = int((_hash01(x, y, 99) - 0.5) * 10)
            if x < W // 2:
                # Tire contact tread
                groove = -8 if (x % 32 < 4) else 4
                v = _clamp(42 + groove + n)
                pd[x, y] = (v, v, _clamp(v + 2), 255)
                ps[x, y] = (55, 55, 55, 255)
            else:
                dx = x - cx_wheel
                dy = y - cy_wheel
                r = math.hypot(dx, dy) / max_r
                ang = math.atan2(dy, dx)
                if r < 0.17:
                    # Central wheel lock nut (bright mask so it matches compound color)
                    pd[x, y] = (235, 235, 240, 255)
                    ps[x, y] = (200, 200, 200, 255)
                elif r < 0.58:
                    # 10-spoke dark gunmetal F1 wheel rim
                    spoke = math.cos(ang * 10.0)
                    v = _clamp((58 if spoke > 0.15 else 30) + n)
                    pd[x, y] = (v, v, _clamp(v + 4), 255)
                    ps[x, y] = (140 if spoke > 0.15 else 50, 140, 140, 255)
                elif r < 0.65:
                    # Dark rim lip
                    pd[x, y] = (34, 35, 38, 255)
                    ps[x, y] = (90, 90, 90, 255)
                elif r < 0.81:
                    # Pirelli sidewall compound ring (interrupted by 2 small gaps so rotation is clearly visible!)
                    gap = abs(math.sin(ang * 2.0)) < 0.14
                    if gap:
                        pd[x, y] = (40, 40, 42, 255)
                        ps[x, y] = (45, 45, 45, 255)
                    else:
                        pd[x, y] = (245, 245, 248, 255)
                        ps[x, y] = (95, 95, 95, 255)
                else:
                    v = _clamp(38 + n)
                    pd[x, y] = (v, v, _clamp(v + 2), 255)
                    ps[x, y] = (45, 45, 45, 255)

    w_diff.save(OUT / "wheel_tire.png", "PNG")
    w_spec.save(OUT / "wheel_tire_specular.png", "PNG")


def gen_textures():
    OUT.mkdir(parents=True, exist_ok=True)
    g8, g16, g32 = _grid(11, 8), _grid(12, 16), _grid(13, 32)
    g4b, g16b, g64b = _grid(21, 4), _grid(22, 16), _grid(23, 64)

    def asphalt(x, y):
        v = 40 + 12 * _smooth(g8, x, y) + 10 * _smooth(g16, x, y) + 16 * _hash01(x, y, 3)
        c = _clamp(v)
        return (c, c, _clamp(c + 3), 255)

    def asphalt_spec(x, y):
        p = 0.55 * _smooth(g4b, x, y) + 0.30 * _smooth(g16b, x, y) + 0.15 * _smooth(g64b, x, y)
        v = _clamp(35 + 220 * max(0.0, p - 0.22) / 0.78 + 8 * _hash01(x, y, 31))
        return (v, v, v, 255)

    def curb(x, y):
        stripe = (x // 64) % 2
        n = _hash01(x, y, 41) * 18 - 9
        if stripe:
            rgb = (200 + n, 22 + n * 0.3, 20 + n * 0.3)
        else:
            rgb = (235 + n * 0.5, 235 + n * 0.5, 232 + n * 0.5)
        return tuple(_clamp(c) for c in rgb) + (255,)

    def concrete(x, y):
        v = 112 + 20 * _smooth(g32, x, y) + 12 * _hash01(x, y, 51)
        if y % 128 < 2 or x % 256 < 1:
            v -= 28
        c = _clamp(v)
        return (c, c, _clamp(c - 2), 255)

    def grass(x, y):
        v = 70 + 26 * _smooth(g8, x, y) + 20 * _smooth(g32, x, y) + 18 * _hash01(x, y, 61)
        return (_clamp(30 + v * 0.35), _clamp(45 + v * 0.75), _clamp(24 + v * 0.30), 255)

    def pine_forest(x, y):
        n = _hash01(x, y, 81) * 20 - 10
        base_g = 70 + 30 * _smooth(_grid(31, 8), x, y)
        base_b = 15 + 10 * _smooth(_grid(32, 16), x, y)
        stripe = (x // 32) % 4
        if stripe == 0:
            rgb = (_clamp(40 + n), _clamp(base_g + n * 0.5), _clamp(base_b + n * 0.3))
        elif stripe == 1:
            rgb = (_clamp(50 + n), _clamp(base_g + 10 + n * 0.4), _clamp(base_b + n * 0.2))
        elif stripe == 2:
            rgb = (_clamp(35 + n), _clamp(base_g + 20 + n * 0.6), _clamp(base_b + 5 + n * 0.4))
        else:
            rgb = (_clamp(45 + n), _clamp(base_g + 5 + n * 0.3), _clamp(base_b + n * 0.2))
        return tuple(_clamp(c) for c in rgb) + (255,)

    def pine_forest_spec(x, y):
        v = _clamp(8 + 16 * _smooth(_grid(33, 8), x, y))
        return (v, v, v, 255)

    _png(OUT / "asphalt.png", asphalt)
    _png(OUT / "asphalt_specular.png", asphalt_spec)
    _png(OUT / "curb.png", curb)
    _png(OUT / "concrete.png", concrete)
    _png(OUT / "grass.png", grass)
    _png(OUT / "pine_forest.png", pine_forest)
    _png(OUT / "pine_forest_specular.png", pine_forest_spec)
    gen_car_and_wheel_textures()


def to_gl(p):
    x, y, z = p
    return [round(x, 4), round(z, 4), round(-y, 4)]


def bbox_gl(verts):
    xs, ys, zs = zip(*verts)
    return {
        "min": [round(min(xs), 4), round(min(zs), 4), round(-max(ys), 4)],
        "max": [round(max(xs), 4), round(max(zs), 4), round(-min(ys), 4)],
    }


class SimpleMeshObject:
    def __init__(self, name, verts, faces, material_key):
        self.name = name
        self.verts = list(verts)
        self.faces = [list(f) for f in faces]
        self.material_key = material_key
        self.uvs = None
        self.uv_scale = 4.0
        self.location = (0.0, 0.0, 0.0)


def new_object(name, verts, faces, material_key):
    if not HAS_BPY:
        return SimpleMeshObject(name, verts, faces, material_key)
    me = bpy.data.meshes.new(name)
    me.from_pydata(verts, [], faces)
    me.validate()
    me.update()
    ob = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(ob)
    mat = bpy.data.materials.get("mat_" + material_key)
    if mat is None:
        mat = bpy.data.materials.new("mat_" + material_key)
        mat.diffuse_color = (*MATERIALS[material_key][2], 1.0)
    me.materials.append(mat)
    return ob


def box_uv(ob, scale):
    if not HAS_BPY:
        ob.uv_scale = scale
        return
    me = ob.data
    layer = me.uv_layers.new(name="UVMap")
    for poly in me.polygons:
        n = poly.normal
        ax, ay, az = abs(n.x), abs(n.y), abs(n.z)
        for li in poly.loop_indices:
            co = me.vertices[me.loops[li].vertex_index].co
            if ax >= ay and ax >= az:
                u, v = co.y, co.z
            elif ay >= az:
                u, v = co.x, co.z
            else:
                u, v = co.x, co.y
            layer.data[li].uv = (u / scale, v / scale)


def explicit_uv(ob, uvs):
    if not HAS_BPY:
        ob.uvs = list(uvs)
        return
    me = ob.data
    layer = me.uv_layers.new(name="UVMap")
    for li in range(len(me.loops)):
        layer.data[li].uv = uvs[me.loops[li].vertex_index]


def recalc_normals(ob):
    if not HAS_BPY:
        return
    import bmesh
    bm = bmesh.new()
    bm.from_mesh(ob.data)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(ob.data)
    bm.free()


CUBE_FACES = [
    [0, 3, 2, 1], [4, 5, 6, 7], [0, 1, 5, 4],
    [1, 2, 6, 5], [2, 3, 7, 6], [3, 0, 4, 7],
]


def add_box(verts, faces, center, size, rot_z=0.0, uvs=None, uv_rect=None):
    cx, cy, cz = center
    hx, hy, hz = size[0] / 2, size[1] / 2, size[2] / 2
    c, s = math.cos(rot_z), math.sin(rot_z)
    base = len(verts)
    pts = [
        (-hx, -hy, -hz), (hx, -hy, -hz), (hx, hy, -hz), (-hx, hy, -hz),
        (-hx, -hy, hz), (hx, -hy, hz), (hx, hy, hz), (-hx, hy, hz),
    ]
    for lx, ly, lz in pts:
        verts.append((cx + lx * c - ly * s, cy + lx * s + ly * c, cz + lz))
        if uvs is not None:
            u0, u1, v0, v1 = uv_rect if uv_rect is not None else (0.05, 0.95, 0.25, 0.55)
            tn = (lx + hx) / max(size[0], 1e-4)
            vn = (lz + hz) / max(size[2], 1e-4)
            uvs.append((u0 + tn * (u1 - u0), v0 + vn * (v1 - v0)))
    faces.extend([[base + i for i in f] for f in CUBE_FACES])


def add_loft_x(verts, faces, uvs, x0, y0, z0, w0, h0, x1, y1, z1, w1, h1, uv_rect):
    """Add a sculpted 8-vertex lofted section along X (in Blender coords: X forward, Y left, Z up)."""
    base = len(verts)
    u0, u1, v0, v1 = uv_rect
    sections = [
        (x0, y0, z0, w0 * 0.5, h0 * 0.5, u0),
        (x1, y1, z1, w1 * 0.5, h1 * 0.5, u1),
    ]
    for x, yc, zc, hy, hz, uu in sections:
        ring = [
            (x, yc - hy, zc - hz, v0),
            (x, yc + hy, zc - hz, v0 + 0.33 * (v1 - v0)),
            (x, yc + hy, zc + hz, v1),
            (x, yc - hy, zc + hz, v0 + 0.67 * (v1 - v0)),
        ]
        for vx, vy, vz, vv in ring:
            verts.append((vx, vy, vz))
            if uvs is not None:
                uvs.append((uu, vv))
    # Connect back ring (base+0..3) and front ring (base+4..7) with outward normals
    faces.extend([
        [base + 0, base + 3, base + 2, base + 1],
        [base + 4, base + 5, base + 6, base + 7],
        [base + 0, base + 1, base + 5, base + 4],
        [base + 1, base + 2, base + 6, base + 5],
        [base + 2, base + 3, base + 7, base + 6],
        [base + 3, base + 0, base + 4, base + 7],
    ])


def add_cylinder(verts, faces, center, radius, length, axis="Z", segments=16, uvs=None, uv_rect=None):
    base = len(verts)
    u0, u1, v0, v1 = uv_rect if uv_rect is not None else (0.0, 1.0, 0.0, 1.0)
    for k in range(segments):
        a = 2 * math.pi * k / segments
        u, v = math.cos(a) * radius, math.sin(a) * radius
        verts.append((u, v, -length / 2))
        verts.append((u, v, length / 2))
        if uvs is not None:
            uu = u0 + (k / segments) * (u1 - u0)
            uvs.append((uu, v0))
            uvs.append((uu, v1))
    for k in range(segments):
        k2 = (k + 1) % segments
        faces.append([base + 2 * k, base + 2 * k2, base + 2 * k2 + 1, base + 2 * k + 1])
    faces.append([base + 2 * k + 1 for k in range(segments)])
    faces.append([base + 2 * k for k in reversed(range(segments))])
    if axis == "Y":
        for i in range(base, len(verts)):
            x, y, z = verts[i]
            verts[i] = (x, z, -y)
    cx, cy, cz = center
    for i in range(base, len(verts)):
        x, y, z = verts[i]
        verts[i] = (x + cx, y + cy, z + cz)


def _normal(verts, face):
    nx = ny = nz = 0.0
    for i in range(len(face)):
        x1, y1, z1 = verts[face[i]]
        x2, y2, z2 = verts[face[(i + 1) % len(face)]]
        nx += (y1 - y2) * (z1 + z2)
        ny += (z1 - z2) * (x1 + x2)
        nz += (x1 - x2) * (y1 + y2)
    return nx, ny, nz


def _oriented(verts, face, target):
    n = _normal(verts, face)
    return face if n[0] * target[0] + n[1] * target[1] + n[2] * target[2] >= 0 else list(reversed(face))


def _catmull(p0, p1, p2, p3, t):
    t2, t3 = t * t, t * t * t
    return tuple(
        0.5 * ((2 * p1[k]) + (-p0[k] + p2[k]) * t
               + (2 * p0[k] - 5 * p1[k] + 4 * p2[k] - p3[k]) * t2
               + (-p0[k] + 3 * p1[k] - 3 * p2[k] + p3[k]) * t3)
        for k in range(2)
    )


def circuit_waypoints(outline, lap_length):
    """Project the geographic outline into the pit straight's local metre frame."""
    coords = json.loads(outline.read_text())[:-1]
    lon, lat = coords[0]
    east_scale = 111195 * math.cos(math.radians(lat))
    local = [((a-lon)*east_scale, (b-lat)*111195) for a,b in coords]
    dx, dy = local[1]
    length = math.hypot(dx, dy)
    points = [((e*dx+n*dy)/length, (n*dx-e*dy)/length) for e,n in local]
    # Subdivide long straights before fitting the uniform Catmull-Rom spline.
    controls = []
    for i, (x,y) in enumerate(points):
        ex,ey = points[(i+1) % len(points)]
        count = max(1, math.ceil(math.hypot(ex-x, ey-y)/24))
        for j in range(count):
            px, py = x+(ex-x)*j/count, y+(ey-y)*j/count
            if -180 < px < 450 and abs(py) < 12:
                py = 0
            controls.append((px,py))
    raw = [_catmull(controls[i-1], p, controls[(i+1)%len(controls)],
                    controls[(i+2)%len(controls)], j/16)
           for i,p in enumerate(controls) for j in range(16)]
    scale = lap_length / sum(math.dist(p,raw[i-1]) for i,p in enumerate(raw))
    return [(x*scale,y*scale-40) for x,y in controls]


WAYPOINTS = circuit_waypoints(ROOT / "tracks/monza_lonlat.json", 5793)
PIT_STATIONS = [-63 + i * 14 for i in range(10)]


def build_nodes(step=4.0, per_segment=16):
    raw = []
    n = len(WAYPOINTS)
    for i in range(n):
        p0, p1 = WAYPOINTS[(i - 1) % n], WAYPOINTS[i]
        p2, p3 = WAYPOINTS[(i + 1) % n], WAYPOINTS[(i + 2) % n]
        for j in range(per_segment):
            raw.append(_catmull(p0, p1, p2, p3, j / per_segment))
    cum = [0.0]
    for i in range(len(raw)):
        x1, y1 = raw[i]
        x2, y2 = raw[(i + 1) % len(raw)]
        cum.append(cum[-1] + math.hypot(x2 - x1, y2 - y1))
    total = cum[-1]
    count = max(80, int(total / step))
    pts = []
    for k in range(count):
        d = k * total / count
        i = min(bisect_right(cum, d) - 1, len(raw) - 1)
        span = cum[i + 1] - cum[i]
        f = (d - cum[i]) / span if span else 0.0
        a, b = raw[i], raw[(i + 1) % len(raw)]
        pts.append((a[0] + (b[0] - a[0]) * f, a[1] + (b[1] - a[1]) * f))
    start = min(range(count), key=lambda i: math.hypot(pts[i][0], pts[i][1] + 40))
    pts = pts[start:] + pts[:start]
    nodes = []
    for k, p in enumerate(pts):
        prev, nxt = pts[k - 1], pts[(k + 1) % count]
        tx, ty = nxt[0] - prev[0], nxt[1] - prev[1]
        length = math.hypot(tx, ty)
        tx, ty = tx / length, ty / length
        nodes.append((p[0], p[1], tx, ty, -ty, tx, k * total / count))
    return nodes, total


def build_ribbon(nodes, inner_off, outer_off, z, u_scale, material_key, name, face_up=True):
    verts, uvs, faces = [], [], []
    n = len(nodes)
    for side in (1, -1):
        base = len(verts)
        for x, y, tx, ty, lx, ly, dist in nodes:
            a = (x + lx * side * inner_off, y + ly * side * inner_off, z)
            b = (x + lx * side * outer_off, y + ly * side * outer_off, z)
            verts.extend((a, b))
            uvs.extend(((dist / u_scale, 0.0), (dist / u_scale, 1.0)))
        for i in range(n):
            j = (i + 1) % n
            # Leave curb flush across the Pit Lane entry/box/exit on the pit side (side == -1)
            if side == -1 and abs(nodes[i][1]+40) < 2 and -115 <= nodes[i][0] <= 115:
                continue
            i0, i1 = base + 2 * i, base + 2 * i + 1
            j0, j1 = base + 2 * j, base + 2 * j + 1
            faces.append(_oriented(verts, [i0, j0, j1, i1], (0, 0, 1) if face_up else (0, 0, -1)))
    ob = new_object(name, verts, faces, material_key)
    explicit_uv(ob, uvs)
    return ob


# Outside gravel beds, with tapered approaches and exits. Side +1 is left.
RUNOFFS = [(490, 695, 1, 21), (1750, 1920, -1, 23), (2100, 2330, 1, 17),
           (2450, 2650, 1, 19), (3530, 3670, -1, 22), (3680, 3870, 1, 17),
           (4710, 5070, 1, 25)]


def runoff(distance, side):
    for start,end,edge,width in RUNOFFS:
        if edge == side and start < distance < end:
            return width * min(1, (distance-start)/50, (end-distance)/50)
    return 0


def build_gravel(nodes):
    verts,faces,uvs = [],[],[]
    for side in (-1,1):
        for i,node in enumerate(nodes):
            pair = (node,nodes[(i+1)%len(nodes)])
            if not any(runoff(p[6],side) for p in pair):
                continue
            base = len(verts)
            for x,y,tx,ty,lx,ly,d in pair:
                for offset in (8.55,9.7+runoff(d,side)):
                    px,py = x+lx*side*offset,y+ly*side*offset
                    verts.append((px,py,.012))
                    uvs.append((px/3,py/3))
            faces.append(_oriented(verts,[base,base+1,base+3,base+2],(0,0,1)))
    ob = new_object("gravel",verts,faces,"gravel")
    explicit_uv(ob,uvs)
    return ob


def build_barriers(nodes):
    """Follow the gravel beds and leave the pit apron accessible from the straight."""
    verts, faces, boxes = [], [], []
    n = len(nodes)
    for side in (1, -1):
        base = len(verts)
        for x, y, tx, ty, lx, ly, dist in nodes:
            offset = BARRIER_OFFSET + runoff(dist,side)
            # Route the outer wall around the garages and taper it back to the straight.
            if side == -1 and abs(y + 40) < 3 and abs(x) < 145:
                offset = max(offset, 10 + 32 * min(1, (145 - abs(x)) / 40))
            for off in (side * (offset - 0.2), side * (offset + 0.2)):
                verts.append((x + lx * off, y + ly * off, 0.0))
                verts.append((x + lx * off, y + ly * off, WALL_HEIGHT))
        for i in range(n):
            j = (i + 1) % n
            i0, j0 = base + 4 * i, base + 4 * j
            ib_i, it_i, ob_i, ot_i = i0, i0 + 1, i0 + 2, i0 + 3
            ib_j, it_j, ob_j, ot_j = j0, j0 + 1, j0 + 2, j0 + 3
            lx, ly = nodes[i][4], nodes[i][5]
            # At a hairpin the inside offset can fold back over the next leg.
            # Keep both the wall and its collision box clear of that asphalt.
            segment_box = bbox_gl(verts[i0:i0+4] + verts[j0:j0+4])
            lo,hi = segment_box["min"],segment_box["max"]
            if any(math.hypot(max(lo[0]-px,0,px-hi[0]),max(lo[2]+py,0,-py-hi[2])) < 7.4
                   for px,py,*_ in nodes):
                # Narrow boxes follow the diagonal wall without cutting across the bend.
                previous = verts[i0:i0+4]
                for step in range(1, 9):
                    end = [tuple(a + (b-a)*step/8 for a,b in zip(v,w))
                           for v,w in zip(verts[i0:i0+4], verts[j0:j0+4])]
                    boxes.append(bbox_gl(previous + end))
                    previous = end
            else:
                boxes.append(segment_box)
            faces.append(_oriented(verts, [ib_i, ib_j, it_j, it_i], (-side * lx, -side * ly, 0)))
            faces.append(_oriented(verts, [ob_i, ob_j, ot_j, ot_i], (side * lx, side * ly, 0)))
            faces.append(_oriented(verts, [it_i, it_j, ot_j, ot_i], (0, 0, 1)))

    ob = new_object("barriers", verts, faces, "barriers")
    box_uv(ob, 4.0)
    return ob, boxes


def build_ground():
    verts = [(-3500, -3500, 0), (3500, -3500, 0), (3500, 3500, 0), (-3500, 3500, 0)]
    faces = [[0, 1, 2, 3]]
    uvs = [(-50.0, -50.0), (50.0, -50.0), (50.0, 50.0), (-50.0, 50.0)]
    ob = new_object("ground", verts, faces, "ground")
    explicit_uv(ob, uvs)
    return ob


def build_pit_building():
    verts, faces = [], []
    add_box(verts, faces, (0, -68, 4.5), (140, 16, 9))
    add_box(verts, faces, (0, -68, 9.5), (146, 18, 1.0))
    for i in range(10):
        add_box(verts, faces, (-63 + i * 14, -59.7, 2.2), (11, 0.6, 4.2))
    ob = new_object("pit_building", verts, faces, "pit_building")
    box_uv(ob, 4.0)
    return ob, bbox_gl(verts)


def build_grandstand():
    verts, faces = [], []
    for i in range(6):
        h = 0.9 * (i + 1)
        add_box(verts, faces, (0, -24 + i * 3, h / 2), (160, 3, h))
    # Covered central tribune opposite the garages.
    for x in range(-78, 79, 12):
        add_box(verts, faces, (x,-7.8,5.0),(0.45,0.5,10))
    add_box(verts, faces,(0,-15,10.2),(162,18,0.45))
    ob = new_object("grandstand", verts, faces, "grandstand")
    box_uv(ob, 4.0)
    return ob, bbox_gl(verts)


def build_monza_venue(nodes):
    # Distances measured forward from the timing line, in metres.
    verts, faces, uvs, boxes = [], [], [], []
    def frame(distance):
        return nodes[round(distance / nodes[1][6]) % len(nodes)]
    def box(node, along, lateral, height, size, color, angle=0):
        x,y,tx,ty,lx,ly,_ = node
        add_box(verts, faces, (x+tx*along+lx*lateral,y+ty*along+ly*lateral,height),
                size, math.atan2(ty,tx)+angle, uvs=uvs, uv_rect=color)
    red, white, carbon = (0.32,0.38,0.29,0.32), (0.32,0.38,0.39,0.41), (.1,.14,.08,.12)
    # Rettifilo, Roggia, both Lesmos, Ascari and the Alboreto bowl.
    for dist,side,width in [(545,1,86),(685,1,60),(1780,1,72),(2150,1,48),
                            (2520,1,48),(3590,-1,65),(3850,1,80),(4740,1,95),(5040,1,68)]:
        node = frame(dist)
        # A long stand beside a curved section needs clearance at both ends.
        setback = 36
        x,y,tx,ty,lx,ly,_ = node
        while True:
            corners = [(x+tx*a+lx*side*b,y+ty*a+ly*side*b,0)
                       for a in (-width/2,width/2) for b in (setback-1,setback+15)]
            bounds = bbox_gl(corners)
            lo,hi = bounds["min"],bounds["max"]
            if not any(lo[0]-12 < px < hi[0]+12 and lo[2]-12 < -py < hi[2]+12 for px,py,*_ in nodes):
                break
            setback += 8
        start = len(verts)
        for row in range(9):
            level = 0.7*(row+1)
            box(node,0,side*(setback+row*1.7),level/2,(width,1.7,level),carbon)
            for block in range(5):
                box(node,(block-2)*width/5,side*(setback+row*1.7),level+.14,
                    (width/5-1.0,0.65,.28),red if (block+row//3)%3 else white)
        stand = bbox_gl(verts[start:])
        stand["front_row"] = to_gl((x + lx*side*setback, y + ly*side*setback, 0.26))
        stand["facing"] = to_gl((-lx*side, -ly*side, 0))
        stand["width"] = width
        boxes.append(stand)
    # Historical oval flyover across the approach to Ascari.
    node = frame(3460)
    for side in (-1,1):
        box(node,0,side*18,3.8,(8,2.4,7.6),carbon)
    box(node,0,0,8,(9,62,1.0),white)
    for edge in (-4.2,4.2):
        box(node,edge,0,9,(.4,62,1.2),carbon)
    # White edge lines remain visible down the long straights.
    for i, node in enumerate(nodes):
        nxt = nodes[(i+1)%len(nodes)]
        for side in (-1,1):
            base = len(verts)
            for x,y,tx,ty,lx,ly,d in (node,nxt):
                for lateral in (6.73,6.91):
                    verts.append((x+side*lx*lateral,y+side*ly*lateral,.032))
                    uvs.append((.35,.40))
            faces.append(_oriented(verts,[base,base+1,base+3,base+2],(0,0,1)))
    # Checker stripe and staggered white grid brackets.
    node = frame(0)
    for row in range(2):
        for tile in range(28):
            box(node,row*.5,(tile-13.5)*.5,.034,(.5,.5,.015),white if (tile+row)%2 else carbon)
    for slot in range(20):
        box(node,-8-slot*8,2.8*(-1)**slot,.036,(.15,2.8,.015),white)
    ob = new_object("monza_venue",verts,faces,"car_body")
    explicit_uv(ob,uvs)
    return ob,boxes


def build_start_bridge():
    """Start/finish gantry spanning completely clear over both the track (Y=-47..-33)
    and the pit lane apron (Y=-58..-47), with lateral pillars only outside the asphalt."""
    verts, faces = [], []
    pillar_boxes = []
    # Inner pillar at Y=-27.5 (Z_gl = 27.5) and outer pillar at Y=-58.5 (Z_gl = 58.5, against pit building line)
    for y in (-58.5, -27.5):
        p_start = len(verts)
        add_box(verts, faces, (0, y, 4.5), (1.4, 1.4, 9.0))
        pillar_boxes.append(bbox_gl(verts[p_start:]))
    beam_start = len(verts)
    add_box(verts, faces, (0, -43.0, 9.4), (2.4, 33.0, 1.2))
    for i in range(5):
        add_box(verts, faces, (0, -48 + i * 4, 8.35), (2.6, 1.8, 0.7))
    overhead_box = bbox_gl(verts[beam_start:])
    ob = new_object("start_bridge", verts, faces, "start_bridge")
    box_uv(ob, 4.0)
    return ob, overhead_box, pillar_boxes


def build_light_poles(nodes):
    verts, faces, heads = [], [], []
    fractions = (0.38, 0.47, 0.56, 0.65, 0.74, 0.84)
    for frac in fractions:
        x, y, tx, ty, lx, ly, _ = nodes[int(frac * len(nodes)) % len(nodes)]
        bx, by = x + lx * 20, y + ly * 20
        add_cylinder(verts, faces, (bx, by, 9), 0.28, 18, axis="Z", segments=12)
        hx, hy = bx - lx * 0.7, by - ly * 0.7
        add_box(verts, faces, (hx, hy, 18.3), (2.0, 1.0, 0.6), rot_z=math.atan2(ty, tx))
        heads.append(to_gl((hx, hy, 18.3)))
    ob = new_object("light_poles", verts, faces, "light_poles")
    recalc_normals(ob)
    box_uv(ob, 4.0)
    return ob, heads


def pine_tree_positions(nodes):
    """Generate Monza tree centers in the circuit generator coordinate system."""
    rng = random.Random(2024)
    inner_offset = BARRIER_OFFSET + 4.0
    outer_offset = BARRIER_OFFSET + 65.0
    spacing = 15.0

    n = len(nodes)
    tree_positions = []

    for side in (1, -1):
        dist_accum = 0.0
        for i in range(n):
            x, y, tx, ty, lx, ly, dist = nodes[i]
            j = (i + 1) % n
            nx, ny = nodes[j][0], nodes[j][1]
            seg_len = math.hypot(nx - x, ny - y)

            while dist_accum < seg_len:
                t = dist_accum / seg_len
                bx = x + (nx - x) * t
                by = y + (ny - y) * t
                off = inner_offset + runoff(dist,side) + rng.uniform(0, outer_offset - inner_offset)
                tx_pos = bx + lx * side * off
                ty_pos = by + ly * side * off
                in_grandstand = (-84.0 <= tx_pos <= 84.0 and -29.0 <= ty_pos <= -4.0)
                in_pit = (-77.0 <= tx_pos <= 77.0 and -81.0 <= ty_pos <= -46.0)
                in_bridge = (-4.0 <= tx_pos <= 4.0 and -60.0 <= ty_pos <= -22.0)
                if not (in_grandstand or in_pit or in_bridge):
                    tree_positions.append((tx_pos, ty_pos, rng.uniform(0, 2 * math.pi)))
                dist_accum += spacing
            dist_accum -= seg_len

    return tree_positions, rng


def build_pine_forest(nodes):
    # Used for the Blender scene and its bounds. The game uses one instanced tree.
    tree_positions, rng = pine_tree_positions(nodes)
    verts, faces = [], []
    for tx, ty, _ in tree_positions:
        trunk_h = rng.uniform(3.5, 5.0)
        trunk_r = rng.uniform(0.12, 0.18)
        base = len(verts)
        segments = 8
        for k in range(segments):
            a = 2 * math.pi * k / segments
            u, v = math.cos(a) * trunk_r, math.sin(a) * trunk_r
            verts.append((tx + u, ty + v, 0.0))
            verts.append((tx + u, ty + v, trunk_h))
        for k in range(segments):
            k2 = (k + 1) % segments
            faces.append([base + 2 * k, base + 2 * k2, base + 2 * k2 + 1, base + 2 * k + 1])
        faces.append([base + 2 * k + 1 for k in range(segments)])
        faces.append([base + 2 * k for k in range(segments)][::-1])

        cone_h = trunk_h + rng.uniform(1.8, 2.5)
        for layer in range(3):
            layer_h = cone_h + layer * 1.4
            layer_r = 1.4 * (1.0 - layer * 0.28)
            cbase = len(verts)
            cx, cy, cz = tx, ty, layer_h
            for k in range(segments):
                a = 2 * math.pi * k / segments
                u, v = math.cos(a) * layer_r, math.sin(a) * layer_r
                verts.append((cx + u, cy + v, cz - 0.7))
                verts.append((cx + u, cy + v, cz + 0.7))
            for k in range(segments):
                k2 = (k + 1) % segments
                faces.append([cbase + 2 * k, cbase + 2 * k2, cbase + 2 * k2 + 1, cbase + 2 * k + 1])
            faces.append([cbase + 2 * k + 1 for k in range(segments)])
            faces.append([cbase + 2 * k for k in range(segments)][::-1])

    ob = new_object("pine_forest", verts, faces, "pine_forest")
    box_uv(ob, 4.0)
    return ob, bbox_gl(verts)


def build_front_wing(body_name):
    verts, faces, uvs = [], [], []
    UV_CARBON = (0.04, 0.46, 0.04, 0.19)
    UV_WINGS = (0.06, 0.94, 0.60, 0.76)
    UV_WING_TIP = (0.02, 0.16, 0.60, 0.76)
    # 1. Front Wing: main plane + upper cascade flaps + nose pylons + sculpted endplates
    add_box(verts, faces, (2.78, 0.0, 0.13), (0.48, 1.90, 0.04), uvs=uvs, uv_rect=UV_WINGS)
    for side in (-1, 1):
        add_box(verts, faces, (2.60, side * 0.56, 0.18), (0.38, 0.74, 0.04), rot_z=side * 0.08, uvs=uvs, uv_rect=UV_WINGS)
        add_box(verts, faces, (2.48, side * 0.58, 0.22), (0.28, 0.68, 0.03), rot_z=side * 0.10, uvs=uvs, uv_rect=UV_WING_TIP)
        # Front wing endplate + footplate
        add_box(verts, faces, (2.66, side * 0.96, 0.23), (0.64, 0.04, 0.24), uvs=uvs, uv_rect=UV_WING_TIP)
        add_box(verts, faces, (2.66, side * 0.99, 0.12), (0.62, 0.08, 0.03), uvs=uvs, uv_rect=UV_CARBON)
        # Nose mounting pylon
        add_box(verts, faces, (2.64, side * 0.13, 0.20), (0.26, 0.04, 0.12), uvs=uvs, uv_rect=UV_CARBON)

    ob = new_object(body_name + "_front_wing", verts, faces, body_name)
    explicit_uv(ob, uvs)
    return ob


def build_car_body(name="car_body", material_key="car_body"):
    """Detailed low/mid-poly F1 car with sculpted nose, front wing + endplates, halo, driver helmet,
    sidepods, underfloor + rear diffuser, airbox + shark fin, rear wing + DRS, and rear rain/ERS light."""
    verts, faces, uvs = [], [], []

    UV_CARBON = (0.04, 0.46, 0.04, 0.19)
    UV_BODY = (0.06, 0.94, 0.25, 0.55)
    UV_NOSE = (0.06, 0.35, 0.28, 0.54)
    UV_WINGS = (0.06, 0.94, 0.60, 0.76)
    UV_WING_TIP = (0.02, 0.16, 0.60, 0.76)
    UV_HELMET = (0.05, 0.42, 0.80, 0.96)
    UV_VISOR = (0.50, 0.82, 0.80, 0.96)
    UV_RAIN_LED = (0.91, 0.97, 0.91, 0.97)

    # 2. Sculpted Nose Cone & Monocoque Chassis (lofted sections from X=2.98 back to X=-0.45)
    add_loft_x(verts, faces, uvs, 2.35, 0.0, 0.34, 0.42, 0.18, 2.98, 0.0, 0.23, 0.22, 0.09, UV_NOSE)
    add_loft_x(verts, faces, uvs, 1.50, 0.0, 0.42, 0.56, 0.28, 2.35, 0.0, 0.34, 0.42, 0.18, UV_NOSE)
    add_loft_x(verts, faces, uvs, 0.42, 0.0, 0.44, 0.66, 0.34, 1.50, 0.0, 0.42, 0.56, 0.28, UV_BODY)
    add_loft_x(verts, faces, uvs, -0.50, 0.0, 0.42, 0.68, 0.32, 0.42, 0.0, 0.44, 0.66, 0.34, UV_BODY)

    # 3. Carbon Underfloor, Bargeboards & Multi-Strake Rear Diffuser
    add_box(verts, faces, (1.15, 0.0, 0.11), (0.85, 0.66, 0.04), uvs=uvs, uv_rect=UV_CARBON)
    add_box(verts, faces, (-0.38, 0.0, 0.12), (2.55, 1.62, 0.05), uvs=uvs, uv_rect=UV_CARBON)
    for side in (-1, 1):
        # Floor edge winglet / bargeboard
        add_box(verts, faces, (0.76, side * 0.74, 0.26), (0.48, 0.05, 0.24), rot_z=side * 0.12, uvs=uvs, uv_rect=UV_CARBON)
    # Rear Diffuser ramp + 4 vertical diffuser strakes
    add_loft_x(verts, faces, uvs, -2.36, 0.0, 0.23, 1.14, 0.24, -1.65, 0.0, 0.14, 1.04, 0.08, UV_CARBON)
    for y_strake in (-0.52, -0.20, 0.20, 0.52):
        add_box(verts, faces, (-2.04, y_strake, 0.20), (0.64, 0.03, 0.18), uvs=uvs, uv_rect=UV_CARBON)

    # 4. Sculpted Sidepods (High inlet + undercut + rear coke-bottle taper)
    for side in (-1, 1):
        # Front radiator intake frame
        add_box(verts, faces, (0.50, side * 0.58, 0.44), (0.10, 0.44, 0.24), uvs=uvs, uv_rect=UV_CARBON)
        # Forward sidepod body
        add_loft_x(verts, faces, uvs, -0.20, side * 0.58, 0.43, 0.52, 0.32, 0.48, side * 0.58, 0.44, 0.48, 0.28, UV_BODY)
        # Middle downwash section
        add_loft_x(verts, faces, uvs, -1.00, side * 0.48, 0.37, 0.44, 0.26, -0.20, side * 0.58, 0.43, 0.52, 0.32, UV_BODY)
        # Rear coke-bottle taper
        add_loft_x(verts, faces, uvs, -1.72, side * 0.30, 0.33, 0.28, 0.20, -1.00, side * 0.48, 0.37, 0.44, 0.26, UV_BODY)

    # 5. Cockpit Coaming, Driver Helmet & Titanium Halo
    add_box(verts, faces, (-0.06, 0.0, 0.56), (0.78, 0.44, 0.06), uvs=uvs, uv_rect=UV_VISOR)
    for side in (-1, 1):
        add_box(verts, faces, (-0.08, side * 0.27, 0.64), (0.82, 0.08, 0.12), uvs=uvs, uv_rect=UV_CARBON)
    # Driver shoulders (helmet and visor are a separate renderable part)
    add_box(verts, faces, (-0.08, 0.0, 0.63), (0.28, 0.36, 0.10), uvs=uvs, uv_rect=UV_HELMET)
    # Halo: central front pillar + curved side protection hoops
    add_loft_x(verts, faces, uvs, 0.26, 0.0, 0.83, 0.07, 0.06, 0.40, 0.0, 0.62, 0.06, 0.06, UV_CARBON)
    for side in (-1, 1):
        add_loft_x(verts, faces, uvs, 0.00, side * 0.24, 0.82, 0.06, 0.06, 0.26, 0.0, 0.83, 0.07, 0.06, UV_CARBON)
        add_loft_x(verts, faces, uvs, -0.46, side * 0.26, 0.71, 0.07, 0.07, 0.00, side * 0.24, 0.82, 0.06, 0.06, UV_CARBON)

    # 6. Airbox Roll Hoop, T-Cam, Tapered Engine Cover & Shark Fin
    add_box(verts, faces, (-0.36, 0.0, 0.88), (0.10, 0.24, 0.20), uvs=uvs, uv_rect=UV_CARBON)
    add_loft_x(verts, faces, uvs, -0.88, 0.0, 0.82, 0.38, 0.34, -0.38, 0.0, 0.85, 0.34, 0.32, UV_BODY)
    add_loft_x(verts, faces, uvs, -1.88, 0.0, 0.56, 0.22, 0.24, -0.88, 0.0, 0.82, 0.38, 0.34, UV_BODY)
    # Overhead T-Cam
    add_box(verts, faces, (-0.42, 0.0, 1.04), (0.10, 0.05, 0.08), uvs=uvs, uv_rect=UV_CARBON)
    add_box(verts, faces, (-0.42, 0.0, 1.08), (0.08, 0.28, 0.03), uvs=uvs, uv_rect=UV_WING_TIP)
    # Shark fin
    add_box(verts, faces, (-1.34, 0.0, 0.84), (1.12, 0.04, 0.26), uvs=uvs, uv_rect=UV_WINGS)

    # 7. Front & Rear Suspension Wishbones
    for axle_x in (1.50, -1.50):
        for side in (-1, 1):
            for z_arm in (0.31, 0.41):
                add_box(verts, faces, (axle_x, side * 0.52, z_arm), (0.07, 0.52, 0.03), rot_z=side * 0.08, uvs=uvs, uv_rect=UV_CARBON)
                add_box(verts, faces, (axle_x - 0.14, side * 0.52, z_arm), (0.06, 0.54, 0.03), rot_z=-side * 0.18, uvs=uvs, uv_rect=UV_CARBON)

    # 8. Rear Wing: Swan-neck pillars, Beam Wing, Main Plane, DRS Flap & Endplates
    for side in (-1, 1):
        add_box(verts, faces, (-2.04, side * 0.08, 0.72), (0.24, 0.04, 0.38), uvs=uvs, uv_rect=UV_CARBON)
        add_box(verts, faces, (-2.22, side * 0.56, 0.78), (0.54, 0.04, 0.62), uvs=uvs, uv_rect=UV_WINGS)
    add_box(verts, faces, (-2.18, 0.0, 0.57), (0.28, 1.06, 0.04), uvs=uvs, uv_rect=UV_WINGS)
    add_box(verts, faces, (-2.22, 0.0, 0.90), (0.38, 1.10, 0.05), uvs=uvs, uv_rect=UV_WINGS)
    add_box(verts, faces, (-2.24, 0.0, 0.98), (0.22, 0.07, 0.12), uvs=uvs, uv_rect=UV_CARBON)

    # 9. Rear Crash Structure & Pulsing Red Rain / ERS Light (mapped to UV_RAIN_LED: u,v in [0.91, 0.97])
    add_box(verts, faces, (-2.22, 0.0, 0.37), (0.34, 0.16, 0.18), uvs=uvs, uv_rect=UV_CARBON)
    add_box(verts, faces, (-2.41, 0.0, 0.37), (0.06, 0.11, 0.16), uvs=uvs, uv_rect=UV_RAIN_LED)

    ob = new_object(name, verts, faces, material_key)
    explicit_uv(ob, uvs)
    return ob


def build_safety_car():
    verts, faces, uvs = [], [], []
    silver, glass, rubber = (.30,.35,.40,.41), (.50,.80,.80,.84), (.06,.10,.08,.12)
    def shell(x1,z1,w1,h1,x2,z2,w2,h2,uv):
        add_loft_x(verts,faces,uvs,x1,0,z1,w1,h1,x2,0,z2,w2,h2,uv)
    shell(-2.2,.52,1.66,.48,-1.45,.62,1.89,.68,silver)
    shell(-1.45,.62,1.89,.68,1.28,.60,1.90,.61,silver)
    shell(1.28,.60,1.90,.61,2.24,.49,1.71,.42,silver)
    shell(-1.50,.90,1.69,.13,-.55,1.13,1.42,.51,glass)
    shell(-.55,1.13,1.42,.51,.28,1.13,1.37,.51,glass)
    shell(.28,1.13,1.37,.51,1.12,.87,1.68,.10,glass)
    for axle in (-1.36,1.36):
        for side in (-.88,.88):
            add_cylinder(verts,faces,(axle,side,.34),.34,.23,axis="Y",uvs=uvs,uv_rect=rubber)
    add_box(verts,faces,(-.15,0,1.44),(.26,1.18,.15),uvs=uvs,uv_rect=(.92,.96,.92,.96))
    ob = new_object("safety_car",verts,faces,"car_body")
    explicit_uv(ob,uvs)
    return ob


def build_helmet(body_name):
    verts, faces, uvs = [], [], []
    UV_HELMET = (0.05, 0.42, 0.80, 0.96)
    UV_VISOR = (0.50, 0.82, 0.80, 0.96)
    add_loft_x(verts, faces, uvs, -0.22, 0.0, 0.74, 0.24, 0.20, 0.04, 0.0, 0.74, 0.22, 0.18, UV_HELMET)
    add_box(verts, faces, (0.02, 0.0, 0.75), (0.12, 0.23, 0.08), uvs=uvs, uv_rect=UV_VISOR)
    ob = new_object(f"{body_name}_helmet", verts, faces, body_name)
    explicit_uv(ob, uvs)
    return ob


def build_drs_flap(body_name):
    verts, faces, uvs = [], [], []
    add_box(verts, faces, (-2.32, 0.0, 1.02), (0.26, 1.10, 0.05),
            uvs=uvs, uv_rect=(0.02, 0.16, 0.60, 0.76))
    ob = new_object(f"{body_name}_drs", verts, faces, body_name)
    explicit_uv(ob, uvs)
    return ob


def build_wheel(name):
    """Sculpted symmetric F1 wheel centered strictly at (0, 0, 0) for T * R_steer * R_spin.
    Includes outer tire tread, beveled shoulders, and recessed rim hubs on both sides."""
    verts, faces, uvs = [], [], []
    segments = 16
    r_tread = 0.36
    r_shoulder = 0.335
    r_rim = 0.22
    y_tread = 0.14
    y_side = 0.16
    y_rim = 0.135

    # Outer tread cylinder + left/right beveled tire shoulders
    rings = [
        (-y_rim, r_rim),
        (-y_side, r_shoulder),
        (-y_tread, r_tread),
        (y_tread, r_tread),
        (y_side, r_shoulder),
        (y_rim, r_rim),
    ]
    ring_bases = []
    for r_idx, (yy, rr) in enumerate(rings):
        base = len(verts)
        ring_bases.append(base)
        for k in range(segments):
            a = 2 * math.pi * k / segments
            vx, vz = math.cos(a) * rr, math.sin(a) * rr
            verts.append((vx, yy, vz))
            if r_idx in (2, 3):
                u = 0.05 + 0.40 * (0.0 if r_idx == 2 else 1.0)
                v = k / segments
            else:
                rad_norm = rr / r_tread
                u = 0.75 + math.cos(a) * 0.23 * rad_norm
                v = 0.50 + math.sin(a) * 0.23 * rad_norm
            uvs.append((u, v))

    for r_idx in range(len(rings) - 1):
        b0 = ring_bases[r_idx]
        b1 = ring_bases[r_idx + 1]
        for k in range(segments):
            k2 = (k + 1) % segments
            faces.append([b0 + k, b1 + k, b1 + k2, b0 + k2])

    # Recessed wheel rim disk caps on both sides (-y_rim and +y_rim) with radial UVs
    for side_idx, (b_ring, yy, flip) in enumerate([(ring_bases[0], -y_rim, True), (ring_bases[-1], y_rim, False)]):
        hub_base = len(verts)
        for k in range(segments):
            a = 2 * math.pi * k / segments
            vx, vz = math.cos(a) * r_rim, math.sin(a) * r_rim
            verts.append((vx, yy, vz))
            rad_norm = r_rim / r_tread
            uvs.append((0.75 + math.cos(a) * 0.23 * rad_norm, 0.50 + math.sin(a) * 0.23 * rad_norm))
        center_idx = len(verts)
        verts.append((0.0, yy, 0.0))
        uvs.append((0.75, 0.50))
        for k in range(segments):
            k2 = (k + 1) % segments
            if flip:
                faces.append([center_idx, hub_base + k2, hub_base + k])
            else:
                faces.append([center_idx, hub_base + k, hub_base + k2])

    ob = new_object(name, verts, faces, "wheels")
    recalc_normals(ob)
    explicit_uv(ob, uvs)
    return ob


def build_track(nodes):
    verts, uvs, faces = [], [], []
    for x, y, tx, ty, lx, ly, dist in nodes:
        verts.append((x + lx * TRACK_HALF, y + ly * TRACK_HALF, 0.02))
        verts.append((x - lx * TRACK_HALF, y - ly * TRACK_HALF, 0.02))
        uvs.extend(((dist / 6.0, 0.0), (dist / 6.0, 1.0)))
    n = len(nodes)
    for i in range(n):
        j = (i + 1) % n
        faces.append([2 * i, 2 * i + 1, 2 * j + 1, 2 * j])

    # Add paved Pit Lane & Pit Box asphalt apron in front of the pit building
    apron_base = len(verts)
    apron_pts = [
        (-116.0, -47.0, 0.02),
        (116.0, -47.0, 0.02),
        (116.0, -59.5, 0.02),
        (-116.0, -59.5, 0.02),
    ]
    for px, py, pz in apron_pts:
        verts.append((px, py, pz))
        uvs.append((px / 6.0, (py + 47.0) / 6.0))
    faces.append(_oriented(verts, [apron_base + 0, apron_base + 1, apron_base + 2, apron_base + 3], (0, 0, 1)))

    ob = new_object("track", verts, faces, "track")
    explicit_uv(ob, uvs)
    return ob


def merge_boxes(boxes):
    return {
        "min": [min(b["min"][i] for b in boxes) for i in range(3)],
        "max": [max(b["max"][i] for b in boxes) for i in range(3)],
    }


def _export_obj_standalone(ob, path):
    """Export SimpleMeshObject directly to OpenGL-coordinate OBJ (X'=X, Y'=Z, Z'=-Y)."""
    gl_verts = []
    for x, y, z in ob.verts:
        gl_verts.append((x, z, -y))

    if ob.uvs is not None and len(ob.uvs) == len(ob.verts):
        gl_uvs = list(ob.uvs)
    else:
        scale = ob.uv_scale or 4.0
        gl_uvs = []
        for x, y, z in ob.verts:
            ax, ay, az = abs(x), abs(y), abs(z)
            if ax >= ay and ax >= az:
                u, v = y / scale, z / scale
            elif ay >= az:
                u, v = x / scale, z / scale
            else:
                u, v = x / scale, y / scale
            gl_uvs.append((u, v))

    mtl_name = f"{ob.material_key}.mtl"
    mat_name = f"mat_{ob.material_key}"
    with open(path, "w", encoding="utf-8") as f:
        f.write("# generated by generate_f1_scene.py\n")
        f.write(f"mtllib {mtl_name}\n")
        f.write(f"o {ob.name}\n")
        for vx, vy, vz in gl_verts:
            f.write(f"v {vx:.6f} {vy:.6f} {vz:.6f}\n")
        for u, v in gl_uvs:
            f.write(f"vt {u:.6f} {v:.6f}\n")
        for face in ob.faces:
            nx, ny, nz = _normal(gl_verts, face)
            length = math.sqrt(nx * nx + ny * ny + nz * nz) or 1.0
            f.write(f"vn {nx / length:.6f} {ny / length:.6f} {nz / length:.6f}\n")
        f.write(f"usemtl {mat_name}\n")
        for fi, face in enumerate(ob.faces):
            for i in range(1, len(face) - 1):
                tri = (face[0], face[i], face[i + 1])
                f.write("f " + " ".join(f"{vi + 1}/{vi + 1}/{fi + 1}" for vi in tri) + "\n")


def export_obj(ob, path):
    if not HAS_BPY:
        _export_obj_standalone(ob, path)
        return
    bpy.ops.object.select_all(action="DESELECT")
    ob.select_set(True)
    bpy.context.view_layer.objects.active = ob
    if bpy.app.version >= (4, 0, 0):
        bpy.ops.wm.obj_export(
            filepath=str(path), export_selected_objects=True, export_uv=True,
            export_normals=True, export_materials=True, export_triangulated_mesh=True,
            apply_modifiers=True, forward_axis="NEGATIVE_Z", up_axis="Y",
        )
    else:
        bpy.ops.export_scene.obj(
            filepath=str(path), use_selection=True, use_uvs=True, use_normals=True,
            use_materials=True, use_triangles=True, axis_forward="-Z", axis_up="Y",
        )


def finalize_mtl(obj_path, material_key):
    text = obj_path.read_text(encoding="utf-8", errors="ignore")
    mtllib = re.search(r"^mtllib\s+(.+?)\s*$", text, re.M)
    usemtl = re.search(r"^usemtl\s+(.+?)\s*$", text, re.M)
    mat_name = usemtl.group(1).strip() if usemtl else "mat_" + material_key
    mtl_name = f"{obj_path.stem}.mtl"
    if mtllib and mtllib.group(1).strip() != mtl_name:
        text = re.sub(r"^mtllib\s+.+?$", "mtllib " + mtl_name, text, count=1, flags=re.M)
        obj_path.write_text(text, encoding="utf-8")
    prefix = ""
    if not mtllib:
        prefix += "mtllib " + mtl_name + "\n"
    if not usemtl:
        prefix += "usemtl " + mat_name + "\n"
    if prefix:
        obj_path.write_text(prefix + text, encoding="utf-8")
    tex, spec, kd, ks, ns = MATERIALS[material_key]
    (OUT / mtl_name).write_text(
        "# generated by generate_f1_scene.py\n"
        f"newmtl {mat_name}\n"
        f"Ns {ns}.000000\n"
        "Ka 1.000000 1.000000 1.000000\n"
        f"Kd {kd[0]:.6f} {kd[1]:.6f} {kd[2]:.6f}\n"
        f"Ks {ks[0]:.6f} {ks[1]:.6f} {ks[2]:.6f}\n"
        "Ke 0.000000 0.000000 0.000000\n"
        "Ni 1.000000\n"
        "d 1.000000\n"
        "illum 2\n"
        f"map_Kd {tex}\n"
        f"map_Ks {spec}\n",
        encoding="utf-8",
    )


def strip_mtl_paths():
    for mtl in OUT.glob("*.mtl"):
        lines = []
        for line in mtl.read_text(encoding="utf-8", errors="ignore").splitlines():
            s = line.strip()
            if s.startswith(("map_Kd", "map_Ks")):
                parts = s.split()
                if len(parts) >= 2:
                    parts[-1] = os.path.basename(parts[-1].replace("\\", "/"))
                    line = " ".join(parts)
            lines.append(line)
        mtl.write_text("\n".join(lines) + "\n", encoding="utf-8")


def setup_night_world():
    if not HAS_BPY:
        return
    world = bpy.data.worlds.new("night")
    bpy.context.scene.world = world
    world.use_nodes = True
    bg = world.node_tree.nodes.get("Background")
    if bg:
        bg.inputs[0].default_value = (0.004, 0.006, 0.02, 1.0)
        bg.inputs[1].default_value = 1.0


def add_lights(heads):
    if not HAS_BPY:
        return
    scene = bpy.context.scene
    for i, hp in enumerate(heads):
        data = bpy.data.lights.new(f"flood_{i}", type="POINT")
        data.energy = 1800
        data.color = (1.0, 0.92, 0.78)
        data.shadow_soft_size = 0.6
        ob = bpy.data.objects.new(f"flood_{i}", data)
        ob.location = (hp[0], -hp[2], hp[1])
        scene.collection.objects.link(ob)
    moon = bpy.data.lights.new("moon", type="SUN")
    moon.energy = 0.15
    moon.color = (0.5, 0.62, 1.0)
    ob = bpy.data.objects.new("moon", moon)
    ob.rotation_euler = (0.7, 0.0, 0.4)
    scene.collection.objects.link(ob)


def verify():
    textures = [
        "asphalt.png", "asphalt_specular.png", "curb.png", "concrete.png", "grass.png",
        *[f"{name}.png" for name in CAR_BODY_NAMES], "car_body_specular.png",
        "wheel_tire.png", "wheel_tire_specular.png",
        "pine_forest.png", "pine_forest_specular.png",
    ]
    for name in textures:
        path = OUT / name
        assert path.exists(), name
        data = path.read_bytes()
        assert data[:8] == b"\x89PNG\r\n\x1a\n", name
        w, h = struct.unpack(">II", data[16:24])
        assert w == h == TEX_SIZE and (w & (w - 1)) == 0, (name, w, h)
    for name in EXPORTS:
        obj_path = OUT / f"{name}.obj"
        assert obj_path.exists(), name
        text = obj_path.read_text(encoding="utf-8", errors="ignore")
        usemtl = set(re.findall(r"^usemtl\s+(.+?)\s*$", text, re.M))
        assert len(usemtl) == 1, (name, usemtl)
        mtllib = re.findall(r"^mtllib\s+(.+?)\s*$", text, re.M)
        assert len(mtllib) == 1, name
        assert "/" not in mtllib[0] and "\\" not in mtllib[0], (name, mtllib)
        assert re.search(r"^vt ", text, re.M), name
        assert re.search(r"^vn ", text, re.M), name
        mtl_path = OUT / mtllib[0]
        assert mtl_path.exists(), mtl_path
        mtl = mtl_path.read_text(encoding="utf-8")
        assert len(re.findall(r"^newmtl\s+", mtl, re.M)) == 1, mtl_path
        maps = 0
        for line in mtl.splitlines():
            if line.startswith(("map_Kd", "map_Ks")):
                maps += 1
                tex = line.split(maxsplit=1)[1].strip()
                assert tex == os.path.basename(tex), (mtl_path, tex)
                assert (OUT / tex).exists(), (mtl_path, tex)
        assert maps == 2, mtl_path
    for name in WHEEL_POSITIONS:
        text = (OUT / f"{name}.obj").read_text(encoding="utf-8", errors="ignore")
        vs = [tuple(map(float, line.split()[1:4])) for line in text.splitlines() if line.startswith("v ")]
        for axis in range(3):
            center = (min(v[axis] for v in vs) + max(v[axis] for v in vs)) / 2
            assert abs(center) < 1e-3, (name, axis, center)
    print(f"verify OK: {len(EXPORTS)} obj, {len(list(OUT.glob('*.mtl')))} mtl, {len(textures)} png")


def main():
    if HAS_BPY:
        print("Blender", bpy.app.version_string)
        bpy.ops.wm.read_factory_settings(use_empty=True)
    else:
        print("Running standalone Python F1 scene generator")
    OUT.mkdir(parents=True, exist_ok=True)
    gen_textures()
    setup_night_world()

    nodes, total = build_nodes()
    objs = {}
    safety = build_safety_car()
    export_obj(safety, OUT / "safety_car.obj")
    finalize_mtl(OUT / "safety_car.obj", "car_body")
    venue, venue_boxes = build_monza_venue(nodes)
    venue_path = OUT / "monza_venue.obj"
    export_obj(venue, venue_path)
    finalize_mtl(venue_path, "car_body")
    # Deterministic tile of light Lombardy gravel.
    rng = random.Random(1922)
    def gravel_pixel(x,y):
        shade = rng.uniform(.72,1.18)
        return tuple(int(c*shade) for c in (177,157,129)) + (255,)
    _png(OUT / "gravel.png", gravel_pixel)
    objs["gravel"] = build_gravel(nodes)
    objs["track"] = build_track(nodes)
    objs["curbs"] = build_ribbon(nodes, TRACK_HALF, TRACK_HALF + CURB_WIDTH, 0.03, 8.0, "curbs", "curbs")
    objs["barriers"], barrier_boxes = build_barriers(nodes)
    objs["pit_building"], pit_box = build_pit_building()
    objs["grandstand"], grandstand_box = build_grandstand()
    objs["start_bridge"], bridge_overhead_box, bridge_pillar_boxes = build_start_bridge()
    objs["light_poles"], heads = build_light_poles(nodes)
    objs["ground"] = build_ground()
    for body_name in CAR_BODY_NAMES:
        objs[body_name] = build_car_body(body_name, body_name)
    for name in WHEEL_POSITIONS:
        objs[name] = build_wheel(name)
    _, pine_box = build_pine_forest(nodes)

    for name in EXPORTS:
        mat_key = "wheels" if name.startswith("wheel_") else name
        export_obj(objs[name], OUT / f"{name}.obj")
        finalize_mtl(OUT / f"{name}.obj", mat_key)
    for body_name in CAR_BODY_NAMES:
        for part in (build_drs_flap(body_name), build_helmet(body_name), build_front_wing(body_name)):
            path = OUT / f"{part.name}.obj"
            export_obj(part, path)
            finalize_mtl(path, body_name)
            if HAS_BPY:
                part.parent = objs[body_name]
    strip_mtl_paths()

    if HAS_BPY:
        objs["car_body"].location = (0, -40, 0)
        for name, pos in WHEEL_POSITIONS.items():
            objs[name].location = (pos[0], -40 + pos[1], pos[2])
        add_lights(heads)

    waypoints = [to_gl((x, y, 0.0)) for x, y in WAYPOINTS]
    coords = {
        "coordinate_system": "OpenGL: X'=X, Y'=Z, Z'=-Y (same axes as the exported OBJ files)",
        "track": {
            "width": TRACK_HALF * 2,
            "length": round(total, 3),
            "start_line_gl": to_gl((0, -40, 0)),
            "drs_zone_gl": {
                "detection": to_gl((-120, -40, 0)),
                "start": to_gl((-80, -40, 0)),
                "end": to_gl((490, -40, 0)),
            },
        },
        "car_start_gl": to_gl((0, -40, 0)),
        "car_forward_gl": [1.0, 0.0, 0.0],
        "light_heads_gl": heads,
        "wheel_centers_gl": {name: to_gl(pos) for name, pos in WHEEL_POSITIONS.items()},
        "wheel_axle_gl": [0.0, 0.0, 1.0],
        "waypoints_gl": waypoints,
        "pit_stations_gl": [[x, 0, 55.5] for x in PIT_STATIONS],
        "venue_boxes": venue_boxes,
        "aabb": {
            "barriers": merge_boxes(barrier_boxes),
            "barrier_segments": barrier_boxes,
            "pit_building": pit_box,
            "grandstand": grandstand_box,
            "start_bridge": bridge_overhead_box,
            "start_bridge_pillars": bridge_pillar_boxes,
            "pine_forest": pine_box,
        },
    }
    (OUT / "scene_coords.json").write_text(json.dumps(coords, indent=2) + "\n", encoding="utf-8")
    verify()


if __name__ == "__main__":
    main()
