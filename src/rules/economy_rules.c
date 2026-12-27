#include "rules/aow_rules.h"

static int32_t bounded(int64_t value)
{
    if (value > INT32_MAX) return INT32_MAX;
    if (value < INT32_MIN) return INT32_MIN;
    return (int32_t)value;
}

static bool city_active(const aow_city_rules_state_t *city)
{
    return city && !city->razed && !city->anarchy &&
           city->action != AOW_CITY_MIGRATE && city->action != AOW_CITY_RAZE;
}

int32_t aow_city_growth(const aow_city_rules_state_t *city, const aow_race_def_t *race)
{
    if (!city_active(city) || city->action == AOW_CITY_LOOT ||
        city->action == AOW_CITY_PILLAGE)
        return 0;

    /* Provisional additive growth until the population formula is verified. */
    int64_t growth = city->tier + 1;
    if (city->crops > 0) growth += city->crops;
    if (race && race->city_growth != AOW_RULE_UNKNOWN) growth += race->city_growth;
    return growth > 0 ? bounded(growth) : 1;
}

int32_t aow_city_gold_income(const aow_city_rules_state_t *city)
{
    if (!city_active(city)) return 0;
    int64_t crops = city->crops > 0 ? city->crops : 0;
    int64_t income = 2 * crops + 5 * (city->tier + 1);
    if (city->action == AOW_CITY_NONE || city->action == AOW_CITY_TRADE)
        income += (income + 2) / 4;
    return bounded(city->gold_rush ? 2 * income : income);
}

int32_t aow_structure_gold_income(aow_map_resource_kind_t kind, bool intact)
{
    return intact && kind == AOW_MAP_MINE ? 10 : 0;
}

int32_t aow_structure_mana_income(aow_map_resource_kind_t kind, bool intact)
{
    return intact && kind == AOW_MAP_NODE ? 10 : 0;
}

int32_t aow_city_production_turns(int32_t cost_remaining, int32_t production)
{
    if (cost_remaining <= 0) return 0;
    if (production <= 0) return -1;
    return (int32_t)(((int64_t)cost_remaining + production - 1) / production);
}

int32_t aow_city_upgrade_cost(uint8_t tier, aow_city_action_t action,
                               const int32_t costs[4])
{
    static const int32_t upgrades[] = {50, 100, 200, 400};
    if (tier >= 4) return -1;
    if (costs) return costs[tier];
    switch (action) {
    case AOW_CITY_FORTIFY: return 20 * (tier + 1);
    case AOW_CITY_UPGRADE: return upgrades[tier];
    case AOW_CITY_REBUILD: return 40 * (tier + 1);
    default: return 0;
    }
}

int32_t aow_city_action_turns(aow_city_action_t action, bool allowed,
                               bool same_race, uint64_t nearest_race_city)
{
    if (!allowed) return -1;
    switch (action) {
    case AOW_CITY_MIGRATE:
        if (same_race) return 0;
        return nearest_race_city <= 20 ? (int32_t)(nearest_race_city / 10) + 3 : 5;
    case AOW_CITY_RAZE:
    case AOW_CITY_PILLAGE:
    case AOW_CITY_LOOT: return 1;
    case AOW_CITY_REBUILD: return 2;
    default: return 0;
    }
}

int32_t aow_race_relation(const aow_race_def_t *race, int32_t other_race_id)
{
    if (!race || !race->diplomatic_relations.values || other_race_id < 0 ||
        (size_t)other_race_id >= race->diplomatic_relations.count)
        return 0;
    return race->diplomatic_relations.values[other_race_id];
}

int32_t aow_city_morale(const aow_city_rules_state_t *city, int32_t alignment_modifier)
{
    static const int32_t offsets[] = {-25, 0, 15, 25};
    if (!city) return 0;
    int64_t score = offsets[city->relation_tier < 3 ? city->relation_tier : 3];
    return bounded(score + 5 * (city->walls + city->tier) +
                   alignment_modifier + city->garrison_weight);
}

aow_civil_status_t aow_city_civil_status(int32_t score, uint8_t relation_tier)
{
    if (score < -30) return AOW_CIVIL_UNRULY;
    if (score < -10) return AOW_CIVIL_UNREST;
    if (score < 10) return AOW_CIVIL_STABLE;
    if (score < 30) return relation_tier < 2 ? AOW_CIVIL_OPPRESSED : AOW_CIVIL_CONTENT;
    return relation_tier < 2 ? AOW_CIVIL_SLAVERY : AOW_CIVIL_CHEERFUL;
}

bool aow_city_rebellion(aow_rng_t *rng, aow_civil_status_t status)
{
    if (!rng || (status != AOW_CIVIL_UNRULY && status != AOW_CIVIL_UNREST))
        return false;
    return aow_rng_next_range_u32(rng, 0, 100) <= (status == AOW_CIVIL_UNRULY ? 50u : 10u);
}

uint8_t aow_unit_morale(int32_t baseline, int32_t terrain_modifier,
                         int32_t effect_modifier, bool neutralize)
{
    if (neutralize) return 50;
    int64_t value = (int64_t)baseline + terrain_modifier + effect_modifier;
    if (value < 0) return 0;
    return value > 100 ? 100 : (uint8_t)value;
}

int32_t aow_hero_xp_for_level(uint8_t level)
{
    if (level <= 1) return 0;
    if (level <= 10) return (level - 1) * 15;
    if (level <= 20) return 135 + (level - 10) * 20;
    return 335 + (level - 20) * 25;
}

int32_t aow_hero_upgrade_points(uint8_t level, int32_t initial_offset)
{
    int64_t points = 10 * level + 15 - (int64_t)initial_offset;
    return points > 0 ? bounded(points) : 0;
}

aow_unit_stats_t aow_hero_stat_upgrade_costs(void)
{
    return (aow_unit_stats_t){.hp = 5, .mp = 2, .attack = 5, .defense = 5,
                              .damage = 10, .resistance = 5};
}

static uint32_t percent(uint8_t value)
{
    return value > 100 ? 100u : value;
}

aow_power_allocation_t aow_spell_allocate_power(int32_t power, uint8_t research_percent,
                                                uint8_t ai_grade, bool power_leak)
{
    if (power <= 0) return (aow_power_allocation_t){0, 0};
    int64_t net = power_leak ? ((int64_t)power + 1) / 2 : power;
    int64_t research = (net * percent(research_percent) + 50) / 100;
    int32_t quarters = ai_grade <= 1 ? 4 : ai_grade >= 5 ? 8 : ai_grade + 3;
    int64_t mana = ((net - research) * quarters + 2) / 4;
    return (aow_power_allocation_t){(int32_t)research, bounded(mana)};
}

int32_t aow_spell_research(int32_t *remaining, int32_t allocation)
{
    if (!remaining) return 0;
    int64_t balance = (int64_t)*remaining - allocation;
    *remaining = balance > 0 ? bounded(balance) : 0;
    return balance < 0 ? bounded(-balance) : 0;
}

int32_t aow_spell_cast_cost(const aow_spell_def_t *spell)
{
    return spell && spell->cast_cost > 0 ? spell->cast_cost : 0;
}

int64_t aow_spell_total_upkeep(const aow_spell_def_t *const *active, size_t count)
{
    int64_t total = 0;
    if (!active) return 0;
    for (size_t i = 0; i < count; ++i) {
        if (!active[i] || active[i]->upkeep <= 0) continue;
        if (total > INT64_MAX - active[i]->upkeep) return INT64_MAX;
        total += active[i]->upkeep;
    }
    return total;
}

size_t aow_spell_upkeep_cancel(const aow_spell_def_t *const *active, size_t count)
{
    size_t index = SIZE_MAX;
    if (!active) return index;
    for (size_t i = 0; i < count; ++i) {
        if (!active[i] || active[i]->upkeep < 0) continue;
        if (index == SIZE_MAX || active[i]->upkeep <= active[index]->upkeep)
            index = i;
    }
    return index;
}

int32_t aow_spell_dispel_cost(int32_t cast_cost, uint8_t chance_percent)
{
    if (cast_cost <= 0) return 0;
    return bounded(((int64_t)cast_cost * 2 * percent(chance_percent) + 50) / 100);
}

bool aow_spell_dispel(aow_rng_t *rng, uint8_t chance_percent)
{
    return rng && aow_rng_next_range_u32(rng, 0, 100) < percent(chance_percent);
}

aow_alignment_t aow_alignment_shift(aow_alignment_t current, int32_t amount)
{
    if (current == AOW_ALIGN_NONE) return current;
    /* Positive shifts move toward Good, at the low end of the enum. */
    int64_t shifted = (int64_t)current - amount;
    if (shifted < AOW_ALIGN_PURE_GOOD) return AOW_ALIGN_PURE_GOOD;
    if (shifted > AOW_ALIGN_PURE_EVIL) return AOW_ALIGN_PURE_EVIL;
    return (aow_alignment_t)shifted;
}
