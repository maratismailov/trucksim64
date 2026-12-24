#include "minimap.h"
#include "ui_gfx.h"
#include <math.h>

#define MAP_X      254
#define MAP_Y      174
#define MAP_W       58
#define MAP_H       58
#define MAP_CX     (MAP_X + MAP_W / 2)
#define MAP_CY     (MAP_Y + MAP_H - 12)
#define MAP_SCALE  0.115f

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

void minimap_draw(Gfx **gp, const RoadWindow *rw, const TruckState *truck) {
    /* Outer frame & dark slate GPS background */
    ui_fill_rect(gp, MAP_X - 1, MAP_Y - 1, MAP_W + 2, MAP_H + 2, 120, 146, 162);
    ui_fill_rect(gp, MAP_X, MAP_Y, MAP_W, MAP_H, 16, 24, 32);

    float cy = cosf(truck->world_yaw);
    float sy = sinf(truck->world_yaw);

    float tx = truck->world_pos[0];
    float tz = truck->world_pos[2];

    for (int i = ROAD_WINDOW_BACK - 1; i < ROAD_WINDOW_COUNT - 1; i++) {
        const RoadSample *s0 = &rw->samples[i];
        const RoadSample *s1 = &rw->samples[i + 1];

        for (int sub = 0; sub < 3; sub++) {
            float f = (float)sub / 3.0f;
            float wx = s0->pos[0] + (s1->pos[0] - s0->pos[0]) * f - tx;
            float wz = s0->pos[2] + (s1->pos[2] - s0->pos[2]) * f - tz;

            float fwd_m   =  wx * sy + wz * cy;
            float right_m = -wx * cy + wz * sy;

            int px = MAP_CX + (int)(right_m * MAP_SCALE);
            int py = MAP_CY - (int)(fwd_m   * MAP_SCALE);

            if (px >= MAP_X + 2 && px <= MAP_X + MAP_W - 3 &&
                py >= MAP_Y + 2 && py <= MAP_Y + MAP_H - 3) {
                if (i < ROAD_WINDOW_BACK) {
                    plot_clipped(gp, px, py, 3, 72, 92, 108);
                } else {
                    plot_clipped(gp, px, py, 3, 104, 198, 224);
                }
            }
        }
    }

    /* Highlight Intersections, Overpasses, Gas Stations (amber), and Finish Depot (green) */
    for (int i = ROAD_WINDOW_BACK; i < ROAD_WINDOW_COUNT; i++) {
        const RoadSample *s = &rw->samples[i];
        if (!s->is_gas_station && !s->is_depot_end && !s->is_intersection && !s->is_overpass) continue;

        float wx = s->pos[0] - tx;
        float wz = s->pos[2] - tz;
        float fwd_m   =  wx * sy + wz * cy;
        float right_m = -wx * cy + wz * sy;
        int px = MAP_CX + (int)(right_m * MAP_SCALE);
        int py = MAP_CY - (int)(fwd_m   * MAP_SCALE);

        if (s->is_intersection || s->is_overpass) {
            /* Draw short transverse road bar on GPS map */
            uint8_t cr = s->is_overpass ? 168 : 138;
            uint8_t cg = s->is_overpass ? 186 : 152;
            uint8_t cb = s->is_overpass ? 204 : 166;
            for (int d = -6; d <= 6; d += 3) {
                plot_clipped(gp, px + d, py, 3, cr, cg, cb);
            }
        }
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
