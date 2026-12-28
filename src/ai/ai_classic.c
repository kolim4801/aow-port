/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ai/aow_ai.h"

#include <limits.h>

static int64_t minimum(int64_t a, int64_t b)
{
    return a < b ? a : b;
}

static int64_t positive(int64_t value)
{
    return value > 0 ? value : 0;
}

static bool bit_set(const aow_sim_bitset_t *bits, size_t index)
{
    return bits->bits && index < bits->bit_count &&
           (bits->bits[index / 8] & (1u << (index % 8))) != 0;
}

static aow_hex_t hex(aow_sim_pos_t pos)
{
    return (aow_hex_t){pos.x, pos.y};
}

static aow_sim_pos_t neighbor(aow_sim_pos_t pos, int direction)
{
    aow_hex_t next = aow_hex_neighbor(hex(pos), (aow_hex_direction_t)direction);
    return (aow_sim_pos_t){next.x, next.y, pos.level};
}

bool aow_ai_hostile(const aow_sim_player_t *player, int32_t owner)
{
    return owner != player->id &&
           (owner < 0 || owner >= AOW_MAP_DIPLOMACY_SLOTS ||
            player->diplomacy[owner] == AOW_DIPLOMACY_WAR);
}

int aow_ai_distance(aow_sim_pos_t a, aow_sim_pos_t b)
{
    if (a.level != b.level) return INT_MAX / 4;
    uint64_t distance = aow_hex_distance(hex(a), hex(b));
    return distance < INT_MAX / 4 ? (int)distance : INT_MAX / 4;
}

aow_sim_pos_t aow_ai_stack_pos(const aow_sim_stack_t *stack)
{
    return (aow_sim_pos_t){stack->x, stack->y, stack->level};
}

aow_sim_pos_t aow_ai_city_pos(const aow_sim_city_t *city)
{
    return (aow_sim_pos_t){city->x, city->y, city->level};
}

static int unit_value(const aow_sim_unit_t *unit)
{
    return (int)(1 + minimum(positive(unit->hp), 64) +
                 minimum(positive(unit->stats.attack), 24) +
                 minimum(positive(unit->stats.defense), 24) +
                 2 * minimum(positive(unit->stats.damage), 24));
}

int aow_ai_power(const aow_sim_t *sim, const aow_sim_stack_t *stack)
{
    int power = 0;
    for (size_t i = 0; i < stack->unit_count; ++i) {
        const aow_sim_unit_t *unit = &sim->units[stack->unit_indices[i]];
        if (unit->hp > 0) power += unit_value(unit);
    }
    return power;
}

bool aow_ai_known(const aow_sim_player_t *player, size_t index)
{
    return bit_set(&player->unlocked_spells, index);
}

static unsigned ascii_lower(unsigned ch)
{
    return ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch;
}

static bool contains_name(const char *text, const char *name)
{
    if (!text || !name || !*name) return false;
    for (; *text; ++text) {
        const char *a = text;
        const char *b = name;
        while (*a && *b && ascii_lower((unsigned char)*a) == ascii_lower((unsigned char)*b)) {
            ++a;
            ++b;
        }
        if (!*b) return true;
    }
    return false;
}

bool aow_ai_ability(const aow_sim_t *sim, const aow_sim_unit_t *unit, const char *name)
{
    if (!sim->rules) return false;
    for (size_t i = 0; i < sim->rules->ability_count; ++i) {
        const aow_ability_def_t *ability = &sim->rules->abilities[i];
        if (ability->id < 0 || !contains_name(ability->description, name)) continue;
        size_t id = (size_t)ability->id;
        if (bit_set(&unit->abilities, id) ||
            (id < 64 && (unit->enchantments & (UINT64_C(1) << id)))) return true;
    }
    return false;
}

static const aow_sim_unit_t *unit_by_id(const aow_sim_t *sim, uint32_t id)
{
    for (size_t i = 0; i < sim->unit_count; ++i)
        if (sim->units[i].id == id) return &sim->units[i];
    return NULL;
}

static const aow_sim_stack_t *stack_by_id(const aow_sim_t *sim, uint32_t id)
{
    for (size_t i = 0; i < sim->stack_count; ++i)
        if (sim->stacks[i].id == id) return &sim->stacks[i];
    return NULL;
}

static bool owned_city(const aow_ai_turn_t *turn, const aow_sim_city_t *city)
{
    return city->owner == turn->player->id && !city->razed && city->kind == AOW_STRUCTURE_CITY;
}

static bool unowned(const aow_sim_t *sim, int32_t owner)
{
    return owner < 0 || owner >= AOW_MAP_DIPLOMACY_SLOTS || !aow_ai_player(sim, owner);
}

typedef enum { BUDGET, BUDGET_THEN_POOL, POOL_THEN_BUDGET } expense_mode_t;

static int64_t funds(int64_t daily, int64_t pool, expense_mode_t mode)
{
    return daily + (mode == BUDGET ? 0 : pool);
}

static void spend(int64_t *daily, int64_t *pool, int64_t cost, expense_mode_t mode)
{
    int64_t *first = mode == POOL_THEN_BUDGET ? pool : daily;
    int64_t *second = mode == POOL_THEN_BUDGET ? daily : pool;
    int64_t amount = minimum(*first, cost);
    *first -= amount;
    if (mode != BUDGET) *second -= cost - amount;
}

static void setup_budget(aow_ai_turn_t *turn)
{
    const aow_sim_player_t *player = turn->player;
    aow_ai_budget_t *budget = &turn->budget;
    /* End-round income is already difficulty-adjusted. The initial reserve
     * has no income entry, so use the tier weights on its daily allowance. */
    int64_t gold = player->gold_income;
    int64_t mana = player->mana_income;
    if (turn->sim->turn == (turn->sim->map.day_turn ? turn->sim->map.day_turn : 1) &&
        !gold && !mana) {
        static const int gold_weight[] = {2, 2, 2, 4, 5, 6};
        static const int gold_bonus[] = {0, 0, 0, 0, 50, 100};
        static const int mana_weight[] = {4, 4, 5, 6, 7, 8};
        unsigned tier = player->ai_difficulty <= 5 ? player->ai_difficulty : 5;
        gold = positive(player->gold) / 4 * gold_weight[tier] / 2 + gold_bonus[tier];
        mana = positive(player->mana) / 4 * mana_weight[tier] / 4;
    }
    budget->gold = minimum(positive(player->gold), positive(gold));
    budget->mana = minimum(positive(player->mana), positive(mana));
    budget->gold_pool = positive(player->gold) - budget->gold;
    budget->mana_pool = positive(player->mana) - budget->mana;
}

static int alignment_group(aow_alignment_t alignment)
{
    if (alignment <= AOW_ALIGN_GOOD) return 0;
    if (alignment <= AOW_ALIGN_NEUTRAL) return 1;
    if (alignment <= AOW_ALIGN_PURE_EVIL) return 2;
    return -1;
}

static int64_t army_strength(const aow_sim_t *sim, int32_t owner)
{
    int64_t power = 0;
    for (size_t i = 0; i < sim->stack_count; ++i)
        if (sim->stacks[i].owner == owner) power += aow_ai_power(sim, &sim->stacks[i]);
    return power;
}

static bool ai_wants_war(const aow_ai_turn_t *turn, const aow_sim_player_t *other, int64_t *threat_out)
{
    const aow_sim_t *sim = turn->sim;
    int difference = (int)turn->player->alignment - (int)other->alignment;
    if (difference < 0) difference = -difference;
    if (turn->player->alignment == AOW_ALIGN_NONE || other->alignment == AOW_ALIGN_NONE)
        difference = 2;
    int64_t threat = 0;
    for (size_t j = 0; j < sim->stack_count; ++j) {
        const aow_sim_stack_t *army = &sim->stacks[j];
        if (army->owner != other->id || !army->unit_count) continue;
        for (size_t k = 0; k < sim->city_count; ++k)
            if (owned_city(turn, &sim->cities[k]) &&
                aow_ai_distance(aow_ai_stack_pos(army), aow_ai_city_pos(&sim->cities[k])) <= 3) {
                threat += aow_ai_power(sim, army);
                break;
            }
    }
    if (threat_out) *threat_out = threat;
    if (aow_sim_global_spell_active(sim, "Harmony") && threat < 70)
        return false;
    if (aow_sim_global_spell_active(sim, "Hatred"))
        return difference >= 2 || threat >= 20;
    return difference >= 4 || (difference >= 2 && threat >= 35);
}

static void diplomacy(aow_ai_turn_t *turn)
{
    const aow_sim_t *sim = turn->sim;
    const aow_sim_player_t *player = turn->player;
    if (player->id < 0 || player->id >= AOW_MAP_DIPLOMACY_SLOTS || player->is_independent) return;
    int group = alignment_group(player->alignment);
    int64_t own_power = army_strength(sim, player->id);
    bool truce_accepted[AOW_MAP_DIPLOMACY_SLOTS] = {false};
    bool declined[AOW_MAP_DIPLOMACY_SLOTS] = {false};
    for (size_t i = 0; i < sim->diplo_offer_count && i < AOW_SIM_DIPLO_OFFERS_MAX && turn->actions; ++i) {
        const aow_diplo_offer_t *offer = &sim->diplo_offers[i];
        if (!offer->pending || offer->to_player != player->id) continue;
        const aow_sim_player_t *other = aow_ai_player(sim, offer->from_player);
        bool accept = false;
        if (other && other->alive && other->id >= 0 && other->id < AOW_MAP_DIPLOMACY_SLOTS) {
            int theirs = alignment_group(other->alignment);
            if (offer->kind == AOW_DIPLO_OFFER_PEACE)
                accept = player->diplomacy[other->id] != AOW_DIPLOMACY_ALLIANCE &&
                    (own_power < army_strength(sim, other->id) || !ai_wants_war(turn, other, NULL));
            else if (offer->kind == AOW_DIPLO_OFFER_TRIBUTE_GOLD || offer->kind == AOW_DIPLO_OFFER_TRIBUTE_MANA)
                accept = offer->amount > 0 &&
                    (offer->kind == AOW_DIPLO_OFFER_TRIBUTE_GOLD ?
                     other->gold >= offer->amount && (int64_t)player->gold + offer->amount <= INT32_MAX :
                     other->mana >= offer->amount && (int64_t)player->mana + offer->amount <= INT32_MAX);
            else if (offer->kind == AOW_DIPLO_OFFER_ALLIANCE)
                accept = group >= 0 && group == theirs && player->diplomacy[other->id] == AOW_DIPLOMACY_PEACE;
            else if (offer->kind == AOW_DIPLO_OFFER_DEMAND_GOLD)
                accept = offer->amount > 0 && own_power < army_strength(sim, other->id) &&
                    offer->amount <= player->gold / 2;
            else if (offer->kind == AOW_DIPLO_OFFER_DEMAND_MANA)
                accept = offer->amount > 0 && own_power < army_strength(sim, other->id) &&
                    offer->amount <= player->mana / 2;
            else if (offer->kind == AOW_DIPLO_OFFER_TRADE_CITY ||
                     offer->kind == AOW_DIPLO_OFFER_TRADE_SPELL ||
                     offer->kind == AOW_DIPLO_OFFER_TRADE_ITEM ||
                     offer->kind == AOW_DIPLO_OFFER_SURRENDER)
                accept = true;
            else if (offer->kind == AOW_DIPLO_OFFER_THREATEN)
                accept = offer->amount > 0 && own_power < army_strength(sim, other->id) &&
                    offer->amount <= player->gold / 2;
            else if (offer->kind == AOW_DIPLO_OFFER_DECLARE_WAR_ON) {
                const aow_sim_player_t *third = aow_ai_player(sim, offer->amount);
                accept = third && third->alive && third->id != player->id && third->id != other->id &&
                    player->diplomacy[other->id] == AOW_DIPLOMACY_ALLIANCE;
                if (!accept && third && third->alive && third->id != player->id && third->id != other->id)
                    accept = ai_wants_war(turn, third, NULL) && own_power >= army_strength(sim, third->id);
            } else if (offer->kind == AOW_DIPLO_OFFER_BREAK_ALLIANCE_WITH) {
                const aow_sim_player_t *third = aow_ai_player(sim, offer->amount);
                accept = third && third->alive && third->id != player->id &&
                    player->diplomacy[other->id] != AOW_DIPLOMACY_WAR &&
                    own_power < army_strength(sim, other->id);
            } else if (offer->kind == AOW_DIPLO_OFFER_IMPERSONATE) {
                accept = false;
            }
            if ((offer->kind == AOW_DIPLO_OFFER_TRIBUTE_GOLD ||
                 offer->kind == AOW_DIPLO_OFFER_TRIBUTE_MANA) && ai_wants_war(turn, other, NULL) &&
                !(group >= 0 && group == theirs) &&
                !((offer->kind == AOW_DIPLO_OFFER_TRIBUTE_GOLD || offer->kind == AOW_DIPLO_OFFER_TRIBUTE_MANA) && offer->amount >= 50))
                accept = false;
        }
        if (aow_ai_issue(turn, (aow_sim_cmd_t){.kind = AOW_CMD_DIPLO_RESPOND,
                         .target_id = offer->id, .argument = accept}) &&
            other && other->id >= 0 && other->id < AOW_MAP_DIPLOMACY_SLOTS) {
            if (accept) truce_accepted[other->id] = true;
            else declined[other->id] = true;
        }
    }
    for (size_t i = 0; i < sim->player_count && turn->actions; ++i) {
        const aow_sim_player_t *other = &sim->players[i];
        if (other == player || !other->alive || other->is_independent ||
            other->id < 0 || other->id >= AOW_MAP_DIPLOMACY_SLOTS) continue;
        aow_diplomacy_t state = player->diplomacy[other->id];
        if (state == AOW_DIPLOMACY_ALLIANCE) continue;
        int64_t other_power = army_strength(sim, other->id);
        int64_t threat = 0;
        bool wants_war = ai_wants_war(turn, other, &threat);
        aow_diplomacy_t desired = state;
        if (!truce_accepted[other->id] && player->truce_until_turn[other->id] <= sim->turn && wants_war && own_power >= other_power)
            desired = AOW_DIPLOMACY_WAR;
        else if (state == AOW_DIPLOMACY_WAR && !threat && player->alignment != AOW_ALIGN_NONE && other->alignment != AOW_ALIGN_NONE && (int)player->alignment - (int)other->alignment <= 1 && (int)other->alignment - (int)player->alignment <= 1)
            desired = AOW_DIPLOMACY_PEACE;
        bool declared_war = false;
        if (desired != state && aow_ai_issue(turn, (aow_sim_cmd_t){.kind = AOW_CMD_DIPLO_SET_STATE,
                         .target_id = (uint32_t)other->id, .value = desired})) {
            if (desired == AOW_DIPLOMACY_WAR) declared_war = true;
            state = desired;
        }
        bool pending = false, nearby = threat > 0;
        for (size_t j = 0; j < sim->diplo_offer_count && j < AOW_SIM_DIPLO_OFFERS_MAX; ++j) {
            const aow_diplo_offer_t *offer = &sim->diplo_offers[j];
            if (offer->pending && ((offer->from_player == player->id && offer->to_player == other->id) ||
                (offer->from_player == other->id && offer->to_player == player->id))) pending = true;
        }
        for (size_t j = 0; j < sim->city_count && !nearby; ++j)
            if (owned_city(turn, &sim->cities[j]))
                for (size_t k = 0; k < sim->city_count; ++k)
                    if (sim->cities[k].owner == other->id && !sim->cities[k].razed &&
                        sim->cities[k].kind == AOW_STRUCTURE_CITY &&
                        aow_ai_distance(aow_ai_city_pos(&sim->cities[j]), aow_ai_city_pos(&sim->cities[k])) <= 12) {
                        nearby = true; break;
                    }
        uint32_t offer_slot = sim->turn + (uint32_t)player->id + (uint32_t)other->id;
        if (!declared_war && !pending && !declined[other->id] && nearby && (offer_slot % 4u) == 0u) {
            int theirs = alignment_group(other->alignment);
            aow_diplo_offer_kind_t kind = AOW_DIPLO_OFFER_NONE;
            int amount = 0;
            if (state == AOW_DIPLOMACY_WAR && (threat >= 35 || own_power < other_power)) {
                kind = player->gold >= 50 && threat >= 35 ? AOW_DIPLO_OFFER_TRIBUTE_GOLD : AOW_DIPLO_OFFER_PEACE;
                if (kind == AOW_DIPLO_OFFER_TRIBUTE_GOLD) amount = 50;
            } else if (state == AOW_DIPLOMACY_PEACE && group >= 0 && group == theirs)
                kind = AOW_DIPLO_OFFER_ALLIANCE;
            else if (state == AOW_DIPLOMACY_WAR && (own_power < other_power || !wants_war))
                kind = AOW_DIPLO_OFFER_PEACE;
            if (kind != AOW_DIPLO_OFFER_NONE)
                aow_ai_issue(turn, (aow_sim_cmd_t){.kind = AOW_CMD_DIPLO_OFFER,
                             .target_id = (uint32_t)other->id, .value = kind, .argument = amount});
        }
    }
}

static void research(aow_ai_turn_t *turn)
{
    if (turn->player->researching_spell_id >= 0) return;
    const aow_ruleset_t *rules = turn->sim->rules;
    const aow_spell_def_t *best = NULL;
    int64_t best_score = INT64_MIN;
    for (size_t i = 0; i < rules->spell_count; ++i) {
        const aow_spell_def_t *spell = &rules->spells[i];
        if (spell->id < 0 || aow_ai_known(turn->player, i) ||
            i >= turn->player->unlocked_spells.bit_count) continue;
        int64_t score = 4LL * spell->damage + 2LL * spell->power + 6LL * spell->tier -
                        positive(spell->research_cost) - 2LL * aow_spell_cast_cost(spell);
        if (score > best_score) {
            best = spell;
            best_score = score;
        }
    }
    if (best) aow_ai_issue(turn, (aow_sim_cmd_t){.kind = AOW_CMD_SET_RESEARCH, .value = best->id});
}

static const aow_item_def_t *item_by_id(const aow_ruleset_t *rules, int32_t id)
{
    if (rules && id >= 0)
        for (size_t i = 0; i < rules->item_count; ++i)
            if (rules->items[i].id == id) return &rules->items[i];
    return NULL;
}

static bool item_available(const aow_sim_hero_t *hero, int32_t id)
{
    /* The equip command leaves the backpack entries in place. */
    int copies = 0;
    for (size_t i = 0; i < AOW_SIM_BACKPACK_SLOTS; ++i)
        if (hero->backpack[i] == id) ++copies;
    for (size_t i = 0; i < AOW_SIM_EQUIPMENT_SLOTS; ++i)
        if (hero->equipment[i] == id) --copies;
    return copies > 0;
}

static void equip(aow_ai_turn_t *turn, const aow_sim_unit_t *unit,
                  const aow_sim_hero_t *hero, int role)
{
    static const aow_item_slot_t slots[] = {
        AOW_ITEM_HEAD, AOW_ITEM_BODY, AOW_ITEM_WEAPON, AOW_ITEM_SHIELD, AOW_ITEM_RING, AOW_ITEM_RING
    };
    const aow_ruleset_t *rules = turn->sim->rules;
    for (int pass = 0; pass < AOW_SIM_EQUIPMENT_SLOTS && turn->actions; ++pass) {
        int64_t best_gain = 0;
        int32_t item_id = -1;
        int slot = -1;
        for (int s = 0; s < AOW_SIM_EQUIPMENT_SLOTS; ++s) {
            if (!turn->cfg.smart_ai && hero->equipment[s] >= 0) continue;
            const aow_item_def_t *current = item_by_id(rules, hero->equipment[s]);
            if (hero->equipment[s] >= 0 && !current) continue;
            for (size_t i = 0; i < AOW_SIM_BACKPACK_SLOTS; ++i) {
                int32_t id = hero->backpack[i];
                const aow_item_def_t *item = item_by_id(rules, id);
                if (id < 0 || (item && item->slot != (int32_t)slots[s]) ||
                    (!item && rules && rules->item_count) || !item_available(hero, id)) continue;
                int64_t gain = 1;
                if (turn->cfg.smart_ai && item)
                    gain = aow_ai_item_score(item, role) - (current ? aow_ai_item_score(current, role) : 0);
                if (gain > best_gain) {
                    best_gain = gain;
                    item_id = id;
                    slot = s;
                }
            }
        }
        if (slot < 0 ||
            !aow_ai_issue(turn, (aow_sim_cmd_t){.kind = AOW_CMD_HERO_EQUIP_ITEM,
                          .actor_id = unit->id, .value = item_id, .argument = slot})) break;
    }
}

static void heroes(aow_ai_turn_t *turn)
{
    static const int weight[3][6] = {
        {15, 13, 16, 5, 12, 4}, {8, 10, 7, 20, 13, 5}, {9, 13, 7, 12, 15, 20}
    };
    static const int limit[] = {10, 10, 10, 10, 30, 50};
    aow_unit_stats_t costs = aow_hero_stat_upgrade_costs();
    const int cost[] = {costs.attack, costs.defense, costs.damage, costs.resistance, costs.hp, costs.mp};
    const aow_sim_t *sim = turn->sim;
    for (size_t i = 0; i < sim->unit_count && turn->actions; ++i) {
        const aow_sim_unit_t *unit = &sim->units[i];
        if (unit->owner != turn->player->id || unit->hp <= 0 ||
            unit->hero_index < 0 || (size_t)unit->hero_index >= sim->hero_count) continue;
        const aow_sim_hero_t *hero = &sim->heroes[unit->hero_index];
        int role = turn->cfg.smart_ai ? aow_ai_archetype(unit, hero) : 0;
        while (turn->actions && hero->skill_points > 0) {
            aow_unit_stats_t st = unit->stats;
            const int value[] = {st.attack, st.defense, st.damage, st.resistance, st.hp, st.mp};
            int best = -1;
            int64_t best_score = INT64_MIN;
            for (int j = 0; j < 6; ++j) {
                if (value[j] >= limit[j] || hero->skill_points < cost[j]) continue;
                int64_t score = (turn->cfg.smart_ai ? weight[role][j] : 10) *
                                (100 - 100 * positive(value[j]) / limit[j]) / (cost[j] + 1);
                if (score > best_score) {
                    best = j;
                    best_score = score;
                }
            }
            if (best < 0 ||
                !aow_ai_issue(turn, (aow_sim_cmd_t){.kind = AOW_CMD_HERO_UPGRADE_STAT,
                              .actor_id = unit->id, .value = best})) break;
        }
        equip(turn, unit, hero, role);
        if (turn->actions && sim->rules && sim->rules->items) {
            for (int bk = 0; bk < AOW_SIM_BACKPACK_SLOTS && turn->actions; ++bk) {
                int32_t iid = hero->backpack[bk];
                if (iid < 0) continue;
                const aow_item_def_t *idef = aow_ruleset_find_item(sim->rules, iid);
                if (!idef) continue;
                if (idef->slot == AOW_ITEM_SCROLL ||
                    (idef->slot == AOW_ITEM_USABLE && unit->hp * 3 <= unit->max_hp * 2))
                    (void)aow_ai_issue(turn, (aow_sim_cmd_t){.kind = AOW_CMD_HERO_USE_ITEM,
                        .actor_id = unit->id, .value = iid, .argument = bk});
            }
        }
        if (turn->actions && turn->cfg.smart_ai && hero->skill_points >= 10 && hero->sphere_count < 3) {
            for (int32_t sp = 0; sp < 7; ++sp) {
                bool dup = false;
                for (uint8_t k = 0; k < hero->sphere_count; ++k)
                    if (hero->spell_spheres[k] == (uint8_t)sp) { dup = true; break; }
                if (!dup) {
                    (void)aow_ai_issue(turn, (aow_sim_cmd_t){.kind = AOW_CMD_HERO_BUY_ABILITY,
                        .actor_id = unit->id, .value = sp, .argument = 1});
                    break;
                }
            }
        }
    }
}

static int64_t city_threat(const aow_ai_turn_t *turn, const aow_sim_city_t *city, int radius)
{
    int64_t threat = 0;
    for (size_t i = 0; i < turn->sim->stack_count; ++i) {
        const aow_sim_stack_t *stack = &turn->sim->stacks[i];
        if (stack->unit_count && aow_ai_hostile(turn->player, stack->owner) &&
            aow_ai_distance(aow_ai_stack_pos(stack), aow_ai_city_pos(city)) <= radius)
            threat += aow_ai_power(turn->sim, stack);
    }
    return threat;
}

static int64_t unit_cost(const aow_unit_def_t *unit)
{
    return unit->gold_cost > 0 ? unit->gold_cost : 60;
}

static void cities(aow_ai_turn_t *turn)
{
    static const int32_t upgrade_costs[] = {40, 80, 140, 220};
    const aow_sim_t *sim = turn->sim;
    aow_ai_budget_t *budget = &turn->budget;
    for (size_t i = 0; i < sim->city_count && turn->actions; ++i) {
        const aow_sim_city_t *city = &sim->cities[i];
        if (!owned_city(turn, city) || city->migration_turns > 0) continue;
        int heat = turn->cfg.smart_ai ? aow_ai_heat(turn, city) : 0;
        bool defense = heat > 0 || city_threat(turn, city, 3) > 0;
        bool fortify = defense && city->walls < AOW_WALL_STONE;
        bool expand = !defense && city->city_size >= 0 && city->city_size < 3 &&
                      turn->cfg.smart_ai;
        expense_mode_t mode = defense ? POOL_THEN_BUDGET : BUDGET;
        bool upgraded = false;
        if (fortify || expand) {
            int cost = aow_city_upgrade_cost((uint8_t)(fortify ? (int)city->walls : city->city_size),
                           fortify ? AOW_CITY_FORTIFY : AOW_CITY_UPGRADE, fortify ? NULL : upgrade_costs);
            bool surplus = budget->gold + budget->gold_pool >= 2LL * cost;
            expense_mode_t payment = expand && surplus ? BUDGET_THEN_POOL : mode;
            if ((fortify || surplus || city_threat(turn, city, 9) > 0) &&
                cost >= 0 && cost <= funds(budget->gold, budget->gold_pool, payment) &&
                aow_ai_issue(turn, (aow_sim_cmd_t){.kind = AOW_CMD_CITY_UPGRADE,
                             .actor_id = (uint32_t)i, .argument = fortify ? 1 : 0})) {
                spend(&budget->gold, &budget->gold_pool, cost, payment);
                upgraded = true;
            }
        }
        if (!sim->rules || !turn->actions || (upgraded && !fortify) ||
            (city->action == AOW_CITY_PRODUCE && city->production_cost_remaining > 0 &&
             !(turn->cfg.smart_ai && defense))) continue;

        mode = defense ? POOL_THEN_BUDGET : BUDGET_THEN_POOL;
        const aow_unit_def_t *best = NULL;
        int64_t best_score = INT64_MIN;
        for (size_t j = 0; j < sim->rules->unit_count; ++j) {
            const aow_unit_def_t *unit = &sim->rules->units[j];
            if ((unit->race_id >= 0 && unit->race_id != city->race_id) ||
                unit->tier > city->city_size + 1 ||
                unit_cost(unit) > funds(budget->gold, budget->gold_pool, mode) ||
                positive(unit->mana_cost) > funds(budget->mana, budget->mana_pool, mode)) continue;
            aow_unit_stats_t st = unit->stats;
            int64_t score = defense ? 8LL*st.defense + 3LL*st.hp + 2LL*st.resistance - unit_cost(unit)
                                    : 6LL*st.attack + 9LL*st.damage + st.mp + 2LL*st.hp - unit_cost(unit)/4;
            if (score > best_score) {
                best = unit;
                best_score = score;
            }
        }
        if (upgraded && fortify && turn->cfg.smart_ai) ++turn->stats->smart_garrison_shifts;
        if (!best || (city->action == AOW_CITY_PRODUCE && city->production_cost_remaining > 0 &&
                      city->production_unit_id == best->resource.id)) {
            if (!upgraded && city->action == AOW_CITY_NONE && turn->actions) {
                if (turn->player->gold < 100)
                    (void)aow_ai_issue(turn, (aow_sim_cmd_t){.kind = AOW_CMD_CITY_SET_ACTION,
                        .actor_id = (uint32_t)i, .value = AOW_CITY_TRADE});
                else if (turn->player->researching_spell_id >= 0 && !defense)
                    (void)aow_ai_issue(turn, (aow_sim_cmd_t){.kind = AOW_CMD_CITY_SET_ACTION,
                        .actor_id = (uint32_t)i, .value = AOW_CITY_RESEARCH});
            }
            continue;
        }
        if (aow_ai_issue(turn, (aow_sim_cmd_t){.kind = AOW_CMD_CITY_SET_PRODUCTION,
                         .actor_id = (uint32_t)i, .value = best->resource.id})) {
            spend(&budget->gold, &budget->gold_pool, unit_cost(best), mode);
            spend(&budget->mana, &budget->mana_pool, positive(best->mana_cost), mode);
            if (defense && turn->cfg.smart_ai && !upgraded) ++turn->stats->smart_garrison_shifts;
        }
    }
}

static bool valid_position(const aow_sim_t *sim, aow_sim_pos_t pos)
{
    return pos.level >= 0 && pos.level < sim->map.level_count &&
           pos.level < AOW_MAP_MAX_LEVELS && sim->map.levels[pos.level].hexes &&
           pos.x >= 0 && pos.x < sim->map.levels[pos.level].width &&
           pos.y >= 0 && pos.y < sim->map.levels[pos.level].height;
}

static void classic_magic(aow_ai_turn_t *turn)
{
    const aow_sim_t *sim = turn->sim;
    const aow_sim_player_t *player = turn->player;
    aow_ai_budget_t *budget = &turn->budget;
    const aow_spell_def_t *best = NULL;
    int64_t best_score = 0;
    uint32_t target = (uint32_t)player->id;
    aow_sim_pos_t destination = {-1, -1, -1};
    uint32_t best_target = target;
    aow_sim_pos_t best_destination = destination;
    for (size_t i = 0; i < sim->rules->spell_count; ++i) {
        const aow_spell_def_t *spell = &sim->rules->spells[i];
        if (!aow_ai_known(player, i)) continue;
        int cost = aow_spell_cast_cost(spell);
        if (cost > player->casting_points ||
            cost > funds(budget->mana, budget->mana_pool, BUDGET_THEN_POOL)) continue;
        uint64_t bit = UINT64_C(1) << ((uint32_t)spell->id % 64);
        int64_t benefit = 0;
        target = (uint32_t)player->id;
        destination = (aow_sim_pos_t){-1, -1, -1};
        switch (spell->category) {
        case AOW_SPELL_GLOBAL:
        case AOW_SPELL_ENCHANTMENT:
            if (!aow_sim_spell_is_instant_world(spell) && !aow_sim_player_has_global_spell(player, spell, i)) benefit = 40LL + spell->tier;
            break;
        case AOW_SPELL_CITY:
            for (size_t j = 0; j < sim->city_count; ++j)
                if (owned_city(turn, &sim->cities[j]) && !aow_sim_city_has_spell(&sim->cities[j], spell, i) &&
                    25LL + sim->cities[j].city_size > benefit) {
                    target = (uint32_t)j;
                    benefit = 25LL + sim->cities[j].city_size;
                }
            break;
        case AOW_SPELL_UNIT:
            for (size_t j = 0; j < sim->unit_count; ++j) {
                const aow_sim_unit_t *unit = &sim->units[j];
                if (unit->owner != player->id || unit->hp <= 0 || (unit->enchantments & bit)) continue;
                int64_t score = 20 + 4 * minimum(5, positive((int64_t)unit->max_hp - unit->hp));
                if (score > benefit) {
                    target = unit->id;
                    benefit = score;
                }
            }
            break;
        case AOW_SPELL_SUMMON:
            for (size_t j = 0; j < sim->city_count; ++j)
                if (owned_city(turn, &sim->cities[j]) &&
                    valid_position(sim, aow_ai_city_pos(&sim->cities[j]))) {
                    destination = aow_ai_city_pos(&sim->cities[j]);
                    benefit = 32;
                    break;
                }
            break;
        default:
            break;
        }
        int64_t score = benefit - cost / 2 - positive(spell->upkeep);
        if (score > best_score) {
            best_score = score;
            best = spell;
            best_target = target;
            best_destination = destination;
        }
    }
    if (best && aow_ai_issue(turn, (aow_sim_cmd_t){.kind = AOW_CMD_CAST_STRATEGIC_SPELL,
                            .value = best->id, .target_id = best_target, .destination = best_destination}))
        spend(&budget->mana, &budget->mana_pool, aow_spell_cast_cost(best), BUDGET_THEN_POOL);
}

typedef enum { MAIN_PASSIVE, MAIN_FORTIFY, MAIN_SUICIDAL, MAIN_TRANSPORT } main_ag_t;
typedef enum {
    AG_EXPLORE, AG_EXPAND, AG_ATTACK_WEAK, AG_ATTACK_CITY, AG_DEFEND_CITY,
    AG_GUARD_HOME, AG_RETREAT_HEAL, AG_REGROUP, AG_GARRISON, AG_EXPLORE_SITE,
    AG_HUNT_LEADER, AG_IDLE
} behavior_ag_t;
typedef enum {
    IND_GUARD, IND_GUARD_AREA, IND_PATROL, IND_RAID, IND_REFUGE, IND_SCOUT
} independent_ag_t;

typedef struct {
    behavior_ag_t behavior;
    independent_ag_t independent;
    bool started, done, shifted, staged;
    aow_sim_pos_t previous;
    unsigned steps;
} army_plan_t;

typedef struct { aow_sim_pos_t pos; int64_t score; } army_goal_t;

static bool same_pos(aow_sim_pos_t a, aow_sim_pos_t b)
{
    return a.x == b.x && a.y == b.y && a.level == b.level;
}

static aow_turn_progress_t stack_progress(const aow_sim_t *sim, const aow_sim_stack_t *stack)
{
    int mp = INT_MAX;
    for (unsigned i = 0; i < stack->unit_count; ++i) {
        const aow_sim_unit_t *u = &sim->units[stack->unit_indices[i]];
        if (u->hp > 0 && u->mp < mp) mp = u->mp;
    }
    return (aow_turn_progress_t){stack->x, stack->y, stack->level,
                                mp == INT_MAX ? 0 : mp, stack->id, 0};
}

static const aow_sim_city_t *city_at_pos(const aow_sim_t *sim, aow_sim_pos_t pos)
{
    for (size_t i = 0; i < sim->city_count; ++i) {
        const aow_sim_city_t *c = &sim->cities[i];
        if (c->kind == AOW_STRUCTURE_CITY && !c->razed && same_pos(pos, aow_ai_city_pos(c)))
            return c;
    }
    return NULL;
}

static bool foreign_stack_at(const aow_ai_turn_t *turn, aow_sim_pos_t pos, bool allow_enemy)
{
    for (size_t i = 0; i < turn->sim->stack_count; ++i) {
        const aow_sim_stack_t *s = &turn->sim->stacks[i];
        if (s->unit_count && s->owner != turn->player->id && same_pos(aow_ai_stack_pos(s), pos) &&
            (!allow_enemy || !aow_ai_hostile(turn->player, s->owner))) return true;
    }
    return false;
}

static bool exploration_site(const aow_sim_city_t *c)
{
    return !c->explored && (c->kind == AOW_STRUCTURE_EXPLORATION ||
           c->kind == AOW_STRUCTURE_ITEM_SITE || c->kind == AOW_STRUCTURE_DUNGEON ||
           c->kind == AOW_STRUCTURE_ITEM);
}

static main_ag_t main_group(const aow_sim_t *sim, const aow_sim_stack_t *stack, bool home)
{
    bool wounded = false;
    bool transport = stack->transporter_id != AOW_SIM_NO_ID;
    bool leader = false;
    for (unsigned i = 0; i < stack->unit_count; ++i) {
        const aow_sim_unit_t *u = &sim->units[stack->unit_indices[i]];
        if (u->hp <= 0) continue;
        wounded |= 2LL * u->hp < u->max_hp;
        transport |= u->transport_capacity > 0;
        leader |= u->is_leader;
    }
    if (wounded || (leader && home && stack->unit_count == 1)) return MAIN_FORTIFY;
    if (transport) return MAIN_TRANSPORT;
    return home ? MAIN_PASSIVE : MAIN_SUICIDAL;
}

static void offer_goal(army_goal_t *best, aow_sim_pos_t pos, int64_t score)
{
    if (score > best->score) *best = (army_goal_t){pos, score};
}

static int goal_distance(aow_sim_pos_t a, aow_sim_pos_t b)
{
    return a.level == b.level ? aow_ai_distance(a, b) :
           12 + aow_ai_distance(a, (aow_sim_pos_t){b.x, b.y, a.level});
}

static void explore(const aow_ai_turn_t *turn, const aow_sim_stack_t *stack,
                    const army_plan_t *plan, army_goal_t *best, int base)
{
    const aow_sim_t *sim = turn->sim;
    aow_sim_pos_t from = aow_ai_stack_pos(stack);
    const aow_map_level_t *level = &sim->map.levels[from.level];
    size_t offset = 0;
    for (int z = 0; z < from.level; ++z)
        offset += (size_t)sim->map.levels[z].width * sim->map.levels[z].height;
    for (int dir = 0; dir < 6; ++dir) {
        aow_sim_pos_t pos = neighbor(from, dir);
        if (same_pos(pos, plan->previous) || foreign_stack_at(turn, pos, false) ||
            aow_sim_stack_move_cost(sim, stack, from, pos) == AOW_MOVE_IMPASSABLE) continue;
        int score = base;
        for (int depth = 0; depth < 3 && valid_position(sim, pos); ++depth) {
            size_t index = offset + (size_t)pos.y * level->width + (size_t)pos.x;
            if (bit_set(&turn->player->shroud, index)) score += 12;
            pos = neighbor(pos, dir);
        }
        offer_goal(best, neighbor(from, dir), score);
    }
}

static army_goal_t army_goal(const aow_ai_turn_t *turn, const aow_sim_stack_t *stack,
                             const army_plan_t *plan, bool *shift)
{
    /* Normal preferences in tenths: exploration, expansion, armies, cities, defense. */
    enum { EXPLORE_WEIGHT = 15, EXPAND_WEIGHT = 9, ARMY_WEIGHT = 7,
           CITY_WEIGHT = 13, DEFENSE_WEIGHT = 20 };
    const aow_sim_t *sim = turn->sim;
    aow_sim_pos_t from = aow_ai_stack_pos(stack);
    army_goal_t best = {from, 0};
    const aow_sim_city_t *home = NULL, *hot = NULL;
    int home_dist = INT_MAX, heat = 0, danger = INT_MAX;
    bool independent = turn->player->is_independent;
    for (size_t i = 0; i < sim->city_count; ++i) {
        const aow_sim_city_t *c = &sim->cities[i];
        if (!owned_city(turn, c)) continue;
        int dist = goal_distance(from, aow_ai_city_pos(c));
        if (city_threat(turn, c, 3) > 0)
            offer_goal(&best, aow_ai_city_pos(c), 300 - 4LL * dist);
        if (dist < home_dist) {
            home_dist = dist;
            home = c;
        }
        if (turn->cfg.smart_ai && !independent) {
            int value = aow_ai_heat(turn, c);
            if (value > heat) {
                heat = value;
                hot = c;
            }
        }
    }

    main_ag_t main = main_group(sim, stack, home != NULL);
    behavior_ag_t mode = plan->behavior;
    if (main == MAIN_FORTIFY && home) mode = AG_RETREAT_HEAL;
    if (main == MAIN_TRANSPORT && mode == AG_IDLE) mode = AG_EXPLORE;
    if (independent) {
        static const behavior_ag_t modes[] = {
            AG_IDLE, AG_DEFEND_CITY, AG_EXPLORE, AG_ATTACK_WEAK, AG_RETREAT_HEAL, AG_EXPLORE_SITE
        };
        mode = modes[plan->independent];
    }
    if (mode == AG_IDLE) return best;

    int power = aow_ai_power(sim, stack);
    for (size_t i = 0; i < sim->stack_count; ++i) {
        const aow_sim_stack_t *s = &sim->stacks[i];
        if (s == stack || !s->unit_count) continue;
        aow_sim_pos_t pos = aow_ai_stack_pos(s);
        int dist = goal_distance(from, pos);
        if (s->owner == stack->owner) {
            if (mode == AG_REGROUP && dist)
                offer_goal(&best, pos, DEFENSE_WEIGHT * 6 - 4LL * dist);
            continue;
        }
        if (!aow_ai_hostile(turn->player, s->owner)) continue;
        if (pos.level == from.level && dist < danger) danger = dist;
        if (mode == AG_RETREAT_HEAL || mode == AG_GUARD_HOME || mode == AG_GARRISON) continue;
        int enemy = aow_ai_power(sim, s);
        if (!enemy || (enemy > 2 * power && main != MAIN_SUICIDAL)) continue;
        int bonus = 0;
        if (mode == AG_HUNT_LEADER) {
            const aow_sim_player_t *opponent = aow_ai_player(sim, s->owner);
            for (unsigned j = 0; opponent && j < s->unit_count; ++j)
                if (sim->units[s->unit_indices[j]].id == opponent->leader_unit_id) bonus = 180;
        }
        if (mode == AG_ATTACK_WEAK) bonus += 65;
        if (independent && plan->independent == IND_GUARD_AREA) {
            if (dist <= 6) offer_goal(&best, pos, 2 * 100 - 5LL * dist + bonus);
        } else {
            offer_goal(&best, pos, ARMY_WEIGHT * 9 - 5LL * dist + bonus +
                       minimum(40, positive(power - enemy) / 3));
        }
    }

    if (hot && heat >= 20 && main != MAIN_FORTIFY &&
        (same_pos(from, aow_ai_city_pos(hot)) ||
         (danger > 2 && goal_distance(from, aow_ai_city_pos(hot)) <= 12))) {
        *shift = !same_pos(from, aow_ai_city_pos(hot));
        return (army_goal_t){aow_ai_city_pos(hot), 1};
    }
    if (home && (mode == AG_RETREAT_HEAL || mode == AG_GUARD_HOME ||
                 mode == AG_GARRISON || mode == AG_DEFEND_CITY)) {
        int base = mode == AG_DEFEND_CITY ? 8 : 13;
        offer_goal(&best, aow_ai_city_pos(home), DEFENSE_WEIGHT * base - 4LL * home_dist);
    }
    if (mode == AG_RETREAT_HEAL || mode == AG_GUARD_HOME || mode == AG_GARRISON) return best;

    for (size_t i = 0; i < sim->city_count; ++i) {
        const aow_sim_city_t *c = &sim->cities[i];
        aow_sim_pos_t pos = aow_ai_city_pos(c);
        if (c->razed || same_pos(from, pos) || !valid_position(sim, pos)) continue;
        int dist = goal_distance(from, pos);
        bool vacant = unowned(sim, c->owner);
        const aow_sim_player_t *owner = aow_ai_player(sim, c->owner);
        if (owner && owner->is_independent && owner->id != stack->owner) vacant = true;
        bool hostile = aow_ai_hostile(turn->player, c->owner);
        bool site = exploration_site(c);
        bool logistics = (c->kind == AOW_STRUCTURE_PRODUCTION && vacant) ||
                         (site && (vacant || c->owner == stack->owner || hostile));
        int base = 0, bonus = 0;
        if (c->kind == AOW_STRUCTURE_CITY && (vacant || hostile)) {
            base = vacant ? EXPAND_WEIGHT * 11 : CITY_WEIGHT * 7;
            bonus = (vacant && mode == AG_EXPAND) || (!vacant && mode == AG_ATTACK_CITY) ? 70 : 0;
        } else if (logistics || (c->kind == AOW_STRUCTURE_PRODUCTION && hostile)) {
            base = site ? EXPLORE_WEIGHT * 4 : EXPAND_WEIGHT * 8;
            if (site && mode == AG_EXPLORE_SITE) bonus = 75;
            if (turn->cfg.smart_ai && logistics && dist <= 6) bonus += 155;
        }
        if (!base) continue;
        if (independent && plan->independent == IND_GUARD_AREA) {
            if (dist <= 6) offer_goal(&best, pos, 100 - 5LL * dist + bonus);
        } else {
            offer_goal(&best, pos, base - 4LL * dist + bonus);
        }
    }
    if (mode != AG_DEFEND_CITY)
        explore(turn, stack, plan, &best, mode == AG_EXPLORE ? EXPLORE_WEIGHT * 5 : 6);
    return best;
}

/* ENTER_CAVE resolves the first portal at the origin and uses its outbound link. */
static bool portal_exit(const aow_sim_t *sim, aow_sim_pos_t from, aow_sim_pos_t *to)
{
    for (size_t i = 0; i < sim->city_count; ++i) {
        const aow_sim_city_t *c = &sim->cities[i];
        if ((c->kind != AOW_STRUCTURE_CAVE && c->kind != AOW_STRUCTURE_TELEPORT) ||
            !same_pos(from, aow_ai_city_pos(c))) continue;
        *to = c->has_link ? (aow_sim_pos_t){c->dst_x, c->dst_y, c->dst_level} :
                            (aow_sim_pos_t){from.x, from.y, from.level == 0 ? 1 : from.level - 1};
        return valid_position(sim, *to) && !same_pos(from, *to);
    }
    return false;
}

static bool level_has_portal(const aow_sim_t *sim, int level)
{
    for (size_t i = 0; i < sim->city_count; ++i) {
        const aow_sim_city_t *c = &sim->cities[i];
        if (c->level == level &&
            (c->kind == AOW_STRUCTURE_CAVE || c->kind == AOW_STRUCTURE_TELEPORT)) return true;
    }
    return false;
}

/* Reject unreachable terrain before A* explores the entire connected area.
 * A portal can bypass the terrain cost of the destination. */
static bool can_enter_goal(const aow_sim_t *sim, const aow_sim_stack_t *stack,
                           aow_sim_pos_t goal)
{
    for (int dir = 0; dir < 6; ++dir)
        if (aow_sim_stack_move_cost(sim, stack, neighbor(goal, dir), goal) != AOW_MOVE_IMPASSABLE)
            return true;
    for (size_t i = 0; i < sim->city_count; ++i) {
        const aow_sim_city_t *c = &sim->cities[i];
        if (c->kind != AOW_STRUCTURE_CAVE && c->kind != AOW_STRUCTURE_TELEPORT) continue;
        if ((c->x == goal.x && c->y == goal.y) ||
            (c->has_link && same_pos(goal, (aow_sim_pos_t){c->dst_x, c->dst_y, c->dst_level})))
            return true;
    }
    return false;
}

static bool needs_staging(const aow_ai_turn_t *turn, const aow_sim_stack_t *stack,
                          const aow_sim_city_t *city)
{
    return turn->cfg.smart_ai && city && city->wall_hp > 0 &&
           aow_ai_hostile(turn->player, city->owner) && aow_ai_stage(turn, stack, city);
}

static bool step_allowed(const aow_ai_turn_t *turn, const aow_sim_stack_t *stack,
                         aow_sim_pos_t to, int mp, bool cave)
{
    const aow_sim_t *sim = turn->sim;
    if (same_pos(aow_ai_stack_pos(stack), to) || !valid_position(sim, to) ||
        foreign_stack_at(turn, to, !cave)) return false;
    const aow_sim_city_t *city = city_at_pos(sim, to);
    if (city && city->owner != stack->owner && !unowned(sim, city->owner) &&
        !aow_ai_hostile(turn->player, city->owner)) return false;
    if (needs_staging(turn, stack, city)) return false;
    return !cave || mp >= 2;
}

static aow_gate_result_t move_step(aow_ai_turn_t *turn, const aow_sim_stack_t *stack,
                                  aow_sim_pos_t to, bool cave, bool replanned)
{
    uint32_t stack_id = stack->id;
    aow_turn_progress_t before = stack_progress(turn->sim, stack);
    bool legal = step_allowed(turn, stack, to, before.movement, cave);
    if (legal) {
        aow_ai_issue(turn, (aow_sim_cmd_t){.kind = cave ? AOW_CMD_ENTER_CAVE : AOW_CMD_MOVE_STACK,
                     .actor_id = stack_id, .destination = to});
        stack = stack_by_id(turn->sim, stack_id);
    }
    if (!stack || !stack->unit_count) return AOW_GATE_DONE;
    aow_turn_progress_t after = stack_progress(turn->sim, stack);
    aow_gate_result_t result = aow_sim_gate_step_guard(turn->sim, before, after, legal, replanned);
    if (result == AOW_GATE_CONTINUE && (!legal ||
        (before.x == after.x && before.y == after.y && before.level == after.level &&
         before.movement == after.movement)))
        return !legal || replanned ? AOW_GATE_DONE : AOW_GATE_REPLAN;
    return result;
}

static void hold_stack(aow_ai_turn_t *turn, const aow_sim_stack_t *stack, army_plan_t *plan,
                       bool staging, bool blocked)
{
    plan->done = true;
    if (blocked) ++turn->stats->blocked_gate_recoveries;
    if (stack->unit_count && aow_ai_issue(turn, (aow_sim_cmd_t){
        .kind = AOW_CMD_GUARD, .actor_id = stack->id}) && staging && !plan->staged) {
        plan->staged = true;
        ++turn->stats->smart_siege_waits;
    }
}

static void army_step(aow_ai_turn_t *turn, const aow_sim_stack_t *stack, army_plan_t *plan)
{
    const aow_sim_t *sim = turn->sim;
    uint32_t stack_id = stack->id;
    aow_sim_pos_t from = aow_ai_stack_pos(stack);
    bool shift = false;
    aow_sim_pos_t goal = army_goal(turn, stack, plan, &shift).pos;
    if (same_pos(from, goal)) {
        hold_stack(turn, stack, plan, false, false);
        return;
    }
    bool staging = needs_staging(turn, stack, city_at_pos(sim, goal));
    aow_sim_pos_t dest = goal, exit;
    bool cave = false;
    if (from.level != goal.level && !level_has_portal(sim, from.level)) {
        hold_stack(turn, stack, plan, staging, !staging);
        return;
    }
    if (staging) {
        if (aow_ai_distance(from, goal) == 1) {
            hold_stack(turn, stack, plan, true, false);
            return;
        }
        int best = INT_MAX;
        for (int dir = 0; dir < 6; ++dir) {
            aow_sim_pos_t pos = neighbor(goal, dir);
            int dist = goal_distance(from, pos);
            if (dist >= best || !valid_position(sim, pos) || foreign_stack_at(turn, pos, false) ||
                !can_enter_goal(sim, stack, pos)) continue;
            best = dist;
            dest = pos;
        }
        if (best == INT_MAX) {
            hold_stack(turn, stack, plan, true, false);
            return;
        }
    } else if (from.level != goal.level && portal_exit(sim, from, &exit) &&
               exit.level == goal.level) {
        dest = exit;
        cave = true;
    }
    aow_gate_result_t result = move_step(turn, stack, dest, cave, false);
    stack = stack_by_id(sim, stack_id);
    if (!stack || !stack->unit_count) {
        plan->done = true;
        return;
    }
    if (result == AOW_GATE_REPLAN && turn->actions > 0 && stack->unit_count) {
        int best = INT_MAX;
        int mp = stack_progress(sim, stack).movement;
        aow_sim_pos_t alternate = from;
        for (int dir = 0; dir < 6; ++dir) {
            aow_sim_pos_t pos = neighbor(from, dir);
            int dist = goal_distance(pos, goal);
            if (same_pos(pos, dest) || same_pos(pos, plan->previous) || dist >= best ||
                !step_allowed(turn, stack, pos, mp, false)) continue;
            int cost = aow_sim_stack_move_cost(sim, stack, from, pos);
            if (cost != AOW_MOVE_IMPASSABLE && cost <= mp) {
                best = dist;
                alternate = pos;
            }
        }
        if (best != INT_MAX) {
            dest = alternate;
            result = move_step(turn, stack, dest, false, true);
        }
        stack = stack_by_id(sim, stack_id);
        if (!stack || !stack->unit_count) {
            plan->done = true;
            return;
        }
    }
    if (result != AOW_GATE_CONTINUE) {
        hold_stack(turn, stack, plan, staging, !staging);
        return;
    }
    plan->previous = from;
    if (shift && !plan->shifted) {
        plan->shifted = true;
        ++turn->stats->smart_garrison_shifts;
    }
    if (staging && !plan->staged) {
        plan->staged = true;
        ++turn->stats->smart_siege_waits;
    }
    aow_sim_pos_t now = aow_ai_stack_pos(stack);
    ++plan->steps;
    if (staging && aow_ai_distance(now, goal) == 1)
        hold_stack(turn, stack, plan, true, false);
    else if (same_pos(now, dest) || stack_progress(sim, stack).movement <= 1 || plan->steps >= 2)
        plan->done = true;
}

bool aow_ai_strategy(aow_ai_turn_t *turn)
{
    if (turn->sim->rules) {
        diplomacy(turn);
        setup_budget(turn);
        research(turn);
        heroes(turn);
        cities(turn);
        if (turn->cfg.smart_ai) aow_ai_smart_magic(turn);
        else classic_magic(turn);
    } else {
        diplomacy(turn);
        setup_budget(turn);
    }

    static const behavior_ag_t table[10] = {
        AG_EXPAND, AG_ATTACK_WEAK, AG_ATTACK_CITY, AG_EXPLORE, AG_DEFEND_CITY,
        AG_EXPAND, AG_ATTACK_CITY, AG_REGROUP, AG_EXPLORE_SITE, AG_HUNT_LEADER
    };
    aow_sim_t *sim = turn->sim;
    size_t count = sim->stack_count;
    if (!count || turn->actions <= 0 || count > SIZE_MAX / sizeof(army_plan_t)) return true;
    army_plan_t *plans = aow_malloc(count * sizeof(*plans));
    if (!plans) return true;
    for (size_t i = 0; i < count; ++i) plans[i] = (army_plan_t){0};

    bool active;
    do {
        active = false;
        for (size_t i = 0; i < count && i < sim->stack_count &&
             turn->actions > 0 && !sim->game_over; ++i) {
            const aow_sim_stack_t *stack = &sim->stacks[i];
            army_plan_t *plan = &plans[i];
            if (plan->done || stack->owner != turn->player->id || !stack->unit_count ||
                !valid_position(sim, aow_ai_stack_pos(stack))) continue;
            if (stack_progress(sim, stack).movement <= 0) continue;
            if (!plan->started) {
                if (turn->player->is_independent)
                    plan->independent = (independent_ag_t)aow_rng_next_range_u32(&sim->rng, 0, 6);
                else
                    plan->behavior = table[aow_rng_next_range_u32(&sim->rng, 0, 10)];
                plan->previous = (aow_sim_pos_t){-1, -1, -1};
                plan->started = true;
            }
            army_step(turn, stack, plan);
            active |= !plan->done;
        }
    } while (active && turn->actions > 0 && !sim->game_over);
    aow_free(plans);
    return true;
}

typedef enum {
    BATTLE_ALL_OUT, BATTLE_SKIRMISH, BATTLE_DEFEND_WALLS, BATTLE_HOLD,
    BATTLE_PROTECT_LEADER, BATTLE_RETREAT
} battle_posture_t;

typedef enum {
    TACT_MOVE, TACT_TOUCH, TACT_MELEE, TACT_RANGED, TACT_FAKE,
    TACT_MOVE_RANGED, TACT_WALL_TOUCH, TACT_WALL_RANGED
} tactical_move_t;

enum { TACT_TEAM_MAX = (AOW_SIM_REINFORCEMENTS_MAX + 1) * AOW_SIM_STACK_MAX };
enum { TACT_DISABLED = AOW_TC_ST_FROZEN | AOW_TC_ST_PARALYZED | AOW_TC_ST_PETRIFIED |
                       AOW_TC_ST_WEBBED | AOW_TC_ST_PANICKED };

typedef struct {
    const aow_sim_unit_t *unit;
    aow_sim_pos_t pos;
} tactical_unit_t;

typedef struct {
    tactical_unit_t units[TACT_TEAM_MAX];
    size_t count;
} tactical_team_t;

static void tactical_team(const aow_sim_t *sim, unsigned side, tactical_team_t *team)
{
    const aow_tactical_battle_t *battle = &sim->battle;
    const aow_tactical_stack_t *main = side ? &battle->defender : &battle->attacker;
    const aow_tactical_stack_t *reinforcements = side ? battle->defender_reinforcements :
                                                            battle->attacker_reinforcements;
    unsigned count = side ? battle->defender_reinforcement_count : battle->attacker_reinforcement_count;
    for (unsigned j = 0; j <= count && j <= AOW_SIM_REINFORCEMENTS_MAX; ++j) {
        const aow_tactical_stack_t *group = j ? &reinforcements[j - 1] : main;
        for (size_t i = 0; i < group->unit_count && i < AOW_SIM_STACK_MAX; ++i) {
            aow_sim_pos_t pos = group->positions[i];
            pos.level = 0;
            team->units[team->count++] = (tactical_unit_t){unit_by_id(sim, group->unit_ids[i]), pos};
        }
    }
}

static bool tactical_alive(const tactical_unit_t *entry)
{
    return entry->unit && entry->unit->hp > 0;
}

static int tactical_nearest(const tactical_team_t *team, aow_sim_pos_t pos)
{
    int nearest = INT_MAX / 4;
    for (size_t i = 0; i < team->count; ++i)
        if (tactical_alive(&team->units[i]))
            nearest = (int)minimum(nearest, aow_ai_distance(pos, team->units[i].pos));
    return nearest;
}

static battle_posture_t eval_battle(const aow_tactical_battle_t *battle,
                                   const tactical_team_t *allies, const tactical_team_t *enemies,
                                   bool ranged, bool smart)
{
    int friendly = 0, hostile = 0;
    bool endangered_leader = false;
    for (size_t i = 0; i < allies->count; ++i) {
        const tactical_unit_t *entry = &allies->units[i];
        if (!tactical_alive(entry)) continue;
        friendly += unit_value(entry->unit);
        if (entry->unit->is_leader && 2LL * entry->unit->hp <= entry->unit->max_hp &&
            tactical_nearest(enemies, entry->pos) < 6)
            endangered_leader = true;
    }
    for (size_t i = 0; i < enemies->count; ++i)
        if (tactical_alive(&enemies->units[i])) hostile += unit_value(enemies->units[i].unit);

    if (smart && 3 * friendly < hostile && (endangered_leader || battle->round > 1))
        return BATTLE_RETREAT;
    if (battle->active_side == 1 && !battle->wall_breached && battle->wall_hp > 0)
        return BATTLE_DEFEND_WALLS;
    if (smart && endangered_leader) return BATTLE_PROTECT_LEADER;
    if (ranged) return BATTLE_SKIRMISH;
    if (battle->active_side == 1 && friendly < hostile) return BATTLE_HOLD;
    return BATTLE_ALL_OUT;
}

static int unit_safe(const tactical_unit_t *actor, aow_sim_pos_t pos,
                     const tactical_team_t *allies, const tactical_team_t *enemies,
                     battle_posture_t posture, bool secondary)
{
    int weight = actor->unit->is_leader ? 2 : 1;
    int denom = posture == BATTLE_ALL_OUT ? 2 : 1;
    int score = 20 * unit_value(actor->unit) * weight / denom;
    if (secondary) score /= 2;
    for (size_t i = 0; i < enemies->count; ++i) {
        const tactical_unit_t *entry = &enemies->units[i];
        int dist = aow_ai_distance(pos, entry->pos);
        if (dist < 15 && tactical_alive(entry))
            score -= (15 - dist) * unit_value(entry->unit);
    }
    for (size_t i = 0; i < allies->count; ++i) {
        const tactical_unit_t *entry = &allies->units[i];
        if (entry == actor || !tactical_alive(entry)) continue;
        int dist = aow_ai_distance(pos, entry->pos);
        if (dist < 5) score += (5 - dist) * unit_value(entry->unit);
    }
    return score;
}

static bool tactical_open(aow_sim_pos_t pos, const tactical_team_t *allies,
                          const tactical_team_t *enemies)
{
    return pos.x >= 0 && pos.x < AOW_SIM_TACTICAL_WIDTH &&
           pos.y >= 0 && pos.y < AOW_SIM_TACTICAL_HEIGHT &&
           tactical_nearest(allies, pos) != 0 && tactical_nearest(enemies, pos) != 0;
}

static bool charge_from_pos(aow_sim_pos_t pos, const tactical_team_t *allies,
                            const tactical_team_t *enemies)
{
    bool open[6];
    int gaps = 0;
    bool adjacent = false;
    for (int dir = 0; dir < 6; ++dir)
        open[dir] = tactical_open(neighbor(pos, dir), allies, enemies);
    for (int dir = 0; dir < 6; ++dir) {
        bool next = open[(dir + 1) % 6];
        adjacent |= open[dir] && next;
        gaps += !open[dir] && next;
    }
    return adjacent || gaps > 1;
}

static int32_t tactical_stat(int64_t value)
{
    return (int32_t)(value < INT32_MIN ? INT32_MIN : minimum(value, INT32_MAX));
}

/* Average over the combat die and reward finishing wounded targets. */
static int tactical_damage_score(const aow_sim_t *sim, const aow_sim_unit_t *target,
                                 int32_t damage, int32_t attack, uint32_t types)
{
    aow_combatant_t dc = aow_sim_build_combatant(sim, target, target->guarding, false);
    uint32_t surviving = types & ~dc.immunities;
    if (!surviving || damage <= 0) return 0;
    bool protected = (surviving & ~dc.protections) == 0;
    bool weak = (surviving & dc.weaknesses) != 0;
    int32_t defense = dc.stats.defense;
    int score = 0;
    for (uint32_t roll = 2; roll < 20; ++roll) {
        int64_t hit = aow_combat_damage_for_roll(damage, attack, defense, roll);
        if (protected && !weak) hit = (hit + 1) / 2;
        if (weak && !protected) hit += (hit + 1) / 2;
        hit = minimum(hit, 49);
        score += (int)(12 * minimum(hit, target->hp));
        if (hit >= target->hp)
            score += 24 + unit_value(target) / 2 + 25 * target->is_leader +
                     12 * (target->enchantments != 0);
    }
    return score / 20;
}

static int tactical_attack_score(const aow_sim_t *sim, const aow_sim_unit_t *actor,
                                 const aow_sim_unit_t *target, int penalty)
{
    aow_combatant_t ac = aow_sim_build_combatant(sim, actor, actor->guarding, actor->moved);
    return tactical_damage_score(sim, target, ac.stats.damage,
        tactical_stat((int64_t)ac.stats.attack - penalty),
        ac.damage_types ? ac.damage_types : AOW_DAMAGE_PHYSICAL);
}

static int tactical_preview_score(const aow_sim_unit_t *target,
                                  const aow_sim_combat_preview_t *pv)
{
    if (!pv || !pv->valid || !pv->can_attack || pv->is_immune || pv->damage <= 0) return 0;
    int score = 0;
    for (uint32_t roll = 2; roll < 20; ++roll) {
        int64_t hit = aow_combat_damage_for_roll(pv->damage, pv->attack, pv->defense, roll);
        if (pv->is_protected && !pv->is_weak) hit = (hit + 1) / 2;
        if (pv->is_weak && !pv->is_protected) hit += (hit + 1) / 2;
        hit = minimum(hit, 49);
        score += (int)(12 * minimum(hit, target->hp));
        if (hit >= target->hp)
            score += 24 + unit_value(target) / 2 + 25 * target->is_leader +
                     12 * (target->enchantments != 0);
    }
    return score / 20;
}

typedef struct {
    aow_hex_t tiles[32];
    size_t count;
} tactical_cone_t;

static uint64_t cone_distance(const tactical_cone_t *cone, aow_sim_pos_t pos)
{
    uint64_t nearest = UINT64_MAX;
    for (size_t i = 0; i < cone->count; ++i) {
        uint64_t dist = aow_hex_distance(cone->tiles[i], hex(pos));
        if (dist < nearest) nearest = dist;
    }
    return nearest;
}

static int eval_breath(const aow_sim_t *sim, const tactical_cone_t cones[6],
                       const tactical_unit_t *actor, const tactical_unit_t *target,
                       const tactical_team_t *enemies, int penalty)
{
    unsigned direction = 0;
    uint64_t nearest = UINT64_MAX;
    /* The attack selects its cone by target position and breaks ties by direction. */
    for (unsigned dir = 0; dir < 6; ++dir) {
        uint64_t dist = cone_distance(&cones[dir], target->pos);
        if (dist < nearest) {
            nearest = dist;
            direction = dir;
        }
    }
    if (nearest != 0) return 0;
    const tactical_cone_t *cone = &cones[direction];
    uint32_t u_dmg = 0;
    aow_sim_unit_effective_elemental_flags(sim, actor->unit, &u_dmg, NULL, NULL, NULL);
    uint32_t btypes = aow_sim_breath_damage_types(sim, actor->unit, u_dmg);
    aow_combatant_t ac = aow_sim_build_combatant(sim, actor->unit, actor->unit->guarding,
                                                actor->unit->moved);
    int score = 0;
    for (size_t i = 0; i < enemies->count; ++i) {
        const tactical_unit_t *entry = &enemies->units[i];
        if (tactical_alive(entry) && cone_distance(cone, entry->pos) == 0)
            score += tactical_damage_score(sim, entry->unit, ac.stats.damage,
                tactical_stat((int64_t)ac.stats.attack - penalty), btypes);
    }
    return score;
}

static void tactical_cast(const aow_sim_t *sim, const tactical_team_t *allies,
                          const tactical_team_t *enemies, int nearest, bool smart,
                          aow_sim_cmd_t *cmd, int *best)
{
    const aow_sim_player_t *player = aow_ai_player(sim, cmd->player);
    if (!player || !sim->rules) return;

    bool anti_magic = false;
    if (sim->battle.active_side == 0) {
        const aow_sim_stack_t *st = stack_by_id(sim, sim->battle.defender.stack_id);
        const aow_sim_city_t *c = st ? city_at_pos(sim, aow_ai_stack_pos(st)) : NULL;
        anti_magic = c && ((c->named_enchantments | (uint32_t)c->enchantments) &
                          AOW_CITY_ANTI_MAGIC_SHELL) != 0;
    }

    for (size_t i = 0; i < sim->rules->spell_count; ++i) {
        const aow_spell_def_t *spell = &sim->rules->spells[i];
        int cost = aow_spell_cast_cost(spell);
        if (spell->category != AOW_SPELL_COMBAT || spell->id < 0 ||
            !aow_ai_known(player, i) || cost < 0 || cost > player->mana ||
            cost > player->casting_points) continue;

        if (contains_name(spell->description, "summon") ||
            contains_name(spell->description, "resurrect") ||
            contains_name(spell->description, "animate dead") ||
            contains_name(spell->description, "teleport") ||
            contains_name(spell->description, "phase") ||
            contains_name(spell->description, "switch places") ||
            contains_name(spell->description, "swap")) continue;
        bool is_dispel = contains_name(spell->description, "dispel");
        if (anti_magic && !is_dispel) continue;
        bool is_earthquake = contains_name(spell->description, "earthquake");
        bool is_mind_ctrl = contains_name(spell->description, "charm") ||
                            contains_name(spell->description, "dominate") ||
                            contains_name(spell->description, "possess") ||
                            contains_name(spell->description, "seduce") ||
                            contains_name(spell->description, "control undead");
        if (is_dispel) {
            const uint32_t ally_debuffs = AOW_TC_ST_POISONED | AOW_TC_ST_FROZEN |
                AOW_TC_ST_PARALYZED | AOW_TC_ST_PETRIFIED | AOW_TC_ST_WEBBED |
                AOW_TC_ST_PANICKED | AOW_TC_ST_CURSED | AOW_TC_ST_SLOWED;
            const uint32_t enemy_buffs = AOW_TC_ST_BLESSED | AOW_TC_ST_HASTED |
                AOW_TC_ST_STONE_SKIN | AOW_TC_ST_FIRE_HALO;
            for (int side_i = 0; side_i < 2; ++side_i) {
                const tactical_team_t *grp = side_i == 0 ? allies : enemies;
                uint32_t mask = side_i == 0 ? ally_debuffs : enemy_buffs;
                for (size_t j = 0; j < grp->count; ++j) {
                    const tactical_unit_t *entry = &grp->units[j];
                    if (!tactical_alive(entry) || !(entry->unit->tactical_status & mask)) continue;
                    int score = (side_i == 0 ? 55 : 40) + (smart ? 25 : 0) +
                                (entry->unit->is_leader ? 20 : 0) - cost / 2;
                    if (score <= *best) continue;
                    *best = score;
                    cmd->kind = AOW_CMD_TACTICAL_CAST;
                    cmd->target_id = entry->unit->id;
                    cmd->value = spell->id;
                    cmd->argument = 0;
                    cmd->destination = (aow_sim_pos_t){0};
                }
            }
            continue;
        }
        if (is_mind_ctrl) {
            if (!smart) continue;
            bool undead_only = contains_name(spell->description, "control undead");
            for (size_t j = 0; j < enemies->count; ++j) {
                const tactical_unit_t *entry = &enemies->units[j];
                if (!tactical_alive(entry)) continue;
                const aow_sim_unit_t *target = entry->unit;
                if (target->is_leader ||
                    aow_ai_ability(sim, target, "mind immunity") ||
                    aow_ai_ability(sim, target, "magic immunity") ||
                    (undead_only && !aow_sim_unit_is_undead(sim, target))) continue;
                aow_combatant_t dc = aow_sim_build_combatant(sim, target, target->guarding, false);
                if (dc.immunities & AOW_DAMAGE_MAGIC) continue;
                int chance = (int)aow_combat_hit_chance(spell->power, dc.stats.resistance);
                int score = (unit_value(target) * chance) / 50 - cost / 2;
                if (score <= *best) continue;
                *best = score;
                cmd->kind = AOW_CMD_TACTICAL_CAST;
                cmd->target_id = target->id;
                cmd->value = spell->id;
                cmd->argument = 0;
                cmd->destination = (aow_sim_pos_t){0};
            }
            continue;
        }
        if (is_earthquake) {
            size_t grounded = 0;
            uint32_t first_target = AOW_SIM_NO_ID;
            for (size_t j = 0; j < enemies->count; ++j) {
                const tactical_unit_t *entry = &enemies->units[j];
                if (!tactical_alive(entry)) continue;
                if (!(entry->unit->movement & AOW_MOVE_FLY) && !aow_ai_ability(sim, entry->unit, "flying")) {
                    if (first_target == AOW_SIM_NO_ID) first_target = entry->unit->id;
                    ++grounded;
                }
            }
            bool wall_atk = sim->battle.wall_hp > 0 && sim->battle.active_side == 0;
            if (wall_atk || grounded >= 2) {
                int score = (wall_atk ? 55 : 0) + (int)grounded * 28 - cost / 2;
                if (score > *best) {
                    *best = score;
                    cmd->kind = AOW_CMD_TACTICAL_CAST;
                    cmd->target_id = first_target;
                    cmd->value = spell->id;
                    cmd->argument = 0;
                    cmd->destination = (aow_sim_pos_t){0};
                }
            }
            continue;
        }
        uint32_t buff_bit = 0;
        if (contains_name(spell->description, "bless")) buff_bit |= AOW_TC_ST_BLESSED;
        if (contains_name(spell->description, "haste")) buff_bit |= AOW_TC_ST_HASTED;
        if (contains_name(spell->description, "stone skin")) buff_bit |= AOW_TC_ST_STONE_SKIN;
        if (contains_name(spell->description, "fire halo")) buff_bit |= AOW_TC_ST_FIRE_HALO;
        uint32_t debuff_bit = 0;
        if (contains_name(spell->description, "curse")) debuff_bit |= AOW_TC_ST_CURSED;
        if (contains_name(spell->description, "slow")) debuff_bit |= AOW_TC_ST_SLOWED;
        if (contains_name(spell->description, "freeze")) debuff_bit |= AOW_TC_ST_FROZEN;
        if (contains_name(spell->description, "paralyze")) debuff_bit |= AOW_TC_ST_PARALYZED;
        if (contains_name(spell->description, "petrify")) debuff_bit |= AOW_TC_ST_PETRIFIED;
        if (contains_name(spell->description, "web") || contains_name(spell->description, "entangle"))
            debuff_bit |= AOW_TC_ST_WEBBED;
        if (contains_name(spell->description, "panic")) debuff_bit |= AOW_TC_ST_PANICKED;
        bool debuff = debuff_bit != 0;
        bool buff = buff_bit != 0 && !debuff;
        bool is_area = contains_name(spell->description, "fireball") ||
                       contains_name(spell->description, "hailstorm") ||
                       contains_name(spell->description, "pestilence") ||
                       contains_name(spell->description, "holy word") ||
                       contains_name(spell->description, "hellfire");
        bool is_chain = contains_name(spell->description, "chain lightning");
        bool healing = contains_name(spell->description, "heal") ||
                       contains_name(spell->description, "restoration") ||
                       contains_name(spell->description, "cure") ||
                       contains_name(spell->description, "mend") ||
                       contains_name(spell->description, "rejuvenat") ||
                       contains_name(spell->description, "regenerate") ||
                       contains_name(spell->description, "repair");
        healing = healing && !buff && !debuff && !is_area && !is_chain;
        const tactical_team_t *targets = (healing || buff) ? allies : enemies;
        for (size_t j = 0; j < targets->count; ++j) {
            const tactical_unit_t *entry = &targets->units[j];
            if (!tactical_alive(entry)) continue;
            const aow_sim_unit_t *target = entry->unit;
            int score;
            if (buff) {
                if ((target->tactical_status & buff_bit) == buff_bit) continue;
                score = 20 + 10 * target->is_leader + (smart ? 10 : 0);
            } else if (healing) {
                int64_t hp = minimum(spell->damage > 0 ? spell->damage : 6, (int64_t)target->max_hp - target->hp);
                if (hp <= 0) continue;
                score = (int)(12 * minimum(hp, 49)) + 18 * target->is_leader;
                if (smart && nearest > 1 && nearest < 7) score += 24;
            } else if (debuff) {
                aow_combatant_t dc = aow_sim_build_combatant(sim, target, target->guarding, false);
                if ((dc.immunities & AOW_DAMAGE_MAGIC) ||
                    (target->tactical_status & debuff_bit) == debuff_bit) continue;
                int base = (debuff_bit & TACT_DISABLED) ?
                    55 + unit_value(target) / 3 + 25 * target->is_leader :
                    28 + unit_value(target) / 5 + 12 * target->is_leader;
                score = base * (int)aow_combat_hit_chance(spell->power, dc.stats.resistance) / 100;
            } else {
                int32_t damage = tactical_stat((int64_t)spell->damage +
                    ((sim->ngplus.modifiers & AOW_NGPLUS_ELEMENTAL_SURGE) ? 2 : 0));
                uint32_t dtype = aow_sim_spell_damage_type(spell);
                aow_combatant_t dc = aow_sim_build_combatant(sim, target, target->guarding, false);
                score = tactical_damage_score(sim, target, damage, spell->power, dtype);
                score = score * (int)aow_combat_hit_chance(spell->power,
                    dc.stats.resistance) / 100;
                if (is_area || is_chain) {
                    int32_t splash_damage = is_chain ? (int32_t)((int64_t)damage * 3 / 4) : damage;
                    unsigned extra_hits = 0;
                    for (size_t k = 0; k < enemies->count; ++k) {
                        const tactical_unit_t *other = &enemies->units[k];
                        if (other == entry || !tactical_alive(other) ||
                            aow_hex_distance(hex(entry->pos), hex(other->pos)) > 1) continue;
                        const aow_sim_unit_t *victim = other->unit;
                        aow_combatant_t vc = aow_sim_build_combatant(sim, victim, victim->guarding, false);
                        int splash = tactical_damage_score(sim, victim, splash_damage, spell->power, dtype);
                        score += splash * (int)aow_combat_hit_chance(spell->power, vc.stats.resistance) / 100;
                        if (is_chain && ++extra_hits == 2) break;
                    }
                }
            }
            score -= cost / 2;
            if (score <= *best) continue;
            *best = score;
            cmd->kind = AOW_CMD_TACTICAL_CAST;
            cmd->target_id = target->id;
            cmd->value = spell->id;
            cmd->argument = healing ? 1 : 0;
            cmd->destination = (aow_sim_pos_t){0};
        }
    }
}

static bool wall_cover_blocked(aow_hex_t tile, void *userdata)
{
    const aow_tactical_battle_t *b = userdata;
    return tile.x >= 0 && tile.x < AOW_SIM_TACTICAL_WIDTH &&
           tile.y >= 0 && tile.y < AOW_SIM_TACTICAL_HEIGHT &&
           b->wall_hp_grid[tile.y][tile.x] > 0 &&
           (b->obstacle[tile.y][tile.x] & (AOW_TC_OBS_WALL | AOW_TC_OBS_GATE)) != 0;
}

static int wall_cover_penalty(const aow_tactical_battle_t *b, aow_sim_pos_t from, aow_sim_pos_t to)
{
    return aow_hex_line_of_sight(hex(from), hex(to), wall_cover_blocked, (void *)b) ? 0 : 2;
}

static bool choose_tactical_ability(const aow_sim_t *sim, const tactical_unit_t *actor,
                                    const tactical_team_t *allies, const tactical_team_t *enemies,
                                    aow_sim_cmd_t *out)
{
    const aow_sim_unit_t *u = actor->unit;
    if (!sim->rules) return false;
    if (aow_ai_ability(sim, u, "heal")) {
        for (size_t i = 0; i < allies->count; ++i) {
            const tactical_unit_t *a = &allies->units[i];
            if (tactical_alive(a) && a->unit->hp * 3 <= a->unit->max_hp * 2 &&
                aow_ai_distance(actor->pos, a->pos) <= 1) {
                *out = (aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_ABILITY, .player = u->owner,
                    .combat_id = sim->battle.combat_id, .actor_id = u->id,
                    .target_id = a->unit->id, .value = 0};
                return true;
            }
        }
    }
    if (aow_ai_ability(sim, u, "repair")) {
        for (size_t i = 0; i < allies->count; ++i) {
            const tactical_unit_t *a = &allies->units[i];
            if (tactical_alive(a) && aow_sim_unit_is_machine(sim, a->unit) &&
                a->unit->hp < a->unit->max_hp && aow_ai_distance(actor->pos, a->pos) <= 1) {
                *out = (aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_ABILITY, .player = u->owner,
                    .combat_id = sim->battle.combat_id, .actor_id = u->id,
                    .target_id = a->unit->id, .value = 6};
                return true;
            }
        }
    }
    if (aow_ai_ability(sim, u, "raise dead") || aow_ai_ability(sim, u, "animate dead") ||
        aow_ai_ability(sim, u, "reanimate")) {
        for (size_t i = 0; i < allies->count; ++i) {
            const tactical_unit_t *a = &allies->units[i];
            if (a->unit && a->unit->hp <= 0 && aow_ai_distance(actor->pos, a->pos) <= 3) {
                *out = (aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_ABILITY, .player = u->owner,
                    .combat_id = sim->battle.combat_id, .actor_id = u->id,
                    .target_id = a->unit->id, .value = 4};
                return true;
            }
        }
    }
    if (aow_ai_ability(sim, u, "turn undead")) {
        for (size_t i = 0; i < enemies->count; ++i) {
            const tactical_unit_t *e = &enemies->units[i];
            if (tactical_alive(e) && aow_sim_unit_is_undead(sim, e->unit) &&
                aow_ai_distance(actor->pos, e->pos) <= 3) {
                uint32_t e_imm = 0;
                aow_sim_unit_effective_elemental_flags(sim, e->unit, NULL, &e_imm, NULL, NULL);
                if (e_imm & AOW_DAMAGE_HOLY) continue;
                *out = (aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_ABILITY, .player = u->owner,
                    .combat_id = sim->battle.combat_id, .actor_id = u->id,
                    .target_id = AOW_SIM_NO_ID, .value = 5};
                return true;
            }
        }
    }
    if (aow_ai_ability(sim, u, "seduce")) {
        for (size_t i = 0; i < enemies->count; ++i) {
            const tactical_unit_t *e = &enemies->units[i];
            if (tactical_alive(e) && !e->unit->is_leader &&
                !aow_ai_ability(sim, e->unit, "mind immunity") &&
                !aow_ai_ability(sim, e->unit, "magic immunity") &&
                aow_ai_distance(actor->pos, e->pos) <= 1) {
                uint32_t e_imm = 0;
                aow_sim_unit_effective_elemental_flags(sim, e->unit, NULL, &e_imm, NULL, NULL);
                if (e_imm & AOW_DAMAGE_MAGIC) continue;
                *out = (aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_ABILITY, .player = u->owner,
                    .combat_id = sim->battle.combat_id, .actor_id = u->id,
                    .target_id = e->unit->id, .value = 1};
                return true;
            }
        }
    }
    if (aow_ai_ability(sim, u, "stone gaze") || aow_ai_ability(sim, u, "petrify")) {
        for (size_t i = 0; i < enemies->count; ++i) {
            const tactical_unit_t *e = &enemies->units[i];
            if (tactical_alive(e) && !(e->unit->tactical_status & TACT_DISABLED) &&
                aow_ai_distance(actor->pos, e->pos) <= 3) {
                *out = (aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_ABILITY, .player = u->owner,
                    .combat_id = sim->battle.combat_id, .actor_id = u->id,
                    .target_id = e->unit->id, .value = 7};
                return true;
            }
        }
    }
    if (aow_ai_ability(sim, u, "web") || aow_ai_ability(sim, u, "net") || aow_ai_ability(sim, u, "entangle")) {
        for (size_t i = 0; i < enemies->count; ++i) {
            const tactical_unit_t *e = &enemies->units[i];
            if (tactical_alive(e) && !(e->unit->tactical_status & TACT_DISABLED) &&
                aow_ai_distance(actor->pos, e->pos) <= 4) {
                *out = (aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_ABILITY, .player = u->owner,
                    .combat_id = sim->battle.combat_id, .actor_id = u->id,
                    .target_id = e->unit->id, .value = 2};
                return true;
            }
        }
    }
    if (aow_ai_ability(sim, u, "hurl boulder") || aow_ai_ability(sim, u, "boulder")) {
        const tactical_unit_t *best = NULL;
        for (size_t i = 0; i < enemies->count; ++i) {
            const tactical_unit_t *e = &enemies->units[i];
            if (!tactical_alive(e) || aow_ai_distance(actor->pos, e->pos) > 6) continue;
            uint32_t e_imm = 0;
            aow_sim_unit_effective_elemental_flags(sim, e->unit, NULL, &e_imm, NULL, NULL);
            if (e_imm & AOW_DAMAGE_PHYSICAL) continue;
            if (!best || e->unit->hp < best->unit->hp) best = e;
        }
        const aow_tactical_battle_t *battle = &sim->battle;
        if (battle->wall_hp > 0 && battle->active_side == 0 && (!best || best->unit->hp > 8)) {
            int nearest = 7;
            aow_sim_pos_t wall = {-1, -1, 0};
            for (int y = 0; y < AOW_SIM_TACTICAL_HEIGHT; ++y) {
                for (int x = 0; x < AOW_SIM_TACTICAL_WIDTH; ++x) {
                    if (!wall_cover_blocked((aow_hex_t){x, y}, (void *)battle)) continue;
                    aow_sim_pos_t pos = {x, y, 0};
                    int dist = aow_ai_distance(actor->pos, pos);
                    if (dist >= nearest) continue;
                    nearest = dist;
                    wall = pos;
                }
            }
            if (nearest <= 6) {
                *out = (aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_ABILITY, .player = u->owner,
                    .combat_id = sim->battle.combat_id, .actor_id = u->id,
                    .target_id = AOW_SIM_NO_ID, .value = 3, .destination = wall};
                return true;
            }
        }
        if (best) {
            *out = (aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_ABILITY, .player = u->owner,
                .combat_id = sim->battle.combat_id, .actor_id = u->id,
                .target_id = best->unit->id, .value = 3, .destination = {-1, -1, 0}};
            return true;
        }
    }
    if (aow_ai_ability(sim, u, "breath")) {
        uint32_t u_dmg = 0;
        aow_sim_unit_effective_elemental_flags(sim, u, &u_dmg, NULL, NULL, NULL);
        uint32_t btypes = aow_sim_breath_damage_types(sim, u, u_dmg);
        int64_t best_score = 0;
        const tactical_unit_t *best_target = NULL;
        for (int dir = 0; dir < 6; ++dir) {
            aow_hex_t tiles[32];
            size_t n = aow_combat_breath_mask(hex(actor->pos), (aow_hex_direction_t)dir, tiles, 32);
            size_t hits = 0;
            int64_t cone_hp = 0;
            const tactical_unit_t *cone_target = NULL;
            for (size_t i = 0; i < enemies->count; ++i) {
                const tactical_unit_t *e = &enemies->units[i];
                if (!tactical_alive(e)) continue;
                for (size_t k = 0; k < n && k < 32; ++k) {
                    if (tiles[k].x != e->pos.x || tiles[k].y != e->pos.y) continue;
                    uint32_t e_imm = 0;
                    aow_sim_unit_effective_elemental_flags(sim, e->unit, NULL, &e_imm, NULL, NULL);
                    if ((btypes & ~e_imm) == 0) continue;
                    ++hits;
                    cone_hp += e->unit->hp;
                    bool first_dir = true;
                    for (int d = 0; d < dir && first_dir; ++d) {
                        aow_hex_t earlier_tiles[32];
                        size_t earlier_n = aow_combat_breath_mask(hex(actor->pos),
                            (aow_hex_direction_t)d, earlier_tiles, 32);
                        for (size_t j = 0; j < earlier_n && j < 32; ++j) {
                            if (earlier_tiles[j].x == e->pos.x && earlier_tiles[j].y == e->pos.y) {
                                first_dir = false;
                                break;
                            }
                        }
                    }
                    if (first_dir && (!cone_target || e->unit->hp > cone_target->unit->hp))
                        cone_target = e;
                    break;
                }
            }
            int64_t score = (int64_t)hits * 1000 + cone_hp;
            if (hits > 0 && cone_target != NULL && score > best_score) {
                best_score = score;
                best_target = cone_target;
            }
        }
        if (best_target) {
            *out = (aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_ABILITY, .player = u->owner,
                .combat_id = sim->battle.combat_id, .actor_id = u->id,
                .target_id = best_target->unit->id, .value = 8};
            return true;
        }
    }
    if (aow_ai_ability(sim, u, "invoke death")) {
        const tactical_unit_t *best = NULL;
        for (size_t i = 0; i < enemies->count; ++i) {
            const tactical_unit_t *e = &enemies->units[i];
            if (!tactical_alive(e) || aow_ai_distance(actor->pos, e->pos) > 3) continue;
            uint32_t e_imm = 0;
            aow_sim_unit_effective_elemental_flags(sim, e->unit, NULL, &e_imm, NULL, NULL);
            if (aow_sim_unit_is_undead(sim, e->unit) || aow_sim_unit_is_machine(sim, e->unit) ||
                aow_ai_ability(sim, e->unit, "death immunity") || aow_ai_ability(sim, e->unit, "magic immunity") ||
                (e_imm & (AOW_DAMAGE_DEATH | AOW_DAMAGE_MAGIC)) != 0)
                continue;
            if (!best || e->unit->hp > best->unit->hp) best = e;
        }
        if (best) {
            *out = (aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_ABILITY, .player = u->owner,
                .combat_id = sim->battle.combat_id, .actor_id = u->id,
                .target_id = best->unit->id, .value = 9};
            return true;
        }
    }
    if (aow_ai_ability(sim, u, "self destruct") && !u->is_leader) {
        size_t living_allies = 0, adj_enemies = 0;
        for (size_t i = 0; i < allies->count; ++i)
            if (tactical_alive(&allies->units[i])) ++living_allies;
        for (size_t i = 0; i < enemies->count; ++i)
            if (tactical_alive(&enemies->units[i]) && aow_ai_distance(actor->pos, enemies->units[i].pos) <= 1)
                ++adj_enemies;
        if (living_allies > 1 && (adj_enemies >= 2 || (adj_enemies >= 1 && (int64_t)u->hp * 2 <= (int64_t)u->max_hp))) {
            *out = (aow_sim_cmd_t){.kind = AOW_CMD_TACTICAL_ABILITY, .player = u->owner,
                .combat_id = sim->battle.combat_id, .actor_id = u->id,
                .target_id = AOW_SIM_NO_ID, .value = 10};
            return true;
        }
    }
    return false;
}

aow_sim_cmd_t aow_ai_tactics(const aow_sim_t *sim, bool smart)
{
    aow_sim_cmd_t cmd = {.kind = AOW_CMD_TACTICAL_RETREAT,
                        .actor_id = AOW_SIM_NO_ID, .target_id = AOW_SIM_NO_ID};
    if (!sim || !sim->battle.active || sim->battle.result != AOW_COMBAT_ONGOING ||
        sim->battle.active_side > 1) return cmd;

    const aow_tactical_battle_t *battle = &sim->battle;
    unsigned side = battle->active_side;
    cmd.combat_id = battle->combat_id;
    cmd.player = side ? battle->defender_player : battle->attacker_player;
    tactical_team_t allies = {0}, enemies = {0};
    tactical_team(sim, side, &allies);
    tactical_team(sim, 1 - side, &enemies);

    const tactical_unit_t *actor = NULL;
    size_t start = battle->active_unit_index < allies.count ? battle->active_unit_index : 0;
    for (size_t i = 0; i < allies.count; ++i) {
        const tactical_unit_t *entry = &allies.units[(start + i) % allies.count];
        if (!tactical_alive(entry) || entry->unit->acted) continue;
        if (!actor || !entry->unit->waiting) actor = entry;
        if (!entry->unit->waiting) break;
    }
    if (!actor) return cmd;

    const aow_sim_unit_t *unit = actor->unit;
    cmd.actor_id = unit->id;
    cmd.player = unit->owner;
    if (unit->tactical_status & TACT_DISABLED) {
        cmd.kind = AOW_CMD_TACTICAL_DEFEND;
        return cmd;
    }
    bool breath = aow_ai_ability(sim, unit, "breath");
    bool ranged_siege = aow_ai_ability(sim, unit, "catapult") || aow_ai_ability(sim, unit, "cannon") ||
                        aow_ai_ability(sim, unit, "ballista") || aow_ai_ability(sim, unit, "hurl boulder");
    bool wall_siege = ranged_siege || aow_ai_ability(sim, unit, "wall crushing") ||
                      aow_ai_ability(sim, unit, "wall-crushing") || aow_ai_ability(sim, unit, "demolish") ||
                      aow_ai_ability(sim, unit, "battering ram") || aow_ai_ability(sim, unit, "siege");
    bool ranged = breath || ranged_siege || aow_sim_unit_can_ranged_attack(sim, unit, 2);
    battle_posture_t posture = eval_battle(battle, &allies, &enemies, ranged, smart);
    if (posture == BATTLE_RETREAT) return cmd;

    int nearest = tactical_nearest(&enemies, actor->pos);
    cmd.kind = AOW_CMD_TACTICAL_DEFEND;
    if (nearest == INT_MAX / 4) return cmd;

    bool wall = battle->wall_hp > 0;
    int wall_dist = INT_MAX / 4;
    if (wall && side == 0) {
        for (int y = 0; y < AOW_SIM_TACTICAL_HEIGHT; ++y)
            for (int x = 0; x < AOW_SIM_TACTICAL_WIDTH; ++x)
                if (battle->wall_hp_grid[y][x] > 0 &&
                    (battle->obstacle[y][x] & (AOW_TC_OBS_WALL | AOW_TC_OBS_GATE))) {
                    int distance = aow_ai_distance(actor->pos, (aow_sim_pos_t){x, y, 0});
                    if (distance < wall_dist) wall_dist = distance;
                }
    }
    bool rules_missing = !sim->rules;
    bool secondary = ranged && !unit->is_leader;
    int safety = unit_safe(actor, actor->pos, &allies, &enemies, posture, secondary);
    int best = 0;
    tactical_move_t move = TACT_FAKE;
    {
        aow_sim_cmd_t ab_cmd = {0};
        if (choose_tactical_ability(sim, actor, &allies, &enemies, &ab_cmd))
            return ab_cmd;
    }
    tactical_cone_t cones[6];
    if (breath) {
        for (unsigned dir = 0; dir < 6; ++dir)
            cones[dir].count = aow_combat_breath_mask(hex(actor->pos),
                (aow_hex_direction_t)dir, cones[dir].tiles,
                sizeof cones[dir].tiles / sizeof cones[dir].tiles[0]);
    }

    for (size_t i = 0; i < enemies.count; ++i) {
        const tactical_unit_t *target = &enemies.units[i];
        if (!tactical_alive(target)) continue;
        int dist = aow_ai_distance(actor->pos, target->pos);
        if (dist > 1 && !ranged && !(wall && side == 0 && wall_dist == 1) &&
            !rules_missing && !aow_sim_unit_can_ranged_attack(sim, unit, (uint64_t)dist)) continue;
        aow_sim_combat_preview_t pv = aow_sim_combat_preview(sim, unit->id, target->unit->id);
        int score = tactical_preview_score(target->unit, &pv);
        tactical_move_t attack = dist == 1 ? TACT_MELEE : TACT_RANGED;
        int argument = 0;
        if (dist == 1 && score > 0) {
            score *= 2;
            if (smart) score -= tactical_attack_score(sim, target->unit, unit, 0) / 2;
        }
        if (breath) {
            int penalty = dist / 4 + wall_cover_penalty(battle, actor->pos, target->pos);
            int area = eval_breath(sim, cones, actor, target, &enemies, penalty);
            if (area > score) {
                score = area;
                argument = 2;
            }
        }
        if (wall && side == 0 && (wall_dist == 1 || ranged_siege ||
            rules_missing || aow_sim_unit_can_ranged_attack(sim, unit, (uint64_t)wall_dist))) {
            int wall_score = wall_siege ? 60 : 34;
            if (score < wall_score) {
                score = wall_score;
                attack = wall_dist == 1 ? TACT_WALL_TOUCH : TACT_WALL_RANGED;
                argument = 1;
            }
        }
        if (score <= best) continue;
        best = score;
        move = attack;
        cmd.target_id = target->unit->id;
        cmd.argument = argument;
    }

    if (unit->mp >= 2) {
        for (int dir = 0; dir < 6; ++dir) {
            aow_sim_pos_t to = neighbor(actor->pos, dir);
            if (!tactical_open(to, &allies, &enemies)) continue;
            aow_sim_path_t path = {0};
            bool reachable = aow_sim_combat_find_path(sim, unit->id, to, &path);
            bool affordable = reachable && path.total_cost &&
                              path.total_cost <= (uint64_t)(unit->mp > 0 ? unit->mp : 0);
            aow_free(path.steps);
            if (!affordable) continue;
            int next = tactical_nearest(&enemies, to);
            bool advancing = next < nearest;
            int safer = (unit_safe(actor, to, &allies, &enemies, posture, secondary) - safety) / 32;
            int score = 0;
            tactical_move_t advance = TACT_MOVE;
            switch (posture) {
            case BATTLE_ALL_OUT:
                if (advancing) score = 24 + (smart ? safer : 0);
                if (advancing && next == 1) {
                    advance = TACT_TOUCH;
                    score += 8 + 4 * charge_from_pos(to, &allies, &enemies);
                }
                break;
            case BATTLE_SKIRMISH:
                advance = TACT_MOVE_RANGED;
                if ((nearest < 3 && next > nearest) || (nearest > 4 && advancing))
                    score = 26 + safer;
                break;
            case BATTLE_DEFEND_WALLS:
            case BATTLE_HOLD:
                if (advancing && nearest > 3 && best == 0) score = 8;
                break;
            case BATTLE_PROTECT_LEADER:
                if (unit->is_leader && next > nearest) score = 34 + safer;
                else if (!unit->is_leader && advancing) score = 18 + safer;
                break;
            case BATTLE_RETREAT:
                break;
            }
            if (!ranged && advancing && nearest > 1 && best < 24 &&
                (posture != BATTLE_DEFEND_WALLS || !wall || nearest > 3 || battle->round >= 2))
                score = 35;
            if (score <= best) continue;
            best = score;
            move = advance;
            cmd.target_id = AOW_SIM_NO_ID;
            cmd.argument = 0;
            cmd.destination = to;
        }
    }

    switch (move) {
    case TACT_MOVE:
    case TACT_TOUCH:
    case TACT_MOVE_RANGED:
        cmd.kind = AOW_CMD_TACTICAL_MOVE;
        break;
    case TACT_MELEE:
    case TACT_RANGED:
    case TACT_WALL_TOUCH:
    case TACT_WALL_RANGED:
        cmd.kind = AOW_CMD_TACTICAL_ATTACK;
        break;
    case TACT_FAKE:
        if (!unit->waiting && nearest > 1) {
            for (size_t i = 0; i < allies.count; ++i) {
                const tactical_unit_t *entry = &allies.units[i];
                if (entry != actor && tactical_alive(entry) && !entry->unit->acted &&
                    !entry->unit->waiting) {
                    cmd.kind = AOW_CMD_TACTICAL_WAIT;
                    break;
                }
            }
        }
        break;
    }
    tactical_cast(sim, &allies, &enemies, nearest, smart, &cmd, &best);
    return cmd;
}
