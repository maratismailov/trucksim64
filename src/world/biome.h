#ifndef TRUCKSIM_BIOME_H
#define TRUCKSIM_BIOME_H

#include <stdint.h>

typedef enum {
    BIOME_NORTHERN_PINE = 0,
    BIOME_COUNT
} BiomeId;

typedef struct {
    uint8_t r, g, b;
} ColorRGB;

typedef struct {
    ColorRGB sky_color;       // Screen clear / horizon color
    ColorRGB fog_color;       // Hardware RDP fog color
    ColorRGB ambient_color;   // Ambient 3D light
    ColorRGB sun_color;       // Directional light color
    float    sun_dir[3];      // Normalized light direction
    float    fog_near;        // Fog start distance (meters)
    float    fog_far;         // Fog full opacity distance (meters)
    float    headlight_power; // [0..1] intensity of night headlights on road
} AtmosphereState;

typedef struct {
    const char *name;
    // Keyframe colors for 4 phases: Dawn (0.22), Noon (0.50), Sunset (0.78), Midnight (0.00/1.00)
    ColorRGB sky[4];
    ColorRGB fog[4];
    ColorRGB ambient[4];
    ColorRGB sun[4];
    float    fog_near_day;
    float    fog_far_day;
    float    fog_near_night;
    float    fog_far_night;
    float    tree_density;
    float    rock_density;
} BiomeConfig;

const BiomeConfig *biome_get(BiomeId id);

// Evaluates smooth real-time atmosphere for time_of_day in [0.0, 1.0)
// 0.00 = midnight, 0.25 = sunrise, 0.50 = noon, 0.75 = sunset
void biome_eval_atmosphere(BiomeId id, float time_of_day, AtmosphereState *out);

#endif // TRUCKSIM_BIOME_H
