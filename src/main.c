#include <libdragon.h>
#include "input.h"
#include "game.h"
#include "render/renderer.h"
#include "audio/sfx.h"

#define FIXED_DT (1.0f / 30.0f)

static GameState g_game;

int main(void) {
    debug_init_isviewer();
    debug_init_usblog();
    asset_init_compression(2);
    dfs_init(DFS_DEFAULT_LOCATION);

    input_init();
    sfx_init();
    renderer_init();
    game_init(&g_game);

    uint32_t last_ticks = get_ticks();
    float accum = 0.0f;

    while (1) {
        uint32_t now = get_ticks();
        float dt = (float)(now - last_ticks) / (float)TICKS_PER_SECOND;
        last_ticks = now;

        // Clamp large frame spikes (e.g. emulator pause / savestate load)
        if (dt < 0.0f) dt = FIXED_DT;
        if (dt > 0.12f) dt = 0.12f;
        accum += dt;

        InputState in;
        input_poll(&in);

        // Fixed 30 Hz simulation step for deterministic physics & fuel math
        int steps = 0;
        while (accum >= FIXED_DT && steps < 3) {
            game_update(&g_game, &in, FIXED_DT);
            // Clear edge-triggered inputs after first sub-step
            in.cruise_toggle = false;
            in.camera_toggle = false;
            in.horn_pressed  = false;
            in.pause_pressed = false;
            in.nav_up = in.nav_down = in.nav_left = in.nav_right = false;
            in.confirm = in.cancel = false;
            accum -= FIXED_DT;
            steps++;
        }
        if (steps == 0) {
            // Ensure responsive input even if running slightly ahead of 30 Hz cadence
            game_update(&g_game, &in, FIXED_DT);
            accum = 0.0f;
        }

        sfx_poll_audio();
        renderer_draw_frame(&g_game);
        sfx_poll_audio();
    }

    return 0;
}
