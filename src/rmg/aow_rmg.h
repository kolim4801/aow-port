/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOW_RMG_H
#define AOW_RMG_H

#include "fmt/aow_map_fmt.h"
#include "rules/aow_rules.h"

#define AOW_RMG_MIN_SIZE 24
#define AOW_RMG_MAX_SIZE 128
#define AOW_RMG_MIN_PLAYERS 2
#define AOW_RMG_MAX_PLAYERS 12
#define AOW_RMG_NEARBY_RADIUS 4

typedef enum {
    AOW_RMG_SIZE_SMALL = 40, AOW_RMG_SIZE_MEDIUM = 64,
    AOW_RMG_SIZE_LARGE = 96, AOW_RMG_SIZE_XL = 128
} aow_rmg_size_t;

/* Configuration choices. With a ruleset, these resolve to its race resource IDs. */
typedef enum {
    AOW_RMG_RACE_RANDOM = -1,
    AOW_RMG_RACE_HUMAN, AOW_RMG_RACE_HIGH_ELF, AOW_RMG_RACE_WOOD_ELF,
    AOW_RMG_RACE_DWARF, AOW_RMG_RACE_HALFLING, AOW_RMG_RACE_GNOME,
    AOW_RMG_RACE_ORC, AOW_RMG_RACE_GOBLIN, AOW_RMG_RACE_UNDEAD,
    AOW_RMG_RACE_DARK_ELF, AOW_RMG_RACE_LIZARDMAN, AOW_RMG_RACE_ARCHON,
    AOW_RMG_RACE_FROSTLING, AOW_RMG_RACE_COUNT
} aow_rmg_race_t;

typedef enum {
    AOW_REALM_MOD_NONE = 0,
    AOW_REALM_MOD_ETERNAL_NIGHT = 1u << 0,
    AOW_REALM_MOD_ELEMENTAL_SURGE = 1u << 1,
    AOW_REALM_MOD_CORRUPTED_DOMAINS = 1u << 2,
    AOW_REALM_MOD_HOSTILE_NODES = 1u << 3
} aow_realm_modifier_t;

/* Relative weights. All zero selects defaults. */
typedef struct {
    uint32_t temperate, frozen, desert, tropical, wasteland, underground;
} aow_rmg_climate_weights_t;

typedef struct {
    uint32_t life, death, fire, water, air, earth;
} aow_rmg_element_weights_t;

typedef struct {
    uint64_t seed;
    int32_t width, height, num_layers, num_players;
    bool symmetric_mp;
    aow_rmg_climate_weights_t climate;
    int32_t player_races[AOW_RMG_MAX_PLAYERS];
    int32_t magic_node_density;
    aow_rmg_element_weights_t elements;
    int32_t neutral_site_density, hero_item_density;
    uint32_t realm_modifiers;
    int32_t realm_tier;
    bool allow_water_maps;
    int32_t water_percent;
} aow_rmg_config_t;

typedef struct {
    int32_t layer_count, width, height;
    int32_t total_hexes[AOW_MAP_MAX_LEVELS], passable_hexes[AOW_MAP_MAX_LEVELS];
    int32_t surface_underground_gateways, underground_deep_gateways;
    /* In faction array order, excluding Independent. Nearby counts use a
     * same-layer hex radius of AOW_RMG_NEARBY_RADIUS. Sites exclude mines/nodes. */
    int32_t player_start_x[AOW_RMG_MAX_PLAYERS], player_start_y[AOW_RMG_MAX_PLAYERS];
    int32_t player_start_level[AOW_RMG_MAX_PLAYERS];
    int32_t player_nearby_mines[AOW_RMG_MAX_PLAYERS], player_nearby_nodes[AOW_RMG_MAX_PLAYERS];
    int32_t player_nearby_sites[AOW_RMG_MAX_PLAYERS], player_nearest_enemy_dist[AOW_RMG_MAX_PLAYERS];
    /* Distances are geometric hex distances between same-layer starts. */
    int32_t min_start_distance, max_start_distance, max_resource_delta;
    int32_t neutral_cities, magic_nodes, gold_mines, mana_springs, dungeons;
    int32_t ancient_ruins, inns, watchtowers, item_sites;
    int32_t total_structures, total_units, neutral_guard_units;
    uint64_t canonical_hash;
} aow_rmg_stats_t;

typedef struct {
    bool ok;
    bool dimensions_valid, layers_valid, players_valid, gateways_valid;
    bool connectivity_valid, symmetric_fairness_valid, hsm_roundtrip_valid;
    int32_t reachable_players, reachable_layers, unpaired_gateways, trapped_players;
    char error_msg[256];
} aow_rmg_validate_result_t;

typedef struct {
    uint8_t perm[512];
    uint64_t seed;
} aow_rmg_noise_t;

void aow_rmg_config_defaults(aow_rmg_config_t *cfg);
void aow_rmg_config_sanitize(aow_rmg_config_t *cfg);
void aow_rmg_noise_init(aow_rmg_noise_t *noise, uint64_t seed);
int32_t aow_rmg_noise_value2d(const aow_rmg_noise_t *noise, int32_t x_q16, int32_t y_q16);
int32_t aow_rmg_noise_fbm2d(const aow_rmg_noise_t *noise, int32_t x_q16, int32_t y_q16,
                            int32_t octaves);
int32_t aow_rmg_radial_continent_mask(int32_t x, int32_t y, int32_t width, int32_t height);

/* Generate into fresh storage. Failure leaves an empty, freeable map.
 * The caller releases the result with aow_map_free. Item sites carry the
 * offered item resource ID in production_item_id when available. */
bool aow_rmg_generate(const aow_rmg_config_t *cfg, const aow_ruleset_t *rules,
                      aow_map_t *out_map, aow_rmg_stats_t *out_stats);
bool aow_rmg_validate(const aow_map_t *map, const aow_rmg_config_t *cfg,
                      bool check_hsm_roundtrip, aow_rmg_validate_result_t *out_result);
void aow_rmg_compute_stats(const aow_map_t *map, aow_rmg_stats_t *out_stats);

#endif
