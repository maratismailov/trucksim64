#include "biome.h"
#include <math.h>

static const BiomeConfig g_biomes[BIOME_COUNT] = {
    [BIOME_NORTHERN_PINE] = {
        .name = "Northern Pine Highway",
        // Phases: 0=Midnight, 1=Dawn, 2=Day, 3=Sunset
        .sky = {
            {  14,  20,  36 }, // Midnight deep Nordic blue
            { 146, 128, 134 }, // Misty dawn lavender-rose
            { 148, 168, 182 }, // Cool northern overcast sky
            { 182, 112,  82 }, // Warm amber sunset
        },
        .fog = {
            {  16,  22,  38 }, // Midnight fog
            { 152, 138, 142 }, // Dawn mist
            { 156, 174, 184 }, // Soft northern mist
            { 176, 116,  92 }, // Sunset haze
        },
        .ambient = {
            {  34,  40,  58 }, // Midnight ambient
            { 118, 110, 114 }, // Dawn ambient
            { 138, 148, 152 }, // Day ambient
            { 126,  96,  86 }, // Sunset ambient
        },
        .sun = {
            {  44,  56,  84 }, // Moonlight
            { 205, 168, 138 }, // Dawn sun
            { 225, 228, 220 }, // Crisp northern daylight
            { 235, 138,  74 }, // Low golden sunset
        },
        .fog_near_day   = 85.0f,
        .fog_far_day    = 255.0f,
        .fog_near_night = 52.0f,
        .fog_far_night  = 190.0f,
        .tree_density   = 0.80f,
        .rock_density   = 0.25f,
    },
};

const BiomeConfig *biome_get(BiomeId id) {
    if ((int)id < 0 || id >= BIOME_COUNT) {
        id = BIOME_NORTHERN_PINE;
    }
    return &g_biomes[id];
}

static uint8_t lerp_u8(uint8_t a, uint8_t b, float t) {
    float v = (float)a + ((float)b - (float)a) * t;
    if (v < 0.0f) return 0;
    if (v > 255.0f) return 255;
    return (uint8_t)(v + 0.5f);
}

static ColorRGB lerp_rgb(ColorRGB a, ColorRGB b, float t) {
    ColorRGB c;
    c.r = lerp_u8(a.r, b.r, t);
    c.g = lerp_u8(a.g, b.g, t);
    c.b = lerp_u8(a.b, b.b, t);
    return c;
}

static float smoothstep01(float t) {
    if (t <= 0.0f) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

void biome_eval_atmosphere(BiomeId id, float time_of_day, AtmosphereState *out) {
    const BiomeConfig *b = biome_get(id);

    // Wrap time_of_day to [0, 1)
    time_of_day -= floorf(time_of_day);

    // 4 phases evenly mapped: 0.00=Midnight, 0.25=Dawn, 0.50=Day, 0.75=Sunset
    float scaled = time_of_day * 4.0f;
    int i0 = (int)floorf(scaled) & 3;
    int i1 = (i0 + 1) & 3;
    float frac = smoothstep01(scaled - floorf(scaled));

    out->sky_color     = lerp_rgb(b->sky[i0], b->sky[i1], frac);
    out->fog_color     = lerp_rgb(b->fog[i0], b->fog[i1], frac);
    out->ambient_color = lerp_rgb(b->ambient[i0], b->ambient[i1], frac);
    out->sun_color     = lerp_rgb(b->sun[i0], b->sun[i1], frac);

    // Night factor: 1.0 at midnight (0.0), 0.0 at noon (0.5)
    float day_amount = 0.5f - 0.5f * cosf(time_of_day * 6.2831853f); // 0 at midnight, 1 at noon
    float night_amount = 1.0f - day_amount;

    out->fog_near = b->fog_near_day + (b->fog_near_night - b->fog_near_day) * night_amount;
    out->fog_far  = b->fog_far_day  + (b->fog_far_night  - b->fog_far_day)  * night_amount;

    // Headlights smoothly turn on during dusk/night/early dawn
    float hl = (night_amount - 0.35f) / 0.40f;
    out->headlight_power = smoothstep01(hl);

    // Sun/moon arc
    float angle = (time_of_day - 0.25f) * 6.2831853f;
    float sx = cosf(angle) * 0.65f;
    float sy = fabsf(sinf(angle)) * 0.65f + 0.32f;
    float sz = 0.45f;
    float inv_len = 1.0f / sqrtf(sx * sx + sy * sy + sz * sz);
    out->sun_dir[0] = sx * inv_len;
    out->sun_dir[1] = sy * inv_len;
    out->sun_dir[2] = sz * inv_len;
}
