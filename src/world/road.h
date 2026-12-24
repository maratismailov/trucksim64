#ifndef TRUCKSIM_ROAD_H
#define TRUCKSIM_ROAD_H

#include <stdint.h>
#include <stdbool.h>
#include "biome.h"

// Physical highway dimensions (meters)
#define ROAD_SEG_LEN          20.0f   // Length of one road segment
#define ROAD_HALF_WIDTH        5.0f   // Asphalt half-width (two 4.5m lanes + edges)
#define ROAD_SHOULDER_WIDTH    3.5f   // Gravel/grass shoulder outside asphalt
#define ROAD_MAX_LATERAL       7.8f   // Soft guardrail limit (normal road)
#define ROAD_PULLOUT_EXTRA     5.6f   // Extra right-side width at gas station pullout
#define ROAD_GAS_INTERVAL    220u     // ~4.4 km between gas stations
#define ROAD_WINDOW_BACK       4      // Segments generated behind truck
#define ROAD_WINDOW_AHEAD     18      // Segments generated ahead of truck (360m > fog_far)
#define ROAD_WINDOW_COUNT     (ROAD_WINDOW_BACK + ROAD_WINDOW_AHEAD + 1)

typedef enum {
    PROP_NONE      = 0,
    PROP_PINE      = 1,
    PROP_ROCK      = 2,
    PROP_BIRCH     = 3,
    PROP_BUSH      = 4,
    PROP_CABIN     = 5,
    PROP_POLE      = 6,
    PROP_BARN      = 7,
    PROP_GUARDRAIL = 8,
} PropKind;

#define ROAD_MAX_PROPS_PER_SEG 3

typedef struct {
    PropKind kind;
    float    lateral; // Offset from road center (>0 right, <0 left)
    float    scale;
    float    yaw;
} RoadProp;

typedef struct {
    uint32_t seg_idx;
    float    pos[3];         // World position relative to current window origin
    float    yaw;            // Heading in radians (0 = +Z, decreasing turns right)
    float    pitch;          // Slope angle in radians (>0 uphill)
    float    curvature;      // d(yaw)/ds (rad/m)
    float    grade;          // dy/ds
    float    pullout_width;  // Extra asphalt width on right side [0..ROAD_PULLOUT_EXTRA]
    bool     is_gas_station;  // Center segment of gas station canopy
    bool     is_gas_sign;     // 500m warning sign before gas station
    bool     is_depot_end;    // Delivery depot arch at end of job
    bool     is_overpass;     // ETS2-style multi-level highway overpass / interchange
    bool     is_intersection; // Crossroad intersection with traffic lights
    bool     is_gantry;       // Overhead European highway direction gantry
    RoadProp props[ROAD_MAX_PROPS_PER_SEG]; // Deterministic roadside props per segment
} RoadSample;

typedef struct {
    uint32_t   seed;
    uint32_t   total_segs;   // 0 means infinite road (title screen autopilot)
    BiomeId    biome;
    uint32_t   origin_seg;   // Anchor segment at local origin (0, 0, 0)
    RoadSample samples[ROAD_WINDOW_COUNT]; // samples[0] = origin_seg - ROAD_WINDOW_BACK
} RoadWindow;

// Initializes road window metadata
void road_init(RoadWindow *rw, uint32_t seed, uint32_t total_segs, BiomeId biome);

// Builds local 3D road samples centered around anchor_seg (origin_seg placed at (0,0,0) with yaw=0)
void road_update_window(RoadWindow *rw, uint32_t anchor_seg);

// O(1) deterministic queries for any segment along an arbitrarily long road
float road_seg_curvature(uint32_t seed, uint32_t total_segs, uint32_t seg_idx);
float road_seg_grade(uint32_t seed, uint32_t total_segs, uint32_t seg_idx);
bool  road_is_gas_station_seg(uint32_t seed, uint32_t total_segs, uint32_t seg_idx);
bool  road_is_gas_zone_seg(uint32_t seed, uint32_t total_segs, uint32_t seg_idx);
bool  road_is_gas_sign_seg(uint32_t seed, uint32_t total_segs, uint32_t seg_idx);
bool  road_is_overpass_seg(uint32_t seed, uint32_t total_segs, uint32_t seg_idx);
bool  road_is_intersection_seg(uint32_t seed, uint32_t total_segs, uint32_t seg_idx);
bool  road_is_gantry_seg(uint32_t seed, uint32_t total_segs, uint32_t seg_idx);
float road_seg_pullout_width(uint32_t seed, uint32_t total_segs, uint32_t seg_idx);

// Returns distance in meters to the next gas station ahead, or -1.0f if none before finish
float road_dist_to_next_gas(const RoadWindow *rw, uint32_t cur_seg, float cur_t);

// Interpolates position, forward, right, pitch, yaw inside the active RoadWindow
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
);

#endif // TRUCKSIM_ROAD_H
