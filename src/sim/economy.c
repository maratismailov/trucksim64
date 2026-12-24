#include "economy.h"
#include "../world/prng.h"
#include "../world/road.h"
#include <stdio.h>
#include <string.h>

// Extensible truck catalog (MVP has 1 Nordic cab-over tractor; easy to add more models later)
static const TruckSpec g_trucks[] = {
    {
        .name               = "Nordic 420",
        .base_max_speed_mps = 21.8f,  // ~78 km/h at lvl 0 -> ~105 km/h at lvl 4
        .base_engine_force  = 3.4f,
        .base_fuel_capacity = 120.0f, // 120L -> 480L
        .base_capacity_tons = 10.0f,
    },
};

static const int g_upgrade_costs[UPGRADE_MAX_LEVEL] = {
    450, 950, 1800, 3200
};

static const int g_capacity_tiers[UPGRADE_MAX_LEVEL + 1] = {
    10, 16, 24, 32, 42
};

static const float g_tank_tiers[UPGRADE_MAX_LEVEL + 1] = {
    120.0f, 190.0f, 270.0f, 370.0f, 480.0f
};

static const char *g_cargo_names[] = {
    "Timber", "Machinery", "Foodstuff", "Paper", "Steel", "Tools", "Glass", "Parts"
};

static const char *g_dest_names[] = {
    "Northbay", "Pineford", "Frostvik", "Oakhaven", "Bergen", "Kirovsk", "Valdres", "Solvik"
};

void economy_init_profile(PlayerProfile *p) {
    memset(p, 0, sizeof(*p));
    p->money = 350;
    p->truck_id = 0;
    p->power_lvl = 0;
    p->capacity_lvl = 0;
    p->tank_lvl = 0;
    p->total_km_x10 = 0;
    p->jobs_completed = 0;
    p->pool_seed = 0x54525543u; // 'TRUC'
}

const TruckSpec *economy_get_truck_spec(uint8_t truck_id) {
    if (truck_id >= (uint8_t)(sizeof(g_trucks) / sizeof(g_trucks[0]))) {
        truck_id = 0;
    }
    return &g_trucks[truck_id];
}

float economy_max_speed_mps(const PlayerProfile *p) {
    const TruckSpec *spec = economy_get_truck_spec(p->truck_id);
    uint8_t lvl = (p->power_lvl > UPGRADE_MAX_LEVEL) ? UPGRADE_MAX_LEVEL : p->power_lvl;
    // ~78.5 km/h (lvl 0) up to ~106 km/h (lvl 4)
    return spec->base_max_speed_mps + (float)lvl * 1.90f;
}

float economy_engine_force(const PlayerProfile *p) {
    const TruckSpec *spec = economy_get_truck_spec(p->truck_id);
    uint8_t lvl = (p->power_lvl > UPGRADE_MAX_LEVEL) ? UPGRADE_MAX_LEVEL : p->power_lvl;
    return spec->base_engine_force * (1.0f + 0.28f * (float)lvl);
}

float economy_fuel_capacity(const PlayerProfile *p) {
    uint8_t lvl = (p->tank_lvl > UPGRADE_MAX_LEVEL) ? UPGRADE_MAX_LEVEL : p->tank_lvl;
    return g_tank_tiers[lvl];
}

int economy_max_cargo_tons(const PlayerProfile *p) {
    uint8_t lvl = (p->capacity_lvl > UPGRADE_MAX_LEVEL) ? UPGRADE_MAX_LEVEL : p->capacity_lvl;
    return g_capacity_tiers[lvl];
}

int economy_upgrade_cost(uint8_t current_lvl) {
    if (current_lvl >= UPGRADE_MAX_LEVEL) return 0;
    return g_upgrade_costs[current_lvl];
}

bool economy_buy_power(PlayerProfile *p) {
    int cost = economy_upgrade_cost(p->power_lvl);
    if (cost <= 0 || p->money < cost) return false;
    p->money -= cost;
    p->power_lvl++;
    return true;
}

bool economy_buy_capacity(PlayerProfile *p) {
    int cost = economy_upgrade_cost(p->capacity_lvl);
    if (cost <= 0 || p->money < cost) return false;
    p->money -= cost;
    p->capacity_lvl++;
    return true;
}

bool economy_buy_tank(PlayerProfile *p) {
    int cost = economy_upgrade_cost(p->tank_lvl);
    if (cost <= 0 || p->money < cost) return false;
    p->money -= cost;
    p->tank_lvl++;
    return true;
}

void economy_generate_contracts(const PlayerProfile *p, Contract out_list[CONTRACT_POOL_SIZE]) {
    // 3 contract tiers:
    //   0: Short haul  (~5-7 min,  420..520 segs = 8.4..10.4 km)
    //   1: Medium haul (~12-15 min, 950..1150 segs = 19..23 km)
    //   2: Long haul   (~22-28 min, 1750..2150 segs = 35..43 km)
    static const uint32_t seg_min[3] = { 420u,  950u, 1750u };
    static const uint32_t seg_var[3] = { 100u,  200u,  400u };

    for (int i = 0; i < CONTRACT_POOL_SIZE; i++) {
        Contract *c = &out_list[i];
        uint32_t h = hash_2d(p->pool_seed, (uint32_t)(i + 1) * 37u);
        c->seed = hash_u32(h ^ 0x4A0B1234u);
        c->biome = BIOME_NORTHERN_PINE;
        c->total_segs = seg_min[i] + (h % seg_var[i]);

        // Slot 0 & 1 are always doable with current capacity_lvl;
        // Slot 2 can offer a tempting +1 tier heavier haul to motivate capacity upgrades
        uint8_t max_tier = p->capacity_lvl;
        uint8_t req_lvl = max_tier;
        if (i == 0 && max_tier > 0 && (h & 1u)) {
            req_lvl = max_tier - 1;
        } else if (i == 2 && max_tier < UPGRADE_MAX_LEVEL && ((h >> 4) % 3u == 0u)) {
            req_lvl = max_tier + 1;
        }
        c->req_capacity_lvl = req_lvl;

        int tier_max_t = g_capacity_tiers[req_lvl];
        int tier_min_t = (req_lvl == 0) ? 6 : (g_capacity_tiers[req_lvl - 1] + 2);
        c->cargo_tons = (uint8_t)(tier_min_t + ((h >> 8) % (uint32_t)(tier_max_t - tier_min_t + 1)));

        // Payout scales with distance and cargo tonnage
        float km = (float)c->total_segs * ROAD_SEG_LEN * 0.001f;
        float base_pay = km * (24.0f + (float)c->cargo_tons * 1.85f);
        if (i == 2) base_pay *= 1.15f; // Long haul bonus
        int pay = ((int)(base_pay / 10.0f)) * 10;
        if (pay < 200) pay = 200;
        c->reward = (uint16_t)pay;

        const char *cargo = g_cargo_names[(h >> 16) % (sizeof(g_cargo_names) / sizeof(g_cargo_names[0]))];
        const char *dest  = g_dest_names[(h >> 22) % (sizeof(g_dest_names) / sizeof(g_dest_names[0]))];
        snprintf(c->title, sizeof(c->title), "%s -> %s", cargo, dest);
    }
}
