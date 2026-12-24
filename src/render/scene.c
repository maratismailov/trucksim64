#include "scene.h"
#include "renderer.h"
#include <libdragon.h>
#include <t3d/t3d.h>
#include <t3d/t3dmodel.h>
#include <math.h>

#define MAX_SCENE_MATS 72

typedef enum {
    MDL_TRACTOR = 0,
    MDL_TRAILER,
    MDL_PINE,
    MDL_ROCK,
    MDL_GAS_STATION,
    MDL_SIGN_GAS,
    MDL_DEPOT_ARCH,
    MDL_TRAFFIC_CAR,
    MDL_COUNT
} ModelId;

static T3DModel     *g_models[MDL_COUNT];
static rspq_block_t *g_blocks[MDL_COUNT];
static T3DMat4FP    *g_mats[FB_COUNT];
static int           g_mat_cursor = 0;

static void load_model(ModelId id, const char *path) {
    g_models[id] = t3d_model_load(path);
    rspq_block_begin();
    t3d_model_draw(g_models[id]);
    g_blocks[id] = rspq_block_end();
}

void scene_init(void) {
    load_model(MDL_TRACTOR,     "rom:/models/tractor.t3dm");
    load_model(MDL_TRAILER,     "rom:/models/trailer.t3dm");
    load_model(MDL_PINE,        "rom:/models/pine_tree.t3dm");
    load_model(MDL_ROCK,        "rom:/models/rock.t3dm");
    load_model(MDL_GAS_STATION, "rom:/models/gas_station.t3dm");
    load_model(MDL_SIGN_GAS,    "rom:/models/sign_gas.t3dm");
    load_model(MDL_DEPOT_ARCH,  "rom:/models/depot_arch.t3dm");
    load_model(MDL_TRAFFIC_CAR, "rom:/models/traffic_car.t3dm");

    for (int f = 0; f < FB_COUNT; f++) {
        g_mats[f] = malloc_uncached(sizeof(T3DMat4FP) * MAX_SCENE_MATS);
    }
}

static void draw_instance(
    int frame_idx,
    ModelId id,
    float px, float py, float pz,
    float pitch, float yaw,
    float scale
) {
    if (g_mat_cursor >= MAX_SCENE_MATS) return;
    T3DMat4FP *m = &g_mats[frame_idx][g_mat_cursor++];

    // Orthonormal right-handed basis matching road frame at all headings (0..360 deg):
    // local +Z = forward, local +X = left, local +Y = up
    float sy = sinf(yaw);
    float cy = cosf(yaw);
    float sp = sinf(pitch);
    float cp = cosf(pitch);

    float fx = sy * cp, fy = sp, fz = cy * cp;
    float lx = cy,      ly = 0.0f, lz = -sy;
    // up = fwd x left
    float ux = fy * lz - fz * ly;
    float uy = fz * lx - fx * lz;
    float uz = fx * ly - fy * lx;

    T3DMat4 matF = {{
        { lx * scale, ly * scale, lz * scale, 0.0f },
        { ux * scale, uy * scale, uz * scale, 0.0f },
        { fx * scale, fy * scale, fz * scale, 0.0f },
        { px * WORLD_SCALE, py * WORLD_SCALE, pz * WORLD_SCALE, 1.0f }
    }};
    t3d_mat4_to_fixed_3x4(m, &matF);

    t3d_matrix_push(m);
    rspq_block_run(g_blocks[id]);
    t3d_matrix_pop(1);
}

void scene_draw(int frame_idx, const GameState *g, const float cam_pos[3]) {
    g_mat_cursor = 0;

    // Configure lighting & hardware fog for all .t3dm models
    const AtmosphereState *a = &g->atmos;
    uint8_t amb[4] = { a->ambient_color.r, a->ambient_color.g, a->ambient_color.b, 255 };
    uint8_t sun[4] = { a->sun_color.r,     a->sun_color.g,     a->sun_color.b,     255 };
    fm_vec3_t sun_dir = {{ a->sun_dir[0], a->sun_dir[1], a->sun_dir[2] }};

    rdpq_set_mode_standard();
    rdpq_mode_zbuf(true, true);
    rdpq_mode_fog(RDPQ_FOG_STANDARD);
    rdpq_set_fog_color(RGBA32(a->fog_color.r, a->fog_color.g, a->fog_color.b, 255));
    t3d_fog_set_range(a->fog_near * WORLD_SCALE, a->fog_far * WORLD_SCALE);
    t3d_fog_set_enabled(true);

    t3d_light_set_ambient(amb);
    t3d_light_set_directional(0, sun, &sun_dir);
    t3d_light_set_count(1);

    // 1. Player Tractor + Articulated Semi-Trailer
    const TruckState *t = &g->truck;
    draw_instance(frame_idx, MDL_TRACTOR,
        t->world_pos[0], t->world_pos[1], t->world_pos[2],
        t->world_pitch, t->world_yaw, 1.0f);

    draw_instance(frame_idx, MDL_TRAILER,
        t->trailer_pos[0], t->trailer_pos[1], t->trailer_pos[2],
        t->trailer_pitch, t->trailer_yaw, 1.0f);

    // Maximum draw distance for roadside props (culled right past full fog)
    float max_prop_dist_sq = (a->fog_far + 20.0f) * (a->fog_far + 20.0f);

    // 2. Roadside props, gas stations, signs, and delivery depot
    const RoadWindow *rw = &g->road;
    for (int i = 0; i < ROAD_WINDOW_COUNT; i++) {
        const RoadSample *s = &rw->samples[i];
        float dx = s->pos[0] - cam_pos[0];
        float dz = s->pos[2] - cam_pos[2];
        float dist_sq = dx * dx + dz * dz;
        if (dist_sq > max_prop_dist_sq) continue;

        float rx = -cosf(s->yaw);
        float rz =  sinf(s->yaw);

        // Gas station canopy in right pullout (oriented so pillars sit on outer right)
        if (s->is_gas_station) {
            float lat = ROAD_HALF_WIDTH + ROAD_PULLOUT_EXTRA * 0.62f;
            draw_instance(frame_idx, MDL_GAS_STATION,
                s->pos[0] + rx * lat, s->pos[1], s->pos[2] + rz * lat,
                0.0f, s->yaw + 3.14159265f, 1.0f);
        }

        // 500m gas warning sign on right shoulder
        if (s->is_gas_sign) {
            float lat = ROAD_HALF_WIDTH + 2.2f;
            draw_instance(frame_idx, MDL_SIGN_GAS,
                s->pos[0] + rx * lat, s->pos[1], s->pos[2] + rz * lat,
                0.0f, s->yaw, 1.0f);
        }

        // Delivery depot finish gantry
        if (s->is_depot_end) {
            draw_instance(frame_idx, MDL_DEPOT_ARCH,
                s->pos[0], s->pos[1], s->pos[2],
                0.0f, s->yaw, 1.0f);
        }

        // Roadside northern pines & rocks (skip behind camera to keep triangle budget <= 1200)
        if (i < ROAD_WINDOW_BACK - 1) continue;
        for (int p = 0; p < 2; p++) {
            const RoadProp *pr = &s->props[p];
            if (pr->kind == PROP_NONE) continue;

            float px = s->pos[0] + rx * pr->lateral;
            float pz = s->pos[2] + rz * pr->lateral;
            float py = s->pos[1] - 0.35f; // Sit slightly embedded in forest slope

            ModelId mid = (pr->kind == PROP_PINE) ? MDL_PINE : MDL_ROCK;
            draw_instance(frame_idx, mid, px, py, pz, 0.0f, pr->yaw, pr->scale);
        }
    }

    // 3. Sparse Traffic Cars (only in driving & title screens)
    if (g->screen != SCREEN_GARAGE) {
        for (int i = 0; i < TRAFFIC_MAX_CARS; i++) {
            const TrafficCar *c = &g->traffic.cars[i];
            if (!c->active || !c->visible) continue;
            draw_instance(frame_idx, MDL_TRAFFIC_CAR,
                c->world_pos[0], c->world_pos[1], c->world_pos[2],
                c->world_pitch, c->world_yaw, 1.0f);
        }
    }
}
