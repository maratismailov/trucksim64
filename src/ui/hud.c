#include "hud.h"
#include "ui_gfx.h"
#include "minimap.h"
#include <math.h>

void hud_init(void) {
    /* Bitmap font atlas is embedded in gen_assets.c */
}

void hud_draw(Gfx **gp, const GameState *g) {
    const TruckState *t = &g->truck;

    /* 1. Top center compact strip: Remaining Distance + Clock */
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

    ui_fill_rect(gp, 88, 6, 144, 16, 14, 20, 28);
    ui_text_printf(gp, 96, 17, "DIST %4.1fkm  %02d:%02d", rem_km, hh, mm);

    /* 2. Bottom-left compact cluster: Speed, Cruise Control, Fuel Bar */
    int kmh = (int)(fabsf(t->speed) * 3.6f + 0.5f);
    float fuel_frac = (t->fuel_max > 0.1f) ? (t->fuel / t->fuel_max) : 0.0f;
    if (fuel_frac < 0.0f) fuel_frac = 0.0f;
    if (fuel_frac > 1.0f) fuel_frac = 1.0f;

    ui_fill_rect(gp, 8, 196, 118, 36, 14, 20, 28);
    ui_fill_rect(gp, 14, 219, 102, 8, 42, 48, 56);
    int bar_w = (int)(100.0f * fuel_frac);
    if (bar_w > 0) {
        if (fuel_frac > 0.30f) {
            ui_fill_rect(gp, 15, 220, bar_w, 6, 84, 204, 118);
        } else if (fuel_frac > 0.14f) {
            ui_fill_rect(gp, 15, 220, bar_w, 6, 238, 192, 58);
        } else {
            ui_fill_rect(gp, 15, 220, bar_w, 6, 228, 68, 56);
        }
    }

    if (t->cruise_on) {
        ui_text_printf(gp, 14, 209, "%3d km/h [CC]", kmh);
    } else {
        ui_text_printf(gp, 14, 209, "%3d km/h", kmh);
    }

    /* 3. Gas station ahead indicator / refueling prompt */
    float gas_dist = road_dist_to_next_gas(&g->road, t->seg_idx, t->seg_t);
    if (t->is_refueling) {
        ui_fill_rect(gp, 82, 28, 156, 16, 34, 72, 42);
        ui_text_printf(gp, 90, 39, "REFUELING... $%ld", (long)g->profile.money);
    } else if (t->in_gas_zone) {
        ui_fill_rect(gp, 74, 28, 172, 16, 42, 62, 78);
        ui_text_printf(gp, 84, 39, "STOP IN BAY TO REFUEL");
    } else if (gas_dist > 15.0f && gas_dist < 560.0f) {
        ui_fill_rect(gp, 96, 28, 128, 15, 24, 46, 78);
        ui_text_printf(gp, 108, 38, "GAS RIGHT %3dm", (int)gas_dist);
    }

    /* 4. Out-of-fuel roadside assist prompt */
    if (t->out_of_fuel) {
        ui_fill_rect(gp, 36, 98, 248, 36, 64, 22, 22);
        ui_text_printf(gp, 118, 111, "OUT OF FUEL");
        ui_text_printf(gp, 46, 126, "[A] ROADSIDE ASSIST (+25%%, -$%d)", ROADSIDE_ASSIST_COST);
    }

    /* 5. Toast notification */
    if (g->toast_timer > 0.0f) {
        ui_fill_rect(gp, 86, 48, 148, 15, 22, 54, 42);
        ui_text_printf(gp, 96, 58, "%s", g->toast_text);
    }

    /* 6. GPS Minimap (bottom-right) */
    minimap_draw(gp, &g->road, t);
}
