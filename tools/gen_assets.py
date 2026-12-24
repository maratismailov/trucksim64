#!/usr/bin/env python3
"""
Procedural low-poly asset generator for TruckSim 64 (libdragon + tiny3d).
Pure Python 3 standard library only (no external pip dependencies).

Generates:
  - 32x32 pixel-art PNG textures (all safely within N64 4 KB TMEM)
  - Low-poly glTF 2.0 (.glb) 3D models for gltf_to_t3d -> .t3dm
  - Procedural 16-bit mono WAV sound effects for audioconv64 -> .wav64
"""

import json
import math
import os
import struct
import wave
import zlib

ROOT_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS_DIR = os.path.join(ROOT_DIR, "assets")
TEX_DIR = os.path.join(ASSETS_DIR, "tex")
MODELS_DIR = os.path.join(ASSETS_DIR, "models")
SFX_DIR = os.path.join(ASSETS_DIR, "sfx")


def ensure_dirs():
    for d in (ASSETS_DIR, TEX_DIR, MODELS_DIR, SFX_DIR):
        os.makedirs(d, exist_ok=True)


# ---------------------------------------------------------------------------
# Pure-Python PNG writer (RGBA 8-bit -> quantized to CI4/CI8/RGBA16 by mksprite)
# ---------------------------------------------------------------------------
def write_png(path, width, height, pixels):
    """pixels: list of length width*height with (r, g, b, a) ints in 0..255."""
    def chunk(tag, data):
        crc = zlib.crc32(tag + data) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)

    raw = bytearray()
    for y in range(height):
        raw.append(0)  # filter type 0 (None)
        row_start = y * width
        for x in range(width):
            r, g, b, a = pixels[row_start + x]
            raw.extend((r & 255, g & 255, b & 255, a & 255))

    ihdr = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    idat = zlib.compress(bytes(raw), level=9)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", idat) + chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


def px_hash(x, y, seed=0):
    h = (x * 374761393 + y * 668265263 + seed * 1442695041) & 0xFFFFFFFF
    h = ((h ^ (h >> 13)) * 1274126177) & 0xFFFFFFFF
    return (h ^ (h >> 16)) & 0xFF


def clamp_u8(v):
    return 0 if v < 0 else (255 if v > 255 else int(v))


# ---------------------------------------------------------------------------
# 32x32 Texture Generators (all opaque for zero alpha-overdraw on N64 RDP)
# ---------------------------------------------------------------------------
def generate_textures():
    W = H = 32

    # 1. Road asphalt (32x32): edge white stripes, dashed center amber line, subtle grain
    road = []
    for y in range(H):
        for x in range(W):
            n = (px_hash(x, y, 1) % 13) - 6
            base = 46 + n
            r, g, b = base, base + 2, base + 5
            # Left/right white road edge lines
            if x in (1, 2, 29, 30):
                r, g, b = 195 + n // 2, 198 + n // 2, 200 + n // 2
            # Subtle tire wear tracks
            elif x in (7, 8, 9, 22, 23, 24):
                r -= 6
                g -= 6
                b -= 6
            # Center dashed warm-yellow highway stripe
            elif x in (15, 16) and (y % 16) < 9:
                r, g, b = 216, 178, 72
            road.append((clamp_u8(r), clamp_u8(g), clamp_u8(b), 255))
    write_png(os.path.join(TEX_DIR, "road_asphalt.png"), W, H, road)

    # 2. Northern shoulder / gravel + mossy pine forest floor (32x32)
    shoulder = []
    for y in range(H):
        for x in range(W):
            n = (px_hash(x, y, 2) % 19) - 9
            if x < 8:
                # Gravel strip near asphalt
                r, g, b = 96 + n, 93 + n, 86 + n
            else:
                # Northern mossy pine needles / grass
                r, g, b = 46 + n, 68 + n, 44 + n // 2
                if (px_hash(x, y, 9) % 11) == 0:
                    r, g, b = 62 + n // 2, 54 + n // 2, 38 + n // 2
            shoulder.append((clamp_u8(r), clamp_u8(g), clamp_u8(b), 255))
    write_png(os.path.join(TEX_DIR, "road_shoulder.png"), W, H, shoulder)

    # 3. Truck tractor cab texture (32x32 atlas-style bands)
    # y 0..15: teal cab panels, y 16..23: dark glass + chrome grille, y 24..31: dark tires/chassis + lights
    truck = []
    for y in range(H):
        for x in range(W):
            n = (px_hash(x, y, 3) % 7) - 3
            if y < 16:
                # Deep Nordic teal-blue painted metal with light trim stripe
                r, g, b = 42 + n, 98 + n, 118 + n
                if y in (12, 13):
                    r, g, b = 220, 180, 88  # warm amber pinstripe
            elif y < 24:
                if x < 16:
                    # Tinted cab glass
                    r, g, b = 34 + n, 52 + n, 68 + n
                    if (x + y) % 9 == 0:
                        r, g, b = 68, 92, 112
                else:
                    # Radiator grille bars
                    r, g, b = (145, 152, 158) if (y % 2 == 0) else (44, 48, 52)
            else:
                if x < 16:
                    # Tires & dark steel frame
                    r, g, b = 32 + n, 34 + n, 36 + n
                    if 5 <= x <= 10 and 26 <= y <= 29:
                        r, g, b = 128, 132, 138  # hubcap
                elif x < 24:
                    # Warm bright headlights
                    r, g, b = 255, 242, 185
                else:
                    # Red taillights
                    r, g, b = 230, 48, 38
            truck.append((clamp_u8(r), clamp_u8(g), clamp_u8(b), 255))
    write_png(os.path.join(MODELS_DIR, "truck_cab.png"), W, H, truck)

    # 4. Semi-trailer corrugated box (32x32)
    trailer = []
    for y in range(H):
        for x in range(W):
            rib = 10 if (x % 4 < 2) else -6
            if y < 22:
                # Off-white Nordic freight trailer with amber safety band
                r, g, b = 198 + rib, 202 + rib, 204 + rib
                if y in (17, 18):
                    r, g, b = 216, 148, 48
            elif y < 27:
                # Steel undercarriage
                r, g, b = 62, 66, 72
            else:
                # Tires / red rear marker
                r, g, b = (220, 50, 40) if x >= 24 else (34, 36, 38)
            trailer.append((clamp_u8(r), clamp_u8(g), clamp_u8(b), 255))
    write_png(os.path.join(MODELS_DIR, "trailer.png"), W, H, trailer)

    # 5. Northern pine tree (32x32): top 24 rows = rich spruce needles, bottom 8 = bark
    pine = []
    for y in range(H):
        for x in range(W):
            n = (px_hash(x, y, 5) % 17) - 8
            if y < 24:
                r, g, b = 28 + n // 2, 68 + n, 44 + n // 2
                if (x + y * 2) % 7 == 0:
                    r, g, b = 38 + n // 2, 84 + n, 54 + n // 2
            else:
                r, g, b = 74 + n // 2, 52 + n // 2, 36 + n // 2
            pine.append((clamp_u8(r), clamp_u8(g), clamp_u8(b), 255))
    write_png(os.path.join(MODELS_DIR, "pine_tree.png"), W, H, pine)

    # 6. Northern granite rock (32x32)
    rock = []
    for y in range(H):
        for x in range(W):
            n = (px_hash(x, y, 6) % 23) - 11
            r, g, b = 96 + n, 100 + n, 104 + n
            if y < 9 and (px_hash(x, y, 16) % 3) == 0:
                r, g, b = 64 + n // 2, 84 + n // 2, 58 + n // 2  # moss cap
            rock.append((clamp_u8(r), clamp_u8(g), clamp_u8(b), 255))
    write_png(os.path.join(MODELS_DIR, "rock.png"), W, H, rock)

    # 7. Gas station canopy / glowing sign (32x32)
    gas = []
    for y in range(H):
        for x in range(W):
            if y < 10:
                # Warm illuminated orange-amber station fascia
                r, g, b = 236, 152, 42
                if y in (4, 5):
                    r, g, b = 255, 240, 195
            elif y < 22:
                # Clean light concrete/metal pillars & roof
                r, g, b = 186, 190, 194
            else:
                # Fuel pump unit (teal/white/glowing readout)
                r, g, b = (255, 232, 130) if (10 <= x <= 21 and 24 <= y <= 28) else (44, 104, 118)
            gas.append((clamp_u8(r), clamp_u8(g), clamp_u8(b), 255))
    write_png(os.path.join(MODELS_DIR, "gas_station.png"), W, H, gas)

    # 8. Highway gas service sign (32x32)
    sign = []
    for y in range(H):
        for x in range(W):
            if y < 24:
                # Classic blue highway service sign with white border & amber fuel icon
                r, g, b = 36, 86, 156
                if x in (1, 30) or y in (1, 22):
                    r, g, b = 232, 236, 240
                elif 10 <= x <= 21 and 6 <= y <= 17:
                    r, g, b = 244, 210, 80
            else:
                # Steel post
                r, g, b = 128, 132, 136
            sign.append((clamp_u8(r), clamp_u8(g), clamp_u8(b), 255))
    write_png(os.path.join(MODELS_DIR, "sign_gas.png"), W, H, sign)

    # 9. Delivery depot gantry arch (32x32)
    depot = []
    for y in range(H):
        for x in range(W):
            if y < 10:
                # Bright green logistics beacon strip
                r, g, b = 82, 214, 118
            elif y < 20:
                # Yellow/dark industrial chevron
                stripe = ((x + y) // 4) % 2
                r, g, b = (224, 178, 44) if stripe == 0 else (46, 50, 56)
            else:
                # Painted steel pillar
                r, g, b = 112, 120, 128
            depot.append((clamp_u8(r), clamp_u8(g), clamp_u8(b), 255))
    write_png(os.path.join(MODELS_DIR, "depot_arch.png"), W, H, depot)

    # 10. Traffic car (32x32)
    car = []
    for y in range(H):
        for x in range(W):
            if y < 16:
                r, g, b = 148, 86, 72  # muted warm terracotta/rust sedan
            elif y < 24:
                r, g, b = 48, 64, 78  # glass
            else:
                if x < 16:
                    r, g, b = 34, 36, 38
                elif x < 24:
                    r, g, b = 255, 240, 180
                else:
                    r, g, b = 230, 48, 40
            car.append((clamp_u8(r), clamp_u8(g), clamp_u8(b), 255))
    write_png(os.path.join(MODELS_DIR, "traffic_car.png"), W, H, car)


# ---------------------------------------------------------------------------
# Minimal glTF 2.0 (.glb) Low-Poly Mesh Builder
# ---------------------------------------------------------------------------
class MeshBuilder:
    def __init__(self):
        self.positions = []  # (x, y, z)
        self.normals = []    # (nx, ny, nz)
        self.uvs = []        # (u, v)
        self.colors = []     # (r, g, b, a) floats 0..1
        self.indices = []

    def add_tri(self, p0, p1, p2, uv0, uv1, uv2, col=(1.0, 1.0, 1.0, 1.0)):
        ux, uy, uz = p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]
        vx, vy, vz = p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]
        nx = uy * vz - uz * vy
        ny = uz * vx - ux * vz
        nz = ux * vy - uy * vx
        ln = math.sqrt(nx * nx + ny * ny + nz * nz)
        if ln > 1e-6:
            nx, ny, nz = nx / ln, ny / ln, nz / ln
        else:
            nx, ny, nz = 0.0, 1.0, 0.0
        base = len(self.positions)
        for p, uv in ((p0, uv0), (p1, uv1), (p2, uv2)):
            self.positions.append(p)
            self.normals.append((nx, ny, nz))
            self.uvs.append(uv)
            self.colors.append(col)
        self.indices.extend((base, base + 1, base + 2))

    def add_quad(self, p0, p1, p2, p3, u0, v0, u1, v1, col=(1.0, 1.0, 1.0, 1.0)):
        # CCW winding (p0 -> p1 -> p2, p0 -> p2 -> p3)
        self.add_tri(p0, p1, p2, (u0, v0), (u1, v0), (u1, v1), col)
        self.add_tri(p0, p2, p3, (u0, v0), (u1, v1), (u0, v1), col)

    def add_box(self, cx, cy, cz, sx, sy, sz, uv_map=None, col=(1.0, 1.0, 1.0, 1.0)):
        """
        Axis-aligned box centered at (cx, cy, cz) with full size (sx, sy, sz).
        uv_map: dict of face ('front','back','left','right','top','bottom') -> (u0, v0, u1, v1)
        Convention: +Z is forward (nose), +Y is up, +X is right.
        """
        hx, hy, hz = sx * 0.5, sy * 0.5, sz * 0.5
        x0, x1 = cx - hx, cx + hx
        y0, y1 = cy - hy, cy + hy
        z0, z1 = cz - hz, cz + hz
        default = (0.05, 0.05, 0.95, 0.45)
        m = uv_map or {}
        u = lambda k: m.get(k, m.get("all", default))

        # Front (+Z)
        a, b, c, d = u("front")
        self.add_quad((x0, y1, z1), (x0, y0, z1), (x1, y0, z1), (x1, y1, z1), a, b, c, d, col)
        # Back (-Z)
        a, b, c, d = u("back")
        self.add_quad((x1, y1, z0), (x1, y0, z0), (x0, y0, z0), (x0, y1, z0), a, b, c, d, col)
        # Left (-X)
        a, b, c, d = u("left")
        self.add_quad((x0, y1, z0), (x0, y0, z0), (x0, y0, z1), (x0, y1, z1), a, b, c, d, col)
        # Right (+X)
        a, b, c, d = u("right")
        self.add_quad((x1, y1, z1), (x1, y0, z1), (x1, y0, z0), (x1, y1, z0), a, b, c, d, col)
        # Top (+Y)
        a, b, c, d = u("top")
        self.add_quad((x0, y1, z0), (x0, y1, z1), (x1, y1, z1), (x1, y1, z0), a, b, c, d, col)
        # Bottom (-Y)
        a, b, c, d = u("bottom")
        self.add_quad((x0, y0, z1), (x0, y0, z0), (x1, y0, z0), (x1, y0, z1), a, b, c, d, col)

    def add_cone(self, cx, y0, cz, r_bot, r_top, height, sides, uv_rect, col_bot, col_top):
        u0, v0, u1, v1 = uv_rect
        y1 = y0 + height
        for i in range(sides):
            a0 = 2.0 * math.pi * i / sides
            a1 = 2.0 * math.pi * (i + 1) / sides
            p0 = (cx + math.cos(a0) * r_bot, y0, cz + math.sin(a0) * r_bot)
            p1 = (cx + math.cos(a1) * r_bot, y0, cz + math.sin(a1) * r_bot)
            p2 = (cx + math.cos(a1) * r_top, y1, cz + math.sin(a1) * r_top)
            p3 = (cx + math.cos(a0) * r_top, y1, cz + math.sin(a0) * r_top)
            mid_col = tuple(0.5 * (col_bot[k] + col_top[k]) for k in range(4))
            if r_top > 1e-4:
                self.add_quad(p1, p0, p3, p2, u0, v1, u1, v0, mid_col)
            else:
                self.add_tri(p1, p0, p2, (u0, v1), (u1, v1), (0.5 * (u0 + u1), v0), mid_col)

    def export_glb(self, path, tex_uri, unlit=False):
        pos_bytes = bytearray()
        nrm_bytes = bytearray()
        uv_bytes = bytearray()
        col_bytes = bytearray()
        idx_bytes = bytearray()

        min_p = [1e9, 1e9, 1e9]
        max_p = [-1e9, -1e9, -1e9]
        for x, y, z in self.positions:
            pos_bytes.extend(struct.pack("<3f", x, y, z))
            min_p[0] = min(min_p[0], x)
            min_p[1] = min(min_p[1], y)
            min_p[2] = min(min_p[2], z)
            max_p[0] = max(max_p[0], x)
            max_p[1] = max(max_p[1], y)
            max_p[2] = max(max_p[2], z)
        for nx, ny, nz in self.normals:
            nrm_bytes.extend(struct.pack("<3f", nx, ny, nz))
        for u, v in self.uvs:
            uv_bytes.extend(struct.pack("<2f", u, v))
        for r, g, b, a in self.colors:
            col_bytes.extend(struct.pack("<4f", r, g, b, a))
        for idx in self.indices:
            idx_bytes.extend(struct.pack("<H", idx))

        def pad4(b):
            rem = len(b) % 4
            if rem:
                b.extend(b"\x00" * (4 - rem))

        chunks = [pos_bytes, nrm_bytes, uv_bytes, col_bytes, idx_bytes]
        offsets = []
        lengths = []
        bin_buf = bytearray()
        for c in chunks:
            offsets.append(len(bin_buf))
            lengths.append(len(c))
            bin_buf.extend(c)
            pad4(bin_buf)

        vcount = len(self.positions)
        icount = len(self.indices)

        material = {
            "name": "mat0",
            "pbrMetallicRoughness": {
                "baseColorTexture": {"index": 0},
                "metallicFactor": 0.0,
                "roughnessFactor": 1.0,
            },
            "doubleSided": False,
            "extras": {
                "f3d_mat": {
                    # Cycle 1: (TEX0 - 0) * SHADE + 0, Alpha = 1.0 (opaque)
                    "combiner1": {
                        "A": 1, "B": 15, "C": 4, "D": 7,
                        "A_alpha": 7, "B_alpha": 7, "C_alpha": 7, "D_alpha": 6,
                    },
                    # Cycle 2 (2-cycle pass-through for RDP hardware fog): COMBINED
                    "combiner2": {
                        "A": 15, "B": 15, "C": 31, "D": 0,
                        "A_alpha": 7, "B_alpha": 7, "C_alpha": 7, "D_alpha": 0,
                    },
                    "rdp_settings": {
                        "g_mdsft_cycletype": 1,
                        "g_cull_back": 1,
                        "g_cull_front": 0,
                        "g_fog": 1,
                        "g_mdsft_text_filt": 2,
                        "g_tex_gen": 0,
                        "set_rendermode": 0,
                    },
                    "draw_layer": {"oot": 0, "sm64": 1},
                    "tex0": {
                        "tex": {"name": tex_uri},
                        "S": {"clamp": 0, "mirror": 0, "low": 0.0, "high": 31.0, "mask": 5, "shift": 0},
                        "T": {"clamp": 0, "mirror": 0, "low": 0.0, "high": 31.0, "mask": 5, "shift": 0},
                    },
                }
            },
        }
        if unlit:
            material["extensions"] = {"KHR_materials_unlit": {}}

        gltf = {
            "asset": {"version": "2.0", "generator": "trucksim64_gen_assets"},
            "scene": 0,
            "scenes": [{"nodes": [0]}],
            "nodes": [{"mesh": 0, "name": os.path.splitext(os.path.basename(path))[0]}],
            "materials": [material],
            "textures": [{"source": 0, "sampler": 0}],
            "samplers": [{"magFilter": 9729, "minFilter": 9729, "wrapS": 10497, "wrapT": 10497}],
            "images": [{"uri": tex_uri}],
            "buffers": [{"byteLength": len(bin_buf)}],
            "bufferViews": [
                {"buffer": 0, "byteOffset": offsets[0], "byteLength": lengths[0], "target": 34962},
                {"buffer": 0, "byteOffset": offsets[1], "byteLength": lengths[1], "target": 34962},
                {"buffer": 0, "byteOffset": offsets[2], "byteLength": lengths[2], "target": 34962},
                {"buffer": 0, "byteOffset": offsets[3], "byteLength": lengths[3], "target": 34962},
                {"buffer": 0, "byteOffset": offsets[4], "byteLength": lengths[4], "target": 34963},
            ],
            "accessors": [
                {"bufferView": 0, "componentType": 5126, "count": vcount, "type": "VEC3", "min": min_p, "max": max_p},
                {"bufferView": 1, "componentType": 5126, "count": vcount, "type": "VEC3"},
                {"bufferView": 2, "componentType": 5126, "count": vcount, "type": "VEC2"},
                {"bufferView": 3, "componentType": 5126, "count": vcount, "type": "VEC4"},
                {"bufferView": 4, "componentType": 5123, "count": icount, "type": "SCALAR"},
            ],
            "meshes": [{
                "name": "mesh0",
                "primitives": [{
                    "attributes": {
                        "POSITION": 0,
                        "NORMAL": 1,
                        "TEXCOORD_0": 2,
                        "COLOR_0": 3,
                    },
                    "indices": 4,
                    "material": 0,
                }],
            }],
        }

        json_bytes = json.dumps(gltf, separators=(",", ":")).encode("utf-8")
        while len(json_bytes) % 4 != 0:
            json_bytes += b" "

        total_len = 12 + 8 + len(json_bytes) + 8 + len(bin_buf)
        with open(path, "wb") as f:
            f.write(struct.pack("<III", 0x46546C67, 2, total_len))
            f.write(struct.pack("<II", len(json_bytes), 0x4E4F534A))
            f.write(json_bytes)
            f.write(struct.pack("<II", len(bin_buf), 0x004E4942))
            f.write(bin_buf)

        return icount // 3


# ---------------------------------------------------------------------------
# 3D Model Generators (units in meters, +Z forward, +Y up)
# ---------------------------------------------------------------------------
def generate_models():
    counts = {}

    # 1. Tractor truck cab (origin at hitch/center bottom, length ~5.6m, width ~2.4m)
    m = MeshBuilder()
    cab_uv = {"all": (0.05, 0.05, 0.95, 0.45)}
    glass_uv = {"all": (0.05, 0.54, 0.45, 0.72)}
    grille_uv = {"all": (0.55, 0.54, 0.95, 0.72)}
    wheel_uv = {"all": (0.05, 0.78, 0.45, 0.96)}
    head_uv = {"all": (0.54, 0.78, 0.72, 0.96)}
    tail_uv = {"all": (0.78, 0.78, 0.96, 0.96)}

    # Chassis rails (runs back to hitch)
    m.add_box(0.0, 0.65, -0.3, 1.9, 0.45, 5.4, wheel_uv, (0.75, 0.75, 0.78, 1.0))
    # Main cab body (European cab-over aesthetic like ETS2!)
    m.add_box(0.0, 2.05, 1.05, 2.35, 2.35, 2.55, {
        "all": cab_uv["all"],
        "front": grille_uv["all"],
    }, (1.0, 1.0, 1.0, 1.0))
    # Windshield visor band on front-upper cab
    m.add_box(0.0, 2.48, 2.35, 2.15, 0.82, 0.08, glass_uv, (1.0, 1.0, 1.0, 1.0))
    # Side windows
    m.add_box(-1.19, 2.48, 1.35, 0.05, 0.72, 1.45, glass_uv, (1.0, 1.0, 1.0, 1.0))
    m.add_box(1.19, 2.48, 1.35, 0.05, 0.72, 1.45, glass_uv, (1.0, 1.0, 1.0, 1.0))
    # Roof aero deflector
    m.add_box(0.0, 3.38, 0.55, 2.1, 0.38, 1.5, cab_uv, (0.95, 0.97, 1.0, 1.0))
    # Front bumper + headlights
    m.add_box(0.0, 0.78, 2.36, 2.38, 0.44, 0.25, wheel_uv, (0.85, 0.85, 0.88, 1.0))
    m.add_box(-0.82, 0.82, 2.50, 0.42, 0.22, 0.06, head_uv, (1.0, 1.0, 1.0, 1.0))
    m.add_box(0.82, 0.82, 2.50, 0.42, 0.22, 0.06, head_uv, (1.0, 1.0, 1.0, 1.0))
    # Rear taillights on tractor chassis
    m.add_box(-0.78, 0.68, -3.02, 0.36, 0.18, 0.06, tail_uv, (1.0, 1.0, 1.0, 1.0))
    m.add_box(0.78, 0.68, -3.02, 0.36, 0.18, 0.06, tail_uv, (1.0, 1.0, 1.0, 1.0))
    # 6 wheels (front steer axle + dual rear drive axles)
    for wz in (1.35, -1.25, -2.35):
        for wx in (-1.12, 1.12):
            m.add_box(wx, 0.50, wz, 0.36, 0.98, 0.98, wheel_uv, (0.85, 0.85, 0.88, 1.0))
    counts["tractor"] = m.export_glb(os.path.join(MODELS_DIR, "tractor.glb"), "truck_cab.png")

    # 2. Semi-trailer (origin at kingpin hitch at Z=0, extends backwards to Z=-10.5m)
    m = MeshBuilder()
    body_uv = {"all": (0.04, 0.04, 0.96, 0.66)}
    frame_uv = {"all": (0.04, 0.70, 0.96, 0.82)}
    t_wheel = {"all": (0.04, 0.86, 0.65, 0.98)}
    t_tail = {"all": (0.78, 0.86, 0.96, 0.98)}
    # Cargo box
    m.add_box(0.0, 2.45, -5.0, 2.46, 2.65, 10.6, body_uv, (1.0, 1.0, 1.0, 1.0))
    # Undercarriage frame
    m.add_box(0.0, 0.95, -5.6, 2.1, 0.36, 9.0, frame_uv, (0.8, 0.8, 0.85, 1.0))
    # Rear lights
    m.add_box(-0.92, 1.05, -10.33, 0.40, 0.20, 0.06, t_tail, (1.0, 1.0, 1.0, 1.0))
    m.add_box(0.92, 1.05, -10.33, 0.40, 0.20, 0.06, t_tail, (1.0, 1.0, 1.0, 1.0))
    # 4 rear wheels (tandem axle)
    for wz in (-7.6, -8.8):
        for wx in (-1.14, 1.14):
            m.add_box(wx, 0.48, wz, 0.36, 0.96, 0.96, t_wheel, (0.85, 0.85, 0.88, 1.0))
    counts["trailer"] = m.export_glb(os.path.join(MODELS_DIR, "trailer.glb"), "trailer.png")

    # 3. Northern Pine Tree (height ~10.5m, fully opaque stylized cones)
    m = MeshBuilder()
    bark_uv = (0.1, 0.78, 0.9, 0.96)
    leaf_uv = (0.05, 0.05, 0.95, 0.70)
    m.add_cone(0.0, 0.0, 0.0, 0.42, 0.30, 2.6, 4, bark_uv, (0.8, 0.75, 0.7, 1.0), (0.9, 0.85, 0.8, 1.0))
    m.add_cone(0.0, 2.0, 0.0, 2.6, 0.65, 3.6, 5, leaf_uv, (0.75, 0.80, 0.75, 1.0), (0.95, 1.0, 0.95, 1.0))
    m.add_cone(0.0, 4.7, 0.0, 2.05, 0.40, 3.2, 5, leaf_uv, (0.82, 0.88, 0.82, 1.0), (1.0, 1.0, 1.0, 1.0))
    m.add_cone(0.0, 7.2, 0.0, 1.35, 0.0, 3.1, 5, leaf_uv, (0.9, 0.95, 0.9, 1.0), (1.0, 1.0, 1.0, 1.0))
    counts["pine_tree"] = m.export_glb(os.path.join(MODELS_DIR, "pine_tree.glb"), "pine_tree.png")

    # 4. Granite Rock
    m = MeshBuilder()
    m.add_cone(0.0, 0.0, 0.0, 1.8, 1.2, 1.1, 5, (0.05, 0.35, 0.95, 0.95), (0.75, 0.75, 0.78, 1.0), (0.95, 0.98, 0.95, 1.0))
    m.add_cone(0.0, 1.1, 0.0, 1.2, 0.2, 0.65, 5, (0.05, 0.05, 0.95, 0.35), (0.9, 0.95, 0.9, 1.0), (1.0, 1.0, 1.0, 1.0))
    counts["rock"] = m.export_glb(os.path.join(MODELS_DIR, "rock.glb"), "rock.png")

    # 5. Roadside Gas Station Canopy + Pylon
    m = MeshBuilder()
    fascia_uv = {"all": (0.05, 0.04, 0.95, 0.28)}
    pillar_uv = {"all": (0.05, 0.34, 0.95, 0.64)}
    pump_uv = {"all": (0.05, 0.72, 0.95, 0.96)}
    # Canopy roof
    m.add_box(0.0, 5.2, 0.0, 6.2, 1.1, 14.0, fascia_uv, (1.0, 1.0, 1.0, 1.0))
    # Two support columns on outer island
    m.add_box(1.8, 2.4, -3.5, 0.7, 4.8, 0.7, pillar_uv, (0.95, 0.95, 0.98, 1.0))
    m.add_box(1.8, 2.4, 3.5, 0.7, 4.8, 0.7, pillar_uv, (0.95, 0.95, 0.98, 1.0))
    # Fuel pumps
    m.add_box(1.6, 1.0, -1.2, 0.85, 2.0, 1.1, pump_uv, (1.0, 1.0, 1.0, 1.0))
    m.add_box(1.6, 1.0, 1.2, 0.85, 2.0, 1.1, pump_uv, (1.0, 1.0, 1.0, 1.0))
    # Tall highway gas pylon visible through fog
    m.add_box(2.5, 4.8, -8.5, 0.5, 9.6, 0.5, pillar_uv, (0.9, 0.9, 0.92, 1.0))
    m.add_box(2.5, 8.8, -8.5, 2.6, 2.4, 0.7, fascia_uv, (1.0, 1.0, 1.0, 1.0))
    counts["gas_station"] = m.export_glb(os.path.join(MODELS_DIR, "gas_station.glb"), "gas_station.png")

    # 6. Highway Service Sign ("GAS AHEAD")
    m = MeshBuilder()
    m.add_box(0.0, 1.5, 0.0, 0.22, 3.0, 0.22, {"all": (0.1, 0.78, 0.9, 0.96)}, (0.85, 0.85, 0.88, 1.0))
    m.add_box(0.0, 3.2, 0.0, 1.8, 1.8, 0.16, {"all": (0.02, 0.02, 0.98, 0.72)}, (1.0, 1.0, 1.0, 1.0))
    counts["sign_gas"] = m.export_glb(os.path.join(MODELS_DIR, "sign_gas.glb"), "sign_gas.png")

    # 7. Delivery Depot Arch (spans across full highway width ~13m)
    m = MeshBuilder()
    green_uv = {"all": (0.05, 0.04, 0.95, 0.28)}
    hazard_uv = {"all": (0.05, 0.34, 0.95, 0.60)}
    steel_uv = {"all": (0.05, 0.66, 0.95, 0.96)}
    m.add_box(-6.6, 3.6, 0.0, 1.1, 7.2, 1.3, steel_uv, (0.92, 0.94, 0.96, 1.0))
    m.add_box(6.6, 3.6, 0.0, 1.1, 7.2, 1.3, steel_uv, (0.92, 0.94, 0.96, 1.0))
    m.add_box(0.0, 6.6, 0.0, 14.4, 1.35, 1.5, hazard_uv, (1.0, 1.0, 1.0, 1.0))
    m.add_box(0.0, 7.6, 0.0, 12.0, 0.75, 1.1, green_uv, (1.0, 1.0, 1.0, 1.0))
    counts["depot_arch"] = m.export_glb(os.path.join(MODELS_DIR, "depot_arch.glb"), "depot_arch.png")

    # 8. Traffic Car (length 4.2m, width 1.8m)
    m = MeshBuilder()
    c_body = {"all": (0.05, 0.05, 0.95, 0.45)}
    c_glass = {"all": (0.05, 0.54, 0.95, 0.72)}
    c_wheel = {"all": (0.05, 0.78, 0.45, 0.96)}
    c_head = {"all": (0.54, 0.78, 0.72, 0.96)}
    c_tail = {"all": (0.78, 0.78, 0.96, 0.96)}
    m.add_box(0.0, 0.68, 0.0, 1.82, 0.72, 4.2, c_body, (1.0, 1.0, 1.0, 1.0))
    m.add_box(0.0, 1.28, -0.15, 1.56, 0.58, 2.0, c_glass, (1.0, 1.0, 1.0, 1.0))
    m.add_box(-0.62, 0.72, 2.12, 0.34, 0.18, 0.05, c_head, (1.0, 1.0, 1.0, 1.0))
    m.add_box(0.62, 0.72, 2.12, 0.34, 0.18, 0.05, c_head, (1.0, 1.0, 1.0, 1.0))
    m.add_box(-0.62, 0.72, -2.12, 0.34, 0.18, 0.05, c_tail, (1.0, 1.0, 1.0, 1.0))
    m.add_box(0.62, 0.72, -2.12, 0.34, 0.18, 0.05, c_tail, (1.0, 1.0, 1.0, 1.0))
    for wz in (1.25, -1.25):
        for wx in (-0.88, 0.88):
            m.add_box(wx, 0.34, wz, 0.24, 0.66, 0.66, c_wheel, (0.85, 0.85, 0.88, 1.0))
    counts["traffic_car"] = m.export_glb(os.path.join(MODELS_DIR, "traffic_car.glb"), "traffic_car.png")

    return counts


# ---------------------------------------------------------------------------
# Procedural 16-bit PCM Mono WAV Sound Effects
# ---------------------------------------------------------------------------
def write_wav(path, samples, sample_rate=22050):
    data = bytearray()
    for s in samples:
        v = max(-1.0, min(1.0, s))
        data.extend(struct.pack("<h", int(v * 32767.0)))
    with wave.open(path, "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(sample_rate)
        wf.writeframes(bytes(data))


def generate_sfx():
    sr = 22050

    # 1. Seamless low-RPM diesel engine loop (1.0s exact integer cycles)
    n = sr
    eng = []
    for i in range(n):
        t = i / sr
        # Gentle meditative diesel hum: fundamental 46 Hz + soft harmonics + subtle idle pulse
        pulse = 0.85 + 0.15 * math.sin(2.0 * math.pi * 12.0 * t)
        s = (
            0.38 * math.sin(2.0 * math.pi * 46.0 * t)
            + 0.24 * math.sin(2.0 * math.pi * 92.0 * t + 0.4)
            + 0.14 * math.sin(2.0 * math.pi * 138.0 * t + 1.1)
            + 0.06 * math.sin(2.0 * math.pi * 184.0 * t)
        ) * pulse * 0.45
        eng.append(s)
    write_wav(os.path.join(SFX_DIR, "engine_loop.wav"), eng, sr)

    # 2. Classic deep dual-tone air horn (0.7s)
    n = int(sr * 0.70)
    horn = []
    for i in range(n):
        t = i / sr
        env = min(1.0, t / 0.04) * min(1.0, max(0.0, (0.70 - t) / 0.12))
        s = (
            0.42 * math.sin(2.0 * math.pi * 185.0 * t)
            + 0.22 * math.sin(2.0 * math.pi * 370.0 * t)
            + 0.38 * math.sin(2.0 * math.pi * 233.0 * t)
            + 0.18 * math.sin(2.0 * math.pi * 466.0 * t)
        ) * env * 0.42
        horn.append(s)
    write_wav(os.path.join(SFX_DIR, "horn.wav"), horn, sr)

    # 3. Soft UI click (0.05s)
    n = int(sr * 0.05)
    click = []
    for i in range(n):
        t = i / sr
        env = math.exp(-t * 75.0)
        s = (0.6 * math.sin(2.0 * math.pi * 620.0 * t) + 0.4 * math.sin(2.0 * math.pi * 930.0 * t)) * env * 0.45
        click.append(s)
    write_wav(os.path.join(SFX_DIR, "ui_click.wav"), click, sr)

    # 4. Refuel gentle pulse (0.30s)
    n = int(sr * 0.30)
    refuel = []
    for i in range(n):
        t = i / sr
        env = math.sin(math.pi * t / 0.30)
        freq = 320.0 + 140.0 * (t / 0.30)
        s = math.sin(2.0 * math.pi * freq * t) * env * 0.28
        refuel.append(s)
    write_wav(os.path.join(SFX_DIR, "refuel.wav"), refuel, sr)

    # 5. Warm job complete chime (0.95s)
    n = int(sr * 0.95)
    done = []
    notes = [(0.00, 392.0), (0.14, 493.88), (0.28, 587.33), (0.44, 783.99)]
    for i in range(n):
        t = i / sr
        s = 0.0
        for t0, freq in notes:
            if t >= t0:
                dt = t - t0
                env = min(1.0, dt / 0.015) * math.exp(-dt * 4.2)
                s += (0.7 * math.sin(2.0 * math.pi * freq * dt) + 0.25 * math.sin(2.0 * math.pi * freq * 2.0 * dt)) * env
        done.append(s * 0.28)
    write_wav(os.path.join(SFX_DIR, "job_done.wav"), done, sr)

    # 6. Soft bump thud (0.18s)
    n = int(sr * 0.18)
    bump = []
    for i in range(n):
        t = i / sr
        env = math.exp(-t * 24.0)
        freq = 110.0 - 55.0 * (t / 0.18)
        bump.append(math.sin(2.0 * math.pi * freq * t) * env * 0.55)
    write_wav(os.path.join(SFX_DIR, "bump.wav"), bump, sr)


def main():
    ensure_dirs()
    generate_textures()
    counts = generate_models()
    generate_sfx()
    total = sum(counts.values())
    print("Generated TruckSim 64 assets successfully:")
    for name, tris in counts.items():
        print(f"  {name:14s}: {tris:4d} tris")
    print(f"  Total unique model tris: {total}")


if __name__ == "__main__":
    main()
