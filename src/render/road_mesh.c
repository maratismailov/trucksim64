#include "road_mesh.h"
#include "renderer.h"
#include "../platform.h"
#include "gen_assets.h"
#include <math.h>
#include <stdint.h>

/* 2 sub-steps per segment -> 45 rings (every 10m) for silk-smooth 90/270-deg turns */
#define MAIN_RINGS           ((ROAD_WINDOW_COUNT - 1) * 2 + 1) /* 45 rings */
#define MAIN_STRIP_VERTS     (MAIN_RINGS * 2)                  /* 90 verts */
#define TERRAIN_OUTER_EXTRA  26.0f
#define TERRAIN_DROP_Y       -1.35f

#define MAX_BRIDGE_WALLS     16
#define BRIDGE_WALL_MAX_PTS  16 /* 32 verts max -> 1 RSP batch */

/* Double-buffered main road & shoulder vertex strips: 0=asphalt, 1=left skirt, 2=right skirt */
static Vtx g_strip_verts[FB_COUNT][3][MAIN_STRIP_VERTS] __attribute__((aligned(16)));

/* Double-buffered secondary road strips (interchange ramps, loops, crossing highways, crossroads) */
static Vtx g_extra_verts[FB_COUNT][ROAD_MAX_EXTRA_STRIPS][ROAD_EXTRA_MAX_PTS * 2] __attribute__((aligned(16)));

/* Double-buffered concrete bridge parapet / viaduct side walls */
static Vtx g_bridge_verts[FB_COUNT][MAX_BRIDGE_WALLS][BRIDGE_WALL_MAX_PTS * 2] __attribute__((aligned(16)));

typedef struct {
    float        cx, cy, cz;
    float        yaw;
    float        half_w;
    float        pullout;
    float        elev;
    RoadLaneKind lane_kind;
    bool         is_bridge;
    bool         no_skirt_l;
    bool         no_skirt_r;
} SubRing;

void road_mesh_init(void) {
    /* Textures are static 32x32 RGBA5551 arrays from gen_assets.c */
}

static inline s16 to_s16(float meters) {
    float v = meters * WORLD_SCALE;
    if (v >  32000.0f) v =  32000.0f;
    if (v < -32000.0f) v = -32000.0f;
    return (s16)v;
}

static const u16 *lane_kind_tex(RoadLaneKind lk) {
    switch (lk) {
        case ROAD_LANES_4:    return tex_road_4lane;
        case ROAD_LANES_6:    return tex_road_6lane;
        case ROAD_LANES_RAMP: return tex_road_ramp;
        case ROAD_LANES_2:
        default:              return tex_road_asphalt;
    }
}

static void eval_road_vertex_rgba(
    float wx, float wz,
    const TruckState *truck,
    const AtmosphereState *atmos,
    const float cam_pos[3],
    float tint_r, float tint_g, float tint_b,
    u8 out_cn[4]
) {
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

static void bind_tex(Gfx **gp, const u16 **cur_tex, const u16 *tex) {
    if (*cur_tex == tex) return;
    Gfx *glistp = *gp;
    gDPPipeSync(glistp++);
    gDPLoadTextureBlock(
        glistp++, phys_addr(tex),
        G_IM_FMT_RGBA, G_IM_SIZ_16b, 32, 32, 0,
        G_TX_WRAP | G_TX_NOMIRROR, G_TX_WRAP | G_TX_NOMIRROR,
        5, 5, G_TX_NOLOD, G_TX_NOLOD
    );
    *cur_tex = tex;
    *gp = glistp;
}

/* Draws a contiguous range of quads [q_start .. q_end) from a 2-vert-per-ring strip */
static void draw_strip_range(Gfx **gp, const Vtx *verts, int q_start, int q_end) {
    Gfx *glistp = *gp;
    int ring_cur = q_start;
    while (ring_cur < q_end) {
        int quads_left  = q_end - ring_cur;
        int chunk_quads = (quads_left > 15) ? 15 : quads_left;
        int vert_count  = (chunk_quads + 1) * 2;

        gSPVertex(glistp++, phys_addr(&verts[ring_cur * 2]), vert_count, 0);
        for (int i = 0; i < chunk_quads; i++) {
            int l0 = i * 2;
            int r0 = l0 + 1;
            int l1 = l0 + 2;
            int r1 = l0 + 3;
            gSP2Triangles(glistp++, l0, r1, l1, 0, l0, r0, r1, 0);
        }
        ring_cur += chunk_quads;
    }
    *gp = glistp;
}

/* Draws a skirt strip skipping any masked quads (intersections, bridges, ramp merges) */
static void draw_masked_skirt(Gfx **gp, const Vtx *verts, const bool *skip_quad, int total_quads) {
    int q = 0;
    while (q < total_quads) {
        while (q < total_quads && skip_quad[q]) q++;
        int start = q;
        while (q < total_quads && !skip_quad[q]) q++;
        if (q > start) {
            draw_strip_range(gp, verts, start, q);
        }
    }
}

/* Builds a vertical concrete bridge parapet + deck side girder strip along one edge */
static void build_and_draw_bridge_wall(
    Gfx **gp,
    int frame_idx,
    int *wall_cursor,
    const float *xs, const float *ys, const float *zs,
    int count,
    const TruckState *truck,
    const AtmosphereState *atmos,
    const float cam_pos[3]
) {
    if (*wall_cursor >= MAX_BRIDGE_WALLS || count < 2) return;
    if (count > BRIDGE_WALL_MAX_PTS) count = BRIDGE_WALL_MAX_PTS;

    Vtx *wv = g_bridge_verts[frame_idx][(*wall_cursor)++];
    for (int i = 0; i < count; i++) {
        u8 col_top[4], col_bot[4];
        eval_road_vertex_rgba(xs[i], zs[i], truck, atmos, cam_pos, 1.02f, 1.02f, 1.04f, col_top);
        eval_road_vertex_rgba(xs[i], zs[i], truck, atmos, cam_pos, 0.72f, 0.74f, 0.78f, col_bot);

        s16 u_coord = (s16)(i * 1024);
        /* Top of concrete parapet (+1.05m above deck) down to girder bottom (-1.20m below deck) */
        set_vtx(&wv[i * 2 + 0], xs[i], ys[i] + 1.05f, zs[i], u_coord, 0,       col_top);
        set_vtx(&wv[i * 2 + 1], xs[i], ys[i] - 1.20f, zs[i], u_coord, 32 * 32, col_bot);
    }

    Gfx *glistp = *gp;
    gSPVertex(glistp++, phys_addr(wv), count * 2, 0);
    for (int i = 0; i < count - 1; i++) {
        int t0 = i * 2;
        int b0 = t0 + 1;
        int t1 = t0 + 2;
        int b1 = t0 + 3;
        gSP2Triangles(glistp++, t0, b1, t1, 0, t0, b0, b1, 0);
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

    SubRing rings[MAIN_RINGS];
    bool skip_left[MAIN_RINGS];
    bool skip_right[MAIN_RINGS];

    /* 1. Build 45 subdivided rings along main route (every 10m with Hermite curve smoothing) */
    for (int i = 0; i < ROAD_WINDOW_COUNT; i++) {
        const RoadSample *s = &rw->samples[i];
        int r_idx = i * 2;
        rings[r_idx].cx         = s->pos[0];
        rings[r_idx].cy         = s->pos[1];
        rings[r_idx].cz         = s->pos[2];
        rings[r_idx].yaw        = s->yaw;
        rings[r_idx].half_w     = s->half_width;
        rings[r_idx].pullout    = s->pullout_width;
        rings[r_idx].elev       = s->elev;
        rings[r_idx].lane_kind  = s->lane_kind;
        rings[r_idx].is_bridge  = s->is_bridge;
        rings[r_idx].no_skirt_l = s->no_skirt_left;
        rings[r_idx].no_skirt_r = s->no_skirt_right;

        if (i < ROAD_WINDOW_COUNT - 1) {
            const RoadSample *s1 = &rw->samples[i + 1];
            SubRing *mid = &rings[r_idx + 1];

            float dyaw = s1->yaw - s->yaw;
            float mx = 0.5f * (s->pos[0] + s1->pos[0]);
            float my = 0.5f * (s->pos[1] + s1->pos[1]);
            float mz = 0.5f * (s->pos[2] + s1->pos[2]);

            if (fabsf(dyaw) > 0.08f) {
                /* Hermite midpoint at t = 0.5: h00=h01=0.5, h10=0.125, h11=-0.125 */
                float m0x = sinf(s->yaw)  * ROAD_SEG_LEN;
                float m0z = cosf(s->yaw)  * ROAD_SEG_LEN;
                float m1x = sinf(s1->yaw) * ROAD_SEG_LEN;
                float m1z = cosf(s1->yaw) * ROAD_SEG_LEN;
                mx = 0.5f * (s->pos[0] + s1->pos[0]) + 0.125f * (m0x - m1x);
                mz = 0.5f * (s->pos[2] + s1->pos[2]) + 0.125f * (m0z - m1z);
            }

            mid->cx         = mx;
            mid->cy         = my;
            mid->cz         = mz;
            mid->yaw        = 0.5f * (s->yaw + s1->yaw);
            mid->half_w     = 0.5f * (s->half_width + s1->half_width);
            mid->pullout    = 0.5f * (s->pullout_width + s1->pullout_width);
            mid->elev       = 0.5f * (s->elev + s1->elev);
            mid->lane_kind  = s->lane_kind;
            mid->is_bridge  = s->is_bridge && s1->is_bridge;
            mid->no_skirt_l = s->no_skirt_left  || s1->no_skirt_left;
            mid->no_skirt_r = s->no_skirt_right || s1->no_skirt_right;
        }
    }

    /* 2. Populate main asphalt & skirt vertices */
    for (int i = 0; i < MAIN_RINGS; i++) {
        const SubRing *r = &rings[i];
        float rx = -cosf(r->yaw);
        float rz =  sinf(r->yaw);

        float left_edge  = -r->half_w;
        float right_edge =  r->half_w + r->pullout;
        float left_far   = -(r->half_w + TERRAIN_OUTER_EXTRA);
        float right_far  =  (r->half_w + TERRAIN_OUTER_EXTRA + r->pullout);

        /* Continuous S10.5 V coordinate: 10m sub-step = 1024 units (1 full 32px repeat) */
        s16 v_coord = (s16)((int32_t)(i - (MAIN_RINGS / 2)) * 1024);

        float alx = r->cx + rx * left_edge;
        float alz = r->cz + rz * left_edge;
        float arx = r->cx + rx * right_edge;
        float arz = r->cz + rz * right_edge;

        u8 col_al[4], col_ar[4];
        eval_road_vertex_rgba(alx, alz, truck, atmos, cam_pos, 1.0f, 1.0f, 1.0f, col_al);
        eval_road_vertex_rgba(arx, arz, truck, atmos, cam_pos, 1.0f, 1.0f, 1.0f, col_ar);

        set_vtx(&v_road[i * 2 + 0], alx, r->cy, alz, 0,       v_coord, col_al);
        set_vtx(&v_road[i * 2 + 1], arx, r->cy, arz, 32 * 32, v_coord, col_ar);

        /* Earth embankment outer drop anchors down to local ground plane (cy - elev + TERRAIN_DROP_Y) */
        float outer_y = r->cy - r->elev + TERRAIN_DROP_Y;

        float flx = r->cx + rx * left_far;
        float flz = r->cz + rz * left_far;
        u8 col_fl[4], col_sl[4];
        eval_road_vertex_rgba(flx, flz, truck, atmos, cam_pos, 0.78f, 0.84f, 0.80f, col_fl);
        eval_road_vertex_rgba(alx, alz, truck, atmos, cam_pos, 0.94f, 0.96f, 0.94f, col_sl);

        set_vtx(&v_left[i * 2 + 0], flx, outer_y,       flz, 32 * 32, v_coord, col_fl);
        set_vtx(&v_left[i * 2 + 1], alx, r->cy - 0.08f, alz, 0,       v_coord, col_sl);

        float frx = r->cx + rx * right_far;
        float frz = r->cz + rz * right_far;
        u8 col_sr[4], col_fr[4];
        eval_road_vertex_rgba(arx, arz, truck, atmos, cam_pos, 0.94f, 0.96f, 0.94f, col_sr);
        eval_road_vertex_rgba(frx, frz, truck, atmos, cam_pos, 0.78f, 0.84f, 0.80f, col_fr);

        set_vtx(&v_right[i * 2 + 0], arx, r->cy - 0.08f, arz, 0,       v_coord, col_sr);
        set_vtx(&v_right[i * 2 + 1], frx, outer_y,       frz, 32 * 32, v_coord, col_fr);

        if (i < MAIN_RINGS - 1) {
            const SubRing *rn = &rings[i + 1];
            bool any_bridge = r->is_bridge || rn->is_bridge;
            skip_left[i]  = any_bridge || r->no_skirt_l || rn->no_skirt_l;
            skip_right[i] = any_bridge || r->no_skirt_r || rn->no_skirt_r;
        }
    }

    /* 3. Set up F3DEX2 2-cycle hardware fog + textured shading state */
    Gfx *glistp = *gp;
    const u16 *cur_tex = NULL;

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

    /* 4. Draw main road asphalt grouped by contiguous lane texture (2L / 4L / 6L / RAMP) */
    int q = 0;
    int total_quads = MAIN_RINGS - 1;
    while (q < total_quads) {
        RoadLaneKind lk = rings[q].lane_kind;
        int start = q;
        while (q < total_quads && rings[q].lane_kind == lk) q++;
        bind_tex(&glistp, &cur_tex, lane_kind_tex(lk));
        draw_strip_range(&glistp, v_road, start, q);
    }

    /* 5. Draw terrain skirts (suppressed on bridges & intersection/merge cutouts) */
    bind_tex(&glistp, &cur_tex, tex_road_shoulder);
    draw_masked_skirt(&glistp, v_left,  skip_left,  total_quads);
    draw_masked_skirt(&glistp, v_right, skip_right, total_quads);

    /* 6. Draw secondary 3D strips for intersections, Y-interchanges, Trumpet & Cloverleaf! */
    for (int s_idx = 0; s_idx < rw->extra_strip_count; s_idx++) {
        const RoadExtraStrip *st = &rw->extra_strips[s_idx];
        if (st->count < 2 || st->count > ROAD_EXTRA_MAX_PTS) continue;

        Vtx *ev = g_extra_verts[frame_idx][s_idx];
        float dist_accum = 0.0f;

        for (int p = 0; p < st->count; p++) {
            const RoadExtraPt *pt = &st->pts[p];
            if (p > 0) {
                float dx = pt->pos[0] - st->pts[p - 1].pos[0];
                float dz = pt->pos[2] - st->pts[p - 1].pos[2];
                dist_accum += sqrtf(dx * dx + dz * dz);
            }
            float rx = -cosf(pt->yaw);
            float rz =  sinf(pt->yaw);

            float lx = pt->pos[0] - rx * pt->half_width;
            float lz = pt->pos[2] - rz * pt->half_width;
            float rrx = pt->pos[0] + rx * pt->half_width;
            float rrz = pt->pos[2] + rz * pt->half_width;

            u8 col_l[4], col_r[4];
            eval_road_vertex_rgba(lx,  lz,  truck, atmos, cam_pos, 0.96f, 0.96f, 0.98f, col_l);
            eval_road_vertex_rgba(rrx, rrz, truck, atmos, cam_pos, 0.96f, 0.96f, 0.98f, col_r);

            s16 vc = (s16)((int32_t)(dist_accum * 102.4f) & 0x3FFF);
            set_vtx(&ev[p * 2 + 0], lx,  pt->pos[1], lz,  0,       vc, col_l);
            set_vtx(&ev[p * 2 + 1], rrx, pt->pos[1], rrz, 32 * 32, vc, col_r);
        }

        bind_tex(&glistp, &cur_tex, lane_kind_tex(st->lane_kind));
        gSPVertex(glistp++, phys_addr(ev), st->count * 2, 0);
        for (int p = 0; p < st->count - 1; p++) {
            int l0 = p * 2;
            int r0 = l0 + 1;
            int l1 = l0 + 2;
            int r1 = l0 + 3;
            gSP2Triangles(glistp++, l0, r1, l1, 0, l0, r0, r1, 0);
        }
    }

    /* 7. Draw concrete bridge parapet & viaduct side girders (double-sided for driver & viewer) */
    int wall_cursor = 0;
    bind_tex(&glistp, &cur_tex, tex_road_bridge);
    gSPClearGeometryMode(glistp++, G_CULL_BACK);

    /* 7a. Main road elevated bridge sections */
    int bq = 0;
    while (bq < total_quads) {
        while (bq < total_quads && !rings[bq].is_bridge) bq++;
        int b_start = bq;
        while (bq < total_quads && rings[bq].is_bridge) bq++;
        int b_end = bq + 1;
        if (b_end > MAIN_RINGS) b_end = MAIN_RINGS;

        if (b_end - b_start >= 2) {
            int cur = b_start;
            while (cur < b_end - 1) {
                int cnt = b_end - cur;
                if (cnt > BRIDGE_WALL_MAX_PTS) cnt = BRIDGE_WALL_MAX_PTS;
                float lx[BRIDGE_WALL_MAX_PTS], ly[BRIDGE_WALL_MAX_PTS], lz[BRIDGE_WALL_MAX_PTS];
                float rx_arr[BRIDGE_WALL_MAX_PTS], ry_arr[BRIDGE_WALL_MAX_PTS], rz_arr[BRIDGE_WALL_MAX_PTS];
                for (int k = 0; k < cnt; k++) {
                    const SubRing *r = &rings[cur + k];
                    float rvx = -cosf(r->yaw);
                    float rvz =  sinf(r->yaw);
                    float edge = r->half_w + 0.25f;
                    lx[k]     = r->cx - rvx * edge;
                    ly[k]     = r->cy;
                    lz[k]     = r->cz - rvz * edge;
                    rx_arr[k] = r->cx + rvx * edge;
                    ry_arr[k] = r->cy;
                    rz_arr[k] = r->cz + rvz * edge;
                }
                build_and_draw_bridge_wall(&glistp, frame_idx, &wall_cursor, lx, ly, lz, cnt, truck, atmos, cam_pos);
                build_and_draw_bridge_wall(&glistp, frame_idx, &wall_cursor, rx_arr, ry_arr, rz_arr, cnt, truck, atmos, cam_pos);
                cur += (cnt - 1);
            }
        }
    }

    /* 7b. Secondary elevated bridge strips (crossing overpasses & flyovers) */
    for (int s_idx = 0; s_idx < rw->extra_strip_count; s_idx++) {
        const RoadExtraStrip *st = &rw->extra_strips[s_idx];
        if (!st->is_bridge || st->count < 2) continue;
        int cnt = st->count;
        if (cnt > BRIDGE_WALL_MAX_PTS) cnt = BRIDGE_WALL_MAX_PTS;

        float lx[BRIDGE_WALL_MAX_PTS], ly[BRIDGE_WALL_MAX_PTS], lz[BRIDGE_WALL_MAX_PTS];
        float rx_arr[BRIDGE_WALL_MAX_PTS], ry_arr[BRIDGE_WALL_MAX_PTS], rz_arr[BRIDGE_WALL_MAX_PTS];
        for (int k = 0; k < cnt; k++) {
            const RoadExtraPt *pt = &st->pts[k];
            float rvx = -cosf(pt->yaw);
            float rvz =  sinf(pt->yaw);
            float edge = pt->half_width + 0.25f;
            lx[k]     = pt->pos[0] - rvx * edge;
            ly[k]     = pt->pos[1];
            lz[k]     = pt->pos[2] - rvz * edge;
            rx_arr[k] = pt->pos[0] + rvx * edge;
            ry_arr[k] = pt->pos[1];
            rz_arr[k] = pt->pos[2] + rvz * edge;
        }
        build_and_draw_bridge_wall(&glistp, frame_idx, &wall_cursor, lx, ly, lz, cnt, truck, atmos, cam_pos);
        build_and_draw_bridge_wall(&glistp, frame_idx, &wall_cursor, rx_arr, ry_arr, rz_arr, cnt, truck, atmos, cam_pos);
    }

    gSPSetGeometryMode(glistp++, G_CULL_BACK);

    *gp = glistp;
}
