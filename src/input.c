#include "input.h"
#include <libdragon.h>
#include <math.h>
#include <string.h>

static int g_prev_stick_dir_x = 0;
static int g_prev_stick_dir_y = 0;

void input_init(void) {
    joypad_init();
    g_prev_stick_dir_x = 0;
    g_prev_stick_dir_y = 0;
}

void input_poll(InputState *out) {
    memset(out, 0, sizeof(*out));
    joypad_poll();

    joypad_inputs_t  inp     = joypad_get_inputs(JOYPAD_PORT_1);
    joypad_buttons_t pressed = joypad_get_buttons_pressed(JOYPAD_PORT_1);
    joypad_buttons_t held    = joypad_get_buttons_held(JOYPAD_PORT_1);

    // Analog stick with smooth deadzone (friendly for original N64 & modern gamepads)
    float sx = (float)inp.stick_x / 80.0f;
    if (fabsf(sx) < 0.14f) {
        sx = 0.0f;
    } else {
        float sign = (sx > 0.0f) ? 1.0f : -1.0f;
        float mag = (fabsf(sx) - 0.14f) / 0.86f;
        if (mag > 1.0f) mag = 1.0f;
        // Slight non-linear curve for fine highway micro-corrections
        sx = sign * (mag * 0.65f + mag * mag * 0.35f);
    }

    // D-pad steering fallback (handy on handhelds)
    if (held.d_left)  sx = -0.85f;
    if (held.d_right) sx =  0.85f;
    out->steer = sx;

    // Dual-mapped Throttle (A or R) and Brake (B or Z)
    out->throttle = (held.a || held.r) ? 1.0f : 0.0f;
    out->brake    = (held.b || held.z) ? 1.0f : 0.0f;

    // Driving edge triggers
    out->cruise_toggle = pressed.l || pressed.c_right;
    out->camera_toggle = pressed.c_up;
    out->horn_pressed  = pressed.c_down;
    out->pause_pressed = pressed.start;

    // Menu stick repeat edge detection
    int dir_x = (inp.stick_x > 40) ? 1 : ((inp.stick_x < -40) ? -1 : 0);
    int dir_y = (inp.stick_y > 40) ? 1 : ((inp.stick_y < -40) ? -1 : 0);

    out->nav_up    = pressed.d_up    || (dir_y > 0 && g_prev_stick_dir_y <= 0);
    out->nav_down  = pressed.d_down  || (dir_y < 0 && g_prev_stick_dir_y >= 0);
    out->nav_left  = pressed.d_left  || (dir_x < 0 && g_prev_stick_dir_x >= 0);
    out->nav_right = pressed.d_right || (dir_x > 0 && g_prev_stick_dir_x <= 0);
    out->confirm   = pressed.a || pressed.start;
    out->cancel    = pressed.b;

    g_prev_stick_dir_x = dir_x;
    g_prev_stick_dir_y = dir_y;
}
