#include "road.h"
#include "prng.h"
#include <math.h>
#include <string.h>

#define MACRO_STEP 6u // Control node every 6 segments (120m) for livelier winding curves

static float smoothstep(float t) {
    if (t <= 0.0f) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

static uint32_t gas_station_seg_in_block(uint32_t seed, uint32_t block_idx) {
    // First gas station around segment 150..190, then every ROAD_GAS_INTERVAL
    uint32_t h = hash_2d(seed ^ 0x51A7104Du, block_idx);
    uint32_t jitter = h % 36u;
    return block_idx * ROAD_GAS_INTERVAL + 150u + jitter;
}

bool road_is_gas_station_seg(uint32_t seed, uint32_t total_segs, uint32_t seg_idx) {
    if (seg_idx < 40u) return false;
    if (total_segs > 0u && seg_idx + 25u >= total_segs) return false;
    uint32_t block = (seg_idx >= 120u) ? ((seg_idx - 120u) / ROAD_GAS_INTERVAL) : 0u;
    if (gas_station_seg_in_block(seed, block) == seg_idx) return true;
    if (block > 0u && gas_station_seg_in_block(seed, block - 1u) == seg_idx) return true;
    return false;
}

bool road_is_gas_zone_seg(uint32_t seed, uint32_t total_segs, uint32_t seg_idx) {
    for (int d = -2; d <= 2; d++) {
        int64_t check = (int64_t)seg_idx + d;
        if (check >= 0 && road_is_gas_station_seg(seed, total_segs, (uint32_t)check)) {
            return true;
        }
    }
    return false;
}

bool road_is_gas_sign_seg(uint32_t seed, uint32_t total_segs, uint32_t seg_idx) {
    // Sign placed 25 segments (500m) ahead of gas station
    return road_is_gas_station_seg(seed, total_segs, seg_idx + 25u);
}

static bool near_gas_station(uint32_t seed, uint32_t total_segs, uint32_t seg_idx, int radius) {
    for (int d = -radius; d <= radius; d++) {
        int64_t c = (int64_t)seg_idx + d;
        if (c >= 0 && road_is_gas_station_seg(seed, total_segs, (uint32_t)c)) return true;
    }
    return false;
}

static uint32_t overpass_seg_in_block(uint32_t seed, uint32_t block_idx) {
    uint32_t h = hash_2d(seed ^ 0x0AE4BA55u, block_idx);
    return block_idx * 150u + 58u + (h % 34u);
}

bool road_is_overpass_seg(uint32_t seed, uint32_t total_segs, uint32_t seg_idx) {
    if (seg_idx < 30u) return false;
    if (total_segs > 0u && seg_idx + 20u >= total_segs) return false;
    uint32_t block = (seg_idx >= 50u) ? ((seg_idx - 50u) / 150u) : 0u;
    bool hit = (overpass_seg_in_block(seed, block) == seg_idx) ||
               (block > 0u && overpass_seg_in_block(seed, block - 1u) == seg_idx);
    if (!hit) return false;
    return !near_gas_station(seed, total_segs, seg_idx, 12);
}

static bool near_overpass(uint32_t seed, uint32_t total_segs, uint32_t seg_idx, int radius) {
    for (int d = -radius; d <= radius; d++) {
        int64_t c = (int64_t)seg_idx + d;
        if (c >= 0 && road_is_overpass_seg(seed, total_segs, (uint32_t)c)) return true;
    }
    return false;
}

static uint32_t intersection_seg_in_block(uint32_t seed, uint32_t block_idx) {
    uint32_t h = hash_2d(seed ^ 0xC40551A0u, block_idx);
    return block_idx * 120u + 26u + (h % 32u);
}

bool road_is_intersection_seg(uint32_t seed, uint32_t total_segs, uint32_t seg_idx) {
    if (seg_idx < 18u) return false;
    if (total_segs > 0u && seg_idx + 18u >= total_segs) return false;
    uint32_t block = (seg_idx >= 20u) ? ((seg_idx - 20u) / 120u) : 0u;
    bool hit = (intersection_seg_in_block(seed, block) == seg_idx) ||
               (block > 0u && intersection_seg_in_block(seed, block - 1u) == seg_idx);
    if (!hit) return false;
    if (near_gas_station(seed, total_segs, seg_idx, 10)) return false;
    if (near_overpass(seed, total_segs, seg_idx, 10)) return false;
    return true;
}

static bool near_intersection(uint32_t seed, uint32_t total_segs, uint32_t seg_idx, int radius) {
    for (int d = -radius; d <= radius; d++) {
        int64_t c = (int64_t)seg_idx + d;
        if (c >= 0 && road_is_intersection_seg(seed, total_segs, (uint32_t)c)) return true;
    }
    return false;
}

static uint32_t gantry_seg_in_block(uint32_t seed, uint32_t block_idx) {
    uint32_t h = hash_2d(seed ^ 0x6A474123u, block_idx);
    return block_idx * 78u + 14u + (h % 24u);
}

bool road_is_gantry_seg(uint32_t seed, uint32_t total_segs, uint32_t seg_idx) {
    if (seg_idx < 12u) return false;
    if (total_segs > 0u && seg_idx + 14u >= total_segs) return false;
    uint32_t block = (seg_idx >= 12u) ? ((seg_idx - 12u) / 78u) : 0u;
    bool hit = (gantry_seg_in_block(seed, block) == seg_idx) ||
               (block > 0u && gantry_seg_in_block(seed, block - 1u) == seg_idx);
    if (!hit) return false;
    if (near_gas_station(seed, total_segs, seg_idx, 8)) return false;
    if (near_overpass(seed, total_segs, seg_idx, 8)) return false;
    if (near_intersection(seed, total_segs, seg_idx, 6)) return false;
    return true;
}

float road_seg_pullout_width(uint32_t seed, uint32_t total_segs, uint32_t seg_idx) {
    float best = 0.0f;
    // Gas station pullout spans [gas_seg - 3, gas_seg + 3]
    for (int d = -3; d <= 3; d++) {
        int64_t check = (int64_t)seg_idx + d;
        if (check >= 0 && road_is_gas_station_seg(seed, total_segs, (uint32_t)check)) {
            int ad = (d < 0) ? -d : d;
            float w = (ad <= 1) ? ROAD_PULLOUT_EXTRA : ((ad == 2) ? ROAD_PULLOUT_EXTRA * 0.65f : ROAD_PULLOUT_EXTRA * 0.25f);
            if (w > best) best = w;
        }
    }
    // Overpass interchange right-side deceleration/exit ramp flare
    for (int d = -3; d <= 2; d++) {
        int64_t check = (int64_t)seg_idx + d;
        if (check >= 0 && road_is_overpass_seg(seed, total_segs, (uint32_t)check)) {
            int ad = (d < 0) ? -d : d;
            float w = (ad <= 1) ? (ROAD_PULLOUT_EXTRA * 0.72f) : (ROAD_PULLOUT_EXTRA * 0.32f);
            if (w > best) best = w;
        }
    }
    return best;
}

static float node_curvature(uint32_t seed, uint32_t node_idx) {
    // Keep start straight
    if (node_idx < 2u) return 0.0f;
    uint32_t h = hash_2d(seed ^ 0x2C0A4B11u, node_idx);
    // ~18% straight stretches for pacing, otherwise winding northern highway curves
    if ((h & 0xFFu) < 46u) return 0.0f;
    float v = hash_fs1(hash_u32(h));
    // Push curvature away from near-zero so turns feel intentional (radius ~135m..420m)
    float mag = 0.28f + 0.72f * fabsf(v);
    float signed_v = (v >= 0.0f) ? mag : -mag;
    return signed_v * 0.0074f;
}

static float node_grade(uint32_t seed, uint32_t node_idx) {
    if (node_idx < 2u) return 0.0f;
    uint32_t h = hash_2d(seed ^ 0x6F1E9327u, node_idx);
    if ((h & 0xFFu) < 52u) return 0.0f;
    float v = hash_fs1(hash_u32(h));
    // Rolling hills: up to +/- 7.0% grade
    return v * 0.070f;
}

float road_seg_curvature(uint32_t seed, uint32_t total_segs, uint32_t seg_idx) {
    // Flatten around start, finish depot, gas pullouts, interchanges, and intersections
    if (seg_idx < 6u) return 0.0f;
    if (total_segs > 0u && seg_idx + 12u >= total_segs) return 0.0f;
    if (road_seg_pullout_width(seed, total_segs, seg_idx) > 0.01f) return 0.0f;
    if (near_intersection(seed, total_segs, seg_idx, 2)) return 0.0f;
    if (near_overpass(seed, total_segs, seg_idx, 2)) return 0.0f;

    uint32_t n0 = seg_idx / MACRO_STEP;
    float t = smoothstep((float)(seg_idx % MACRO_STEP) / (float)MACRO_STEP);
    float k0 = node_curvature(seed, n0);
    float k1 = node_curvature(seed, n0 + 1u);
    float base_k = k0 + (k1 - k0) * t;

    // Gentle secondary S-weave modulation so long arcs breathe naturally
    float phase = (float)seg_idx * 0.19f + hash_f01(seed ^ 0x11223344u) * 6.2831853f;
    float weave = sinf(phase) * 0.0014f;
    return base_k + weave;
}

float road_seg_grade(uint32_t seed, uint32_t total_segs, uint32_t seg_idx) {
    if (seg_idx < 6u) return 0.0f;
    if (total_segs > 0u && seg_idx + 12u >= total_segs) return 0.0f;
    if (road_seg_pullout_width(seed, total_segs, seg_idx) > 0.01f) return 0.0f;
    if (near_intersection(seed, total_segs, seg_idx, 2)) return 0.0f;
    if (near_overpass(seed, total_segs, seg_idx, 2)) return 0.0f;

    uint32_t n0 = seg_idx / MACRO_STEP;
    float t = smoothstep((float)(seg_idx % MACRO_STEP) / (float)MACRO_STEP);
    float g0 = node_grade(seed, n0);
    float g1 = node_grade(seed, n0 + 1u);
    return g0 + (g1 - g0) * t;
}

static void fill_props(RoadSample *s, uint32_t seed, uint32_t total_segs, BiomeId biome) {
    const BiomeConfig *bc = biome_get(biome);
    for (int i = 0; i < ROAD_MAX_PROPS_PER_SEG; i++) {
        s->props[i].kind = PROP_NONE;
    }

    // Keep intersections & overpass footprints clear of trees/poles/buildings
    bool in_struct = s->is_intersection || s->is_overpass || s->is_depot_end ||
                     near_intersection(seed, total_segs, s->seg_idx, 1) ||
                     near_overpass(seed, total_segs, s->seg_idx, 1);
    bool clear_right = in_struct || (s->pullout_width > 0.1f) || s->is_gas_sign || s->is_gantry;
    bool clear_left  = in_struct || s->is_gantry;

    // Slots 0 & 1: Left & right nature / landmarks (pines, birches, bushes, rocks, cabins, red barns)
    for (int side = 0; side < 2; side++) {
        if (side == 0 && clear_left) continue;
        if (side == 1 && clear_right) continue;
        uint32_t h = hash_3d(seed ^ 0xA11CE55u, s->seg_idx, (uint32_t)side);
        float roll = hash_f01(h);
        float r2   = hash_f01(hash_u32(h + 1u));
        float r3   = hash_f01(hash_u32(h + 2u));
        float r4   = hash_f01(hash_u32(h + 3u));

        if (roll < 0.032f && s->seg_idx > 12u) {
            // Nordic red farmhouse barn
            s->props[side].kind    = PROP_BARN;
            float dist = ROAD_HALF_WIDTH + ROAD_SHOULDER_WIDTH + 9.5f + r2 * 6.5f;
            s->props[side].lateral = (side == 0) ? -dist : dist;
            s->props[side].scale   = 0.90f + r3 * 0.22f;
            s->props[side].yaw     = (side == 0) ? 1.5707963f : -1.5707963f;
        } else if (roll < 0.072f && s->seg_idx > 10u) {
            // Cozy timber cabin with warm lit windows
            s->props[side].kind    = PROP_CABIN;
            float dist = ROAD_HALF_WIDTH + ROAD_SHOULDER_WIDTH + 8.5f + r2 * 6.0f;
            s->props[side].lateral = (side == 0) ? -dist : dist;
            s->props[side].scale   = 0.90f + r3 * 0.25f;
            s->props[side].yaw     = (side == 0) ? 1.5707963f : -1.5707963f;
        } else if (roll < 0.072f + bc->tree_density * 0.45f) {
            s->props[side].kind    = PROP_PINE;
            float dist = ROAD_HALF_WIDTH + ROAD_SHOULDER_WIDTH + 2.8f + r2 * 13.0f;
            s->props[side].lateral = (side == 0) ? -dist : dist;
            s->props[side].scale   = 0.85f + r3 * 0.55f;
            s->props[side].yaw     = r4 * 6.2831853f;
        } else if (roll < 0.072f + bc->tree_density * 0.78f) {
            s->props[side].kind    = PROP_BIRCH;
            float dist = ROAD_HALF_WIDTH + ROAD_SHOULDER_WIDTH + 2.5f + r2 * 11.5f;
            s->props[side].lateral = (side == 0) ? -dist : dist;
            s->props[side].scale   = 0.85f + r3 * 0.45f;
            s->props[side].yaw     = r4 * 6.2831853f;
        } else if (roll < 0.072f + bc->tree_density * 0.92f) {
            s->props[side].kind    = PROP_BUSH;
            float dist = ROAD_HALF_WIDTH + 2.2f + r2 * 5.5f;
            s->props[side].lateral = (side == 0) ? -dist : dist;
            s->props[side].scale   = 0.80f + r3 * 0.60f;
            s->props[side].yaw     = r4 * 6.2831853f;
        } else if (roll < 0.072f + bc->tree_density * 0.92f + bc->rock_density * 0.55f) {
            s->props[side].kind    = PROP_ROCK;
            float dist = ROAD_HALF_WIDTH + ROAD_SHOULDER_WIDTH + 2.0f + r2 * 9.0f;
            s->props[side].lateral = (side == 0) ? -dist : dist;
            s->props[side].scale   = 0.75f + r3 * 0.85f;
            s->props[side].yaw     = r4 * 6.2831853f;
        }
    }

    // Slot 2: Steel highway guardrails on outside of sharper bends (ETS2 visual curve cue!),
    // otherwise rhythmic utility poles every 4 segs or roadside shrubs
    if (!in_struct) {
        if (fabsf(s->curvature) > 0.0038f && s->pullout_width < 0.1f) {
            // Left bend (+curv) -> guardrail on outer right (+); right bend (-curv) -> outer left (-)
            bool on_right = (s->curvature > 0.0f);
            if (!(on_right && clear_right) && !(!on_right && clear_left)) {
                s->props[2].kind    = PROP_GUARDRAIL;
                float lat = ROAD_HALF_WIDTH + 1.05f;
                s->props[2].lateral = on_right ? lat : -lat;
                s->props[2].scale   = 1.0f;
                s->props[2].yaw     = 0.0f;
            }
        } else if ((s->seg_idx % 4u) == 0u && !clear_left) {
            s->props[2].kind    = PROP_POLE;
            s->props[2].lateral = -(ROAD_HALF_WIDTH + 2.9f);
            s->props[2].scale   = 1.0f;
            s->props[2].yaw     = 0.0f;
        } else {
            uint32_t h2 = hash_2d(seed ^ 0x5EEDB05Au, s->seg_idx);
            if ((h2 & 3u) == 0u) {
                int bside = (int)((h2 >> 2) & 1u);
                if (!(bside == 1 && clear_right) && !(bside == 0 && clear_left)) {
                    s->props[2].kind    = PROP_BUSH;
                    float dist = ROAD_HALF_WIDTH + 2.1f + hash_f01(hash_u32(h2)) * 3.2f;
                    s->props[2].lateral = (bside == 0) ? -dist : dist;
                    s->props[2].scale   = 0.75f + hash_f01(hash_u32(h2 + 5u)) * 0.45f;
                    s->props[2].yaw     = hash_f01(hash_u32(h2 + 9u)) * 6.2831853f;
                }
            }
        }
    }
}

static void populate_sample_meta(RoadSample *s, uint32_t seed, uint32_t total_segs, BiomeId biome, uint32_t seg_idx) {
    s->seg_idx         = seg_idx;
    s->curvature       = road_seg_curvature(seed, total_segs, seg_idx);
    s->grade           = road_seg_grade(seed, total_segs, seg_idx);
    s->pitch           = atanf(s->grade);
    s->pullout_width   = road_seg_pullout_width(seed, total_segs, seg_idx);
    s->is_gas_station  = road_is_gas_station_seg(seed, total_segs, seg_idx);
    s->is_gas_sign     = road_is_gas_sign_seg(seed, total_segs, seg_idx);
    s->is_depot_end    = (total_segs > 0u && seg_idx == total_segs);
    s->is_overpass     = road_is_overpass_seg(seed, total_segs, seg_idx);
    s->is_intersection = road_is_intersection_seg(seed, total_segs, seg_idx);
    s->is_gantry       = road_is_gantry_seg(seed, total_segs, seg_idx);
    fill_props(s, seed, total_segs, biome);
}

void road_init(RoadWindow *rw, uint32_t seed, uint32_t total_segs, BiomeId biome) {
    memset(rw, 0, sizeof(*rw));
    rw->seed = seed;
    rw->total_segs = total_segs;
    rw->biome = biome;
    road_update_window(rw, 0u);
}

void road_update_window(RoadWindow *rw, uint32_t anchor_seg) {
    rw->origin_seg = anchor_seg;
    int anchor_slot = ROAD_WINDOW_BACK;

    // Anchor segment sits at local origin (0, 0, 0) with yaw = 0
    RoadSample *a = &rw->samples[anchor_slot];
    populate_sample_meta(a, rw->seed, rw->total_segs, rw->biome, anchor_seg);
    a->pos[0] = 0.0f;
    a->pos[1] = 0.0f;
    a->pos[2] = 0.0f;
    a->yaw    = 0.0f;

    // Integrate forward from anchor_slot
    for (int i = anchor_slot + 1; i < ROAD_WINDOW_COUNT; i++) {
        RoadSample *prev = &rw->samples[i - 1];
        RoadSample *cur  = &rw->samples[i];
        uint32_t seg_idx = anchor_seg + (uint32_t)(i - anchor_slot);
        populate_sample_meta(cur, rw->seed, rw->total_segs, rw->biome, seg_idx);

        float mid_yaw = prev->yaw + 0.5f * (prev->curvature + cur->curvature) * ROAD_SEG_LEN * 0.5f;
        float mid_grade = 0.5f * (prev->grade + cur->grade);

        cur->yaw    = prev->yaw + 0.5f * (prev->curvature + cur->curvature) * ROAD_SEG_LEN;
        cur->pos[0] = prev->pos[0] + sinf(mid_yaw) * ROAD_SEG_LEN;
        cur->pos[1] = prev->pos[1] + mid_grade * ROAD_SEG_LEN;
        cur->pos[2] = prev->pos[2] + cosf(mid_yaw) * ROAD_SEG_LEN;
    }

    // Integrate backward from anchor_slot
    for (int i = anchor_slot - 1; i >= 0; i--) {
        RoadSample *next = &rw->samples[i + 1];
        RoadSample *cur  = &rw->samples[i];
        int back_steps = anchor_slot - i;
        uint32_t seg_idx = (anchor_seg >= (uint32_t)back_steps) ? (anchor_seg - (uint32_t)back_steps) : 0u;
        populate_sample_meta(cur, rw->seed, rw->total_segs, rw->biome, seg_idx);
        // If clamped before start of road, extrapolate straight backward
        if (anchor_seg < (uint32_t)back_steps) {
            cur->curvature = 0.0f;
            cur->grade = 0.0f;
            cur->pitch = 0.0f;
            cur->pullout_width = 0.0f;
            cur->is_gas_station = false;
            cur->is_gas_sign = false;
            cur->is_depot_end = false;
            cur->is_overpass = false;
            cur->is_intersection = false;
            cur->is_gantry = false;
        }

        cur->yaw = next->yaw - 0.5f * (cur->curvature + next->curvature) * ROAD_SEG_LEN;
        float mid_yaw = 0.5f * (cur->yaw + next->yaw);
        float mid_grade = 0.5f * (cur->grade + next->grade);
        cur->pos[0] = next->pos[0] - sinf(mid_yaw) * ROAD_SEG_LEN;
        cur->pos[1] = next->pos[1] - mid_grade * ROAD_SEG_LEN;
        cur->pos[2] = next->pos[2] - cosf(mid_yaw) * ROAD_SEG_LEN;
    }
}

float road_dist_to_next_gas(const RoadWindow *rw, uint32_t cur_seg, float cur_t) {
    uint32_t block = (cur_seg >= 120u) ? ((cur_seg - 120u) / ROAD_GAS_INTERVAL) : 0u;
    for (uint32_t b = block; b <= block + 2u; b++) {
        uint32_t gs = gas_station_seg_in_block(rw->seed, b);
        if (rw->total_segs > 0u && gs + 25u >= rw->total_segs) {
            return -1.0f;
        }
        if (gs >= cur_seg) {
            float segs_ahead = (float)(gs - cur_seg) - cur_t;
            if (segs_ahead >= -1.5f) {
                return segs_ahead * ROAD_SEG_LEN;
            }
        }
    }
    return -1.0f;
}

bool road_eval_local(
    const RoadWindow *rw,
    uint32_t seg_idx,
    float seg_t,
    float lateral,
    float out_pos[3],
    float out_fwd[3],
    float out_right[3],
    float *out_yaw,
    float *out_pitch
) {
    int32_t rel = (int32_t)(seg_idx - rw->origin_seg) + ROAD_WINDOW_BACK;
    if (rel < 0 || rel >= ROAD_WINDOW_COUNT - 1) {
        return false;
    }

    const RoadSample *s0 = &rw->samples[rel];
    const RoadSample *s1 = &rw->samples[rel + 1];

    float cx = s0->pos[0] + (s1->pos[0] - s0->pos[0]) * seg_t;
    float cy = s0->pos[1] + (s1->pos[1] - s0->pos[1]) * seg_t;
    float cz = s0->pos[2] + (s1->pos[2] - s0->pos[2]) * seg_t;

    float yaw   = s0->yaw   + (s1->yaw   - s0->yaw)   * seg_t;
    float pitch = s0->pitch + (s1->pitch - s0->pitch) * seg_t;

    float cp = cosf(pitch);
    float sp = sinf(pitch);
    float sy = sinf(yaw);
    float cyaw = cosf(yaw);

    float fx = sy * cp;
    float fy = sp;
    float fz = cyaw * cp;

    // Right vector in right-handed Y-up: forward x up = (-cos(yaw), 0, sin(yaw))
    float rx = -cyaw;
    float ry = 0.0f;
    float rz = sy;

    if (out_pos) {
        out_pos[0] = cx + rx * lateral;
        out_pos[1] = cy + ry * lateral;
        out_pos[2] = cz + rz * lateral;
    }
    if (out_fwd) {
        out_fwd[0] = fx;
        out_fwd[1] = fy;
        out_fwd[2] = fz;
    }
    if (out_right) {
        out_right[0] = rx;
        out_right[1] = ry;
        out_right[2] = rz;
    }
    if (out_yaw)   *out_yaw   = yaw;
    if (out_pitch) *out_pitch = pitch;
    return true;
}
