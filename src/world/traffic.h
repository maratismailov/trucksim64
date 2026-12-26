#ifndef TRUCKSIM_TRAFFIC_H
#define TRUCKSIM_TRAFFIC_H

#include <stdint.h>
#include <stdbool.h>
#include "road.h"
#include "../sim/truck.h"

#define TRAFFIC_MAX_CARS 14

typedef enum {
    TRAFFIC_CAR   = 0,
    TRAFFIC_VAN   = 1,
    TRAFFIC_TRUCK = 2,
} TrafficKind;

typedef struct {
    bool        active;
    TrafficKind kind;
    uint8_t     lane_slot;  // 0=inner/fast, 1=mid/outer, 2=outermost (on 6-lane)
    uint32_t    seg_idx;
    float       seg_t;
    float       lateral;
    float       speed;      // >0 same direction (right lanes), <0 oncoming (left lanes)
    float       base_speed; // Desired cruising speed
    float       world_pos[3];
    float       world_yaw;
    float       world_pitch;
    bool        visible;
} TrafficCar;

typedef struct {
    TrafficCar cars[TRAFFIC_MAX_CARS];
    uint32_t   rng_state;
    float      spawn_timer;
    float      bump_cooldown;
} TrafficSystem;

void traffic_init(TrafficSystem *ts, uint32_t seed);

// Updates multi-lane traffic movement, spawning density, lane merging, and soft bumps.
// Returns true on the exact tick a gentle bump occurs (for soft SFX).
bool traffic_update(TrafficSystem *ts, TruckState *truck, const RoadWindow *rw, float dt);

#endif // TRUCKSIM_TRAFFIC_H
