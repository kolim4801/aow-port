/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/aow_sim.h"
#include <string.h>

static bool copy_bytes(void **out, const void *src, size_t count, size_t size)
{
    *out = NULL;
    if (!count) return true;
    if (!src || count > SIZE_MAX / size) return false;
    *out = aow_malloc(count * size);
    if (!*out) return false;
    memcpy(*out, src, count * size);
    return true;
}

static bool copy_string(char **out, const char *src)
{
    *out = src ? aow_strdup(src) : NULL;
    return !src || *out;
}

static bool clone_campaign(aow_campaign_t *dst, const aow_campaign_t *src)
{
    *dst = *src;
    dst->title = NULL; dst->description = NULL;
    dst->visited_node_ids = NULL; dst->scenario_outcomes = NULL; dst->embedded_save_data = NULL;
    for (size_t i = 0; i < AOW_CAM_MAX_NODES; ++i) {
        dst->nodes[i].scenario_filename = NULL; dst->nodes[i].music_filename = NULL;
        dst->nodes[i].editor_id = NULL; dst->nodes[i].title = NULL; dst->nodes[i].rival_status = NULL;
    }
    if (!copy_string(&dst->title, src->title) || !copy_string(&dst->description, src->description) ||
        !copy_bytes((void **)&dst->visited_node_ids, src->visited_node_ids, src->visited_count, sizeof(int32_t)) ||
        !copy_bytes((void **)&dst->scenario_outcomes, src->scenario_outcomes, src->outcome_count, 1) ||
        !copy_bytes((void **)&dst->embedded_save_data, src->embedded_save_data, src->embedded_save_size, 1)) goto fail;
    for (size_t i = 0; i < src->node_count; ++i) {
        aow_campaign_node_t *d = &dst->nodes[i]; const aow_campaign_node_t *s = &src->nodes[i];
        if (!copy_string(&d->scenario_filename, s->scenario_filename) ||
            !copy_string(&d->music_filename, s->music_filename) || !copy_string(&d->editor_id, s->editor_id) ||
            !copy_string(&d->title, s->title) || !copy_string(&d->rival_status, s->rival_status)) goto fail;
    }
    return true;
fail:
    aow_campaign_free(dst); return false;
}

bool aow_campaign_session_init(aow_campaign_session_t *session, const aow_campaign_t *campaign)
{
    aow_campaign_session_t fresh = {0};
    if (!session || !campaign || campaign->node_count > AOW_CAM_MAX_NODES ||
        (campaign->node_count && !aow_campaign_validate_graph(campaign)) ||
        !clone_campaign(&fresh.campaign, campaign)) return false;
    fresh.active = true; fresh.transfer_points = campaign->transfer_points > 0 ? campaign->transfer_points : 500;
    aow_campaign_free(&session->campaign); aow_free(session->filename);
    aow_free(session->selected_heroes); aow_free(session->selected_items); *session = fresh;
    return true;
}

int32_t aow_campaign_hero_transfer_cost(const aow_sim_hero_t *hero)
{
    if (!hero) return 100;
    int32_t lvl = hero->level > 1 ? hero->level : 1;
    int64_t cost = 100 + (int64_t)(lvl - 1) * 20;
    return cost > INT32_MAX ? INT32_MAX : (int32_t)cost;
}

int32_t aow_campaign_item_transfer_cost(const aow_item_def_t *item)
{
    if (!item || item->gold_cost <= 0) return 50;
    int32_t cost = item->gold_cost / 4;
    return cost > 25 ? cost : 25;
}

bool aow_campaign_transfer_select_hero(aow_campaign_session_t *session, uint32_t unit_id)
{
    if (!session || !session->active) return false;
    for (size_t i = 0; i < session->selected_hero_count; ++i)
        if (session->selected_heroes[i] == unit_id) return false;
    if (session->transfer_points_spent < 0 || (int64_t)session->transfer_points_spent + 100 > session->transfer_points ||
        session->selected_hero_count >= SIZE_MAX / sizeof(*session->selected_heroes)) return false;
    void *p = aow_realloc(session->selected_heroes, (session->selected_hero_count + 1) * sizeof(*session->selected_heroes));
    if (!p) return false;
    session->selected_heroes = p; session->selected_heroes[session->selected_hero_count++] = unit_id;
    session->transfer_points_spent += 100; return true;
}

bool aow_campaign_transfer_deselect_hero(aow_campaign_session_t *session, uint32_t unit_id)
{
    if (!session || !session->active) return false;
    for (size_t i = 0; i < session->selected_hero_count; ++i) if (session->selected_heroes[i] == unit_id) {
        memmove(&session->selected_heroes[i], &session->selected_heroes[i + 1],
                (session->selected_hero_count - i - 1) * sizeof(*session->selected_heroes));
        --session->selected_hero_count;
        session->transfer_points_spent = session->transfer_points_spent >= 100 ? session->transfer_points_spent - 100 : 0;
        return true;
    }
    return false;
}

bool aow_campaign_transfer_select_item(aow_campaign_session_t *session, int32_t item_id)
{
    if (!session || !session->active || item_id < 0) return false;
    for (size_t i = 0; i < session->selected_item_count; ++i)
        if (session->selected_items[i] == item_id) return false;
    if (session->transfer_points_spent < 0 || (int64_t)session->transfer_points_spent + 50 > session->transfer_points ||
        session->selected_item_count >= SIZE_MAX / sizeof(*session->selected_items)) return false;
    void *p = aow_realloc(session->selected_items, (session->selected_item_count + 1) * sizeof(*session->selected_items));
    if (!p) return false;
    session->selected_items = p; session->selected_items[session->selected_item_count++] = item_id;
    session->transfer_points_spent += 50; return true;
}

bool aow_campaign_transfer_deselect_item(aow_campaign_session_t *session, int32_t item_id)
{
    if (!session || !session->active || item_id < 0) return false;
    for (size_t i = 0; i < session->selected_item_count; ++i) if (session->selected_items[i] == item_id) {
        memmove(&session->selected_items[i], &session->selected_items[i + 1],
                (session->selected_item_count - i - 1) * sizeof(*session->selected_items));
        --session->selected_item_count;
        session->transfer_points_spent = session->transfer_points_spent >= 50 ? session->transfer_points_spent - 50 : 0;
        return true;
    }
    return false;
}

bool aow_campaign_session_finish_scenario(aow_sim_t *sim, bool victory, int32_t branch_node_id)
{
    if (!sim || !sim->campaign.active) return false;
    aow_campaign_session_t *s = &sim->campaign; aow_campaign_t *c = &s->campaign;
    const aow_campaign_node_t *node = aow_campaign_find_node(c, c->current_node_id);
    if (!node || node->branch_count > AOW_CAM_MAX_BRANCHES || c->visited_count >= SIZE_MAX / sizeof(int32_t) || c->outcome_count == SIZE_MAX) return false;
    int32_t next = victory ? node->next_on_victory : node->next_on_defeat;
    if (victory && branch_node_id >= 0) {
        bool valid = branch_node_id == node->next_on_victory;
        for (size_t i = 0; i < node->branch_count; ++i) if (node->branch_targets[i] == branch_node_id) valid = true;
        if (!valid) return false;
        next = branch_node_id;
    } else if (node->branch_count && (victory || next < 0)) next = node->branch_targets[victory ? 0 : node->branch_count - 1];
    int32_t *visited = aow_malloc((c->visited_count + 1) * sizeof(*visited));
    uint8_t *outcomes = aow_malloc(c->outcome_count + 1);
    if (!visited || !outcomes) { aow_free(visited); aow_free(outcomes); return false; }
    if (c->visited_count) memcpy(visited, c->visited_node_ids, c->visited_count * sizeof(*visited));
    if (c->outcome_count) memcpy(outcomes, c->scenario_outcomes, c->outcome_count);
    visited[c->visited_count++] = c->current_node_id; outcomes[c->outcome_count++] = victory ? 1 : 0;
    aow_free(c->visited_node_ids); aow_free(c->scenario_outcomes); c->visited_node_ids = visited; c->scenario_outcomes = outcomes;
    c->current_node_id = next; node = aow_campaign_find_node(c, next);
    if (!node || node->is_victory_ending || node->is_defeat_ending || !node->has_scenario) c->is_finished = true;
    int32_t cap = sim->map.transfer_points > 0 ? sim->map.transfer_points : c->transfer_points;
    if (cap > 0) {
        s->transfer_points = cap;
        while (s->transfer_points_spent > s->transfer_points && s->selected_item_count) {
            --s->selected_item_count;
            s->transfer_points_spent = s->transfer_points_spent >= 50 ? s->transfer_points_spent - 50 : 0;
        }
        while (s->transfer_points_spent > s->transfer_points && s->selected_hero_count) {
            --s->selected_hero_count;
            s->transfer_points_spent = s->transfer_points_spent >= 100 ? s->transfer_points_spent - 100 : 0;
        }
    }
    (void)aow_sim_trigger_autosave(sim); return true;
}

static const aow_sim_unit_t *find_unit(const aow_sim_t *sim, uint32_t id)
{
    for (size_t i = 0; i < sim->unit_count; ++i) if (sim->units[i].id == id) return &sim->units[i];
    return NULL;
}

static bool add_artifact(aow_ngplus_carryover_t *carry, int32_t id)
{
    if (id < 0) return true;
    for (size_t i = 0; i < carry->artifact_count; ++i) if (carry->legendary_artifacts[i] == id) return true;
    if (carry->artifact_count >= SIZE_MAX / sizeof(int32_t)) return false;
    void *p = aow_realloc(carry->legendary_artifacts, (carry->artifact_count + 1) * sizeof(int32_t));
    if (!p) return false;
    carry->legendary_artifacts = p; carry->legendary_artifacts[carry->artifact_count++] = id; return true;
}

static bool merge_bits(aow_sim_bitset_t *dst, const aow_sim_bitset_t *src)
{
    if (src->bit_count > SIZE_MAX - 7 || dst->bit_count > SIZE_MAX - 7 || (src->bit_count && !src->bits)) return false;
    size_t old = (dst->bit_count + 7) / 8, n = (src->bit_count + 7) / 8;
    if (n > old) {
        void *p = aow_realloc(dst->bits, n); if (!p) return false;
        dst->bits = p; memset(dst->bits + old, 0, n - old);
    }
    for (size_t i = 0; i < n; ++i) dst->bits[i] |= src->bits[i];
    if (src->bit_count > dst->bit_count) dst->bit_count = src->bit_count;
    return true;
}

bool aow_ngplus_start_next_realm(aow_sim_t *sim, const aow_map_t *map)
{
    if (!sim || !map || sim->ngplus.realm_tier == UINT32_MAX) return false;
    aow_ngplus_carryover_t c = {0}; aow_sim_t fresh = {0};
    int32_t pid = sim->winner_player >= 0 ? sim->winner_player : sim->active_player;
    const aow_sim_player_t *p = NULL;
    for (size_t i = 0; i < sim->player_count; ++i) if (sim->players[i].id == pid) { p = &sim->players[i]; break; }
    if (!p && sim->player_count) p = &sim->players[0];
    if (!merge_bits(&c.unlocked_spells, &sim->ngplus.unlocked_spells) || (p && !merge_bits(&c.unlocked_spells, &p->unlocked_spells))) goto fail;
    for (size_t i = 0; i < sim->ngplus.artifact_count; ++i) if (!add_artifact(&c, sim->ngplus.legendary_artifacts[i])) goto fail;
    aow_sim_unit_t leader_stats = {0}; bool have_stats = false;
    for (size_t i = 0; p && i < sim->hero_count; ++i) {
        const aow_sim_hero_t *h = &sim->heroes[i]; const aow_sim_unit_t *u = find_unit(sim, h->unit_id);
        if (!u || u->owner != p->id || u->hp <= 0) continue;
        if (h->unit_id == p->leader_unit_id) { c.has_leader = true; c.leader = *h; leader_stats = *u; have_stats = true; }
        else {
            if (c.veteran_count >= SIZE_MAX / sizeof(*c.veterans)) goto fail;
            void *v = aow_realloc(c.veterans, (c.veteran_count + 1) * sizeof(*c.veterans));
            if (!v) goto fail;
            c.veterans = v; c.veterans[c.veteran_count++] = *h;
        }
        for (size_t j = 0; j < AOW_SIM_EQUIPMENT_SLOTS; ++j) if (!add_artifact(&c, h->equipment[j])) goto fail;
        for (size_t j = 0; j < AOW_SIM_BACKPACK_SLOTS; ++j) if (!add_artifact(&c, h->backpack[j])) goto fail;
    }
    c.realm_tier = sim->ngplus.realm_tier + 1; c.modifiers = AOW_NGPLUS_ETERNAL_NIGHT;
    if (c.realm_tier >= 2) c.modifiers |= AOW_NGPLUS_ELEMENTAL_SURGE;
    if (c.realm_tier >= 3) c.modifiers |= AOW_NGPLUS_CORRUPTED_DOMAINS;
    if (c.realm_tier >= 4) c.modifiers |= AOW_NGPLUS_HOSTILE_MAGIC_NODES;
    aow_rng_t rng = sim->rng; uint64_t seed = aow_rng_next_u64(&rng);
    if (!aow_sim_init_from_map(&fresh, map, sim->rules, seed, sim->bugfixes.vanilla_rules)) goto fail;
    fresh.ngplus = c; c = (aow_ngplus_carryover_t){0};
    if (sim->autosave_dir && !(fresh.autosave_dir = aow_strdup(sim->autosave_dir))) goto fail;
    if (fresh.player_count) {
        aow_sim_player_t *target = &fresh.players[0];
        if (!merge_bits(&target->unlocked_spells, &fresh.ngplus.unlocked_spells)) goto fail;
        for (size_t i = 0; i < fresh.hero_count; ++i) if (fresh.heroes[i].unit_id == target->leader_unit_id && fresh.ngplus.has_leader) {
            uint32_t id = fresh.heroes[i].unit_id; fresh.heroes[i] = fresh.ngplus.leader; fresh.heroes[i].unit_id = id;
            for (size_t j = 0; have_stats && j < fresh.unit_count; ++j) if (fresh.units[j].id == id) {
                fresh.units[j].stats = leader_stats.stats; fresh.units[j].xp = leader_stats.xp;
                fresh.units[j].max_hp = leader_stats.max_hp; fresh.units[j].max_mp = leader_stats.max_mp;
                fresh.units[j].hp = leader_stats.hp; fresh.units[j].mp = leader_stats.mp; break;
            }
            break;
        }
        for (size_t i = 0; i < fresh.ngplus.artifact_count; ++i) {
            int32_t id = fresh.ngplus.legendary_artifacts[i]; bool present = false;
            for (size_t j = 0; j < fresh.hero_count; ++j) {
                const aow_sim_unit_t *u = find_unit(&fresh, fresh.heroes[j].unit_id);
                if (!u || u->owner != target->id) continue;
                for (size_t k = 0; k < AOW_SIM_EQUIPMENT_SLOTS; ++k) if (fresh.heroes[j].equipment[k] == id) present = true;
                for (size_t k = 0; k < AOW_SIM_BACKPACK_SLOTS; ++k) if (fresh.heroes[j].backpack[k] == id) present = true;
            }
            for (size_t j = 0; !present && j < fresh.hero_count; ++j) {
                const aow_sim_unit_t *u = find_unit(&fresh, fresh.heroes[j].unit_id);
                if (!u || u->owner != target->id) continue;
                for (size_t k = 0; k < AOW_SIM_BACKPACK_SLOTS; ++k) if (fresh.heroes[j].backpack[k] < 0) { fresh.heroes[j].backpack[k] = id; present = true; break; }
            }
        }
    }
    aow_sim_update_vision(&fresh); aow_sim_free(sim); *sim = fresh; (void)aow_sim_trigger_autosave(sim); return true;
fail:
    aow_free(c.veterans); aow_free(c.unlocked_spells.bits); aow_free(c.legendary_artifacts); aow_sim_free(&fresh); return false;
}

static uint32_t first_stack(const aow_sim_t *sim, int32_t player)
{
    for (size_t i = 0; i < sim->stack_count; ++i) {
        const aow_sim_stack_t *s = &sim->stacks[i];
        if (s->owner != player) continue;
        for (size_t j = 0; j < s->unit_count && j < AOW_SIM_STACK_MAX; ++j)
            if (s->unit_indices[j] < sim->unit_count && sim->units[s->unit_indices[j]].hp > 0) return s->id;
    }
    return AOW_SIM_NO_ID;
}

static uint32_t tactical_unit(const aow_sim_t *sim, bool enemy, int32_t player)
{
    const aow_tactical_stack_t *teams[2 + 2 * AOW_SIM_REINFORCEMENTS_MAX]; size_t count = 0;
    teams[count++] = &sim->battle.attacker; teams[count++] = &sim->battle.defender;
    for (size_t i = 0; i < sim->battle.attacker_reinforcement_count && i < AOW_SIM_REINFORCEMENTS_MAX; ++i) teams[count++] = &sim->battle.attacker_reinforcements[i];
    for (size_t i = 0; i < sim->battle.defender_reinforcement_count && i < AOW_SIM_REINFORCEMENTS_MAX; ++i) teams[count++] = &sim->battle.defender_reinforcements[i];
    for (size_t i = 0; i < count; ++i) for (size_t j = 0; j < teams[i]->unit_count && j < AOW_SIM_STACK_MAX; ++j) {
        const aow_sim_unit_t *u = find_unit(sim, teams[i]->unit_ids[j]);
        if (u && u->hp > 0 && (enemy ? u->owner != player : u->owner == player && !u->acted)) return u->id;
    }
    return AOW_SIM_NO_ID;
}

static void dispatch_action(aow_sim_t *sim, const aow_input_action_t *act, bool *hash_ok)
{
    aow_sim_cmd_t cmd = {0}; bool execute = true;
    cmd.player = sim->active_player;
    for (size_t i = 0; i < sim->player_count; ++i) if (sim->players[i].id >= 0 && (uint32_t)sim->players[i].id == act->seat_id) { cmd.player = sim->players[i].id; break; }
    cmd.tick = act->tick; cmd.actor_id = sim->battle.active ? tactical_unit(sim, false, cmd.player) : first_stack(sim, cmd.player);
    cmd.target_id = sim->battle.active ? tactical_unit(sim, true, cmd.player) : AOW_SIM_NO_ID;
    cmd.destination = (aow_sim_pos_t){act->q, act->r, act->layer}; cmd.value = act->q; cmd.combat_id = sim->battle.combat_id;
    switch (act->type) {
    case AOW_INPUT_ACTION_END_TURN: cmd.kind = AOW_CMD_END_TURN; break;
    case AOW_INPUT_ACTION_GUARD: cmd.kind = AOW_CMD_GUARD; cmd.actor_id = first_stack(sim, cmd.player); break;
    case AOW_INPUT_ACTION_WAIT: cmd.kind = sim->battle.active ? AOW_CMD_TACTICAL_WAIT : AOW_CMD_WAIT; break;
    case AOW_INPUT_ACTION_DEFEND: if (!sim->battle.active) return; cmd.kind = AOW_CMD_TACTICAL_DEFEND; break;
    case AOW_INPUT_ACTION_RETREAT: if (!sim->battle.active) return; cmd.kind = AOW_CMD_TACTICAL_RETREAT; break;
    case AOW_INPUT_ACTION_AUTO_COMBAT: if (!sim->battle.active) return; cmd.kind = AOW_CMD_TACTICAL_AUTO_RESOLVE; break;
    case AOW_INPUT_ACTION_SELECT_OR_MOVE: case AOW_INPUT_ACTION_HEX_TARGET:
        cmd.kind = sim->battle.active ? AOW_CMD_TACTICAL_MOVE : AOW_CMD_MOVE_STACK; break;
    case AOW_INPUT_ACTION_ATTACK: cmd.kind = sim->battle.active ? AOW_CMD_TACTICAL_ATTACK : AOW_CMD_MOVE_STACK; break;
    case AOW_INPUT_ACTION_CITY_BUILD:
        cmd.kind = AOW_CMD_CITY_SET_PRODUCTION; cmd.actor_id = AOW_SIM_NO_ID; cmd.value = act->q >= 0 ? act->q : 0;
        for (size_t i = 0; i < sim->city_count && i < UINT32_MAX; ++i) if (sim->cities[i].owner == cmd.player && sim->cities[i].kind == AOW_STRUCTURE_CITY && !sim->cities[i].razed) { cmd.actor_id = (uint32_t)i; break; }
        break;
    case AOW_INPUT_ACTION_CAST_SPELL:
        cmd.kind = sim->battle.active ? AOW_CMD_TACTICAL_CAST : (act->mode == AOW_INPUT_MODE_SPELLBOOK ? AOW_CMD_SET_RESEARCH : AOW_CMD_CAST_STRATEGIC_SPELL); break;
    case AOW_INPUT_ACTION_QUICKSAVE: (void)aow_sim_trigger_autosave(sim); execute = false; break;
    case AOW_INPUT_ACTION_ASSERT_HASH: if (aow_sim_hash_fnv64(sim) != act->hash) *hash_ok = false; execute = false; break;
    default: execute = false; break;
    }
    if (execute) (void)aow_sim_exec_cmd(sim, &cmd);
}

bool aow_sim_run_script(aow_sim_t *sim, aow_input_ctx_t *input, aow_input_script_t *script)
{
    if (!sim || !input || !script) return false;
    bool ok = true; aow_input_action_t act;
    for (uint64_t tick = 0; tick < 100000; ++tick) {
        size_t progress;
        do {
            progress = aow_input_script_step(script, input, tick);
            while (aow_input_pop_action(input, &act)) { dispatch_action(sim, &act, &ok); if (!ok) return false; }
        } while (progress && !aow_input_script_is_done(script));
        if (aow_input_script_is_done(script)) return true;
    }
    return false;
}

bool aow_sim_run_replay(aow_sim_t *sim, aow_input_ctx_t *input, aow_replay_t *replay)
{
    if (!sim || !input || !replay) return false;
    uint64_t max_tick = 0; bool ok = true; aow_input_action_t act;
    for (size_t i = 0; i < replay->frame_count; ++i) if (replay->frames[i].tick > max_tick) max_tick = replay->frames[i].tick;
    for (size_t i = 0; i < replay->checkpoint_count; ++i) if (replay->checkpoints[i].tick > max_tick) max_tick = replay->checkpoints[i].tick;
    aow_replay_rewind(replay);
    for (uint64_t tick = 0;; ++tick) {
        size_t progress;
        do {
            progress = aow_replay_play_tick(replay, input, tick);
            while (aow_input_pop_action(input, &act)) { dispatch_action(sim, &act, &ok); if (!ok) return false; }
        } while (progress && replay->next_frame < replay->frame_count && replay->frames[replay->next_frame].tick <= tick);
        uint64_t hash = aow_sim_hash_fnv64(sim);
        if (!aow_replay_verify_checkpoint(replay, tick, hash, NULL)) return false;
        for (size_t i = 0; i < replay->checkpoint_count; ++i) if (replay->checkpoints[i].tick == tick && replay->checkpoints[i].expected_hash != hash) return false;
        if (tick == max_tick) return replay->next_frame == replay->frame_count;
    }
}
