#include "save.h"
#include "../platform.h"
#include <ultra64.h>
#include <string.h>

/* EEPROM 4Kbit = 512 bytes = 64 blocks of 8 bytes */
#define SLOT_A_BLOCK 0u
#define SLOT_B_BLOCK 32u /* Byte offset 256 */

_Static_assert((sizeof(SaveData) % 8u) == 0u, "SaveData must be 8-byte aligned for EEPROM");
_Static_assert(sizeof(SaveData) <= 256u, "SaveData must fit in 256-byte EEPROM slot");

static bool     g_eeprom_ok = false;
static uint32_t g_last_seq  = 0;
static int      g_last_slot = -1; /* 0 = A, 1 = B */

static uint32_t calc_crc32(const uint8_t *data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint32_t)data[i];
        for (int b = 0; b < 8; b++) {
            uint32_t mask = -(crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

static bool validate_slot(const SaveData *s) {
    if (s->magic != SAVE_MAGIC) return false;
    if (s->version != SAVE_VERSION) return false;
    uint32_t expected = calc_crc32((const uint8_t *)s, sizeof(SaveData) - sizeof(uint32_t));
    return (s->crc32 == expected);
}

bool save_init(void) {
    s32 type = osEepromProbe(platform_get_si_mq());
    g_eeprom_ok = (type == EEPROM_TYPE_4K || type == EEPROM_TYPE_16K);
    g_last_seq = 0;
    g_last_slot = -1;
    return g_eeprom_ok;
}

bool save_is_available(void) {
    return g_eeprom_ok;
}

bool save_load(PlayerProfile *profile, ActiveJobSave *active_job) {
    if (!g_eeprom_ok) return false;

    SaveData slot_a, slot_b;
    memset(&slot_a, 0, sizeof(slot_a));
    memset(&slot_b, 0, sizeof(slot_b));

    OSMesgQueue *si_mq = platform_get_si_mq();
    osEepromLongRead(si_mq, SLOT_A_BLOCK, (u8 *)&slot_a, (int)sizeof(SaveData));
    osEepromLongRead(si_mq, SLOT_B_BLOCK, (u8 *)&slot_b, (int)sizeof(SaveData));

    bool ok_a = validate_slot(&slot_a);
    bool ok_b = validate_slot(&slot_b);

    const SaveData *best = NULL;
    if (ok_a && ok_b) {
        if (slot_a.save_seq >= slot_b.save_seq) {
            best = &slot_a;
            g_last_slot = 0;
        } else {
            best = &slot_b;
            g_last_slot = 1;
        }
    } else if (ok_a) {
        best = &slot_a;
        g_last_slot = 0;
    } else if (ok_b) {
        best = &slot_b;
        g_last_slot = 1;
    } else {
        return false;
    }

    g_last_seq = best->save_seq;

    profile->money          = best->money;
    profile->truck_id       = best->truck_id;
    profile->power_lvl      = (best->power_lvl > UPGRADE_MAX_LEVEL) ? UPGRADE_MAX_LEVEL : best->power_lvl;
    profile->capacity_lvl   = (best->capacity_lvl > UPGRADE_MAX_LEVEL) ? UPGRADE_MAX_LEVEL : best->capacity_lvl;
    profile->tank_lvl       = (best->tank_lvl > UPGRADE_MAX_LEVEL) ? UPGRADE_MAX_LEVEL : best->tank_lvl;
    profile->total_km_x10   = best->total_km_x10;
    profile->jobs_completed = best->jobs_completed;
    profile->pool_seed      = (best->pool_seed != 0u) ? best->pool_seed : 0x54525543u;

    if (active_job) {
        memset(active_job, 0, sizeof(*active_job));
        active_job->has_active_job = (best->flags & SAVE_FLAG_ACTIVE) != 0u;
        active_job->music_muted    = (best->flags & SAVE_FLAG_MUSIC_OFF) != 0u;
        active_job->job_seed       = best->job_seed;
        active_job->job_biome      = best->job_biome;
        active_job->job_cargo_tons = best->job_cargo_tons;
        active_job->job_reward     = best->job_reward;
        active_job->job_total_segs = best->job_total_segs;
        active_job->cur_seg_idx    = best->cur_seg_idx;
        active_job->cur_seg_t      = best->cur_seg_t;
        active_job->cur_lateral    = best->cur_lateral;
        active_job->cur_fuel       = best->cur_fuel;
        active_job->time_of_day    = best->time_of_day;
        active_job->camera_mode    = best->camera_mode & 1u;
    }

    return true;
}

bool save_write(const PlayerProfile *profile, const ActiveJobSave *active_job) {
    if (!g_eeprom_ok) return false;

    SaveData data;
    memset(&data, 0, sizeof(data));

    g_last_seq++;
    data.magic    = SAVE_MAGIC;
    data.version  = SAVE_VERSION;
    data.flags    = (active_job && active_job->has_active_job) ? SAVE_FLAG_ACTIVE : 0u;
    if (active_job && active_job->music_muted) {
        data.flags |= SAVE_FLAG_MUSIC_OFF;
    }
    data.save_seq = g_last_seq;

    data.money          = profile->money;
    data.truck_id       = profile->truck_id;
    data.power_lvl      = profile->power_lvl;
    data.capacity_lvl   = profile->capacity_lvl;
    data.tank_lvl       = profile->tank_lvl;
    data.total_km_x10   = profile->total_km_x10;
    data.jobs_completed = profile->jobs_completed;
    data.pool_seed      = profile->pool_seed;

    if (active_job) {
        data.job_seed       = active_job->job_seed;
        data.job_biome      = active_job->job_biome;
        data.job_cargo_tons = active_job->job_cargo_tons;
        data.job_reward     = active_job->job_reward;
        data.job_total_segs = active_job->job_total_segs;
        data.cur_seg_idx    = active_job->cur_seg_idx;
        data.cur_seg_t      = active_job->cur_seg_t;
        data.cur_lateral    = active_job->cur_lateral;
        data.cur_fuel       = active_job->cur_fuel;
        data.time_of_day    = active_job->time_of_day;
        data.camera_mode    = active_job->camera_mode & 1u;
    }

    data.crc32 = calc_crc32((const uint8_t *)&data, sizeof(SaveData) - sizeof(uint32_t));

    /* Alternate between slot A and slot B for power-loss safety */
    int next_slot = (g_last_slot == 0) ? 1 : 0;
    u8 block = (next_slot == 0) ? SLOT_A_BLOCK : SLOT_B_BLOCK;
    osEepromLongWrite(platform_get_si_mq(), block, (u8 *)&data, (int)sizeof(SaveData));
    g_last_slot = next_slot;
    return true;
}

bool save_erase(void) {
    if (!g_eeprom_ok) return false;
    u8 zeros[sizeof(SaveData)];
    memset(zeros, 0, sizeof(zeros));
    OSMesgQueue *si_mq = platform_get_si_mq();
    osEepromLongWrite(si_mq, SLOT_A_BLOCK, zeros, (int)sizeof(zeros));
    osEepromLongWrite(si_mq, SLOT_B_BLOCK, zeros, (int)sizeof(zeros));
    g_last_seq = 0;
    g_last_slot = -1;
    return true;
}
