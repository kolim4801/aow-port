/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aow_rules.h"

int32_t aow_combat_rank_for_xp(int32_t xp, int32_t base)
{
    if ((int64_t)xp < 2 * (int64_t)base) return 0;
    if ((int64_t)xp < 6 * (int64_t)base) return 1;
    return 2;
}

aow_unit_stats_t aow_combat_rank_bonuses(int32_t rank)
{
    if (rank <= 0) return (aow_unit_stats_t){0};
    if (rank == 1) return (aow_unit_stats_t){.hp = 1, .attack = 1, .defense = 1};
    return (aow_unit_stats_t){.hp = 2, .attack = 1, .defense = 1, .damage = 1, .resistance = 1};
}

void aow_combat_marksmanship_bonus(int32_t level, int32_t *attack_bonus, int32_t *damage_bonus)
{
    int32_t atk = 0, dmg = 0;
    if (level >= 1) atk = (level >= 3) ? 2 : 1;
    if (level >= 2) dmg = (level >= 4) ? 2 : 1;
    if (attack_bonus) *attack_bonus = atk;
    if (damage_bonus) *damage_bonus = dmg;
}

int32_t aow_combat_ranged_limit(int32_t category)
{
    switch (category) {
    case 1: return 4;
    case 2: return 8;
    case 3: return 12;
    default: return 0;
    }
}

static int64_t hit_threshold(int32_t attack, int32_t defense)
{
    return 10 - 2 * ((int64_t)attack - defense);
}

uint32_t aow_combat_hit_chance(int32_t attack, int32_t defense)
{
    int64_t threshold = hit_threshold(attack, defense);
    if (threshold < 2)
        threshold = 2;
    if (threshold > 18)
        threshold = 18;
    return (uint32_t)(20 - threshold) * 5;
}

int32_t aow_combat_damage_for_roll(int32_t damage, int32_t attack,
                                   int32_t defense, uint32_t roll)
{
    if (damage <= 0 || roll <= 1)
        return 0;
    if (roll >= 18)
        return damage;

    int64_t threshold = hit_threshold(attack, defense);
    if (threshold > (int64_t)roll || threshold >= 18)
        return 0;

    int64_t span = 18 - threshold;
    /* Measure from full damage to keep the product small at extreme stats. */
    int64_t reduction = ((int64_t)(damage - 1) * (18 - roll) + (span - 1) / 2) / span;
    return damage - (int32_t)reduction;
}

int32_t aow_combat_dmdctodv(int32_t n, int32_t a)
{
    if (n <= 0)
        return 0;

    int64_t c = 10 - 2 * (int64_t)a;
    int64_t d = 18 - c;
    int64_t value;
    if (c > 18) {
        value = n;
    } else if (c >= 0) {
        value = (int64_t)n + d + (((int64_t)n - 1) * d + 1) / 2;
        value += c != 0;
    } else {
        int64_t k = -c;
        int64_t nm1 = (int64_t)n - 1;
        int64_t r = (nm1 * 361) / (k + 19) + 1;
        int64_t p_minus_q = 37 * nm1 + 1 - r;
        int64_t b_odd = (int64_t)((uint64_t)nm1 & (uint64_t)k & 1u);
        int64_t p_odd = (b_odd + 1) & 1;
        int64_t q_odd = (b_odd + (nm1 & 1) + (r & 1)) & 1;
        /* Cancel the common nm1 * k term before calculating the halves. */
        value = (int64_t)n + 18 + (p_minus_q - p_odd + q_odd) / 2;
    }
    if (value > INT32_MAX / 5)
        return INT32_MAX;
    if (value < INT32_MIN / 5)
        return INT32_MIN;
    return (int32_t)(5 * value);
}

static int32_t cap_int32(int64_t value)
{
    return value > INT32_MAX ? INT32_MAX : (int32_t)value;
}

int32_t aow_combat_roll_damage(aow_rng_t *rng, int32_t damage, int32_t attack,
                               int32_t defense, uint32_t types,
                               uint32_t immunity, uint32_t protection,
                               uint32_t weakness)
{
    uint32_t surviving = types & ~immunity;
    if (!rng || damage <= 0 || surviving == 0)
        return 0;

    uint32_t roll = aow_rng_next_range_u32(rng, 0, 20);
    int32_t rolled = aow_combat_damage_for_roll(damage, attack, defense, roll);
    bool protected = (surviving & ~protection) == 0;
    bool weak = (surviving & weakness) != 0;
    int32_t half = rolled / 2 + rolled % 2;
    if (protected && !weak)
        return half;
    if (weak && !protected)
        return cap_int32((int64_t)rolled + half);
    return rolled;
}

bool aow_combat_spell_resisted(aow_rng_t *rng, int32_t power, int32_t resistance)
{
    return !rng || aow_combat_damage_for_roll(1, power, resistance,
                                             aow_rng_next_range_u32(rng, 0, 20)) == 0;
}

int32_t aow_combat_apply_damage(int32_t *hp, int32_t damage)
{
    if (!hp || *hp <= 0 || damage <= 0)
        return 0;
    if (damage > 49)
        damage = 49;
    if (damage > *hp)
        damage = *hp;
    *hp -= damage;
    return damage;
}

static int32_t clamp_stat(int64_t value)
{
    if (value < 1)
        return 1;
    if (value > 10)
        return 10;
    return (int32_t)value;
}

static uint8_t strike_quota(const aow_combatant_t *unit, bool initiator)
{
    if (unit->strike_mp == 1)
        return 1;
    return initiator && unit->extra_strike ? 3 : 2;
}

static int32_t strike_bonus_damage(const aow_combatant_t *source,
                                   const aow_combatant_t *target)
{
    return (source->dragon_slaying && target->is_dragon ? 3 : 0) +
           (source->holy_champion && target->is_evil ? 2 : 0) +
           (source->unholy_champion && target->is_good ? 2 : 0);
}

static int32_t strike_damage_parameter(const aow_combatant_t *source,
                                        const aow_combatant_t *target, bool opening)
{
    int64_t damage = (int64_t)source->stats.damage + strike_bonus_damage(source, target);
    if (opening && source->charge && !target->polearm)
        damage += 2;
    if (opening && source->backstab && !target->can_retaliate)
        damage += 2;
    return cap_int32(damage);
}

aow_melee_result_t aow_combat_melee(aow_rng_t *rng, aow_combatant_t *attacker,
                                     aow_combatant_t *defender)
{
    aow_melee_result_t result = {0};
    if (!rng || !attacker || !defender || attacker == defender)
        return result;

    uint8_t attacker_quota = strike_quota(attacker, true);
    uint8_t defender_quota = defender->can_retaliate ? strike_quota(defender, false) : 0;
    bool defender_turn = defender->can_retaliate && !attacker->first_strike &&
                         (defender->first_strike || (defender->polearm && attacker->charge));

    while (attacker->stats.hp > 0 && defender->stats.hp > 0 &&
           (result.attacker_strikes < attacker_quota || result.defender_strikes < defender_quota)) {
        bool retaliating = result.defender_strikes < defender_quota &&
                           (defender_turn || result.attacker_strikes == attacker_quota);
        aow_combatant_t *source = retaliating ? defender : attacker;
        aow_combatant_t *target = retaliating ? attacker : defender;
        bool opening = !retaliating && result.attacker_strikes == 0;
        int64_t attack = (int64_t)source->stats.attack + strike_bonus_damage(source, target);
        if (opening && target->parry)
            attack -= 2;

        int32_t damage = aow_combat_roll_damage(rng, strike_damage_parameter(source, target, opening),
            clamp_stat(attack), clamp_stat(target->stats.defense), source->damage_types,
            target->immunities, target->protections, target->weaknesses);
        int32_t applied = aow_combat_apply_damage(&target->stats.hp, damage);
        if (applied > 0 && source->life_steal && !target->is_machine &&
            source->stats.hp > 0 && source->stats.hp < source->max_hp &&
            source->stats.hp < INT32_MAX)
            ++source->stats.hp;
        if (retaliating) {
            ++result.defender_strikes;
            result.damage_to_attacker += applied;
        } else {
            ++result.attacker_strikes;
            result.damage_to_defender += applied;
        }
        defender_turn = !retaliating;
    }
    return result;
}

static int64_t floor_half(int64_t value)
{
    return value / 2 - (value % 2 < 0);
}

static int32_t hex_coordinate(int64_t value)
{
    /* Wrap coordinates that cross the limits of the offset representation. */
    if (value < INT32_MIN)
        value += INT64_C(1) << 32;
    if (value > INT32_MAX)
        value -= INT64_C(1) << 32;
    return (int32_t)value;
}

static aow_hex_t ring_hex(aow_hex_t origin, uint32_t ring, uint64_t position)
{
    static const int8_t dq[] = {0, 1, 1, 0, -1, -1};
    static const int8_t dr[] = {-1, -1, 0, 1, 1, 0};
    unsigned side = (unsigned)(position / ring);
    unsigned tangent = (side + 2) % 6;
    int64_t step = (int64_t)(position % ring);
    int64_t x = origin.x + (int64_t)ring * dq[side] + step * dq[tangent];
    int64_t y = origin.y + (int64_t)ring * dr[side] + step * dr[tangent]
                + floor_half(x) - floor_half(origin.x);
    return (aow_hex_t){hex_coordinate(x), hex_coordinate(y)};
}

size_t aow_combat_breath_mask(aow_hex_t origin, aow_hex_direction_t direction,
                              aow_hex_t *tiles, size_t capacity)
{
    if ((unsigned)direction >= 6)
        return 0;

    size_t count = 0;
    for (uint32_t ring = 1; ring <= 3; ++ring) {
        unsigned center = (unsigned)direction * ring;
        unsigned flank = ring == 1 ? 0 : 1;
        for (unsigned pos = center + 6 * ring - flank; pos <= center + 6 * ring + flank; ++pos) {
            if (tiles && count < capacity)
                tiles[count] = ring_hex(origin, ring, pos % (6 * ring));
            ++count;
        }
    }
    return count;
}

size_t aow_combat_aoe_mask(aow_hex_t origin, uint32_t radius,
                           aow_hex_t *tiles, size_t capacity)
{
    uint64_t r = radius;
    size_t count = r > ((SIZE_MAX - 1) / 3) / (r + 1)
                 ? SIZE_MAX : (size_t)(1 + 3 * r * (r + 1));
    if (!tiles || capacity == 0)
        return count;

    tiles[0] = origin;
    size_t written = 1;
    for (uint64_t ring = 1; ring <= r && written < capacity; ++ring) {
        for (uint64_t pos = 0; pos < 6 * ring && written < capacity; ++pos)
            tiles[written++] = ring_hex(origin, (uint32_t)ring, pos);
    }
    return count;
}

static int32_t wall_penalty(int32_t wall_state)
{
    return wall_state == 2 ? 2 : 0;
}

int32_t aow_combat_fast_score(const aow_combatant_t *units, size_t count,
                               int32_t round_distance, int32_t wall_state)
{
    if (!units)
        return 0;

    /* Weight the living stack's combat stats by HP and discount by distance. */
    int64_t distance_weight = round_distance > 0 ? (int64_t)round_distance + 1 : 1;
    int64_t score = 0;
    for (size_t i = 0; i < count; ++i) {
        const aow_unit_stats_t *stats = &units[i].stats;
        if (stats->hp <= 0)
            continue;

        int32_t attack = clamp_stat((int64_t)stats->attack - wall_penalty(wall_state));
        int32_t strength = attack + clamp_stat(stats->defense) + clamp_stat(stats->damage)
                           + clamp_stat(stats->resistance);
        score += (int64_t)stats->hp * strength;
        if (score >= INT32_MAX * distance_weight)
            return INT32_MAX;
    }
    return (int32_t)(score / distance_weight);
}

static bool can_damage(const aow_combatant_t *source, const aow_combatant_t *target,
                       bool opening)
{
    return (source->damage_types & ~target->immunities) != 0 &&
           strike_damage_parameter(source, target, opening) > 0;
}

static void add_exchange(aow_melee_result_t *total, uint8_t strikes, int32_t damage,
                         bool attacker_side)
{
    uint8_t *strike_total = attacker_side ? &total->attacker_strikes : &total->defender_strikes;
    int32_t *damage_total = attacker_side ? &total->damage_to_defender : &total->damage_to_attacker;
    unsigned sum = (unsigned)*strike_total + strikes;
    *strike_total = sum > UINT8_MAX ? UINT8_MAX : (uint8_t)sum;
    *damage_total = cap_int32((int64_t)*damage_total + damage);
}

aow_melee_result_t aow_combat_fast_resolve(aow_rng_t *rng,
    aow_combatant_t *attackers, size_t attacker_count,
    aow_combatant_t *defenders, size_t defender_count, int32_t wall_state)
{
    aow_melee_result_t total = {0};
    if (!rng || !attackers || !defenders || attackers == defenders)
        return total;

    aow_combatant_t *teams[] = {attackers, defenders};
    size_t counts[] = {attacker_count, defender_count};
    bool acted;
    do {
        acted = false;
        /* Each side acts in reverse slot order against the last living opponent. */
        for (unsigned side = 0; side < 2; ++side) {
            unsigned opponent = 1 - side;
            for (size_t i = counts[side]; i > 0; --i) {
                while (counts[opponent] && teams[opponent][counts[opponent] - 1].stats.hp <= 0)
                    --counts[opponent];
                if (!counts[opponent])
                    return total;

                aow_combatant_t *source = &teams[side][i - 1];
                aow_combatant_t *target = &teams[opponent][counts[opponent] - 1];
                if (source->stats.hp <= 0 || source == target ||
                    (!can_damage(source, target, true) &&
                     !(target->can_retaliate && can_damage(target, source, false))))
                    continue;

                aow_combatant_t *besieger = side == 0 ? source : target;
                aow_combatant_t adjusted = *besieger;
                int64_t attack = (int64_t)adjusted.stats.attack - wall_penalty(wall_state);
                adjusted.stats.attack = attack < INT32_MIN ? INT32_MIN : (int32_t)attack;
                aow_melee_result_t exchange = side == 0 ? aow_combat_melee(rng, &adjusted, target)
                                                       : aow_combat_melee(rng, source, &adjusted);
                besieger->stats.hp = adjusted.stats.hp;
                add_exchange(&total, exchange.attacker_strikes, exchange.damage_to_defender, side == 0);
                add_exchange(&total, exchange.defender_strikes, exchange.damage_to_attacker, side != 0);
                acted = true;
            }
        }
    } while (acted);

    return total;
}
