#include "minimap.h"
#include "ui_gfx.h"
#include <math.h>

#define MAP_X      248
#define MAP_Y      168
#define MAP_W       64
#define MAP_H       64
#define MAP_CX     (MAP_X + MAP_W / 2)
#define MAP_CY     (MAP_Y + MAP_H - 15)
#define MAP_SCALE  0.125f

static void plot_clipped(Gfx **gp, int px, int py, int sz, uint8_t r, uint8_t g, uint8_t b) {
    int x0 = px - sz / 2;
    int y0 = py - sz / 2;
    int x1 = x0 + sz;
    int y1 = y0 + sz;
    if (x0 < MAP_X + 2) x0 = MAP_X + 2;
    if (y0 < MAP_Y + 2) y0 = MAP_Y + 2;
    if (x1 > MAP_X + MAP_W - 2) x1 = MAP_X + MAP_W - 2;
    if (y1 > MAP_Y + MAP_H - 2) y1 = MAP_Y + MAP_H - 2;
    if (x1 > x0 && y1 > y0) {
        ui_fill_rect(gp, x0, y0, x1 - x0, y1 - y0, r, g, b);
    }
}

static void world_to_map(float wx, float wz, float tx, float tz, float sy, float cy, int *ox, int *oy) {
    float dx = wx - tx;
    float dz = wz - tz;
    float fwd_m   =  dx * sy + dz * cy;
    float right_m = -dx * cy + dz * sy;
    *ox = MAP_CX + (int)(right_m * MAP_SCALE);
    *oy = MAP_CY - (int)(fwd_m   * MAP_SCALE);
}

void minimap_draw(Gfx **gp, const RoadWindow *rw, const TruckState *truck) {
    /* Outer frame & dark slate GPS background */
    ui_fill_rect(gp, MAP_X - 1, MAP_Y - 1, MAP_W + 2, MAP_H + 2, 120, 146, 162);
    ui_fill_rect(gp, MAP_X, MAP_Y, MAP_W, MAP_H, 16, 24, 32);

    float cy = cosf(truck->world_yaw);
    float sy = sinf(truck->world_yaw);
    float tx = truck->world_pos[0];
    float tz = truck->world_pos[2];

    /* Layer 1: Secondary roads (4-way legs, Y-forks, Trumpet loops, 4-leaf Cloverleaf!) */
    for (int s_idx = 0; s_idx < rw->extra_strip_count; s_idx++) {
        const RoadExtraStrip *st = &rw->extra_strips[s_idx];
        if (st->count < 2) continue;

        uint8_t cr = st->is_bridge ? 132 : 84;
        uint8_t cg = st->is_bridge ? 148 : 102;
        uint8_t cb = st->is_bridge ? 164 : 118;
        int sz = (st->lane_kind == ROAD_LANES_6) ? 4 : ((st->lane_kind == ROAD_LANES_RAMP) ? 2 : 3);

        for (int p = 0; p < st->count - 1; p++) {
            const RoadExtraPt *p0 = &st->pts[p];
            const RoadExtraPt *p1 = &st->pts[p + 1];
            for (int sub = 0; sub < 3; sub++) {
                float f = (float)sub / 3.0f;
                float wx = p0->pos[0] + (p1->pos[0] - p0->pos[0]) * f;
                float wz = p0->pos[2] + (p1->pos[2] - p0->pos[2]) * f;
                int px, py;
                world_to_map(wx, wz, tx, tz, sy, cy, &px, &py);
                if (px >= MAP_X + 2 && px <= MAP_X + MAP_W - 3 &&
                    py >= MAP_Y + 2 && py <= MAP_Y + MAP_H - 3) {
                    plot_clipped(gp, px, py, sz, cr, cg, cb);
                }
            }
        }
    }

    /* Layer 2: Active GPS route highlighted in bright cyan (width reflects 2L/4L/6L/RAMP) */
    for (int i = ROAD_WINDOW_BACK - 1; i < ROAD_WINDOW_COUNT - 1; i++) {
        const RoadSample *s0 = &rw->samples[i];
        const RoadSample *s1 = &rw->samples[i + 1];
        int sz = (s0->lane_kind == ROAD_LANES_6) ? 4 : ((s0->lane_kind == ROAD_LANES_4) ? 3 : 2);

        for (int sub = 0; sub < 4; sub++) {
            float f = (float)sub / 4.0f;
            float pos[3];
            if (!road_eval_local(rw, s0->seg_idx, f, 0.0f, pos, NULL, NULL, NULL, NULL)) {
                pos[0] = s0->pos[0] + (s1->pos[0] - s0->pos[0]) * f;
                pos[2] = s0->pos[2] + (s1->pos[2] - s0->pos[2]) * f;
            }

            int px, py;
            world_to_map(pos[0], pos[2], tx, tz, sy, cy, &px, &py);
            if (px >= MAP_X + 2 && px <= MAP_X + MAP_W - 3 &&
                py >= MAP_Y + 2 && py <= MAP_Y + MAP_H - 3) {
                if (i < ROAD_WINDOW_BACK) {
                    plot_clipped(gp, px, py, sz, 72, 96, 114);
                } else if (s0->lane_kind == ROAD_LANES_RAMP) {
                    plot_clipped(gp, px, py, 3, 248, 212, 82);
                } else {
                    plot_clipped(gp, px, py, sz, 104, 206, 232);
                }
            }
        }
    }

    /* Layer 3: Gas stations (amber) & Finish Depot (green) */
    for (int i = ROAD_WINDOW_BACK; i < ROAD_WINDOW_COUNT; i++) {
        const RoadSample *s = &rw->samples[i];
        if (!s->is_gas_station && !s->is_depot_end) continue;

        int px, py;
        world_to_map(s->pos[0], s->pos[2], tx, tz, sy, cy, &px, &py);
        if (s->is_depot_end) {
            plot_clipped(gp, px, py, 6, 76, 232, 114);
        } else if (s->is_gas_station) {
            plot_clipped(gp, px, py, 5, 248, 194, 52);
        }
    }

    /* Player arrow marker */
    plot_clipped(gp, MAP_CX, MAP_CY,     5, 255, 255, 255);
    plot_clipped(gp, MAP_CX, MAP_CY - 3, 3, 255, 224, 96);
}
