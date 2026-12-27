/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "rules/aow_rules.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s:%d: %s failed\n", __func__, __LINE__, #expr); \
    exit(EXIT_FAILURE); \
} } while (0)

static void complete(const aow_ruleset_t *r)
{
    CHECK(r->unit_count && r->ability_count && r->spell_count && r->item_count);
    CHECK(r->hero_count && r->hero_resource_count && r->race_count);
    CHECK(r->terrain_count && r->structure_count && r->combat_resource_count);
    CHECK(r->unit_gfx_count && r->face_gfx_count && r->item_gfx_count);
    CHECK(r->text_count && r->effects.count);
    CHECK(r->canonical_hash && r->canonical_hash == aow_ruleset_compute_hash(r));
}

static void corpus(const char *dir)
{
    aow_vfs_t *vfs = aow_vfs_create();
    CHECK(vfs && aow_vfs_mount_dir(vfs, 0, "base", dir));
    /* General is the only empty PFS and has no rules table. */
    uint8_t *stub;
    size_t size;
    CHECK(aow_vfs_read_file(vfs, "Release/General.pfs", 5, &stub, &size, NULL));
    CHECK(size == 5 && !memcmp(stub, (uint8_t[5]){0}, 5));
    aow_free(stub);
    aow_ruleset_t a, b;
    CHECK(aow_ruleset_load(&a, vfs, false));
    CHECK(aow_ruleset_load(&b, vfs, false));
    complete(&a);
    complete(&b);
    CHECK(a.canonical_hash == b.canonical_hash);
    printf("owner: units=%zu abilities=%zu spells=%zu items=%zu heroes=%zu "
           "hero_resources=%zu races=%zu terrains=%zu structures=%zu unit_gfx=%zu "
           "face_gfx=%zu item_gfx=%zu combat_resources=%zu texts=%zu effects=%zu "
           "canonical_hash=%016" PRIx64 "\n",
           a.unit_count, a.ability_count, a.spell_count, a.item_count, a.hero_count,
           a.hero_resource_count, a.race_count, a.terrain_count, a.structure_count,
           a.unit_gfx_count, a.face_gfx_count, a.item_gfx_count, a.combat_resource_count,
           a.text_count, a.effects.count, a.canonical_hash);
    aow_ruleset_free(&b);
    aow_ruleset_free(&a);
    aow_vfs_destroy(vfs);
}

static void synthetic(void)
{
    aow_ruleset_t a, b, vanilla;
    CHECK(aow_ruleset_init_synthetic(&a, false));
    CHECK(aow_ruleset_init_synthetic(&b, false));
    CHECK(aow_ruleset_init_synthetic(&vanilla, true));
    complete(&a);
    complete(&b);
    complete(&vanilla);
    CHECK(a.canonical_hash == b.canonical_hash && a.canonical_hash != vanilla.canonical_hash);
    CHECK(aow_ruleset_apply_toml_delta(&a,
        "[unit.0]\nhp=17\n[spell.1]\ncast_cost=23\n[race.0]\ncity_growth=3\n"
        "[terrain.0]\nmovement_cost=6\n"));
    CHECK(a.units[0].stats.hp == 17 && a.spells[0].cast_cost == 23);
    CHECK(a.races[0].city_growth == 3 && a.terrains[0].movement_cost == 6);
    CHECK(a.mod_delta.documents == 1 && a.mod_delta.assignments == 4);
    uint64_t hash = a.canonical_hash;
    CHECK(hash != b.canonical_hash && hash == aow_ruleset_compute_hash(&a));
    const char *bad[] = {
        "[unit.0]\nhp=1\n[bad.0]\nhp=2\n", "[unit.0]\nhp=1\n[unit.99]\nhp=2\n",
        "[unit.0]\nhp=1\nbogus=2\n", "[unit.0]\nhp=1\ngold_cost=2147483648\n"
    };
    for (size_t i = 0; i < COUNT(bad); ++i) {
        CHECK(!aow_ruleset_apply_toml_delta(&a, bad[i]));
        CHECK(a.canonical_hash == hash && aow_ruleset_compute_hash(&a) == hash);
        CHECK(a.units[0].stats.hp == 17 && a.mod_delta.documents == 1 &&
              a.mod_delta.assignments == 4 && !a.mod_delta.source_overrides);
    }
    aow_ruleset_free(&a);
    aow_ruleset_free(&b);
    aow_ruleset_free(&vanilla);
}

static aow_rng_t seeded(uint64_t seed)
{
    aow_rng_t rng;
    aow_rng_seed(&rng, seed);
    return rng;
}

static void rank_tests(void)
{
    static const int32_t xp[] = {0, 19, 20, 59, 60, 100};
    static const int32_t ranks[] = {0, 0, 1, 1, 2, 2};
    static const aow_unit_stats_t expected[] = {
        {0}, {.hp = 1, .attack = 1, .defense = 1},
        {.hp = 2, .attack = 1, .defense = 1, .damage = 1, .resistance = 1}
    };
    for (size_t i = 0; i < COUNT(xp); ++i)
        CHECK(aow_combat_rank_for_xp(xp[i], 10) == ranks[i]);
    CHECK(aow_combat_rank_for_xp(0, 0) == 2);
    CHECK(aow_combat_rank_for_xp(-1, 0) == 0);
    CHECK(aow_combat_rank_for_xp(INT32_MAX, INT32_MAX) == 0);
    for (int32_t i = 0; i < 3; ++i) {
        aow_unit_stats_t b = aow_combat_rank_bonuses(i);
        CHECK(b.hp == expected[i].hp && b.mp == expected[i].mp &&
              b.attack == expected[i].attack && b.defense == expected[i].defense &&
              b.damage == expected[i].damage && b.resistance == expected[i].resistance);
    }
}

static void ranged_tests(void)
{
    static const int32_t levels[] = {-1, 0, 1, 2, 3, 4, 9};
    static const int32_t attacks[] = {0, 0, 1, 1, 2, 2, 2};
    static const int32_t damages[] = {0, 0, 0, 1, 1, 2, 2};
    static const int32_t limits[] = {0, 4, 8, 12, 0};
    for (size_t i = 0; i < COUNT(levels); ++i) {
        int32_t attack = -1, damage = -1;
        aow_combat_marksmanship_bonus(levels[i], &attack, &damage);
        CHECK(attack == attacks[i] && damage == damages[i]);
        aow_combat_marksmanship_bonus(levels[i], NULL, &damage);
        CHECK(damage == damages[i]);
        aow_combat_marksmanship_bonus(levels[i], &attack, NULL);
        CHECK(attack == attacks[i]);
        aow_combat_marksmanship_bonus(levels[i], NULL, NULL);
    }
    for (size_t i = 0; i < COUNT(limits); ++i)
        CHECK(aow_combat_ranged_limit((int32_t)i) == limits[i]);
}

static void damage(void)
{
    /* D=10, combat_formulas section 1. Leading misses are zero. */
    static const int table[10][20] = {
        {[18]=10,10}, {[16]=1,6,10,10}, {[14]=1,3,6,8,10,10},
        {[12]=1,3,4,6,7,9,10,10}, {[10]=1,2,3,4,6,7,8,9,10,10},
        {[8]=1,2,3,4,5,6,6,7,8,9,10,10},
        {[6]=1,2,3,3,4,5,6,6,7,8,9,9,10,10},
        {[4]=1,2,2,3,4,4,5,6,6,7,7,8,9,9,10,10},
        {[2]=1,2,2,3,3,4,4,5,6,6,7,7,8,8,9,9,10,10},
        {[2]=2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,10}
    };
    const unsigned chances[] = {10,10,20,30,40,50,60,70,80,90,90};
    for (int a = -5; a <= 5; ++a) {
        CHECK(aow_combat_hit_chance(5+a, 5) == chances[a+5]);
        for (unsigned r = 0; r < 20; ++r) {
            int t = 10 - 2 * a;
            CHECK(aow_combat_damage_for_roll(0, 5+a, 5, r) == 0);
            CHECK(aow_combat_damage_for_roll(1, 5+a, 5, r) ==
                  (r >= 18 || (r >= 2 && (int)r >= t)));
            if (a == -5)
                CHECK(aow_combat_damage_for_roll(10, 0, 5, r) == (r >= 18 ? 10 : 0));
        }
        if (a == -5) continue;
        for (unsigned r = 0; r < 20; ++r)
            CHECK(aow_combat_damage_for_roll(10, 5+a, 5, r) == table[a+4][r]);
    }
    CHECK(aow_combat_dmdctodv(0, 0) == 0);
    CHECK(aow_combat_dmdctodv(-3, 0) == 0);
    CHECK(aow_combat_dmdctodv(4, -5) == 20);
    CHECK(aow_combat_dmdctodv(1, -4) == 10);
    CHECK(aow_combat_dmdctodv(1, 0) == 50);
    CHECK(aow_combat_dmdctodv(2, 0) == 75);
    CHECK(aow_combat_dmdctodv(1, 5) == 95);
    CHECK(aow_combat_dmdctodv(1, 6) == 95);
    CHECK(aow_combat_dmdctodv(4, 6) == 260);
    CHECK(aow_combat_dmdctodv(INT32_MAX, INT32_MAX) == INT32_MAX);
    CHECK(aow_combat_dmdctodv(1, INT32_MAX) == 95);
    CHECK(aow_combat_dmdctodv(INT32_MAX, INT32_MIN) == INT32_MAX);
    unsigned fire = AOW_DAMAGE_FIRE;
    aow_rng_t rng = seeded(42), ref = rng;
    CHECK(!aow_combat_roll_damage(&rng, 10, 5, 5, fire, fire, 0, 0));
    CHECK(rng.state == ref.state);
    for (int i = 0; i < 64; ++i) {
        aow_rng_t p = rng, w = rng, s = rng;
        unsigned r = aow_rng_next_range_u32(&ref, 0, 20);
        int d = table[4][r];
        CHECK(aow_combat_roll_damage(&rng,10,5,5,fire,0,0,0) == d);
        CHECK(aow_combat_roll_damage(&p,10,5,5,fire,0,fire,0) == (d+1)/2);
        CHECK(aow_combat_roll_damage(&w,10,5,5,fire,0,0,fire) == d+(d+1)/2);
        CHECK(aow_combat_spell_resisted(&s,5,5) == (r < 10));
        CHECK(rng.state == ref.state && p.state == ref.state && w.state == ref.state &&
              s.state == ref.state);
    }
    int32_t hp = 52;
    CHECK(aow_combat_apply_damage(&hp, 90) == 49 && hp == 3);
    CHECK(aow_combat_apply_damage(&hp, 5) == 3 && !hp);
}

static bool same_result(aow_melee_result_t a, aow_melee_result_t b)
{
    return a.attacker_strikes == b.attacker_strikes && a.defender_strikes == b.defender_strikes &&
           a.damage_to_attacker == b.damage_to_attacker && a.damage_to_defender == b.damage_to_defender;
}

static void melee(void)
{
    const aow_combatant_t unit = {.stats={50,10,5,5,8,5}, .damage_types=AOW_DAMAGE_PHYSICAL,
                                  .can_retaliate=true};
    aow_rng_t rng = seeded(13), replay = rng;
    aow_combatant_t a = unit, b = unit;
    a.extra_strike = true;
    aow_combatant_t c = a, d = b;
    aow_melee_result_t m = aow_combat_melee(&rng,&a,&b);
    CHECK(m.attacker_strikes == 3 && m.defender_strikes == 2);
    CHECK(same_result(m, aow_combat_melee(&replay,&c,&d)) && rng.state == replay.state);
    for (unsigned i = 0; i < 64; ++i) {
        aow_rng_t start = seeded(i+1), ref = start;
        unsigned roll = aow_rng_next_range_u32(&ref,0,20);
        a = b = unit;
        a.strike_mp = 1;
        b.can_retaliate = false;
        for (unsigned mode = 0; mode < 5; ++mode) {
            a.charge = mode == 1 || mode == 2;
            b.polearm = mode == 2;
            b.parry = mode == 3;
            a.backstab = mode == 4;
            b.stats.hp = 50;
            rng = start;
            m = aow_combat_melee(&rng,&a,&b);
            CHECK(m.attacker_strikes == 1 && !m.defender_strikes);
            CHECK(m.damage_to_defender == aow_combat_damage_for_roll(
                mode == 1 || mode == 4 ? 10 : 8, mode == 3 ? 3 : 5, 5, roll));
        }
        if (roll >= 10) {
            a = b = unit;
            a.stats.hp = b.stats.hp = 1;
            b.first_strike = true;
            m = aow_combat_melee(&start,&a,&b);
            CHECK(!a.stats.hp && !m.attacker_strikes && m.defender_strikes == 1);
        }
    }
    for (unsigned i = 0; i < 64; ++i) {
        aow_rng_t start = seeded(i + 1), ref = start;
        unsigned roll = aow_rng_next_range_u32(&ref, 0, 20);
        for (unsigned mode = 0; mode < 6; ++mode) {
            a = b = unit;
            a.strike_mp = 1; b.can_retaliate = false;
            a.dragon_slaying = mode < 2;
            a.holy_champion = mode == 2 || mode == 3;
            a.unholy_champion = mode >= 4;
            b.is_dragon = mode == 0; b.is_evil = mode == 2; b.is_good = mode == 4;
            int bonus = mode == 0 ? 3 : (mode == 2 || mode == 4 ? 2 : 0);
            rng = start;
            m = aow_combat_melee(&rng, &a, &b);
            CHECK(m.damage_to_defender == aow_combat_damage_for_roll(8 + bonus, 5 + bonus, 5, roll));
            a = b = unit;
            a.strike_mp = b.strike_mp = 1; b.first_strike = true;
            b.dragon_slaying = mode < 2;
            b.holy_champion = mode == 2 || mode == 3;
            b.unholy_champion = mode >= 4;
            a.is_dragon = mode == 0; a.is_evil = mode == 2; a.is_good = mode == 4;
            rng = start;
            m = aow_combat_melee(&rng, &a, &b);
            CHECK(m.damage_to_attacker == aow_combat_damage_for_roll(8 + bonus, 5 + bonus, 5, roll));
        }
        a = b = unit;
        a.stats.hp = 10; a.max_hp = 11; a.life_steal = true;
        a.strike_mp = 1; b.can_retaliate = false;
        rng = start; m = aow_combat_melee(&rng, &a, &b);
        CHECK(a.stats.hp == 10 + (m.damage_to_defender > 0));
        a.stats.hp = 11; b.stats.hp = 50; rng = start;
        (void)aow_combat_melee(&rng, &a, &b);
        CHECK(a.stats.hp == 11);
        a.stats.hp = 10; a.max_hp = 0; b.stats.hp = 50; rng = start;
        (void)aow_combat_melee(&rng, &a, &b);
        CHECK(a.stats.hp == 10);
        a.max_hp = 11;
        a.stats.hp = 10; b.stats.hp = 50; b.is_machine = true; rng = start;
        (void)aow_combat_melee(&rng, &a, &b);
        CHECK(a.stats.hp == 10);
    }
    aow_combatant_t x[] = {unit,unit}, y[] = {unit,unit}, u[] = {unit,unit}, v[] = {unit,unit};
    CHECK(aow_combat_fast_score(x,2,0,0) == 2300);
    CHECK(aow_combat_fast_score(x,2,0,2) == 2100);
    CHECK(aow_combat_fast_score(x,2,1,1) == 1150);
    rng = replay = seeded(123);
    m = aow_combat_fast_resolve(&rng,x,2,y,2,2);
    CHECK(m.attacker_strikes && m.defender_strikes && m.damage_to_defender);
    CHECK(same_result(m,aow_combat_fast_resolve(&replay,u,2,v,2,2)));
    CHECK(rng.state == replay.state);
    for (size_t i = 0; i < 2; ++i)
        CHECK(x[i].stats.hp == u[i].stats.hp && y[i].stats.hp == v[i].stats.hp);
}
 
static bool equal(aow_hex_t a, aow_hex_t b)
{
    return a.x == b.x && a.y == b.y;
}

static void unique(const aow_hex_t *tiles, size_t n)
{
    for (size_t i = 0; i < n; ++i)
        for (size_t j = 0; j < i; ++j)
            CHECK(!equal(tiles[i],tiles[j]));
}

static bool blocked(aow_hex_t tile, void *data)
{
    return equal(tile, *(aow_hex_t *)data);
}

static void geometry(void)
{
    aow_hex_t origin = {0}, tiles[331], end = {0,4}, mid = {0,2};
    for (int x = -6; x <= 6; ++x)
        for (int y = -6; y <= 6; ++y) {
            aow_hex_t p = {x,y};
            CHECK(equal(p,aow_hex_from_axial(aow_hex_to_axial(p))));
            for (int dir = 0; dir < 6; ++dir) {
                aow_hex_t q = aow_hex_neighbor(p,dir);
                CHECK(aow_hex_distance(p,q) == 1 && aow_hex_distance(q,p) == 1);
                CHECK(aow_hex_distance(p,end) <= 1 + aow_hex_distance(q,end));
            }
        }
    for (unsigned r = 0; r <= 10; ++r) {
        size_t n = aow_combat_aoe_mask(origin,r,tiles,COUNT(tiles));
        CHECK(n == 1+3*r*(r+1));
        unique(tiles,n);
    }
    for (size_t i = 0; i < COUNT(tiles); ++i) {
        aow_hex_t p;
        uint64_t hn;
        CHECK(aow_hn_to_hx(i,&p) && aow_hx_to_hn(p,&hn) && hn == i);
        CHECK(equal(p,tiles[i]));
    }
    for (int dir = 0; dir < 6; ++dir) {
        CHECK(aow_combat_breath_mask(origin,dir,tiles,COUNT(tiles)) == 7);
        unique(tiles,7);
        CHECK(equal(tiles[0],aow_hex_neighbor(origin,dir)));
    }
    CHECK(aow_hex_line_of_sight(origin,end,NULL,NULL));
    CHECK(aow_hex_line_of_sight(origin,end,blocked,&origin));
    CHECK(aow_hex_line_of_sight(origin,end,blocked,&end));
    CHECK(!aow_hex_line_of_sight(origin,end,blocked,&mid));
}

static void movement(void)
{
    static const struct { uint8_t cap, terrain, overlay, cost; } cases[] = {
        {AOW_MOVE_WALK,1,0,4}, {AOW_MOVE_WALK,1,1,6}, {AOW_MOVE_WALK,1,5,3},
        {AOW_MOVE_WALK,0,0,255}, {AOW_MOVE_WALK,9,0,255}, {AOW_MOVE_WALK,7,0,255},
        {AOW_MOVE_FLY,7,0,255}, {AOW_MOVE_FLY,12,0,4}, {AOW_MOVE_FLY,0,0,4},
        {AOW_MOVE_FLY,1,3,8}, {AOW_MOVE_SWIM,0,0,4}, {AOW_MOVE_SWIM,10,0,4},
        {AOW_MOVE_SWIM,14,0,4}, {AOW_MOVE_SWIM,1,0,255}, {AOW_MOVE_FORESTRY,1,1,4},
        {AOW_MOVE_WALK|AOW_MOVE_FORESTRY,1,1,4}, {AOW_MOVE_CAVE,12,0,3},
        {AOW_MOVE_CAVE,12,4,4}, {AOW_MOVE_MOUNTAIN,1,3,8}, {AOW_MOVE_MOUNTAIN,1,2,4},
        {AOW_MOVE_LAVA,9,0,4}, {AOW_MOVE_TUNNEL,7,0,10}, {AOW_MOVE_WALK|AOW_MOVE_TUNNEL,7,0,10}
    };
    aow_movement_tile_t from = {.terrain=1}, to = from;
    aow_movement_modifiers_t mods = {0};
    unsigned errors = 0;
    for (size_t i = 0; i < COUNT(cases); ++i) {
        to.terrain = cases[i].terrain;
        to.overlay = cases[i].overlay;
        unsigned cost = aow_movement_cost(cases[i].cap,from,to,mods);
        if (cost != cases[i].cost) {
            fprintf(stderr,"move cap=%u terrain=%u overlay=%u expected=%u got=%u\n",
                    cases[i].cap,to.terrain,to.overlay,cases[i].cost,cost);
            ++errors;
        }
    }
    CHECK(!errors);
    for (int t = 0; t <= 9; t += 9) {
        to = (aow_movement_tile_t){.terrain=t,.bridge=true};
        CHECK(aow_movement_cost(AOW_MOVE_WALK,from,to,mods) == 3);
        to.bridge = false;
        to.overlay = 5;
        CHECK(aow_movement_cost(AOW_MOVE_WALK,from,to,mods) == 3);
    }
    to.bridge = true;
    for (to.overlay = 13; to.overlay <= 15; ++to.overlay)
        CHECK(aow_movement_cost(255,from,to,mods) == AOW_MOVE_IMPASSABLE);
    to = from;
    to.road = true;
    CHECK(aow_movement_cost(AOW_MOVE_WALK,from,to,mods) == 3);
    mods.enchanted_roads = true;
    CHECK(aow_movement_cost(AOW_MOVE_WALK,from,to,mods) == 2);
    to = from;
    to.overlay = 5;
    CHECK(aow_movement_cost(AOW_MOVE_WALK,from,to,mods) == 2);
    to = from;
    mods = (aow_movement_modifiers_t){.air_mastery=true};
    CHECK(aow_movement_cost(AOW_MOVE_FLY,from,to,mods) == 2);
    CHECK(aow_movement_cost(AOW_MOVE_WALK,from,to,mods) == 4);
    mods.wind_walking = true;
    CHECK(aow_movement_cost(AOW_MOVE_WALK,from,to,mods) == 2);
    mods.enemy_air_mastery = true;
    CHECK(aow_movement_cost(AOW_MOVE_FLY,from,to,mods) == 4);
    mods.air_mastery = false;
    CHECK(aow_movement_cost(AOW_MOVE_FLY,from,to,mods) == 8);
    mods = (aow_movement_modifiers_t){.pathfinding=true};
    CHECK(aow_movement_cost(AOW_MOVE_WALK,from,to,mods) == 3);
    mods.slow = true;
    CHECK(aow_movement_cost(AOW_MOVE_WALK,from,to,mods) == 5);
    mods = (aow_movement_modifiers_t){.slow=true};
    CHECK(aow_movement_cost(AOW_MOVE_WALK,from,to,mods) == 6);
    to.terrain = 0;
    CHECK(aow_movement_cost(AOW_MOVE_WALK,from,to,mods) == AOW_MOVE_IMPASSABLE);
    to = from;
    mods.enemy_air_mastery = true;
    CHECK(aow_movement_cost(AOW_MOVE_FLY,from,to,mods) == 10);
    to.overlay = 3;
    CHECK(aow_movement_cost(AOW_MOVE_FLY,from,to,mods) == 18);
    to = (aow_movement_tile_t){.terrain=15};
    CHECK(aow_movement_cost(AOW_MOVE_WALK,from,to,mods) == AOW_MOVE_IMPASSABLE);
    CHECK(aow_movement_cost(AOW_MOVE_FLY,from,to,mods) == AOW_MOVE_IMPASSABLE);
    to.overlay = 1;
    to.bridge = true;
    CHECK(aow_movement_cost(255,from,to,mods) == AOW_MOVE_IMPASSABLE);
}

static void vision(void)
{
    for (unsigned i = 0; i < 16; ++i) {
        bool under = i&1, dark = i&2, penalty = i&4, sight = i&8;
        aow_vision_radius_t v = aow_unit_vision(2,under,dark,penalty,sight);
        CHECK(v.main == (((under && !dark) || penalty) ? 4 : 8));
        CHECK(v.detection == ((dark || sight) ? v.main : 1));
        CHECK(aow_city_vision(under,penalty) == ((under || penalty) ? 3 : 6));
    }
    CHECK(aow_unit_vision(-1,0,0,0,0).main == 4);
    const aow_concealment_t traits[] = {
        {.invisible=true}, {.smoke=true}, {.underground=true}, {.terrain_mask=2}, {.overlay_mask=4}
    };
    for (size_t i = 0; i < COUNT(traits); ++i) {
        CHECK(aow_unit_concealed(traits[i],1,2,1,false));
        CHECK(!aow_unit_concealed(traits[i],1,2,1,true));
        if (i >= 2) CHECK(!aow_unit_concealed(traits[i],16,16,0,false));
    }
}

static void economy(void)
{
    const int32_t relations[] = {-5, 12};
    aow_race_def_t race = {.city_growth=3, .diplomatic_relations={relations,2}};
    aow_city_rules_state_t city = {.tier=1,.crops=3,.walls=2,.relation_tier=2,.garrison_weight=8};
    CHECK(aow_city_growth(&city,NULL) > 0);
    CHECK(aow_city_growth(&city,&race) == aow_city_growth(&city,NULL)+3);
    CHECK(aow_city_gold_income(&city) == 20);
    city.action = AOW_CITY_TRADE;
    CHECK(aow_city_gold_income(&city) == 20);
    city.gold_rush = true;
    CHECK(aow_city_gold_income(&city) == 40);
    city.action = AOW_CITY_MIGRATE;
    CHECK(!aow_city_gold_income(&city) && !aow_city_growth(&city,&race));
    city.action = AOW_CITY_NONE;
    city.razed = true;
    CHECK(!aow_city_gold_income(&city) && !aow_city_growth(&city,&race));
    city.razed = false;
    city.anarchy = true;
    CHECK(!aow_city_gold_income(&city) && !aow_city_growth(&city,&race));
    city.anarchy = false;
    CHECK(aow_structure_gold_income(AOW_MAP_MINE,true) == 10);
    CHECK(!aow_structure_gold_income(AOW_MAP_MINE,false));
    CHECK(aow_structure_mana_income(AOW_MAP_NODE,true) == 10);
    CHECK(!aow_structure_mana_income(AOW_MAP_NODE,false));
    CHECK(aow_city_production_turns(0,0) == 0 && aow_city_production_turns(7,0) == -1);
    CHECK(aow_city_production_turns(11,5) == 3 && aow_city_production_turns(INT32_MAX,2) == 1073741824);
    const int32_t costs[] = {20,40,60,80};
    for (unsigned i = 0; i < 4; ++i) {
        CHECK(aow_city_upgrade_cost(i,AOW_CITY_FORTIFY,NULL) == costs[i]);
        CHECK(aow_city_upgrade_cost(i,AOW_CITY_UPGRADE,costs) == costs[i]);
        CHECK(aow_city_upgrade_cost(i,AOW_CITY_UPGRADE,NULL) == (50 << i));
    }
    CHECK(aow_city_action_turns(AOW_CITY_MIGRATE,false,false,0) == -1);
    CHECK(aow_city_action_turns(AOW_CITY_MIGRATE,true,true,0) == 0);
    CHECK(aow_city_action_turns(AOW_CITY_MIGRATE,true,false,9) == 3);
    CHECK(aow_city_action_turns(AOW_CITY_MIGRATE,true,false,10) == 4);
    CHECK(aow_city_action_turns(AOW_CITY_MIGRATE,true,false,20) == 5);
    CHECK(aow_city_action_turns(AOW_CITY_MIGRATE,true,false,UINT64_MAX) == 5);
    CHECK(aow_race_relation(&race,1) == 12 && !aow_race_relation(&race,-1));
    CHECK(!aow_race_relation(&race,2) && !aow_race_relation(NULL,0));
    CHECK(aow_city_morale(&city,-10) == 28);
    CHECK(aow_city_civil_status(-31,1) == AOW_CIVIL_UNRULY);
    CHECK(aow_city_civil_status(-30,1) == AOW_CIVIL_UNREST);
    CHECK(aow_city_civil_status(-11,1) == AOW_CIVIL_UNREST);
    CHECK(aow_city_civil_status(-10,1) == AOW_CIVIL_STABLE);
    CHECK(aow_city_civil_status(9,2) == AOW_CIVIL_STABLE);
    CHECK(aow_city_civil_status(10,1) == AOW_CIVIL_OPPRESSED);
    CHECK(aow_city_civil_status(29,2) == AOW_CIVIL_CONTENT);
    CHECK(aow_city_civil_status(30,1) == AOW_CIVIL_SLAVERY);
    CHECK(aow_city_civil_status(30,2) == AOW_CIVIL_CHEERFUL);
    aow_rng_t rng = seeded(47), ref = rng;
    CHECK(!aow_city_rebellion(&rng,AOW_CIVIL_STABLE) && rng.state == ref.state);
    CHECK(!aow_city_rebellion(&rng,AOW_CIVIL_CONTENT) && rng.state == ref.state);
    for (int i = 0; i < 100; ++i) {
        CHECK(aow_city_rebellion(&rng,AOW_CIVIL_UNRULY) == (aow_rng_next_range_u32(&ref,0,100)<=50));
        CHECK(aow_city_rebellion(&rng,AOW_CIVIL_UNREST) == (aow_rng_next_range_u32(&ref,0,100)<=10));
        CHECK(rng.state == ref.state);
    }
    for (uint32_t boundary = 10; boundary <= 50; boundary += 40) {
        bool found = false;
        for (uint32_t seed = 0; seed < 10000 && !found; ++seed) {
            rng = seeded(seed); ref = rng;
            if (aow_rng_next_range_u32(&ref,0,100) == boundary) {
                CHECK(aow_city_rebellion(&rng, boundary == 10 ? AOW_CIVIL_UNREST : AOW_CIVIL_UNRULY));
                found = true;
            }
        }
        CHECK(found);
    }
    CHECK(aow_unit_morale(60,10,-40,false) == 30);
    CHECK(aow_unit_morale(10,-10,-80,false) == 0);
    CHECK(aow_unit_morale(90,10,10,false) == 100);
    CHECK(aow_unit_morale(0,0,-80,true) == 50);
    const uint8_t level[] = {1,10,11,20,21,30};
    const int xp[] = {0,135,155,335,360,585};
    for (size_t i = 0; i < COUNT(level); ++i)
        CHECK(aow_hero_xp_for_level(level[i]) == xp[i]);
    CHECK(aow_hero_upgrade_points(3,5) == 40 && !aow_hero_upgrade_points(1,30));
    aow_unit_stats_t s = aow_hero_stat_upgrade_costs();
    CHECK(s.hp == 5 && s.mp == 2 && s.attack == 5 && s.defense == 5 &&
          s.damage == 10 && s.resistance == 5);
    const int mana[] = {40,50,60,70,80};
    for (unsigned grade = 1; grade <= 5; ++grade) {
        aow_power_allocation_t p = aow_spell_allocate_power(99,20,grade,true);
        CHECK(p.research == 10 && p.mana == mana[grade-1]);
    }
    aow_power_allocation_t p = aow_spell_allocate_power(15,50,0,false);
    CHECK(p.research == 8 && p.mana == 7);
    int32_t remaining = 12;
    CHECK(!aow_spell_research(&remaining,8) && remaining == 4);
    CHECK(aow_spell_research(&remaining,7) == 3 && !remaining);
    aow_spell_def_t a = {.cast_cost=25,.upkeep=5}, b = {.upkeep=2};
    const aow_spell_def_t *active[] = {&b,NULL,&a,&b};
    CHECK(aow_spell_cast_cost(&a) == 25 && !aow_spell_cast_cost(NULL));
    CHECK(aow_spell_total_upkeep(active,4) == 9);
    CHECK(aow_spell_upkeep_cancel(active,4) == 3);
    CHECK(aow_spell_upkeep_cancel(active,0) == SIZE_MAX);
    CHECK(aow_spell_dispel_cost(25,33) == 17 && aow_spell_dispel_cost(25,110) == 50);
    for (unsigned chance = 0; chance <= 100; chance += 5)
        CHECK(aow_spell_dispel(&rng,chance) == (aow_rng_next_range_u32(&ref,0,100)<chance));
    CHECK(rng.state == ref.state);
    CHECK(aow_alignment_shift(AOW_ALIGN_NEUTRAL,1) == AOW_ALIGN_PURE_NEUTRAL);
    CHECK(aow_alignment_shift(AOW_ALIGN_GOOD,-3) == AOW_ALIGN_EVIL);
    CHECK(aow_alignment_shift(AOW_ALIGN_EVIL,10) == AOW_ALIGN_PURE_GOOD);
    CHECK(aow_alignment_shift(AOW_ALIGN_GOOD,-10) == AOW_ALIGN_PURE_EVIL);
    CHECK(aow_alignment_shift(AOW_ALIGN_NONE,1) == AOW_ALIGN_NONE);
}

static void bugfix(void)
{
    aow_bugfix_flags_t f = aow_bugfix_flags_defaults(false), v = aow_bugfix_flags_defaults(true);
    CHECK(!f.vanilla_rules && f.fix_mapviewer_showscene_crash && f.fix_ai_blocked_gate_freeze &&
          f.fix_simturn_combat_spell_desync);
    CHECK(v.vanilla_rules && !v.fix_mapviewer_showscene_crash && !v.fix_ai_blocked_gate_freeze &&
          !v.fix_simturn_combat_spell_desync);
    aow_scene_rect_t scene = {-3,2,10,10}, view = {0,0,8,8}, draw;
    CHECK(aow_bugfix_scene_guard(&f,true,true,true,true,true,true,scene,view,&draw));
    CHECK(draw.x == 0 && draw.y == 2 && draw.width == 7 && draw.height == 6);
    CHECK(aow_bugfix_scene_guard(&v,true,true,true,true,true,true,scene,view,&draw));
    CHECK(draw.x == -3 && draw.y == 2 && draw.width == 10 && draw.height == 10);
    scene.x = 8;
    CHECK(!aow_bugfix_scene_guard(&f,true,true,true,true,true,true,scene,view,&draw));
    CHECK(aow_bugfix_scene_guard(&v,true,true,true,true,true,true,scene,view,&draw));
    scene.x = INT32_MAX;
    CHECK(!aow_bugfix_scene_guard(&v,true,true,true,true,true,true,scene,view,&draw));
    CHECK(!aow_bugfix_scene_guard(&f,true,true,true,true,true,true,scene,view,&draw));
    aow_turn_progress_t t = {.movement=10};
    CHECK(aow_bugfix_gate_guard(&f,t,t,true,false) == AOW_GATE_REPLAN);
    CHECK(aow_bugfix_gate_guard(&f,t,t,true,true) == AOW_GATE_DONE);
    CHECK(aow_bugfix_gate_guard(&f,t,t,false,false) == AOW_GATE_DONE);
    CHECK(aow_bugfix_gate_guard(&v,t,t,true,true) == AOW_GATE_CONTINUE);
    for (unsigned i = 0; i < 2; ++i) {
        const aow_bugfix_flags_t *flags = i ? &v : &f;
        CHECK(aow_bugfix_spell_guard(flags,1,1,true,true,false));
        CHECK(!aow_bugfix_spell_guard(flags,1,1,false,true,false));
        CHECK(aow_bugfix_spell_guard(flags,1,1,true,true,true) == (i != 0));
        CHECK(aow_bugfix_spell_guard(flags,1,1,true,false,false) == (i != 0));
        CHECK(aow_bugfix_spell_guard(flags,1,2,true,true,false) == (i != 0));
    }
}

int main(void)
{
    synthetic();
    rank_tests();
    ranged_tests();
    damage();
    melee();
    geometry();
    movement();
    vision();
    economy();
    bugfix();
    const char *dir = getenv("AOW_DATA_DIR");
    if (dir && *dir) corpus(dir);
    puts("test_l3_rules: ok");
    return 0;
}
