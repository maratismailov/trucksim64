#ifndef TRUCKSIM_TRUCK_H
#define TRUCKSIM_TRUCK_H

#include <stdint.h>
#include <stdbool.h>
#include "../world/road.h"
#include "economy.h"

typedef struct {
    // Spline-space coordinates (precision-safe for multi-hour drives)
    uint32_t seg_idx;
    float    seg_t;         // [0..1)
    float    lateral;       // meters from road center (+ right, - left)

    // Kinematics
    float    speed;         // forward speed in m/s (can be slightly negative in reverse)
    float    steer_angle;   // visual / smoothed steering input [-1..1]
    float    cab_yaw_rel;   // yaw offset relative to road tangent (radians)
    float    hitch_angle;   // semi-trailer articulation angle relative to tractor (radians)

    // Systems
    float    fuel;          // liters remaining
    float    fuel_max;      // tank capacity (liters)
    float    fuel_spent;    // liters consumed during this trip (for summary)
    float    cargo_tons;    // active cargo weight
    float    dist_m;        // total distance driven this trip (meters)
    bool     cruise_on;
    float    cruise_speed;  // target speed in m/s when cruise_on
    bool     on_shoulder;
    bool     in_gas_zone;
    bool     is_refueling;
    bool     out_of_fuel;
    bool     just_finished_refuel; // Edge flag for checkpoint autosave

    // Cached current local 3D transform (in RoadWindow local frame)
    float    world_pos[3];
    float    world_yaw;
    float    world_pitch;
    float    trailer_pos[3];
    float    trailer_yaw;
    float    trailer_pitch;
    float    engine_load;   // [0..1] for audio pitch modulation
} TruckState;

typedef struct {
    float throttle;        // [0..1]
    float brake;           // [0..1]
    float steer;           // [-1..1] (-1 left, +1 right)
    bool  cruise_toggle;   // Edge-triggered
} TruckInput;

void truck_init(
    TruckState *t,
    const PlayerProfile *profile,
    uint32_t start_seg,
    float start_t,
    float start_lateral,
    float start_fuel,
    float cargo_tons
);

// Fixed-timestep physics update (dt = 1/30 s)
// Returns fuel cost ($) spent this tick if refueling
int truck_update(
    TruckState *t,
    const TruckInput *in,
    const RoadWindow *rw,
    const PlayerProfile *profile,
    bool autopilot,
    float dt
);

// Updates cached 3D transforms in current RoadWindow local coordinates
void truck_sync_local_pose(TruckState *t, const RoadWindow *rw);

// Emergency roadside assistance (+25% fuel)
void truck_roadside_refuel(TruckState *t);

#endif // TRUCKSIM_TRUCK_H
