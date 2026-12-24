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
    ts->rng_state   = seed ^ 0x74AF1C01u;
    ts->spawn_timer = 1.2f; // First traffic appears quickly so highway feels alive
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
    // ~55% oncoming (left lane), ~45% same-direction (right lane, great for ETS2 overtaking!)
    bool oncoming = ((r % 11u) < 6u);
    uint32_t spawn_seg = truck->seg_idx + (uint32_t)(ROAD_WINDOW_AHEAD - 2);
    if (rw->total_segs > 0u && spawn_seg + 8u >= rw->total_segs) {
        return; // Keep depot finish clear
    }

    float target_lat = oncoming ? -2.45f : 2.45f;

    // Avoid spawning right on top of another vehicle in the same lane
    for (int i = 0; i < TRAFFIC_MAX_CARS; i++) {
        if (!ts->cars[i].active) continue;
        bool same_lane = ((ts->cars[i].lateral < 0.0f) == oncoming);
        int32_t diff = (int32_t)ts->cars[i].seg_idx - (int32_t)spawn_seg;
        if (same_lane && diff > -4 && diff < 4) return;
    }

    // Vehicle class mix: 50% sedan, 28% delivery van, 22% AI cargo truck
    uint32_t kr = ts_next(ts) % 100u;
    TrafficKind kind = TRAFFIC_CAR;
    if (kr >= 78u) {
        kind = TRAFFIC_TRUCK;
    } else if (kr >= 50u) {
        kind = TRAFFIC_VAN;
    }

    float spd = 19.0f;
    float jitter = hash_f01(ts_next(ts));
    if (kind == TRAFFIC_TRUCK) {
        spd = 13.5f + jitter * 3.5f;
    } else if (kind == TRAFFIC_VAN) {
        spd = 16.0f + jitter * 4.0f;
    } else {
        spd = 18.5f + jitter * 6.0f;
    }

    TrafficCar *c = &ts->cars[slot];
    c->active     = true;
    c->kind       = kind;
    c->seg_idx    = spawn_seg;
    c->seg_t      = hash_f01(ts_next(ts));
    c->lateral    = target_lat;
    c->base_speed = oncoming ? -spd : spd;
    c->speed      = c->base_speed;
    c->visible    = false;
}

bool traffic_update(TrafficSystem *ts, TruckState *truck, const RoadWindow *rw, float dt) {
    bool bumped = false;
    if (ts->bump_cooldown > 0.0f) {
        ts->bump_cooldown -= dt;
    }

    // Lively ETS2 highway cadence: ~1 vehicle every 3.0-6.0 seconds
    ts->spawn_timer -= dt;
    if (ts->spawn_timer <= 0.0f) {
        try_spawn_car(ts, truck, rw);
        ts->spawn_timer = 3.0f + hash_f01(ts_next(ts)) * 3.0f;
    }

    // Maintain safe following distance so faster AI cars don't clip through slower AI trucks
    for (int i = 0; i < TRAFFIC_MAX_CARS; i++) {
        TrafficCar *c = &ts->cars[i];
        if (!c->active) continue;

        float desired = c->base_speed;
        for (int j = 0; j < TRAFFIC_MAX_CARS; j++) {
            if (i == j || !ts->cars[j].active) continue;
            const TrafficCar *o = &ts->cars[j];
            if ((c->base_speed < 0.0f) != (o->base_speed < 0.0f)) continue;

            float d_long = ((float)((int32_t)o->seg_idx - (int32_t)c->seg_idx) + (o->seg_t - c->seg_t)) * ROAD_SEG_LEN;
            float gap = (c->base_speed > 0.0f) ? d_long : -d_long;
            if (gap > 0.0f && gap < 22.0f) {
                if (fabsf(o->speed) < fabsf(desired)) {
                    desired = o->speed;
                }
            }
        }
        c->speed += (desired - c->speed) * (dt * 3.5f);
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
            float hit_len = (c->kind == TRAFFIC_TRUCK) ? 7.2f : ((c->kind == TRAFFIC_VAN) ? 5.6f : 4.9f);
            float d_long = ((float)((int32_t)c->seg_idx - (int32_t)truck->seg_idx) + (c->seg_t - truck->seg_t)) * ROAD_SEG_LEN;
            float d_lat  = c->lateral - truck->lateral;
            if (fabsf(d_long) < hit_len && fabsf(d_lat) < 2.25f) {
                truck->speed *= 0.65f;
                truck->cruise_on = false;
                if (d_lat >= 0.0f) {
                    truck->lateral -= 0.80f;
                } else {
                    truck->lateral += 0.80f;
                }
                ts->bump_cooldown = 1.2f;
                bumped = true;
            }
        }
    }

    return bumped;
}
