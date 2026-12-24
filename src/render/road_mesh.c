#include "road_mesh.h"
#include "renderer.h"
#include "../platform.h"
#include "gen_assets.h"
#include <math.h>
#include <stdint.h>

#define STRIP_VERTS     (ROAD_WINDOW_COUNT * 2) /* 46 vertices per strip */
#define TERRAIN_OUTER_W 30.0f
#define TERRAIN_DROP_Y  -1.35f

/* Double-buffered road & shoulder vertex strips: 0=asphalt, 1=left skirt, 2=right skirt */
static Vtx g_strip_verts[FB_COUNT][3][STRIP_VERTS] __attribute__((aligned(16)));

void road_mesh_init(void) {
    /* Textures are static 32x32 RGBA5551 arrays from gen_assets.c */
}

static inline s16 to_s16(float meters) {
    float v = meters * WORLD_SCALE;
    if (v >  32000.0f) v =  32000.0f;
    if (v < -32000.0f) v = -32000.0f;
    return (s16)v;
}

static void eval_road_vertex_rgba(
    float wx, float wz,
    const TruckState *truck,
    const AtmosphereState *atmos,
    const float cam_pos[3],
    float tint_r, float tint_g, float tint_b,
    u8 out_cn[4]
) {
    /* Base lighting = ambient + upward-facing diffuse sun component */
    float sun_up = atmos->sun_dir[1];
    if (sun_up < 0.0f) sun_up = 0.0f;

    float r = ((float)atmos->ambient_color.r + (float)atmos->sun_color.r * sun_up * 0.72f) * tint_r;
    float g = ((float)atmos->ambient_color.g + (float)atmos->sun_color.g * sun_up * 0.72f) * tint_g;
    float b = ((float)atmos->ambient_color.b + (float)atmos->sun_color.b * sun_up * 0.72f) * tint_b;

    /* Night headlight beam projection onto road & shoulders (zero alpha overdraw!) */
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

    /* Hardware RDP fog alpha (0=clear, 255=full fog) interpolated per-pixel by G_RM_FOG_SHADE_A */
    float cdx = wx - cam_pos[0];
    float cdz = wz - cam_pos[2];
    float dist = sqrtf(cdx * cdx + cdz * cdz);
    float fog_f = 0.0f;
    float fog_span = atmos->fog_far - atmos->fog_near;
    if (fog_span > 1.0f && dist > atmos->fog_near) {
        fog_f = (dist - atmos->fog_near) / fog_span;
        if (fog_f > 1.0f) fog_f = 1.0f;
    }

    int ri = (int)r; if (ri < 0) ri = 0; if (ri > 255) ri = 255;
    int gi = (int)g; if (gi < 0) gi = 0; if (gi > 255) gi = 255;
    int bi = (int)b; if (bi < 0) bi = 0; if (bi > 255) bi = 255;
    int fi = (int)(fog_f * 255.0f + 0.5f);
    if (fi < 0) fi = 0;
    if (fi > 255) fi = 255;

    out_cn[0] = (u8)ri;
    out_cn[1] = (u8)gi;
    out_cn[2] = (u8)bi;
    out_cn[3] = (u8)fi;
}

static inline void set_vtx(Vtx *v, float x, float y, float z, s16 s, s16 t, const u8 cn[4]) {
    v->v.ob[0] = to_s16(x);
    v->v.ob[1] = to_s16(y);
    v->v.ob[2] = to_s16(z);
    v->v.flag  = 0;
    v->v.tc[0] = s;
    v->v.tc[1] = t;
    v->v.cn[0] = cn[0];
    v->v.cn[1] = cn[1];
    v->v.cn[2] = cn[2];
    v->v.cn[3] = cn[3];
}

static void draw_strip(Gfx **gp, const Vtx *verts, const u16 *tex) {
    Gfx *glistp = *gp;

    gDPPipeSync(glistp++);
    gDPLoadTextureBlock(
        glistp++, phys_addr(tex),
        G_IM_FMT_RGBA, G_IM_SIZ_16b, 32, 32, 0,
        G_TX_WRAP | G_TX_NOMIRROR, G_TX_WRAP | G_TX_NOMIRROR,
        5, 5, G_TX_NOLOD, G_TX_NOLOD
    );

    /* F3DEX2 RSP vertex buffer holds 32 vertices -> render 23 rings in 2 overlapping chunks:
     * Chunk 0: rings 0..15 (32 verts, 15 quads)
     * Chunk 1: rings 15..22 (16 verts, 7 quads) */
    int ring_start = 0;
    while (ring_start < ROAD_WINDOW_COUNT - 1) {
        int rings_left = ROAD_WINDOW_COUNT - ring_start;
        int chunk_rings = (rings_left > 16) ? 16 : rings_left;
        int vert_count  = chunk_rings * 2;

        gSPVertex(glistp++, phys_addr(&verts[ring_start * 2]), vert_count, 0);
        for (int i = 0; i < chunk_rings - 1; i++) {
            int l0 = i * 2;
            int r0 = l0 + 1;
            int l1 = l0 + 2;
            int r1 = l0 + 3;
            /* CCW upward-facing (+Y normal) winding */
            gSP2Triangles(glistp++, l0, r1, l1, 0, l0, r0, r1, 0);
        }

        ring_start += (chunk_rings - 1);
    }

    *gp = glistp;
}

void road_mesh_draw(
    Gfx **gp,
    int frame_idx,
    const RoadWindow *rw,
    const TruckState *truck,
    const AtmosphereState *atmos,
    const float cam_pos[3]
) {
    Vtx *v_road  = g_strip_verts[frame_idx][0];
    Vtx *v_left  = g_strip_verts[frame_idx][1];
    Vtx *v_right = g_strip_verts[frame_idx][2];

    for (int i = 0; i < ROAD_WINDOW_COUNT; i++) {
        const RoadSample *s = &rw->samples[i];
        float rx = -cosf(s->yaw);
        float rz =  sinf(s->yaw);

        float cx = s->pos[0];
        float cy = s->pos[1];
        float cz = s->pos[2];

        float left_edge  = -ROAD_HALF_WIDTH;
        float right_edge =  ROAD_HALF_WIDTH + s->pullout_width;
        float left_far   = -TERRAIN_OUTER_W;
        float right_far  =  TERRAIN_OUTER_W + s->pullout_width;

        /* Continuous S10.5 V coordinate centered around 0 ([-22528..+22528], zero s16 overflow).
         * 1 segment = 20m = 2 exact 32px texture repeats (2048 units), so texture phase is seamless across origin shifts. */
        s16 v_coord = (s16)((int32_t)(i - (ROAD_WINDOW_COUNT / 2)) * 2048);

        /* Asphalt edges */
        float alx = cx + rx * left_edge;
        float alz = cz + rz * left_edge;
        float arx = cx + rx * right_edge;
        float arz = cz + rz * right_edge;

        u8 col_al[4], col_ar[4];
        eval_road_vertex_rgba(alx, alz, truck, atmos, cam_pos, 1.0f, 1.0f, 1.0f, col_al);
        eval_road_vertex_rgba(arx, arz, truck, atmos, cam_pos, 1.0f, 1.0f, 1.0f, col_ar);

        set_vtx(&v_road[i * 2 + 0], alx, cy, alz, 0,       v_coord, col_al);
        set_vtx(&v_road[i * 2 + 1], arx, cy, arz, 32 * 32, v_coord, col_ar);

        /* Left terrain skirt */
        float flx = cx + rx * left_far;
        float flz = cz + rz * left_far;
        u8 col_fl[4], col_sl[4];
        eval_road_vertex_rgba(flx, flz, truck, atmos, cam_pos, 0.78f, 0.84f, 0.80f, col_fl);
        eval_road_vertex_rgba(alx, alz, truck, atmos, cam_pos, 0.94f, 0.96f, 0.94f, col_sl);

        set_vtx(&v_left[i * 2 + 0], flx, cy + TERRAIN_DROP_Y, flz, 32 * 32, v_coord, col_fl);
        set_vtx(&v_left[i * 2 + 1], alx, cy - 0.04f,          alz, 0,       v_coord, col_sl);

        /* Right terrain skirt */
        float frx = cx + rx * right_far;
        float frz = cz + rz * right_far;
        u8 col_sr[4], col_fr[4];
        eval_road_vertex_rgba(arx, arz, truck, atmos, cam_pos, 0.94f, 0.96f, 0.94f, col_sr);
        eval_road_vertex_rgba(frx, frz, truck, atmos, cam_pos, 0.78f, 0.84f, 0.80f, col_fr);

        set_vtx(&v_right[i * 2 + 0], arx, cy - 0.04f,          arz, 0,       v_coord, col_sr);
        set_vtx(&v_right[i * 2 + 1], frx, cy + TERRAIN_DROP_Y, frz, 32 * 32, v_coord, col_fr);
    }

    Gfx *glistp = *gp;

    float n = CAM_NEAR_M;
    float f = CAM_FAR_M;
    float ndc_near = (atmos->fog_near <= n) ? 0.0f : ((atmos->fog_near >= f) ? 1.0f : (f * (atmos->fog_near - n)) / (atmos->fog_near * (f - n)));
    float ndc_far  = (atmos->fog_far  <= n) ? 0.0f : ((atmos->fog_far  >= f) ? 1.0f : (f * (atmos->fog_far  - n)) / (atmos->fog_far  * (f - n)));
    int fog_min = (int)(ndc_near * 1000.0f + 0.5f);
    int fog_max = (int)(ndc_far  * 1000.0f + 0.5f);
    if (fog_min < 0) fog_min = 0;
    if (fog_min > 998) fog_min = 998;
    if (fog_max <= fog_min) fog_max = fog_min + 1;
    if (fog_max > 1000) fog_max = 1000;

    /* 2-cycle mode: Cycle 1 = TEX * SHADE, Cycle 2 = PASS2, Blender = Hardware Fog + Z-buf */
    gDPPipeSync(glistp++);
    gDPSetCycleType(glistp++, G_CYC_2CYCLE);
    gDPSetFogColor(glistp++, atmos->fog_color.r, atmos->fog_color.g, atmos->fog_color.b, 255);
    gDPSetCombineMode(glistp++, G_CC_MODULATERGB, G_CC_PASS2);
    gDPSetRenderMode(glistp++, G_RM_FOG_SHADE_A, G_RM_ZB_OPA_SURF2);
    gDPSetTexturePersp(glistp++, G_TP_PERSP);
    gDPSetTextureFilter(glistp++, G_TF_BILERP);
    gSPTexture(glistp++, 0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON);
    gSPFogPosition(glistp++, fog_min, fog_max);

    gSPClearGeometryMode(glistp++, G_LIGHTING | G_CULL_FRONT);
    gSPSetGeometryMode(glistp++, G_ZBUFFER | G_SHADE | G_SHADING_SMOOTH | G_CULL_BACK | G_FOG);

    draw_strip(&glistp, v_road,  tex_road_asphalt);
    draw_strip(&glistp, v_left,  tex_road_shoulder);
    draw_strip(&glistp, v_right, tex_road_shoulder);

    *gp = glistp;
}
