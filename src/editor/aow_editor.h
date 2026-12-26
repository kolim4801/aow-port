/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOW_EDITOR_H
#define AOW_EDITOR_H

#include "fmt/aow_map_fmt.h"
#include "rules/aow_rules.h"

#define AOW_EDITOR_UNDO_DEPTH 64

typedef enum {
    AOW_EDITOR_TOOL_TERRAIN_BRUSH, AOW_EDITOR_TOOL_OVERLAY_BRUSH,
    AOW_EDITOR_TOOL_ROAD_BRUSH, AOW_EDITOR_TOOL_RIVER_BRUSH,
    AOW_EDITOR_TOOL_ELEVATION_BRUSH, AOW_EDITOR_TOOL_PLACE_STRUCTURE,
    AOW_EDITOR_TOOL_PLACE_CAVE_PAIR, AOW_EDITOR_TOOL_PLACE_UNIT,
    AOW_EDITOR_TOOL_PLACE_HERO, AOW_EDITOR_TOOL_PLACE_EVENT,
    AOW_EDITOR_TOOL_ERASE, AOW_EDITOR_TOOL_SELECT
} aow_editor_tool_t;

typedef struct {
    const char *id, *name, *version, *author, *description;
    unsigned layer_priority; /* 0..90 */
} aow_mod_manifest_t;

typedef struct {
    aow_map_t maps[AOW_EDITOR_UNDO_DEPTH];
    size_t first, count;
} aow_editor_history_t;

typedef struct {
    aow_map_t map;
    aow_ruleset_t ruleset, baseline_ruleset;
    bool has_map, has_ruleset;
    uint8_t active_layer, brush_radius; /* 0..2 and 0..3, respectively */
    aow_editor_tool_t active_tool;
    bool dirty, map_dirty, rules_dirty;
    /* Internal history and loaded-map checkpoint. */
    aow_editor_history_t undo, redo;
    bool has_map_checkpoint;
    uint64_t map_checkpoint;
} aow_editor_t;

/* Init fresh storage. Inputs are borrowed for the duration of a call.
 * The editor owns its maps and gameplay rules. Use the edit functions to
 * mutate them. Localized MLD dictionaries remain with the source ruleset. */
void aow_editor_init(aow_editor_t *ed);
void aow_editor_free(aow_editor_t *ed);
bool aow_editor_set_base_ruleset(aow_editor_t *ed, const aow_ruleset_t *base);

/* Replace the current map and reset map history on success. Load accepts
 * HSM containers (including CSM and HSM-compatible .aow files). */
bool aow_editor_new_map(aow_editor_t *ed, unsigned w, unsigned h, unsigned layers);
bool aow_editor_load_map(aow_editor_t *ed, const char *path);
bool aow_editor_load_map_memory(aow_editor_t *ed, const void *data, size_t size);
bool aow_editor_can_undo(const aow_editor_t *ed);
bool aow_editor_can_redo(const aow_editor_t *ed);
bool aow_editor_undo(aow_editor_t *ed);
bool aow_editor_redo(aow_editor_t *ed);

/* Each successful state-changing call is one undo step. Generic brush uses
 * active_tool, active_layer and brush_radius. id is terrain/overlay/road
 * ID or signed elevation; class_id is used for terrain/overlay and mask
 * for roads/rivers. Erase clears overlays, roads, rivers, elevations and
 * objects, keeping terrain. Erasing a cave also removes its linked peer. */
bool aow_editor_brush(aow_editor_t *ed, int x, int y, int32_t id,
                      uint32_t class_id, uint8_t mask);
bool aow_editor_paint_terrain(aow_editor_t *ed, int x, int y, int layer,
                              unsigned radius, int32_t id, uint32_t class_id);
bool aow_editor_paint_overlay(aow_editor_t *ed, int x, int y, int layer,
                               unsigned radius, int32_t id, uint32_t class_id);
bool aow_editor_paint_road(aow_editor_t *ed, int x, int y, int layer,
                           unsigned radius, int32_t id, uint8_t mask);
bool aow_editor_paint_river(aow_editor_t *ed, int x, int y, int layer,
                            unsigned radius, uint8_t mask);
bool aow_editor_paint_elevation(aow_editor_t *ed, int x, int y, int layer,
                                unsigned radius, int8_t elevation);
bool aow_editor_erase(aow_editor_t *ed, int x, int y, int layer, unsigned radius);

/* Entity edits use array indices. Placement appends. Strings are copied.
 * Cave endpoints are created/deleted together and edited as a linked pair
 * when moved. Unit leader references are maintained by owner player ID. */
bool aow_editor_place_cave_pair(aow_editor_t *ed, int x1, int y1, int layer1,
                                int x2, int y2, int layer2, const char *name);
bool aow_editor_place_structure(aow_editor_t *ed, const aow_map_structure_t *value);
bool aow_editor_edit_structure(aow_editor_t *ed, size_t index, const aow_map_structure_t *value);
bool aow_editor_delete_structure(aow_editor_t *ed, size_t index);
bool aow_editor_place_unit(aow_editor_t *ed, const aow_map_unit_t *value);
bool aow_editor_place_hero(aow_editor_t *ed, const aow_map_unit_t *value);
bool aow_editor_edit_map_unit(aow_editor_t *ed, size_t index, const aow_map_unit_t *value);
bool aow_editor_delete_unit(aow_editor_t *ed, size_t index);
bool aow_editor_place_event(aow_editor_t *ed, const aow_map_event_t *value);
bool aow_editor_edit_event(aow_editor_t *ed, size_t index, const aow_map_event_t *value);
bool aow_editor_delete_event(aow_editor_t *ed, size_t index);
bool aow_editor_set_metadata(aow_editor_t *ed, const char *title, const char *description,
                             const char *notes, const char *author);
bool aow_editor_set_objectives(aow_editor_t *ed, aow_victory_cond_t condition,
                               int32_t value, int32_t gold, int32_t mana);
/* Upsert by player_id. Diplomacy uses the one-based faction IDs 1..12,
 * and the setter updates both directions. */
bool aow_editor_set_player(aow_editor_t *ed, const aow_map_player_t *value);
bool aow_editor_set_diplomacy(aow_editor_t *ed, unsigned from, unsigned to,
                              aow_diplomacy_t relation);
/* Optional error buffer receives the first failure or an empty string. */
bool aow_editor_validate_map(const aow_editor_t *ed, char *error, size_t capacity);

/* Rules edit by sparse ID. Record edits copy gameplay scalar fields;
 * ability bits and race relations have dedicated setters. */
bool aow_editor_edit_race(aow_editor_t *ed, int32_t id, const aow_race_def_t *value);
bool aow_editor_set_race_alignment(aow_editor_t *ed, int32_t id, int32_t alignment);
bool aow_editor_set_race_economy(aow_editor_t *ed, int32_t id, int32_t growth,
                                 int32_t gold, int32_t mana);
bool aow_editor_set_race_relation(aow_editor_t *ed, int32_t id,
                                  size_t relation_index, int32_t value);
bool aow_editor_edit_unit(aow_editor_t *ed, int32_t id, const aow_unit_def_t *value);
bool aow_editor_set_unit_ability(aow_editor_t *ed, int32_t id, int32_t ability_id, bool enabled);
bool aow_editor_add_unit(aow_editor_t *ed, int32_t id, const aow_unit_def_t *value);
bool aow_editor_clone_unit(aow_editor_t *ed, int32_t source_id, int32_t new_id, const char *name);
bool aow_editor_edit_spell(aow_editor_t *ed, int32_t id, const aow_spell_def_t *value);
bool aow_editor_edit_hero(aow_editor_t *ed, int32_t id, const aow_hero_def_t *value);
bool aow_editor_set_hero_ability(aow_editor_t *ed, int32_t id, int32_t ability_id, bool enabled);
bool aow_editor_edit_item(aow_editor_t *ed, int32_t id, const aow_item_def_t *value);

/* Generated strings belong to the caller (aow_free). Supported integer deltas
 * are emitted as TOML tables; editor-only extensions are emitted as
 * # editor-ext: comments. */
bool aow_editor_generate_rules_delta_toml(const aow_editor_t *ed, char **out);
bool aow_editor_generate_mod_toml(const aow_mod_manifest_t *manifest, char **out);

/* Exports leave the editor and its dirty flags intact. Pass NULL for
 * scenario_name to omit the scenario, or a filename stem to include it. */
bool aow_editor_export_scenario(const aow_editor_t *ed, const char *path);
bool aow_editor_export_aowmod_dir(const aow_editor_t *ed, const aow_mod_manifest_t *manifest,
                                  const char *dir_path, const char *scenario_name);
bool aow_editor_export_aowmod_zip(const aow_editor_t *ed, const aow_mod_manifest_t *manifest,
                                  const char *zip_path, const char *scenario_name);

#endif
