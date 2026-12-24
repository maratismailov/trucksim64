#include "input.h"
#include "platform.h"
#include <ultra64.h>
#include <math.h>
#include <string.h>

static OSContStatus g_cont_status[MAXCONTROLLERS];
static OSContPad    g_cont_pads[MAXCONTROLLERS];
static int          g_cont_port        = 0;
static u16          g_prev_buttons     = 0;
static int          g_prev_stick_dir_x = 0;
static int          g_prev_stick_dir_y = 0;

void input_init(void) {
    u8 pattern = 0;
    osContInit(platform_get_si_mq(), &pattern, g_cont_status);

    g_cont_port = 0;
    for (int i = 0; i < MAXCONTROLLERS; i++) {
        if ((pattern & (1 << i)) && g_cont_status[i].errno == 0) {
            g_cont_port = i;
            break;
        }
    }

    g_prev_buttons     = 0;
    g_prev_stick_dir_x = 0;
    g_prev_stick_dir_y = 0;
}

void input_poll(InputState *out) {
    memset(out, 0, sizeof(*out));

    OSMesgQueue *si_mq = platform_get_si_mq();
    osContStartReadData(si_mq);
    osRecvMesg(si_mq, NULL, OS_MESG_BLOCK);
    osContGetReadData(g_cont_pads);

    const OSContPad *pad = &g_cont_pads[g_cont_port];
    if (pad->errno != 0) {
        g_prev_buttons = 0;
        g_prev_stick_dir_x = 0;
        g_prev_stick_dir_y = 0;
        return;
    }

    u16 held    = pad->button;
    u16 pressed = (u16)(held & (u16)(~g_prev_buttons));
    g_prev_buttons = held;

    /* Analog stick with balanced deadzone & curve (N64, Android & handheld friendly) */
    float sx = (float)pad->stick_x / 72.0f;
    if (fabsf(sx) < 0.10f) {
        sx = 0.0f;
    } else {
        float sign = (sx > 0.0f) ? 1.0f : -1.0f;
        float mag = (fabsf(sx) - 0.10f) / 0.90f;
        if (mag > 1.0f) mag = 1.0f;
        sx = sign * (mag * 0.76f + mag * mag * 0.24f);
    }

    /* D-pad steering fallback (handy on handhelds) */
    if (held & L_JPAD) sx = -0.90f;
    if (held & R_JPAD) sx =  0.90f;
    out->steer = sx;

    /* Dual-mapped Throttle (A or R) and Brake (B or Z) */
    out->throttle = ((held & A_BUTTON) || (held & R_TRIG)) ? 1.0f : 0.0f;
    out->brake    = ((held & B_BUTTON) || (held & Z_TRIG)) ? 1.0f : 0.0f;

    /* Driving edge triggers */
    out->cruise_toggle = ((pressed & L_TRIG) || (pressed & R_CBUTTONS)) != 0;
    out->camera_toggle = (pressed & U_CBUTTONS) != 0;
    out->horn_pressed  = (pressed & D_CBUTTONS) != 0;
    out->pause_pressed = (pressed & START_BUTTON) != 0;

    /* Menu stick repeat edge detection */
    int dir_x = (pad->stick_x > 40) ? 1 : ((pad->stick_x < -40) ? -1 : 0);
    int dir_y = (pad->stick_y > 40) ? 1 : ((pad->stick_y < -40) ? -1 : 0);

    out->nav_up    = ((pressed & U_JPAD) != 0) || (dir_y > 0 && g_prev_stick_dir_y <= 0);
    out->nav_down  = ((pressed & D_JPAD) != 0) || (dir_y < 0 && g_prev_stick_dir_y >= 0);
    out->nav_left  = ((pressed & L_JPAD) != 0) || (dir_x < 0 && g_prev_stick_dir_x >= 0);
    out->nav_right = ((pressed & R_JPAD) != 0) || (dir_x > 0 && g_prev_stick_dir_x <= 0);
    out->confirm   = ((pressed & A_BUTTON) || (pressed & START_BUTTON)) != 0;
    out->cancel    = (pressed & B_BUTTON) != 0;

    g_prev_stick_dir_x = dir_x;
    g_prev_stick_dir_y = dir_y;
}
