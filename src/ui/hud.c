#include "hud.h"
#include "minimap.h"
#include <libdragon.h>
#include <math.h>
#include <stdio.h>

#define HUD_FONT_ID 1

static rdpq_font_t *g_font = NULL;

void hud_init(void) {
    if (!g_font) {
        g_font = rdpq_font_load_builtin(FONT_BUILTIN_DEBUG_MONO);
        rdpq_text_register_font(HUD_FONT_ID, g_font);
    }
}

static void fill_box(int x, int y, int w, int h, color_t col) {
    rdpq_set_mode_fill(col);
    rdpq_fill_rectangle(x, y, x + w, y + h);
}

void hud_draw(const GameState *g) {
    const TruckState *t = &g->truck;

    // 1. Top center compact strip: Remaining Distance + Clock
    float rem_segs = 0.0f;
    if (g->road.total_segs > 0u) {
        float prog = (float)t->seg_idx + t->seg_t;
        rem_segs = (float)g->road.total_segs - prog;
        if (rem_segs < 0.0f) rem_segs = 0.0f;
    }
    float rem_km = rem_segs * ROAD_SEG_LEN * 0.001f;

    int total_mins = (int)(g->time_of_day * 1440.0f) % 1440;
    int hh = total_mins / 60;
    int mm = total_mins % 60;

    fill_box(92, 6, 136, 16, RGBA32(14, 20, 28, 255));
    rdpq_text_printf(NULL, HUD_FONT_ID, 98, 17, "DIST %4.1fkm  %02d:%02d", rem_km, hh, mm);

    // 2. Bottom-left compact cluster: Speed, Cruise Control, Fuel Bar
    int kmh = (int)(fabsf(t->speed) * 3.6f + 0.5f);
    float fuel_frac = (t->fuel_max > 0.1f) ? (t->fuel / t->fuel_max) : 0.0f;
    if (fuel_frac < 0.0f) fuel_frac = 0.0f;
    if (fuel_frac > 1.0f) fuel_frac = 1.0f;

    fill_box(8, 196, 114, 36, RGBA32(14, 20, 28, 255));
    // Fuel bar frame + fill
    fill_box(14, 219, 102, 8, RGBA32(42, 48, 56, 255));
    int bar_w = (int)(100.0f * fuel_frac);
    color_t bar_col = (fuel_frac > 0.30f)
        ? RGBA32(84, 204, 118, 255)
        : ((fuel_frac > 0.14f) ? RGBA32(238, 192, 58, 255) : RGBA32(228, 68, 56, 255));
    if (bar_w > 0) {
        fill_box(15, 220, bar_w, 6, bar_col);
    }

    if (t->cruise_on) {
        rdpq_text_printf(NULL, HUD_FONT_ID, 14, 209, "%3d km/h  [CC]", kmh);
    } else {
        rdpq_text_printf(NULL, HUD_FONT_ID, 14, 209, "%3d km/h", kmh);
    }

    // 3. Gas station ahead indicator / refueling prompt
    float gas_dist = road_dist_to_next_gas(&g->road, t->seg_idx, t->seg_t);
    if (t->is_refueling) {
        fill_box(86, 28, 148, 16, RGBA32(34, 72, 42, 255));
        rdpq_text_printf(NULL, HUD_FONT_ID, 94, 39, "REFUELING... $%ld", (long)g->profile.money);
    } else if (t->in_gas_zone) {
        fill_box(74, 28, 172, 16, RGBA32(42, 62, 78, 255));
        rdpq_text_printf(NULL, HUD_FONT_ID, 82, 39, "STOP IN BAY TO REFUEL");
    } else if (gas_dist > 15.0f && gas_dist < 560.0f) {
        fill_box(96, 28, 128, 15, RGBA32(24, 46, 78, 255));
        rdpq_text_printf(NULL, HUD_FONT_ID, 104, 38, "GAS RIGHT %3dm", (int)gas_dist);
    }

    // 4. Out-of-fuel roadside assist prompt
    if (t->out_of_fuel) {
        fill_box(42, 98, 236, 36, RGBA32(64, 22, 22, 255));
        rdpq_text_printf(NULL, HUD_FONT_ID, 114, 111, "OUT OF FUEL");
        rdpq_text_printf(NULL, HUD_FONT_ID, 52, 126, "[A] ROADSIDE ASSIST (+25%%, -$%d)", ROADSIDE_ASSIST_COST);
    }

    // 5. Toast notification (e.g., "SAVED", "CHECKPOINT SAVED")
    if (g->toast_timer > 0.0f) {
        fill_box(102, 48, 116, 15, RGBA32(22, 54, 42, 255));
        rdpq_text_printf(NULL, HUD_FONT_ID, 112, 58, "%s", g->toast_text);
    }

    // 6. GPS Minimap (bottom-right)
    minimap_draw(&g->road, t);
}
