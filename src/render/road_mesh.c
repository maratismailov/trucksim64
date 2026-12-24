#include "road_mesh.h"
#include "renderer.h"
#include <libdragon.h>
#include <t3d/t3d.h>
#include <math.h>
#include <stdint.h>

// 23 rings -> 46 vertices -> 23 T3DVertPacked per strip (well under 70-vert RSP cache)
#define STRIP_PACKED_COUNT ROAD_WINDOW_COUNT
#define TERRAIN_OUTER_W    30.0f
#define TERRAIN_DROP_Y     -1.35f

static sprite_t      *g_tex_asphalt  = NULL;
static sprite_t      *g_tex_shoulder = NULL;
static T3DMat4FP     *g_identity_mat = NULL;

// Triple-buffered uncached vertex strips: 0=asphalt, 1=left shoulder, 2=right shoulder
static T3DVertPacked *g_strip_verts[FB_COUNT][3];

void road_mesh_init(void) {
    g_tex_asphalt  = sprite_load("rom:/tex/road_asphalt.sprite");
    g_tex_shoulder = sprite_load("rom:/tex/road_shoulder.sprite");

    g_identity_mat = malloc_uncached(sizeof(T3DMat4FP));
    fm_mat4_t id;
    fm_mat4_identity(&id);
    t3d_mat4_to_fixed(g_identity_mat, &id);

    for (int f = 0; f < FB_COUNT; f++) {
        for (int s = 0; s < 3; s++) {
            g_strip_verts[f][s] = malloc_uncached(sizeof(T3DVertPacked) * STRIP_PACKED_COUNT);
        }
    }
}

static inline int16_t to_s16(float meters) {
    float v = meters * WORLD_SCALE;
    if (v >  32000.0f) v =  32000.0f;
    if (v < -32000.0f) v = -32000.0f;
    return (int16_t)v;
}

static uint32_t eval_road_vertex_rgba(
    float wx, float wz,
    const TruckState *truck,
    const AtmosphereState *atmos,
    float tint_r, float tint_g, float tint_b
) {
    // Base lighting = ambient + upward-facing diffuse sun component
    float sun_up = atmos->sun_dir[1];
    if (sun_up < 0.0f) sun_up = 0.0f;

    float r = ((float)atmos->ambient_color.r + (float)atmos->sun_color.r * sun_up * 0.72f) * tint_r;
    float g = ((float)atmos->ambient_color.g + (float)atmos->sun_color.g * sun_up * 0.72f) * tint_g;
    float b = ((float)atmos->ambient_color.b + (float)atmos->sun_color.b * sun_up * 0.72f) * tint_b;

    // Night headlight beam projection onto road & shoulders (zero alpha overdraw!)
    if (atmos->headlight_power > 0.02f) {
        float dx = wx - truck->world_pos[0];
        float dz = wz - truck->world_pos[2];
        float sy = sinf(truck->world_yaw);
        float cy = cosf(truck->world_yaw);
        float fwd =  dx * sy + dz * cy;
        float lat = -dx * cy + dz * sy;

        if (fwd > -2.0f && fwd < 82.0f) {
            float half_cone = 4.6f + fwd * 0.145f;
            float alat = fabsf(lat);
            if (alat < half_cone) {
                float dist_falloff = 1.0f - (fwd / 82.0f);
                if (dist_falloff > 1.0f) dist_falloff = 1.0f;
                dist_falloff *= dist_falloff;
                float lat_falloff = 1.0f - (alat / half_cone);
                float beam = dist_falloff * lat_falloff * atmos->headlight_power;
                r += 215.0f * beam;
                g += 196.0f * beam;
                b += 142.0f * beam;
            }
        }
    }

    int ri = (int)r; if (ri < 0) ri = 0; if (ri > 255) ri = 255;
    int gi = (int)g; if (gi < 0) gi = 0; if (gi > 255) gi = 255;
    int bi = (int)b; if (bi < 0) bi = 0; if (bi > 255) bi = 255;
    return ((uint32_t)ri << 24) | ((uint32_t)gi << 16) | ((uint32_t)bi << 8) | 0xFFu;
}

static void draw_strip(const T3DVertPacked *verts, sprite_t *tex) {
    rdpq_sprite_upload(TILE0, tex, &(rdpq_texparms_t){
        .s.repeats = REPEAT_INFINITE,
        .t.repeats = REPEAT_INFINITE,
    });

    t3d_vert_load(verts, 0, ROAD_WINDOW_COUNT * 2);

    // Each segment i connects ring i (2*i, 2*i+1) to ring i+1 (2*i+2, 2*i+3).
    // posA = left edge (+X at yaw=0), posB = right edge (-X at yaw=0)
    // CCW upward-facing (+Y normal) winding: (L0, R1, L1) and (L0, R0, R1)
    for (int i = 0; i < ROAD_WINDOW_COUNT - 1; i++) {
        int l0 = i * 2;
        int r0 = l0 + 1;
        int l1 = l0 + 2;
        int r1 = l0 + 3;
        t3d_tri_draw(l0, r1, l1);
        t3d_tri_draw(l0, r0, r1);
    }
    t3d_tri_sync();
}

void road_mesh_draw(
    int frame_idx,
    const RoadWindow *rw,
    const TruckState *truck,
    const AtmosphereState *atmos
) {
    T3DVertPacked *v_road  = g_strip_verts[frame_idx][0];
    T3DVertPacked *v_left  = g_strip_verts[frame_idx][1];
    T3DVertPacked *v_right = g_strip_verts[frame_idx][2];

    uint16_t norm_up = t3d_vert_pack_normal(&(fm_vec3_t){{ 0.0f, 1.0f, 0.0f }});

    for (int i = 0; i < ROAD_WINDOW_COUNT; i++) {
        const RoadSample *s = &rw->samples[i];
        // Right vector: (-cos(yaw), 0, sin(yaw))
        float rx = -cosf(s->yaw);
        float rz =  sinf(s->yaw);

        float cx = s->pos[0];
        float cy = s->pos[1];
        float cz = s->pos[2];

        float left_edge  = -ROAD_HALF_WIDTH;
        float right_edge =  ROAD_HALF_WIDTH + s->pullout_width;
        float left_far   = -TERRAIN_OUTER_W;
        float right_far  =  TERRAIN_OUTER_W + s->pullout_width;

        // V coordinate in 10.5 fixed-point pixels (mod 16 segs to prevent int16 overflow!)
        // 1 segment = 20m -> 2 repeats of 32px texture = 64px -> 64 * 32 = 2048
        int16_t v_coord = (int16_t)(((s->seg_idx & 7u) * 2048u) - 8192);
        // Continuous V across window without wrap seam:
        v_coord = (int16_t)(((int32_t)(i - ROAD_WINDOW_BACK) + (int32_t)(rw->origin_seg & 3u)) * 2048);

        // Asphalt edges
        float alx = cx + rx * left_edge;
        float alz = cz + rz * left_edge;
        float arx = cx + rx * right_edge;
        float arz = cz + rz * right_edge;

        uint32_t col_al = eval_road_vertex_rgba(alx, alz, truck, atmos, 1.0f, 1.0f, 1.0f);
        uint32_t col_ar = eval_road_vertex_rgba(arx, arz, truck, atmos, 1.0f, 1.0f, 1.0f);

        v_road[i] = (T3DVertPacked){
            .posA  = { to_s16(alx), to_s16(cy), to_s16(alz) },
            .normA = norm_up,
            .posB  = { to_s16(arx), to_s16(cy), to_s16(arz) },
            .normB = norm_up,
            .rgbaA = col_al,
            .rgbaB = col_ar,
            .stA   = { 0, v_coord },
            .stB   = { 32 * 32, v_coord }, // 1 full 32px width across road
        };

        // Left terrain skirt (outer far -> left asphalt edge)
        float flx = cx + rx * left_far;
        float flz = cz + rz * left_far;
        uint32_t col_fl = eval_road_vertex_rgba(flx, flz, truck, atmos, 0.78f, 0.84f, 0.80f);
        uint32_t col_sl = eval_road_vertex_rgba(alx, alz, truck, atmos, 0.94f, 0.96f, 0.94f);

        v_left[i] = (T3DVertPacked){
            .posA  = { to_s16(flx), to_s16(cy + TERRAIN_DROP_Y), to_s16(flz) },
            .normA = norm_up,
            .posB  = { to_s16(alx), to_s16(cy - 0.04f), to_s16(alz) },
            .normB = norm_up,
            .rgbaA = col_fl,
            .rgbaB = col_sl,
            .stA   = { 32 * 32, v_coord },
            .stB   = { 0, v_coord },
        };

        // Right terrain skirt (right asphalt edge -> outer far)
        float frx = cx + rx * right_far;
        float frz = cz + rz * right_far;
        uint32_t col_sr = eval_road_vertex_rgba(arx, arz, truck, atmos, 0.94f, 0.96f, 0.94f);
        uint32_t col_fr = eval_road_vertex_rgba(frx, frz, truck, atmos, 0.78f, 0.84f, 0.80f);

        v_right[i] = (T3DVertPacked){
            .posA  = { to_s16(arx), to_s16(cy - 0.04f), to_s16(arz) },
            .normA = norm_up,
            .posB  = { to_s16(frx), to_s16(cy + TERRAIN_DROP_Y), to_s16(frz) },
            .normB = norm_up,
            .rgbaA = col_sr,
            .rgbaB = col_fr,
            .stA   = { 0, v_coord },
            .stB   = { 32 * 32, v_coord },
        };
    }

    // Set RDP state for fogged, textured, vertex-shaded road strips
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_TEX_SHADE);
    rdpq_mode_fog(RDPQ_FOG_STANDARD);
    rdpq_set_fog_color(RGBA32(atmos->fog_color.r, atmos->fog_color.g, atmos->fog_color.b, 255));
    rdpq_mode_zbuf(true, true);
    rdpq_mode_filter(FILTER_BILINEAR);

    // Disable directional lighting for road (we baked ambient + sun + headlights into RGBA)
    t3d_light_set_count(0);
    t3d_light_set_ambient((uint8_t[]){ 255, 255, 255, 255 });
    t3d_fog_set_range(atmos->fog_near * WORLD_SCALE, atmos->fog_far * WORLD_SCALE);
    t3d_fog_set_enabled(true);

    t3d_state_set_drawflags(T3D_FLAG_SHADED | T3D_FLAG_TEXTURED | T3D_FLAG_DEPTH);

    t3d_matrix_push(g_identity_mat);
    draw_strip(v_road, g_tex_asphalt);
    draw_strip(v_left, g_tex_shoulder);
    draw_strip(v_right, g_tex_shoulder);
    t3d_matrix_pop(1);
}
