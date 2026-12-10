#!/usr/bin/env python3
"""Generate extra F1 circuit assets: crowd, billboards, trees, containers, tower.
Exports OBJ + MTL with single material per file, power-of-2 texture refs, clean paths."""
import json
import math
import os
import random
from collections import defaultdict
import struct
import zlib
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont
from generate_f1_scene import runoff

ROOT = Path(__file__).resolve().parent
OUT = ROOT / "models" / "f1_circuit"
TEX_SIZE = 512
BILLBOARD_TEX_SIZE = 1024

MATERIALS = {
    "monza_signs": ("monza_signs.png", "concrete.png", (.95,.95,.95), (.15,.15,.15), 16),
    "crowd": ("crowd.png", "crowd_specular.png", (0.90, 0.90, 0.90), (0.08, 0.08, 0.08), 12),
    "billboards": ("billboards.png", "billboards_specular.png", (0.95, 0.95, 0.95), (0.45, 0.45, 0.45), 48),
    "trees": ("trees.png", "trees_specular.png", (0.30, 0.45, 0.24), (0.03, 0.03, 0.03), 6),
    "containers": ("containers.png", "containers_specular.png", (0.55, 0.53, 0.50), (0.15, 0.15, 0.15), 20),
    "tower": ("tower.png", "tower_specular.png", (0.45, 0.47, 0.50), (0.25, 0.25, 0.25), 28),
    "pit_box": ("car_body.png", "car_body_specular.png", (0.95, 0.95, 0.95), (0.45, 0.45, 0.45), 64),
    "pit_mechanic": ("crowd.png", "crowd_specular.png", (0.92, 0.92, 0.92), (0.15, 0.15, 0.15), 16),
}

EXPORTS = ["crowd", "billboards", "trees", "containers", "tower", "pit_box", "pit_mechanic"]

with open(OUT / "scene_coords.json") as f:
    SCENE_COORDS = json.load(f)

TRACK_HALF = 7.0
BARRIER_OFFSET = 10.0

WAYPOINTS = SCENE_COORDS["waypoints_gl"]
GRANDSTAND_AABB = SCENE_COORDS["aabb"]["grandstand"]
PIT_AABB = SCENE_COORDS["aabb"]["pit_building"]
PIT_APRON_AABB = {"min": [-117.0, 0.0, 46.0], "max": [117.0, 10.0, 60.0]}
BRIDGE_AABB = {"min": [-1.5, 0.0, 25.0], "max": [1.5, 10.0, 59.5]}
LIGHT_HEADS = SCENE_COORDS.get("light_heads_gl", [])


def _build_track_samples(samples_per_segment=6):
    pts = [(w[0], w[2]) for w in WAYPOINTS]
    n = len(pts)
    samples = []
    for i in range(n):
        p0, p1 = pts[(i - 1) % n], pts[i]
        p2, p3 = pts[(i + 1) % n], pts[(i + 2) % n]
        for j in range(samples_per_segment):
            t = j / samples_per_segment
            t2, t3 = t * t, t * t * t
            a = 0.5 * ((2 * p1[0]) + (-p0[0] + p2[0]) * t
                       + (2 * p0[0] - 5 * p1[0] + 4 * p2[0] - p3[0]) * t2
                       + (-p0[0] + 3 * p1[0] - 3 * p2[0] + p3[0]) * t3)
            b = 0.5 * ((2 * p1[1]) + (-p0[1] + p2[1]) * t
                       + (2 * p0[1] - 5 * p1[1] + 4 * p2[1] - p3[1]) * t2
                       + (-p0[1] + 3 * p1[1] - 3 * p2[1] + p3[1]) * t3)
            samples.append((a, b))
    nodes = []
    m = len(samples)
    cum = 0.0
    for k in range(m):
        x, z = samples[k]
        px, pz = samples[(k - 1) % m]
        nx, nz = samples[(k + 1) % m]
        if k > 0:
            cum += math.hypot(x - px, z - pz)
        tx, tz = nx - px, nz - pz
        length = math.hypot(tx, tz) or 1.0
        tx, tz = tx / length, tz / length
        nodes.append((x, z, tx, tz, -tz, tx, cum))
    return samples, nodes


_TRACK_SAMPLES, _TRACK_NODES = _build_track_samples()


# Index the centreline so planting the surrounding park does not scan an entire
# lap for every candidate. A 40 m cell covers the largest gravel bed.
_road_cells = defaultdict(list)
for node in _TRACK_NODES:
    _road_cells[math.floor(node[0]/40),math.floor(node[1]/40)].append(node)


def road_clearance(x,z):
    gx,gz = math.floor(x/40), math.floor(z/40)
    nearby = (n for dx in (-1,0,1) for dz in (-1,0,1)
              for n in _road_cells.get((gx+dx,gz+dz), ()))
    closest = min(nearby,key=lambda n:(x-n[0])**2+(z-n[1])**2,default=None)
    if closest is None:
        return math.inf
    px,pz,_,_,nx,nz,d = closest
    side = -1 if (x-px)*nx+(z-pz)*nz > 0 else 1
    return math.hypot(x-px,z-pz) - runoff(d,side)



def _in_box_xz(x, z, box, margin=0.0):
    return (box["min"][0] - margin <= x <= box["max"][0] + margin and
            box["min"][2] - margin <= z <= box["max"][2] + margin)


def is_position_clear(x, z, min_track_dist=13.5, extra_boxes=(), margin=3.0):
    if road_clearance(x, z) < min_track_dist:
        return False
    if _in_box_xz(x, z, GRANDSTAND_AABB, margin=margin + 1.5):
        return False
    if _in_box_xz(x, z, PIT_AABB, margin=margin + 1.5):
        return False
    if _in_box_xz(x, z, PIT_APRON_AABB, margin=margin):
        return False
    if _in_box_xz(x, z, BRIDGE_AABB, margin=margin):
        return False
    for hx, _, hz in LIGHT_HEADS:
        if math.hypot(x - hx, z - hz) < margin + 1.5:
            return False
    for box in (*SCENE_COORDS.get("venue_boxes", []), *extra_boxes):
        if _in_box_xz(x, z, box, margin=margin):
            return False
    return True


def _png(path, pixel_fn, size=TEX_SIZE):
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    raw = bytearray()
    for y in range(size):
        raw.append(0)
        for x in range(size):
            raw.extend(pixel_fn(x, y))
    path.write_bytes(
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0))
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


def _smooth(grid, x, y, size=TEX_SIZE):
    cells = len(grid)
    gx, gy = x * cells / size, y * cells / size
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


def _load_font(size, bold=True):
    candidates = [
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf" if bold else "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf",
        "/usr/share/fonts/truetype/noto/NotoSans-Bold.ttf",
        "/usr/share/fonts/truetype/ubuntu/Ubuntu-B.ttf",
    ]
    for path in candidates:
        if os.path.exists(path):
            return ImageFont.truetype(path, size)
    return ImageFont.load_default()


def _draw_centered_text(draw, box, text, font, fill, stroke_width=0, stroke_fill=None):
    x0, y0, x1, y1 = box
    bbox = draw.textbbox((0, 0), text, font=font, stroke_width=stroke_width)
    tw, th = bbox[2] - bbox[0], bbox[3] - bbox[1]
    tx = x0 + (x1 - x0 - tw) / 2 - bbox[0]
    ty = y0 + (y1 - y0 - th) / 2 - bbox[1]
    draw.text((tx, ty), text, font=font, fill=fill, stroke_width=stroke_width, stroke_fill=stroke_fill)


def gen_billboard_textures():
    W, H = BILLBOARD_TEX_SIZE, BILLBOARD_TEX_SIZE
    diff = Image.new("RGBA", (W, H), (30, 32, 36, 255))
    spec = Image.new("RGBA", (W, H), (45, 45, 45, 255))
    d = ImageDraw.Draw(diff)
    ds = ImageDraw.Draw(spec)

    # Top 20% (y: 0..204) -> v in [0.80, 1.0]: structural steel & LED frame texture
    for y in range(0, 204):
        v = 52 + int(12 * math.sin(y * 0.25))
        d.line([(0, y), (W, y)], fill=(v, v + 2, v + 5, 255))
        ds.line([(0, y), (W, y)], fill=(120, 120, 120, 255))
    for x in range(0, W, 32):
        d.line([(x, 0), (x, 204)], fill=(38, 40, 44, 255), width=2)

    # 8 Brand slots: 2 columns x 4 rows in y: 204..1024 (each 512 x 205)
    row_h = 205
    col_w = 512

    def slot_rect(col, row):
        x0 = col * col_w
        y0 = 204 + row * row_h
        return (x0, y0, x0 + col_w, y0 + row_h)

    def frame_slot(box, bg_color, border_color=(22, 24, 28), spec_val=175):
        x0, y0, x1, y1 = box
        d.rectangle([x0, y0, x1 - 1, y1 - 1], fill=bg_color, outline=border_color, width=6)
        d.rectangle([x0 + 6, y0 + 6, x1 - 7, y1 - 7], outline=(255, 255, 255, 45), width=2)
        ds.rectangle([x0 + 8, y0 + 8, x1 - 9, y1 - 9], fill=(spec_val, spec_val, spec_val, 255))

    # Slot (0, 0): LIDL (Blue background, yellow circle with red border, LIDL in blue/red)
    b = slot_rect(0, 0)
    frame_slot(b, (0, 80, 170, 255), spec_val=195)
    x0, y0, x1, y1 = b
    cx, cy = x0 + 115, (y0 + y1) // 2
    r = 74
    d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=(255, 240, 0, 255), outline=(228, 5, 33, 255), width=10)
    f_lidl = _load_font(56, bold=True)
    _draw_centered_text(d, (cx - r, cy - r, cx + r, cy + r), "LIDL", f_lidl, (0, 80, 170, 255), stroke_width=2, stroke_fill=(228, 5, 33, 255))
    d.polygon([(cx - 10, cy - 28), (cx + 8, cy - 28), (cx - 4, cy + 25), (cx - 20, cy + 25)], fill=(228, 5, 33, 255))
    _draw_centered_text(d, (cx - r, cy - r, cx + r, cy + r), "LIDL", f_lidl, (0, 80, 170, 255))
    f_lidl_big = _load_font(68, bold=True)
    _draw_centered_text(d, (x0 + 205, y0 + 18, x1 - 16, y1 - 65), "LIDL", f_lidl_big, (255, 240, 0, 255), stroke_width=4, stroke_fill=(228, 5, 33, 255))
    f_lidl_sub = _load_font(17, bold=True)
    _draw_centered_text(d, (x0 + 195, y1 - 64, x1 - 14, y1 - 16), "OFFICIAL SUPERMARKET PARTNER", f_lidl_sub, (255, 255, 255, 255))

    # Slot (1, 0): UTCN (Universitatea Tehnica din Cluj-Napoca)
    b = slot_rect(1, 0)
    frame_slot(b, (18, 34, 68, 255), spec_val=190)
    x0, y0, x1, y1 = b
    d.rectangle([x0 + 8, y0 + 8, x0 + 24, y1 - 8], fill=(208, 28, 36, 255))
    d.rectangle([x1 - 24, y0 + 8, x1 - 8, y1 - 8], fill=(208, 28, 36, 255))
    # Gear / crest emblem on left
    gx, gy = x0 + 102, (y0 + y1) // 2
    for ang in range(0, 360, 30):
        rad = math.radians(ang)
        tx = gx + math.cos(rad) * 56
        ty = gy + math.sin(rad) * 56
        d.ellipse([tx - 9, ty - 9, tx + 9, ty + 9], fill=(215, 175, 70, 255))
    d.ellipse([gx - 50, gy - 50, gx + 50, gy + 50], fill=(208, 28, 36, 255), outline=(215, 175, 70, 255), width=6)
    d.ellipse([gx - 32, gy - 32, gx + 32, gy + 32], fill=(18, 34, 68, 255), outline=(255, 255, 255, 255), width=3)
    _draw_centered_text(d, (gx - 30, gy - 30, gx + 30, gy + 30), "UT", _load_font(26, bold=True), (255, 255, 255, 255))
    _draw_centered_text(d, (x0 + 165, y0 + 14, x1 - 28, y0 + 108), "UTCN", _load_font(78, bold=True), (255, 255, 255, 255), stroke_width=3, stroke_fill=(208, 28, 36, 255))
    _draw_centered_text(d, (x0 + 160, y0 + 108, x1 - 26, y0 + 148), "UNIVERSITATEA TEHNICA", _load_font(22, bold=True), (245, 210, 100, 255))
    _draw_centered_text(d, (x0 + 160, y0 + 145, x1 - 26, y1 - 14), "CLUJ-NAPOCA • ENGINEERING", _load_font(20, bold=True), (220, 230, 250, 255))

    # Slot (0, 1): PIRELLI (Yellow background, red elongated P logo & black text)
    b = slot_rect(0, 1)
    frame_slot(b, (255, 218, 0, 255), spec_val=200)
    x0, y0, x1, y1 = b
    d.rectangle([x0 + 28, y0 + 26, x1 - 28, y0 + 52], fill=(225, 6, 0, 255))
    d.rectangle([x0 + 28, y0 + 26, x0 + 68, y1 - 30], fill=(225, 6, 0, 255))
    d.rectangle([x0 + 28, y0 + 72, x0 + 125, y0 + 94], fill=(225, 6, 0, 255))
    d.rectangle([x0 + 100, y0 + 26, x0 + 125, y0 + 94], fill=(225, 6, 0, 255))
    _draw_centered_text(d, (x0 + 125, y0 + 52, x1 - 24, y1 - 24), "IRELLI", _load_font(86, bold=True), (225, 6, 0, 255), stroke_width=2, stroke_fill=(20, 20, 20, 255))

    # Slot (1, 1): BREMBO (Red background, white circle motif + BREMBO)
    b = slot_rect(1, 1)
    frame_slot(b, (220, 12, 24, 255), spec_val=190)
    x0, y0, x1, y1 = b
    cx, cy = x0 + 82, (y0 + y1) // 2
    d.ellipse([cx - 46, cy - 46, cx + 46, cy + 46], outline=(255, 255, 255, 255), width=10)
    d.ellipse([cx - 18, cy - 18, cx + 18, cy + 18], fill=(255, 255, 255, 255))
    _draw_centered_text(d, (x0 + 135, y0 + 25, x1 - 18, y1 - 50), "brembo", _load_font(76, bold=True), (255, 255, 255, 255))
    _draw_centered_text(d, (x0 + 135, y1 - 55, x1 - 18, y1 - 15), "RACING BRAKE SYSTEMS", _load_font(20, bold=True), (255, 230, 230, 255))

    # Slot (0, 2): SHELL V-POWER (Yellow & Red pecten emblem + SHELL)
    b = slot_rect(0, 2)
    frame_slot(b, (255, 255, 255, 255), spec_val=185)
    x0, y0, x1, y1 = b
    d.rectangle([x0 + 8, y0 + 8, x1 - 8, y0 + 34], fill=(228, 18, 24, 255))
    d.rectangle([x0 + 8, y1 - 34, x1 - 8, y1 - 8], fill=(255, 208, 0, 255))
    sx, sy = x0 + 95, (y0 + y1) // 2
    d.pieslice([sx - 56, sy - 54, sx + 56, sy + 58], 195, 345, fill=(228, 18, 24, 255))
    d.pieslice([sx - 44, sy - 42, sx + 44, sy + 46], 195, 345, fill=(255, 212, 0, 255))
    for ang in range(215, 335, 22):
        rad = math.radians(ang)
        d.line([(sx, sy + 18), (sx + math.cos(rad) * 46, sy + math.sin(rad) * 46)], fill=(228, 18, 24, 255), width=4)
    d.polygon([(sx - 24, sy + 10), (sx + 24, sy + 10), (sx + 16, sy + 36), (sx - 16, sy + 36)], fill=(228, 18, 24, 255))
    _draw_centered_text(d, (x0 + 155, y0 + 30, x1 - 16, y1 - 56), "SHELL", _load_font(78, bold=True), (228, 18, 24, 255), stroke_width=2, stroke_fill=(255, 208, 0, 255))
    _draw_centered_text(d, (x0 + 155, y1 - 66, x1 - 16, y1 - 32), "V-POWER RACING FUEL", _load_font(22, bold=True), (40, 40, 40, 255))

    # Slot (1, 2): RED BULL RACING (Dark Navy, Yellow sun, Red charging bulls & Red Bull text)
    b = slot_rect(1, 2)
    frame_slot(b, (14, 24, 56, 255), spec_val=195)
    x0, y0, x1, y1 = b
    d.polygon([(x0 + 8, y0 + 8), (x0 + 85, y0 + 8), (x0 + 35, y1 - 8), (x0 + 8, y1 - 8)], fill=(225, 16, 36, 255))
    sun_x, sun_y = x0 + 115, y0 + 78
    d.ellipse([sun_x - 32, sun_y - 32, sun_x + 32, sun_y + 32], fill=(255, 204, 0, 255))
    d.polygon([(sun_x - 52, sun_y + 10), (sun_x - 10, sun_y - 6), (sun_x - 6, sun_y + 16), (sun_x - 45, sun_y + 24)], fill=(225, 16, 36, 255))
    d.polygon([(sun_x + 52, sun_y + 10), (sun_x + 10, sun_y - 6), (sun_x + 6, sun_y + 16), (sun_x + 45, sun_y + 24)], fill=(225, 16, 36, 255))
    _draw_centered_text(d, (x0 + 165, y0 + 20, x1 - 14, y0 + 120), "Red Bull", _load_font(68, bold=True), (225, 16, 36, 255), stroke_width=3, stroke_fill=(255, 215, 0, 255))
    _draw_centered_text(d, (x0 + 150, y0 + 118, x1 - 14, y1 - 18), "ORACLE RACING", _load_font(34, bold=True), (255, 255, 255, 255))

    # Slot (0, 3): MONSTER ENERGY (Black background, neon green claw M & text)
    b = slot_rect(0, 3)
    frame_slot(b, (12, 14, 14, 255), spec_val=200)
    x0, y0, x1, y1 = b
    for k, dx in enumerate((-32, 0, 32)):
        cx = x0 + 92 + dx
        top_y = y0 + 34 + abs(k - 1) * 6
        bot_y = y1 - 32
        pts = [(cx - 10, top_y), (cx + 10, top_y - 4), (cx + 6, (top_y + bot_y) // 2), (cx + 10, bot_y), (cx - 4, bot_y), (cx - 8, (top_y + bot_y) // 2)]
        d.polygon(pts, fill=(115, 235, 20, 255))
    _draw_centered_text(d, (x0 + 155, y0 + 25, x1 - 16, y0 + 125), "MONSTER", _load_font(62, bold=True), (115, 235, 20, 255), stroke_width=2, stroke_fill=(255, 255, 255, 255))
    _draw_centered_text(d, (x0 + 155, y0 + 122, x1 - 16, y1 - 18), "E N E R G Y", _load_font(30, bold=True), (245, 245, 245, 255))

    # Slot (1, 3): MICHELIN & ROLEX split/featured slot -> MICHELIN (Blue & Yellow)
    b = slot_rect(1, 3)
    frame_slot(b, (0, 56, 148, 255), spec_val=190)
    x0, y0, x1, y1 = b
    d.rectangle([x0 + 8, y1 - 36, x1 - 8, y1 - 8], fill=(252, 220, 0, 255))
    # Bibendum stylized rings on left
    bx, by = x0 + 76, y0 + 86
    for ry, rx in [(-32, 20), (-12, 26), (10, 28), (30, 24)]:
        d.ellipse([bx - rx, by + ry - 11, bx + rx, by + ry + 11], fill=(255, 255, 255, 255), outline=(0, 56, 148, 255), width=2)
    _draw_centered_text(d, (x0 + 124, y0 + 20, x1 - 16, y1 - 42), "MICHELIN", _load_font(62, bold=True), (255, 255, 255, 255), stroke_width=2, stroke_fill=(252, 220, 0, 255))
    _draw_centered_text(d, (x0 + 20, y1 - 36, x1 - 20, y1 - 8), "TOTAL PERFORMANCE • MOTORSPORT", _load_font(20, bold=True), (0, 44, 118, 255))

    diff.save(OUT / "billboards.png", "PNG")
    spec.save(OUT / "billboards_specular.png", "PNG")


def gen_crowd_textures():
    W, H = TEX_SIZE, TEX_SIZE
    diff = Image.new("RGBA", (W, H), (120, 120, 120, 255))
    spec = Image.new("RGBA", (W, H), (22, 22, 22, 255))
    d = ImageDraw.Draw(diff)
    ds = ImageDraw.Draw(spec)

    # Note: stbi_set_flip_vertically_on_load(true) flips image vertically on load:
    # Image y=0 corresponds to OpenGL v=1.0, Image y=H-1 corresponds to OpenGL v=0.0.
    # Let's define bands by OpenGL v in [0, 1] using helper v_to_y(v0, v1):
    def v_rect(u0, u1, v0, v1):
        x0 = int(round(u0 * W))
        x1 = int(round(u1 * W))
        y0 = int(round((1.0 - v1) * H))
        y1 = int(round((1.0 - v0) * H))
        return [x0, y0, max(x0 + 1, x1), max(y0 + 1, y1)]

    # 8 spectator outfit columns along u in [0, 1]
    team_palettes = [
        # (shirt_main, shirt_accent, pants, skin, hair_or_cap, has_cap)
        ((215, 20, 30), (255, 255, 255), (32, 38, 52), (232, 188, 158), (215, 20, 30), True),    # Ferrari Red
        ((18, 36, 88), (235, 30, 45), (28, 30, 40), (218, 172, 140), (18, 36, 88), True),        # Red Bull Navy
        ((255, 128, 0), (30, 34, 42), (40, 44, 54), (238, 196, 168), (255, 128, 0), True),       # McLaren Papaya
        ((0, 165, 150), (20, 24, 28), (35, 40, 48), (195, 148, 118), (45, 32, 24), False),       # Mercedes Teal
        ((0, 88, 76), (210, 235, 45), (46, 48, 55), (226, 180, 150), (0, 88, 76), True),         # Aston Green
        ((0, 90, 185), (255, 235, 0), (34, 46, 72), (235, 192, 162), (65, 45, 30), False),       # Lidl / Blue-Yellow fan
        ((242, 244, 248), (205, 24, 36), (38, 52, 82), (208, 162, 132), (32, 26, 22), False),    # UTCN / White-Red shirt
        ((245, 205, 20), (25, 28, 35), (30, 34, 44), (168, 122, 94), (25, 22, 20), True),        # Renault / Yellow cap
    ]

    num_cols = len(team_palettes)
    for col, (shirt, accent, pants, skin, cap, has_cap) in enumerate(team_palettes):
        u0 = col / num_cols
        u1 = (col + 1) / num_cols
        # Legs / pants: v in [0.00, 0.28]
        d.rectangle(v_rect(u0, u1, 0.00, 0.28), fill=pants + (255,))
        # Belt line: v in [0.26, 0.30]
        d.rectangle(v_rect(u0, u1, 0.26, 0.30), fill=(28, 26, 26, 255))
        # Torso / team jersey: v in [0.30, 0.72]
        d.rectangle(v_rect(u0, u1, 0.30, 0.72), fill=shirt + (255,))
        # Chest team stripe & sponsor accent: v in [0.46, 0.56]
        d.rectangle(v_rect(u0 + 0.015, u1 - 0.015, 0.46, 0.56), fill=accent + (255,))
        # Collar / shoulders trim: v in [0.67, 0.72]
        d.rectangle(v_rect(u0, u1, 0.67, 0.72), fill=accent + (255,))
        # Neck & Head skin: v in [0.72, 0.88]
        d.rectangle(v_rect(u0, u1, 0.72, 0.88), fill=skin + (255,))
        # Hair / Team Cap: v in [0.88, 1.00]
        d.rectangle(v_rect(u0, u1, 0.88, 1.00), fill=cap + (255,))
        if has_cap:
            d.rectangle(v_rect(u0, u1, 0.87, 0.90), fill=accent + (255,))
        ds.rectangle(v_rect(u0, u1, 0.30, 0.72), fill=(38, 38, 38, 255))

    # Add subtle fabric grain so lighting looks natural
    px = diff.load()
    for y in range(H):
        for x in range(W):
            r, g, b, a = px[x, y]
            n = int((_hash01(x, y, 71) - 0.5) * 12)
            px[x, y] = (_clamp(r + n), _clamp(g + n), _clamp(b + n), a)

    diff.save(OUT / "crowd.png", "PNG")
    spec.save(OUT / "crowd_specular.png", "PNG")


def gen_textures():
    OUT.mkdir(parents=True, exist_ok=True)
    g8, g16, g32 = _grid(31, 8), _grid(32, 16), _grid(33, 32)

    gen_crowd_textures()
    gen_billboard_textures()

    def trees_diffuse(x, y):
        if y < TEX_SIZE * 0.15:
            v = 70 + 30 * _smooth(g8, x, y) + 15 * _hash01(x, y, 91)
            c = _clamp(v)
            return (c, _clamp(c * 0.6), _clamp(c * 0.4), 255)
        v = 50 + 40 * _smooth(g16, x, y) + 30 * _smooth(g32, x, y) + 25 * _hash01(x, y, 93)
        return (_clamp(25 + v * 0.4), _clamp(70 + v * 0.8), _clamp(20 + v * 0.3), 255)

    def trees_spec(x, y):
        v = _clamp(5 + 15 * _hash01(x, y, 95))
        return (v, v, v, 255)

    def containers_diffuse(x, y):
        ridge = (x // 16) % 2
        n = _hash01(x, y, 101) * 20 - 10
        base = 100 + 30 * _smooth(g16, x, y)
        if ridge:
            base -= 15
        c = _clamp(base + n)
        return (c, _clamp(c * 0.98), _clamp(c * 0.95), 255)

    def containers_spec(x, y):
        v = _clamp(25 + 50 * _hash01(x, y, 103))
        return (v, v, v, 255)

    def tower_diffuse(x, y):
        band = (y // 64) % 4
        n = _hash01(x, y, 111) * 15 - 7
        v = (90 if band == 0 else (110 if band == 1 else (85 if band == 2 else 100))) + n
        c = _clamp(v)
        return (c, _clamp(c * 1.02), _clamp(c * 1.05), 255)

    def tower_spec(x, y):
        v = _clamp(40 + 80 * _hash01(x, y, 113))
        return (v, v, v, 255)

    _png(OUT / "trees.png", trees_diffuse)
    _png(OUT / "trees_specular.png", trees_spec)
    _png(OUT / "containers.png", containers_diffuse)
    _png(OUT / "containers_specular.png", containers_spec)
    _png(OUT / "tower.png", tower_diffuse)
    _png(OUT / "tower_specular.png", tower_spec)


# ---------- OBJ generation helpers ----------
CUBE_FACES = [
    [0, 3, 2, 1], [4, 5, 6, 7], [0, 1, 5, 4],
    [1, 2, 6, 5], [2, 3, 7, 6], [3, 0, 4, 7],
]


def add_box(verts, faces, center, size, rot_y=0.0, uvs=None, uv_rect=None):
    cx, cy, cz = center
    hx, hy, hz = size[0] / 2, size[1] / 2, size[2] / 2
    c, s = math.cos(rot_y), math.sin(rot_y)
    base = len(verts)
    for lx, ly, lz in [
        (-hx, -hy, -hz), (hx, -hy, -hz), (hx, hy, -hz), (-hx, hy, -hz),
        (-hx, -hy, hz), (hx, -hy, hz), (hx, hy, hz), (-hx, hy, hz),
    ]:
        rx = lx * c + lz * s
        rz = -lx * s + lz * c
        verts.append((cx + rx, cy + ly, cz + rz))
        if uvs is not None:
            if uv_rect is not None:
                u0, u1, v0, v1 = uv_rect
                u = u0 + ((lx + hx) / max(size[0], 1e-5)) * (u1 - u0)
                v = v0 + ((ly + hy) / max(size[1], 1e-5)) * (v1 - v0)
                uvs.append((u, v))
            else:
                uvs.append((cx * 0.25, cy * 0.25))
    faces.extend([[base + i for i in f] for f in CUBE_FACES])


def add_tapered_prism(verts, faces, uvs, cx, cy, cz, w_bot, d_bot, w_top, d_top, height, rot_y, uv_rect):
    c, s = math.cos(rot_y), math.sin(rot_y)
    base = len(verts)
    u0, u1, v0, v1 = uv_rect
    layers = [
        (0.0, w_bot / 2, d_bot / 2, v0),
        (height, w_top / 2, d_top / 2, v1),
    ]
    for ly, hx, hz, vv in layers:
        for idx, (lx, lz) in enumerate([(-hx, -hz), (hx, -hz), (hx, hz), (-hx, hz)]):
            rx = lx * c + lz * s
            rz = -lx * s + lz * c
            verts.append((cx + rx, cy + ly, cz + rz))
            uu = u0 + (0.15 if idx in (0, 3) else 0.85) * (u1 - u0)
            uvs.append((uu, vv))
    faces.extend([
        [base + 0, base + 1, base + 2, base + 3],
        [base + 4, base + 7, base + 6, base + 5],
        [base + 0, base + 4, base + 5, base + 1],
        [base + 1, base + 5, base + 6, base + 2],
        [base + 2, base + 6, base + 7, base + 3],
        [base + 3, base + 7, base + 4, base + 0],
    ])


def add_pyramid(verts, faces, center, base_size, height):
    cx, cy, cz = center
    hx, hz = base_size[0] / 2, base_size[1] / 2
    base = len(verts)
    verts.extend([
        (cx - hx, cy, cz - hz), (cx + hx, cy, cz - hz),
        (cx + hx, cy, cz + hz), (cx - hx, cy, cz + hz),
        (cx, cy + height, cz),
    ])
    faces.extend([
        [base + 0, base + 1, base + 2, base + 3],
        [base + 0, base + 4, base + 1],
        [base + 1, base + 4, base + 2],
        [base + 2, base + 4, base + 3],
        [base + 3, base + 4, base + 0],
    ])


def add_cylinder(verts, faces, center, radius, length, axis="Y", segments=12, uvs=None, uv_rect=None):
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
    faces.append([base + 2 * k + 1 for k in range(segments)][::-1])
    faces.append([base + 2 * k for k in range(segments)])
    if axis == "Y":
        for i in range(base, len(verts)):
            x, y, z = verts[i]
            verts[i] = (x, z, -y)
    elif axis == "X":
        for i in range(base, len(verts)):
            x, y, z = verts[i]
            verts[i] = (z, y, -x)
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
    length = math.sqrt(nx * nx + ny * ny + nz * nz) or 1.0
    return nx / length, ny / length, nz / length


def write_obj(name, verts, faces, material_key, uvs=None, output=None):
    path = (output or OUT) / f"{name}.obj"
    mtl_name = f"{material_key}.mtl"
    with open(path, "w") as f:
        f.write("# generated by generate_extra_assets.py\n")
        f.write(f"mtllib {mtl_name}\n")
        f.write(f"o {name}\n")
        for v in verts:
            f.write(f"v {v[0]:.6f} {v[1]:.6f} {v[2]:.6f}\n")
        if uvs is not None and len(uvs) == len(verts):
            for u, v_uv in uvs:
                f.write(f"vt {u:.6f} {v_uv:.6f}\n")
        else:
            for v in verts:
                x, y, z = v
                ax, ay, az = abs(x), abs(y), abs(z)
                if ax >= ay and ax >= az:
                    u, v_uv = y / 4.0, z / 4.0
                elif ay >= az:
                    u, v_uv = x / 4.0, z / 4.0
                else:
                    u, v_uv = x / 4.0, y / 4.0
                f.write(f"vt {u:.6f} {v_uv:.6f}\n")
        for face in faces:
            n = _normal(verts, face)
            f.write(f"vn {n[0]:.6f} {n[1]:.6f} {n[2]:.6f}\n")
        f.write(f"usemtl mat_{material_key}\n")
        for fi, face in enumerate(faces):
            tri_faces = []
            if len(face) == 4:
                tri_faces = [[face[0], face[1], face[2]], [face[0], face[2], face[3]]]
            elif len(face) == 3:
                tri_faces = [face]
            else:
                for i in range(1, len(face) - 1):
                    tri_faces.append([face[0], face[i], face[i + 1]])
            for tri in tri_faces:
                f.write("f")
                for vi in tri:
                    f.write(f" {vi + 1}/{vi + 1}/{fi + 1}")
                f.write("\n")
    return path


def write_mtl(name, material_key):
    tex, spec, kd, ks, ns = MATERIALS[material_key]
    path = OUT / f"{name}.mtl"
    with open(path, "w") as f:
        f.write("# generated by generate_extra_assets.py\n")
        f.write(f"newmtl mat_{material_key}\n")
        f.write(f"Ns {ns}.000000\n")
        f.write("Ka 1.000000 1.000000 1.000000\n")
        f.write(f"Kd {kd[0]:.6f} {kd[1]:.6f} {kd[2]:.6f}\n")
        f.write(f"Ks {ks[0]:.6f} {ks[1]:.6f} {ks[2]:.6f}\n")
        f.write("Ke 0.000000 0.000000 0.000000\n")
        f.write("Ni 1.000000\n")
        f.write("d 1.000000\n")
        f.write("illum 2\n")
        f.write(f"map_Kd {tex}\n")
        f.write(f"map_Ks {spec}\n")


def bbox_from_verts(verts):
    xs = [v[0] for v in verts]
    ys = [v[1] for v in verts]
    zs = [v[2] for v in verts]
    return {
        "min": [round(min(xs), 4), round(min(ys), 4), round(min(zs), 4)],
        "max": [round(max(xs), 4), round(max(ys), 4), round(max(zs), 4)],
    }


def add_spectator(verts, faces, uvs, x, y_step, z, rot_y, col_idx, pose, scale_h, rng):
    num_cols = 8
    u0 = (col_idx + 0.08) / num_cols
    u1 = (col_idx + 0.92) / num_cols

    c, s = math.cos(rot_y), math.sin(rot_y)

    def place_part(lx, ly, lz, w_bot, d_bot, w_top, d_top, h, v0, v1, tilt_rot=0.0):
        px = x + lx * c + lz * s
        py = y_step + ly
        pz = z - lx * s + lz * c
        add_tapered_prism(verts, faces, uvs, px, py, pz, w_bot, d_bot, w_top, d_top, h, rot_y + tilt_rot, (u0, u1, v0, v1))

    if pose == "seated":
        # Lower legs (calves on step front)
        place_part(-0.10, 0.0, 0.22, 0.13, 0.14, 0.14, 0.15, 0.42 * scale_h, 0.02, 0.18)
        place_part(0.10, 0.0, 0.22, 0.13, 0.14, 0.14, 0.15, 0.42 * scale_h, 0.02, 0.18)
        # Upper legs / lap on bench
        place_part(0.0, 0.36 * scale_h, 0.08, 0.36, 0.36, 0.38, 0.34, 0.15 * scale_h, 0.15, 0.28)
        torso_y = 0.50 * scale_h
    else:
        # Standing legs (left & right)
        place_part(-0.10, 0.0, 0.0, 0.14, 0.15, 0.16, 0.17, 0.68 * scale_h, 0.02, 0.27)
        place_part(0.10, 0.0, 0.0, 0.14, 0.15, 0.16, 0.17, 0.68 * scale_h, 0.02, 0.27)
        torso_y = 0.66 * scale_h

    # Torso (wider at shoulders)
    torso_h = 0.54 * scale_h
    place_part(0.0, torso_y, 0.0, 0.34, 0.22, 0.46, 0.25, torso_h, 0.30, 0.71)

    # Arms (either at sides/lap or raised cheering)
    sh_y = torso_y + torso_h * 0.78
    if pose == "cheering_both":
        place_part(-0.30, sh_y - 0.04, 0.04, 0.12, 0.12, 0.10, 0.10, 0.48 * scale_h, 0.36, 0.78, tilt_rot=-0.2)
        place_part(0.30, sh_y - 0.04, 0.04, 0.12, 0.12, 0.10, 0.10, 0.48 * scale_h, 0.36, 0.78, tilt_rot=0.2)
    elif pose == "cheering_one":
        side = 1 if rng.random() < 0.5 else -1
        place_part(side * 0.29, sh_y - 0.02, 0.04, 0.12, 0.12, 0.10, 0.10, 0.46 * scale_h, 0.36, 0.78)
        place_part(-side * 0.28, torso_y + 0.08, 0.03, 0.11, 0.12, 0.13, 0.13, 0.36 * scale_h, 0.34, 0.68)
    else:
        place_part(-0.28, torso_y + 0.08, 0.03, 0.11, 0.12, 0.13, 0.13, 0.36 * scale_h, 0.34, 0.68)
        place_part(0.28, torso_y + 0.08, 0.03, 0.11, 0.12, 0.13, 0.13, 0.36 * scale_h, 0.34, 0.68)

    # Neck + Head + Cap/Hair
    head_y = torso_y + torso_h
    place_part(0.0, head_y, 0.01, 0.18, 0.18, 0.23, 0.23, 0.22 * scale_h, 0.73, 0.89)
    place_part(0.0, head_y + 0.21 * scale_h, 0.02, 0.23, 0.25, 0.17, 0.19, 0.10 * scale_h, 0.89, 0.99)


def build_crowd():
    """Realistic low/mid-poly spectators ordered along the 6 grandstand tiers, oriented toward the track (+Z)."""
    verts, faces, uvs = [], [], []
    rng = random.Random(2025)

    # Grandstand has 6 steps:
    # Step i (0..5): top Y = 0.9 * (i + 1), Z range = [24 - 3*i - 1.5, 24 - 3*i + 1.5]
    tier_heights = [0.9 * (i + 1) for i in range(6)]
    tier_z_centers = [24.0 - 3.0 * i for i in range(6)]

    for tier_idx, (y_level, z_center) in enumerate(zip(tier_heights, tier_z_centers)):
        # Two ordered rows per 3m step: back row (z_center - 0.72) and front row (z_center + 0.68)
        for row_idx, z_off in enumerate((-0.72, 0.68)):
            # Leave clean aisle walkways every ~20m so the grandstand looks architectural & realistic
            x = -77.5
            while x <= 77.5:
                # 1.4m staircase aisles at x = -50, -25, 0, 25, 50
                if any(abs(x - aisle) < 0.85 for aisle in (-50.0, -25.0, 0.0, 25.0, 50.0)):
                    x += 1.35
                    continue
                if rng.random() < 0.10:
                    # Occasional empty seat
                    x += 1.25
                    continue

                px = x + rng.uniform(-0.14, 0.14)
                pz = z_center + z_off + rng.uniform(-0.08, 0.08)
                # Orient toward the track (Z = 40.0), with slight natural look toward start line or corners
                look_target_x = px * 0.65 + rng.uniform(-6.0, 6.0)
                rot_y = math.atan2(look_target_x - px, 40.0 - pz) + rng.uniform(-0.12, 0.12)

                col_idx = rng.randint(0, 7)
                scale_h = rng.uniform(0.92, 1.08)
                r_pose = rng.random()
                if r_pose < 0.42:
                    pose = "seated"
                elif r_pose < 0.72:
                    pose = "standing"
                elif r_pose < 0.88:
                    pose = "cheering_one"
                else:
                    pose = "cheering_both"

                add_spectator(verts, faces, uvs, px, y_level, pz, rot_y, col_idx, pose, scale_h, rng)
                x += rng.uniform(1.18, 1.42)

    ob = write_obj("crowd", verts, faces, "crowd", uvs=uvs)
    write_mtl("crowd", "crowd")
    return ob, bbox_from_verts(verts)


def add_realistic_billboard(verts, faces, uvs, bx, bz, rot_y, width, height, elevation, slot_col, slot_row, double_sided=True):
    c, s = math.cos(rot_y), math.sin(rot_y)

    def to_world(lx, ly, lz):
        return (bx + lx * c + lz * s, ly, bz - lx * s + lz * c)

    struct_uv = (0.05, 0.95, 0.82, 0.98)

    # Two concrete foundation plinths + vertical steel I-pillars + rear diagonal struts
    leg_span = width * 0.36
    total_h = elevation + height
    for lx in (-leg_span, leg_span):
        # Concrete base pad
        px, _, pz = to_world(lx, 0.0, -0.25)
        add_box(verts, faces, (px, 0.25, pz), (0.85, 0.50, 0.95), rot_y=rot_y, uvs=uvs, uv_rect=struct_uv)
        # Main vertical pillar
        px, _, pz = to_world(lx, 0.0, -0.22)
        add_box(verts, faces, (px, total_h * 0.5, pz), (0.28, total_h, 0.28), rot_y=rot_y, uvs=uvs, uv_rect=struct_uv)
        # Rear angled support leg
        px_b, _, pz_b = to_world(lx, 0.0, -1.35)
        add_box(verts, faces, (px_b, 0.18, pz_b), (0.65, 0.36, 0.65), rot_y=rot_y, uvs=uvs, uv_rect=struct_uv)
        # Horizontal tie beams connecting pillar to rear brace
        for brace_y in (elevation * 0.55, elevation + height * 0.35):
            px_m, _, pz_m = to_world(lx, 0.0, -0.78)
            add_box(verts, faces, (px_m, brace_y, pz_m), (0.18, 0.18, 1.15), rot_y=rot_y, uvs=uvs, uv_rect=struct_uv)

    # Outer metallic cabinet frame around the display panel
    frame_depth = 0.38
    border = 0.22
    panel_cy = elevation + height * 0.5
    # Top, bottom, left, right frame bars + center backing plate
    add_box(verts, faces, to_world(0.0, elevation + height + border * 0.5, 0.0),
            (width + 2 * border, border, frame_depth), rot_y=rot_y, uvs=uvs, uv_rect=struct_uv)
    add_box(verts, faces, to_world(0.0, elevation - border * 0.5, 0.0),
            (width + 2 * border, border, frame_depth), rot_y=rot_y, uvs=uvs, uv_rect=struct_uv)
    add_box(verts, faces, to_world(-width * 0.5 - border * 0.5, panel_cy, 0.0),
            (border, height, frame_depth), rot_y=rot_y, uvs=uvs, uv_rect=struct_uv)
    add_box(verts, faces, to_world(width * 0.5 + border * 0.5, panel_cy, 0.0),
            (border, height, frame_depth), rot_y=rot_y, uvs=uvs, uv_rect=struct_uv)
    add_box(verts, faces, to_world(0.0, panel_cy, 0.0),
            (width, height, frame_depth * 0.7), rot_y=rot_y, uvs=uvs, uv_rect=struct_uv)

    # Top floodlight bar with 3 light hoods over the billboard
    for lx in (-width * 0.32, 0.0, width * 0.32):
        add_box(verts, faces, to_world(lx, elevation + height + border + 0.08, 0.32),
                (0.45, 0.12, 0.55), rot_y=rot_y, uvs=uvs, uv_rect=struct_uv)

    # Brand UV coordinates in billboards.png (1024x1024)
    # Note: stbi flips vertically on load, so image y in [y0, y1] maps to OpenGL v in [1 - y1/1024, 1 - y0/1024]
    img_x0 = slot_col * 512 + 8
    img_x1 = (slot_col + 1) * 512 - 8
    img_y0 = 204 + slot_row * 205 + 8
    img_y1 = 204 + (slot_row + 1) * 205 - 8
    u0, u1 = img_x0 / 1024.0, img_x1 / 1024.0
    v0, v1 = 1.0 - (img_y1 / 1024.0), 1.0 - (img_y0 / 1024.0)

    # Front ad display quad (facing +Z in local space -> facing the track)
    hw = width * 0.5
    z_front = frame_depth * 0.5 + 0.02
    base = len(verts)
    verts.extend([
        to_world(-hw, elevation, z_front),
        to_world(hw, elevation, z_front),
        to_world(hw, elevation + height, z_front),
        to_world(-hw, elevation + height, z_front),
    ])
    uvs.extend([(u0, v0), (u1, v0), (u1, v1), (u0, v1)])
    faces.append([base + 0, base + 1, base + 2, base + 3])

    if double_sided:
        z_back = -frame_depth * 0.5 - 0.02
        base_b = len(verts)
        verts.extend([
            to_world(hw, elevation, z_back),
            to_world(-hw, elevation, z_back),
            to_world(-hw, elevation + height, z_back),
            to_world(hw, elevation + height, z_back),
        ])
        uvs.extend([(u0, v0), (u1, v0), (u1, v1), (u0, v1)])
        faces.append([base_b + 0, base_b + 1, base_b + 2, base_b + 3])


def build_billboards():
    """Realistic advertising billboards around track perimeter featuring LIDL, UTCN, Pirelli, Brembo, Shell, Red Bull, Monster, Michelin."""
    verts, faces, uvs = [], [], []
    billboard_boxes = []

    # 8 Brand slots:
    # (0,0)=LIDL, (1,0)=UTCN, (0,1)=PIRELLI, (1,1)=BREMBO, (0,2)=SHELL, (1,2)=RED BULL, (0,3)=MONSTER, (1,3)=MICHELIN
    # Place prominent feature billboards near the start/finish & main straight so they are immediately visible,
    # plus evenly distributed billboards around all corners and straights of the circuit.
    featured = [
        # (node_fraction, side, offset, width, height, elevation, (col, row))
        (0.022, -1, 15.0, 10.5, 4.2, 2.4, (1, 0)),  # UTCN right at the start/finish straight!
        (0.055, -1, 15.0, 10.5, 4.2, 2.4, (0, 0)),  # LIDL right after UTCN on the main straight!
        (0.955, -1, 15.0, 10.0, 4.0, 2.4, (0, 1)),  # PIRELLI before start bridge
        (0.095,  1, 15.5, 10.0, 4.0, 2.4, (1, 2)),  # RED BULL entering Turn 1
        (0.145, -1, 15.5, 10.0, 4.0, 2.4, (0, 0)),  # LIDL Turn 1/2
        (0.195,  1, 15.5, 10.0, 4.0, 2.4, (1, 0)),  # UTCN Turn 2 exit
    ]

    placed_centers = []
    n_nodes = len(_TRACK_NODES)

    def try_place(node_idx, side, offset, w, h, elev, slot):
        x, z, tx, tz, lx, ly, _ = _TRACK_NODES[node_idx % n_nodes]
        nx, nz = lx * side, ly * side
        bx = x + nx * offset
        bz = z + nz * offset
        if not is_position_clear(bx, bz, min_track_dist=13.5, margin=4.5):
            return False
        if any(math.hypot(bx - px, bz - pz) < 16.0 for px, pz in placed_centers):
            return False
        # Orient front face (+Z local) toward the track centerline (-nx, -nz)
        rot_y = math.atan2(-nx, -nz)
        add_realistic_billboard(verts, faces, uvs, bx, bz, rot_y, w, h, elev, slot[0], slot[1])
        placed_centers.append((bx, bz))
        r = w * 0.55
        billboard_boxes.append({
            "min": [round(bx - r, 4), 0.0, round(bz - r, 4)],
            "max": [round(bx + r, 4), round(elev + h + 0.5, 4), round(bz + r, 4)],
        })
        return True

    for frac, side, offset, w, h, elev, slot in featured:
        try_place(int(frac * n_nodes), side, offset, w, h, elev, slot)

    all_slots = [(0, 0), (1, 0), (0, 1), (1, 1), (0, 2), (1, 2), (0, 3), (1, 3)]
    slot_cursor = 0
    step = max(1, n_nodes // 28)
    for idx in range(0, n_nodes, step):
        for side in (1, -1):
            slot = all_slots[slot_cursor % len(all_slots)]
            if try_place(idx, side, BARRIER_OFFSET + 5.5, 9.6, 3.8, 2.3, slot):
                slot_cursor += 1

    ob = write_obj("billboards", verts, faces, "billboards", uvs=uvs)
    write_mtl("billboards", "billboards")
    return ob, bbox_from_verts(verts), billboard_boxes


def build_trees(extra_avoid_boxes=()):
    """Low-poly trees and bushes around track perimeter, strictly clear of grandstand, pit building, track, and billboards."""
    verts, faces = [], []
    rng = random.Random(2027)
    n_nodes = len(_TRACK_NODES)
    step = max(1, n_nodes // 95)

    for ring in (1, -1):
        base_offset = BARRIER_OFFSET + 9.0 + (ring > 0) * 12.0
        for i in range(0, n_nodes, step):
            x, z, tx, tz, lx, ly, _ = _TRACK_NODES[i]
            nx, nz = lx * ring, ly * ring
            bx = x + nx * base_offset + rng.uniform(-3.5, 3.5)
            bz = z + nz * base_offset + rng.uniform(-3.5, 3.5)
            if not is_position_clear(bx, bz, min_track_dist=14.0, extra_boxes=extra_avoid_boxes, margin=3.5):
                continue
            by = 0.0
            if rng.random() < 0.65:
                h_trunk = rng.uniform(1.6, 2.8)
                r_trunk = rng.uniform(0.16, 0.28)
                add_cylinder(verts, faces, (bx, by + h_trunk / 2, bz), r_trunk, h_trunk, axis="Y", segments=6)
                h_foliage = rng.uniform(2.8, 4.8)
                r_foliage = rng.uniform(1.4, 2.3)
                for layer in range(3):
                    ly_pos = by + h_trunk + layer * h_foliage / 3
                    lr = r_foliage * (1.0 - layer * 0.26)
                    add_cylinder(verts, faces, (bx, ly_pos + h_foliage / 6, bz), lr, h_foliage / 3, axis="Y", segments=6)
            else:
                bw = rng.uniform(1.5, 2.6)
                bh = rng.uniform(0.7, 1.3)
                bd = rng.uniform(1.5, 2.6)
                add_box(verts, faces, (bx, by + bh / 2, bz), (bw, bh, bd))
    ob = write_obj("trees", verts, faces, "trees")
    write_mtl("trees", "trees")
    return ob, bbox_from_verts(verts)


def build_containers():
    """Shipping containers and service buildings behind the pit building, non-overlapping."""
    verts, faces = [], []
    rng = random.Random(2028)
    pit_min_x, pit_max_x = PIT_AABB["min"][0], PIT_AABB["max"][0]
    pit_max_z = PIT_AABB["max"][2]

    # Row 1: Neat shipping containers behind pit building (Z ~ 80..83)
    w, h, d = 10.0, 2.6, 2.5
    for i in range(10):
        x = pit_min_x + 8.0 + i * 14.0
        z = pit_max_z + 3.8 + (i % 2) * 0.6
        add_box(verts, faces, (x, h / 2, z), (w, h, d))
        if i % 3 == 1:
            add_box(verts, faces, (x, h * 1.5, z), (w, h, d))

    # Row 2: Service buildings further back (Z ~ 88..94), non-overlapping
    for i in range(4):
        x = pit_min_x + 18.0 + i * 34.0
        z = pit_max_z + 11.5
        bw = rng.uniform(11.0, 14.0)
        bh = rng.uniform(4.2, 5.8)
        bd = rng.uniform(6.0, 7.5)
        add_box(verts, faces, (x, bh / 2, z), (bw, bh, bd))
        add_pyramid(verts, faces, (x, bh, z), (bw * 1.06, bd * 1.06), bh * 0.28)

    ob = write_obj("containers", verts, faces, "containers")
    write_mtl("containers", "containers")
    return ob, bbox_from_verts(verts)


def build_tower():
    """Control tower in the infield, clear of the racing line and grandstand."""
    verts, faces = [], []
    rng = random.Random(2029)
    tx, tz = 0.0, -30.0
    shaft_w, shaft_d, shaft_h = 6.0, 6.0, 25.0
    add_box(verts, faces, (tx, shaft_h / 2, tz), (shaft_w, shaft_h, shaft_d))
    deck_w, deck_d, deck_h = 10.0, 10.0, 3.0
    add_box(verts, faces, (tx, shaft_h + deck_h / 2, tz), (deck_w, deck_h, deck_d))
    add_box(verts, faces, (tx, shaft_h + deck_h + 1.5, tz), (deck_w * 1.1, 3.0, deck_d * 1.1))
    for _ in range(3):
        ax = tx + rng.uniform(-2, 2)
        az = tz + rng.uniform(-2, 2)
        add_cylinder(verts, faces, (ax, shaft_h + deck_h + 4, az), 0.1, 4.0, axis="Y", segments=6)
    for i in range(5):
        add_box(verts, faces, (tx - 4, 1.5 + i * 5, tz - 8), (1.5, 3, 2.0))
    ob = write_obj("tower", verts, faces, "tower")
    write_mtl("tower", "tower")
    return ob, bbox_from_verts(verts)


def build_monza_signs():
    team_boxes = [
        "BOX 1  FERRARI", "BOX 2  MCLAREN", "BOX 3  RED BULL", "BOX 4  MERCEDES",
        "BOX 5  ASTON MARTIN", "BOX 6  WILLIAMS", "BOX 7  ALPINE", "BOX 8  RACING BULLS",
        "BOX 9  HAAS", "BOX 10  AUDI",
    ]
    labels = ["AUTODROMO NAZIONALE MONZA", "RETTIFILO", "ROGGIA", "LESMO 1",
              "LESMO 2", "ASCARI", "CURVA ALBORETO", "150", "100", "50",
              *team_boxes]
    rows = 32
    atlas = Image.new("RGB",(1024,64*rows),(25,33,38))
    draw = ImageDraw.Draw(atlas)
    for i,label in enumerate(labels):
        y = 64*i
        try:
            font = ImageFont.truetype("DejaVuSans-Bold.ttf",48)
        except OSError:
            font = ImageFont.load_default()
        draw.text((512,y+30),label,font=font,anchor="mm",fill="white")
        for j,color in enumerate(("#20965e","white","#cd303c")):
            draw.rectangle((j*342,y+58,(j+1)*342,y+62), fill=color)
    atlas.save(OUT/"monza_signs.png")
    verts,faces,uvs = [],[],[]
    def board(x,z,h,rx,rz,width,height,row):
        base = len(verts)
        for side,top in [(-1,0),(1,0),(1,1),(-1,1)]:
            verts.append((x+rx*side*width/2,h+height*top,z+rz*side*width/2))
        # Crop each tile to its lettering so small brake boards stay legible.
        span = min(0.5,max(.057,len(labels[row])*.019))
        uvs.extend([(.5-span,1-(row+1)/rows),(.5+span,1-(row+1)/rows),
                    (.5+span,1-row/rows),(.5-span,1-row/rows)])
        faces.append([base,base+1,base+2,base+3])
    board(-1.22,43,8.75,0,1,29,1.35,0)
    for i,(x,_,z) in enumerate(SCENE_COORDS["pit_stations_gl"]):
        board(x,59.15,3.8,1,0,10.0,1.65,10+i)
        # North-facing facade is viewed looking towards +Z.
        faces[-1].reverse()
        uvs[-4:] = [uvs[-3],uvs[-4],uvs[-1],uvs[-2]]
    for i,distance in enumerate((615,1816,2208,2557,3632,4810)):
        for lead,row in [(220,i+1),(150,7),(100,8),(50,9)]:
            x,z,tx,tz,rx,rz,_ = min(_TRACK_NODES,key=lambda n:abs(n[6]-distance+lead))
            board(x+rx*10,z+rz*10,1.42,rx,rz,8 if lead==220 else 2.8,1.45,row)
    write_obj("monza_signs",verts,faces,"monza_signs",uvs)
    write_mtl("monza_signs","monza_signs")


def build_pit_box():
    """Reusable service station with alignment marks, gantry and pit beacons."""
    verts, faces, uvs = [], [], []
    bx, bz = 0.0, 55.5

    UV_RED = (0.30, 0.70, 0.31, 0.36)
    UV_WHITE = (0.30, 0.70, 0.39, 0.42)
    UV_YELLOW = (0.30, 0.70, 0.43, 0.46)
    UV_CARBON = (0.06, 0.44, 0.05, 0.18)
    UV_LED = (0.91, 0.97, 0.91, 0.97)

    # 2. Pit Box Perimeter Frame sized to fit cleanly inside each 14m team garage bay
    box_w, box_d = 12.4, 5.4
    add_box(verts, faces, (bx, 0.035, bz - box_d * 0.5), (box_w, 0.015, 0.28), uvs=uvs, uv_rect=UV_RED)
    add_box(verts, faces, (bx, 0.035, bz + box_d * 0.5), (box_w, 0.015, 0.28), uvs=uvs, uv_rect=UV_RED)
    add_box(verts, faces, (bx - box_w * 0.5, 0.035, bz), (0.28, 0.015, box_d), uvs=uvs, uv_rect=UV_YELLOW)
    add_box(verts, faces, (bx + box_w * 0.5, 0.035, bz), (0.28, 0.015, box_d), uvs=uvs, uv_rect=UV_YELLOW)

    # Centerline guide strip + stop line at front nose position (X = bx + 2.95)
    add_box(verts, faces, (bx - 0.5, 0.036, bz), (9.5, 0.015, 0.20), uvs=uvs, uv_rect=UV_YELLOW)
    add_box(verts, faces, (bx + 2.95, 0.037, bz), (0.26, 0.016, 3.20), uvs=uvs, uv_rect=UV_RED)

    # 4 Wheel Stop Target Brackets matching F1 wheel centers (bx ± 1.5, bz ± 0.95)
    for wx in (bx - 1.5, bx + 1.5):
        for wz in (bz - 0.95, bz + 0.95):
            add_box(verts, faces, (wx, 0.038, wz), (0.92, 0.016, 0.52), uvs=uvs, uv_rect=UV_WHITE)
            add_box(verts, faces, (wx, 0.040, wz), (0.72, 0.016, 0.34), uvs=uvs, uv_rect=UV_CARBON)

    # Entry chevrons pointing +X into the Pit Box
    for cx_off in (-5.2, -3.6):
        add_box(verts, faces, (bx + cx_off, 0.037, bz - 0.55), (1.1, 0.016, 0.18), rot_y=-0.45, uvs=uvs, uv_rect=UV_YELLOW)
        add_box(verts, faces, (bx + cx_off, 0.037, bz + 0.55), (1.1, 0.016, 0.18), rot_y=0.45, uvs=uvs, uv_rect=UV_YELLOW)

    # 3. Overhead Cantilevered Pit Stop Gantry Boom & Glowing LED Signal Light
    # Support column sits flush against the Pit Building facade (Z = 59.0) so it never blocks driving
    add_box(verts, faces, (bx, 2.40, 58.95), (0.45, 4.80, 0.45), uvs=uvs, uv_rect=UV_CARBON)
    add_box(verts, faces, (bx, 4.68, 55.90), (0.36, 0.32, 6.40), uvs=uvs, uv_rect=UV_CARBON)
    # Hanging Pit Signal Box at (bx, 4.18, bz)
    add_box(verts, faces, (bx, 4.25, bz), (1.40, 0.56, 0.66), uvs=uvs, uv_rect=UV_CARBON)
    # Glowing LED lenses on all 4 sides & bottom of the signal box (mapped to UV_LED: u,v > 0.88)
    add_box(verts, faces, (bx, 4.22, bz), (1.46, 0.38, 0.54), uvs=uvs, uv_rect=UV_LED)
    add_box(verts, faces, (bx, 4.22, bz), (1.28, 0.38, 0.72), uvs=uvs, uv_rect=UV_LED)
    add_box(verts, faces, (bx, 3.95, bz), (1.20, 0.08, 0.50), uvs=uvs, uv_rect=UV_LED)

    # Two glowing LED Pit Entry / Exit Marker Bollards at the garage-side corners of the box
    for corner_x in (bx - box_w * 0.5, bx + box_w * 0.5):
        add_box(verts, faces, (corner_x, 0.40, 57.3), (0.26, 0.80, 0.26), uvs=uvs, uv_rect=UV_CARBON)
        add_box(verts, faces, (corner_x, 0.92, 57.3), (0.32, 0.28, 0.32), uvs=uvs, uv_rect=UV_LED)

    ob = write_obj("pit_box", verts, faces, "pit_box", uvs=uvs)
    write_mtl("pit_box", "pit_box")
    return ob


def build_pit_mechanic():
    """Single low-poly F1 pit crew mechanic centered at origin (0, 0, 0) facing +Z,
    wearing team racing suit and helmet and holding a pneumatic wheel gun forward."""
    verts, faces, uvs = [], [], []
    u0, u1 = 0.01, 0.115  # Column 0 of crowd.png (Scuderia Red & White racing suit)

    # Legs (standing in ready crouch)
    add_tapered_prism(verts, faces, uvs, -0.11, 0.0, 0.0, 0.14, 0.15, 0.16, 0.17, 0.66, 0.0, (u0, u1, 0.02, 0.27))
    add_tapered_prism(verts, faces, uvs,  0.11, 0.0, 0.0, 0.14, 0.15, 0.16, 0.17, 0.66, 0.0, (u0, u1, 0.02, 0.27))
    # Torso in fireproof racing suit
    add_tapered_prism(verts, faces, uvs, 0.0, 0.64, 0.02, 0.34, 0.22, 0.44, 0.25, 0.52, 0.0, (u0, u1, 0.30, 0.71))
    # Arms reaching forward (+Z) to hold the pneumatic wheel gun
    add_box(verts, faces, (-0.22, 0.96, 0.18), (0.11, 0.12, 0.36), uvs=uvs, uv_rect=(u0, u1, 0.35, 0.68))
    add_box(verts, faces, ( 0.22, 0.96, 0.18), (0.11, 0.12, 0.36), uvs=uvs, uv_rect=(u0, u1, 0.35, 0.68))
    # Pneumatic F1 Wheel Gun + socket barrel pointing +Z
    add_box(verts, faces, (0.0, 0.92, 0.34), (0.16, 0.16, 0.30), uvs=uvs, uv_rect=(u0, u1, 0.26, 0.29))
    add_box(verts, faces, (0.0, 0.92, 0.54), (0.07, 0.07, 0.22), uvs=uvs, uv_rect=(u0, u1, 0.47, 0.54))
    # Helmet & dark visor
    add_tapered_prism(verts, faces, uvs, 0.0, 1.16, 0.04, 0.22, 0.22, 0.24, 0.25, 0.25, 0.0, (u0, u1, 0.88, 0.99))
    add_box(verts, faces, (0.0, 1.27, 0.15), (0.20, 0.09, 0.06), uvs=uvs, uv_rect=(u0, u1, 0.26, 0.29))

    ob = write_obj("pit_mechanic", verts, faces, "pit_mechanic", uvs=uvs)
    write_mtl("pit_mechanic", "pit_mechanic")
    return ob


def clean_pine_forest(extra_avoid_boxes=()):
    """Filter pine_forest.obj and regenerate pine_instances.json so no pine tree overlaps the grandstand, pit building, track, or props."""
    pf_path = OUT / "pine_forest.obj"
    if not pf_path.exists():
        return None

    lines = pf_path.read_text().splitlines()
    verts = []
    uvs = []
    normals = []
    faces = []

    for line in lines:
        if line.startswith("v "):
            _, x, y, z = line.split()
            verts.append((float(x), float(y), float(z)))
        elif line.startswith("vt "):
            _, u, v = line.split()[:3]
            uvs.append((float(u), float(v)))
        elif line.startswith("vn "):
            _, nx, ny, nz = line.split()
            normals.append((float(nx), float(ny), float(nz)))
        elif line.startswith("f "):
            parts = line.split()[1:]
            face = []
            for p in parts:
                vi, ti, ni = (int(idx) - 1 for idx in p.split("/"))
                face.append((vi, ti, ni))
            faces.append(face)

    # Group faces by connected tree components or trunk base XZ cluster
    # Every tree in pine_forest.obj has 64 vertices (16 trunk + 3 * 16 cone layers)
    tree_stride = 64
    num_trees = len(verts) // tree_stride
    valid_tree_indices = []
    pine_positions = []

    for t_idx in range(num_trees):
        v_start = t_idx * tree_stride
        v_slice = verts[v_start:v_start + tree_stride]
        cx = sum(v[0] for v in v_slice[:16]) / 16.0
        cz = sum(v[2] for v in v_slice[:16]) / 16.0
        if not is_position_clear(cx, cz, min_track_dist=14.0, extra_boxes=extra_avoid_boxes, margin=3.5):
            continue
        valid_tree_indices.append(t_idx)
        pine_positions.append([round(cx, 4), round(cz, 4)])

    if len(valid_tree_indices) < num_trees and len(verts) == num_trees * tree_stride:
        new_verts = []
        new_uvs = []
        old_to_new_v = {}
        for new_t_idx, old_t_idx in enumerate(valid_tree_indices):
            v_start = old_t_idx * tree_stride
            for k in range(tree_stride):
                old_vi = v_start + k
                new_vi = len(new_verts)
                old_to_new_v[old_vi] = new_vi
                new_verts.append(verts[old_vi])
                if old_vi < len(uvs):
                    new_uvs.append(uvs[old_vi])

        new_faces = []
        for face in faces:
            if all(vi in old_to_new_v for vi, _, _ in face):
                new_faces.append([(old_to_new_v[vi], old_to_new_v[vi], ni) for vi, _, ni in face])

        with open(pf_path, "w") as f:
            f.write("# cleaned by generate_extra_assets.py\n")
            f.write("mtllib pine_forest.mtl\n")
            f.write("o pine_forest\n")
            for v in new_verts:
                f.write(f"v {v[0]:.6f} {v[1]:.6f} {v[2]:.6f}\n")
            for u, v in new_uvs:
                f.write(f"vt {u:.6f} {v:.6f}\n")
            for n in normals:
                f.write(f"vn {n[0]:.6f} {n[1]:.6f} {n[2]:.6f}\n")
            f.write("usemtl mat_pine_forest\n")
            for face in new_faces:
                f.write("f " + " ".join(f"{vi + 1}/{ti + 1}/{ni + 1}" for vi, ti, ni in face) + "\n")
        verts = new_verts
        print(f"Cleaned pine_forest.obj: kept {len(valid_tree_indices)} / {num_trees} trees")
    elif len(verts) != num_trees * tree_stride:
        # Recover positions from older assets with a different tree mesh.
        ground = [(x, z) for x, y, z in verts if abs(y) < 1e-5]
        clusters = []
        for x, z in ground:
            for c in clusters:
                if math.hypot(x - c[0], z - c[1]) < 1.0:
                    c[0] = (c[0] * c[2] + x) / (c[2] + 1)
                    c[1] = (c[1] * c[2] + z) / (c[2] + 1)
                    c[2] += 1
                    break
            else:
                clusters.append([x, z, 1])
        pine_positions = [
            [round(cx, 4), round(cz, 4)]
            for cx, cz, _ in clusters
            if is_position_clear(cx, cz, min_track_dist=14.0, extra_boxes=extra_avoid_boxes, margin=3.5)
        ]

    # Wooded belts around the park, with clearings along the paddock and stands.
    rng = random.Random(1922)
    for x,z,tx,tz,nx,nz,d in _TRACK_NODES[::6]:
        if d < 380 or d > 5500:
            continue
        for side in (-1,1):
            for _ in range(10):
                lateral = side*rng.uniform(32,190)
                along = rng.uniform(-12,12)
                px,pz = x+nx*lateral+tx*along,z+nz*lateral+tz*along
                if is_position_clear(px,pz,25,extra_avoid_boxes,6):
                    pine_positions.append([round(px,4),round(pz,4)])

    (OUT / "pine_instances.json").write_text(
        json.dumps({"instances": pine_positions}, separators=(",", ":"))
    )
    print(f"Wrote pine_instances.json with {len(pine_positions)} clean tree instances")
    return bbox_from_verts(verts) if verts else None


def update_scene_coords(new_boxes, billboard_segments):
    coords = SCENE_COORDS
    for name, box in new_boxes.items():
        if box is not None:
            coords["aabb"][name] = box
    coords["aabb"]["billboard_segments"] = billboard_segments
    (OUT / "scene_coords.json").write_text(json.dumps(coords, indent=2) + "\n")
    print("Updated scene_coords.json")


def main():
    print("Generating textures...")
    gen_textures()

    print("Building crowd...")
    _, crowd_box = build_crowd()

    print("Building containers...")
    _, containers_box = build_containers()

    print("Building tower...")
    _, tower_box = build_tower()

    print("Building pit box and pit mechanic...")
    build_monza_signs()
    build_pit_box()
    build_pit_mechanic()

    print("Building billboards...")
    _, billboards_box, billboard_segments = build_billboards()

    avoid_boxes = [containers_box, tower_box] + billboard_segments

    print("Building trees...")
    _, trees_box = build_trees(extra_avoid_boxes=avoid_boxes)

    print("Cleaning pine forest and regenerating pine_instances.json...")
    pine_box = clean_pine_forest(extra_avoid_boxes=avoid_boxes)

    new_boxes = {
        "crowd": crowd_box,
        "billboards": billboards_box,
        "trees": trees_box,
        "containers": containers_box,
        "tower": tower_box,
    }
    if pine_box is not None:
        new_boxes["pine_forest"] = pine_box
    update_scene_coords(new_boxes, billboard_segments)

    print("Verifying...")
    for name in EXPORTS:
        obj_path = OUT / f"{name}.obj"
        mtl_path = OUT / f"{name}.mtl"
        assert obj_path.exists(), f"Missing {name}.obj"
        assert mtl_path.exists(), f"Missing {name}.mtl"
        text = obj_path.read_text()
        assert "usemtl" in text, f"No usemtl in {name}.obj"
        mtl_text = mtl_path.read_text()
        assert f"map_Kd {MATERIALS[name][0]}" in mtl_text, f"Bad map_Kd in {name}.mtl"
        assert f"map_Ks {MATERIALS[name][1]}" in mtl_text, f"Bad map_Ks in {name}.mtl"
    for tex_name in ["crowd.png", "crowd_specular.png", "billboards.png", "billboards_specular.png",
                     "trees.png", "trees_specular.png", "containers.png", "containers_specular.png",
                     "tower.png", "tower_specular.png"]:
        p = OUT / tex_name
        assert p.exists(), f"Missing texture {tex_name}"
        data = p.read_bytes()
        assert data[:8] == b"\x89PNG\r\n\x1a\n", f"Bad PNG {tex_name}"
        w, h = struct.unpack(">II", data[16:24])
        assert (w & (w - 1)) == 0 and (h & (h - 1)) == 0, f"Non-power-of-2 {tex_name}: {w}x{h}"
    print("All assets generated and verified.")


if __name__ == "__main__":
    main()
