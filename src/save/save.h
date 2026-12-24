#ifndef TRUCKSIM_SAVE_H
#define TRUCKSIM_SAVE_H

#include <stdint.h>
#include <stdbool.h>
#include "../sim/economy.h"

#define SAVE_MAGIC          0x34365354u // 'TS64'
#define SAVE_VERSION        1u
#define SAVE_FLAG_ACTIVE    (1u << 0)
#define SAVE_FLAG_MUSIC_OFF (1u << 1)

typedef struct {
    bool     has_active_job;
    bool     music_muted;
    uint32_t job_seed;
    uint8_t  job_biome;
    uint8_t  job_cargo_tons;
    uint16_t job_reward;
    uint32_t job_total_segs;
    uint32_t cur_seg_idx;
    float    cur_seg_t;
    float    cur_lateral;
    float    cur_fuel;
    float    time_of_day;
    uint8_t  camera_mode;
} ActiveJobSave;

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t flags;
    uint32_t save_seq;

    // Profile & progression
    int32_t  money;
    uint8_t  truck_id;
    uint8_t  power_lvl;
    uint8_t  capacity_lvl;
    uint8_t  tank_lvl;
    uint32_t total_km_x10;
    uint32_t jobs_completed;
    uint32_t pool_seed;

    // Active job mid-route checkpoint
    uint32_t job_seed;
    uint8_t  job_biome;
    uint8_t  job_cargo_tons;
    uint16_t job_reward;
    uint32_t job_total_segs;
    uint32_t cur_seg_idx;
    float    cur_seg_t;
    float    cur_lateral;
    float    cur_fuel;
    float    time_of_day;
    uint8_t  camera_mode;
    uint8_t  reserved[27];

    uint32_t crc32;
} SaveData;

// Initializes save subsystem and detects EEPROM 4Kbit/16Kbit
bool save_init(void);

// Returns true if EEPROM hardware/emulator storage is available
bool save_is_available(void);

// Loads newest valid A/B slot from EEPROM. Returns false if no valid save exists.
bool save_load(PlayerProfile *profile, ActiveJobSave *active_job);

// Writes profile + optional active_job into the alternating A/B slot with CRC32
bool save_write(const PlayerProfile *profile, const ActiveJobSave *active_job);

// Erases both A/B slots (for "Reset Progress" in garage)
bool save_erase(void);

#endif // TRUCKSIM_SAVE_H
