#include "traffic.h"
#include "prng.h"
#include <math.h>
#include <string.h>

static uint32_t ts_next(TrafficSystem *ts) {
    ts->rng_state = hash_u32(ts->rng_state + 0x9e3779b9u);
    return ts->rng_state;
}

/* Computes the lateral lane center for a given lane kind, half-width, direction, and lane slot */
static float compute_lane_lateral(RoadLaneKind lk, float hw, bool oncoming, uint8_t lane_slot) {
    if (lk == ROAD_LANES_RAMP) {
        /* One-way interchange ramp: keep traffic cleanly centered on right side of ramp */
        return (lane_slot == 0u) ? -0.9f : 1.3f;
    }

    float sign = oncoming ? -1.0f : 1.0f;
    if (lk == ROAD_LANES_2) {
        return sign * (hw * 0.50f);
    }
    if (lk == ROAD_LANES_4) {
        /* 2 lanes per side: slot 0 = inner passing lane, slot >= 1 = outer cruising lane */
        float frac = (lane_slot == 0u) ? 0.28f : 0.72f;
        return sign * (hw * frac);
    }
    /* 6-lane motorway: 3 lanes per side (inner, middle, outer) */
    float frac = 0.50f;
    if (lane_slot == 0u)      frac = 0.19f;
    else if (lane_slot == 1u) frac = 0.50f;
    else                      frac = 0.81f;
    return sign * (hw * frac);
}

void traffic_init(TrafficSystem *ts, uint32_t seed) {
    memset(ts, 0, sizeof(*ts));
    ts->rng_state   = seed ^ 0x74AF1C01u;
    ts->spawn_timer = 1.2f;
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

    uint32_t spawn_seg = truck->seg_idx + (uint32_t)(ROAD_WINDOW_AHEAD - 2);
    if (rw->total_segs > 0u && spawn_seg + 8u >= rw->total_segs) {
        return; /* Keep depot finish clear */
    }

    RoadLaneKind lk  = road_seg_lane_kind(rw->seed, rw->total_segs, spawn_seg);
    float        hw  = road_seg_half_width(rw->seed, rw->total_segs, spawn_seg);
    bool         ow  = road_seg_is_oneway(rw->seed, rw->total_segs, spawn_seg);

    uint32_t r = ts_next(ts);
    bool oncoming = ow ? false : ((r % 11u) < 6u);

    /* Don't spawn oncoming traffic if there's a one-way ramp right between player and spawn_seg */
    if (oncoming) {
        for (uint32_t s = truck->seg_idx; s <= spawn_seg; s++) {
            if (road_seg_is_oneway(rw->seed, rw->total_segs, s)) {
                oncoming = false;
                break;
            }
        }
    }

    /* Vehicle class mix: 52% sedan, 26% delivery van, 22% AI cargo truck */
    uint32_t kr = ts_next(ts) % 100u;
    TrafficKind kind = TRAFFIC_CAR;
    if (kr >= 78u) {
        kind = TRAFFIC_TRUCK;
    } else if (kr >= 52u) {
        kind = TRAFFIC_VAN;
    }

    /* Choose realistic lane slot (trucks prefer outer right lane; cars use inner/middle/outer) */
    uint8_t lane_slot = 0u;
    uint32_t lr = ts_next(ts);
    if (lk == ROAD_LANES_6) {
        if (kind == TRAFFIC_TRUCK) {
            lane_slot = 2u; /* Slow outermost lane */
        } else if (kind == TRAFFIC_VAN) {
            lane_slot = (lr & 1u) ? 1u : 2u;
        } else {
            lane_slot = (uint8_t)(lr % 3u);
        }
    } else if (lk == ROAD_LANES_4) {
        if (kind == TRAFFIC_TRUCK) {
            lane_slot = 1u;
        } else {
            lane_slot = (uint8_t)(lr & 1u);
        }
    } else {
        lane_slot = (uint8_t)(lr & 1u);
    }

    float target_lat = compute_lane_lateral(lk, hw, oncoming, lane_slot);

    /* Avoid spawning on top of another vehicle in the same lane */
    for (int i = 0; i < TRAFFIC_MAX_CARS; i++) {
        if (!ts->cars[i].active) continue;
        bool same_dir = ((ts->cars[i].base_speed < 0.0f) == oncoming);
        if (!same_dir) continue;
        if (fabsf(ts->cars[i].lateral - target_lat) > 2.2f) continue;
        int32_t diff = (int32_t)ts->cars[i].seg_idx - (int32_t)spawn_seg;
        if (diff > -4 && diff < 4) return;
    }

    float spd = 19.0f;
    float jitter = hash_f01(ts_next(ts));
    if (kind == TRAFFIC_TRUCK) {
        spd = 13.5f + jitter * 3.0f;
    } else if (kind == TRAFFIC_VAN) {
        spd = 16.5f + jitter * 4.0f;
    } else {
        /* Faster cars in inner passing lane on 4/6-lane highways */
        float lane_bonus = (lk >= ROAD_LANES_4 && lane_slot == 0u) ? 4.5f : 0.0f;
        spd = 18.5f + lane_bonus + jitter * 5.0f;
    }

    TrafficCar *c = &ts->cars[slot];
    c->active     = true;
    c->kind       = kind;
    c->lane_slot  = lane_slot;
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

    /* Traffic density scales with road class: 6-lane busy motorway > 4-lane > 2-lane */
    RoadLaneKind cur_lk = road_seg_lane_kind(rw->seed, rw->total_segs, truck->seg_idx);
    ts->spawn_timer -= dt;
    if (ts->spawn_timer <= 0.0f) {
        try_spawn_car(ts, truck, rw);
        float r01 = hash_f01(ts_next(ts));
        if (cur_lk == ROAD_LANES_6) {
            ts->spawn_timer = 1.2f + r01 * 1.4f;
        } else if (cur_lk == ROAD_LANES_4) {
            ts->spawn_timer = 2.3f + r01 * 2.1f;
        } else {
            ts->spawn_timer = 3.8f + r01 * 2.8f;
        }
    }

    /* Following distance (per-lane!) + slow down gracefully on sharp intersections & loops */
    for (int i = 0; i < TRAFFIC_MAX_CARS; i++) {
        TrafficCar *c = &ts->cars[i];
        if (!c->active) continue;

        float desired = c->base_speed;
        float curv = fabsf(road_seg_curvature(rw->seed, rw->total_segs, c->seg_idx));
        if (curv > 0.022f) {
            float cap = 10.5f;
            if (fabsf(desired) > cap) desired = (desired > 0.0f) ? cap : -cap;
        } else if (curv > 0.012f) {
            float cap = 14.0f;
            if (fabsf(desired) > cap) desired = (desired > 0.0f) ? cap : -cap;
        }

        for (int j = 0; j < TRAFFIC_MAX_CARS; j++) {
            if (i == j || !ts->cars[j].active) continue;
            const TrafficCar *o = &ts->cars[j];
            if ((c->base_speed < 0.0f) != (o->base_speed < 0.0f)) continue;
            /* Only brake for cars in the SAME lane so multi-lane overtaking flows freely */
            if (fabsf(o->lateral - c->lateral) > 2.2f) continue;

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

        /* Despawn oncoming cars cleanly if they reach a one-way interchange ramp */
        if (c->base_speed < 0.0f && road_seg_is_oneway(rw->seed, rw->total_segs, c->seg_idx)) {
            c->active = false;
            continue;
        }

        /* Despawn if out of road window */
        int32_t rel = (int32_t)c->seg_idx - (int32_t)truck->seg_idx;
        if (rel < -(ROAD_WINDOW_BACK + 1) || rel > ROAD_WINDOW_AHEAD + 2) {
            c->active = false;
            continue;
        }

        /* Smoothly adjust lateral lane position across 2L <-> 4L <-> 6L <-> RAMP transitions */
        RoadLaneKind lk = road_seg_lane_kind(rw->seed, rw->total_segs, c->seg_idx);
        float        hw = road_seg_half_width(rw->seed, rw->total_segs, c->seg_idx);
        float want_lat  = compute_lane_lateral(lk, hw, (c->base_speed < 0.0f), c->lane_slot);
        float merge_k   = dt * 2.8f;
        if (merge_k > 1.0f) merge_k = 1.0f;
        c->lateral += (want_lat - c->lateral) * merge_k;

        /* Compute local 3D pose */
        float yaw = 0.0f, pitch = 0.0f;
        c->visible = road_eval_local(rw, c->seg_idx, c->seg_t, c->lateral, c->world_pos, NULL, NULL, &yaw, &pitch);
        if (c->speed < 0.0f) {
            c->world_yaw   = yaw + 3.14159265f;
            c->world_pitch = -pitch;
        } else {
            c->world_yaw   = yaw;
            c->world_pitch = pitch;
        }

        /* Soft non-punishing collision check in spline coordinates */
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
