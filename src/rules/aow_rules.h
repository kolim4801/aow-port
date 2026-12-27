/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOW_RULES_H
#define AOW_RULES_H

#include "fmt/aow_fmt.h"
#include "vfs/aow_vfs.h"

typedef struct {
    bool fix_mapviewer_showscene_crash;
    bool fix_ai_blocked_gate_freeze;
    bool fix_simturn_combat_spell_desync;
    bool vanilla_rules;
} aow_bugfix_flags_t;

aow_bugfix_flags_t aow_bugfix_flags_defaults(bool vanilla_rules);

typedef struct { int32_t x, y, width, height; } aow_scene_rect_t;
/* Live references and safe rectangle arithmetic are required in both modes.
 * Vanilla mode returns the requested rectangle without viewport clipping. */
bool aow_bugfix_scene_guard(const aow_bugfix_flags_t *flags, bool viewer_live,
                            bool map_live, bool surface_live, bool layer_live,
                            bool callback_requested, bool callback_live,
                            aow_scene_rect_t scene, aow_scene_rect_t viewport,
                            aow_scene_rect_t *draw);
typedef struct {
    int32_t x, y, level, movement;
    uint32_t target_id, action_id;
} aow_turn_progress_t;
typedef enum { AOW_GATE_CONTINUE, AOW_GATE_REPLAN, AOW_GATE_DONE } aow_gate_result_t;
/* The caller retains its normal turn budget in both modes. */
aow_gate_result_t aow_bugfix_gate_guard(const aow_bugfix_flags_t *flags,
                                        aow_turn_progress_t before,
                                        aow_turn_progress_t after,
                                        bool legal_action_exists, bool replanned);
bool aow_bugfix_spell_guard(const aow_bugfix_flags_t *flags, uint64_t combat_id,
                            uint64_t target_combat_id, bool target_present,
                            bool target_alive, bool target_stale);

#define AOW_RULE_UNKNOWN INT32_MIN

typedef enum {
    AOW_ALIGN_PURE_GOOD, AOW_ALIGN_GOOD, AOW_ALIGN_PURE_NEUTRAL,
    AOW_ALIGN_NEUTRAL, AOW_ALIGN_EVIL, AOW_ALIGN_PURE_EVIL, AOW_ALIGN_NONE
} aow_alignment_t;

typedef enum {
    AOW_SPHERE_COSMOS, AOW_SPHERE_LIFE, AOW_SPHERE_DEATH, AOW_SPHERE_EARTH,
    AOW_SPHERE_AIR, AOW_SPHERE_FIRE, AOW_SPHERE_WATER, AOW_SPHERE_SECRET,
    AOW_SPHERE_NONE
} aow_spell_sphere_t;

typedef enum {
    AOW_SPELL_COMBAT, AOW_SPELL_UNIT, AOW_SPELL_GLOBAL, AOW_SPELL_CITY,
    AOW_SPELL_ENCHANTMENT, AOW_SPELL_SUMMON
} aow_spell_category_t;

typedef enum {
    AOW_ABILITY_ENHANCEMENT, AOW_ABILITY_HANDICAP, AOW_ABILITY_MOVEMENT,
    AOW_ABILITY_COMBAT, AOW_ABILITY_ENCHANTMENT
} aow_ability_type_t;

typedef enum {
    AOW_ITEM_HEAD, AOW_ITEM_BODY, AOW_ITEM_WEAPON, AOW_ITEM_SHIELD,
    AOW_ITEM_RING, AOW_ITEM_SCROLL, AOW_ITEM_USABLE
} aow_item_slot_t;

typedef struct {
    int32_t hp, mp, attack, defense, damage, resistance;
} aow_unit_stats_t;

typedef struct { const int32_t *values; size_t count; } aow_rule_int_list_t;
typedef struct { const uint16_t *values; size_t count; } aow_rule_terrain_list_t;

/* A contained property table, without the file or class envelope. */
typedef struct {
    const uint8_t *data;
    size_t size;
    uint64_t property_hash;
} aow_rule_source_t;

typedef struct {
    int32_t id;
    uint32_t class_id;
    aow_rule_source_t source;
} aow_ability_data_t;

typedef struct {
    size_t bit_count;
    const uint8_t *bits; /* LSB first, indexed by ability ID. */
    const aow_ability_data_t *data;
    size_t data_count;
} aow_ability_set_t;

typedef struct aow_image_sequence {
    const char *library;
    uint8_t flags, frame_delay, mode;
    int32_t frame_or_count, offset_x, offset_y, frame_table_param;
    aow_rule_int_list_t frames;
    const struct aow_image_sequence *overlay;
} aow_image_sequence_t;

typedef struct {
    const aow_image_sequence_t *const *slots;
    size_t count;
} aow_image_list_t;

typedef struct {
    int32_t id, unique_id, group_id, index;
    uint32_t class_id;
    aow_rule_source_t source;
} aow_resource_def_t;

typedef struct {
    aow_resource_def_t resource;
    const char *name, *plural, *adjective, *library, *description;
    int32_t alignment, city_growth, gold_modifier, mana_modifier, parameter;
    aow_rule_int_list_t diplomatic_relations, parameters, terrain_preferences;
    aow_rule_int_list_t unit_pool, hero_pool;
} aow_race_def_t;

typedef struct {
    int32_t id, type, value, cost, damage_type;
    uint16_t flags; /* Serialized selection-type mask. */
    const char *description;
    aow_image_list_t images;
    aow_rule_source_t source;
} aow_ability_def_t;

typedef struct {
    aow_resource_def_t resource;
    const char *name, *race_prefix, *description;
    int32_t race_id, alignment, tier, gold_cost, mana_cost, upkeep, vision;
    int32_t movement_flags, gfx_id, sprite_index;
    const char *library;
    uint8_t type, rank_behavior, gender, transport_capacity, size, rank_flag;
    aow_unit_stats_t stats;
    aow_ability_set_t abilities, silver_abilities, gold_abilities;
} aow_unit_def_t;

typedef struct {
    int32_t id, sphere, tier, category, research_cost, cast_cost, upkeep;
    int32_t power, damage, target_mask;
    const char *description;
    aow_image_list_t images;
    aow_rule_source_t source;
} aow_spell_def_t;

typedef struct {
    int32_t id, library_id, gfx_id, slot, gold_cost, parameter, icon_index;
    uint8_t availability;
    bool flag;
    const char *name, *secondary_name, *description, *library;
    aow_unit_stats_t bonuses;
    aow_ability_set_t abilities;
    aow_rule_source_t source;
} aow_item_def_t;

typedef struct {
    aow_resource_def_t resource;
    const char *name;
    int32_t race_id, gfx_id, alignment, gold_cost;
    uint8_t type;
    bool flag;
    aow_unit_stats_t stats;
    aow_ability_set_t abilities;
} aow_hero_resource_def_t;

typedef struct {
    int32_t id, library_id, race_id, resource_id, face_id, portrait_index, xp;
    const char *name, *nickname, *portrait_library;
    uint8_t level, casting_points, gender;
    aow_unit_stats_t base_stats, bonuses;
    aow_ability_set_t abilities;
    aow_rule_int_list_t spheres;
    aow_rule_source_t source;
} aow_hero_def_t;

typedef struct {
    aow_resource_def_t resource;
    const char *name, *library;
    int32_t sprite_index;
    uint8_t type; /* Blood type for units, slot type for items. */
    bool flag;
    aow_image_list_t images;
} aow_gfx_def_t;

typedef enum {
    AOW_MAP_GROUND, AOW_MAP_TERRAIN, AOW_MAP_OVERLAY, AOW_MAP_ROAD,
    AOW_MAP_BRIDGE, AOW_MAP_STRUCTURE, AOW_MAP_CITY, AOW_MAP_NODE,
    AOW_MAP_MINE, AOW_MAP_EXPLORATION
} aow_map_resource_kind_t;

typedef struct {
    aow_resource_def_t resource;
    aow_map_resource_kind_t kind;
    int32_t flags, terrain_class, movement_cost;
    uint8_t priority, category, variant;
    const char *label;
    aow_rule_terrain_list_t terrains;
    aow_image_list_t images, secondary_images;
} aow_terrain_def_t;

typedef struct {
    aow_terrain_def_t map;
    const char *name, *description;
    bool flag;
    int32_t variant_index;
    aow_rule_int_list_t garrison, production, exploration, prisoners;
} aow_structure_def_t;

typedef struct {
    aow_terrain_def_t map;
    uint8_t defense, parameter, variant;
    bool flag;
} aow_combat_resource_def_t;

typedef struct {
    aow_resource_def_t resource;
    int32_t text_id;
    const char *title, *body;
} aow_rule_text_def_t;

typedef struct {
    size_t documents, assignments, source_overrides;
} aow_rules_delta_stats_t;

typedef struct { int32_t id; size_t index; } aow_rule_id_index_t;
struct aow_ruleset_lookup;

typedef struct {
    aow_bugfix_flags_t bugfix_flags;
    uint64_t canonical_hash;
    const char *name;
    aow_race_def_t *races;
    aow_ability_def_t *abilities;
    aow_unit_def_t *units;
    aow_spell_def_t *spells;
    aow_item_def_t *items;
    aow_hero_def_t *heroes;
    aow_hero_resource_def_t *hero_resources;
    aow_terrain_def_t *terrains;
    aow_structure_def_t *structures;
    aow_gfx_def_t *unit_gfx, *face_gfx, *item_gfx;
    aow_combat_resource_def_t *combat_resources;
    aow_rule_text_def_t *texts;
    size_t race_count, ability_count, unit_count, spell_count, item_count;
    size_t hero_count, hero_resource_count, terrain_count, structure_count;
    size_t unit_gfx_count, face_gfx_count, item_gfx_count;
    size_t combat_resource_count, text_count;
    int32_t next_hero_id, next_item_id;
    aow_image_list_t effects;
    aow_mld_t *release_dict, *resstr_dict;
    aow_rules_delta_stats_t mod_delta;
    struct aow_ruleset_lookup *lookup;
    aow_arena_t storage; /* Owns tables, nested lists, strings and source views. */
} aow_ruleset_t;

/* Initialize fresh storage. Failure leaves an empty, freeable result.
 * Tables are ordered by sparse source key. Strings retain source ANSI bytes.
 * Unresolved signed scalars use AOW_RULE_UNKNOWN, unresolved lists are empty.
 * Dictionaries and overlay bookkeeping are excluded from the gameplay hash. */
bool aow_ruleset_load(aow_ruleset_t *out, const aow_vfs_t *vfs, bool vanilla_rules);
bool aow_ruleset_init_synthetic(aow_ruleset_t *out, bool vanilla_rules);
void aow_ruleset_free(aow_ruleset_t *ruleset);
uint64_t aow_ruleset_compute_hash(const aow_ruleset_t *ruleset);
const aow_terrain_def_t *aow_ruleset_find_terrain(const aow_ruleset_t *rules, int32_t id, bool by_unique);
const aow_structure_def_t *aow_ruleset_find_structure(const aow_ruleset_t *rules, int32_t id, bool by_unique);
const aow_unit_def_t *aow_ruleset_find_unit(const aow_ruleset_t *rules, int32_t id, bool by_unique);
const aow_race_def_t *aow_ruleset_find_race(const aow_ruleset_t *rules, int32_t id);
const aow_spell_def_t *aow_ruleset_find_spell(const aow_ruleset_t *rules, int32_t id);
const aow_item_def_t *aow_ruleset_find_item(const aow_ruleset_t *rules, int32_t id);
bool aow_ability_set_contains(const aow_ability_set_t *set, int32_t id);

/* Integer TOML assignments under [unit.0], [spell.1], [race.0],
 * [ability.0], [item.0] or [terrain.0] tables keyed by sparse source ID.
 * Keys use member names (e.g. hp, gold_cost, research_cost). Invalid
 * documents fail atomically. The VFS resolves Mods/rules_delta.toml. */
bool aow_ruleset_apply_toml_delta(aow_ruleset_t *ruleset, const char *toml_text);

/* Stage 2 combat API. All random decisions consume the caller's RNG. */
typedef enum {
    AOW_DAMAGE_FIRE = 0x001, AOW_DAMAGE_COLD = 0x002,
    AOW_DAMAGE_LIGHTNING = 0x004, AOW_DAMAGE_MAGIC = 0x008,
    AOW_DAMAGE_POISON = 0x010, AOW_DAMAGE_DEATH = 0x020,
    AOW_DAMAGE_HOLY = 0x040, AOW_DAMAGE_PHYSICAL = 0x080,
    AOW_DAMAGE_WALL = 0x100, AOW_DAMAGE_NONE = 0x200
} aow_damage_type_t;

typedef struct { int32_t x, y; } aow_hex_t;
typedef struct { int32_t h, v; } aow_axial_t;
typedef enum { AOW_HEX_N, AOW_HEX_NE, AOW_HEX_SE, AOW_HEX_S, AOW_HEX_SW, AOW_HEX_NW }
    aow_hex_direction_t;

typedef struct {
    aow_unit_stats_t stats;
    uint32_t damage_types, protections, immunities, weaknesses;
    int32_t strike_mp;
    bool can_retaliate, extra_strike, first_strike, charge, parry, polearm, backstab;
    int32_t max_hp;
    bool dragon_slaying, holy_champion, unholy_champion, life_steal;
    bool is_dragon, is_machine, is_good, is_evil;
} aow_combatant_t;

typedef struct {
    uint8_t attacker_strikes, defender_strikes;
    int32_t damage_to_attacker, damage_to_defender;
} aow_melee_result_t;

int32_t aow_combat_rank_for_xp(int32_t xp, int32_t base);
aow_unit_stats_t aow_combat_rank_bonuses(int32_t rank);
void aow_combat_marksmanship_bonus(int32_t level, int32_t *attack_bonus, int32_t *damage_bonus);
int32_t aow_combat_ranged_limit(int32_t category);
uint32_t aow_combat_hit_chance(int32_t attack, int32_t defense);
int32_t aow_combat_damage_for_roll(int32_t damage, int32_t attack,
                                   int32_t defense, uint32_t roll);
int32_t aow_combat_dmdctodv(int32_t n, int32_t a);
int32_t aow_combat_roll_damage(aow_rng_t *rng, int32_t damage, int32_t attack,
                               int32_t defense, uint32_t types,
                               uint32_t immunity, uint32_t protection,
                               uint32_t weakness);
bool aow_combat_spell_resisted(aow_rng_t *rng, int32_t power, int32_t resistance);
int32_t aow_combat_apply_damage(int32_t *hp, int32_t damage);
aow_melee_result_t aow_combat_melee(aow_rng_t *rng, aow_combatant_t *attacker,
                                     aow_combatant_t *defender);
size_t aow_combat_breath_mask(aow_hex_t origin, aow_hex_direction_t direction,
                              aow_hex_t *tiles, size_t capacity);
size_t aow_combat_aoe_mask(aow_hex_t origin, uint32_t radius,
                           aow_hex_t *tiles, size_t capacity);
int32_t aow_combat_fast_score(const aow_combatant_t *units, size_t count,
                               int32_t round_distance, int32_t wall_state);
aow_melee_result_t aow_combat_fast_resolve(aow_rng_t *rng,
    aow_combatant_t *attackers, size_t attacker_count,
    aow_combatant_t *defenders, size_t defender_count, int32_t wall_state);

/* Stage 2 movement and vision API. */
typedef enum {
    AOW_MOVE_WALK = 0x01, AOW_MOVE_FLY = 0x02, AOW_MOVE_SWIM = 0x04,
    AOW_MOVE_FORESTRY = 0x08, AOW_MOVE_CAVE = 0x10,
    AOW_MOVE_MOUNTAIN = 0x20, AOW_MOVE_LAVA = 0x40, AOW_MOVE_TUNNEL = 0x80
} aow_move_capability_t;
#define AOW_MOVE_IMPASSABLE UINT8_MAX

typedef struct {
    uint8_t terrain, overlay;
    int32_t elevation;
    bool road, river, bridge;
} aow_movement_tile_t;
typedef struct {
    bool enchanted_roads, air_mastery, enemy_air_mastery, wind_walking;
    bool pathfinding, slow;
} aow_movement_modifiers_t;
typedef bool (*aow_los_blocked_fn)(aow_hex_t tile, void *userdata);
typedef struct { int32_t main, detection; } aow_vision_radius_t;
typedef struct {
    uint16_t terrain_mask, overlay_mask;
    bool invisible, underground, smoke;
} aow_concealment_t;

aow_axial_t aow_hex_to_axial(aow_hex_t hex);
aow_hex_t aow_hex_from_axial(aow_axial_t axial);
bool aow_hn_to_hx(uint64_t number, aow_hex_t *out);
bool aow_hx_to_hn(aow_hex_t hex, uint64_t *out);
aow_hex_t aow_hex_neighbor(aow_hex_t hex, aow_hex_direction_t direction);
uint64_t aow_hex_distance(aow_hex_t from, aow_hex_t to);
bool aow_hex_line_of_sight(aow_hex_t from, aow_hex_t to,
                            aow_los_blocked_fn blocked, void *userdata);
uint8_t aow_movement_cost(uint8_t capabilities, aow_movement_tile_t from,
                           aow_movement_tile_t to, aow_movement_modifiers_t mods);
aow_vision_radius_t aow_unit_vision(int32_t ability_level, bool underground,
                                    bool dark_vision, bool darkness, bool true_sight);
int32_t aow_city_vision(bool underground, bool darkness);
bool aow_unit_concealed(aow_concealment_t traits, uint8_t terrain,
                         uint8_t overlay, int32_t level, bool true_sight);

/* Stage 2 strategic economy API. */
typedef enum {
    AOW_CITY_NONE, AOW_CITY_TRADE, AOW_CITY_UPGRADE, AOW_CITY_FORTIFY,
    AOW_CITY_MIGRATE, AOW_CITY_LOOT, AOW_CITY_RAZE, AOW_CITY_RESEARCH,
    AOW_CITY_PRODUCE, AOW_CITY_PILLAGE, AOW_CITY_REBUILD
} aow_city_action_t;

typedef enum {
    AOW_CIVIL_UNRULY, AOW_CIVIL_UNREST, AOW_CIVIL_STABLE, AOW_CIVIL_OPPRESSED,
    AOW_CIVIL_CONTENT, AOW_CIVIL_SLAVERY, AOW_CIVIL_CHEERFUL
} aow_civil_status_t;

typedef struct {
    uint8_t tier, walls, relation_tier;
    int32_t crops, population, garrison_weight;
    aow_city_action_t action;
    bool anarchy, razed, gold_rush;
} aow_city_rules_state_t;
typedef struct { int32_t research, mana; } aow_power_allocation_t;

int32_t aow_city_growth(const aow_city_rules_state_t *city, const aow_race_def_t *race);
int32_t aow_city_gold_income(const aow_city_rules_state_t *city);
int32_t aow_structure_gold_income(aow_map_resource_kind_t kind, bool intact);
int32_t aow_structure_mana_income(aow_map_resource_kind_t kind, bool intact);
int32_t aow_city_production_turns(int32_t cost_remaining, int32_t production);
int32_t aow_city_upgrade_cost(uint8_t tier, aow_city_action_t action,
                               const int32_t costs[4]);
int32_t aow_city_action_turns(aow_city_action_t action, bool allowed,
                               bool same_race, uint64_t nearest_race_city);
int32_t aow_race_relation(const aow_race_def_t *race, int32_t other_race_id);
int32_t aow_city_morale(const aow_city_rules_state_t *city, int32_t alignment_modifier);
aow_civil_status_t aow_city_civil_status(int32_t score, uint8_t relation_tier);
bool aow_city_rebellion(aow_rng_t *rng, aow_civil_status_t status);
uint8_t aow_unit_morale(int32_t baseline, int32_t terrain_modifier,
                         int32_t effect_modifier, bool neutralize);
int32_t aow_hero_xp_for_level(uint8_t level);
int32_t aow_hero_upgrade_points(uint8_t level, int32_t initial_offset);
aow_unit_stats_t aow_hero_stat_upgrade_costs(void);
aow_power_allocation_t aow_spell_allocate_power(int32_t power, uint8_t research_percent,
                                                uint8_t ai_grade, bool power_leak);
int32_t aow_spell_research(int32_t *remaining, int32_t allocation);
int32_t aow_spell_cast_cost(const aow_spell_def_t *spell);
int64_t aow_spell_total_upkeep(const aow_spell_def_t *const *active, size_t count);
size_t aow_spell_upkeep_cancel(const aow_spell_def_t *const *active, size_t count);
int32_t aow_spell_dispel_cost(int32_t cast_cost, uint8_t chance_percent);
bool aow_spell_dispel(aow_rng_t *rng, uint8_t chance_percent);
aow_alignment_t aow_alignment_shift(aow_alignment_t current, int32_t amount);

#endif
