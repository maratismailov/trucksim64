#include "menu.h"
#include "ui_gfx.h"

static void draw_panel(
    Gfx **gp, int x, int y, int w, int h,
    uint8_t br, uint8_t bg, uint8_t bb,
    uint8_t rr, uint8_t rg, uint8_t rb
) {
    ui_fill_rect(gp, x - 1, y - 1, w + 2, h + 2, rr, rg, rb);
    ui_fill_rect(gp, x, y, w, h, br, bg, bb);
}

static void draw_bar(Gfx **gp, int x, int y, int lvl, int max_lvl) {
    for (int i = 0; i <= max_lvl; i++) {
        if (i <= lvl) {
            ui_fill_rect(gp, x + i * 12, y, 9, 6, 92, 206, 148);
        } else {
            ui_fill_rect(gp, x + i * 12, y, 9, 6, 46, 56, 68);
        }
    }
}

void menu_draw_title(Gfx **gp, const GameState *g) {
    /* Top title banner over live autopilot 3D highway */
    draw_panel(gp, 54, 24, 212, 42, 14, 22, 32, 118, 168, 192);
    ui_text_printf(gp, 118, 41, "TRUCKSIM 64");
    ui_text_printf(gp, 72,  56, "LONG QUIET NORTHERN HAULS");

    /* Bottom prompt box */
    draw_panel(gp, 68, 166, 184, 48, 14, 22, 32, 118, 168, 192);
    if (g->save_exists_on_boot) {
        ui_text_printf(gp, 84, 184, "%s %s",
            (g->title_cursor == 0) ? ">" : " ",
            g->has_active_job ? "RESUME ACTIVE HAUL" : "CONTINUE TO GARAGE");
        ui_text_printf(gp, 84, 198, "%s NEW CAREER",
            (g->title_cursor == 1) ? ">" : " ");
    } else {
        ui_text_printf(gp, 100, 192, "PRESS START OR A");
    }

    ui_text_printf(gp, 36, 228, "A/R:Gas B/Z:Brake L:Cruise C-Up:Cam");
}

void menu_draw_garage(Gfx **gp, const GameState *g) {
    /* Top header bar */
    draw_panel(gp, 10, 8, 300, 22, 14, 22, 32, 104, 142, 162);
    ui_text_printf(gp, 16, 22, "GARAGE  $%-6ld  JOBS:%lu  %.1fkm",
        (long)g->profile.money,
        (unsigned long)g->profile.jobs_completed,
        (float)g->profile.total_km_x10 * 0.1f);

    /* Tab bar */
    const char *tabs[3] = { "CONTRACTS", "UPGRADES", "SYSTEM" };
    for (int i = 0; i < 3; i++) {
        bool sel = ((int)g->garage_tab == i);
        if (sel) {
            draw_panel(gp, 12 + i * 100, 36, 94, 16, 36, 78, 98, 160, 220, 240);
        } else {
            draw_panel(gp, 12 + i * 100, 36, 94, 16, 18, 26, 36, 64, 80, 96);
        }
        ui_text_printf(gp, 24 + i * 100, 47, "%s", tabs[i]);
    }

    /* Left panel over 3D truck showcase */
    draw_panel(gp, 12, 60, 206, 148, 14, 22, 32, 96, 132, 150);

    if (g->garage_tab == GARAGE_TAB_JOBS) {
        const char *tier_lbl[3] = { "SHORT", "MED", "LONG" };
        for (int i = 0; i < CONTRACT_POOL_SIZE; i++) {
            const Contract *c = &g->contracts[i];
            int y = 78 + i * 42;
            bool sel = (g->garage_cursor == i);
            bool locked = (c->req_capacity_lvl > g->profile.capacity_lvl);
            float km = (float)c->total_segs * ROAD_SEG_LEN * 0.001f;

            if (sel) {
                draw_panel(gp, 16, y - 12, 198, 36, 28, 56, 74, 138, 208, 232);
            }
            ui_text_printf(gp, 20, y, "%s %s [%s]",
                sel ? ">" : " ", c->title, tier_lbl[i]);
            if (locked) {
                ui_text_printf(gp, 26, y + 14, "%.1fkm %dt LOCKED(LV%d)",
                    km, (int)c->cargo_tons, (int)c->req_capacity_lvl + 1);
            } else {
                ui_text_printf(gp, 26, y + 14, "%.1fkm  %2dt  PAY $%u",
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
                draw_panel(gp, 16, y - 12, 198, 34, 28, 56, 74, 138, 208, 232);
            }
            if (cost > 0) {
                ui_text_printf(gp, 20, y, "%s %-14s $%d",
                    sel ? ">" : " ", names[i], cost);
            } else {
                ui_text_printf(gp, 20, y, "%s %-14s MAX",
                    sel ? ">" : " ", names[i]);
            }
            draw_bar(gp, 28, y + 8, lvls[i], UPGRADE_MAX_LEVEL);
        }
    } else {
        const char *opts[4] = {
            g->music_enabled ? "MUSIC: ON" : "MUSIC: OFF",
            "SAVE GAME (EEPROM)",
            "REFRESH CONTRACTS",
            "RESET CAREER SAVE"
        };
        for (int i = 0; i < 4; i++) {
            int y = 82 + i * 26;
            bool sel = (g->garage_cursor == i);
            if (sel) {
                draw_panel(gp, 16, y - 11, 198, 20, 28, 56, 74, 138, 208, 232);
            }
            ui_text_printf(gp, 24, y + 2, "%s %s", sel ? ">" : " ", opts[i]);
        }
        ui_text_printf(gp, 22, 196, "EEPROM: %s",
            save_is_available() ? "READY (4K)" : "UNAVAILABLE");
    }

    /* Bottom hint bar */
    draw_panel(gp, 10, 214, 300, 18, 14, 22, 32, 84, 114, 132);
    if (g->toast_timer > 0.0f) {
        ui_text_printf(gp, 18, 226, "%s", g->toast_text);
    } else {
        ui_text_printf(gp, 18, 226, "L/R:Tab  U/D:Select  A:Confirm");
    }
}

void menu_draw_pause(Gfx **gp, const GameState *g) {
    draw_panel(gp, 70, 50, 180, 136, 14, 22, 32, 138, 192, 218);
    ui_text_printf(gp, 138, 68, "PAUSED");

    const char *items[5] = {
        "RESUME HAUL",
        g->music_enabled ? "MUSIC: ON" : "MUSIC: OFF",
        "SAVE CHECKPOINT",
        "ROADSIDE FUEL (-$150)",
        "RETURN TO GARAGE"
    };
    for (int i = 0; i < 5; i++) {
        int y = 92 + i * 18;
        ui_text_printf(gp, 82, y, "%s %s",
            (g->pause_cursor == i) ? ">" : " ", items[i]);
    }
}

void menu_draw_summary(Gfx **gp, const GameState *g) {
    draw_panel(gp, 46, 46, 228, 144, 14, 24, 32, 102, 218, 142);
    ui_text_printf(gp, 100, 68,  "DELIVERY COMPLETE");
    ui_text_printf(gp, 60,  94,  "ROUTE:    %s", g->active_contract.title);
    ui_text_printf(gp, 60,  110, "DISTANCE: %.1f km", g->last_dist_km);
    ui_text_printf(gp, 60,  126, "FUEL USED:%.1f L", g->last_fuel_used);
    ui_text_printf(gp, 60,  142, "PAYMENT: +$%d", g->last_reward);
    ui_text_printf(gp, 60,  158, "BALANCE:  $%ld", (long)g->profile.money);
    ui_text_printf(gp, 92,  180, "PRESS A FOR GARAGE");
}
