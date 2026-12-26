/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOW_AI_H
#define AOW_AI_H

#include "sim/aow_sim.h"

typedef struct {
    bool smart_ai;
    int32_t max_actions_per_turn, max_tactical_steps;
    bool trace_decisions;
} aow_ai_config_t;

typedef struct {
    uint32_t commands_issued, strategic_moves, attacks, sieges, spells_cast;
    uint32_t hero_upgrades, items_equipped, city_production_updates;
    uint32_t blocked_gate_recoveries, tactical_actions, turns_played, battles_fought;
    uint32_t city_upgrades, smart_synergy_casts, smart_siege_waits, smart_garrison_shifts;
    uint32_t dispels, tactical_retreats;
} aow_ai_stats_t;

/* Optional output covers one call. NULL config selects baseline defaults.
 * Tactical side is 0 (attacker) or 1 (defender), independent of player IDs.
 * Strategic actions exclude END_TURN and combat. Tactical limit is per battle. */
aow_ai_config_t aow_ai_config_defaults(bool smart_ai);
/* Fresh AI matches only. Activates the scenario roster before sim init.
 * Never use on a saved or in-progress game. */
bool aow_ai_prepare_match(aow_map_t *map);
bool aow_ai_play_strategic_turn(aow_sim_t *sim, int32_t player_id,
                                const aow_ai_config_t *cfg, aow_ai_stats_t *out_stats);
bool aow_ai_play_tactical_turn(aow_sim_t *sim, int32_t side,
                               const aow_ai_config_t *cfg, aow_ai_stats_t *out_stats);
bool aow_ai_run_game_turns(aow_sim_t *sim, uint32_t num_turns,
                           const aow_ai_config_t *cfg, aow_ai_stats_t *out_stats);

/* Internal profile interface. All plans are local to the current turn. */
typedef struct {
    int64_t gold, mana, gold_pool, mana_pool;
} aow_ai_budget_t;

typedef struct {
    aow_sim_t *sim;
    const aow_sim_player_t *player;
    aow_ai_config_t cfg;
    aow_ai_stats_t *stats;
    int32_t actions;
    aow_ai_budget_t budget;
} aow_ai_turn_t;

bool aow_ai_issue(aow_ai_turn_t *turn, aow_sim_cmd_t cmd);
bool aow_ai_strategy(aow_ai_turn_t *turn);
aow_sim_cmd_t aow_ai_tactics(const aow_sim_t *sim, bool smart);
const aow_sim_player_t *aow_ai_player(const aow_sim_t *sim, int32_t id);
bool aow_ai_hostile(const aow_sim_player_t *player, int32_t owner);
int aow_ai_distance(aow_sim_pos_t a, aow_sim_pos_t b);
aow_sim_pos_t aow_ai_stack_pos(const aow_sim_stack_t *stack);
aow_sim_pos_t aow_ai_city_pos(const aow_sim_city_t *city);
int aow_ai_power(const aow_sim_t *sim, const aow_sim_stack_t *stack);
bool aow_ai_known(const aow_sim_player_t *player, size_t index);
bool aow_ai_ability(const aow_sim_t *sim, const aow_sim_unit_t *unit, const char *name);
int aow_ai_heat(const aow_ai_turn_t *turn, const aow_sim_city_t *city);
bool aow_ai_stage(const aow_ai_turn_t *turn, const aow_sim_stack_t *stack,
                  const aow_sim_city_t *city);
int aow_ai_archetype(const aow_sim_unit_t *unit, const aow_sim_hero_t *hero);
int64_t aow_ai_item_score(const aow_item_def_t *item, int role);
void aow_ai_smart_magic(aow_ai_turn_t *turn);
#endif
