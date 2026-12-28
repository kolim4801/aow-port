/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ai/aow_ai.h"
#include "rmg/aow_rmg.h"
#include "vfs/aow_vfs.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "%s:%d: %s\n", __func__, __LINE__, #x); \
    return false; \
} } while (0)

static void make_map(aow_map_t *map, int32_t width, int32_t height, uint8_t layers,
                     size_t units, size_t structures)
{
    aow_map_init(map);
    map->map_width = (uint8_t)width;
    map->map_height = (uint8_t)height;
    map->level_count = layers;
    for (uint8_t z = 0; z < layers; ++z) {
        aow_map_level_t *level = &map->levels[z];
        level->layer_index = z;
        level->width = (uint8_t)width;
        level->height = (uint8_t)height;
        level->hexes = aow_calloc((size_t)width * (size_t)height, sizeof(*level->hexes));
        if (!level->hexes) return;
        for (size_t i = 0; i < (size_t)width * (size_t)height; ++i) {
            level->hexes[i].terrain_id = 1;
            level->hexes[i].overlay_id = -1;
            level->hexes[i].road_id = -1;
            level->hexes[i].structure_index = -1;
            level->hexes[i].owner_id = -1;
        }
    }
    map->player_count = 2;
    map->players = aow_calloc(map->player_count, sizeof(*map->players));
    map->unit_count = units;
    map->units = units ? aow_calloc(units, sizeof(*map->units)) : NULL;
    map->structure_count = structures;
    map->structures = structures ? aow_calloc(structures, sizeof(*map->structures)) : NULL;
    if (!map->players || (units && !map->units) || (structures && !map->structures)) return;
    for (size_t i = 0; i < map->player_count; ++i) {
        map->players[i].player_id = (uint8_t)i;
        map->players[i].leader_unit_idx = -1;
        map->players[i].gold = 5000;
        map->players[i].mana = 5000;
        map->players[i].casting_limit = 1000;
        map->players[i].researching_spell_id = -1;
        map->players[i].is_ai = true;
        map->players[i].diplomacy[i] = AOW_DIPLOMACY_PEACE;
    }
    if (units > 0) {
        map->players[0].leader_unit_idx = 0;
        map->units[0].is_hero = true;
        map->units[0].is_leader = true;
        map->units[0].owner_player = 0;
        map->units[0].resource_id = 0;
        map->units[0].hp = 20;
        map->units[0].mp = 10;
    }
    if (units > 1) {
        map->players[1].leader_unit_idx = (int32_t)(units - 1);
        map->units[units - 1].is_hero = true;
        map->units[units - 1].is_leader = true;
        map->units[units - 1].owner_player = 1;
        map->units[units - 1].resource_id = 1;
        map->units[units - 1].x = (uint8_t)(width - 3);
        map->units[units - 1].y = (uint8_t)(height - 3);
        map->units[units - 1].hp = 20;
        map->units[units - 1].mp = 10;
    }
}

static bool init_sim(aow_sim_t *sim, const aow_map_t *map, const aow_ruleset_t *rules,
                     uint64_t seed)
{
    return aow_sim_init_from_map(sim, map, rules, seed, false);
}

static bool same_hash(const aow_sim_t *a, const aow_sim_t *b)
{
    uint8_t x[32], y[32];
    if (aow_sim_hash_fnv64(a) != aow_sim_hash_fnv64(b)) return false;
    aow_sim_hash_sha256(a, x);
    aow_sim_hash_sha256(b, y);
    return memcmp(x, y, sizeof(x)) == 0;
}

static void make_hostile(aow_map_t *map)
{
    /* Keep diplomacy from negotiating peace before the armies act. */
    map->players[0].alignment = AOW_ALIGN_PURE_GOOD;
    map->players[1].alignment = AOW_ALIGN_PURE_EVIL;
    map->players[0].diplomacy[1] = AOW_DIPLOMACY_WAR;
    map->players[1].diplomacy[0] = AOW_DIPLOMACY_WAR;
}

static bool run_pair(const aow_map_t *map, const aow_ruleset_t *rules, bool smart,
                     uint32_t turns, uint64_t seed)
{
    aow_sim_t a = {0}, b = {0};
    aow_ai_config_t cfg = aow_ai_config_defaults(smart);
    aow_ai_stats_t sa = {0}, sb = {0};
    CHECK(init_sim(&a, map, rules, seed));
    CHECK(init_sim(&b, map, rules, seed));
    CHECK(aow_ai_run_game_turns(&a, turns, &cfg, &sa));
    CHECK(aow_ai_run_game_turns(&b, turns, &cfg, &sb));
    CHECK(sa.turns_played > 0 && sb.turns_played > 0);
    CHECK(same_hash(&a, &b));
    aow_sim_free(&a);
    aow_sim_free(&b);
    return true;
}

static bool test_classic_determinism_and_tactics(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t a = {0}, b = {0};
    aow_ai_stats_t sa = {0}, sb = {0};
    aow_ai_config_t cfg = aow_ai_config_defaults(false);
    make_map(&map, 16, 16, 1, 4, 2);
    CHECK(map.players && map.units && map.structures && map.levels[0].hexes);
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    make_hostile(&map);
    map.structures[0].kind = AOW_STRUCTURE_CITY; map.structures[0].owner_player = 0;
    map.structures[0].x = 2; map.structures[0].y = 2;
    map.structures[1].kind = AOW_STRUCTURE_CITY; map.structures[1].owner_player = 1;
    map.structures[1].x = 13; map.structures[1].y = 13;
    map.units[1].owner_player = 0; map.units[1].resource_id = 0; map.units[1].x = 3; map.units[1].y = 2;
    map.units[2].owner_player = 1; map.units[2].resource_id = 1; map.units[2].x = 12; map.units[2].y = 13;
    CHECK(init_sim(&a, &map, &rules, UINT64_C(0x1360053)));
    CHECK(init_sim(&b, &map, &rules, UINT64_C(0x1360053)));
    a.players[0].unlocked_spells.bits[0] |= 1u;
    b.players[0].unlocked_spells.bits[0] |= 1u;
    CHECK(aow_ai_run_game_turns(&a, 6, &cfg, &sa));
    CHECK(aow_ai_run_game_turns(&b, 6, &cfg, &sb));
    CHECK(sa.turns_played > 0 && sa.commands_issued > 0 && sa.strategic_moves > 0);
    CHECK(same_hash(&a, &b));
    aow_sim_free(&a); aow_sim_free(&b);
    for (int smart = 0; smart < 2; ++smart) {
        aow_sim_t x = {0}, y = {0};
        aow_ai_config_t tc = aow_ai_config_defaults(smart != 0);
        aow_ai_stats_t tx = {0}, ty = {0};
        CHECK(init_sim(&x, &map, &rules, UINT64_C(91)));
        CHECK(init_sim(&y, &map, &rules, UINT64_C(91)));
        CHECK(aow_sim_combat_begin(&x, x.stacks[0].id, x.stacks[x.stack_count - 1].id, NULL));
        CHECK(aow_sim_combat_begin(&y, y.stacks[0].id, y.stacks[y.stack_count - 1].id, NULL));
        for (unsigned step = 0; step < 64 && x.battle.result == AOW_COMBAT_ONGOING; ++step) {
            int32_t side = (int32_t)(step & 1u);
            CHECK(aow_ai_play_tactical_turn(&x, side, &tc, &tx));
            CHECK(aow_ai_play_tactical_turn(&y, side, &tc, &ty));
        }
        CHECK(x.battle.result != AOW_COMBAT_ONGOING);
        CHECK(x.battle.result == y.battle.result && same_hash(&x, &y));
        aow_sim_free(&x); aow_sim_free(&y);
    }
    aow_ruleset_free(&rules); aow_map_free(&map);
    return true;
}

static bool test_blocked_gate_stress(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    make_map(&map, 12, 12, 1, 2, 1);
    CHECK(map.players && map.units && map.structures && map.levels[0].hexes);
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    make_hostile(&map);
    map.units[0].x = 1; map.units[0].y = 1;
    map.units[1].x = 9; map.units[1].y = 9; map.units[1].owner_player = 1;
    map.structures[0].kind = AOW_STRUCTURE_CITY; map.structures[0].owner_player = 1;
    map.structures[0].x = 10; map.structures[0].y = 10;
    for (unsigned d = 0; d < 6; ++d) {
        aow_hex_t n = aow_hex_neighbor((aow_hex_t){1, 1}, (aow_hex_direction_t)d);
        if (n.x >= 0 && n.y >= 0 && n.x < 12 && n.y < 12)
            map.levels[0].hexes[(size_t)n.y * 12u + (size_t)n.x].terrain_id = 7;
    }
    for (int smart = 0; smart < 2; ++smart) {
        aow_sim_t sim = {0};
        aow_ai_stats_t stats = {0};
        aow_ai_config_t cfg = aow_ai_config_defaults(smart != 0);
        CHECK(init_sim(&sim, &map, &rules, 7));
        aow_sim_pos_t from = {1, 1, 0};
        for (unsigned d = 0; d < 6; ++d) {
            aow_hex_t n = aow_hex_neighbor((aow_hex_t){1, 1}, (aow_hex_direction_t)d);
            aow_sim_pos_t to = {n.x, n.y, 0};
            CHECK(aow_sim_stack_move_cost(&sim, &sim.stacks[0], from, to) == AOW_MOVE_IMPASSABLE);
        }
        aow_sim_path_t path = {0};
        CHECK(!aow_sim_find_path(&sim, &sim.stacks[0], (aow_sim_pos_t){10, 10, 0}, &path));
        aow_free(path.steps);
        CHECK(aow_ai_play_strategic_turn(&sim, 0, &cfg, &stats));
        CHECK(stats.blocked_gate_recoveries == 1 && stats.strategic_moves == 0);
        aow_sim_free(&sim);
    }
    aow_ruleset_free(&rules); aow_map_free(&map);
    return true;
}

static bool test_smart_hero_leveling_and_gear(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t sim = {0};
    aow_ai_stats_t stats = {0};
    aow_ai_config_t cfg = aow_ai_config_defaults(true);
    make_map(&map, 16, 16, 1, 4, 0);
    CHECK(map.players && map.units && map.levels[0].hexes);
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    CHECK(rules.item_count == 1 && rules.items[0].slot == AOW_ITEM_HEAD);
    aow_item_def_t gear[] = {rules.items[0], rules.items[0], rules.items[0]};
    gear[0].bonuses.attack = 2;
    gear[1].id = gear[0].id + 1;
    gear[1].bonuses.resistance = 2;
    gear[2].id = gear[0].id + 2;
    gear[2].bonuses.mp = 4;
    aow_item_def_t *orig_items = rules.items;
    size_t orig_item_count = rules.item_count;
    void *orig_lookup = rules.lookup;
    rules.lookup = NULL;
    rules.items = gear;
    rules.item_count = 3;
    for (size_t i = 1; i < 3; ++i) {
        map.units[i].owner_player = 0; map.units[i].resource_id = 0;
        map.units[i].is_hero = true; map.units[i].x = (uint8_t)(2 + i); map.units[i].y = 2;
    }
    CHECK(init_sim(&sim, &map, &rules, 19));
    CHECK(sim.hero_count == 4);
    sim.heroes[1].sphere_count = 1;
    aow_unit_stats_t before[3];
    for (size_t i = 0; i < 3; ++i) {
        before[i] = sim.units[i].stats;
        sim.heroes[i].skill_points = 5;
        for (size_t j = 0; j < 3; ++j) sim.heroes[i].backpack[j] = gear[j].id;
    }
    CHECK(aow_ai_play_strategic_turn(&sim, 0, &cfg, &stats));
    CHECK(stats.hero_upgrades == 4 && stats.items_equipped == 3);
    /* Leader, battle mage and melee champion, excluding each item's bonus. */
    CHECK(sim.heroes[0].equipment[0] == gear[2].id);
    CHECK(sim.units[0].stats.mp == before[0].mp + gear[2].bonuses.mp + 2);
    CHECK(sim.heroes[1].equipment[0] == gear[1].id);
    CHECK(sim.units[1].stats.resistance == before[1].resistance + gear[1].bonuses.resistance + 1);
    CHECK(sim.heroes[2].equipment[0] == gear[0].id);
    CHECK(sim.units[2].stats.attack == before[2].attack + gear[0].bonuses.attack + 1);
    rules.items = orig_items;
    rules.item_count = orig_item_count;
    rules.lookup = orig_lookup;
    aow_sim_free(&sim); aow_ruleset_free(&rules); aow_map_free(&map);
    return true;
}

static bool test_smart_defensive_garrisoning(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t sim = {0};
    aow_ai_stats_t stats = {0};
    aow_ai_config_t cfg = aow_ai_config_defaults(true);
    make_map(&map, 20, 20, 1, 3, 1);
    CHECK(map.players && map.units && map.structures && map.levels[0].hexes);
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    make_hostile(&map);
    map.structures[0].kind = AOW_STRUCTURE_CITY; map.structures[0].owner_player = 0;
    map.structures[0].x = 5; map.structures[0].y = 5;
    map.units[0].x = 3; map.units[0].y = 5;
    map.units[1].owner_player = 0; map.units[1].resource_id = 0; map.units[1].x = 12; map.units[1].y = 5;
    map.units[2].owner_player = 1; map.units[2].resource_id = 1; map.units[2].x = 6; map.units[2].y = 5;
    CHECK(init_sim(&sim, &map, &rules, 21));
    CHECK(aow_ai_play_strategic_turn(&sim, 0, &cfg, &stats));
    CHECK(stats.smart_garrison_shifts > 0);
    aow_sim_free(&sim); aow_ruleset_free(&rules); aow_map_free(&map);
    return true;
}

static bool test_smart_siege_coordination(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    make_map(&map, 18, 18, 1, 2, 1);
    CHECK(map.players && map.units && map.structures && map.levels[0].hexes);
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    make_hostile(&map);
    map.structures[0].kind = AOW_STRUCTURE_CITY; map.structures[0].owner_player = 1;
    map.structures[0].x = 9; map.structures[0].y = 9;
    map.structures[0].walls = AOW_WALL_STONE;
    for (int extra = 0; extra < 2; ++extra) {
        aow_sim_t sim = {0};
        aow_ai_stats_t stats = {0};
        aow_ai_config_t cfg = aow_ai_config_defaults(true);
        map.unit_count = extra ? 3u : 2u;
        if (extra) {
            map.units = aow_realloc(map.units, 3u * sizeof(*map.units));
            CHECK(map.units);
            memset(&map.units[2], 0, sizeof(map.units[2]));
            map.units[2].owner_player = 0; map.units[2].resource_id = 0;
            map.units[2].x = 9; map.units[2].y = 10;
        }
        map.units[0].x = 8; map.units[0].y = 9;
        map.units[1].x = 9; map.units[1].y = 9;
        CHECK(init_sim(&sim, &map, &rules, 27));
        CHECK(sim.cities[0].wall_hp > 0);
        CHECK(aow_ai_play_strategic_turn(&sim, 0, &cfg, &stats));
        if (!extra) CHECK(stats.smart_siege_waits > 0 && stats.battles_fought == 0);
        else CHECK(stats.battles_fought > 0 || stats.sieges > 0);
        aow_sim_free(&sim);
    }
    aow_ruleset_free(&rules); aow_map_free(&map);
    return true;
}

static bool test_smart_spell_synergy_and_logistics(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t sim = {0};
    aow_ai_stats_t stats = {0};
    aow_ai_config_t cfg = aow_ai_config_defaults(true);
    make_map(&map, 18, 18, 1, 2, 3);
    CHECK(map.players && map.units && map.structures && map.levels[0].hexes);
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    make_hostile(&map);
    map.structures[0].kind = AOW_STRUCTURE_CITY; map.structures[0].owner_player = 0;
    map.structures[0].x = 3; map.structures[0].y = 3; map.structures[0].city_size = 1;
    map.structures[1].kind = AOW_STRUCTURE_CITY; map.structures[1].owner_player = 1;
    map.structures[1].x = 14; map.structures[1].y = 14;
    map.structures[2].kind = AOW_STRUCTURE_PRODUCTION; map.structures[2].owner_player = 255;
    map.structures[2].x = 5; map.structures[2].y = 3;
    map.units[1].owner_player = 1; map.units[1].resource_id = 1; map.units[1].x = 13; map.units[1].y = 14;
    CHECK(init_sim(&sim, &map, &rules, 33));
    /* Research indexes the spell table. Enchantments use the resource ID. */
    CHECK(rules.spell_count == 1);
    const size_t idx = 0;
    sim.players[0].unlocked_spells.bits[idx / 8] |= 1u << (idx % 8);
    sim.players[0].mana = 10000; sim.players[0].casting_points = 1000;
    rules.spells[idx].category = AOW_SPELL_CITY;
    sim.cities[1].active_spells.bits[idx / 8] |= 1u << (idx % 8);
    CHECK(aow_ai_play_strategic_turn(&sim, 0, &cfg, &stats));
    CHECK(stats.smart_synergy_casts > 0 && stats.dispels > 0 && stats.city_upgrades > 0);
    aow_sim_free(&sim); aow_ruleset_free(&rules); aow_map_free(&map);
    return true;
}

static bool test_classic_vs_smart_tournament_and_rmg(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    make_map(&map, 24, 24, 1, 4, 2);
    CHECK(map.players && map.units && map.structures && map.levels[0].hexes);
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    make_hostile(&map);
    map.structures[0].kind = AOW_STRUCTURE_CITY; map.structures[0].owner_player = 0;
    map.structures[0].x = 3; map.structures[0].y = 3;
    map.structures[1].kind = AOW_STRUCTURE_CITY; map.structures[1].owner_player = 1;
    map.structures[1].x = 20; map.structures[1].y = 20;
    map.units[1].owner_player = 0; map.units[1].resource_id = 0; map.units[1].x = 4; map.units[1].y = 3;
    map.units[2].owner_player = 1; map.units[2].resource_id = 1; map.units[2].x = 19; map.units[2].y = 20;
    CHECK(run_pair(&map, &rules, false, 8, 42));
    aow_sim_t match = {0};
    CHECK(init_sim(&match, &map, &rules, 42));
    unsigned played[2] = {0};
    for (int ply = 0; ply < 16 && !match.game_over; ++ply) {
        int side = ply % 2;
        aow_ai_config_t cfg = aow_ai_config_defaults(side == 1);
        aow_ai_stats_t stats = {0};
        CHECK(match.active_player == side);
        CHECK(aow_ai_play_strategic_turn(&match, side, &cfg, &stats));
        CHECK(stats.turns_played == 1);
        ++played[side];
    }
    CHECK(played[0] > 0 && played[1] > 0);
    aow_sim_free(&match);
    aow_rmg_config_t rc;
    aow_rmg_config_defaults(&rc);
    rc.width = 24; rc.height = 24; rc.num_layers = 3; rc.num_players = 2;
    rc.symmetric_mp = true; rc.seed = 42;
    aow_map_t generated = {0};
    CHECK(aow_rmg_generate(&rc, &rules, &generated, NULL));
    CHECK(run_pair(&generated, &rules, false, 6, 42));
    CHECK(run_pair(&generated, &rules, true, 6, 42));
    aow_map_free(&generated); aow_ruleset_free(&rules); aow_map_free(&map);
    return true;
}

static bool test_owner_corpus(void)
{
    const char *dir = getenv("AOW_DATA_DIR");
    if (!dir || !*dir) {
        puts("[SKIP] owner corpus (AOW_DATA_DIR unset)");
        return true;
    }
    const char *paths[] = {"Scenario/Custom/Tutorial.hsm", "Scenario/Campaign/Elf1.csm"};
    aow_vfs_t *vfs = aow_vfs_create();
    aow_ruleset_t rules = {0};
    CHECK(vfs && aow_vfs_mount_dir(vfs, 0, "owner", dir));
    CHECK(aow_ruleset_load(&rules, vfs, false));
    for (size_t i = 0; i < sizeof(paths) / sizeof(paths[0]); ++i) {
        uint8_t *data = NULL;
        size_t size = 0;
        aow_map_t map = {0};
        CHECK(aow_vfs_read_file(vfs, paths[i], 0, &data, &size, NULL));
        bool loaded = aow_map_load_hsm_memory(data, size, &map);
        aow_free(data);
        CHECK(loaded);
        CHECK(aow_ai_prepare_match(&map));
        for (int smart = 0; smart < 2; ++smart)
            CHECK(run_pair(&map, &rules, smart != 0, 10, UINT64_C(0x1360053)));
        aow_map_free(&map);
    }
    aow_ruleset_free(&rules); aow_vfs_destroy(vfs);
    return true;
}

static bool test_diplomacy_offers(void)
{
    aow_map_t map = {0};
    aow_sim_t sim = {0}, copy = {0}, restored = {0};
    aow_ai_config_t cfg = aow_ai_config_defaults(false);
    uint8_t *snapshot = NULL;
    size_t size = 0;
    make_map(&map, 8, 8, 1, 2, 0);
    CHECK(map.players && map.levels[0].hexes && map.units);
    make_hostile(&map);
    CHECK(init_sim(&sim, &map, NULL, 42));
    aow_sim_cmd_t cmd = {.kind=AOW_CMD_DIPLO_OFFER, .player=0, .target_id=1,
        .value=AOW_DIPLO_OFFER_TRIBUTE_GOLD, .argument=50};
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(sim.diplo_offer_count == 1 && sim.diplo_offers[0].pending);
    int32_t gold0 = sim.players[0].gold, gold1 = sim.players[1].gold;
    sim.active_player = 1;
    cmd = (aow_sim_cmd_t){.kind=AOW_CMD_DIPLO_RESPOND, .player=1,
        .target_id=sim.diplo_offers[0].id, .argument=1};
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(sim.players[0].gold == gold0-50 && sim.players[1].gold == gold1+50);
    CHECK(sim.players[0].diplomacy[1] == AOW_DIPLOMACY_PEACE &&
          sim.players[1].diplomacy[0] == AOW_DIPLOMACY_PEACE && !sim.diplo_offers[0].pending);
    sim.active_player = 0;
    cmd = (aow_sim_cmd_t){.kind=AOW_CMD_DIPLO_OFFER, .player=0, .target_id=1,
        .value=AOW_DIPLO_OFFER_PEACE};
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    sim.active_player = 1;
    CHECK(aow_sim_snapshot_export(&sim, &snapshot, &size));
    CHECK(size >= 12 && snapshot[8] == 8 && snapshot[9] == 0 && snapshot[10] == 0 && snapshot[11] == 0);
    CHECK(aow_sim_snapshot_import(&restored, snapshot, size, NULL));
    CHECK(restored.diplo_offer_count == sim.diplo_offer_count &&
          restored.next_offer_id == sim.next_offer_id);
    for (size_t i = 0; i < sim.diplo_offer_count; ++i) {
        const aow_diplo_offer_t *a = &sim.diplo_offers[i], *b = &restored.diplo_offers[i];
        CHECK(a->id == b->id && a->turn_sent == b->turn_sent && a->from_player == b->from_player &&
              a->to_player == b->to_player && a->amount == b->amount && a->kind == b->kind &&
              a->pending == b->pending);
    }
    CHECK(aow_sim_hash_fnv64(&sim) == aow_sim_hash_fnv64(&restored));
    CHECK(aow_sim_snapshot_import(&copy, snapshot, size, NULL));
    CHECK(aow_ai_play_strategic_turn(&sim, 1, &cfg, NULL));
    CHECK(aow_ai_play_strategic_turn(&copy, 1, &cfg, NULL));
    CHECK(!sim.diplo_offers[1].pending && !copy.diplo_offers[1].pending);
    CHECK(aow_sim_hash_fnv64(&sim) == aow_sim_hash_fnv64(&copy));
    aow_free(snapshot);
    aow_sim_free(&sim); aow_sim_free(&copy); aow_sim_free(&restored); aow_map_free(&map);
    return true;
}

static bool test_smart_tactical_dispel_mindctrl_earthquake(void)
{
    aow_map_t map;
    aow_sim_t sim = {0};
    aow_spell_def_t spells[] = {
        {.id = 10, .category = AOW_SPELL_COMBAT, .sphere = 0, .cast_cost = 4, .power = 99, .description = "Dispel"},
        {.id = 11, .category = AOW_SPELL_COMBAT, .sphere = 0, .cast_cost = 5, .power = 99, .description = "Charm"},
        {.id = 12, .category = AOW_SPELL_COMBAT, .sphere = 3, .cast_cost = 6, .power = 99, .damage = 8, .description = "Earthquake"}
    };
    aow_ruleset_t rules = {.spells = spells, .spell_count = 3};
    aow_map_init(&map);
    map.map_width = 8; map.map_height = 8; map.level_count = 1;
    map.levels[0].width = 8; map.levels[0].height = 8;
    map.levels[0].hexes = aow_calloc(64, sizeof(*map.levels[0].hexes));
    CHECK(map.levels[0].hexes);
    for (size_t i = 0; i < 64; ++i) {
        map.levels[0].hexes[i].terrain_id = 1;
        map.levels[0].hexes[i].overlay_id = -1;
        map.levels[0].hexes[i].road_id = -1;
        map.levels[0].hexes[i].structure_index = -1;
        map.levels[0].hexes[i].owner_id = -1;
    }
    map.player_count = 2;
    map.players = aow_calloc(2, sizeof(*map.players));
    map.unit_count = 4;
    map.units = aow_calloc(4, sizeof(*map.units));
    CHECK(map.players && map.units);
    for (size_t i = 0; i < 2; ++i) {
        map.players[i].player_id = (uint8_t)i;
        map.players[i].gold = 500; map.players[i].mana = 100; map.players[i].casting_limit = 100;
        map.players[i].researching_spell_id = -1;
    }
    map.units[0] = (aow_map_unit_t){.owner_player = 0, .x = 2, .y = 2, .hp = 20, .mp = 20, .is_leader = true};
    map.units[1] = (aow_map_unit_t){.owner_player = 0, .x = 2, .y = 2, .hp = 20, .mp = 20};
    map.units[2] = (aow_map_unit_t){.owner_player = 1, .x = 4, .y = 4, .hp = 20, .mp = 20, .is_leader = true};
    map.units[3] = (aow_map_unit_t){.owner_player = 1, .x = 4, .y = 4, .hp = 20, .mp = 20};
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 7, false));
    sim.players[0].unlocked_spells.bits[0] = 0x07;
    CHECK(aow_sim_combat_begin(&sim, 0, 1, NULL));
    sim.battle.active_side = 0; sim.battle.active_unit_index = 0;
    sim.units[1].tactical_status = AOW_TC_ST_PARALYZED;
    sim.units[3].stats.resistance = 0;
    aow_sim_cmd_t cmd = aow_ai_tactics(&sim, true);
    CHECK(cmd.kind == AOW_CMD_TACTICAL_CAST && cmd.value == 10 && cmd.target_id == sim.units[1].id);
    sim.units[1].tactical_status = 0;
    sim.battle.wall_hp = 10;
    sim.players[0].unlocked_spells.bits[0] = 0x04; /* Earthquake only */
    cmd = aow_ai_tactics(&sim, true);
    CHECK(cmd.kind == AOW_CMD_TACTICAL_CAST && cmd.value == 12);
    sim.battle.wall_hp = 0;
    sim.players[0].unlocked_spells.bits[0] = 0x02; /* Charm only */
    cmd = aow_ai_tactics(&sim, true);
    CHECK(cmd.kind == AOW_CMD_TACTICAL_CAST && cmd.value == 11 && cmd.target_id == sim.units[3].id);
    aow_sim_free(&sim);
    aow_map_free(&map);
    return true;
}

static bool test_ai_track8_abilities_and_diplomacy(void)
{
    aow_map_t map = {0};
    aow_ruleset_t rules = {0};
    aow_sim_t sim = {0};
    map.level_count = 1; map.map_width = map.map_height = 8;
    map.levels[0].width = map.levels[0].height = 8;
    map.levels[0].hexes = aow_calloc(64, sizeof(*map.levels[0].hexes));
    CHECK(map.levels[0].hexes);
    for (int i = 0; i < 64; ++i) { map.levels[0].hexes[i].terrain_id = 1; map.levels[0].hexes[i].overlay_id = -1; map.levels[0].hexes[i].road_id = -1; }
    map.player_count = 2;
    map.players = aow_calloc(2, sizeof(*map.players));
    map.unit_count = 3;
    map.units = aow_calloc(3, sizeof(*map.units));
    CHECK(map.players && map.units);
    for (int i = 0; i < 2; ++i) {
        map.players[i].player_id = i; map.players[i].status = 1; map.players[i].gold = 200; map.players[i].mana = 100;
        map.players[i].diplomacy[1 - i] = AOW_DIPLOMACY_WAR;
        map.players[i].researching_spell_id = -1;
    }
    map.players[1].is_ai = true;
    map.units[0] = (aow_map_unit_t){.owner_player = 0, .x = 2, .y = 2, .hp = 20, .mp = 20, .is_leader = true};
    map.units[1] = (aow_map_unit_t){.owner_player = 1, .x = 3, .y = 2, .hp = 20, .mp = 20, .is_leader = true};
    map.units[2] = (aow_map_unit_t){.owner_player = 1, .x = 3, .y = 2, .hp = 20, .mp = 20};
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    aow_ability_def_t *orig_ab = rules.abilities; size_t orig_ab_n = rules.ability_count;
    aow_ability_def_t custom_ab[1] = {{.id = 0, .description = "Healing Touch"}};
    rules.abilities = custom_ab; rules.ability_count = 1;
    aow_item_def_t *orig_it = rules.items; size_t orig_it_n = rules.item_count;
    void *orig_lookup = rules.lookup;
    rules.lookup = NULL;
    aow_item_def_t custom_it[1] = {{.id = 300, .slot = AOW_ITEM_SCROLL, .name = "Scroll"}};
    rules.items = custom_it; rules.item_count = 1;
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 17, false));
    aow_free(sim.units[1].abilities.bits);
    sim.units[1].abilities.bits = aow_calloc(1, 1);
    sim.units[1].abilities.bit_count = 8;
    sim.units[1].abilities.bits[0] = 1u;
    sim.units[2].max_hp = 20; sim.units[2].hp = 5;
    CHECK(aow_sim_combat_begin(&sim, 0, 1, NULL));
    sim.battle.active_side = 1; sim.battle.active_unit_index = 0;
    sim.battle.defender.positions[0] = (aow_sim_pos_t){10, 10, 0};
    sim.battle.defender.positions[1] = (aow_sim_pos_t){10, 11, 0};
    aow_sim_cmd_t cmd = aow_ai_tactics(&sim, true);
    CHECK(cmd.kind == AOW_CMD_TACTICAL_ABILITY && cmd.value == 0 && cmd.target_id == sim.units[2].id);
    CHECK(aow_sim_combat_end(&sim, AOW_COMBAT_DRAW));
    /* AI accepts incoming gift item and uses hero scroll on its turn */
    sim.units[1].hero_index = 0;
    sim.hero_count = 1;
    memset(&sim.heroes[0], 0, sizeof(sim.heroes[0]));
    sim.heroes[0].unit_id = sim.units[1].id;
    for (int k = 0; k < AOW_SIM_EQUIPMENT_SLOTS; ++k) sim.heroes[0].equipment[k] = -1;
    for (int k = 0; k < AOW_SIM_BACKPACK_SLOTS; ++k) sim.heroes[0].backpack[k] = -1;
    sim.heroes[0].backpack[0] = 300;
    sim.active_player = 0;
    sim.players[0].unlocked_spells.bits[0] |= 1u;
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_DIPLO_OFFER, .player = 0,
        .target_id = 1, .value = AOW_DIPLO_OFFER_TRADE_SPELL, .argument = rules.spells[0].id}));
    sim.active_player = 1;
    aow_ai_config_t cfg = aow_ai_config_defaults(true);
    CHECK(aow_ai_play_strategic_turn(&sim, 1, &cfg, NULL));
    CHECK(sim.heroes[0].backpack[0] == -1);
    CHECK((sim.players[1].unlocked_spells.bits[0] & 1u) != 0);
    rules.lookup = orig_lookup;
    rules.abilities = orig_ab; rules.ability_count = orig_ab_n;
    rules.items = orig_it; rules.item_count = orig_it_n;
    aow_sim_free(&sim); aow_ruleset_free(&rules); aow_map_free(&map);
    return true;
}

static bool test_ai_track9_diplo_and_global(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t sim = {0};
    make_map(&map, 8, 8, 1, 2, 0);
    CHECK(map.players && map.levels[0].hexes && map.units);
    make_hostile(&map);
    map.players[0].alignment = AOW_ALIGN_GOOD;
    map.players[1].alignment = AOW_ALIGN_NEUTRAL;
    map.players[1].is_ai = true;
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    CHECK(init_sim(&sim, &map, &rules, 77));
    /* AI responds to THREATEN & IMPERSONATE offers cleanly */
    sim.active_player = 0;
    sim.players[1].gold = 200;
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_DIPLO_OFFER, .player = 0,
        .target_id = 1, .value = AOW_DIPLO_OFFER_THREATEN, .argument = 50}));
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_DIPLO_OFFER, .player = 0,
        .target_id = 1, .value = AOW_DIPLO_OFFER_IMPERSONATE, .argument = 0}));
    sim.active_player = 1;
    aow_ai_config_t cfg = aow_ai_config_defaults(false);
    CHECK(aow_ai_play_strategic_turn(&sim, 1, &cfg, NULL));
    CHECK(!sim.diplo_offers[0].pending && !sim.diplo_offers[1].pending);
    aow_sim_free(&sim); aow_ruleset_free(&rules); aow_map_free(&map);
    return true;
}

static bool test_ai_track13_death_and_destruct(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t sim = {0};
    make_map(&map, 8, 8, 1, 4, 0);
    CHECK(map.players && map.levels[0].hexes && map.units);
    make_hostile(&map);
    map.units[0] = (aow_map_unit_t){.owner_player = 0, .x = 1, .y = 1, .hp = 20, .mp = 20};
    map.units[1] = (aow_map_unit_t){.owner_player = 0, .x = 1, .y = 1, .hp = 20, .mp = 20};
    map.units[2] = (aow_map_unit_t){.owner_player = 1, .x = 2, .y = 1, .hp = 20, .mp = 20};
    map.units[3] = (aow_map_unit_t){.owner_player = 1, .x = 2, .y = 1, .hp = 20, .mp = 20};
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    static const char *const ab_names[3] = {"Invoke Death", "Self Destruct", "Undead"};
    aow_ability_def_t *orig_ab = rules.abilities;
    size_t orig_ab_n = rules.ability_count;
    void *orig_lookup = rules.lookup;
    rules.lookup = NULL;
    aow_ability_def_t custom_ab[3] = {0};
    for (int i = 0; i < 3; ++i) { custom_ab[i].id = i; custom_ab[i].description = ab_names[i]; }
    rules.abilities = custom_ab;
    rules.ability_count = 3;
    CHECK(init_sim(&sim, &map, &rules, 131));
    for (int i = 0; i < 4; ++i) {
        aow_free(sim.units[i].abilities.bits);
        sim.units[i].abilities.bits = aow_calloc(1, 1);
        CHECK(sim.units[i].abilities.bits != NULL);
        sim.units[i].abilities.bit_count = 8;
        sim.units[i].max_hp = 20;
        sim.units[i].hp = 20;
        sim.units[i].stats = (aow_unit_stats_t){20, 20, 6, 4, 5, 0};
    }
    sim.units[0].abilities.bits[0] = (1u << 0); /* Invoke Death */
    sim.units[1].abilities.bits[0] = (1u << 1); /* Self Destruct */
    sim.units[2].abilities.bits[0] = (1u << 2); /* Undead (must be skipped by Invoke Death) */
    CHECK(aow_sim_combat_begin(&sim, 0, 1, NULL));
    sim.battle.attacker.positions[0] = (aow_sim_pos_t){10, 10, 0};
    sim.battle.attacker.positions[1] = (aow_sim_pos_t){10, 11, 0};
    sim.battle.defender.positions[0] = (aow_sim_pos_t){11, 10, 0}; /* Undead */
    sim.battle.defender.positions[1] = (aow_sim_pos_t){11, 11, 0}; /* Living */
    sim.battle.active_side = 0;
    sim.units[0].acted = false; sim.units[1].acted = true;
    aow_sim_cmd_t cmd = aow_ai_tactics(&sim, false);
    CHECK(cmd.kind == AOW_CMD_TACTICAL_ABILITY && cmd.value == 9 && cmd.target_id == sim.units[3].id);
    /* Self Destruct triggers when >= 2 living enemies are adjacent and ally is alive */
    sim.battle.attacker.positions[1] = (aow_sim_pos_t){10, 10, 0};
    sim.battle.attacker.positions[0] = (aow_sim_pos_t){5, 5, 0};
    sim.battle.defender.positions[0] = (aow_sim_pos_t){11, 10, 0};
    sim.battle.defender.positions[1] = (aow_sim_pos_t){10, 11, 0};
    sim.units[0].acted = true; sim.units[1].acted = false;
    cmd = aow_ai_tactics(&sim, false);
    CHECK(cmd.kind == AOW_CMD_TACTICAL_ABILITY && cmd.value == 10 && cmd.actor_id == sim.units[1].id);
    rules.lookup = orig_lookup;
    rules.abilities = orig_ab;
    rules.ability_count = orig_ab_n;
    aow_sim_free(&sim); aow_ruleset_free(&rules); aow_map_free(&map);
    return true;
}

static bool test_ai_track14_dragon_breath(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t sim = {0};
    make_map(&map, 8, 8, 1, 3, 0);
    CHECK(map.players && map.levels[0].hexes && map.units);
    make_hostile(&map);
    map.units[1] = map.units[2];
    map.units[1].is_hero = false;
    map.units[1].is_leader = false;
    CHECK(aow_ruleset_init_synthetic(&rules, false));

    void *orig_lookup = rules.lookup;
    aow_ability_def_t *orig_abilities = rules.abilities;
    size_t orig_ability_count = rules.ability_count;
    aow_ability_def_t fire_breath = {.id = 0, .description = "Fire Breath"};
    rules.lookup = NULL;
    rules.abilities = &fire_breath;
    rules.ability_count = 1;
    CHECK(init_sim(&sim, &map, &rules, 141));
    aow_sim_unit_t *attacker = &sim.units[0];
    aow_free(attacker->abilities.bits);
    attacker->abilities.bits = aow_calloc(1, 1);
    CHECK(attacker->abilities.bits);
    attacker->abilities.bits[0] = 1;
    attacker->abilities.bit_count = 8;
    CHECK(aow_sim_combat_begin(&sim, 0, 1, NULL));
    CHECK(sim.battle.defender.unit_count == 2);

    aow_hex_t tiles[32];
    CHECK(aow_combat_breath_mask((aow_hex_t){10, 10}, AOW_HEX_SE, tiles, 32) >= 6);
    sim.battle.attacker.positions[0] = (aow_sim_pos_t){10, 10, 0};
    sim.battle.defender.positions[0] = (aow_sim_pos_t){tiles[4].x, tiles[4].y, 0};
    sim.battle.defender.positions[1] = (aow_sim_pos_t){tiles[5].x, tiles[5].y, 0};
    sim.units[1].hp = 15;
    sim.units[2].hp = 20;
    aow_sim_cmd_t cmd = aow_ai_tactics(&sim, false);
    CHECK(cmd.kind == AOW_CMD_TACTICAL_ABILITY && cmd.value == 8);
    CHECK(cmd.target_id == sim.units[2].id);
    CHECK(aow_sim_exec_cmd(&sim, &cmd));

    rules.lookup = orig_lookup;
    rules.abilities = orig_abilities;
    rules.ability_count = orig_ability_count;
    aow_sim_free(&sim);
    aow_ruleset_free(&rules);
    aow_map_free(&map);
    return true;
}

static bool test_ai_track18_parity_and_spells(void)
{
    enum { PLAIN, PHYSICAL_IMMUNE, FIRE_IMMUNE, BOULDER, UNIT_COUNT };
    enum { FIREBALL, PARALYZE, CITY_SPY };
    const uint8_t physical_immunity = 1u << 0;
    const uint8_t fire_immunity = 1u << 1;
    const uint8_t hurl_boulder = 1u << 2;
    aow_ability_def_t abilities[] = {
        {.id = 0, .description = "Physical Immunity"},
        {.id = 1, .description = "Fire Immunity"},
        {.id = 2, .description = "Hurl Boulder"}
    };
    aow_spell_def_t spells[] = {
        [FIREBALL] = {.id = 80, .sphere = AOW_SPHERE_FIRE, .category = AOW_SPELL_COMBAT,
                      .cast_cost = 5, .damage = 8, .power = 12, .description = "Fireball"},
        [PARALYZE] = {.id = 81, .sphere = AOW_SPHERE_AIR, .category = AOW_SPELL_COMBAT,
                      .cast_cost = 5, .damage = 0, .power = 14, .description = "Paralyze"},
        [CITY_SPY] = {.id = 82, .sphere = AOW_SPHERE_COSMOS, .category = AOW_SPELL_CITY,
                      .cast_cost = 5, .power = 10, .description = "City Spy"}
    };
    aow_unit_def_t custom_units[UNIT_COUNT] = {0};
    aow_ruleset_t rules = {0};
    aow_map_t map = {0};
    aow_sim_t sim = {0};
    bool ok = false;

    CHECK(aow_ruleset_init_synthetic(&rules, false));
    const aow_ruleset_t saved_rules = rules;
    for (int i = 0; i < UNIT_COUNT; ++i) {
        custom_units[i] = rules.units[0];
        custom_units[i].resource.id = i;
        custom_units[i].stats = (aow_unit_stats_t){30, 20, 10, 4, 6, 3};
    }
    custom_units[PHYSICAL_IMMUNE].abilities = (aow_ability_set_t){.bit_count = 8, .bits = &physical_immunity};
    custom_units[FIRE_IMMUNE].abilities = (aow_ability_set_t){.bit_count = 8, .bits = &fire_immunity};
    custom_units[BOULDER].abilities = (aow_ability_set_t){.bit_count = 8, .bits = &hurl_boulder};
    rules.units = custom_units;
    rules.unit_count = UNIT_COUNT;
    rules.lookup = NULL;
    rules.abilities = abilities;
    rules.ability_count = sizeof abilities / sizeof abilities[0];
    rules.spells = spells;
    rules.spell_count = sizeof spells / sizeof spells[0];

#define TRACK18_CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "%s:%d: %s\n", __func__, __LINE__, #x); \
    goto cleanup; \
} } while (0)

    make_map(&map, 16, 16, 1, 4, 2);
    if (!map.players) map.player_count = 0;
    if (!map.units) map.unit_count = 0;
    if (!map.structures) map.structure_count = 0;
    TRACK18_CHECK(map.players && map.units && map.structures && map.levels[0].hexes);
    make_hostile(&map);
    map.players[0].mana = 50;
    map.players[0].casting_limit = 50;
    map.structures[0] = (aow_map_structure_t){.kind = AOW_STRUCTURE_CITY, .owner_player = 0, .x = 1, .y = 1};
    map.structures[1] = (aow_map_structure_t){.kind = AOW_STRUCTURE_CITY, .owner_player = 1, .x = 5, .y = 5};
    const aow_map_unit_t attacker = {.owner_player = 0, .x = 1, .y = 1, .resource_id = PLAIN};
    const aow_map_unit_t defender = {.owner_player = 1, .x = 5, .y = 5, .resource_id = PLAIN};
    const aow_sim_pos_t attack_pos = {10, 10, 0};
    const aow_sim_pos_t defend_pos = {10, 14, 0};
    map.units[0] = map.units[1] = attacker;
    map.units[2] = map.units[3] = defender;

    /* A wounded adjacent defender would be a finishing target without immunity. */
    map.units[2].resource_id = PHYSICAL_IMMUNE;
    map.units[2].hp = 5;
    TRACK18_CHECK(init_sim(&sim, &map, &rules, 180));
    TRACK18_CHECK(aow_sim_combat_begin(&sim, 0, 1, NULL));
    sim.battle.attacker.positions[0] = attack_pos;
    sim.battle.attacker.positions[1] = (aow_sim_pos_t){5, 5, 0};
    sim.battle.defender.positions[0] = (aow_sim_pos_t){11, 10, 0};
    sim.battle.defender.positions[1] = (aow_sim_pos_t){10, 11, 0};
    aow_sim_cmd_t cmd = aow_ai_tactics(&sim, true);
    TRACK18_CHECK(cmd.kind == AOW_CMD_TACTICAL_ATTACK && cmd.target_id == sim.units[3].id);

    /* Splash makes the two high-defense targets worth casting on. */
    map.units[1] = map.units[2] = defender;
    map.units[1].resource_id = FIRE_IMMUNE;
    map.units[1].hp = 1;
    map.units[1].damage_bonus = 6;
    map.units[2].defense_bonus = map.units[3].defense_bonus = 9;
    TRACK18_CHECK(init_sim(&sim, &map, &rules, 180));
    TRACK18_CHECK(aow_sim_combat_begin(&sim, 0, 1, NULL));
    sim.players[0].unlocked_spells.bits[0] = 1u << FIREBALL;
    sim.battle.attacker.positions[0] = attack_pos;
    sim.battle.defender.positions[0] = (aow_sim_pos_t){14, 10, 0};
    sim.battle.defender.positions[1] = defend_pos;
    sim.battle.defender.positions[2] = (aow_sim_pos_t){10, 15, 0};
    cmd = aow_ai_tactics(&sim, true);
    TRACK18_CHECK(cmd.kind == AOW_CMD_TACTICAL_CAST && cmd.value == 80);
    TRACK18_CHECK(cmd.target_id == sim.units[2].id || cmd.target_id == sim.units[3].id);

    /* The same Fireball setup must produce a legal fallback under the shell. */
    sim.cities[1].named_enchantments = AOW_CITY_ANTI_MAGIC_SHELL;
    cmd = aow_ai_tactics(&sim, true);
    TRACK18_CHECK(cmd.kind != AOW_CMD_TACTICAL_CAST);
    TRACK18_CHECK(aow_sim_exec_cmd(&sim, &cmd));

    map.unit_count = 2;
    map.players[1].leader_unit_idx = 1;
    map.units[1] = defender;
    TRACK18_CHECK(init_sim(&sim, &map, &rules, 180));
    TRACK18_CHECK(aow_sim_combat_begin(&sim, 0, 1, NULL));
    sim.players[0].unlocked_spells.bits[0] = 1u << PARALYZE;
    sim.battle.attacker.positions[0] = attack_pos;
    sim.battle.defender.positions[0] = defend_pos;
    sim.units[0].mp = 0;
    sim.units[1].stats.resistance = 0;
    cmd = aow_ai_tactics(&sim, true);
    TRACK18_CHECK(cmd.kind == AOW_CMD_TACTICAL_CAST && cmd.value == 81 &&
                  cmd.target_id == sim.units[1].id);

    map.units[0].resource_id = BOULDER;
    TRACK18_CHECK(init_sim(&sim, &map, &rules, 180));
    TRACK18_CHECK(aow_sim_combat_begin(&sim, 0, 1, NULL));
    sim.battle.attacker.positions[0] = attack_pos;
    sim.battle.defender.positions[0] = defend_pos;
    sim.battle.wall_type = AOW_WALL_STONE;
    sim.battle.wall_hp = sim.battle.wall_max_hp = 13;
    sim.battle.wall_hp_grid[12][10] = sim.battle.wall_max_hp_grid[12][10] = 13;
    sim.battle.obstacle[12][10] = AOW_TC_OBS_WALL;
    cmd = aow_ai_tactics(&sim, true);
    TRACK18_CHECK(cmd.kind == AOW_CMD_TACTICAL_ABILITY && cmd.value == 3);
    TRACK18_CHECK(cmd.destination.x == 10 && cmd.destination.y == 12 && cmd.destination.level == 0);
    aow_rng_seed(&sim.rng, 0); /* Fix the first damage roll at 17. */
    TRACK18_CHECK(aow_sim_exec_cmd(&sim, &cmd));
    TRACK18_CHECK(sim.battle.wall_hp_grid[12][10] < 13);

    map.units[0] = attacker;
    TRACK18_CHECK(init_sim(&sim, &map, &rules, 180));
    sim.units[0].mp = 0;
    sim.players[0].unlocked_spells.bits[0] = 1u << CITY_SPY;
    aow_ai_config_t cfg = aow_ai_config_defaults(true);
    aow_ai_stats_t stats = {0};
    TRACK18_CHECK(aow_ai_play_strategic_turn(&sim, 0, &cfg, &stats));
    TRACK18_CHECK(sim.cities[1].spy_owner == 0 && (sim.cities[1].named_enchantments & AOW_CITY_CITY_SPY) != 0);
    TRACK18_CHECK(sim.cities[0].spy_owner == -1 && (sim.cities[0].named_enchantments & AOW_CITY_CITY_SPY) == 0);
    ok = true;

cleanup:
    aow_sim_free(&sim);
    rules = saved_rules;
    aow_ruleset_free(&rules);
    aow_map_free(&map);
    return ok;
#undef TRACK18_CHECK
}

int main(void)
{
    bool ok = true;
    ok = test_ai_track18_parity_and_spells() && ok;
    ok = test_ai_track14_dragon_breath() && ok;
    ok = test_ai_track13_death_and_destruct() && ok;
    ok = test_ai_track9_diplo_and_global() && ok;
    ok = test_ai_track8_abilities_and_diplomacy() && ok;
    ok = test_smart_tactical_dispel_mindctrl_earthquake() && ok;
    ok = test_diplomacy_offers() && ok;
    ok = test_classic_determinism_and_tactics() && ok;
    ok = test_blocked_gate_stress() && ok;
    ok = test_smart_hero_leveling_and_gear() && ok;
    ok = test_smart_defensive_garrisoning() && ok;
    ok = test_smart_siege_coordination() && ok;
    ok = test_smart_spell_synergy_and_logistics() && ok;
    ok = test_classic_vs_smart_tournament_and_rmg() && ok;
    ok = test_owner_corpus() && ok;
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
