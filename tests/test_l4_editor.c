/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "editor/aow_editor.h"
#include "platform/aow_platform.h"
#include "vfs/aow_vfs.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s:%d: FAIL %s\n", __func__, __LINE__, #expr); \
    goto cleanup; \
} } while (0)

static char *scratch;
static const aow_map_structure_t city = {
    .kind=AOW_STRUCTURE_CITY, .name="Vale", .x=8, .y=7, .owner_player=1, .city_size=2
};
static const aow_map_unit_t guard = {
    .name="Guard", .x=8, .y=7, .owner_player=1, .unique_id=11, .hp=20
};
static const aow_map_event_t message = {
    .type=AOW_EVENT_MESSAGE, .event_id=1, .x=8, .y=7, .title="Arrival", .payload="Welcome"
};

static bool test_map_creation_and_brushes(void)
{
    bool ok = false;
    aow_editor_t ed;
    aow_editor_init(&ed);
    char err[128];
    CHECK(aow_editor_new_map(&ed, 20, 16, 3));
    CHECK(ed.has_map && ed.map.map_width == 20 && ed.map.map_height == 16 && ed.map.level_count == 3);
    CHECK(ed.map.player_count == 2 && ed.map.players[0].player_id == 1 &&
          ed.map.players[1].player_id == 2 && !ed.map.players[0].is_ai && ed.map.players[1].is_ai);
    CHECK(ed.map.title && *ed.map.title && ed.map.canonical_hash);
    CHECK(aow_editor_validate_map(&ed, err, sizeof err));
    CHECK(aow_editor_paint_terrain(&ed, 8, 7, 0, 2, 9, 47));
    CHECK(aow_editor_paint_overlay(&ed, 8, 7, 1, 1, 6, 48));
    CHECK(aow_editor_paint_road(&ed, 8, 7, 0, 1, 3, 21));
    CHECK(aow_editor_paint_river(&ed, 8, 7, 0, 1, 42));
    CHECK(aow_editor_paint_elevation(&ed, 8, 7, 2, 1, -3));
    ed.active_tool = AOW_EDITOR_TOOL_OVERLAY_BRUSH;
    ed.active_layer = 0;
    ed.brush_radius = 3;
    CHECK(aow_editor_brush(&ed, 8, 7, 12, 49, 0));
    for (int z = 0; z < 3; ++z) {
        CHECK(ed.map.levels[z].width == 20 && ed.map.levels[z].height == 16);
        for (int y = 0; y < 16; ++y) for (int x = 0; x < 20; ++x) {
            uint64_t d = aow_hex_distance((aow_hex_t){8,7}, (aow_hex_t){x,y});
            const aow_map_hex_t *h = aow_map_hex_at(&ed.map, x, y, z);
            CHECK(h && h->terrain_id == (!z && d <= 2 ? 9 : 1));
            CHECK(h->terrain_class_id == (!z && d <= 2 ? 47u : 0u));
            CHECK(h->overlay_id == (!z && d <= 3 ? 12 : z == 1 && d <= 1 ? 6 : 0));
            CHECK(h->overlay_class_id == (!z && d <= 3 ? 49u : z == 1 && d <= 1 ? 48u : 0u));
            CHECK(h->road_id == (!z && d <= 1 ? 3 : 0));
            CHECK(h->road_mask == (!z && d <= 1 ? 21 : 0));
            CHECK(h->river_mask == (!z && d <= 1 ? 42 : 0));
            CHECK(h->elevation == (z == 2 && d <= 1 ? -3 : 0));
        }
    }
    CHECK(aow_editor_paint_elevation(&ed, 8, 7, 0, 0, 4));
    CHECK(aow_editor_place_structure(&ed, &city));
    CHECK(aow_editor_place_unit(&ed, &guard));
    CHECK(aow_editor_place_event(&ed, &message));
    CHECK(aow_editor_erase(&ed, 8, 7, 0, 0));
    const aow_map_hex_t *h = aow_map_hex_at(&ed.map, 8, 7, 0);
    CHECK(h && h->terrain_id == 9 && !h->overlay_id && !h->overlay_class_id &&
          !h->road_id && !h->road_mask && !h->river_mask && !h->elevation &&
          h->structure_index == -1 && !h->stack_count);
    CHECK(!ed.map.structure_count && !ed.map.unit_count && !ed.map.event_count);
    ok = true;
cleanup:
    aow_editor_free(&ed);
    return ok;
}

static bool caves_match(const aow_map_t *m)
{
    if (m->structure_count < 4) return false;
    for (size_t i = 0; i < 4; ++i) {
        const aow_map_structure_t *a = &m->structures[i], *b = &m->structures[i ^ 1];
        const aow_map_hex_t *h = aow_map_hex_at(m, a->x, a->y, a->level);
        if (!h || h->structure_index != (int32_t)i || a->kind != AOW_STRUCTURE_CAVE ||
            a->x != 1+i || a->y != 2+i || a->level != (i+1)/2 || !a->has_link ||
            a->dst_x != b->x || a->dst_y != b->y || a->dst_level != b->level ||
            a->cave_entrance_type != (i % 2 ? 2 : 1)) return false;
    }
    return true;
}

static bool populate(aow_editor_t *ed)
{
    char err[128];
    CHECK(aow_editor_new_map(ed, 20, 16, 3));
    CHECK(aow_editor_place_cave_pair(ed, 1,2,0, 2,3,1, "North"));
    CHECK(aow_editor_place_cave_pair(ed, 3,4,1, 4,5,2, "South"));
    CHECK(caves_match(&ed->map) && aow_editor_validate_map(ed, err, sizeof err));
    CHECK(aow_editor_place_structure(ed, &city));
    CHECK(aow_editor_place_unit(ed, &guard));
    aow_map_unit_t hero = {.name="Rin", .unique_id=12, .is_leader=true, .owner_player=1,
                           .x=5, .y=6, .level=1, .hp=30};
    CHECK(aow_editor_place_hero(ed, &hero));
    CHECK(aow_editor_place_event(ed, &message));
    CHECK(ed->map.structure_count == 5 && ed->map.unit_count == 2 && ed->map.event_count == 1);
    aow_map_structure_t town = ed->map.structures[4];
    town.population = 1200;
    CHECK(aow_editor_edit_structure(ed, 4, &town));
    aow_map_unit_t unit = ed->map.units[0];
    unit.hp = 33;
    CHECK(aow_editor_edit_map_unit(ed, 0, &unit));
    hero = ed->map.units[1];
    hero.xp = 77;
    CHECK(aow_editor_edit_map_unit(ed, 1, &hero));
    aow_map_event_t event = message;
    event.payload = "Find the caves";
    CHECK(aow_editor_edit_event(ed, 0, &event));
    CHECK(aow_editor_set_metadata(ed, "Valley", "Explore", "Notes", "Author"));
    CHECK(aow_editor_set_objectives(ed, AOW_VICTORY_GOLD, 10, 900, 200));
    aow_map_player_t player = ed->map.players[0];
    player.gold = 444;
    player.mana = 99;
    player.race_id = 1;
    player.is_ai = true;
    CHECK(aow_editor_set_player(ed, &player));
    CHECK(aow_editor_set_diplomacy(ed, 1, 2, AOW_DIPLOMACY_WAR));
    CHECK(aow_editor_validate_map(ed, err, sizeof err));
    return true;
cleanup:
    return false;
}

static bool matches_scenario(const aow_map_t *m)
{
    CHECK(m->level_count == 3 && m->structure_count == 5 && caves_match(m));
    CHECK(m->structures[4].kind == AOW_STRUCTURE_CITY && m->structures[4].population == 1200);
    CHECK(m->unit_count == 2 && m->units[0].hp == 33 && m->units[1].xp == 77 &&
          m->units[1].is_hero && m->units[1].is_leader);
    CHECK(m->event_count == 1 && m->events[0].payload && !strcmp(m->events[0].payload, "Find the caves"));
    CHECK(m->title && m->description && m->notes && m->author && !strcmp(m->title,"Valley") &&
          !strcmp(m->description,"Explore") && !strcmp(m->notes,"Notes") && !strcmp(m->author,"Author"));
    CHECK(m->victory_condition == AOW_VICTORY_GOLD && m->victory_value == 10 &&
          m->victory_gold == 900 && m->victory_mana == 200);
    CHECK(m->player_count == 2 && m->players[0].leader_unit_idx == 1 && m->players[0].gold == 444 &&
          m->players[0].mana == 99 && m->players[0].race_id == 1 && m->players[0].is_ai);
    CHECK(m->players[0].diplomacy[1] == AOW_DIPLOMACY_WAR &&
          m->players[1].diplomacy[0] == AOW_DIPLOMACY_WAR);
    return true;
cleanup:
    return false;
}

static bool test_caves_entities_and_validation(void)
{
    bool ok = false;
    char err[128];
    aow_editor_t ed;
    aow_editor_init(&ed);
    CHECK(populate(&ed) && matches_scenario(&ed.map));
    CHECK(!aow_editor_place_cave_pair(&ed, 5,5,0, 6,6,2, "Skip"));
    CHECK(!aow_editor_place_cave_pair(&ed, 1,2,0, 6,6,1, "Overlap"));
    char *title = ed.map.title;
    ed.map.title = NULL;
    bool valid = aow_editor_validate_map(&ed, err, sizeof err);
    ed.map.title = title;
    CHECK(!valid && *err);
    ed.map.structures[0].has_link = false;
    valid = aow_editor_validate_map(&ed, err, sizeof err);
    ed.map.structures[0].has_link = true;
    CHECK(!valid && *err);
    CHECK(aow_editor_delete_structure(&ed, 0));
    CHECK(ed.map.structure_count == 3 && aow_map_hex_at(&ed.map,1,2,0)->structure_index == -1 &&
          aow_map_hex_at(&ed.map,2,3,1)->structure_index == -1);
    CHECK(aow_editor_validate_map(&ed, err, sizeof err));
    ok = true;
cleanup:
    aow_editor_free(&ed);
    return ok;
}

static bool test_undo_redo_10_steps_and_ring64(void)
{
    bool ok = false;
    aow_editor_t ed;
    aow_editor_init(&ed);
    uint64_t hashes[11], ring[71];
    CHECK(aow_editor_new_map(&ed, 20, 16, 3));
    hashes[0] = ed.map.canonical_hash;
#define STEP(k, call) do { CHECK(call); hashes[k] = ed.map.canonical_hash; \
    CHECK(hashes[k] != hashes[(k)-1]); } while (0)
    STEP(1, aow_editor_paint_terrain(&ed, 2,3,0,1,7,9));
    STEP(2, aow_editor_paint_overlay(&ed, 3,3,1,1,4,8));
    STEP(3, aow_editor_paint_road(&ed, 4,3,0,1,2,3));
    STEP(4, aow_editor_paint_river(&ed, 5,3,0,1,7));
    STEP(5, aow_editor_paint_elevation(&ed, 6,3,2,1,3));
    STEP(6, aow_editor_place_structure(&ed, &city));
    STEP(7, aow_editor_place_unit(&ed, &guard));
    STEP(8, aow_editor_place_event(&ed, &message));
    STEP(9, aow_editor_set_metadata(&ed, "History", "Map", "", "Editor"));
    STEP(10, aow_editor_set_diplomacy(&ed, 1, 2, AOW_DIPLOMACY_ALLIANCE));
#undef STEP
    for (int k = 9; k >= 0; --k)
        CHECK(aow_editor_undo(&ed) && ed.map.canonical_hash == hashes[k]);
    CHECK(!aow_editor_can_undo(&ed));
    for (int k = 1; k <= 10; ++k)
        CHECK(aow_editor_redo(&ed) && ed.map.canonical_hash == hashes[k]);
    CHECK(!aow_editor_can_redo(&ed));
    CHECK(aow_editor_undo(&ed) && aow_editor_undo(&ed) && aow_editor_can_redo(&ed));
    CHECK(aow_editor_paint_terrain(&ed, 0,0,0,0,5,0));
    CHECK(!aow_editor_can_redo(&ed));
    ring[0] = ed.map.canonical_hash;
    for (int k = 1; k <= 70; ++k) {
        CHECK(aow_editor_paint_terrain(&ed, 0,0,0,0,10+k,0));
        ring[k] = ed.map.canonical_hash;
        CHECK(ring[k] != ring[k-1]);
    }
    for (int k = 69; k >= 6; --k)
        CHECK(aow_editor_undo(&ed) && ed.map.canonical_hash == ring[k]);
    CHECK(!aow_editor_can_undo(&ed) && !aow_editor_undo(&ed));
    ok = true;
cleanup:
    aow_editor_free(&ed);
    return ok;
}

static bool test_hsm_scenario_roundtrip(void)
{
    bool ok = false;
    aow_editor_t ed, ed2;
    aow_editor_init(&ed);
    aow_editor_init(&ed2);
    aow_map_t loaded = {0};
    char *path = aow_path_join(scratch, "valley.hsm");
    CHECK(path && populate(&ed));
    uint64_t hash = ed.map.canonical_hash;
    CHECK(ed.map_dirty && aow_editor_export_scenario(&ed, path));
    CHECK(ed.map_dirty && ed.dirty && ed.map.canonical_hash == hash);
    CHECK(aow_map_load_hsm(path, &loaded));
    CHECK(loaded.canonical_hash == hash && matches_scenario(&loaded));
    CHECK(aow_editor_load_map(&ed2, path));
    CHECK(ed2.map.canonical_hash == hash && !ed2.map_dirty && matches_scenario(&ed2.map));
    ok = true;
cleanup:
    aow_free(path);
    aow_map_free(&loaded);
    aow_editor_free(&ed2);
    aow_editor_free(&ed);
    return ok;
}

static bool edit_rules(aow_editor_t *ed, const aow_ruleset_t *base)
{
    CHECK(aow_editor_set_base_ruleset(ed, base));
    CHECK(aow_editor_set_race_alignment(ed, 0, 2));
    CHECK(aow_editor_set_race_economy(ed, 0, 12, 13, 14));
    CHECK(aow_editor_set_race_relation(ed, 0, 1, -3));
    CHECK(ed->ruleset.races[0].diplomatic_relations.count >= 2 &&
          ed->ruleset.races[0].diplomatic_relations.values[1] == -3);
    aow_unit_def_t u = base->units[0];
    u.stats = (aow_unit_stats_t){31,22,8,7,6,5};
    u.gold_cost = 80;
    u.mana_cost = 15;
    u.upkeep = 4;
    u.vision = 6;
    u.movement_flags = 3;
    CHECK(aow_editor_edit_unit(ed, 0, &u));
    CHECK(aow_editor_set_unit_ability(ed, 0, 3, true));
    CHECK(aow_ability_set_contains(&ed->ruleset.units[0].abilities, 3));
    CHECK(aow_editor_clone_unit(ed, 0, 99, "Clone"));
    u.name = "Custom";
    CHECK(aow_editor_add_unit(ed, 100, &u));
    CHECK(ed->ruleset.unit_count == 4 && ed->ruleset.units[2].resource.id == 99 &&
          ed->ruleset.units[3].resource.id == 100 && !strcmp(ed->ruleset.units[2].name,"Clone") &&
          !strcmp(ed->ruleset.units[3].name,"Custom") &&
          aow_ability_set_contains(&ed->ruleset.units[2].abilities, 3));
    aow_spell_def_t spell = base->spells[0];
    spell.sphere = 2;
    spell.research_cost = 90;
    spell.cast_cost = 28;
    spell.upkeep = 3;
    spell.power = 12;
    spell.damage = 17;
    CHECK(aow_editor_edit_spell(ed, 1, &spell));
    aow_item_def_t item = base->items[0];
    item.gold_cost = 150;
    item.bonuses = (aow_unit_stats_t){6,5,4,3,2,1};
    CHECK(aow_editor_edit_item(ed, 0, &item));
    aow_hero_def_t hero = base->heroes[0];
    hero.level = 4;
    hero.base_stats.hp = 41;
    hero.bonuses.attack = 2;
    CHECK(aow_editor_edit_hero(ed, 0, &hero));
    CHECK(aow_editor_set_hero_ability(ed, 0, 5, true));
    const aow_hero_def_t *h = &ed->ruleset.heroes[0];
    CHECK(h->level == 4 && h->base_stats.hp == 41 && h->bonuses.attack == 2 &&
          aow_ability_set_contains(&h->abilities, 5));
    CHECK(ed->dirty && ed->rules_dirty);
    return true;
cleanup:
    return false;
}

static bool overrides_match(const aow_ruleset_t *r)
{
    const aow_unit_def_t *u = &r->units[0];
    const aow_race_def_t *race = &r->races[0];
    const aow_spell_def_t *s = &r->spells[0];
    const aow_item_def_t *item = &r->items[0];
    CHECK(race->alignment == 2 && race->city_growth == 12 &&
          race->gold_modifier == 13 && race->mana_modifier == 14);
    CHECK(s->id == 1 && s->sphere == 2 && s->research_cost == 90 && s->cast_cost == 28 &&
          s->upkeep == 3 && s->power == 12 && s->damage == 17);
    CHECK(item->gold_cost == 150 && item->bonuses.hp == 6 && item->bonuses.mp == 5 &&
          item->bonuses.attack == 4 && item->bonuses.defense == 3 &&
          item->bonuses.damage == 2 && item->bonuses.resistance == 1);
    CHECK(u->stats.hp == 31 && u->stats.mp == 22 && u->stats.attack == 8 &&
          u->stats.defense == 7 && u->stats.damage == 6 && u->stats.resistance == 5);
    CHECK(u->gold_cost == 80 && u->mana_cost == 15 && u->upkeep == 4 &&
          u->vision == 6 && u->movement_flags == 3);
    return true;
cleanup:
    return false;
}

static bool apply_delta(const char *text)
{
    bool ok = false;
    aow_ruleset_t fresh = {0};
    CHECK(aow_ruleset_init_synthetic(&fresh, false));
    unsigned char unit[sizeof *fresh.units], race[sizeof *fresh.races];
    memcpy(unit, &fresh.units[1], sizeof unit);
    memcpy(race, &fresh.races[1], sizeof race);
    CHECK(aow_ruleset_apply_toml_delta(&fresh, text));
    CHECK(fresh.unit_count == 2 && fresh.race_count == 2);
    CHECK(!memcmp(unit, &fresh.units[1], sizeof unit) && !memcmp(race, &fresh.races[1], sizeof race));
    CHECK(overrides_match(&fresh));
    ok = true;
cleanup:
    aow_ruleset_free(&fresh);
    return ok;
}

static bool test_rules_editing_and_delta_toml(void)
{
    bool ok = false;
    aow_editor_t ed;
    aow_editor_init(&ed);
    aow_ruleset_t base = {0};
    char *toml = NULL;
    CHECK(aow_ruleset_init_synthetic(&base, false));
    uint64_t base_hash = base.canonical_hash;
    CHECK(edit_rules(&ed, &base) && overrides_match(&ed.ruleset));
    CHECK(aow_ruleset_compute_hash(&base) == base_hash);
    CHECK(aow_editor_generate_rules_delta_toml(&ed, &toml) && toml);
    CHECK(strstr(toml,"[race.0]") && strstr(toml,"[unit.0]") &&
          strstr(toml,"[spell.1]") && strstr(toml,"[item.0]"));
    CHECK(!strstr(toml,"[unit.1]") && !strstr(toml,"[race.1]"));
    CHECK(apply_delta(toml));
    ok = true;
cleanup:
    aow_free(toml);
    aow_editor_free(&ed);
    aow_ruleset_free(&base);
    return ok;
}

static const aow_mod_manifest_t manifest = {
    .id="test.balance", .name="Balance Mod", .version="1.2.0", .author="CleanRoom",
    .description="Unit & spell overrides", .layer_priority=10
};

static bool read_entry(const aow_vfs_t *vfs, const char *path, uint8_t **data, size_t *size)
{
    unsigned layer = 0;
    return aow_vfs_exists(vfs, path) &&
           aow_vfs_read_file(vfs, path, 64u*1024u*1024u, data, size, &layer) &&
           layer == 10 && *size && *data;
}

static bool check_exports(void)
{
    static const char *const paths[] = {
        "mod.toml", "rules_delta.toml", "Mods/rules_delta.toml", "Scenario/Custom/custom_valley.hsm"
    };
    bool ok = false;
    aow_editor_t ed;
    aow_editor_init(&ed);
    aow_ruleset_t base = {0};
    char *mod_dir = aow_path_join(scratch, "balance-dir.aowmod");
    char *mod_zip = aow_path_join(scratch, "balance.aowmod");
    aow_vfs_t *mounts[2] = {aow_vfs_create(), aow_vfs_create()};
    uint8_t *bytes[2][4] = {{NULL}};
    size_t sizes[2][4] = {{0}};
    char *delta = NULL;
    aow_map_t loaded = {0};
    CHECK(mod_dir && mod_zip && mounts[0] && mounts[1]);
    CHECK(aow_ruleset_init_synthetic(&base, false));
    CHECK(populate(&ed) && edit_rules(&ed, &base));
    CHECK(aow_editor_export_aowmod_dir(&ed, &manifest, mod_dir, "custom_valley"));
    CHECK(aow_editor_export_aowmod_zip(&ed, &manifest, mod_zip, "custom_valley"));
    CHECK(aow_vfs_mount_dir(mounts[0], 10, manifest.id, mod_dir));
    CHECK(aow_vfs_mount_zip(mounts[1], 10, manifest.id, mod_zip));
    bool applied = true;
    for (size_t i = 0; i < 2; ++i) {
        for (size_t j = 0; j < 4; ++j) {
            CHECK(read_entry(mounts[i], paths[j], &bytes[i][j], &sizes[i][j]));
            if (i) CHECK(sizes[0][j] == sizes[1][j] &&
                         !memcmp(bytes[0][j], bytes[1][j], sizes[0][j]));
        }
        CHECK(sizes[i][1] == sizes[i][2] && !memcmp(bytes[i][1], bytes[i][2], sizes[i][1]));
        CHECK(aow_map_load_hsm_memory(bytes[i][3], sizes[i][3], &loaded));
        CHECK(loaded.canonical_hash == ed.map.canonical_hash);
        aow_map_free(&loaded);
        loaded = (aow_map_t){0};
        delta = aow_malloc(sizes[i][2] + 1);
        CHECK(delta);
        memcpy(delta, bytes[i][2], sizes[i][2]);
        delta[sizes[i][2]] = '\0';
        CHECK(strlen(delta) == sizes[i][2]);
        if (!apply_delta(delta)) applied = false;
        aow_free(delta);
        delta = NULL;
    }
    ok = applied;
cleanup:
    aow_map_free(&loaded);
    aow_free(delta);
    for (size_t i = 0; i < 2; ++i) {
        for (size_t j = 0; j < 4; ++j) aow_free(bytes[i][j]);
        if (mounts[i]) aow_vfs_destroy(mounts[i]);
    }
    aow_free(mod_dir);
    aow_free(mod_zip);
    aow_editor_free(&ed);
    aow_ruleset_free(&base);
    return ok;
}

static bool real_overrides_match(const aow_ruleset_t *r, const aow_ruleset_t *base)
{
    CHECK(r->mod_delta.documents == 1);
    CHECK(r->unit_count == base->unit_count && r->spell_count == base->spell_count &&
          r->race_count == base->race_count && r->item_count == base->item_count);
    CHECK(r->units[0].stats.hp == base->units[0].stats.hp + 25);
    CHECK(r->units[0].gold_cost == base->units[0].gold_cost + 50);
    CHECK(r->spells[0].cast_cost == base->spells[0].cast_cost + 10);
    CHECK(r->spells[0].damage == base->spells[0].damage + 7);
    CHECK(r->races[0].city_growth == base->races[0].city_growth + 5);
    CHECK(r->items[0].gold_cost == base->items[0].gold_cost + 100);
    CHECK(r->units[1].stats.hp == base->units[1].stats.hp);
    CHECK(r->spells[1].cast_cost == base->spells[1].cast_cost);
    return true;
cleanup:
    return false;
}

static bool check_real_exports(const char *data_dir)
{
    bool ok = false;
    aow_editor_t ed, loaded;
    aow_editor_init(&ed);
    aow_editor_init(&loaded);
    aow_ruleset_t real_base = {0}, mod_dir_rules = {0}, mod_zip_rules = {0};
    aow_vfs_t *vfs = aow_vfs_create();
    char *real_mod_dir = aow_path_join(scratch, "real-dir.aowmod");
    char *real_mod_zip = aow_path_join(scratch, "real.aowmod");
    uint8_t *data = NULL;
    size_t size = 0;
    CHECK(real_mod_dir && real_mod_zip && vfs);
    CHECK(aow_vfs_mount_dir(vfs, 0, "GOG", data_dir));
    CHECK(aow_ruleset_load(&real_base, vfs, false));
    CHECK(real_base.unit_count >= 2 && real_base.spell_count >= 2 &&
          real_base.race_count >= 1 && real_base.item_count >= 1);
    CHECK(aow_editor_set_base_ruleset(&ed, &real_base) && populate(&ed));
    aow_unit_def_t unit = real_base.units[0];
    aow_spell_def_t spell = real_base.spells[0];
    aow_race_def_t race = real_base.races[0];
    aow_item_def_t item = real_base.items[0];
    unit.stats.hp += 25;
    unit.gold_cost += 50;
    spell.cast_cost += 10;
    spell.damage += 7;
    race.city_growth += 5;
    item.gold_cost += 100;
    CHECK(aow_editor_edit_unit(&ed, unit.resource.id, &unit));
    CHECK(aow_editor_edit_spell(&ed, spell.id, &spell));
    CHECK(aow_editor_edit_race(&ed, race.resource.id, &race));
    CHECK(aow_editor_edit_item(&ed, item.id, &item));
    CHECK(aow_editor_export_aowmod_dir(&ed, &manifest, real_mod_dir, "real_mod_map"));
    CHECK(aow_editor_export_aowmod_zip(&ed, &manifest, real_mod_zip, "real_mod_map"));
    CHECK(aow_vfs_mount_dir(vfs, 10, manifest.id, real_mod_dir));
    CHECK(aow_ruleset_load(&mod_dir_rules, vfs, false));
    bool dir_ok = real_overrides_match(&mod_dir_rules, &real_base);
    CHECK(aow_vfs_unmount(vfs, 10));
    CHECK(aow_vfs_mount_zip(vfs, 10, manifest.id, real_mod_zip));
    CHECK(aow_ruleset_load(&mod_zip_rules, vfs, false));
    bool zip_ok = real_overrides_match(&mod_zip_rules, &real_base);
    CHECK(mod_zip_rules.canonical_hash == mod_dir_rules.canonical_hash);
    CHECK(read_entry(vfs, "Scenario/Custom/real_mod_map.hsm", &data, &size));
    CHECK(aow_editor_load_map_memory(&loaded, data, size));
    CHECK(loaded.map.canonical_hash == ed.map.canonical_hash);
    ok = dir_ok && zip_ok;
cleanup:
    aow_free(data);
    aow_free(real_mod_dir);
    aow_free(real_mod_zip);
    aow_editor_free(&loaded);
    aow_editor_free(&ed);
    aow_ruleset_free(&mod_zip_rules);
    aow_ruleset_free(&mod_dir_rules);
    aow_ruleset_free(&real_base);
    if (vfs) aow_vfs_destroy(vfs);
    return ok;
}

static bool test_aowmod_dir_and_zip_export_and_vfs_override(void)
{
    bool ok = check_exports();
    const char *data_dir = getenv("AOW_DATA_DIR");
    if (data_dir && *data_dir) {
        if (!check_real_exports(data_dir)) ok = false;
    } else {
        puts("SKIP GOG integration (AOW_DATA_DIR is unset or empty)");
    }
    return ok;
}

int main(void)
{
    const char *tmp = getenv("TMPDIR");
    char suffix[64];
    snprintf(suffix, sizeof suffix, "aow_l4_editor_test_%" PRIu64, aow_time_ns());
    scratch = aow_path_join(tmp ? tmp : "/srv/storage/tmp", suffix);
    if (!scratch || aow_path_exists(scratch)) {
        fprintf(stderr, "FAIL scratch path unavailable\n");
        aow_free(scratch);
        return 1;
    }
    bool ok = aow_mkdir_p(scratch);
    if (ok) {
#define RUN(test) do { bool passed = test(); \
    printf("%s %s\n", passed ? "PASS" : "FAIL", #test); \
    if (!passed) ok = false; \
} while (0)
        RUN(test_map_creation_and_brushes);
        RUN(test_caves_entities_and_validation);
        RUN(test_undo_redo_10_steps_and_ring64);
        RUN(test_hsm_scenario_roundtrip);
        RUN(test_rules_editing_and_delta_toml);
        RUN(test_aowmod_dir_and_zip_export_and_vfs_override);
#undef RUN
    } else {
        fprintf(stderr, "FAIL creating %s\n", scratch);
    }
    if (!aow_rmdir_recursive(scratch)) {
        fprintf(stderr, "FAIL removing %s\n", scratch);
        ok = false;
    }
    aow_free(scratch);
    return ok ? 0 : 1;
}
