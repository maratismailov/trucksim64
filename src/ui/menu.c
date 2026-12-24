#include "menu.h"
#include <libdragon.h>
#include <stdio.h>

#define UI_FONT_ID 1

static void draw_panel(int x, int y, int w, int h, color_t bg, color_t border) {
    rdpq_set_mode_fill(border);
    rdpq_fill_rectangle(x - 1, y - 1, x + w + 1, y + h + 1);
    rdpq_set_fill_color(bg);
    rdpq_fill_rectangle(x, y, x + w, y + h);
}

static void draw_bar(int x, int y, int lvl, int max_lvl) {
    for (int i = 0; i <= max_lvl; i++) {
        color_t c = (i <= lvl) ? RGBA32(92, 206, 148, 255) : RGBA32(46, 56, 68, 255);
        rdpq_set_mode_fill(c);
        rdpq_fill_rectangle(x + i * 12, y, x + i * 12 + 9, y + 6);
    }
}

void menu_draw_title(const GameState *g) {
    // Top title banner over live autopilot 3D highway
    draw_panel(54, 24, 212, 42, RGBA32(14, 22, 32, 255), RGBA32(118, 168, 192, 255));
    rdpq_text_printf(NULL, UI_FONT_ID, 108, 41, "TRUCKSIM 64");
    rdpq_text_printf(NULL, UI_FONT_ID, 70, 56, "LONG QUIET NORTHERN HAULS");

    // Bottom prompt box
    draw_panel(68, 166, 184, 48, RGBA32(14, 22, 32, 255), RGBA32(118, 168, 192, 255));
    if (g->save_exists_on_boot) {
        rdpq_text_printf(NULL, UI_FONT_ID, 84, 184, "%s %s",
            (g->title_cursor == 0) ? ">" : " ",
            g->has_active_job ? "RESUME ACTIVE HAUL" : "CONTINUE TO GARAGE");
        rdpq_text_printf(NULL, UI_FONT_ID, 84, 198, "%s NEW CAREER",
            (g->title_cursor == 1) ? ">" : " ");
    } else {
        rdpq_text_printf(NULL, UI_FONT_ID, 96, 192, "PRESS START OR A");
    }

    rdpq_text_printf(NULL, UI_FONT_ID, 38, 228, "A/R:Gas B/Z:Brake L:Cruise C-Up:Cam");
}

void menu_draw_garage(const GameState *g) {
    // Top header bar
    draw_panel(10, 8, 300, 22, RGBA32(14, 22, 32, 255), RGBA32(104, 142, 162, 255));
    rdpq_text_printf(NULL, UI_FONT_ID, 16, 22, "GARAGE  $%-6ld  JOBS:%lu  %.1fkm",
        (long)g->profile.money,
        (unsigned long)g->profile.jobs_completed,
        (float)g->profile.total_km_x10 * 0.1f);

    // Tab bar (Left/Right switches tabs)
    const char *tabs[3] = { "CONTRACTS", "UPGRADES", "SYSTEM" };
    for (int i = 0; i < 3; i++) {
        bool sel = ((int)g->garage_tab == i);
        draw_panel(12 + i * 100, 36, 94, 16,
            sel ? RGBA32(36, 78, 98, 255) : RGBA32(18, 26, 36, 255),
            sel ? RGBA32(160, 220, 240, 255) : RGBA32(64, 80, 96, 255));
        rdpq_text_printf(NULL, UI_FONT_ID, 24 + i * 100, 47, "%s", tabs[i]);
    }

    // Left panel over 3D truck showcase
    draw_panel(12, 60, 196, 148, RGBA32(14, 22, 32, 255), RGBA32(96, 132, 150, 255));

    if (g->garage_tab == GARAGE_TAB_JOBS) {
        const char *tier_lbl[3] = { "SHORT", "MED", "LONG" };
        for (int i = 0; i < CONTRACT_POOL_SIZE; i++) {
            const Contract *c = &g->contracts[i];
            int y = 78 + i * 42;
            bool sel = (g->garage_cursor == i);
            bool locked = (c->req_capacity_lvl > g->profile.capacity_lvl);
            float km = (float)c->total_segs * ROAD_SEG_LEN * 0.001f;

            if (sel) {
                draw_panel(16, y - 12, 188, 36, RGBA32(28, 56, 74, 255), RGBA32(138, 208, 232, 255));
            }
            rdpq_text_printf(NULL, UI_FONT_ID, 20, y, "%s %s [%s]",
                sel ? ">" : " ", c->title, tier_lbl[i]);
            if (locked) {
                rdpq_text_printf(NULL, UI_FONT_ID, 28, y + 14, "%.1fkm %dt  LOCKED (CAP LV%d)",
                    km, (int)c->cargo_tons, (int)c->req_capacity_lvl + 1);
            } else {
                rdpq_text_printf(NULL, UI_FONT_ID, 28, y + 14, "%.1fkm  %2dt  PAY $%u",
                    km, (int)c->cargo_tons, (unsigned)c->reward);
            }
        }
    } else if (g->garage_tab == GARAGE_TAB_UPGRADES) {
        const char *names[3] = { "ENGINE POWER", "CARGO CAPACITY", "FUEL TANK" };
        uint8_t lvls[3] = { g->profile.power_lvl, g->profile.capacity_lvl, g->profile.tank_lvl };

        for (int i = 0; i < 3; i++) {
            int y = 80 + i * 40;
            bool sel = (g->garage_cursor == i);
            int cost = economy_upgrade_cost(lvls[i]);
            if (sel) {
                draw_panel(16, y - 12, 188, 34, RGBA32(28, 56, 74, 255), RGBA32(138, 208, 232, 255));
            }
            if (cost > 0) {
                rdpq_text_printf(NULL, UI_FONT_ID, 20, y, "%s %-14s $%d",
                    sel ? ">" : " ", names[i], cost);
            } else {
                rdpq_text_printf(NULL, UI_FONT_ID, 20, y, "%s %-14s MAX",
                    sel ? ">" : " ", names[i]);
            }
            draw_bar(28, y + 8, lvls[i], UPGRADE_MAX_LEVEL);
        }
    } else {
        const char *opts[3] = {
            "SAVE GAME (EEPROM)",
            "REFRESH CONTRACTS",
            "RESET CAREER SAVE"
        };
        for (int i = 0; i < 3; i++) {
            int y = 88 + i * 32;
            bool sel = (g->garage_cursor == i);
            if (sel) {
                draw_panel(16, y - 11, 188, 20, RGBA32(28, 56, 74, 255), RGBA32(138, 208, 232, 255));
            }
            rdpq_text_printf(NULL, UI_FONT_ID, 24, y + 2, "%s %s", sel ? ">" : " ", opts[i]);
        }
        rdpq_text_printf(NULL, UI_FONT_ID, 22, 194, "EEPROM: %s",
            save_is_available() ? "READY (4K)" : "UNAVAILABLE");
    }

    // Bottom hint bar
    draw_panel(10, 214, 300, 18, RGBA32(14, 22, 32, 255), RGBA32(84, 114, 132, 255));
    if (g->toast_timer > 0.0f) {
        rdpq_text_printf(NULL, UI_FONT_ID, 18, 226, "%s", g->toast_text);
    } else {
        rdpq_text_printf(NULL, UI_FONT_ID, 18, 226, "L/R:Tab  U/D:Select  A:Confirm");
    }
}

void menu_draw_pause(const GameState *g) {
    draw_panel(74, 58, 172, 118, RGBA32(14, 22, 32, 255), RGBA32(138, 192, 218, 255));
    rdpq_text_printf(NULL, UI_FONT_ID, 136, 76, "PAUSED");

    const char *items[4] = {
        "RESUME HAUL",
        "SAVE CHECKPOINT",
        "ROADSIDE FUEL (-$150)",
        "RETURN TO GARAGE"
    };
    for (int i = 0; i < 4; i++) {
        int y = 100 + i * 18;
        rdpq_text_printf(NULL, UI_FONT_ID, 88, y, "%s %s",
            (g->pause_cursor == i) ? ">" : " ", items[i]);
    }
}

void menu_draw_summary(const GameState *g) {
    draw_panel(46, 46, 228, 144, RGBA32(14, 24, 32, 255), RGBA32(102, 218, 142, 255));
    rdpq_text_printf(NULL, UI_FONT_ID, 94, 68, "DELIVERY COMPLETE");
    rdpq_text_printf(NULL, UI_FONT_ID, 62, 94,  "ROUTE:    %s", g->active_contract.title);
    rdpq_text_printf(NULL, UI_FONT_ID, 62, 110, "DISTANCE: %.1f km", g->last_dist_km);
    rdpq_text_printf(NULL, UI_FONT_ID, 62, 126, "FUEL USED:%.1f L", g->last_fuel_used);
    rdpq_text_printf(NULL, UI_FONT_ID, 62, 142, "PAYMENT: +$%d", g->last_reward);
    rdpq_text_printf(NULL, UI_FONT_ID, 62, 158, "BALANCE:  $%ld", (long)g->profile.money);
    rdpq_text_printf(NULL, UI_FONT_ID, 82, 180, "PRESS A FOR GARAGE");
}
