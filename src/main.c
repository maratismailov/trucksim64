#include <ultra64.h>
#include "platform.h"
#include "input.h"
#include "game.h"
#include "render/renderer.h"
#include "audio/sfx.h"

#define FIXED_DT        (1.0f / 30.0f)
#define IDLE_STACK_SIZE 4096
#define MAIN_STACK_SIZE 16384

static OSThread g_idle_thread;
static OSThread g_main_thread;
static u64      g_idle_stack[IDLE_STACK_SIZE / sizeof(u64)] __attribute__((aligned(16)));
static u64      g_main_stack[MAIN_STACK_SIZE / sizeof(u64)] __attribute__((aligned(16)));

static OSMesgQueue g_pi_mq;
static OSMesg      g_pi_msgs[8];

static OSMesgQueue g_si_mq;
static OSMesg      g_si_msgs[1];

static OSMesgQueue g_vi_mq;
static OSMesg      g_vi_msgs[4];

static OSMesgQueue g_sp_mq;
static OSMesg      g_sp_msgs[1];

static OSMesgQueue g_dp_mq;
static OSMesg      g_dp_msgs[1];

static GameState g_game;

OSMesgQueue *platform_get_si_mq(void) { return &g_si_mq; }
OSMesgQueue *platform_get_vi_mq(void) { return &g_vi_mq; }
OSMesgQueue *platform_get_sp_mq(void) { return &g_sp_mq; }
OSMesgQueue *platform_get_dp_mq(void) { return &g_dp_mq; }

static void main_proc(void *arg) {
    (void)arg;

    osCreateMesgQueue(&g_si_mq, g_si_msgs, 1);
    osSetEventMesg(OS_EVENT_SI, &g_si_mq, (OSMesg)1);

    osCreateMesgQueue(&g_vi_mq, g_vi_msgs, 4);
    osViSetEvent(&g_vi_mq, (OSMesg)1, 1);

    osCreateMesgQueue(&g_sp_mq, g_sp_msgs, 1);
    osSetEventMesg(OS_EVENT_SP, &g_sp_mq, (OSMesg)1);

    osCreateMesgQueue(&g_dp_mq, g_dp_msgs, 1);
    osSetEventMesg(OS_EVENT_DP, &g_dp_mq, (OSMesg)1);

    input_init();
    sfx_init();
    renderer_init();
    game_init(&g_game);

    OSTime last_time = osGetTime();
    float accum = 0.0f;

    while (1) {
        OSTime now = osGetTime();
        OSTime delta = now - last_time;
        last_time = now;

        float dt = (float)OS_CYCLES_TO_USEC(delta) * 1.0e-6f;
        if (dt < 0.0f) dt = FIXED_DT;
        if (dt > 0.12f) dt = 0.12f;
        accum += dt;

        InputState in;
        input_poll(&in);

        /* Fixed 30 Hz simulation step for deterministic physics & fuel math */
        int steps = 0;
        while (accum >= FIXED_DT && steps < 3) {
            game_update(&g_game, &in, FIXED_DT);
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
            game_update(&g_game, &in, FIXED_DT);
            accum = 0.0f;
        }

        sfx_poll_audio();
        renderer_draw_frame(&g_game);
        sfx_poll_audio();
    }
}

static void idle_proc(void *arg) {
    (void)arg;

    osCreatePiManager((OSPri)OS_PRIORITY_PIMGR, &g_pi_mq, g_pi_msgs, 8);
    osCreateViManager(OS_PRIORITY_VIMGR);

    if (osTvType == OS_TV_PAL) {
        osViSetMode(&osViModeTable[OS_VI_PAL_LAN1]);
    } else {
        osViSetMode(&osViModeTable[OS_VI_NTSC_LAN1]);
    }
    osViSetSpecialFeatures(OS_VI_GAMMA_OFF | OS_VI_DITHER_FILTER_ON | OS_VI_DIVOT_OFF);
    osViBlack(TRUE);

    osCreateThread(
        &g_main_thread, 3, main_proc, NULL,
        g_main_stack + (MAIN_STACK_SIZE / sizeof(u64)), 10
    );
    osStartThread(&g_main_thread);

    osSetThreadPri(NULL, 0);
    for (;;) {
        /* Idle thread */
    }
}

void boot(void) {
    osInitialize();
    osCreateThread(
        &g_idle_thread, 1, idle_proc, NULL,
        g_idle_stack + (IDLE_STACK_SIZE / sizeof(u64)), 10
    );
    osStartThread(&g_idle_thread);
}
