#ifndef TRUCKSIM_TRAFFIC_H
#define TRUCKSIM_TRAFFIC_H

#include <stdint.h>
#include <stdbool.h>
#include "road.h"
#include "../sim/truck.h"

#define TRAFFIC_MAX_CARS 8

typedef enum {
    TRAFFIC_CAR   = 0,
    TRAFFIC_VAN   = 1,
    TRAFFIC_TRUCK = 2,
} TrafficKind;

typedef struct {
    bool        active;
    TrafficKind kind;
    uint32_t    seg_idx;
    float       seg_t;
    float       lateral;
    float       speed;      // >0 same direction (right lane), <0 oncoming (left lane)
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

// Updates traffic movement, ETS2-style multi-vehicle spawning, following distance, and soft bumps.
// Returns true on the exact tick a gentle bump occurs (for soft SFX).
bool traffic_update(TrafficSystem *ts, TruckState *truck, const RoadWindow *rw, float dt);

#endif // TRUCKSIM_TRAFFIC_H
