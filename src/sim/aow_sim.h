/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOW_SIM_H
#define AOW_SIM_H

#include "fmt/aow_map_fmt.h"
#include "input/aow_input.h"
#include "rules/aow_rules.h"

#define AOW_SIM_STACK_MAX 8
#define AOW_SIM_EQUIPMENT_SLOTS 6
#define AOW_SIM_BACKPACK_SLOTS 8
#define AOW_SIM_TACTICAL_WIDTH 65
#define AOW_SIM_TACTICAL_HEIGHT 58
#define AOW_SIM_REINFORCEMENTS_MAX 6
#define AOW_SIM_COMBAT_LOG_MAX 64
#define AOW_SIM_EVENT_LOG_MAX 16
#define AOW_SIM_STORY_QUEUE_MAX 8
#define AOW_SIM_DIPLO_OFFERS_MAX 32
#define AOW_SIM_NO_ID UINT32_MAX

typedef enum {
    AOW_DIPLO_OFFER_NONE = 0, AOW_DIPLO_OFFER_PEACE, AOW_DIPLO_OFFER_ALLIANCE,
    AOW_DIPLO_OFFER_TRIBUTE_GOLD, AOW_DIPLO_OFFER_TRIBUTE_MANA,
    AOW_DIPLO_OFFER_DEMAND_GOLD, AOW_DIPLO_OFFER_DEMAND_MANA,
    AOW_DIPLO_OFFER_TRADE_CITY, AOW_DIPLO_OFFER_TRADE_SPELL,
    AOW_DIPLO_OFFER_TRADE_ITEM, AOW_DIPLO_OFFER_SURRENDER,
    AOW_DIPLO_OFFER_THREATEN, AOW_DIPLO_OFFER_DECLARE_WAR_ON,
    AOW_DIPLO_OFFER_BREAK_ALLIANCE_WITH, AOW_DIPLO_OFFER_IMPERSONATE
} aow_diplo_offer_kind_t;
typedef struct {
    uint32_t id, turn_sent;
    int32_t from_player, to_player, amount;
    aow_diplo_offer_kind_t kind;
    bool pending;
} aow_diplo_offer_t;

typedef enum { AOW_RANK_NONE, AOW_RANK_SILVER, AOW_RANK_GOLD } aow_unit_rank_t;
typedef enum {
    AOW_EQUIP_HEAD, AOW_EQUIP_TORSO, AOW_EQUIP_WEAPON, AOW_EQUIP_SHIELD,
    AOW_EQUIP_LEFT_RING, AOW_EQUIP_RIGHT_RING
} aow_equipment_slot_t;

typedef struct { int32_t x, y, level; } aow_sim_pos_t;
typedef enum {
    AOW_SIM_EV_SITE_GOLD, AOW_SIM_EV_SITE_MANA, AOW_SIM_EV_SITE_ITEM,
    AOW_SIM_EV_CITY_CAPTURED, AOW_SIM_EV_RESEARCH_DONE, AOW_SIM_EV_PROD_DONE,
    AOW_SIM_EV_MIGRATE_DONE, AOW_SIM_EV_HERO_LEVELUP, AOW_SIM_EV_REBELLION
} aow_sim_event_kind_t;
typedef struct {
    uint32_t turn;
    int32_t player;
    aow_sim_event_kind_t kind;
    int32_t x, y, level, value;
    char text[64];
} aow_sim_event_t;

typedef struct {
    uint8_t event_type;
    int32_t player;
    aow_sim_pos_t pos;
    char title[96];
    char body[512];
} aow_sim_story_popup_t;

/* Bits are LSB first. Unit abilities use ability IDs. Spellbooks use ruleset
 * spell-table indices. Shroud uses map-level order, then row-major order. */
typedef struct { uint8_t *bits; size_t bit_count; } aow_sim_bitset_t;

typedef enum {
    AOW_TC_ST_POISONED = 1u << 0, AOW_TC_ST_FROZEN = 1u << 1,
    AOW_TC_ST_PARALYZED = 1u << 2, AOW_TC_ST_PETRIFIED = 1u << 3,
    AOW_TC_ST_WEBBED = 1u << 4, AOW_TC_ST_PANICKED = 1u << 5,
    AOW_TC_ST_BLESSED = 1u << 6, AOW_TC_ST_CURSED = 1u << 7,
    AOW_TC_ST_HASTED = 1u << 8, AOW_TC_ST_SLOWED = 1u << 9,
    AOW_TC_ST_STONE_SKIN = 1u << 10, AOW_TC_ST_FIRE_HALO = 1u << 11
} aow_tactical_status_t;

typedef struct {
    uint32_t id, stack_id;
    int32_t def_index, resource_id, owner, x, y, level, facing;
    int32_t hp, max_hp, mp, max_mp, xp, morale, hero_index;
    aow_unit_rank_t rank;
    aow_unit_stats_t stats;
    aow_sim_bitset_t abilities;
    uint32_t damage_types, protections, immunities, weaknesses;
    uint64_t enchantments;
    uint8_t movement, transport_capacity, spellcasting_level;
    int32_t vision;
    bool dark_vision, true_sight;
    bool guarding, waiting, acted, moved;
    uint32_t tactical_status;
    uint8_t tactical_status_turns[12];
    bool aoo_used;
    bool is_leader;
    bool is_summoned;
    int32_t summon_upkeep;
    int32_t map_unit_index; /* Source record, or -1 for a new unit. */
} aow_sim_unit_t;

typedef struct {
    uint32_t id, transporter_id; /* AOW_SIM_NO_ID when walking independently. */
    int32_t owner, x, y, level;
    uint8_t unit_count;
    uint32_t unit_indices[AOW_SIM_STACK_MAX];
    aow_movement_modifiers_t movement_modifiers;
} aow_sim_stack_t;

typedef enum {
    AOW_HEX_OV_NONE = 0, AOW_HEX_OV_ICE, AOW_HEX_OV_BARREN,
    AOW_HEX_OV_FERTILE, AOW_HEX_OV_HOLY, AOW_HEX_OV_UNHOLY, AOW_HEX_OV_POISON
} aow_hex_overlay_t;

typedef enum {
    AOW_CITY_FOUNTAIN_OF_LIFE = 1u << 0, AOW_CITY_GOLD_RUSH = 1u << 1,
    AOW_CITY_ANTI_MAGIC_SHELL = 1u << 2, AOW_CITY_WARMONGER = 1u << 3,
    AOW_CITY_CITY_SPY = 1u << 4, AOW_CITY_WALL_OF_FIRE = 1u << 5,
    AOW_CITY_WALL_OF_THORNS = 1u << 6, AOW_CITY_ENCHANTED_ROADS = 1u << 7
} aow_city_enchantment_t;

typedef struct { uint8_t x, y, flags, max_hp; int16_t hp; } aow_city_wall_cell_t;

typedef struct {
    size_t structure_index;
    aow_structure_kind_t kind;
    char *name;
    int32_t x, y, level, owner, race_id, city_size;
    int32_t population, crops, gold_bonus, mana_bonus;
    aow_wall_type_t walls;
    int32_t wall_hp;
    aow_city_action_t action;
    int32_t production_unit_id, production_cost_remaining, production_turns;
    int32_t *production_queue;
    size_t production_queue_count;
    int32_t migration_target_race, migration_turns;
    aow_civil_status_t civil_status;
    int32_t morale;
    bool anarchy, razed, explored;
    uint64_t enchantments;
    uint32_t named_enchantments; /* AOW_CITY_CITY_SPY..AOW_CITY_ENCHANTED_ROADS; legacy flags remain in enchantments. */
    aow_sim_bitset_t active_spells;
    bool has_link;
    int32_t dst_x, dst_y, dst_level;
    aow_city_wall_cell_t *wall_cells;
    size_t wall_cell_count;
    size_t wall_cell_cap;
    int32_t spy_owner; /* Owner of City Spy enchantment (-1 if none). */
} aow_sim_city_t;

typedef struct {
    int32_t id, race_id;
    char *name;
    aow_alignment_t alignment;
    bool is_ai, is_independent, alive, defeated, turn_ended;
    uint8_t ai_difficulty, research_percent;
    int32_t gold, base_gold_income, mana, power_income, gold_income, mana_income;
    int32_t researching_spell_id, research_remaining, research_pool;
    aow_sim_bitset_t unlocked_spells;
    aow_sim_bitset_t active_global_spells;
    int32_t casting_points, casting_limit;
    uint64_t enchantments; /* Deprecated legacy field (unused by sim; active global spells live in active_global_spells). */
    aow_diplomacy_t diplomacy[AOW_MAP_DIPLOMACY_SLOTS]; /* Indexed by player ID. */
    uint32_t truce_until_turn[AOW_MAP_DIPLOMACY_SLOTS];
    uint32_t leader_unit_id;
    bool leader_alive;
    aow_sim_bitset_t shroud; /* A set bit means the hex is still unexplored. */
    uint32_t *fog; /* Number of live vision sources currently revealing each hex. */
} aow_sim_player_t;

typedef struct {
    uint32_t unit_id;
    int32_t xp, level, skill_points, initial_offset;
    int32_t equipment[AOW_SIM_EQUIPMENT_SLOTS], backpack[AOW_SIM_BACKPACK_SLOTS];
    uint8_t spell_spheres[8], sphere_count;
    int32_t casting_points;
} aow_sim_hero_t;

typedef enum {
    AOW_COMBAT_IDLE, AOW_COMBAT_ONGOING, AOW_COMBAT_ATTACKER_WON,
    AOW_COMBAT_DEFENDER_WON, AOW_COMBAT_DRAW, AOW_COMBAT_FLED
} aow_combat_result_t;

typedef struct {
    uint32_t stack_id;
    uint8_t unit_count;
    uint32_t unit_ids[AOW_SIM_STACK_MAX];
    aow_sim_pos_t positions[AOW_SIM_STACK_MAX];
} aow_tactical_stack_t;

typedef struct {
    uint32_t round, actor_id, target_id;
    int32_t value;
    uint32_t event;
} aow_combat_log_entry_t;

typedef enum {
    AOW_TC_OBS_NONE = 0, AOW_TC_OBS_WALL = 1, AOW_TC_OBS_GATE = 2,
    AOW_TC_OBS_IMPASSABLE = 4, AOW_TC_OBS_WATER = 8
} aow_tactical_obstacle_t;

typedef struct {
    bool active, has_map;
    uint64_t combat_id;
    aow_map_t map;
    uint8_t terrain[AOW_SIM_TACTICAL_HEIGHT][AOW_SIM_TACTICAL_WIDTH];
    uint8_t obstacle[AOW_SIM_TACTICAL_HEIGHT][AOW_SIM_TACTICAL_WIDTH];
    int16_t wall_hp_grid[AOW_SIM_TACTICAL_HEIGHT][AOW_SIM_TACTICAL_WIDTH];
    uint8_t wall_max_hp_grid[AOW_SIM_TACTICAL_HEIGHT][AOW_SIM_TACTICAL_WIDTH];
    int32_t attacker_player, defender_player;
    aow_tactical_stack_t attacker, defender;
    aow_tactical_stack_t attacker_reinforcements[AOW_SIM_REINFORCEMENTS_MAX];
    aow_tactical_stack_t defender_reinforcements[AOW_SIM_REINFORCEMENTS_MAX];
    uint8_t attacker_reinforcement_count, defender_reinforcement_count;
    uint32_t round, active_side, active_unit_index;
    aow_wall_type_t wall_type;
    int32_t wall_hp, wall_max_hp;
    bool wall_breached;
    aow_combat_result_t result;
    aow_combat_log_entry_t log[AOW_SIM_COMBAT_LOG_MAX];
    size_t log_count;
    uint64_t state_hash;
} aow_tactical_battle_t;

extern const aow_hex_t aow_sim_def_pos[6][AOW_SIM_STACK_MAX];

typedef enum {
    AOW_NGPLUS_ETERNAL_NIGHT = 1u << 0, AOW_NGPLUS_ELEMENTAL_SURGE = 1u << 1,
    AOW_NGPLUS_CORRUPTED_DOMAINS = 1u << 2, AOW_NGPLUS_HOSTILE_MAGIC_NODES = 1u << 3
} aow_ngplus_modifier_t;

typedef struct {
    bool has_leader;
    aow_sim_hero_t leader;
    aow_sim_hero_t *veterans;
    size_t veteran_count;
    aow_sim_bitset_t unlocked_spells;
    int32_t *legendary_artifacts;
    size_t artifact_count;
    uint32_t realm_tier, modifiers;
} aow_ngplus_carryover_t;

typedef struct {
    bool active;
    aow_campaign_t campaign;
    char *filename;
    int32_t transfer_points, transfer_points_spent;
    uint32_t *selected_heroes;
    size_t selected_hero_count;
    int32_t *selected_items;
    size_t selected_item_count;
} aow_campaign_session_t;

typedef struct {
    aow_map_t map;
    const aow_ruleset_t *rules; /* Borrowed and immutable for the session. */
    aow_rng_t rng;
    aow_bugfix_flags_t bugfixes;
    uint32_t turn;
    int32_t active_player;
    bool simultaneous_turns, game_over;
    int32_t winner_player;
    uint64_t sim_tick, next_combat_id;
    char *autosave_dir; /* Owned copy, NULL disables boundary autosaves. */
    uint8_t autosave_slot;
    aow_sim_stack_t *stacks;
    size_t stack_count;
    aow_sim_unit_t *units;
    size_t unit_count;
    aow_sim_city_t *cities; /* Includes non-city structures. */
    size_t city_count;
    aow_sim_player_t *players;
    size_t player_count;
    aow_sim_hero_t *heroes;
    size_t hero_count;
    size_t hex_count;
    uint8_t *hex_overlays;
    int32_t *hex_overlay_owner;
    int32_t *hex_overlay_spell;
    aow_tactical_battle_t battle;
    aow_ngplus_carryover_t ngplus;
    aow_campaign_session_t campaign;
    aow_diplo_offer_t diplo_offers[AOW_SIM_DIPLO_OFFERS_MAX];
    uint32_t diplo_offer_count, next_offer_id;
    /* Observational UI ring buffer, excluded from gameplay hash/snapshot. */
    aow_sim_event_t events[AOW_SIM_EVENT_LOG_MAX];
    size_t event_count;
    aow_sim_bitset_t event_fired;
    aow_sim_story_popup_t story_queue[AOW_SIM_STORY_QUEUE_MAX];
    uint8_t story_head, story_count;
    char pending_event_song[128];
    char pending_event_sample[128];
    /* Transient wandering hero offer, excluded from v5 wire snapshot/hash. */
    struct {
        bool active;
        int32_t target_player;
        int32_t cost_gold;
        int32_t race_id;
        aow_sim_pos_t spawn_pos;
        char name[48];
    } hero_offer;
    /* Derived from immutable s->rules at init/snapshot import (excluded from wire snapshot/hash). */
    uint8_t ability_move_caps[256];
    const aow_ruleset_t *ability_move_rules;
    size_t ability_move_count;
    bool ability_move_ready;
} aow_sim_t;

typedef enum {
    AOW_CMD_MOVE_STACK, AOW_CMD_SPLIT_STACK, AOW_CMD_MERGE_STACK, AOW_CMD_GUARD,
    AOW_CMD_WAIT, AOW_CMD_ENTER_CAVE, AOW_CMD_CITY_SET_PRODUCTION, AOW_CMD_CITY_UPGRADE,
    AOW_CMD_CITY_MIGRATE, AOW_CMD_CITY_RAZE, AOW_CMD_CITY_PILLAGE, AOW_CMD_CAST_STRATEGIC_SPELL,
    AOW_CMD_SET_RESEARCH, AOW_CMD_DIPLO_SET_STATE, AOW_CMD_HERO_UPGRADE_STAT,
    AOW_CMD_HERO_EQUIP_ITEM, AOW_CMD_TACTICAL_MOVE, AOW_CMD_TACTICAL_ATTACK,
    AOW_CMD_TACTICAL_DEFEND, AOW_CMD_TACTICAL_WAIT, AOW_CMD_TACTICAL_CAST,
    AOW_CMD_TACTICAL_RETREAT, AOW_CMD_TACTICAL_AUTO_RESOLVE, AOW_CMD_END_TURN,
    AOW_CMD_DIPLO_OFFER, AOW_CMD_DIPLO_RESPOND,
    AOW_CMD_EMBARK, AOW_CMD_DISEMBARK,
    AOW_CMD_CITY_SET_ACTION, AOW_CMD_PARLEY_CITY, AOW_CMD_SITE_ACTION,
    AOW_CMD_HERO_BUY_ABILITY, AOW_CMD_RESPOND_HERO_OFFER,
    AOW_CMD_TACTICAL_ABILITY, AOW_CMD_HERO_USE_ITEM, AOW_CMD_BRIBE_ARMY
} aow_sim_cmd_kind_t;

typedef struct {
    uint64_t tick, sequence, combat_id;
    aow_sim_cmd_kind_t kind;
    int32_t player;
    uint32_t actor_id, target_id;
    aow_sim_pos_t destination;
    int32_t value, argument;
    uint8_t unit_mask; /* Source stack slots selected for split. */
} aow_sim_cmd_t;

/* Init, import, and export replace zero-initialized or owned destinations
 * on success. Failed operations leave destinations untouched. */
bool aow_sim_init_from_map(aow_sim_t *sim, const aow_map_t *map,
                           const aow_ruleset_t *rules, uint64_t seed, bool vanilla_rules);
void aow_sim_free(aow_sim_t *sim);
void aow_sim_update_vision(aow_sim_t *sim);
uint64_t aow_sim_hash_fnv64(const aow_sim_t *sim);
void aow_sim_hash_sha256(const aow_sim_t *sim, uint8_t out[32]);
/* Snapshot bytes are released with aow_free. Autosave settings are restored
 * from snapshots but are excluded from the gameplay digests. */
/* Internal exact-version wire snapshot (AOWSIM01 v8) for PBEM/network sync and determinism tests;
 * accepts v1, v4, v5, v6, v7, and v8 (persistent disk saves use aow_sim_export_save/import_save). */
bool aow_sim_snapshot_export(const aow_sim_t *sim, uint8_t **out, size_t *size);
bool aow_sim_snapshot_import(aow_sim_t *sim, const void *data, size_t size,
                             const aow_ruleset_t *rules);
/* Clean-room .sav files embed the full AOWSIM01 v8 snapshot, falling back
 * to map state for legacy .asg saves. */
bool aow_sim_export_save(const aow_sim_t *sim, aow_save_t *save);
bool aow_sim_import_save(aow_sim_t *sim, const aow_save_t *save,
                         const aow_ruleset_t *rules, bool vanilla_rules);
/* Call after a turn boundary, combat entry, or scenario transition commits. */
bool aow_sim_trigger_autosave(aow_sim_t *sim);

typedef struct {
    aow_sim_pos_t *steps; /* aow_free-owned, excludes origin, includes destination. */
    size_t count;
    uint64_t total_cost;
} aow_sim_path_t;

bool aow_sim_find_path(const aow_sim_t *sim, const aow_sim_stack_t *stack,
                       aow_sim_pos_t goal, aow_sim_path_t *out);
uint8_t aow_sim_stack_move_cost(const aow_sim_t *sim, const aow_sim_stack_t *stack,
                                aow_sim_pos_t from, aow_sim_pos_t to);
uint8_t aow_sim_stack_capabilities(const aow_sim_t *sim, const aow_sim_stack_t *stack);
aow_gate_result_t aow_sim_gate_step_guard(const aow_sim_t *sim,
    aow_turn_progress_t before, aow_turn_progress_t after, bool legal, bool replanned);

void aow_sim_push_event(aow_sim_t *sim, int32_t player, aow_sim_event_kind_t kind,
                        aow_sim_pos_t pos, int32_t value, const char *text);
bool aow_sim_pop_story_popup(aow_sim_t *sim, aow_sim_story_popup_t *out);
bool aow_sim_take_event_audio(aow_sim_t *sim, char *song_out, size_t song_cap,
                              char *sample_out, size_t sample_cap);
void aow_sim_check_hex_events(aow_sim_t *sim, int32_t player_id, aow_sim_pos_t pos);
void aow_sim_check_turn_events(aow_sim_t *sim);
bool aow_sim_unit_has_tunneling(const aow_sim_t *sim, const aow_sim_unit_t *u);
uint8_t aow_sim_unit_effective_movement(const aow_sim_t *s, const aow_sim_unit_t *u);
void aow_sim_sync_rules_cache(aow_sim_t *s);
bool aow_sim_unit_is_concealed(const aow_sim_t *sim, const aow_sim_unit_t *u, int32_t viewer_player);
int32_t aow_sim_unit_gold_upkeep(const aow_sim_t *s, const aow_sim_unit_t *u);
int32_t aow_sim_player_gold_upkeep(const aow_sim_t *s, const aow_sim_player_t *p);
int32_t aow_sim_player_mana_upkeep(const aow_sim_t *s, const aow_sim_player_t *p);
bool aow_sim_global_spell_active(const aow_sim_t *s, const char *name);
bool aow_sim_player_has_named_spell(const aow_sim_t *s, const aow_sim_player_t *p, const char *name);
const char *aow_sim_alignment_attitude(aow_alignment_t a, aow_alignment_t b);
void aow_sim_unit_effective_elemental_flags(const aow_sim_t *s, const aow_sim_unit_t *u,
    uint32_t *out_damage_types, uint32_t *out_immunities,
    uint32_t *out_protections, uint32_t *out_weaknesses);
bool aow_sim_unit_is_undead(const aow_sim_t *s, const aow_sim_unit_t *u);
bool aow_sim_unit_is_machine(const aow_sim_t *s, const aow_sim_unit_t *u);
uint32_t aow_sim_spell_damage_type(const aow_spell_def_t *spell);
aow_combatant_t aow_sim_build_combatant(const aow_sim_t *s, const aow_sim_unit_t *u,
                                       bool defending, bool has_charge);
uint32_t aow_sim_breath_damage_types(const aow_sim_t *s, const aow_sim_unit_t *a, uint32_t fallback);
uint32_t aow_sim_ranged_damage_types(const aow_sim_t *s, const aow_sim_unit_t *a,
                                     uint64_t distance, uint32_t fallback);

typedef struct {
    bool valid;
    bool can_attack;
    bool is_ranged;
    bool is_immune;
    bool is_protected;
    bool is_weak;
    int32_t attack;
    int32_t defense;
    int32_t damage;
    int32_t hit_pct;
    int32_t min_damage;
    int32_t max_damage;
    uint32_t damage_types;
} aow_sim_combat_preview_t;

bool aow_sim_unit_can_ranged_attack(const aow_sim_t *s, const aow_sim_unit_t *u, uint64_t distance);
aow_sim_combat_preview_t aow_sim_combat_preview(const aow_sim_t *s, uint32_t actor_id, uint32_t target_id);

/* Entry points for later turn, combat, and campaign execution. */
uint64_t aow_sim_city_spell_bit(const char *name);
bool aow_sim_city_has_spell(const aow_sim_city_t *c, const aow_spell_def_t *d, size_t spell_ix);
bool aow_sim_player_has_global_spell(const aow_sim_player_t *p,
                                     const aow_spell_def_t *d, size_t spell_ix);
bool aow_sim_spell_is_instant_world(const aow_spell_def_t *d);
bool aow_sim_exec_cmd(aow_sim_t *sim, const aow_sim_cmd_t *cmd);
bool aow_sim_end_turn(aow_sim_t *sim, int32_t player);
bool aow_sim_end_round(aow_sim_t *sim);
bool aow_sim_combat_begin(aow_sim_t *sim, uint32_t attacker_stack, uint32_t defender_stack,
                          const aow_map_t *tactical_map);
bool aow_sim_combat_apply_arena(aow_sim_t *sim, const aow_map_t *map);
/* Returns a route independent of current MP. The caller owns out->steps. */
bool aow_sim_combat_find_path(const aow_sim_t *sim, uint32_t unit_id,
                              aow_sim_pos_t goal, aow_sim_path_t *out);
bool aow_sim_combat_step(aow_sim_t *sim, const aow_sim_cmd_t *cmd);
bool aow_sim_combat_auto_resolve(aow_sim_t *sim);
bool aow_sim_combat_end(aow_sim_t *sim, aow_combat_result_t result);
uint64_t aow_sim_combat_hash(const aow_tactical_battle_t *battle);
bool aow_campaign_session_init(aow_campaign_session_t *session, const aow_campaign_t *campaign);
bool aow_campaign_session_finish_scenario(aow_sim_t *sim, bool victory, int32_t branch_node_id);
int32_t aow_campaign_hero_transfer_cost(const aow_sim_hero_t *hero);
int32_t aow_campaign_item_transfer_cost(const aow_item_def_t *item);
bool aow_campaign_transfer_select_hero(aow_campaign_session_t *session, uint32_t unit_id);
bool aow_campaign_transfer_deselect_hero(aow_campaign_session_t *session, uint32_t unit_id);
bool aow_campaign_transfer_select_item(aow_campaign_session_t *session, int32_t item_id);
bool aow_campaign_transfer_deselect_item(aow_campaign_session_t *session, int32_t item_id);
bool aow_ngplus_start_next_realm(aow_sim_t *sim, const aow_map_t *map);
bool aow_sim_run_script(aow_sim_t *sim, aow_input_ctx_t *input, aow_input_script_t *script);
bool aow_sim_run_replay(aow_sim_t *sim, aow_input_ctx_t *input, aow_replay_t *replay);

#endif
