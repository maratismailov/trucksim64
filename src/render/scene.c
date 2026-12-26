#include "scene.h"
#include "renderer.h"
#include "../platform.h"
#include "gen_assets.h"
#include <math.h>

#define MAX_SCENE_MATS 224

typedef enum {
    MDL_TRACTOR = 0,
    MDL_TRAILER,
    MDL_PINE,
    MDL_ROCK,
    MDL_BIRCH,
    MDL_BUSH,
    MDL_CABIN,
    MDL_POLE,
    MDL_BARN,
    MDL_GUARDRAIL,
    MDL_GANTRY,
    MDL_GAS_STATION,
    MDL_SIGN_GAS,
    MDL_DEPOT_ARCH,
    MDL_TRAFFIC_CAR,
    MDL_TRAFFIC_VAN,
    MDL_TRAFFIC_TRUCK,
    MDL_BRIDGE_PIER,
    MDL_CHEVRON_WALL,
    MDL_SIGN_TURN,
    MDL_TRAFFIC_LIGHT,
    MDL_COUNT
} ModelId;

static const ModelMesh *const g_models[MDL_COUNT] = {
    [MDL_TRACTOR]       = &mdl_tractor,
    [MDL_TRAILER]       = &mdl_trailer,
    [MDL_PINE]          = &mdl_pine_tree,
    [MDL_ROCK]          = &mdl_rock,
    [MDL_BIRCH]         = &mdl_birch_tree,
    [MDL_BUSH]          = &mdl_bush,
    [MDL_CABIN]         = &mdl_cabin,
    [MDL_POLE]          = &mdl_pole,
    [MDL_BARN]          = &mdl_barn,
    [MDL_GUARDRAIL]     = &mdl_guardrail,
    [MDL_GANTRY]        = &mdl_gantry,
    [MDL_GAS_STATION]   = &mdl_gas_station,
    [MDL_SIGN_GAS]      = &mdl_sign_gas,
    [MDL_DEPOT_ARCH]    = &mdl_depot_arch,
    [MDL_TRAFFIC_CAR]   = &mdl_traffic_car,
    [MDL_TRAFFIC_VAN]   = &mdl_traffic_van,
    [MDL_TRAFFIC_TRUCK] = &mdl_traffic_truck,
    [MDL_BRIDGE_PIER]   = &mdl_bridge_pier,
    [MDL_CHEVRON_WALL]  = &mdl_chevron_wall,
    [MDL_SIGN_TURN]     = &mdl_sign_turn,
    [MDL_TRAFFIC_LIGHT] = &mdl_traffic_light,
};

static Mtx     g_mats[FB_COUNT][MAX_SCENE_MATS] __attribute__((aligned(16)));
static Lights1 g_lights[FB_COUNT]               __attribute__((aligned(16)));
static int     g_mat_cursor  = 0;
static const u16 *g_bound_tex = NULL;

void scene_init(void) {
    /* All models are static F3DEX2 ModelMesh tables in gen_assets.c */
}

static int depth_to_fog_pos(float z_m) {
    float n = CAM_NEAR_M;
    float f = CAM_FAR_M;
    if (z_m <= n) return 0;
    if (z_m >= f) return 1000;
    float ndc = (f * (z_m - n)) / (z_m * (f - n));
    int pos = (int)(ndc * 1000.0f + 0.5f);
    if (pos < 0) pos = 0;
    if (pos > 999) pos = 999;
    return pos;
}

static void draw_instance_xyz(
    Gfx **gp,
    int frame_idx,
    ModelId id,
    float px, float py, float pz,
    float pitch, float yaw,
    float sx, float sy_scale, float sz
) {
    if (g_mat_cursor >= MAX_SCENE_MATS) return;
    Mtx *m = &g_mats[frame_idx][g_mat_cursor++];

    /* Orthonormal right-handed basis matching road frame at all headings (0..360 deg):
     * local +Z = forward, local +X = left, local +Y = up */
    float sy = sinf(yaw);
    float cy = cosf(yaw);
    float sp = sinf(pitch);
    float cp = cosf(pitch);

    float fx = sy * cp, fy = sp, fz = cy * cp;
    float lx = cy,      ly = 0.0f, lz = -sy;
    float ux = fy * lz - fz * ly;
    float uy = fz * lx - fx * lz;
    float uz = fx * ly - fy * lx;

    float mf[4][4] = {
        { lx * sx,       ly * sx,       lz * sx,       0.0f },
        { ux * sy_scale, uy * sy_scale, uz * sy_scale, 0.0f },
        { fx * sz,       fy * sz,       fz * sz,       0.0f },
        { px * WORLD_SCALE, py * WORLD_SCALE, pz * WORLD_SCALE, 1.0f }
    };
    guMtxF2L(mf, m);

    Gfx *glistp = *gp;
    const ModelMesh *mesh = g_models[id];

    if (g_bound_tex != mesh->tex) {
        gDPPipeSync(glistp++);
        gDPLoadTextureBlock(
            glistp++, phys_addr(mesh->tex),
            G_IM_FMT_RGBA, G_IM_SIZ_16b, 32, 32, 0,
            G_TX_WRAP | G_TX_NOMIRROR, G_TX_WRAP | G_TX_NOMIRROR,
            5, 5, G_TX_NOLOD, G_TX_NOLOD
        );
        g_bound_tex = mesh->tex;
    }

    gSPMatrix(glistp++, phys_addr(m), G_MTX_MODELVIEW | G_MTX_LOAD | G_MTX_NOPUSH);

    for (u16 b = 0; b < mesh->batch_count; b++) {
        const ModelBatch *mb = &mesh->batches[b];
        gSPVertex(glistp++, phys_addr(&mesh->verts[mb->vtx_offset]), mb->vtx_count, 0);

        const u8 *idx = &mesh->indices[mb->idx_offset];
        u16 t = 0;
        while (t + 1 < mb->tri_count) {
            gSP2Triangles(
                glistp++,
                idx[0], idx[1], idx[2], 0,
                idx[3], idx[4], idx[5], 0
            );
            idx += 6;
            t += 2;
        }
        if (t < mb->tri_count) {
            gSP1Triangle(glistp++, idx[0], idx[1], idx[2], 0);
        }
    }

    *gp = glistp;
}

static inline void draw_instance(
    Gfx **gp,
    int frame_idx,
    ModelId id,
    float px, float py, float pz,
    float pitch, float yaw,
    float scale
) {
    draw_instance_xyz(gp, frame_idx, id, px, py, pz, pitch, yaw, scale, scale, scale);
}

void scene_draw(Gfx **gp, int frame_idx, const GameState *g, const float cam_pos[3]) {
    g_mat_cursor = 0;
    g_bound_tex  = NULL;

    const AtmosphereState *a = &g->atmos;
    Lights1 *lt = &g_lights[frame_idx];

    lt->a.l.col[0]  = lt->a.l.colc[0] = a->ambient_color.r;
    lt->a.l.col[1]  = lt->a.l.colc[1] = a->ambient_color.g;
    lt->a.l.col[2]  = lt->a.l.colc[2] = a->ambient_color.b;
    lt->a.l.pad1    = 0;
    lt->a.l.pad2    = 0;

    lt->l[0].l.col[0]  = lt->l[0].l.colc[0] = a->sun_color.r;
    lt->l[0].l.col[1]  = lt->l[0].l.colc[1] = a->sun_color.g;
    lt->l[0].l.col[2]  = lt->l[0].l.colc[2] = a->sun_color.b;
    lt->l[0].l.pad1    = 0;
    lt->l[0].l.pad2    = 0;
    lt->l[0].l.dir[0]  = (s8)(a->sun_dir[0] * 127.0f);
    lt->l[0].l.dir[1]  = (s8)(a->sun_dir[1] * 127.0f);
    lt->l[0].l.dir[2]  = (s8)(a->sun_dir[2] * 127.0f);
    lt->l[0].l.pad3    = 0;

    int fog_min = depth_to_fog_pos(a->fog_near);
    int fog_max = depth_to_fog_pos(a->fog_far);
    if (fog_max <= fog_min) fog_max = fog_min + 1;
    if (fog_max > 1000) fog_max = 1000;

    Gfx *glistp = *gp;

    gDPPipeSync(glistp++);
    gDPSetCycleType(glistp++, G_CYC_2CYCLE);
    gDPSetFogColor(glistp++, a->fog_color.r, a->fog_color.g, a->fog_color.b, 255);
    gDPSetCombineMode(glistp++, G_CC_MODULATERGB, G_CC_PASS2);
    gDPSetRenderMode(glistp++, G_RM_FOG_SHADE_A, G_RM_ZB_OPA_SURF2);
    gDPSetTexturePersp(glistp++, G_TP_PERSP);
    gDPSetTextureFilter(glistp++, G_TF_BILERP);
    gSPTexture(glistp++, 0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON);

    gSPFogPosition(glistp++, fog_min, fog_max);
    gSPNumLights(glistp++, NUMLIGHTS_1);
    gSPLight(glistp++, phys_addr(&lt->l[0]), 1);
    gSPLight(glistp++, phys_addr(&lt->a),    2);

    gSPClearGeometryMode(glistp++, G_CULL_FRONT);
    gSPSetGeometryMode(glistp++, G_ZBUFFER | G_SHADE | G_SHADING_SMOOTH | G_CULL_BACK | G_LIGHTING | G_FOG);

    /* 1. Player Tractor + Articulated Semi-Trailer */
    const TruckState *t = &g->truck;
    draw_instance(&glistp, frame_idx, MDL_TRACTOR,
        t->world_pos[0], t->world_pos[1], t->world_pos[2],
        t->world_pitch, t->world_yaw, 1.0f);

    draw_instance(&glistp, frame_idx, MDL_TRAILER,
        t->trailer_pos[0], t->trailer_pos[1], t->trailer_pos[2],
        t->trailer_pitch, t->trailer_yaw, 1.0f);

    float max_prop_dist_sq = (a->fog_far + 24.0f) * (a->fog_far + 24.0f);
    const RoadWindow *rw = &g->road;

    /* 2. Interchange bridge piers & intersection signals/barricades/signs (high priority) */
    for (int i = 0; i < rw->bridge_pier_count; i++) {
        const RoadBridgePier *bp = &rw->bridge_piers[i];
        float dx = bp->pos[0] - cam_pos[0];
        float dz = bp->pos[2] - cam_pos[2];
        if (dx * dx + dz * dz > max_prop_dist_sq) continue;
        draw_instance_xyz(&glistp, frame_idx, MDL_BRIDGE_PIER,
            bp->pos[0], bp->pos[1], bp->pos[2],
            0.0f, bp->yaw, 1.0f, bp->height, 1.0f);
    }

    for (int i = 0; i < rw->extra_prop_count; i++) {
        const RoadExtraProp *ep = &rw->extra_props[i];
        float dx = ep->pos[0] - cam_pos[0];
        float dz = ep->pos[2] - cam_pos[2];
        if (dx * dx + dz * dz > max_prop_dist_sq) continue;
        ModelId mid = MDL_SIGN_TURN;
        switch (ep->kind) {
            case EXTRA_PROP_TRAFFIC_LIGHT: mid = MDL_TRAFFIC_LIGHT; break;
            case EXTRA_PROP_CHEVRON_WALL:  mid = MDL_CHEVRON_WALL;  break;
            case EXTRA_PROP_SIGN_TURN:     mid = MDL_SIGN_TURN;     break;
            case EXTRA_PROP_GANTRY:        mid = MDL_GANTRY;        break;
        }
        draw_instance_xyz(&glistp, frame_idx, mid,
            ep->pos[0], ep->pos[1], ep->pos[2],
            0.0f, ep->yaw, ep->scale_x, ep->scale_y, 1.0f);
    }

    /* 3. Lively multi-lane ETS2 Traffic (sedans, delivery vans, cargo trucks) */
    if (g->screen != SCREEN_GARAGE) {
        for (int i = 0; i < TRAFFIC_MAX_CARS; i++) {
            const TrafficCar *c = &g->traffic.cars[i];
            if (!c->active || !c->visible) continue;
            ModelId mid = MDL_TRAFFIC_CAR;
            if (c->kind == TRAFFIC_VAN)   mid = MDL_TRAFFIC_VAN;
            if (c->kind == TRAFFIC_TRUCK) mid = MDL_TRAFFIC_TRUCK;
            draw_instance(&glistp, frame_idx, mid,
                c->world_pos[0], c->world_pos[1], c->world_pos[2],
                c->world_pitch, c->world_yaw, 1.0f);
        }
    }

    /* 4. Roadside props, gas stations, gantries, signs, and delivery depot */
    for (int i = 0; i < ROAD_WINDOW_COUNT; i++) {
        const RoadSample *s = &rw->samples[i];
        float dx = s->pos[0] - cam_pos[0];
        float dz = s->pos[2] - cam_pos[2];
        float dist_sq = dx * dx + dz * dz;
        if (dist_sq > max_prop_dist_sq) continue;

        float rx = -cosf(s->yaw);
        float rz =  sinf(s->yaw);
        float hw = s->half_width;

        if (s->is_gas_station) {
            float lat = hw + ROAD_PULLOUT_EXTRA * 0.62f;
            draw_instance(&glistp, frame_idx, MDL_GAS_STATION,
                s->pos[0] + rx * lat, s->pos[1], s->pos[2] + rz * lat,
                0.0f, s->yaw + 3.14159265f, 1.0f);
        }

        if (s->is_gas_sign) {
            float lat = hw + 2.2f;
            draw_instance(&glistp, frame_idx, MDL_SIGN_GAS,
                s->pos[0] + rx * lat, s->pos[1], s->pos[2] + rz * lat,
                0.0f, s->yaw, 1.0f);
        }

        if (s->is_depot_end) {
            float sx = (hw + 1.6f) / 6.6f;
            draw_instance_xyz(&glistp, frame_idx, MDL_DEPOT_ARCH,
                s->pos[0], s->pos[1], s->pos[2],
                0.0f, s->yaw, sx, 1.0f, 1.0f);
        }

        if (s->is_gantry) {
            float sx = (hw + 1.6f) / 6.6f;
            draw_instance_xyz(&glistp, frame_idx, MDL_GANTRY,
                s->pos[0], s->pos[1], s->pos[2],
                0.0f, s->yaw, sx, 1.05f, 1.0f);
        }

        if (i < ROAD_WINDOW_BACK - 1) continue;
        for (int p = 0; p < ROAD_MAX_PROPS_PER_SEG; p++) {
            const RoadProp *pr = &s->props[p];
            if (pr->kind == PROP_NONE) continue;

            float px = s->pos[0] + rx * pr->lateral;
            float pz = s->pos[2] + rz * pr->lateral;
            float py = s->pos[1] - 0.35f;
            float prop_yaw = pr->yaw;
            float prop_pitch = 0.0f;
            ModelId mid = MDL_PINE;

            switch (pr->kind) {
                case PROP_PINE:      mid = MDL_PINE;      break;
                case PROP_ROCK:      mid = MDL_ROCK;      break;
                case PROP_BIRCH:     mid = MDL_BIRCH;     break;
                case PROP_BUSH:      mid = MDL_BUSH;      py = s->pos[1] - 0.15f; break;
                case PROP_CABIN:     mid = MDL_CABIN;     py = s->pos[1] - 0.55f; prop_yaw = s->yaw + pr->yaw; break;
                case PROP_BARN:      mid = MDL_BARN;      py = s->pos[1] - 0.65f; prop_yaw = s->yaw + pr->yaw; break;
                case PROP_POLE:      mid = MDL_POLE;      py = s->pos[1] - 0.25f; prop_yaw = s->yaw + pr->yaw; break;
                case PROP_GUARDRAIL: mid = MDL_GUARDRAIL; py = s->pos[1]; prop_yaw = s->yaw; prop_pitch = s->pitch; break;
                default: continue;
            }
            draw_instance(&glistp, frame_idx, mid, px, py, pz, prop_pitch, prop_yaw, pr->scale);
        }
    }

    *gp = glistp;
}
