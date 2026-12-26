#!/usr/bin/env python3
"""
Procedural low-poly asset generator for TruckSim 64 (libultra + F3DEX2).
Pure Python 3 standard library only (no external pip dependencies).

Generates build/gen_assets.h and build/gen_assets.c containing:
  - 32x32 RGBA5551 pixel-art textures (2 KB each, safely inside 4 KB TMEM)
  - 128x48 IA4 8x8 bitmap font atlas (3 KB, safely inside 4 KB TMEM)
  - Low-poly F3DEX2 vertex arrays & pre-batched Gfx display lists (<=32 verts/batch)
  - Procedural 11025 Hz 8-bit signed PCM sound effects for CPU audio mixing
"""

import math
import os

ROOT_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD_DIR = os.path.join(ROOT_DIR, "build")
WORLD_SCALE = 16.0


def px_hash(x, y, seed=0):
    h = (x * 374761393 + y * 668265263 + seed * 1442695041) & 0xFFFFFFFF
    h = ((h ^ (h >> 13)) * 1274126177) & 0xFFFFFFFF
    return (h ^ (h >> 16)) & 0xFF


def clamp_u8(v):
    return 0 if v < 0 else (255 if v > 255 else int(v))


def rgba5551(r, g, b, a=255):
    r5 = (clamp_u8(r) >> 3) & 0x1F
    g5 = (clamp_u8(g) >> 3) & 0x1F
    b5 = (clamp_u8(b) >> 3) & 0x1F
    a1 = 1 if a >= 128 else 0
    return (r5 << 11) | (g5 << 6) | (b5 << 1) | a1


# ---------------------------------------------------------------------------
# 32x32 Texture Generators (all opaque RGBA5551, 2048 bytes each)
# ---------------------------------------------------------------------------
def generate_textures():
    W = H = 32
    textures = {}

    # 1. Road asphalt — 2-lane regional road (32x32)
    road = []
    for y in range(H):
        for x in range(W):
            n = (px_hash(x, y, 1) % 13) - 6
            base = 46 + n
            r, g, b = base, base + 2, base + 5
            if x in (1, 2, 29, 30):
                r, g, b = 195 + n // 2, 198 + n // 2, 200 + n // 2
            elif x in (7, 8, 9, 22, 23, 24):
                r -= 6
                g -= 6
                b -= 6
            elif x in (15, 16) and (y % 16) < 9:
                r, g, b = 216, 178, 72
            road.append(rgba5551(r, g, b))
    textures["road_asphalt"] = road

    # 1b. Road 4-lane divided highway (2 lanes per direction, 32x32)
    road4 = []
    for y in range(H):
        for x in range(W):
            n = (px_hash(x, y, 41) % 13) - 6
            base = 44 + n
            r, g, b = base, base + 2, base + 6
            if x in (1, 30):
                r, g, b = 205 + n // 2, 208 + n // 2, 212 + n // 2
            elif x in (15, 16):
                # Solid double-yellow / amber highway center divider
                r, g, b = 224 + n // 3, 178 + n // 3, 56
            elif x in (8, 23) and (y % 16) < 8:
                # Crisp white dashed lane dividers (2 lanes each side)
                r, g, b = 210 + n // 2, 214 + n // 2, 218 + n // 2
            elif x in (4, 5, 11, 12, 19, 20, 26, 27):
                r -= 5
                g -= 5
                b -= 5
            road4.append(rgba5551(r, g, b))
    textures["road_4lane"] = road4

    # 1c. Road 6-lane busy motorway (3 lanes per direction, 32x32)
    road6 = []
    for y in range(H):
        for x in range(W):
            n = (px_hash(x, y, 61) % 13) - 6
            base = 42 + n
            r, g, b = base, base + 3, base + 7
            if x in (0, 1, 30, 31):
                r, g, b = 208 + n // 2, 210 + n // 2, 214 + n // 2
            elif x in (15, 16):
                # Bold concrete-grey + amber motorway median strip
                r, g, b = (224, 182, 62) if ((y % 8) < 6) else (142, 146, 152)
            elif x in (5, 10, 21, 26) and (y % 16) < 7:
                # Crisp white dashed lane dividers (3 lanes each side)
                r, g, b = 212 + n // 2, 216 + n // 2, 220 + n // 2
            elif x in (3, 8, 13, 18, 23, 28):
                r -= 5
                g -= 5
                b -= 5
            road6.append(rgba5551(r, g, b))
    textures["road_6lane"] = road6

    # 1d. Road interchange ramp / loop asphalt (32x32)
    ramp = []
    for y in range(H):
        for x in range(W):
            n = (px_hash(x, y, 71) % 13) - 6
            base = 50 + n
            r, g, b = base, base + 2, base + 4
            if x in (1, 2):
                # Left edge: high-contrast amber/white motorway ramp edge
                r, g, b = 224, 184, 66
            elif x in (29, 30):
                # Right edge: crisp solid white ramp line
                r, g, b = 212, 216, 220
            elif x in (15, 16) and (y % 16) < 6:
                # Subtle dashed lane guide for 2-lane / wide ramps
                r, g, b = 154 + n // 2, 158 + n // 2, 164 + n // 2
            elif x in (8, 9, 22, 23):
                r -= 5
                g -= 5
                b -= 5
            ramp.append(rgba5551(r, g, b))
    textures["road_ramp"] = ramp

    # 1e. Concrete bridge deck parapet & viaduct side girder (32x32)
    bridge = []
    for y in range(H):
        for x in range(W):
            n = (px_hash(x, y, 81) % 13) - 6
            if y < 6:
                # Galvanized top guardrail bar
                r, g, b = 190 + n, 194 + n, 198 + n
            elif y < 14:
                # Light concrete parapet wall with vertical panel joints
                seam = -16 if (x % 8 == 0) else 0
                r, g, b = 166 + n + seam, 168 + n + seam, 170 + n + seam
            elif y < 22:
                # Shadowed concrete bridge deck beam
                seam = -12 if (x % 16 == 0) else 0
                r, g, b = 128 + n + seam, 130 + n + seam, 134 + n + seam
            else:
                # Dark concrete girder underside
                r, g, b = 88 + n, 90 + n, 94 + n
            bridge.append(rgba5551(r, g, b))
    textures["road_bridge"] = bridge

    # 1f. Chevron & directional turn/exit sign texture (32x32)
    chevron = []
    for y in range(H):
        for x in range(W):
            if y < 16:
                # Bold yellow & black chevron stripes pointing right (>)
                dy = abs(y - 8)
                band = ((x - dy) // 5) % 2
                if band == 0:
                    r, g, b = 244, 194, 42
                else:
                    r, g, b = 32, 34, 38
            elif y < 26:
                # Blue European directional arrow sign board
                r, g, b = 26, 86, 168
                if x in (1, 30) or y in (16, 25):
                    r, g, b = 236, 240, 244
                elif (y in (20, 21) and 6 <= x <= 24) or (abs(y - 20) <= (26 - x) and 18 <= x <= 26):
                    r, g, b = 244, 246, 248
            else:
                # Galvanized steel post
                r, g, b = 122, 126, 132
            chevron.append(rgba5551(r, g, b))
    textures["sign_turn"] = chevron

    # 2. Northern shoulder / gravel + mossy pine forest floor (32x32)
    shoulder = []
    for y in range(H):
        for x in range(W):
            n = (px_hash(x, y, 2) % 19) - 9
            if x < 8:
                r, g, b = 96 + n, 93 + n, 86 + n
            else:
                r, g, b = 46 + n, 68 + n, 44 + n // 2
                if (px_hash(x, y, 9) % 11) == 0:
                    r, g, b = 62 + n // 2, 54 + n // 2, 38 + n // 2
            shoulder.append(rgba5551(r, g, b))
    textures["road_shoulder"] = shoulder

    # 3. Truck tractor cab texture (32x32)
    truck = []
    for y in range(H):
        for x in range(W):
            n = (px_hash(x, y, 3) % 7) - 3
            if y < 16:
                r, g, b = 42 + n, 98 + n, 118 + n
                if y in (12, 13):
                    r, g, b = 220, 180, 88
            elif y < 24:
                if x < 16:
                    r, g, b = 34 + n, 52 + n, 68 + n
                    if (x + y) % 9 == 0:
                        r, g, b = 68, 92, 112
                else:
                    r, g, b = (145, 152, 158) if (y % 2 == 0) else (44, 48, 52)
            else:
                if x < 16:
                    r, g, b = 32 + n, 34 + n, 36 + n
                    if 5 <= x <= 10 and 26 <= y <= 29:
                        r, g, b = 128, 132, 138
                elif x < 24:
                    r, g, b = 255, 242, 185
                else:
                    r, g, b = 230, 48, 38
            truck.append(rgba5551(r, g, b))
    textures["truck_cab"] = truck

    # 4. Semi-trailer corrugated box (32x32)
    trailer = []
    for y in range(H):
        for x in range(W):
            rib = 10 if (x % 4 < 2) else -6
            if y < 22:
                r, g, b = 198 + rib, 202 + rib, 204 + rib
                if y in (17, 18):
                    r, g, b = 216, 148, 48
            elif y < 27:
                r, g, b = 62, 66, 72
            else:
                r, g, b = (220, 50, 40) if x >= 24 else (34, 36, 38)
            trailer.append(rgba5551(r, g, b))
    textures["trailer"] = trailer

    # 5. Northern pine tree (32x32)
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
            pine.append(rgba5551(r, g, b))
    textures["pine_tree"] = pine

    # 6. Northern granite rock (32x32)
    rock = []
    for y in range(H):
        for x in range(W):
            n = (px_hash(x, y, 6) % 23) - 11
            r, g, b = 96 + n, 100 + n, 104 + n
            if y < 9 and (px_hash(x, y, 16) % 3) == 0:
                r, g, b = 64 + n // 2, 84 + n // 2, 58 + n // 2
            rock.append(rgba5551(r, g, b))
    textures["rock"] = rock

    # 7. Gas station canopy / glowing sign (32x32)
    gas = []
    for y in range(H):
        for x in range(W):
            if y < 10:
                r, g, b = 236, 152, 42
                if y in (4, 5):
                    r, g, b = 255, 240, 195
            elif y < 22:
                r, g, b = 186, 190, 194
            else:
                r, g, b = (255, 232, 130) if (10 <= x <= 21 and 24 <= y <= 28) else (44, 104, 118)
            gas.append(rgba5551(r, g, b))
    textures["gas_station"] = gas

    # 8. Highway gas service sign (32x32)
    sign = []
    for y in range(H):
        for x in range(W):
            if y < 24:
                r, g, b = 36, 86, 156
                if x in (1, 30) or y in (1, 22):
                    r, g, b = 232, 236, 240
                elif 10 <= x <= 21 and 6 <= y <= 17:
                    r, g, b = 244, 210, 80
            else:
                r, g, b = 128, 132, 136
            sign.append(rgba5551(r, g, b))
    textures["sign_gas"] = sign

    # 9. Delivery depot gantry arch (32x32)
    depot = []
    for y in range(H):
        for x in range(W):
            if y < 10:
                r, g, b = 82, 214, 118
            elif y < 20:
                stripe = ((x + y) // 4) % 2
                r, g, b = (224, 178, 44) if stripe == 0 else (46, 50, 56)
            else:
                r, g, b = 112, 120, 128
            depot.append(rgba5551(r, g, b))
    textures["depot_arch"] = depot

    # 10. Traffic car (32x32)
    car = []
    for y in range(H):
        for x in range(W):
            if y < 16:
                r, g, b = 148, 86, 72
            elif y < 24:
                r, g, b = 48, 64, 78
            else:
                if x < 16:
                    r, g, b = 34, 36, 38
                elif x < 24:
                    r, g, b = 255, 240, 180
                else:
                    r, g, b = 230, 48, 40
            car.append(rgba5551(r, g, b))
    textures["traffic_car"] = car

    # 11. Northern silver birch (top 22 rows = warm olive-gold foliage, bottom 10 = white bark w/ dark dashes)
    birch = []
    for y in range(H):
        for x in range(W):
            n = (px_hash(x, y, 11) % 21) - 10
            if y < 22:
                r, g, b = 158 + n, 152 + n, 58 + n // 2
                if (px_hash(x, y, 21) % 5) == 0:
                    r, g, b = 196 + n // 2, 166 + n // 2, 54 + n // 2
            else:
                r, g, b = 212 + n // 2, 210 + n // 2, 202 + n // 2
                if (y % 3 == 1) and ((px_hash(x // 3, y, 31) % 4) == 0):
                    r, g, b = 52, 50, 48
            birch.append(rgba5551(r, g, b))
    textures["birch_tree"] = birch

    # 12. Northern roadside shrub / heather bush (32x32)
    bush = []
    for y in range(H):
        for x in range(W):
            n = (px_hash(x, y, 12) % 21) - 10
            r, g, b = 56 + n, 82 + n, 46 + n // 2
            h_dot = px_hash(x, y, 22) % 19
            if h_dot == 0:
                r, g, b = 168, 76, 62  # autumn berry / heather accent
            elif h_dot in (1, 2):
                r, g, b = 88 + n // 2, 102 + n // 2, 50
            bush.append(rgba5551(r, g, b))
    textures["bush"] = bush

    # 13. Northern timber cabin (y 0..9: red-brown roof, y 10..21: logs + warm lit window, y 22..31: stone/chimney)
    cabin = []
    for y in range(H):
        for x in range(W):
            n = (px_hash(x, y, 13) % 11) - 5
            if y < 10:
                stripe = 8 if (x % 4 == 0) else 0
                r, g, b = 128 + n - stripe, 52 + n // 2, 44 + n // 2
            elif y < 22:
                if x >= 18:
                    # Warm glowing cottage window with dark wooden cross-frame
                    if x in (18, 24, 31) or y in (10, 16, 21):
                        r, g, b = 58, 42, 32
                    else:
                        r, g, b = 248, 214, 124
                else:
                    # Horizontal timber logs
                    seam = -22 if (y % 3 == 0) else 0
                    r, g, b = 126 + n + seam, 88 + n + seam, 58 + n // 2 + seam
            else:
                r, g, b = 86 + n, 84 + n, 82 + n
            cabin.append(rgba5551(r, g, b))
    textures["cabin"] = cabin

    # 14. Wooden utility pole & ceramic insulators (32x32)
    pole = []
    for y in range(H):
        for x in range(W):
            n = (px_hash(x, y, 14) % 13) - 6
            if y < 20:
                r, g, b = 94 + n, 76 + n, 58 + n
            else:
                r, g, b = 210 + n // 2, 216 + n // 2, 222 + n // 2
            pole.append(rgba5551(r, g, b))
    textures["pole"] = pole

    # 15. Concrete highway overpass + European blue motorway sign + bridge parapet
    overpass = []
    for y in range(H):
        for x in range(W):
            n = (px_hash(x, y, 15) % 13) - 6
            if y < 12:
                # Blue European motorway sign with white border, arrow & green route badge
                r, g, b = 26, 78, 156
                if x in (1, 30) or y in (1, 10):
                    r, g, b = 236, 240, 244
                elif 4 <= x <= 11 and 3 <= y <= 8:
                    r, g, b = 46, 154, 78  # Green E-route badge
                elif 15 <= x <= 26 and y in (4, 5, 7, 8):
                    r, g, b = 236, 240, 244  # Destination lettering / arrows
            elif y < 24:
                # Weathered light concrete bridge deck & columns
                seam = -10 if (x % 8 == 0 or y == 18) else 0
                r, g, b = 152 + n + seam, 154 + n + seam, 156 + n + seam
            else:
                # Bridge top asphalt / dark girder underside
                r, g, b = 74 + n, 76 + n, 80 + n
            overpass.append(rgba5551(r, g, b))
    textures["overpass"] = overpass

    # 16. Crossroad intersection asphalt + zebra crosswalk + traffic light housing
    inter = []
    for y in range(H):
        for x in range(W):
            n = (px_hash(x, y, 16) % 11) - 5
            if y < 16:
                # Crossroad asphalt with crisp white dashed divider & zebra edges
                r, g, b = 48 + n, 50 + n, 54 + n
                if y in (7, 8) and (x % 8 < 5):
                    r, g, b = 212, 214, 216
                elif y in (1, 2, 13, 14):
                    r, g, b = 186, 188, 192
            elif y < 24:
                # Traffic light dark metal pole / housing
                r, g, b = 48 + n // 2, 52 + n // 2, 56 + n // 2
                if x < 16:
                    r, g, b = 112 + n // 2, 118 + n // 2, 124 + n // 2
            else:
                # Traffic signal lamps: left = glowing green, mid = amber, right = red
                if x < 11:
                    r, g, b = 62, 242, 112
                elif x < 21:
                    r, g, b = 244, 192, 52
                else:
                    r, g, b = 238, 52, 44
            inter.append(rgba5551(r, g, b))
    textures["intersection"] = inter

    # 17. Overhead highway direction gantry (steel truss + blue/green Euro signs)
    gantry = []
    for y in range(H):
        for x in range(W):
            n = (px_hash(x, y, 17) % 11) - 5
            if y < 14:
                # Blue motorway overhead sign board
                r, g, b = 24, 82, 164
                if x in (1, 30) or y in (1, 12):
                    r, g, b = 236, 240, 244
                elif 5 <= x <= 26 and y in (4, 5):
                    r, g, b = 236, 240, 244
                elif 12 <= x <= 19 and 8 <= y <= 11:
                    r, g, b = 244, 212, 72  # Downward lane arrow
            elif y < 22:
                # Green European highway sign board
                r, g, b = 34, 126, 68
                if x in (1, 30) or y in (15, 20):
                    r, g, b = 236, 240, 244
                elif 7 <= x <= 24 and y in (17, 18):
                    r, g, b = 236, 240, 244
            else:
                # Galvanized steel truss
                r, g, b = 138 + n, 144 + n, 150 + n
            gantry.append(rgba5551(r, g, b))
    textures["gantry"] = gantry

    # 18. Steel highway guardrail with reflective orange/white delineators
    guard = []
    for y in range(H):
        for x in range(W):
            n = (px_hash(x, y, 18) % 9) - 4
            if y < 16:
                # Corrugated galvanized W-beam
                rib = 18 if (y in (4, 5, 10, 11)) else -10
                r, g, b = 166 + n + rib, 170 + n + rib, 176 + n + rib
                if (x % 16) in (6, 7, 8) and 5 <= y <= 10:
                    r, g, b = 248, 164, 42  # Bright amber reflector
            else:
                # Dark steel support posts
                r, g, b = 82 + n, 86 + n, 92 + n
            guard.append(rgba5551(r, g, b))
    textures["guardrail"] = guard

    # 19. Nordic red farmhouse barn with white trim & dark slate roof
    barn = []
    for y in range(H):
        for x in range(W):
            n = (px_hash(x, y, 19) % 11) - 5
            if y < 10:
                r, g, b = 52 + n, 56 + n, 64 + n  # Dark slate roof
            elif y < 24:
                # Classic Falu red vertical wooden planks with white corner/door trim
                plank = -12 if (x % 3 == 0) else 0
                r, g, b = 156 + n + plank, 44 + n // 2, 38 + n // 2
                if x in (1, 2, 29, 30) or y in (11, 22):
                    r, g, b = 228, 228, 224
            else:
                # White-framed barn double doors
                r, g, b = 132 + n, 38, 34
                if x in (1, 15, 16, 30) or y in (24, 31) or abs(x - (y - 24) * 2) <= 1:
                    r, g, b = 228, 228, 224
            barn.append(rgba5551(r, g, b))
    textures["barn"] = barn

    # 20. Commercial delivery van (white body + blue logistics stripe + glass)
    van = []
    for y in range(H):
        for x in range(W):
            n = (px_hash(x, y, 20) % 7) - 3
            if y < 16:
                r, g, b = 216 + n, 220 + n, 224 + n
                if y in (11, 12, 13):
                    r, g, b = 42, 108, 178  # Blue courier stripe
            elif y < 24:
                r, g, b = 46 + n, 62 + n, 76 + n  # Tinted glass
            else:
                if x < 16:
                    r, g, b = 34, 36, 38
                elif x < 24:
                    r, g, b = 255, 242, 185
                else:
                    r, g, b = 232, 48, 38
            van.append(rgba5551(r, g, b))
    textures["traffic_van"] = van

    # 21. AI cargo truck (warm red cab + navy tarp cargo box)
    ttrk = []
    for y in range(H):
        for x in range(W):
            n = (px_hash(x, y, 21) % 7) - 3
            if y < 10:
                r, g, b = 176 + n, 52 + n, 44 + n  # Red cab
                if y == 8:
                    r, g, b = 234, 236, 238
            elif y < 20:
                rib = 8 if (x % 4 < 2) else -6
                r, g, b = 52 + rib, 88 + rib, 134 + rib  # Navy freight curtain
                if y in (17, 18):
                    r, g, b = 224, 178, 54
            elif y < 26:
                r, g, b = 44 + n, 58 + n, 72 + n  # Windshield
            else:
                if x < 16:
                    r, g, b = 32, 34, 36
                elif x < 24:
                    r, g, b = 255, 244, 190
                else:
                    r, g, b = 232, 46, 38
            ttrk.append(rgba5551(r, g, b))
    textures["traffic_truck"] = ttrk

    return textures


# ---------------------------------------------------------------------------
# Crisp 8x8 ASCII Bitmap Font (0x20..0x7F -> 128x48 IA4 texture = 3072 bytes)
# ---------------------------------------------------------------------------
FONT_8X8 = {
    ' ': [0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00],
    '!': [0x18,0x18,0x18,0x18,0x18,0x00,0x18,0x00],
    '"': [0x66,0x66,0x24,0x00,0x00,0x00,0x00,0x00],
    '#': [0x24,0x7E,0x24,0x24,0x7E,0x24,0x00,0x00],
    '$': [0x18,0x3E,0x60,0x3C,0x06,0x7C,0x18,0x00],
    '%': [0x62,0x64,0x08,0x10,0x26,0x46,0x00,0x00],
    '&': [0x38,0x44,0x38,0x72,0x4C,0x3A,0x00,0x00],
    "'": [0x18,0x18,0x30,0x00,0x00,0x00,0x00,0x00],
    '(': [0x0C,0x18,0x30,0x30,0x30,0x18,0x0C,0x00],
    ')': [0x30,0x18,0x0C,0x0C,0x0C,0x18,0x30,0x00],
    '*': [0x00,0x66,0x3C,0xFF,0x3C,0x66,0x00,0x00],
    '+': [0x00,0x18,0x18,0x7E,0x18,0x18,0x00,0x00],
    ',': [0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x30],
    '-': [0x00,0x00,0x00,0x7E,0x00,0x00,0x00,0x00],
    '.': [0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x00],
    '/': [0x02,0x04,0x08,0x10,0x20,0x40,0x00,0x00],
    '0': [0x3C,0x66,0x6E,0x76,0x66,0x66,0x3C,0x00],
    '1': [0x18,0x38,0x18,0x18,0x18,0x18,0x7E,0x00],
    '2': [0x3C,0x66,0x06,0x1C,0x30,0x60,0x7E,0x00],
    '3': [0x3C,0x66,0x06,0x1C,0x06,0x66,0x3C,0x00],
    '4': [0x0C,0x1C,0x3C,0x6C,0x7E,0x0C,0x0C,0x00],
    '5': [0x7E,0x60,0x7C,0x06,0x06,0x66,0x3C,0x00],
    '6': [0x1C,0x30,0x60,0x7C,0x66,0x66,0x3C,0x00],
    '7': [0x7E,0x66,0x0C,0x18,0x18,0x18,0x18,0x00],
    '8': [0x3C,0x66,0x66,0x3C,0x66,0x66,0x3C,0x00],
    '9': [0x3C,0x66,0x66,0x3E,0x06,0x0C,0x38,0x00],
    ':': [0x00,0x18,0x18,0x00,0x18,0x18,0x00,0x00],
    ';': [0x00,0x18,0x18,0x00,0x18,0x18,0x30,0x00],
    '<': [0x06,0x0C,0x18,0x30,0x18,0x0C,0x06,0x00],
    '=': [0x00,0x00,0x7E,0x00,0x7E,0x00,0x00,0x00],
    '>': [0x60,0x30,0x18,0x0C,0x18,0x30,0x60,0x00],
    '?': [0x3C,0x66,0x0C,0x18,0x18,0x00,0x18,0x00],
    '@': [0x3C,0x66,0x6E,0x6A,0x6E,0x60,0x3C,0x00],
    'A': [0x18,0x3C,0x66,0x66,0x7E,0x66,0x66,0x00],
    'B': [0x7C,0x66,0x66,0x7C,0x66,0x66,0x7C,0x00],
    'C': [0x3C,0x66,0x60,0x60,0x60,0x66,0x3C,0x00],
    'D': [0x78,0x6C,0x66,0x66,0x66,0x6C,0x78,0x00],
    'E': [0x7E,0x60,0x60,0x78,0x60,0x60,0x7E,0x00],
    'F': [0x7E,0x60,0x60,0x78,0x60,0x60,0x60,0x00],
    'G': [0x3C,0x66,0x60,0x6E,0x66,0x66,0x3E,0x00],
    'H': [0x66,0x66,0x66,0x7E,0x66,0x66,0x66,0x00],
    'I': [0x3C,0x18,0x18,0x18,0x18,0x18,0x3C,0x00],
    'J': [0x1E,0x0C,0x0C,0x0C,0x6C,0x6C,0x38,0x00],
    'K': [0x66,0x6C,0x78,0x70,0x78,0x6C,0x66,0x00],
    'L': [0x60,0x60,0x60,0x60,0x60,0x60,0x7E,0x00],
    'M': [0x63,0x77,0x7F,0x6B,0x63,0x63,0x63,0x00],
    'N': [0x66,0x76,0x7E,0x7E,0x6E,0x66,0x66,0x00],
    'O': [0x3C,0x66,0x66,0x66,0x66,0x66,0x3C,0x00],
    'P': [0x7C,0x66,0x66,0x7C,0x60,0x60,0x60,0x00],
    'Q': [0x3C,0x66,0x66,0x66,0x6A,0x6C,0x36,0x00],
    'R': [0x7C,0x66,0x66,0x7C,0x6C,0x66,0x66,0x00],
    'S': [0x3C,0x66,0x60,0x3C,0x06,0x66,0x3C,0x00],
    'T': [0x7E,0x18,0x18,0x18,0x18,0x18,0x18,0x00],
    'U': [0x66,0x66,0x66,0x66,0x66,0x66,0x3C,0x00],
    'V': [0x66,0x66,0x66,0x66,0x66,0x3C,0x18,0x00],
    'W': [0x63,0x63,0x63,0x6B,0x7F,0x77,0x63,0x00],
    'X': [0x66,0x66,0x3C,0x18,0x3C,0x66,0x66,0x00],
    'Y': [0x66,0x66,0x66,0x3C,0x18,0x18,0x18,0x00],
    'Z': [0x7E,0x06,0x0C,0x18,0x30,0x60,0x7E,0x00],
    '[': [0x3C,0x30,0x30,0x30,0x30,0x30,0x3C,0x00],
    '\\':[0x40,0x20,0x10,0x08,0x04,0x02,0x00,0x00],
    ']': [0x3C,0x0C,0x0C,0x0C,0x0C,0x0C,0x3C,0x00],
    '^': [0x18,0x3C,0x66,0x00,0x00,0x00,0x00,0x00],
    '_': [0x00,0x00,0x00,0x00,0x00,0x00,0x7E,0x00],
    '`': [0x30,0x18,0x0C,0x00,0x00,0x00,0x00,0x00],
    'a': [0x00,0x00,0x3C,0x06,0x3E,0x66,0x3E,0x00],
    'b': [0x60,0x60,0x7C,0x66,0x66,0x66,0x7C,0x00],
    'c': [0x00,0x00,0x3C,0x60,0x60,0x60,0x3C,0x00],
    'd': [0x06,0x06,0x3E,0x66,0x66,0x66,0x3E,0x00],
    'e': [0x00,0x00,0x3C,0x66,0x7E,0x60,0x3C,0x00],
    'f': [0x1C,0x30,0x7C,0x30,0x30,0x30,0x30,0x00],
    'g': [0x00,0x00,0x3E,0x66,0x66,0x3E,0x06,0x3C],
    'h': [0x60,0x60,0x7C,0x66,0x66,0x66,0x66,0x00],
    'i': [0x18,0x00,0x38,0x18,0x18,0x18,0x3C,0x00],
    'j': [0x0C,0x00,0x1C,0x0C,0x0C,0x0C,0x6C,0x38],
    'k': [0x60,0x60,0x66,0x6C,0x78,0x6C,0x66,0x00],
    'l': [0x38,0x18,0x18,0x18,0x18,0x18,0x3C,0x00],
    'm': [0x00,0x00,0x66,0x7F,0x6B,0x63,0x63,0x00],
    'n': [0x00,0x00,0x7C,0x66,0x66,0x66,0x66,0x00],
    'o': [0x00,0x00,0x3C,0x66,0x66,0x66,0x3C,0x00],
    'p': [0x00,0x00,0x7C,0x66,0x66,0x7C,0x60,0x60],
    'q': [0x00,0x00,0x3E,0x66,0x66,0x3E,0x06,0x06],
    'r': [0x00,0x00,0x6E,0x70,0x60,0x60,0x60,0x00],
    's': [0x00,0x00,0x3E,0x60,0x3C,0x06,0x7C,0x00],
    't': [0x30,0x30,0x7C,0x30,0x30,0x30,0x1C,0x00],
    'u': [0x00,0x00,0x66,0x66,0x66,0x66,0x3E,0x00],
    'v': [0x00,0x00,0x66,0x66,0x66,0x3C,0x18,0x00],
    'w': [0x00,0x00,0x63,0x63,0x6B,0x7F,0x36,0x00],
    'x': [0x00,0x00,0x66,0x3C,0x18,0x3C,0x66,0x00],
    'y': [0x00,0x00,0x66,0x66,0x66,0x3E,0x06,0x3C],
    'z': [0x00,0x00,0x7E,0x0C,0x18,0x30,0x7E,0x00],
    '{': [0x0E,0x18,0x18,0x70,0x18,0x18,0x0E,0x00],
    '|': [0x18,0x18,0x18,0x18,0x18,0x18,0x18,0x00],
    '}': [0x70,0x18,0x18,0x0E,0x18,0x18,0x70,0x00],
    '~': [0x32,0x4C,0x00,0x00,0x00,0x00,0x00,0x00],
}


def generate_font_ia4():
    """Generate 128x48 IA4 texture (16x6 grid of 8x8 glyphs for ASCII 0x20..0x7F)."""
    W, H = 128, 48
    pixels = [0] * (W * H)  # 4-bit IA4 nibble: IIIA (0xF = opaque white, 0x0 = transparent)
    for code in range(0x20, 0x80):
        idx = code - 0x20
        gx = (idx % 16) * 8
        gy = (idx // 16) * 8
        rows = FONT_8X8.get(chr(code), FONT_8X8[' '])
        for ry in range(8):
            bits = rows[ry]
            for rx in range(8):
                if bits & (0x80 >> rx):
                    pixels[(gy + ry) * W + (gx + rx)] = 0xF
    # Pack 2 IA4 pixels per byte (high nibble = even x, low nibble = odd x)
    packed = []
    for i in range(0, len(pixels), 2):
        packed.append((pixels[i] << 4) | pixels[i + 1])
    return packed


# ---------------------------------------------------------------------------
# F3DEX2 Low-Poly Mesh Builder (outputs pre-batched <=32-vert Vtx + Gfx DLs)
# ---------------------------------------------------------------------------
class MeshBuilder:
    def __init__(self):
        self.tris = []  # list of (v0, v1, v2) where v = (sx, sy, sz, u, v, nx, ny, nz)

    def _pack_vtx(self, p, uv, n):
        sx = int(round(p[0] * WORLD_SCALE))
        sy = int(round(p[1] * WORLD_SCALE))
        sz = int(round(p[2] * WORLD_SCALE))
        # S10.5 fixed-point texels for 32x32 texture
        tu = int(round(uv[0] * 32.0 * 32.0))
        tv = int(round(uv[1] * 32.0 * 32.0))
        nx = max(-127, min(127, int(round(n[0] * 127.0))))
        ny = max(-127, min(127, int(round(n[1] * 127.0))))
        nz = max(-127, min(127, int(round(n[2] * 127.0))))
        return (sx, sy, sz, tu, tv, nx, ny, nz)

    def add_tri(self, p0, p1, p2, uv0, uv1, uv2):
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
        n = (nx, ny, nz)
        self.tris.append((
            self._pack_vtx(p0, uv0, n),
            self._pack_vtx(p1, uv1, n),
            self._pack_vtx(p2, uv2, n),
        ))

    def add_quad(self, p0, p1, p2, p3, u0, v0, u1, v1):
        self.add_tri(p0, p1, p2, (u0, v0), (u1, v0), (u1, v1))
        self.add_tri(p0, p2, p3, (u0, v0), (u1, v1), (u0, v1))

    def add_box(self, cx, cy, cz, sx, sy, sz, uv_map=None):
        hx, hy, hz = sx * 0.5, sy * 0.5, sz * 0.5
        x0, x1 = cx - hx, cx + hx
        y0, y1 = cy - hy, cy + hy
        z0, z1 = cz - hz, cz + hz
        default = (0.05, 0.05, 0.95, 0.45)
        m = uv_map or {}
        u = lambda k: m.get(k, m.get("all", default))

        a, b, c, d = u("front")
        self.add_quad((x0, y1, z1), (x0, y0, z1), (x1, y0, z1), (x1, y1, z1), a, b, c, d)
        a, b, c, d = u("back")
        self.add_quad((x1, y1, z0), (x1, y0, z0), (x0, y0, z0), (x0, y1, z0), a, b, c, d)
        a, b, c, d = u("left")
        self.add_quad((x0, y1, z0), (x0, y0, z0), (x0, y0, z1), (x0, y1, z1), a, b, c, d)
        a, b, c, d = u("right")
        self.add_quad((x1, y1, z1), (x1, y0, z1), (x1, y0, z0), (x1, y1, z0), a, b, c, d)
        a, b, c, d = u("top")
        self.add_quad((x0, y1, z0), (x0, y1, z1), (x1, y1, z1), (x1, y1, z0), a, b, c, d)
        a, b, c, d = u("bottom")
        self.add_quad((x0, y0, z1), (x0, y0, z0), (x1, y0, z0), (x1, y0, z1), a, b, c, d)

    def add_cone(self, cx, y0, cz, r_bot, r_top, height, sides, uv_rect):
        u0, v0, u1, v1 = uv_rect
        y1 = y0 + height
        for i in range(sides):
            a0 = 2.0 * math.pi * i / sides
            a1 = 2.0 * math.pi * (i + 1) / sides
            p0 = (cx + math.cos(a0) * r_bot, y0, cz + math.sin(a0) * r_bot)
            p1 = (cx + math.cos(a1) * r_bot, y0, cz + math.sin(a1) * r_bot)
            p2 = (cx + math.cos(a1) * r_top, y1, cz + math.sin(a1) * r_top)
            p3 = (cx + math.cos(a0) * r_top, y1, cz + math.sin(a0) * r_top)
            if r_top > 1e-4:
                self.add_quad(p1, p0, p3, p2, u0, v1, u1, v0)
            else:
                self.add_tri(p1, p0, p2, (u0, v1), (u1, v1), (0.5 * (u0 + u1), v0))

    def build_batches(self, max_verts=32):
        """Pack triangles into F3DEX2 batches of <= 32 unique vertices each."""
        batches = []  # list of (verts_list, tris_idx_list)
        cur_verts = []
        cur_map = {}
        cur_tris = []

        for v0, v1, v2 in self.tris:
            needed = 0
            for v in (v0, v1, v2):
                if v not in cur_map:
                    needed += 1
            if len(cur_verts) + needed > max_verts and cur_tris:
                batches.append((cur_verts, cur_tris))
                cur_verts = []
                cur_map = {}
                cur_tris = []
            idxs = []
            for v in (v0, v1, v2):
                if v not in cur_map:
                    cur_map[v] = len(cur_verts)
                    cur_verts.append(v)
                idxs.append(cur_map[v])
            cur_tris.append(tuple(idxs))

        if cur_tris:
            batches.append((cur_verts, cur_tris))
        return batches


def generate_models():
    models = {}

    # 1. Tractor truck cab
    m = MeshBuilder()
    cab_uv = {"all": (0.05, 0.05, 0.95, 0.45)}
    glass_uv = {"all": (0.05, 0.54, 0.45, 0.72)}
    grille_uv = {"all": (0.55, 0.54, 0.95, 0.72)}
    wheel_uv = {"all": (0.05, 0.78, 0.45, 0.96)}
    head_uv = {"all": (0.54, 0.78, 0.72, 0.96)}
    tail_uv = {"all": (0.78, 0.78, 0.96, 0.96)}

    m.add_box(0.0, 0.65, -0.3, 1.9, 0.45, 5.4, wheel_uv)
    m.add_box(0.0, 2.05, 1.05, 2.35, 2.35, 2.55, {"all": cab_uv["all"], "front": grille_uv["all"]})
    m.add_box(0.0, 2.48, 2.35, 2.15, 0.82, 0.08, glass_uv)
    m.add_box(-1.19, 2.48, 1.35, 0.05, 0.72, 1.45, glass_uv)
    m.add_box(1.19, 2.48, 1.35, 0.05, 0.72, 1.45, glass_uv)
    m.add_box(0.0, 3.38, 0.55, 2.1, 0.38, 1.5, cab_uv)
    m.add_box(0.0, 0.78, 2.36, 2.38, 0.44, 0.25, wheel_uv)
    m.add_box(-0.82, 0.82, 2.50, 0.42, 0.22, 0.06, head_uv)
    m.add_box(0.82, 0.82, 2.50, 0.42, 0.22, 0.06, head_uv)
    m.add_box(-0.78, 0.68, -3.02, 0.36, 0.18, 0.06, tail_uv)
    m.add_box(0.78, 0.68, -3.02, 0.36, 0.18, 0.06, tail_uv)
    for wz in (1.35, -1.25, -2.35):
        for wx in (-1.12, 1.12):
            m.add_box(wx, 0.50, wz, 0.36, 0.98, 0.98, wheel_uv)
    models["tractor"] = ("truck_cab", m)

    # 2. Semi-trailer
    m = MeshBuilder()
    body_uv = {"all": (0.04, 0.04, 0.96, 0.66)}
    frame_uv = {"all": (0.04, 0.70, 0.96, 0.82)}
    t_wheel = {"all": (0.04, 0.86, 0.65, 0.98)}
    t_tail = {"all": (0.78, 0.86, 0.96, 0.98)}
    m.add_box(0.0, 2.45, -5.0, 2.46, 2.65, 10.6, body_uv)
    m.add_box(0.0, 0.95, -5.6, 2.1, 0.36, 9.0, frame_uv)
    m.add_box(-0.92, 1.05, -10.33, 0.40, 0.20, 0.06, t_tail)
    m.add_box(0.92, 1.05, -10.33, 0.40, 0.20, 0.06, t_tail)
    for wz in (-7.6, -8.8):
        for wx in (-1.14, 1.14):
            m.add_box(wx, 0.48, wz, 0.36, 0.96, 0.96, t_wheel)
    models["trailer"] = ("trailer", m)

    # 3. Northern Pine Tree
    m = MeshBuilder()
    bark_uv = (0.1, 0.78, 0.9, 0.96)
    leaf_uv = (0.05, 0.05, 0.95, 0.70)
    m.add_cone(0.0, 0.0, 0.0, 0.42, 0.30, 2.6, 4, bark_uv)
    m.add_cone(0.0, 2.0, 0.0, 2.6, 0.65, 3.6, 5, leaf_uv)
    m.add_cone(0.0, 4.7, 0.0, 2.05, 0.40, 3.2, 5, leaf_uv)
    m.add_cone(0.0, 7.2, 0.0, 1.35, 0.0, 3.1, 5, leaf_uv)
    models["pine_tree"] = ("pine_tree", m)

    # 4. Granite Rock
    m = MeshBuilder()
    m.add_cone(0.0, 0.0, 0.0, 1.8, 1.2, 1.1, 5, (0.05, 0.35, 0.95, 0.95))
    m.add_cone(0.0, 1.1, 0.0, 1.2, 0.2, 0.65, 5, (0.05, 0.05, 0.95, 0.35))
    models["rock"] = ("rock", m)

    # 5. Roadside Gas Station Canopy + Pylon
    m = MeshBuilder()
    fascia_uv = {"all": (0.05, 0.04, 0.95, 0.28)}
    pillar_uv = {"all": (0.05, 0.34, 0.95, 0.64)}
    pump_uv = {"all": (0.05, 0.72, 0.95, 0.96)}
    m.add_box(0.0, 5.2, 0.0, 6.2, 1.1, 14.0, fascia_uv)
    m.add_box(1.8, 2.4, -3.5, 0.7, 4.8, 0.7, pillar_uv)
    m.add_box(1.8, 2.4, 3.5, 0.7, 4.8, 0.7, pillar_uv)
    m.add_box(1.6, 1.0, -1.2, 0.85, 2.0, 1.1, pump_uv)
    m.add_box(1.6, 1.0, 1.2, 0.85, 2.0, 1.1, pump_uv)
    m.add_box(2.5, 4.8, -8.5, 0.5, 9.6, 0.5, pillar_uv)
    m.add_box(2.5, 8.8, -8.5, 2.6, 2.4, 0.7, fascia_uv)
    models["gas_station"] = ("gas_station", m)

    # 6. Highway Service Sign
    m = MeshBuilder()
    m.add_box(0.0, 1.5, 0.0, 0.22, 3.0, 0.22, {"all": (0.1, 0.78, 0.9, 0.96)})
    m.add_box(0.0, 3.2, 0.0, 1.8, 1.8, 0.16, {"all": (0.02, 0.02, 0.98, 0.72)})
    models["sign_gas"] = ("sign_gas", m)

    # 7. Delivery Depot Arch
    m = MeshBuilder()
    green_uv = {"all": (0.05, 0.04, 0.95, 0.28)}
    hazard_uv = {"all": (0.05, 0.34, 0.95, 0.60)}
    steel_uv = {"all": (0.05, 0.66, 0.95, 0.96)}
    m.add_box(-6.6, 3.6, 0.0, 1.1, 7.2, 1.3, steel_uv)
    m.add_box(6.6, 3.6, 0.0, 1.1, 7.2, 1.3, steel_uv)
    m.add_box(0.0, 6.6, 0.0, 14.4, 1.35, 1.5, hazard_uv)
    m.add_box(0.0, 7.6, 0.0, 12.0, 0.75, 1.1, green_uv)
    models["depot_arch"] = ("depot_arch", m)

    # 8. Traffic Car
    m = MeshBuilder()
    c_body = {"all": (0.05, 0.05, 0.95, 0.45)}
    c_glass = {"all": (0.05, 0.54, 0.95, 0.72)}
    c_wheel = {"all": (0.05, 0.78, 0.45, 0.96)}
    c_head = {"all": (0.54, 0.78, 0.72, 0.96)}
    c_tail = {"all": (0.78, 0.78, 0.96, 0.96)}
    m.add_box(0.0, 0.68, 0.0, 1.82, 0.72, 4.2, c_body)
    m.add_box(0.0, 1.28, -0.15, 1.56, 0.58, 2.0, c_glass)
    m.add_box(-0.62, 0.72, 2.12, 0.34, 0.18, 0.05, c_head)
    m.add_box(0.62, 0.72, 2.12, 0.34, 0.18, 0.05, c_head)
    m.add_box(-0.62, 0.72, -2.12, 0.34, 0.18, 0.05, c_tail)
    m.add_box(0.62, 0.72, -2.12, 0.34, 0.18, 0.05, c_tail)
    for wz in (1.25, -1.25):
        for wx in (-0.88, 0.88):
            m.add_box(wx, 0.34, wz, 0.24, 0.66, 0.66, c_wheel)
    models["traffic_car"] = ("traffic_car", m)

    # 9. Northern Silver Birch (white trunk + rounded golden-olive foliage crown)
    m = MeshBuilder()
    b_bark = (0.08, 0.72, 0.92, 0.96)
    b_leaf = (0.05, 0.05, 0.95, 0.64)
    m.add_cone(0.0, 0.0, 0.0, 0.30, 0.18, 4.4, 4, b_bark)
    # Rounded lower + upper crown (distinct from conical pine silhouette)
    m.add_cone(0.0, 3.2, 0.0, 1.5, 2.35, 1.8, 6, b_leaf)
    m.add_cone(0.0, 5.0, 0.0, 2.35, 1.65, 1.9, 6, b_leaf)
    m.add_cone(0.0, 6.9, 0.0, 1.65, 0.35, 1.3, 6, b_leaf)
    models["birch_tree"] = ("birch_tree", m)

    # 10. Low Roadside Shrub / Heather Bush
    m = MeshBuilder()
    sh_uv = (0.05, 0.05, 0.95, 0.95)
    m.add_cone(0.0,  0.0, 0.0,  1.25, 0.85, 0.75, 5, sh_uv)
    m.add_cone(0.0,  0.75, 0.0, 0.85, 0.15, 0.55, 5, sh_uv)
    m.add_cone(0.75, 0.0, 0.45, 0.90, 0.20, 0.85, 5, sh_uv)
    models["bush"] = ("bush", m)

    # 11. Northern Timber Cabin (with warm lit windows & pitched roof)
    m = MeshBuilder()
    c_roof  = {"all": (0.05, 0.04, 0.95, 0.28)}
    c_log   = {"all": (0.04, 0.35, 0.50, 0.65)}
    c_win   = {"all": (0.60, 0.35, 0.95, 0.65)}
    c_stone = {"all": (0.05, 0.72, 0.95, 0.96)}
    # Foundation + log walls
    m.add_box(0.0, 0.35, 0.0, 5.8, 0.70, 4.6, c_stone)
    m.add_box(0.0, 2.10, 0.0, 5.6, 2.80, 4.4, c_log)
    # Warm lit windows on front (+Z) and sides
    m.add_box(-1.3, 2.15, 2.24, 1.15, 1.05, 0.08, c_win)
    m.add_box( 1.3, 2.15, 2.24, 1.15, 1.05, 0.08, c_win)
    m.add_box( 2.84, 2.15, 0.0, 0.08, 1.05, 1.15, c_win)
    m.add_box(-2.84, 2.15, 0.0, 0.08, 1.05, 1.15, c_win)
    # Stepped pitched roof + chimney
    m.add_box(0.0, 3.85, 0.0, 6.4, 0.75, 5.2, c_roof)
    m.add_box(0.0, 4.55, 0.0, 5.4, 0.70, 3.6, c_roof)
    m.add_box(0.0, 5.15, 0.0, 4.8, 0.55, 2.0, c_roof)
    m.add_box(1.6, 5.30, -0.6, 0.75, 1.60, 0.75, c_stone)
    models["cabin"] = ("cabin", m)

    # 12. Wooden Utility Pole
    m = MeshBuilder()
    p_wood = {"all": (0.08, 0.08, 0.92, 0.58)}
    p_ins  = {"all": (0.08, 0.68, 0.92, 0.94)}
    m.add_box(0.0, 4.1, 0.0, 0.26, 8.2, 0.26, p_wood)
    m.add_box(0.0, 7.5, 0.0, 2.10, 0.20, 0.20, p_wood)
    m.add_box(-0.85, 7.72, 0.0, 0.16, 0.24, 0.16, p_ins)
    m.add_box( 0.85, 7.72, 0.0, 0.16, 0.24, 0.16, p_ins)
    models["pole"] = ("pole", m)

    # 13. Multi-level Concrete Highway Overpass / Interchange (ETS2 landmark!)
    m = MeshBuilder()
    o_sign = {"all": (0.04, 0.04, 0.96, 0.34)}
    o_conc = {"all": (0.04, 0.40, 0.96, 0.72)}
    o_deck = {"all": (0.04, 0.78, 0.96, 0.96)}
    # Elevated bridge deck spanning across highway (6.4m clearance underneath!)
    m.add_box(0.0, 6.9, 0.0, 52.0, 1.25, 9.6, o_conc)
    # Bridge top roadway dark strip + parapets on both sides
    m.add_box(0.0, 7.60, 0.0, 52.0, 0.18, 7.8, o_deck)
    m.add_box(0.0, 8.15, -4.4, 52.0, 1.15, 0.55, o_conc)
    m.add_box(0.0, 8.15,  4.4, 52.0, 1.15, 0.55, o_conc)
    # Sturdy concrete piers outside roadway & on outer embankment
    for px in (-8.2, 9.8, -19.0, 20.5):
        m.add_box(px, 3.2, -2.4, 1.45, 6.4, 1.45, o_conc)
        m.add_box(px, 3.2,  2.4, 1.45, 6.4, 1.45, o_conc)
    # Large blue European motorway sign mounted to the facing bridge face (-Z faces approaching traffic!)
    m.add_box(0.0, 7.05, -4.95, 7.8, 1.75, 0.18, o_sign)
    models["overpass"] = ("overpass", m)

    # 14. Crossroad Intersection with Transverse Road + Traffic Lights
    m = MeshBuilder()
    i_road  = {"all": (0.04, 0.04, 0.96, 0.46)}
    i_pole  = {"all": (0.06, 0.54, 0.44, 0.72)}
    i_box   = {"all": (0.56, 0.54, 0.94, 0.72)}
    i_green = {"all": (0.06, 0.78, 0.30, 0.96)}
    i_red   = {"all": (0.70, 0.78, 0.94, 0.96)}
    # Transverse cross-road slab raised 0.08m above main highway for clean Z-sorting
    m.add_box(0.0, 0.05, 0.0, 48.0, 0.08, 9.2, i_road)
    # Traffic light mast arms on both sides of the intersection
    for sx in (-6.4, 6.4):
        m.add_box(sx, 2.8,  5.6, 0.24, 5.6, 0.24, i_pole)
        arm_x = sx * 0.55
        m.add_box(arm_x, 5.45, 5.6, 5.2, 0.20, 0.20, i_pole)
        # Signal head facing approaching traffic (-Z) with bright green lens
        sig_x = sx * 0.38
        m.add_box(sig_x, 5.15, 5.55, 0.55, 1.25, 0.42, i_box)
        m.add_box(sig_x, 4.82, 5.30, 0.34, 0.34, 0.08, i_green)
        # Side signal box showing red to cross-traffic
        m.add_box(sx, 3.85, 5.35, 0.42, 1.05, 0.48, i_box)
        m.add_box(sx + (0.24 if sx > 0 else -0.24), 4.10, 5.35, 0.08, 0.32, 0.32, i_red)
    models["intersection"] = ("intersection", m)

    # 15. European Overhead Highway Direction Gantry
    m = MeshBuilder()
    g_blue  = {"all": (0.04, 0.04, 0.96, 0.40)}
    g_green = {"all": (0.04, 0.48, 0.96, 0.66)}
    g_steel = {"all": (0.06, 0.74, 0.94, 0.96)}
    m.add_box(-6.6, 3.4, 0.0, 0.55, 6.8, 0.55, g_steel)
    m.add_box( 6.6, 3.4, 0.0, 0.55, 6.8, 0.55, g_steel)
    m.add_box( 0.0, 6.45, 0.0, 13.8, 0.55, 0.55, g_steel)
    # Two overhead destination boards facing oncoming driver (-Z)
    m.add_box(-2.5, 6.35, -0.38, 4.2, 1.55, 0.14, g_blue)
    m.add_box( 2.6, 6.35, -0.38, 4.0, 1.35, 0.14, g_green)
    models["gantry"] = ("gantry", m)

    # 16. Steel Highway Guardrail (19m section along outer edge of sharper bends)
    m = MeshBuilder()
    gr_beam = {"all": (0.04, 0.04, 0.96, 0.46)}
    gr_post = {"all": (0.06, 0.56, 0.94, 0.94)}
    m.add_box(0.0, 0.72, 0.0, 0.22, 0.40, 19.6, gr_beam)
    for pz in (-7.5, -2.5, 2.5, 7.5):
        m.add_box(0.0, 0.42, pz, 0.16, 0.84, 0.16, gr_post)
    models["guardrail"] = ("guardrail", m)

    # 17. Nordic Red Farmhouse Barn
    m = MeshBuilder()
    bn_roof = {"all": (0.04, 0.04, 0.96, 0.28)}
    bn_wall = {"all": (0.04, 0.34, 0.96, 0.72)}
    bn_door = {"all": (0.04, 0.76, 0.96, 0.96)}
    m.add_box(0.0, 2.4, 0.0, 7.6, 4.8, 10.2, bn_wall)
    m.add_box(0.0, 1.9, 5.16, 3.6, 3.8, 0.10, bn_door)
    m.add_box(0.0, 5.2, 0.0, 8.4, 1.0, 10.8, bn_roof)
    m.add_box(0.0, 6.1, 0.0, 6.4, 1.0, 10.6, bn_roof)
    m.add_box(0.0, 6.9, 0.0, 3.8, 0.8, 10.4, bn_roof)
    models["barn"] = ("barn", m)

    # 18. AI Commercial Delivery Van (length 5.2m, width 2.0m)
    m = MeshBuilder()
    v_body  = {"all": (0.05, 0.05, 0.95, 0.46)}
    v_glass = {"all": (0.05, 0.54, 0.95, 0.72)}
    v_wheel = {"all": (0.05, 0.78, 0.45, 0.96)}
    v_head  = {"all": (0.54, 0.78, 0.72, 0.96)}
    v_tail  = {"all": (0.78, 0.78, 0.96, 0.96)}
    m.add_box(0.0, 1.25, -0.35, 2.02, 1.85, 4.4, v_body)
    m.add_box(0.0, 0.95,  2.15, 1.96, 1.15, 0.85, v_body)
    m.add_box(0.0, 1.62,  1.88, 1.84, 0.65, 0.10, v_glass)
    m.add_box(-0.72, 0.76,  2.60, 0.36, 0.20, 0.06, v_head)
    m.add_box( 0.72, 0.76,  2.60, 0.36, 0.20, 0.06, v_head)
    m.add_box(-0.74, 0.85, -2.58, 0.34, 0.32, 0.06, v_tail)
    m.add_box( 0.74, 0.85, -2.58, 0.34, 0.32, 0.06, v_tail)
    for wz in (1.55, -1.55):
        for wx in (-0.98, 0.98):
            m.add_box(wx, 0.38, wz, 0.28, 0.74, 0.74, v_wheel)
    models["traffic_van"] = ("traffic_van", m)

    # 19. AI Rigid Cargo Truck (length 8.2m, red cab + navy tarp box)
    m = MeshBuilder()
    k_cab   = {"all": (0.05, 0.04, 0.95, 0.28)}
    k_box   = {"all": (0.05, 0.34, 0.95, 0.60)}
    k_glass = {"all": (0.05, 0.66, 0.95, 0.78)}
    k_wheel = {"all": (0.05, 0.84, 0.45, 0.97)}
    k_head  = {"all": (0.54, 0.84, 0.72, 0.97)}
    k_tail  = {"all": (0.78, 0.84, 0.96, 0.97)}
    # Chassis + cab + freight box
    m.add_box(0.0, 0.65, -0.2, 2.0, 0.42, 7.8, k_wheel)
    m.add_box(0.0, 1.90,  2.75, 2.30, 2.15, 2.15, k_cab)
    m.add_box(0.0, 2.25,  3.85, 2.05, 0.78, 0.08, k_glass)
    m.add_box(0.0, 2.35, -1.15, 2.42, 2.65, 5.45, k_box)
    m.add_box(-0.82, 0.80,  3.86, 0.40, 0.22, 0.06, k_head)
    m.add_box( 0.82, 0.80,  3.86, 0.40, 0.22, 0.06, k_head)
    m.add_box(-0.88, 0.92, -3.92, 0.40, 0.22, 0.06, k_tail)
    m.add_box( 0.88, 0.92, -3.92, 0.40, 0.22, 0.06, k_tail)
    for wz in (2.85, -1.65, -2.85):
        for wx in (-1.10, 1.10):
            m.add_box(wx, 0.46, wz, 0.34, 0.92, 0.92, k_wheel)
    models["traffic_truck"] = ("traffic_truck", m)

    # 20. Concrete Bridge Pier (unit height 1.0m on Y -> scaled to exact clearance in scene.c)
    m = MeshBuilder()
    bp_conc = {"all": (0.04, 0.22, 0.96, 0.66)}
    bp_dark = {"all": (0.04, 0.72, 0.96, 0.96)}
    m.add_box(0.0, 0.50, 0.0, 1.35, 1.00, 1.35, bp_conc)
    m.add_box(0.0, 0.93, 0.0, 2.20, 0.14, 1.65, bp_dark)
    m.add_box(0.0, 0.06, 0.0, 1.85, 0.12, 1.85, bp_dark)
    models["bridge_pier"] = ("road_bridge", m)

    # 21. Wide T-Junction / Sharp Curve Chevron Barricade Board
    m = MeshBuilder()
    ch_face = {"all": (0.02, 0.02, 0.98, 0.46)}
    ch_post = {"all": (0.08, 0.84, 0.92, 0.98)}
    m.add_box(0.0, 1.75, 0.0, 9.0, 1.45, 0.22, ch_face)
    for px in (-3.6, 0.0, 3.6):
        m.add_box(px, 0.95, 0.0, 0.22, 1.9, 0.22, ch_post)
    models["chevron_wall"] = ("sign_turn", m)

    # 22. Roadside Advance Turn / Exit Directional Sign
    m = MeshBuilder()
    st_blue = {"all": (0.02, 0.52, 0.98, 0.78)}
    st_chev = {"all": (0.02, 0.02, 0.98, 0.46)}
    st_post = {"all": (0.08, 0.84, 0.92, 0.98)}
    m.add_box(-0.9, 1.6, 0.0, 0.20, 3.2, 0.20, st_post)
    m.add_box( 0.9, 1.6, 0.0, 0.20, 3.2, 0.20, st_post)
    m.add_box( 0.0, 3.3, 0.0, 2.8, 1.5, 0.18, st_blue)
    m.add_box( 0.0, 4.3, 0.0, 2.8, 0.55, 0.18, st_chev)
    models["sign_turn"] = ("sign_turn", m)

    # 23. Standalone Intersection Traffic Light Mast Arm (placed at roadside corners)
    m = MeshBuilder()
    tl_pole  = {"all": (0.06, 0.54, 0.44, 0.72)}
    tl_box   = {"all": (0.56, 0.54, 0.94, 0.72)}
    tl_green = {"all": (0.06, 0.78, 0.30, 0.96)}
    tl_amber = {"all": (0.36, 0.78, 0.62, 0.96)}
    tl_red   = {"all": (0.70, 0.78, 0.94, 0.96)}
    m.add_box(0.0, 3.0, 0.0, 0.28, 6.0, 0.28, tl_pole)
    m.add_box(2.4, 5.8, 0.0, 4.8, 0.22, 0.22, tl_pole)
    # Signal head facing approaching traffic (-Z)
    m.add_box(3.4, 5.35, -0.05, 0.56, 1.30, 0.42, tl_box)
    m.add_box(3.4, 5.02, -0.30, 0.34, 0.34, 0.08, tl_green)
    m.add_box(3.4, 5.62, -0.30, 0.30, 0.26, 0.08, tl_amber)
    # Secondary pole-mounted signal head
    m.add_box(0.0, 3.7, -0.25, 0.44, 1.05, 0.44, tl_box)
    m.add_box(0.0, 3.95, -0.50, 0.30, 0.30, 0.08, tl_red)
    models["traffic_light"] = ("intersection", m)

    return models


# ---------------------------------------------------------------------------
# Procedural 11025 Hz 8-bit Signed PCM SFX (mixed to 22050 Hz 16-bit on CPU)
# ---------------------------------------------------------------------------
def quant_s8(samples):
    return [max(-127, min(127, int(round(s * 127.0)))) for s in samples]


def generate_sfx():
    sr = 11025
    sfx = {}

    # 1. Seamless low-RPM diesel engine loop (1.0s)
    eng = []
    for i in range(sr):
        t = i / sr
        pulse = 0.85 + 0.15 * math.sin(2.0 * math.pi * 12.0 * t)
        s = (
            0.38 * math.sin(2.0 * math.pi * 46.0 * t)
            + 0.24 * math.sin(2.0 * math.pi * 92.0 * t + 0.4)
            + 0.14 * math.sin(2.0 * math.pi * 138.0 * t + 1.1)
            + 0.06 * math.sin(2.0 * math.pi * 184.0 * t)
        ) * pulse * 0.65
        eng.append(s)
    sfx["engine_loop"] = quant_s8(eng)

    # 2. Dual-tone air horn (0.70s)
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
        ) * env * 0.60
        horn.append(s)
    sfx["horn"] = quant_s8(horn)

    # 3. Soft UI click (0.05s)
    n = int(sr * 0.05)
    click = []
    for i in range(n):
        t = i / sr
        env = math.exp(-t * 75.0)
        s = (0.6 * math.sin(2.0 * math.pi * 620.0 * t) + 0.4 * math.sin(2.0 * math.pi * 930.0 * t)) * env * 0.65
        click.append(s)
    sfx["ui_click"] = quant_s8(click)

    # 4. Refuel gentle pulse (0.30s)
    n = int(sr * 0.30)
    refuel = []
    for i in range(n):
        t = i / sr
        env = math.sin(math.pi * t / 0.30)
        freq = 320.0 + 140.0 * (t / 0.30)
        refuel.append(math.sin(2.0 * math.pi * freq * t) * env * 0.45)
    sfx["refuel"] = quant_s8(refuel)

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
        done.append(s * 0.45)
    sfx["job_done"] = quant_s8(done)

    # 6. Soft bump thud (0.18s)
    n = int(sr * 0.18)
    bump = []
    for i in range(n):
        t = i / sr
        env = math.exp(-t * 24.0)
        freq = 110.0 - 55.0 * (t / 0.18)
        bump.append(math.sin(2.0 * math.pi * freq * t) * env * 0.75)
    sfx["bump"] = quant_s8(bump)

    return sfx


def write_c_assets(textures, font_ia4, models, sfx):
    os.makedirs(BUILD_DIR, exist_ok=True)
    h_path = os.path.join(BUILD_DIR, "gen_assets.h")
    c_path = os.path.join(BUILD_DIR, "gen_assets.c")

    # Header
    h = []
    h.append("#ifndef TRUCKSIM_GEN_ASSETS_H")
    h.append("#define TRUCKSIM_GEN_ASSETS_H")
    h.append("")
    h.append("#include <ultra64.h>")
    h.append("#include <stdint.h>")
    h.append("")
    h.append("#define SFX_SRC_RATE 11025")
    h.append("")
    h.append("/* 32x32 RGBA5551 textures */")
    for name in textures:
        h.append(f"extern const u16 tex_{name}[32 * 32];")
    h.append("")
    h.append("/* 128x48 IA4 8x8 ASCII font atlas (0x20..0x7F, 16x6 grid) */")
    h.append(f"extern const u8 tex_font_ia4[{len(font_ia4)}];")
    h.append("")
    h.append("/* Pre-batched F3DEX2 model mesh (<=32 verts per batch, safe for OS_K0_TO_PHYSICAL) */")
    h.append("typedef struct {")
    h.append("    u16 vtx_offset;")
    h.append("    u16 vtx_count;")
    h.append("    u16 idx_offset;")
    h.append("    u16 tri_count;")
    h.append("} ModelBatch;")
    h.append("")
    h.append("typedef struct {")
    h.append("    const u16        *tex;")
    h.append("    const Vtx        *verts;")
    h.append("    const u8         *indices; /* 3 bytes per triangle, batch-local 0..31 */")
    h.append("    const ModelBatch *batches;")
    h.append("    u16               batch_count;")
    h.append("} ModelMesh;")
    h.append("")
    for name in models:
        h.append(f"extern const ModelMesh mdl_{name};")
    h.append("")
    h.append("/* 11025 Hz 8-bit signed PCM sound effects */")
    for name, samples in sfx.items():
        h.append(f"#define SFX_{name.upper()}_LEN {len(samples)}")
        h.append(f"extern const int8_t sfx_{name}[{len(samples)}];")
    h.append("")
    h.append("#endif /* TRUCKSIM_GEN_ASSETS_H */")

    with open(h_path, "w", encoding="utf-8") as f:
        f.write("\n".join(h) + "\n")

    # Source
    c = []
    c.append('#include "gen_assets.h"')
    c.append("")

    # Textures (8-byte aligned for RDP DMA)
    for name, pix in textures.items():
        c.append(f"const u16 tex_{name}[32 * 32] __attribute__((aligned(8))) = {{")
        for row in range(0, len(pix), 16):
            vals = ",".join(f"0x{v:04X}" for v in pix[row:row + 16])
            c.append(f"    {vals},")
        c.append("};")
        c.append("")

    # Font IA4
    c.append(f"const u8 tex_font_ia4[{len(font_ia4)}] __attribute__((aligned(8))) = {{")
    for row in range(0, len(font_ia4), 16):
        vals = ",".join(f"0x{v:02X}" for v in font_ia4[row:row + 16])
        c.append(f"    {vals},")
    c.append("};")
    c.append("")

    # Models
    total_tris = 0
    total_verts = 0
    for name, (tex_name, mb) in models.items():
        batches = mb.build_batches(32)
        all_verts = []
        all_indices = []
        batch_rows = []
        for verts, tris in batches:
            v_start = len(all_verts)
            i_start = len(all_indices)
            all_verts.extend(verts)
            for a0, a1, a2 in tris:
                all_indices.extend((a0, a1, a2))
            batch_rows.append((v_start, len(verts), i_start, len(tris)))
        total_tris += len(mb.tris)
        total_verts += len(all_verts)

        c.append(f"static const Vtx mdl_{name}_verts[{len(all_verts)}] __attribute__((aligned(8))) = {{")
        for sx, sy, sz, tu, tv, nx, ny, nz in all_verts:
            c.append(f"    {{ .n = {{ {{ {sx}, {sy}, {sz} }}, 0, {{ {tu}, {tv} }}, {{ {nx}, {ny}, {nz} }}, 0xFF }} }},")
        c.append("};")
        c.append("")

        c.append(f"static const u8 mdl_{name}_indices[{len(all_indices)}] = {{")
        for row in range(0, len(all_indices), 18):
            vals = ",".join(str(v) for v in all_indices[row:row + 18])
            c.append(f"    {vals},")
        c.append("};")
        c.append("")

        c.append(f"static const ModelBatch mdl_{name}_batches[{len(batch_rows)}] = {{")
        for v_start, v_cnt, i_start, t_cnt in batch_rows:
            c.append(f"    {{ {v_start}, {v_cnt}, {i_start}, {t_cnt} }},")
        c.append("};")
        c.append("")

        c.append(f"const ModelMesh mdl_{name} = {{")
        c.append(f"    .tex         = tex_{tex_name},")
        c.append(f"    .verts       = mdl_{name}_verts,")
        c.append(f"    .indices     = mdl_{name}_indices,")
        c.append(f"    .batches     = mdl_{name}_batches,")
        c.append(f"    .batch_count = {len(batch_rows)},")
        c.append("};")
        c.append("")

    # SFX
    for name, samples in sfx.items():
        c.append(f"const int8_t sfx_{name}[{len(samples)}] = {{")
        for row in range(0, len(samples), 20):
            vals = ",".join(str(v) for v in samples[row:row + 20])
            c.append(f"    {vals},")
        c.append("};")
        c.append("")

    with open(c_path, "w", encoding="utf-8") as f:
        f.write("\n".join(c) + "\n")

    print(f"Generated TruckSim 64 F3DEX2 assets: {len(textures)} textures, {len(models)} models ({total_tris} tris, {total_verts} verts), {len(sfx)} SFX")


def main():
    textures = generate_textures()
    font_ia4 = generate_font_ia4()
    models = generate_models()
    sfx = generate_sfx()
    write_c_assets(textures, font_ia4, models, sfx)


if __name__ == "__main__":
    main()
