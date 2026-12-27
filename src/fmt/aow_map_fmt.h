/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOW_MAP_FMT_H
#define AOW_MAP_FMT_H

#include "fmt/aow_fmt.h"

#define AOW_MAP_MAX_LEVELS 3
#define AOW_MAP_DIPLOMACY_SLOTS 12
#define AOW_CAM_MAX_NODES 64
#define AOW_CAM_MAX_BRANCHES 3
#define AOW_SAVE_AUTOSAVE_SLOTS 5
#define AOW_MAP_CLASS_STRATEGIC (0x00020011u)
#define AOW_MAP_CLASS_TACTICAL (0x00220100u)
#define AOW_CAM_CLASS_CAMPAIGN (0x00225000u)
#define AOW_CAM_CLASS_SCENARIO (0x00225001u)

typedef enum {
    AOW_MAP_SURFACE, AOW_MAP_UNDERGROUND, AOW_MAP_DEEP_CAVES
} aow_map_layer_t;
typedef enum {
    AOW_WALL_NONE, AOW_WALL_WOOD, AOW_WALL_STONE, AOW_WALL_UNKNOWN
} aow_wall_type_t;
typedef enum {
    AOW_DIPLOMACY_PEACE, AOW_DIPLOMACY_WAR, AOW_DIPLOMACY_ALLIANCE, AOW_DIPLOMACY_UNKNOWN
} aow_diplomacy_t;
typedef enum {
    AOW_VICTORY_NONE, AOW_VICTORY_CAPTURE_LOCATIONS, AOW_VICTORY_GOLD, AOW_VICTORY_MANA
} aow_victory_cond_t;
typedef enum {
    AOW_CAM_EASY, AOW_CAM_NORMAL, AOW_CAM_HARD
} aow_campaign_difficulty_t;
typedef enum {
    AOW_STRUCTURE_OTHER, AOW_STRUCTURE_CITY, AOW_STRUCTURE_CAVE, AOW_STRUCTURE_TELEPORT,
    AOW_STRUCTURE_PRODUCTION, AOW_STRUCTURE_EXPLORATION, AOW_STRUCTURE_ITEM_SITE,
    AOW_STRUCTURE_DUNGEON, AOW_STRUCTURE_SIGN, AOW_STRUCTURE_ITEM
} aow_structure_kind_t;
typedef enum {
    AOW_EVENT_OTHER, AOW_EVENT_FLAG_MESSAGE, AOW_EVENT_TUTORIAL, AOW_EVENT_SONG,
    AOW_EVENT_SAMPLE, AOW_EVENT_MESSAGE, AOW_EVENT_SIGN
} aow_map_event_type_t;

typedef struct {
    int32_t terrain_id;
    uint32_t terrain_class_id;
    int32_t overlay_id;
    uint32_t overlay_class_id;
    int32_t road_id;
    uint8_t road_mask, river_mask;
    int8_t elevation;
    uint16_t flags;
    int32_t owner_id, structure_index; /* -1 when absent */
    uint16_t visibility_mask;
    uint32_t stack_count;
} aow_map_hex_t;

typedef struct {
    uint8_t layer_index;
    uint32_t class_id;
    uint8_t width, height;
    aow_map_hex_t *hexes;
    bool is_dark;
} aow_map_level_t;

typedef struct {
    uint32_t class_id;
    aow_structure_kind_t kind;
    int32_t resource_id, structure_id;
    char *name;
    uint8_t x, y, level, anchor_x, anchor_y, owner_player, race_id, city_size;
    int32_t population, gold_bonus, mana_bonus;
    aow_wall_type_t walls;
    uint8_t state_flags, defenders_mode;
    int32_t production_item_id;
    uint8_t production_status;
    uint32_t upgrades;
    bool has_link;
    uint8_t dst_x, dst_y, dst_level, cave_entrance_type;
} aow_map_structure_t;

typedef struct {
    uint32_t class_id;
    int32_t resource_id, unique_id;
    char *name, *nickname;
    uint8_t x, y, level, facing, owner_player, race_id;
    bool is_hero, is_leader;
    int32_t hp, mp, xp, level_num, morale;
    int32_t attack_bonus, defense_bonus, damage_bonus, hp_bonus, mp_bonus, resistance_bonus;
    int32_t face_index, library_hero_id;
    uint8_t spell_spheres[8], sphere_count, spellcasting_level;
    uint32_t ability_count, item_count, stack_id;
    uint8_t dst_x, dst_y, dst_level;
} aow_map_unit_t;

typedef struct {
    uint8_t player_id;
    char *name;
    uint8_t race_id, player_type, status, alignment;
    uint32_t team_flags;
    int32_t gold, base_gold_income, mana, research_points, researching_spell_id, casting_limit;
    uint8_t research_percent;
    bool is_ai;
    uint8_t ai_difficulty;
    bool is_independent;
    int32_t leader_unit_idx;
    uint8_t camera_x, camera_y, camera_level;
    aow_diplomacy_t diplomacy[AOW_MAP_DIPLOMACY_SLOTS];
} aow_map_player_t;

typedef struct {
    int32_t event_id;
    uint32_t class_id;
    aow_map_event_type_t type;
    uint8_t trigger_mode, x, y, level, target_player;
    char *title, *payload;
} aow_map_event_t;

typedef struct {
    char *title, *description, *notes, *author, *hss_ref;
    uint32_t version, map_class_id;
    bool is_tactical, is_editor_save;
    uint8_t map_width, map_height, level_count, viewed_layer;
    int32_t camera_x, camera_y, camera_z;
    uint8_t active_player;
    uint32_t day_turn, rng_seed;
    aow_victory_cond_t victory_condition;
    int32_t victory_value, victory_gold, victory_mana;
    uint8_t independent_ai_mode, game_type, play_mode, tactical_combat_mode, turn_order_mode;
    int32_t transfer_points, transfer_gold_limit, transfer_mana_limit, max_hero_level;
    aow_map_level_t levels[AOW_MAP_MAX_LEVELS];
    aow_map_player_t *players;
    size_t player_count;
    aow_map_structure_t *structures;
    size_t structure_count;
    aow_map_unit_t *units;
    size_t unit_count;
    aow_map_event_t *events;
    size_t event_count;
    uint64_t canonical_hash;
} aow_map_t;

typedef struct {
    int32_t node_id;
    char *scenario_filename, *music_filename, *editor_id, *title, *rival_status;
    int32_t map_x, map_y;
    uint8_t act_stage;
    int32_t branch_targets[AOW_CAM_MAX_BRANCHES];
    size_t branch_count;
    int32_t next_on_victory, next_on_defeat;
    bool has_scenario, is_victory_ending, is_defeat_ending;
} aow_campaign_node_t;

typedef struct {
    char *title, *description;
    int32_t faction_index, starting_node_id, current_node_id;
    aow_campaign_difficulty_t difficulty;
    uint8_t mode_flag;
    bool is_finished;
    int32_t transfer_points, transfer_gold, transfer_mana;
    int32_t *visited_node_ids;
    size_t visited_count;
    uint8_t *scenario_outcomes;
    size_t outcome_count;
    bool has_embedded_save;
    uint8_t *embedded_save_data;
    size_t embedded_save_size;
    aow_campaign_node_t nodes[AOW_CAM_MAX_NODES];
    size_t node_count;
} aow_campaign_t;

#define AOW_SAVE_MAX_SIM_SNAPSHOT_BYTES (64u * 1024u * 1024u)

typedef struct {
    uint32_t format_version;
    bool is_cleanroom_ext;
    char *save_name;
    uint32_t turn_number;
    uint8_t active_player;
    uint64_t rng_state, sim_tick;
    bool has_campaign_state;
    char *campaign_filename;
    int32_t campaign_node_id, campaign_transfer_points;
    aow_campaign_difficulty_t campaign_difficulty;
    aow_map_t map;
    uint8_t *sim_snapshot;
    size_t sim_snapshot_size;
    uint64_t state_hash;
} aow_save_t;

/* Decoders consume one complete property. Release returned arrays with aow_free.
 * Bit data stays packed, least significant bit first. Encoders append to out. */
bool aow_pfs_decode_byte_list(const void *data, size_t size, uint8_t **out, size_t *count);
bool aow_pfs_decode_int_list(const void *data, size_t size, int32_t **out, size_t *count);
bool aow_pfs_decode_bit_list(const void *data, size_t size, uint8_t *flags,
                             uint8_t **out, size_t *bit_count);
bool aow_pfs_encode_byte_list(aow_writer_t *out, const uint8_t *values, size_t count,
                              uint8_t marker);
bool aow_pfs_encode_int_list(aow_writer_t *out, const int32_t *values, size_t count,
                             int32_t marker);

/* Load into a fresh output. Free owns all loaded arrays and strings.
 * Memory exports return aow_free-owned bytes. Root hooks use the current frame. */
const aow_map_hex_t *aow_map_hex_at(const aow_map_t *map, int x, int y, int level);
aow_map_hex_t *aow_map_hex_at_mut(aow_map_t *map, int x, int y, int level);
uint64_t aow_map_compute_hash(const aow_map_t *map);
bool aow_map_write_pfs_root(aow_pfs_writer_t *writer, const aow_map_t *map);
bool aow_map_read_pfs_root(aow_pfs_reader_t *reader, uint32_t class_id, aow_map_t *out);

void aow_map_init(aow_map_t *map);
void aow_map_free(aow_map_t *map);
bool aow_map_load_hsm_memory(const void *data, size_t size, aow_map_t *out);
bool aow_map_load_hsm(const char *path, aow_map_t *out);
bool aow_map_save_hsm_memory(const aow_map_t *map, uint8_t **out, size_t *size);
bool aow_map_save_hsm(const char *path, const aow_map_t *map);

void aow_campaign_init(aow_campaign_t *campaign);
void aow_campaign_free(aow_campaign_t *campaign);
const aow_campaign_node_t *aow_campaign_find_node(const aow_campaign_t *campaign, int32_t node_id);
bool aow_campaign_validate_graph(const aow_campaign_t *campaign);
bool aow_campaign_load_cam_memory(const void *data, size_t size, aow_campaign_t *out);
bool aow_campaign_load_cam(const char *path, aow_campaign_t *out);
bool aow_campaign_save_cam_memory(const aow_campaign_t *campaign, uint8_t **out, size_t *size);
bool aow_campaign_save_cam(const char *path, const aow_campaign_t *campaign);

void aow_save_init(aow_save_t *save);
void aow_save_free(aow_save_t *save);
uint64_t aow_save_compute_hash(const aow_save_t *save);
bool aow_save_write_rolling_autosave(const aow_save_t *save, const char *dir_path,
                                     char *out_path, size_t out_path_cap);
bool aow_save_load_sav_memory(const void *data, size_t size, aow_save_t *out);
bool aow_save_load_sav(const char *path, aow_save_t *out);
bool aow_save_save_sav_memory(const aow_save_t *save, uint8_t **out, size_t *size);
bool aow_save_save_sav(const char *path, const aow_save_t *save);

#endif
