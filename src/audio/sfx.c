#include "sfx.h"
#include <libdragon.h>
#include <math.h>

#define CH_ENGINE 0
#define CH_REFUEL 1
#define CH_HORN   2
#define CH_UI     3

static wav64_t g_sfx_engine;
static wav64_t g_sfx_horn;
static wav64_t g_sfx_refuel;
static wav64_t g_sfx_click;
static wav64_t g_sfx_done;
static wav64_t g_sfx_bump;

static bool g_audio_ready  = false;
static bool g_engine_on    = false;
static float g_refuel_cd   = 0.0f;

void sfx_init(void) {
    audio_init(22050, 4);
    mixer_init(8);

    wav64_open(&g_sfx_engine, "rom:/sfx/engine_loop.wav64");
    wav64_set_loop(&g_sfx_engine, true);

    wav64_open(&g_sfx_horn,   "rom:/sfx/horn.wav64");
    wav64_open(&g_sfx_refuel, "rom:/sfx/refuel.wav64");
    wav64_open(&g_sfx_click,  "rom:/sfx/ui_click.wav64");
    wav64_open(&g_sfx_done,   "rom:/sfx/job_done.wav64");
    wav64_open(&g_sfx_bump,   "rom:/sfx/bump.wav64");

    g_audio_ready = true;
}

void sfx_update_engine(bool active, float speed_ratio, float load) {
    if (!g_audio_ready) return;

    if (!active) {
        if (g_engine_on) {
            mixer_ch_stop(CH_ENGINE);
            g_engine_on = false;
        }
        return;
    }

    if (!g_engine_on) {
        wav64_play(&g_sfx_engine, CH_ENGINE);
        g_engine_on = true;
    }

    if (speed_ratio < 0.0f) speed_ratio = 0.0f;
    if (speed_ratio > 1.2f) speed_ratio = 1.2f;
    if (load < 0.0f) load = 0.0f;
    if (load > 1.0f) load = 1.0f;

    // Gentle low-pitched diesel RPM curve (stays calm and non-fatiguing)
    float freq = 18000.0f + speed_ratio * 13500.0f + load * 4200.0f;
    float vol  = 0.24f + speed_ratio * 0.14f + load * 0.12f;
    mixer_ch_set_freq(CH_ENGINE, freq);
    mixer_ch_set_vol(CH_ENGINE, vol, vol);
}

void sfx_update_refuel(bool active) {
    if (!g_audio_ready) return;
    if (g_refuel_cd > 0.0f) {
        g_refuel_cd -= (1.0f / 30.0f);
    }
    if (active && g_refuel_cd <= 0.0f) {
        wav64_play(&g_sfx_refuel, CH_REFUEL);
        mixer_ch_set_vol(CH_REFUEL, 0.45f, 0.45f);
        g_refuel_cd = 0.34f;
    }
}

void sfx_play_horn(void) {
    if (!g_audio_ready) return;
    wav64_play(&g_sfx_horn, CH_HORN);
    mixer_ch_set_vol(CH_HORN, 0.55f, 0.55f);
}

void sfx_play_click(void) {
    if (!g_audio_ready) return;
    wav64_play(&g_sfx_click, CH_UI);
    mixer_ch_set_vol(CH_UI, 0.50f, 0.50f);
}

void sfx_play_job_done(void) {
    if (!g_audio_ready) return;
    wav64_play(&g_sfx_done, CH_UI);
    mixer_ch_set_vol(CH_UI, 0.65f, 0.65f);
}

void sfx_play_bump(void) {
    if (!g_audio_ready) return;
    wav64_play(&g_sfx_bump, CH_HORN);
    mixer_ch_set_vol(CH_HORN, 0.60f, 0.60f);
}

void sfx_poll_audio(void) {
    if (!g_audio_ready) return;
    mixer_try_play();
}
