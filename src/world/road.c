#include "road.h"
#include "prng.h"
#include <math.h>
#include <string.h>

#define MACRO_STEP      6u
#define FEAT_BLOCK_LEN 76u
#define FEAT_FIRST_SEG 36u
#define PI_F           3.14159265f
#define HALF_PI_F      1.57079633f
#define THREE_HALF_PI  4.71238898f

static float smoothstep(float t) {
    if (t <= 0.0f) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

static float lerpf(float a, float b, float t) {
    return a + (b - a) * t;
}

static bool is_interchange_kind(FeatureKind k) {
    return (k >= FEAT_Y_FLYOVER_LEFT && k <= FEAT_CLOVER_DIRECT);
}

static bool is_intersection_kind(FeatureKind k) {
    return (k >= FEAT_INTER_RIGHT && k <= FEAT_TJUNC_LEFT);
}

static uint32_t feature_length(FeatureKind k) {
    switch (k) {
        case FEAT_INTER_RIGHT:
        case FEAT_INTER_LEFT:
        case FEAT_TJUNC_RIGHT:
        case FEAT_TJUNC_LEFT:
            return 8u;
        case FEAT_Y_FLYOVER_LEFT:
        case FEAT_Y_UNDER_RIGHT:
            return 14u;
        case FEAT_TRUMPET_LOOP:
        case FEAT_CLOVER_LOOP:
            return 22u;
        case FEAT_TRUMPET_DIRECT:
        case FEAT_CLOVER_DIRECT:
            return 15u;
        default:
            return 0u;
    }
}

static uint32_t feature_turn_offset(FeatureKind k) {
    switch (k) {
        case FEAT_INTER_RIGHT:
        case FEAT_INTER_LEFT:
        case FEAT_TJUNC_RIGHT:
        case FEAT_TJUNC_LEFT:
            return 2u;
        case FEAT_Y_FLYOVER_LEFT:
        case FEAT_Y_UNDER_RIGHT:
            return 2u;
        case FEAT_TRUMPET_LOOP:
        case FEAT_CLOVER_LOOP:
            return 3u;
        case FEAT_TRUMPET_DIRECT:
        case FEAT_CLOVER_DIRECT:
            return 1u;
        default:
            return 0u;
    }
}

/* -------------------------------------------------------------------------
 * Gas stations (deterministic every ROAD_GAS_INTERVAL segments)
 * ------------------------------------------------------------------------- */
static uint32_t gas_station_seg_in_block(uint32_t seed, uint32_t block_idx) {
    uint32_t h = hash_2d(seed ^ 0x51A7104Du, block_idx);
    uint32_t jitter = h % 36u;
    return block_idx * ROAD_GAS_INTERVAL + 150u + jitter;
}

bool road_is_gas_station_seg(uint32_t seed, uint32_t total_segs, uint32_t seg_idx) {
    if (seg_idx < 40u) return false;
    if (total_segs > 0u && seg_idx + 35u >= total_segs) return false;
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
    return road_is_gas_station_seg(seed, total_segs, seg_idx + 25u);
}

static bool gas_overlaps_span(uint32_t seed, uint32_t total_segs, uint32_t s0, uint32_t s1) {
    uint32_t lo = (s0 > 8u) ? (s0 - 8u) : 0u;
    uint32_t hi = s1 + 8u;
    uint32_t b0 = (lo >= 120u) ? ((lo - 120u) / ROAD_GAS_INTERVAL) : 0u;
    uint32_t b1 = (hi >= 120u) ? ((hi - 120u) / ROAD_GAS_INTERVAL) : 0u;
    for (uint32_t b = b0; b <= b1 + 1u; b++) {
        uint32_t gs = gas_station_seg_in_block(seed, b);
        if (total_segs > 0u && gs + 35u >= total_segs) continue;
        if (gs >= lo && gs <= hi) return true;
    }
    return false;
}

/* -------------------------------------------------------------------------
 * Deterministic Feature Scheduler (Opening Turn, Highway Intersections,
 * Y / Trumpet / Cloverleaf Multi-Level Interchanges, Closing Turn)
 * ------------------------------------------------------------------------- */
static bool get_block_feature(uint32_t seed, uint32_t total_segs, uint32_t block_idx, RoadFeature *out) {
    uint32_t block_base = FEAT_FIRST_SEG + block_idx * FEAT_BLOCK_LEN;
    uint32_t h = hash_2d(seed ^ 0xF3A70E91u, block_idx);

    FeatureKind kind;
    /* Alternate intersections & multi-level interchanges so every haul has rich variety */
    if ((block_idx & 1u) == 0u) {
        static const FeatureKind inters[4] = {
            FEAT_INTER_RIGHT, FEAT_INTER_LEFT, FEAT_TJUNC_RIGHT, FEAT_TJUNC_LEFT
        };
        kind = inters[(h >> 3) & 3u];
    } else {
        /* Guarantee all 3 interchange families (Cloverleaf, Trumpet, Y) cycle cleanly every haul! */
        static const FeatureKind ichgs[6] = {
            FEAT_CLOVER_LOOP,
            FEAT_CLOVER_DIRECT,
            FEAT_TRUMPET_LOOP,
            FEAT_TRUMPET_DIRECT,
            FEAT_Y_FLYOVER_LEFT,
            FEAT_Y_UNDER_RIGHT,
        };
        uint32_t family  = ((block_idx / 2u) + (seed % 3u)) % 3u;
        uint32_t variant = (h >> 5) & 1u;
        kind = ichgs[family * 2u + variant];
    }

    uint32_t len = feature_length(kind);
    uint32_t start = block_base + 8u + (h % 14u);

    /* If a gas station lands on this feature, shift into the second half of the block */
    if (gas_overlaps_span(seed, total_segs, start, start + len)) {
        start = block_base + 38u + ((h >> 8) % 8u);
        if (gas_overlaps_span(seed, total_segs, start, start + len)) {
            return false;
        }
    }

    if (total_segs > 0u && start + len + 38u >= total_segs) {
        return false;
    }

    out->kind      = kind;
    out->start_seg = start;
    out->len_segs  = len;
    out->turn_seg  = start + feature_turn_offset(kind);
    return true;
}

static bool get_opening_feature(uint32_t seed, uint32_t total_segs, RoadFeature *out) {
    /* For real haul contracts, place a crisp 90-deg turn transitioning out of the 2-lane start */
    if (total_segs < 80u) return false;
    uint32_t h = hash_u32(seed ^ 0x09E41234u);
    static const FeatureKind starts[4] = {
        FEAT_TJUNC_RIGHT, FEAT_TJUNC_LEFT, FEAT_INTER_RIGHT, FEAT_INTER_LEFT
    };
    FeatureKind k = starts[h & 3u];
    out->kind      = k;
    out->start_seg = 14u;
    out->len_segs  = feature_length(k);
    out->turn_seg  = 14u + feature_turn_offset(k);
    return true;
}

static bool get_closing_feature(uint32_t seed, uint32_t total_segs, RoadFeature *out) {
    /* Turn off the 4-lane highway onto the 2-lane depot approach road before finish */
    if (total_segs < 100u) return false;
    uint32_t h = hash_u32(seed ^ 0xC105E999u);
    FeatureKind k = (h & 1u) ? FEAT_INTER_RIGHT : FEAT_INTER_LEFT;
    uint32_t start = total_segs - 32u;
    out->kind      = k;
    out->start_seg = start;
    out->len_segs  = feature_length(k);
    out->turn_seg  = start + feature_turn_offset(k);
    return true;
}

bool road_query_feature(uint32_t seed, uint32_t total_segs, uint32_t seg_idx, RoadFeature *out_feat) {
    RoadFeature f;
    if (get_opening_feature(seed, total_segs, &f)) {
        if (seg_idx >= f.start_seg && seg_idx <= f.start_seg + f.len_segs) {
            if (out_feat) *out_feat = f;
            return true;
        }
    }
    if (get_closing_feature(seed, total_segs, &f)) {
        if (seg_idx >= f.start_seg && seg_idx <= f.start_seg + f.len_segs) {
            if (out_feat) *out_feat = f;
            return true;
        }
    }
    if (seg_idx >= FEAT_FIRST_SEG) {
        uint32_t b = (seg_idx - FEAT_FIRST_SEG) / FEAT_BLOCK_LEN;
        for (int db = -1; db <= 1; db++) {
            int64_t cb = (int64_t)b + db;
            if (cb < 0) continue;
            if (get_block_feature(seed, total_segs, (uint32_t)cb, &f)) {
                if (seg_idx >= f.start_seg && seg_idx <= f.start_seg + f.len_segs) {
                    if (out_feat) *out_feat = f;
                    return true;
                }
            }
        }
    }
    if (out_feat) {
        memset(out_feat, 0, sizeof(*out_feat));
    }
    return false;
}

/* Check if seg_idx is inside a busy 6-lane motorway corridor around any interchange */
static bool in_busy_6lane_zone(uint32_t seed, uint32_t total_segs, uint32_t seg_idx, float *out_blend) {
    float best = 0.0f;
    if (seg_idx + 24u < FEAT_FIRST_SEG) {
        if (out_blend) *out_blend = 0.0f;
        return false;
    }
    uint32_t approx_b = (seg_idx >= FEAT_FIRST_SEG) ? ((seg_idx - FEAT_FIRST_SEG) / FEAT_BLOCK_LEN) : 0u;
    for (int db = -1; db <= 1; db++) {
        int64_t cb = (int64_t)approx_b + db;
        if (cb < 0) continue;
        RoadFeature f;
        if (!get_block_feature(seed, total_segs, (uint32_t)cb, &f)) continue;
        if (!is_interchange_kind(f.kind)) continue;

        /* 6-lane corridor spans [start - 16 .. start + len + 16] with 4-seg smooth tapers */
        int32_t s_lo = (int32_t)f.start_seg - 16;
        int32_t s_hi = (int32_t)(f.start_seg + f.len_segs) + 16;
        int32_t s = (int32_t)seg_idx;
        if (s < s_lo - 4 || s > s_hi + 4) continue;

        float b_val = 1.0f;
        if (s < s_lo) {
            b_val = smoothstep((float)(s - (s_lo - 4)) / 4.0f);
        } else if (s > s_hi) {
            b_val = smoothstep((float)((s_hi + 4) - s) / 4.0f);
        }
        if (b_val > best) best = b_val;
    }
    if (out_blend) *out_blend = best;
    return (best > 0.5f);
}

/* -------------------------------------------------------------------------
 * Per-Feature Analytical Profiles (Curvature, Grade, Width, Elevation, Bridge)
 * ------------------------------------------------------------------------- */
static float feat_curvature(FeatureKind k, uint32_t loc) {
    const float k90  = HALF_PI_F / (2.0f * ROAD_SEG_LEN);        /* 2 interior samples -> 90 deg */
    const float k270 = THREE_HALF_PI / (8.0f * ROAD_SEG_LEN);    /* 8 interior samples -> 270 deg */
    const float k90d = HALF_PI_F / (5.0f * ROAD_SEG_LEN);        /* 5 interior samples -> 90 deg */
    const float k45  = (PI_F * 0.25f) / (4.0f * ROAD_SEG_LEN);   /* 4 interior samples -> 45 deg */

    switch (k) {
        case FEAT_INTER_RIGHT:
        case FEAT_TJUNC_RIGHT:
            return (loc == 3u || loc == 4u) ? -k90 : 0.0f;
        case FEAT_INTER_LEFT:
        case FEAT_TJUNC_LEFT:
            return (loc == 3u || loc == 4u) ?  k90 : 0.0f;
        case FEAT_Y_FLYOVER_LEFT:
            return (loc >= 3u && loc <= 6u) ?  k45 : 0.0f;
        case FEAT_Y_UNDER_RIGHT:
            return (loc >= 3u && loc <= 6u) ? -k45 : 0.0f;
        case FEAT_TRUMPET_LOOP:
        case FEAT_CLOVER_LOOP:
            return (loc >= 4u && loc <= 11u) ? -k270 : 0.0f;
        case FEAT_TRUMPET_DIRECT:
        case FEAT_CLOVER_DIRECT:
            return (loc >= 2u && loc <= 6u) ? -k90d : 0.0f;
        default:
            return 0.0f;
    }
}

static float feat_grade(FeatureKind k, uint32_t loc) {
    const float g_loop_up =  7.5f / (8.0f * ROAD_SEG_LEN);
    const float g_loop_dn = -7.5f / (5.0f * ROAD_SEG_LEN);
    const float g_dir_up  =  7.5f / (5.0f * ROAD_SEG_LEN);
    const float g_dir_dn  = -7.5f / (5.0f * ROAD_SEG_LEN);
    const float g_y_up    =  7.2f / (5.0f * ROAD_SEG_LEN);
    const float g_y_dn    = -7.2f / (5.0f * ROAD_SEG_LEN);

    switch (k) {
        case FEAT_Y_FLYOVER_LEFT:
            if (loc >= 1u && loc <= 5u)  return g_y_up;
            if (loc >= 8u && loc <= 12u) return g_y_dn;
            return 0.0f;
        case FEAT_TRUMPET_LOOP:
        case FEAT_CLOVER_LOOP:
            if (loc >= 4u && loc <= 11u)  return g_loop_up;
            if (loc >= 16u && loc <= 20u) return g_loop_dn;
            return 0.0f;
        case FEAT_TRUMPET_DIRECT:
        case FEAT_CLOVER_DIRECT:
            if (loc >= 2u && loc <= 6u)  return g_dir_up;
            if (loc >= 9u && loc <= 13u) return g_dir_dn;
            return 0.0f;
        default:
            return 0.0f;
    }
}

static float feat_elev(FeatureKind k, uint32_t loc) {
    /* Exact trapezoidal integral of feat_grade from 0..loc */
    float y = 0.0f;
    for (uint32_t i = 0u; i < loc; i++) {
        y += 0.5f * (feat_grade(k, i) + feat_grade(k, i + 1u)) * ROAD_SEG_LEN;
    }
    if (y < 0.0f) y = 0.0f;
    return y;
}

static bool feat_is_bridge(FeatureKind k, uint32_t loc) {
    switch (k) {
        case FEAT_Y_FLYOVER_LEFT:
            return (loc >= 4u && loc <= 8u);
        case FEAT_TRUMPET_LOOP:
        case FEAT_CLOVER_LOOP:
            return (loc >= 12u && loc <= 15u);
        default:
            return false;
    }
}

static bool feat_is_oneway(FeatureKind k, uint32_t loc) {
    switch (k) {
        case FEAT_Y_FLYOVER_LEFT:
            return (loc >= 2u && loc <= 11u);
        case FEAT_TRUMPET_LOOP:
        case FEAT_CLOVER_LOOP:
            return (loc >= 4u && loc <= 11u);
        case FEAT_TRUMPET_DIRECT:
        case FEAT_CLOVER_DIRECT:
            return (loc >= 2u && loc <= 6u);
        default:
            return false;
    }
}

/* Ramp half-width override inside interchanges (smooth 3-seg exit/merge tapers!) */
static float feat_ramp_half_width(FeatureKind k, uint32_t loc, float base_hw) {
    switch (k) {
        case FEAT_TRUMPET_LOOP:
        case FEAT_CLOVER_LOOP:
            if (loc >= 4u && loc <= 11u) return ROAD_HALF_WIDTH_RAMP;
            if (loc == 2u) return lerpf(base_hw, ROAD_HALF_WIDTH_RAMP, 0.30f);
            if (loc == 3u) return lerpf(base_hw, ROAD_HALF_WIDTH_RAMP, 0.72f);
            if (loc == 12u) return lerpf(base_hw, ROAD_HALF_WIDTH_RAMP, 0.55f);
            if (loc == 13u) return lerpf(base_hw, ROAD_HALF_WIDTH_RAMP, 0.20f);
            return -1.0f;
        case FEAT_TRUMPET_DIRECT:
        case FEAT_CLOVER_DIRECT:
            if (loc >= 2u && loc <= 6u) return ROAD_HALF_WIDTH_RAMP + 0.5f;
            if (loc == 0u) return lerpf(base_hw, ROAD_HALF_WIDTH_RAMP + 0.5f, 0.25f);
            if (loc == 1u) return lerpf(base_hw, ROAD_HALF_WIDTH_RAMP + 0.5f, 0.68f);
            if (loc == 7u) return lerpf(base_hw, ROAD_HALF_WIDTH_RAMP + 0.5f, 0.45f);
            return -1.0f;
        case FEAT_Y_FLYOVER_LEFT:
            if (loc >= 3u && loc <= 10u) return ROAD_HALF_WIDTH_RAMP + 0.8f;
            if (loc == 1u) return lerpf(base_hw, ROAD_HALF_WIDTH_RAMP + 0.8f, 0.28f);
            if (loc == 2u) return lerpf(base_hw, ROAD_HALF_WIDTH_RAMP + 0.8f, 0.68f);
            if (loc == 11u) return lerpf(base_hw, ROAD_HALF_WIDTH_RAMP + 0.8f, 0.45f);
            return -1.0f;
        default:
            return -1.0f;
    }
}

/* -------------------------------------------------------------------------
 * Public O(1) Road Queries
 * ------------------------------------------------------------------------- */
float road_seg_half_width(uint32_t seed, uint32_t total_segs, uint32_t seg_idx) {
    /* 1. Start zone: 2-lane road immediately after start, tapering smoothly to 4-lane */
    float hw = ROAD_HALF_WIDTH_4L;

    if (total_segs == 0u) {
        /* Infinite road (title screen / garage): 2-lane for first 14 segs, then 4/6-lane */
        if (seg_idx <= 12u) {
            hw = ROAD_HALF_WIDTH_2L;
        } else if (seg_idx < 16u) {
            float t = smoothstep((float)(seg_idx - 12u) / 4.0f);
            hw = lerpf(ROAD_HALF_WIDTH_2L, ROAD_HALF_WIDTH_4L, t);
        }
    } else {
        /* Start: 2-lane through the opening turn (seg 0..21), widening to 4-lane over 21..25 */
        if (seg_idx <= 21u) {
            hw = ROAD_HALF_WIDTH_2L;
        } else if (seg_idx < 25u) {
            float t = smoothstep((float)(seg_idx - 21u) / 4.0f);
            hw = lerpf(ROAD_HALF_WIDTH_2L, ROAD_HALF_WIDTH_4L, t);
        }

        /* Finish: narrows back to 2-lane after the closing turn (last 24 segs) */
        if (total_segs >= 60u) {
            uint32_t fin_narrow_end = total_segs - 22u;
            uint32_t fin_narrow_beg = fin_narrow_end - 4u;
            if (seg_idx >= fin_narrow_end) {
                hw = ROAD_HALF_WIDTH_2L;
            } else if (seg_idx > fin_narrow_beg) {
                float t = smoothstep((float)(seg_idx - fin_narrow_beg) / 4.0f);
                hw = lerpf(hw, ROAD_HALF_WIDTH_2L, t);
            }
        }
    }

    /* 2. Busy 6-lane motorway corridors around multi-level interchanges */
    float busy_blend = 0.0f;
    in_busy_6lane_zone(seed, total_segs, seg_idx, &busy_blend);
    if (busy_blend > 0.001f && hw >= ROAD_HALF_WIDTH_4L - 0.1f) {
        hw = lerpf(hw, ROAD_HALF_WIDTH_6L, busy_blend);
    }

    /* 3. Interchange ramp narrowing (loops, direct ramps, elevated Y-flyovers) */
    RoadFeature f;
    if (road_query_feature(seed, total_segs, seg_idx, &f)) {
        float rhw = feat_ramp_half_width(f.kind, seg_idx - f.start_seg, hw);
        if (rhw > 0.0f) {
            hw = rhw;
        }
    }

    return hw;
}

RoadLaneKind road_seg_lane_kind(uint32_t seed, uint32_t total_segs, uint32_t seg_idx) {
    RoadFeature f;
    if (road_query_feature(seed, total_segs, seg_idx, &f)) {
        if (feat_is_oneway(f.kind, seg_idx - f.start_seg)) {
            return ROAD_LANES_RAMP;
        }
    }
    float hw = road_seg_half_width(seed, total_segs, seg_idx);
    if (hw >= 9.7f) return ROAD_LANES_6;
    if (hw >= 6.5f) return ROAD_LANES_4;
    return ROAD_LANES_2;
}

float road_seg_elev(uint32_t seed, uint32_t total_segs, uint32_t seg_idx) {
    RoadFeature f;
    if (road_query_feature(seed, total_segs, seg_idx, &f)) {
        return feat_elev(f.kind, seg_idx - f.start_seg);
    }
    return 0.0f;
}

bool road_seg_is_bridge(uint32_t seed, uint32_t total_segs, uint32_t seg_idx) {
    RoadFeature f;
    if (road_query_feature(seed, total_segs, seg_idx, &f)) {
        return feat_is_bridge(f.kind, seg_idx - f.start_seg);
    }
    return false;
}

bool road_seg_is_oneway(uint32_t seed, uint32_t total_segs, uint32_t seg_idx) {
    RoadFeature f;
    if (road_query_feature(seed, total_segs, seg_idx, &f)) {
        return feat_is_oneway(f.kind, seg_idx - f.start_seg);
    }
    return false;
}

static bool near_any_feature(uint32_t seed, uint32_t total_segs, uint32_t seg_idx, int radius) {
    for (int d = -radius; d <= radius; d++) {
        int64_t c = (int64_t)seg_idx + d;
        if (c >= 0 && road_query_feature(seed, total_segs, (uint32_t)c, NULL)) {
            return true;
        }
    }
    return false;
}

static bool near_gas_station(uint32_t seed, uint32_t total_segs, uint32_t seg_idx, int radius) {
    for (int d = -radius; d <= radius; d++) {
        int64_t c = (int64_t)seg_idx + d;
        if (c >= 0 && road_is_gas_station_seg(seed, total_segs, (uint32_t)c)) return true;
    }
    return false;
}

static uint32_t gantry_seg_in_block(uint32_t seed, uint32_t block_idx) {
    uint32_t h = hash_2d(seed ^ 0x6A474123u, block_idx);
    return block_idx * 78u + 14u + (h % 24u);
}

bool road_is_gantry_seg(uint32_t seed, uint32_t total_segs, uint32_t seg_idx) {
    /* Place advance motorway gantries 6 segments (120m) before every multi-level interchange! */
    RoadFeature f;
    if (road_query_feature(seed, total_segs, seg_idx + 6u, &f)) {
        if (is_interchange_kind(f.kind) && f.start_seg == seg_idx + 6u) {
            return true;
        }
    }
    if (seg_idx < 26u) return false;
    if (total_segs > 0u && seg_idx + 28u >= total_segs) return false;
    uint32_t block = (seg_idx >= 12u) ? ((seg_idx - 12u) / 78u) : 0u;
    bool hit = (gantry_seg_in_block(seed, block) == seg_idx) ||
               (block > 0u && gantry_seg_in_block(seed, block - 1u) == seg_idx);
    if (!hit) return false;
    if (near_gas_station(seed, total_segs, seg_idx, 8)) return false;
    if (near_any_feature(seed, total_segs, seg_idx, 4)) return false;
    return true;
}

float road_seg_pullout_width(uint32_t seed, uint32_t total_segs, uint32_t seg_idx) {
    float best = 0.0f;
    for (int d = -3; d <= 3; d++) {
        int64_t check = (int64_t)seg_idx + d;
        if (check >= 0 && road_is_gas_station_seg(seed, total_segs, (uint32_t)check)) {
            int ad = (d < 0) ? -d : d;
            float w = (ad <= 1) ? ROAD_PULLOUT_EXTRA : ((ad == 2) ? ROAD_PULLOUT_EXTRA * 0.65f : ROAD_PULLOUT_EXTRA * 0.25f);
            if (w > best) best = w;
        }
    }
    return best;
}

static float node_curvature(uint32_t seed, uint32_t node_idx) {
    if (node_idx < 2u) return 0.0f;
    uint32_t h = hash_2d(seed ^ 0x2C0A4B11u, node_idx);
    if ((h & 0xFFu) < 50u) return 0.0f;
    float v = hash_fs1(hash_u32(h));
    float mag = 0.26f + 0.74f * fabsf(v);
    float signed_v = (v >= 0.0f) ? mag : -mag;
    return signed_v * 0.0068f;
}

static float node_grade(uint32_t seed, uint32_t node_idx) {
    if (node_idx < 2u) return 0.0f;
    uint32_t h = hash_2d(seed ^ 0x6F1E9327u, node_idx);
    if ((h & 0xFFu) < 56u) return 0.0f;
    float v = hash_fs1(hash_u32(h));
    return v * 0.065f;
}

float road_seg_curvature(uint32_t seed, uint32_t total_segs, uint32_t seg_idx) {
    /* Exact analytical curvature inside turning intersections & multi-level interchanges */
    RoadFeature f;
    if (road_query_feature(seed, total_segs, seg_idx, &f)) {
        return feat_curvature(f.kind, seg_idx - f.start_seg);
    }
    /* Keep straight lead-in / lead-out around features, start, finish, and gas stations */
    if (seg_idx < 8u) return 0.0f;
    if (total_segs > 0u && seg_idx + 14u >= total_segs) return 0.0f;
    if (road_seg_pullout_width(seed, total_segs, seg_idx) > 0.01f) return 0.0f;
    if (near_any_feature(seed, total_segs, seg_idx, 3)) return 0.0f;

    uint32_t n0 = seg_idx / MACRO_STEP;
    float t = smoothstep((float)(seg_idx % MACRO_STEP) / (float)MACRO_STEP);
    float k0 = node_curvature(seed, n0);
    float k1 = node_curvature(seed, n0 + 1u);
    float base_k = k0 + (k1 - k0) * t;

    float phase = (float)seg_idx * 0.19f + hash_f01(seed ^ 0x11223344u) * 6.2831853f;
    float weave = sinf(phase) * 0.0012f;
    return base_k + weave;
}

float road_seg_grade(uint32_t seed, uint32_t total_segs, uint32_t seg_idx) {
    RoadFeature f;
    if (road_query_feature(seed, total_segs, seg_idx, &f)) {
        return feat_grade(f.kind, seg_idx - f.start_seg);
    }
    if (seg_idx < 8u) return 0.0f;
    if (total_segs > 0u && seg_idx + 14u >= total_segs) return 0.0f;
    if (road_seg_pullout_width(seed, total_segs, seg_idx) > 0.01f) return 0.0f;
    if (near_any_feature(seed, total_segs, seg_idx, 3)) return 0.0f;

    uint32_t n0 = seg_idx / MACRO_STEP;
    float t = smoothstep((float)(seg_idx % MACRO_STEP) / (float)MACRO_STEP);
    float g0 = node_grade(seed, n0);
    float g1 = node_grade(seed, n0 + 1u);
    return g0 + (g1 - g0) * t;
}

/* -------------------------------------------------------------------------
 * Roadside Props (respects dynamic road half_width and clears interchanges)
 * ------------------------------------------------------------------------- */
static void fill_props(RoadSample *s, uint32_t seed, uint32_t total_segs, BiomeId biome) {
    const BiomeConfig *bc = biome_get(biome);
    for (int i = 0; i < ROAD_MAX_PROPS_PER_SEG; i++) {
        s->props[i].kind = PROP_NONE;
    }

    float hw = s->half_width;
    bool in_feat = (s->feature_kind != FEAT_NONE) || near_any_feature(seed, total_segs, s->seg_idx, 3);
    bool clear_all   = in_feat || s->is_depot_end || s->is_bridge || (s->elev > 0.3f);
    bool clear_right = clear_all || (s->pullout_width > 0.1f) || s->is_gas_sign || s->is_gantry;
    bool clear_left  = clear_all || s->is_gantry;

    for (int side = 0; side < 2; side++) {
        if (side == 0 && clear_left) continue;
        if (side == 1 && clear_right) continue;
        uint32_t h = hash_3d(seed ^ 0xA11CE55u, s->seg_idx, (uint32_t)side);
        float roll = hash_f01(h);
        float r2   = hash_f01(hash_u32(h + 1u));
        float r3   = hash_f01(hash_u32(h + 2u));
        float r4   = hash_f01(hash_u32(h + 3u));

        if (roll < 0.032f && s->seg_idx > 12u) {
            s->props[side].kind    = PROP_BARN;
            float dist = hw + ROAD_SHOULDER_WIDTH + 9.5f + r2 * 6.5f;
            s->props[side].lateral = (side == 0) ? -dist : dist;
            s->props[side].scale   = 0.90f + r3 * 0.22f;
            s->props[side].yaw     = (side == 0) ? HALF_PI_F : -HALF_PI_F;
        } else if (roll < 0.072f && s->seg_idx > 10u) {
            s->props[side].kind    = PROP_CABIN;
            float dist = hw + ROAD_SHOULDER_WIDTH + 8.5f + r2 * 6.0f;
            s->props[side].lateral = (side == 0) ? -dist : dist;
            s->props[side].scale   = 0.90f + r3 * 0.25f;
            s->props[side].yaw     = (side == 0) ? HALF_PI_F : -HALF_PI_F;
        } else if (roll < 0.072f + bc->tree_density * 0.45f) {
            s->props[side].kind    = PROP_PINE;
            float dist = hw + ROAD_SHOULDER_WIDTH + 2.8f + r2 * 13.0f;
            s->props[side].lateral = (side == 0) ? -dist : dist;
            s->props[side].scale   = 0.85f + r3 * 0.55f;
            s->props[side].yaw     = r4 * 6.2831853f;
        } else if (roll < 0.072f + bc->tree_density * 0.78f) {
            s->props[side].kind    = PROP_BIRCH;
            float dist = hw + ROAD_SHOULDER_WIDTH + 2.5f + r2 * 11.5f;
            s->props[side].lateral = (side == 0) ? -dist : dist;
            s->props[side].scale   = 0.85f + r3 * 0.45f;
            s->props[side].yaw     = r4 * 6.2831853f;
        } else if (roll < 0.072f + bc->tree_density * 0.92f) {
            s->props[side].kind    = PROP_BUSH;
            float dist = hw + 2.2f + r2 * 5.5f;
            s->props[side].lateral = (side == 0) ? -dist : dist;
            s->props[side].scale   = 0.80f + r3 * 0.60f;
            s->props[side].yaw     = r4 * 6.2831853f;
        } else if (roll < 0.072f + bc->tree_density * 0.92f + bc->rock_density * 0.55f) {
            s->props[side].kind    = PROP_ROCK;
            float dist = hw + ROAD_SHOULDER_WIDTH + 2.0f + r2 * 9.0f;
            s->props[side].lateral = (side == 0) ? -dist : dist;
            s->props[side].scale   = 0.75f + r3 * 0.85f;
            s->props[side].yaw     = r4 * 6.2831853f;
        }
    }

    /* Slot 2: Steel highway guardrails on outside of bends & loop ramps, or utility poles */
    if (!s->is_bridge && !s->is_depot_end) {
        if (fabsf(s->curvature) > 0.0036f && s->pullout_width < 0.1f &&
            !is_intersection_kind(s->feature_kind)) {
            bool on_right = (s->curvature > 0.0f);
            bool blocked  = (on_right && (s->no_skirt_right || s->is_gas_sign || s->is_gantry)) ||
                            (!on_right && (s->no_skirt_left || s->is_gantry));
            if (!blocked) {
                s->props[2].kind    = PROP_GUARDRAIL;
                float lat = hw + 0.95f;
                s->props[2].lateral = on_right ? lat : -lat;
                s->props[2].scale   = 1.0f;
                s->props[2].yaw     = 0.0f;
            }
        } else if (!clear_left && (s->seg_idx % 4u) == 0u) {
            s->props[2].kind    = PROP_POLE;
            s->props[2].lateral = -(hw + 2.9f);
            s->props[2].scale   = 1.0f;
            s->props[2].yaw     = 0.0f;
        } else if (!clear_all) {
            uint32_t h2 = hash_2d(seed ^ 0x5EEDB05Au, s->seg_idx);
            if ((h2 & 3u) == 0u) {
                int bside = (int)((h2 >> 2) & 1u);
                if (!(bside == 1 && clear_right) && !(bside == 0 && clear_left)) {
                    s->props[2].kind    = PROP_BUSH;
                    float dist = hw + 2.1f + hash_f01(hash_u32(h2)) * 3.2f;
                    s->props[2].lateral = (bside == 0) ? -dist : dist;
                    s->props[2].scale   = 0.75f + hash_f01(hash_u32(h2 + 5u)) * 0.45f;
                    s->props[2].yaw     = hash_f01(hash_u32(h2 + 9u)) * 6.2831853f;
                }
            }
        }
    }
}

static void populate_sample_meta(RoadSample *s, uint32_t seed, uint32_t total_segs, BiomeId biome, uint32_t seg_idx) {
    RoadFeature f;
    bool has_feat = road_query_feature(seed, total_segs, seg_idx, &f);

    s->seg_idx        = seg_idx;
    s->feature_kind   = has_feat ? f.kind : FEAT_NONE;
    s->curvature      = road_seg_curvature(seed, total_segs, seg_idx);
    s->grade          = road_seg_grade(seed, total_segs, seg_idx);
    s->pitch          = atanf(s->grade);
    s->half_width     = road_seg_half_width(seed, total_segs, seg_idx);
    s->lane_kind      = road_seg_lane_kind(seed, total_segs, seg_idx);
    s->elev           = road_seg_elev(seed, total_segs, seg_idx);
    s->is_bridge      = road_seg_is_bridge(seed, total_segs, seg_idx);
    s->is_oneway      = road_seg_is_oneway(seed, total_segs, seg_idx);
    s->pullout_width  = road_seg_pullout_width(seed, total_segs, seg_idx);
    s->is_gas_station = road_is_gas_station_seg(seed, total_segs, seg_idx);
    s->is_gas_sign    = road_is_gas_sign_seg(seed, total_segs, seg_idx);
    s->is_depot_end   = (total_segs > 0u && seg_idx == total_segs);
    s->is_gantry      = road_is_gantry_seg(seed, total_segs, seg_idx);
    s->no_skirt_left  = false;
    s->no_skirt_right = false;

    /* Suppress grass skirts inside intersections and ramp split/merge zones */
    if (has_feat) {
        uint32_t loc = seg_idx - f.start_seg;
        if (is_intersection_kind(f.kind)) {
            if (loc >= 2u && loc <= 5u) {
                s->no_skirt_left  = true;
                s->no_skirt_right = true;
            }
        } else if (f.kind == FEAT_CLOVER_LOOP || f.kind == FEAT_TRUMPET_LOOP) {
            if (loc >= 2u && loc <= 4u) s->no_skirt_left = true;
            if (loc >= 11u && loc <= 15u) {
                s->no_skirt_left  = true;
                s->no_skirt_right = true;
            }
        } else if (f.kind == FEAT_CLOVER_DIRECT || f.kind == FEAT_TRUMPET_DIRECT) {
            if (loc >= 1u && loc <= 3u) s->no_skirt_left = true;
            if (loc >= 6u && loc <= 8u) s->no_skirt_left = true;
        } else if (f.kind == FEAT_Y_FLYOVER_LEFT) {
            if (loc >= 1u && loc <= 3u) s->no_skirt_right = true;
        } else if (f.kind == FEAT_Y_UNDER_RIGHT) {
            if (loc >= 1u && loc <= 4u) s->no_skirt_left = true;
        }
    }

    fill_props(s, seed, total_segs, biome);
}

/* -------------------------------------------------------------------------
 * Secondary 3D Geometry Builder (Intersections, Y, Trumpet, Cloverleaf)
 * Uses exact canonical-to-window rigid transform so geometry NEVER pops or drifts!
 * ------------------------------------------------------------------------- */
typedef struct {
    float wx_ref, wy_ref, wz_ref;
    float cx_ref, cy_ref, cz_ref;
    float dyaw, cd, sd;
} FeatXform;

static void xform_pt(const FeatXform *xf, float fx, float fy, float fz, float fyaw,
                     float out_pos[3], float *out_yaw) {
    float dx = fx - xf->cx_ref;
    float dz = fz - xf->cz_ref;
    out_pos[0] = xf->wx_ref + dx * xf->cd + dz * xf->sd;
    out_pos[1] = xf->wy_ref + (fy - xf->cy_ref);
    out_pos[2] = xf->wz_ref - dx * xf->sd + dz * xf->cd;
    if (out_yaw) *out_yaw = fyaw + xf->dyaw;
}

static void add_straight_strip(
    RoadWindow *rw, const FeatXform *xf,
    float x0, float y0, float z0,
    float x1, float y1, float z1,
    float half_w, RoadLaneKind lane_kind, bool is_bridge, int num_pts
) {
    if (rw->extra_strip_count >= ROAD_MAX_EXTRA_STRIPS) return;
    if (num_pts < 2) num_pts = 2;
    if (num_pts > ROAD_EXTRA_MAX_PTS) num_pts = ROAD_EXTRA_MAX_PTS;

    RoadExtraStrip *st = &rw->extra_strips[rw->extra_strip_count++];
    st->count     = (uint8_t)num_pts;
    st->lane_kind = lane_kind;
    st->is_bridge = is_bridge;

    float fyaw = atan2f(x1 - x0, z1 - z0);
    for (int i = 0; i < num_pts; i++) {
        float t = (float)i / (float)(num_pts - 1);
        float fx = lerpf(x0, x1, t);
        float fy = lerpf(y0, y1, t);
        float fz = lerpf(z0, z1, t);
        xform_pt(xf, fx, fy, fz, fyaw, st->pts[i].pos, &st->pts[i].yaw);
        st->pts[i].half_width = half_w;
    }
}

/* Circular arc in feature XZ plane:
 * p(a) = (cx + R * cos(a), cz + R * sin(a))
 * Tangent direction increases with `a` when ang_end > ang_start. */
static void add_arc_strip(
    RoadWindow *rw, const FeatXform *xf,
    float cx, float cz, float radius,
    float ang_start, float ang_end,
    float y_start, float y_end,
    float half_w, RoadLaneKind lane_kind, bool is_bridge, int num_pts
) {
    if (rw->extra_strip_count >= ROAD_MAX_EXTRA_STRIPS) return;
    if (num_pts < 3) num_pts = 3;
    if (num_pts > ROAD_EXTRA_MAX_PTS) num_pts = ROAD_EXTRA_MAX_PTS;

    RoadExtraStrip *st = &rw->extra_strips[rw->extra_strip_count++];
    st->count     = (uint8_t)num_pts;
    st->lane_kind = lane_kind;
    st->is_bridge = is_bridge;

    float dir = (ang_end >= ang_start) ? 1.0f : -1.0f;
    for (int i = 0; i < num_pts; i++) {
        float t = (float)i / (float)(num_pts - 1);
        float a = lerpf(ang_start, ang_end, t);
        float fx = cx + cosf(a) * radius;
        float fz = cz + sinf(a) * radius;
        float fy = lerpf(y_start, y_end, smoothstep(t));
        /* Tangent vector: d/dt = dir * (-sin(a), cos(a)) -> yaw = atan2(tx, tz) */
        float tx = -sinf(a) * dir;
        float tz =  cosf(a) * dir;
        float fyaw = atan2f(tx, tz);
        xform_pt(xf, fx, fy, fz, fyaw, st->pts[i].pos, &st->pts[i].yaw);
        st->pts[i].half_width = half_w;
    }
}

static void add_pier(RoadWindow *rw, const FeatXform *xf, float fx, float fy_base, float fz, float fyaw, float height) {
    if (rw->bridge_pier_count >= ROAD_MAX_BRIDGE_PIERS) return;
    RoadBridgePier *p = &rw->bridge_piers[rw->bridge_pier_count++];
    xform_pt(xf, fx, fy_base, fz, fyaw, p->pos, &p->yaw);
    p->height = height;
}

static void add_extra_prop(RoadWindow *rw, const FeatXform *xf,
                           float fx, float fy, float fz, float fyaw,
                           float sx, float sy, ExtraPropKind kind) {
    if (rw->extra_prop_count >= ROAD_MAX_EXTRA_PROPS) return;
    RoadExtraProp *ep = &rw->extra_props[rw->extra_prop_count++];
    xform_pt(xf, fx, fy, fz, fyaw, ep->pos, &ep->yaw);
    ep->scale_x = sx;
    ep->scale_y = sy;
    ep->kind    = kind;
}

static void compute_canonical_pose(FeatureKind k, uint32_t loc,
                                   float *ox, float *oy, float *oz, float *oyaw) {
    float x = 0.0f, y = 0.0f, z = 0.0f, yaw = 0.0f;
    for (uint32_t i = 0u; i < loc; i++) {
        float k0 = feat_curvature(k, i);
        float k1 = feat_curvature(k, i + 1u);
        float g0 = feat_grade(k, i);
        float g1 = feat_grade(k, i + 1u);
        float mid_yaw = yaw + 0.5f * (k0 + k1) * ROAD_SEG_LEN * 0.5f;
        float mid_g   = 0.5f * (g0 + g1);
        yaw += 0.5f * (k0 + k1) * ROAD_SEG_LEN;
        x   += sinf(mid_yaw) * ROAD_SEG_LEN;
        y   += mid_g * ROAD_SEG_LEN;
        z   += cosf(mid_yaw) * ROAD_SEG_LEN;
    }
    *ox = x; *oy = y; *oz = z; *oyaw = yaw;
}

static void emit_feature_geometry(RoadWindow *rw, const RoadFeature *f, const RoadSample *ref_s) {
    uint32_t ref_loc = ref_s->seg_idx - f->start_seg;
    FeatXform xf;
    compute_canonical_pose(f->kind, ref_loc, &xf.cx_ref, &xf.cy_ref, &xf.cz_ref, &xf.dyaw);
    xf.wx_ref = ref_s->pos[0];
    xf.wy_ref = ref_s->pos[1];
    xf.wz_ref = ref_s->pos[2];
    xf.dyaw   = ref_s->yaw - xf.dyaw;
    xf.cd     = cosf(xf.dyaw);
    xf.sd     = sinf(xf.dyaw);

    /* Query road width at the feature entry for matching crossroad legs */
    float hw_entry = road_seg_half_width(rw->seed, rw->total_segs, f->start_seg);
    RoadLaneKind lk_entry = (hw_entry >= 9.7f) ? ROAD_LANES_6 : ((hw_entry >= 6.5f) ? ROAD_LANES_4 : ROAD_LANES_2);

    switch (f->kind) {
        /* -------------------------------------------------------------
         * 1. 4-Way Crossroads & T-Junctions (real 90-degree turns!)
         *    Incoming along +Z from z=0..40, curve from local 2..5
         *    to (+-37.66, 0, 77.66). Intersection hub at C = (0, 0, 77.66).
         * ------------------------------------------------------------- */
        case FEAT_INTER_RIGHT:
        case FEAT_INTER_LEFT:
        case FEAT_TJUNC_RIGHT:
        case FEAT_TJUNC_LEFT: {
            bool is_right = (f->kind == FEAT_INTER_RIGHT || f->kind == FEAT_TJUNC_RIGHT);
            bool is_tjunc = (f->kind == FEAT_TJUNC_RIGHT || f->kind == FEAT_TJUNC_LEFT);
            /* Remember: Right = -X, Left = +X */
            float turn_x = is_right ? -1.0f : 1.0f;
            float hub_z  = 77.66f;

            /* Opposite crossing road leg (extends past hub away from our turn direction) */
            float cross_start_x = turn_x * (hw_entry + 10.5f);
            float cross_end_x   = -turn_x * 115.0f;
            add_straight_strip(rw, &xf,
                cross_start_x, -0.02f, hub_z,
                cross_end_x,   -0.02f, hub_z,
                hw_entry, lk_entry, false, 6);

            if (!is_tjunc) {
                /* 4-way crossroad: straight continuation leg going ahead past hub */
                add_straight_strip(rw, &xf,
                    0.0f, -0.02f, 56.0f,
                    0.0f, -0.02f, hub_z + 115.0f,
                    hw_entry, lk_entry, false, 6);
            } else {
                /* T-junction: prominent yellow/black chevron barricade directly ahead! */
                float bar_yaw = is_right ? 0.0f : PI_F;
                add_extra_prop(rw, &xf, 0.0f, 0.0f, hub_z + hw_entry + 2.5f, bar_yaw,
                    1.25f, 1.15f, EXTRA_PROP_CHEVRON_WALL);
                add_extra_prop(rw, &xf, turn_x * 11.0f, 0.0f, hub_z + hw_entry + 2.5f, bar_yaw,
                    1.0f, 1.0f, EXTRA_PROP_CHEVRON_WALL);
            }

            /* Corner traffic lights facing approaching & crossing traffic */
            float tl_off = hw_entry + 1.8f;
            add_extra_prop(rw, &xf, -tl_off, 0.0f, hub_z - hw_entry - 4.0f, 0.0f,
                1.0f, 1.0f, EXTRA_PROP_TRAFFIC_LIGHT);
            add_extra_prop(rw, &xf,  tl_off, 0.0f, hub_z + hw_entry + 4.0f, PI_F,
                1.0f, 1.0f, EXTRA_PROP_TRAFFIC_LIGHT);

            /* Advance turn warning sign on right roadside at z = 14m */
            add_extra_prop(rw, &xf, -(hw_entry + 2.8f), 0.0f, 14.0f,
                is_right ? 0.0f : PI_F, 1.0f, 1.0f, EXTRA_PROP_SIGN_TURN);
            break;
        }

        /* -------------------------------------------------------------
         * 2. Cloverleaf Interchange — 270 deg Loop Route
         *    Hub at H = (0, 0, 33.88). Lower 6L along Z (y=0),
         *    Upper 6L along X (y=7.5m). Our route drives under bridge
         *    at (0,0,33.88), loops 270 deg in NW/right (-X,+Z) quadrant
         *    climbing 0->7.5m, and crosses OVER bridge heading +X!
         * ------------------------------------------------------------- */
        case FEAT_CLOVER_LOOP: {
            float hz = 33.88f;
            float H  = 7.50f;
            float R  = 34.0f;
            float RO = 76.0f;

            /* 1. Continuing lower 6-lane highway straight past off-ramp */
            add_straight_strip(rw, &xf,
                0.0f, 0.0f, 56.0f,
                0.0f, 0.0f, hz + 150.0f,
                ROAD_HALF_WIDTH_6L, ROAD_LANES_6, false, 6);

            /* 2. West (-X) half of upper crossing 6-lane highway meeting our loop exit at (-26.12, 7.5, hz) */
            add_straight_strip(rw, &xf,
                -150.0f, 0.0f, hz,
                -68.0f,  H,    hz,
                ROAD_HALF_WIDTH_6L, ROAD_LANES_6, false, 5);
            add_straight_strip(rw, &xf,
                -68.0f,  H, hz,
                -26.0f,  H, hz,
                ROAD_HALF_WIDTH_6L, ROAD_LANES_6, true, 4);

            /* 3. Other 3 cloverleaf 270-deg inner loops (NE, SW, SE quadrants) */
            /* NE loop (+X, +Z): (R, hz, H) -> (0, hz+R, 0) */
            add_arc_strip(rw, &xf, +R, hz + R, R, -HALF_PI_F, PI_F, H, 0.0f,
                ROAD_HALF_WIDTH_RAMP, ROAD_LANES_RAMP, false, 12);
            /* SW loop (-X, -Z): (-R, hz, H) -> (0, hz-R, 0) */
            add_arc_strip(rw, &xf, -R, hz - R, R, HALF_PI_F, 2.0f * PI_F, H, 0.0f,
                ROAD_HALF_WIDTH_RAMP, ROAD_LANES_RAMP, false, 12);
            /* SE loop (+X, -Z): (0, hz-R, 0) -> (+R, hz, H) */
            add_arc_strip(rw, &xf, +R, hz - R, R, -PI_F, HALF_PI_F, 0.0f, H,
                ROAD_HALF_WIDTH_RAMP, ROAD_LANES_RAMP, false, 12);

            /* 4. 4 Outer sweeping 90-deg direct right-turn ramps around the 4 leaves! */
            /* SW outer ramp */
            add_arc_strip(rw, &xf, -RO, hz - RO, RO - 6.0f, 0.0f, HALF_PI_F, 0.0f, H,
                ROAD_HALF_WIDTH_RAMP, ROAD_LANES_RAMP, false, 9);
            /* NW outer ramp */
            add_arc_strip(rw, &xf, -RO, hz + RO, RO - 6.0f, -HALF_PI_F, 0.0f, H, 0.0f,
                ROAD_HALF_WIDTH_RAMP, ROAD_LANES_RAMP, false, 9);
            /* NE outer ramp */
            add_arc_strip(rw, &xf, +RO, hz + RO, RO - 6.0f, PI_F, THREE_HALF_PI, 0.0f, H,
                ROAD_HALF_WIDTH_RAMP, ROAD_LANES_RAMP, false, 9);
            /* SE outer ramp */
            add_arc_strip(rw, &xf, +RO, hz - RO, RO - 6.0f, HALF_PI_F, PI_F, H, 0.0f,
                ROAD_HALF_WIDTH_RAMP, ROAD_LANES_RAMP, false, 9);

            /* Concrete bridge piers flanking the 6-lane lower highway under upper bridge */
            for (int side = -1; side <= 1; side += 2) {
                float px = (float)side * 14.2f;
                add_pier(rw, &xf, px, 0.0f, hz - 7.0f, 0.0f, H - 0.3f);
                add_pier(rw, &xf, px, 0.0f, hz + 7.0f, 0.0f, H - 0.3f);
                float px2 = (float)side * 25.0f;
                add_pier(rw, &xf, px2, 0.0f, hz - 7.0f, 0.0f, H - 0.3f);
                add_pier(rw, &xf, px2, 0.0f, hz + 7.0f, 0.0f, H - 0.3f);
            }
            /* Exit directional sign before off-ramp */
            add_extra_prop(rw, &xf, -(ROAD_HALF_WIDTH_6L + 2.5f), 0.0f, 48.0f, 0.0f,
                1.0f, 1.0f, EXTRA_PROP_SIGN_TURN);
            break;
        }

        /* -------------------------------------------------------------
         * 3. Cloverleaf Interchange — Direct Outer 90-deg Right Ramp
         *    Our route peels right at z=20, climbs 0->7.5m to (-74.65, 7.5, 94.65).
         *    Hub at H = (0, 0, 94.65).
         * ------------------------------------------------------------- */
        case FEAT_CLOVER_DIRECT: {
            float hz = 94.65f;
            float H  = 7.50f;
            float R  = 29.0f;
            float RO = 74.0f;

            /* 1. Continuing lower 6-lane highway straight under bridge */
            add_straight_strip(rw, &xf,
                0.0f, 0.0f, 20.0f,
                0.0f, 0.0f, hz + 135.0f,
                ROAD_HALF_WIDTH_6L, ROAD_LANES_6, false, 8);

            /* 2. Upper crossing 6-lane bridge spanning from our merge (-74.65) across (0,hz) to +135 */
            add_straight_strip(rw, &xf,
                -74.65f, H, hz,
                +55.0f,  H, hz,
                ROAD_HALF_WIDTH_6L, ROAD_LANES_6, true, 8);
            add_straight_strip(rw, &xf,
                +55.0f,  H,    hz,
                +145.0f, 0.0f, hz,
                ROAD_HALF_WIDTH_6L, ROAD_LANES_6, false, 5);

            /* 3. All 4 cloverleaf inner 270-deg loops nestled inside our outer ramp! */
            /* SW loop (-X, -Z): (-R, hz, H) -> (0, hz-R, 0) */
            add_arc_strip(rw, &xf, -R, hz - R, R, HALF_PI_F, 2.0f * PI_F, H, 0.0f,
                ROAD_HALF_WIDTH_RAMP, ROAD_LANES_RAMP, false, 11);
            /* NW loop (-X, +Z): (0, hz+R, 0) -> (-R, hz, H) */
            add_arc_strip(rw, &xf, -R, hz + R, R, 0.0f, THREE_HALF_PI, 0.0f, H,
                ROAD_HALF_WIDTH_RAMP, ROAD_LANES_RAMP, false, 11);
            /* NE loop (+X, +Z): (+R, hz, H) -> (0, hz+R, 0) */
            add_arc_strip(rw, &xf, +R, hz + R, R, -HALF_PI_F, PI_F, H, 0.0f,
                ROAD_HALF_WIDTH_RAMP, ROAD_LANES_RAMP, false, 11);
            /* SE loop (+X, -Z): (0, hz-R, 0) -> (+R, hz, H) */
            add_arc_strip(rw, &xf, +R, hz - R, R, -PI_F, HALF_PI_F, 0.0f, H,
                ROAD_HALF_WIDTH_RAMP, ROAD_LANES_RAMP, false, 11);

            /* 4. The other 3 outer direct 90-deg ramps */
            add_arc_strip(rw, &xf, -RO, hz + RO, RO - 5.0f, -HALF_PI_F, 0.0f, H, 0.0f,
                ROAD_HALF_WIDTH_RAMP, ROAD_LANES_RAMP, false, 9);
            add_arc_strip(rw, &xf, +RO, hz + RO, RO - 5.0f, PI_F, THREE_HALF_PI, 0.0f, H,
                ROAD_HALF_WIDTH_RAMP, ROAD_LANES_RAMP, false, 9);
            add_arc_strip(rw, &xf, +RO, hz - RO, RO - 5.0f, HALF_PI_F, PI_F, H, 0.0f,
                ROAD_HALF_WIDTH_RAMP, ROAD_LANES_RAMP, false, 9);

            for (int side = -1; side <= 1; side += 2) {
                float px = (float)side * 14.2f;
                add_pier(rw, &xf, px, 0.0f, hz - 7.0f, 0.0f, H - 0.3f);
                add_pier(rw, &xf, px, 0.0f, hz + 7.0f, 0.0f, H - 0.3f);
                float px2 = (float)side * 28.0f;
                add_pier(rw, &xf, px2, 0.0f, hz - 7.0f, 0.0f, H - 0.3f);
                add_pier(rw, &xf, px2, 0.0f, hz + 7.0f, 0.0f, H - 0.3f);
            }
            add_extra_prop(rw, &xf, -(ROAD_HALF_WIDTH_6L + 2.5f), 0.0f, 10.0f, 0.0f,
                1.0f, 1.0f, EXTRA_PROP_SIGN_TURN);
            break;
        }

        /* -------------------------------------------------------------
         * 4. Trumpet Interchange — 270 deg Trumpet Bell Loop (middle screenshot!)
         *    3-way T-interchange: main 6L highway along Z, branch 4L/6L along +X!
         *    Our route passes under bridge at (0,0,33.88), loops 270 deg in (-X,+Z),
         *    and crosses OVER bridge heading +X onto the branch highway!
         * ------------------------------------------------------------- */
        case FEAT_TRUMPET_LOOP: {
            float hz = 33.88f;
            float H  = 7.50f;
            float RO = 74.0f;

            /* 1. Continuing straight 6-lane main highway */
            add_straight_strip(rw, &xf,
                0.0f, 0.0f, 56.0f,
                0.0f, 0.0f, hz + 150.0f,
                ROAD_HALF_WIDTH_6L, ROAD_LANES_6, false, 7);

            /* 2. Sweeping outer direct ramp (south approach -> east branch) */
            add_arc_strip(rw, &xf, +RO, hz - RO, RO - 4.0f, HALF_PI_F, PI_F, H, 0.0f,
                ROAD_HALF_WIDTH_RAMP, ROAD_LANES_RAMP, false, 10);

            /* 3. Sweeping northern direct slip ramp (east branch -> north main) */
            add_arc_strip(rw, &xf, +RO, hz + RO, RO - 4.0f, PI_F, THREE_HALF_PI, 0.0f, H,
                ROAD_HALF_WIDTH_RAMP, ROAD_LANES_RAMP, false, 10);

            /* 4. Return inner loop ramp on opposite side of trumpet bell */
            add_arc_strip(rw, &xf, -34.0f, hz - 34.0f, 34.0f, HALF_PI_F, 2.0f * PI_F, H, 0.0f,
                ROAD_HALF_WIDTH_RAMP, ROAD_LANES_RAMP, false, 10);

            for (int side = -1; side <= 1; side += 2) {
                float px = (float)side * 14.2f;
                add_pier(rw, &xf, px, 0.0f, hz - 6.5f, 0.0f, H - 0.3f);
                add_pier(rw, &xf, px, 0.0f, hz + 6.5f, 0.0f, H - 0.3f);
            }
            add_pier(rw, &xf, -25.0f, 0.0f, hz, 0.0f, H - 0.3f);
            add_pier(rw, &xf, +25.0f, 0.0f, hz, 0.0f, H - 0.3f);

            add_extra_prop(rw, &xf, -(ROAD_HALF_WIDTH_6L + 2.5f), 0.0f, 48.0f, 0.0f,
                1.0f, 1.0f, EXTRA_PROP_SIGN_TURN);
            break;
        }

        /* -------------------------------------------------------------
         * 5. Trumpet Interchange — Direct Outer 90-deg Right Ramp
         *    Branch highway extends along -X; trumpet loop sits on +X side!
         * ------------------------------------------------------------- */
        case FEAT_TRUMPET_DIRECT: {
            float hz = 94.65f;
            float H  = 7.50f;
            float R  = 30.0f;
            float RO = 74.0f;

            /* 1. Continuing straight 6-lane main highway passing under bridge */
            add_straight_strip(rw, &xf,
                0.0f, 0.0f, 20.0f,
                0.0f, 0.0f, hz + 145.0f,
                ROAD_HALF_WIDTH_6L, ROAD_LANES_6, false, 8);

            /* 2. Elevated bridge deck from our merge (-74.65) over (0,hz) into the trumpet bell (+30) */
            add_straight_strip(rw, &xf,
                -74.65f, H, hz,
                +30.0f,  H, hz,
                ROAD_HALF_WIDTH_4L, ROAD_LANES_4, true, 7);

            /* 3. Iconic 270-deg trumpet bell loop on the +X side descending 7.5m -> 0m */
            add_arc_strip(rw, &xf, +R, hz + R, R, -HALF_PI_F, PI_F, H, 0.0f,
                ROAD_HALF_WIDTH_RAMP, ROAD_LANES_RAMP, false, 12);

            /* 4. Northern sweeping outer ramp (-X branch -> +Z main highway) */
            add_arc_strip(rw, &xf, -RO, hz + RO, RO - 5.0f, -HALF_PI_F, 0.0f, H, 0.0f,
                ROAD_HALF_WIDTH_RAMP, ROAD_LANES_RAMP, false, 10);

            for (int side = -1; side <= 1; side += 2) {
                float px = (float)side * 14.2f;
                add_pier(rw, &xf, px, 0.0f, hz - 5.5f, 0.0f, H - 0.3f);
                add_pier(rw, &xf, px, 0.0f, hz + 5.5f, 0.0f, H - 0.3f);
            }
            add_pier(rw, &xf, -28.0f, 0.0f, hz, 0.0f, H - 0.3f);
            add_pier(rw, &xf, +24.0f, 0.0f, hz, 0.0f, H - 0.3f);

            add_extra_prop(rw, &xf, -(ROAD_HALF_WIDTH_6L + 2.5f), 0.0f, 10.0f, 0.0f,
                1.0f, 1.0f, EXTRA_PROP_SIGN_TURN);
            break;
        }

        /* -------------------------------------------------------------
         * 6. Y-Interchange — Elevated Flyover LEFT (left image in screenshot!)
         *    Our route climbs to y=7.2m and curves +45 deg LEFT over a curving
         *    right-hand fork & opposing cross-ramp!
         * ------------------------------------------------------------- */
        case FEAT_Y_FLYOVER_LEFT: {
            /* 1. Ground-level right-hand highway fork curving -42 deg RIGHT */
            add_arc_strip(rw, &xf, -95.0f, 38.0f, 95.0f, 0.0f, 0.72f, 0.0f, 0.0f,
                ROAD_HALF_WIDTH_4L, ROAD_LANES_4, false, 10);
            add_straight_strip(rw, &xf,
                -23.5f, 0.0f, 100.5f,
                -92.0f, 0.0f, 184.0f,
                ROAD_HALF_WIDTH_4L, ROAD_LANES_4, false, 6);

            /* 2. Ground-level diagonal cross-ramp passing directly UNDER our flyover at (23, 0, 114)! */
            add_straight_strip(rw, &xf,
                -35.0f, 0.0f, 145.0f,
                +58.0f, 0.0f, 92.0f,
                ROAD_HALF_WIDTH_RAMP + 0.5f, ROAD_LANES_RAMP, false, 8);

            /* 3. Sweeping lower connecting arch linking the left & right Y-legs (bottom of left screenshot) */
            add_arc_strip(rw, &xf, 0.0f, 245.0f, 95.0f, -2.35f, -0.78f, 0.0f, 0.0f,
                ROAD_HALF_WIDTH_RAMP + 0.5f, ROAD_LANES_RAMP, false, 11);

            /* Concrete piers supporting our curving flyover viaduct! */
            add_pier(rw, &xf,  4.8f, 0.0f,  79.5f, 0.30f, 4.7f);
            add_pier(rw, &xf, 12.5f, 0.0f,  98.0f, 0.48f, 6.2f);
            add_pier(rw, &xf, 37.0f, 0.0f, 129.5f, 0.78f, 6.9f);
            add_pier(rw, &xf, 51.2f, 0.0f, 143.6f, 0.78f, 6.2f);

            add_extra_prop(rw, &xf, -(ROAD_HALF_WIDTH_6L + 2.5f), 0.0f, 18.0f, PI_F,
                1.0f, 1.0f, EXTRA_PROP_SIGN_TURN);
            break;
        }

        /* -------------------------------------------------------------
         * 7. Y-Interchange — Ground-Level RIGHT Fork under Elevated Flyover!
         *    Our route curves -45 deg RIGHT at ground level while an elevated
         *    curved flyover bridge arches +7.2m directly OVER our highway!
         * ------------------------------------------------------------- */
        case FEAT_Y_UNDER_RIGHT: {
            /* 1. Left-hand highway branch splitting off +45 deg LEFT */
            add_arc_strip(rw, &xf, +95.0f, 38.0f, 95.0f, PI_F, PI_F - 0.72f, 0.0f, 0.0f,
                ROAD_HALF_WIDTH_4L, ROAD_LANES_4, false, 10);
            add_straight_strip(rw, &xf,
                +23.5f, 0.0f, 100.5f,
                +92.0f, 0.0f, 184.0f,
                ROAD_HALF_WIDTH_4L, ROAD_LANES_4, false, 6);

            /* 2. Elevated curving flyover bridge arching OVER our right fork at (-15, 7.2, 102)! */
            add_straight_strip(rw, &xf,
                -78.0f, 0.0f, 145.0f,
                -38.0f, 7.2f, 118.0f,
                ROAD_HALF_WIDTH_RAMP + 0.8f, ROAD_LANES_RAMP, false, 5);
            add_straight_strip(rw, &xf,
                -38.0f, 7.2f, 118.0f,
                +14.0f, 7.2f, 84.0f,
                ROAD_HALF_WIDTH_RAMP + 0.8f, ROAD_LANES_RAMP, true, 6);
            add_straight_strip(rw, &xf,
                +14.0f, 7.2f, 84.0f,
                +48.0f, 0.0f, 60.0f,
                ROAD_HALF_WIDTH_RAMP + 0.8f, ROAD_LANES_RAMP, false, 5);

            /* 3. Sweeping lower connecting arch between both Y-legs */
            add_arc_strip(rw, &xf, 0.0f, 245.0f, 95.0f, -2.35f, -0.78f, 0.0f, 0.0f,
                ROAD_HALF_WIDTH_RAMP + 0.5f, ROAD_LANES_RAMP, false, 11);

            /* Piers flanking our right-hand highway under the overhead flyover */
            add_pier(rw, &xf, -32.0f, 0.0f, 114.0f, 0.55f, 6.9f);
            add_pier(rw, &xf,  -2.0f, 0.0f,  94.5f, 0.55f, 6.9f);
            add_pier(rw, &xf, +12.0f, 0.0f,  85.5f, 0.55f, 6.9f);

            add_extra_prop(rw, &xf, -(ROAD_HALF_WIDTH_6L + 2.5f), 0.0f, 18.0f, 0.0f,
                1.0f, 1.0f, EXTRA_PROP_SIGN_TURN);
            break;
        }

        default:
            break;
    }
}

static void build_window_features(RoadWindow *rw) {
    rw->extra_strip_count = 0;
    rw->bridge_pier_count = 0;
    rw->extra_prop_count  = 0;

    /* Find unique active features intersecting the visible RoadWindow */
    uint32_t emitted_starts[3];
    int emitted_cnt = 0;

    for (int i = 0; i < ROAD_WINDOW_COUNT; i++) {
        const RoadSample *s = &rw->samples[i];
        if (s->feature_kind == FEAT_NONE) continue;

        RoadFeature f;
        if (!road_query_feature(rw->seed, rw->total_segs, s->seg_idx, &f)) continue;

        bool already = false;
        for (int e = 0; e < emitted_cnt; e++) {
            if (emitted_starts[e] == f.start_seg) {
                already = true;
                break;
            }
        }
        if (already) continue;

        /* Pick the sample inside this feature closest to the window anchor for best float precision */
        const RoadSample *best_ref = s;
        int best_dist = (i > ROAD_WINDOW_BACK) ? (i - ROAD_WINDOW_BACK) : (ROAD_WINDOW_BACK - i);
        for (int j = i + 1; j < ROAD_WINDOW_COUNT; j++) {
            const RoadSample *sj = &rw->samples[j];
            if (sj->seg_idx >= f.start_seg && sj->seg_idx <= f.start_seg + f.len_segs) {
                int d = (j > ROAD_WINDOW_BACK) ? (j - ROAD_WINDOW_BACK) : (ROAD_WINDOW_BACK - j);
                if (d < best_dist) {
                    best_dist = d;
                    best_ref  = sj;
                }
            }
        }

        emit_feature_geometry(rw, &f, best_ref);
        if (emitted_cnt < 3) {
            emitted_starts[emitted_cnt++] = f.start_seg;
        }
    }
}

/* -------------------------------------------------------------------------
 * Window Init & Update
 * ------------------------------------------------------------------------- */
void road_init(RoadWindow *rw, uint32_t seed, uint32_t total_segs, BiomeId biome) {
    memset(rw, 0, sizeof(*rw));
    rw->seed       = seed;
    rw->total_segs = total_segs;
    rw->biome      = biome;
    road_update_window(rw, 0u);
}

void road_update_window(RoadWindow *rw, uint32_t anchor_seg) {
    rw->origin_seg = anchor_seg;
    int anchor_slot = ROAD_WINDOW_BACK;

    RoadSample *a = &rw->samples[anchor_slot];
    populate_sample_meta(a, rw->seed, rw->total_segs, rw->biome, anchor_seg);
    a->pos[0] = 0.0f;
    a->pos[1] = 0.0f;
    a->pos[2] = 0.0f;
    a->yaw    = 0.0f;

    /* Integrate forward from anchor_slot */
    for (int i = anchor_slot + 1; i < ROAD_WINDOW_COUNT; i++) {
        RoadSample *prev = &rw->samples[i - 1];
        RoadSample *cur  = &rw->samples[i];
        uint32_t seg_idx = anchor_seg + (uint32_t)(i - anchor_slot);
        populate_sample_meta(cur, rw->seed, rw->total_segs, rw->biome, seg_idx);

        float mid_yaw   = prev->yaw + 0.5f * (prev->curvature + cur->curvature) * ROAD_SEG_LEN * 0.5f;
        float mid_grade = 0.5f * (prev->grade + cur->grade);

        cur->yaw    = prev->yaw + 0.5f * (prev->curvature + cur->curvature) * ROAD_SEG_LEN;
        cur->pos[0] = prev->pos[0] + sinf(mid_yaw) * ROAD_SEG_LEN;
        cur->pos[1] = prev->pos[1] + mid_grade * ROAD_SEG_LEN;
        cur->pos[2] = prev->pos[2] + cosf(mid_yaw) * ROAD_SEG_LEN;
    }

    /* Integrate backward from anchor_slot */
    for (int i = anchor_slot - 1; i >= 0; i--) {
        RoadSample *next = &rw->samples[i + 1];
        RoadSample *cur  = &rw->samples[i];
        int back_steps   = anchor_slot - i;
        uint32_t seg_idx = (anchor_seg >= (uint32_t)back_steps) ? (anchor_seg - (uint32_t)back_steps) : 0u;
        populate_sample_meta(cur, rw->seed, rw->total_segs, rw->biome, seg_idx);

        if (anchor_seg < (uint32_t)back_steps) {
            cur->curvature      = 0.0f;
            cur->grade          = 0.0f;
            cur->pitch          = 0.0f;
            cur->elev           = 0.0f;
            cur->is_bridge      = false;
            cur->is_oneway      = false;
            cur->feature_kind   = FEAT_NONE;
            cur->pullout_width  = 0.0f;
            cur->is_gas_station = false;
            cur->is_gas_sign    = false;
            cur->is_depot_end   = false;
            cur->is_gantry      = false;
        }

        cur->yaw = next->yaw - 0.5f * (cur->curvature + next->curvature) * ROAD_SEG_LEN;
        float mid_yaw   = 0.5f * (cur->yaw + next->yaw);
        float mid_grade = 0.5f * (cur->grade + next->grade);
        cur->pos[0] = next->pos[0] - sinf(mid_yaw) * ROAD_SEG_LEN;
        cur->pos[1] = next->pos[1] - mid_grade * ROAD_SEG_LEN;
        cur->pos[2] = next->pos[2] - cosf(mid_yaw) * ROAD_SEG_LEN;
    }

    /* Build all secondary 3D strips, bridge piers, and signage for visible features */
    build_window_features(rw);
}

/* -------------------------------------------------------------------------
 * Navigation Cue & Gas Distance Queries
 * ------------------------------------------------------------------------- */
bool road_next_nav_cue(const RoadWindow *rw, uint32_t cur_seg, float cur_t, RoadNavCue *out_cue) {
    if (!out_cue) return false;
    memset(out_cue, 0, sizeof(*out_cue));

    /* Search up to 17 segments (340m) ahead (plus current segment) for the nearest feature */
    for (uint32_t d = 0u; d <= 17u; d++) {
        RoadFeature f;
        if (!road_query_feature(rw->seed, rw->total_segs, cur_seg + d, &f)) continue;

        /* Skip if we've already finished the turning portion of the feature */
        uint32_t active_end = f.start_seg + f.len_segs - 2u;
        if (cur_seg > active_end) continue;

        float segs_to_turn = (float)((int32_t)f.turn_seg - (int32_t)cur_seg) - cur_t;
        float dist_m = segs_to_turn * ROAD_SEG_LEN;
        if (dist_m > 340.0f) continue;

        out_cue->active = true;
        out_cue->kind   = f.kind;
        out_cue->dist_m = dist_m;
        if (is_intersection_kind(f.kind)) {
            out_cue->advisory_kmh = 40;
        } else if (f.kind == FEAT_CLOVER_LOOP || f.kind == FEAT_TRUMPET_LOOP) {
            out_cue->advisory_kmh = 45;
        } else if (f.kind == FEAT_CLOVER_DIRECT || f.kind == FEAT_TRUMPET_DIRECT) {
            out_cue->advisory_kmh = 60;
        } else {
            out_cue->advisory_kmh = 70;
        }
        return true;
    }
    return false;
}

float road_dist_to_next_gas(const RoadWindow *rw, uint32_t cur_seg, float cur_t) {
    uint32_t block = (cur_seg >= 120u) ? ((cur_seg - 120u) / ROAD_GAS_INTERVAL) : 0u;
    for (uint32_t b = block; b <= block + 2u; b++) {
        uint32_t gs = gas_station_seg_in_block(rw->seed, b);
        if (rw->total_segs > 0u && gs + 35u >= rw->total_segs) {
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

    /* Smooth circular-arc midpoint evaluation so sharp 90/270-deg turns feel silk-smooth */
    float yaw   = s0->yaw   + (s1->yaw   - s0->yaw)   * seg_t;
    float pitch = s0->pitch + (s1->pitch - s0->pitch) * seg_t;

    /* Hermite-like arc bulge correction when yaw turns significantly over one segment */
    float dyaw = s1->yaw - s0->yaw;
    float cx = s0->pos[0] + (s1->pos[0] - s0->pos[0]) * seg_t;
    float cy = s0->pos[1] + (s1->pos[1] - s0->pos[1]) * seg_t;
    float cz = s0->pos[2] + (s1->pos[2] - s0->pos[2]) * seg_t;
    if (fabsf(dyaw) > 0.08f) {
        /* Exact cubic Hermite spline matching tangents at s0 and s1 */
        float t  = seg_t;
        float t2 = t * t;
        float t3 = t2 * t;
        float h00 =  2.0f * t3 - 3.0f * t2 + 1.0f;
        float h10 =         t3 - 2.0f * t2 + t;
        float h01 = -2.0f * t3 + 3.0f * t2;
        float h11 =         t3 -        t2;
        float m0x = sinf(s0->yaw) * ROAD_SEG_LEN;
        float m0z = cosf(s0->yaw) * ROAD_SEG_LEN;
        float m1x = sinf(s1->yaw) * ROAD_SEG_LEN;
        float m1z = cosf(s1->yaw) * ROAD_SEG_LEN;
        cx = h00 * s0->pos[0] + h10 * m0x + h01 * s1->pos[0] + h11 * m1x;
        cz = h00 * s0->pos[2] + h10 * m0z + h01 * s1->pos[2] + h11 * m1z;
    }

    float cp   = cosf(pitch);
    float sp   = sinf(pitch);
    float sy   = sinf(yaw);
    float cyaw = cosf(yaw);

    float fx = sy * cp;
    float fy = sp;
    float fz = cyaw * cp;

    /* Right vector in right-handed Y-up: forward x up = (-cos(yaw), 0, sin(yaw)) */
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
