#include "game.h"
#include "audio/sfx.h"
#include "world/prng.h"
#include <stdio.h>
#include <string.h>
#include <math.h>

static ActiveJobSave g_boot_job;

void game_show_toast(GameState *g, const char *msg, float seconds) {
    snprintf(g->toast_text, sizeof(g->toast_text), "%s", msg);
    g->toast_timer = seconds;
}

static void save_current_state(GameState *g, bool include_active_job) {
    ActiveJobSave job;
    memset(&job, 0, sizeof(job));
    job.camera_mode = (uint8_t)g->camera_mode;
    job.music_muted = !g->music_enabled;

    if (include_active_job && g->has_active_job) {
        job.has_active_job = true;
        job.job_seed       = g->active_contract.seed;
        job.job_biome      = (uint8_t)g->active_contract.biome;
        job.job_cargo_tons = g->active_contract.cargo_tons;
        job.job_reward     = g->active_contract.reward;
        job.job_total_segs = g->active_contract.total_segs;
        job.cur_seg_idx    = g->truck.seg_idx;
        job.cur_seg_t      = g->truck.seg_t;
        job.cur_lateral    = g->truck.lateral;
        job.cur_fuel       = g->truck.fuel;
        job.time_of_day    = g->time_of_day;
    }

    save_write(&g->profile, &job);
}

static void enter_title_autopilot(GameState *g) {
    g->screen = SCREEN_TITLE;
    g->time_of_day = 0.68f; // Moody late afternoon approaching northern sunset
    road_init(&g->road, 0x13572468u, 0u, BIOME_NORTHERN_PINE);
    truck_init(&g->truck, &g->profile, 4u, 0.0f, 2.3f, -1.0f, 12.0f);
    g->truck.speed = 18.0f;
    road_update_window(&g->road, g->truck.seg_idx);
    truck_sync_local_pose(&g->truck, &g->road);
    traffic_init(&g->traffic, 0x24681357u);
    biome_eval_atmosphere(BIOME_NORTHERN_PINE, g->time_of_day, &g->atmos);
}

static void start_new_job(GameState *g, const Contract *c) {
    g->active_contract = *c;
    g->has_active_job  = true;
    g->time_of_day     = 0.34f; // Crisp morning start -> transitions through day, sunset, night

    road_init(&g->road, c->seed, c->total_segs, c->biome);
    truck_init(&g->truck, &g->profile, 2u, 0.0f, 2.4f, -1.0f, (float)c->cargo_tons);
    road_update_window(&g->road, g->truck.seg_idx);
    truck_sync_local_pose(&g->truck, &g->road);
    traffic_init(&g->traffic, c->seed ^ 0xCAFEBABEu);
    biome_eval_atmosphere(c->biome, g->time_of_day, &g->atmos);

    g->screen = SCREEN_DRIVING;
    save_current_state(g, true);
}

static void resume_saved_job(GameState *g, const ActiveJobSave *s) {
    memset(&g->active_contract, 0, sizeof(g->active_contract));
    g->active_contract.seed       = s->job_seed;
    g->active_contract.biome      = (BiomeId)s->job_biome;
    g->active_contract.cargo_tons = s->job_cargo_tons;
    g->active_contract.reward     = s->job_reward;
    g->active_contract.total_segs = s->job_total_segs;
    snprintf(g->active_contract.title, sizeof(g->active_contract.title), "Resumed Haul");

    g->has_active_job = true;
    g->time_of_day    = s->time_of_day;
    g->camera_mode    = (CameraMode)(s->camera_mode & 1u);

    road_init(&g->road, s->job_seed, s->job_total_segs, (BiomeId)s->job_biome);
    truck_init(&g->truck, &g->profile, s->cur_seg_idx, s->cur_seg_t, s->cur_lateral, s->cur_fuel, (float)s->job_cargo_tons);
    road_update_window(&g->road, g->truck.seg_idx);
    truck_sync_local_pose(&g->truck, &g->road);
    traffic_init(&g->traffic, s->job_seed ^ 0xCAFEBABEu);
    biome_eval_atmosphere((BiomeId)s->job_biome, g->time_of_day, &g->atmos);

    g->screen = SCREEN_DRIVING;
    game_show_toast(g, "HAUL RESUMED", 2.0f);
}

static void enter_garage(GameState *g) {
    g->screen = SCREEN_GARAGE;
    g->garage_cursor = 0;
    g->time_of_day = 0.45f; // Pleasant bright northern daylight in garage
    // Park truck on straight flat showcase pad
    road_init(&g->road, 0x10000001u, 0u, BIOME_NORTHERN_PINE);
    truck_init(&g->truck, &g->profile, 2u, 0.0f, 0.0f, -1.0f, 10.0f);
    road_update_window(&g->road, g->truck.seg_idx);
    truck_sync_local_pose(&g->truck, &g->road);
    biome_eval_atmosphere(BIOME_NORTHERN_PINE, g->time_of_day, &g->atmos);
    sfx_update_engine(false, 0.0f, 0.0f);
}

void game_init(GameState *g) {
    memset(g, 0, sizeof(*g));
    memset(&g_boot_job, 0, sizeof(g_boot_job));

    save_init();
    g->music_enabled = true;
    if (save_load(&g->profile, &g_boot_job)) {
        g->save_exists_on_boot = true;
        g->has_active_job      = g_boot_job.has_active_job;
        g->camera_mode         = (CameraMode)(g_boot_job.camera_mode & 1u);
        g->music_enabled       = !g_boot_job.music_muted;
    } else {
        economy_init_profile(&g->profile);
        g->save_exists_on_boot = false;
        g->has_active_job      = false;
    }

    sfx_set_music_enabled(g->music_enabled);
    sfx_set_music_driving(false);

    economy_generate_contracts(&g->profile, g->contracts);
    enter_title_autopilot(g);
}

static void update_title(GameState *g, const InputState *in, float dt) {
    // Live relaxing autopilot truck cruising on title screen
    TruckInput dummy = {0};
    truck_update(&g->truck, &dummy, &g->road, &g->profile, true, dt);
    if (g->truck.seg_idx != g->road.origin_seg) {
        road_update_window(&g->road, g->truck.seg_idx);
    }
    truck_sync_local_pose(&g->truck, &g->road);
    traffic_update(&g->traffic, &g->truck, &g->road, dt);

    // Gentle sunset drift on title screen
    g->time_of_day += dt / 600.0f;
    if (g->time_of_day >= 1.0f) g->time_of_day -= 1.0f;
    biome_eval_atmosphere(BIOME_NORTHERN_PINE, g->time_of_day, &g->atmos);
    sfx_update_engine(false, 0.0f, 0.0f);

    if (g->save_exists_on_boot) {
        if (in->nav_up || in->nav_down) {
            g->title_cursor = 1 - g->title_cursor;
            sfx_play_click();
        }
        if (in->confirm) {
            sfx_play_click();
            if (g->title_cursor == 0) {
                if (g_boot_job.has_active_job) {
                    resume_saved_job(g, &g_boot_job);
                } else {
                    enter_garage(g);
                }
            } else {
                economy_init_profile(&g->profile);
                economy_generate_contracts(&g->profile, g->contracts);
                g->has_active_job = false;
                save_current_state(g, false);
                enter_garage(g);
            }
        }
    } else if (in->confirm) {
        sfx_play_click();
        enter_garage(g);
    }
}

static void update_garage(GameState *g, const InputState *in, float dt) {
    g->garage_cam_angle += dt * 0.25f;
    if (g->garage_cam_angle > 6.2831853f) g->garage_cam_angle -= 6.2831853f;

    if (in->nav_left) {
        g->garage_tab = (GarageTab)(((int)g->garage_tab + 2) % 3);
        g->garage_cursor = 0;
        sfx_play_click();
    } else if (in->nav_right) {
        g->garage_tab = (GarageTab)(((int)g->garage_tab + 1) % 3);
        g->garage_cursor = 0;
        sfx_play_click();
    }

    int item_count = (g->garage_tab == GARAGE_TAB_SYSTEM) ? 4 : 3;
    if (in->nav_up) {
        g->garage_cursor = (g->garage_cursor + item_count - 1) % item_count;
        sfx_play_click();
    } else if (in->nav_down) {
        g->garage_cursor = (g->garage_cursor + 1) % item_count;
        sfx_play_click();
    }

    if (in->confirm) {
        if (g->garage_tab == GARAGE_TAB_JOBS) {
            const Contract *c = &g->contracts[g->garage_cursor];
            if (c->req_capacity_lvl > g->profile.capacity_lvl) {
                sfx_play_bump();
                game_show_toast(g, "UPGRADE CAPACITY FIRST", 2.0f);
            } else {
                sfx_play_click();
                start_new_job(g, c);
            }
        } else if (g->garage_tab == GARAGE_TAB_UPGRADES) {
            bool ok = false;
            if (g->garage_cursor == 0) ok = economy_buy_power(&g->profile);
            if (g->garage_cursor == 1) ok = economy_buy_capacity(&g->profile);
            if (g->garage_cursor == 2) ok = economy_buy_tank(&g->profile);

            if (ok) {
                sfx_play_job_done();
                economy_generate_contracts(&g->profile, g->contracts);
                save_current_state(g, false);
                game_show_toast(g, "UPGRADED & SAVED", 2.0f);
            } else {
                sfx_play_bump();
                game_show_toast(g, "NEED MORE FUNDS / MAX", 1.8f);
            }
        } else {
            if (g->garage_cursor == 0) {
                g->music_enabled = !g->music_enabled;
                sfx_set_music_enabled(g->music_enabled);
                save_current_state(g, false);
                sfx_play_click();
                game_show_toast(g, g->music_enabled ? "MUSIC: ON" : "MUSIC: OFF", 1.8f);
            } else if (g->garage_cursor == 1) {
                save_current_state(g, false);
                sfx_play_click();
                game_show_toast(g, save_is_available() ? "SAVED TO EEPROM" : "NO EEPROM DETECTED", 2.2f);
            } else if (g->garage_cursor == 2) {
                g->profile.pool_seed = hash_u32(g->profile.pool_seed + 0x1234567u);
                economy_generate_contracts(&g->profile, g->contracts);
                save_current_state(g, false);
                sfx_play_click();
                game_show_toast(g, "CONTRACTS REFRESHED", 1.8f);
            } else if (g->garage_cursor == 3) {
                save_erase();
                economy_init_profile(&g->profile);
                economy_generate_contracts(&g->profile, g->contracts);
                g->has_active_job = false;
                sfx_play_click();
                game_show_toast(g, "CAREER RESET", 2.0f);
            }
        }
    }
}

static void update_driving(GameState *g, const InputState *in, float dt) {
    if (in->pause_pressed) {
        g->screen = SCREEN_PAUSE;
        g->pause_cursor = 0;
        sfx_play_click();
        sfx_update_engine(false, 0.0f, 0.0f);
        return;
    }

    if (in->camera_toggle) {
        g->camera_mode = (g->camera_mode == CAM_CHASE_HIGH) ? CAM_TOP_DOWN : CAM_CHASE_HIGH;
        sfx_play_click();
    }

    if (in->horn_pressed) {
        sfx_play_horn();
    }

    // Out-of-fuel roadside assistance on A
    if (g->truck.out_of_fuel && in->confirm) {
        truck_roadside_refuel(&g->truck);
        g->profile.money -= ROADSIDE_ASSIST_COST;
        save_current_state(g, true);
        sfx_play_click();
        game_show_toast(g, "ROADSIDE FUEL +25%", 2.5f);
    }

    TruckInput ti;
    ti.throttle      = in->throttle;
    ti.brake         = in->brake;
    ti.steer         = in->steer;
    ti.cruise_toggle = in->cruise_toggle;

    int fuel_cost = truck_update(&g->truck, &ti, &g->road, &g->profile, false, dt);
    if (fuel_cost > 0) {
        g->profile.money -= fuel_cost;
        if (g->profile.money < 0) g->profile.money = 0;
    }

    if (g->truck.seg_idx != g->road.origin_seg) {
        road_update_window(&g->road, g->truck.seg_idx);
    }
    truck_sync_local_pose(&g->truck, &g->road);

    if (traffic_update(&g->traffic, &g->truck, &g->road, dt)) {
        sfx_play_bump();
    }

    // Gas station checkpoint autosave
    if (g->truck.just_finished_refuel) {
        save_current_state(g, true);
        game_show_toast(g, "CHECKPOINT SAVED", 2.2f);
    }

    // Smooth real-time day -> sunset -> night -> dawn cycle (~14 real minutes per full 24h)
    g->time_of_day += dt / 840.0f;
    if (g->time_of_day >= 1.0f) g->time_of_day -= 1.0f;
    biome_eval_atmosphere(g->active_contract.biome, g->time_of_day, &g->atmos);

    // Engine & refueling SFX
    float max_spd = economy_max_speed_mps(&g->profile);
    float spd_ratio = (max_spd > 0.1f) ? (fabsf(g->truck.speed) / max_spd) : 0.0f;
    sfx_update_engine(!g->truck.out_of_fuel, spd_ratio, g->truck.engine_load);
    sfx_update_refuel(g->truck.is_refueling);

    // Check job completion at delivery depot arch
    if (g->road.total_segs > 0u && g->truck.seg_idx >= g->road.total_segs) {
        g->last_dist_km   = g->truck.dist_m * 0.001f;
        g->last_fuel_used = g->truck.fuel_spent;
        g->last_reward    = (int)g->active_contract.reward;

        g->profile.money += g->last_reward;
        g->profile.jobs_completed++;
        g->profile.total_km_x10 += (uint32_t)(g->last_dist_km * 10.0f + 0.5f);
        g->profile.pool_seed = hash_u32(g->profile.pool_seed + g->active_contract.seed + 17u);
        economy_generate_contracts(&g->profile, g->contracts);

        g->has_active_job = false;
        save_current_state(g, false);
        sfx_update_engine(false, 0.0f, 0.0f);
        sfx_play_job_done();
        g->screen = SCREEN_SUMMARY;
    }
}

static void update_pause(GameState *g, const InputState *in) {
    if (in->cancel || in->pause_pressed) {
        g->screen = SCREEN_DRIVING;
        sfx_play_click();
        return;
    }
    if (in->nav_up) {
        g->pause_cursor = (g->pause_cursor + 4) % 5;
        sfx_play_click();
    } else if (in->nav_down) {
        g->pause_cursor = (g->pause_cursor + 1) % 5;
        sfx_play_click();
    }
    if (in->confirm) {
        sfx_play_click();
        if (g->pause_cursor == 0) {
            g->screen = SCREEN_DRIVING;
        } else if (g->pause_cursor == 1) {
            g->music_enabled = !g->music_enabled;
            sfx_set_music_enabled(g->music_enabled);
            save_current_state(g, true);
            game_show_toast(g, g->music_enabled ? "MUSIC: ON" : "MUSIC: OFF", 1.8f);
        } else if (g->pause_cursor == 2) {
            save_current_state(g, true);
            g->screen = SCREEN_DRIVING;
            game_show_toast(g, save_is_available() ? "CHECKPOINT SAVED" : "NO EEPROM", 2.2f);
        } else if (g->pause_cursor == 3) {
            truck_roadside_refuel(&g->truck);
            g->profile.money -= ROADSIDE_ASSIST_COST;
            save_current_state(g, true);
            g->screen = SCREEN_DRIVING;
            game_show_toast(g, "ROADSIDE FUEL +25%", 2.2f);
        } else if (g->pause_cursor == 4) {
            g->has_active_job = false;
            save_current_state(g, false);
            enter_garage(g);
        }
    }
}

static void update_summary(GameState *g, const InputState *in) {
    if (in->confirm || in->cancel) {
        sfx_play_click();
        enter_garage(g);
    }
}

void game_update(GameState *g, const InputState *in, float dt) {
    if (g->toast_timer > 0.0f) {
        g->toast_timer -= dt;
        if (g->toast_timer < 0.0f) g->toast_timer = 0.0f;
    }

    switch (g->screen) {
        case SCREEN_TITLE:   update_title(g, in, dt);   break;
        case SCREEN_GARAGE:  update_garage(g, in, dt);  break;
        case SCREEN_DRIVING: update_driving(g, in, dt); break;
        case SCREEN_PAUSE:   update_pause(g, in);       break;
        case SCREEN_SUMMARY: update_summary(g, in);     break;
    }

    sfx_set_music_driving(g->screen == SCREEN_DRIVING);
}
