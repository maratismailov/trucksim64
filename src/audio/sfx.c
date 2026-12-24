#include "sfx.h"
#include "gen_assets.h"
#include <ultra64.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

/* Pure CPU 4-channel PCM SFX mixer + Original ETS2-style procedural stereo music synth
 * -> direct N64 AI DMA at 22050 Hz (zero audio RSP microcode -> 100% emulator compatibility) */
#define AI_OUT_RATE    22050
#define AI_BUF_SAMPLES 736 /* 33.38 ms @ 22050 Hz, 736 * 4 = 2944 bytes (8-byte multiple) */
#define AI_BUF_COUNT   3
#define MIX_CHANNELS   4

#define CH_ENGINE 0
#define CH_REFUEL 1
#define CH_HORN   2
#define CH_UI     3

typedef struct {
    const int8_t *data;
    uint32_t      len;
    uint32_t      pos_fp;  /* 16.16 fixed-point sample cursor */
    uint32_t      step_fp; /* 16.16 fixed-point step per output sample */
    int32_t       vol_q8;  /* 0..256 */
    bool          loop;
    bool          active;
} MixChannel;

static MixChannel g_ch[MIX_CHANNELS];
static s16        g_ai_buf[AI_BUF_COUNT][AI_BUF_SAMPLES * 2] __attribute__((aligned(16)));
static int        g_ai_idx      = 0;
static bool       g_audio_ready = false;
static bool       g_engine_on   = false;
static float      g_refuel_cd   = 0.0f;

/* ---------------------------------------------------------------------------
 * Original Procedural Highway Cruise Music Synthesizer ("Northern Horizon")
 * Style: Warm European road-cruise ambient synth / electric piano / mellow groove
 * Key: D minor / F major, ~92 BPM, 32-bar 4-section loop (~83 seconds)
 * --------------------------------------------------------------------------- */
#define SIN_BITS  8
#define SIN_SIZE  (1 << SIN_BITS)
#define SIN_MASK  (SIN_SIZE - 1)

/* 92 BPM -> 16th-note step = 60 / (92 * 4) = 0.16304 s -> 3595 samples @ 22050 Hz */
#define MUSIC_STEP_SAMPLES 3595
#define MUSIC_BARS         32

static int16_t  g_sin_tab[SIN_SIZE];
static uint32_t g_midi_inc[88]; /* 32-bit phase increment per sample for MIDI notes 0..87 */

typedef struct {
    uint8_t bass;
    uint8_t pad[3];
    uint8_t arp[4];
} ChordBar;

/* 32-bar original chord & arpeggio progression (4 distinct 8-bar sections) */
static const ChordBar g_song[MUSIC_BARS] = {
    /* Section A (bars 0..7): Calm open northern highway (Dm9 - Bbmaj7 - Fmaj7 - Csus4) */
    { 38, { 50, 57, 64 }, { 62, 65, 69, 64 } }, /* Dm9 */
    { 46, { 53, 58, 62 }, { 62, 65, 69, 65 } }, /* Bbmaj7 */
    { 41, { 53, 57, 64 }, { 60, 64, 69, 65 } }, /* Fmaj7 */
    { 48, { 55, 60, 65 }, { 60, 64, 67, 64 } }, /* Csus4 -> C */
    { 38, { 50, 57, 64 }, { 62, 69, 65, 64 } }, /* Dm9 */
    { 46, { 53, 58, 62 }, { 65, 69, 74, 69 } }, /* Bbmaj7 */
    { 41, { 53, 57, 64 }, { 64, 69, 72, 69 } }, /* Fmaj7 */
    { 48, { 55, 60, 64 }, { 67, 64, 62, 60 } }, /* C */

    /* Section B (bars 8..15): Steady cruise groove (Gm7 - Dm7 - Bbmaj7 - C / A7sus4) */
    { 43, { 55, 58, 62 }, { 62, 67, 70, 67 } }, /* Gm7 */
    { 38, { 50, 57, 60 }, { 60, 65, 69, 65 } }, /* Dm7 */
    { 46, { 53, 58, 65 }, { 65, 69, 74, 70 } }, /* Bbmaj7 */
    { 48, { 55, 60, 64 }, { 67, 72, 67, 64 } }, /* C */
    { 43, { 55, 58, 62 }, { 67, 70, 74, 70 } }, /* Gm7 */
    { 38, { 50, 57, 62 }, { 65, 69, 72, 69 } }, /* Dm7 */
    { 48, { 55, 60, 64 }, { 64, 67, 72, 67 } }, /* C */
    { 45, { 52, 57, 62 }, { 64, 62, 61, 64 } }, /* Asus4 -> A */

    /* Section C (bars 16..23): Sunset horizon reflective bridge */
    { 46, { 53, 58, 62 }, { 69, 65, 62, 65 } }, /* Bbmaj7 */
    { 48, { 55, 60, 64 }, { 67, 64, 60, 64 } }, /* C6 */
    { 38, { 50, 57, 64 }, { 65, 69, 76, 69 } }, /* Dm9 */
    { 41, { 53, 57, 64 }, { 72, 69, 64, 65 } }, /* Fmaj7 */
    { 46, { 53, 58, 62 }, { 70, 69, 65, 62 } }, /* Bbmaj7 */
    { 48, { 55, 60, 64 }, { 67, 69, 72, 67 } }, /* C6 */
    { 43, { 55, 58, 62 }, { 67, 65, 62, 58 } }, /* Gm7 */
    { 45, { 52, 57, 62 }, { 62, 64, 67, 64 } }, /* A7sus4 */

    /* Section D (bars 24..31): Wide highway return & gentle resolution */
    { 38, { 50, 57, 64 }, { 69, 72, 74, 69 } }, /* Dm9 */
    { 48, { 55, 60, 64 }, { 67, 72, 76, 72 } }, /* C */
    { 46, { 53, 58, 65 }, { 69, 74, 70, 65 } }, /* Bbmaj7 */
    { 48, { 55, 60, 64 }, { 67, 64, 60, 64 } }, /* C */
    { 43, { 55, 58, 62 }, { 62, 67, 70, 74 } }, /* Gm7 */
    { 46, { 53, 58, 62 }, { 69, 65, 62, 65 } }, /* Bbmaj7 */
    { 48, { 55, 60, 65 }, { 65, 64, 60, 64 } }, /* Csus4 */
    { 38, { 50, 57, 62 }, { 62, 65, 69, 62 } }, /* Dm */
};

/* Gentle sparse lead melody phrases (0 = rest, MIDI note otherwise; 2 steps per beat = 8 notes/bar) */
static const uint8_t g_lead_a[32] = {
    69, 0,  72, 0,  74, 0,  72, 69,
    65, 0,  0,  67, 69, 0,  0,  0,
    72, 0,  74, 0,  76, 0,  74, 72,
    67, 0,  69, 0,  67, 0,  0,  0,
};

static const uint8_t g_lead_b[32] = {
    70, 0,  74, 0,  72, 0,  70, 69,
    69, 0,  65, 0,  69, 0,  0,  0,
    74, 0,  72, 0,  70, 0,  69, 67,
    67, 0,  64, 0,  69, 0,  0,  0,
};

static const uint8_t g_lead_c[32] = {
    74, 0,  0,  72, 70, 0,  69, 0,
    67, 0,  0,  69, 72, 0,  0,  0,
    76, 0,  74, 0,  72, 0,  69, 0,
    69, 0,  67, 0,  64, 0,  0,  0,
};

typedef struct {
    bool     enabled;
    bool     driving;
    int32_t  master_q8;     /* Smooth fade-in/out 0..256 */
    int32_t  drum_q8;       /* Smooth fade-in/out of driving groove 0..256 */
    uint32_t step_counter;
    uint32_t step_idx;      /* 0 .. (MUSIC_BARS*16 - 1) */

    /* Bass voice */
    uint32_t bass_ph;
    uint32_t bass_inc;
    int32_t  bass_env;      /* Q15 */

    /* 3-note stereo warm pad */
    uint32_t pad_ph[3];
    uint32_t pad_ph_det[3];
    uint32_t pad_inc[3];
    int32_t  pad_env;       /* Q15 */

    /* Electric piano / plucked arpeggio */
    uint32_t arp_ph;
    uint32_t arp_inc;
    int32_t  arp_env;       /* Q15 */

    /* Warm lead voice */
    uint32_t lead_ph;
    uint32_t lead_inc;
    int32_t  lead_env;      /* Q15 */

    /* Soft kick & muted shaker */
    uint32_t kick_ph;
    uint32_t kick_inc;
    int32_t  kick_env;      /* Q15 */
    int32_t  hat_env;       /* Q15 */
    uint32_t noise_rng;
} MusicSynth;

static MusicSynth g_mus;

static void music_init_tables(void) {
    /* Equal-temperament base frequencies for MIDI 0..11 (C-1 .. B-1, A4 = 440 Hz) */
    static const double k_base_hz[12] = {
        8.175798915643707,  8.661957218027252,  9.177023997418988,
        9.722718241315029, 10.300861153527183, 10.913382232281371,
       11.562325709738575, 12.249857374429665, 12.978271799373285,
       13.750000000000000, 14.567617547440310, 15.433853164253879
    };
    for (int i = 0; i < SIN_SIZE; i++) {
        float a = (2.0f * 3.14159265f * (float)i) / (float)SIN_SIZE;
        g_sin_tab[i] = (int16_t)(sinf(a) * 32767.0f);
    }
    for (int n = 0; n < 88; n++) {
        double hz  = k_base_hz[n % 12] * (double)(1u << (n / 12));
        double inc = (hz / (double)AI_OUT_RATE) * 4294967296.0;
        g_midi_inc[n] = (uint32_t)inc;
    }

    memset(&g_mus, 0, sizeof(g_mus));
    g_mus.enabled   = true;
    g_mus.driving   = false;
    g_mus.master_q8 = 0;
    g_mus.drum_q8   = 0;
    g_mus.noise_rng = 0x12345678u;
}

static inline int32_t fast_sin(uint32_t phase) {
    return (int32_t)g_sin_tab[(phase >> (32 - SIN_BITS)) & SIN_MASK];
}

static void music_trigger_step(void) {
    uint32_t bar  = (g_mus.step_idx >> 4) % MUSIC_BARS;
    uint32_t step = g_mus.step_idx & 15u;
    const ChordBar *cb = &g_song[bar];

    /* New bar: smoothly update warm pad chord */
    if (step == 0u) {
        for (int i = 0; i < 3; i++) {
            uint8_t note = cb->pad[i];
            g_mus.pad_inc[i] = (note < 88u) ? g_midi_inc[note] : 0u;
        }
        g_mus.pad_env = 14000;
    }

    /* Warm pulsing highway bass (beats 0, 3, 6, 8, 11, 14 for relaxed forward motion) */
    if (step == 0u || step == 3u || step == 6u || step == 8u || step == 11u || step == 14u) {
        uint8_t bnote = cb->bass;
        if (step == 6u || step == 14u) bnote += 7u; /* Fifth accent */
        g_mus.bass_inc = (bnote < 88u) ? g_midi_inc[bnote] : 0u;
        g_mus.bass_env = (step == 0u || step == 8u) ? 26000 : 18500;
    }

    /* Electric piano / plucked road arpeggio on eighth notes */
    if ((step & 1u) == 0u) {
        uint8_t anote = cb->arp[(step >> 1) & 3u];
        if (step == 10u || step == 14u) {
            /* Gentle breathing space */
        } else {
            g_mus.arp_inc = (anote < 88u) ? g_midi_inc[anote] : 0u;
            g_mus.arp_env = (step == 0u || step == 8u) ? 20000 : 14500;
        }
    }

    /* Sparse melodic highway theme (plays in second half of each section + Section B/C/D) */
    if ((step & 1u) == 0u && bar >= 4u) {
        uint32_t m_idx = ((bar & 3u) * 8u) + (step >> 1);
        uint8_t lnote = 0u;
        if (bar < 8u || bar >= 24u) {
            lnote = g_lead_a[m_idx];
        } else if (bar < 16u) {
            lnote = g_lead_b[m_idx];
        } else {
            lnote = g_lead_c[m_idx];
        }
        if (lnote > 0u && lnote < 88u) {
            g_mus.lead_inc = g_midi_inc[lnote];
            g_mus.lead_env = 22000;
        }
    }

    /* Subtle road-cruise rhythm (muted kick on 0, 8, 10; soft shaker on off-beats) */
    if (step == 0u || step == 8u || (step == 10u && (bar & 1u) == 1u)) {
        g_mus.kick_ph  = 0u;
        g_mus.kick_inc = (uint32_t)(((double)108.0 / (double)AI_OUT_RATE) * 4294967296.0);
        g_mus.kick_env = 24000;
    }
    if ((step & 3u) == 2u) {
        g_mus.hat_env = 9500;
    }

    g_mus.step_idx++;
    if (g_mus.step_idx >= MUSIC_BARS * 16u) {
        g_mus.step_idx = 0u;
    }
}

static void start_channel(int ch, const int8_t *data, uint32_t len, float rate_hz, float vol, bool loop) {
    if (!g_audio_ready || ch < 0 || ch >= MIX_CHANNELS) return;
    MixChannel *c = &g_ch[ch];
    c->data    = data;
    c->len     = len;
    c->pos_fp  = 0;
    c->step_fp = (uint32_t)((rate_hz / (float)AI_OUT_RATE) * 65536.0f);
    if (c->step_fp == 0u) c->step_fp = 1u;
    int32_t v  = (int32_t)(vol * 256.0f);
    if (v < 0) v = 0;
    if (v > 256) v = 256;
    c->vol_q8  = v;
    c->loop    = loop;
    c->active  = (data != NULL && len > 1u);
}

void sfx_init(void) {
    memset(g_ch, 0, sizeof(g_ch));
    memset(g_ai_buf, 0, sizeof(g_ai_buf));
    music_init_tables();
    osAiSetFrequency(AI_OUT_RATE);
    g_ai_idx      = 0;
    g_engine_on   = false;
    g_refuel_cd   = 0.0f;
    g_audio_ready = true;
}

void sfx_set_music_enabled(bool enabled) {
    g_mus.enabled = enabled;
}

void sfx_set_music_driving(bool driving) {
    g_mus.driving = driving;
}

void sfx_update_engine(bool active, float speed_ratio, float load) {
    if (!g_audio_ready) return;

    if (!active) {
        if (g_engine_on) {
            g_ch[CH_ENGINE].active = false;
            g_engine_on = false;
        }
        return;
    }

    if (speed_ratio < 0.0f) speed_ratio = 0.0f;
    if (speed_ratio > 1.2f) speed_ratio = 1.2f;
    if (load < 0.0f) load = 0.0f;
    if (load > 1.0f) load = 1.0f;

    float rate = 9000.0f + speed_ratio * 6750.0f + load * 2100.0f;
    float vol  = 0.22f + speed_ratio * 0.13f + load * 0.11f;

    if (!g_engine_on) {
        start_channel(CH_ENGINE, sfx_engine_loop, SFX_ENGINE_LOOP_LEN, rate, vol, true);
        g_engine_on = true;
    } else {
        g_ch[CH_ENGINE].step_fp = (uint32_t)((rate / (float)AI_OUT_RATE) * 65536.0f);
        int32_t v = (int32_t)(vol * 256.0f);
        if (v < 0) v = 0;
        if (v > 256) v = 256;
        g_ch[CH_ENGINE].vol_q8 = v;
    }
}

void sfx_update_refuel(bool active) {
    if (!g_audio_ready) return;
    if (g_refuel_cd > 0.0f) {
        g_refuel_cd -= (1.0f / 30.0f);
    }
    if (active && g_refuel_cd <= 0.0f) {
        start_channel(CH_REFUEL, sfx_refuel, SFX_REFUEL_LEN, (float)SFX_SRC_RATE, 0.45f, false);
        g_refuel_cd = 0.34f;
    }
}

void sfx_play_horn(void) {
    start_channel(CH_HORN, sfx_horn, SFX_HORN_LEN, (float)SFX_SRC_RATE, 0.55f, false);
}

void sfx_play_click(void) {
    start_channel(CH_UI, sfx_ui_click, SFX_UI_CLICK_LEN, (float)SFX_SRC_RATE, 0.50f, false);
}

void sfx_play_job_done(void) {
    start_channel(CH_UI, sfx_job_done, SFX_JOB_DONE_LEN, (float)SFX_SRC_RATE, 0.65f, false);
}

void sfx_play_bump(void) {
    start_channel(CH_HORN, sfx_bump, SFX_BUMP_LEN, (float)SFX_SRC_RATE, 0.60f, false);
}

static void mix_buffer(s16 *dst, int sample_count) {
    int32_t target_master = g_mus.enabled ? (g_mus.driving ? 170 : 145) : 0;
    int32_t target_drum   = (g_mus.enabled && g_mus.driving) ? 256 : 0;

    for (int i = 0; i < sample_count; i++) {
        /* 1. Mix mono SFX channels */
        int32_t sfx_acc = 0;
        for (int ch = 0; ch < MIX_CHANNELS; ch++) {
            MixChannel *c = &g_ch[ch];
            if (!c->active) continue;

            uint32_t idx  = c->pos_fp >> 16;
            uint32_t frac = (c->pos_fp >> 8) & 0xFFu;
            uint32_t nxt  = idx + 1u;
            if (nxt >= c->len) {
                nxt = c->loop ? 0u : (c->len - 1u);
            }

            int32_t s0 = (int32_t)c->data[idx];
            int32_t s1 = (int32_t)c->data[nxt];
            int32_t s  = s0 + (((s1 - s0) * (int32_t)frac) >> 8);
            sfx_acc += (s * c->vol_q8);

            c->pos_fp += c->step_fp;
            uint32_t len_fp = c->len << 16;
            if (c->pos_fp >= len_fp) {
                if (c->loop) {
                    c->pos_fp -= len_fp;
                } else {
                    c->active = false;
                }
            }
        }

        /* 2. Smoothly ramp music volume & drum bus every 32 samples */
        if ((i & 31) == 0) {
            if (g_mus.master_q8 < target_master) {
                g_mus.master_q8 += 2;
                if (g_mus.master_q8 > target_master) g_mus.master_q8 = target_master;
            } else if (g_mus.master_q8 > target_master) {
                g_mus.master_q8 -= 4;
                if (g_mus.master_q8 < target_master) g_mus.master_q8 = target_master;
            }

            if (g_mus.drum_q8 < target_drum) {
                g_mus.drum_q8 += 3;
                if (g_mus.drum_q8 > target_drum) g_mus.drum_q8 = target_drum;
            } else if (g_mus.drum_q8 > target_drum) {
                g_mus.drum_q8 -= 4;
                if (g_mus.drum_q8 < target_drum) g_mus.drum_q8 = target_drum;
            }
        }

        int32_t mus_l = 0;
        int32_t mus_r = 0;

        if (g_mus.master_q8 > 0) {
            if (g_mus.step_counter == 0u) {
                music_trigger_step();
                g_mus.step_counter = MUSIC_STEP_SAMPLES;
            }
            g_mus.step_counter--;

            /* Warm pad (3 detuned stereo voices) */
            int32_t pad_l = 0, pad_r = 0;
            for (int v = 0; v < 3; v++) {
                uint32_t inc = g_mus.pad_inc[v];
                g_mus.pad_ph[v]     += inc;
                g_mus.pad_ph_det[v] += inc + (inc >> 9); /* Gentle analog chorus detune */
                int32_t s1 = fast_sin(g_mus.pad_ph[v]);
                int32_t s2 = fast_sin(g_mus.pad_ph_det[v]);
                int32_t mix = (s1 + s2) >> 1;
                if (v == 0) {
                    pad_l += mix;
                    pad_r += (mix * 3) >> 2;
                } else if (v == 1) {
                    pad_l += (mix * 3) >> 2;
                    pad_r += mix;
                } else {
                    pad_l += mix;
                    pad_r += mix;
                }
            }
            pad_l = ((pad_l >> 2) * g_mus.pad_env) >> 17;
            pad_r = ((pad_r >> 2) * g_mus.pad_env) >> 17;

            /* Deep mellow highway bass (fundamental + subtle 2nd harmonic) */
            g_mus.bass_ph += g_mus.bass_inc;
            int32_t bs = (fast_sin(g_mus.bass_ph) * 3 + fast_sin(g_mus.bass_ph << 1)) >> 2;
            int32_t bass = (bs * g_mus.bass_env) >> 17;

            /* Electric piano arpeggio (warm bell-like 1st + 2nd harmonic) */
            g_mus.arp_ph += g_mus.arp_inc;
            int32_t as = (fast_sin(g_mus.arp_ph) * 3 + fast_sin(g_mus.arp_ph << 1)) >> 2;
            int32_t arp = (as * g_mus.arp_env) >> 17;

            /* Warm lead melody */
            g_mus.lead_ph += g_mus.lead_inc;
            int32_t ls = (fast_sin(g_mus.lead_ph) * 3 + fast_sin(g_mus.lead_ph * 3u)) >> 2;
            int32_t lead = (ls * g_mus.lead_env) >> 17;

            /* Mellow driving percussion (kick + brushed shaker) */
            int32_t drums = 0;
            if (g_mus.drum_q8 > 0) {
                if (g_mus.kick_env > 16) {
                    g_mus.kick_ph += g_mus.kick_inc;
                    if (g_mus.kick_inc > 4500000u) {
                        g_mus.kick_inc -= (g_mus.kick_inc >> 9);
                    }
                    drums += (fast_sin(g_mus.kick_ph) * g_mus.kick_env) >> 17;
                }
                if (g_mus.hat_env > 16) {
                    g_mus.noise_rng = g_mus.noise_rng * 1664525u + 1013904223u;
                    int32_t n = (int32_t)((int16_t)(g_mus.noise_rng >> 16));
                    drums += (n * g_mus.hat_env) >> 19;
                }
                drums = (drums * g_mus.drum_q8) >> 8;
            }

            /* Envelope decay every 16 samples (zero extra division cost) */
            if ((i & 15) == 0) {
                if (g_mus.pad_env  < 18500) g_mus.pad_env += 60;
                g_mus.bass_env = (g_mus.bass_env * 252) >> 8;
                g_mus.arp_env  = (g_mus.arp_env  * 249) >> 8;
                g_mus.lead_env = (g_mus.lead_env * 253) >> 8;
                g_mus.kick_env = (g_mus.kick_env * 238) >> 8;
                g_mus.hat_env  = (g_mus.hat_env  * 210) >> 8;
            }

            /* Subtle stereo widening */
            mus_l = pad_l + bass + ((arp * 3) >> 2) + lead + drums;
            mus_r = pad_r + bass + arp + ((lead * 3) >> 2) + drums;
            mus_l = (mus_l * g_mus.master_q8) >> 8;
            mus_r = (mus_r * g_mus.master_q8) >> 8;
        }

        int32_t out_l = sfx_acc + mus_l;
        int32_t out_r = sfx_acc + mus_r;
        if (out_l >  32767) out_l =  32767;
        if (out_l < -32768) out_l = -32768;
        if (out_r >  32767) out_r =  32767;
        if (out_r < -32768) out_r = -32768;

        dst[i * 2]     = (s16)out_l;
        dst[i * 2 + 1] = (s16)out_r;
    }
}

void sfx_poll_audio(void) {
    if (!g_audio_ready) return;

    while ((osAiGetStatus() & AI_STATUS_FIFO_FULL) == 0u) {
        s16 *buf = g_ai_buf[g_ai_idx];
        g_ai_idx = (g_ai_idx + 1) % AI_BUF_COUNT;

        mix_buffer(buf, AI_BUF_SAMPLES);
        u32 bytes = (u32)(AI_BUF_SAMPLES * 2 * sizeof(s16));
        osWritebackDCache(buf, (s32)bytes);
        if (osAiSetNextBuffer(buf, bytes) != 0) {
            break;
        }
    }
}
