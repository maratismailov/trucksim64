#include "minimap.h"
#include <libdragon.h>
#include <math.h>

#define MAP_X      254
#define MAP_Y      174
#define MAP_W       58
#define MAP_H       58
#define MAP_CX     (MAP_X + MAP_W / 2)
#define MAP_CY     (MAP_Y + MAP_H - 12)
#define MAP_SCALE  0.115f // pixels per meter (~400m ahead fits nicely)

static void draw_rect_solid(int x, int y, int w, int h, color_t col) {
    if (w <= 0 || h <= 0) return;
    rdpq_set_fill_color(col);
    rdpq_fill_rectangle(x, y, x + w, y + h);
}

static void plot_clipped(int px, int py, int sz, color_t col) {
    int x0 = px - sz / 2;
    int y0 = py - sz / 2;
    int x1 = x0 + sz;
    int y1 = y0 + sz;
    if (x0 < MAP_X + 2) x0 = MAP_X + 2;
    if (y0 < MAP_Y + 2) y0 = MAP_Y + 2;
    if (x1 > MAP_X + MAP_W - 2) x1 = MAP_X + MAP_W - 2;
    if (y1 > MAP_Y + MAP_H - 2) y1 = MAP_Y + MAP_H - 2;
    if (x1 > x0 && y1 > y0) {
        rdpq_set_fill_color(col);
        rdpq_fill_rectangle(x0, y0, x1, y1);
    }
}

void minimap_draw(const RoadWindow *rw, const TruckState *truck) {
    rdpq_set_mode_fill(RGBA32(0, 0, 0, 255));

    // Outer frame & dark slate GPS background
    draw_rect_solid(MAP_X - 1, MAP_Y - 1, MAP_W + 2, MAP_H + 2, RGBA32(120, 146, 162, 255));
    draw_rect_solid(MAP_X, MAP_Y, MAP_W, MAP_H, RGBA32(16, 24, 32, 255));

    // Rotate upcoming road points into heading-up frame relative to truck
    float cy = cosf(truck->world_yaw);
    float sy = sinf(truck->world_yaw);

    // Draw road spline trace (26 sub-samples ahead up to ~360m)
    float tx = truck->world_pos[0];
    float tz = truck->world_pos[2];

    for (int i = ROAD_WINDOW_BACK - 1; i < ROAD_WINDOW_COUNT - 1; i++) {
        const RoadSample *s0 = &rw->samples[i];
        const RoadSample *s1 = &rw->samples[i + 1];

        // 3 sub-dots per 20m segment for a continuous GPS route ribbon
        for (int sub = 0; sub < 3; sub++) {
            float f = (float)sub / 3.0f;
            float wx = s0->pos[0] + (s1->pos[0] - s0->pos[0]) * f - tx;
            float wz = s0->pos[2] + (s1->pos[2] - s0->pos[2]) * f - tz;

            // Project onto truck forward (+Z_rel) and right (+X_rel)
            // forward = (sy, cy), right = (-cy, sy)
            float fwd_m   =  wx * sy + wz * cy;
            float right_m = -wx * cy + wz * sy;

            int px = MAP_CX + (int)(right_m * MAP_SCALE);
            int py = MAP_CY - (int)(fwd_m   * MAP_SCALE);

            if (px >= MAP_X + 2 && px <= MAP_X + MAP_W - 3 &&
                py >= MAP_Y + 2 && py <= MAP_Y + MAP_H - 3) {
                color_t road_col = (i < ROAD_WINDOW_BACK)
                    ? RGBA32(72, 92, 108, 255)
                    : RGBA32(104, 198, 224, 255);
                plot_clipped(px, py, 3, road_col);
            }
        }
    }

    // Highlight Gas Stations (amber) and Finish Depot (bright green)
    for (int i = ROAD_WINDOW_BACK; i < ROAD_WINDOW_COUNT; i++) {
        const RoadSample *s = &rw->samples[i];
        if (!s->is_gas_station && !s->is_depot_end) continue;

        float wx = s->pos[0] - tx;
        float wz = s->pos[2] - tz;
        float fwd_m   =  wx * sy + wz * cy;
        float right_m = -wx * cy + wz * sy;
        int px = MAP_CX + (int)(right_m * MAP_SCALE);
        int py = MAP_CY - (int)(fwd_m   * MAP_SCALE);

        if (s->is_depot_end) {
            plot_clipped(px, py, 6, RGBA32(76, 232, 114, 255));
        } else if (s->is_gas_station) {
            plot_clipped(px, py, 5, RGBA32(248, 194, 52, 255));
        }
    }

    // Player arrow marker (fixed in heading-up frame)
    plot_clipped(MAP_CX, MAP_CY, 5, RGBA32(255, 255, 255, 255));
    plot_clipped(MAP_CX, MAP_CY - 3, 3, RGBA32(255, 224, 96, 255));
}
