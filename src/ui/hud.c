#include "hud.h"
#include "ui_gfx.h"
#include "minimap.h"
#include <math.h>
#include <stdio.h>

void hud_init(void) {
    /* Bitmap font atlas is embedded in gen_assets.c */
}

static const char *lane_label(RoadLaneKind lk) {
    switch (lk) {
        case ROAD_LANES_6:    return "6L";
        case ROAD_LANES_4:    return "4L";
        case ROAD_LANES_RAMP: return "RMP";
        case ROAD_LANES_2:
        default:              return "2L";
    }
}

static void format_nav_cue(const RoadNavCue *cue, char *buf, size_t sz) {
    int d = (int)(cue->dist_m + 0.5f);
    if (d < 0) d = 0;

    if (d <= 15) {
        switch (cue->kind) {
            case FEAT_INTER_RIGHT:    snprintf(buf, sz, ">> TURN RIGHT >>");   break;
            case FEAT_INTER_LEFT:     snprintf(buf, sz, "<< TURN LEFT <<");    break;
            case FEAT_TJUNC_RIGHT:    snprintf(buf, sz, ">> T-TURN RIGHT >>"); break;
            case FEAT_TJUNC_LEFT:     snprintf(buf, sz, "<< T-TURN LEFT <<");  break;
            case FEAT_CLOVER_LOOP:    snprintf(buf, sz, ">> LOOP EXIT >>");    break;
            case FEAT_CLOVER_DIRECT:  snprintf(buf, sz, ">> RAMP RIGHT >>");   break;
            case FEAT_TRUMPET_LOOP:   snprintf(buf, sz, ">> LOOP EXIT >>");    break;
            case FEAT_TRUMPET_DIRECT: snprintf(buf, sz, ">> RAMP RIGHT >>");   break;
            case FEAT_Y_FLYOVER_LEFT: snprintf(buf, sz, "<< FLYOVER LEFT");    break;
            case FEAT_Y_UNDER_RIGHT:  snprintf(buf, sz, "KEEP RIGHT >>");      break;
            default:                  buf[0] = '\0'; break;
        }
    } else {
        switch (cue->kind) {
            case FEAT_INTER_RIGHT:    snprintf(buf, sz, "TURN RIGHT %3dm >>", d); break;
            case FEAT_INTER_LEFT:     snprintf(buf, sz, "<< TURN LEFT %3dm",  d); break;
            case FEAT_TJUNC_RIGHT:    snprintf(buf, sz, "T-JUNC RIGHT %3dm>", d); break;
            case FEAT_TJUNC_LEFT:     snprintf(buf, sz, "<T-JUNC LEFT %3dm",  d); break;
            case FEAT_CLOVER_LOOP:    snprintf(buf, sz, "CLOVER LOOP %3dm >", d); break;
            case FEAT_CLOVER_DIRECT:  snprintf(buf, sz, "CLOVER EXIT %3dm >", d); break;
            case FEAT_TRUMPET_LOOP:   snprintf(buf, sz, "TRUMPET LOOP %3dm>", d); break;
            case FEAT_TRUMPET_DIRECT: snprintf(buf, sz, "TRUMPET EXIT %3dm>", d); break;
            case FEAT_Y_FLYOVER_LEFT: snprintf(buf, sz, "< Y-FLYOVER %3dm",   d); break;
            case FEAT_Y_UNDER_RIGHT:  snprintf(buf, sz, "Y-FORK RIGHT %3dm>", d); break;
            default:                  buf[0] = '\0'; break;
        }
    }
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

    /* 2. Bottom-left compact cluster: Speed, Road Class (2L/4L/6L/RMP), Cruise, Fuel Bar */
    int kmh = (int)(fabsf(t->speed) * 3.6f + 0.5f);
    float fuel_frac = (t->fuel_max > 0.1f) ? (t->fuel / t->fuel_max) : 0.0f;
    if (fuel_frac < 0.0f) fuel_frac = 0.0f;
    if (fuel_frac > 1.0f) fuel_frac = 1.0f;

    RoadLaneKind lk = road_seg_lane_kind(g->road.seed, g->road.total_segs, t->seg_idx);

    ui_fill_rect(gp, 8, 196, 134, 36, 14, 20, 28);
    ui_fill_rect(gp, 14, 219, 122, 8, 42, 48, 56);
    int bar_w = (int)(120.0f * fuel_frac);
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
        ui_text_printf(gp, 14, 209, "%3d km/h CC %s", kmh, lane_label(lk));
    } else {
        ui_text_printf(gp, 14, 209, "%3d km/h    %s", kmh, lane_label(lk));
    }

    /* 3. Dynamic banner stack at top center (GPS turn/interchange nav + gas prompt) */
    int banner_y = 26;

    RoadNavCue cue;
    if (road_next_nav_cue(&g->road, t->seg_idx, t->seg_t, &cue) && cue.active) {
        char nav_buf[32];
        format_nav_cue(&cue, nav_buf, sizeof(nav_buf));
        if (nav_buf[0] != '\0') {
            bool too_fast = (cue.advisory_kmh > 0 && cue.dist_m < 140.0f && kmh > cue.advisory_kmh + 14);
            if (too_fast) {
                ui_fill_rect(gp, 68, banner_y, 184, 16, 132, 68, 18);
            } else {
                ui_fill_rect(gp, 68, banner_y, 184, 16, 20, 56, 88);
            }
            ui_text_printf(gp, 76, banner_y + 11, "%s", nav_buf);
            banner_y += 19;
        }
    }

    float gas_dist = road_dist_to_next_gas(&g->road, t->seg_idx, t->seg_t);
    if (t->is_refueling) {
        ui_fill_rect(gp, 82, banner_y, 156, 16, 34, 72, 42);
        ui_text_printf(gp, 90, banner_y + 11, "REFUELING... $%ld", (long)g->profile.money);
        banner_y += 19;
    } else if (t->in_gas_zone) {
        ui_fill_rect(gp, 74, banner_y, 172, 16, 42, 62, 78);
        ui_text_printf(gp, 84, banner_y + 11, "STOP IN BAY TO REFUEL");
        banner_y += 19;
    } else if (gas_dist > 15.0f && gas_dist < 560.0f) {
        ui_fill_rect(gp, 96, banner_y, 128, 15, 24, 46, 78);
        ui_text_printf(gp, 108, banner_y + 10, "GAS RIGHT %3dm", (int)gas_dist);
        banner_y += 18;
    }

    /* 4. Out-of-fuel roadside assist prompt */
    if (t->out_of_fuel) {
        ui_fill_rect(gp, 36, 98, 248, 36, 64, 22, 22);
        ui_text_printf(gp, 118, 111, "OUT OF FUEL");
        ui_text_printf(gp, 46, 126, "[A] ROADSIDE ASSIST (+25%%, -$%d)", ROADSIDE_ASSIST_COST);
    }

    /* 5. Toast notification */
    if (g->toast_timer > 0.0f) {
        ui_fill_rect(gp, 86, banner_y, 148, 15, 22, 54, 42);
        ui_text_printf(gp, 96, banner_y + 10, "%s", g->toast_text);
    }

    /* 6. GPS Minimap (bottom-right) */
    minimap_draw(gp, &g->road, t);
}
