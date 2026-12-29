/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/sim_internal.h"
#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

void aow_sim_hero_award_xp(aow_sim_t *s, int32_t owner, aow_sim_pos_t pos,
                           aow_sim_hero_t *h, int32_t xp)
{
    if (!s || !h || xp <= 0) return;
    h->xp = h->xp > INT32_MAX - xp ? INT32_MAX : h->xp + xp;
    uint8_t max_level = 30;
    if (s->map.max_hero_level > 0 && s->map.max_hero_level <= 255)
        max_level = (uint8_t)s->map.max_hero_level;
    else if (s->map.max_hero_level > 255)
        max_level = 255;
    while (h->level >= 0 && h->level < max_level &&
           h->xp >= aow_hero_xp_for_level((uint8_t)(h->level + 1))) {
        ++h->level;
        h->skill_points = h->skill_points > INT32_MAX - 10 ? INT32_MAX : h->skill_points + 10;
        aow_sim_push_event(s, owner, AOW_SIM_EV_HERO_LEVELUP, pos, h->level, "Hero level up");
    }
}

static aow_sim_player_t *player(aow_sim_t *s, int32_t id)
{ for (size_t i=0;i<s->player_count;i++) if (s->players[i].id==id) return &s->players[i]; return NULL; }
static int32_t add_income(int32_t balance, int32_t income)
{ int64_t sum=(int64_t)balance+income; return sum>INT32_MAX?INT32_MAX:sum<0?0:(int32_t)sum; }
static aow_sim_stack_t *stack(aow_sim_t *s, uint32_t id)
{ for (size_t i=0;i<s->stack_count;i++) if (s->stacks[i].id==id && s->stacks[i].unit_count) return &s->stacks[i]; return NULL; }
static aow_sim_unit_t *unit(aow_sim_t *s, uint32_t id)
{ for (size_t i=0;i<s->unit_count;i++) if (s->units[i].id==id) return &s->units[i]; return NULL; }
static aow_sim_city_t *city(aow_sim_t *s, uint32_t id)
{ return id<s->city_count ? &s->cities[id] : NULL; }
static const aow_spell_def_t *spell(const aow_sim_t *s, int32_t id, size_t *index)
{ if (s->rules) for (size_t i=0;i<s->rules->spell_count;i++) if (s->rules->spells[i].id==id) { if(index) *index=i; return &s->rules->spells[i]; } return NULL; }
static const aow_unit_def_t *unit_def(const aow_sim_t *s, int32_t id)
{ if(s->rules) for(size_t i=0;i<s->rules->unit_count;i++) if(s->rules->units[i].resource.id==id) return &s->rules->units[i]; return NULL; }
static bool bit_get(const aow_sim_bitset_t *b, size_t n)
{ return b->bits && n<b->bit_count && (b->bits[n/8] & (1u<<(n%8)))!=0; }
static void remove_player_global_spell(aow_sim_t *s, aow_sim_player_t *tp,
                                       size_t spell_ix, int32_t spell_id)
{
    if (tp->active_global_spells.bits && spell_ix < tp->active_global_spells.bit_count)
        tp->active_global_spells.bits[spell_ix / 8] &= (uint8_t)~(1u << (spell_ix % 8));
    if (spell_id >= 0 && s->hex_overlays && s->hex_overlay_owner && s->hex_overlay_spell) {
        for (size_t i = 0; i < s->hex_count; ++i) {
            if (s->hex_overlay_owner[i] == tp->id && s->hex_overlay_spell[i] == spell_id) {
                s->hex_overlays[i] = AOW_HEX_OV_NONE;
                s->hex_overlay_owner[i] = -1;
                s->hex_overlay_spell[i] = -1;
            }
        }
    }
}
static bool contains_ci(const char *text, const char *part)
{
    if (!text || !part) return false;
    for (; *text; ++text) {
        const char *a=text, *b=part;
        while (*a && *b && tolower((unsigned char)*a)==tolower((unsigned char)*b)) { ++a; ++b; }
        if (!*b) return true;
    }
    return false;
}
static uint8_t hex_overlay_at(const aow_sim_t *s, int32_t x, int32_t y, int32_t level)
{
    if (!s || !s->hex_overlays || level < 0 || level >= s->map.level_count ||
        level >= AOW_MAP_MAX_LEVELS) return AOW_HEX_OV_NONE;
    const aow_map_level_t *l = &s->map.levels[level];
    if (x < 0 || y < 0 || x >= l->width || y >= l->height) return AOW_HEX_OV_NONE;
    size_t cell = (size_t)y * l->width + (size_t)x;
    for (int32_t z = 0; z < level; ++z)
        cell += (size_t)s->map.levels[z].width * s->map.levels[z].height;
    return cell < s->hex_count ? s->hex_overlays[cell] : AOW_HEX_OV_NONE;
}
static bool eq_trimmed_ci(const char *text, const char *name)
{
    if (!text || !name) return false;
    while (*text && (unsigned char)*text <= ' ') ++text;
    const char *end = text + strlen(text);
    while (end > text && (unsigned char)end[-1] <= ' ') --end;
    while (text < end && *name &&
           tolower((unsigned char)*text) == tolower((unsigned char)*name)) {
        ++text;
        ++name;
    }
    return text == end && !*name;
}
static bool unit_has_fast_healing(const aow_sim_t *s, const aow_sim_unit_t *u)
{
    if (!s || !u || !s->rules) return false;
    for (size_t i = 0; i < s->rules->ability_count; ++i) {
        const aow_ability_def_t *a = &s->rules->abilities[i];
        if (a->id < 0 || !a->description) continue;
        size_t id = (size_t)a->id;
        if ((bit_get(&u->abilities, id) || (id < 64 && (u->enchantments & (UINT64_C(1) << id)))) &&
            (eq_trimmed_ci(a->description, "fast healing") ||
             eq_trimmed_ci(a->description, "regeneration") ||
             eq_trimmed_ci(a->description, "gives the unit an increased rate of healing") ||
             eq_trimmed_ci(a->description, "gives the unit an increased rate of healing.")))
            return true;
    }
    return false;
}
uint64_t aow_sim_city_spell_bit(const char *name)
{
    if (contains_ci(name,"spy")) return AOW_CITY_CITY_SPY;
    if (contains_ci(name,"wall of fire")) return AOW_CITY_WALL_OF_FIRE;
    if (contains_ci(name,"thorn")) return AOW_CITY_WALL_OF_THORNS;
    if (contains_ci(name,"enchanted road")) return AOW_CITY_ENCHANTED_ROADS;
    if (contains_ci(name,"gold rush")) return AOW_CITY_GOLD_RUSH;
    if (contains_ci(name,"fountain of life")) return AOW_CITY_FOUNTAIN_OF_LIFE;
    if (contains_ci(name,"anti-magic") || contains_ci(name,"antimagic")) return AOW_CITY_ANTI_MAGIC_SHELL;
    if (contains_ci(name,"warmonger")) return AOW_CITY_WARMONGER;
    return 0;
}
static void sync_movement_modifiers(aow_sim_t *s)
{
    bool any_air_mastery[AOW_MAP_DIPLOMACY_SLOTS] = {false};
    bool has_roads[AOW_MAP_DIPLOMACY_SLOTS] = {false};
    bool has_wind[AOW_MAP_DIPLOMACY_SLOTS] = {false};
    for (size_t i = 0; i < s->city_count; ++i) {
        const aow_sim_city_t *c = &s->cities[i];
        if (c->razed || c->kind != AOW_STRUCTURE_CITY) continue;
        if (c->owner >= 0 && c->owner < AOW_MAP_DIPLOMACY_SLOTS &&
            ((c->named_enchantments | (uint32_t)c->enchantments) & AOW_CITY_ENCHANTED_ROADS))
            has_roads[c->owner] = true;
    }
    if (s->rules && s->rules->spells) {
        for (size_t i = 0; i < s->player_count; ++i) {
            const aow_sim_player_t *p = &s->players[i];
            if (!p->alive || p->id < 0 || p->id >= AOW_MAP_DIPLOMACY_SLOTS) continue;
            for (size_t j = 0; j < s->rules->spell_count && j < p->active_global_spells.bit_count; ++j) {
                if (!bit_get(&p->active_global_spells, j)) continue;
                const char *dn = s->rules->spells[j].description;
                if (contains_ci(dn, "enchanted road")) has_roads[p->id] = true;
                if (contains_ci(dn, "air mastery")) any_air_mastery[p->id] = true;
                if (contains_ci(dn, "wind walking")) has_wind[p->id] = true;
            }
        }
    }
    for (size_t i = 0; i < s->stack_count; ++i) {
        aow_sim_stack_t *st = &s->stacks[i];
        if (!st->unit_count || st->owner < 0 || st->owner >= AOW_MAP_DIPLOMACY_SLOTS) continue;
        bool enemy_air = false;
        for (int32_t k = 0; k < AOW_MAP_DIPLOMACY_SLOTS; ++k)
            if (k != st->owner && any_air_mastery[k]) { enemy_air = true; break; }
        st->movement_modifiers.enchanted_roads = has_roads[st->owner];
        st->movement_modifiers.air_mastery = any_air_mastery[st->owner];
        st->movement_modifiers.enemy_air_mastery = enemy_air;
        st->movement_modifiers.wind_walking = has_wind[st->owner];
    }
}
bool aow_sim_city_has_spell(const aow_sim_city_t *c, const aow_spell_def_t *d, size_t spell_ix)
{
    return c && d && bit_get(&c->active_spells, spell_ix);
}
bool aow_sim_player_has_global_spell(const aow_sim_player_t *p,
                                     const aow_spell_def_t *d, size_t spell_ix)
{
    return p && d && bit_get(&p->active_global_spells, spell_ix);
}
bool aow_sim_spell_is_instant_world(const aow_spell_def_t *d)
{
    if (!d || (d->category != AOW_SPELL_GLOBAL && d->category != AOW_SPELL_ENCHANTMENT))
        return false;
    return contains_ci(d->description, "scry") || contains_ci(d->description, "clairvoyance") ||
           contains_ci(d->description, "reveal") || contains_ci(d->description, "vision") ||
           contains_ci(d->description, "animate ruin") || contains_ci(d->description, "raise ruin");
}
static uint8_t world_spell_overlay(const char *name)
{
    if (contains_ci(name,"winter") || contains_ci(name,"blizzard") || contains_ci(name,"freeze")) return AOW_HEX_OV_ICE;
    if (contains_ci(name,"dehydrate") || contains_ci(name,"desert") || contains_ci(name,"barren")) return AOW_HEX_OV_BARREN;
    if (contains_ci(name,"fertile") || contains_ci(name,"bloom") || contains_ci(name,"green")) return AOW_HEX_OV_FERTILE;
    if (contains_ci(name,"desecrate") || contains_ci(name,"unholy") || contains_ci(name,"curse land")) return AOW_HEX_OV_UNHOLY;
    if (contains_ci(name,"consecrate") || contains_ci(name,"sanctify") || contains_ci(name,"holy")) return AOW_HEX_OV_HOLY;
    if (contains_ci(name,"blight") || contains_ci(name,"poison") || contains_ci(name,"plague")) return AOW_HEX_OV_POISON;
    return AOW_HEX_OV_NONE;
}
static bool world_spell(aow_sim_t *s, aow_sim_player_t *p, const char *name, int32_t spell_id, aow_sim_pos_t dst, bool validate_only)
{
    uint8_t overlay = world_spell_overlay(name);
    bool vision=contains_ci(name,"scry") || contains_ci(name,"clairvoyance") || contains_ci(name,"reveal") || contains_ci(name,"vision");
    bool ruins=contains_ci(name,"animate ruin") || contains_ci(name,"raise ruin");
    if (!overlay && !vision && !ruins) return true;
    if (dst.level<0 || dst.level>=s->map.level_count || dst.level>=AOW_MAP_MAX_LEVELS) return false;
    const aow_map_level_t *level=&s->map.levels[dst.level];
    if (dst.x<0 || dst.y<0 || dst.x>=level->width || dst.y>=level->height) return false;
    if (ruins) {
        bool found=false;
        for (size_t i=0; i<s->city_count; ++i) {
            const aow_sim_city_t *site=&s->cities[i];
            if (!site->explored && site->x==dst.x && site->y==dst.y && site->level==dst.level &&
                (site->kind==AOW_STRUCTURE_EXPLORATION || site->kind==AOW_STRUCTURE_DUNGEON || site->kind==AOW_STRUCTURE_ITEM_SITE || site->kind==AOW_STRUCTURE_ITEM)) { found=true; break; }
        }
        if (!found) return false;
    }
    if (validate_only) return true;
    size_t offset=0;
    for (int32_t z=0; z<dst.level; ++z) offset+=(size_t)s->map.levels[z].width*s->map.levels[z].height;
    int radius=vision?3:1;
    struct { int32_t owner; int32_t spell_id; } displaced[16];
    size_t displaced_count = 0;
    for (int64_t y=(int64_t)dst.y-radius; y<=(int64_t)dst.y+radius; ++y) {
        if (y<0 || y>=level->height) continue;
        for (int64_t x=(int64_t)dst.x-radius; x<=(int64_t)dst.x+radius; ++x) {
            if (x<0 || x>=level->width) continue;
            uint64_t distance=aow_hex_distance((aow_hex_t){dst.x,dst.y},(aow_hex_t){(int32_t)x,(int32_t)y});
            size_t cell=offset+(size_t)y*level->width+(size_t)x;
            if (cell>=s->hex_count) continue;
            if (overlay && s->hex_overlays && distance<=1) {
                if (s->hex_overlays[cell] != AOW_HEX_OV_NONE && s->hex_overlay_owner &&
                    s->hex_overlay_spell && s->hex_overlay_spell[cell] >= 0 &&
                    (s->hex_overlay_owner[cell] != p->id || s->hex_overlay_spell[cell] != spell_id)) {
                    size_t k = 0;
                    while (k < displaced_count &&
                           (displaced[k].owner != s->hex_overlay_owner[cell] ||
                            displaced[k].spell_id != s->hex_overlay_spell[cell])) ++k;
                    if (k == displaced_count && displaced_count < 16) {
                        displaced[displaced_count].owner = s->hex_overlay_owner[cell];
                        displaced[displaced_count].spell_id = s->hex_overlay_spell[cell];
                        ++displaced_count;
                    }
                }
                s->hex_overlays[cell] = overlay;
                if (s->hex_overlay_owner) s->hex_overlay_owner[cell] = p->id;
                if (s->hex_overlay_spell) s->hex_overlay_spell[cell] = spell_id;
            }
            if (vision && distance<=3) {
                if (p->shroud.bits && cell<p->shroud.bit_count) p->shroud.bits[cell/8]&=(uint8_t)~(1u<<(cell%8));
                if (p->fog && p->fog[cell]<UINT32_MAX) ++p->fog[cell];
            }
        }
    }
    for (size_t k = 0; k < displaced_count; ++k) {
        bool remains = false;
        for (size_t c = 0; c < s->hex_count; ++c) {
            if (s->hex_overlay_owner[c] == displaced[k].owner &&
                s->hex_overlay_spell[c] == displaced[k].spell_id) {
                remains = true;
                break;
            }
        }
        if (!remains) {
            aow_sim_player_t *dp = player(s, displaced[k].owner);
            size_t dix = 0;
            const aow_spell_def_t *ds = spell(s, displaced[k].spell_id, &dix);
            if (dp && ds && world_spell_overlay(ds->description) != AOW_HEX_OV_NONE &&
                !contains_ci(ds->description,"scry") && !contains_ci(ds->description,"clairvoyance") &&
                !contains_ci(ds->description,"reveal") && !contains_ci(ds->description,"vision") &&
                !contains_ci(ds->description,"animate ruin") && !contains_ci(ds->description,"raise ruin")) {
                if (dp->active_global_spells.bits && dix < dp->active_global_spells.bit_count)
                    dp->active_global_spells.bits[dix / 8] &= (uint8_t)~(1u << (dix % 8));
            }
        }
    }
    if (ruins) for (size_t i=0; i<s->city_count; ++i) {
        aow_sim_city_t *site=&s->cities[i];
        if ((site->kind==AOW_STRUCTURE_EXPLORATION || site->kind==AOW_STRUCTURE_DUNGEON || site->kind==AOW_STRUCTURE_ITEM_SITE || site->kind==AOW_STRUCTURE_ITEM) && site->x==dst.x && site->y==dst.y && site->level==dst.level && !site->explored) {
            site->explored=true;
            size_t cell=offset+(size_t)dst.y*level->width+(size_t)dst.x;
            if (p->shroud.bits && cell<p->shroud.bit_count) p->shroud.bits[cell/8]&=(uint8_t)~(1u<<(cell%8));
            aow_sim_push_event(s,p->id,AOW_SIM_EV_SITE_MANA,dst,0,"Ruins revealed");
        }
    }
    return true;
}
static int32_t leader_spellcasting_level(const aow_sim_t *s, const aow_sim_unit_t *u)
{
    int32_t level = 0;
    if (u && u->spellcasting_level > 0) return u->spellcasting_level;
    if (!s->rules || !u) return 0;
    for (size_t i = 0; i < s->rules->ability_count; ++i) {
        const aow_ability_def_t *a = &s->rules->abilities[i];
        if (a->id < 0 || !bit_get(&u->abilities, (size_t)a->id) || !a->description) continue;
        const char *x = a->description, *y = "spellcasting";
        while (isspace((unsigned char)*x)) ++x;
        while (*x && *y && tolower((unsigned char)*x) == tolower((unsigned char)*y)) { ++x; ++y; }
        while (isspace((unsigned char)*x)) ++x;
        if (*x || *y) continue;
        int32_t value = a->value > 0 ? a->value : 1;
        if (value > level) level = value;
    }
    return level;
}
bool aow_sim_player_has_named_spell(const aow_sim_t *s, const aow_sim_player_t *p, const char *name)
{
    if (!s || !p || !name || !s->rules || !s->rules->spells || !p->active_global_spells.bits)
        return false;
    size_t max_bits = s->rules->spell_count < p->active_global_spells.bit_count
        ? s->rules->spell_count : p->active_global_spells.bit_count;
    size_t nbytes = (max_bits + 7u) / 8u;
    for (size_t b = 0; b < nbytes; ++b) {
        uint8_t byte = p->active_global_spells.bits[b];
        if (!byte) continue;
        for (unsigned bit = 0; bit < 8u; ++bit) {
            if (!(byte & (1u << bit))) continue;
            size_t j = b * 8u + bit;
            if (j >= max_bits) break;
            if (contains_ci(s->rules->spells[j].description, name)) return true;
        }
    }
    return false;
}
bool aow_sim_global_spell_active(const aow_sim_t *s, const char *name)
{
    if (!s || !name || !s->rules || !s->rules->spells) return false;
    for (size_t i = 0; i < s->player_count; ++i) {
        if (!s->players[i].alive) continue;
        if (aow_sim_player_has_named_spell(s, &s->players[i], name)) return true;
    }
    return false;
}
const char *aow_sim_alignment_attitude(aow_alignment_t a, aow_alignment_t b)
{
    static const char *const table[7][7] = {
        /* PG */ {"Friendly","Friendly","Polite","Neutral","Wary","Hostile","Neutral"},
        /* G  */ {"Friendly","Friendly","Polite","Neutral","Wary","Hostile","Neutral"},
        /* PN */ {"Polite","Polite","Friendly","Polite","Wary","Wary","Neutral"},
        /* N  */ {"Neutral","Neutral","Polite","Polite","Neutral","Wary","Neutral"},
        /* E  */ {"Wary","Wary","Wary","Neutral","Polite","Polite","Neutral"},
        /* PE */ {"Hostile","Hostile","Wary","Wary","Polite","Friendly","Neutral"},
        /* No */ {"Neutral","Neutral","Neutral","Neutral","Neutral","Neutral","Neutral"}
    };
    unsigned ia = (unsigned)a < 7u ? (unsigned)a : 6u;
    unsigned ib = (unsigned)b < 7u ? (unsigned)b : 6u;
    return table[ia][ib];
}
static void mark_unit_summoned(aow_sim_unit_t *u, int32_t mana_upkeep)
{
    if (!u) return;
    u->is_summoned = true;
    u->summon_upkeep = mana_upkeep > 0 ? mana_upkeep : 0;
    size_t need = (0x9bu / 8u) + 1u;
    if (!u->abilities.bits || u->abilities.bit_count <= 0x9bu) {
        size_t old_bytes = (u->abilities.bit_count + 7u) / 8u;
        uint8_t *nb = aow_realloc(u->abilities.bits, need);
        if (nb) {
            if (need > old_bytes) memset(nb + old_bytes, 0, need - old_bytes);
            u->abilities.bits = nb;
            u->abilities.bit_count = need * 8u;
        }
    }
    if (u->abilities.bits && u->abilities.bit_count > 0x9bu)
        u->abilities.bits[0x9bu / 8u] |= (uint8_t)(1u << (0x9bu % 8u));
}
static void kill_and_detach_unit(aow_sim_t *s, size_t unit_ix)
{
    if (!s || unit_ix >= s->unit_count) return;
    aow_sim_unit_t *u = &s->units[unit_ix];
    u->hp = 0;
    for (size_t si = 0; si < s->stack_count; ++si) {
        aow_sim_stack_t *st = &s->stacks[si];
        if (st->id != u->stack_id) continue;
        for (size_t k = 0; k < st->unit_count && k < AOW_SIM_STACK_MAX; ++k) {
            if (st->unit_indices[k] != (uint32_t)unit_ix) continue;
            for (size_t m = k + 1; m < st->unit_count && m < AOW_SIM_STACK_MAX; ++m)
                st->unit_indices[m - 1] = st->unit_indices[m];
            st->unit_count--;
            break;
        }
        break;
    }
}
static bool ruleset_has_spellcasting_ability(const aow_sim_t *s)
{
    if (!s || !s->rules) return false;
    for (size_t i = 0; i < s->rules->ability_count; ++i) {
        const char *x = s->rules->abilities[i].description, *y = "spellcasting";
        if (!x) continue;
        while (isspace((unsigned char)*x)) ++x;
        while (*x && *y && tolower((unsigned char)*x) == tolower((unsigned char)*y)) { ++x; ++y; }
        while (isspace((unsigned char)*x)) ++x;
        if (!*x && !*y) return true;
    }
    return false;
}
int32_t aow_sim_unit_gold_upkeep(const aow_sim_t *s, const aow_sim_unit_t *u)
{
    if (!s || !u || u->hp <= 0 || u->is_leader) return 0;
    if (u->is_summoned || bit_get(&u->abilities, 0x9bu)) return 0;
    if (u->hero_index >= 0 && (size_t)u->hero_index < s->hero_count) {
        int64_t lvl = s->heroes[u->hero_index].level;
        if (lvl < 1) lvl = 1;
        int64_t up = 2 * lvl + 5;
        return up > INT32_MAX ? INT32_MAX : (int32_t)up;
    }
    if (s->rules && u->def_index >= 0 && (size_t)u->def_index < s->rules->unit_count &&
        s->rules->units[u->def_index].upkeep > 0)
        return s->rules->units[u->def_index].upkeep;
    return 0;
}
int32_t aow_sim_player_gold_upkeep(const aow_sim_t *s, const aow_sim_player_t *p)
{
    if (!s || !p) return 0;
    int64_t total = 0;
    for (size_t i = 0; i < s->unit_count; ++i) {
        const aow_sim_unit_t *u = &s->units[i];
        if (u->owner != p->id || u->hp <= 0) continue;
        total += aow_sim_unit_gold_upkeep(s, u);
        if (total > INT32_MAX) return INT32_MAX;
    }
    return (int32_t)total;
}
int32_t aow_sim_player_mana_upkeep(const aow_sim_t *s, const aow_sim_player_t *p)
{
    if (!s || !p) return 0;
    int64_t total = 0;
    for (size_t j = 0; j < p->active_global_spells.bit_count; ++j) {
        if (!bit_get(&p->active_global_spells, j)) continue;
        const aow_spell_def_t *sp = s->rules && s->rules->spells && j < s->rules->spell_count
            ? &s->rules->spells[j] : NULL;
        int32_t up = sp ? sp->upkeep : 5;
        if (up > 0) {
            total += up;
            if (total > INT32_MAX) return INT32_MAX;
        }
    }
    for (size_t i = 0; i < s->unit_count; ++i) {
        const aow_sim_unit_t *u = &s->units[i];
        if (u->owner != p->id || u->hp <= 0 || !u->is_summoned || u->summon_upkeep <= 0) continue;
        total += u->summon_upkeep;
        if (total > INT32_MAX) return INT32_MAX;
    }
    return (int32_t)total;
}
static void bit_set(aow_sim_bitset_t *b, size_t n)
{ if(b->bits && n<b->bit_count) b->bits[n/8] |= (uint8_t)(1u<<(n%8)); }
static bool at(int32_t x,int32_t y,int32_t z,aow_sim_pos_t p)
{ return x==p.x && y==p.y && z==p.level; }
static aow_sim_pos_t pos(const aow_sim_stack_t *st)
{ return (aow_sim_pos_t){st->x,st->y,st->level}; }
static int32_t mp(const aow_sim_t *s,const aow_sim_stack_t *st)
{ int32_t m=INT32_MAX; for(size_t i=0;i<st->unit_count;i++) { uint32_t n=st->unit_indices[i]; if(n<s->unit_count && s->units[n].hp>0 && s->units[n].mp<m) m=s->units[n].mp; } return m==INT32_MAX?0:m; }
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
static void move_stack(aow_sim_t *s,aow_sim_stack_t *st,aow_sim_pos_t p,int32_t cost)
{
    int32_t dir=-1;
    if(p.x!=st->x || p.y!=st->y) dir=hex_dir_between(st->x,st->y,p.x,p.y);
    st->x=p.x; st->y=p.y; st->level=p.level;
    for(size_t i=0;i<st->unit_count;i++) {
        uint32_t n=st->unit_indices[i];
        if(n>=s->unit_count) continue;
        aow_sim_unit_t *u=&s->units[n];
        u->x=p.x; u->y=p.y; u->level=p.level;
        if(dir>=0) u->facing=dir;
        if(u->hp>0) u->mp-=cost;
        u->moved=true;
        if(u->transport_capacity>0 && u->hp>0) {
            for(size_t j=0;j<s->stack_count;j++) {
                aow_sim_stack_t *pax=&s->stacks[j];
                if(pax==st || !pax->unit_count || pax->transporter_id!=u->id) continue;
                pax->x=p.x; pax->y=p.y; pax->level=p.level;
                for(size_t k=0;k<pax->unit_count;k++) {
                    uint32_t pn=pax->unit_indices[k];
                    if(pn<s->unit_count) {
                        s->units[pn].x=p.x; s->units[pn].y=p.y; s->units[pn].level=p.level;
                        if(dir>=0) s->units[pn].facing=dir;
                        s->units[pn].moved=true;
                    }
                }
            }
        }
    }
}
static void owner(aow_sim_t *s,aow_sim_city_t *c,int32_t id)
{ c->owner=id; if(c->structure_index<s->map.structure_count) s->map.structures[c->structure_index].owner_player=(uint8_t)id; }
static uint8_t city_relation_tier(const aow_sim_t *s, const aow_sim_city_t *c)
{
    for (size_t i = 0; i < s->player_count; ++i) {
        const aow_sim_player_t *p = &s->players[i];
        if (p->id != c->owner) continue;
        if (p->race_id == c->race_id) return 3;
        if (s->rules) for (size_t j = 0; j < s->rules->race_count; ++j)
            if (s->rules->races[j].resource.id == p->race_id) {
                int32_t relation = aow_race_relation(&s->rules->races[j], c->race_id);
                return (uint8_t)(relation < 0 ? 0 : relation > 3 ? 3 : relation);
            }
        break;
    }
    return 0;
}
static aow_city_rules_state_t city_state(const aow_sim_t *s, const aow_sim_city_t *c)
{
    uint8_t tier = (uint8_t)(c->city_size > 0 ? (c->city_size > 4 ? 3 : c->city_size - 1) : 0);
    return (aow_city_rules_state_t){.tier=tier,.walls=(uint8_t)c->walls,.relation_tier=city_relation_tier(s,c),.crops=c->crops,.population=c->population,.action=c->action,.anarchy=c->anarchy,.razed=c->razed,.gold_rush=(c->enchantments&AOW_CITY_GOLD_RUSH)!=0};
}
static bool power_leak_active(const aow_sim_t *s)
{
    if (!s->rules) return false;
    for (size_t i = 0; i < s->rules->spell_count; ++i) {
        const aow_spell_def_t *d = &s->rules->spells[i];
        if (d->category != AOW_SPELL_GLOBAL || !d->description) continue;
        const char *a = d->description, *b = "Power Leak";
        while (isspace((unsigned char)*a)) ++a;
        while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) { ++a; ++b; }
        while (isspace((unsigned char)*a)) ++a;
        if (*a || *b) continue;
        for (size_t j = 0; j < s->player_count; ++j)
            if (s->players[j].alive && aow_sim_player_has_global_spell(&s->players[j], d, i)) return true;
    }
    return false;
}
void aow_sim_calc_player_income(const aow_sim_t *s, const aow_sim_player_t *p,
                                int32_t *gold, int32_t *power, int32_t *mana)
{
    int64_t gross_gold = p->base_gold_income;
    *power = 0;
    for (size_t j = 0; j < s->city_count; ++j) {
        const aow_sim_city_t *c = &s->cities[j];
        if (c->owner != p->id || c->razed) continue;
        if (c->kind == AOW_STRUCTURE_CITY) {
            aow_city_rules_state_t cs = city_state(s,c);
            gross_gold += aow_city_gold_income(&cs) + c->gold_bonus;
            if (c->action == AOW_CITY_TRADE) gross_gold += 10 + c->city_size * 5;
        } else if (c->kind == AOW_STRUCTURE_PRODUCTION)
            gross_gold += aow_structure_gold_income(AOW_MAP_MINE, true);
        if (c->kind == AOW_STRUCTURE_CITY || c->kind == AOW_STRUCTURE_PRODUCTION)
            *power += c->mana_bonus;
    }
    if (p->is_ai) {
        if (p->ai_difficulty == 3) gross_gold *= 2;
        else if (p->ai_difficulty == 4) gross_gold = gross_gold * 5 / 2 + 50;
        else if (p->ai_difficulty == 5) gross_gold = gross_gold * 3 + 100;
    }
    int64_t net_gold = gross_gold - aow_sim_player_gold_upkeep(s, p);
    *gold = net_gold > INT32_MAX ? INT32_MAX : (net_gold < INT32_MIN ? INT32_MIN : (int32_t)net_gold);
    if (p->leader_alive) {
        const aow_sim_unit_t *leader = NULL;
        for (size_t i = 0; i < s->unit_count; ++i)
            if (s->units[i].id == p->leader_unit_id) { leader = &s->units[i]; break; }
        int32_t sc_lvl = leader_spellcasting_level(s, leader);
        int32_t spheres = 0;
        for (size_t j = 0; j < s->hero_count; ++j)
            if (s->heroes[j].unit_id == p->leader_unit_id) { spheres = s->heroes[j].sphere_count; break; }
        if (sc_lvl > 0) {
            int64_t bonus = 5 * (int64_t)sc_lvl + 5;
            int64_t total = (int64_t)(*power) + bonus;
            *power = total > INT32_MAX ? INT32_MAX : (int32_t)total;
        } else if (!ruleset_has_spellcasting_ability(s) && spheres > 0) {
            *power += 5 * spheres + 5;
        }
    }
    int64_t net_mana = (int64_t)aow_spell_allocate_power(*power, p->research_percent,
                                     p->is_ai ? p->ai_difficulty : 0, power_leak_active(s)).mana
                       - aow_sim_player_mana_upkeep(s, p);
    *mana = net_mana > INT32_MAX ? INT32_MAX : (net_mana < INT32_MIN ? INT32_MIN : (int32_t)net_mana);
}
void aow_sim_update_city_morale(aow_sim_t *s,aow_sim_city_t *c)
{
    aow_city_rules_state_t cs=city_state(s,c);
    for(size_t i=0;i<s->unit_count;i++) {
        aow_sim_unit_t *u=&s->units[i];
        if(u->hp>0 && u->owner==c->owner && at(u->x,u->y,u->level,(aow_sim_pos_t){c->x,c->y,c->level})) cs.garrison_weight++;
    }
    int32_t mod=(s->ngplus.modifiers&AOW_NGPLUS_CORRUPTED_DOMAINS)?-20:0;
    if(aow_sim_global_spell_active(s,"harmony")) mod+=15;
    if(aow_sim_global_spell_active(s,"hatred")) {
        const aow_sim_player_t *cp=player(s,c->owner);
        if(!cp || cp->alignment!=AOW_ALIGN_PURE_EVIL) mod-=15;
    }
    c->morale=aow_city_morale(&cs,mod);
    c->civil_status=aow_city_civil_status(c->morale,cs.relation_tier);
}
static bool spawn(aow_sim_t *s,int32_t own,int32_t id,aow_sim_pos_t p)
{
    size_t si=s->stack_count; for(size_t i=0;i<s->stack_count;i++) if(s->stacks[i].owner==own && s->stacks[i].unit_count<AOW_SIM_STACK_MAX && at(s->stacks[i].x,s->stacks[i].y,s->stacks[i].level,p)) { si=i; break; }
    if(s->unit_count>=UINT32_MAX || s->stack_count>=UINT32_MAX) return false;
    if(si==s->stack_count) { void *q=aow_realloc(s->stacks,(s->stack_count+1)*sizeof(*s->stacks)); if(!q) return false; s->stacks=q; memset(&s->stacks[si],0,sizeof(s->stacks[si])); s->stacks[si].id=(uint32_t)si; s->stacks[si].transporter_id=AOW_SIM_NO_ID; s->stacks[si].owner=own; s->stacks[si].x=p.x; s->stacks[si].y=p.y; s->stacks[si].level=p.level; s->stack_count++; }
    void *q=aow_realloc(s->units,(s->unit_count+1)*sizeof(*s->units)); if(!q) return false; s->units=q;
    aow_sim_unit_t *u=&s->units[s->unit_count]; memset(u,0,sizeof(*u)); u->id=(uint32_t)s->unit_count; u->stack_id=s->stacks[si].id; u->owner=own; u->x=p.x; u->y=p.y; u->level=p.level; u->resource_id=id; u->hero_index=-1; u->def_index=-1; u->map_unit_index=-1; u->stats=(aow_unit_stats_t){10,24,3,3,3,3}; u->movement=AOW_MOVE_WALK; u->vision=4; u->damage_types=AOW_DAMAGE_PHYSICAL;
    const aow_unit_def_t *d=unit_def(s,id); if(d) { if(d->stats.hp>0) u->stats.hp=d->stats.hp; if(d->stats.mp>0) u->stats.mp=d->stats.mp; if(d->stats.attack>0) u->stats.attack=d->stats.attack; if(d->stats.defense>0) u->stats.defense=d->stats.defense; if(d->stats.damage>0) u->stats.damage=d->stats.damage; if(d->stats.resistance>0) u->stats.resistance=d->stats.resistance; u->def_index=(int32_t)(d-s->rules->units); if(d->movement_flags>0) u->movement=(uint8_t)d->movement_flags; if(d->vision>0) u->vision=d->vision; }
    if (d && d->abilities.bit_count && d->abilities.bits) {
        if (d->abilities.bit_count > SIZE_MAX - 7u) return false;
        size_t bytes = (d->abilities.bit_count + 7u) / 8u;
        u->abilities.bits = aow_calloc(bytes, 1);
        if (!u->abilities.bits) return false;
        u->abilities.bit_count = d->abilities.bit_count;
        memcpy(u->abilities.bits, d->abilities.bits, bytes);
        aow_sim_sync_unit_vision_flags(s, u);
    }
    u->max_hp=u->hp=u->stats.hp>0?u->stats.hp:1; u->max_mp=u->mp=u->stats.mp>0?u->stats.mp:1; s->stacks[si].unit_indices[s->stacks[si].unit_count++]=(uint32_t)s->unit_count++; return true;
}
static bool summon_adjacent(aow_sim_t *s, int32_t own, int32_t id, aow_sim_pos_t *where)
{
    bool full=false;
    for(size_t i=0;i<s->stack_count;i++) if(s->stacks[i].owner==own && s->stacks[i].unit_count>=AOW_SIM_STACK_MAX && at(s->stacks[i].x,s->stacks[i].y,s->stacks[i].level,*where)) full=true;
    if(!full) return true;
    const aow_map_level_t *level=&s->map.levels[where->level];
    if(!level->hexes) return false;
    const aow_unit_def_t *def=unit_def(s,id);
    uint8_t movement=def && def->movement_flags>0?(uint8_t)def->movement_flags:AOW_MOVE_WALK;
    for(int dir=0;dir<6;dir++) {
        aow_hex_t h=aow_hex_neighbor((aow_hex_t){where->x,where->y},(aow_hex_direction_t)dir);
        if(h.x<0 || h.y<0 || h.x>=level->width || h.y>=level->height) continue;
        aow_sim_pos_t candidate={h.x,h.y,where->level}; bool occupied=false;
        for(size_t i=0;i<s->stack_count;i++) if(s->stacks[i].unit_count && at(s->stacks[i].x,s->stacks[i].y,s->stacks[i].level,candidate) && (s->stacks[i].owner!=own || s->stacks[i].unit_count>=AOW_SIM_STACK_MAX)) occupied=true;
        const aow_map_hex_t *hex=&level->hexes[(size_t)h.y*level->width+(size_t)h.x];
        uint8_t terr = (uint8_t)(hex->terrain_id & 15);
        if (hex_overlay_at(s, h.x, h.y, where->level) == AOW_HEX_OV_ICE &&
            (terr == 0 || terr == 10 || terr == 14)) terr = 3;
        aow_movement_tile_t tile = {terr,
            (uint8_t)(hex->overlay_id >= 0 ? hex->overlay_id & 15 : 0), hex->elevation,
            hex->road_id >= 0 || hex->road_mask != 0, hex->river_mask != 0, hex->overlay_id == 6};
        if(!occupied && aow_movement_cost(movement,tile,tile,(aow_movement_modifiers_t){0})!=AOW_MOVE_IMPASSABLE) { *where=candidate; return true; }
    }
    return false;
}
static void visit(aow_sim_t *s,aow_sim_stack_t *st,aow_sim_player_t *p)
{
    for(size_t i=0;i<s->city_count;i++) { aow_sim_city_t *c=&s->cities[i]; if(!at(c->x,c->y,c->level,pos(st)) || c->razed) continue;
        if(c->kind==AOW_STRUCTURE_CITY || c->kind==AOW_STRUCTURE_PRODUCTION) { if(c->owner!=p->id) { char msg[64]; snprintf(msg,sizeof msg,"Captured %s",c->name && *c->name ? c->name : "site"); owner(s,c,p->id); aow_sim_update_city_morale(s,c); aow_sim_push_event(s,p->id,AOW_SIM_EV_CITY_CAPTURED,pos(st),c->city_size,msg); } }
        if(!c->explored && (c->kind==AOW_STRUCTURE_EXPLORATION || c->kind==AOW_STRUCTURE_ITEM_SITE || c->kind==AOW_STRUCTURE_DUNGEON || c->kind==AOW_STRUCTURE_ITEM)) {
            c->explored=true; uint32_t r=aow_rng_next_range_u32(&s->rng,0,3); aow_sim_hero_t *h=NULL;
            for(size_t j=0;j<st->unit_count;j++) { uint32_t n=st->unit_indices[j]; if(n<s->unit_count && s->units[n].hp>0 && s->units[n].hero_index>=0 && (size_t)s->units[n].hero_index<s->hero_count) { h=&s->heroes[s->units[n].hero_index]; break; } }
            if(r==0 || !h) { int32_t gold=(int32_t)aow_rng_next_range_u32(&s->rng,30,101); char msg[64]; p->gold+=gold; snprintf(msg,sizeof msg,"Found %d gold",gold); aow_sim_push_event(s,p->id,AOW_SIM_EV_SITE_GOLD,pos(st),gold,msg); }
            else if(r==1) { int32_t mana=(int32_t)aow_rng_next_range_u32(&s->rng,15,51); char msg[64]; p->mana+=mana; snprintf(msg,sizeof msg,"Found %d mana",mana); aow_sim_push_event(s,p->id,AOW_SIM_EV_SITE_MANA,pos(st),mana,msg); }
            else { aow_sim_hero_award_xp(s,p->id,pos(st),h,20); for(size_t k=0;k<AOW_SIM_BACKPACK_SLOTS;k++) if(h->backpack[k]<0) { h->backpack[k]=s->rules && s->rules->item_count?s->rules->items[aow_rng_next_range_u32(&s->rng,0,(uint32_t)s->rules->item_count)].id:0; char msg[64]; snprintf(msg,sizeof msg,"Found item %d",h->backpack[k]); aow_sim_push_event(s,p->id,AOW_SIM_EV_SITE_ITEM,pos(st),h->backpack[k],msg); break; } }

        }
    }
}
static bool stack_alive(const aow_sim_t *s, const aow_sim_stack_t *st)
{
    for (size_t k = 0; k < st->unit_count; ++k) {
        uint32_t n = st->unit_indices[k];
        if (n < s->unit_count && s->units[n].hp > 0) return true;
    }
    return false;
}
static void push_story_popup(aow_sim_t *s, uint8_t event_type, int32_t player_id,
                             aow_sim_pos_t where, const char *title, const char *body)
{
    if (!s || (!title && !body)) return;
    if (s->story_count >= AOW_SIM_STORY_QUEUE_MAX) {
        s->story_head = (uint8_t)((s->story_head + 1u) % AOW_SIM_STORY_QUEUE_MAX);
        s->story_count = AOW_SIM_STORY_QUEUE_MAX - 1u;
    }
    uint8_t slot = (uint8_t)((s->story_head + s->story_count) % AOW_SIM_STORY_QUEUE_MAX);
    aow_sim_story_popup_t *sp = &s->story_queue[slot];
    memset(sp, 0, sizeof *sp);
    sp->event_type = event_type;
    sp->player = player_id;
    sp->pos = where;
    snprintf(sp->title, sizeof sp->title, "%s", title && *title ? title : "Event");
    snprintf(sp->body, sizeof sp->body, "%s", body ? body : "");
    s->story_count++;
}

bool aow_sim_pop_story_popup(aow_sim_t *sim, aow_sim_story_popup_t *out)
{
    if (!sim || !out || sim->story_count == 0) return false;
    *out = sim->story_queue[sim->story_head];
    memset(&sim->story_queue[sim->story_head], 0, sizeof sim->story_queue[0]);
    sim->story_head = (uint8_t)((sim->story_head + 1u) % AOW_SIM_STORY_QUEUE_MAX);
    sim->story_count--;
    return true;
}

bool aow_sim_take_event_audio(aow_sim_t *sim, char *song_out, size_t song_cap,
                              char *sample_out, size_t sample_cap)
{
    if (!sim) return false;
    bool had = sim->pending_event_song[0] != '\0' || sim->pending_event_sample[0] != '\0';
    if (!had) return false;
    if (song_out && song_cap)
        snprintf(song_out, song_cap, "%s", sim->pending_event_song);
    if (sample_out && sample_cap)
        snprintf(sample_out, sample_cap, "%s", sim->pending_event_sample);
    sim->pending_event_song[0] = '\0';
    sim->pending_event_sample[0] = '\0';
    return true;
}

static bool event_targets_player(const aow_map_event_t *ev, int32_t player_id)
{
    return ev->target_player == 0 || ev->target_player == 0xffu ||
           (int32_t)ev->target_player == player_id;
}

static void fire_map_event(aow_sim_t *s, size_t index, const aow_sim_player_t *p,
                           aow_sim_pos_t where)
{
    const aow_map_event_t *ev = &s->map.events[index];
    if (ev->type == AOW_EVENT_SIGN) {
        if (!p->is_ai && ((ev->title && *ev->title) || (ev->payload && *ev->payload)))
            push_story_popup(s, (uint8_t)ev->type, p->id, where,
                             ev->title && *ev->title ? ev->title : "Sign",
                             ev->payload ? ev->payload : "");
        return;
    }
    if (p->is_ai) return;
    if (bit_get(&s->event_fired, index)) return;
    bit_set(&s->event_fired, index);
    switch (ev->type) {
    case AOW_EVENT_SONG:
        if (ev->payload && *ev->payload)
            snprintf(s->pending_event_song, sizeof s->pending_event_song, "%s", ev->payload);
        break;
    case AOW_EVENT_SAMPLE:
        if (ev->payload && *ev->payload)
            snprintf(s->pending_event_sample, sizeof s->pending_event_sample, "%s", ev->payload);
        break;
    case AOW_EVENT_TUTORIAL:
        if ((ev->title && *ev->title) || (ev->payload && *ev->payload))
            push_story_popup(s, (uint8_t)ev->type, p->id, where,
                             ev->title && *ev->title ? ev->title : "Tutorial",
                             ev->payload ? ev->payload : "");
        break;
    case AOW_EVENT_FLAG_MESSAGE:
    case AOW_EVENT_MESSAGE:
        if ((ev->title && *ev->title) || (ev->payload && *ev->payload))
            push_story_popup(s, (uint8_t)ev->type, p->id, where,
                             ev->title && *ev->title ? ev->title : "Message",
                             ev->payload ? ev->payload : "");
        break;
    default:
        break;
    }
}

void aow_sim_check_hex_events(aow_sim_t *sim, int32_t player_id, aow_sim_pos_t where)
{
    if (!sim || !sim->map.events || !sim->event_fired.bits) return;
    const aow_sim_player_t *p = player(sim, player_id);
    if (!p || p->is_independent) return;
    for (size_t i = 0; i < sim->map.event_count && i < sim->event_fired.bit_count; ++i) {
        const aow_map_event_t *ev = &sim->map.events[i];
        if (ev->type == AOW_EVENT_OTHER) continue;
        if (ev->x != where.x || ev->y != where.y || ev->level != where.level) continue;
        if (!event_targets_player(ev, p->id)) continue;
        fire_map_event(sim, i, p, where);
    }
}

void aow_sim_check_turn_events(aow_sim_t *sim)
{
    if (!sim || !sim->map.events || !sim->event_fired.bits) return;
    const aow_sim_player_t *p = player(sim, sim->active_player);
    if (!p || p->is_ai || p->is_independent) return;
    for (size_t i = 0; i < sim->map.event_count && i < sim->event_fired.bit_count; ++i) {
        const aow_map_event_t *ev = &sim->map.events[i];
        if (!event_targets_player(ev, p->id)) continue;
        bool is_dawn_flag = ev->type == AOW_EVENT_FLAG_MESSAGE &&
            (ev->trigger_mode == 0 || ev->trigger_mode == 1 || (uint32_t)ev->trigger_mode == sim->turn);
        bool is_start_tut = ev->type == AOW_EVENT_TUTORIAL && ev->x == 0 && ev->y == 0;
        if (!is_dawn_flag && !is_start_tut) continue;
        fire_map_event(sim, i, p, (aow_sim_pos_t){ev->x, ev->y, ev->level});
    }
}

static bool movement(aow_sim_t *s,aow_sim_stack_t *st,aow_sim_player_t *p,aow_sim_pos_t goal)
{
    aow_sim_path_t path={0};
    aow_diplomacy_t diplomacy[AOW_MAP_DIPLOMACY_SLOTS];
    if(s->simultaneous_turns) {
        memcpy(diplomacy,p->diplomacy,sizeof diplomacy);
        for(size_t i=0;i<AOW_MAP_DIPLOMACY_SLOTS;i++) if(p->diplomacy[i]==AOW_DIPLOMACY_WAR) p->diplomacy[i]=AOW_DIPLOMACY_PEACE;
    }
    bool found=aow_sim_find_path(s,st,goal,&path);
    if(s->simultaneous_turns) memcpy(p->diplomacy,diplomacy,sizeof diplomacy);
    if(!found) return false;
    bool moved_any=false;
    for(size_t i=0;i<path.count;i++) { aow_sim_pos_t from=pos(st), to=path.steps[i]; uint8_t cost=aow_sim_stack_move_cost(s,st,from,to); int32_t before_mp=mp(s,st); if(cost==AOW_MOVE_IMPASSABLE || before_mp<cost) break;
        aow_turn_progress_t before={from.x,from.y,from.level,before_mp,st->id,0}, after={to.x,to.y,to.level,before_mp-cost,st->id,0}; if(aow_sim_gate_step_guard(s,before,after,true,false)!=AOW_GATE_CONTINUE) break;
        bool moved=false, failed=false;
        for(size_t j=0;j<s->stack_count && !s->battle.active && !moved;j++) {
            aow_sim_stack_t *other=&s->stacks[j];
            if(other->unit_count && stack_alive(s,other) && other->owner!=st->owner && (other->owner<0 || other->owner>=AOW_MAP_DIPLOMACY_SLOTS || p->diplomacy[other->owner]==AOW_DIPLOMACY_WAR) && at(other->x,other->y,other->level,to)) {
                struct { aow_sim_pos_t pos; int32_t mp; bool moved; } saved[AOW_SIM_STACK_MAX];
                for(size_t k=0;k<st->unit_count;k++) { uint32_t n=st->unit_indices[k]; if(n<s->unit_count) { aow_sim_unit_t *u=&s->units[n]; saved[k].pos=(aow_sim_pos_t){u->x,u->y,u->level}; saved[k].mp=u->mp; saved[k].moved=u->moved; } }
                move_stack(s,st,to,cost); moved=true;
                if(!aow_sim_combat_begin(s,st->id,other->id,NULL)) {
                    st->x=from.x; st->y=from.y; st->level=from.level;
                    for(size_t k=0;k<st->unit_count;k++) { uint32_t n=st->unit_indices[k]; if(n<s->unit_count) { aow_sim_unit_t *u=&s->units[n]; u->x=saved[k].pos.x; u->y=saved[k].pos.y; u->level=saved[k].pos.level; u->mp=saved[k].mp; u->moved=saved[k].moved; } }
                    failed=true;
                }
            }
        }
        if(failed) break;
        moved_any=true;
        if(s->battle.active) break;
        if(!moved) move_stack(s,st,to,cost);
        if (to.level > 0 && to.level < s->map.level_count && s->map.levels[to.level].hexes) {
            aow_map_level_t *tl = &s->map.levels[to.level];
            if (to.x >= 0 && to.y >= 0 && to.x < tl->width && to.y < tl->height) {
                aow_map_hex_t *th = &tl->hexes[(size_t)to.y * tl->width + (size_t)to.x];
                if ((th->terrain_id & 15) == 11) {
                    bool can_dig = true;
                    for (size_t k = 0; k < st->unit_count; ++k) {
                        uint32_t n = st->unit_indices[k];
                        if (n < s->unit_count && s->units[n].hp > 0 &&
                            !aow_sim_unit_has_tunneling(s, &s->units[n])) { can_dig = false; break; }
                    }
                    if (can_dig) { th->terrain_id = 8; th->overlay_id = -1; }
                }
            }
        }
        visit(s,st,p);
        aow_sim_check_hex_events(s,p->id,pos(st));
    } aow_free(path.steps); aow_sim_update_vision(s); return moved_any;
}
static const aow_item_def_t *item_def(const aow_sim_t *s,int32_t id)
{ if(id<0 || !s->rules) return NULL; for(size_t i=0;i<s->rules->item_count;i++) if(s->rules->items[i].id==id) return &s->rules->items[i]; return NULL; }
static aow_unit_stats_t item_bonus(const aow_sim_t *s,int32_t id)
{ const aow_item_def_t *d=item_def(s,id); return d ? d->bonuses : (aow_unit_stats_t){0}; }
static void apply_bonus(aow_sim_unit_t *u,aow_unit_stats_t b,int sign)
{ u->stats.attack+=sign*b.attack; u->stats.defense+=sign*b.defense; u->stats.damage+=sign*b.damage; u->stats.resistance+=sign*b.resistance; u->stats.hp+=sign*b.hp; u->stats.mp+=sign*b.mp; u->max_hp+=sign*b.hp; u->max_mp+=sign*b.mp; if(u->hp>u->max_hp) u->hp=u->max_hp; if(u->mp>u->max_mp) u->mp=u->max_mp; }
static bool strategic(aow_sim_t *s,const aow_sim_cmd_t *cmd,aow_sim_player_t *p)
{
    aow_sim_stack_t *st=stack(s,cmd->actor_id); aow_sim_city_t *c=city(s,cmd->actor_id); aow_sim_unit_t *u=unit(s,cmd->actor_id);
    switch(cmd->kind) {
    case AOW_CMD_MOVE_STACK: return st && st->owner==p->id && movement(s,st,p,cmd->destination);
    case AOW_CMD_SPLIT_STACK: {
        if(!st || st->owner!=p->id || s->stack_count>=UINT32_MAX) return false;
        uint8_t mask=cmd->unit_mask; size_t selected=0; for(size_t i=0;i<st->unit_count;i++) if(mask&(1u<<i)) selected++; if(!selected || selected==st->unit_count || (mask>>st->unit_count)) return false;
        size_t src=(size_t)(st-s->stacks), n=s->stack_count; void *q=aow_realloc(s->stacks,(n+1)*sizeof(*s->stacks)); if(!q) return false; s->stacks=q; st=&s->stacks[src]; aow_sim_stack_t *dst=&s->stacks[n]; *dst=*st; dst->id=(uint32_t)n; dst->unit_count=0; uint8_t count=st->unit_count; st->unit_count=0; for(size_t i=0;i<count;i++) { uint32_t ix=st->unit_indices[i]; if(mask&(1u<<i)) { dst->unit_indices[dst->unit_count++]=ix; if(ix<s->unit_count) s->units[ix].stack_id=dst->id; } else st->unit_indices[st->unit_count++]=ix; } s->stack_count++; return true;
    }
    case AOW_CMD_MERGE_STACK: { aow_sim_stack_t *d=stack(s,cmd->target_id); if(!st || !d || st==d || st->owner!=p->id || d->owner!=p->id || !at(d->x,d->y,d->level,pos(st)) || st->unit_count+d->unit_count>AOW_SIM_STACK_MAX) return false; for(size_t i=0;i<st->unit_count;i++) { uint32_t ix=st->unit_indices[i]; d->unit_indices[d->unit_count++]=ix; if(ix<s->unit_count) s->units[ix].stack_id=d->id; } st->unit_count=0; return true; }
    case AOW_CMD_GUARD: case AOW_CMD_WAIT: if(!st || st->owner!=p->id) return false; for(size_t i=0;i<st->unit_count;i++) if(st->unit_indices[i]<s->unit_count) { aow_sim_unit_t *v=&s->units[st->unit_indices[i]]; if(cmd->kind==AOW_CMD_GUARD) v->guarding=true; else v->waiting=true; } return true;
    case AOW_CMD_ENTER_CAVE: if(!st || st->owner!=p->id || mp(s,st)<2) return false; for(size_t i=0;i<s->city_count;i++) { aow_sim_city_t *v=&s->cities[i]; if((v->kind==AOW_STRUCTURE_CAVE || v->kind==AOW_STRUCTURE_TELEPORT) && at(v->x,v->y,v->level,pos(st))) { aow_sim_pos_t dst=v->has_link?(aow_sim_pos_t){v->dst_x,v->dst_y,v->dst_level}:(aow_sim_pos_t){v->x,v->y,v->level==0?1:v->level-1}; if(dst.level<0 || dst.level>=s->map.level_count || dst.x<0 || dst.y<0 || dst.x>=s->map.levels[dst.level].width || dst.y>=s->map.levels[dst.level].height) return false; move_stack(s,st,dst,2); visit(s,st,p); aow_sim_update_vision(s); return true; } } return false;
    case AOW_CMD_CITY_SET_PRODUCTION: { if(!c || c->owner!=p->id || c->kind!=AOW_STRUCTURE_CITY || c->razed) return false; const aow_unit_def_t *d=unit_def(s,cmd->value); c->action=AOW_CITY_PRODUCE; c->production_unit_id=cmd->value; c->production_cost_remaining=d && d->gold_cost>0?d->gold_cost:60; c->production_turns=aow_city_production_turns(c->production_cost_remaining,10+c->city_size*10); return true; }
    case AOW_CMD_CITY_UPGRADE: { static const int32_t costs[4]={40,80,140,220}; if(!c || c->owner!=p->id || c->kind!=AOW_STRUCTURE_CITY || c->razed || c->city_size<0 || c->city_size>=4) return false; bool wall=cmd->argument==1; if((wall && c->walls>=AOW_WALL_STONE) || (!wall && c->city_size>=3)) return false; int32_t cost=aow_city_upgrade_cost((uint8_t)c->city_size,wall?AOW_CITY_FORTIFY:AOW_CITY_UPGRADE,wall?NULL:costs); if(cost<0 || p->gold<cost) return false; p->gold-=cost; if(wall) { c->walls=(aow_wall_type_t)(c->walls+1); c->wall_hp=c->walls==AOW_WALL_WOOD?7:13; aow_free(c->wall_cells); c->wall_cells=NULL; c->wall_cell_count=0; c->wall_cell_cap=0; c->action=AOW_CITY_FORTIFY; } else { c->city_size++; c->crops+=2; c->population+=100; c->action=AOW_CITY_UPGRADE; } aow_sim_update_city_morale(s,c); return true; }
    case AOW_CMD_CITY_MIGRATE: {
        if(!c || c->owner!=p->id || c->kind!=AOW_STRUCTURE_CITY || c->razed || c->race_id==cmd->value) return false;
        uint64_t nearest=UINT64_MAX;
        for(size_t i=0;i<s->city_count;i++) {
            const aow_sim_city_t *other=&s->cities[i];
            if(other==c || other->razed || other->kind!=AOW_STRUCTURE_CITY || other->level!=c->level || other->race_id!=cmd->value) continue;
            uint64_t dist=aow_hex_distance((aow_hex_t){c->x,c->y},(aow_hex_t){other->x,other->y});
            if(dist<nearest) nearest=dist;
        }
        c->action=AOW_CITY_MIGRATE; c->migration_target_race=cmd->value;
        c->migration_turns=aow_city_action_turns(AOW_CITY_MIGRATE,true,false,nearest);
        c->production_cost_remaining=0; c->production_turns=0;
        p->alignment=aow_alignment_shift(p->alignment,-1); return true;
    }
    case AOW_CMD_CITY_RAZE: case AOW_CMD_CITY_PILLAGE: if(!c || c->owner!=p->id || c->kind!=AOW_STRUCTURE_CITY || c->razed) return false; if(cmd->kind==AOW_CMD_CITY_RAZE) { c->razed=true; c->action=AOW_CITY_RAZE; c->enchantments=0; c->named_enchantments=0; if (c->active_spells.bits) memset(c->active_spells.bits, 0, (c->active_spells.bit_count + 7u) / 8u); c->production_unit_id=-1; c->production_cost_remaining=0; c->production_turns=0; c->migration_turns=0; c->anarchy=false; c->walls=AOW_WALL_NONE; c->wall_hp=0; aow_free(c->wall_cells); c->wall_cells=NULL; c->wall_cell_count=0; c->wall_cell_cap=0; c->population=0; owner(s,c,0); p->gold+=25+c->city_size*15; p->alignment=aow_alignment_shift(p->alignment,-2); aow_sim_update_vision(s); } else { c->action=AOW_CITY_PILLAGE; p->gold+=15+c->city_size*10; c->population=c->population>20?c->population-20:0; c->morale-=10; p->alignment=aow_alignment_shift(p->alignment,-1); c->civil_status=aow_city_civil_status(c->morale,city_relation_tier(s,c)); } return true;
    case AOW_CMD_CITY_SET_ACTION: {
        if(!c || c->kind!=AOW_STRUCTURE_CITY) return false;
        if(cmd->value==AOW_CITY_REBUILD) {
            if(!c->razed || p->gold<100) return false;
            bool has_stack=false;
            for(size_t i=0;i<s->stack_count;i++) {
                const aow_sim_stack_t *hs=&s->stacks[i];
                if(hs->unit_count && hs->owner==p->id && at(hs->x,hs->y,hs->level,(aow_sim_pos_t){c->x,c->y,c->level})) { has_stack=true; break; }
            }
            if(!has_stack) return false;
            p->gold-=100; owner(s,c,p->id);
            c->action=AOW_CITY_REBUILD; c->production_turns=3; c->production_cost_remaining=0;
            c->migration_target_race=p->race_id;
            return true;
        }
        if(c->razed || c->owner!=p->id) return false;
        if(cmd->value==AOW_CITY_TRADE || cmd->value==AOW_CITY_RESEARCH) {
            c->action=(aow_city_action_t)cmd->value;
            c->production_cost_remaining=0; c->production_turns=0; c->migration_turns=0;
            return true;
        }
        if(cmd->value==AOW_CITY_LOOT) {
            c->action=AOW_CITY_LOOT;
            p->gold=add_income(p->gold,20+c->city_size*15);
            c->population=c->population>30?c->population-30:0;
            c->morale-=15;
            p->alignment=aow_alignment_shift(p->alignment,-1);
            c->civil_status=aow_city_civil_status(c->morale,city_relation_tier(s,c));
            return true;
        }
        return false;
    }
    case AOW_CMD_PARLEY_CITY: {
        aow_sim_city_t *tc=city(s,cmd->target_id);
        if(!tc) tc=c;
        if(!tc || tc->kind!=AOW_STRUCTURE_CITY || tc->razed || tc->owner==p->id) return false;
        aow_sim_player_t *tp=player(s,tc->owner);
        bool is_indep=(tp && tp->is_independent) || (!tp && tc->owner==0);
        if(!is_indep || !st || st->owner!=p->id || st->level!=tc->level) return false;
        if(aow_hex_distance((aow_hex_t){st->x,st->y},(aow_hex_t){tc->x,tc->y})>1u) return false;
        int32_t parley_cost=100+tc->city_size*75;
        if(p->race_id==tc->race_id) parley_cost=parley_cost*3/4;
        else if(p->alignment<=AOW_ALIGN_GOOD) parley_cost=parley_cost*7/8;
        else if(p->alignment>=AOW_ALIGN_EVIL) parley_cost=parley_cost*5/4;
        if(p->gold<parley_cost) return false;
        int32_t old_owner=tc->owner;
        p->gold-=parley_cost;
        owner(s,tc,p->id);
        aow_sim_pos_t cpos={tc->x,tc->y,tc->level};
        for(size_t i=0;i<s->stack_count;i++) {
            aow_sim_stack_t *gs=&s->stacks[i];
            if(!gs->unit_count || gs->owner!=old_owner || !at(gs->x,gs->y,gs->level,cpos)) continue;
            gs->owner=p->id;
            for(size_t k=0;k<gs->unit_count;k++) {
                uint32_t un=gs->unit_indices[k];
                if(un<s->unit_count) s->units[un].owner=p->id;
            }
        }
        aow_sim_update_city_morale(s,tc);
        char msg[64]; snprintf(msg,sizeof msg,"Joined %s",tc->name && *tc->name ? tc->name : "city");
        aow_sim_push_event(s,p->id,AOW_SIM_EV_CITY_CAPTURED,cpos,parley_cost,msg);
        aow_sim_update_vision(s);
        return true;
    }
    case AOW_CMD_SITE_ACTION: {
        if(!st || st->owner!=p->id || !st->unit_count) return false;
        aow_sim_pos_t here=pos(st);
        bool on_inn=false, on_shipyard=false, on_guild=false, has_struct=false;
        for(size_t i=0;i<s->city_count;i++) {
            const aow_sim_city_t *sc=&s->cities[i];
            if(sc->razed || !at(sc->x,sc->y,sc->level,here)) continue;
            has_struct=true;
            if(sc->name) {
                if(contains_ci(sc->name,"inn")) on_inn=true;
                if(contains_ci(sc->name,"shipyard")) on_shipyard=true;
                if(contains_ci(sc->name,"builder") || contains_ci(sc->name,"guild")) on_guild=true;
            }
        }
        bool has_builder=on_guild;
        if(!has_builder && s->rules && s->rules->abilities) {
            for(size_t k=0;k<st->unit_count && !has_builder;k++) {
                uint32_t un=st->unit_indices[k];
                if(un>=s->unit_count || s->units[un].hp<=0) continue;
                const aow_sim_unit_t *bu=&s->units[un];
                for(size_t ai=0;ai<s->rules->ability_count && ai<bu->abilities.bit_count;ai++) {
                    if(bit_get(&bu->abilities,ai) && s->rules->abilities[ai].description &&
                       contains_ci(s->rules->abilities[ai].description,"build")) { has_builder=true; break; }
                }
            }
        }
        if(cmd->value==0) { /* Inn Hire */
            if(!on_inn || p->gold<100) return false;
            int32_t hire_id=0;
            if(s->rules && s->rules->unit_count) {
                for(size_t i=0;i<s->rules->unit_count;i++) {
                    if(s->rules->units[i].race_id==p->race_id) { hire_id=s->rules->units[i].resource.id; break; }
                }
            }
            aow_sim_pos_t where=here;
            if(!summon_adjacent(s,p->id,hire_id,&where) || !spawn(s,p->id,hire_id,where)) return false;
            p->gold-=100;
            aow_sim_update_vision(s);
            return true;
        }
        if(cmd->value==1) { /* Shipyard Build Ship */
            if(!on_shipyard || p->gold<100) return false;
            if(here.level<0 || here.level>=s->map.level_count || here.level>=AOW_MAP_MAX_LEVELS) return false;
            const aow_map_level_t *wl=&s->map.levels[here.level];
            if(!wl->hexes) return false;
            aow_sim_pos_t water={-1,-1,-1};
            for(int dir=0;dir<6;dir++) {
                aow_hex_t nb=aow_hex_neighbor((aow_hex_t){here.x,here.y},(aow_hex_direction_t)dir);
                if(nb.x<0 || nb.y<0 || nb.x>=wl->width || nb.y>=wl->height) continue;
                uint8_t wt=(uint8_t)(wl->hexes[(size_t)nb.y*wl->width+(size_t)nb.x].terrain_id&15);
                if(wt!=0 && wt!=10 && wt!=14) continue;
                bool occ=false;
                for(size_t i=0;i<s->stack_count;i++) {
                    const aow_sim_stack_t *o=&s->stacks[i];
                    if(o->unit_count && at(o->x,o->y,o->level,(aow_sim_pos_t){nb.x,nb.y,here.level}) &&
                       (o->owner!=p->id || o->unit_count>=AOW_SIM_STACK_MAX)) { occ=true; break; }
                }
                if(!occ) { water=(aow_sim_pos_t){nb.x,nb.y,here.level}; break; }
            }
            if(water.level<0) return false;
            int32_t ship_id=0;
            if(s->rules && s->rules->unit_count) {
                for(size_t i=0;i<s->rules->unit_count;i++) {
                    const aow_unit_def_t *ud=&s->rules->units[i];
                    if((ud->name && (contains_ci(ud->name,"ship") || contains_ci(ud->name,"boat") ||
                                     contains_ci(ud->name,"galley") || contains_ci(ud->name,"transport"))) ||
                       (ud->movement_flags & AOW_MOVE_SWIM)) { ship_id=ud->resource.id; break; }
                }
            }
            size_t before_u=s->unit_count;
            if(!spawn(s,p->id,ship_id,water)) return false;
            if(s->unit_count>before_u) {
                aow_sim_unit_t *su=&s->units[before_u];
                su->movement|=AOW_MOVE_SWIM;
                su->transport_capacity=8;
                if(su->max_hp<20) su->max_hp=su->hp=20;
                if(su->max_mp<32) su->max_mp=su->mp=32;
            }
            p->gold-=100;
            aow_sim_update_vision(s);
            return true;
        }
        if(cmd->value==2) { /* Build Road */
            if(!has_builder || mp(s,st)<2 || p->gold<15) return false;
            if(here.level<0 || here.level>=s->map.level_count || here.level>=AOW_MAP_MAX_LEVELS) return false;
            aow_map_level_t *rl=&s->map.levels[here.level];
            if(!rl->hexes || here.x<0 || here.y<0 || here.x>=rl->width || here.y>=rl->height) return false;
            aow_map_hex_t *rh=&rl->hexes[(size_t)here.y*rl->width+(size_t)here.x];
            if(rh->road_mask==0x3fu) return false;
            rh->road_mask=0x3fu; rh->road_id=0;
            p->gold-=15;
            for(size_t k=0;k<st->unit_count;k++) {
                uint32_t un=st->unit_indices[k];
                if(un<s->unit_count && s->units[un].hp>0)
                    s->units[un].mp=s->units[un].mp>2?s->units[un].mp-2:0;
            }
            return true;
        }
        if(cmd->value==3) { /* Build Watchtower */
            if(!has_builder || has_struct || p->gold<60 || s->city_count>=SIZE_MAX) return false;
            void *q=aow_realloc(s->cities,(s->city_count+1)*sizeof(*s->cities));
            if(!q) return false;
            s->cities=q;
            aow_sim_city_t *wt=&s->cities[s->city_count];
            memset(wt,0,sizeof *wt);
            wt->name=aow_strdup("Watchtower");
            if(!wt->name) return false;
            wt->kind=AOW_STRUCTURE_OTHER;
            wt->structure_index=s->map.structure_count;
            wt->x=here.x; wt->y=here.y; wt->level=here.level;
            wt->owner=p->id; wt->explored=true; wt->production_unit_id=-1;
            s->city_count++;
            p->gold-=60;
            aow_sim_update_vision(s);
            return true;
        }
        return false;
    }
    case AOW_CMD_SET_RESEARCH: { const aow_spell_def_t *d=spell(s,cmd->value,NULL); p->researching_spell_id=cmd->value; p->research_remaining=d && d->research_cost>0?d->research_cost:50; if(p->research_pool>=p->research_remaining) { p->research_pool-=p->research_remaining; p->research_remaining=0; } else { p->research_remaining-=p->research_pool; p->research_pool=0; } return true; }
    case AOW_CMD_CAST_STRATEGIC_SPELL: { size_t ix=0; const aow_spell_def_t *d=spell(s,cmd->value,&ix);
        bool is_dispel=(cmd->argument==2) || (cmd->argument>=100 && cmd->argument<=200);
        uint8_t disj_pct=(cmd->argument>=100 && cmd->argument<=200)?(uint8_t)(cmd->argument-100):50u;
        if(!d || (!is_dispel && !bit_get(&p->unlocked_spells,ix))) return false;
        int32_t cost=aow_spell_cast_cost(d); if(is_dispel) cost=aow_spell_dispel_cost(cost,disj_pct); if(cost<0 || p->mana<cost || p->casting_points<cost) return false; uint64_t bit=UINT64_C(1)<<((uint32_t)d->id%64);
        uint64_t city_bit=aow_sim_city_spell_bit(d->description); aow_sim_city_t *target=city(s,cmd->target_id); aow_sim_unit_t *tu=unit(s,cmd->target_id); aow_sim_player_t *tp=player(s,(int32_t)cmd->target_id);
        if(is_dispel) {
            aow_sim_city_t *dispel_city=NULL;
            if(d->category==AOW_SPELL_GLOBAL || d->category==AOW_SPELL_ENCHANTMENT) {
                if (aow_sim_global_spell_active(s, "spell ward") && !contains_ci(d->description, "spell ward")) return false;
                bool in_active_bits = tp && bit_get(&tp->active_global_spells, ix);
                bool has_spell_overlay = false;
                if (tp && s->hex_overlays && s->hex_overlay_owner && s->hex_overlay_spell)
                    for (size_t i = 0; i < s->hex_count; ++i)
                        if (s->hex_overlay_owner[i] == tp->id && s->hex_overlay_spell[i] == d->id)
                            has_spell_overlay = true;
                if (!tp || !(in_active_bits || has_spell_overlay)) return false;
            } else if(d->category==AOW_SPELL_CITY) {
                if (!target || target->razed || target->kind != AOW_STRUCTURE_CITY || !aow_sim_city_has_spell(target,d,ix)) return false;
                dispel_city=target;
            } else return false;
            p->mana-=cost; p->casting_points-=cost;
            if(aow_spell_dispel(&s->rng,disj_pct)) {
                if(dispel_city) {
                    if(d->sphere==3) dispel_city->gold_bonus-=2;
                    else if(d->sphere==0) dispel_city->mana_bonus-=2;
                    else if(d->sphere==1 || d->sphere==6) {
                        dispel_city->morale=dispel_city->morale<INT32_MIN+10?INT32_MIN:dispel_city->morale-10;
                        dispel_city->civil_status=aow_city_civil_status(dispel_city->morale,city_relation_tier(s,dispel_city));
                    }
                    if (dispel_city->active_spells.bits && ix < dispel_city->active_spells.bit_count)
                        dispel_city->active_spells.bits[ix / 8] &= (uint8_t)~(1u << (ix % 8));
                    if (city_bit) {
                        bool remaining = false;
                        for (size_t j = 0; j < s->rules->spell_count; ++j)
                            if (s->rules->spells[j].category == AOW_SPELL_CITY &&
                                aow_sim_city_spell_bit(s->rules->spells[j].description) == city_bit &&
                                bit_get(&dispel_city->active_spells, j)) {
                                remaining = true;
                                break;
                            }
                        if (!remaining) {
                            dispel_city->named_enchantments &= ~(uint32_t)city_bit;
                            dispel_city->enchantments &= ~city_bit;
                            if (city_bit == AOW_CITY_CITY_SPY) dispel_city->spy_owner = -1;
                        }
                    }
                    sync_movement_modifiers(s);
                    aow_sim_update_vision(s);
                } else {
                    remove_player_global_spell(s, tp, ix, d->id);
                    sync_movement_modifiers(s);
                }
            }
            return true;
        }
        bool is_town_portal = contains_ci(d->description, "town portal");
        bool is_summon_ship = contains_ci(d->description, "summon ship") || contains_ci(d->description, "water transport");
        bool is_earthquake = contains_ci(d->description, "earthquake");
        bool is_resurrect_hero = contains_ci(d->description, "resurrect hero") || contains_ci(d->description, "revive hero");
        bool is_world_cat = d->category == AOW_SPELL_GLOBAL || d->category == AOW_SPELL_ENCHANTMENT;
        bool is_instant_world = aow_sim_spell_is_instant_world(d);
        if (is_resurrect_hero) {
            aow_sim_unit_t *dead_hero = NULL;
            for (size_t hi = 0; hi < s->hero_count; ++hi) {
                aow_sim_unit_t *hu = unit(s, s->heroes[hi].unit_id);
                if (hu && hu->owner == p->id && hu->hp <= 0) { dead_hero = hu; break; }
            }
            aow_sim_city_t *home = NULL;
            for (size_t ci = 0; ci < s->city_count; ++ci) {
                if (s->cities[ci].kind == AOW_STRUCTURE_CITY && !s->cities[ci].razed && s->cities[ci].owner == p->id) { home = &s->cities[ci]; break; }
            }
            if (!dead_hero || !home) return false;
            aow_sim_pos_t hpos = {home->x, home->y, home->level};
            size_t si = s->stack_count;
            for (size_t i = 0; i < s->stack_count; ++i)
                if (s->stacks[i].owner == p->id && s->stacks[i].unit_count < AOW_SIM_STACK_MAX && at(s->stacks[i].x, s->stacks[i].y, s->stacks[i].level, hpos))
                    { si = i; break; }
            if (si == s->stack_count) {
                if (s->stack_count >= UINT32_MAX) return false;
                void *sq = aow_realloc(s->stacks, (s->stack_count + 1) * sizeof(*s->stacks));
                if (!sq) return false;
                s->stacks = sq;
                memset(&s->stacks[si], 0, sizeof(s->stacks[si]));
                s->stacks[si].id = (uint32_t)si;
                s->stacks[si].transporter_id = AOW_SIM_NO_ID;
                s->stacks[si].owner = p->id;
                s->stacks[si].x = hpos.x; s->stacks[si].y = hpos.y; s->stacks[si].level = hpos.level;
                s->stack_count++;
            }
            size_t dix = (size_t)(dead_hero - s->units);
            dead_hero->hp = dead_hero->max_hp > 1 ? dead_hero->max_hp / 2 : 1;
            dead_hero->mp = dead_hero->max_mp;
            dead_hero->x = hpos.x; dead_hero->y = hpos.y; dead_hero->level = hpos.level;
            dead_hero->stack_id = s->stacks[si].id;
            dead_hero->acted = dead_hero->moved = dead_hero->guarding = dead_hero->waiting = false;
            if (dead_hero->is_leader) p->leader_alive = true;
            s->stacks[si].unit_indices[s->stacks[si].unit_count++] = (uint32_t)dix;
            p->mana -= cost; p->casting_points -= cost;
            aow_sim_update_vision(s);
            return true;
        }
        if (is_town_portal) {
            if (!target || target->owner != p->id || target->kind != AOW_STRUCTURE_CITY || target->razed) return false;
            aow_sim_unit_t *caster_u = u && u->owner == p->id && u->hp > 0 ? u : unit(s, p->leader_unit_id);
            aow_sim_stack_t *cst = caster_u ? stack(s, caster_u->stack_id) : NULL;
            if (!cst || cst->owner != p->id || !cst->unit_count) return false;
            aow_sim_pos_t dst = {target->x, target->y, target->level};
            for (size_t i = 0; i < s->stack_count; ++i) {
                const aow_sim_stack_t *o = &s->stacks[i];
                if (o->unit_count && o->owner != p->id && at(o->x, o->y, o->level, dst)) return false;
            }
            move_stack(s, cst, dst, 0);
            aow_sim_update_vision(s);
            p->mana -= cost; p->casting_points -= cost;
            return true;
        }
        if (is_summon_ship) {
            aow_sim_pos_t where = cmd->destination;
            if (where.level < 0 || where.level >= s->map.level_count || where.level >= AOW_MAP_MAX_LEVELS) return false;
            const aow_map_level_t *wl = &s->map.levels[where.level];
            if (!wl->hexes || where.x < 0 || where.y < 0 || where.x >= wl->width || where.y >= wl->height) return false;
            uint8_t wt = (uint8_t)(wl->hexes[(size_t)where.y * wl->width + (size_t)where.x].terrain_id & 15);
            if (wt != 0 && wt != 10 && wt != 14) return false;
            size_t before_count = s->unit_count;
            if (!spawn(s, p->id, d->power, where)) return false;
            if (s->unit_count > before_count) {
                s->units[before_count].movement |= AOW_MOVE_SWIM;
                s->units[before_count].transport_capacity = 8;
                mark_unit_summoned(&s->units[before_count], d->upkeep > 0 ? d->upkeep : 2);
            }
            aow_sim_update_vision(s);
            p->mana -= cost; p->casting_points -= cost;
            return true;
        }
        if (is_earthquake && target && target->kind == AOW_STRUCTURE_CITY && !target->razed) {
            target->wall_hp -= 7;
            if (target->wall_hp <= 0) {
                target->wall_hp = 0;
                target->walls = AOW_WALL_NONE;
                aow_free(target->wall_cells);
                target->wall_cells = NULL;
                target->wall_cell_count = 0;
                target->wall_cell_cap = 0;
            }
            aow_sim_pos_t cpos = {target->x, target->y, target->level};
            for (size_t i = 0; i < s->unit_count; ++i) {
                aow_sim_unit_t *vu = &s->units[i];
                if (vu->hp > 1 && at(vu->x, vu->y, vu->level, cpos))
                    vu->hp = vu->hp > 3 ? vu->hp - 2 : 1;
            }
            p->mana -= cost; p->casting_points -= cost;
            return true;
        }
        if (is_world_cat && !is_instant_world && bit_get(&p->active_global_spells, ix))
            return false;
        if (is_world_cat && !is_instant_world && aow_sim_global_spell_active(s, "spell ward") &&
            !contains_ci(d->description, "spell ward"))
            return false;
        if(is_world_cat && !world_spell(s,p,d->description,d->id,cmd->destination,true)) return false;
        if(d->category==AOW_SPELL_CITY) {
            bool is_spy = (city_bit == AOW_CITY_CITY_SPY);
            if(!target || target->razed || target->kind != AOW_STRUCTURE_CITY) return false;
            if(!is_spy && target->owner!=p->id) return false;
            if(is_spy && target->owner==p->id) return false;
            if(target->owner!=p->id && ((target->named_enchantments | (uint32_t)target->enchantments) & AOW_CITY_ANTI_MAGIC_SHELL))
                return false;
            bool active=aow_sim_city_has_spell(target,d,ix);
            if(!active && !is_spy) {
                if(d->sphere==1 || d->sphere==6) target->morale=(int64_t)target->morale+10>100?100:target->morale+10;
                else if(d->sphere==3) target->gold_bonus+=2;
                else if(d->sphere==0) target->mana_bonus+=2;
            }
            bit_set(&target->active_spells, ix);
            if(city_bit) {
                target->named_enchantments |= (uint32_t)city_bit;
                target->enchantments |= city_bit;
                if(is_spy) target->spy_owner = p->id;
            }
            sync_movement_modifiers(s);
            aow_sim_update_vision(s);
        } else if(d->category==AOW_SPELL_GLOBAL || d->category==AOW_SPELL_ENCHANTMENT) { if (!is_instant_world) bit_set(&p->active_global_spells, ix); sync_movement_modifiers(s); }
        else if(d->category==AOW_SPELL_UNIT) {
            if(!tu || tu->owner!=p->id || tu->hp<=0) return false;
            tu->enchantments|=bit;
            if(tu->hp<tu->max_hp) { int heal=d->damage>0?d->damage:5; tu->hp=(int64_t)tu->hp+heal>tu->max_hp?tu->max_hp:tu->hp+heal; }
            else if(d->sphere==3 || d->sphere==1 || d->sphere==6) tu->stats.defense++;
            else tu->stats.attack++;
        } else if(d->category==AOW_SPELL_SUMMON) {
            aow_sim_pos_t where=cmd->destination;
            if(where.level<0 || where.level>=s->map.level_count || where.level>=AOW_MAP_MAX_LEVELS || where.x<0 || where.y<0 || where.x>=s->map.levels[where.level].width || where.y>=s->map.levels[where.level].height) { aow_sim_unit_t *leader=unit(s,p->leader_unit_id); if(!leader) return false; where=(aow_sim_pos_t){leader->x,leader->y,leader->level}; }
            size_t before_sum=s->unit_count;
            if(where.level<0 || where.level>=s->map.level_count || where.level>=AOW_MAP_MAX_LEVELS || where.x<0 || where.y<0 || where.x>=s->map.levels[where.level].width || where.y>=s->map.levels[where.level].height || !summon_adjacent(s,p->id,d->power,&where) || !spawn(s,p->id,d->power,where)) return false;
            if(s->unit_count>before_sum) mark_unit_summoned(&s->units[before_sum], d->upkeep>0?d->upkeep:0);
        } else if(d->category==AOW_SPELL_COMBAT) {
            if(!tu || tu->owner==p->id || tu->hp<=0) return false;
            aow_combatant_t dc = aow_sim_build_combatant(s, tu, tu->guarding, false);
            if (!aow_combat_spell_resisted(&s->rng, d->power, dc.stats.resistance)) {
                uint32_t dtype = aow_sim_spell_damage_type(d);
                int damage = aow_combat_roll_damage(&s->rng, d->damage > 0 ? d->damage : 4,
                                                    d->power, dc.stats.defense, dtype,
                                                    dc.immunities, dc.protections, dc.weaknesses);
                aow_combat_apply_damage(&tu->hp, damage);
            }
        } else return false;
        if(is_world_cat) (void)world_spell(s,p,d->description,d->id,cmd->destination,false);
        p->mana-=cost; p->casting_points-=cost; return true; }
    case AOW_CMD_DIPLO_OFFER: {
        if(p->id<0 || p->id>=AOW_MAP_DIPLOMACY_SLOTS || cmd->target_id>=AOW_MAP_DIPLOMACY_SLOTS ||
           cmd->value<AOW_DIPLO_OFFER_PEACE || cmd->value>AOW_DIPLO_OFFER_IMPERSONATE) return false;
        aow_sim_player_t *other=player(s,(int32_t)cmd->target_id);
        if(!other || !other->alive || other==p) return false;
        if(cmd->value==AOW_DIPLO_OFFER_ALLIANCE && cmd->argument>=0 && (p->diplomacy[other->id]==AOW_DIPLOMACY_WAR || other->diplomacy[p->id]==AOW_DIPLOMACY_WAR)) return false;
        if(cmd->argument>=0) {
            if((cmd->value==AOW_DIPLO_OFFER_DEMAND_GOLD || cmd->value==AOW_DIPLO_OFFER_DEMAND_MANA) && cmd->argument<=0) return false;
            if(cmd->value==AOW_DIPLO_OFFER_TRADE_CITY) {
                const aow_sim_city_t *tc=city(s,(uint32_t)cmd->argument);
                if(!tc || tc->kind!=AOW_STRUCTURE_CITY || tc->razed || tc->owner!=p->id) return false;
            }
            if(cmd->value==AOW_DIPLO_OFFER_TRADE_SPELL) {
                size_t six=0;
                if(!spell(s,cmd->argument,&six) || !bit_get(&p->unlocked_spells,six)) return false;
            }
            if(cmd->value==AOW_DIPLO_OFFER_TRADE_ITEM) {
                bool has_item=false;
                for(size_t hi=0;hi<s->hero_count && !has_item;hi++) {
                    const aow_sim_unit_t *hu=unit(s,s->heroes[hi].unit_id);
                    if(!hu || hu->owner!=p->id) continue;
                    for(size_t bk=0;bk<AOW_SIM_BACKPACK_SLOTS;bk++)
                        if(s->heroes[hi].backpack[bk]==cmd->argument) { has_item=true; break; }
                }
                if(!has_item) return false;
            }
        }
        for(size_t i=0;i<s->diplo_offer_count && i<AOW_SIM_DIPLO_OFFERS_MAX;i++) {
            aow_diplo_offer_t *offer=&s->diplo_offers[i];
            if(offer->pending && offer->from_player==p->id && offer->to_player==other->id && offer->kind==(aow_diplo_offer_kind_t)cmd->value) {
                if(cmd->argument<0) offer->pending=false;
                else {
                    if(offer->amount!=cmd->argument) {
                        if(!s->next_offer_id) s->next_offer_id=1;
                        offer->id=s->next_offer_id++;
                    }
                    offer->amount=cmd->argument; offer->turn_sent=s->turn;
                }
                return true;
            }
        }
        if(cmd->argument<0) return false;
        size_t slot=s->diplo_offer_count;
        if(slot>=AOW_SIM_DIPLO_OFFERS_MAX) {
            slot=AOW_SIM_DIPLO_OFFERS_MAX;
            for(size_t i=0;i<AOW_SIM_DIPLO_OFFERS_MAX;i++)
                if(!s->diplo_offers[i].pending && (slot==AOW_SIM_DIPLO_OFFERS_MAX ||
                   s->diplo_offers[i].turn_sent<s->diplo_offers[slot].turn_sent)) slot=i;
            if(slot==AOW_SIM_DIPLO_OFFERS_MAX) return false;
        } else s->diplo_offer_count++;
        if(!s->next_offer_id) s->next_offer_id=1;
        s->diplo_offers[slot]=(aow_diplo_offer_t){.id=s->next_offer_id++, .turn_sent=s->turn,
            .from_player=p->id, .to_player=other->id, .amount=cmd->argument>=0?cmd->argument:0,
            .kind=(aow_diplo_offer_kind_t)cmd->value, .pending=true};
        return true;
    }
    case AOW_CMD_DIPLO_RESPOND: {
        for(size_t i=0;i<s->diplo_offer_count && i<AOW_SIM_DIPLO_OFFERS_MAX;i++) {
            aow_diplo_offer_t *offer=&s->diplo_offers[i];
            if(!offer->pending || offer->id!=cmd->target_id || offer->to_player!=p->id) continue;
            aow_sim_player_t *from=player(s,offer->from_player);
            if(!cmd->argument) { offer->pending=false; return true; }
            if(!from || !from->alive || from->defeated) return false;
            if(from==p || from->id<0 || from->id>=AOW_MAP_DIPLOMACY_SLOTS ||
               p->id<0 || p->id>=AOW_MAP_DIPLOMACY_SLOTS) { offer->pending=false; return true; }
            if(offer->kind==AOW_DIPLO_OFFER_PEACE || offer->kind==AOW_DIPLO_OFFER_ALLIANCE) {
                if(offer->kind==AOW_DIPLO_OFFER_ALLIANCE && (p->diplomacy[from->id]==AOW_DIPLOMACY_WAR || from->diplomacy[p->id]==AOW_DIPLOMACY_WAR)) return false;
                aow_diplomacy_t state=offer->kind==AOW_DIPLO_OFFER_PEACE?AOW_DIPLOMACY_PEACE:AOW_DIPLOMACY_ALLIANCE;
                if(state!=AOW_DIPLOMACY_PEACE || (p->diplomacy[from->id]!=AOW_DIPLOMACY_ALLIANCE && from->diplomacy[p->id]!=AOW_DIPLOMACY_ALLIANCE))
                    p->diplomacy[from->id]=from->diplomacy[p->id]=state;
            } else if(offer->kind==AOW_DIPLO_OFFER_TRIBUTE_GOLD || offer->kind==AOW_DIPLO_OFFER_TRIBUTE_MANA) {
                int32_t *source=offer->kind==AOW_DIPLO_OFFER_TRIBUTE_GOLD?&from->gold:&from->mana;
                int32_t *dest=offer->kind==AOW_DIPLO_OFFER_TRIBUTE_GOLD?&p->gold:&p->mana;
                int32_t amount=offer->amount>0?offer->amount:0;
                if(amount>0 && (*source<amount || *dest>INT32_MAX-amount)) return false;
                *source-=amount; *dest+=amount;
                if(amount>0 && (p->diplomacy[from->id]==AOW_DIPLOMACY_WAR || from->diplomacy[p->id]==AOW_DIPLOMACY_WAR))
                    p->diplomacy[from->id]=from->diplomacy[p->id]=AOW_DIPLOMACY_PEACE;
            } else if(offer->kind==AOW_DIPLO_OFFER_DEMAND_GOLD || offer->kind==AOW_DIPLO_OFFER_DEMAND_MANA) {
                int32_t *source=offer->kind==AOW_DIPLO_OFFER_DEMAND_GOLD?&p->gold:&p->mana;
                int32_t *dest=offer->kind==AOW_DIPLO_OFFER_DEMAND_GOLD?&from->gold:&from->mana;
                int32_t amount=offer->amount>0?offer->amount:0;
                if(amount<=0 || *source<amount || *dest>INT32_MAX-amount) return false;
                *source-=amount; *dest+=amount;
                if(p->diplomacy[from->id]==AOW_DIPLOMACY_WAR || from->diplomacy[p->id]==AOW_DIPLOMACY_WAR)
                    p->diplomacy[from->id]=from->diplomacy[p->id]=AOW_DIPLOMACY_PEACE;
            } else if(offer->kind==AOW_DIPLO_OFFER_TRADE_CITY) {
                aow_sim_city_t *tc=city(s,(uint32_t)offer->amount);
                if(!tc || tc->kind!=AOW_STRUCTURE_CITY || tc->razed || tc->owner!=from->id) return false;
                owner(s,tc,p->id);
                aow_sim_update_city_morale(s,tc);
                aow_sim_update_vision(s);
            } else if(offer->kind==AOW_DIPLO_OFFER_TRADE_SPELL) {
                size_t six=0;
                if(!spell(s,offer->amount,&six)) return false;
                bit_set(&p->unlocked_spells,six);
            } else if(offer->kind==AOW_DIPLO_OFFER_TRADE_ITEM) {
                aow_sim_hero_t *src_h=NULL, *dst_h=NULL;
                size_t src_slot=AOW_SIM_BACKPACK_SLOTS, dst_slot=AOW_SIM_BACKPACK_SLOTS;
                for(size_t hi=0;hi<s->hero_count;hi++) {
                    aow_sim_unit_t *hu=unit(s,s->heroes[hi].unit_id);
                    if(!hu) continue;
                    if(!src_h && hu->owner==from->id) {
                        for(size_t bk=0;bk<AOW_SIM_BACKPACK_SLOTS;bk++)
                            if(s->heroes[hi].backpack[bk]==offer->amount) { src_h=&s->heroes[hi]; src_slot=bk; break; }
                    }
                    if(!dst_h && hu->owner==p->id) {
                        for(size_t bk=0;bk<AOW_SIM_BACKPACK_SLOTS;bk++)
                            if(s->heroes[hi].backpack[bk]<0) { dst_h=&s->heroes[hi]; dst_slot=bk; break; }
                    }
                }
                if(!src_h || !dst_h) return false;
                src_h->backpack[src_slot]=-1;
                dst_h->backpack[dst_slot]=offer->amount;
            } else if(offer->kind==AOW_DIPLO_OFFER_SURRENDER) {
                for(size_t ci=0;ci<s->city_count;ci++)
                    if(!s->cities[ci].razed && s->cities[ci].owner==from->id) {
                        owner(s,&s->cities[ci],p->id);
                        if(s->cities[ci].kind==AOW_STRUCTURE_CITY) aow_sim_update_city_morale(s,&s->cities[ci]);
                    }
                for(size_t si=0;si<s->stack_count;si++)
                    if(s->stacks[si].unit_count && s->stacks[si].owner==from->id)
                        s->stacks[si].owner=p->id;
                for(size_t ui=0;ui<s->unit_count;ui++)
                    if(s->units[ui].hp>0 && s->units[ui].owner==from->id)
                        s->units[ui].owner=p->id;
                from->alive=false; from->defeated=true;
                aow_sim_update_vision(s);
            } else if(offer->kind==AOW_DIPLO_OFFER_THREATEN) {
                from->alignment=aow_alignment_shift(from->alignment,-1);
                if(offer->amount>0 && p->gold>=offer->amount && from->gold<=INT32_MAX-offer->amount) {
                    p->gold-=offer->amount; from->gold+=offer->amount;
                } else {
                    p->diplomacy[from->id]=from->diplomacy[p->id]=AOW_DIPLOMACY_WAR;
                }
            } else if(offer->kind==AOW_DIPLO_OFFER_DECLARE_WAR_ON) {
                aow_sim_player_t *third=player(s,offer->amount);
                if(!third || !third->alive || third==p || third==from ||
                   third->id<0 || third->id>=AOW_MAP_DIPLOMACY_SLOTS) return false;
                if(p->diplomacy[third->id]==AOW_DIPLOMACY_ALLIANCE)
                    p->alignment=aow_alignment_shift(p->alignment,-1);
                p->diplomacy[third->id]=third->diplomacy[p->id]=AOW_DIPLOMACY_WAR;
                p->truce_until_turn[third->id]=0; third->truce_until_turn[p->id]=0;
            } else if(offer->kind==AOW_DIPLO_OFFER_BREAK_ALLIANCE_WITH) {
                aow_sim_player_t *third=player(s,offer->amount);
                if(!third || !third->alive || third==p || third==from ||
                   third->id<0 || third->id>=AOW_MAP_DIPLOMACY_SLOTS) return false;
                if(p->diplomacy[third->id]==AOW_DIPLOMACY_ALLIANCE)
                    p->diplomacy[third->id]=third->diplomacy[p->id]=AOW_DIPLOMACY_PEACE;
            } else if(offer->kind==AOW_DIPLO_OFFER_IMPERSONATE) {
                aow_sim_player_t *third=player(s,offer->amount);
                from->alignment=aow_alignment_shift(from->alignment,-2);
                if(third && third->alive && third!=p && third!=from &&
                   third->id>=0 && third->id<AOW_MAP_DIPLOMACY_SLOTS) {
                    if(p->diplomacy[third->id]==AOW_DIPLOMACY_ALLIANCE)
                        p->diplomacy[third->id]=third->diplomacy[p->id]=AOW_DIPLOMACY_PEACE;
                    else
                        p->diplomacy[third->id]=third->diplomacy[p->id]=AOW_DIPLOMACY_WAR;
                }
            }
            if (offer->kind == AOW_DIPLO_OFFER_PEACE ||
                ((offer->kind == AOW_DIPLO_OFFER_TRIBUTE_GOLD || offer->kind == AOW_DIPLO_OFFER_TRIBUTE_MANA ||
                  offer->kind == AOW_DIPLO_OFFER_DEMAND_GOLD || offer->kind == AOW_DIPLO_OFFER_DEMAND_MANA) && offer->amount > 0)) {
                uint32_t truce_end = s->turn <= UINT32_MAX - 5u ? s->turn + 5u : UINT32_MAX;
                if (p->truce_until_turn[from->id] < truce_end) p->truce_until_turn[from->id] = truce_end;
                if (from->truce_until_turn[p->id] < truce_end) from->truce_until_turn[p->id] = truce_end;
            }
            offer->pending=false;
            return true;
        }
        return false;
    }
    case AOW_CMD_DIPLO_SET_STATE: { aow_sim_player_t *other=player(s,(int32_t)cmd->target_id); if(!other || other==p || p->id<0 || p->id>=AOW_MAP_DIPLOMACY_SLOTS || other->id<0 || other->id>=AOW_MAP_DIPLOMACY_SLOTS || cmd->value<AOW_DIPLOMACY_PEACE || cmd->value>AOW_DIPLOMACY_ALLIANCE) return false; bool entering_war = cmd->value == AOW_DIPLOMACY_WAR &&
        p->diplomacy[other->id] != AOW_DIPLOMACY_WAR &&
        other->diplomacy[p->id] != AOW_DIPLOMACY_WAR;
        if (entering_war && (p->truce_until_turn[other->id] > s->turn || other->truce_until_turn[p->id] > s->turn)) return false;
        if (cmd->value == AOW_DIPLOMACY_ALLIANCE &&
            (p->diplomacy[other->id] != AOW_DIPLOMACY_ALLIANCE ||
             other->diplomacy[p->id] != AOW_DIPLOMACY_ALLIANCE)) return false;
        if(cmd->value==AOW_DIPLOMACY_WAR && p->diplomacy[other->id]==AOW_DIPLOMACY_ALLIANCE) p->alignment=aow_alignment_shift(p->alignment,-1);
        if(entering_war) { p->truce_until_turn[other->id]=0; other->truce_until_turn[p->id]=0; for(size_t i=0;i<s->diplo_offer_count && i<AOW_SIM_DIPLO_OFFERS_MAX;i++) { aow_diplo_offer_t *offer=&s->diplo_offers[i]; if(offer->pending && ((offer->from_player==p->id && offer->to_player==other->id) || (offer->from_player==other->id && offer->to_player==p->id))) offer->pending=false; } } p->diplomacy[other->id]=other->diplomacy[p->id]=(aow_diplomacy_t)cmd->value; return true; }
    case AOW_CMD_HERO_UPGRADE_STAT: {
        if(!u || u->owner!=p->id || u->hero_index<0 || (size_t)u->hero_index>=s->hero_count) return false;
        aow_sim_hero_t *h=&s->heroes[u->hero_index];
        aow_unit_stats_t costs=aow_hero_stat_upgrade_costs();
        int32_t *v=NULL,cost=0,limit=10;
        switch(cmd->value) { case 0:v=&u->stats.attack;cost=costs.attack;break; case 1:v=&u->stats.defense;cost=costs.defense;break; case 2:v=&u->stats.damage;cost=costs.damage;break; case 3:v=&u->stats.resistance;cost=costs.resistance;break; case 4:v=&u->stats.hp;cost=costs.hp;limit=30;break; case 5:v=&u->stats.mp;cost=costs.mp;limit=50;break; default:return false; }
        int64_t bonus=0;
        for(size_t i=0;i<AOW_SIM_EQUIPMENT_SLOTS;i++) {
            aow_unit_stats_t b=item_bonus(s,h->equipment[i]);
            switch(cmd->value) { case 0:bonus+=b.attack;break; case 1:bonus+=b.defense;break; case 2:bonus+=b.damage;break; case 3:bonus+=b.resistance;break; case 4:bonus+=b.hp;break; case 5:bonus+=b.mp;break; }
        }
        int64_t base_stat=(int64_t)*v-bonus;
        if(base_stat>=limit || h->skill_points<cost) return false;
        int64_t next_base=(base_stat<0?0:base_stat)+1;
        int64_t next_total=next_base+bonus;
        if(next_total>INT32_MAX || next_total<INT32_MIN) return false;
        *v=(int32_t)next_total; h->skill_points-=cost; if(cmd->value==4) { u->max_hp++; u->hp++; } if(cmd->value==5) { u->max_mp++; u->mp++; } return true; }
    case AOW_CMD_HERO_EQUIP_ITEM: {
        if(!u || u->owner!=p->id || u->hero_index<0 || (size_t)u->hero_index>=s->hero_count || cmd->argument<0 || cmd->argument>=AOW_SIM_EQUIPMENT_SLOTS) return false;
        if(cmd->value>=0) {
            static const aow_item_slot_t equip_slots[AOW_SIM_EQUIPMENT_SLOTS]={AOW_ITEM_HEAD,AOW_ITEM_BODY,AOW_ITEM_WEAPON,AOW_ITEM_SHIELD,AOW_ITEM_RING,AOW_ITEM_RING};
            const aow_item_def_t *d=item_def(s,cmd->value);
            if(d && d->slot!=(int32_t)equip_slots[cmd->argument]) return false;
        }
        aow_sim_hero_t *h=&s->heroes[u->hero_index];
        int32_t prev=h->equipment[cmd->argument];
        if(prev==cmd->value) return true;
        int k=0;
        if(cmd->value>=0) {
            while(k<AOW_SIM_BACKPACK_SLOTS && h->backpack[k]!=cmd->value) ++k;
            if(k==AOW_SIM_BACKPACK_SLOTS) return false;
            h->backpack[k]=prev;
        } else if(prev>=0) {
            for(k=0;k<AOW_SIM_BACKPACK_SLOTS && h->backpack[k]>=0;++k) {}
            if(k==AOW_SIM_BACKPACK_SLOTS) return false;
            h->backpack[k]=prev;
        }
        apply_bonus(u,item_bonus(s,prev),-1);
        h->equipment[cmd->argument]=cmd->value;
        apply_bonus(u,item_bonus(s,cmd->value),1);
        return true; }
    case AOW_CMD_HERO_USE_ITEM: {
        if(!u || u->owner!=p->id || u->hp<=0 || u->hero_index<0 || (size_t)u->hero_index>=s->hero_count) return false;
        if(cmd->argument<0 || cmd->argument>=AOW_SIM_BACKPACK_SLOTS) return false;
        aow_sim_hero_t *h=&s->heroes[u->hero_index];
        int32_t iid=h->backpack[cmd->argument];
        if(iid<0) return false;
        const aow_item_def_t *id_def=item_def(s,iid);
        if(!id_def || (id_def->slot!=AOW_ITEM_SCROLL && id_def->slot!=AOW_ITEM_USABLE)) return false;
        h->backpack[cmd->argument]=-1;
        if(id_def->slot==AOW_ITEM_USABLE) {
            int32_t heal=id_def->bonuses.hp>0?id_def->bonuses.hp*2:6;
            if(heal<6) heal=6;
            aow_sim_stack_t *hst=stack(s,u->stack_id);
            if(hst) {
                for(size_t k=0;k<hst->unit_count;k++) {
                    uint32_t un=hst->unit_indices[k];
                    if(un>=s->unit_count || s->units[un].hp<=0) continue;
                    aow_sim_unit_t *su=&s->units[un];
                    su->hp=(int64_t)su->hp+heal>su->max_hp?su->max_hp:su->hp+heal;
                    su->mp=(int64_t)su->mp+6>su->max_mp?su->max_mp:su->mp+6;
                }
            }
            if(id_def->name && (contains_ci(id_def->name,"tome") || contains_ci(id_def->name,"book") || contains_ci(id_def->name,"elixir")))
                aow_sim_hero_award_xp(s,p->id,(aow_sim_pos_t){u->x,u->y,u->level},h,25);
        } else {
            bool unlocked_any=false;
            if(s->rules && s->rules->spells && p->unlocked_spells.bits) {
                for(size_t si=0;si<s->rules->spell_count && si<p->unlocked_spells.bit_count;si++) {
                    if(!bit_get(&p->unlocked_spells,si)) {
                        bit_set(&p->unlocked_spells,si);
                        char msg[64]; snprintf(msg,sizeof msg,"Learned spell %d",s->rules->spells[si].id);
                        aow_sim_push_event(s,p->id,AOW_SIM_EV_RESEARCH_DONE,(aow_sim_pos_t){u->x,u->y,u->level},s->rules->spells[si].id,msg);
                        unlocked_any=true;
                        break;
                    }
                }
            }
            if(!unlocked_any) {
                p->research_pool=add_income(p->research_pool,40);
                p->mana=add_income(p->mana,15);
                aow_sim_push_event(s,p->id,AOW_SIM_EV_RESEARCH_DONE,(aow_sim_pos_t){u->x,u->y,u->level},40,"Scroll studied (+40 res)");
            }
        }
        return true;
    }
    case AOW_CMD_HERO_BUY_ABILITY: {
        if(!u || u->owner!=p->id || u->hero_index<0 || (size_t)u->hero_index>=s->hero_count) return false;
        aow_sim_hero_t *h=&s->heroes[u->hero_index];
        if(cmd->argument==1) { /* Unlock spell sphere 0..6 */
            if(cmd->value<0 || cmd->value>6 || h->sphere_count>=5 || h->skill_points<10) return false;
            for(uint8_t k=0;k<h->sphere_count;k++) if(h->spell_spheres[k]==(uint8_t)cmd->value) return false;
            h->spell_spheres[h->sphere_count++]=(uint8_t)cmd->value;
            h->skill_points-=10;
            return true;
        }
        if(cmd->argument!=0 || !s->rules || !s->rules->abilities || cmd->value<0 || cmd->value>=4096) return false;
        const aow_ability_def_t *ab=NULL;
        for(size_t i=0;i<s->rules->ability_count;i++) if(s->rules->abilities[i].id==cmd->value) { ab=&s->rules->abilities[i]; break; }
        if(!ab) return false;
        int32_t ab_cost=ab->cost>0?ab->cost:5;
        size_t bit_id=(size_t)ab->id;
        if(h->skill_points<ab_cost || bit_get(&u->abilities,bit_id)) return false;
        if(bit_id>=u->abilities.bit_count) {
            size_t new_bits=bit_id+1u;
            size_t old_bytes=(u->abilities.bit_count+7u)/8u;
            size_t new_bytes=(new_bits+7u)/8u;
            uint8_t *nb=aow_calloc(new_bytes,1);
            if(!nb) return false;
            if(u->abilities.bits && old_bytes) memcpy(nb,u->abilities.bits,old_bytes);
            aow_free(u->abilities.bits);
            u->abilities.bits=nb;
            u->abilities.bit_count=new_bits;
        }
        u->abilities.bits[bit_id/8u]|=(uint8_t)(1u<<(bit_id%8u));
        h->skill_points-=ab_cost;
        aow_sim_sync_unit_vision_flags(s,u);
        if(ab->description) {
            if(contains_ci(ab->description,"fly")) u->movement|=AOW_MOVE_FLY;
            if(contains_ci(ab->description,"swim")) u->movement|=AOW_MOVE_SWIM;
            if(contains_ci(ab->description,"float")) u->movement|=AOW_MOVE_FLY;
            if(contains_ci(ab->description,"mountaineer")) u->movement|=AOW_MOVE_MOUNTAIN;
            if(contains_ci(ab->description,"forest")) u->movement|=AOW_MOVE_FORESTRY;
            if(contains_ci(ab->description,"tunnel")) u->movement|=AOW_MOVE_TUNNEL;
        }
        aow_sim_update_vision(s);
        return true;
    }
    case AOW_CMD_RESPOND_HERO_OFFER: {
        if(!s->hero_offer.active || s->hero_offer.target_player!=p->id) return false;
        if(cmd->argument==0) { s->hero_offer.active=false; return true; }
        if(p->gold<s->hero_offer.cost_gold || s->hero_count>=INT32_MAX) return false;
        int32_t uid=0;
        if(s->rules && s->rules->unit_count) {
            for(size_t i=0;i<s->rules->unit_count;i++) {
                if(s->rules->units[i].race_id==s->hero_offer.race_id) { uid=s->rules->units[i].resource.id; break; }
            }
        }
        aow_sim_pos_t where=s->hero_offer.spawn_pos;
        if(!summon_adjacent(s,p->id,uid,&where)) return false;
        size_t before_u=s->unit_count;
        if(!spawn(s,p->id,uid,where) || s->unit_count<=before_u) return false;
        void *hq=aow_realloc(s->heroes,(s->hero_count+1)*sizeof(*s->heroes));
        if(!hq) return false;
        s->heroes=hq;
        size_t hi=s->hero_count++;
        aow_sim_hero_t *nh=&s->heroes[hi];
        memset(nh,0,sizeof *nh);
        for(size_t k=0;k<AOW_SIM_EQUIPMENT_SLOTS;k++) nh->equipment[k]=-1;
        for(size_t k=0;k<AOW_SIM_BACKPACK_SLOTS;k++) nh->backpack[k]=-1;
        aow_sim_unit_t *nu=&s->units[before_u];
        nu->hero_index=(int32_t)hi;
        if(nu->stats.hp<20) { nu->stats.hp=nu->max_hp=nu->hp=20; }
        if(nu->stats.attack<4) nu->stats.attack=4;
        nh->unit_id=nu->id; nh->level=1; nh->xp=0; nh->skill_points=10;
        p->gold-=s->hero_offer.cost_gold;
        char msg[64]; snprintf(msg,sizeof msg,"%s joined",s->hero_offer.name[0]?s->hero_offer.name:"Hero");
        s->hero_offer.active=false;
        aow_sim_push_event(s,p->id,AOW_SIM_EV_HERO_LEVELUP,where,nh->level,msg);
        aow_sim_update_vision(s);
        return true;
    }
    case AOW_CMD_EMBARK: {
        if(!st || st->owner!=p->id || !st->unit_count || st->transporter_id!=AOW_SIM_NO_ID) return false;
        aow_sim_unit_t *tu=unit(s,cmd->target_id);
        if(!tu || tu->owner!=p->id || tu->hp<=0 || tu->transport_capacity==0 ||
           tu->level!=st->level || st->unit_count>tu->transport_capacity) return false;
        if(aow_hex_distance((aow_hex_t){st->x,st->y},(aow_hex_t){tu->x,tu->y})>1u) return false;
        for(size_t i=0;i<s->stack_count;i++) {
            const aow_sim_stack_t *other=&s->stacks[i];
            if(other->unit_count && other->id!=st->id && other->transporter_id==tu->id) return false;
        }
        if(tu->stack_id==st->id) return false;
        st->transporter_id=tu->id;
        move_stack(s,st,(aow_sim_pos_t){tu->x,tu->y,tu->level},0);
        aow_sim_update_vision(s);
        return true;
    }
    case AOW_CMD_DISEMBARK: {
        if(!st || st->owner!=p->id || !st->unit_count || st->transporter_id==AOW_SIM_NO_ID) return false;
        aow_sim_pos_t dst=cmd->destination;
        if(dst.level!=st->level || dst.level<0 || dst.level>=s->map.level_count || dst.level>=AOW_MAP_MAX_LEVELS) return false;
        const aow_map_level_t *dl=&s->map.levels[dst.level];
        if(!dl->hexes || dst.x<0 || dst.y<0 || dst.x>=dl->width || dst.y>=dl->height) return false;
        if(aow_hex_distance((aow_hex_t){st->x,st->y},(aow_hex_t){dst.x,dst.y})>1u) return false;
        for(size_t i=0;i<s->stack_count;i++) {
            const aow_sim_stack_t *other=&s->stacks[i];
            if(other->unit_count && other->owner!=p->id && at(other->x,other->y,other->level,dst)) return false;
        }
        uint32_t saved_t=st->transporter_id;
        st->transporter_id=AOW_SIM_NO_ID;
        uint8_t step_cost=(dst.x==st->x && dst.y==st->y) ? 0 :
            aow_sim_stack_move_cost(s,st,pos(st),dst);
        if(step_cost==AOW_MOVE_IMPASSABLE) { st->transporter_id=saved_t; return false; }
        move_stack(s,st,dst,0);
        visit(s,st,p);
        aow_sim_check_hex_events(s,p->id,pos(st));
        aow_sim_update_vision(s);
        return true;
    }
    case AOW_CMD_BRIBE_ARMY: {
        aow_sim_stack_t *target_st=stack(s,cmd->target_id);
        if(!st || !target_st || st->owner!=p->id || target_st->owner==p->id || st->level!=target_st->level) return false;
        if(aow_hex_distance((aow_hex_t){st->x,st->y},(aow_hex_t){target_st->x,target_st->y})>1u) return false;
        const aow_sim_player_t *tp=player(s,target_st->owner);
        if(!(tp ? tp->is_independent : target_st->owner==0)) return false;
        int64_t cost=0;
        for(unsigned k=0;k<target_st->unit_count && k<AOW_SIM_STACK_MAX;k++) {
            uint32_t ix=target_st->unit_indices[k];
            if(ix>=s->unit_count || s->units[ix].hp<=0) continue;
            const aow_sim_unit_t *tu_b=&s->units[ix];
            int32_t ucost=50;
            if(s->rules && tu_b->def_index>=0 && (size_t)tu_b->def_index<s->rules->unit_count && s->rules->units[tu_b->def_index].gold_cost>0)
                ucost=s->rules->units[tu_b->def_index].gold_cost;
            cost+=ucost;
        }
        if(cost<=0) cost=50;
        if(p->gold<cost) return false;
        p->gold-=(int32_t)cost;
        target_st->owner=p->id;
        for(unsigned k=0;k<target_st->unit_count && k<AOW_SIM_STACK_MAX;k++) {
            uint32_t ix=target_st->unit_indices[k];
            if(ix<s->unit_count && s->units[ix].hp>0) s->units[ix].owner=p->id;
        }
        aow_sim_push_event(s,p->id,AOW_SIM_EV_SITE_GOLD,(aow_sim_pos_t){target_st->x,target_st->y,target_st->level},(int32_t)cost,"Army bribed");
        aow_sim_update_vision(s);
        return true;
    }
    case AOW_CMD_END_TURN: return aow_sim_end_turn(s,p->id);
    default:return false;
    }
}
bool aow_sim_exec_cmd(aow_sim_t *s,const aow_sim_cmd_t *cmd)
{ if(!s || !cmd || s->game_over) return false; aow_sim_player_t *p=player(s,cmd->player); if(!p || !p->alive || p->turn_ended || (!s->simultaneous_turns && s->active_player!=p->id)) return false; bool ok; if(s->battle.active) { if(cmd->kind==AOW_CMD_TACTICAL_AUTO_RESOLVE) ok=aow_sim_combat_auto_resolve(s); else if((cmd->kind>=AOW_CMD_TACTICAL_MOVE && cmd->kind<=AOW_CMD_TACTICAL_RETREAT) || cmd->kind==AOW_CMD_TACTICAL_ABILITY) ok=aow_sim_combat_step(s,cmd); else return false; } else ok=strategic(s,cmd,p); if(ok) s->sim_tick++; return ok; }
bool aow_sim_end_turn(aow_sim_t *s,int32_t id)
{ if(!s || s->game_over) return false; aow_sim_player_t *p=player(s,id); if(!p || !p->alive || p->turn_ended || (!s->simultaneous_turns && s->active_player!=id)) return false; p->turn_ended=true; if(s->simultaneous_turns) { bool done=true; for(size_t i=0;i<s->player_count;i++) if(s->players[i].alive && !s->players[i].is_independent && !s->players[i].turn_ended) done=false; if(done) aow_sim_end_round(s); } else { size_t start=(size_t)(p-s->players); for(size_t n=1;n<=s->player_count;n++) { size_t i=(start+n)%s->player_count; if(s->players[i].alive && !s->players[i].is_independent) { if(i<=start) aow_sim_end_round(s); s->active_player=s->players[i].id; if(!s->game_over) aow_sim_check_turn_events(s); break; } } } (void)aow_sim_trigger_autosave(s); return true; }

bool aow_sim_end_round(aow_sim_t *s)
{
    if(!s || s->game_over) return false;
    s->turn++;
    for(size_t i=0;i<s->diplo_offer_count && i<AOW_SIM_DIPLO_OFFERS_MAX;i++) {
        aow_diplo_offer_t *offer=&s->diplo_offers[i];
        aow_sim_player_t *from=player(s,offer->from_player), *to=player(s,offer->to_player);
        if(offer->pending && (!from || !from->alive || from->defeated || !to || !to->alive || to->defeated ||
           (s->turn>offer->turn_sent && s->turn-offer->turn_sent>10u))) offer->pending=false;
    }
    for(size_t i=0;i<s->player_count;i++) {
        aow_sim_player_t *p=&s->players[i];
        p->turn_ended=false; p->casting_points=p->casting_limit;
        p->gold_income=p->mana_income=p->power_income=0;
        aow_sim_unit_t *leader=unit(s,p->leader_unit_id);
        p->leader_alive=leader && leader->hp>0;
    }
    for(size_t i=0;i<s->unit_count;i++) {
        aow_sim_unit_t *u=&s->units[i]; if(u->hp<=0) continue;
        u->mp=u->max_mp; u->acted=u->moved=u->waiting=false;
        int32_t heal=1;
        for(size_t j=0;j<s->city_count;j++) {
            aow_sim_city_t *c=&s->cities[j];
            if(c->kind==AOW_STRUCTURE_CITY && !c->razed && c->owner==u->owner && at(u->x,u->y,u->level,(aow_sim_pos_t){c->x,c->y,c->level})) {
                heal = ((c->named_enchantments | (uint32_t)c->enchantments) & AOW_CITY_FOUNTAIN_OF_LIFE) ? 4 : 2;
                break;
            }
        }
        if (unit_has_fast_healing(s, u)) heal += 2;
        uint8_t ov = hex_overlay_at(s, u->x, u->y, u->level);
        int32_t harm = 0;
        if (ov == AOW_HEX_OV_POISON || ov == AOW_HEX_OV_HOLY || ov == AOW_HEX_OV_UNHOLY) {
            bool is_undead = aow_sim_unit_is_undead(s, u);
            bool is_machine = aow_sim_unit_is_machine(s, u);
            uint32_t u_imm = 0;
            aow_sim_unit_effective_elemental_flags(s, u, NULL, &u_imm, NULL, NULL);
            const aow_sim_player_t *owner_p = player(s, u->owner);
            int32_t align = (s->rules && u->def_index >= 0 && (size_t)u->def_index < s->rules->unit_count)
                ? s->rules->units[u->def_index].alignment
                : (owner_p ? (int32_t)owner_p->alignment : AOW_ALIGN_NEUTRAL);
            bool is_good = (align == AOW_ALIGN_PURE_GOOD || align == AOW_ALIGN_GOOD);
            bool is_evil = (align == AOW_ALIGN_EVIL || align == AOW_ALIGN_PURE_EVIL);
            if (ov == AOW_HEX_OV_POISON) {
                if (!is_undead && !is_machine && !(u_imm & AOW_DAMAGE_POISON)) harm = 2;
            } else if (ov == AOW_HEX_OV_HOLY) {
                if ((is_undead || is_evil) && !(u_imm & AOW_DAMAGE_HOLY)) harm = 2;
                else if (!is_undead && !is_evil && !is_machine) heal += 1;
            } else if (ov == AOW_HEX_OV_UNHOLY) {
                if (is_good && !(u_imm & AOW_DAMAGE_DEATH)) harm = 2;
                else if (is_undead && !is_good) heal += 1;
            }
        }
        if (harm > 0) {
            /* Hostile overlays suppress base +1 rest recovery; bonus healing (city/Fountain/Regeneration) offsets attrition. */
            int64_t net = (int64_t)(heal > 1 ? heal - 1 : 0) - harm;
            int64_t next_hp = (int64_t)u->hp + net;
            if (net < 0) {
                if (u->hp > 1) u->hp = next_hp > 1 ? (int32_t)next_hp : 1;
            } else if (net > 0 && u->hp < u->max_hp) {
                u->hp = next_hp > u->max_hp ? u->max_hp : (int32_t)next_hp;
            }
        } else if (u->hp < u->max_hp) {
            u->hp = (int64_t)u->hp + heal > u->max_hp ? u->max_hp : u->hp + heal;
        }
    }
    for(size_t i=0;i<s->player_count;i++) {
        size_t player_index=i;
        if(s->simultaneous_turns) for(size_t j=0;j<s->player_count;j++) {
            size_t rank=0; for(size_t k=0;k<s->player_count;k++) if(s->players[k].id<s->players[j].id || (s->players[k].id==s->players[j].id && k<j)) rank++;
            if(rank==i) { player_index=j; break; }
        }
        aow_sim_player_t *p=&s->players[player_index]; if(!p->alive) continue;
        aow_sim_calc_player_income(s,p,&p->gold_income,&p->power_income,&p->mana_income);
        if((int64_t)p->gold+p->gold_income<0) {
            p->gold=0;
            for(;;) {
                size_t desert_ix=SIZE_MAX;
                int32_t desert_up=0;
                for(size_t j=0;j<s->unit_count;j++) {
                    aow_sim_unit_t *du=&s->units[j];
                    if(du->owner!=p->id || du->hp<=0 || du->is_leader || du->is_summoned) continue;
                    int32_t up=aow_sim_unit_gold_upkeep(s,du);
                    if(up>0 && (desert_ix==SIZE_MAX || up>desert_up)) { desert_ix=j; desert_up=up; }
                }
                if(desert_ix==SIZE_MAX) break;
                aow_sim_pos_t dp={s->units[desert_ix].x,s->units[desert_ix].y,s->units[desert_ix].level};
                kill_and_detach_unit(s,desert_ix);
                aow_sim_push_event(s,p->id,AOW_SIM_EV_REBELLION,dp,desert_up,"Unit deserted (no gold upkeep)");
                aow_sim_calc_player_income(s,p,&p->gold_income,&p->power_income,&p->mana_income);
                if(p->gold_income>=0) break;
            }
        } else {
            p->gold=add_income(p->gold,p->gold_income);
        }
        aow_power_allocation_t alloc=aow_spell_allocate_power(p->power_income,p->research_percent,p->is_ai?p->ai_difficulty:0,power_leak_active(s));
        /* Add gross mana from power conversion before the spell upkeep loop below
         * so active global spell and summoned-unit upkeep are never double-subtracted. */
        p->mana=add_income(p->mana,alloc.mana);
        if(p->researching_spell_id>=0) {
            int32_t surplus=aow_spell_research(&p->research_remaining,alloc.research);
            if(p->research_remaining<=0) {
                size_t index=0;
                if(!spell(s,p->researching_spell_id,&index) && p->unlocked_spells.bit_count) index=(size_t)p->researching_spell_id%p->unlocked_spells.bit_count;
                char msg[64]; snprintf(msg,sizeof msg,"Researched spell %d",p->researching_spell_id); aow_sim_push_event(s,p->id,AOW_SIM_EV_RESEARCH_DONE,(aow_sim_pos_t){-1,-1,-1},p->researching_spell_id,msg); bit_set(&p->unlocked_spells,index); p->research_pool+=surplus; p->researching_spell_id=-1;
            }
        } else p->research_pool+=alloc.research;
        for(;;) {
            int64_t total_upkeep=0;
            size_t cancel_ix=SIZE_MAX, unsummon_ix=SIZE_MAX;
            int32_t cancel_upkeep=0, cancel_id=-1, unsummon_up=0;
            for(size_t j=0;j<p->active_global_spells.bit_count;j++) if(bit_get(&p->active_global_spells,j)) {
                const aow_spell_def_t *sp=s->rules && s->rules->spells && j<s->rules->spell_count?&s->rules->spells[j]:NULL;
                int32_t up=sp?sp->upkeep:5;
                if(up>0) total_upkeep=total_upkeep>INT64_MAX-up?INT64_MAX:total_upkeep+up;
                if(up>0 && (cancel_ix==SIZE_MAX || up<=cancel_upkeep)) {
                    cancel_ix=j; cancel_upkeep=up; cancel_id=sp?sp->id:-1;
                }
            }
            for(size_t j=0;j<s->unit_count;j++) {
                const aow_sim_unit_t *su=&s->units[j];
                if(su->owner!=p->id || su->hp<=0 || !su->is_summoned || su->summon_upkeep<=0) continue;
                total_upkeep=total_upkeep>INT64_MAX-su->summon_upkeep?INT64_MAX:total_upkeep+su->summon_upkeep;
                if(unsummon_ix==SIZE_MAX || su->summon_upkeep<unsummon_up) {
                    unsummon_ix=j; unsummon_up=su->summon_upkeep;
                }
            }
            if(p->mana>=total_upkeep) {
                p->mana-=(int32_t)total_upkeep;
                break;
            }
            if(cancel_ix!=SIZE_MAX) {
                remove_player_global_spell(s,p,cancel_ix,cancel_id);
                continue;
            }
            if(unsummon_ix!=SIZE_MAX) {
                aow_sim_pos_t sp_pos={s->units[unsummon_ix].x,s->units[unsummon_ix].y,s->units[unsummon_ix].level};
                kill_and_detach_unit(s,unsummon_ix);
                aow_sim_push_event(s,p->id,AOW_SIM_EV_REBELLION,sp_pos,unsummon_up,"Summoned unit unsummoned (no mana)");
                continue;
            }
            p->mana=0;
            break;
        }
    }
    for(size_t i=0;i<s->city_count;i++) {
        aow_sim_city_t *c=&s->cities[i];
        if(c->kind!=AOW_STRUCTURE_CITY) continue;
        aow_sim_player_t *cp=player(s,c->owner);
        if(!cp) continue;
        if(c->razed) {
            if(c->action==AOW_CITY_REBUILD && --c->production_turns<=0) {
                c->razed=false; c->action=AOW_CITY_NONE; c->city_size=1;
                c->population=100; c->crops=2; c->race_id=c->migration_target_race;
                c->production_turns=0; c->production_cost_remaining=0;
                aow_sim_update_city_morale(s,c);
                aow_sim_push_event(s,c->owner,AOW_SIM_EV_PROD_DONE,(aow_sim_pos_t){c->x,c->y,c->level},0,"City rebuilt");
                aow_sim_update_vision(s);
            }
            continue;
        }
        const aow_race_def_t *race=NULL;
        if(s->rules) for(size_t j=0;j<s->rules->race_count;j++) if(s->rules->races[j].resource.id==c->race_id) { race=&s->rules->races[j]; break; }
        aow_city_rules_state_t cs = city_state(s, c);
        int64_t growth = aow_city_growth(&cs, race);
        uint8_t cov = hex_overlay_at(s, c->x, c->y, c->level);
        if (cov == AOW_HEX_OV_FERTILE && growth > 0)
            growth = (growth * 3 + 1) / 2;
        else if ((cov == AOW_HEX_OV_BARREN || cov == AOW_HEX_OV_POISON) && growth > 0)
            growth /= 2;
        int64_t next_pop = (int64_t)c->population + growth;
        c->population = next_pop > INT32_MAX ? INT32_MAX : (next_pop < 0 ? 0 : (int32_t)next_pop);
        if(!c->anarchy && c->action==AOW_CITY_PRODUCE) {
            int32_t production=10+c->city_size*10;
            bool warmonger=((c->named_enchantments | (uint32_t)c->enchantments) & AOW_CITY_WARMONGER)!=0;
            if(warmonger) production=production*3/2;
            c->production_cost_remaining-=production;
            if(c->production_cost_remaining<=0) {
                size_t before_u=s->unit_count;
                (void)spawn(s,c->owner,c->production_unit_id,(aow_sim_pos_t){c->x,c->y,c->level});
                if(warmonger && s->unit_count>before_u && s->units[before_u].rank<AOW_RANK_SILVER)
                    s->units[before_u].rank=AOW_RANK_SILVER;
                aow_sim_push_event(s,c->owner,AOW_SIM_EV_PROD_DONE,(aow_sim_pos_t){c->x,c->y,c->level},c->production_unit_id,"Production complete");
                c->action=AOW_CITY_NONE; c->production_turns=0; c->production_cost_remaining=0;
            }
            else c->production_turns=aow_city_production_turns(c->production_cost_remaining,production);
        } else if(!c->anarchy && c->action==AOW_CITY_RESEARCH) {
            int32_t res_bonus=5+c->city_size*3;
            cp->research_pool=add_income(cp->research_pool,res_bonus);
        } else if(!c->anarchy && c->action==AOW_CITY_MIGRATE && --c->migration_turns<=0) { c->race_id=c->migration_target_race; aow_sim_push_event(s,c->owner,AOW_SIM_EV_MIGRATE_DONE,(aow_sim_pos_t){c->x,c->y,c->level},c->race_id,"Migration complete"); c->action=AOW_CITY_NONE; c->migration_turns=0; }
        aow_sim_update_city_morale(s,c);
        if(c->anarchy) {
            if(c->civil_status==AOW_CIVIL_STABLE || c->civil_status==AOW_CIVIL_CONTENT || c->civil_status==AOW_CIVIL_CHEERFUL) c->anarchy=false;
        } else if((c->civil_status==AOW_CIVIL_UNRULY || c->civil_status==AOW_CIVIL_UNREST) && aow_city_rebellion(&s->rng,c->civil_status)) {
            c->anarchy=true; c->action=AOW_CITY_NONE;
            aow_sim_push_event(s,c->owner,AOW_SIM_EV_REBELLION,(aow_sim_pos_t){c->x,c->y,c->level},0,"City rebellion");
        }
    }
    size_t total=0, alive=0, total_live_cities=0; int32_t last=-1;
    for(size_t j=0;j<s->city_count;j++) if(s->cities[j].kind==AOW_STRUCTURE_CITY && !s->cities[j].razed) total_live_cities++;
    for(size_t i=0;i<s->player_count;i++) {
        size_t index=i;
        if(s->simultaneous_turns) for(size_t j=0;j<s->player_count;j++) {
            size_t rank=0; for(size_t k=0;k<s->player_count;k++) if(s->players[k].id<s->players[j].id || (s->players[k].id==s->players[j].id && k<j)) rank++;
            if(rank==i) { index=j; break; }
        }
        aow_sim_player_t *p=&s->players[index]; if(p->is_independent) continue; total++;
        if(!p->alive) continue;
        size_t cities=0, units=0;
        for(size_t j=0;j<s->city_count;j++) if(s->cities[j].owner==p->id && s->cities[j].kind==AOW_STRUCTURE_CITY && !s->cities[j].razed) cities++;
        for(size_t j=0;j<s->unit_count;j++) if(s->units[j].owner==p->id && s->units[j].hp>0) units++;
        if((p->leader_unit_id!=AOW_SIM_NO_ID && !p->leader_alive && !cities) || (!units && !cities)) { p->alive=false; p->defeated=true; continue; }
        alive++; last=p->id;
        bool capture_win=s->map.victory_condition==AOW_VICTORY_CAPTURE_LOCATIONS &&
            ((s->map.victory_value>0 && cities>=(size_t)s->map.victory_value) ||
             (total_live_cities>0 && cities==total_live_cities));
        if(capture_win || (s->map.victory_condition==AOW_VICTORY_GOLD && p->gold>=s->map.victory_gold) || (s->map.victory_condition==AOW_VICTORY_MANA && p->mana>=s->map.victory_mana)) { s->game_over=true; s->winner_player=p->id; }
    }
    if(total>=2 && alive<=1) { s->game_over=true; s->winner_player=last; }
    if(!s->game_over && !s->hero_offer.active && s->turn>=5 && (s->turn%5)==0) {
        static const char *const hero_names[]={"Alaric","Lyra","Theron","Mireille","Garrick","Sera"};
        for(size_t i=0;i<s->player_count;i++) {
            aow_sim_player_t *hp=&s->players[i];
            if(!hp->alive || hp->is_ai || hp->is_independent) continue;
            for(size_t j=0;j<s->city_count;j++) {
                const aow_sim_city_t *hc=&s->cities[j];
                if(hc->kind==AOW_STRUCTURE_CITY && !hc->razed && hc->owner==hp->id) {
                    int32_t offer_cost=(int32_t)(150+s->turn*10>400?400:150+s->turn*10);
                    s->hero_offer.active=true;
                    s->hero_offer.target_player=hp->id;
                    s->hero_offer.cost_gold=offer_cost;
                    s->hero_offer.race_id=hp->race_id;
                    s->hero_offer.spawn_pos=(aow_sim_pos_t){hc->x,hc->y,hc->level};
                    snprintf(s->hero_offer.name,sizeof s->hero_offer.name,"%s",hero_names[(s->turn/5)%6]);
                    aow_sim_push_event(s,hp->id,AOW_SIM_EV_HERO_LEVELUP,s->hero_offer.spawn_pos,offer_cost,"Wandering hero awaits");
                    break;
                }
            }
            if(s->hero_offer.active) break;
        }
    }
    if(!s->game_over && s->simultaneous_turns) aow_sim_check_turn_events(s);
    sync_movement_modifiers(s);
    aow_sim_update_vision(s); return true;
}
