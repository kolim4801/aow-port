/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ai/aow_ai.h"
#include <stdio.h>

aow_ai_config_t aow_ai_config_defaults(bool smart_ai)
{
    return (aow_ai_config_t){smart_ai, 256, 1024, false};
}

bool aow_ai_prepare_match(aow_map_t *map)
{
    if (!map || !map->players) return false;
    size_t first = 0;
    while (first < map->player_count && map->players[first].is_independent) ++first;
    if (first == map->player_count) return false;

    /* Scenario setup can start on the independent slot with every status
     * set to 1. Sim init requires 0 for live players, including defenders. */
    for (size_t i = 0; i < map->player_count; ++i)
        map->players[i].status = 0;
    map->active_player = map->players[first].player_id;
    return true;
}

static aow_ai_config_t config(const aow_ai_config_t *cfg)
{
    aow_ai_config_t c = cfg ? *cfg : aow_ai_config_defaults(false);
    if (c.max_actions_per_turn < 0) c.max_actions_per_turn = 0;
    if (c.max_actions_per_turn > 4096) c.max_actions_per_turn = 4096;
    if (c.max_tactical_steps < 1) c.max_tactical_steps = 1;
    if (c.max_tactical_steps > 16384) c.max_tactical_steps = 16384;
    return c;
}

const aow_sim_player_t *aow_ai_player(const aow_sim_t *sim, int32_t id)
{
    for (size_t i = 0; i < sim->player_count; ++i)
        if (sim->players[i].id == id) return &sim->players[i];
    return NULL;
}

static void record(aow_ai_stats_t *stats, aow_sim_cmd_t cmd, bool trace)
{
    if (trace)
        fprintf(stderr, "AI player=%d kind=%d actor=%u target=%u value=%d arg=%d dest=%d,%d,%d\n",
                cmd.player, cmd.kind, cmd.actor_id, cmd.target_id, cmd.value, cmd.argument,
                cmd.destination.x, cmd.destination.y, cmd.destination.level);
    ++stats->commands_issued;
    switch (cmd.kind) {
    case AOW_CMD_END_TURN: ++stats->turns_played; break;
    case AOW_CMD_MOVE_STACK:
    case AOW_CMD_ENTER_CAVE: ++stats->strategic_moves; break;
    case AOW_CMD_HERO_UPGRADE_STAT: ++stats->hero_upgrades; break;
    case AOW_CMD_HERO_EQUIP_ITEM: ++stats->items_equipped; break;
    case AOW_CMD_CITY_SET_PRODUCTION: ++stats->city_production_updates; break;
    case AOW_CMD_CITY_UPGRADE: ++stats->city_upgrades; break;
    case AOW_CMD_TACTICAL_ATTACK: ++stats->attacks; break;
    case AOW_CMD_TACTICAL_RETREAT: ++stats->tactical_retreats; break;
    case AOW_CMD_TACTICAL_CAST:
    case AOW_CMD_CAST_STRATEGIC_SPELL:
        ++stats->spells_cast;
        if (cmd.argument == 2) ++stats->dispels;
        break;
    default: break;
    }
}

/* Shared by standalone side turns and the strategic battle driver. Reserve
 * the last step for a legal exit even when neither side can inflict damage. */
static bool play_side(aow_sim_t *sim, uint32_t side, const aow_ai_config_t *cfg,
                      aow_ai_stats_t *stats, int32_t *steps)
{
    while (sim->battle.active && sim->battle.active_side == side && *steps > 0) {
        aow_sim_cmd_t cmd = aow_ai_tactics(sim, cfg->smart_ai);
        if (--*steps == 0) cmd.kind = AOW_CMD_TACTICAL_RETREAT;
        if (!aow_sim_combat_step(sim, &cmd)) {
            cmd.kind = AOW_CMD_TACTICAL_RETREAT;
            if (!aow_sim_combat_step(sim, &cmd)) return false;
        }
        record(stats, cmd, cfg->trace_decisions);
        ++stats->tactical_actions;
    }
    return !sim->battle.active || sim->battle.active_side != side;
}

bool aow_ai_play_tactical_turn(aow_sim_t *sim, int32_t side,
                               const aow_ai_config_t *cfg, aow_ai_stats_t *out_stats)
{
    aow_ai_stats_t stats = {0};
    aow_ai_config_t c = config(cfg);
    int32_t steps = c.max_tactical_steps;
    bool ok = sim && sim->battle.active && (side == 0 || side == 1) &&
              sim->battle.active_side == (uint32_t)side &&
              play_side(sim, (uint32_t)side, &c, &stats, &steps);
    if (out_stats) *out_stats = stats;
    return ok;
}

static bool battle(aow_ai_turn_t *turn)
{
    aow_sim_t *sim = turn->sim;
    int32_t steps = turn->cfg.max_tactical_steps;
    ++turn->stats->battles_fought;
    if (sim->battle.wall_hp > 0) ++turn->stats->sieges;
    while (sim->battle.active && steps > 0) {
        if (!play_side(sim, sim->battle.active_side, &turn->cfg, turn->stats, &steps))
            return false;
    }
    return !sim->battle.active;
}

bool aow_ai_issue(aow_ai_turn_t *turn, aow_sim_cmd_t cmd)
{
    if (cmd.kind != AOW_CMD_END_TURN) {
        if (turn->actions <= 0) return false;
        --turn->actions;
    }
    cmd.player = turn->player->id;
    cmd.tick = turn->sim->sim_tick;
    if (!aow_sim_exec_cmd(turn->sim, &cmd)) return false;
    record(turn->stats, cmd, turn->cfg.trace_decisions);
    return !turn->sim->battle.active || battle(turn);
}

static bool strategic(aow_sim_t *sim, int32_t id, aow_ai_config_t cfg, aow_ai_stats_t *stats)
{
    if (!sim || sim->game_over) return false;
    const aow_sim_player_t *p = aow_ai_player(sim, id);
    if (!p || !p->alive || p->turn_ended || (!sim->simultaneous_turns && sim->active_player != id))
        return false;
    aow_ai_turn_t turn = {sim, p, cfg, stats, cfg.max_actions_per_turn, {0}};
    if (sim->battle.active && !battle(&turn)) return false;
    bool ok = aow_ai_strategy(&turn);
    return aow_ai_issue(&turn, (aow_sim_cmd_t){.kind=AOW_CMD_END_TURN}) && ok;
}

bool aow_ai_play_strategic_turn(aow_sim_t *sim, int32_t player_id,
                                const aow_ai_config_t *cfg, aow_ai_stats_t *out_stats)
{
    aow_ai_stats_t stats = {0};
    bool ok = strategic(sim, player_id, config(cfg), &stats);
    if (out_stats) *out_stats = stats;
    return ok;
}

bool aow_ai_run_game_turns(aow_sim_t *sim, uint32_t num_turns,
                           const aow_ai_config_t *cfg, aow_ai_stats_t *out_stats)
{
    aow_ai_stats_t stats = {0};
    aow_ai_config_t c = config(cfg);
    bool ok = sim != NULL;
    for (uint32_t i = 0; ok && i < num_turns && !sim->game_over; ++i) {
        uint32_t start = sim->turn;
        for (size_t j = 0; j < sim->player_count && sim->turn == start; ++j) {
            int32_t id = sim->active_player;
            if (sim->simultaneous_turns) {
                const aow_sim_player_t *p = &sim->players[j];
                if (!p->alive || p->turn_ended || p->is_independent) continue;
                id = p->id;
            }
            if (!strategic(sim, id, c, &stats)) break;
        }
        ok = sim->turn != start || sim->game_over;
    }
    if (out_stats) *out_stats = stats;
    return ok;
}
