#include "truck.h"
#include <math.h>
#include <string.h>

static float clampf(float v, float lo, float hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

void truck_init(
    TruckState *t,
    const PlayerProfile *profile,
    uint32_t start_seg,
    float start_t,
    float start_lateral,
    float start_fuel,
    float cargo_tons
) {
    memset(t, 0, sizeof(*t));
    t->seg_idx     = start_seg;
    t->seg_t       = clampf(start_t, 0.0f, 0.999f);
    t->lateral     = start_lateral;
    t->fuel_max    = economy_fuel_capacity(profile);
    t->fuel        = (start_fuel < 0.0f) ? t->fuel_max : clampf(start_fuel, 0.0f, t->fuel_max);
    t->cargo_tons  = cargo_tons;
    t->out_of_fuel = (t->fuel <= 0.01f);
}

void truck_roadside_refuel(TruckState *t) {
    float add = t->fuel_max * 0.25f;
    t->fuel = clampf(t->fuel + add, 0.0f, t->fuel_max);
    t->out_of_fuel = false;
}

int truck_update(
    TruckState *t,
    const TruckInput *in,
    const RoadWindow *rw,
    const PlayerProfile *profile,
    bool autopilot,
    float dt
) {
    t->just_finished_refuel = false;
    bool was_refueling = t->is_refueling;
    t->is_refueling = false;

    float max_speed   = economy_max_speed_mps(profile);
    float eng_force   = economy_engine_force(profile);
    float grade       = road_seg_grade(rw->seed, rw->total_segs, t->seg_idx);
    float pullout     = road_seg_pullout_width(rw->seed, rw->total_segs, t->seg_idx);
    float road_curv   = road_seg_curvature(rw->seed, rw->total_segs, t->seg_idx);

    float throttle = in->throttle;
    float brake    = in->brake;
    float steer_in = in->steer;

    // Autopilot mode for live title screen background (PD lane-keeper + curve feedforward)
    if (autopilot) {
        float target_spd = 18.0f;
        throttle = (t->speed < target_spd) ? 0.65f : 0.15f;
        brake = 0.0f;
        float target_yaw = clampf((t->lateral - 2.3f) * 0.09f, -0.24f, 0.24f);
        steer_in = clampf((t->cab_yaw_rel - target_yaw) * 2.4f - road_curv / 0.028f, -0.85f, 0.85f);
        t->fuel = t->fuel_max;
    }

    // Cruise control toggle
    if (!autopilot && in->cruise_toggle) {
        if (t->cruise_on) {
            t->cruise_on = false;
        } else if (t->speed > 4.0f && t->fuel > 0.0f) {
            t->cruise_on = true;
            t->cruise_speed = clampf(t->speed, 5.0f, max_speed);
        }
    }

    // Brake cancels cruise control
    if (brake > 0.1f) {
        t->cruise_on = false;
    }

    // Apply cruise control throttle automatically
    if (t->cruise_on) {
        if (t->fuel <= 0.0f) {
            t->cruise_on = false;
        } else {
            float spd_err = t->cruise_speed - t->speed;
            float cc_th = clampf(0.25f + spd_err * 0.35f, 0.0f, 1.0f);
            if (cc_th > throttle) throttle = cc_th;
        }
    }

    // Fuel check
    if (!autopilot && t->fuel <= 0.0f) {
        t->fuel = 0.0f;
        throttle = 0.0f;
        if (fabsf(t->speed) < 0.25f) {
            t->out_of_fuel = true;
        }
    } else {
        t->out_of_fuel = false;
    }

    // Check if on gravel shoulder vs asphalt (accounting for gas station pullout on right)
    float right_asphalt = ROAD_HALF_WIDTH + pullout;
    float left_asphalt  = -ROAD_HALF_WIDTH;
    t->on_shoulder = (t->lateral < left_asphalt + 0.5f) || (t->lateral > right_asphalt - 0.5f);

    // Check if inside gas station refueling zone (only at actual gas stations, not interchange exits)
    bool at_gas = road_is_gas_zone_seg(rw->seed, rw->total_segs, t->seg_idx);
    t->in_gas_zone = (!autopilot) && at_gas && (pullout >= ROAD_PULLOUT_EXTRA * 0.6f) && (t->lateral > ROAD_HALF_WIDTH + 0.8f);

    // Mass & hill resistance
    float total_mass = 9.0f + t->cargo_tons * 0.48f; // Effective mass scaling
    float accel = 0.0f;

    if (throttle > 0.01f) {
        // Smooth diesel torque curve with gentle governor at max_speed
        float speed_ratio = clampf(t->speed / max_speed, 0.0f, 1.15f);
        float torque_falloff = clampf(1.05f - 0.55f * speed_ratio * speed_ratio, 0.08f, 1.05f);
        if (speed_ratio > 0.96f) {
            float gov = clampf((1.04f - speed_ratio) / 0.08f, 0.0f, 1.0f);
            torque_falloff *= gov;
        }
        accel += (eng_force * throttle * torque_falloff * 13.5f) / total_mass;
    }

    // Braking / gentle reverse
    if (brake > 0.01f) {
        if (t->speed > 0.4f) {
            accel -= 9.5f * brake;
        } else if (!t->out_of_fuel) {
            // Slow reverse
            if (t->speed > -4.5f) {
                accel -= 2.8f * brake;
            }
        }
    }

    // Gravity along road grade (noticeable on hills with heavy cargo!)
    accel -= grade * (9.2f + t->cargo_tons * 0.14f);

    // Rolling resistance + aerodynamic drag
    float drag_coeff = t->on_shoulder ? 0.065f : 0.0012f;
    float rolling    = t->on_shoulder ? 2.4f   : 0.22f;
    if (t->speed > 0.05f) {
        accel -= rolling + drag_coeff * t->speed * t->speed;
    } else if (t->speed < -0.05f) {
        accel += rolling + drag_coeff * t->speed * t->speed;
    } else if (throttle < 0.05f && brake < 0.05f) {
        // Gentle parking hold on mild grades when stopped
        t->speed = 0.0f;
        accel = 0.0f;
    }

    t->speed += accel * dt;
    if (t->speed > max_speed * 1.08f) t->speed = max_speed * 1.08f;
    if (t->speed < -4.5f) t->speed = -4.5f;

    // Balanced steering wheel response
    float steer_target = clampf(steer_in, -1.0f, 1.0f);
    t->steer_angle += (steer_target - t->steer_angle) * clampf(10.5f * dt, 0.0f, 1.0f);

    // Balanced natural heading physics (middle ground between rail-assist and raw drift):
    // - Road curvature still pulls the truck toward the outside of bends (~62% drift) so you must steer,
    // - Gentle caster self-centering straightens the cab when you release the stick, preventing weaving.
    float ds      = t->speed * dt;
    float abs_spd = fabsf(t->speed);

    float spd_t = clampf(abs_spd / 24.0f, 0.0f, 1.0f);
    float max_steer_curv = 0.042f + (0.021f - 0.042f) * spd_t;

    t->cab_yaw_rel += (-t->steer_angle * max_steer_curv - road_curv * 0.62f) * ds;

    // Gentle caster self-alignment when steering is near center (relaxed straight-line cruising)
    if (abs_spd > 0.5f) {
        float align_rate = (2.6f - 1.5f * fabsf(t->steer_angle)) * dt;
        t->cab_yaw_rel -= t->cab_yaw_rel * clampf(align_rate, 0.0f, 0.32f);
    }

    // Clamp heading so the rig stays composed and controllable
    t->cab_yaw_rel = clampf(t->cab_yaw_rel, -0.44f, 0.44f);

    // Project motion along & across the road spline
    float d_long =  ds * cosf(t->cab_yaw_rel);
    float d_lat  = -ds * sinf(t->cab_yaw_rel);
    t->lateral  += d_lat;

    // Soft guardrail boundary (accounts for pullout on right)
    float max_right = ROAD_MAX_LATERAL + pullout;
    float min_left  = -ROAD_MAX_LATERAL;
    if (t->lateral > max_right) {
        t->lateral = max_right;
        if (t->cab_yaw_rel < 0.0f) t->cab_yaw_rel *= 0.45f;
        if (t->steer_angle > 0.0f) t->steer_angle *= 0.5f;
        t->speed *= 0.96f;
    } else if (t->lateral < min_left) {
        t->lateral = min_left;
        if (t->cab_yaw_rel > 0.0f) t->cab_yaw_rel *= 0.45f;
        if (t->steer_angle < 0.0f) t->steer_angle *= 0.5f;
        t->speed *= 0.96f;
    }

    // 1-axis semi-trailer hitch kinematics (follows tractor turns and road curves smoothly)
    float trailer_len = 8.6f;
    float desired_hitch = (t->cab_yaw_rel * 0.45f) - (t->steer_angle * 0.28f) + road_curv * trailer_len * 0.85f;
    float hitch_rate = clampf((abs_spd / trailer_len) * 1.9f + 0.5f, 0.4f, 5.2f);
    t->hitch_angle += (desired_hitch - t->hitch_angle) * clampf(hitch_rate * dt, 0.0f, 1.0f);
    t->hitch_angle = clampf(t->hitch_angle, -0.72f, 0.72f);

    // Advance along spline segments
    if (d_long > 0.0f) t->dist_m += d_long;

    t->seg_t += d_long / ROAD_SEG_LEN;
    while (t->seg_t >= 1.0f) {
        t->seg_t -= 1.0f;
        t->seg_idx++;
    }
    while (t->seg_t < 0.0f) {
        if (t->seg_idx > 0u) {
            t->seg_idx--;
            t->seg_t += 1.0f;
        } else {
            t->seg_t = 0.0f;
            if (t->speed < 0.0f) t->speed = 0.0f;
            break;
        }
    }

    // Engine load (0..1) for audio pitch & fuel burn
    float load = throttle * (0.55f + clampf(grade * 7.5f, -0.25f, 0.45f));
    t->engine_load = clampf(load, 0.0f, 1.0f);

    // Fuel consumption (~6.0 L/km baseline, higher uphill & with heavy cargo)
    if (!autopilot && t->fuel > 0.0f) {
        float km_step = (ds > 0.0f) ? (ds * 0.001f) : 0.0f;
        float cargo_factor = 1.0f + (t->cargo_tons / 40.0f) * 0.42f;
        float grade_factor = 1.0f + clampf(grade * 8.0f, -0.35f, 0.75f);
        float burn = km_step * 6.0f * cargo_factor * grade_factor;
        // Tiny idle burn
        burn += 0.008f * dt;
        if (burn > t->fuel) burn = t->fuel;
        t->fuel -= burn;
        t->fuel_spent += burn;
    }

    // Automatic refueling when stopped inside gas station pullout
    int refuel_cost = 0;
    if (t->in_gas_zone && fabsf(t->speed) < 2.2f && t->fuel < t->fuel_max - 0.1f) {
        // Refill at ~22% tank per second while affordable
        float want_liters = t->fuel_max * 0.22f * dt;
        float missing = t->fuel_max - t->fuel;
        if (want_liters > missing) want_liters = missing;

        // Track fractional dollar cost smoothly
        static float fuel_cost_accum = 0.0f;
        float add_cost = want_liters * (float)FUEL_PRICE_PER_LITER;
        if (profile->money > 0) {
            t->is_refueling = true;
            t->fuel += want_liters;
            fuel_cost_accum += add_cost;
            int whole = (int)fuel_cost_accum;
            if (whole > 0) {
                if (whole > profile->money) whole = profile->money;
                refuel_cost = whole;
                fuel_cost_accum -= (float)whole;
            }
        }
    }

    if (was_refueling && !t->is_refueling) {
        t->just_finished_refuel = true;
    }

    return refuel_cost;
}

void truck_sync_local_pose(TruckState *t, const RoadWindow *rw) {
    float fwd[3], right[3];
    float road_yaw = 0.0f, road_pitch = 0.0f;
    if (!road_eval_local(rw, t->seg_idx, t->seg_t, t->lateral, t->world_pos, fwd, right, &road_yaw, &road_pitch)) {
        return;
    }
    t->world_yaw   = road_yaw + t->cab_yaw_rel;
    t->world_pitch = road_pitch;

    // Hitch pivot sits 1.8m behind tractor origin along tractor heading
    float ty = t->world_yaw;
    float cp = cosf(road_pitch);
    float sp = sinf(road_pitch);
    t->trailer_pos[0] = t->world_pos[0] - sinf(ty) * cp * 1.6f;
    t->trailer_pos[1] = t->world_pos[1] - sp * 1.6f;
    t->trailer_pos[2] = t->world_pos[2] - cosf(ty) * cp * 1.6f;
    t->trailer_yaw    = t->world_yaw - t->hitch_angle;
    t->trailer_pitch  = road_pitch;
}
