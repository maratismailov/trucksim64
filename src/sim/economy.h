#ifndef TRUCKSIM_ECONOMY_H
#define TRUCKSIM_ECONOMY_H

#include <stdint.h>
#include <stdbool.h>
#include "../world/biome.h"

#define UPGRADE_MAX_LEVEL   4   // Levels 0..4 (5 tiers total)
#define CONTRACT_POOL_SIZE  3   // 3 generated contracts in garage (Short, Medium, Long)

#define FUEL_PRICE_PER_LITER  2 // $2 per liter
#define ROADSIDE_ASSIST_COST 150

typedef struct {
    const char *name;
    float base_max_speed_mps;   // Base highway cruising speed (m/s)
    float base_engine_force;    // Base acceleration / hill torque
    float base_fuel_capacity;   // Base tank size (liters)
    float base_capacity_tons;   // Base max cargo weight (tons)
} TruckSpec;

typedef struct {
    uint32_t seed;
    BiomeId  biome;
    uint32_t total_segs;        // Length in 20m road segments (supports multi-hour hauls)
    uint8_t  cargo_tons;        // Cargo weight in tons
    uint16_t reward;            // Payout in $
    uint8_t  req_capacity_lvl;  // Minimum capacity_lvl required
    char     title[32];         // e.g. "Timber -> Northbay"
} Contract;

typedef struct {
    int32_t  money;
    uint8_t  truck_id;
    uint8_t  power_lvl;         // 0..4
    uint8_t  capacity_lvl;      // 0..4
    uint8_t  tank_lvl;          // 0..4
    uint32_t total_km_x10;
    uint32_t jobs_completed;
    uint32_t pool_seed;
} PlayerProfile;

void economy_init_profile(PlayerProfile *p);

const TruckSpec *economy_get_truck_spec(uint8_t truck_id);

// Effective stats taking upgrades into account
float economy_max_speed_mps(const PlayerProfile *p);
float economy_engine_force(const PlayerProfile *p);
float economy_fuel_capacity(const PlayerProfile *p);
int   economy_max_cargo_tons(const PlayerProfile *p);

// Upgrade prices (0 if already max level)
int   economy_upgrade_cost(uint8_t current_lvl);
bool  economy_buy_power(PlayerProfile *p);
bool  economy_buy_capacity(PlayerProfile *p);
bool  economy_buy_tank(PlayerProfile *p);

// Deterministically builds 3 contracts (Short ~6m, Medium ~14m, Long ~25m) from pool_seed
void  economy_generate_contracts(const PlayerProfile *p, Contract out_list[CONTRACT_POOL_SIZE]);

#endif // TRUCKSIM_ECONOMY_H
