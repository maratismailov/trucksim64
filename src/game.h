#ifndef TRUCKSIM_GAME_H
#define TRUCKSIM_GAME_H

#include <stdint.h>
#include <stdbool.h>
#include "input.h"
#include "world/road.h"
#include "world/biome.h"
#include "world/traffic.h"
#include "sim/economy.h"
#include "sim/truck.h"
#include "save/save.h"

typedef enum {
    SCREEN_TITLE = 0,
    SCREEN_GARAGE,
    SCREEN_DRIVING,
    SCREEN_PAUSE,
    SCREEN_SUMMARY,
} GameScreen;

typedef enum {
    CAM_CHASE_HIGH = 0, // ~35 deg high chase camera (default)
    CAM_TOP_DOWN   = 1, // ~60 deg overhead camera
} CameraMode;

typedef enum {
    GARAGE_TAB_JOBS     = 0,
    GARAGE_TAB_UPGRADES = 1,
    GARAGE_TAB_SYSTEM   = 2,
} GarageTab;

typedef struct {
    GameScreen      screen;
    CameraMode      camera_mode;
    bool            music_enabled;

    PlayerProfile   profile;
    Contract        contracts[CONTRACT_POOL_SIZE];
    Contract        active_contract;
    bool            has_active_job;

    RoadWindow      road;
    TruckState      truck;
    TrafficSystem   traffic;
    AtmosphereState atmos;

    float           time_of_day;        // [0..1)
    float           garage_cam_angle;
    float           toast_timer;
    char            toast_text[40];

    // Summary stats for last completed job
    float           last_dist_km;
    float           last_fuel_used;
    int             last_reward;

    // UI cursor states
    int             title_cursor;       // 0 = Continue / Start, 1 = New Game (when save exists)
    bool            save_exists_on_boot;
    GarageTab       garage_tab;
    int             garage_cursor;
    int             pause_cursor;
} GameState;

void game_init(GameState *g);
void game_update(GameState *g, const InputState *in, float dt);
void game_show_toast(GameState *g, const char *msg, float seconds);

#endif // TRUCKSIM_GAME_H
