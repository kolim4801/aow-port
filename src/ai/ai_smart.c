/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ai/aow_ai.h"

int aow_ai_archetype(const aow_sim_unit_t *u, const aow_sim_hero_t *h)
{
    if (u->is_leader) return 2;
    if (h->sphere_count || h->casting_points > 0 ||
        (u->stats.resistance > u->stats.attack && u->stats.resistance > u->stats.damage))
        return 1;
    return u->stats.mp >= 36 && u->stats.damage <= 3 ? 2 : 0;
}

int64_t aow_ai_item_score(const aow_item_def_t *item, int role)
{
    aow_unit_stats_t b = item->bonuses;
    return (role == 0 ? 6LL : 3LL) * (b.attack + (int64_t)b.damage) +
           (role == 1 ? 7LL : 2LL) * b.resistance + 4LL*b.defense +
           (role == 2 ? 3LL : 1LL)*b.mp + 2LL*b.hp + (int64_t)item->abilities.data_count;
}

int aow_ai_heat(const aow_ai_turn_t *turn, const aow_sim_city_t *city)
{
    const aow_sim_t *sim = turn->sim;
    int threat = 0, defense = 0;
    bool capital = false;
    for (size_t i = 0; i < sim->stack_count; ++i) {
        const aow_sim_stack_t *st = &sim->stacks[i];
        if (!st->unit_count) continue;
        int d = aow_ai_distance(aow_ai_stack_pos(st), aow_ai_city_pos(city));
        if (d > 6) continue;
        if (aow_ai_hostile(turn->player, st->owner))
            threat += (7-d)*aow_ai_power(sim, st);
        else if (st->owner == city->owner && !d) {
            defense += aow_ai_power(sim, st);
            for (unsigned j = 0; j < st->unit_count; ++j)
                if (sim->units[st->unit_indices[j]].id == turn->player->leader_unit_id)
                    capital = true;
        }
    }
    if (!threat) return 0;
    int heat = threat * (capital ? 2 : 1) - 3*defense - city->wall_hp;
    return heat > 0 ? heat : 1;
}

bool aow_ai_stage(const aow_ai_turn_t *turn, const aow_sim_stack_t *stack,
                  const aow_sim_city_t *city)
{
    if (city->wall_hp <= 0) return false;
    const aow_sim_t *sim = turn->sim;
    int defenders = 0, allies = 0;
    for (size_t i = 0; i < sim->stack_count; ++i) {
        const aow_sim_stack_t *st = &sim->stacks[i];
        if (!st->unit_count || st == stack) continue;
        int d = aow_ai_distance(aow_ai_stack_pos(st), aow_ai_city_pos(city));
        if (d == 1 && st->owner == stack->owner) allies += aow_ai_power(sim, st);
        if (d <= 1 && st->owner == city->owner) defenders += aow_ai_power(sim, st);
    }
    if (!defenders || allies || aow_ai_power(sim, stack) >= defenders + 3*city->wall_hp)
        return false;
    for (unsigned i = 0; i < stack->unit_count; ++i) {
        const aow_sim_unit_t *u = &sim->units[stack->unit_indices[i]];
        if ((u->movement & AOW_MOVE_FLY) || (u->damage_types & AOW_DAMAGE_WALL) ||
            aow_ai_ability(sim,u,"wall crushing") || aow_ai_ability(sim,u,"wall-crushing") ||
            aow_ai_ability(sim,u,"pass wall") || aow_ai_ability(sim,u,"pass-wall") ||
            aow_ai_ability(sim,u,"siege")) return false;
    }
    return true;
}

typedef struct {
    int64_t score;
    aow_sim_cmd_t cmd;
} cast_t;

static void offer(cast_t *best, int64_t score, int id, uint32_t target, bool dispel)
{
    if (score <= best->score) return;
    best->score = score;
    best->cmd = (aow_sim_cmd_t){.kind=AOW_CMD_CAST_STRATEGIC_SPELL,
        .value=id, .target_id=target, .argument=dispel ? 2 : 0};
}

/* Dispel targets are scoped by the enchantment's spell category. */
static void counter_magic(const aow_ai_turn_t *turn, cast_t *best,
                          const aow_spell_def_t *spell, size_t spell_ix)
{
    const aow_sim_t *sim = turn->sim;
    int64_t value = 100LL + spell->upkeep + 5LL*spell->tier + spell->power;
    for (size_t j = 0; spell->category == AOW_SPELL_CITY && j < sim->city_count; ++j) {
        const aow_sim_city_t *c = &sim->cities[j];
        if (!c->razed && aow_sim_city_has_spell(c,spell,spell_ix) && aow_ai_hostile(turn->player,c->owner))
            offer(best, value + c->city_size, spell->id, (uint32_t)j, true);
    }
    for (size_t j = 0; (spell->category == AOW_SPELL_GLOBAL ||
                        spell->category == AOW_SPELL_ENCHANTMENT) && j < sim->player_count; ++j) {
        const aow_sim_player_t *p = &sim->players[j];
        if (p->id >= 0 && aow_sim_player_has_global_spell(p, spell, spell_ix) &&
            aow_ai_hostile(turn->player,p->id))
            offer(best, value, spell->id, (uint32_t)p->id, true);
    }
}

void aow_ai_smart_magic(aow_ai_turn_t *turn)
{
    const aow_sim_t *sim = turn->sim;
    const aow_sim_player_t *p = turn->player;
    int reserve = 5;
    for (size_t i = 0; i < sim->rules->spell_count; ++i) {
        const aow_spell_def_t *d = &sim->rules->spells[i];
        int cost = aow_spell_cast_cost(d);
        if (d->category == AOW_SPELL_COMBAT && aow_ai_known(p,i) &&
            cost > reserve && cost <= p->casting_limit) reserve = cost;
    }
    /* One counter, one domain and one unit preparation at most per turn. */
    bool used[3] = {false};
    size_t heat_count = sim->city_count;
    int *heat = heat_count && heat_count <= SIZE_MAX / sizeof(*heat) ?
                aow_malloc(heat_count * sizeof(*heat)) : NULL;
    for (int pass = 0; pass < 3 && turn->actions; ++pass) {
        cast_t choices[3] = {0};
        int available = (p->mana < p->casting_points ? p->mana : p->casting_points);
        if (available < reserve) break;
        available -= reserve;
        if (heat)
            for (size_t j = 0; j < heat_count; ++j) heat[j] = -1;
        for (size_t i = 0; i < sim->rules->spell_count; ++i) {
            const aow_spell_def_t *d = &sim->rules->spells[i];
            if (!aow_ai_known(p,i)) continue;
            uint64_t bit = UINT64_C(1) << ((uint32_t)d->id % 64u);
            int cost = aow_spell_cast_cost(d);
            if (cost < 0) continue;
            if (!used[0] && aow_spell_dispel_cost(cost,50) <= available)
                counter_magic(turn, &choices[0], d, i);
            if (cost > available) continue;
            if (d->category == AOW_SPELL_GLOBAL || d->category == AOW_SPELL_ENCHANTMENT) {
                if (!aow_sim_spell_is_instant_world(d) && !aow_sim_player_has_global_spell(p, d, i) && d->upkeep <= available-cost)
                    offer(&choices[1], 40LL+d->tier, d->id, (uint32_t)p->id, false);
            } else if (d->category == AOW_SPELL_CITY) {
                bool is_spy = (aow_sim_city_spell_bit(d->description) == AOW_CITY_CITY_SPY);
                for (size_t j = 0; j < sim->city_count; ++j) {
                    const aow_sim_city_t *c = &sim->cities[j];
                    if (((is_spy && c->kind == AOW_STRUCTURE_CITY && !c->razed &&
                          aow_ai_hostile(p, c->owner) &&
                          !((c->named_enchantments | (uint32_t)c->enchantments) & AOW_CITY_ANTI_MAGIC_SHELL)) ||
                         (!is_spy && c->owner == p->id && !c->razed && c->kind == AOW_STRUCTURE_CITY)) &&
                        !aow_sim_city_has_spell(c,d,i)) {
                        int value;
                        if (heat && j < heat_count) {
                            if (heat[j] < 0) heat[j] = aow_ai_heat(turn, c);
                            value = heat[j];
                        } else {
                            value = aow_ai_heat(turn, c);
                        }
                        offer(&choices[1], is_spy ? 35LL + 4LL * c->city_size + value : 30LL+value,
                              d->id, (uint32_t)j, false);
                    }
                }
            } else if (d->category == AOW_SPELL_UNIT) {
                for (size_t j = 0; j < sim->unit_count; ++j) {
                    const aow_sim_unit_t *u = &sim->units[j];
                    if (u->owner != p->id || u->hp <= 0 || (u->enchantments & bit)) continue;
                    int64_t score = 50LL + u->stats.damage + 10*u->is_leader;
                    if (u->hp < u->max_hp) score += 20;
                    offer(&choices[2], score, d->id, u->id, false);
                }
            }
        }
        int best = -1;
        for (int i = 0; i < 3; ++i)
            if (!used[i] && choices[i].score &&
                (best < 0 || choices[i].score > choices[best].score)) best = i;
        if (best < 0 || !aow_ai_issue(turn, choices[best].cmd)) break;
        used[best] = true;
        ++turn->stats->smart_synergy_casts;
    }
    aow_free(heat);
}
