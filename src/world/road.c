#include "road.h"
#include "prng.h"
#include <math.h>
#include <string.h>

#define MACRO_STEP 8u // Control node every 8 segments (160m)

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

bool road_is_gas_sign_seg(uint32_t seed, uint32_t total_segs, uint32_t seg_idx) {
    // Sign placed 25 segments (500m) ahead of gas station
    return road_is_gas_station_seg(seed, total_segs, seg_idx + 25u);
}

float road_seg_pullout_width(uint32_t seed, uint32_t total_segs, uint32_t seg_idx) {
    // Pullout spans [gas_seg - 3, gas_seg + 3], smooth ramp on edges
    for (int d = -3; d <= 3; d++) {
        int64_t check = (int64_t)seg_idx + d;
        if (check >= 0 && road_is_gas_station_seg(seed, total_segs, (uint32_t)check)) {
            int ad = (d < 0) ? -d : d;
            if (ad <= 1) return ROAD_PULLOUT_EXTRA;
            if (ad == 2) return ROAD_PULLOUT_EXTRA * 0.65f;
            return ROAD_PULLOUT_EXTRA * 0.25f;
        }
    }
    return 0.0f;
}

static float node_curvature(uint32_t seed, uint32_t node_idx) {
    // Keep start straight
    if (node_idx < 2u) return 0.0f;
    uint32_t h = hash_2d(seed ^ 0x2C0A4B11u, node_idx);
    // 30% straight stretches for relaxing pacing
    if ((h & 0xFFu) < 76u) return 0.0f;
    float v = hash_fs1(hash_u32(h));
    // Gentle highway curve: max ~0.0042 rad/m (radius ~240m)
    return v * 0.0042f;
}

static float node_grade(uint32_t seed, uint32_t node_idx) {
    if (node_idx < 2u) return 0.0f;
    uint32_t h = hash_2d(seed ^ 0x6F1E9327u, node_idx);
    if ((h & 0xFFu) < 70u) return 0.0f;
    float v = hash_fs1(hash_u32(h));
    // Smooth hills: up to +/- 6.2% grade
    return v * 0.062f;
}

float road_seg_curvature(uint32_t seed, uint32_t total_segs, uint32_t seg_idx) {
    // Flatten around start, finish depot, and gas station pullouts
    if (seg_idx < 6u) return 0.0f;
    if (total_segs > 0u && seg_idx + 12u >= total_segs) return 0.0f;
    if (road_seg_pullout_width(seed, total_segs, seg_idx) > 0.01f) return 0.0f;

    uint32_t n0 = seg_idx / MACRO_STEP;
    float t = smoothstep((float)(seg_idx % MACRO_STEP) / (float)MACRO_STEP);
    float k0 = node_curvature(seed, n0);
    float k1 = node_curvature(seed, n0 + 1u);
    return k0 + (k1 - k0) * t;
}

float road_seg_grade(uint32_t seed, uint32_t total_segs, uint32_t seg_idx) {
    if (seg_idx < 6u) return 0.0f;
    if (total_segs > 0u && seg_idx + 12u >= total_segs) return 0.0f;
    if (road_seg_pullout_width(seed, total_segs, seg_idx) > 0.01f) return 0.0f;

    uint32_t n0 = seg_idx / MACRO_STEP;
    float t = smoothstep((float)(seg_idx % MACRO_STEP) / (float)MACRO_STEP);
    float g0 = node_grade(seed, n0);
    float g1 = node_grade(seed, n0 + 1u);
    return g0 + (g1 - g0) * t;
}

static void fill_props(RoadSample *s, uint32_t seed, BiomeId biome) {
    const BiomeConfig *bc = biome_get(biome);
    s->props[0].kind = PROP_NONE;
    s->props[1].kind = PROP_NONE;

    // Keep gas pullout right side clear of trees
    bool clear_right = (s->pullout_width > 0.1f) || s->is_gas_sign || s->is_depot_end;

    for (int side = 0; side < 2; side++) {
        if (side == 1 && clear_right) continue;
        uint32_t h = hash_3d(seed ^ 0xA11CE55u, s->seg_idx, (uint32_t)side);
        float roll = hash_f01(h);
        if (roll < bc->tree_density) {
            s->props[side].kind = PROP_PINE;
            float dist = ROAD_HALF_WIDTH + ROAD_SHOULDER_WIDTH + 2.8f + hash_f01(hash_u32(h + 1u)) * 13.0f;
            s->props[side].lateral = (side == 0) ? -dist : dist;
            s->props[side].scale = 0.85f + hash_f01(hash_u32(h + 2u)) * 0.55f;
            s->props[side].yaw = hash_f01(hash_u32(h + 3u)) * 6.2831853f;
        } else if (roll < bc->tree_density + bc->rock_density * 0.5f) {
            s->props[side].kind = PROP_ROCK;
            float dist = ROAD_HALF_WIDTH + ROAD_SHOULDER_WIDTH + 2.2f + hash_f01(hash_u32(h + 1u)) * 9.0f;
            s->props[side].lateral = (side == 0) ? -dist : dist;
            s->props[side].scale = 0.75f + hash_f01(hash_u32(h + 2u)) * 0.85f;
            s->props[side].yaw = hash_f01(hash_u32(h + 3u)) * 6.2831853f;
        }
    }
}

static void populate_sample_meta(RoadSample *s, uint32_t seed, uint32_t total_segs, BiomeId biome, uint32_t seg_idx) {
    s->seg_idx        = seg_idx;
    s->curvature      = road_seg_curvature(seed, total_segs, seg_idx);
    s->grade          = road_seg_grade(seed, total_segs, seg_idx);
    s->pitch          = atanf(s->grade);
    s->pullout_width  = road_seg_pullout_width(seed, total_segs, seg_idx);
    s->is_gas_station = road_is_gas_station_seg(seed, total_segs, seg_idx);
    s->is_gas_sign    = road_is_gas_sign_seg(seed, total_segs, seg_idx);
    s->is_depot_end   = (total_segs > 0u && seg_idx == total_segs);
    fill_props(s, seed, biome);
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
