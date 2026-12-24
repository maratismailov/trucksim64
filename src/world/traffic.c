#include "traffic.h"
#include "prng.h"
#include <math.h>
#include <string.h>

static uint32_t ts_next(TrafficSystem *ts) {
    ts->rng_state = hash_u32(ts->rng_state + 0x9e3779b9u);
    return ts->rng_state;
}

void traffic_init(TrafficSystem *ts, uint32_t seed) {
    memset(ts, 0, sizeof(*ts));
    ts->rng_state = seed ^ 0x74AF1C01u;
    ts->spawn_timer = 5.0f;
}

static void try_spawn_car(TrafficSystem *ts, const TruckState *truck, const RoadWindow *rw) {
    int slot = -1;
    for (int i = 0; i < TRAFFIC_MAX_CARS; i++) {
        if (!ts->cars[i].active) {
            slot = i;
            break;
        }
    }
    if (slot < 0) return;

    uint32_t r = ts_next(ts);
    bool oncoming = ((r & 3u) != 0u); // 75% oncoming (left lane), 25% same-direction (right lane)
    uint32_t spawn_seg = truck->seg_idx + (uint32_t)(ROAD_WINDOW_AHEAD - 2);
    if (rw->total_segs > 0u && spawn_seg + 8u >= rw->total_segs) {
        return; // Keep depot finish clear
    }

    // Avoid spawning right on top of another car
    for (int i = 0; i < TRAFFIC_MAX_CARS; i++) {
        if (!ts->cars[i].active) continue;
        int32_t diff = (int32_t)ts->cars[i].seg_idx - (int32_t)spawn_seg;
        if (diff > -4 && diff < 4) return;
    }

    TrafficCar *c = &ts->cars[slot];
    c->active  = true;
    c->seg_idx = spawn_seg;
    c->seg_t   = hash_f01(ts_next(ts));
    if (oncoming) {
        c->lateral = -2.45f; // Left lane
        c->speed   = -(16.0f + hash_f01(ts_next(ts)) * 7.0f);
    } else {
        c->lateral = 2.45f;  // Right lane
        c->speed   = 15.0f + hash_f01(ts_next(ts)) * 5.0f;
    }
    c->visible = false;
}

bool traffic_update(TrafficSystem *ts, TruckState *truck, const RoadWindow *rw, float dt) {
    bool bumped = false;
    if (ts->bump_cooldown > 0.0f) {
        ts->bump_cooldown -= dt;
    }

    // Sparse meditative spawn cadence: ~1 car every 10-18 seconds
    ts->spawn_timer -= dt;
    if (ts->spawn_timer <= 0.0f) {
        try_spawn_car(ts, truck, rw);
        ts->spawn_timer = 10.0f + hash_f01(ts_next(ts)) * 8.5f;
    }

    for (int i = 0; i < TRAFFIC_MAX_CARS; i++) {
        TrafficCar *c = &ts->cars[i];
        if (!c->active) continue;

        float ds = c->speed * dt;
        c->seg_t += ds / ROAD_SEG_LEN;
        while (c->seg_t >= 1.0f) {
            c->seg_t -= 1.0f;
            c->seg_idx++;
        }
        while (c->seg_t < 0.0f) {
            if (c->seg_idx > 0u) {
                c->seg_idx--;
                c->seg_t += 1.0f;
            } else {
                c->active = false;
                break;
            }
        }
        if (!c->active) continue;

        // Despawn if out of road window
        int32_t rel = (int32_t)c->seg_idx - (int32_t)truck->seg_idx;
        if (rel < -(ROAD_WINDOW_BACK + 1) || rel > ROAD_WINDOW_AHEAD + 2) {
            c->active = false;
            continue;
        }

        // Compute local 3D pose
        float yaw = 0.0f, pitch = 0.0f;
        c->visible = road_eval_local(rw, c->seg_idx, c->seg_t, c->lateral, c->world_pos, NULL, NULL, &yaw, &pitch);
        if (c->speed < 0.0f) {
            c->world_yaw   = yaw + 3.14159265f;
            c->world_pitch = -pitch;
        } else {
            c->world_yaw   = yaw;
            c->world_pitch = pitch;
        }

        // Soft non-punishing collision check in spline coordinates
        if (ts->bump_cooldown <= 0.0f) {
            float d_long = ((float)((int32_t)c->seg_idx - (int32_t)truck->seg_idx) + (c->seg_t - truck->seg_t)) * ROAD_SEG_LEN;
            float d_lat  = c->lateral - truck->lateral;
            if (fabsf(d_long) < 5.0f && fabsf(d_lat) < 2.25f) {
                // Gentle slowdown & lateral nudge (no harsh crashes!)
                truck->speed *= 0.62f;
                truck->cruise_on = false;
                if (d_lat >= 0.0f) {
                    truck->lateral -= 0.75f;
                } else {
                    truck->lateral += 0.75f;
                }
                ts->bump_cooldown = 1.2f;
                bumped = true;
            }
        }
    }

    return bumped;
}
