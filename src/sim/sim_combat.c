/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/sim_internal.h"

#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <limits.h>

#define TEAM_MAX ((AOW_SIM_REINFORCEMENTS_MAX + 1) * AOW_SIM_STACK_MAX)
#define TILE_COUNT (AOW_SIM_TACTICAL_WIDTH * AOW_SIM_TACTICAL_HEIGHT)
#define WALL_FLAGS (AOW_TC_OBS_WALL | AOW_TC_OBS_GATE)
#define BREACHED_WALL_SHIFT 5
#define ROUGH_FLAG (1u << 4)
#define DISABLED (AOW_TC_ST_FROZEN | AOW_TC_ST_PARALYZED | AOW_TC_ST_PETRIFIED | \
                  AOW_TC_ST_WEBBED | AOW_TC_ST_PANICKED)
#define BUFFS (AOW_TC_ST_BLESSED | AOW_TC_ST_HASTED | AOW_TC_ST_STONE_SKIN | AOW_TC_ST_FIRE_HALO)
#define DEBUFFS (DISABLED | AOW_TC_ST_POISONED | AOW_TC_ST_CURSED | AOW_TC_ST_SLOWED)

static size_t unit_index(const aow_sim_t *s, uint32_t id)
{
    if (id < s->unit_count && s->units[id].id == id) return id;
    for (size_t i = 0; i < s->unit_count; ++i)
        if (s->units[i].id == id) return i;
    return s->unit_count;
}

static bool players_allied(const aow_sim_t *s, int32_t id_a, int32_t id_b)
{
    if (id_a < 0 || id_b < 0 || id_a >= AOW_MAP_DIPLOMACY_SLOTS || id_b >= AOW_MAP_DIPLOMACY_SLOTS)
        return false;
    const aow_sim_player_t *pa = NULL, *pb = NULL;
    for (size_t i = 0; i < s->player_count; ++i) {
        if (s->players[i].id == id_a) pa = &s->players[i];
        if (s->players[i].id == id_b) pb = &s->players[i];
    }
    return pa && pb && pa->alive && pb->alive &&
           pa->diplomacy[id_b] == AOW_DIPLOMACY_ALLIANCE &&
           pb->diplomacy[id_a] == AOW_DIPLOMACY_ALLIANCE;
}

static aow_sim_unit_t *unit(aow_sim_t *s, uint32_t id)
{
    size_t i = unit_index(s, id);
    return i < s->unit_count ? &s->units[i] : NULL;
}
static aow_sim_stack_t *stack(aow_sim_t *s, uint32_t id)
{
    for (size_t i = 0; i < s->stack_count; ++i) if (s->stacks[i].id == id) return &s->stacks[i];
    return NULL;
}
static aow_sim_city_t *city_at(aow_sim_t *s, const aow_sim_stack_t *st)
{
    if (!st) return NULL;
    for (size_t i = 0; i < s->city_count; ++i) {
        aow_sim_city_t *c = &s->cities[i];
        if (c->kind == AOW_STRUCTURE_CITY && c->x == st->x && c->y == st->y && c->level == st->level) return c;
    }
    return NULL;
}
static bool contains_name(const char *text, const char *name)
{
    if (!text) return false;
    for (; *text; ++text) {
        const char *a = text, *b = name;
        while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) { ++a; ++b; }
        if (!*b) return true;
    }
    return false;
}
static bool ability_matching(const aow_sim_t *s, const aow_sim_unit_t *u, const char *name,
                             const char *excluded)
{
    if (!s->rules) return false;
    for (size_t i = 0; i < s->rules->ability_count; ++i) {
        const aow_ability_def_t *a = &s->rules->abilities[i];
        if (a->id < 0 || !contains_name(a->description, name) ||
            (excluded && contains_name(a->description, excluded))) continue;
        size_t id = (size_t)a->id;
        if ((u->abilities.bits && id < u->abilities.bit_count && (u->abilities.bits[id / 8] & (1u << (id % 8)))) ||
            (id < 64 && (u->enchantments & (UINT64_C(1) << id)))) return true;
    }
    return false;
}
static bool ability(const aow_sim_t *s, const aow_sim_unit_t *u, const char *name)
{
    return ability_matching(s, u, name, NULL);
}
static bool melee_status_ability(const aow_sim_t *s, const aow_sim_unit_t *u, const char *name)
{
    if (!s->rules) return false;
    for (size_t i = 0; i < s->rules->ability_count; ++i) {
        const aow_ability_def_t *a = &s->rules->abilities[i];
        const char *desc = a->description;
        if (a->id < 0 || !contains_name(desc, name) ||
            contains_name(desc, "immunity") || contains_name(desc, "protection") ||
            contains_name(desc, "weakness") || contains_name(desc, "resistance") ||
            contains_name(desc, "vulnerab") || contains_name(desc, "arrow") ||
            contains_name(desc, "dart") || contains_name(desc, "bolt") ||
            contains_name(desc, "breath") || contains_name(desc, "cloud") ||
            contains_name(desc, "ranged") || contains_name(desc, "throw") ||
            contains_name(desc, "shoot") || contains_name(desc, "ray") ||
            contains_name(desc, "ball") || contains_name(desc, "sling") ||
            contains_name(desc, "hurl")) continue;
        size_t id = (size_t)a->id;
        if ((u->abilities.bits && id < u->abilities.bit_count && (u->abilities.bits[id / 8] & (1u << (id % 8)))) ||
            (id < 64 && (u->enchantments & (UINT64_C(1) << id)))) return true;
    }
    return false;
}
static bool ranged_ability_enabled(const aow_unit_def_t *def, const aow_sim_unit_t *u,
                                   const aow_ability_def_t *ab)
{
    size_t id = ab->id >= 0 ? (size_t)ab->id : SIZE_MAX;
    return (def && id < def->abilities.bit_count && def->abilities.bits &&
            (def->abilities.bits[id / 8] & (1u << (id % 8)))) ||
           (id < u->abilities.bit_count && u->abilities.bits &&
            (u->abilities.bits[id / 8] & (1u << (id % 8))));
}
static bool ranged_ability(const aow_sim_t *s, const aow_sim_unit_t *u, uint64_t distance)
{
    if (!s->rules) return false;
    const aow_unit_def_t *def = u->def_index >= 0 && (size_t)u->def_index < s->rules->unit_count
        ? &s->rules->units[u->def_index] : NULL;
    bool has_ranged = false;
    bool unlimited = false;
    int32_t max_limit = 0;
    for (size_t i = 0; i < s->rules->ability_count; ++i) {
        const aow_ability_def_t *ab = &s->rules->abilities[i];
        if (ranged_ability_enabled(def, u, ab) &&
            (contains_name(ab->description, "ranged") || contains_name(ab->description, "archery") ||
             contains_name(ab->description, "marksmanship") || contains_name(ab->description, "shoot") ||
             contains_name(ab->description, "throw") || contains_name(ab->description, "bolt") ||
             contains_name(ab->description, "hurl") || contains_name(ab->description, "sling") ||
             contains_name(ab->description, "dart") || contains_name(ab->description, "ray") ||
             contains_name(ab->description, "fireball") || contains_name(ab->description, "ice shard") ||
             contains_name(ab->description, "thunder") || contains_name(ab->description, "poison arrow") ||
             contains_name(ab->description, "flaming arrow") || contains_name(ab->description, "fire cannon") ||
             contains_name(ab->description, "fire musket") ||
             contains_name(ab->description, "sun beam"))) {
            has_ranged = true;
            int32_t limit = aow_combat_ranged_limit(ab->value);
            if (limit <= 0) unlimited = true;
            if (limit > max_limit) max_limit = limit;
        }
    }
    return has_ranged && (unlimited || distance <= (uint64_t)max_limit);
}
static uint32_t breath_damage_types(const aow_sim_t *s, const aow_sim_unit_t *a, uint32_t fallback)
{
    uint32_t types = 0;
    if (ability(s, a, "fire breath")) types |= AOW_DAMAGE_FIRE;
    if (ability(s, a, "cold breath") || ability(s, a, "frost breath") || ability(s, a, "ice breath"))
        types |= AOW_DAMAGE_COLD;
    if (ability(s, a, "black breath") || ability(s, a, "death breath")) types |= AOW_DAMAGE_DEATH;
    if (ability(s, a, "poison breath") || ability(s, a, "acid breath") || ability(s, a, "gas breath"))
        types |= AOW_DAMAGE_POISON;
    if (ability(s, a, "lightning breath")) types |= AOW_DAMAGE_LIGHTNING;
    if (ability(s, a, "holy breath") || ability(s, a, "divine breath")) types |= AOW_DAMAGE_HOLY;
    return types ? types : (fallback ? fallback : AOW_DAMAGE_PHYSICAL);
}
static uint32_t ranged_damage_types(const aow_sim_t *s, const aow_sim_unit_t *a,
                                    uint64_t distance, uint32_t fallback)
{
    if (!s->rules) return fallback ? fallback : AOW_DAMAGE_PHYSICAL;
    const aow_unit_def_t *def = a->def_index >= 0 && (size_t)a->def_index < s->rules->unit_count
        ? &s->rules->units[a->def_index] : NULL;
    uint32_t types = 0;
    for (size_t i = 0; i < s->rules->ability_count; ++i) {
        const aow_ability_def_t *ab = &s->rules->abilities[i];
        if (!ranged_ability_enabled(def, a, ab)) continue;
        int32_t limit = aow_combat_ranged_limit(ab->value);
        if (limit > 0 && distance > (uint64_t)limit) continue;

        const char *desc = ab->description;
        if (contains_name(desc, "fire bolt") || contains_name(desc, "fireball") ||
            contains_name(desc, "throw fire") || contains_name(desc, "flaming arrow") ||
            contains_name(desc, "flame throwing") || contains_name(desc, "fire cannon") ||
            contains_name(desc, "fire musket") || contains_name(desc, "hurl fire skull"))
            types |= AOW_DAMAGE_FIRE;
        if (contains_name(desc, "cold bolt") || contains_name(desc, "frost bolt") || contains_name(desc, "ice shard"))
            types |= AOW_DAMAGE_COLD;
        if (contains_name(desc, "lightning bolt") || contains_name(desc, "thunder"))
            types |= AOW_DAMAGE_LIGHTNING;
        if (contains_name(desc, "poison dart") || contains_name(desc, "poison arrow"))
            types |= AOW_DAMAGE_POISON;
        if (contains_name(desc, "death ray") || contains_name(desc, "death bolt") ||
            contains_name(desc, "black bolt"))
            types |= AOW_DAMAGE_DEATH;
        if (contains_name(desc, "holy bolt") || contains_name(desc, "sun bolt") ||
            contains_name(desc, "sun beam") || contains_name(desc, "sun ray"))
            types |= AOW_DAMAGE_HOLY;
        if (contains_name(desc, "magic bolt") || contains_name(desc, "magic dart"))
            types |= AOW_DAMAGE_MAGIC;
    }
    return types ? types : (fallback ? fallback : AOW_DAMAGE_PHYSICAL);
}
static int32_t marksmanship_level(const aow_sim_t *s, const aow_sim_unit_t *u)
{
    int32_t level = 0;
    if (!s->rules) return 0;
    for (size_t i = 0; i < s->rules->ability_count; ++i) {
        const aow_ability_def_t *a = &s->rules->abilities[i];
        if (a->id < 0 || !contains_name(a->description, "marksmanship")) continue;
        size_t id = (size_t)a->id;
        if ((u->abilities.bits && id < u->abilities.bit_count && (u->abilities.bits[id / 8] & (1u << (id % 8)))) ||
            (id < 64 && (u->enchantments & (UINT64_C(1) << id)))) {
            int32_t value = a->value > 0 ? a->value : 1;
            if (value > level) level = value;
        }
    }
    return level > 4 ? 4 : level;
}
static bool is_siege_attacker(const aow_sim_t *s, const aow_sim_unit_t *u)
{
    return ability(s, u, "wall crushing") || ability(s, u, "demolish") ||
           ability(s, u, "battering ram") || ability(s, u, "catapult") ||
           ability(s, u, "cannon") || ability(s, u, "siege") ||
           ability(s, u, "hurl boulder");
}
static bool is_ranged_siege(const aow_sim_t *s, const aow_sim_unit_t *u)
{
    return ability(s, u, "catapult") || ability(s, u, "cannon") ||
           ability(s, u, "ballista") || ability(s, u, "hurl boulder");
}
static int32_t clamp_int32(int64_t value)
{
    if (value < INT32_MIN) return INT32_MIN;
    if (value > INT32_MAX) return INT32_MAX;
    return (int32_t)value;
}

static int32_t clamp_preview_stat(int64_t v)
{
    if (v < 1) return 1;
    if (v > 10) return 10;
    return (int32_t)v;
}

static bool disabled(const aow_sim_unit_t *u)
{
    return (u->tactical_status & DISABLED) != 0;
}

static void clear_status(aow_sim_unit_t *u)
{
    u->tactical_status = 0;
    memset(u->tactical_status_turns, 0, sizeof u->tactical_status_turns);
    u->aoo_used = false;
}

static int movement_scale(uint32_t status)
{
    int scale = 2;
    if (status & AOW_TC_ST_HASTED) scale *= 2;
    if (status & AOW_TC_ST_SLOWED) scale /= 2;
    return scale;
}

static int step_mp_cost(int raw_cost, uint32_t status)
{
    int scale = movement_scale(status);
    return raw_cost > 0 ? (raw_cost * 2 + scale - 1) / scale : 0;
}

static void update_status(aow_sim_unit_t *u, uint32_t add, uint32_t remove, uint8_t turns)
{
    u->tactical_status = (u->tactical_status & ~remove) | add;
    if (add & DISABLED) u->guarding = false;
    for (size_t i = 0; i < sizeof u->tactical_status_turns; ++i) {
        uint32_t bit = UINT32_C(1) << i;
        if (add & bit) u->tactical_status_turns[i] = turns;
        else if (remove & bit) u->tactical_status_turns[i] = 0;
    }
}

static aow_combatant_t build_combatant(const aow_sim_t *s, const aow_sim_unit_t *u, bool defending, bool has_charge)
{
    aow_combatant_t c = {0};
    c.stats = u->stats; c.stats.hp = u->hp; c.stats.mp = u->mp;
    int morale_mod = 0;
    bool is_undead = aow_sim_unit_is_undead(s, u);
    const aow_sim_player_t *owner_p = NULL;
    for (size_t pi = 0; pi < s->player_count; ++pi)
        if (s->players[pi].id == u->owner) { owner_p = &s->players[pi]; break; }
    if (aow_sim_global_spell_active(s, "harmony")) morale_mod += 15;
    if (aow_sim_global_spell_active(s, "hatred") && (!owner_p || owner_p->alignment != AOW_ALIGN_PURE_EVIL)) morale_mod -= 15;
    bool enemy_life_mastery = false, enemy_death_mastery = false;
    for (size_t pi = 0; pi < s->player_count; ++pi) {
        if (!s->players[pi].alive || s->players[pi].id == u->owner) continue;
        if (aow_sim_player_has_named_spell(s, &s->players[pi], "life mastery")) enemy_life_mastery = true;
        if (aow_sim_player_has_named_spell(s, &s->players[pi], "death mastery")) enemy_death_mastery = true;
    }
    if (enemy_life_mastery && is_undead) morale_mod -= 15;
    if (s->battle.active) {
        const aow_tactical_battle_t *bt = &s->battle;
        unsigned u_side = 2;
        aow_sim_pos_t u_pos = {0};
        bool found_u = false;
        for (unsigned sd = 0; sd < 2 && !found_u; ++sd) {
            const aow_tactical_stack_t *list[AOW_SIM_REINFORCEMENTS_MAX + 1];
            unsigned rc = sd ? bt->defender_reinforcement_count : bt->attacker_reinforcement_count;
            size_t tn = 0;
            list[tn++] = sd ? &bt->defender : &bt->attacker;
            for (unsigned ri = 0; ri < rc && ri < AOW_SIM_REINFORCEMENTS_MAX; ++ri)
                list[tn++] = sd ? &bt->defender_reinforcements[ri] : &bt->attacker_reinforcements[ri];
            for (size_t j = 0; j < tn && !found_u; ++j) {
                for (unsigned i = 0; i < list[j]->unit_count; ++i) {
                    if (list[j]->unit_ids[i] == u->id) {
                        u_side = sd;
                        u_pos = list[j]->positions[i];
                        found_u = true;
                        break;
                    }
                }
            }
        }
        if (found_u) {
            bool has_leadership = false, has_fear = false;
            bool fear_immune = is_undead || ability(s, u, "fearless") ||
                               aow_sim_unit_is_machine(s, u) || ability(s, u, "mind immunity");
            for (unsigned sd = 0; sd < 2; ++sd) {
                const aow_tactical_stack_t *list[AOW_SIM_REINFORCEMENTS_MAX + 1];
                unsigned rc = sd ? bt->defender_reinforcement_count : bt->attacker_reinforcement_count;
                size_t tn = 0;
                list[tn++] = sd ? &bt->defender : &bt->attacker;
                for (unsigned ri = 0; ri < rc && ri < AOW_SIM_REINFORCEMENTS_MAX; ++ri)
                    list[tn++] = sd ? &bt->defender_reinforcements[ri] : &bt->attacker_reinforcements[ri];
                for (size_t j = 0; j < tn; ++j) {
                    for (unsigned i = 0; i < list[j]->unit_count; ++i) {
                        uint32_t oid = list[j]->unit_ids[i];
                        if (oid == u->id) continue;
                        if (aow_hex_distance((aow_hex_t){u_pos.x, u_pos.y},
                                             (aow_hex_t){list[j]->positions[i].x, list[j]->positions[i].y}) != 1u) continue;
                        const aow_sim_unit_t *ov = NULL;
                        for (size_t ui = 0; ui < s->unit_count; ++ui)
                            if (s->units[ui].id == oid) { ov = &s->units[ui]; break; }
                        if (!ov || ov->hp <= 0) continue;
                        if (sd == u_side && !has_leadership &&
                            (ability(s, ov, "leadership") || ability(s, ov, "command")))
                            has_leadership = true;
                        else if (sd != u_side && !fear_immune && !has_fear &&
                                 ability(s, ov, "cause fear"))
                            has_fear = true;
                    }
                }
            }
            if (has_leadership) morale_mod += 10;
            if (has_fear) morale_mod -= 20;
        }
    }
    int morale = aow_unit_morale(u->morale, morale_mod, 0, false);
    int mod = morale <= 20 ? -2 : morale <= 40 ? -1 : 0;
    aow_unit_stats_t rb = aow_combat_rank_bonuses((int32_t)u->rank);
    uint32_t status = u->tactical_status;
    int blessing = ((status & AOW_TC_ST_BLESSED) != 0) - ((status & AOW_TC_ST_CURSED) != 0);
    int mastery_atk = 0, mastery_def = 0, mastery_res = 0;
    uint32_t mastery_prot = 0;
    if (owner_p && aow_sim_player_has_named_spell(s, owner_p, "life mastery")) {
        mastery_atk += 1; mastery_def += 1; mastery_res += 1;
    }
    if (enemy_death_mastery && !is_undead) {
        mastery_atk -= 1; mastery_def -= 1; mastery_res -= 1;
    }
    if (owner_p && aow_sim_player_has_named_spell(s, owner_p, "earth mastery")) {
        mastery_def += 2; mastery_prot |= AOW_DAMAGE_PHYSICAL;
    }
    uint32_t u_dmg = 0, u_imm = 0, u_prot = 0, u_weak = 0;
    aow_sim_unit_effective_elemental_flags(s, u, &u_dmg, &u_imm, &u_prot, &u_weak);
    if (owner_p && aow_sim_player_has_named_spell(s, owner_p, "fire mastery")) {
        mastery_prot |= AOW_DAMAGE_FIRE;
        if (u_dmg & AOW_DAMAGE_FIRE) mastery_atk += 2;
    }
    if (owner_p && aow_sim_player_has_named_spell(s, owner_p, "water mastery")) {
        mastery_prot |= (AOW_DAMAGE_COLD | AOW_DAMAGE_FIRE);
    }
    c.stats.attack = clamp_int32((int64_t)c.stats.attack + rb.attack + blessing + mastery_atk);
    c.stats.defense = clamp_int32((int64_t)c.stats.defense + rb.defense + blessing + mastery_def + mod +
                                 (defending ? 2 : 0) + (status & AOW_TC_ST_STONE_SKIN ? 3 : 0));
    c.stats.damage = clamp_int32((int64_t)c.stats.damage + rb.damage + blessing);
    c.stats.resistance = clamp_int32((int64_t)c.stats.resistance + rb.resistance + blessing + mastery_res + mod);
    c.damage_types = u_dmg;
    c.protections = u_prot | mastery_prot; c.immunities = u_imm; c.weaknesses = u_weak;
    c.strike_mp = u->mp; c.can_retaliate = !disabled(u);
    c.extra_strike = ability(s,u,"extra strike"); c.first_strike = ability(s,u,"first strike");
    c.charge = has_charge && ability(s,u,"charge"); c.parry = ability(s,u,"parry");
    c.polearm = ability(s,u,"polearm"); c.backstab = ability(s,u,"backstab");
    c.max_hp = u->max_hp;
    c.dragon_slaying = ability(s,u,"dragon slaying");
    c.holy_champion = ability_matching(s,u,"holy champion","unholy champion");
    c.unholy_champion = ability(s,u,"unholy champion");
    c.life_steal = ability(s,u,"life steal");
    c.is_dragon = ability_matching(s,u,"dragon","slaying");
    c.is_machine = aow_sim_unit_is_machine(s, u);
    if (u->def_index >= 0 && s->rules && (size_t)u->def_index < s->rules->unit_count) {
        int32_t align = s->rules->units[u->def_index].alignment;
        c.is_good = align == AOW_ALIGN_PURE_GOOD || align == AOW_ALIGN_GOOD;
        c.is_evil = align == AOW_ALIGN_EVIL || align == AOW_ALIGN_PURE_EVIL;
    }
    return c;
}

aow_combatant_t aow_sim_build_combatant(const aow_sim_t *s, const aow_sim_unit_t *u,
                                       bool defending, bool has_charge)
{
    if (!s || !u) return (aow_combatant_t){0};
    return build_combatant(s, u, defending, has_charge);
}

uint32_t aow_sim_breath_damage_types(const aow_sim_t *s, const aow_sim_unit_t *a, uint32_t fallback)
{
    if (!s || !a) return fallback ? fallback : AOW_DAMAGE_PHYSICAL;
    return breath_damage_types(s, a, fallback);
}

uint32_t aow_sim_ranged_damage_types(const aow_sim_t *s, const aow_sim_unit_t *a,
                                     uint64_t distance, uint32_t fallback)
{
    if (!s || !a) return fallback ? fallback : AOW_DAMAGE_PHYSICAL;
    return ranged_damage_types(s, a, distance, fallback);
}

bool aow_sim_unit_can_ranged_attack(const aow_sim_t *s, const aow_sim_unit_t *u, uint64_t distance)
{
    return s && u && distance > 0 && ranged_ability(s, u, distance);
}

static size_t team(aow_tactical_battle_t *b, unsigned side, aow_tactical_stack_t **out)
{
    size_t n = 0; out[n++] = side ? &b->defender : &b->attacker;
    unsigned count = side ? b->defender_reinforcement_count : b->attacker_reinforcement_count;
    for (unsigned i = 0; i < count && i < AOW_SIM_REINFORCEMENTS_MAX; ++i)
        out[n++] = side ? &b->defender_reinforcements[i] : &b->attacker_reinforcements[i];
    return n;
}

static size_t team_const(const aow_tactical_battle_t *b, unsigned side,
                         const aow_tactical_stack_t **out)
{
    size_t n = 0;
    out[n++] = side ? &b->defender : &b->attacker;
    unsigned count = side ? b->defender_reinforcement_count : b->attacker_reinforcement_count;
    const aow_tactical_stack_t *reserves = side ? b->defender_reinforcements : b->attacker_reinforcements;
    for (unsigned i = 0; i < count && i < AOW_SIM_REINFORCEMENTS_MAX; ++i)
        out[n++] = &reserves[i];
    return n;
}

static const aow_sim_unit_t *find_participant_const(const aow_sim_t *s, uint32_t id,
                                                    unsigned *side, aow_sim_pos_t *pos)
{
    for (unsigned team_side = 0; team_side < 2; ++team_side) {
        const aow_tactical_stack_t *list[AOW_SIM_REINFORCEMENTS_MAX + 1];
        size_t n = team_const(&s->battle, team_side, list);
        for (size_t j = 0; j < n; ++j) {
            const aow_tactical_stack_t *st = list[j];
            for (unsigned i = 0; i < st->unit_count && i < AOW_SIM_STACK_MAX; ++i) {
                if (st->unit_ids[i] != id) continue;
                size_t index = unit_index(s, id);
                if (index >= s->unit_count) return NULL;
                *side = team_side;
                *pos = st->positions[i];
                return &s->units[index];
            }
        }
    }
    return NULL;
}

static bool in_bounds(aow_sim_pos_t p)
{
    return p.x >= 0 && p.x < AOW_SIM_TACTICAL_WIDTH &&
           p.y >= 0 && p.y < AOW_SIM_TACTICAL_HEIGHT;
}

static aow_hex_t hex(aow_sim_pos_t p)
{
    return (aow_hex_t){p.x, p.y};
}

static int tile_index(aow_sim_pos_t p)
{
    return p.y * AOW_SIM_TACTICAL_WIDTH + p.x;
}

static int32_t hex_dir_between(int32_t fx, int32_t fy, int32_t tx, int32_t ty)
{
    for (int d = 0; d < 6; ++d) {
        aow_hex_t nb = aow_hex_neighbor((aow_hex_t){fx, fy}, (aow_hex_direction_t)d);
        if (nb.x == tx && nb.y == ty) return d;
    }
    if (tx < fx) return ty < fy ? AOW_HEX_NW : AOW_HEX_SW;
    if (tx > fx) return ty < fy ? AOW_HEX_NE : AOW_HEX_SE;
    return ty < fy ? AOW_HEX_N : AOW_HEX_S;
}
static aow_sim_pos_t tile_pos(int index)
{
    return (aow_sim_pos_t){index % AOW_SIM_TACTICAL_WIDTH, index / AOW_SIM_TACTICAL_WIDTH, 0};
}

static bool intact_wall(const aow_tactical_battle_t *b, aow_sim_pos_t p)
{
    return in_bounds(p) && (b->obstacle[p.y][p.x] & WALL_FLAGS) && b->wall_hp_grid[p.y][p.x] > 0;
}

static bool wall_los_blocked(aow_hex_t tile, const aow_tactical_battle_t *b)
{
    return intact_wall(b, (aow_sim_pos_t){tile.x, tile.y, 0});
}

static bool wall_los_callback(aow_hex_t tile, void *userdata)
{
    return wall_los_blocked(tile, userdata);
}

static int wall_cover_penalty(const aow_tactical_battle_t *b, aow_sim_pos_t from, aow_sim_pos_t to)
{
    if (b->wall_hp <= 0) return 0;
    return aow_hex_line_of_sight(hex(from), hex(to), wall_los_callback, (void *)b) ? 0 : 2;
}

static void deploy_component(const aow_tactical_battle_t *b, int mw, int mh,
                             aow_sim_pos_t start, bool ignore_walls, bool component[TILE_COUNT])
{
    int queue[TILE_COUNT], head = 0, tail = 0;
    component[tile_index(start)] = true;
    queue[tail++] = tile_index(start);
    while (head < tail) {
        aow_sim_pos_t cur = tile_pos(queue[head++]);
        for (int dir = 0; dir < 6; ++dir) {
            aow_hex_t next = aow_hex_neighbor((aow_hex_t){cur.x, cur.y}, (aow_hex_direction_t)dir);
            aow_sim_pos_t p = {next.x, next.y, 0};
            if (p.x < 0 || p.x >= mw || p.y < 0 || p.y >= mh || (!ignore_walls && intact_wall(b, p)) ||
                (b->obstacle[p.y][p.x] & AOW_TC_OBS_IMPASSABLE)) continue;
            int t = tile_index(p);
            if (!component[t]) { component[t] = true; queue[tail++] = t; }
        }
    }
}

static void compute_deploy_zones(const aow_tactical_battle_t *b, int mw, int mh,
                                 bool allowed[2][TILE_COUNT])
{
    bool any_wall = false, exterior[TILE_COUNT] = {false}, open_to_edge[TILE_COUNT] = {false};
    int wall_y_min = mh, wall_y_max = -1, wall_x_min = mw, wall_x_max = -1, wall_count = 0;
    for (int y = 0; y < mh; ++y) for (int x = 0; x < mw; ++x) {
        if (!intact_wall(b, (aow_sim_pos_t){x, y, 0})) continue;
        any_wall = true;
        ++wall_count;
        if (y < wall_y_min) wall_y_min = y;
        if (y > wall_y_max) wall_y_max = y;
        if (x < wall_x_min) wall_x_min = x;
        if (x > wall_x_max) wall_x_max = x;
    }
    int queue[TILE_COUNT], head = 0, tail = 0;
    for (int y = 0; y < mh; ++y) for (int x = 0; x < mw; ++x) {
        aow_sim_pos_t p = {x, y, 0};
        int t = tile_index(p);
        if ((x == 0 || y == 0 || x == mw - 1 || y == mh - 1) && !intact_wall(b, p) &&
            !(b->obstacle[p.y][p.x] & AOW_TC_OBS_IMPASSABLE)) {
            exterior[t] = true;
            queue[tail++] = t;
        }
    }
    while (head < tail) {
        aow_sim_pos_t cur = tile_pos(queue[head++]);
        for (int dir = 0; dir < 6; ++dir) {
            aow_hex_t next = aow_hex_neighbor((aow_hex_t){cur.x, cur.y}, (aow_hex_direction_t)dir);
            aow_sim_pos_t p = {next.x, next.y, 0};
            if (p.x < 0 || p.x >= mw || p.y < 0 || p.y >= mh || intact_wall(b, p) ||
                (b->obstacle[p.y][p.x] & AOW_TC_OBS_IMPASSABLE)) continue;
            int t = tile_index(p);
            if (!exterior[t]) { exterior[t] = true; queue[tail++] = t; }
        }
    }
    head = tail = 0;
    for (int y = 0; y < mh; ++y) for (int x = 0; x < mw; ++x) {
        aow_sim_pos_t p = {x, y, 0};
        int t = tile_index(p);
        if ((x == 0 || y == 0 || x == mw - 1 || y == mh - 1) &&
            !(b->obstacle[y][x] & AOW_TC_OBS_IMPASSABLE)) {
            open_to_edge[t] = true;
            queue[tail++] = t;
        }
    }
    while (head < tail) {
        aow_sim_pos_t cur = tile_pos(queue[head++]);
        for (int dir = 0; dir < 6; ++dir) {
            aow_hex_t next = aow_hex_neighbor((aow_hex_t){cur.x, cur.y}, (aow_hex_direction_t)dir);
            aow_sim_pos_t p = {next.x, next.y, 0};
            if (p.x < 0 || p.x >= mw || p.y < 0 || p.y >= mh ||
                (b->obstacle[p.y][p.x] & AOW_TC_OBS_IMPASSABLE)) continue;
            int t = tile_index(p);
            if (!open_to_edge[t]) { open_to_edge[t] = true; queue[tail++] = t; }
        }
    }
    bool has_interior = false, has_edge_open = false;
    for (int y = 0; y < mh; ++y) for (int x = 0; x < mw; ++x) {
        aow_sim_pos_t p = {x, y, 0};
        int t = tile_index(p);
        bool open = !intact_wall(b, p) && !(b->obstacle[y][x] & AOW_TC_OBS_IMPASSABLE);
        if (open && open_to_edge[t]) has_edge_open = true;
        if (open && !exterior[t] && open_to_edge[t]) has_interior = true;
    }
    for (int t = 0; t < TILE_COUNT; ++t) allowed[0][t] = allowed[1][t] = false;
    if (has_interior) {
        for (int t = 0; t < TILE_COUNT; ++t) {
            aow_sim_pos_t q = tile_pos(t);
            bool open = q.x < mw && q.y < mh && !intact_wall(b, q) &&
                        !(b->obstacle[q.y][q.x] & AOW_TC_OBS_IMPASSABLE);
            allowed[0][t] = open && exterior[t];
            allowed[1][t] = open && !exterior[t] && open_to_edge[t];
        }
    } else {
        bool use_open_to_edge = has_edge_open;
        aow_sim_pos_t atk = b->attacker.positions[0], def = b->defender.positions[0];
        if (b->attacker.unit_count > 0 && b->defender.unit_count > 0 &&
            in_bounds(atk) && in_bounds(def) && atk.x < mw && atk.y < mh &&
            def.x < mw && def.y < mh && !intact_wall(b, atk) && !intact_wall(b, def) &&
            !(b->obstacle[atk.y][atk.x] & AOW_TC_OBS_IMPASSABLE) &&
            !(b->obstacle[def.y][def.x] & AOW_TC_OBS_IMPASSABLE)) {
            bool atk_comp[TILE_COUNT] = {false}, def_comp[TILE_COUNT] = {false};
            bool ignoring_walls[TILE_COUNT] = {false};
            deploy_component(b, mw, mh, atk, true, ignoring_walls);
            deploy_component(b, mw, mh, atk, false, atk_comp);
            if (ignoring_walls[tile_index(def)] && !atk_comp[tile_index(def)]) {
                deploy_component(b, mw, mh, def, false, def_comp);
                for (int t = 0; t < TILE_COUNT; ++t) {
                    aow_sim_pos_t q = tile_pos(t);
                    bool open = q.x < mw && q.y < mh && !intact_wall(b, q) &&
                                !(b->obstacle[q.y][q.x] & AOW_TC_OBS_IMPASSABLE);
                    allowed[0][t] = open && (!use_open_to_edge || open_to_edge[t]) && atk_comp[t];
                    allowed[1][t] = open && (!use_open_to_edge || open_to_edge[t]) && def_comp[t];
                }
                return;
            }
        }
        for (int t = 0; t < TILE_COUNT; ++t) {
            aow_sim_pos_t q = tile_pos(t);
            bool open = q.x < mw && q.y < mh && !intact_wall(b, q) &&
                        !(b->obstacle[q.y][q.x] & AOW_TC_OBS_IMPASSABLE) &&
                        (!use_open_to_edge || open_to_edge[t]);
            if (any_wall && wall_count >= 2 && wall_y_min == wall_y_max && wall_y_min > 0 && wall_y_max + 1 < mh) {
                allowed[0][t] = open && q.y > wall_y_max;
                allowed[1][t] = open && q.y < wall_y_min;
            } else if (wall_count >= 2 && wall_x_min == wall_x_max && wall_x_min > 0 && wall_x_max + 1 < mw) {
                allowed[0][t] = open && q.x > wall_x_max;
                allowed[1][t] = open && q.x < wall_x_min;
            } else {
                allowed[0][t] = open;
                allowed[1][t] = open;
            }
        }
    }
}

static bool airborne(const aow_sim_t *s, const aow_sim_unit_t *u)
{
    return (u->movement & AOW_MOVE_FLY) || ability(s, u, "flying") || ability(s, u, "floating");
}

static bool bypasses_walls(const aow_sim_t *s, const aow_sim_unit_t *u, bool air)
{
    return air || ability(s, u, "wall climbing") || ability(s, u, "phase") ||
           ability(s, u, "teleport") || ability(s, u, "pass wall") || ability(s, u, "ethereal");
}

static int hex_elevation_bonus(const aow_tactical_battle_t *b, aow_sim_pos_t from, aow_sim_pos_t to)
{
    if (!b->has_map || !b->map.level_count || !b->map.levels[0].hexes) return 0;
    const aow_map_level_t *lvl = &b->map.levels[0];
    if (from.x < 0 || from.y < 0 || from.x >= lvl->width || from.y >= lvl->height ||
        to.x < 0 || to.y < 0 || to.x >= lvl->width || to.y >= lvl->height) return 0;
    int fe = lvl->hexes[(size_t)from.y * (size_t)lvl->width + (size_t)from.x].elevation;
    int te = lvl->hexes[(size_t)to.y * (size_t)lvl->width + (size_t)to.x].elevation;
    return fe > te ? 1 : 0;
}

static int terrain_cover_penalty(const aow_tactical_battle_t *b, aow_sim_pos_t to)
{
    if (!in_bounds(to)) return 0;
    if ((b->obstacle[to.y][to.x] & ROUGH_FLAG) ||
        b->terrain[to.y][to.x] == 2 || b->terrain[to.y][to.x] == 3)
        return 1;
    return 0;
}

aow_sim_combat_preview_t aow_sim_combat_preview(const aow_sim_t *s, uint32_t actor_id, uint32_t target_id)
{
    aow_sim_combat_preview_t out = {0};
    if (!s || !s->battle.active) return out;

    unsigned as = 0, ds = 0;
    aow_sim_pos_t ap = {0}, dp = {0};
    const aow_sim_unit_t *a = find_participant_const(s, actor_id, &as, &ap);
    const aow_sim_unit_t *d = find_participant_const(s, target_id, &ds, &dp);
    if (!a || !d || a->hp <= 0 || d->hp <= 0 || as == ds) return out;

    uint64_t dist = aow_hex_distance(hex(ap), hex(dp));
    if (!dist) return out;

    out.valid = true;
    out.is_ranged = dist > 1;
    out.can_attack = (s->battle.result == AOW_COMBAT_ONGOING) &&
                     (as == s->battle.active_side) && !a->acted && !disabled(a) &&
                     (!out.is_ranged || !s->rules || ranged_ability(s, a, dist));

    aow_combatant_t ac = build_combatant(s, a, a->guarding, a->moved);
    aow_combatant_t dc = build_combatant(s, d, d->guarding, d->moved);
    ac.stats.attack = clamp_int32((int64_t)ac.stats.attack + hex_elevation_bonus(&s->battle, ap, dp));
    int64_t bonus = (ac.dragon_slaying && dc.is_dragon ? 3 : 0) +
                    (ac.holy_champion && dc.is_evil ? 2 : 0) +
                    (ac.unholy_champion && dc.is_good ? 2 : 0);

    if (!out.is_ranged) {
        const aow_tactical_stack_t *list[AOW_SIM_REINFORCEMENTS_MAX + 1];
        size_t n = team_const(&s->battle, as, list);
        bool flank = false;
        for (size_t j = 0; j < n && !flank; ++j) {
            const aow_tactical_stack_t *st = list[j];
            for (unsigned i = 0; i < st->unit_count && i < AOW_SIM_STACK_MAX; ++i) {
                size_t index = unit_index(s, st->unit_ids[i]);
                if (index >= s->unit_count) continue;
                const aow_sim_unit_t *v = &s->units[index];
                if (v != a && v->hp > 0 && aow_hex_distance(hex(st->positions[i]), hex(dp)) == 1) {
                    flank = true;
                    break;
                }
            }
        }
        if (flank) ac.stats.attack = clamp_int32((int64_t)ac.stats.attack + 1);

        int64_t atk = (int64_t)ac.stats.attack + bonus - (dc.parry ? 2 : 0);
        int64_t dmg = (int64_t)ac.stats.damage + bonus + (ac.charge && !dc.polearm ? 2 : 0) +
                      (ac.backstab && !dc.can_retaliate ? 2 : 0);
        out.attack = clamp_preview_stat(atk);
        out.defense = clamp_preview_stat(dc.stats.defense);
        out.damage = clamp_int32(dmg);
        out.damage_types = ac.damage_types;
    } else {
        int32_t m_atk = 0, m_dmg = 0;
        aow_combat_marksmanship_bonus(marksmanship_level(s, a), &m_atk, &m_dmg);
        int32_t penalty = (int32_t)(dist / 4) + wall_cover_penalty(&s->battle, ap, dp) +
                          terrain_cover_penalty(&s->battle, dp);
        out.attack = clamp_int32((int64_t)ac.stats.attack + m_atk + bonus - penalty);
        out.defense = dc.stats.defense;
        out.damage = clamp_int32((int64_t)ac.stats.damage + m_dmg + bonus);
        out.damage_types = ranged_damage_types(s, a, dist, ac.damage_types);
    }

    uint32_t surviving = out.damage_types & ~dc.immunities;
    out.is_immune = surviving == 0;
    out.is_protected = !out.is_immune && (surviving & ~dc.protections) == 0;
    out.is_weak = !out.is_immune && (surviving & dc.weaknesses) != 0;
    if (!out.is_immune && out.damage > 0) {
        int32_t hits = 0, min_d = INT32_MAX, max_d = 0;
        for (uint32_t r = 0; r < 20; ++r) {
            int32_t rolled = aow_combat_damage_for_roll(out.damage, out.attack, out.defense, r);
            if (rolled <= 0) continue;
            int32_t half = rolled / 2 + rolled % 2;
            if (out.is_protected && !out.is_weak) rolled = half;
            else if (out.is_weak && !out.is_protected) rolled = clamp_int32((int64_t)rolled + half);
            ++hits;
            if (rolled < min_d) min_d = rolled;
            if (rolled > max_d) max_d = rolled;
        }
        out.hit_pct = hits * 5;
        out.min_damage = hits ? min_d : 0;
        out.max_damage = max_d;
    }

    return out;
}

static int tile_cost(const aow_tactical_battle_t *b, aow_sim_pos_t p, bool land, bool water, bool walls)
{
    if (!in_bounds(p)) return 0;
    unsigned flags = b->obstacle[p.y][p.x];
    if ((flags & AOW_TC_OBS_IMPASSABLE) || (!walls && intact_wall(b, p)) ||
        ((flags & AOW_TC_OBS_WATER) ? !water : !land)) return 0;
    return flags & (ROUGH_FLAG | AOW_TC_OBS_WATER) ? 3 : 2;
}

static bool navigates_water(const aow_sim_t *s, const aow_sim_unit_t *u, bool air)
{
    return air || (u->movement & AOW_MOVE_SWIM) || ability(s, u, "swimming") ||
           ability(s, u, "amphibious");
}

static bool navigates_land(const aow_sim_t *s, const aow_sim_unit_t *u, bool air)
{
    return air ||
           (u->movement & (AOW_MOVE_WALK | AOW_MOVE_FORESTRY | AOW_MOVE_CAVE |
                           AOW_MOVE_MOUNTAIN | AOW_MOVE_LAVA | AOW_MOVE_TUNNEL)) != 0 ||
           ability(s, u, "amphibious") || !(u->movement & AOW_MOVE_SWIM);
}

/* Collect occupancy and locate the actor in the same pass. */
static const aow_sim_unit_t *combat_positions(const aow_sim_t *s, uint32_t actor,
                                               aow_sim_pos_t *origin, bool occupied[TILE_COUNT])
{
    const aow_tactical_battle_t *b = &s->battle;
    const aow_sim_unit_t *found = NULL;
    for (unsigned side = 0; side < 2; ++side) {
        const aow_tactical_stack_t *main = side ? &b->defender : &b->attacker;
        const aow_tactical_stack_t *reserves = side ? b->defender_reinforcements : b->attacker_reinforcements;
        unsigned count = side ? b->defender_reinforcement_count : b->attacker_reinforcement_count;
        for (unsigned j = 0; j <= count && j <= AOW_SIM_REINFORCEMENTS_MAX; ++j) {
            const aow_tactical_stack_t *st = j ? &reserves[j - 1] : main;
            for (unsigned i = 0; i < st->unit_count && i < AOW_SIM_STACK_MAX; ++i) {
                size_t ix = unit_index(s, st->unit_ids[i]);
                aow_sim_pos_t p = st->positions[i];
                if (ix == s->unit_count || s->units[ix].hp <= 0 || !in_bounds(p)) continue;
                if (s->units[ix].id == actor) {
                    if (origin) *origin = p;
                    found = &s->units[ix];
                } else {
                    occupied[tile_index(p)] = true;
                }
            }
        }
    }
    return found;
}

bool aow_sim_combat_find_path(const aow_sim_t *s, uint32_t actor, aow_sim_pos_t goal,
                              aow_sim_path_t *out)
{
    if (!out) return false;
    *out = (aow_sim_path_t){0};
    if (!s || !s->battle.active || !in_bounds(goal)) return false;
    bool occupied[TILE_COUNT] = {false};
    aow_sim_pos_t origin = {0};
    const aow_sim_unit_t *u = combat_positions(s, actor, &origin, occupied);
    if (!u) return false;
    int start = tile_index(origin), end = tile_index(goal);
    if (start == end) return true;
    if (occupied[end]) return false;
    bool air = airborne(s, u);
    bool land = navigates_land(s, u, air), water = navigates_water(s, u, air), walls = bypasses_walls(s, u, air);
    if (!tile_cost(&s->battle, goal, land, water, walls)) return false;

    int parent[TILE_COUNT], next[TILE_COUNT];
    for (int i = 0; i < TILE_COUNT; ++i) parent[i] = -1;
    parent[start] = start;
    next[start] = -1;
    int heads[7] = {start, -1, -1, -1, -1, -1, -1};
    int tails[7] = {start, -1, -1, -1, -1, -1, -1};
    int pending = 1;
    /* Entry cost depends only on the destination, so first discovery is optimal. */
    for (unsigned cost = 0; pending; ++cost) {
        unsigned bucket = cost % 7;
        while (heads[bucket] >= 0) {
            int current = heads[bucket];
            heads[bucket] = next[current];
            if (heads[bucket] < 0) tails[bucket] = -1;
            --pending;
            if (current == end) {
                size_t count = 0;
                for (int i = end; i != start; i = parent[i]) ++count;
                aow_sim_pos_t *steps = aow_calloc(count, sizeof *steps);
                if (!steps) return false;
                size_t at = count;
                for (int i = end; i != start; i = parent[i]) steps[--at] = tile_pos(i);
                *out = (aow_sim_path_t){steps, count, cost};
                return true;
            }
            for (unsigned dir = 0; dir < 6; ++dir) {
                aow_hex_t h = aow_hex_neighbor(hex(tile_pos(current)), (aow_hex_direction_t)dir);
                aow_sim_pos_t p = {h.x, h.y, 0};
                int step = step_mp_cost(tile_cost(&s->battle, p, land, water, walls), u->tactical_status);
                if (!step) continue;
                int i = tile_index(p);
                if (occupied[i] || parent[i] >= 0) continue;
                parent[i] = current;
                unsigned to = (cost + (unsigned)step) % 7;
                if (tails[to] >= 0) next[tails[to]] = i;
                else heads[to] = i;
                tails[to] = i;
                next[i] = -1;
                ++pending;
            }
        }
    }
    return false;
}
static aow_sim_unit_t *participant(aow_sim_t *s, uint32_t id, unsigned *side, aow_sim_pos_t **pos)
{
    aow_tactical_stack_t *list[AOW_SIM_REINFORCEMENTS_MAX + 1];
    for (unsigned t = 0; t < 2; ++t) {
        size_t n = team(&s->battle, t, list);
        for (size_t j = 0; j < n; ++j) for (unsigned i = 0; i < list[j]->unit_count && i < AOW_SIM_STACK_MAX; ++i)
            if (list[j]->unit_ids[i] == id) { if (side) *side = t; if (pos) *pos = &list[j]->positions[i]; return unit(s,id); }
    }
    return NULL;
}
static unsigned living(aow_sim_t *s, unsigned side)
{
    aow_tactical_stack_t *list[AOW_SIM_REINFORCEMENTS_MAX + 1]; unsigned count = 0;
    size_t n = team(&s->battle, side, list);
    for (size_t j = 0; j < n; ++j) for (unsigned i = 0; i < list[j]->unit_count; ++i) {
        aow_sim_unit_t *u = unit(s,list[j]->unit_ids[i]); if (u && u->hp > 0) ++count;
    }
    return count;
}
static void fill_stack(aow_sim_t *s, aow_tactical_stack_t *out, const aow_sim_stack_t *in,
                       unsigned dir, int shift)
{
    out->stack_id = in->id;
    for (unsigned i = 0; i < in->unit_count && i < AOW_SIM_STACK_MAX; ++i) {
        uint32_t ix = in->unit_indices[i]; if (ix >= s->unit_count || s->units[ix].hp <= 0) continue;
        unsigned k = out->unit_count++;
        out->unit_ids[k] = s->units[ix].id;
        out->positions[k] = (aow_sim_pos_t){aow_sim_def_pos[dir][k].x, aow_sim_def_pos[dir][k].y + shift, 0};
    }
}
static bool deploy_stack(aow_sim_t *s, const aow_tactical_battle_t *b, bool occupied[TILE_COUNT],
                         aow_tactical_stack_t *out, const bool allowed[TILE_COUNT], unsigned pass)
{
    for (unsigned k = 0; k < out->unit_count; ++k) {
        aow_sim_unit_t *u = unit(s, out->unit_ids[k]);
        aow_sim_pos_t p = out->positions[k];
        bool air = airborne(s, u), land = navigates_land(s, u, air), water = navigates_water(s, u, air), walls = bypasses_walls(s, u, air);
        if ((air ? 3u : walls ? 2u : water ? 1u : 0u) != pass) continue;
        if (!in_bounds(p) || !allowed[tile_index(p)] || occupied[tile_index(p)] || !tile_cost(b, p, land, water, walls)) {
            uint64_t best = UINT64_MAX;
            aow_sim_pos_t preferred = p;
            for (unsigned phase = 0; phase < 2 && best == UINT64_MAX; ++phase) {
                for (int j = 0; j < TILE_COUNT; ++j) {
                    aow_sim_pos_t q = tile_pos(j);
                    unsigned flags = b->obstacle[q.y][q.x];
                    bool special = air ? (flags & (AOW_TC_OBS_WATER | WALL_FLAGS)) != 0 :
                                   walls ? (flags & WALL_FLAGS) != 0 :
                                   water && (flags & AOW_TC_OBS_WATER) != 0;
                    if (!occupied[j] && allowed[j] && (phase || special) && tile_cost(b, q, land, water, walls) > 0) {
                        uint64_t distance = aow_hex_distance(hex(preferred), hex(q));
                        if (distance < best) { best = distance; p = q; }
                    }
                }
            }
            if (best == UINT64_MAX) return false;
        }
        occupied[tile_index(p)] = true;
        out->positions[k] = p;
    }
    return true;
}

typedef struct {
    aow_sim_pos_t *position;
    aow_sim_pos_t preferred;
    bool land, water, walls;
    const bool *allowed;
} deployment_unit_t;

static bool augment_deployment(const aow_tactical_battle_t *b, deployment_unit_t *units,
                               int u, int owner[TILE_COUNT], bool seen[TILE_COUNT])
{
    int nearest = -1;
    uint64_t best = UINT64_MAX;
    for (int t = 0; t < TILE_COUNT; ++t) {
        aow_sim_pos_t p = tile_pos(t);
        if (seen[t] || owner[t] >= 0 || !units[u].allowed[t] || !tile_cost(b, p, units[u].land, units[u].water, units[u].walls)) continue;
        uint64_t distance = aow_hex_distance(hex(units[u].preferred), hex(p));
        if (distance < best) { best = distance; nearest = t; }
    }
    if (nearest >= 0) { owner[nearest] = u; return true; }
    for (int t = 0; t < TILE_COUNT; ++t) {
        aow_sim_pos_t p = tile_pos(t);
        if (seen[t] || !units[u].allowed[t] || !tile_cost(b, p, units[u].land, units[u].water, units[u].walls)) continue;
        seen[t] = true;
        if (owner[t] < 0 || augment_deployment(b, units, owner[t], owner, seen)) {
            owner[t] = u;
            return true;
        }
    }
    return false;
}

static bool match_deployment(aow_sim_t *s, aow_tactical_battle_t *b,
                             aow_sim_pos_t preferred[2][AOW_SIM_REINFORCEMENTS_MAX + 1][AOW_SIM_STACK_MAX],
                             const bool allowed[2][TILE_COUNT])
{
    deployment_unit_t units[2 * TEAM_MAX];
    int owner[TILE_COUNT];
    size_t count = 0;
    for (unsigned side = 0; side < 2; ++side) {
        aow_tactical_stack_t *list[AOW_SIM_REINFORCEMENTS_MAX + 1];
        size_t stacks = team(b, side, list);
        for (size_t j = 0; j < stacks; ++j) for (unsigned k = 0; k < list[j]->unit_count; ++k) {
            aow_sim_unit_t *u = unit(s, list[j]->unit_ids[k]);
            bool air = airborne(s, u);
            units[count++] = (deployment_unit_t){&list[j]->positions[k], preferred[side][j][k],
                                                navigates_land(s, u, air), navigates_water(s, u, air), bypasses_walls(s, u, air), allowed[side]};
        }
    }
    for (int t = 0; t < TILE_COUNT; ++t) owner[t] = -1;
    for (size_t i = 0; i < count; ++i) {
        bool seen[TILE_COUNT] = {false};
        if (!augment_deployment(b, units, (int)i, owner, seen)) return false;
    }
    for (int t = 0; t < TILE_COUNT; ++t)
        if (owner[t] >= 0) *units[owner[t]].position = tile_pos(t);
    return true;
}
static void award(aow_sim_t *s, aow_sim_unit_t *u, int xp)
{
    if (!u || u->hp <= 0) return;
    if (xp > 0 && u->xp > INT32_MAX - xp) u->xp = INT32_MAX;
    else u->xp += xp;
    int32_t rank_base = 10;
    if (s && s->rules && u->def_index >= 0 && (size_t)u->def_index < s->rules->unit_count) {
        int32_t tier = s->rules->units[u->def_index].tier;
        if (tier > 0) rank_base = 10 + tier * 5;
    }
    aow_unit_rank_t rank = (aow_unit_rank_t)aow_combat_rank_for_xp(u->xp, rank_base);
    if (rank > u->rank) {
        int bonus = aow_combat_rank_bonuses((int32_t)rank).hp -
                    aow_combat_rank_bonuses((int32_t)u->rank).hp;
        u->max_hp += bonus; u->hp += bonus; u->rank = rank;
    }
    if (u->hero_index >= 0 && (size_t)u->hero_index < s->hero_count) {
        aow_sim_hero_award_xp(s, u->owner, (aow_sim_pos_t){u->x, u->y, u->level},
                              &s->heroes[u->hero_index], xp);
    }
}
static void log_event(aow_tactical_battle_t *b, const aow_sim_cmd_t *c, int value)
{
    if (b->log_count >= AOW_SIM_COMBAT_LOG_MAX) { memmove(b->log,b->log+1,(AOW_SIM_COMBAT_LOG_MAX-1)*sizeof b->log[0]); b->log_count = AOW_SIM_COMBAT_LOG_MAX-1; }
    b->log[b->log_count++] = (aow_combat_log_entry_t){b->round,c->actor_id,c->target_id,value,(uint32_t)c->kind};
}

static int wall_strength(aow_wall_type_t type)
{
    return type == AOW_WALL_STONE ? 13 : type == AOW_WALL_WOOD ? 7 : 0;
}

static void breach_wall(aow_tactical_battle_t *b, int x, int y)
{
    uint8_t flags = b->obstacle[y][x] & WALL_FLAGS;
    b->obstacle[y][x] |= (uint8_t)(flags << BREACHED_WALL_SHIFT);
    b->obstacle[y][x] &= (uint8_t)~WALL_FLAGS;
}

static void sync_wall_summary(aow_tactical_battle_t *b)
{
    int min_live_hp = INT_MAX, max_cell = 0;
    bool any_breached = false;
    for (int y = 0; y < AOW_SIM_TACTICAL_HEIGHT; ++y)
        for (int x = 0; x < AOW_SIM_TACTICAL_WIDTH; ++x) {
            if (b->wall_max_hp_grid[y][x] <= 0) continue;
            if (b->wall_hp_grid[y][x] <= 0) {
                breach_wall(b, x, y);
                any_breached = true;
            } else {
                if (b->wall_hp_grid[y][x] < min_live_hp) min_live_hp = b->wall_hp_grid[y][x];
            }
            if (b->wall_max_hp_grid[y][x] > max_cell) max_cell = b->wall_max_hp_grid[y][x];
        }
    b->wall_max_hp = max_cell;
    b->wall_breached = any_breached || min_live_hp == INT_MAX;
    b->wall_hp = (min_live_hp == INT_MAX) ? 0 : min_live_hp;
}

static void init_wall(aow_tactical_battle_t *b, int x, int y, uint8_t flag, int max_hp, int cur_hp)
{
    b->wall_max_hp_grid[y][x] = (uint8_t)max_hp;
    b->wall_hp_grid[y][x] = (int16_t)cur_hp;
    if (cur_hp > 0)
        b->obstacle[y][x] = (uint8_t)((b->obstacle[y][x] &
            ~(WALL_FLAGS | ROUGH_FLAG | (WALL_FLAGS << BREACHED_WALL_SHIFT))) | (flag & WALL_FLAGS));
    else breach_wall(b, x, y);
}

static uint8_t wall_flag(uint32_t class_id)
{
    switch (class_id) {
    case 0x00220504: case 0x00220505: return AOW_TC_OBS_WALL;
    case 0x00220506: case 0x00220507: return AOW_TC_OBS_GATE;
    default: return AOW_TC_OBS_NONE;
    }
}

static uint8_t terrain_flags(const aow_map_hex_t *h)
{
    if (h->overlay_class_id == 0x0002016a || (!h->overlay_class_id && h->overlay_id == 3))
        return AOW_TC_OBS_IMPASSABLE;
    switch (h->terrain_class_id) {
    case 0x0002073d: case 0x00220597: return AOW_TC_OBS_WATER;
    case 0x00020557: case 0x00020170: case 0x0022052a: case 0x00220512:
        return AOW_TC_OBS_IMPASSABLE;
    case 0x00220136: case 0x00220166: return ROUGH_FLAG;
    case 0:
        switch (h->terrain_id) {
        case 0: case 10: case 14: return AOW_TC_OBS_WATER;
        case 7: case 8: case 9: case 11: case 15: return AOW_TC_OBS_IMPASSABLE;
        case 3: case 5: case 6: case 13: return ROUGH_FLAG;
        default: break;
        }
        break;
    default: break;
    }
    return h->overlay_class_id == 0x00020168 || h->elevation > 0 ||
           (!h->overlay_class_id && h->overlay_id > 0 && h->overlay_id != 5) ? ROUGH_FLAG : 0;
}

static void init_battlefield(aow_tactical_battle_t *b, const aow_map_t *map,
                             const aow_map_hex_t *ground)
{
    const aow_map_level_t *level = map && map->level_count ? &map->levels[0] : NULL;
    bool has_wall = false;
    int hp = wall_strength(b->wall_type);
    if (level && level->hexes) {
        for (int y = 0; y < AOW_SIM_TACTICAL_HEIGHT; ++y)
            for (int x = 0; x < AOW_SIM_TACTICAL_WIDTH; ++x)
                if (x >= level->width || y >= level->height)
                    b->obstacle[y][x] = AOW_TC_OBS_IMPASSABLE;
        for (int y = 0; y < level->height && y < AOW_SIM_TACTICAL_HEIGHT; ++y)
            for (int x = 0; x < level->width && x < AOW_SIM_TACTICAL_WIDTH; ++x) {
                const aow_map_hex_t *h = &level->hexes[y * level->width + x];
                b->terrain[y][x] = (uint8_t)h->terrain_id;
                b->obstacle[y][x] = terrain_flags(h);
                uint8_t flag = wall_flag(h->terrain_class_id);
                if (!flag) flag = wall_flag(h->overlay_class_id);
                if (flag) {
                    int strength = hp ? hp : wall_strength(AOW_WALL_WOOD);
                    init_wall(b, x, y, flag, strength, strength);
                    has_wall = true;
                }
            }
    } else if (ground) {
        uint8_t gf = terrain_flags(ground);
        if (gf & AOW_TC_OBS_IMPASSABLE) gf = ROUGH_FLAG;
        memset(b->terrain, (uint8_t)ground->terrain_id, sizeof b->terrain);
        memset(b->obstacle, gf, sizeof b->obstacle);
    }
    for (size_t i = 0; map && i < map->structure_count; ++i) {
        const aow_map_structure_t *st = &map->structures[i];
        if (st->level != 0) continue;
        if (!in_bounds((aow_sim_pos_t){st->x, st->y, st->level})) continue;
        uint8_t flag = wall_flag(st->class_id);
        if (!flag && st->kind == AOW_STRUCTURE_OTHER) {
            if (contains_name(st->name, "gate") || contains_name(st->name, "wall door"))
                flag = AOW_TC_OBS_GATE;
            else if (contains_name(st->name, "wall")) flag = AOW_TC_OBS_WALL;
        }
        if (flag) {
            int strength = wall_strength(st->walls);
            strength = strength ? strength : hp ? hp : wall_strength(AOW_WALL_WOOD);
            init_wall(b, st->x, st->y, flag, strength, strength);
            has_wall = true;
        } else if (st->class_id == 0x0022052a || st->class_id == 0x00220512) {
            b->obstacle[st->y][st->x] |= AOW_TC_OBS_IMPASSABLE;
        }
    }
    if (!has_wall && hp) {
        int mw = (level && level->hexes && level->width > 0 && level->width < AOW_SIM_TACTICAL_WIDTH)
                     ? level->width : AOW_SIM_TACTICAL_WIDTH;
        int mh = (level && level->hexes && level->height > 0 && level->height < AOW_SIM_TACTICAL_HEIGHT)
                     ? level->height : AOW_SIM_TACTICAL_HEIGHT;
        int wy = mh > 30 ? 30 : mh / 2;
        int mid_x = mw > 37 ? 32 : mw / 2;
        int x0 = mid_x > 5 ? mid_x - 5 : 0;
        int x1 = mid_x + 5 < mw ? mid_x + 5 : mw - 1;
        for (int x = x0; x <= x1; ++x)
            init_wall(b, x, wy, x == mid_x ? AOW_TC_OBS_GATE : AOW_TC_OBS_WALL, hp, hp);
    }
    sync_wall_summary(b);
}

static void apply_hex_overlay(aow_tactical_battle_t *b, uint8_t ov)
{
    if (ov == AOW_HEX_OV_NONE) return;
    for (int y = 0; y < AOW_SIM_TACTICAL_HEIGHT; ++y)
        for (int x = 0; x < AOW_SIM_TACTICAL_WIDTH; ++x) {
            if ((b->obstacle[y][x] & AOW_TC_OBS_IMPASSABLE) || b->wall_max_hp_grid[y][x] > 0) continue;
            switch (ov) {
            case AOW_HEX_OV_ICE:
                b->obstacle[y][x] &= (uint8_t)~AOW_TC_OBS_WATER;
                b->terrain[y][x] = 4;
                break;
            case AOW_HEX_OV_BARREN:
                if (!(b->obstacle[y][x] & AOW_TC_OBS_WATER)) {
                    b->terrain[y][x] = 3;
                    b->obstacle[y][x] |= ROUGH_FLAG;
                }
                break;
            case AOW_HEX_OV_FERTILE:
            case AOW_HEX_OV_HOLY:
                if (!(b->obstacle[y][x] & AOW_TC_OBS_WATER)) {
                    b->terrain[y][x] = 1;
                    b->obstacle[y][x] &= (uint8_t)~ROUGH_FLAG;
                }
                break;
            case AOW_HEX_OV_UNHOLY:
                if (!(b->obstacle[y][x] & AOW_TC_OBS_WATER)) {
                    b->terrain[y][x] = 6;
                    b->obstacle[y][x] |= ROUGH_FLAG;
                }
                break;
            case AOW_HEX_OV_POISON:
                if (!(b->obstacle[y][x] & AOW_TC_OBS_WATER)) {
                    b->terrain[y][x] = 5;
                    b->obstacle[y][x] |= ROUGH_FLAG;
                }
                break;
            default: break;
            }
        }
}

static bool combat_begin_internal(aow_sim_t *s, uint32_t attacker_stack, uint32_t defender_stack,
                                  const aow_map_t *map, bool replace_existing)
{
    if (!s) return false;
    if (replace_existing) {
        if (!s->battle.active || s->battle.has_map || s->battle.round != 1 ||
            s->battle.log_count != 0 || !map || !map->level_count || !map->levels[0].hexes) return false;
    } else if (s->battle.active) return false;
    aow_sim_stack_t *a = stack(s,attacker_stack), *d = stack(s,defender_stack);
    if (!a || !d || a->owner == d->owner) return false;
    bool al = false, dl = false;
    for (unsigned i=0;i<a->unit_count && i<AOW_SIM_STACK_MAX;++i) if (a->unit_indices[i]<s->unit_count && s->units[a->unit_indices[i]].hp>0) al=true;
    for (unsigned i=0;i<d->unit_count && i<AOW_SIM_STACK_MAX;++i) if (d->unit_indices[i]<s->unit_count && s->units[d->unit_indices[i]].hp>0) dl=true;
    if (!al || !dl) return false;
    aow_tactical_battle_t pending = {0};
    aow_tactical_battle_t *b = &pending;
    b->combat_id = replace_existing ? s->battle.combat_id : s->next_combat_id;
    b->has_map = map && map->level_count && map->levels[0].hexes;
    b->attacker_player=a->owner; b->defender_player=d->owner; b->round=1; b->result=AOW_COMBAT_ONGOING;
    aow_sim_city_t *c = city_at(s, d);
    if (replace_existing && s->battle.wall_type != AOW_WALL_NONE) b->wall_type = s->battle.wall_type;
    else if (c) b->wall_type = c->walls;
    init_battlefield(b, map, aow_map_hex_at(&s->map, d->x, d->y, d->level));
    if (s->hex_overlays && d->level >= 0 && d->level < s->map.level_count && d->level < AOW_MAP_MAX_LEVELS) {
        const aow_map_level_t *dlvl = &s->map.levels[d->level];
        if (d->x >= 0 && d->y >= 0 && d->x < dlvl->width && d->y < dlvl->height) {
            size_t off = 0;
            for (int32_t z = 0; z < d->level; ++z)
                off += (size_t)s->map.levels[z].width * (size_t)s->map.levels[z].height;
            size_t cell = off + (size_t)d->y * (size_t)dlvl->width + (size_t)d->x;
            if (cell < s->hex_count) apply_hex_overlay(b, s->hex_overlays[cell]);
        }
    }
    if (c && c->walls != AOW_WALL_NONE) {
        int base_hp = wall_strength(c->walls);
        for (int y = 0; y < AOW_SIM_TACTICAL_HEIGHT; ++y)
            for (int x = 0; x < AOW_SIM_TACTICAL_WIDTH; ++x) {
                if (b->wall_max_hp_grid[y][x] > 0) {
                    int seg_max = b->wall_max_hp_grid[y][x] < base_hp ? base_hp : b->wall_max_hp_grid[y][x];
                    int cur_hp = c->wall_cell_count > 0 ? seg_max : (c->wall_hp <= 0 ? 0 : (c->wall_hp < seg_max ? c->wall_hp : seg_max));
                    init_wall(b, x, y, b->obstacle[y][x] & WALL_FLAGS, seg_max, cur_hp);
                }
            }
    }
    if (c && c->wall_cells) {
        for (size_t i = 0; i < c->wall_cell_count; ++i) {
            unsigned x = c->wall_cells[i].x, y = c->wall_cells[i].y;
            if (x >= AOW_SIM_TACTICAL_WIDTH || y >= AOW_SIM_TACTICAL_HEIGHT || !b->wall_max_hp_grid[y][x]) continue;
            uint8_t layout_flag = b->obstacle[y][x] & WALL_FLAGS;
            if (!layout_flag) layout_flag = (b->obstacle[y][x] >> BREACHED_WALL_SHIFT) & WALL_FLAGS;
            if ((c->wall_cells[i].flags & WALL_FLAGS) != layout_flag) continue;
            if (c->wall_cells[i].max_hp > 0) b->wall_max_hp_grid[y][x] = c->wall_cells[i].max_hp;
            int hp = c->wall_cells[i].hp;
            if (hp < 0) hp = 0;
            if (hp > b->wall_max_hp_grid[y][x]) hp = b->wall_max_hp_grid[y][x];
            init_wall(b, (int)x, (int)y, c->wall_cells[i].flags & WALL_FLAGS, b->wall_max_hp_grid[y][x], hp);
        }
    }
    const aow_map_level_t *lvl = map && map->level_count ? &map->levels[0] : NULL;
    int mw = (lvl && lvl->hexes && lvl->width > 0 && lvl->width < AOW_SIM_TACTICAL_WIDTH) ? lvl->width : AOW_SIM_TACTICAL_WIDTH;
    int mh = (lvl && lvl->hexes && lvl->height > 0 && lvl->height < AOW_SIM_TACTICAL_HEIGHT) ? lvl->height : AOW_SIM_TACTICAL_HEIGHT;
    sync_wall_summary(b);
    bool occupied[TILE_COUNT] = {false};
    fill_stack(s,&b->attacker,a,3,4); fill_stack(s,&b->defender,d,0,0);
    for (size_t i=0;i<s->stack_count;++i) { aow_sim_stack_t *r=&s->stacks[i];
        if (r==a || r==d || !r->unit_count || r->level!=d->level || aow_hex_distance((aow_hex_t){r->x,r->y},(aow_hex_t){d->x,d->y})!=1) continue;
        bool atk_side = r->owner==a->owner || (players_allied(s,a->owner,r->owner) && !players_allied(s,d->owner,r->owner));
        bool def_side = !atk_side && (r->owner==d->owner || (players_allied(s,d->owner,r->owner) && !players_allied(s,a->owner,r->owner)));
        aow_tactical_stack_t *dst_r = NULL;
        unsigned n = 0;
        if (atk_side && b->attacker_reinforcement_count<AOW_SIM_REINFORCEMENTS_MAX) { n=b->attacker_reinforcement_count++; dst_r=&b->attacker_reinforcements[n]; fill_stack(s,dst_r,r,(n+1)%6,6+(int)n*2); }
        else if (def_side && b->defender_reinforcement_count<AOW_SIM_REINFORCEMENTS_MAX) { n=b->defender_reinforcement_count++; dst_r=&b->defender_reinforcements[n]; fill_stack(s,dst_r,r,(n+1)%6,-4-(int)n*2); }
        if (dst_r) {
            int32_t rdir = hex_dir_between(d->x, d->y, r->x, r->y);
            int off = (int)(n % 3);
            for (unsigned k = 0; k < dst_r->unit_count; ++k) {
                int rx = mw / 2, ry = mh / 2;
                switch (rdir) {
                case AOW_HEX_N:  rx = mw / 2 - 3 + (int)k; ry = 2 + off; break;
                case AOW_HEX_S:  rx = mw / 2 - 3 + (int)k; ry = mh - 3 - off; break;
                case AOW_HEX_NE: rx = mw - 3 - off; ry = mh / 3 - 2 + (int)k; break;
                case AOW_HEX_SE: rx = mw - 3 - off; ry = (mh * 2) / 3 - 2 + (int)k; break;
                case AOW_HEX_NW: rx = 2 + off; ry = mh / 3 - 2 + (int)k; break;
                case AOW_HEX_SW: rx = 2 + off; ry = (mh * 2) / 3 - 2 + (int)k; break;
                default: break;
                }
                if (rx < 0) rx = 0;
                if (rx >= mw) rx = mw - 1;
                if (ry < 0) ry = 0;
                if (ry >= mh) ry = mh - 1;
                dst_r->positions[k] = (aow_sim_pos_t){rx, ry, 0};
            }
        }
    }
    if (!map || !map->level_count || !map->levels[0].hexes) {
        bool has_water = false, has_land_unit = false, has_swim_only = false;
        for (int y = 0; y < AOW_SIM_TACTICAL_HEIGHT; ++y)
            for (int x = 0; x < AOW_SIM_TACTICAL_WIDTH; ++x)
                if ((b->obstacle[y][x] & AOW_TC_OBS_WATER) != 0) has_water = true;
        for (unsigned side = 0; side < 2; ++side) {
                aow_tactical_stack_t *list[AOW_SIM_REINFORCEMENTS_MAX + 1];
                size_t count = team(b, side, list);
                for (size_t j = 0; j < count; ++j)
                    for (unsigned i = 0; i < list[j]->unit_count; ++i) {
                        aow_sim_unit_t *u = unit(s, list[j]->unit_ids[i]);
                        if (u && u->hp > 0) {
                            bool air = airborne(s, u);
                            bool water = navigates_water(s, u, air);
                            bool land = navigates_land(s, u, air);
                            if (!water) has_land_unit = true;
                            if (!land) has_swim_only = true;
                        }
                    }
        }
        if (has_water && has_land_unit) {
                for (int y = 0; y < AOW_SIM_TACTICAL_HEIGHT; ++y)
                    for (int x = 0; x < AOW_SIM_TACTICAL_WIDTH; ++x)
                        if ((!has_swim_only || x < AOW_SIM_TACTICAL_WIDTH / 2) &&
                            (b->obstacle[y][x] & AOW_TC_OBS_WATER)) {
                            b->obstacle[y][x] = (uint8_t)((b->obstacle[y][x] & ~AOW_TC_OBS_WATER) | ROUGH_FLAG);
                            b->terrain[y][x] = 1;
                        }
        } else if (!has_water && has_swim_only) {
            for (int y = 0; y < AOW_SIM_TACTICAL_HEIGHT; ++y)
                for (int x = 0; x < AOW_SIM_TACTICAL_WIDTH; ++x)
                    if ((!has_land_unit || x >= AOW_SIM_TACTICAL_WIDTH / 2) &&
                        !(b->obstacle[y][x] & (WALL_FLAGS | AOW_TC_OBS_IMPASSABLE))) {
                        b->obstacle[y][x] = (uint8_t)((b->obstacle[y][x] & ~ROUGH_FLAG) | AOW_TC_OBS_WATER);
                        b->terrain[y][x] = 0;
                    }
        }
    }
    bool allowed[2][TILE_COUNT];
    compute_deploy_zones(b, mw, mh, allowed);
    aow_sim_pos_t preferred[2][AOW_SIM_REINFORCEMENTS_MAX + 1][AOW_SIM_STACK_MAX];
    for (unsigned side = 0; side < 2; ++side) {
        aow_tactical_stack_t *list[AOW_SIM_REINFORCEMENTS_MAX + 1];
        size_t count = team(b, side, list);
        for (size_t j = 0; j < count; ++j)
            memcpy(preferred[side][j], list[j]->positions, sizeof list[j]->positions);
    }
    for (unsigned pass = 0; pass < 4; ++pass) for (unsigned side = 0; side < 2; ++side) {
        aow_tactical_stack_t *list[AOW_SIM_REINFORCEMENTS_MAX + 1];
        size_t count = team(b, side, list);
        for (size_t j = 0; j < count; ++j)
            if (!deploy_stack(s, b, occupied, list[j], allowed[side], pass)) {
                if (!match_deployment(s, b, preferred, (const bool (*)[TILE_COUNT])allowed)) {
                    bool fallback[2][TILE_COUNT];
                    for (size_t t = 0; t < TILE_COUNT; ++t) {
                        fallback[0][t] = allowed[0][t];
                        fallback[1][t] = !intact_wall(b, tile_pos(t));
                    }
                    if (!match_deployment(s, b, preferred, (const bool (*)[TILE_COUNT])fallback)) {
                        for (int t = 0; t < TILE_COUNT; ++t) fallback[0][t] = fallback[1][t];
                        if (!match_deployment(s, b, preferred, (const bool (*)[TILE_COUNT])fallback)) {
                            for (size_t t = 0; t < TILE_COUNT; ++t) fallback[0][t] = fallback[1][t] = true;
                            if (!match_deployment(s, b, preferred, (const bool (*)[TILE_COUNT])fallback)) goto deployment_failed;
                        }
                    }
                }
                goto deployment_complete;
            }
    }
deployment_complete:
    if (c) {
        size_t new_unique = 0;
        for (int y = 0; y < AOW_SIM_TACTICAL_HEIGHT; ++y)
            for (int x = 0; x < AOW_SIM_TACTICAL_WIDTH; ++x) {
                if (b->wall_max_hp_grid[y][x] <= 0) continue;
                uint8_t flags = b->obstacle[y][x] & WALL_FLAGS;
                if (!flags) flags = (uint8_t)((b->obstacle[y][x] >> BREACHED_WALL_SHIFT) & WALL_FLAGS);
                size_t i = 0;
                while (i < c->wall_cell_count &&
                       (c->wall_cells[i].x != x || c->wall_cells[i].y != y ||
                        (c->wall_cells[i].flags & WALL_FLAGS) != flags)) ++i;
                if (i == c->wall_cell_count) ++new_unique;
            }
        size_t need = c->wall_cell_count + new_unique;
        if (need > c->wall_cell_cap) {
            aow_city_wall_cell_t *next = aow_calloc(need, sizeof *next);
            if (!next) goto deployment_failed;
            if (c->wall_cell_count) memcpy(next, c->wall_cells, c->wall_cell_count * sizeof *next);
            aow_free(c->wall_cells);
            c->wall_cells = next;
            c->wall_cell_cap = need;
        }
    }
    if (s->battle.has_map) aow_map_free(&s->battle.map);
    b->active = true;
    s->battle = pending;
    b = &s->battle;
    if (!replace_existing) ++s->next_combat_id;
    for (unsigned side = 0; side < 2; ++side) {
        aow_tactical_stack_t *list[AOW_SIM_REINFORCEMENTS_MAX + 1];
        size_t count = team(b, side, list);
        for (size_t j = 0; j < count; ++j) for (unsigned i = 0; i < list[j]->unit_count; ++i) {
            aow_sim_unit_t *u = unit(s, list[j]->unit_ids[i]);
            if (u) { clear_status(u); u->mp = u->max_mp; u->acted = false; u->waiting = false; u->guarding = false; u->moved = false; }
        }
    }
    b->state_hash=aow_sim_combat_hash(b); (void)aow_sim_trigger_autosave(s); return true;
deployment_failed:
    if (b->has_map) aow_map_free(&b->map);
    return false;
}

bool aow_sim_combat_begin(aow_sim_t *s, uint32_t attacker_stack, uint32_t defender_stack, const aow_map_t *map)
{
    return combat_begin_internal(s, attacker_stack, defender_stack, map, false);
}

bool aow_sim_combat_apply_arena(aow_sim_t *s, const aow_map_t *map)
{
    if (!s || !s->battle.active) return false;
    return combat_begin_internal(s, s->battle.attacker.stack_id, s->battle.defender.stack_id, map, true);
}
static void advance(aow_sim_t *s)
{
    aow_tactical_stack_t *list[AOW_SIM_REINFORCEMENTS_MAX+1]; unsigned side=s->battle.active_side;
    size_t n=team(&s->battle,side,list); bool all=true;
    for(size_t j=0;j<n;++j) for(unsigned i=0;i<list[j]->unit_count;++i) { aow_sim_unit_t *u=unit(s,list[j]->unit_ids[i]); if(u && u->hp>0 && !u->acted && !u->waiting) all=false; }
    if (!all) return;
    bool waiting=false;
    for(size_t j=0;j<n;++j) for(unsigned i=0;i<list[j]->unit_count;++i) { aow_sim_unit_t *u=unit(s,list[j]->unit_ids[i]); if(u && u->hp>0 && u->waiting && !u->acted) { u->waiting=false; waiting=true; } }
    if(waiting) return;
    unsigned next_side = 1 - side;
    n = team(&s->battle, side, list);
    for (size_t j = 0; j < n; ++j) for (unsigned i = 0; i < list[j]->unit_count; ++i) {
        aow_sim_unit_t *u = unit(s, list[j]->unit_ids[i]);
        if (!u) continue;
        u->aoo_used = false;
        if (u->tactical_status & AOW_TC_ST_POISONED) aow_combat_apply_damage(&u->hp, 2);
        for (size_t k = 0; k < sizeof u->tactical_status_turns; ++k)
            if (u->tactical_status_turns[k] && --u->tactical_status_turns[k] == 0)
                u->tactical_status &= ~(UINT32_C(1) << k);
    }
    s->battle.active_side = next_side;
    s->battle.active_unit_index = 0;
    if (side == 1) ++s->battle.round;
    n = team(&s->battle, next_side, list);
    for (size_t j = 0; j < n; ++j) for (unsigned i = 0; i < list[j]->unit_count; ++i) {
        aow_sim_unit_t *u = unit(s, list[j]->unit_ids[i]);
        if (!u || u->hp <= 0) continue;
        u->acted = u->waiting = u->guarding = u->moved = false;
        u->mp = u->max_mp;
        if (ability(s, u, "regeneration") && u->hp < u->max_hp) {
            int32_t r = u->max_hp - u->hp;
            u->hp += r > 2 ? 2 : r;
        }
    }
}
static void mind_control_unit(aow_sim_t *s, aow_tactical_battle_t *b, unsigned as, unsigned ds,
                              aow_sim_unit_t *a, aow_sim_unit_t *d)
{
    aow_tactical_stack_t *alist[AOW_SIM_REINFORCEMENTS_MAX+1], *dlist[AOW_SIM_REINFORCEMENTS_MAX+1];
    size_t an=team(b,as,alist), dn=team(b,ds,dlist);
    aow_tactical_stack_t *ts_a=NULL, *ts_d=NULL;
    unsigned d_slot=0;
    for(size_t j=0;j<an && !ts_a;++j) for(unsigned i=0;i<alist[j]->unit_count;++i)
        if(alist[j]->unit_ids[i]==a->id) { ts_a=alist[j]; break; }
    for(size_t j=0;j<dn && !ts_d;++j) for(unsigned i=0;i<dlist[j]->unit_count;++i)
        if(dlist[j]->unit_ids[i]==d->id) { ts_d=dlist[j]; d_slot=i; break; }
    aow_sim_stack_t *st_a=ts_a?stack(s,ts_a->stack_id):NULL;
    aow_sim_stack_t *st_d=ts_d?stack(s,ts_d->stack_id):NULL;
    if(ts_a && ts_d && st_a && st_d && ts_a->unit_count<AOW_SIM_STACK_MAX && st_a->unit_count<AOW_SIM_STACK_MAX) {
        aow_sim_pos_t pos_d=ts_d->positions[d_slot];
        for(unsigned i=d_slot+1;i<ts_d->unit_count;++i) {
            ts_d->unit_ids[i-1]=ts_d->unit_ids[i];
            ts_d->positions[i-1]=ts_d->positions[i];
        }
        ts_d->unit_count--;
        ts_a->unit_ids[ts_a->unit_count]=d->id;
        ts_a->positions[ts_a->unit_count++]=pos_d;
        size_t dix=unit_index(s,d->id);
        for(unsigned i=0;i<st_d->unit_count;++i) {
            if(st_d->unit_indices[i]==dix) {
                for(unsigned k=i+1;k<st_d->unit_count;++k) st_d->unit_indices[k-1]=st_d->unit_indices[k];
                st_d->unit_count--;
                break;
            }
        }
        st_a->unit_indices[st_a->unit_count++]=(uint32_t)dix;
        d->owner=a->owner; d->stack_id=st_a->id;
        d->x=st_a->x; d->y=st_a->y; d->level=st_a->level;
        d->acted=true;
    } else {
        update_status(d,AOW_TC_ST_PARALYZED,0,3);
    }
}
static int damage(aow_sim_t *s, const aow_combatant_t *a, aow_sim_unit_t *target, int penalty)
{
    aow_combatant_t d=build_combatant(s,target,target->guarding,false);
    int64_t bonus=(a->dragon_slaying && d.is_dragon ? 3 : 0) +
              (a->holy_champion && d.is_evil ? 2 : 0) +
              (a->unholy_champion && d.is_good ? 2 : 0);
    int64_t atk=(int64_t)a->stats.attack-penalty;
    int64_t dmg=a->stats.damage;
    atk+=bonus; dmg+=bonus;
    if(atk<INT32_MIN) atk=INT32_MIN;
    if(atk>INT32_MAX) atk=INT32_MAX;
    if(dmg<INT32_MIN) dmg=INT32_MIN;
    if(dmg>INT32_MAX) dmg=INT32_MAX;
    int amount=aow_combat_roll_damage(&s->rng,(int32_t)dmg,(int32_t)atk,d.stats.defense,a->damage_types,d.immunities,d.protections,d.weaknesses);
    return aow_combat_apply_damage(&target->hp,amount);
}
static bool run_breath_cone(aow_sim_t *s, aow_tactical_battle_t *b, aow_sim_unit_t *a,
                            unsigned ds, const aow_combatant_t *ac, aow_sim_pos_t ap,
                            aow_sim_pos_t dp, int32_t *out_value)
{
    uint64_t dist=aow_hex_distance((aow_hex_t){ap.x,ap.y},(aow_hex_t){dp.x,dp.y});
    aow_hex_t tiles[32]; aow_hex_direction_t dir=AOW_HEX_N; uint64_t best=UINT64_MAX;
    for(int k=0;k<6;++k) {
        aow_hex_t probe[32];
        size_t n=aow_combat_breath_mask((aow_hex_t){ap.x,ap.y},(aow_hex_direction_t)k,probe,32);
        for(size_t i=0;i<n && i<32;++i) {
            uint64_t x=aow_hex_distance(probe[i],(aow_hex_t){dp.x,dp.y});
            if(x<best) { best=x; dir=(aow_hex_direction_t)k; }
        }
    }
    if (best != 0) return false;
    size_t n=aow_combat_breath_mask((aow_hex_t){ap.x,ap.y},dir,tiles,32);
    aow_combatant_t breath_ac = *ac;
    breath_ac.damage_types = breath_damage_types(s, a, ac->damage_types);
    aow_tactical_stack_t *list[AOW_SIM_REINFORCEMENTS_MAX+1];
    size_t count=team(b,ds,list);
    int64_t total = 0;
    for(size_t j=0;j<count;++j) for(unsigned i=0;i<list[j]->unit_count;++i) {
        aow_sim_unit_t *v=unit(s,list[j]->unit_ids[i]);
        aow_sim_pos_t p=list[j]->positions[i];
        if(!v || v->hp<=0) continue;
        for(size_t k=0;k<n && k<32;++k) if(tiles[k].x==p.x && tiles[k].y==p.y) {
            int hit=damage(s,&breath_ac,v,(int)(dist/4)+wall_cover_penalty(b,ap,p));
            total+=hit;
            if(hit) award(s,a,v->hp<=0?20:5);
            break;
        }
    }
    *out_value = clamp_int32(total);
    return true;
}
bool aow_sim_combat_step(aow_sim_t *s, const aow_sim_cmd_t *cmd)
{
    if(!s || !cmd || !s->battle.active || s->battle.result!=AOW_COMBAT_ONGOING) return false;
    aow_tactical_battle_t *b=&s->battle; unsigned as=0,ds=0; aow_sim_pos_t *ap=NULL,*dp=NULL;
    aow_sim_unit_t *a=participant(s,cmd->actor_id,&as,&ap), *d=participant(s,cmd->target_id,&ds,&dp); int value=0;
    int32_t active_owner = b->active_side == 0 ? b->attacker_player : b->defender_player;
    if (cmd->kind == AOW_CMD_TACTICAL_RETREAT) {
        if (cmd->player != active_owner) return false;
        if (cmd->actor_id != AOW_SIM_NO_ID &&
            (!a || a->hp <= 0 || as != b->active_side ||
             (a->owner != cmd->player && !players_allied(s, cmd->player, a->owner))))
            return false;
        log_event(b, cmd, 0);
        return aow_sim_combat_end(s, AOW_COMBAT_FLED);
    }
    if(!a || a->hp<=0 || as!=b->active_side || a->acted ||
       (cmd->player!=a->owner && !(cmd->player==active_owner && players_allied(s,active_owner,a->owner)))) return false;
    switch(cmd->kind) {
    case AOW_CMD_TACTICAL_MOVE: {
        aow_sim_pos_t to=cmd->destination;
        if(disabled(a) || !in_bounds(to)) return false;
        aow_sim_path_t path={0};
        bool reachable=aow_sim_combat_find_path(s,a->id,to,&path);
        if(!reachable || !path.total_cost || path.total_cost > (uint64_t)(a->mp > 0 ? a->mp : 0)) {
            aow_free(path.steps);
            aow_turn_progress_t p = {ap->x, ap->y, 0, a->mp, a->id, 0};
            (void)aow_sim_gate_step_guard(s, p, p, false, false);
            return false;
        }
        bool air=airborne(s,a), land=navigates_land(s,a,air), water=navigates_water(s,a,air), walls=bypasses_walls(s,a,air);
        bool provoke=!air && !ability(s,a,"teleport") && !ability(s,a,"disengage");
        aow_tactical_stack_t *list[AOW_SIM_REINFORCEMENTS_MAX+1]; size_t n=team(b,1-as,list);
        aow_sim_pos_t cur=*ap;
        for(size_t step=0;step<path.count;++step) {
            aow_sim_pos_t next=path.steps[step];
            if(provoke) for(size_t j=0;j<n && a->hp>0;++j) for(unsigned i=0;i<list[j]->unit_count && a->hp>0;++i) {
                aow_sim_unit_t *e=unit(s,list[j]->unit_ids[i]);
                if(!e || e->hp<=0 || disabled(e) || e->aoo_used || aow_hex_distance(hex(cur),hex(list[j]->positions[i]))!=1 ||
                   aow_hex_distance(hex(next),hex(list[j]->positions[i]))<=1) continue;
                e->aoo_used=true; aow_combatant_t ec=build_combatant(s,e,e->guarding,false);
                int hit = damage(s, &ec, a, 0); if (hit > 0) award(s, e, a->hp <= 0 ? 20 : 5);
            }
            if(a->hp<=0) break;
            if(next.x!=cur.x || next.y!=cur.y) a->facing=hex_dir_between(cur.x,cur.y,next.x,next.y);
            a->mp -= step_mp_cost(tile_cost(b,next,land,water,walls), a->tactical_status);
            cur=next; a->moved=true; ++value;
        }
        *ap=cur;
        aow_free(path.steps); break;
    }
    case AOW_CMD_TACTICAL_ATTACK: {
        if(disabled(a)) return false;
        aow_sim_pos_t wall=cmd->destination;
        bool attack_wall=cmd->argument==1 || cmd->argument==3;
        if(cmd->argument==1) {
            wall=(aow_sim_pos_t){-1,-1,0};
            uint64_t nearest=UINT64_MAX;
            for(int y=0;y<AOW_SIM_TACTICAL_HEIGHT;++y) for(int x=0;x<AOW_SIM_TACTICAL_WIDTH;++x) {
                aow_sim_pos_t candidate={x,y,0};
                if(!intact_wall(b,candidate)) continue;
                uint64_t distance=aow_hex_distance(hex(*ap),hex(candidate));
                if(distance<nearest) { nearest=distance; wall=candidate; }
            }
            if(wall.x<0) attack_wall=false;
        } else if(cmd->argument==3 && (!in_bounds(wall) || !intact_wall(b,wall))) return false;
        if(attack_wall) {
            uint64_t wdist = aow_hex_distance((aow_hex_t){ap->x, ap->y}, (aow_hex_t){wall.x, wall.y});
            if (wdist > 1 && s->rules && !ranged_ability(s, a, wdist) && !is_ranged_siege(s, a)) return false;
            if (wall.x != ap->x || wall.y != ap->y)
                a->facing = hex_dir_between(ap->x, ap->y, wall.x, wall.y);
            bool siege = is_siege_attacker(s, a);
            int32_t wdmg = siege ? clamp_int32((int64_t)a->stats.damage + 4) :
                (a->stats.damage > 1 ? a->stats.damage / 2 : 1);
            int32_t watk = siege ? clamp_int32((int64_t)a->stats.attack + 3) : a->stats.attack;
            int32_t wdef = siege ? 0 : (b->wall_type == AOW_WALL_STONE ? 2 : 1);
            uint32_t wtype = AOW_DAMAGE_WALL |
                (siege ? AOW_DAMAGE_PHYSICAL : (a->damage_types ? a->damage_types : AOW_DAMAGE_PHYSICAL));
            value=aow_combat_roll_damage(&s->rng,wdmg,watk,wdef,wtype,0,0,0);
            int hp=b->wall_hp_grid[wall.y][wall.x]-value; b->wall_hp_grid[wall.y][wall.x]=(int16_t)(hp>0?hp:0);
            if(hp<=0) breach_wall(b, wall.x, wall.y);
            sync_wall_summary(b);
            aow_sim_city_t *bc=city_at(s,stack(s,b->defender.stack_id));
            if(bc && as==0 && a->hp>0) {
                uint32_t ench=bc->named_enchantments | (uint32_t)bc->enchantments;
                aow_combatant_t ac = build_combatant(s, a, a->guarding, false);
                if(ench & AOW_CITY_WALL_OF_FIRE) {
                    int fhit = aow_combat_roll_damage(&s->rng, 2, 5, ac.stats.defense, AOW_DAMAGE_FIRE,
                                                      ac.immunities, ac.protections, ac.weaknesses);
                    if(fhit>0) (void)aow_combat_apply_damage(&a->hp,fhit);
                }
                if((ench & AOW_CITY_WALL_OF_THORNS) && a->hp>0) {
                    int thit = aow_combat_roll_damage(&s->rng, 2, 5, ac.stats.defense, AOW_DAMAGE_PHYSICAL,
                                                      ac.immunities, ac.protections, ac.weaknesses);
                    if(thit>0) (void)aow_combat_apply_damage(&a->hp,thit);
                }
            }
        }
        else {
            if(!d || d->hp<=0 || as==ds) return false;
            uint64_t dist=aow_hex_distance((aow_hex_t){ap->x,ap->y},(aow_hex_t){dp->x,dp->y}); if(!dist) return false;
            if (dp->x != ap->x || dp->y != ap->y)
                a->facing = hex_dir_between(ap->x, ap->y, dp->x, dp->y);
            aow_combatant_t ac=build_combatant(s,a,a->guarding,a->moved), dc=build_combatant(s,d,d->guarding,d->moved);
            ac.stats.attack = clamp_int32((int64_t)ac.stats.attack + hex_elevation_bonus(b, *ap, *dp));
            if(dist==1 && cmd->argument!=2) {
                aow_tactical_stack_t *list[AOW_SIM_REINFORCEMENTS_MAX+1]; size_t n=team(b,as,list); bool flank=false;
                for(size_t j=0;j<n && !flank;++j) for(unsigned i=0;i<list[j]->unit_count;++i) { aow_sim_unit_t *v=unit(s,list[j]->unit_ids[i]); if(v && v!=a && v->hp>0 && aow_hex_distance(hex(list[j]->positions[i]),hex(*dp))==1) { flank=true; break; } }
                if(flank) ac.stats.attack=clamp_int32((int64_t)ac.stats.attack+1);
                aow_melee_result_t r=aow_combat_melee(&s->rng,&ac,&dc); a->hp=ac.stats.hp; d->hp=dc.stats.hp; value=r.damage_to_defender;
                int halo_hit = 0;
                if (d->tactical_status & AOW_TC_ST_FIRE_HALO) halo_hit = aow_combat_apply_damage(&a->hp, 1);
                if (r.damage_to_attacker > 0 || halo_hit > 0) award(s, d, a->hp <= 0 ? 20 : 5);
                if(value>0 && d->hp>0) {
                    uint32_t status=0;
                    if (melee_status_ability(s, a, "poison") && !(dc.immunities & AOW_DAMAGE_POISON))
                        status |= AOW_TC_ST_POISONED;
                    if (melee_status_ability(s, a, "web") || melee_status_ability(s, a, "entangle"))
                        status |= AOW_TC_ST_WEBBED;
                    if (melee_status_ability(s, a, "paralyze")) status |= AOW_TC_ST_PARALYZED;
                    if (melee_status_ability(s, a, "freeze") && !(dc.immunities & AOW_DAMAGE_COLD))
                        status |= AOW_TC_ST_FROZEN;
                    if(status && !aow_combat_spell_resisted(&s->rng,ac.stats.attack,dc.stats.resistance)) update_status(d,status,0,2);
                    if(ability(s,a,"cause fear") && !ability(s,d,"fearless") &&
                       !aow_sim_unit_is_undead(s, d) && !aow_sim_unit_is_machine(s, d) &&
                       !ability(s,d,"mind immunity") &&
                       !aow_combat_spell_resisted(&s->rng,ac.stats.attack,dc.stats.resistance)) {
                        d->morale = d->morale > 15 ? d->morale - 15 : 0;
                        update_status(d, AOW_TC_ST_PANICKED, 0, 1);
                    }
                }
                if(ability(s,a,"round attack") && a->hp>0) {
                    aow_tactical_stack_t *elist[AOW_SIM_REINFORCEMENTS_MAX+1];
                    size_t en=team(b,ds,elist);
                    for(size_t ej=0;ej<en;++ej) for(unsigned ei=0;ei<elist[ej]->unit_count;++ei) {
                        aow_sim_unit_t *ev=unit(s,elist[ej]->unit_ids[ei]);
                        if(!ev || ev==d || ev->hp<=0) continue;
                        if(aow_hex_distance(hex(*ap),hex(elist[ej]->positions[ei]))==1) {
                            int ehit=damage(s,&ac,ev,0);
                            if(ehit>0) { value=clamp_int32((int64_t)value+ehit); award(s,a,ev->hp<=0?20:5); }
                        }
                    }
                }
                bool air=airborne(s,a);
                int step_cost=tile_cost(b,*dp,navigates_land(s,a,air),navigates_water(s,a,air),bypasses_walls(s,a,air));
                int scaled_cost=step_mp_cost(step_cost,a->tactical_status);
                if(d->hp<=0 && a->hp>0 && step_cost>0 && a->mp>=scaled_cost) {
                    bool occupied[TILE_COUNT]={false}; (void)combat_positions(s,a->id,NULL,occupied);
                    if(!occupied[tile_index(*dp)]) { *ap=*dp; a->mp-=scaled_cost; }
                }
            }
            else if(cmd->argument==2) {
                if(!ability(s,a,"breath") || !run_breath_cone(s,b,a,ds,&ac,*ap,*dp,&value)) return false;
            } else {
                if(s->rules && !ranged_ability(s,a,dist)) return false;
                int32_t m_atk = 0, m_dmg = 0;
                aow_combat_marksmanship_bonus(marksmanship_level(s, a), &m_atk, &m_dmg);
                ac.stats.attack = clamp_int32((int64_t)ac.stats.attack + m_atk);
                ac.stats.damage = clamp_int32((int64_t)ac.stats.damage + m_dmg);
                ac.damage_types = ranged_damage_types(s, a, dist, ac.damage_types);
                value=damage(s,&ac,d,(int)(dist/4)+wall_cover_penalty(b, *ap, *dp)+terrain_cover_penalty(b,*dp));
            }
            if(value>0 && cmd->argument!=2) award(s,a,d->hp<=0?20:5);
        }
        a->acted=true; break;
    }
    case AOW_CMD_TACTICAL_DEFEND: if (!disabled(a)) a->guarding = true; a->acted = true; break;
    case AOW_CMD_TACTICAL_WAIT: if(a->waiting) return false; a->waiting=true; break;
    case AOW_CMD_TACTICAL_CAST: {
        if(!s->rules || disabled(a)) return false;
        const aow_spell_def_t *spell=NULL; for(size_t i=0;i<s->rules->spell_count;++i) if(s->rules->spells[i].id==cmd->value) { spell=&s->rules->spells[i]; break; }
        aow_sim_player_t *p=NULL; for(size_t i=0;i<s->player_count;++i) if(s->players[i].id==cmd->player) { p=&s->players[i]; break; }
        if(!spell || !p) return false;
        if(spell->category!=AOW_SPELL_COMBAT && spell->category!=AOW_SPELL_UNIT &&
           spell->category!=AOW_SPELL_SUMMON) return false;
        size_t spell_idx = (size_t)(spell - s->rules->spells);
        if(!p->unlocked_spells.bits || spell_idx >= p->unlocked_spells.bit_count ||
           (p->unlocked_spells.bits[spell_idx / 8] & (1u << (spell_idx % 8))) == 0) return false;
        const char *name=spell->description;
        bool revive = contains_name(name, "resurrect") || contains_name(name, "animate dead");
        bool summon = !revive && (spell->category == AOW_SPELL_SUMMON || contains_name(name, "summon"));
        bool earthquake = !revive && !summon && contains_name(name, "earthquake");
        bool teleport_spell = !revive && !summon && (contains_name(name, "teleport") || contains_name(name, "phase"));
        bool switch_spell = !revive && !summon && (contains_name(name, "switch places") || contains_name(name, "swap"));
        bool mind_ctrl = !revive && !summon &&
            (contains_name(name, "charm") || contains_name(name, "dominate") ||
             contains_name(name, "possess") || contains_name(name, "seduce") ||
             contains_name(name, "control undead"));
        bool dispel=contains_name(name,"dispel"), chain=contains_name(name,"chain lightning");
        if(as==0 && !dispel) {
            aow_sim_city_t *bc=city_at(s,stack(s,b->defender.stack_id));
            if(bc && ((bc->named_enchantments | (uint32_t)bc->enchantments) & AOW_CITY_ANTI_MAGIC_SHELL))
                return false;
        }
        bool area=contains_name(name,"fireball") || contains_name(name,"hailstorm") || contains_name(name,"pestilence") || contains_name(name,"holy word") || contains_name(name,"hellfire");
        uint32_t status=0;
        if(!mind_ctrl && !teleport_spell && !switch_spell && !earthquake) {
            if(contains_name(name,"bless")) status|=AOW_TC_ST_BLESSED;
            if(contains_name(name,"curse")) status|=AOW_TC_ST_CURSED;
            if(contains_name(name,"haste")) status|=AOW_TC_ST_HASTED;
            if(contains_name(name,"slow")) status|=AOW_TC_ST_SLOWED;
            if(contains_name(name,"freeze")) status|=AOW_TC_ST_FROZEN;
            if(contains_name(name,"paralyze")) status|=AOW_TC_ST_PARALYZED;
            if(contains_name(name,"petrify")) status|=AOW_TC_ST_PETRIFIED;
            if(contains_name(name,"web") || contains_name(name,"entangle")) status|=AOW_TC_ST_WEBBED;
            if(contains_name(name,"stone skin")) status|=AOW_TC_ST_STONE_SKIN;
            if(contains_name(name,"fire halo")) status|=AOW_TC_ST_FIRE_HALO;
            if(contains_name(name,"panic")) status|=AOW_TC_ST_PANICKED;
        }
        bool is_heal = !revive && !summon && !mind_ctrl && !teleport_spell && !switch_spell && !earthquake &&
                       !dispel && !status && !area && !chain &&
                       (contains_name(name, "heal") || contains_name(name, "restoration") ||
                        contains_name(name, "cure") || contains_name(name, "mend") ||
                        contains_name(name, "rejuvenat") || contains_name(name, "regenerate") ||
                        contains_name(name, "repair"));
        if (cmd->argument == 1 && !is_heal) return false;
        if(summon || earthquake) {
            if(cmd->combat_id!=b->combat_id && !(earthquake && d && d->hp>0 && as!=ds)) return false;
        } else if(teleport_spell) {
            if(!d || d->hp<=0 || as!=ds) return false;
            if(!aow_bugfix_spell_guard(&s->bugfixes,b->combat_id,cmd->combat_id,true,true,false)) return false;
        } else if(switch_spell) {
            if(!d || d==a || d->hp<=0) return false;
            if(!aow_bugfix_spell_guard(&s->bugfixes,b->combat_id,cmd->combat_id,true,true,false)) return false;
        } else if(mind_ctrl) {
            if(!d || d->hp<=0 || as==ds || d->is_leader ||
               ability(s,d,"mind immunity") || ability(s,d,"magic immunity") ||
               (contains_name(name,"control undead") && !aow_sim_unit_is_undead(s, d))) return false;
            if(!aow_bugfix_spell_guard(&s->bugfixes,b->combat_id,cmd->combat_id,true,true,false)) return false;
        } else {
            if(!d || (revive ? (d->hp>0 || as!=ds) : d->hp<=0)) return false;
            if(!aow_bugfix_spell_guard(&s->bugfixes,b->combat_id,cmd->combat_id,true,revive || d->hp>0,false)) return false;
            if(!revive && !dispel && (status ? ((status&DEBUFFS) ? as==ds : as!=ds) : (is_heal ? as!=ds : as==ds))) return false;
        }
        int cost=aow_spell_cast_cost(spell); if(cost<0 || p->mana<cost || p->casting_points<cost) return false;
        if(summon) {
            aow_tactical_stack_t *list[AOW_SIM_REINFORCEMENTS_MAX+1], *ts=NULL; size_t n=team(b,as,list);
            for(size_t j=0;j<n && !ts;++j) for(unsigned i=0;i<list[j]->unit_count;++i) if(list[j]->unit_ids[i]==a->id) { ts=list[j]; break; }
            aow_sim_stack_t *st=ts?stack(s,ts->stack_id):NULL;
            if(!ts || !st || ts->unit_count>=AOW_SIM_STACK_MAX || st->unit_count>=AOW_SIM_STACK_MAX || s->unit_count>=UINT32_MAX || s->unit_count>=SIZE_MAX/sizeof(*s->units)) return false;
            uint32_t next_id = (uint32_t)s->unit_count;
            for (size_t i = 0; i < s->unit_count; ++i) {
                if (s->units[i].id >= next_id) {
                    if (s->units[i].id >= UINT32_MAX - 1u) return false;
                    next_id = s->units[i].id + 1u;
                }
            }
            if (next_id == AOW_SIM_NO_ID) return false;
            const aow_unit_def_t *def=NULL; for(size_t i=0;i<s->rules->unit_count;++i) if(s->rules->units[i].resource.id==spell->power) { def=&s->rules->units[i]; break; }
            if(!def) return false;
            aow_sim_bitset_t abilities={0};
            if(def && def->abilities.bits && def->abilities.bit_count) { if(def->abilities.bit_count>SIZE_MAX-7) return false; size_t bytes=(def->abilities.bit_count+7)/8; abilities.bits=aow_calloc(bytes,1); if(!abilities.bits) return false; memcpy(abilities.bits,def->abilities.bits,bytes); abilities.bit_count=def->abilities.bit_count; }
            aow_sim_unit_t summoned={0};
            summoned.movement=def && def->movement_flags>0?(uint8_t)def->movement_flags:AOW_MOVE_WALK;
            summoned.abilities=abilities;
            bool air=airborne(s,&summoned), land=navigates_land(s,&summoned,air), water=navigates_water(s,&summoned,air), walls=bypasses_walls(s,&summoned,air);
            bool occupied[TILE_COUNT]={false}; (void)combat_positions(s,AOW_SIM_NO_ID,NULL,occupied);
            aow_sim_pos_t base=in_bounds(cmd->destination)?cmd->destination:*ap, where={0}; uint64_t best=UINT64_MAX;
            for(int y=0;y<AOW_SIM_TACTICAL_HEIGHT;++y) for(int x=0;x<AOW_SIM_TACTICAL_WIDTH;++x) { aow_sim_pos_t q={x,y,0}; uint64_t distance=aow_hex_distance(hex(base),hex(q)); if(!occupied[tile_index(q)] && tile_cost(b,q,land,water,walls)>0 && distance<best) { best=distance; where=q; } }
            if(best==UINT64_MAX) { aow_free(abilities.bits); return false; }
            void *mem=aow_realloc(s->units,(s->unit_count+1)*sizeof(*s->units)); if(!mem) { aow_free(abilities.bits); return false; }
            s->units=mem; a=participant(s,cmd->actor_id,&as,&ap); d=participant(s,cmd->target_id,&ds,&dp);
            aow_sim_unit_t *v=&s->units[s->unit_count]; memset(v,0,sizeof *v); v->id=next_id; v->stack_id=st->id; v->owner=a->owner; v->x=st->x; v->y=st->y; v->level=st->level; v->resource_id=spell->power; v->hero_index=v->map_unit_index=-1; v->def_index=def?(int32_t)(def-s->rules->units):-1; v->stats=def?def->stats:(aow_unit_stats_t){10,24,3,3,3,3}; v->movement=def && def->movement_flags>0?(uint8_t)def->movement_flags:AOW_MOVE_WALK; v->vision=def && def->vision>0?def->vision:4;
            v->damage_types=AOW_DAMAGE_PHYSICAL; v->abilities=abilities; v->is_summoned=true; v->summon_upkeep=spell->upkeep>0?spell->upkeep:0; v->hp=v->max_hp=v->stats.hp>0?v->stats.hp:1; v->mp=v->max_mp=v->stats.mp>0?v->stats.mp:1; v->acted=true; aow_sim_sync_unit_vision_flags(s,v);
            st->unit_indices[st->unit_count++]=(uint32_t)s->unit_count++; ts->unit_ids[ts->unit_count]=v->id; ts->positions[ts->unit_count++]=where; value=1;
        } else if(revive) {
            bool occupied[TILE_COUNT]={false}; (void)combat_positions(s,AOW_SIM_NO_ID,NULL,occupied);
            if(!in_bounds(*dp)) return false;
            if(occupied[tile_index(*dp)]) {
                aow_sim_pos_t where={0}; uint64_t best=UINT64_MAX;
                bool air=airborne(s,d), land=navigates_land(s,d,air), water=navigates_water(s,d,air), walls=bypasses_walls(s,d,air);
                for(int y=0;y<AOW_SIM_TACTICAL_HEIGHT;++y) for(int x=0;x<AOW_SIM_TACTICAL_WIDTH;++x) {
                    aow_sim_pos_t q={x,y,0}; uint64_t distance=aow_hex_distance(hex(*dp),hex(q));
                    if(!occupied[tile_index(q)] && tile_cost(b,q,land,water,walls)>0 && distance<best) { best=distance; where=q; }
                }
                if(best==UINT64_MAX) return false;
                *dp=where;
            }
            d->hp=d->max_hp/2; if(d->hp<1) d->hp=1; value=d->hp;
        }
        else if(earthquake) {
            for(int y=0;y<AOW_SIM_TACTICAL_HEIGHT;++y) for(int x=0;x<AOW_SIM_TACTICAL_WIDTH;++x) {
                if(!intact_wall(b,(aow_sim_pos_t){x,y,0})) continue;
                int whp=b->wall_hp_grid[y][x]-6;
                b->wall_hp_grid[y][x]=(int16_t)(whp>0?whp:0);
                if(whp<=0) breach_wall(b,x,y);
            }
            sync_wall_summary(b);
            aow_tactical_stack_t *list[AOW_SIM_REINFORCEMENTS_MAX+1];
            size_t n=team(b,1-as,list);
            int64_t total=0;
            int32_t qdmg=spell->damage>0?spell->damage:4;
            for(size_t j=0;j<n;++j) for(unsigned i=0;i<list[j]->unit_count;++i) {
                aow_sim_unit_t *v=unit(s,list[j]->unit_ids[i]);
                if(!v || v->hp<=0 || airborne(s,v)) continue;
                aow_combatant_t vc=build_combatant(s,v,v->guarding,false);
                int hit=aow_combat_roll_damage(&s->rng,qdmg,spell->power,vc.stats.defense,AOW_DAMAGE_PHYSICAL,vc.immunities,vc.protections,vc.weaknesses);
                int applied=aow_combat_apply_damage(&v->hp,hit);
                total+=applied;
                if(applied>0) award(s,a,v->hp<=0?20:5);
            }
            value=clamp_int32(total);
        }
        else if(teleport_spell) {
            if(!in_bounds(cmd->destination)) return false;
            bool occupied[TILE_COUNT]={false}; (void)combat_positions(s,AOW_SIM_NO_ID,NULL,occupied);
            bool air=airborne(s,d), land=navigates_land(s,d,air), water=navigates_water(s,d,air), walls=bypasses_walls(s,d,air);
            if(occupied[tile_index(cmd->destination)] || tile_cost(b,cmd->destination,land,water,walls)<=0) return false;
            *dp=cmd->destination;
            value=1;
        }
        else if(switch_spell) {
            if(as!=ds) {
                aow_combatant_t dc=build_combatant(s,d,d->guarding,false);
                if(aow_combat_spell_resisted(&s->rng,spell->power,dc.stats.resistance)) {
                    p->mana-=cost; p->casting_points-=cost; a->acted=true; break;
                }
            }
            aow_sim_pos_t tmp=*ap; *ap=*dp; *dp=tmp;
            value=1;
        }
        else if(mind_ctrl) {
            aow_combatant_t dc=build_combatant(s,d,d->guarding,false);
            if(!aow_combat_spell_resisted(&s->rng,spell->power,dc.stats.resistance)) {
                mind_control_unit(s,b,as,ds,a,d);
                value=1;
            }
        }
        else if(dispel) update_status(d,0,as==ds?DEBUFFS:BUFFS,0);
        else if(status) { aow_combatant_t dc=build_combatant(s,d,d->guarding,false); if(!(status&DEBUFFS) || (!(dc.immunities & AOW_DAMAGE_MAGIC) && !aow_combat_spell_resisted(&s->rng,spell->power,dc.stats.resistance))) update_status(d,status,0,3); }
        else if(is_heal) { value=spell->damage>0?spell->damage:6; if(value>d->max_hp-d->hp) value=d->max_hp-d->hp; d->hp+=value; }
        else {
            aow_tactical_stack_t *list[AOW_SIM_REINFORCEMENTS_MAX+1]; size_t n=team(b,ds,list); aow_sim_pos_t center=*dp; unsigned hits=0; int64_t total=0;
            for(size_t pass=0;pass<2;++pass) for(size_t j=0;j<n;++j) for(unsigned i=0;i<list[j]->unit_count;++i) {
                aow_sim_unit_t *v=unit(s,list[j]->unit_ids[i]); if(!v || v->hp<=0 || (pass==0?v!=d:v==d)) continue;
                if(pass && (!(area || chain) || aow_hex_distance(hex(center),hex(list[j]->positions[i]))>1 || (chain && hits>=3))) continue;
                aow_combatant_t dc = build_combatant(s, v, v->guarding, false);
                if (!aow_combat_spell_resisted(&s->rng, spell->power, dc.stats.resistance)) {
                    int power = clamp_int32((int64_t)spell->damage +
                                            ((s->ngplus.modifiers & AOW_NGPLUS_ELEMENTAL_SURGE) ? 2 : 0));
                    if (chain && pass) power = clamp_int32((int64_t)power * 3 / 4);
                    uint32_t type = aow_sim_spell_damage_type(spell);
                    int hit = aow_combat_roll_damage(&s->rng, power, spell->power, dc.stats.defense, type,
                                                     dc.immunities, dc.protections, dc.weaknesses);
                    total += aow_combat_apply_damage(&v->hp, hit);
                }
                ++hits;
            }
            value=clamp_int32(total);
        }
        p->mana-=cost; p->casting_points-=cost;
        a->acted=true; break;
    }
    case AOW_CMD_TACTICAL_ABILITY: {
        if(disabled(a)) return false;
        switch(cmd->value) {
        case 0: { /* Healing Touch */
            if(!ability(s,a,"heal") || !d || d->hp<=0 || as!=ds) return false;
            if(aow_hex_distance(hex(*ap),hex(*dp))>1u) return false;
            value=d->max_hp-d->hp; if(value>6) value=6;
            d->hp+=value;
            break;
        }
        case 1: { /* Seduce */
            if(!ability(s,a,"seduce") || !d || d->hp<=0 || as==ds || d->is_leader ||
               ability(s,d,"mind immunity") || ability(s,d,"magic immunity")) return false;
            if(aow_hex_distance(hex(*ap),hex(*dp))>1u) return false;
            aow_combatant_t dc=build_combatant(s,d,d->guarding,false);
            if(!aow_combat_spell_resisted(&s->rng,clamp_int32((int64_t)a->stats.attack+2),dc.stats.resistance)) {
                mind_control_unit(s,b,as,ds,a,d);
                value=1;
            }
            break;
        }
        case 2: { /* Web / Throw Net / Entangle */
            if(!(ability(s,a,"web") || ability(s,a,"net") || ability(s,a,"entangle")) ||
               !d || d->hp<=0 || as==ds) return false;
            if(aow_hex_distance(hex(*ap),hex(*dp))>4u) return false;
            aow_combatant_t dc=build_combatant(s,d,d->guarding,false);
            if(!aow_combat_spell_resisted(&s->rng,a->stats.attack,dc.stats.resistance)) {
                update_status(d,AOW_TC_ST_WEBBED,0,2);
                value=1;
            }
            break;
        }
        case 3: { /* Hurl Boulder */
            if(!(ability(s,a,"hurl boulder") || ability(s,a,"boulder"))) return false;
            if(in_bounds(cmd->destination) && intact_wall(b,cmd->destination)) {
                if(aow_hex_distance(hex(*ap),hex(cmd->destination))>6u) return false;
                int32_t wdmg=clamp_int32((int64_t)a->stats.damage+4);
                value=aow_combat_roll_damage(&s->rng,wdmg,a->stats.attack,0,AOW_DAMAGE_WALL|AOW_DAMAGE_PHYSICAL,0,0,0);
                int hp=b->wall_hp_grid[cmd->destination.y][cmd->destination.x]-value;
                b->wall_hp_grid[cmd->destination.y][cmd->destination.x]=(int16_t)(hp>0?hp:0);
                if(hp<=0) breach_wall(b,cmd->destination.x,cmd->destination.y);
                sync_wall_summary(b);
            } else {
                if(!d || d->hp<=0 || as==ds || aow_hex_distance(hex(*ap),hex(*dp))>6u) return false;
                aow_combatant_t dc=build_combatant(s,d,d->guarding,false);
                int32_t bdmg=clamp_int32((int64_t)a->stats.damage+2);
                int hit=aow_combat_roll_damage(&s->rng,bdmg,a->stats.attack,dc.stats.defense,AOW_DAMAGE_PHYSICAL,dc.immunities,dc.protections,dc.weaknesses);
                value=aow_combat_apply_damage(&d->hp,hit);
                if(value>0) award(s,a,d->hp<=0?20:5);
            }
            break;
        }
        case 4: { /* Raise Dead / Animate Dead */
            if(!(ability(s,a,"raise dead") || ability(s,a,"animate dead") || ability(s,a,"reanimate")) ||
               !d || d->hp>0 || as!=ds) return false;
            if(aow_hex_distance(hex(*ap),hex(*dp))>3u) return false;
            bool occupied[TILE_COUNT]={false}; (void)combat_positions(s,AOW_SIM_NO_ID,NULL,occupied);
            if(occupied[tile_index(*dp)]) {
                aow_sim_pos_t where={0}; uint64_t best=UINT64_MAX;
                bool air=airborne(s,d), land=navigates_land(s,d,air), water=navigates_water(s,d,air), walls=bypasses_walls(s,d,air);
                for(int y=0;y<AOW_SIM_TACTICAL_HEIGHT;++y) for(int x=0;x<AOW_SIM_TACTICAL_WIDTH;++x) {
                    aow_sim_pos_t q={x,y,0}; uint64_t dist=aow_hex_distance(hex(*dp),hex(q));
                    if(!occupied[tile_index(q)] && tile_cost(b,q,land,water,walls)>0 && dist<best) { best=dist; where=q; }
                }
                if(best==UINT64_MAX) return false;
                *dp=where;
            }
            d->hp=d->max_hp/2; if(d->hp<1) d->hp=1; value=d->hp;
            break;
        }
        case 5: { /* Turn Undead */
            if(!ability(s,a,"turn undead")) return false;
            aow_tactical_stack_t *list[AOW_SIM_REINFORCEMENTS_MAX+1];
            size_t n=team(b,1-as,list);
            int64_t total=0;
            for(size_t j=0;j<n;++j) for(unsigned i=0;i<list[j]->unit_count;++i) {
                aow_sim_unit_t *v=unit(s,list[j]->unit_ids[i]);
                if(!v || v->hp<=0 || !aow_sim_unit_is_undead(s, v)) continue;
                if(aow_hex_distance(hex(*ap),hex(list[j]->positions[i]))>3u) continue;
                aow_combatant_t vc=build_combatant(s,v,v->guarding,false);
                int hit=aow_combat_roll_damage(&s->rng,5,a->stats.attack,vc.stats.defense,AOW_DAMAGE_HOLY,vc.immunities,vc.protections,vc.weaknesses);
                int applied=aow_combat_apply_damage(&v->hp,hit);
                total+=applied;
                if(v->hp>0 && !aow_combat_spell_resisted(&s->rng,a->stats.attack,vc.stats.resistance))
                    update_status(v,AOW_TC_ST_PANICKED,0,2);
                if(applied>0) award(s,a,v->hp<=0?20:5);
            }
            value=clamp_int32(total);
            break;
        }
        case 6: { /* Repair Machine */
            if(!ability(s,a,"repair") || !d || d->hp<=0 || as!=ds || !aow_sim_unit_is_machine(s, d)) return false;
            if(aow_hex_distance(hex(*ap),hex(*dp))>1u) return false;
            value=d->max_hp-d->hp; if(value>8) value=8;
            d->hp+=value;
            break;
        }
        case 7: { /* Stone Gaze / Petrify */
            if(!(ability(s,a,"stone gaze") || ability(s,a,"petrify")) || !d || d->hp<=0 || as==ds) return false;
            if(aow_hex_distance(hex(*ap),hex(*dp))>3u) return false;
            aow_combatant_t dc=build_combatant(s,d,d->guarding,false);
            if(!aow_combat_spell_resisted(&s->rng,a->stats.attack,dc.stats.resistance)) {
                update_status(d,AOW_TC_ST_PETRIFIED,0,2);
                value=1;
            }
            break;
        }
        case 8: { /* Breath */
            if(!ability(s,a,"breath") || !d || d->hp<=0 || as==ds) return false;
            aow_combatant_t ac=build_combatant(s,a,a->guarding,a->moved);
            if(!run_breath_cone(s,b,a,ds,&ac,*ap,*dp,&value)) return false;
            break;
        }
        case 9: { /* Invoke Death */
            if(!ability(s,a,"invoke death") || !d || d->hp<=0 || as==ds) return false;
            if(aow_hex_distance(hex(*ap),hex(*dp))>3u) return false;
            aow_combatant_t dc = build_combatant(s, d, d->guarding, false);
            if (aow_sim_unit_is_undead(s, d) || aow_sim_unit_is_machine(s, d) ||
                (dc.immunities & (AOW_DAMAGE_DEATH | AOW_DAMAGE_MAGIC)) != 0) return false;
            if(!aow_combat_spell_resisted(&s->rng,clamp_int32((int64_t)a->stats.attack+2),dc.stats.resistance)) {
                value=aow_combat_apply_damage(&d->hp,d->hp);
                award(s,a,20);
            } else value=0;
            break;
        }
        case 10: { /* Self Destruct */
            if(!ability(s,a,"self destruct")) return false;
            int64_t total=0;
            int32_t dmg=clamp_int32((int64_t)a->stats.damage+6);
            int32_t atk=clamp_int32((int64_t)a->stats.attack+2);
            /* Snapshot all adjacent victims before applying damage so blast order
             * cannot remove Leadership/Cause Fear auras from later victims. */
            aow_sim_unit_t *victims[16];
            aow_combatant_t vcomb[16];
            unsigned vsides[16];
            size_t vn=0;
            for(unsigned sd=0;sd<2;++sd) {
                aow_tactical_stack_t *list[AOW_SIM_REINFORCEMENTS_MAX+1];
                size_t tn=team(b,sd,list);
                for(size_t j=0;j<tn;++j) for(unsigned i=0;i<list[j]->unit_count;++i) {
                    aow_sim_unit_t *v=unit(s,list[j]->unit_ids[i]);
                    if(!v || v==a || v->hp<=0) continue;
                    if(aow_hex_distance(hex(*ap),hex(list[j]->positions[i]))>1u) continue;
                    if(vn<sizeof(victims)/sizeof(victims[0])) {
                        victims[vn]=v;
                        vcomb[vn]=build_combatant(s,v,v->guarding,false);
                        vsides[vn]=sd;
                        ++vn;
                    }
                }
            }
            for(size_t vi=0;vi<vn;++vi) {
                aow_sim_unit_t *v=victims[vi];
                const aow_combatant_t *vc=&vcomb[vi];
                int hit=aow_combat_roll_damage(&s->rng,dmg,atk,vc->stats.defense,AOW_DAMAGE_FIRE,
                                               vc->immunities,vc->protections,vc->weaknesses);
                int applied=aow_combat_apply_damage(&v->hp,hit);
                total+=applied;
                if(vsides[vi]!=as && applied>0) award(s,a,v->hp<=0?20:5);
            }
            a->hp=0;
            value=clamp_int32(total);
            break;
        }
        default: return false;
        }
        a->acted=true; break;
    }
    default: return false;
    }
    log_event(b,cmd,value); unsigned ac=living(s,0), dc=living(s,1);
    if(!ac || !dc) return aow_sim_combat_end(s,!ac && !dc?AOW_COMBAT_DRAW:ac?AOW_COMBAT_ATTACKER_WON:AOW_COMBAT_DEFENDER_WON);
    advance(s); b->state_hash=aow_sim_combat_hash(b); return true;
}

bool aow_sim_combat_end(aow_sim_t *s, aow_combat_result_t result)
{
    if (!s || !s->battle.active) return false;
    aow_tactical_battle_t *b = &s->battle;
    aow_sim_stack_t *defender = stack(s, b->defender.stack_id);
    aow_sim_city_t *city = city_at(s, defender);
    int32_t def_x = defender ? defender->x : 0;
    int32_t def_y = defender ? defender->y : 0;
    int32_t def_level = defender ? defender->level : 0;
    if (city) {
        size_t count = 0;
        for (int y = 0; y < AOW_SIM_TACTICAL_HEIGHT; ++y)
            for (int x = 0; x < AOW_SIM_TACTICAL_WIDTH; ++x)
                if (b->wall_max_hp_grid[y][x] > 0) ++count;
        if (count > 0) {
            city->wall_hp = b->wall_hp;
            for (int y = 0; y < AOW_SIM_TACTICAL_HEIGHT; ++y)
                for (int x = 0; x < AOW_SIM_TACTICAL_WIDTH; ++x) {
                    if (b->wall_max_hp_grid[y][x] <= 0) continue;
                    uint8_t flags = b->obstacle[y][x] & WALL_FLAGS;
                    uint8_t orig_flags = flags ? flags :
                        (uint8_t)((b->obstacle[y][x] >> BREACHED_WALL_SHIFT) & WALL_FLAGS);
                    size_t i = 0;
                    while (i < city->wall_cell_count &&
                           (city->wall_cells[i].x != x || city->wall_cells[i].y != y ||
                            (city->wall_cells[i].flags & WALL_FLAGS) != orig_flags)) ++i;
                    if (i == city->wall_cell_count) {
                        if (city->wall_cell_count >= city->wall_cell_cap) continue;
                        ++city->wall_cell_count;
                    }
                    city->wall_cells[i].x = (uint8_t)x;
                    city->wall_cells[i].y = (uint8_t)y;
                    city->wall_cells[i].flags = orig_flags;
                    city->wall_cells[i].max_hp = b->wall_max_hp_grid[y][x];
                    city->wall_cells[i].hp = b->wall_hp_grid[y][x];
                }
        } else if (b->wall_type != AOW_WALL_NONE) {
            city->wall_hp = b->wall_breached ? 0 : b->wall_hp;
        }
    }

    for (unsigned side = 0; side < 2; ++side) {
        aow_tactical_stack_t *list[AOW_SIM_REINFORCEMENTS_MAX + 1];
        size_t count = team(b, side, list);
        for (size_t j = 0; j < count; ++j) {
            for (unsigned i = 0; i < list[j]->unit_count && i < AOW_SIM_STACK_MAX; ++i) {
                aow_sim_unit_t *u = unit(s, list[j]->unit_ids[i]);
                if (u) clear_status(u);
            }
            aow_sim_stack_t *st = stack(s, list[j]->stack_id);
            if (!st) continue;
            unsigned kept = 0;
            for (unsigned i = 0; i < st->unit_count && i < AOW_SIM_STACK_MAX; ++i) {
                uint32_t ix = st->unit_indices[i];
                if (ix < s->unit_count && s->units[ix].hp <= 0) {
                    for (size_t p = 0; p < s->player_count; ++p)
                        if (s->players[p].leader_unit_id == s->units[ix].id)
                            s->players[p].leader_alive = false;
                } else {
                    st->unit_indices[kept++] = ix;
                }
            }
            st->unit_count = (uint8_t)kept;
        }
    }
    if (result == AOW_COMBAT_ATTACKER_WON && defender) {
        aow_sim_stack_t *attacker = stack(s, b->attacker.stack_id);
        if (attacker && attacker->unit_count) {
            attacker->x = def_x; attacker->y = def_y; attacker->level = def_level;
            for (unsigned i = 0; i < attacker->unit_count; ++i) {
                uint32_t ix = attacker->unit_indices[i];
                if (ix < s->unit_count && s->units[ix].hp > 0) {
                    s->units[ix].x = def_x; s->units[ix].y = def_y; s->units[ix].level = def_level;
                }
            }
        }
        if (city) {
            if (city->owner != b->attacker_player) { char msg[64]; snprintf(msg,sizeof msg,"Captured %s",city->name && *city->name ? city->name : "city"); aow_sim_push_event(s,b->attacker_player,AOW_SIM_EV_CITY_CAPTURED,(aow_sim_pos_t){city->x,city->y,city->level},city->city_size,msg); }
            city->owner = b->attacker_player;
            if (city->structure_index < s->map.structure_count)
                s->map.structures[city->structure_index].owner_player = (uint8_t)b->attacker_player;
            aow_sim_update_city_morale(s, city);
        }
    }
    if (result == AOW_COMBAT_FLED) {
        aow_sim_stack_t *fleeing = b->active_side == 0 ? stack(s, b->attacker.stack_id) : defender;
        if (fleeing && fleeing->unit_count > 0 && fleeing->level >= 0 &&
            fleeing->level < s->map.level_count && fleeing->level < AOW_MAP_MAX_LEVELS) {
            const aow_map_level_t *flvl = &s->map.levels[fleeing->level];
            aow_sim_pos_t cur = {fleeing->x, fleeing->y, fleeing->level};
            for (int dir = 0; dir < 6; ++dir) {
                aow_hex_t nh = aow_hex_neighbor((aow_hex_t){cur.x, cur.y}, (aow_hex_direction_t)dir);
                if (nh.x < 0 || nh.y < 0 || nh.x >= flvl->width || nh.y >= flvl->height) continue;
                aow_sim_pos_t nb = {nh.x, nh.y, fleeing->level};
                if (aow_sim_stack_move_cost(s, fleeing, cur, nb) == AOW_MOVE_IMPASSABLE) continue;
                bool blocked_nb = false;
                for (size_t si = 0; si < s->stack_count && !blocked_nb; ++si) {
                    const aow_sim_stack_t *o = &s->stacks[si];
                    if (o->unit_count && o->owner != fleeing->owner &&
                        o->x == nb.x && o->y == nb.y && o->level == nb.level) blocked_nb = true;
                }
                for (size_t ci = 0; ci < s->city_count && !blocked_nb; ++ci) {
                    const aow_sim_city_t *oc = &s->cities[ci];
                    if (oc->kind == AOW_STRUCTURE_CITY && !oc->razed && oc->owner != fleeing->owner &&
                        oc->x == nb.x && oc->y == nb.y && oc->level == nb.level) blocked_nb = true;
                }
                if (!blocked_nb) {
                    fleeing->x = nb.x; fleeing->y = nb.y;
                    break;
                }
            }
            for (unsigned i = 0; i < fleeing->unit_count; ++i) {
                uint32_t ix = fleeing->unit_indices[i];
                if (ix < s->unit_count && s->units[ix].hp > 0) {
                    s->units[ix].x = fleeing->x; s->units[ix].y = fleeing->y;
                    s->units[ix].mp = 0;
                }
            }
        }
    }
    b->active = false; b->result = result;
    b->state_hash = aow_sim_combat_hash(b);
    aow_sim_update_vision(s);
    return true;
}

bool aow_sim_combat_auto_resolve(aow_sim_t *s)
{
    if (!s || !s->battle.active || s->battle.result != AOW_COMBAT_ONGOING) return false;
    aow_tactical_battle_t *b = &s->battle;
    aow_combatant_t atk[TEAM_MAX], def[TEAM_MAX];
    aow_sim_unit_t *atk_u[TEAM_MAX], *def_u[TEAM_MAX];
    size_t atk_n = 0, def_n = 0;
    for (unsigned side = 0; side < 2; ++side) {
        aow_tactical_stack_t *list[AOW_SIM_REINFORCEMENTS_MAX + 1];
        size_t count = team(b, side, list);
        for (size_t j = 0; j < count; ++j) {
            for (unsigned i = 0; i < list[j]->unit_count && i < AOW_SIM_STACK_MAX; ++i) {
                aow_sim_unit_t *u = unit(s, list[j]->unit_ids[i]);
                if (!u || u->hp <= 0) continue;
                if (side == 0 && atk_n < TEAM_MAX) {
                    atk_u[atk_n] = u; atk[atk_n++] = build_combatant(s, u, false, false);
                } else if (side == 1 && def_n < TEAM_MAX) {
                    def_u[def_n] = u; def[def_n++] = build_combatant(s, u, false, false);
                }
            }
        }
    }
    bool all_bypass = atk_n > 0;
    bool any_siege = false;
    for (size_t i = 0; i < atk_n; ++i) {
        if (!airborne(s, atk_u[i]) && !bypasses_walls(s, atk_u[i], false)) all_bypass = false;
        if (ability(s, atk_u[i], "wall crushing") || ability(s, atk_u[i], "siege")) any_siege = true;
    }
    int wall_state = (b->wall_hp > 0 && !all_bypass) ? (any_siege ? 1 : 2) : 0;
    (void)aow_combat_fast_score(atk, atk_n, 0, wall_state);
    (void)aow_combat_fast_score(def, def_n, 0, 0);
    aow_melee_result_t res = aow_combat_fast_resolve(&s->rng, atk, atk_n, def, def_n, wall_state);
    size_t atk_alive = 0, def_alive = 0;
    for (size_t i = 0; i < atk_n; ++i) { atk_u[i]->hp = atk[i].stats.hp; if (atk_u[i]->hp > 0) ++atk_alive; }
    for (size_t i = 0; i < def_n; ++i) { def_u[i]->hp = def[i].stats.hp; if (def_u[i]->hp > 0) ++def_alive; }
    aow_combat_result_t result = atk_alive && !def_alive ? AOW_COMBAT_ATTACKER_WON :
        def_alive && !atk_alive ? AOW_COMBAT_DEFENDER_WON : AOW_COMBAT_DRAW;
    if (result == AOW_COMBAT_ATTACKER_WON && b->wall_hp > 0 && (any_siege || !all_bypass)) {
        b->wall_hp = 0;
        b->wall_breached = true;
    }
    for (size_t i = 0; i < atk_n; ++i) award(s, atk_u[i], result == AOW_COMBAT_ATTACKER_WON ? 10 : 5);
    for (size_t i = 0; i < def_n; ++i) award(s, def_u[i], result == AOW_COMBAT_DEFENDER_WON ? 10 : 5);
    aow_sim_cmd_t cmd = {0}; cmd.kind = AOW_CMD_TACTICAL_AUTO_RESOLVE;
    log_event(b, &cmd, res.damage_to_defender - res.damage_to_attacker);
    return aow_sim_combat_end(s, result);
}
