#ifndef TRUCKSIM_PRNG_H
#define TRUCKSIM_PRNG_H

#include <stdint.h>

static inline uint32_t hash_u32(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

static inline uint32_t hash_2d(uint32_t seed, uint32_t idx) {
    return hash_u32(seed ^ hash_u32(idx * 0x9e3779b9u + 0x85ebca6bu));
}

static inline uint32_t hash_3d(uint32_t seed, uint32_t a, uint32_t b) {
    return hash_u32(hash_2d(seed, a) ^ hash_u32(b * 0xc2b2ae35u + 0x27d4eb2fu));
}

// Returns float in [0.0f, 1.0f)
static inline float hash_f01(uint32_t h) {
    return (float)(h & 0x00FFFFFFu) * (1.0f / 16777216.0f);
}

// Returns float in [-1.0f, 1.0f]
static inline float hash_fs1(uint32_t h) {
    return hash_f01(h) * 2.0f - 1.0f;
}

#endif // TRUCKSIM_PRNG_H
