#ifndef TRUCKSIM_ROAD_H
#define TRUCKSIM_ROAD_H

#include <stdint.h>
#include <stdbool.h>
#include "biome.h"

// Physical highway dimensions (meters)
#define ROAD_SEG_LEN          20.0f   // Length of one road segment
#define ROAD_HALF_WIDTH_2L     5.0f   // 2-lane regional road (1 lane per direction)
#define ROAD_HALF_WIDTH_4L     8.0f   // 4-lane main highway (2 lanes per direction)
#define ROAD_HALF_WIDTH_6L    11.4f   // 6-lane busy motorway (3 lanes per direction)
#define ROAD_HALF_WIDTH_RAMP   4.6f   // Interchange off/on-ramp or loop
#define ROAD_HALF_WIDTH        ROAD_HALF_WIDTH_2L
#define ROAD_SHOULDER_WIDTH    3.5f   // Gravel/grass shoulder outside asphalt
#define ROAD_SHOULDER_MARGIN   2.6f   // Soft guardrail offset outside asphalt edge
#define ROAD_BRIDGE_MARGIN     0.85f  // Concrete parapet offset on elevated bridges
#define ROAD_PULLOUT_EXTRA     5.6f   // Extra right-side width at gas station pullout
#define ROAD_GAS_INTERVAL    220u     // ~4.4 km between gas stations
#define ROAD_WINDOW_BACK       4      // Segments generated behind truck
#define ROAD_WINDOW_AHEAD     18      // Segments generated ahead of truck (360m > fog_far)
#define ROAD_WINDOW_COUNT     (ROAD_WINDOW_BACK + ROAD_WINDOW_AHEAD + 1)

#define ROAD_MAX_PROPS_PER_SEG  3
#define ROAD_MAX_EXTRA_STRIPS  12
#define ROAD_EXTRA_MAX_PTS     14     // <= 28 verts per strip (fits in 1 RSP 32-vert batch)
#define ROAD_MAX_BRIDGE_PIERS  24
#define ROAD_MAX_EXTRA_PROPS   16

typedef enum {
    ROAD_LANES_2    = 0,
    ROAD_LANES_4    = 1,
    ROAD_LANES_6    = 2,
    ROAD_LANES_RAMP = 3,
} RoadLaneKind;

typedef enum {
    FEAT_NONE = 0,
    FEAT_INTER_RIGHT,       // 4-way crossroad, route turns 90 deg RIGHT
    FEAT_INTER_LEFT,        // 4-way crossroad, route turns 90 deg LEFT
    FEAT_TJUNC_RIGHT,       // T-junction, route turns 90 deg RIGHT
    FEAT_TJUNC_LEFT,        // T-junction, route turns 90 deg LEFT
    FEAT_Y_FLYOVER_LEFT,    // 3-way Y-interchange: elevated curving flyover LEFT over right fork
    FEAT_Y_UNDER_RIGHT,     // 3-way Y-interchange: sweeping RIGHT fork under elevated flyover
    FEAT_TRUMPET_LOOP,      // 3-way Trumpet interchange: 270 deg ascending loop + overpass LEFT
    FEAT_TRUMPET_DIRECT,    // 3-way Trumpet interchange: direct outer ramp RIGHT + visible trumpet
    FEAT_CLOVER_LOOP,       // 4-way Cloverleaf interchange: 270 deg ascending loop + overpass LEFT
    FEAT_CLOVER_DIRECT,     // 4-way Cloverleaf interchange: direct outer ramp RIGHT + 4-leaf clover
} FeatureKind;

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

typedef enum {
    EXTRA_PROP_TRAFFIC_LIGHT = 0,
    EXTRA_PROP_CHEVRON_WALL  = 1,
    EXTRA_PROP_SIGN_TURN     = 2,
    EXTRA_PROP_GANTRY        = 3,
} ExtraPropKind;

typedef struct {
    PropKind kind;
    float    lateral; // Offset from road center (>0 right, <0 left)
    float    scale;
    float    yaw;
} RoadProp;

typedef struct {
    float pos[3];
    float yaw;
    float half_width;
} RoadExtraPt;

typedef struct {
    RoadExtraPt  pts[ROAD_EXTRA_MAX_PTS];
    uint8_t      count;
    RoadLaneKind lane_kind;
    bool         is_bridge;
} RoadExtraStrip;

typedef struct {
    float pos[3];     // Base position on ground
    float yaw;
    float height;     // Pier column height (meters)
} RoadBridgePier;

typedef struct {
    float         pos[3];
    float         yaw;
    float         scale_x;
    float         scale_y;
    ExtraPropKind kind;
} RoadExtraProp;

typedef struct {
    FeatureKind kind;
    uint32_t    start_seg;
    uint32_t    len_segs;
    uint32_t    turn_seg;   // Approximate segment where turn / exit begins
} RoadFeature;

typedef struct {
    FeatureKind kind;
    float       dist_m;         // Distance to maneuver start (<= 0 when inside maneuver)
    int         advisory_kmh;   // Recommended speed for sharp turns / loops (0 = normal)
    bool        active;
} RoadNavCue;

typedef struct {
    uint32_t     seg_idx;
    float        pos[3];         // World position relative to current window origin
    float        yaw;            // Heading in radians (0 = +Z, decreasing turns right)
    float        pitch;          // Slope angle in radians (>0 uphill)
    float        curvature;      // d(yaw)/ds (rad/m)
    float        grade;          // dy/ds
    float        half_width;     // Current asphalt half-width (meters)
    float        elev;           // Height above interchange local base ground (meters)
    float        pullout_width;  // Extra asphalt width on right side [0..ROAD_PULLOUT_EXTRA]
    RoadLaneKind lane_kind;
    FeatureKind  feature_kind;
    bool         is_bridge;      // Elevated bridge deck (concrete parapet, no floating skirt)
    bool         is_oneway;      // One-way interchange ramp/loop (no oncoming traffic)
    bool         no_skirt_left;  // Suppress left terrain skirt (intersection/merge cutout)
    bool         no_skirt_right; // Suppress right terrain skirt (intersection/merge cutout)
    bool         is_gas_station; // Center segment of gas station canopy
    bool         is_gas_sign;    // 500m warning sign before gas station
    bool         is_depot_end;   // Delivery depot arch at end of job
    bool         is_gantry;      // Overhead European highway direction gantry
    RoadProp     props[ROAD_MAX_PROPS_PER_SEG]; // Deterministic roadside props per segment
} RoadSample;

typedef struct {
    uint32_t       seed;
    uint32_t       total_segs;   // 0 means infinite road (title screen autopilot)
    BiomeId        biome;
    uint32_t       origin_seg;   // Anchor segment at local origin (0, 0, 0)
    RoadSample     samples[ROAD_WINDOW_COUNT]; // samples[0] = origin_seg - ROAD_WINDOW_BACK

    // Secondary 3D interchange & intersection geometry in local window space
    RoadExtraStrip extra_strips[ROAD_MAX_EXTRA_STRIPS];
    int            extra_strip_count;
    RoadBridgePier bridge_piers[ROAD_MAX_BRIDGE_PIERS];
    int            bridge_pier_count;
    RoadExtraProp  extra_props[ROAD_MAX_EXTRA_PROPS];
    int            extra_prop_count;
} RoadWindow;

// Initializes road window metadata
void road_init(RoadWindow *rw, uint32_t seed, uint32_t total_segs, BiomeId biome);

// Builds local 3D road samples & secondary junction/interchange geometry around anchor_seg
void road_update_window(RoadWindow *rw, uint32_t anchor_seg);

// O(1) deterministic queries for any segment along an arbitrarily long road
RoadLaneKind road_seg_lane_kind(uint32_t seed, uint32_t total_segs, uint32_t seg_idx);
float        road_seg_half_width(uint32_t seed, uint32_t total_segs, uint32_t seg_idx);
float        road_seg_curvature(uint32_t seed, uint32_t total_segs, uint32_t seg_idx);
float        road_seg_grade(uint32_t seed, uint32_t total_segs, uint32_t seg_idx);
float        road_seg_elev(uint32_t seed, uint32_t total_segs, uint32_t seg_idx);
bool         road_seg_is_bridge(uint32_t seed, uint32_t total_segs, uint32_t seg_idx);
bool         road_seg_is_oneway(uint32_t seed, uint32_t total_segs, uint32_t seg_idx);
bool         road_is_gas_station_seg(uint32_t seed, uint32_t total_segs, uint32_t seg_idx);
bool         road_is_gas_zone_seg(uint32_t seed, uint32_t total_segs, uint32_t seg_idx);
bool         road_is_gas_sign_seg(uint32_t seed, uint32_t total_segs, uint32_t seg_idx);
bool         road_is_gantry_seg(uint32_t seed, uint32_t total_segs, uint32_t seg_idx);
float        road_seg_pullout_width(uint32_t seed, uint32_t total_segs, uint32_t seg_idx);

// Queries the active or enclosing feature at seg_idx (returns false if none)
bool         road_query_feature(uint32_t seed, uint32_t total_segs, uint32_t seg_idx, RoadFeature *out_feat);

// Returns upcoming navigation cue (within 320m ahead or currently inside a maneuver)
bool         road_next_nav_cue(const RoadWindow *rw, uint32_t cur_seg, float cur_t, RoadNavCue *out_cue);

// Returns distance in meters to the next gas station ahead, or -1.0f if none before finish
float        road_dist_to_next_gas(const RoadWindow *rw, uint32_t cur_seg, float cur_t);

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
