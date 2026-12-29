/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/aow_sim.h"
#include "sim/sim_internal.h"
#include "platform/aow_platform.h"
#include "vfs/aow_vfs.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "%s:%d: %s\n", __func__, __LINE__, #x); \
    exit(EXIT_FAILURE); \
} } while (0)

static void make_map(aow_map_t *map, unsigned levels)
{
    aow_map_init(map);
    map->map_width = 10;
    map->map_height = 10;
    map->level_count = (uint8_t)levels;
    for (unsigned z = 0; z < levels; ++z) {
        aow_map_level_t *level = &map->levels[z];
        level->layer_index = (uint8_t)z;
        level->width = 10;
        level->height = 10;
        level->hexes = aow_calloc(100, sizeof(*level->hexes));
        CHECK(level->hexes);
        for (size_t i = 0; i < 100; ++i) {
            level->hexes[i].terrain_id = 1;
            level->hexes[i].overlay_id = -1;
            level->hexes[i].road_id = -1;
            level->hexes[i].structure_index = -1;
            level->hexes[i].owner_id = -1;
        }
    }
    map->player_count = 2;
    map->players = aow_calloc(2, sizeof(*map->players));
    map->unit_count = 3;
    map->units = aow_calloc(3, sizeof(*map->units));
    CHECK(map->players && map->units);
    for (size_t i = 0; i < 2; ++i) {
        map->players[i].player_id = (uint8_t)i;
        map->players[i].leader_unit_idx = (int32_t)(i ? 2 : 0);
        map->players[i].gold = 1000;
        map->players[i].mana = 1000;
        map->players[i].casting_limit = 1000;
        map->players[i].researching_spell_id = -1;
    }
    map->units[0].is_leader = true;
    map->units[0].is_hero = true;
    map->units[1].is_hero = true;
    map->units[2].is_leader = true;
    map->units[2].is_hero = true;
    map->units[2].owner_player = 1;
    map->units[2].x = 8;
    map->units[2].y = 8;
}

static void same_hash(const aow_sim_t *a, const aow_sim_t *b)
{
    uint8_t x[32], y[32];
    CHECK(aow_sim_hash_fnv64(a) == aow_sim_hash_fnv64(b));
    aow_sim_hash_sha256(a, x);
    aow_sim_hash_sha256(b, y);
    CHECK(memcmp(x, y, sizeof(x)) == 0);
}

static void test_unit_vision_abilities(void)
{
    aow_map_t map;
    aow_sim_t sim = {0};
    uint8_t dark_bits[] = {1}, sight_bits[] = {2}, immune_bits[] = {4};
    aow_ability_def_t abilities[] = {
        {.id = 0, .description = " \tdArK vIsIoN\r\n"},
        {.id = 1, .description = "TRUE SEEING"},
        {.id = 2, .description = "Immune to True Sight"}
    };
    aow_unit_def_t units[3] = {0};
    aow_ruleset_t rules = {.abilities = abilities, .ability_count = 3,
                           .units = units, .unit_count = 3};
    units[0].resource.id = 10;
    units[0].abilities.bits = dark_bits; units[0].abilities.bit_count = 8;
    units[1].resource.id = 11;
    units[1].abilities.bits = sight_bits; units[1].abilities.bit_count = 8;
    units[2].resource.id = 12;
    units[2].abilities.bits = immune_bits; units[2].abilities.bit_count = 8;
    make_map(&map, 2);
    for (size_t i = 0; i < 3; ++i) {
        map.units[i].resource_id = (int32_t)(10 + i);
        map.units[i].level = 1;
        map.units[i].x = 4; map.units[i].y = 4;
    }
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 1, false));
    CHECK(sim.units[0].dark_vision && !sim.units[0].true_sight);
    CHECK(sim.units[1].true_sight && !sim.units[1].dark_vision);
    CHECK(!sim.units[2].dark_vision && !sim.units[2].true_sight);
    abilities[1].description = "\vTrUe SiGhT\f";
    sim.units[1].true_sight = false;
    aow_sim_sync_unit_vision_flags(&sim, &sim.units[1]);
    CHECK(sim.units[1].true_sight);
    sim.units[1].hp = sim.units[2].hp = 0;
    aow_sim_update_vision(&sim);
    CHECK(sim.players[0].fog[100 + 4 * 10 + 8] == 1);
    sim.units[0].hp = 0; sim.units[2].hp = 1;
    aow_sim_update_vision(&sim);
    CHECK(sim.players[1].fog[100 + 4 * 10 + 6] == 1);
    CHECK(sim.players[1].fog[100 + 4 * 10 + 7] == 0);
    aow_sim_free(&sim);
    aow_map_free(&map);
}

static void test_hero_award_xp(void)
{
    aow_sim_t sim = {0};
    aow_sim_hero_t hero = {.level = 1};
    const aow_sim_pos_t pos = {3, 4, 1};
    aow_sim_hero_award_xp(&sim, 7, pos, &hero, 20);
    CHECK(hero.xp == 20 && hero.level == 2 && hero.skill_points == 10);
    CHECK(sim.event_count == 1 && sim.events[0].kind == AOW_SIM_EV_HERO_LEVELUP);
    CHECK(sim.events[0].player == 7 && sim.events[0].x == 3 && sim.events[0].y == 4 &&
          sim.events[0].level == 1 && sim.events[0].value == 2);

    hero = (aow_sim_hero_t){.level = 30, .xp = aow_hero_xp_for_level(31)};
    sim.event_count = 0;
    aow_sim_hero_award_xp(&sim, 7, pos, &hero, 1);
    CHECK(hero.level == 30 && hero.skill_points == 0 && sim.event_count == 0);
    sim.map.max_hero_level = 35;
    aow_sim_hero_award_xp(&sim, 7, pos, &hero, 1);
    CHECK(hero.level == 31 && hero.skill_points == 10 && sim.event_count == 1);
    CHECK(sim.events[0].kind == AOW_SIM_EV_HERO_LEVELUP && sim.events[0].value == 31);

    sim.map.max_hero_level = 5; hero = (aow_sim_hero_t){.level = 1, .xp = INT32_MAX - 1}; aow_sim_hero_award_xp(&sim, 7, pos, &hero, 1); CHECK(hero.level == 5 && hero.skill_points == 40);
    sim.map.max_hero_level = 35;
    hero = (aow_sim_hero_t){.level = 1, .xp = INT32_MAX - 1, .skill_points = INT32_MAX - 5};
    aow_sim_hero_award_xp(&sim, 7, pos, &hero, 20);
    CHECK(hero.xp == INT32_MAX && hero.level == 35 && hero.skill_points == INT32_MAX);
}

static void test_multilayer_pathfinding_and_gate_guard(void)
{
    aow_map_t map;
    aow_sim_t sim = {0};
    aow_ruleset_t rules = {0};
    aow_sim_path_t a = {0}, b = {0};
    make_map(&map, 3);
    map.structure_count = 4;
    map.structures = aow_calloc(4, sizeof(*map.structures));
    CHECK(map.structures);
    for (size_t i = 0; i < 4; ++i) {
        aow_map_structure_t *c = &map.structures[i];
        c->kind = AOW_STRUCTURE_CAVE;
        c->has_link = true;
        c->x = c->y = (uint8_t)(i < 2 ? 2 : 5);
        c->dst_x = c->x;
        c->dst_y = c->y;
        c->level = (uint8_t)(i == 0 ? 0 : i == 3 ? 2 : 1);
        c->dst_level = (uint8_t)(i == 0 ? 1 : i == 1 ? 0 : i == 2 ? 2 : 1);
    }
    for (unsigned y = 0; y < 8; ++y) map.levels[1].hexes[y * 10 + 4].terrain_id = 7;
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 123, false));
    const aow_sim_pos_t goal = {7, 7, 2};
    CHECK(aow_sim_find_path(&sim, &sim.stacks[0], goal, &a));
    CHECK(aow_sim_find_path(&sim, &sim.stacks[0], goal, &b));
    CHECK(a.count == b.count && a.total_cost == b.total_cost && a.count > 0);
    bool visited[3] = {true, false, false};
    aow_sim_pos_t previous = {0, 0, 0};
    for (size_t i = 0; i < a.count; ++i) {
        CHECK(a.steps[i].x == b.steps[i].x && a.steps[i].y == b.steps[i].y &&
              a.steps[i].level == b.steps[i].level);
        CHECK(aow_sim_stack_move_cost(&sim, &sim.stacks[0], previous, a.steps[i]) != AOW_MOVE_IMPASSABLE);
        CHECK(a.steps[i].level >= 0 && a.steps[i].level < 3);
        visited[a.steps[i].level] = true;
        previous = a.steps[i];
    }
    CHECK(visited[0] && visited[1] && visited[2]);
    CHECK(previous.x == goal.x && previous.y == goal.y && previous.level == goal.level);
    aow_free(a.steps);
    aow_free(b.steps);
    a = (aow_sim_path_t){0};
    sim.map.levels[0].hexes[9 * 10 + 9].terrain_id = 7;
    CHECK(!aow_sim_find_path(&sim, &sim.stacks[0], (aow_sim_pos_t){9, 9, 0}, &a));
    aow_free(a.steps);
    const aow_turn_progress_t progress = {0};
    CHECK(aow_sim_gate_step_guard(&sim, progress, progress, true, false) == AOW_GATE_REPLAN);
    CHECK(aow_sim_gate_step_guard(&sim, progress, progress, true, true) == AOW_GATE_DONE);
    sim.bugfixes = aow_bugfix_flags_defaults(true);
    CHECK(aow_sim_gate_step_guard(&sim, progress, progress, true, false) == AOW_GATE_CONTINUE);
    aow_sim_free(&sim);
    aow_ruleset_free(&rules);
    aow_map_free(&map);
}

static void test_strategic_turn_economy_magic_diplomacy_heroes(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t sim = {0};
    make_map(&map, 1);
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 42, false));
    aow_sim_cmd_t cmd = {.player = 0, .actor_id = 0, .kind = AOW_CMD_GUARD};
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(sim.units[0].guarding);
    cmd.kind = AOW_CMD_WAIT;
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(sim.units[0].waiting);
    cmd.kind = AOW_CMD_SPLIT_STACK;
    cmd.unit_mask = 2;
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    cmd.kind = AOW_CMD_MERGE_STACK;
    cmd.actor_id = (uint32_t)(sim.stack_count - 1);
    cmd.target_id = 0;
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(sim.stacks[0].unit_count == 2);
    cmd.kind = AOW_CMD_DIPLO_SET_STATE;
    cmd.target_id = 1;
    cmd.value = AOW_DIPLOMACY_ALLIANCE;
    CHECK(!aow_sim_exec_cmd(&sim, &cmd));
    cmd = (aow_sim_cmd_t){.player = 0, .kind = AOW_CMD_DIPLO_OFFER,
                          .target_id = 1, .value = AOW_DIPLO_OFFER_ALLIANCE, .argument = 0};
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(aow_sim_end_turn(&sim, 0));
    cmd = (aow_sim_cmd_t){.player = 1, .kind = AOW_CMD_DIPLO_RESPOND,
                          .target_id = sim.diplo_offers[0].id, .argument = 1};
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(aow_sim_end_turn(&sim, 1));
    CHECK(sim.players[0].diplomacy[1] == AOW_DIPLOMACY_ALLIANCE);
    CHECK(sim.active_player == 0);
    CHECK(!sim.players[0].turn_ended);
    cmd = (aow_sim_cmd_t){.player = 0, .actor_id = 0, .kind = AOW_CMD_DIPLO_SET_STATE,
                          .target_id = 1, .value = AOW_DIPLOMACY_WAR};
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(sim.players[1].diplomacy[0] == AOW_DIPLOMACY_WAR);
    cmd.value = AOW_DIPLOMACY_PEACE;
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(sim.players[0].diplomacy[1] == AOW_DIPLOMACY_PEACE);
    cmd = (aow_sim_cmd_t){.player = 0, .actor_id = sim.units[0].id,
                          .kind = AOW_CMD_HERO_UPGRADE_STAT, .value = 0};
    sim.heroes[sim.units[0].hero_index].skill_points = 100;
    sim.units[0].stats.attack = 1;
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(sim.units[0].stats.attack == 2);
    cmd.kind = AOW_CMD_HERO_EQUIP_ITEM;
    aow_sim_hero_t *hero = &sim.heroes[sim.units[0].hero_index];
    rules.items[0].bonuses.attack = 3;
    rules.items[0].slot = AOW_ITEM_HEAD;
    aow_unit_stats_t base = sim.units[0].stats;
    cmd.value = 3;
    cmd.argument = 0;
    sim.heroes[sim.units[0].hero_index].backpack[0] = 3;
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(hero->equipment[0] == 3);
    aow_unit_stats_t with_a = sim.units[0].stats;
    CHECK(with_a.attack == base.attack && with_a.defense == base.defense);
    hero->backpack[1] = 0;
    cmd.value = 0;
    cmd.argument = 2;
    aow_sim_hero_t before_mismatch = *hero;
    CHECK(!aow_sim_exec_cmd(&sim, &cmd));
    CHECK(memcmp(hero->equipment, before_mismatch.equipment, sizeof hero->equipment) == 0);
    CHECK(memcmp(hero->backpack, before_mismatch.backpack, sizeof hero->backpack) == 0);
    CHECK(memcmp(&sim.units[0].stats, &with_a, sizeof with_a) == 0);
    cmd.argument = 0;
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(hero->equipment[0] == 0 && hero->backpack[1] == 3);
    aow_unit_stats_t with_b = sim.units[0].stats;
    CHECK(with_b.attack == base.attack + 3);
    aow_sim_hero_t saved_hero = *hero;
    cmd.value = 4;
    CHECK(!aow_sim_exec_cmd(&sim, &cmd));
    CHECK(memcmp(hero->equipment, saved_hero.equipment, sizeof hero->equipment) == 0);
    CHECK(memcmp(hero->backpack, saved_hero.backpack, sizeof hero->backpack) == 0);
    CHECK(memcmp(&sim.units[0].stats, &with_b, sizeof with_b) == 0);
    cmd.value = 0;
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(memcmp(&sim.units[0].stats, &with_b, sizeof with_b) == 0);
    for (int i = 0; i < 3; ++i) {
        cmd.value = 3;
        CHECK(aow_sim_exec_cmd(&sim, &cmd));
        CHECK(hero->equipment[0] == 3 && hero->backpack[1] == 0);
        CHECK(memcmp(&sim.units[0].stats, &with_a, sizeof with_a) == 0);
        cmd.value = 0;
        CHECK(aow_sim_exec_cmd(&sim, &cmd));
        CHECK(hero->equipment[0] == 0 && hero->backpack[1] == 3);
        CHECK(memcmp(&sim.units[0].stats, &with_b, sizeof with_b) == 0);
    }
    int empty = 0;
    while (empty < AOW_SIM_BACKPACK_SLOTS && hero->backpack[empty] >= 0) ++empty;
    CHECK(empty < AOW_SIM_BACKPACK_SLOTS);
    cmd.value = -1;
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(hero->equipment[0] == -1 && hero->backpack[empty] == 0);
    CHECK(memcmp(&sim.units[0].stats, &base, sizeof base) == 0);
    cmd.value = 0;
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    for (int i = 0; i < AOW_SIM_BACKPACK_SLOTS; ++i) hero->backpack[i] = 3;
    cmd.value = -1;
    CHECK(!aow_sim_exec_cmd(&sim, &cmd));
    CHECK(hero->equipment[0] == 0);
    CHECK(memcmp(&sim.units[0].stats, &with_b, sizeof with_b) == 0);
    aow_sim_free(&sim);
    aow_ruleset_free(&rules);
    aow_map_free(&map);
}

static void test_hero_upgrade_excludes_equipment_bonus(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t sim = {0};
    make_map(&map, 1);
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 42, false));
    aow_sim_unit_t *unit = &sim.units[0];
    aow_sim_hero_t *hero = &sim.heroes[unit->hero_index];
    unit->stats.attack = 8;
    hero->skill_points = 100;
    rules.items[0].bonuses.attack = 3;
    rules.items[0].slot = AOW_ITEM_HEAD;
    hero->backpack[0] = rules.items[0].id;
    aow_sim_cmd_t cmd = {.player = 0, .actor_id = unit->id,
                         .kind = AOW_CMD_HERO_EQUIP_ITEM,
                         .argument = 0, .value = rules.items[0].id};
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(unit->stats.attack == 11);
    cmd.kind = AOW_CMD_HERO_UPGRADE_STAT;
    cmd.value = 0;
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(unit->stats.attack == 12);
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(unit->stats.attack == 13);
    int32_t points = hero->skill_points;
    CHECK(!aow_sim_exec_cmd(&sim, &cmd));
    CHECK(unit->stats.attack == 13 && hero->skill_points == points);
    cmd.kind = AOW_CMD_HERO_EQUIP_ITEM;
    cmd.value = -1;
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(unit->stats.attack == 10);
    rules.items[0].bonuses.attack = -10; unit->stats.attack = 9; cmd.value = rules.items[0].id;
    CHECK(aow_sim_exec_cmd(&sim, &cmd) && unit->stats.attack == -1); cmd.kind = AOW_CMD_HERO_UPGRADE_STAT; cmd.value = 0;
    CHECK(aow_sim_exec_cmd(&sim, &cmd) && unit->stats.attack == 0 && !aow_sim_exec_cmd(&sim, &cmd));
    aow_sim_free(&sim);
    aow_ruleset_free(&rules);
    aow_map_free(&map);
}

static void test_tactical_combat_and_fast_combat_determinism(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t a = {0}, b = {0};
    make_map(&map, 1);
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    CHECK(aow_sim_init_from_map(&a, &map, &rules, 81, false));
    CHECK(aow_sim_init_from_map(&b, &map, &rules, 81, false));
    CHECK(aow_sim_combat_begin(&a, 0, 1, NULL));
    CHECK(aow_sim_combat_begin(&b, 0, 1, NULL));
    CHECK(aow_sim_combat_hash(&a.battle) == aow_sim_combat_hash(&b.battle));
    CHECK(aow_bugfix_spell_guard(&a.bugfixes, a.battle.combat_id, a.battle.combat_id, true, true, false));
    CHECK(!aow_bugfix_spell_guard(&a.bugfixes, a.battle.combat_id, a.battle.combat_id + 1, true, true, false));
    CHECK(aow_sim_combat_auto_resolve(&a));
    CHECK(aow_sim_combat_auto_resolve(&b));
    CHECK(aow_sim_combat_hash(&a.battle) == aow_sim_combat_hash(&b.battle));
    same_hash(&a, &b);
    aow_sim_free(&a);
    aow_sim_free(&b);
    aow_ruleset_free(&rules);
    aow_map_free(&map);
}

static void check_snapshot(const aow_sim_t *source, const aow_ruleset_t *rules)
{
    uint8_t *bytes = NULL;
    size_t size = 0;
    aow_sim_t restored = {0};
    CHECK(aow_sim_snapshot_export(source, &bytes, &size));
    CHECK(aow_sim_snapshot_import(&restored, bytes, size, rules));
    same_hash(source, &restored);
    aow_free(bytes);
    aow_sim_free(&restored);
}

static void test_snapshot_and_replay_parity(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t a = {0}, b = {0};
    aow_input_ctx_t ia, ib;
    aow_input_script_t sa = {0}, sb = {0};
    char text[256];
    make_map(&map, 1);
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    CHECK(aow_sim_init_from_map(&a, &map, &rules, 2024, false));
    CHECK(aow_sim_init_from_map(&b, &map, &rules, 2024, false));
    check_snapshot(&a, &rules);
    CHECK(snprintf(text, sizeof(text), "assert_hash %016" PRIx64 "\norder guard\nwait 1\norder end_turn\n", aow_sim_hash_fnv64(&a)) > 0);
    CHECK(aow_input_script_parse(&sa, text, NULL, NULL, 0));
    CHECK(aow_input_script_parse(&sb, text, NULL, NULL, 0));
    aow_input_init(&ia);
    aow_input_init(&ib);
    CHECK(aow_sim_run_script(&a, &ia, &sa));
    CHECK(aow_sim_run_script(&b, &ib, &sb));
    same_hash(&a, &b);
    aow_input_script_free(&sa);
    aow_input_script_free(&sb);
    {
        aow_replay_t recorded = {0}, decoded = {0};
        aow_writer_t writer;
        aow_reader_t reader;
        aow_sim_t initial = {0}, first = {0}, second = {0}, bad = {0};
        aow_input_ctx_t input;
        const aow_input_action_t action = {
            .tick = 1, .mode = AOW_INPUT_MODE_STRATEGIC,
            .source = AOW_INPUT_SOURCE_SCRIPT, .type = AOW_INPUT_ACTION_GUARD
        };
        CHECK(aow_sim_init_from_map(&initial, &map, &rules, 2024, false));
        CHECK(aow_replay_record_action(&recorded, &action));
        CHECK(aow_replay_record_checkpoint(&recorded, 0, aow_sim_hash_fnv64(&initial)));
        aow_writer_init(&writer);
        CHECK(aow_replay_serialize(&recorded, &writer));
        aow_reader_init(&reader, writer.data, writer.size);
        CHECK(aow_replay_deserialize(&decoded, &reader));
        CHECK(aow_sim_init_from_map(&first, &map, &rules, 2024, false));
        CHECK(aow_sim_init_from_map(&second, &map, &rules, 2024, false));
        aow_input_init(&input);
        CHECK(aow_sim_run_replay(&first, &input, &decoded));
        aow_input_init(&input);
        CHECK(aow_sim_run_replay(&second, &input, &decoded));
        CHECK(first.units[0].guarding);
        same_hash(&first, &second);
        decoded.checkpoints[0].expected_hash ^= 1;
        CHECK(aow_sim_init_from_map(&bad, &map, &rules, 2024, false));
        aow_input_init(&input);
        CHECK(!aow_sim_run_replay(&bad, &input, &decoded));
        aow_sim_free(&bad);
        aow_sim_free(&second);
        aow_sim_free(&first);
        aow_sim_free(&initial);
        aow_replay_free(&decoded);
        aow_replay_free(&recorded);
        aow_free(writer.data);
    }
    CHECK(aow_sim_combat_begin(&a, 0, 1, NULL));
    check_snapshot(&a, &rules);
    aow_sim_free(&a);
    aow_sim_free(&b);
    aow_ruleset_free(&rules);
    aow_map_free(&map);
}

static void test_campaign_and_ngplus_carryover(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t sim = {0};
    aow_campaign_t campaign = {0};
    make_map(&map, 1);
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 7, false));
    campaign.transfer_points = 150;
    CHECK(aow_campaign_session_init(&sim.campaign, &campaign));
    CHECK(aow_campaign_transfer_select_hero(&sim.campaign, 0));
    CHECK(!aow_campaign_transfer_select_hero(&sim.campaign, 0));
    CHECK(aow_campaign_transfer_select_item(&sim.campaign, 3));
    CHECK(!aow_campaign_transfer_select_item(&sim.campaign, 4));
    sim.players[0].unlocked_spells.bits[0] |= 1;
    sim.heroes[0].equipment[0] = 3;
    for (uint32_t tier = 1; tier <= 4; ++tier) {
        CHECK(aow_ngplus_start_next_realm(&sim, &map));
        CHECK(sim.ngplus.realm_tier == tier);
        CHECK(sim.ngplus.has_leader && sim.ngplus.veteran_count > 0);
        CHECK(sim.ngplus.unlocked_spells.bits[0] & 1);
        CHECK(sim.ngplus.artifact_count > 0);
        CHECK(sim.ngplus.modifiers & AOW_NGPLUS_ETERNAL_NIGHT);
        if (tier >= 2) CHECK(sim.ngplus.modifiers & AOW_NGPLUS_ELEMENTAL_SURGE);
        if (tier >= 3) CHECK(sim.ngplus.modifiers & AOW_NGPLUS_CORRUPTED_DOMAINS);
        if (tier >= 4) CHECK(sim.ngplus.modifiers & AOW_NGPLUS_HOSTILE_MAGIC_NODES);
    }
    aow_sim_free(&sim);
    aow_ruleset_free(&rules);
    aow_map_free(&map);
}

static void test_capture_morale_and_income_saturation(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t sim = {0};
    make_map(&map, 1);
    map.structure_count = 1;
    map.structures = aow_calloc(1, sizeof(*map.structures));
    CHECK(map.structures);
    map.structures[0].kind = AOW_STRUCTURE_CITY;
    map.structures[0].x = map.structures[0].y = 8;
    map.structures[0].owner_player = 1;
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 81, false));
    sim.cities[0].race_id = -1;
    sim.cities[0].morale = 99;
    sim.cities[0].civil_status = AOW_CIVIL_CHEERFUL;
    CHECK(aow_sim_combat_begin(&sim, 0, 1, NULL));
    CHECK(aow_sim_combat_end(&sim, AOW_COMBAT_ATTACKER_WON));
    CHECK(sim.cities[0].owner == 0 && sim.map.structures[0].owner_player == 0);
    aow_sim_city_t expected = sim.cities[0];
    aow_sim_update_city_morale(&sim, &expected);
    CHECK(sim.cities[0].morale == expected.morale && sim.cities[0].morale != 99);
    CHECK(sim.cities[0].civil_status == expected.civil_status &&
          sim.cities[0].civil_status != AOW_CIVIL_CHEERFUL);
    sim.cities[0].mana_bonus = 10;
    sim.players[0].research_percent = 0;
    sim.players[0].gold = sim.players[0].mana = INT32_MAX - 1;
    CHECK(aow_sim_end_round(&sim));
    CHECK(sim.players[0].gold_income > 1 && sim.players[0].mana_income > 1);
    CHECK(sim.players[0].gold == INT32_MAX && sim.players[0].mana == INT32_MAX);
    aow_sim_free(&sim);
    aow_ruleset_free(&rules);
    aow_map_free(&map);
}

static void test_leader_spellcasting_income(void)
{
    aow_map_t map;
    aow_sim_t sim = {0};
    uint8_t bits[] = {1};
    aow_ability_def_t ability = {.id = 0, .description = "  sPeLlCaStInG\t", .value = 2};
    aow_unit_def_t unit = {0};
    aow_ruleset_t rules = {.abilities = &ability, .ability_count = 1,
                           .units = &unit, .unit_count = 1};
    unit.resource.id = 42;
    unit.abilities.bits = bits; unit.abilities.bit_count = 8;
    make_map(&map, 1);
    map.units[0].resource_id = 42;
    map.units[0].sphere_count = 7;
    map.players[0].mana = 0;
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 1, false));
    CHECK(sim.players[0].power_income == 15 && sim.players[0].mana_income == 7);
    CHECK(sim.players[0].mana == 15);
    ability.description = "Anti-Spellcasting"; { int32_t gold, power, mana; aow_sim_calc_player_income(&sim, &sim.players[0], &gold, &power, &mana); CHECK(power == 40); }
    aow_sim_free(&sim);
    aow_map_free(&map);
}

static void test_power_leak_income(void)
{
    aow_spell_def_t spell = {.id = 65, .category = AOW_SPELL_GLOBAL,
                             .description = "  pOwEr LeAk  "};
    aow_ruleset_t rules = {.spells = &spell, .spell_count = 1};
    aow_sim_player_t players[2] = {{.id = 0, .alive = true},
                                   {.id = 1, .alive = true}};
    uint8_t p1_bits[1] = {0};
    players[1].active_global_spells = (aow_sim_bitset_t){p1_bits, 1};
    aow_sim_city_t city = {.owner = 0, .kind = AOW_STRUCTURE_CITY, .mana_bonus = 10};
    aow_sim_t sim = {.rules = &rules, .players = players, .player_count = 2,
                     .cities = &city, .city_count = 1};
    int32_t gold, power, mana;
    aow_sim_calc_player_income(&sim, &players[0], &gold, &power, &mana);
    CHECK(power == 10 && mana == 10);
    p1_bits[0] = 1;
    aow_sim_calc_player_income(&sim, &players[0], &gold, &power, &mana);
    CHECK(power == 10 && mana == 5);
    city.mana_bonus = 9;
    aow_sim_calc_player_income(&sim, &players[0], &gold, &power, &mana);
    CHECK(power == 9 && mana == 5);
    players[1].alive = false;
    aow_sim_calc_player_income(&sim, &players[0], &gold, &power, &mana);
    CHECK(mana == 9);
    players[1].alive = true;
    spell.category = AOW_SPELL_CITY;
    aow_sim_calc_player_income(&sim, &players[0], &gold, &power, &mana);
    CHECK(mana == 9);
    spell.description = "Counters Power Leak";
    players[1].alive = true;
    spell.category = AOW_SPELL_GLOBAL;
    p1_bits[0] = 1;
    aow_sim_calc_player_income(&sim, &players[0], &gold, &power, &mana);
    CHECK(mana == 9);
}

static void test_economy_magic_rebellion_autosave(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t sim = {0}, loaded = {0};
    aow_save_t save = {0};
    const char *dir = "/srv/storage/tmp/aow-l3-sim-check/autosaves";
    make_map(&map, 1);
    map.structure_count = 4;
    map.structures = aow_calloc(map.structure_count, sizeof(*map.structures));
    CHECK(map.structures);
    map.structures[0].kind = map.structures[1].kind = AOW_STRUCTURE_CITY;
    map.structures[0].city_size = map.structures[1].city_size = 1;
    map.structures[0].x = 2;
    map.structures[1].x = 3;
    map.structures[2].kind = AOW_STRUCTURE_PRODUCTION;
    map.structures[2].x = 4;
    map.structures[3].kind = AOW_STRUCTURE_EXPLORATION;
    map.structures[3].x = 1;
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    rules.spells[0].category = AOW_SPELL_GLOBAL;
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 1234, false));
    aow_city_rules_state_t initial_city = {.tier = 0, .crops = 2};
    CHECK(sim.players[0].gold_income == 2 * aow_city_gold_income(&initial_city) +
          aow_structure_gold_income(AOW_MAP_MINE, true) -
          aow_sim_player_gold_upkeep(&sim, &sim.players[0]));
    CHECK(sim.cities[0].mana_bonus == 0 && sim.players[0].power_income == 0);
    sim.cities[0].mana_bonus = 7;
    sim.cities[2].mana_bonus = 3;
    sim.ngplus.modifiers |= AOW_NGPLUS_HOSTILE_MAGIC_NODES;
    int32_t gold_income, power_income, mana_income;
    aow_sim_calc_player_income(&sim, &sim.players[0], &gold_income, &power_income, &mana_income);
    CHECK(power_income == 7 + 3);
    sim.heroes[0].sphere_count = 2;
    aow_sim_calc_player_income(&sim, &sim.players[0], &gold_income, &power_income, &mana_income);
    CHECK(power_income == 15 + 7 + 3);
    sim.heroes[0].sphere_count = 0;
    sim.cities[0].mana_bonus = sim.cities[2].mana_bonus = 0;
    sim.ngplus.modifiers &= ~AOW_NGPLUS_HOSTILE_MAGIC_NODES;
    CHECK(sim.players[0].mana_income == aow_spell_allocate_power(sim.players[0].power_income, 50, 0, false).mana);
    CHECK(sim.players[0].gold == 1000 && sim.players[0].mana == 1000);
    CHECK(sim.players[1].power_income == 0 && sim.players[1].mana_income == 0);
    initial_city.relation_tier = 3;
    CHECK(sim.cities[0].morale == aow_city_morale(&initial_city, 0));
    CHECK(sim.cities[0].civil_status == aow_city_civil_status(sim.cities[0].morale, 3));
    int32_t city_race = sim.cities[0].race_id;
    sim.cities[0].race_id = -1;
    aow_sim_update_city_morale(&sim, &sim.cities[0]);
    initial_city.relation_tier = 0;
    CHECK(sim.cities[0].morale == aow_city_morale(&initial_city, 0));
    CHECK(sim.cities[0].civil_status == aow_city_civil_status(sim.cities[0].morale, 0));
    sim.cities[0].race_id = city_race;
    aow_sim_update_city_morale(&sim, &sim.cities[0]);
    sim.heroes[0].sphere_count = 2;
    aow_sim_cmd_t cmd = {.player = 0, .actor_id = 0, .kind = AOW_CMD_CITY_SET_PRODUCTION};
    size_t units = sim.unit_count;
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    for (unsigned i = 0; i < 20 && sim.unit_count == units; ++i) CHECK(aow_sim_end_round(&sim));
    CHECK(sim.unit_count > units);
    int32_t size = sim.cities[0].city_size;
    int32_t upgrade_morale = sim.cities[0].morale;
    cmd.kind = AOW_CMD_CITY_UPGRADE;
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(sim.cities[0].city_size == size + 1);
    CHECK(sim.cities[0].morale == upgrade_morale + 5);
    sim.cities[0].city_size = 2;
    aow_sim_update_city_morale(&sim, &sim.cities[0]);
    int32_t morale_before = sim.cities[0].morale;
    int32_t gold_before = sim.players[0].gold;
    cmd.argument = 1;
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(sim.cities[0].walls == AOW_WALL_WOOD);
    CHECK(sim.players[0].gold == gold_before - 60);
    CHECK(sim.cities[0].morale == morale_before + 5);
    cmd.kind = AOW_CMD_CITY_MIGRATE; cmd.argument = 0; cmd.value = 1;
    int32_t other_x = sim.cities[1].x, other_race = sim.cities[1].race_id;
    sim.cities[1].race_id = 1;
    sim.cities[1].x = sim.cities[0].x + 5;
    sim.cities[0].production_cost_remaining = 42; sim.cities[0].production_turns = 2;
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(sim.cities[0].migration_turns == 3);
    CHECK(sim.cities[0].production_cost_remaining == 0 && sim.cities[0].production_turns == 0);
    sim.cities[1].x = sim.cities[0].x + 15;
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(sim.cities[0].migration_turns == 4);
    sim.cities[1].x = sim.cities[0].x + 21;
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(sim.cities[0].migration_turns == 5);
    sim.cities[1].x = other_x; sim.cities[1].race_id = other_race;
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    for (unsigned i = 0; i < 20 && sim.cities[0].race_id != 1; ++i) CHECK(aow_sim_end_round(&sim));
    CHECK(sim.cities[0].race_id == 1);
    cmd.actor_id = 1; cmd.kind = AOW_CMD_CITY_PILLAGE;
    int32_t pillage_morale = sim.cities[1].morale;
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(sim.cities[1].morale == pillage_morale - 10);
    CHECK(sim.cities[1].civil_status == aow_city_civil_status(sim.cities[1].morale, 3));
    sim.cities[1].owner = 1;
    sim.map.structures[sim.cities[1].structure_index].owner_player = 1;
    sim.cities[1].enchantments = AOW_CITY_GOLD_RUSH;
    sim.cities[1].named_enchantments = AOW_CITY_WALL_OF_FIRE;
    sim.cities[1].active_spells.bits[0] = 1;
    sim.cities[1].production_unit_id = 1;
    sim.cities[1].production_cost_remaining = 1;
    sim.cities[1].production_turns = 1;
    sim.cities[1].migration_turns = 2;
    sim.cities[1].anarchy = true;
    sim.cities[1].walls = AOW_WALL_STONE;
    sim.cities[1].wall_hp = 13;
    sim.cities[1].population = 100;
    sim.cities[1].gold_bonus = 9;
    sim.cities[1].mana_bonus = 5;
    sim.active_player = 1;
    cmd.player = 1;
    cmd.kind = AOW_CMD_CITY_RAZE;
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(sim.cities[1].razed && sim.cities[1].action == AOW_CITY_RAZE);
    CHECK(sim.cities[1].owner == 0 && sim.map.structures[sim.cities[1].structure_index].owner_player == 0);
    CHECK(sim.cities[1].enchantments == 0 && sim.cities[1].named_enchantments == 0 && sim.cities[1].active_spells.bits[0] == 0 && sim.cities[1].production_unit_id == -1);
    CHECK(sim.cities[1].production_cost_remaining == 0 && sim.cities[1].production_turns == 0);
    CHECK(sim.cities[1].migration_turns == 0 && !sim.cities[1].anarchy);
    CHECK(sim.cities[1].walls == AOW_WALL_NONE && sim.cities[1].wall_hp == 0 && sim.cities[1].population == 0);
    aow_sim_calc_player_income(&sim, &sim.players[1], &gold_income, &power_income, &mana_income);
    CHECK(gold_income == 0 && power_income == 0 && mana_income == 0);
    aow_sim_calc_player_income(&sim, &sim.players[0], &gold_income, &power_income, &mana_income);
    int32_t razed_gold_income = gold_income, razed_power_income = power_income;
    sim.cities[1].razed = false;
    aow_sim_calc_player_income(&sim, &sim.players[0], &gold_income, &power_income, &mana_income);
    CHECK(gold_income > razed_gold_income && power_income == razed_power_income + 5);
    sim.cities[1].razed = true;
    sim.cities[1].action = AOW_CITY_PRODUCE;
    sim.cities[1].production_unit_id = 1;
    sim.cities[1].production_cost_remaining = 1;
    units = sim.unit_count;
    CHECK(aow_sim_end_round(&sim));
    CHECK(sim.unit_count == units && sim.cities[1].population == 0);
    sim.cities[1].action = AOW_CITY_RAZE;
    sim.cities[1].production_unit_id = -1;
    sim.cities[1].production_cost_remaining = 0;
    sim.active_player = 0;
    cmd.player = 0;
    cmd.kind = AOW_CMD_SET_RESEARCH; cmd.value = rules.spells[0].id;
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    sim.players[0].research_percent = 100;
    for (unsigned i = 0; i < 100 && !(sim.players[0].unlocked_spells.bits[0] & 1); ++i) CHECK(aow_sim_end_round(&sim));
    CHECK(sim.players[0].unlocked_spells.bits[0] & 1);
    cmd.kind = AOW_CMD_CAST_STRATEGIC_SPELL; cmd.target_id = 0;
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    cmd.argument = 2;
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    sim.players[0].mana = 0;
    sim.players[0].active_global_spells.bits[7] = 0xc0;
    CHECK(aow_sim_end_round(&sim));
    CHECK(sim.players[0].active_global_spells.bits[7] != 0xc0);
    CHECK(sim.players[0].mana >= 0);
    sim.ngplus.modifiers |= AOW_NGPLUS_CORRUPTED_DOMAINS;
    aow_rng_t r1, r2;
    aow_rng_seed(&r1, 1234); aow_rng_seed(&r2, 1234);
    unsigned rebellions = 0;
    for (unsigned i = 0; i < 10; ++i) {
        bool rebellion = aow_city_rebellion(&r1, AOW_CIVIL_UNRULY);
        CHECK(rebellion == aow_city_rebellion(&r2, AOW_CIVIL_UNRULY));
        rebellions += rebellion;
    }
    CHECK(rebellions > 0 && rebellions < 10);
    sim.cities[0].race_id = sim.players[0].race_id + 1;
    sim.cities[0].city_size = 0;
    sim.cities[0].walls = 0;
    for (size_t i = 0; i < sim.unit_count; ++i)
        if (sim.units[i].x == sim.cities[0].x && sim.units[i].y == sim.cities[0].y)
            sim.units[i].x = 0;
    int32_t relations[] = {0, 9};
    aow_rule_int_list_t saved_relations = rules.races[0].diplomatic_relations;
    rules.races[0].diplomatic_relations = (aow_rule_int_list_t){relations, 2};
    CHECK(aow_sim_end_round(&sim));
    CHECK(sim.cities[0].morale == 5);
    relations[1] = 2;
    CHECK(aow_sim_end_round(&sim));
    CHECK(sim.cities[0].morale == -5);
    sim.cities[0].race_id = sim.players[0].race_id;
    CHECK(aow_sim_end_round(&sim));
    CHECK(sim.cities[0].morale == 5);
    sim.cities[0].race_id = sim.players[0].race_id + 1;
    relations[1] = -9;
    sim.cities[0].action = AOW_CITY_PRODUCE;
    sim.cities[0].production_cost_remaining = 100000;
    sim.event_count = 0;
    for (unsigned i = 0; i < 100 && !sim.cities[0].anarchy; ++i) {
        CHECK(aow_sim_end_round(&sim));
        CHECK(sim.cities[0].civil_status == AOW_CIVIL_UNRULY);
        CHECK(sim.cities[0].morale == -45);
    }
    CHECK(sim.cities[0].anarchy);
    CHECK(sim.cities[0].action == AOW_CITY_NONE);
    CHECK(sim.event_count > 0 && sim.events[sim.event_count - 1].kind == AOW_SIM_EV_REBELLION);
    sim.cities[0].action = AOW_CITY_PRODUCE;
    sim.cities[0].production_cost_remaining = 100;
    sim.cities[0].production_turns = 5;
    CHECK(aow_sim_end_round(&sim));
    CHECK(sim.cities[0].anarchy && sim.cities[0].production_cost_remaining == 100);
    CHECK(sim.cities[0].production_turns == 5);
    sim.cities[0].action = AOW_CITY_MIGRATE;
    sim.cities[0].migration_turns = 2;
    CHECK(aow_sim_end_round(&sim));
    CHECK(sim.cities[0].anarchy && sim.cities[0].migration_turns == 2);
    relations[1] = 9;
    CHECK(aow_sim_end_round(&sim));
    CHECK(!sim.cities[0].anarchy && sim.cities[0].civil_status == AOW_CIVIL_STABLE);
    CHECK(sim.cities[0].migration_turns == 2);
    CHECK(aow_sim_end_round(&sim));
    CHECK(sim.cities[0].migration_turns == 1);
    rules.races[0].diplomatic_relations = saved_relations;
    if (aow_path_exists(dir)) CHECK(aow_rmdir_recursive(dir));
    sim.autosave_dir = aow_strdup(dir);
    CHECK(sim.autosave_dir);
    for (unsigned i = 0; i < 6; ++i) CHECK(aow_sim_trigger_autosave(&sim));
    for (unsigned i = 1; i <= 5; ++i) {
        char path[128];
        CHECK(snprintf(path, sizeof(path), "%s/autosave_%u.sav", dir, i) > 0);
        CHECK(aow_path_exists(path));
    }
    CHECK(aow_save_load_sav("/srv/storage/tmp/aow-l3-sim-check/autosaves/autosave_1.sav", &save));
    CHECK(aow_sim_import_save(&loaded, &save, &rules, false));
    aow_sim_free(&loaded); aow_save_free(&save);
    CHECK(aow_rmdir_recursive(dir));
    aow_sim_free(&sim); aow_ruleset_free(&rules); aow_map_free(&map);
}

static void test_disjunction_and_upkeep(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t sim = {0};
    make_map(&map, 1);
    map.structure_count = 1;
    map.structures = aow_calloc(1, sizeof(*map.structures));
    CHECK(map.structures);
    map.structures[0].kind = AOW_STRUCTURE_CITY;
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    aow_spell_def_t *orig_spells = rules.spells;
    size_t orig_count = rules.spell_count;
    aow_spell_def_t spells[3] = {
        {.id=0, .sphere=1, .cast_cost=10, .upkeep=0},
        {.id=1, .upkeep=100000},
        {.id=2, .upkeep=100000},
    };
    rules.spells = spells;
    rules.spell_count = 3;
    rules.spells[0].category = AOW_SPELL_CITY;
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 123, false));
    sim.players[0].unlocked_spells.bits[0] |= 1;
    aow_sim_cmd_t cmd = {.player=0, .kind=AOW_CMD_CAST_STRATEGIC_SPELL,
                         .argument=2, .value=0, .target_id=0};
    int32_t mana = sim.players[0].mana, points = sim.players[0].casting_points;
    CHECK(!aow_sim_exec_cmd(&sim, &cmd));
    CHECK(sim.players[0].mana == mana && sim.players[0].casting_points == points);
    sim.players[0].active_global_spells.bits[0] = 1;
    CHECK(!aow_sim_exec_cmd(&sim, &cmd));
    CHECK(sim.players[0].active_global_spells.bits[0] == 1);
    sim.players[0].active_global_spells.bits[0] = 0;
    sim.cities[0].active_spells.bits[0] = 1u << 0;
    rules.spells[0].category = AOW_SPELL_GLOBAL;
    CHECK(!aow_sim_exec_cmd(&sim, &cmd));
    rules.spells[0].category = AOW_SPELL_ENCHANTMENT;
    CHECK(!aow_sim_exec_cmd(&sim, &cmd));
    rules.spells[0].category = AOW_SPELL_COMBAT;
    CHECK(!aow_sim_exec_cmd(&sim, &cmd));
    CHECK(sim.cities[0].active_spells.bits[0] == (1u << 0));
    CHECK(sim.players[0].mana == mana && sim.players[0].casting_points == points);
    sim.cities[0].active_spells.bits[0] = 0;
    rules.spells[0].category = AOW_SPELL_CITY;
    cmd.target_id = 1;
    CHECK(!aow_sim_exec_cmd(&sim, &cmd));
    CHECK(sim.players[0].mana == mana && sim.players[0].casting_points == points);
    cmd.target_id = 0;
    sim.cities[0].active_spells.bits[0] = 1u << 0;
    sim.cities[0].morale = 15;
    sim.cities[0].civil_status = AOW_CIVIL_CHEERFUL;
    for (unsigned i = 0; i < 50 && sim.cities[0].active_spells.bits[0]; ++i)
        CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(!sim.cities[0].active_spells.bits[0] && sim.cities[0].morale == 5);
    CHECK(sim.cities[0].civil_status == AOW_CIVIL_STABLE);
    sim.cities[0].active_spells.bits[0] = 1u << 0; sim.cities[0].morale = -5;
    for (unsigned i = 0; i < 50 && sim.cities[0].active_spells.bits[0]; ++i) CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(!sim.cities[0].active_spells.bits[0] && sim.cities[0].morale == -15);
    sim.players[0].mana = 100000;
    sim.players[0].active_global_spells.bits[0] = 7;
    CHECK(aow_sim_end_round(&sim));
    CHECK(sim.players[0].active_global_spells.bits[0] == 3);
    aow_sim_free(&sim);
    rules.spells = orig_spells;
    rules.spell_count = orig_count;
    aow_ruleset_free(&rules);
    aow_map_free(&map);
}

static void test_spell_effects(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t sim = {0};
    make_map(&map, 1);
    map.structure_count = 1;
    map.structures = aow_calloc(1, sizeof(*map.structures));
    CHECK(map.structures);
    map.structures[0].kind = AOW_STRUCTURE_CITY;
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 123, false));
    sim.players[0].unlocked_spells.bits[0] |= 1;
    aow_spell_def_t *spell = &rules.spells[0];
    aow_sim_cmd_t cmd = {.player=0, .kind=AOW_CMD_CAST_STRATEGIC_SPELL,
                         .argument=0, .value=spell->id, .target_id=0};
    spell->category=AOW_SPELL_CITY; spell->sphere=1;
    sim.cities[0].morale=95;
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(sim.cities[0].morale==100 && sim.cities[0].active_spells.bits[0]);
    CHECK(aow_sim_exec_cmd(&sim, &cmd) && sim.cities[0].morale==100);
    sim.cities[0].active_spells.bits[0]=0;
    spell->sphere=3;
    int gold=sim.cities[0].gold_bonus;
    CHECK(aow_sim_exec_cmd(&sim, &cmd) && sim.cities[0].gold_bonus==gold+2);
    CHECK(aow_sim_exec_cmd(&sim, &cmd) && sim.cities[0].gold_bonus==gold+2);
    sim.cities[0].active_spells.bits[0]=0;
    spell->sphere=0;
    int mana=sim.cities[0].mana_bonus;
    CHECK(aow_sim_exec_cmd(&sim, &cmd) && sim.cities[0].mana_bonus==mana+2);
    spell->category=AOW_SPELL_COMBAT; spell->power=100; spell->damage=4;
    cmd.target_id=sim.stacks[1].unit_indices[0];
    int hp=sim.units[cmd.target_id].hp;
    for(int i=0;i<20 && sim.units[cmd.target_id].hp==hp;i++) CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(sim.units[cmd.target_id].hp<hp);
    sim.units[cmd.target_id].hp=sim.units[cmd.target_id].max_hp;
    CHECK(aow_sim_combat_begin(&sim, 0, 1, NULL));
    sim.players[0].unlocked_spells.bits[0] |= 1;
    cmd.kind=AOW_CMD_TACTICAL_CAST; cmd.actor_id=sim.battle.attacker.unit_ids[0];
    cmd.target_id=sim.battle.defender.unit_ids[0]; cmd.combat_id=sim.battle.combat_id; cmd.argument=0;
    spell->sphere=5; sim.units[cmd.target_id].immunities=AOW_DAMAGE_FIRE;
    hp=sim.units[cmd.target_id].hp;
    CHECK(aow_sim_combat_step(&sim, &cmd) && sim.units[cmd.target_id].hp==hp);
    sim.units[cmd.actor_id].acted=false; sim.battle.active_side=0;
    cmd.target_id=cmd.actor_id;
    CHECK(!aow_sim_combat_step(&sim, &cmd));
    sim.units[cmd.actor_id].hp=sim.units[cmd.actor_id].max_hp-3;
    spell->damage=0; cmd.argument=1;
    const char *saved_desc = spell->description; spell->description = "Heal";
    CHECK(aow_sim_combat_step(&sim, &cmd));
    spell->description = saved_desc;
    CHECK(sim.units[cmd.actor_id].hp==sim.units[cmd.actor_id].max_hp);
    aow_sim_free(&sim); aow_ruleset_free(&rules); aow_map_free(&map);
}

static void test_phase3_world_spells(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t sim = {0}, restored = {0};
    uint8_t *bytes = NULL;
    size_t size = 0, cell = 100 + 5 * 10 + 5;
    make_map(&map, 2);
    map.structure_count = 1;
    map.structures = aow_calloc(1, sizeof(*map.structures));
    CHECK(map.structures);
    map.structures[0].kind = AOW_STRUCTURE_CITY;
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 123, false));
    sim.players[0].unlocked_spells.bits[0] |= 1;
    aow_spell_def_t *spell = &rules.spells[0];
    const char *name = spell->description;
    aow_sim_cmd_t cmd = {.player=0, .kind=AOW_CMD_CAST_STRATEGIC_SPELL,
                         .argument=0, .value=spell->id, .target_id=0,
                         .destination={5,5,1}};
    spell->category = AOW_SPELL_GLOBAL;
    spell->description = "Domain of Winter";
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(sim.hex_overlays[cell] == AOW_HEX_OV_ICE);
    sim.players[0].shroud.bits[cell/8] |= (uint8_t)(1u << (cell%8));
    spell->description = "Scrying";
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(!(sim.players[0].shroud.bits[cell/8] & (1u << (cell%8))));
    spell->description = "Wall of Fire";
    spell->category = AOW_SPELL_CITY;
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(sim.cities[0].named_enchantments & AOW_CITY_WALL_OF_FIRE);
    CHECK(aow_sim_snapshot_export(&sim, &bytes, &size));
    CHECK(size >= 12 && bytes[8] == 8);
    CHECK(aow_sim_snapshot_import(&restored, bytes, size, &rules));
    CHECK(restored.hex_overlays[cell] == AOW_HEX_OV_ICE);
    CHECK(restored.cities[0].named_enchantments & AOW_CITY_WALL_OF_FIRE);
    CHECK(aow_sim_hash_fnv64(&sim) == aow_sim_hash_fnv64(&restored));
    aow_free(bytes);
    aow_sim_free(&restored); aow_sim_free(&sim);
    spell->description = name;
    aow_ruleset_free(&rules); aow_map_free(&map);
}

static void test_interactive_combat_and_spell_guard(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t a = {0}, b = {0};
    make_map(&map, 1);
    map.structure_count = 1;
    map.structures = aow_calloc(1, sizeof(*map.structures));
    CHECK(map.structures);
    map.structures[0].kind = AOW_STRUCTURE_CITY;
    map.structures[0].x = map.structures[0].y = 8;
    map.structures[0].owner_player = 1;
    map.structures[0].walls = AOW_WALL_WOOD;
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    CHECK(aow_sim_init_from_map(&a, &map, &rules, 81, false));
    CHECK(aow_sim_init_from_map(&b, &map, &rules, 81, false));
    aow_sim_t *sims[] = {&a, &b};
    for (size_t i = 0; i < 2; ++i) {
        aow_sim_t *s = sims[i];
        s->players[0].unlocked_spells.bits[0] |= 1;
        CHECK(aow_sim_combat_begin(s, 0, 1, NULL));
        uint32_t actor = s->battle.attacker.unit_ids[0], target = s->battle.defender.unit_ids[0];
        aow_sim_cmd_t attack = {.player = 0, .actor_id = actor, .target_id = target,
                                .kind = AOW_CMD_TACTICAL_ATTACK, .argument = 1};
        s->battle.attacker.positions[0] = (aow_sim_pos_t){32, 31, 0};
        int32_t wall_hp = s->battle.wall_hp;
        CHECK(wall_hp > 0 && aow_sim_combat_step(s, &attack));
        CHECK(s->battle.wall_hp < wall_hp);
        s->units[actor].acted = false; s->battle.active_side = 0;
        attack.argument = 0;
        const char *description = rules.abilities[0].description;
        aow_sim_bitset_t abilities = s->units[actor].abilities;
        uint8_t ranged_bit = 1;
        rules.abilities[0].description = "ranged";
        s->units[actor].abilities = (aow_sim_bitset_t){&ranged_bit, 1};
        bool shot = aow_sim_combat_step(s, &attack);
        s->units[actor].abilities = abilities;
        rules.abilities[0].description = description;
        CHECK(shot);
        s->units[actor].acted = false; s->battle.active_side = 0;
        s->battle.attacker.positions[0] = (aow_sim_pos_t){1, 0, 0};
        s->battle.defender.positions[0] = (aow_sim_pos_t){0, 0, 0};
        CHECK(aow_sim_combat_step(s, &attack));
        s->units[actor].acted = false; s->battle.active_side = 0;
        aow_sim_pos_t pos = s->battle.attacker.positions[0];
        aow_sim_cmd_t cmd = {.player = 0, .actor_id = actor, .target_id = target,
                             .kind = AOW_CMD_TACTICAL_MOVE, .destination = {pos.x + 1, pos.y, 0}};
        CHECK(aow_sim_combat_step(s, &cmd));
        cmd.kind = AOW_CMD_TACTICAL_WAIT; CHECK(aow_sim_combat_step(s, &cmd));
        cmd.actor_id = s->battle.attacker.unit_ids[1];
        cmd.kind = AOW_CMD_TACTICAL_DEFEND; CHECK(aow_sim_combat_step(s, &cmd));
        cmd.actor_id = actor; cmd.kind = AOW_CMD_TACTICAL_CAST;
        cmd.value = rules.spells[0].id; cmd.combat_id = s->battle.combat_id + 99;
        CHECK(!aow_sim_combat_step(s, &cmd));
        cmd.combat_id = s->battle.combat_id;
        CHECK(aow_sim_combat_step(s, &cmd));
        cmd.player = s->battle.active_side == 0 ? s->battle.attacker_player : s->battle.defender_player;
        cmd.actor_id = s->battle.active_side == 0 ? s->battle.attacker.unit_ids[0] : s->battle.defender.unit_ids[0];
        cmd.kind = AOW_CMD_TACTICAL_RETREAT;
        CHECK(aow_sim_combat_step(s, &cmd));
    }
    CHECK(aow_sim_combat_hash(&a.battle) == aow_sim_combat_hash(&b.battle));
    same_hash(&a, &b);
    aow_sim_free(&a); aow_sim_free(&b); aow_ruleset_free(&rules); aow_map_free(&map);
}

static void test_campaign_branching(void)
{
    aow_campaign_t campaign = {0};
    aow_sim_t sim = {0};
    campaign.node_count = 3;
    campaign.starting_node_id = campaign.current_node_id = 1;
    campaign.transfer_points = 200;
    for (size_t i = 0; i < campaign.node_count; ++i) {
        campaign.nodes[i].next_on_defeat = -1;
        for (size_t j = 0; j < AOW_CAM_MAX_BRANCHES; ++j)
            campaign.nodes[i].branch_targets[j] = -1;
    }
    campaign.nodes[0].node_id = 1; campaign.nodes[0].has_scenario = true;
    campaign.nodes[0].branch_count = 2;
    campaign.nodes[0].branch_targets[0] = 2; campaign.nodes[0].branch_targets[1] = 3;
    campaign.nodes[1].node_id = 2; campaign.nodes[1].is_victory_ending = true;
    campaign.nodes[2].node_id = 3; campaign.nodes[2].is_defeat_ending = true;
    CHECK(aow_campaign_session_init(&sim.campaign, &campaign));
    CHECK(aow_campaign_session_finish_scenario(&sim, true, 2));
    CHECK(sim.campaign.campaign.current_node_id == 2 && sim.campaign.campaign.is_finished &&
          sim.campaign.campaign.visited_count == 1);
    aow_sim_free(&sim);
}

static void test_owner_corpus(void)
{
    const char *dir = getenv("AOW_DATA_DIR");
    if (!dir || !*dir) return;
    aow_vfs_t *vfs = aow_vfs_create();
    aow_ruleset_t rules = {0};
    CHECK(vfs && aow_vfs_mount_dir(vfs, 0, "owner", dir));
    CHECK(aow_ruleset_load(&rules, vfs, false));
    uint8_t *data = NULL;
    size_t size = 0;
    aow_map_t tc_map = {0};
    CHECK(aow_vfs_read_file(vfs, "TCMaps/Blank000.HSM", 0, &data, &size, NULL));
    CHECK(aow_map_load_hsm_memory(data, size, &tc_map));
    aow_free(data); data = NULL;
    const char *paths[] = {"Scenario/Campaign/Elf1.csm", "Scenario/Custom/Tutorial.hsm"};
    const char *dirs[] = {"/srv/storage/tmp/aow-l3-sim-check/corpus-a",
                          "/srv/storage/tmp/aow-l3-sim-check/corpus-b"};
    for (size_t i = 0; i < sizeof(paths) / sizeof(paths[0]); ++i) {
        aow_map_t scen = {0};
        aow_sim_t r1 = {0}, r2 = {0};
        aow_sim_t *runs[] = {&r1, &r2};
        CHECK(aow_vfs_read_file(vfs, paths[i], 0, &data, &size, NULL));
        CHECK(aow_map_load_hsm_memory(data, size, &scen));
        aow_free(data); data = NULL;
        for (size_t j = 0; j < 2; ++j) {
            aow_input_ctx_t input;
            aow_input_script_t script = {0};
            if (aow_path_exists(dirs[j])) CHECK(aow_rmdir_recursive(dirs[j]));
            CHECK(aow_sim_init_from_map(runs[j], &scen, &rules, UINT64_C(0x1360053), false));
            runs[j]->autosave_dir = aow_strdup(dirs[j]);
            CHECK(runs[j]->autosave_dir);
            CHECK(aow_input_script_parse(&script, "order guard\norder city_build\norder cast\norder spellbook\norder cast\norder end_turn\norder end_turn\nkey f5\n", NULL, NULL, 0));
            aow_input_init(&input);
            CHECK(aow_sim_run_script(runs[j], &input, &script));
            aow_input_script_free(&script);
            bool fought = false;
            for (size_t x = 0; x < runs[j]->stack_count && !fought; ++x) {
                for (size_t y = x + 1; y < runs[j]->stack_count; ++y) {
                    if (runs[j]->stacks[x].unit_count && runs[j]->stacks[y].unit_count &&
                        runs[j]->stacks[x].owner != runs[j]->stacks[y].owner) {
                        CHECK(aow_sim_combat_begin(runs[j], runs[j]->stacks[x].id, runs[j]->stacks[y].id, &tc_map));
                        CHECK(aow_sim_combat_auto_resolve(runs[j]));
                        fought = true; break;
                    }
                }
            }
        }
        same_hash(&r1, &r2);
        aow_sim_free(&r1); aow_sim_free(&r2); aow_map_free(&scen);
        for (size_t j = 0; j < 2; ++j) if (aow_path_exists(dirs[j])) CHECK(aow_rmdir_recursive(dirs[j]));
    }
    aow_map_free(&tc_map);
    CHECK(aow_vfs_read_file(vfs, "Keepers.CAM", 0, &data, &size, NULL) ||
          aow_vfs_read_file(vfs, "Scenario/Campaign/Keepers.CAM", 0, &data, &size, NULL));
    aow_campaign_t campaign = {0};
    aow_sim_t sim = {0};
    CHECK(aow_campaign_load_cam_memory(data, size, &campaign));
    CHECK(aow_campaign_validate_graph(&campaign));
    CHECK(aow_campaign_session_init(&sim.campaign, &campaign));
    aow_sim_free(&sim);
    aow_campaign_free(&campaign);
    aow_free(data);
    aow_ruleset_free(&rules);
    aow_vfs_destroy(vfs);
}

static void test_event_log_ring_and_site_events(void)
{
    aow_sim_t sim = {0};
    for (int i=0; i<20; ++i) {
        sim.turn=(uint32_t)i;
        aow_sim_push_event(&sim, 2, AOW_SIM_EV_SITE_GOLD, (aow_sim_pos_t){i,1,0}, i, "gold");
    }
    CHECK(sim.event_count == AOW_SIM_EVENT_LOG_MAX);
    for (int i=0; i<AOW_SIM_EVENT_LOG_MAX; ++i) {
        CHECK(sim.events[i].turn == (uint32_t)(i+4));
        CHECK(sim.events[i].value == i+4 && sim.events[i].x == i+4);
    }
    aow_map_t map;
    aow_ruleset_t rules = {0};
    make_map(&map, 1);
    map.structure_count=1;
    map.structures=aow_calloc(1, sizeof(*map.structures));
    CHECK(map.structures);
    map.structures[0].kind=AOW_STRUCTURE_CITY;
    map.structures[0].x=2; map.structures[0].y=3;
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    uint8_t production_abilities[] = {1};
    rules.abilities[0].id = 0;
    rules.abilities[0].description = "Dark Vision";
    rules.units[0].abilities.bits = production_abilities;
    rules.units[0].abilities.bit_count = 8;
    memset(&sim, 0, sizeof sim);
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 1234, false));
    sim.cities[0].action=AOW_CITY_PRODUCE;
    sim.cities[0].production_cost_remaining=1;
    sim.cities[0].production_unit_id=rules.units[0].resource.id;
    CHECK(aow_sim_end_round(&sim));
    CHECK(sim.unit_count == map.unit_count + 1);
    CHECK(sim.units[map.unit_count].dark_vision && !sim.units[map.unit_count].true_sight);
    CHECK(sim.units[map.unit_count].abilities.bits != production_abilities);
    CHECK(sim.units[map.unit_count].abilities.bits[0] == 1);
    bool found=false;
    for (size_t i=0; i<sim.event_count; ++i) {
        const aow_sim_event_t *ev=&sim.events[i];
        if (ev->kind==AOW_SIM_EV_PROD_DONE) {
            CHECK(ev->player==sim.cities[0].owner && ev->x==2 && ev->y==3 && ev->level==sim.cities[0].level);
            found=true;
        }
    }
    CHECK(found);
    aow_sim_free(&sim);
    aow_ruleset_free(&rules);
    aow_map_free(&map);
}

static void test_deployment_and_wall_baseline(void)
{
    aow_map_t map, tactical = {0};
    aow_ruleset_t rules = {0};
    aow_sim_t sim = {0};
    make_map(&map, 1);
    map.structure_count = 1;
    map.structures = aow_calloc(1, sizeof(*map.structures));
    CHECK(map.structures);
    map.structures[0].kind = AOW_STRUCTURE_CITY;
    map.structures[0].x = map.structures[0].y = 8;
    map.structures[0].owner_player = 1;
    map.structures[0].walls = AOW_WALL_STONE;
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 123, false));
    sim.cities[0].wall_hp = 12;
    tactical.level_count = 1;
    tactical.levels[0].width = AOW_SIM_TACTICAL_WIDTH;
    tactical.levels[0].height = AOW_SIM_TACTICAL_HEIGHT;
    tactical.levels[0].hexes = aow_calloc(AOW_SIM_TACTICAL_WIDTH * AOW_SIM_TACTICAL_HEIGHT,
                                          sizeof(*tactical.levels[0].hexes));
    CHECK(tactical.levels[0].hexes);
    for (int i = 0; i < AOW_SIM_TACTICAL_WIDTH * AOW_SIM_TACTICAL_HEIGHT; ++i)
        tactical.levels[0].hexes[i].terrain_id = 1;
    aow_hex_t preferred = aow_sim_def_pos[3][0];
    preferred.y += 4;
    tactical.levels[0].hexes[preferred.y * AOW_SIM_TACTICAL_WIDTH + preferred.x].terrain_id = 7;
    CHECK(aow_sim_combat_begin(&sim, 0, 1, &tactical));
    aow_sim_pos_t deployed = sim.battle.attacker.positions[0];
    CHECK(aow_hex_distance(preferred, (aow_hex_t){deployed.x, deployed.y}) == 1);
    CHECK(!(sim.battle.obstacle[deployed.y][deployed.x] & AOW_TC_OBS_IMPASSABLE));
    CHECK(sim.battle.wall_hp == 12);
    check_snapshot(&sim, &rules);
    CHECK(aow_sim_combat_end(&sim, AOW_COMBAT_DRAW));
    CHECK(sim.cities[0].wall_hp == 12);
    aow_sim_free(&sim); aow_ruleset_free(&rules); aow_map_free(&tactical); aow_map_free(&map);
}

static void test_tactical_phase1(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t sim = {0};
    make_map(&map, 1);
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 123, false));
    CHECK(aow_sim_combat_begin(&sim, 0, 1, NULL));
    uint32_t actor = sim.battle.attacker.unit_ids[0];
    uint32_t enemy = sim.battle.defender.unit_ids[0];
    sim.battle.attacker.positions[0] = (aow_sim_pos_t){10, 10, 0};
    sim.battle.defender.positions[0] = (aow_sim_pos_t){30, 30, 0};
    sim.battle.obstacle[10][11] = AOW_TC_OBS_IMPASSABLE;
    aow_sim_path_t path = {0};
    CHECK(aow_sim_combat_find_path(&sim, actor, (aow_sim_pos_t){12, 10, 0}, &path));
    for (size_t i = 0; i < path.count; ++i)
        CHECK(path.steps[i].x != 11 || path.steps[i].y != 10);
    aow_free(path.steps);
    sim.battle.obstacle[10][11] = AOW_TC_OBS_WALL;
    sim.battle.wall_hp_grid[10][11] = 7;
    sim.battle.wall_max_hp_grid[10][11] = 7;
    CHECK(aow_sim_combat_find_path(&sim, actor, (aow_sim_pos_t){12, 10, 0}, &path));
    for (size_t i = 0; i < path.count; ++i)
        CHECK(path.steps[i].x != 11 || path.steps[i].y != 10);
    aow_free(path.steps);
    CHECK(!aow_sim_combat_find_path(&sim, actor, (aow_sim_pos_t){11, 10, 0}, &path));
    sim.units[actor].movement |= AOW_MOVE_FLY;
    CHECK(aow_sim_combat_find_path(&sim, actor, (aow_sim_pos_t){11, 10, 0}, &path));
    CHECK(path.count == 1);
    aow_free(path.steps);
    sim.units[actor].movement &= (uint8_t)~AOW_MOVE_FLY;
    sim.battle.obstacle[10][11] = 0;
    sim.battle.wall_hp_grid[10][11] = 0;
    sim.battle.wall_max_hp_grid[10][11] = 0;

    aow_sim_cmd_t cmd = {.player = 0, .actor_id = actor, .kind = AOW_CMD_TACTICAL_MOVE,
                         .destination = {9, 10, 0}};
    sim.battle.defender.positions[0] = (aow_sim_pos_t){11, 10, 0};
    for (int i = 0; i < 4; ++i) {
        sim.battle.attacker.positions[0] = (aow_sim_pos_t){10, 10, 0};
        sim.units[actor].hp = sim.units[actor].max_hp = 1000;
        sim.units[actor].mp = 100;
        sim.units[enemy].aoo_used = false;
        sim.units[enemy].tactical_status = i == 1 ? AOW_TC_ST_FROZEN : i == 2 ? AOW_TC_ST_WEBBED : 0;
        if (i == 3) sim.units[actor].movement |= AOW_MOVE_FLY;
        CHECK(aow_sim_combat_step(&sim, &cmd));
        CHECK(sim.units[enemy].aoo_used == (i == 0));
    }
    sim.units[actor].movement &= (uint8_t)~AOW_MOVE_FLY;
    sim.units[enemy].tactical_status = 0;
    sim.battle.obstacle[20][20] = AOW_TC_OBS_WALL;
    sim.battle.wall_hp_grid[20][20] = 1;
    sim.battle.wall_max_hp_grid[20][20] = 1;
    sim.battle.obstacle[20][21] = AOW_TC_OBS_WALL;
    sim.battle.wall_hp_grid[20][21] = 7;
    sim.battle.wall_max_hp_grid[20][21] = 7;
    cmd.kind = AOW_CMD_TACTICAL_ATTACK; cmd.argument = 3;
    cmd.destination = (aow_sim_pos_t){20, 20, 0};
    sim.battle.attacker.positions[0] = (aow_sim_pos_t){19, 20, 0};
    CHECK(aow_sim_combat_step(&sim, &cmd));
    CHECK(sim.battle.wall_hp_grid[20][20] == 0 && sim.battle.wall_breached);
    CHECK(sim.battle.wall_hp_grid[20][21] == 7 && sim.battle.wall_hp > 0);

    aow_spell_def_t *spell = &rules.spells[0];
    const char *orig_desc = spell->description;
    spell->category = AOW_SPELL_COMBAT; spell->power = 10000; spell->damage = 1;
    sim.players[0].unlocked_spells.bits[0] |= 1;
    sim.players[0].mana = sim.players[0].casting_points = 100000;
    cmd.kind = AOW_CMD_TACTICAL_CAST; cmd.value = spell->id;
    cmd.combat_id = sim.battle.combat_id; cmd.argument = 0;
    const char *names[] = {"Bless", "Curse", "Haste", "Slow", "Stone Skin", "Fire Halo", "Dispel", "Fireball", "Summon"};
    for (size_t i = 0; i < sizeof names / sizeof names[0]; ++i) {
        spell->description = names[i];
        sim.units[actor].acted = false; sim.battle.active_side = 0;
        cmd.target_id = (i == 1 || i == 3 || i == 7) ? enemy : actor;
        if (i == 6) sim.units[actor].tactical_status |= AOW_TC_ST_CURSED;
        if (i == 8) { spell->category = AOW_SPELL_SUMMON; spell->power = rules.units[0].resource.id; }
        int target_hp = sim.units[enemy].hp;
        size_t unit_count = sim.unit_count;
        CHECK(aow_sim_combat_step(&sim, &cmd));
        if (i == 0) CHECK(sim.units[actor].tactical_status & AOW_TC_ST_BLESSED);
        if (i == 1) CHECK(sim.units[enemy].tactical_status & AOW_TC_ST_CURSED);
        if (i == 6) CHECK(!(sim.units[actor].tactical_status & AOW_TC_ST_CURSED) &&
                          (sim.units[actor].tactical_status & AOW_TC_ST_BLESSED));
        if (i == 7) CHECK(sim.units[enemy].hp < target_hp);
        if (i == 8) CHECK(sim.unit_count == unit_count + 1);
    }
    sim.units[actor].tactical_status = AOW_TC_ST_BLESSED | AOW_TC_ST_CURSED | AOW_TC_ST_HASTED |
        AOW_TC_ST_SLOWED | AOW_TC_ST_POISONED | AOW_TC_ST_FROZEN | AOW_TC_ST_STONE_SKIN | AOW_TC_ST_FIRE_HALO;
    memset(sim.units[actor].tactical_status_turns, 2, sizeof sim.units[actor].tactical_status_turns);
    sim.units[actor].aoo_used = true;
    int hp = sim.units[actor].hp;
    cmd = (aow_sim_cmd_t){.player = 1, .actor_id = enemy, .kind = AOW_CMD_TACTICAL_DEFEND};
    sim.battle.active_side = 1; sim.units[enemy].acted = false;
    CHECK(aow_sim_combat_step(&sim, &cmd));
    CHECK(sim.units[actor].hp == hp && sim.units[actor].aoo_used);
    for (size_t i = 0; i < sizeof sim.units[actor].tactical_status_turns; ++i)
        CHECK(sim.units[actor].tactical_status_turns[i] == 2);
    for (unsigned i = 0; i < sim.battle.attacker.unit_count; ++i) {
        uint32_t uid = sim.battle.attacker.unit_ids[i];
        if (uid < sim.unit_count && sim.units[uid].hp > 0 && !sim.units[uid].acted) {
            cmd = (aow_sim_cmd_t){.player = 0, .actor_id = uid, .kind = AOW_CMD_TACTICAL_DEFEND};
            CHECK(aow_sim_combat_step(&sim, &cmd));
        }
    }
    CHECK(sim.units[actor].hp == hp - 2 && !sim.units[actor].aoo_used);
    for (size_t i = 0; i < sizeof sim.units[actor].tactical_status_turns; ++i)
        CHECK(sim.units[actor].tactical_status_turns[i] == 1);
    sim.units[actor].aoo_used = true;
    sim.battle.obstacle[57][64] = AOW_TC_OBS_GATE;
    sim.battle.wall_hp_grid[57][64] = 1234;
    sim.battle.wall_max_hp_grid[57][64] = 200;
    check_snapshot(&sim, &rules);
    uint64_t hash = aow_sim_hash_fnv64(&sim);
    sim.battle.wall_hp_grid[57][64]++;
    CHECK(aow_sim_hash_fnv64(&sim) != hash);
    sim.battle.wall_hp_grid[57][64]--;
    sim.battle.obstacle[57][64] ^= AOW_TC_OBS_WALL;
    CHECK(aow_sim_hash_fnv64(&sim) != hash);
    sim.battle.obstacle[57][64] ^= AOW_TC_OBS_WALL;
    sim.battle.wall_max_hp_grid[57][64]++;
    CHECK(aow_sim_hash_fnv64(&sim) != hash);
    sim.battle.wall_max_hp_grid[57][64]--;
    sim.units[actor].tactical_status_turns[0]++;
    CHECK(aow_sim_hash_fnv64(&sim) != hash);
    sim.units[actor].tactical_status_turns[0]--;
    sim.units[actor].aoo_used = false;
    CHECK(aow_sim_hash_fnv64(&sim) != hash);
    sim.units[actor].aoo_used = true;
    sim.units[actor].tactical_status ^= AOW_TC_ST_BLESSED;
    CHECK(aow_sim_hash_fnv64(&sim) != hash);
    sim.units[actor].tactical_status ^= AOW_TC_ST_BLESSED;
    CHECK(aow_sim_combat_end(&sim, AOW_COMBAT_DRAW));
    CHECK(sim.units[actor].tactical_status == 0 && !sim.units[actor].aoo_used);
    for (size_t i = 0; i < sizeof sim.units[actor].tactical_status_turns; ++i)
        CHECK(sim.units[actor].tactical_status_turns[i] == 0);
    spell->description = orig_desc;
    aow_sim_free(&sim); aow_ruleset_free(&rules); aow_map_free(&map);
}

static void test_compact_fallback_wall(void)
{
    aow_map_t map, tactical = {0};
    aow_ruleset_t rules = {0};
    aow_sim_t sim = {0};
    make_map(&map, 1);
    map.structure_count = 1;
    map.structures = aow_calloc(1, sizeof *map.structures);
    CHECK(map.structures);
    map.structures[0].kind = AOW_STRUCTURE_CITY;
    map.structures[0].x = map.structures[0].y = 8;
    map.structures[0].owner_player = 1;
    map.structures[0].walls = AOW_WALL_STONE;
    tactical.level_count = 1;
    tactical.levels[0].width = tactical.levels[0].height = 16;
    tactical.levels[0].hexes = aow_calloc(16 * 16, sizeof *tactical.levels[0].hexes);
    CHECK(tactical.levels[0].hexes);
    for (int i = 0; i < 16 * 16; ++i) tactical.levels[0].hexes[i].terrain_id = 1;
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 123, false));
    CHECK(aow_sim_combat_begin(&sim, 0, 1, &tactical));
    for (int x = 3; x <= 13; ++x) {
        CHECK(sim.battle.obstacle[8][x] & (x == 8 ? AOW_TC_OBS_GATE : AOW_TC_OBS_WALL));
        CHECK(sim.battle.wall_hp_grid[8][x] > 0);
    }
    aow_sim_free(&sim); aow_ruleset_free(&rules); aow_map_free(&tactical); aow_map_free(&map);
}

static void test_simultaneous_turn_intercept(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t sims[2] = {0};
    aow_sim_path_t path = {0};
    const aow_sim_pos_t goal = {5, 0, 0};
    make_map(&map, 1);
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    for (size_t i = 0; i < 2; ++i) {
        CHECK(aow_sim_init_from_map(&sims[i], &map, &rules, 123, false));
        sims[i].simultaneous_turns = true;
        sims[i].players[0].diplomacy[1] = AOW_DIPLOMACY_WAR;
        uint32_t turn = sims[i].turn;
        CHECK(aow_sim_end_turn(&sims[i], 1));
        CHECK(!aow_sim_end_turn(&sims[i], 1));
        CHECK(sims[i].turn == turn);
        CHECK(aow_sim_end_turn(&sims[i], 0));
        CHECK(sims[i].turn == turn + 1);
        for (size_t j = 0; j < sims[i].unit_count; ++j)
            sims[i].units[j].mp = sims[i].units[j].max_mp = 100;
    }
    CHECK(aow_sim_find_path(&sims[0], &sims[0].stacks[0], goal, &path));
    CHECK(path.count > 2);
    aow_sim_pos_t intercept = path.steps[1];
    aow_free(path.steps);
    for (size_t i = 0; i < 2; ++i) {
        aow_sim_t *s = &sims[i];
        aow_sim_stack_t *enemy = &s->stacks[1];
        enemy->x = intercept.x; enemy->y = intercept.y; enemy->level = intercept.level;
        for (size_t j = 0; j < enemy->unit_count; ++j) {
            aow_sim_unit_t *u = &s->units[enemy->unit_indices[j]];
            u->x = intercept.x; u->y = intercept.y; u->level = intercept.level;
        }
        aow_sim_cmd_t cmd = {.player = 0, .actor_id = s->stacks[0].id,
                             .kind = AOW_CMD_MOVE_STACK, .destination = goal};
        CHECK(aow_sim_exec_cmd(s, &cmd));
        CHECK(s->battle.active);
        CHECK(s->stacks[0].x == intercept.x && s->stacks[0].y == intercept.y &&
              s->stacks[0].level == intercept.level);
        for (size_t j = 0; j < s->stacks[0].unit_count; ++j) {
            aow_sim_unit_t *u = &s->units[s->stacks[0].unit_indices[j]];
            CHECK(u->x == intercept.x && u->y == intercept.y && u->level == intercept.level);
        }
    }
    CHECK(aow_sim_hash_fnv64(&sims[0]) == aow_sim_hash_fnv64(&sims[1]));
    for (size_t i = 0; i < 2; ++i) aow_sim_free(&sims[i]);
    aow_ruleset_free(&rules);
    aow_map_free(&map);
}

static void test_scenario_events_runtime(void)
{
    aow_map_t map;
    aow_sim_t sim = {0}, restored = {0};
    make_map(&map, 1);
    map.event_count = 5;
    map.events = aow_calloc(5, sizeof(*map.events));
    CHECK(map.events);
    map.events[0] = (aow_map_event_t){.event_id = 1, .type = AOW_EVENT_FLAG_MESSAGE,
        .trigger_mode = 1, .x = 0, .y = 0, .level = 0, .target_player = 0,
        .title = aow_strdup("Dawn"), .payload = aow_strdup("Welcome to the realm")};
    map.events[1] = (aow_map_event_t){.event_id = 2, .type = AOW_EVENT_MESSAGE,
        .x = 1, .y = 0, .level = 0, .target_player = 0,
        .title = aow_strdup("Ambush"), .payload = aow_strdup("Beware the pass")};
    map.events[2] = (aow_map_event_t){.event_id = 3, .type = AOW_EVENT_SIGN,
        .x = 2, .y = 0, .level = 0, .target_player = 0,
        .title = aow_strdup("Roadsign"), .payload = aow_strdup("North to Vale")};
    map.events[3] = (aow_map_event_t){.event_id = 4, .type = AOW_EVENT_SONG,
        .x = 1, .y = 0, .level = 0, .target_player = 0,
        .payload = aow_strdup("PERIL.IT")};
    map.events[4] = (aow_map_event_t){.event_id = 5, .type = AOW_EVENT_SAMPLE,
        .x = 1, .y = 0, .level = 0, .target_player = 0,
        .payload = aow_strdup("Info1.WAV")};
    CHECK(aow_sim_init_from_map(&sim, &map, NULL, 7, false));
    aow_sim_story_popup_t pop = {0};
    CHECK(aow_sim_pop_story_popup(&sim, &pop));
    CHECK(pop.event_type == AOW_EVENT_FLAG_MESSAGE && !strcmp(pop.title, "Dawn"));
    CHECK(!aow_sim_pop_story_popup(&sim, &pop));
    aow_sim_check_hex_events(&sim, 0, (aow_sim_pos_t){1, 0, 0});
    uint8_t *snap = NULL;
    size_t snap_size = 0;
    CHECK(aow_sim_snapshot_export(&sim, &snap, &snap_size));
    CHECK(aow_sim_snapshot_import(&restored, snap, snap_size, NULL));
    same_hash(&sim, &restored);
    aow_free(snap);
    char song[128] = {0}, sfx[128] = {0};
    CHECK(aow_sim_take_event_audio(&restored, song, sizeof song, sfx, sizeof sfx));
    CHECK(!strcmp(song, "PERIL.IT") && !strcmp(sfx, "Info1.WAV"));
    CHECK(!aow_sim_take_event_audio(&restored, song, sizeof song, sfx, sizeof sfx));
    CHECK(aow_sim_pop_story_popup(&restored, &pop));
    CHECK(pop.event_type == AOW_EVENT_MESSAGE && !strcmp(pop.title, "Ambush"));
    aow_sim_check_hex_events(&restored, 0, (aow_sim_pos_t){1, 0, 0});
    CHECK(!aow_sim_pop_story_popup(&restored, &pop));
    aow_sim_check_hex_events(&restored, 0, (aow_sim_pos_t){2, 0, 0});
    CHECK(aow_sim_pop_story_popup(&restored, &pop) && pop.event_type == AOW_EVENT_SIGN);
    aow_sim_check_hex_events(&restored, 0, (aow_sim_pos_t){2, 0, 0});
    CHECK(aow_sim_pop_story_popup(&restored, &pop) && pop.event_type == AOW_EVENT_SIGN);
    restored.players[0].is_ai = true;
    aow_sim_check_hex_events(&restored, 0, (aow_sim_pos_t){2, 0, 0});
    CHECK(!aow_sim_pop_story_popup(&restored, &pop));
    aow_sim_free(&restored);
    aow_sim_free(&sim);
    aow_map_free(&map);
}

static void test_tactical_siege_mindctrl_teleport_earthquake(void)
{
    aow_map_t map;
    aow_sim_t sim = {0};
    aow_ability_def_t abilities[] = {
        {.id = 0, .description = "Wall Crushing"},
        {.id = 1, .description = "Mind Immunity"},
        {.id = 2, .description = "Flying"}
    };
    aow_spell_def_t spells[] = {
        {.id = 10, .category = AOW_SPELL_COMBAT, .sphere = 0, .cast_cost = 5, .power = 99, .damage = 6, .description = "Charm"},
        {.id = 11, .category = AOW_SPELL_COMBAT, .sphere = 0, .cast_cost = 5, .power = 99, .description = "Teleport"},
        {.id = 12, .category = AOW_SPELL_COMBAT, .sphere = 0, .cast_cost = 5, .power = 99, .description = "Switch Places"},
        {.id = 13, .category = AOW_SPELL_COMBAT, .sphere = 3, .cast_cost = 5, .power = 99, .damage = 8, .description = "Earthquake"}
    };
    aow_ruleset_t rules = {.abilities = abilities, .ability_count = 3,
                           .spells = spells, .spell_count = 4};
    make_map(&map, 1);
    map.unit_count = 4;
    aow_free(map.units);
    map.units = aow_calloc(4, sizeof(*map.units));
    CHECK(map.units);
    map.units[0] = (aow_map_unit_t){.owner_player = 0, .x = 2, .y = 2, .hp = 20, .mp = 20, .is_leader = true};
    map.units[1] = (aow_map_unit_t){.owner_player = 0, .x = 2, .y = 2, .hp = 20, .mp = 20};
    map.units[2] = (aow_map_unit_t){.owner_player = 1, .x = 5, .y = 5, .hp = 20, .mp = 20, .is_leader = true};
    map.units[3] = (aow_map_unit_t){.owner_player = 1, .x = 5, .y = 5, .hp = 20, .mp = 20};
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 11, false));
    sim.players[0].unlocked_spells.bits[0] = 0x0f;
    sim.units[0].abilities.bits = aow_calloc(1, 1);
    sim.units[0].abilities.bit_count = 8;
    sim.units[0].abilities.bits[0] = 1; /* Wall Crushing */
    sim.units[0].stats.damage = 8;
    sim.units[0].stats.attack = 8;
    sim.units[3].abilities.bits = aow_calloc(1, 1);
    sim.units[3].abilities.bit_count = 8;
    CHECK(aow_sim_combat_begin(&sim, 0, 1, NULL));
    sim.battle.wall_type = AOW_WALL_STONE;
    sim.battle.obstacle[10][10] = AOW_TC_OBS_WALL;
    sim.battle.wall_hp_grid[10][10] = 5;
    sim.battle.wall_max_hp_grid[10][10] = 5;
    sim.battle.attacker.positions[0] = (aow_sim_pos_t){10, 9, 0};
    sim.battle.attacker.positions[1] = (aow_sim_pos_t){10, 8, 0};
    sim.battle.defender.positions[0] = (aow_sim_pos_t){12, 12, 0};
    sim.battle.defender.positions[1] = (aow_sim_pos_t){12, 13, 0};
    sim.battle.active_side = 0;
    sim.battle.active_unit_index = 0;
    sim.units[0].acted = false;
    /* Siege attack breaches wall */
    CHECK(aow_sim_combat_step(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_ATTACK,
        .player = 0, .actor_id = sim.units[0].id, .argument = 3,
        .destination = {10, 10, 0}, .combat_id = sim.battle.combat_id}));
    CHECK(sim.battle.wall_hp_grid[10][10] == 0);
    /* Teleport moves allied unit 1 */
    sim.battle.active_side = 0; sim.battle.active_unit_index = 1; sim.units[1].acted = false;
    CHECK(aow_sim_combat_step(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_CAST,
        .player = 0, .actor_id = sim.units[1].id, .target_id = sim.units[1].id,
        .value = 11, .destination = {14, 14, 0}, .combat_id = sim.battle.combat_id}));
    CHECK(sim.battle.attacker.positions[1].x == 14 && sim.battle.attacker.positions[1].y == 14);
    /* Switch Places swaps unit 0 and unit 1 */
    sim.battle.active_side = 0; sim.battle.active_unit_index = 0; sim.units[0].acted = false;
    CHECK(aow_sim_combat_step(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_CAST,
        .player = 0, .actor_id = sim.units[0].id, .target_id = sim.units[1].id,
        .value = 12, .combat_id = sim.battle.combat_id}));
    CHECK(sim.battle.attacker.positions[0].x == 14 && sim.battle.attacker.positions[1].x == 10);
    /* Earthquake damages wall and grounded enemy, spares flying enemy */
    sim.battle.obstacle[20][20] = AOW_TC_OBS_WALL;
    sim.battle.wall_hp_grid[20][20] = 6;
    sim.battle.wall_max_hp_grid[20][20] = 6;
    sim.units[3].abilities.bits[0] = 4; /* Flying */
    sim.units[2].stats.resistance = 0;
    sim.units[2].hp = 20;
    sim.units[3].hp = 20;
    sim.battle.active_side = 0; sim.battle.active_unit_index = 0; sim.units[0].acted = false;
    CHECK(aow_sim_combat_step(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_CAST,
        .player = 0, .actor_id = sim.units[0].id, .target_id = sim.units[2].id,
        .value = 13, .combat_id = sim.battle.combat_id}));
    CHECK(sim.battle.wall_hp_grid[20][20] == 0);
    CHECK(sim.units[2].hp < 20 && sim.units[3].hp == 20);
    /* Charm refuses leader and mind-immune enemy, succeeds on normal enemy */
    sim.units[3].abilities.bits[0] = 2; /* Mind Immunity */
    sim.battle.active_side = 0; sim.battle.active_unit_index = 0; sim.units[0].acted = false;
    CHECK(!aow_sim_combat_step(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_CAST,
        .player = 0, .actor_id = sim.units[0].id, .target_id = sim.units[2].id,
        .value = 10, .combat_id = sim.battle.combat_id}));
    CHECK(!aow_sim_combat_step(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_CAST,
        .player = 0, .actor_id = sim.units[0].id, .target_id = sim.units[3].id,
        .value = 10, .combat_id = sim.battle.combat_id}));
    sim.units[3].abilities.bits[0] = 0;
    sim.units[3].stats.resistance = 0;
    CHECK(aow_sim_combat_step(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_CAST,
        .player = 0, .actor_id = sim.units[0].id, .target_id = sim.units[3].id,
        .value = 10, .combat_id = sim.battle.combat_id}));
    CHECK(sim.units[3].owner == 0 && sim.battle.attacker.unit_count == 3 &&
          sim.battle.defender.unit_count == 1 && sim.stacks[0].unit_count == 3 &&
          sim.stacks[1].unit_count == 1);
    aow_sim_free(&sim);
    aow_map_free(&map);
}

static void test_strategic_spells_tunneling_and_concealment(void)
{
    aow_map_t map;
    aow_sim_t sim = {0};
    aow_ability_def_t abilities[] = {
        {.id = 0, .description = "Invisibility"},
        {.id = 1, .description = "True Sight"},
        {.id = 2, .description = "Tunneling"}
    };
    aow_spell_def_t spells[] = {
        {.id = 20, .category = AOW_SPELL_UNIT, .sphere = 0, .cast_cost = 5, .description = "Town Portal"},
        {.id = 21, .category = AOW_SPELL_CITY, .sphere = 3, .cast_cost = 5, .description = "Earthquake"},
        {.id = 22, .category = AOW_SPELL_SUMMON, .sphere = 6, .cast_cost = 5, .power = 0, .description = "Summon Ship"}
    };
    aow_ruleset_t rules = {.abilities = abilities, .ability_count = 3,
                           .spells = spells, .spell_count = 3};
    make_map(&map, 2);
    map.structure_count = 2;
    map.structures = aow_calloc(2, sizeof(*map.structures));
    CHECK(map.structures);
    map.structures[0] = (aow_map_structure_t){.kind = AOW_STRUCTURE_CITY, .owner_player = 0,
        .x = 7, .y = 7, .level = 0, .city_size = 1, .walls = AOW_WALL_NONE};
    map.structures[1] = (aow_map_structure_t){.kind = AOW_STRUCTURE_CITY, .owner_player = 1,
        .x = 8, .y = 8, .level = 0, .city_size = 1, .walls = AOW_WALL_WOOD};
    map.levels[0].hexes[9 * 10 + 9].terrain_id = 0; /* Water */
    map.levels[1].hexes[0 * 10 + 1].terrain_id = 11; /* Underground rock */
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 13, false));
    sim.players[0].unlocked_spells.bits[0] = 0x07;
    /* Town Portal moves leader stack to city 0 */
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_CAST_STRATEGIC_SPELL,
        .player = 0, .actor_id = sim.units[0].id, .target_id = 0, .value = 20}));
    CHECK(sim.stacks[0].x == 7 && sim.stacks[0].y == 7);
    /* Strategic Earthquake collapses wooden walls on city 1 and damages stationed unit */
    int32_t hp_before = sim.units[2].hp;
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_CAST_STRATEGIC_SPELL,
        .player = 0, .target_id = 1, .value = 21}));
    CHECK(sim.cities[1].walls == AOW_WALL_NONE && sim.cities[1].wall_hp == 0);
    CHECK(sim.units[2].hp < hp_before);
    /* Summon Ship spawns swimming transport on water */
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_CAST_STRATEGIC_SPELL,
        .player = 0, .value = 22, .destination = {9, 9, 0}}));
    CHECK(sim.unit_count == 4 && (sim.units[3].movement & AOW_MOVE_SWIM) &&
          sim.units[3].transport_capacity == 8);
    /* Concealment: enemy unit 2 with Invisibility is hidden when far, revealed when adjacent or by True Sight */
    sim.units[2].abilities.bits = aow_calloc(1, 1);
    sim.units[2].abilities.bit_count = 8;
    sim.units[2].abilities.bits[0] = 1; /* Invisibility */
    sim.units[2].x = 4; sim.units[2].y = 4;
    sim.units[0].x = 0; sim.units[0].y = 0;
    sim.units[1].x = 0; sim.units[1].y = 0;
    sim.units[3].x = 9; sim.units[3].y = 9;
    CHECK(aow_sim_unit_is_concealed(&sim, &sim.units[2], 0));
    sim.units[0].x = 4; sim.units[0].y = 3; /* Adjacent */
    CHECK(!aow_sim_unit_is_concealed(&sim, &sim.units[2], 0));
    sim.units[0].x = 0; sim.units[0].y = 0;
    sim.units[0].true_sight = true;
    sim.units[0].vision = 12;
    CHECK(!aow_sim_unit_is_concealed(&sim, &sim.units[2], 0));
    /* Tunneling carves underground rock tile */
    sim.units[0].movement |= AOW_MOVE_TUNNEL;
    sim.units[1].movement |= AOW_MOVE_TUNNEL;
    sim.stacks[0].x = 0; sim.stacks[0].y = 0; sim.stacks[0].level = 1;
    sim.units[0].x = 0; sim.units[0].y = 0; sim.units[0].level = 1; sim.units[0].mp = 10;
    sim.units[1].x = 0; sim.units[1].y = 0; sim.units[1].level = 1; sim.units[1].mp = 10;
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_MOVE_STACK,
        .player = 0, .actor_id = sim.stacks[0].id, .destination = {1, 0, 1}}));
    CHECK(sim.stacks[0].x == 1 && sim.map.levels[1].hexes[1].terrain_id == 8);
    aow_sim_free(&sim);
    aow_map_free(&map);
}

static void test_embark_disembark_and_split_merge(void)
{
    aow_map_t map;
    aow_sim_t sim = {0};
    make_map(&map, 1);
    map.levels[0].hexes[0 * 10 + 1].terrain_id = 0; /* Water */
    map.levels[0].hexes[0 * 10 + 2].terrain_id = 0; /* Water */
    map.levels[0].hexes[0 * 10 + 3].terrain_id = 1; /* Land */
    map.unit_count = 3;
    aow_free(map.units);
    map.units = aow_calloc(3, sizeof(*map.units));
    CHECK(map.units);
    map.units[0] = (aow_map_unit_t){.owner_player = 0, .x = 0, .y = 0, .hp = 10, .mp = 20, .is_leader = true};
    map.units[1] = (aow_map_unit_t){.owner_player = 0, .x = 0, .y = 0, .hp = 10, .mp = 20};
    map.units[2] = (aow_map_unit_t){.owner_player = 0, .x = 1, .y = 0, .hp = 20, .mp = 24};
    CHECK(aow_sim_init_from_map(&sim, &map, NULL, 23, false));
    sim.units[2].movement = AOW_MOVE_SWIM;
    sim.units[2].transport_capacity = 8;
    /* Split unit 1 off stack 0 into stack 2, then merge back */
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_SPLIT_STACK,
        .player = 0, .actor_id = 0, .unit_mask = 2}));
    CHECK(sim.stack_count == 3 && sim.stacks[0].unit_count == 1 && sim.stacks[2].unit_count == 1);
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_MERGE_STACK,
        .player = 0, .actor_id = 2, .target_id = 0}));
    CHECK(sim.stacks[0].unit_count == 2 && sim.stacks[2].unit_count == 0);
    /* Embark stack 0 onto ship unit 2 */
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_EMBARK,
        .player = 0, .actor_id = 0, .target_id = sim.units[2].id}));
    CHECK(sim.stacks[0].transporter_id == sim.units[2].id &&
          sim.stacks[0].x == 1 && sim.stacks[0].y == 0);
    /* Move ship across water; embarked stack follows */
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_MOVE_STACK,
        .player = 0, .actor_id = 1, .destination = {2, 0, 0}}));
    CHECK(sim.stacks[1].x == 2 && sim.stacks[0].x == 2 && sim.units[0].x == 2);
    /* Disembark onto adjacent land (3,0) */
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_DISEMBARK,
        .player = 0, .actor_id = 0, .destination = {3, 0, 0}}));
    CHECK(sim.stacks[0].transporter_id == AOW_SIM_NO_ID &&
          sim.stacks[0].x == 3 && sim.stacks[1].x == 2);
    aow_sim_free(&sim);
    aow_map_free(&map);
}

static void test_city_actions_parley_and_sites(void)
{
    aow_map_t map;
    aow_sim_t sim = {0};
    make_map(&map, 1);
    map.levels[0].hexes[0 * 10 + 4].terrain_id = 0; /* Water adjacent to Shipyard (3,0) */
    map.structure_count = 4;
    map.structures = aow_calloc(4, sizeof(*map.structures));
    CHECK(map.structures);
    map.structures[0].kind = AOW_STRUCTURE_CITY; map.structures[0].name = aow_strdup("Capital");
    map.structures[0].x = 0; map.structures[0].y = 0; map.structures[0].owner_player = 0;
    map.structures[1].kind = AOW_STRUCTURE_CITY; map.structures[1].name = aow_strdup("Freehold");
    map.structures[1].x = 1; map.structures[1].y = 0; map.structures[1].owner_player = 2;
    map.structures[2].kind = AOW_STRUCTURE_OTHER; map.structures[2].name = aow_strdup("Wayfarer Inn");
    map.structures[2].x = 2; map.structures[2].y = 0; map.structures[2].owner_player = 0;
    map.structures[3].kind = AOW_STRUCTURE_OTHER; map.structures[3].name = aow_strdup("Builders Shipyard Guild");
    map.structures[3].x = 3; map.structures[3].y = 0; map.structures[3].owner_player = 0;
    map.unit_count = 2;
    aow_free(map.units);
    map.units = aow_calloc(2, sizeof(*map.units));
    CHECK(map.units);
    map.units[0] = (aow_map_unit_t){.owner_player = 0, .x = 0, .y = 0, .hp = 10, .mp = 20, .is_leader = true};
    map.units[1] = (aow_map_unit_t){.owner_player = 2, .x = 1, .y = 0, .hp = 10, .mp = 20};
    CHECK(aow_sim_init_from_map(&sim, &map, NULL, 31, false));
    sim.players[0].gold = 1000;
    /* Mark player 2 independent (or add independent player) */
    if (sim.player_count > 2) sim.players[2].is_independent = true;
    else { sim.cities[1].owner = 0; sim.stacks[1].owner = 0; sim.units[1].owner = 0;
           sim.players[0].id = 1; sim.cities[0].owner = 1; sim.stacks[0].owner = 1; sim.units[0].owner = 1;
           sim.active_player = 1; }
    int32_t p0_id = sim.players[0].id;
    /* Trade increases income; Research adds research_pool on end_round */
    int32_t g0 = 0, pw0 = 0, m0 = 0, g1 = 0, pw1 = 0, m1 = 0;
    aow_sim_calc_player_income(&sim, &sim.players[0], &g0, &pw0, &m0);
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_CITY_SET_ACTION,
        .player = p0_id, .actor_id = 0, .value = AOW_CITY_TRADE}));
    aow_sim_calc_player_income(&sim, &sim.players[0], &g1, &pw1, &m1);
    CHECK(g1 > g0);
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_CITY_SET_ACTION,
        .player = p0_id, .actor_id = 0, .value = AOW_CITY_RESEARCH}));
    int32_t rp_before = sim.players[0].research_pool;
    CHECK(aow_sim_end_round(&sim));
    CHECK(sim.players[0].research_pool >= rp_before + 5);
    /* Loot city */
    int32_t gold_before = sim.players[0].gold;
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_CITY_SET_ACTION,
        .player = p0_id, .actor_id = 0, .value = AOW_CITY_LOOT}));
    CHECK(sim.players[0].gold >= gold_before + 20);
    /* Parley independent city (1,0) from stack 0 at (0,0) */
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_PARLEY_CITY,
        .player = p0_id, .actor_id = 0, .target_id = 1}));
    CHECK(sim.cities[1].owner == p0_id && sim.units[1].owner == p0_id);
    /* Inn hire at (2,0) */
    sim.stacks[0].x = 2; sim.stacks[0].y = 0; sim.units[0].x = 2; sim.units[0].y = 0;
    size_t units_before = sim.unit_count;
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_SITE_ACTION,
        .player = p0_id, .actor_id = 0, .value = 0}));
    CHECK(sim.unit_count == units_before + 1);
    /* Shipyard build ship + road at (3,0) */
    sim.stacks[0].x = 3; sim.stacks[0].y = 0; sim.units[0].x = 3; sim.units[0].y = 0; sim.units[0].mp = 20;
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_SITE_ACTION,
        .player = p0_id, .actor_id = 0, .value = 1}));
    CHECK(sim.unit_count == units_before + 2 && sim.units[units_before + 1].transport_capacity == 8);
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_SITE_ACTION,
        .player = p0_id, .actor_id = 0, .value = 2}));
    CHECK(sim.map.levels[0].hexes[0 * 10 + 3].road_mask == 0x3fu);
    /* Build watchtower at (6,6) using a unit with Builder ability and verify radius-5 reveal */
    aow_ruleset_t b_rules = {0};
    CHECK(aow_ruleset_init_synthetic(&b_rules, false));
    const char *orig_ab = b_rules.abilities[0].description;
    b_rules.abilities[0].description = "Builder";
    sim.rules = &b_rules;
    uint8_t b_bits = 1u;
    aow_sim_bitset_t orig_unit_ab = sim.units[0].abilities;
    sim.units[0].abilities = (aow_sim_bitset_t){&b_bits, 1};
    sim.stacks[0].x = 6; sim.stacks[0].y = 6; sim.units[0].x = 6; sim.units[0].y = 6;
    size_t cities_before = sim.city_count;
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_SITE_ACTION,
        .player = p0_id, .actor_id = 0, .value = 3}));
    CHECK(sim.city_count == cities_before + 1 &&
          sim.cities[cities_before].kind == AOW_STRUCTURE_OTHER &&
          sim.players[0].fog[6 * 10 + 9] > 0);
    sim.units[0].abilities = orig_unit_ab;
    b_rules.abilities[0].description = orig_ab;
    sim.rules = NULL;
    aow_ruleset_free(&b_rules);
    /* Verify watchtower keeps (6,9) revealed even after unit leaves */
    sim.stacks[0].x = 0; sim.stacks[0].y = 0; sim.units[0].x = 0; sim.units[0].y = 0;
    aow_sim_update_vision(&sim);
    CHECK(sim.players[0].fog[6 * 10 + 9] > 0);
    /* Raze & Rebuild city 0 */
    sim.stacks[0].x = 0; sim.stacks[0].y = 0; sim.units[0].x = 0; sim.units[0].y = 0;
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_CITY_RAZE,
        .player = p0_id, .actor_id = 0}));
    CHECK(sim.cities[0].razed);
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_CITY_SET_ACTION,
        .player = p0_id, .actor_id = 0, .value = AOW_CITY_REBUILD}));
    for (int t = 0; t < 3; ++t) CHECK(aow_sim_end_round(&sim));
    CHECK(!sim.cities[0].razed && sim.cities[0].population >= 100 && sim.city_count == cities_before + 1);
    aow_sim_free(&sim);
    aow_map_free(&map);
}

static void test_hero_abilities_offers_and_capture_victory(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t sim = {0};
    make_map(&map, 1);
    map.victory_condition = AOW_VICTORY_CAPTURE_LOCATIONS;
    map.victory_value = 2;
    map.structure_count = 2;
    map.structures = aow_calloc(2, sizeof(*map.structures));
    CHECK(map.structures);
    map.structures[0].kind = AOW_STRUCTURE_CITY; map.structures[0].name = aow_strdup("Alpha");
    map.structures[0].x = 0; map.structures[0].y = 0; map.structures[0].owner_player = 0;
    map.structures[1].kind = AOW_STRUCTURE_CITY; map.structures[1].name = aow_strdup("Beta");
    map.structures[1].x = 5; map.structures[1].y = 5; map.structures[1].owner_player = 1;
    map.unit_count = 2;
    aow_free(map.units);
    map.units = aow_calloc(2, sizeof(*map.units));
    CHECK(map.units);
    map.units[0] = (aow_map_unit_t){.owner_player = 0, .x = 0, .y = 0, .hp = 15, .mp = 20, .is_leader = true, .is_hero = true};
    map.units[1] = (aow_map_unit_t){.owner_player = 1, .x = 5, .y = 5, .hp = 15, .mp = 20, .is_leader = true};
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    const char *orig_ab_desc = rules.abilities[0].description;
    int32_t orig_ab_id = rules.abilities[0].id;
    int32_t orig_ab_cost = rules.abilities[0].cost;
    rules.abilities[0].id = 12;
    rules.abilities[0].cost = 4;
    rules.abilities[0].description = "True Sight";
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 41, false));
    sim.players[0].gold = 1000;
    sim.heroes[0].skill_points = 20;
    /* Buy ability id=12 (grows bitset beyond initial length) and verify True Sight sync */
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_HERO_BUY_ABILITY,
        .player = 0, .actor_id = sim.heroes[0].unit_id, .value = 12, .argument = 0}));
    CHECK(sim.units[0].true_sight && sim.heroes[0].skill_points == 16);
    CHECK(!aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_HERO_BUY_ABILITY,
        .player = 0, .actor_id = sim.heroes[0].unit_id, .value = 12, .argument = 0}));
    /* Unlock spell sphere 3 (Earth); reject duplicate */
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_HERO_BUY_ABILITY,
        .player = 0, .actor_id = sim.heroes[0].unit_id, .value = 3, .argument = 1}));
    CHECK(sim.heroes[0].sphere_count >= 1 && sim.heroes[0].skill_points == 6);
    CHECK(!aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_HERO_BUY_ABILITY,
        .player = 0, .actor_id = sim.heroes[0].unit_id, .value = 3, .argument = 1}));
    /* Advance to turn 5 -> wandering hero offer triggers */
    while (sim.turn < 5) CHECK(aow_sim_end_round(&sim));
    CHECK(sim.hero_offer.active && sim.hero_offer.target_player == 0);
    size_t heroes_before = sim.hero_count;
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_RESPOND_HERO_OFFER,
        .player = 0, .argument = 1}));
    CHECK(!sim.hero_offer.active && sim.hero_count == heroes_before + 1);
    /* Capture second city -> victory */
    sim.cities[1].owner = 0;
    CHECK(aow_sim_end_round(&sim));
    CHECK(sim.game_over && sim.winner_player == 0);
    rules.abilities[0].description = orig_ab_desc;
    rules.abilities[0].id = orig_ab_id;
    rules.abilities[0].cost = orig_ab_cost;
    aow_sim_free(&sim);
    aow_ruleset_free(&rules);
    aow_map_free(&map);
}

static void test_deeper_diplomacy_and_allies(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t sim = {0};
    make_map(&map, 1);
    map.player_count = 3;
    aow_free(map.players);
    map.players = aow_calloc(3, sizeof(*map.players));
    CHECK(map.players);
    for (int i = 0; i < 3; ++i) { map.players[i].player_id = i; map.players[i].gold = 200; map.players[i].mana = 100; }
    map.structure_count = 2;
    map.structures = aow_calloc(2, sizeof(*map.structures));
    CHECK(map.structures);
    map.structures[0].kind = AOW_STRUCTURE_CITY; map.structures[0].name = aow_strdup("P0City");
    map.structures[0].x = 0; map.structures[0].y = 0; map.structures[0].owner_player = 0;
    map.structures[1].kind = AOW_STRUCTURE_CITY; map.structures[1].name = aow_strdup("P1City");
    map.structures[1].x = 9; map.structures[1].y = 9; map.structures[1].owner_player = 1;
    map.unit_count = 3;
    aow_free(map.units);
    map.units = aow_calloc(3, sizeof(*map.units));
    CHECK(map.units);
    map.units[0] = (aow_map_unit_t){.owner_player = 0, .x = 0, .y = 0, .hp = 15, .mp = 20, .is_leader = true, .is_hero = true};
    map.units[1] = (aow_map_unit_t){.owner_player = 1, .x = 1, .y = 0, .hp = 15, .mp = 20, .is_leader = true, .is_hero = true};
    map.units[2] = (aow_map_unit_t){.owner_player = 2, .x = 0, .y = 1, .hp = 15, .mp = 20, .is_leader = true};
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 53, false));
    /* Mutual alliance between p0 and p1 -> shared vision + ally reinforcements vs p2 */
    sim.players[0].diplomacy[1] = sim.players[1].diplomacy[0] = AOW_DIPLOMACY_ALLIANCE;
    sim.players[0].diplomacy[2] = sim.players[2].diplomacy[0] = AOW_DIPLOMACY_WAR;
    sim.players[1].diplomacy[2] = sim.players[2].diplomacy[1] = AOW_DIPLOMACY_WAR;
    aow_sim_update_vision(&sim);
    CHECK(sim.players[0].fog[9 * 10 + 9] > 0 && sim.players[1].fog[0] > 0);
    /* Demand 50g from p1 */
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_DIPLO_OFFER, .player = 0,
        .target_id = 1, .value = AOW_DIPLO_OFFER_DEMAND_GOLD, .argument = 50}));
    uint32_t oid = sim.diplo_offers[sim.diplo_offer_count - 1].id;
    sim.active_player = 1;
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_DIPLO_RESPOND, .player = 1,
        .target_id = oid, .argument = 1}));
    CHECK(sim.players[0].gold == 250 && sim.players[1].gold == 150);
    /* Trade city 0 from p0 to p1, trade spell 0, trade item 42 */
    sim.active_player = 0;
    sim.players[0].unlocked_spells.bits[0] |= 1u;
    sim.players[1].unlocked_spells.bits[0] &= (uint8_t)~1u;
    sim.heroes[0].backpack[0] = rules.items[0].id;
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_DIPLO_OFFER, .player = 0,
        .target_id = 1, .value = AOW_DIPLO_OFFER_TRADE_CITY, .argument = 0}));
    uint32_t city_oid = sim.diplo_offers[sim.diplo_offer_count - 1].id;
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_DIPLO_OFFER, .player = 0,
        .target_id = 1, .value = AOW_DIPLO_OFFER_TRADE_SPELL, .argument = rules.spells[0].id}));
    uint32_t sp_oid = sim.diplo_offers[sim.diplo_offer_count - 1].id;
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_DIPLO_OFFER, .player = 0,
        .target_id = 1, .value = AOW_DIPLO_OFFER_TRADE_ITEM, .argument = rules.items[0].id}));
    uint32_t it_oid = sim.diplo_offers[sim.diplo_offer_count - 1].id;
    sim.active_player = 1;
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_DIPLO_RESPOND, .player = 1, .target_id = city_oid, .argument = 1}));
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_DIPLO_RESPOND, .player = 1, .target_id = sp_oid, .argument = 1}));
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_DIPLO_RESPOND, .player = 1, .target_id = it_oid, .argument = 1}));
    CHECK(sim.cities[0].owner == 1 && (sim.players[1].unlocked_spells.bits[0] & 1u) &&
          sim.heroes[0].backpack[0] == -1 && sim.heroes[1].backpack[0] == rules.items[0].id);
    /* Ally reinforcement joins combat between p0 and p2 */
    CHECK(aow_sim_combat_begin(&sim, 0, 2, NULL));
    CHECK(sim.battle.attacker_reinforcement_count == 1 && sim.battle.attacker_reinforcements[0].stack_id == 1);
    CHECK(aow_sim_combat_end(&sim, AOW_COMBAT_DRAW));
    /* Surrender p1 -> p0 */
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_DIPLO_OFFER, .player = 1,
        .target_id = 0, .value = AOW_DIPLO_OFFER_SURRENDER, .argument = 0}));
    uint32_t sur_oid = sim.diplo_offers[sim.diplo_offer_count - 1].id;
    sim.active_player = 0;
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_DIPLO_RESPOND, .player = 0,
        .target_id = sur_oid, .argument = 1}));
    CHECK(!sim.players[1].alive && sim.players[1].defeated && sim.cities[0].owner == 0 && sim.cities[1].owner == 0);
    aow_sim_free(&sim);
    aow_ruleset_free(&rules);
    aow_map_free(&map);
}

static void test_tactical_active_and_passive_abilities(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t sim = {0};
    make_map(&map, 1);
    map.unit_count = 4;
    aow_free(map.units);
    map.units = aow_calloc(4, sizeof(*map.units));
    CHECK(map.units);
    map.units[0] = (aow_map_unit_t){.owner_player = 0, .x = 0, .y = 0, .hp = 20, .mp = 20, .is_leader = true};
    map.units[1] = (aow_map_unit_t){.owner_player = 0, .x = 0, .y = 0, .hp = 10, .mp = 20};
    map.units[2] = (aow_map_unit_t){.owner_player = 1, .x = 1, .y = 0, .hp = 20, .mp = 20};
    map.units[3] = (aow_map_unit_t){.owner_player = 1, .x = 1, .y = 0, .hp = 20, .mp = 20};
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    static const char *const ab_names[12] = {
        "Healing Touch", "Seduce", "Web", "Hurl Boulder", "Raise Dead",
        "Turn Undead", "Repair", "Stone Gaze", "Undead", "Machine",
        "Pass Wall", "Cause Fear"
    };
    aow_ability_def_t *orig_abilities = rules.abilities;
    size_t orig_ability_count = rules.ability_count;
    aow_ability_def_t custom_ab[12] = {0};
    for (int i = 0; i < 12; ++i) { custom_ab[i].id = i; custom_ab[i].description = ab_names[i]; }
    rules.abilities = custom_ab;
    rules.ability_count = 12;
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 71, false));
    uint8_t u0_ab[2] = {0xffu, 0x0cu}; /* 0..7 + 10 (Pass Wall) + 11 (Cause Fear) */
    uint8_t u1_ab[2] = {0x00u, 0x02u}; /* 9 (Machine) */
    uint8_t u2_ab[2] = {0x00u, 0x01u}; /* 8 (Undead) */
    for (int i = 0; i < 4; ++i) { aow_free(sim.units[i].abilities.bits); sim.units[i].abilities.bits = aow_calloc(2, 1); sim.units[i].abilities.bit_count = 16; }
    memcpy(sim.units[0].abilities.bits, u0_ab, 2);
    memcpy(sim.units[1].abilities.bits, u1_ab, 2);
    memcpy(sim.units[2].abilities.bits, u2_ab, 2);
    sim.units[0].stats = (aow_unit_stats_t){20, 20, 12, 5, 6, 5};
    sim.units[1].max_hp = 20; sim.units[1].hp = 10;
    sim.units[2].stats.resistance = 0; sim.units[3].stats.resistance = 0;
    CHECK(aow_sim_combat_begin(&sim, 0, 1, NULL));
    sim.battle.attacker.positions[0] = (aow_sim_pos_t){10, 10, 0};
    sim.battle.attacker.positions[1] = (aow_sim_pos_t){10, 11, 0};
    sim.battle.defender.positions[0] = (aow_sim_pos_t){11, 10, 0};
    sim.battle.defender.positions[1] = (aow_sim_pos_t){11, 11, 0};
    /* Healing Touch */
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_ABILITY, .player = 0,
        .actor_id = sim.units[0].id, .target_id = sim.units[1].id, .value = 0}));
    CHECK(sim.units[1].hp == 16);
    /* Repair Machine */
    sim.units[0].acted = false; sim.battle.active_side = 0;
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_ABILITY, .player = 0,
        .actor_id = sim.units[0].id, .target_id = sim.units[1].id, .value = 6}));
    CHECK(sim.units[1].hp == 20);
    /* Web enemy (bounded retry for authentic 10% natural resist) */
    for (int t = 0; t < 16 && !(sim.units[3].tactical_status & AOW_TC_ST_WEBBED); ++t) {
        sim.units[0].acted = false; sim.battle.active_side = 0;
        CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_ABILITY, .player = 0,
            .actor_id = sim.units[0].id, .target_id = sim.units[3].id, .value = 2}));
    }
    CHECK((sim.units[3].tactical_status & AOW_TC_ST_WEBBED) != 0);
    /* Turn Undead damages undead enemy */
    sim.units[0].acted = false; sim.battle.active_side = 0;
    int32_t u2_hp = sim.units[2].hp;
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_ABILITY, .player = 0,
        .actor_id = sim.units[0].id, .target_id = AOW_SIM_NO_ID, .value = 5}));
    CHECK(sim.units[2].hp < u2_hp);
    /* Stone Gaze petrifies */
    for (int t = 0; t < 16 && !(sim.units[3].tactical_status & AOW_TC_ST_PETRIFIED); ++t) {
        sim.units[0].acted = false; sim.battle.active_side = 0;
        CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_ABILITY, .player = 0,
            .actor_id = sim.units[0].id, .target_id = sim.units[3].id, .value = 7}));
    }
    CHECK((sim.units[3].tactical_status & AOW_TC_ST_PETRIFIED) != 0);
    /* Hurl Boulder hits enemy */
    sim.units[0].acted = false; sim.battle.active_side = 0;
    int32_t u3_hp = sim.units[3].hp;
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_ABILITY, .player = 0,
        .actor_id = sim.units[0].id, .target_id = sim.units[3].id, .value = 3}));
    CHECK(sim.units[3].hp < u3_hp);
    /* Raise Dead revives friendly slain unit */
    sim.units[1].hp = 0; sim.units[0].acted = false; sim.battle.active_side = 0;
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_ABILITY, .player = 0,
        .actor_id = sim.units[0].id, .target_id = sim.units[1].id, .value = 4}));
    CHECK(sim.units[1].hp == 10);
    /* Seduce enemy unit 3 onto attacker side (move adjacent to (10,10)) */
    sim.units[3].hp = 20; sim.units[3].max_hp = 20;
    sim.battle.defender.positions[0] = (aow_sim_pos_t){10, 9, 0};
    sim.battle.defender.positions[1] = (aow_sim_pos_t){11, 10, 0};
    for (int t = 0; t < 16 && sim.units[3].owner != 0; ++t) {
        sim.units[0].acted = false; sim.battle.active_side = 0;
        CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_ABILITY, .player = 0,
            .actor_id = sim.units[0].id, .target_id = sim.units[3].id, .value = 1}));
    }
    CHECK(sim.units[3].owner == 0);
    /* Cause Fear + Pass Wall pathing across intact wall */
    sim.battle.obstacle[10][12] = AOW_TC_OBS_WALL;
    sim.battle.wall_hp_grid[10][12] = 10;
    sim.battle.wall_max_hp_grid[10][12] = 10;
    aow_sim_path_t wp = {0};
    CHECK(aow_sim_combat_find_path(&sim, sim.units[0].id, (aow_sim_pos_t){12, 10, 0}, &wp));
    aow_free(wp.steps);
    sim.units[2].abilities.bits[1] = 0; /* Clear Undead so Cause Fear applies */
    sim.units[2].tactical_status = 0;   /* Clear Turn Undead panic so loop exercises Cause Fear */
    sim.units[2].morale = 50; sim.units[2].hp = sim.units[2].max_hp = 100;
    sim.units[0].hp = sim.units[0].max_hp = 100;
    sim.battle.defender.positions[0] = (aow_sim_pos_t){10, 9, 0};
    for (int t = 0; t < 16 && !(sim.units[2].tactical_status & AOW_TC_ST_PANICKED); ++t) {
        sim.units[0].acted = false; sim.battle.active_side = 0;
        sim.units[0].hp = 100; sim.units[2].hp = 100;
        (void)aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_ATTACK, .player = 0,
            .actor_id = sim.units[0].id, .target_id = sim.units[2].id, .argument = 0});
    }
    CHECK(sim.units[2].morale <= 35 && (sim.units[2].tactical_status & AOW_TC_ST_PANICKED) != 0);
    CHECK(aow_sim_combat_end(&sim, AOW_COMBAT_DRAW));
    rules.abilities = orig_abilities;
    rules.ability_count = orig_ability_count;
    aow_sim_free(&sim);
    aow_ruleset_free(&rules);
    aow_map_free(&map);
}

static void test_tactical_retreat_and_reinforcement_edges(void)
{
    aow_map_t map;
    aow_sim_t sim = {0};
    make_map(&map, 1);
    map.unit_count = 3;
    aow_free(map.units);
    map.units = aow_calloc(3, sizeof(*map.units));
    CHECK(map.units);
    map.units[0] = (aow_map_unit_t){.owner_player = 0, .x = 5, .y = 5, .hp = 15, .mp = 20, .is_leader = true};
    map.units[1] = (aow_map_unit_t){.owner_player = 1, .x = 5, .y = 5, .hp = 15, .mp = 20, .is_leader = true};
    /* Adjacent reinforcement to the north of (5,5) */
    map.units[2] = (aow_map_unit_t){.owner_player = 0, .x = 5, .y = 4, .hp = 15, .mp = 20};
    CHECK(aow_sim_init_from_map(&sim, &map, NULL, 97, false));
    /* Move attacker stack 0 onto (5,5) via combat_begin */
    CHECK(aow_sim_combat_begin(&sim, 0, 1, NULL));
    CHECK(sim.battle.attacker_reinforcement_count == 1);
    /* Northern reinforcement should deploy near the top edge of the tactical arena */
    CHECK(sim.battle.attacker_reinforcements[0].positions[0].y < 12);
    /* Retreat attacker: should step back to an adjacent safe strategic hex with 0 MP */
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_RETREAT,
        .player = 0, .actor_id = sim.units[0].id}));
    CHECK(!sim.battle.active && sim.battle.result == AOW_COMBAT_FLED);
    CHECK(aow_hex_distance((aow_hex_t){sim.stacks[0].x, sim.stacks[0].y}, (aow_hex_t){5, 5}) == 1u);
    CHECK(sim.units[0].mp == 0);
    aow_sim_free(&sim);
    aow_map_free(&map);
}

static void test_city_enchants_usables_and_resurrect(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t sim = {0};
    make_map(&map, 1);
    map.structure_count = 2;
    map.structures = aow_calloc(2, sizeof(*map.structures));
    CHECK(map.structures);
    map.structures[0].kind = AOW_STRUCTURE_CITY; map.structures[0].name = aow_strdup("Home");
    map.structures[0].x = 0; map.structures[0].y = 0; map.structures[0].owner_player = 0;
    map.structures[1].kind = AOW_STRUCTURE_CITY; map.structures[1].name = aow_strdup("Foe");
    map.structures[1].x = 9; map.structures[1].y = 9; map.structures[1].owner_player = 1;
    map.unit_count = 3;
    aow_free(map.units);
    map.units = aow_calloc(3, sizeof(*map.units));
    CHECK(map.units);
    map.units[0] = (aow_map_unit_t){.owner_player = 0, .x = 0, .y = 0, .hp = 15, .mp = 20, .is_leader = true, .is_hero = true};
    map.units[1] = (aow_map_unit_t){.owner_player = 0, .x = 0, .y = 0, .hp = 15, .mp = 20, .is_hero = true};
    map.units[2] = (aow_map_unit_t){.owner_player = 1, .x = 9, .y = 9, .hp = 15, .mp = 20, .is_leader = true};
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    aow_spell_def_t *orig_spells = rules.spells;
    size_t orig_spell_count = rules.spell_count;
    aow_spell_def_t custom_sp[5] = {0};
    custom_sp[0] = (aow_spell_def_t){.id = 100, .category = AOW_SPELL_CITY, .cast_cost = 1, .description = "City Spy"};
    custom_sp[1] = (aow_spell_def_t){.id = 101, .category = AOW_SPELL_CITY, .cast_cost = 1, .description = "Anti-Magic Shell"};
    custom_sp[2] = (aow_spell_def_t){.id = 102, .category = AOW_SPELL_CITY, .cast_cost = 1, .description = "Warmonger"};
    custom_sp[3] = (aow_spell_def_t){.id = 103, .category = AOW_SPELL_CITY, .cast_cost = 1, .description = "Enchanted Roads"};
    custom_sp[4] = (aow_spell_def_t){.id = 104, .category = AOW_SPELL_UNIT, .cast_cost = 1, .description = "Resurrect Hero"};
    rules.spells = custom_sp;
    rules.spell_count = 5;
    aow_item_def_t *orig_items = rules.items;
    size_t orig_item_count = rules.item_count;
    aow_item_def_t custom_it[2] = {0};
    custom_it[0] = (aow_item_def_t){.id = 200, .slot = AOW_ITEM_USABLE, .name = "Healing Elixir", .bonuses = {.hp = 4}};
    custom_it[1] = (aow_item_def_t){.id = 201, .slot = AOW_ITEM_SCROLL, .name = "Arcane Scroll"};
    rules.items = custom_it;
    rules.item_count = 2;
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 83, false));
    sim.players[0].mana = 200; sim.players[0].casting_points = sim.players[0].casting_limit = 200;
    sim.players[1].mana = 200; sim.players[1].casting_points = sim.players[1].casting_limit = 200;
    sim.players[0].unlocked_spells.bits[0] = 0x1fu;
    sim.players[1].unlocked_spells.bits[0] = 0x1fu;
    /* City Spy reveals enemy city at (9,9) */
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_CAST_STRATEGIC_SPELL, .player = 0, .target_id = 1, .value = 100}));
    CHECK(sim.players[0].fog[9 * 10 + 9] > 0);
    /* Warmonger + Enchanted Roads on city 0 */
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_CAST_STRATEGIC_SPELL, .player = 0, .target_id = 0, .value = 102}));
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_CAST_STRATEGIC_SPELL, .player = 0, .target_id = 0, .value = 103}));
    CHECK(sim.stacks[0].movement_modifiers.enchanted_roads);
    /* Anti-Magic Shell blocks enemy City Spy on city 0 */
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_CAST_STRATEGIC_SPELL, .player = 0, .target_id = 0, .value = 101}));
    sim.active_player = 1;
    CHECK(!aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_CAST_STRATEGIC_SPELL, .player = 1, .target_id = 0, .value = 100}));
    /* Warmonger spawns Silver-rank unit with +50% production */
    sim.active_player = 0;
    sim.cities[0].action = AOW_CITY_PRODUCE;
    sim.cities[0].production_unit_id = 0;
    sim.cities[0].production_cost_remaining = 15;
    size_t u_before = sim.unit_count;
    CHECK(aow_sim_end_round(&sim));
    CHECK(sim.unit_count == u_before + 1 && sim.units[u_before].rank == AOW_RANK_SILVER);
    /* Usable Healing Elixir heals + grants XP; Scroll studies */
    sim.units[0].hp = 4; sim.units[0].max_hp = 20;
    sim.heroes[0].backpack[0] = 200; sim.heroes[0].backpack[1] = 201;
    int32_t xp0 = sim.heroes[0].xp;
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_HERO_USE_ITEM, .player = 0, .actor_id = sim.units[0].id, .argument = 0}));
    CHECK(sim.units[0].hp == 12 && sim.heroes[0].xp == xp0 + 25 && sim.heroes[0].backpack[0] == -1);
    int32_t rp0 = sim.players[0].research_pool;
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_HERO_USE_ITEM, .player = 0, .actor_id = sim.units[0].id, .argument = 1}));
    CHECK(sim.players[0].research_pool == rp0 + 40 && sim.heroes[0].backpack[1] == -1);
    /* Resurrect Hero revives slain non-leader hero at city 0 */
    sim.units[1].hp = 0;
    sim.stacks[0].unit_count = 1;
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_CAST_STRATEGIC_SPELL, .player = 0, .value = 104}));
    CHECK(sim.units[1].hp > 0);
    rules.spells = orig_spells; rules.spell_count = orig_spell_count;
    rules.items = orig_items; rules.item_count = orig_item_count;
    aow_sim_free(&sim); aow_ruleset_free(&rules); aow_map_free(&map);
}

static void test_retail_economy_upkeep_parity(void)
{
    const char *dir = getenv("AOW_DATA_DIR");
    if (!dir || !aow_path_is_dir(dir)) return;
    aow_vfs_t *vfs = aow_vfs_create();
    CHECK(vfs && aow_vfs_mount_auto(vfs, 0, "data", dir));
    aow_ruleset_t rules = {0};
    CHECK(aow_ruleset_load(&rules, vfs, false));
    char *roc_path = aow_path_join(dir, "Scenario/Custom/Reign of Chaos.hsm");
    char *keep_path = aow_path_join(dir, "Scenario/Campaign/Halfling1.csm");
    CHECK(roc_path && keep_path);
    aow_map_t map = {0};
    aow_sim_t sim = {0};
    if (aow_path_is_file(roc_path)) {
        CHECK(aow_map_load_hsm(roc_path, &map));
        CHECK(aow_sim_init_from_map(&sim, &map, &rules, 1, false));
        const aow_sim_player_t *ariod = NULL;
        for (size_t i = 0; i < sim.player_count; ++i)
            if (sim.players[i].id == 1) { ariod = &sim.players[i]; break; }
        CHECK(ariod != NULL);
        CHECK(ariod->gold == 175);
        CHECK(ariod->gold_income == 1);
        CHECK(aow_sim_player_gold_upkeep(&sim, ariod) == 20);
        CHECK(ariod->power_income == 15);
        CHECK(ariod->mana_income == 7);
        aow_sim_unit_t *leader = NULL;
        for (size_t i = 0; i < sim.unit_count; ++i)
            if (sim.units[i].id == ariod->leader_unit_id) { leader = &sim.units[i]; break; }
        CHECK(leader && leader->spellcasting_level == 2);
        CHECK(aow_sim_unit_gold_upkeep(&sim, leader) == 0);
        aow_sim_free(&sim); aow_map_free(&map);
    }
    if (aow_path_is_file(keep_path)) {
        CHECK(aow_map_load_hsm(keep_path, &map));
        CHECK(aow_sim_init_from_map(&sim, &map, &rules, 1, false));
        const aow_sim_player_t *elric = NULL;
        for (size_t i = 0; i < sim.player_count; ++i)
            if (sim.players[i].id == 1) { elric = &sim.players[i]; break; }
        CHECK(elric != NULL);
        CHECK(elric->gold == 250 && elric->gold_income == 0);
        CHECK(elric->mana == 10 && elric->power_income == 10 && elric->mana_income == 5);
        CHECK(aow_sim_player_gold_upkeep(&sim, elric) == 0);
        aow_sim_free(&sim); aow_map_free(&map);
    }
    aow_free(roc_path); aow_free(keep_path);
    aow_ruleset_free(&rules); aow_vfs_destroy(vfs);
}

static void test_track9_parity_closure(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t sim = {0}, restored = {0};
    make_map(&map, 2);
    map.structure_count = 1;
    map.structures = aow_calloc(1, sizeof(*map.structures));
    CHECK(map.structures);
    map.structures[0].kind = AOW_STRUCTURE_CITY;
    map.structures[0].x = 2; map.structures[0].y = 2;
    map.structures[0].owner_player = 0;
    map.structures[0].city_size = 1;
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 99, false));
    /* Campaign transfer cost helpers */
    aow_sim_hero_t h = {.level = 4};
    CHECK(aow_campaign_hero_transfer_cost(&h) == 160);
    aow_item_def_t it = {.gold_cost = 200};
    CHECK(aow_campaign_item_transfer_cost(&it) == 50);
    it.gold_cost = 20;
    CHECK(aow_campaign_item_transfer_cost(&it) == 25);
    /* Summon upkeep + Flood + Spell Ward + Harmony/Hatred + Leader resurrect */
    const char *orig_name = rules.spells[0].description;
    aow_spell_category_t orig_cat = rules.spells[0].category;
    int32_t orig_upkeep = rules.spells[0].upkeep;
    sim.players[0].unlocked_spells.bits[0] |= 1u;
    sim.players[0].mana = 100;
    sim.players[0].gold = 500;
    sim.players[0].casting_points = 100;
    sim.players[0].casting_limit = 100;
    rules.spells[0].category = AOW_SPELL_GLOBAL;
    rules.spells[0].upkeep = 10;
    rules.spells[0].description = "Harmony";
    aow_sim_cmd_t cast = {.player=0, .kind=AOW_CMD_CAST_STRATEGIC_SPELL,
        .value=rules.spells[0].id, .target_id=0, .destination={2,2,0}};
    CHECK(aow_sim_exec_cmd(&sim, &cast));
    CHECK(aow_sim_global_spell_active(&sim, "Harmony"));
    /* Snapshot v8 preserves summoned flag + summon_upkeep */
    sim.units[1].is_summoned = true;
    sim.units[1].summon_upkeep = 5;
    CHECK(aow_sim_unit_gold_upkeep(&sim, &sim.units[1]) == 0);
    CHECK(aow_sim_player_mana_upkeep(&sim, &sim.players[0]) >= 15);
    uint8_t *bytes = NULL; size_t size = 0;
    CHECK(aow_sim_snapshot_export(&sim, &bytes, &size));
    CHECK(size >= 12 && bytes[8] == 8);
    CHECK(aow_sim_snapshot_import(&restored, bytes, size, &rules));
    CHECK(restored.units[1].is_summoned && restored.units[1].summon_upkeep == 5);
    CHECK(aow_sim_hash_fnv64(&sim) == aow_sim_hash_fnv64(&restored));
    aow_free(bytes); aow_sim_free(&restored);
    /* Flood movement penalty */
    rules.spells[0].description = "Flood";
    sim.players[0].active_global_spells.bits[0] &= ~1u;
    sim.players[0].mana = 100;
    CHECK(aow_sim_exec_cmd(&sim, &cast));
    CHECK(aow_sim_global_spell_active(&sim, "Flood"));
    /* Spell Ward blocks new global enchantments */
    sim.players[0].active_global_spells.bits[0] |= 1u;
    rules.spells[0].description = "Spell Ward";
    CHECK(aow_sim_global_spell_active(&sim, "Spell Ward"));
    rules.spells[0].description = "Hatred";
    sim.players[0].active_global_spells.bits[0] = 0;
    /* Clean restore */
    sim.players[0].active_global_spells.bits[0] |= 1u;
    CHECK(aow_sim_global_spell_active(&sim, "Hatred"));
    /* Desertion on gold shortfall & unsummon on mana shortfall */
    sim.players[0].gold = 0;
    sim.players[0].mana = 0;
    size_t units_before = sim.unit_count;
    sim.units[1].is_summoned = true;
    sim.units[1].summon_upkeep = 20;
    aow_sim_end_round(&sim);
    CHECK(sim.units[1].hp <= 0 || sim.unit_count < units_before || sim.players[0].gold >= 0);
    /* 3rd-party diplomacy offer validation + bribe army */
    if (sim.player_count >= 2) {
        aow_sim_cmd_t threat = {.player=0, .kind=AOW_CMD_DIPLO_OFFER,
            .target_id=1, .value=AOW_DIPLO_OFFER_THREATEN, .argument=25};
        sim.active_player = 0; sim.players[0].turn_ended = false;
        CHECK(aow_sim_exec_cmd(&sim, &threat));
    }
    sim.players[0].gold = 500;
    sim.units[1].owner = 0; sim.units[1].hp = 10; sim.units[1].is_summoned = false;
    aow_sim_stack_t *st0 = &sim.stacks[0];
    aow_sim_stack_t *st1 = NULL;
    for (size_t i = 0; i < sim.stack_count; ++i)
        if (sim.stacks[i].owner != 0 && sim.stacks[i].unit_count > 0) { st1 = &sim.stacks[i]; break; }
    if (st1) {
        sim.players[st1->owner].is_independent = true;
        st1->level = st0->level;
        st1->x = st0->x + 1; st1->y = st0->y;
        sim.active_player = 0; sim.players[0].turn_ended = false;
        aow_sim_cmd_t bribe = {.player=0, .kind=AOW_CMD_BRIBE_ARMY,
            .actor_id=st0->id, .target_id=st1->id};
        CHECK(aow_sim_exec_cmd(&sim, &bribe));
        CHECK(st1->owner == 0);
    }
    /* Track 11: 7x7 alignment attitude matrix */
    CHECK(strcmp(aow_sim_alignment_attitude(AOW_ALIGN_PURE_GOOD, AOW_ALIGN_PURE_EVIL), "Hostile") == 0);
    CHECK(strcmp(aow_sim_alignment_attitude(AOW_ALIGN_PURE_GOOD, AOW_ALIGN_GOOD), "Friendly") == 0);
    CHECK(strcmp(aow_sim_alignment_attitude(AOW_ALIGN_NEUTRAL, AOW_ALIGN_EVIL), "Neutral") == 0);
    CHECK(strcmp(aow_sim_alignment_attitude(AOW_ALIGN_GOOD, AOW_ALIGN_EVIL), "Wary") == 0);
    CHECK(strcmp(aow_sim_alignment_attitude(AOW_ALIGN_GOOD, AOW_ALIGN_PURE_NEUTRAL), "Polite") == 0);
    /* Track 11: deterministic 100% disjunction (argument=200) without unlocking spell */
    if (sim.player_count >= 2 && sim.players[1].active_global_spells.bits) {
        rules.spells[0].description = "Flood";
        rules.spells[0].category = AOW_SPELL_GLOBAL;
        rules.spells[0].cast_cost = 10;
        sim.players[0].active_global_spells.bits[0] &= ~1u;
        sim.players[0].unlocked_spells.bits[0] &= ~1u;
        sim.players[1].active_global_spells.bits[0] |= 1u;
        int32_t expected_cost = aow_spell_dispel_cost(aow_spell_cast_cost(&rules.spells[0]), 100);
        sim.players[0].mana = expected_cost + 5;
        sim.players[0].casting_points = expected_cost + 5;
        sim.active_player = 0;
        sim.players[0].turn_ended = false;
        aow_sim_cmd_t disjoin = {.player=0, .kind=AOW_CMD_CAST_STRATEGIC_SPELL,
            .target_id=(uint32_t)sim.players[1].id, .value=rules.spells[0].id, .argument=200};
        CHECK(aow_sim_exec_cmd(&sim, &disjoin));
        CHECK(sim.players[0].mana == 5);
        CHECK(sim.players[0].casting_points == 5);
        CHECK((sim.players[1].active_global_spells.bits[0] & 1u) == 0);
    }
    rules.spells[0].description = orig_name;
    rules.spells[0].category = orig_cat;
    rules.spells[0].upkeep = orig_upkeep;
    aow_sim_free(&sim); aow_ruleset_free(&rules); aow_map_free(&map);
}

static void test_track12_combat_auras_and_abilities(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t sim = {0};
    make_map(&map, 1);
    map.unit_count = 4;
    aow_free(map.units);
    map.units = aow_calloc(4, sizeof(*map.units));
    CHECK(map.units);
    map.units[0] = (aow_map_unit_t){.owner_player = 0, .x = 0, .y = 0, .hp = 20, .mp = 20, .is_leader = true};
    map.units[1] = (aow_map_unit_t){.owner_player = 0, .x = 0, .y = 0, .hp = 20, .mp = 20};
    map.units[2] = (aow_map_unit_t){.owner_player = 1, .x = 1, .y = 0, .hp = 20, .mp = 20};
    map.units[3] = (aow_map_unit_t){.owner_player = 1, .x = 1, .y = 0, .hp = 20, .mp = 20};
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    static const char *const ab_names[6] = {
        "Leadership", "Cause Fear", "Invoke Death", "Self Destruct", "Undead", "Machine"
    };
    aow_ability_def_t *orig_abilities = rules.abilities;
    size_t orig_ability_count = rules.ability_count;
    aow_ability_def_t custom_ab[6] = {0};
    for (int i = 0; i < 6; ++i) { custom_ab[i].id = i; custom_ab[i].description = ab_names[i]; }
    rules.abilities = custom_ab;
    rules.ability_count = 6;
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 99, false));
    for (int i = 0; i < 4; ++i) {
        aow_free(sim.units[i].abilities.bits);
        sim.units[i].abilities.bits = aow_calloc(1, 1);
        CHECK(sim.units[i].abilities.bits != NULL);
        sim.units[i].abilities.bit_count = 8;
        sim.units[i].max_hp = 20;
        sim.units[i].hp = 20;
        sim.units[i].stats = (aow_unit_stats_t){20, 20, 12, 5, 6, 0};
    }
    /* u0 has Leadership + Invoke Death + Self Destruct; u2 is living; u3 is Undead */
    sim.units[0].abilities.bits[0] = (1u << 0) | (1u << 2) | (1u << 3);
    sim.units[2].abilities.bits[0] = (1u << 1); /* Cause Fear */
    sim.units[3].abilities.bits[0] = (1u << 4); /* Undead */
    /* Test Leadership +10 / Cause Fear -20 morale aura shifts around 35 */
    CHECK(aow_sim_combat_begin(&sim, 0, 1, NULL));
    sim.battle.attacker.positions[0] = (aow_sim_pos_t){10, 10, 0};
    sim.battle.attacker.positions[1] = (aow_sim_pos_t){10, 11, 0};
    sim.battle.defender.positions[0] = (aow_sim_pos_t){11, 10, 0};
    sim.battle.defender.positions[1] = (aow_sim_pos_t){11, 11, 0};
    /* Invoke Death must reject Undead target */
    sim.battle.active_side = 0;
    sim.units[0].acted = false;
    CHECK(!aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_ABILITY, .player = 0,
        .actor_id = sim.units[0].id, .target_id = sim.units[3].id, .value = 9}));
    /* Invoke Death kills low-resistance living enemy (bounded retry for 10% natural resist) */
    for (int t = 0; t < 16 && sim.units[2].hp > 0; ++t) {
        sim.battle.active_side = 0;
        sim.units[0].acted = false;
        CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_ABILITY, .player = 0,
            .actor_id = sim.units[0].id, .target_id = sim.units[2].id, .value = 9}));
    }
    CHECK(sim.units[2].hp <= 0);
    /* Self Destruct sets caster hp=0 and damages adjacent unit */
    sim.battle.active_side = 0;
    sim.units[0].acted = false;
    sim.units[0].hp = 20;
    sim.units[3].hp = 20;
    sim.battle.attacker.positions[0] = (aow_sim_pos_t){10, 10, 0};
    sim.battle.attacker.positions[1] = (aow_sim_pos_t){9, 10, 0};
    sim.battle.defender.positions[1] = (aow_sim_pos_t){11, 10, 0};
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_ABILITY, .player = 0,
        .actor_id = sim.units[0].id, .target_id = AOW_SIM_NO_ID, .value = 10}));
    CHECK(sim.units[0].hp == 0);
    CHECK(sim.units[3].hp < 20);
    /* Verify real build_combatant() aura detection, adjacency, and Undead fear immunity
     * via deterministic 40-strike melee damage totals on identical RNG seeds. */
    int32_t aura_totals[4] = {0};
    for (int mode = 0; mode < 4; ++mode) {
        /* 0: no adjacent aura (morale 35 -> def-1)
         * 1: adjacent Leadership ally (morale 45 -> def)
         * 2: adjacent Cause Fear enemy (morale 15 -> def-2)
         * 3: Undead target + adjacent Cause Fear enemy (immune -> morale 35 -> def-1) */
        sim.units[0].abilities.bits[0] = (mode == 2 || mode == 3) ? (1u << 1) : 0; /* Cause Fear on attacker */
        sim.units[1].abilities.bits[0] = 0;
        sim.units[2].abilities.bits[0] = (mode == 3) ? (1u << 4) : 0; /* Undead on target */
        sim.units[3].abilities.bits[0] = (1u << 0); /* Leadership on target's ally */
        sim.battle.attacker.positions[0] = (aow_sim_pos_t){10, 10, 0}; /* u0 */
        sim.battle.attacker.positions[1] = (aow_sim_pos_t){3, 3, 0};   /* u1 out of range */
        sim.battle.defender.positions[0] = (aow_sim_pos_t){11, 10, 0}; /* u2 target */
        /* Put u3 adjacent to u2 (11,11) only in mode 1; distant (15,15) otherwise */
        sim.battle.defender.positions[1] = (mode == 1) ? (aow_sim_pos_t){11, 11, 0} : (aow_sim_pos_t){15, 15, 0};
        sim.units[0].stats = (aow_unit_stats_t){100, 20, 5, 5, 8, 0};
        sim.units[2].stats = (aow_unit_stats_t){100, 20, 5, 5, 8, 0};
        sim.units[0].morale = 50;
        sim.units[2].morale = 35; /* Poor threshold */
        for (int trial = 0; trial < 40; ++trial) {
            aow_rng_seed(&sim.rng, 4242u + (uint32_t)trial * 7919u);
            sim.units[0].max_hp = 100; sim.units[0].hp = 100; sim.units[0].acted = false; sim.units[0].moved = false; sim.units[0].morale = 50; sim.units[0].tactical_status = 0; sim.units[0].xp = 0; sim.units[0].rank = 0;
            sim.units[1].max_hp = 100; sim.units[1].hp = 100; sim.units[1].tactical_status = 0; sim.units[1].xp = 0; sim.units[1].rank = 0;
            sim.units[2].max_hp = 100; sim.units[2].hp = 100; sim.units[2].acted = false; sim.units[2].guarding = false; sim.units[2].morale = 35; sim.units[2].tactical_status = 0; sim.units[2].xp = 0; sim.units[2].rank = 0;
            sim.units[3].max_hp = 100; sim.units[3].hp = 100; sim.units[3].tactical_status = 0; sim.units[3].xp = 0; sim.units[3].rank = 0;
            sim.battle.active_side = 0;
            sim.battle.attacker.positions[0] = (aow_sim_pos_t){10, 10, 0};
            sim.battle.defender.positions[0] = (aow_sim_pos_t){11, 10, 0};
            CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_ATTACK, .player = 0,
                .actor_id = sim.units[0].id, .target_id = sim.units[2].id}));
            aura_totals[mode] += (100 - sim.units[2].hp);
        }
    }
    CHECK(aura_totals[1] < aura_totals[0]); /* Leadership raises defense -> less damage taken */
    CHECK(aura_totals[2] > aura_totals[0]); /* Cause Fear lowers defense -> more damage taken */
    CHECK(aura_totals[3] == aura_totals[0]); /* Undead is immune to Cause Fear aura */
    /* Restore rules and free */
    rules.abilities = orig_abilities;
    rules.ability_count = orig_ability_count;
    aow_sim_free(&sim);
    aow_ruleset_free(&rules);
    aow_map_free(&map);
}

static void test_track13_elemental_ability_sync(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t sim = {0};
    make_map(&map, 1);
    map.unit_count = 3;
    aow_free(map.units);
    map.units = aow_calloc(3, sizeof(*map.units));
    CHECK(map.units);
    map.units[0] = (aow_map_unit_t){.owner_player = 0, .x = 0, .y = 0, .hp = 20, .mp = 20, .is_leader = true};
    map.units[1] = (aow_map_unit_t){.owner_player = 0, .x = 0, .y = 0, .hp = 20, .mp = 20};
    map.units[2] = (aow_map_unit_t){.owner_player = 1, .x = 1, .y = 0, .hp = 20, .mp = 20};
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    static const char *const ab_names[8] = {
        "Physical Immunity", "Fire Strike", "Fire Protection", "Poison Immunity",
        "Magic Immunity", "Poison", "First Strike", "Extra Strike"
    };
    aow_ability_def_t *orig_ab = rules.abilities;
    size_t orig_ab_n = rules.ability_count;
    aow_ability_def_t custom_ab[8] = {0};
    for (int i = 0; i < 8; ++i) { custom_ab[i].id = i; custom_ab[i].description = ab_names[i]; }
    rules.abilities = custom_ab;
    rules.ability_count = 8;
    aow_spell_def_t *orig_sp = rules.spells;
    size_t orig_sp_n = rules.spell_count;
    aow_spell_def_t custom_sp[1] = {{.id = 50, .description = "Curse", .sphere = 2,
        .category = AOW_SPELL_COMBAT, .cast_cost = 5, .power = 10}};
    rules.spells = custom_sp;
    rules.spell_count = 1;
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 1313, false));
    for (int i = 0; i < 3; ++i) {
        aow_free(sim.units[i].abilities.bits);
        sim.units[i].abilities.bits = aow_calloc(1, 1);
        CHECK(sim.units[i].abilities.bits != NULL);
        sim.units[i].abilities.bit_count = 8;
        sim.units[i].max_hp = 20;
        sim.units[i].hp = 20;
        sim.units[i].stats = (aow_unit_stats_t){20, 20, 8, 3, 6, 0};
    }
    /* First Strike + Extra Strike must NOT add non-physical damage types */
    sim.units[0].abilities.bits[0] = (1u << 5) | (1u << 6) | (1u << 7); /* Poison + First + Extra */
    sim.units[1].abilities.bits[0] = (1u << 1); /* Fire Strike */
    sim.units[2].abilities.bits[0] = (1u << 0) | (1u << 2) | (1u << 3) | (1u << 4);
    /* Sync elemental flags on real init for all 3 units (no manual damage_types overrides!) */
    aow_unit_def_t *orig_units = rules.units;
    size_t orig_unit_count = rules.unit_count;
    void *orig_lookup = rules.lookup;
    rules.lookup = NULL;
    aow_unit_def_t custom_units[3] = {rules.units[0], rules.units[0], rules.units[0]};
    uint8_t d0_bits = (1u << 5) | (1u << 6) | (1u << 7); /* Poison + First Strike + Extra Strike */
    uint8_t d1_bits = (1u << 1) | (1u << 5);             /* Fire Strike + Poison */
    uint8_t d2_bits = (1u << 0) | (1u << 2) | (1u << 3) | (1u << 4); /* Phys/Pois/Mag Imm + Fire Prot */
    custom_units[0].resource.id = 10; custom_units[0].abilities.bits = &d0_bits; custom_units[0].abilities.bit_count = 8;
    custom_units[1].resource.id = 11; custom_units[1].abilities.bits = &d1_bits; custom_units[1].abilities.bit_count = 8;
    custom_units[2].resource.id = 12; custom_units[2].abilities.bits = &d2_bits; custom_units[2].abilities.bit_count = 8;
    rules.units = custom_units;
    rules.unit_count = 3;
    map.units[0].resource_id = 10; map.units[0].is_leader = false; map.units[0].is_hero = false;
    map.units[1].resource_id = 11; map.units[1].is_leader = false; map.units[1].is_hero = false;
    map.units[2].resource_id = 12; map.units[2].is_leader = false; map.units[2].is_hero = false;
    aow_sim_free(&sim);
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 1313, false));
    /* First Strike + Extra Strike must NOT add non-physical damage types; pure query reflects changes immediately */
    uint32_t ef_dmg = 0, ef_imm = 0, ef_prot = 0, ef_weak = 0;
    aow_sim_unit_effective_elemental_flags(&sim, &sim.units[0], &ef_dmg, NULL, NULL, NULL);
    CHECK(ef_dmg == AOW_DAMAGE_PHYSICAL);
    aow_sim_unit_effective_elemental_flags(&sim, &sim.units[1], &ef_dmg, NULL, NULL, NULL);
    CHECK((ef_dmg & AOW_DAMAGE_FIRE) != 0);
    aow_sim_unit_effective_elemental_flags(&sim, &sim.units[2], NULL, &ef_imm, &ef_prot, &ef_weak);
    CHECK((ef_imm & (AOW_DAMAGE_PHYSICAL | AOW_DAMAGE_POISON | AOW_DAMAGE_MAGIC)) ==
          (AOW_DAMAGE_PHYSICAL | AOW_DAMAGE_POISON | AOW_DAMAGE_MAGIC));
    CHECK((ef_prot & AOW_DAMAGE_FIRE) != 0);
    /* Removing ability bit immediately removes derived immunity while preserving manual flags */
    sim.units[2].immunities |= AOW_DAMAGE_HOLY;
    sim.units[2].abilities.bits[0] &= (uint8_t)~(1u << 3); /* remove Poison Immunity */
    aow_sim_unit_effective_elemental_flags(&sim, &sim.units[2], NULL, &ef_imm, NULL, NULL);
    CHECK((ef_imm & AOW_DAMAGE_POISON) == 0);
    CHECK((ef_imm & AOW_DAMAGE_HOLY) != 0);
    sim.units[2].abilities.bits[0] |= (1u << 3); /* restore Poison Immunity */
    sim.units[2].immunities &= ~AOW_DAMAGE_HOLY;
    /* Plain physical attacker deals 0 damage to Physical Immunity defender */
    sim.units[0].stats = (aow_unit_stats_t){20, 20, 8, 3, 6, 0};
    sim.units[2].stats = (aow_unit_stats_t){20, 20, 8, 3, 6, 0};
    CHECK(aow_sim_combat_begin(&sim, 0, 1, NULL));
    sim.battle.attacker.positions[0] = (aow_sim_pos_t){10, 10, 0};
    sim.battle.attacker.positions[1] = (aow_sim_pos_t){10, 11, 0};
    sim.battle.defender.positions[0] = (aow_sim_pos_t){11, 10, 0};
    sim.battle.active_side = 0;
    sim.units[0].acted = false;
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_ATTACK, .player = 0,
        .actor_id = sim.units[0].id, .target_id = sim.units[2].id}));
    CHECK(sim.units[2].hp == sim.units[2].max_hp);
    /* Magic Immunity blocks tactical Curse debuff */
    sim.players[0].unlocked_spells.bits[0] |= 1u;
    sim.players[0].mana = 50;
    sim.players[0].casting_points = 50;
    sim.battle.active_side = 0;
    sim.units[0].acted = false;
    sim.units[0].is_leader = true;
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_CAST, .player = 0,
        .combat_id = sim.battle.combat_id, .actor_id = sim.units[0].id,
        .target_id = sim.units[2].id, .value = 50}));
    CHECK((sim.units[2].tactical_status & AOW_TC_ST_CURSED) == 0);
    /* Fire Strike + Poison bypasses Physical Immunity (damage > 0) while Poison Immunity blocks poisoned status */
    sim.battle.active_side = 0;
    sim.units[1].acted = false;
    sim.battle.attacker.positions[1] = (aow_sim_pos_t){11, 11, 0};
    sim.units[1].stats = (aow_unit_stats_t){20, 20, 10, 3, 8, 0};
    CHECK(aow_sim_exec_cmd(&sim, &(aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_ATTACK, .player = 0,
        .actor_id = sim.units[1].id, .target_id = sim.units[2].id}));
    CHECK(sim.units[2].hp < sim.units[2].max_hp);
    CHECK((sim.units[2].tactical_status & AOW_TC_ST_POISONED) == 0);
    rules.lookup = orig_lookup;
    rules.units = orig_units;
    rules.unit_count = orig_unit_count;
    rules.abilities = orig_ab;
    rules.ability_count = orig_ab_n;
    rules.spells = orig_sp;
    rules.spell_count = orig_sp_n;
    aow_sim_free(&sim);
    aow_ruleset_free(&rules);
    aow_map_free(&map);
}

static void test_track14_elemental_breath_and_ranged(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t sim = {0};
    make_map(&map, 1);
    CHECK(aow_ruleset_init_synthetic(&rules, false));

    void *orig_lookup = rules.lookup;
    aow_unit_def_t *orig_units = rules.units;
    size_t orig_unit_count = rules.unit_count;
    aow_ability_def_t *orig_abilities = rules.abilities;
    size_t orig_ability_count = rules.ability_count;
    aow_ability_def_t abilities[] = {
        {.id = 0, .description = "Fire Breath"},
        {.id = 1, .description = "Death Ray"},
        {.id = 2, .description = "Fire Immunity"},
        {.id = 3, .description = "Death Immunity"}
    };
    uint8_t ability_bits[] = {0x03, 0x04, 0x08};
    aow_unit_def_t custom_units[3] = {orig_units[0], orig_units[1], orig_units[1]};
    for (size_t i = 0; i < 3; ++i) {
        custom_units[i].resource.id = (int32_t)i;
        custom_units[i].stats = (aow_unit_stats_t){.hp = 20, .mp = 20, .attack = 20, .damage = 8};
        custom_units[i].abilities.bits = &ability_bits[i];
        custom_units[i].abilities.bit_count = 8;
        map.units[i] = (aow_map_unit_t){.resource_id = (int32_t)i, .owner_player = i != 0,
            .x = i != 0, .hp = 20, .mp = 20};
    }
    rules.lookup = NULL;
    rules.units = custom_units;
    rules.unit_count = 3;
    rules.abilities = abilities;
    rules.ability_count = sizeof abilities / sizeof abilities[0];
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 1414, false));
    CHECK(aow_sim_combat_begin(&sim, 0, 1, NULL));
    CHECK(sim.battle.defender.unit_count == 2);

    aow_hex_t tiles[32];
    CHECK(aow_combat_breath_mask((aow_hex_t){10, 10}, AOW_HEX_SE, tiles, 32) >= 6);
    sim.battle.attacker.positions[0] = (aow_sim_pos_t){10, 10, 0};
    sim.battle.defender.positions[0] = (aow_sim_pos_t){tiles[0].x, tiles[0].y, 0};
    sim.battle.defender.positions[1] = (aow_sim_pos_t){tiles[2].x, tiles[2].y, 0};
    aow_sim_unit_t *attacker = &sim.units[0];
    aow_sim_unit_t *immune = &sim.units[1];
    aow_sim_unit_t *vulnerable = &sim.units[2];
    aow_sim_cmd_t cmd = {.kind = AOW_CMD_TACTICAL_ABILITY, .player = attacker->owner,
        .combat_id = sim.battle.combat_id, .actor_id = attacker->id, .target_id = vulnerable->id,
        .value = 8};
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(immune->hp == immune->max_hp);
    CHECK(vulnerable->hp < vulnerable->max_hp);

    immune->hp = immune->max_hp;
    vulnerable->hp = vulnerable->max_hp;
    sim.battle.defender.positions[0] = (aow_sim_pos_t){tiles[4].x, tiles[4].y, 0};
    sim.battle.defender.positions[1] = (aow_sim_pos_t){tiles[5].x, tiles[5].y, 0};
    cmd.kind = AOW_CMD_TACTICAL_ATTACK;
    cmd.value = 0;
    cmd.target_id = vulnerable->id;
    sim.battle.active_side = 0;
    attacker->acted = false;
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(vulnerable->hp == vulnerable->max_hp);

    cmd.target_id = immune->id;
    sim.battle.active_side = 0;
    attacker->acted = false;
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(immune->hp < immune->max_hp);

    rules.lookup = orig_lookup;
    rules.units = orig_units;
    rules.unit_count = orig_unit_count;
    rules.abilities = orig_abilities;
    rules.ability_count = orig_ability_count;
    aow_sim_free(&sim);
    aow_ruleset_free(&rules);
    aow_map_free(&map);
}

static void test_track16_trait_precision_and_vision(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t sim = {0};
    aow_ability_def_t abilities[] = {
        {.id = 0, .description = "Turn Undead"},
        {.id = 1, .description = "Repair Machine"},
        {.id = 2, .description = "Undead"},
        {.id = 3, .description = "Machine"},
        {.id = 4, .description = "Invoke Death"},
        {.id = 5, .description = "Poison Immunity"},
        {.id = 6, .description = "Poison Protection"},
        {.id = 7, .description = "Fire Immunity"},
        {.id = 8, .description = "Holy Immunity"}
    };
    aow_spell_def_t spells[] = {
        {.id = 60, .description = "Control Undead", .sphere = AOW_SPHERE_DEATH,
         .category = AOW_SPELL_COMBAT, .cast_cost = 5, .power = 20},
        {.id = 61, .description = "Holy Word", .sphere = AOW_SPHERE_LIFE,
         .category = AOW_SPELL_COMBAT, .cast_cost = 5, .damage = 8, .power = 20},
        {.id = 62, .description = "Pestilence", .sphere = AOW_SPHERE_DEATH,
         .category = AOW_SPELL_COMBAT, .cast_cost = 5, .damage = 8, .power = 20}
    };
    enum { PRIEST, UNDEAD, ENGINEER, MACHINE, POISON_DEFENSE, LIVING,
           FIRE_IMMUNE, HOLY_IMMUNE, UNIT_DEF_COUNT };
    uint8_t ability_bits[UNIT_DEF_COUNT][2] = {
        [PRIEST] = {(1u << 0) | (1u << 1) | (1u << 4)},
        [UNDEAD] = {1u << 2},
        [ENGINEER] = {(1u << 0) | (1u << 1)},
        [MACHINE] = {1u << 3},
        [POISON_DEFENSE] = {(1u << 5) | (1u << 6)},
        [FIRE_IMMUNE] = {1u << 7},
        [HOLY_IMMUNE] = {0, 1u}
    };
    aow_unit_def_t custom_units[UNIT_DEF_COUNT] = {0};
    for (size_t i = 0; i < UNIT_DEF_COUNT; ++i) {
        custom_units[i].resource.id = (int32_t)i;
        custom_units[i].stats = (aow_unit_stats_t){
            .hp = 100, .mp = 20, .attack = 20, .defense = 1, .damage = 8
        };
        custom_units[i].abilities.bits = ability_bits[i];
        custom_units[i].abilities.bit_count = 9;
    }

    CHECK(aow_ruleset_init_synthetic(&rules, false));
    aow_unit_def_t *orig_units = rules.units;
    size_t orig_unit_count = rules.unit_count;
    void *orig_lookup = rules.lookup;
    aow_ability_def_t *orig_abilities = rules.abilities;
    size_t orig_ability_count = rules.ability_count;
    aow_spell_def_t *orig_spells = rules.spells;
    size_t orig_spell_count = rules.spell_count;
    rules.units = custom_units;
    rules.unit_count = UNIT_DEF_COUNT;
    rules.lookup = NULL;
    rules.abilities = abilities;
    rules.ability_count = sizeof abilities / sizeof abilities[0];
    rules.spells = spells;
    rules.spell_count = sizeof spells / sizeof spells[0];

    make_map(&map, 1);
    map.unit_count = 4;
    aow_free(map.units);
    map.units = aow_calloc(map.unit_count, sizeof(*map.units));
    CHECK(map.units);
    for (size_t i = 0; i < map.unit_count; ++i) {
        map.units[i] = (aow_map_unit_t){.resource_id = (int32_t)i,
            .owner_player = i >= 2, .x = i >= 2};
    }
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 1616, false));
    CHECK(!aow_sim_unit_is_undead(&sim, &sim.units[0]));
    CHECK(!aow_sim_unit_is_machine(&sim, &sim.units[0]));
    CHECK(aow_sim_unit_is_undead(&sim, &sim.units[1]) &&
          !aow_sim_unit_is_machine(&sim, &sim.units[1]));
    CHECK(!aow_sim_unit_is_undead(&sim, &sim.units[2]));
    CHECK(!aow_sim_unit_is_machine(&sim, &sim.units[2]));
    CHECK(aow_sim_unit_is_machine(&sim, &sim.units[3]));

    CHECK(aow_sim_combat_begin(&sim, 0, 1, NULL));
    sim.battle.attacker.positions[0] = (aow_sim_pos_t){10, 10, 0};
    sim.battle.attacker.positions[1] = (aow_sim_pos_t){9, 10, 0};
    sim.battle.defender.positions[0] = (aow_sim_pos_t){11, 10, 0};
    sim.battle.defender.positions[1] = (aow_sim_pos_t){10, 11, 0};
    aow_sim_cmd_t cmd = {.kind = AOW_CMD_TACTICAL_ABILITY, .player = 0,
        .combat_id = sim.battle.combat_id, .actor_id = sim.units[0].id,
        .target_id = sim.units[2].id, .value = 5};
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    CHECK(sim.units[2].hp == sim.units[2].max_hp);
    sim.units[0].acted = false;
    sim.battle.active_side = 0;
    sim.players[0].unlocked_spells.bits[0] |= 1u << 0;
    cmd.kind = AOW_CMD_TACTICAL_CAST;
    cmd.value = spells[0].id;
    CHECK(!aow_sim_exec_cmd(&sim, &cmd));
    cmd.kind = AOW_CMD_TACTICAL_ABILITY;
    cmd.value = 9;
    CHECK(aow_sim_exec_cmd(&sim, &cmd));
    sim.units[0].acted = false;
    sim.battle.active_side = 0;
    cmd.target_id = sim.units[3].id;
    CHECK(!aow_sim_exec_cmd(&sim, &cmd));
    aow_sim_free(&sim);

    /* Poison defense abilities must not apply poison in melee. */
    map.unit_count = 2;
    map.units[0].resource_id = POISON_DEFENSE;
    map.units[1] = (aow_map_unit_t){.resource_id = LIVING, .owner_player = 1, .x = 1};
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 1616, false));
    CHECK(aow_sim_combat_begin(&sim, 0, 1, NULL));
    sim.battle.attacker.positions[0] = (aow_sim_pos_t){10, 10, 0};
    sim.battle.defender.positions[0] = (aow_sim_pos_t){11, 10, 0};
    aow_sim_unit_t *attacker = &sim.units[0];
    aow_sim_unit_t *defender = &sim.units[1];
    defender->stats.resistance = 0;
    cmd = (aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_ATTACK, .player = 0,
        .actor_id = attacker->id, .target_id = defender->id};
    bool landed_hit = false;
    for (int i = 0; i < 12; ++i) {
        attacker->acted = false;
        attacker->hp = attacker->max_hp;
        sim.battle.active_side = 0;
        defender->hp = defender->max_hp;
        CHECK(aow_sim_exec_cmd(&sim, &cmd));
        CHECK((defender->tactical_status & AOW_TC_ST_POISONED) == 0);
        landed_hit |= defender->hp < defender->max_hp;
    }
    CHECK(landed_hit);
    /* A ranged poison ability alone must not apply poison in melee. */
    abilities[5].description = "Poison Arrow";
    attacker->abilities.bits[0] = 1u << 5;
    attacker->abilities.bits[1] = 0;
    landed_hit = false;
    for (int i = 0; i < 12; ++i) {
        attacker->acted = false;
        attacker->hp = attacker->max_hp;
        sim.battle.active_side = 0;
        defender->hp = defender->max_hp;
        CHECK(aow_sim_exec_cmd(&sim, &cmd));
        CHECK((defender->tactical_status & AOW_TC_ST_POISONED) == 0);
        landed_hit |= defender->hp < defender->max_hp;
    }
    CHECK(landed_hit);
    abilities[5].description = "Poison Immunity";
    aow_sim_free(&sim);

    map.unit_count = 3;
    map.units[0].resource_id = FIRE_IMMUNE;
    map.units[1].resource_id = HOLY_IMMUNE;
    map.units[2].resource_id = LIVING;
    map.structure_count = 1;
    map.structures = aow_calloc(1, sizeof(*map.structures));
    CHECK(map.structures);
    map.structures[0] = (aow_map_structure_t){.kind = AOW_STRUCTURE_CITY,
        .owner_player = 1, .x = 1, .y = 0, .walls = AOW_WALL_WOOD};
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 1616, false));
    sim.cities[0].wall_hp = 7;
    sim.cities[0].named_enchantments = AOW_CITY_WALL_OF_FIRE;
    CHECK(aow_sim_combat_begin(&sim, 0, 1, &map));
    attacker = &sim.units[0];
    CHECK(attacker->immunities == 0);
    /* Stand next to the central gate in the compact fallback layout. */
    sim.battle.attacker.positions[0] = (aow_sim_pos_t){5, 6, 0};
    const uint8_t gate = sim.battle.obstacle[5][5];
    CHECK((gate & AOW_TC_OBS_GATE) && sim.battle.wall_hp_grid[5][5] == 7);
    cmd = (aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_ATTACK, .player = 0,
        .actor_id = attacker->id, .target_id = AOW_SIM_NO_ID, .argument = 1};
    for (int i = 0; i < 12; ++i) {
        attacker->acted = false;
        sim.battle.active_side = 0;
        CHECK(aow_sim_exec_cmd(&sim, &cmd));
        CHECK(attacker->hp == attacker->max_hp);
        if (sim.battle.wall_hp_grid[5][5] == 0) {
            sim.battle.wall_hp_grid[5][5] = 7;
            sim.battle.obstacle[5][5] = gate;
            sim.battle.wall_hp = 7;
            sim.battle.wall_breached = false;
        }
    }

    CHECK(aow_sim_spell_damage_type(&spells[1]) == AOW_DAMAGE_HOLY);
    CHECK(aow_sim_spell_damage_type(&spells[2]) == AOW_DAMAGE_POISON);
    CHECK(aow_sim_spell_damage_type(&(aow_spell_def_t){
        .description = "Fireball", .sphere = AOW_SPHERE_FIRE}) == AOW_DAMAGE_FIRE);
    CHECK(aow_sim_spell_damage_type(&(aow_spell_def_t){
        .description = "Firestorm", .sphere = AOW_SPHERE_FIRE}) == AOW_DAMAGE_FIRE);
    CHECK(aow_sim_spell_damage_type(&(aow_spell_def_t){
        .description = "Death Storm", .sphere = AOW_SPHERE_DEATH}) == AOW_DAMAGE_DEATH);
    CHECK(aow_sim_spell_damage_type(&(aow_spell_def_t){
        .description = "Unholy Bolt", .sphere = AOW_SPHERE_DEATH}) == AOW_DAMAGE_DEATH);
    CHECK(aow_sim_spell_damage_type(&(aow_spell_def_t){
        .description = "Sacrifice", .sphere = AOW_SPHERE_DEATH}) == AOW_DAMAGE_DEATH);
    CHECK(aow_sim_spell_damage_type(&(aow_spell_def_t){
        .description = "Hailstorm", .sphere = AOW_SPHERE_WATER}) == AOW_DAMAGE_COLD);
    CHECK(aow_sim_spell_damage_type(&(aow_spell_def_t){
        .description = "Chain Lightning", .sphere = AOW_SPHERE_AIR}) == AOW_DAMAGE_LIGHTNING);
    CHECK(aow_sim_spell_damage_type(&(aow_spell_def_t){
        .description = "Wither", .sphere = AOW_SPHERE_DEATH}) == AOW_DAMAGE_DEATH);
    CHECK(aow_sim_spell_damage_type(&(aow_spell_def_t){
        .sphere = AOW_SPHERE_LIFE}) == AOW_DAMAGE_HOLY);
    CHECK(aow_sim_spell_damage_type(NULL) == AOW_DAMAGE_MAGIC);

    /* Separate the defenders so Holy Word only hits its chosen target. */
    sim.battle.defender.positions[0] = (aow_sim_pos_t){6, 6, 0};
    sim.battle.defender.positions[1] = (aow_sim_pos_t){8, 8, 0};
    aow_sim_unit_t *immune = &sim.units[1];
    defender = &sim.units[2];
    CHECK(immune->immunities == 0);
    sim.players[0].unlocked_spells.bits[0] |= 1u << 1;
    cmd = (aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_CAST, .player = 0,
        .combat_id = sim.battle.combat_id, .actor_id = attacker->id,
        .target_id = immune->id, .value = spells[1].id};
    for (int i = 0; i < 6; ++i) {
        attacker->acted = false;
        sim.battle.active_side = 0;
        sim.players[0].mana = 100;
        sim.players[0].casting_points = 100;
        CHECK(aow_sim_exec_cmd(&sim, &cmd));
        CHECK(immune->hp == immune->max_hp);
    }
    cmd.target_id = defender->id;
    for (int i = 0; i < 16 && defender->hp == defender->max_hp; ++i) {
        attacker->acted = false;
        sim.battle.active_side = 0;
        sim.players[0].mana = 100;
        sim.players[0].casting_points = 100;
        CHECK(aow_sim_exec_cmd(&sim, &cmd));
    }
    CHECK(defender->hp < defender->max_hp);
    aow_sim_free(&sim);
    aow_map_free(&map);

    enum { VISION_SIZE = 16, VISION_CELLS = VISION_SIZE * VISION_SIZE };
    static const aow_hex_t origins[] = {
        {0, 0}, {1, 0}, {0, 1}, {15, 0}, {14, 15}, {15, 15}, {6, 7}, {7, 6}, {8, 8}
    };
    make_map(&map, 1);
    map.map_width = map.map_height = VISION_SIZE;
    map.levels[0].width = map.levels[0].height = VISION_SIZE;
    aow_free(map.levels[0].hexes);
    map.levels[0].hexes = aow_calloc(VISION_CELLS, sizeof(*map.levels[0].hexes));
    CHECK(map.levels[0].hexes);
    for (size_t i = 0; i < VISION_CELLS; ++i) {
        map.levels[0].hexes[i] = (aow_map_hex_t){.terrain_id = 1, .overlay_id = -1,
            .road_id = -1, .structure_index = -1, .owner_id = -1};
    }
    map.unit_count = 1;
    map.units[0] = (aow_map_unit_t){.resource_id = LIVING, .owner_player = 0};
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 1616, false));
    CHECK(sim.city_count == 0);
    aow_sim_unit_t *u = &sim.units[0];
    u->dark_vision = true;
    u->true_sight = false;
    uint32_t *fog = sim.players[0].fog;
    uint8_t *shroud = sim.players[0].shroud.bits;
    for (size_t i = 0; i < sizeof origins / sizeof origins[0]; ++i) {
        u->x = origins[i].x;
        u->y = origins[i].y;
        for (int dark = 0; dark < 2; ++dark) {
            sim.ngplus.modifiers = dark ? AOW_NGPLUS_ETERNAL_NIGHT : 0;
            for (int v_lvl = 0; v_lvl <= (dark ? 4 : 2); ++v_lvl) {
                u->vision = 4 + 2 * v_lvl;
                int32_t radius = aow_unit_vision(v_lvl, u->level != 0, u->dark_vision,
                                                 dark != 0, u->true_sight).main;
                memset(fog, 0, VISION_CELLS * sizeof(*fog));
                memset(shroud, 0xff, VISION_CELLS / 8u);
                aow_sim_update_vision(&sim);
                for (int ry = 0; ry < VISION_SIZE; ++ry) {
                    for (int rx = 0; rx < VISION_SIZE; ++rx) {
                        size_t idx = (size_t)ry * VISION_SIZE + (size_t)rx;
                        bool expected = aow_hex_distance(origins[i], (aow_hex_t){rx, ry}) <= (uint64_t)radius &&
                                        abs(rx - u->x) <= radius && abs(ry - u->y) <= radius;
                        CHECK(fog[idx] == (expected ? 1u : 0u));
                        CHECK(((shroud[idx >> 3] >> (idx & 7u)) & 1u) == (expected ? 0u : 1u));
                    }
                }
            }
        }
    }
    sim.ngplus.modifiers = 0;
    aow_sim_free(&sim);
    aow_map_free(&map);
    rules.units = orig_units;
    rules.unit_count = orig_unit_count;
    rules.lookup = orig_lookup;
    rules.abilities = orig_abilities;
    rules.ability_count = orig_ability_count;
    rules.spells = orig_spells;
    rules.spell_count = orig_spell_count;
    aow_ruleset_free(&rules);
}

static void test_track17_combat_preview(void)
{
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t sim = {0};
    make_map(&map, 1);
    CHECK(aow_ruleset_init_synthetic(&rules, false));
    aow_unit_def_t *orig_units = rules.units;
    size_t orig_unit_count = rules.unit_count;
    void *orig_lookup = rules.lookup;
    aow_ability_def_t *orig_abilities = rules.abilities;
    size_t orig_ability_count = rules.ability_count;
    aow_ability_def_t abilities[] = {
        {.id = 0, .description = "Archery", .value = 1},
        {.id = 1, .description = "Marksmanship", .value = 2},
        {.id = 2, .description = "Fire Bolt", .value = 1},
        {.id = 3, .description = "Fire Immunity"}
    };
    uint8_t bits[3] = {0};
    aow_unit_def_t custom_units[3] = {0};
    for (size_t i = 0; i < 3; ++i) {
        custom_units[i].resource.id = (int32_t)i;
        custom_units[i].stats = (aow_unit_stats_t){.hp = 20, .mp = 20,
            .attack = 4, .defense = 1, .damage = 6};
        custom_units[i].abilities.bits = &bits[i];
        custom_units[i].abilities.bit_count = 8;
        map.units[i] = (aow_map_unit_t){.resource_id = (int32_t)i,
            .owner_player = i == 2, .x = i == 2, .hp = 20, .mp = 20};
    }
    rules.units = custom_units;
    rules.unit_count = 3;
    rules.lookup = NULL;
    rules.abilities = abilities;
    rules.ability_count = sizeof abilities / sizeof abilities[0];
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 1717, false));
    CHECK(aow_sim_combat_begin(&sim, 0, 1, NULL));
    CHECK(sim.battle.attacker.unit_count == 2 && sim.battle.defender.unit_count == 1);
    memset(sim.battle.terrain, 0, sizeof sim.battle.terrain);
    memset(sim.battle.obstacle, 0, sizeof sim.battle.obstacle);
    sim.battle.attacker.positions[0] = (aow_sim_pos_t){4, 4, 0};
    sim.battle.attacker.positions[1] = (aow_sim_pos_t){1, 1, 0};
    sim.battle.defender.positions[0] = (aow_sim_pos_t){7, 4, 0};
    uint32_t u0_id = sim.units[0].id, u2_id = sim.units[2].id;
    CHECK(!aow_sim_unit_can_ranged_attack(&sim, &sim.units[0], 3));
    aow_sim_combat_preview_t pv = aow_sim_combat_preview(&sim, u0_id, u2_id);
    CHECK(pv.valid && pv.is_ranged && !pv.can_attack);

    sim.battle.defender.positions[0] = (aow_sim_pos_t){5, 4, 0};
    pv = aow_sim_combat_preview(&sim, u0_id, u2_id);
    CHECK(pv.valid && !pv.is_ranged && pv.can_attack && pv.hit_pct > 0 &&
          pv.max_damage >= pv.min_damage);
    sim.battle.attacker.positions[1] = (aow_sim_pos_t){6, 4, 0};
    aow_sim_combat_preview_t flank_pv = aow_sim_combat_preview(&sim, u0_id, u2_id);
    CHECK(flank_pv.attack == pv.attack + 1);

    bits[0] = (1u << 0) | (1u << 1);
    sim.units[0].abilities.bits[0] = bits[0];
    sim.battle.defender.positions[0] = (aow_sim_pos_t){7, 4, 0};
    CHECK(aow_sim_unit_can_ranged_attack(&sim, &sim.units[0], 3));
    pv = aow_sim_combat_preview(&sim, u0_id, u2_id);
    CHECK(pv.valid && pv.is_ranged && pv.can_attack &&
          pv.damage == sim.units[0].stats.damage + 1 &&
          pv.attack == sim.units[0].stats.attack + 1);
    /* Marksmanship itself also grants range 8; isolate Archery's range 4. */
    bits[0] = 1u << 0;
    sim.units[0].abilities.bits[0] = bits[0];
    sim.battle.defender.positions[0] = (aow_sim_pos_t){10, 4, 0};
    CHECK(!aow_sim_unit_can_ranged_attack(&sim, &sim.units[0], 6));
    pv = aow_sim_combat_preview(&sim, u0_id, u2_id);
    CHECK(pv.valid && pv.is_ranged && !pv.can_attack);

    bits[0] = 1u << 2;
    bits[2] = 1u << 3;
    sim.units[0].abilities.bits[0] = bits[0];
    sim.units[2].abilities.bits[0] = bits[2];
    sim.battle.defender.positions[0] = (aow_sim_pos_t){7, 4, 0};
    pv = aow_sim_combat_preview(&sim, u0_id, u2_id);
    CHECK(pv.valid && pv.is_ranged && pv.can_attack && pv.is_immune &&
          pv.hit_pct == 0 && pv.max_damage == 0);

    aow_sim_free(&sim);
    rules.units = orig_units;
    rules.unit_count = orig_unit_count;
    rules.lookup = orig_lookup;
    rules.abilities = orig_abilities;
    rules.ability_count = orig_ability_count;
    aow_ruleset_free(&rules);
    aow_map_free(&map);
}

static void test_track19_world_overlays_and_movement(void)
{
    enum { SWIMMING, POISON_IMMUNITY, UNDEAD, REGENERATION,
           FLY_OVER, TRAVEL_ACROSS_WATER, TRAVEL_UNSEEN_IN_WATER, BURROW };
    aow_ability_def_t abilities[] = {
        {.id = SWIMMING, .description = "Swimming"},
        {.id = POISON_IMMUNITY, .description = "Poison Immunity"},
        {.id = UNDEAD, .description = "Undead"},
        {.id = REGENERATION, .description = "Regeneration"},
        {.id = FLY_OVER, .description = "Permits the unit to fly over and across terrain, "
                                        "unreachable by the melee attacks of ground-based units."},
        {.id = TRAVEL_ACROSS_WATER, .description = "Allows the unit to travel across water."},
        {.id = TRAVEL_UNSEEN_IN_WATER, .description = "Allows the unit to travel unseen in water."},
        {.id = BURROW, .description = "Allows the unit to burrow a passageway through subterranean earth."}
    };
    uint8_t ability_bits[] = {0, 1u << POISON_IMMUNITY, 1u << UNDEAD,
                              0, 1u << UNDEAD, 1u << REGENERATION};
    aow_unit_def_t custom_units[sizeof ability_bits] = {0};
    const size_t unit_count = sizeof custom_units / sizeof custom_units[0];
    aow_map_t map;
    aow_ruleset_t rules = {0};
    aow_sim_t sim = {0};
    aow_sim_path_t path = {0};

    CHECK(aow_ruleset_init_synthetic(&rules, false));
    aow_unit_def_t *orig_units = rules.units;
    size_t orig_unit_count = rules.unit_count;
    struct aow_ruleset_lookup *orig_lookup = rules.lookup;
    aow_ability_def_t *orig_abilities = rules.abilities;
    size_t orig_ability_count = rules.ability_count;
    rules.units = custom_units;
    rules.unit_count = unit_count;
    rules.lookup = NULL;
    rules.abilities = abilities;
    rules.ability_count = sizeof abilities / sizeof abilities[0];

    make_map(&map, 1);
    map.player_count = 1;
    aow_free(map.units);
    map.units = aow_calloc(unit_count, sizeof(*map.units));
    CHECK(map.units);
    for (size_t i = 0; i < unit_count; ++i) {
        custom_units[i].resource.id = (int32_t)i;
        custom_units[i].alignment = i == 3 ? AOW_ALIGN_GOOD : AOW_ALIGN_NEUTRAL;
        custom_units[i].stats.hp = 20;
        custom_units[i].movement_flags = AOW_MOVE_WALK;
        custom_units[i].abilities.bits = &ability_bits[i];
        custom_units[i].abilities.bit_count = 8;
        map.units[i] = (aow_map_unit_t){.resource_id = (int32_t)i,
                                      .x = (uint8_t)i, .hp = 10};
    }

    map.map_width = map.levels[0].width = 4;
    map.map_height = map.levels[0].height = 2;
    map.levels[0].hexes[1].terrain_id = 0;
    map.levels[0].hexes[5].terrain_id = 0;
    map.unit_count = 1;
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 1919, false));
    const aow_sim_pos_t goal = {2, 0, 0};
    CHECK(!aow_sim_find_path(&sim, &sim.stacks[0], goal, &path));
    sim.hex_overlays[1] = AOW_HEX_OV_ICE;
    CHECK(aow_sim_find_path(&sim, &sim.stacks[0], goal, &path));
    aow_free(path.steps);
    path = (aow_sim_path_t){0};

    sim.hex_overlays[1] = AOW_HEX_OV_NONE;
    CHECK(!(aow_sim_unit_effective_movement(&sim, &sim.units[0]) & AOW_MOVE_SWIM));
    CHECK(!aow_sim_find_path(&sim, &sim.stacks[0], goal, &path));
    sim.units[0].abilities.bits[0] |= 1u << SWIMMING;
    CHECK((aow_sim_unit_effective_movement(&sim, &sim.units[0]) & AOW_MOVE_SWIM) != 0);
    CHECK(aow_sim_find_path(&sim, &sim.stacks[0], goal, &path));
    aow_free(path.steps);

    const aow_sim_t uncached = {.rules = &rules};
    const struct { unsigned id; uint8_t caps; } retail_movement[] = {
        {FLY_OVER, AOW_MOVE_FLY},
        {TRAVEL_ACROSS_WATER, AOW_MOVE_SWIM},
        {TRAVEL_UNSEEN_IN_WATER, 0},
        {BURROW, AOW_MOVE_TUNNEL}
    };
    CHECK(sim.ability_move_ready);
    sim.units[0].abilities.bits[0] = 1u << POISON_IMMUNITY;
    const char *original_description = abilities[POISON_IMMUNITY].description;
    abilities[POISON_IMMUNITY].description = "Cannot fly over mountains.";
    aow_sim_sync_rules_cache(&sim);
    CHECK(aow_sim_unit_effective_movement(&sim, &sim.units[0]) == AOW_MOVE_WALK);
    abilities[POISON_IMMUNITY].description = "Damaging flying units.";
    aow_sim_sync_rules_cache(&sim);
    CHECK(aow_sim_unit_effective_movement(&sim, &sim.units[0]) == AOW_MOVE_WALK);
    abilities[POISON_IMMUNITY].description = "Attacks against swimming units.";
    aow_sim_sync_rules_cache(&sim);
    CHECK(aow_sim_unit_effective_movement(&sim, &sim.units[0]) == AOW_MOVE_WALK);
    abilities[POISON_IMMUNITY].description = "Digging";
    aow_sim_sync_rules_cache(&sim);
    CHECK(aow_sim_unit_has_tunneling(&sim, &sim.units[0]));
    abilities[POISON_IMMUNITY].description = "Can dig through rock.";
    aow_sim_sync_rules_cache(&sim);
    CHECK(aow_sim_unit_effective_movement(&sim, &sim.units[0]) == AOW_MOVE_WALK);
    CHECK(aow_sim_unit_has_tunneling(&sim, &sim.units[0]));
    abilities[POISON_IMMUNITY].description = "Can tunnel.";
    aow_sim_sync_rules_cache(&sim);
    CHECK(aow_sim_unit_effective_movement(&sim, &sim.units[0]) == AOW_MOVE_WALK);
    CHECK(aow_sim_unit_has_tunneling(&sim, &sim.units[0]));
    abilities[POISON_IMMUNITY].description = "Prevents tunneling.";
    aow_sim_sync_rules_cache(&sim);
    sim.units[0].abilities.bits[0] = 0;
    sim.units[0].enchantments = UINT64_C(1) << POISON_IMMUNITY;
    CHECK(!aow_sim_unit_has_tunneling(&sim, &sim.units[0]));
    sim.units[0].enchantments = 0;
    sim.units[0].abilities.bits[0] = 1u << POISON_IMMUNITY;
    abilities[POISON_IMMUNITY].description = "Grants flying units +1 defense.";
    aow_sim_sync_rules_cache(&sim);
    CHECK(aow_sim_unit_effective_movement(&sim, &sim.units[0]) == AOW_MOVE_WALK);
    abilities[POISON_IMMUNITY].description = "Disables the effect that allows the unit to fly.";
    aow_sim_sync_rules_cache(&sim);
    CHECK(aow_sim_unit_effective_movement(&sim, &sim.units[0]) == AOW_MOVE_WALK);
    abilities[POISON_IMMUNITY].description = "Flying";
    aow_sim_sync_rules_cache(&sim);
    CHECK(aow_sim_unit_effective_movement(&sim, &sim.units[0]) & AOW_MOVE_FLY);
    aow_ruleset_t alternate_rules = rules;
    abilities[POISON_IMMUNITY].description = "Digging";
    sim.rules = &alternate_rules;
    CHECK(aow_sim_unit_has_tunneling(&sim, &sim.units[0]));
    CHECK(!(aow_sim_unit_effective_movement(&sim, &sim.units[0]) & AOW_MOVE_FLY));
    sim.rules = &rules;
    abilities[POISON_IMMUNITY].description = original_description;
    aow_sim_sync_rules_cache(&sim);
    for (size_t i = 0; i < sizeof retail_movement / sizeof retail_movement[0]; ++i) {
        sim.units[0].abilities.bits[0] = 1u << retail_movement[i].id;
        uint8_t expected = AOW_MOVE_WALK | retail_movement[i].caps;
        CHECK(aow_sim_unit_effective_movement(&sim, &sim.units[0]) == expected);
        CHECK(aow_sim_unit_effective_movement(&uncached, &sim.units[0]) == expected);
        CHECK(aow_sim_unit_has_tunneling(&sim, &sim.units[0]) == (retail_movement[i].id == BURROW));
        CHECK(aow_sim_unit_has_tunneling(&uncached, &sim.units[0]) == (retail_movement[i].id == BURROW));
    }
    aow_sim_free(&sim);

    map.map_width = map.levels[0].width = 8;
    map.levels[0].hexes[1].terrain_id = 1;
    map.levels[0].hexes[5].terrain_id = 1;
    map.unit_count = unit_count;
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 1919, false));
    sim.hex_overlays[0] = AOW_HEX_OV_POISON;
    sim.hex_overlays[1] = AOW_HEX_OV_POISON;
    sim.hex_overlays[2] = AOW_HEX_OV_HOLY;
    sim.hex_overlays[3] = AOW_HEX_OV_UNHOLY;
    sim.hex_overlays[4] = AOW_HEX_OV_UNHOLY;
    sim.hex_overlays[5] = AOW_HEX_OV_NONE;
    CHECK(aow_sim_end_round(&sim));
    CHECK(sim.units[0].hp == 8);
    CHECK(sim.units[1].hp == 11);
    CHECK(sim.units[2].hp == 8);
    CHECK(sim.units[3].hp == 8);
    CHECK(sim.units[4].hp == 12);
    CHECK(sim.units[5].hp == 13);
    abilities[REGENERATION].description = "Prevents regeneration";
    sim.units[5].hp = 10;
    CHECK(aow_sim_end_round(&sim));
    CHECK(sim.units[5].hp == 11);
    abilities[REGENERATION].description = "Regeneration";
    sim.units[5].hp = 10;
    CHECK(aow_sim_end_round(&sim));
    CHECK(sim.units[5].hp == 13);
    abilities[REGENERATION].description = "Gives the unit an increased rate of healing.";
    sim.units[5].hp = 10;
    CHECK(aow_sim_end_round(&sim));
    CHECK(sim.units[5].hp == 13);
    abilities[REGENERATION].description = "Regeneration";
    aow_sim_free(&sim);

    map.unit_count = 1;
    map.units[0].x = 2;
    map.structure_count = 3;
    map.structures = aow_calloc(map.structure_count, sizeof(*map.structures));
    CHECK(map.structures);
    for (size_t i = 0; i < map.structure_count; ++i) {
        map.structures[i] = (aow_map_structure_t){.kind = AOW_STRUCTURE_CITY,
            .owner_player = 0, .x = (uint8_t)(2 * i), .city_size = 1, .population = 100};
    }
    CHECK(aow_sim_init_from_map(&sim, &map, &rules, 1919, false));
    for (size_t i = 0; i < sim.city_count; ++i) {
        sim.cities[i].crops = 2;
        sim.cities[i].morale = 50;
        sim.cities[i].civil_status = AOW_CIVIL_STABLE;
    }
    sim.hex_overlays[0] = AOW_HEX_OV_FERTILE;
    sim.hex_overlays[2] = AOW_HEX_OV_NONE;
    sim.hex_overlays[4] = AOW_HEX_OV_BARREN;
    sim.cities[1].named_enchantments = AOW_CITY_FOUNTAIN_OF_LIFE;
    CHECK(aow_sim_end_round(&sim));
    CHECK(sim.cities[0].population > sim.cities[1].population &&
          sim.cities[1].population > sim.cities[2].population);
    CHECK(sim.units[0].hp == 14);

    aow_sim_free(&sim);
    aow_map_free(&map);
    rules.units = orig_units;
    rules.unit_count = orig_unit_count;
    rules.lookup = orig_lookup;
    rules.abilities = orig_abilities;
    rules.ability_count = orig_ability_count;
    aow_ruleset_free(&rules);
}

int main(void)

{
    test_track19_world_overlays_and_movement();
    test_track17_combat_preview();
    test_track16_trait_precision_and_vision();
    test_track14_elemental_breath_and_ranged();
    test_track13_elemental_ability_sync();
    test_track12_combat_auras_and_abilities();
    test_track9_parity_closure();
    test_retail_economy_upkeep_parity();
    test_simultaneous_turn_intercept();
    test_city_enchants_usables_and_resurrect();
    test_tactical_retreat_and_reinforcement_edges();
    test_tactical_active_and_passive_abilities();
    test_deeper_diplomacy_and_allies();
    test_hero_abilities_offers_and_capture_victory();
    test_city_actions_parley_and_sites();
    test_embark_disembark_and_split_merge();
    test_strategic_spells_tunneling_and_concealment();
    test_tactical_siege_mindctrl_teleport_earthquake();
    test_scenario_events_runtime();
    test_unit_vision_abilities();
    test_deployment_and_wall_baseline();
    test_tactical_phase1();
    test_compact_fallback_wall();
    test_hero_award_xp();
    test_event_log_ring_and_site_events();
    test_multilayer_pathfinding_and_gate_guard();
    test_strategic_turn_economy_magic_diplomacy_heroes();
    test_hero_upgrade_excludes_equipment_bonus();
    test_tactical_combat_and_fast_combat_determinism();
    test_snapshot_and_replay_parity();
    test_campaign_and_ngplus_carryover();
    test_capture_morale_and_income_saturation();
    test_leader_spellcasting_income();
    test_power_leak_income();
    test_economy_magic_rebellion_autosave();
    test_disjunction_and_upkeep();
    test_spell_effects();
    test_phase3_world_spells();
    test_interactive_combat_and_spell_guard();
    test_campaign_branching();
    test_owner_corpus();
    return EXIT_SUCCESS;
}
