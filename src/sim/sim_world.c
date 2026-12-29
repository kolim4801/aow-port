/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/sim_internal.h"
#include "platform/aow_platform.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WALL_FLAGS (AOW_TC_OBS_WALL | AOW_TC_OBS_GATE)
#define BREACHED_WALL_SHIFT 5

const aow_hex_t aow_sim_def_pos[6][AOW_SIM_STACK_MAX] = {
    {{32,26},{30,27},{34,27},{32,28},{28,28},{36,28},{30,29},{34,29}},
    {{34,27},{36,28},{32,26},{38,29},{30,27},{36,30},{32,28},{34,29}},
    {{36,30},{34,31},{38,29},{32,32},{36,28},{30,31},{34,29},{32,30}},
    {{32,32},{34,31},{30,31},{32,30},{36,30},{28,30},{34,29},{30,29}},
    {{30,31},{28,30},{32,32},{26,29},{34,31},{28,28},{32,30},{30,29}},
    {{28,28},{30,27},{26,29},{32,26},{28,30},{34,27},{30,29},{32,28}}
};

void aow_sim_push_event(aow_sim_t *sim, int32_t player, aow_sim_event_kind_t kind,
                        aow_sim_pos_t pos, int32_t value, const char *text)
{
    if (!sim) return;
    if (sim->event_count >= AOW_SIM_EVENT_LOG_MAX) {
        memmove(sim->events, sim->events + 1, (AOW_SIM_EVENT_LOG_MAX - 1) * sizeof sim->events[0]);
        sim->event_count = AOW_SIM_EVENT_LOG_MAX - 1;
    }
    aow_sim_event_t *ev = &sim->events[sim->event_count++];
    *ev = (aow_sim_event_t){.turn=sim->turn, .player=player, .kind=kind,
                            .x=pos.x, .y=pos.y, .level=pos.level, .value=value};
    snprintf(ev->text, sizeof ev->text, "%s", text ? text : "");
}

static bool eq_trimmed_ci(const char *text, const char *name)
{
    while (*text == ' ' || (*text >= '\t' && *text <= '\r')) ++text;
    while (*name && *text) {
        unsigned char c = (unsigned char)*text++;
        if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + ('a' - 'A'));
        if (c != (unsigned char)*name++) return false;
    }
    if (*name) return false;
    while (*text == ' ' || (*text >= '\t' && *text <= '\r')) ++text;
    return *text == '\0';
}

static bool sim_contains_ci(const char *text, const char *part)
{
    if (!text || !part) return false;
    for (; *text; ++text) {
        const char *a = text, *b = part;
        while (*a && *b) {
            unsigned char ca = (unsigned char)*a, cb = (unsigned char)*b;
            if (ca >= 'A' && ca <= 'Z') ca = (unsigned char)(ca + ('a' - 'A'));
            if (cb >= 'A' && cb <= 'Z') cb = (unsigned char)(cb + ('a' - 'A'));
            if (ca != cb) break;
            ++a;
            ++b;
        }
        if (!*b) return true;
    }
    return false;
}

static bool is_alpha_ascii(unsigned char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static bool sim_contains_word_ci(const char *text, const char *word)
{
    if (!text || !word || !*word) return false;
    size_t wlen = strlen(word);
    for (const char *p = text; *p; ++p) {
        if (p != text && is_alpha_ascii((unsigned char)p[-1])) continue;
        size_t i = 0;
        while (i < wlen && p[i]) {
            unsigned char ca = (unsigned char)p[i], cb = (unsigned char)word[i];
            if (ca >= 'A' && ca <= 'Z') ca = (unsigned char)(ca + ('a' - 'A'));
            if (cb >= 'A' && cb <= 'Z') cb = (unsigned char)(cb + ('a' - 'A'));
            if (ca != cb) break;
            ++i;
        }
        if (i == wlen && !is_alpha_ascii((unsigned char)p[i])) return true;
    }
    return false;
}

static uint32_t elemental_mask_from_name(const char *desc)
{
    uint32_t mask = 0;
    if (!desc) return 0;
    if (sim_contains_word_ci(desc, "fire")) mask |= AOW_DAMAGE_FIRE;
    if (sim_contains_word_ci(desc, "cold") || sim_contains_word_ci(desc, "frost") || sim_contains_word_ci(desc, "ice"))
        mask |= AOW_DAMAGE_COLD;
    if (sim_contains_word_ci(desc, "lightning")) mask |= AOW_DAMAGE_LIGHTNING;
    if (sim_contains_word_ci(desc, "magic")) mask |= AOW_DAMAGE_MAGIC;
    if (sim_contains_word_ci(desc, "poison")) mask |= AOW_DAMAGE_POISON;
    if (sim_contains_word_ci(desc, "death")) mask |= AOW_DAMAGE_DEATH;
    if (sim_contains_word_ci(desc, "holy")) mask |= AOW_DAMAGE_HOLY;
    if (sim_contains_word_ci(desc, "physical")) mask |= AOW_DAMAGE_PHYSICAL;
    return mask;
}

void aow_sim_sync_unit_vision_flags(const aow_sim_t *s, aow_sim_unit_t *u)
{
    if (!s || !u || !s->rules || !u->abilities.bits) return;
    for (size_t i = 0; i < s->rules->ability_count; ++i) {
        const aow_ability_def_t *a = &s->rules->abilities[i];
        if (a->id < 0 || !a->description) continue;
        size_t id = (size_t)a->id;
        if (id >= u->abilities.bit_count || !(u->abilities.bits[id / 8] & (1u << (id % 8)))) continue;
        if (eq_trimmed_ci(a->description, "dark vision")) u->dark_vision = true;
        if (eq_trimmed_ci(a->description, "true sight") || eq_trimmed_ci(a->description, "true seeing")) u->true_sight = true;
    }
}

void aow_sim_unit_effective_elemental_flags(const aow_sim_t *s, const aow_sim_unit_t *u,
    uint32_t *out_damage_types, uint32_t *out_immunities,
    uint32_t *out_protections, uint32_t *out_weaknesses)
{
    uint32_t dmg = (u && u->damage_types) ? u->damage_types : AOW_DAMAGE_PHYSICAL;
    uint32_t imm = u ? u->immunities : 0;
    uint32_t prot = u ? u->protections : 0;
    uint32_t weak = u ? u->weaknesses : 0;
    if (s && u && s->rules && u->abilities.bits) {
        for (size_t i = 0; i < s->rules->ability_count; ++i) {
            const aow_ability_def_t *a = &s->rules->abilities[i];
            if (a->id < 0 || !a->description) continue;
            size_t id = (size_t)a->id;
            if (id >= u->abilities.bit_count || !(u->abilities.bits[id / 8] & (1u << (id % 8)))) continue;
            uint32_t emask = elemental_mask_from_name(a->description);
            if (!emask) continue;
            if (sim_contains_ci(a->description, "immunity")) imm |= emask;
            else if (sim_contains_ci(a->description, "protection")) prot |= emask;
            else if (sim_contains_ci(a->description, "weakness") || sim_contains_ci(a->description, "vulnerab"))
                weak |= emask;
            else if (sim_contains_ci(a->description, "strike")) dmg |= emask;
        }
    }
    if (out_damage_types) *out_damage_types = dmg;
    if (out_immunities) *out_immunities = imm;
    if (out_protections) *out_protections = prot;
    if (out_weaknesses) *out_weaknesses = weak;
}

static bool unit_ability_or_enchantment_enabled(const aow_sim_unit_t *u, size_t id)
{
    return (u->abilities.bits && id < u->abilities.bit_count &&
            (u->abilities.bits[id / 8] & (1u << (id % 8)))) ||
           (id < 64 && (u->enchantments & (UINT64_C(1) << id)));
}

bool aow_sim_unit_is_undead(const aow_sim_t *s, const aow_sim_unit_t *u)
{
    if (!s || !u || !s->rules) return false;
    for (size_t i = 0; i < s->rules->ability_count; ++i) {
        const aow_ability_def_t *a = &s->rules->abilities[i];
        const char *desc = a->description;
        if (a->id < 0 || !desc || !unit_ability_or_enchantment_enabled(u, (size_t)a->id)) continue;
        if (sim_contains_word_ci(desc, "undead") &&
            !sim_contains_ci(desc, "turn") && !sim_contains_ci(desc, "control") &&
            !sim_contains_ci(desc, "slay") && !sim_contains_ci(desc, "destroy") &&
            !sim_contains_ci(desc, "banish") && !sim_contains_ci(desc, "command") &&
            !sim_contains_ci(desc, "raise") && !sim_contains_ci(desc, "animate") &&
            !sim_contains_ci(desc, "immunity") && !sim_contains_ci(desc, "protection"))
            return true;
    }
    return false;
}

bool aow_sim_unit_is_machine(const aow_sim_t *s, const aow_sim_unit_t *u)
{
    if (!s || !u || !s->rules) return false;
    for (size_t i = 0; i < s->rules->ability_count; ++i) {
        const aow_ability_def_t *a = &s->rules->abilities[i];
        const char *desc = a->description;
        if (a->id < 0 || !desc || !unit_ability_or_enchantment_enabled(u, (size_t)a->id)) continue;
        if (sim_contains_word_ci(desc, "machine") &&
            !sim_contains_ci(desc, "repair") && !sim_contains_ci(desc, "build") &&
            !sim_contains_ci(desc, "make") && !sim_contains_ci(desc, "destroy") &&
            !sim_contains_ci(desc, "slay") && !sim_contains_ci(desc, "control"))
            return true;
    }
    return false;
}

uint32_t aow_sim_spell_damage_type(const aow_spell_def_t *spell)
{
    if (!spell) return AOW_DAMAGE_MAGIC;
    const char *desc = spell->description;
    if (desc) {
        if (sim_contains_ci(desc, "pestilence") || sim_contains_ci(desc, "poison") ||
            sim_contains_ci(desc, "plague") || sim_contains_ci(desc, "blight"))
            return AOW_DAMAGE_POISON;
        if (sim_contains_ci(desc, "unholy")) return AOW_DAMAGE_DEATH;
        if (sim_contains_word_ci(desc, "holy") || sim_contains_ci(desc, "wrath") ||
            sim_contains_ci(desc, "divine") || sim_contains_ci(desc, "sunbeam") ||
            sim_contains_ci(desc, "sunburst") || sim_contains_word_ci(desc, "sun"))
            return AOW_DAMAGE_HOLY;
        if (sim_contains_ci(desc, "fire") ||
            sim_contains_ci(desc, "flame") || sim_contains_ci(desc, "inferno"))
            return AOW_DAMAGE_FIRE;
        if (sim_contains_word_ci(desc, "cold") || sim_contains_word_ci(desc, "ice") ||
            sim_contains_ci(desc, "frost") || sim_contains_ci(desc, "hail") ||
            sim_contains_ci(desc, "blizzard") || sim_contains_ci(desc, "icestorm") ||
            sim_contains_ci(desc, "iceberg"))
            return AOW_DAMAGE_COLD;
        if (sim_contains_ci(desc, "lightning") || sim_contains_ci(desc, "thunder"))
            return AOW_DAMAGE_LIGHTNING;
        if (sim_contains_ci(desc, "death") || sim_contains_word_ci(desc, "rot") ||
            sim_contains_word_ci(desc, "black") || sim_contains_ci(desc, "wither"))
            return AOW_DAMAGE_DEATH;
    }
    switch (spell->sphere) {
    case AOW_SPHERE_LIFE: return AOW_DAMAGE_HOLY;
    case AOW_SPHERE_DEATH: return AOW_DAMAGE_DEATH;
    case AOW_SPHERE_EARTH: return AOW_DAMAGE_PHYSICAL;
    case AOW_SPHERE_AIR: return AOW_DAMAGE_LIGHTNING;
    case AOW_SPHERE_FIRE: return AOW_DAMAGE_FIRE;
    case AOW_SPHERE_WATER: return AOW_DAMAGE_COLD;
    default: return AOW_DAMAGE_MAGIC;
    }
}

static bool eq_desc_ci(const char *text, const char *expected)
{
    if (!text || !expected) return false;
    while (*text && (unsigned char)*text <= ' ') ++text;
    const char *end = text + strlen(text);
    while (end > text && (unsigned char)end[-1] <= ' ') --end;
    if (end > text && end[-1] == '.') {
        --end;
        while (end > text && (unsigned char)end[-1] <= ' ') --end;
    }
    size_t len = (size_t)(end - text);
    for (size_t i = 0; i < len; ++i) {
        if (!expected[i]) return false;
        unsigned char a = (unsigned char)text[i];
        unsigned char b = (unsigned char)expected[i];
        if (a >= 'A' && a <= 'Z') a = (unsigned char)(a + ('a' - 'A'));
        if (b >= 'A' && b <= 'Z') b = (unsigned char)(b + ('a' - 'A'));
        if (a != b) return false;
    }
    return expected[len] == '\0';
}

static uint8_t ability_desc_move_caps(const char *desc)
{
    /* Exact matches avoid false positives from negated or target-referencing text. */
    static const struct { const char *text; uint8_t caps; } k_move_descs[] = {
        {"flying", AOW_MOVE_FLY},
        {"floating", AOW_MOVE_FLY},
        {"wind walking", AOW_MOVE_FLY},
        {"permits the unit to fly over and across terrain, unreachable by the melee attacks of ground-based units", AOW_MOVE_FLY},
        {"allows the unit to move across terrain on a cushion of air", AOW_MOVE_FLY},
        {"allows the unit to walk upon the wind, including walking over obstacles", AOW_MOVE_FLY},
        {"swimming", AOW_MOVE_SWIM},
        {"amphibious", AOW_MOVE_SWIM},
        {"water walking", AOW_MOVE_SWIM},
        {"allows the unit to travel across water", AOW_MOVE_SWIM},
        {"allows any land-based unit to traverse water", AOW_MOVE_SWIM},
        {"enables the unit to walk upon the surface of the water", AOW_MOVE_SWIM},
        {"forestry", AOW_MOVE_FORESTRY},
        {"allows the unit less restricted movement through forests", AOW_MOVE_FORESTRY},
        {"cave crawling", AOW_MOVE_CAVE},
        {"allows the unit less restricted movement through caverns", AOW_MOVE_CAVE},
        {"mountaineering", AOW_MOVE_MOUNTAIN},
        {"enables the unit to travel over mountains", AOW_MOVE_MOUNTAIN},
        {"pathfinding", AOW_MOVE_FORESTRY | AOW_MOVE_CAVE | AOW_MOVE_MOUNTAIN},
        {"allows the unit to travel across mountains, caverns, and forests with greater ease", AOW_MOVE_FORESTRY | AOW_MOVE_CAVE | AOW_MOVE_MOUNTAIN},
        {"lava walking", AOW_MOVE_LAVA},
        {"lava crossing", AOW_MOVE_LAVA},
        {"enchantment gives fire immunity + lava crossing", AOW_MOVE_LAVA},
        {"tunnel", AOW_MOVE_TUNNEL},
        {"tunneling", AOW_MOVE_TUNNEL},
        {"dig", AOW_MOVE_TUNNEL},
        {"digging", AOW_MOVE_TUNNEL},
        {"allows the unit to burrow a passageway through subterranean earth", AOW_MOVE_TUNNEL}
    };
    for (size_t i = 0; i < sizeof k_move_descs / sizeof k_move_descs[0]; ++i)
        if (eq_desc_ci(desc, k_move_descs[i].text)) return k_move_descs[i].caps;
    return 0;
}

void aow_sim_sync_rules_cache(aow_sim_t *s)
{
    if (!s) return;
    memset(s->ability_move_caps, 0, sizeof s->ability_move_caps);
    s->ability_move_ready = false;
    s->ability_move_count = 0;
    s->ability_move_rules = NULL;
    if (!s->rules) return;
    for (size_t i = 0; i < s->rules->ability_count; ++i) {
        const aow_ability_def_t *a = &s->rules->abilities[i];
        if (a->id < 0) continue;
        if ((size_t)a->id >= 256) return;
        if (a->description)
            s->ability_move_caps[(size_t)a->id] |= ability_desc_move_caps(a->description);
    }
    s->ability_move_rules = s->rules;
    s->ability_move_count = s->rules->ability_count;
    s->ability_move_ready = true;
}

bool aow_sim_unit_has_tunneling(const aow_sim_t *s, const aow_sim_unit_t *u)
{
    if (!u) return false;
    if (aow_sim_unit_effective_movement(s, u) & AOW_MOVE_TUNNEL) return true;
    if (!s || !s->rules || !u->abilities.bits) return false;
    for (size_t i = 0; i < s->rules->ability_count; ++i) {
        const aow_ability_def_t *a = &s->rules->abilities[i];
        if (a->id < 0 || !a->description) continue;
        size_t id = (size_t)a->id;
        if (id >= u->abilities.bit_count || !(u->abilities.bits[id / 8] & (1u << (id % 8)))) continue;
        if (sim_contains_ci(a->description, "tunnel") || sim_contains_ci(a->description, "dig"))
            return true;
    }
    return false;
}

uint8_t aow_sim_unit_effective_movement(const aow_sim_t *s, const aow_sim_unit_t *u)
{
    uint8_t caps = u ? u->movement : 0;
    if (!s || !u || !s->rules) return caps;
    if (s->ability_move_ready && s->ability_move_rules == s->rules &&
        s->ability_move_count == s->rules->ability_count) {
        if (u->abilities.bits && u->abilities.bit_count) {
            size_t limit = u->abilities.bit_count < 256 ? u->abilities.bit_count : 256;
            size_t bytes = (limit + 7u) / 8u;
            for (size_t byte_i = 0; byte_i < bytes; ++byte_i) {
                uint8_t b = u->abilities.bits[byte_i];
                if (!b) continue;
                size_t base = byte_i * 8u;
                for (unsigned bit = 0; bit < 8u && base + bit < limit; ++bit) {
                    if (b & (1u << bit)) caps |= s->ability_move_caps[base + bit];
                }
            }
        }
        uint64_t ench = u->enchantments;
        for (unsigned bit = 0; ench && bit < 64u; ++bit, ench >>= 1u) {
            if (ench & 1u) caps |= s->ability_move_caps[bit];
        }
        return caps;
    }
    for (size_t i = 0; i < s->rules->ability_count; ++i) {
        const aow_ability_def_t *a = &s->rules->abilities[i];
        if (a->id < 0 || !unit_ability_or_enchantment_enabled(u, (size_t)a->id)) continue;
        caps |= ability_desc_move_caps(a->description);
    }
    return caps;
}

bool aow_sim_unit_is_concealed(const aow_sim_t *s, const aow_sim_unit_t *u, int32_t viewer_player)
{
    if (!s || !u || u->hp <= 0 || u->owner == viewer_player) return false;
    if (u->level < 0 || u->level >= s->map.level_count || u->level >= AOW_MAP_MAX_LEVELS) return false;
    const aow_map_level_t *lvl = &s->map.levels[u->level];
    if (!lvl->hexes || u->x < 0 || u->y < 0 || u->x >= lvl->width || u->y >= lvl->height) return false;
    for (size_t i = 0; i < s->player_count; ++i) {
        if (s->players[i].id == viewer_player && u->owner >= 0 && u->owner < AOW_MAP_DIPLOMACY_SLOTS &&
            s->players[i].diplomacy[u->owner] == AOW_DIPLOMACY_ALLIANCE)
            return false;
    }
    aow_concealment_t traits = {0};
    bool has_any = false, specific_terrain = false;
    if (s->rules && u->abilities.bits) {
        for (size_t i = 0; i < s->rules->ability_count; ++i) {
            const aow_ability_def_t *a = &s->rules->abilities[i];
            if (a->id < 0 || !a->description) continue;
            size_t id = (size_t)a->id;
            if (id >= u->abilities.bit_count || !(u->abilities.bits[id / 8] & (1u << (id % 8)))) continue;
            if (sim_contains_ci(a->description, "invisib")) { traits.invisible = true; has_any = true; }
            else if (sim_contains_ci(a->description, "smoke")) { traits.smoke = true; has_any = true; }
            else if (sim_contains_ci(a->description, "underground concealment")) { traits.underground = true; has_any = true; }
            else if (sim_contains_ci(a->description, "forest concealment")) { traits.overlay_mask |= (uint16_t)((1u << 1) | (1u << 2)); specific_terrain = has_any = true; }
            else if (sim_contains_ci(a->description, "mountain concealment")) { traits.overlay_mask |= (uint16_t)((1u << 3) | (1u << 4)); specific_terrain = has_any = true; }
            else if (sim_contains_ci(a->description, "snow concealment")) { traits.terrain_mask |= (uint16_t)((1u << 3) | (1u << 6)); specific_terrain = has_any = true; }
            else if (sim_contains_ci(a->description, "swamp concealment")) { traits.terrain_mask |= (uint16_t)(1u << 5); specific_terrain = has_any = true; }
            else if (sim_contains_ci(a->description, "water concealment")) { traits.terrain_mask |= (uint16_t)((1u << 0) | (1u << 10)); specific_terrain = has_any = true; }
            else if (sim_contains_ci(a->description, "conceal")) { has_any = true; }
        }
    }
    if (!has_any) return false;
    if (!traits.invisible && !traits.smoke && !traits.underground && !specific_terrain)
        traits.terrain_mask = 0xffffu;
    const aow_map_hex_t *hx = &lvl->hexes[(size_t)u->y * lvl->width + (size_t)u->x];
    uint8_t terr = (uint8_t)(hx->terrain_id & 15);
    uint8_t ov = (uint8_t)(hx->overlay_id >= 0 ? hx->overlay_id & 15 : 0);
    if (!aow_unit_concealed(traits, terr, ov, u->level != 0, false)) return false;
    bool darkness = (s->ngplus.modifiers & AOW_NGPLUS_ETERNAL_NIGHT) != 0;
    for (size_t i = 0; i < s->unit_count; ++i) {
        const aow_sim_unit_t *v = &s->units[i];
        if (v->hp <= 0 || v->owner != viewer_player || v->level != u->level) continue;
        uint64_t dist = aow_hex_distance((aow_hex_t){v->x, v->y}, (aow_hex_t){u->x, u->y});
        if (dist <= 1) return false;
        if (v->true_sight) {
            int32_t vlvl = v->vision > 4 ? (v->vision - 4) / 2 : 0;
            aow_vision_radius_t vr = aow_unit_vision(vlvl, v->level != 0, v->dark_vision, darkness, true);
            if (dist <= (uint64_t)vr.main) return false;
        }
    }
    return true;
}

static bool bit_init(aow_sim_bitset_t *b, size_t n)

{
    if (n > SIZE_MAX - 7u) return false;
    b->bit_count = n;
    b->bits = n ? aow_calloc((n + 7u) / 8u, 1) : NULL;
    return n == 0 || b->bits != NULL;
}

static bool copy_string(char **dst, const char *src)
{
    *dst = src ? aow_strdup(src) : NULL;
    return !src || *dst;
}

static bool sim_map_clone(aow_map_t *dst, const aow_map_t *src)
{
    size_t i, n;
    aow_map_t t = *src;
    t.title = t.description = t.notes = t.author = t.hss_ref = NULL;
    t.players = NULL; t.player_count = 0;
    t.structures = NULL; t.structure_count = 0;
    t.units = NULL; t.unit_count = 0;
    t.events = NULL; t.event_count = 0;
    for (i = 0; i < AOW_MAP_MAX_LEVELS; ++i) t.levels[i].hexes = NULL;
    if (src->level_count > AOW_MAP_MAX_LEVELS) goto fail;
    if (!copy_string(&t.title, src->title) || !copy_string(&t.description, src->description) ||
        !copy_string(&t.notes, src->notes) || !copy_string(&t.author, src->author) ||
        !copy_string(&t.hss_ref, src->hss_ref)) goto fail;
    for (i = 0; i < src->level_count; ++i) {
        n = (size_t)src->levels[i].width * src->levels[i].height;
        if (n) {
            if (!src->levels[i].hexes) goto fail;
            t.levels[i].hexes = aow_malloc(n * sizeof(*t.levels[i].hexes));
            if (!t.levels[i].hexes) goto fail;
            memcpy(t.levels[i].hexes, src->levels[i].hexes, n * sizeof(*t.levels[i].hexes));
        }
    }
#define CLONE_ARRAY(field, count) do { \
    if (src->count) { \
        if (!src->field) goto fail; \
        t.field = aow_calloc(src->count, sizeof(*t.field)); \
        if (!t.field) goto fail; \
        t.count = src->count; \
    } \
} while (0)
    CLONE_ARRAY(players, player_count);
    for (i = 0; i < t.player_count; ++i) {
        t.players[i] = src->players[i]; t.players[i].name = NULL;
        if (!copy_string(&t.players[i].name, src->players[i].name)) goto fail;
    }
    CLONE_ARRAY(structures, structure_count);
    for (i = 0; i < t.structure_count; ++i) {
        t.structures[i] = src->structures[i]; t.structures[i].name = NULL;
        if (!copy_string(&t.structures[i].name, src->structures[i].name)) goto fail;
    }
    CLONE_ARRAY(units, unit_count);
    for (i = 0; i < t.unit_count; ++i) {
        t.units[i] = src->units[i]; t.units[i].name = t.units[i].nickname = NULL;
        if (!copy_string(&t.units[i].name, src->units[i].name) ||
            !copy_string(&t.units[i].nickname, src->units[i].nickname)) goto fail;
    }
    CLONE_ARRAY(events, event_count);
    for (i = 0; i < t.event_count; ++i) {
        t.events[i] = src->events[i]; t.events[i].title = t.events[i].payload = NULL;
        if (!copy_string(&t.events[i].title, src->events[i].title) ||
            !copy_string(&t.events[i].payload, src->events[i].payload)) goto fail;
    }
#undef CLONE_ARRAY
    *dst = t;
    return true;
fail:
    aow_map_free(&t);
    return false;
}

void aow_sim_free(aow_sim_t *s)
{
    size_t i;
    if (!s) return;
    aow_free(s->hex_overlays); s->hex_overlays = NULL;
    aow_free(s->hex_overlay_owner); s->hex_overlay_owner = NULL;
    aow_free(s->hex_overlay_spell); s->hex_overlay_spell = NULL;
    aow_free(s->event_fired.bits); s->event_fired.bits = NULL; s->event_fired.bit_count = 0;
    for (i = 0; i < s->unit_count; ++i) aow_free(s->units[i].abilities.bits);
    for (i = 0; i < s->player_count; ++i) {
        aow_free(s->players[i].name); aow_free(s->players[i].unlocked_spells.bits);
        aow_free(s->players[i].active_global_spells.bits);
        aow_free(s->players[i].shroud.bits); aow_free(s->players[i].fog);
    }
    for (i = 0; i < s->city_count; ++i) {
        aow_free(s->cities[i].name); aow_free(s->cities[i].production_queue);
        aow_free(s->cities[i].active_spells.bits);
        aow_free(s->cities[i].wall_cells); s->cities[i].wall_cells = NULL;
        s->cities[i].wall_cell_cap = 0;
    }
    aow_map_free(&s->map);
    if (s->battle.has_map) aow_map_free(&s->battle.map);
    aow_campaign_free(&s->campaign.campaign);
    aow_free(s->campaign.filename); aow_free(s->campaign.selected_heroes);
    aow_free(s->campaign.selected_items); aow_free(s->ngplus.veterans);
    aow_free(s->ngplus.unlocked_spells.bits); aow_free(s->ngplus.legendary_artifacts);
    aow_free(s->units); aow_free(s->stacks); aow_free(s->cities);
    aow_free(s->players); aow_free(s->heroes); aow_free(s->autosave_dir);
    memset(s, 0, sizeof(*s));
}

static void ensure_active_player(aow_sim_t *t)
{
    size_t i;
    for (i = 0; i < t->player_count; ++i)
        if (t->players[i].id == t->active_player) break;
    if (i == t->player_count || t->players[i].is_independent || !t->players[i].alive) {
        const aow_sim_player_t *fallback = NULL;
        for (i = 0; i < t->player_count; ++i) {
            const aow_sim_player_t *p = &t->players[i];
            if (!p->alive || p->is_independent) continue;
            if (!fallback || !p->is_ai) fallback = p;
            if (!p->is_ai) break;
        }
        if (fallback) t->active_player = fallback->id;
    }
}

bool aow_sim_init_from_map(aow_sim_t *out, const aow_map_t *map,
                           const aow_ruleset_t *rules, uint64_t seed, bool vanilla_rules)
{
    aow_sim_t t = {0};
    size_t i, j;
    if (!out || !map || map->unit_count > UINT32_MAX || map->unit_count > INT32_MAX) return false;
    if (!sim_map_clone(&t.map, map)) goto fail;
    t.rules = rules;
    aow_sim_sync_rules_cache(&t);
    aow_rng_seed(&t.rng, seed);
    t.bugfixes = aow_bugfix_flags_defaults(vanilla_rules);
    t.turn = map->day_turn ? map->day_turn : 1; t.active_player = map->active_player;
    t.simultaneous_turns = map->play_mode == 2; t.winner_player = -1; t.next_combat_id = 1;
    for (i = 0; i < map->level_count; ++i)
        t.hex_count += (size_t)map->levels[i].width * map->levels[i].height;
    t.hex_overlays = t.hex_count ? aow_calloc(t.hex_count, 1) : NULL;
    if (t.hex_count && !t.hex_overlays) goto fail;
    t.hex_overlay_owner = t.hex_count ? aow_calloc(t.hex_count, sizeof(*t.hex_overlay_owner)) : NULL;
    t.hex_overlay_spell = t.hex_count ? aow_calloc(t.hex_count, sizeof(*t.hex_overlay_spell)) : NULL;
    if (t.hex_count && (!t.hex_overlay_owner || !t.hex_overlay_spell)) goto fail;
    for (i = 0; i < t.hex_count; ++i) {
        t.hex_overlay_owner[i] = -1;
        t.hex_overlay_spell[i] = -1;
    }
    t.players = aow_calloc(map->player_count, sizeof(*t.players));
    if (map->player_count && !t.players) goto fail;
    t.player_count = map->player_count;
    for (i = 0; i < t.player_count; ++i) {
        aow_sim_player_t *p = &t.players[i]; const aow_map_player_t *m = &map->players[i];
        p->id = m->player_id; p->race_id = m->race_id; p->alignment = (aow_alignment_t)m->alignment;
        if (p->alignment > AOW_ALIGN_NONE) p->alignment = AOW_ALIGN_NONE;
        if (!copy_string(&p->name, m->name)) goto fail;
        p->is_ai = m->is_ai; p->ai_difficulty = m->ai_difficulty;
        p->is_independent = m->is_independent; p->alive = (m->status == 0 || m->status == 1);
        p->gold = m->gold; p->base_gold_income = m->base_gold_income;
        p->mana = m->mana; p->research_pool = m->research_points;
        p->researching_spell_id = m->researching_spell_id;
        memcpy(p->diplomacy, m->diplomacy, sizeof(p->diplomacy));
        p->casting_limit = m->casting_limit > 0 ? m->casting_limit : 15;
        p->casting_points = p->casting_limit;
        p->research_percent = (m->research_percent > 0 && m->research_percent <= 100) ? m->research_percent : 50;
        p->leader_unit_id = AOW_SIM_NO_ID;
        if (!bit_init(&p->unlocked_spells, rules && rules->spell_count > 64 ? rules->spell_count : 64) ||
            !bit_init(&p->active_global_spells, rules && rules->spell_count > 64 ? rules->spell_count : 64) ||
            !bit_init(&p->shroud, t.hex_count)) goto fail;
        if (t.hex_count) memset(p->shroud.bits, 0xff, (t.hex_count + 7u) / 8u);
        p->fog = aow_calloc(t.hex_count, sizeof(*p->fog));
        if (t.hex_count && !p->fog) goto fail;
    }
    ensure_active_player(&t);
    bool level_has_crops[AOW_MAP_MAX_LEVELS] = {0};
    for (i = 0; i < map->level_count && i < AOW_MAP_MAX_LEVELS; ++i) {
        const aow_map_level_t *lv = &map->levels[i];
        if (!lv->hexes) continue;
        size_t cells = (size_t)lv->width * lv->height;
        for (j = 0; j < cells; ++j)
            if (lv->hexes[j].overlay_class_id == 0x2036au) { level_has_crops[i] = true; break; }
    }
    t.cities = aow_calloc(map->structure_count, sizeof(*t.cities));
    if (map->structure_count && !t.cities) goto fail;
    t.city_count = map->structure_count;
    for (i = 0; i < t.city_count; ++i) {
        const aow_map_structure_t *m = &map->structures[i]; aow_sim_city_t *c = &t.cities[i];
        if (!bit_init(&c->active_spells, rules && rules->spell_count > 64 ? rules->spell_count : 64)) goto fail;
        c->structure_index = i; c->kind = m->kind; if (!copy_string(&c->name, m->name)) goto fail;
        c->x = m->x; c->y = m->y; c->level = m->level; c->owner = m->owner_player;
        c->race_id = m->race_id; c->city_size = m->city_size; c->population = m->population;
        c->gold_bonus = m->gold_bonus; c->mana_bonus = m->mana_bonus; c->walls = m->walls;
        c->wall_hp = m->walls == AOW_WALL_STONE ? 13 : m->walls == AOW_WALL_WOOD ? 7 : 0;
        if (m->kind == AOW_STRUCTURE_CITY && m->level < map->level_count &&
            m->level < AOW_MAP_MAX_LEVELS && level_has_crops[m->level] && map->levels[m->level].hexes) {
            const aow_map_level_t *lv = &map->levels[m->level];
            uint32_t radius = m->city_size >= 2 ? 2u : 1u;
            int32_t crop_count = 0;
            int min_y = (int)m->y - (int)radius; if (min_y < 0) min_y = 0;
            int max_y = (int)m->y + (int)radius; if (max_y >= lv->height) max_y = lv->height - 1;
            int min_x = (int)m->x - (int)radius; if (min_x < 0) min_x = 0;
            int max_x = (int)m->x + (int)radius; if (max_x >= lv->width) max_x = lv->width - 1;
            for (int cy = min_y; cy <= max_y; ++cy) {
                for (int cx = min_x; cx <= max_x; ++cx) {
                    if (aow_hex_distance((aow_hex_t){m->x, m->y}, (aow_hex_t){cx, cy}) > radius) continue;
                    if (lv->hexes[(size_t)cy * lv->width + (size_t)cx].overlay_class_id == 0x2036au)
                        crop_count++;
                }
            }
            c->crops = crop_count;
        } else {
            c->crops = m->city_size ? (int32_t)m->city_size * 2 : 2;
        }
        c->production_unit_id = m->production_item_id;
        c->has_link = m->has_link; c->dst_x = m->dst_x; c->dst_y = m->dst_y; c->dst_level = m->dst_level;
        c->spy_owner = -1;
    }
    t.units = aow_calloc(map->unit_count, sizeof(*t.units));
    t.stacks = aow_calloc(map->unit_count, sizeof(*t.stacks));
    t.heroes = aow_calloc(map->unit_count, sizeof(*t.heroes));
    if (map->unit_count && (!t.units || !t.stacks || !t.heroes)) goto fail;
    t.unit_count = map->unit_count;
    for (i = 0; i < t.unit_count; ++i) {
        const aow_map_unit_t *m = &map->units[i]; aow_sim_unit_t *u = &t.units[i];
        const aow_unit_def_t *d = NULL;
        u->id = (uint32_t)i; u->def_index = -1; u->hero_index = -1; u->resource_id = m->resource_id;
        u->owner = m->owner_player; u->x = m->x; u->y = m->y; u->level = m->level; u->facing = m->facing;
        u->xp = m->xp; u->morale = m->morale; u->is_leader = m->is_leader; u->map_unit_index = (int32_t)i;
        u->spellcasting_level = m->spellcasting_level;
        u->stats = (aow_unit_stats_t){10,24,3,3,3,3}; u->movement = AOW_MOVE_WALK;
        u->vision = 4; u->damage_types = AOW_DAMAGE_PHYSICAL;
        if (rules && (m->is_hero || m->is_leader) && rules->hero_resource_count > 0) {
            const aow_hero_resource_def_t *hd = NULL;
            for (j = 0; j < rules->hero_resource_count; ++j)
                if (rules->hero_resources[j].resource.id == m->resource_id) { hd = &rules->hero_resources[j]; break; }
            if (!hd) for (j = 0; j < rules->hero_resource_count; ++j)
                if (rules->hero_resources[j].race_id == m->race_id) { hd = &rules->hero_resources[j]; break; }
            if (hd) {
                if (hd->stats.hp > 0) u->stats.hp = hd->stats.hp;
                if (hd->stats.mp > 0) u->stats.mp = hd->stats.mp;
                if (hd->stats.attack > 0) u->stats.attack = hd->stats.attack;
                if (hd->stats.defense > 0) u->stats.defense = hd->stats.defense;
                if (hd->stats.damage > 0) u->stats.damage = hd->stats.damage;
                if (hd->stats.resistance > 0) u->stats.resistance = hd->stats.resistance;
                if (!bit_init(&u->abilities, hd->abilities.bit_count)) goto fail;
                if (hd->abilities.bit_count) {
                    if (!hd->abilities.bits) goto fail;
                    memcpy(u->abilities.bits, hd->abilities.bits, (hd->abilities.bit_count + 7u) / 8u);
                }
                aow_sim_sync_unit_vision_flags(&t, u);
            }
        } else if (rules) {
            for (j = 0; j < rules->unit_count; ++j) if (rules->units[j].resource.id == m->resource_id) {
                d = &rules->units[j]; u->def_index = (int32_t)j; break;
            }
        }
        if (d) {
#define COPY_STAT(f) if (d->stats.f > 0) u->stats.f = d->stats.f
            COPY_STAT(hp); COPY_STAT(mp); COPY_STAT(attack); COPY_STAT(defense);
            COPY_STAT(damage); COPY_STAT(resistance);
#undef COPY_STAT
            if (d->movement_flags > 0) u->movement = (uint8_t)d->movement_flags;
            if (d->vision > 0) u->vision = d->vision;
            u->transport_capacity = d->transport_capacity;
            if (!bit_init(&u->abilities, d->abilities.bit_count)) goto fail;
            if (d->abilities.bit_count) {
                if (!d->abilities.bits) goto fail;
                memcpy(u->abilities.bits, d->abilities.bits, (d->abilities.bit_count + 7u) / 8u);
            }
            aow_sim_sync_unit_vision_flags(&t, u);
        }
        u->stats.attack += m->attack_bonus; u->stats.defense += m->defense_bonus;
        u->stats.damage += m->damage_bonus; u->stats.hp += m->hp_bonus;
        u->stats.mp += m->mp_bonus; u->stats.resistance += m->resistance_bonus;
        u->max_hp = u->stats.hp > 0 ? u->stats.hp : 1;
        u->max_mp = u->stats.mp > 0 ? u->stats.mp : 1;
        if (m->hp > u->max_hp) u->max_hp = m->hp;
        u->hp = m->hp > 0 ? m->hp : u->max_hp;
        u->mp = (m->mp > 0 && m->mp <= u->max_mp) ? m->mp : u->max_mp;
        for (j = 0; j < t.stack_count; ++j) if (t.stacks[j].owner == u->owner && t.stacks[j].x == u->x &&
            t.stacks[j].y == u->y && t.stacks[j].level == u->level && t.stacks[j].unit_count < AOW_SIM_STACK_MAX) break;
        if (j == t.stack_count) {
            aow_sim_stack_t *st = &t.stacks[t.stack_count++];
            st->id = (uint32_t)j; st->transporter_id = AOW_SIM_NO_ID; st->owner = u->owner;
            st->x = u->x; st->y = u->y; st->level = u->level;
        }
        t.stacks[j].unit_indices[t.stacks[j].unit_count++] = (uint32_t)i; u->stack_id = (uint32_t)j;
        if (m->is_hero || m->is_leader) {
            aow_sim_hero_t *h = &t.heroes[t.hero_count];
            u->hero_index = (int32_t)t.hero_count++; h->unit_id = u->id; h->xp = m->xp; h->level = m->level_num;
            if (h->level < 1) h->level = 1;
            h->skill_points = aow_hero_upgrade_points((uint8_t)h->level, 0);
            for (j = 0; j < AOW_SIM_EQUIPMENT_SLOTS; ++j) h->equipment[j] = -1;
            for (j = 0; j < AOW_SIM_BACKPACK_SLOTS; ++j) h->backpack[j] = -1;
            memcpy(h->spell_spheres, m->spell_spheres, sizeof(h->spell_spheres)); h->sphere_count = m->sphere_count;
        }
        if (m->is_leader) for (j = 0; j < t.player_count; ++j) if (t.players[j].id == u->owner) {
            t.players[j].leader_unit_id = u->id; t.players[j].leader_alive = true; break;
        }
    }
    for (i = 0; i < t.player_count; ++i) {
        const aow_map_player_t *m = &map->players[i];
        if (t.players[i].leader_unit_id == AOW_SIM_NO_ID && m->leader_unit_idx >= 0 &&
            (size_t)m->leader_unit_idx < t.unit_count) {
            t.players[i].leader_unit_id = t.units[m->leader_unit_idx].id;
            t.players[i].leader_alive = t.units[m->leader_unit_idx].hp > 0;
        }
    }
    if (!bit_init(&t.event_fired, map->event_count)) goto fail;
    for (i = 0; i < t.city_count; ++i) aow_sim_update_city_morale(&t, &t.cities[i]);
    for (i = 0; i < t.player_count; ++i) if (t.players[i].alive) {
        aow_sim_player_t *p = &t.players[i];
        aow_sim_calc_player_income(&t, p, &p->gold_income, &p->power_income, &p->mana_income);
        if (t.turn == 1 && !p->is_independent && p->mana == 0 && p->leader_alive && p->power_income > 0)
            p->mana = p->power_income;
    }
    aow_sim_update_vision(&t); aow_sim_check_turn_events(&t); aow_sim_free(out); *out = t; return true;
fail:
    aow_sim_free(&t); return false;
}

static int64_t vision_floor_div2(int64_t n)
{
    return n / 2 - (n % 2 < 0);
}

static int64_t vision_ceil_div2(int64_t n)
{
    return n / 2 + (n % 2 > 0);
}

static void reveal(aow_sim_t *s, int32_t owner, int32_t x, int32_t y, int32_t level, int32_t radius,
                   const int32_t *owner_idx, const size_t *level_offsets)
{
    size_t p;
    if (radius < 0 || level < 0 || (uint32_t)level >= s->map.level_count ||
        (uint32_t)level >= AOW_MAP_MAX_LEVELS) return;
    if (owner_idx && owner >= 0 && owner < AOW_MAP_DIPLOMACY_SLOTS && owner_idx[owner] >= 0)
        p = (size_t)owner_idx[owner];
    else for (p = 0; p < s->player_count; ++p) if (s->players[p].id == owner) break;
    if (p == s->player_count || !s->players[p].fog) return;
    size_t offset = level_offsets ? level_offsets[level] : 0;
    if (!level_offsets) {
        for (size_t i = 0; i < (size_t)level; ++i)
            offset += (size_t)s->map.levels[i].width * s->map.levels[i].height;
    }
    const aow_map_level_t *l = &s->map.levels[level];
    int64_t x0 = (int64_t)x - radius, x1 = (int64_t)x + radius;
    int64_t y0 = (int64_t)y - radius, y1 = (int64_t)y + radius;
    if (x0 < 0) x0 = 0;
    if (x1 >= l->width) x1 = (int64_t)l->width - 1;
    if (y0 < 0) y0 = 0;
    if (y1 >= l->height) y1 = (int64_t)l->height - 1;
    if (x0 > x1 || y0 > y1) return;
    int64_t ax_h = vision_floor_div2((int64_t)x - 2 * (int64_t)y);
    int64_t ax_v = (int64_t)y + vision_ceil_div2((int64_t)x);
    int64_t r64 = (int64_t)radius;
    uint32_t *fog = s->players[p].fog;
    uint8_t *shroud = s->players[p].shroud.bits;
    /* The x bounds cover h + v. Clip each row by the h and v bounds. */
    for (int64_t ry = y0; ry <= y1; ++ry) {
        int64_t rx0 = x0, rx1 = x1;
        int64_t lo_h = 2 * (ax_h + ry - r64);
        int64_t hi_h = 2 * (ax_h + ry + r64) + 1;
        int64_t lo_v = 2 * (ax_v - ry - r64) - 1;
        int64_t hi_v = 2 * (ax_v - ry + r64);
        if (lo_h > rx0) rx0 = lo_h;
        if (lo_v > rx0) rx0 = lo_v;
        if (hi_h < rx1) rx1 = hi_h;
        if (hi_v < rx1) rx1 = hi_v;
        if (rx0 > rx1) continue;
        size_t row_off = offset + (size_t)(uint32_t)ry * l->width;
        for (int64_t rx = rx0; rx <= rx1; ++rx) {
            size_t cell = row_off + (size_t)(uint32_t)rx;
            ++fog[cell];
            shroud[cell >> 3] &= (uint8_t)~(1u << (cell & 7u));
        }
    }
}

static void reveal_allied(aow_sim_t *s, int32_t owner, int32_t x, int32_t y, int32_t level,
                          int32_t radius, const int32_t *owner_idx,
                          const uint32_t *ally_mask, const size_t *level_offsets)
{
    reveal(s, owner, x, y, level, radius, owner_idx, level_offsets);
    if (ally_mask && owner >= 0 && owner < AOW_MAP_DIPLOMACY_SLOTS && ally_mask[owner]) {
        uint32_t mask = ally_mask[owner];
        for (int32_t other = 0; other < AOW_MAP_DIPLOMACY_SLOTS; ++other)
            if (mask & (1u << (unsigned)other))
                reveal(s, other, x, y, level, radius, owner_idx, level_offsets);
    }
}

void aow_sim_update_vision(aow_sim_t *s)
{
    size_t i; bool darkness; int32_t owner_idx[AOW_MAP_DIPLOMACY_SLOTS];
    uint32_t ally_mask[AOW_MAP_DIPLOMACY_SLOTS] = {0};
    size_t level_offsets[AOW_MAP_MAX_LEVELS] = {0};
    if (!s) return;
    for (i = 1; i < s->map.level_count && i < AOW_MAP_MAX_LEVELS; ++i) {
        const aow_map_level_t *prev = &s->map.levels[i - 1];
        level_offsets[i] = level_offsets[i - 1] + (size_t)prev->width * prev->height;
    }
    for (i = 0; i < AOW_MAP_DIPLOMACY_SLOTS; ++i) owner_idx[i] = -1;
    for (i = 0; i < s->player_count; ++i) {
        int32_t id = s->players[i].id;
        if (id >= 0 && id < AOW_MAP_DIPLOMACY_SLOTS && owner_idx[id] < 0 && i <= INT32_MAX)
            owner_idx[id] = (int32_t)i;
    }
    for (i = 0; i < s->player_count; ++i) {
        const aow_sim_player_t *pa = &s->players[i];
        if (!pa->alive || pa->is_independent || pa->id < 0 || pa->id >= AOW_MAP_DIPLOMACY_SLOTS) continue;
        for (size_t j = 0; j < s->player_count; ++j) {
            if (j == i) continue;
            const aow_sim_player_t *pb = &s->players[j];
            if (!pb->alive || pb->is_independent || pb->id < 0 || pb->id >= AOW_MAP_DIPLOMACY_SLOTS) continue;
            if (pa->diplomacy[pb->id] == AOW_DIPLOMACY_ALLIANCE &&
                pb->diplomacy[pa->id] == AOW_DIPLOMACY_ALLIANCE)
                ally_mask[pa->id] |= (1u << (unsigned)pb->id);
        }
    }
    darkness = (s->ngplus.modifiers & AOW_NGPLUS_ETERNAL_NIGHT) != 0;
    for (i = 0; i < s->player_count; ++i) if (s->players[i].fog)
        memset(s->players[i].fog, 0, s->hex_count * sizeof(*s->players[i].fog));
    for (i = 0; i < s->unit_count; ++i) {
        const aow_sim_unit_t *u = &s->units[i];
        if (u->hp > 0) {
            int32_t v_lvl = u->vision > 4 ? (u->vision - 4) / 2 : 0;
            aow_vision_radius_t v = aow_unit_vision(v_lvl, u->level != 0, u->dark_vision, darkness, u->true_sight);
            reveal_allied(s, u->owner, u->x, u->y, u->level, v.main, owner_idx, ally_mask, level_offsets);
        }
    }
    for (i = 0; i < s->city_count; ++i) {
        const aow_sim_city_t *c = &s->cities[i];
        if (c->kind == AOW_STRUCTURE_CITY && !c->razed) {
            reveal_allied(s, c->owner, c->x, c->y, c->level, aow_city_vision(c->level != 0, darkness),
                          owner_idx, ally_mask, level_offsets);
            if (((c->named_enchantments | (uint32_t)c->enchantments) & AOW_CITY_CITY_SPY) && c->spy_owner >= 0)
                reveal_allied(s, c->spy_owner, c->x, c->y, c->level, 3, owner_idx, ally_mask, level_offsets);
        } else if (!c->razed && c->kind == AOW_STRUCTURE_OTHER && c->name && strstr(c->name, "Watchtower"))
            reveal_allied(s, c->owner, c->x, c->y, c->level, 5, owner_idx, ally_mask, level_offsets);
    }
}

/* Canonical encoding uses fixed-width little-endian integers and no padding. */
typedef struct { uint64_t fnv; aow_sha256_ctx_t *sha; } sim_feeder_t;
static void feed_bytes(sim_feeder_t *f, const void *p, size_t n)
{
    if (!n) return;
    if (f->sha) aow_sha256_update(f->sha, p, n);
    else f->fnv = aow_fnv1a64_update(f->fnv, p, n);
}
static void feed_u8(sim_feeder_t *f, uint8_t v) { feed_bytes(f, &v, 1); }
static void feed_u32(sim_feeder_t *f, uint32_t v)
{
    uint8_t b[4]; for (size_t i = 0; i < 4; ++i) b[i] = (uint8_t)(v >> (8u * i));
    feed_bytes(f, b, sizeof b);
}
static void feed_i32(sim_feeder_t *f, int32_t v) { feed_u32(f, (uint32_t)v); }
static void feed_u64(sim_feeder_t *f, uint64_t v)
{
    feed_u32(f, (uint32_t)v); feed_u32(f, (uint32_t)(v >> 32));
}
static void feed_str(sim_feeder_t *f, const char *s)
{
    feed_u8(f, s != NULL);
    if (s) feed_bytes(f, s, strlen(s) + 1);
}
static void feed_bitset(sim_feeder_t *f, const aow_sim_bitset_t *b)
{
    size_t n = b->bit_count / 8u;
    feed_u64(f, b->bit_count); feed_bytes(f, b->bits, n);
    if (b->bit_count % 8u) feed_u8(f, b->bits[n] & (uint8_t)((1u << (b->bit_count % 8u)) - 1u));
}
#define U8(x) feed_u8(f, (uint8_t)(x))
#define U32(x) feed_u32(f, (uint32_t)(x))
#define I32(x) feed_i32(f, (int32_t)(x))
#define U64(x) feed_u64(f, (uint64_t)(x))
#define STR(x) feed_str(f, (x))
#define BITS(x) feed_bitset(f, &(x))
static void feed_hero(sim_feeder_t *f, const aow_sim_hero_t *h)
{
    U32(h->unit_id); I32(h->xp); I32(h->level); I32(h->skill_points); I32(h->initial_offset);
    for (size_t i = 0; i < AOW_SIM_EQUIPMENT_SLOTS; ++i) I32(h->equipment[i]);
    for (size_t i = 0; i < AOW_SIM_BACKPACK_SLOTS; ++i) I32(h->backpack[i]);
    feed_bytes(f, h->spell_spheres, sizeof h->spell_spheres); U8(h->sphere_count); I32(h->casting_points);
}
static void feed_tactical_stack(sim_feeder_t *f, const aow_tactical_stack_t *s)
{
    U32(s->stack_id); U8(s->unit_count);
    for (size_t i = 0; i < s->unit_count; ++i) {
        U32(s->unit_ids[i]); I32(s->positions[i].x); I32(s->positions[i].y); I32(s->positions[i].level);
    }
}
static void feed_battle(sim_feeder_t *f, const aow_tactical_battle_t *b)
{
    U8(b->active); U8(b->has_map); U64(b->combat_id);
    if (b->has_map) U64(aow_map_compute_hash(&b->map));
    feed_bytes(f, b->terrain, sizeof b->terrain); I32(b->attacker_player); I32(b->defender_player);
    feed_bytes(f, b->obstacle, sizeof b->obstacle);
    for (size_t y = 0; y < AOW_SIM_TACTICAL_HEIGHT; ++y)
        for (size_t x = 0; x < AOW_SIM_TACTICAL_WIDTH; ++x) {
            uint16_t hp = (uint16_t)b->wall_hp_grid[y][x];
            U8(hp); U8(hp >> 8);
        }
    feed_bytes(f, b->wall_max_hp_grid, sizeof b->wall_max_hp_grid);
    feed_tactical_stack(f, &b->attacker); feed_tactical_stack(f, &b->defender);
    U8(b->attacker_reinforcement_count);
    for (size_t i = 0; i < b->attacker_reinforcement_count; ++i) feed_tactical_stack(f, &b->attacker_reinforcements[i]);
    U8(b->defender_reinforcement_count);
    for (size_t i = 0; i < b->defender_reinforcement_count; ++i) feed_tactical_stack(f, &b->defender_reinforcements[i]);
    U32(b->round); U32(b->active_side); U32(b->active_unit_index); I32(b->wall_type);
    I32(b->wall_hp); I32(b->wall_max_hp); U8(b->wall_breached); I32(b->result); U64(b->log_count);
    for (size_t i = 0; i < b->log_count; ++i) {
        const aow_combat_log_entry_t *e = &b->log[i];
        U32(e->round); U32(e->actor_id); U32(e->target_id); I32(e->value); U32(e->event);
    }
}
uint64_t aow_sim_combat_hash(const aow_tactical_battle_t *battle)
{
    sim_feeder_t f = {aow_fnv1a64_init(), NULL};
    if (battle) feed_battle(&f, battle);
    return f.fnv;
}
static void feed_sim(sim_feeder_t *f, const aow_sim_t *s)
{
    U32(s->turn); I32(s->active_player); U8(s->simultaneous_turns); U8(s->game_over);
    I32(s->winner_player); U64(s->sim_tick); U64(s->next_combat_id); U64(aow_rng_get_state(&s->rng));
    U8(s->bugfixes.fix_mapviewer_showscene_crash); U8(s->bugfixes.fix_ai_blocked_gate_freeze);
    U8(s->bugfixes.fix_simturn_combat_spell_desync); U8(s->bugfixes.vanilla_rules);
    U64(aow_map_compute_hash(&s->map)); U64(s->hex_count); U64(s->player_count);
    for (size_t j = 0; j < s->hex_count; ++j) U8(s->hex_overlays ? s->hex_overlays[j] : 0);
    for (size_t j = 0; j < s->hex_count; ++j) I32(s->hex_overlay_owner ? s->hex_overlay_owner[j] : -1);
    for (size_t j = 0; j < s->hex_count; ++j) I32(s->hex_overlay_spell ? s->hex_overlay_spell[j] : -1);
    for (size_t i = 0; i < s->player_count; ++i) {
        const aow_sim_player_t *p = &s->players[i];
        I32(p->id); I32(p->race_id); STR(p->name); I32(p->alignment);
        U8(p->is_ai); U8(p->is_independent); U8(p->alive); U8(p->defeated); U8(p->turn_ended);
        U8(p->ai_difficulty); U8(p->research_percent); I32(p->gold); I32(p->base_gold_income); I32(p->mana);
        I32(p->power_income); I32(p->gold_income); I32(p->mana_income);
        I32(p->researching_spell_id); I32(p->research_remaining); I32(p->research_pool);
        BITS(p->unlocked_spells); BITS(p->active_global_spells); I32(p->casting_points); I32(p->casting_limit); U64(p->enchantments);
        for (size_t j = 0; j < AOW_MAP_DIPLOMACY_SLOTS; ++j) I32(p->diplomacy[j]);
        for (size_t j = 0; j < AOW_MAP_DIPLOMACY_SLOTS; ++j) U32(p->truce_until_turn[j]);
        U32(p->leader_unit_id); U8(p->leader_alive); BITS(p->shroud);
        for (size_t j = 0; j < s->hex_count; ++j) U32(p->fog[j]);
    }
    U64(s->city_count);
    for (size_t i = 0; i < s->city_count; ++i) {
        const aow_sim_city_t *c = &s->cities[i];
        U64(c->structure_index); I32(c->kind); STR(c->name); I32(c->x); I32(c->y); I32(c->level);
        I32(c->owner); I32(c->race_id); I32(c->city_size); I32(c->population); I32(c->crops);
        I32(c->gold_bonus); I32(c->mana_bonus); I32(c->walls); I32(c->wall_hp); I32(c->action);
        I32(c->production_unit_id); I32(c->production_cost_remaining); I32(c->production_turns);
        U64(c->production_queue_count);
        for (size_t j = 0; j < c->production_queue_count; ++j) I32(c->production_queue[j]);
        I32(c->migration_target_race); I32(c->migration_turns); I32(c->civil_status); I32(c->morale);
        U8(c->anarchy); U8(c->razed); U8(c->explored); U64(c->enchantments); U32(c->named_enchantments); BITS(c->active_spells); U8(c->has_link);
        I32(c->dst_x); I32(c->dst_y); I32(c->dst_level); I32(c->spy_owner);
        U64(c->wall_cell_count);
        for (size_t j = 0; j < c->wall_cell_count; ++j) {
            const aow_city_wall_cell_t *cell = &c->wall_cells[j];
            U8(cell->x); U8(cell->y); U8(cell->flags); U8(cell->max_hp); I32(cell->hp);
        }
    }
    U64(s->unit_count);
    for (size_t i = 0; i < s->unit_count; ++i) {
        const aow_sim_unit_t *u = &s->units[i];
        U32(u->id); U32(u->stack_id); I32(u->def_index); I32(u->resource_id); I32(u->owner);
        I32(u->x); I32(u->y); I32(u->level); I32(u->facing); I32(u->hp); I32(u->max_hp);
        I32(u->mp); I32(u->max_mp); I32(u->xp); I32(u->morale); I32(u->hero_index); I32(u->rank);
        I32(u->stats.hp); I32(u->stats.mp); I32(u->stats.attack); I32(u->stats.defense);
        I32(u->stats.damage); I32(u->stats.resistance); BITS(u->abilities);
        U32(u->damage_types); U32(u->protections); U32(u->immunities); U32(u->weaknesses);
        U64(u->enchantments); U8(u->movement); U8(u->transport_capacity); U8(u->spellcasting_level); I32(u->vision);
        U8(u->dark_vision); U8(u->true_sight); U8(u->guarding); U8(u->waiting);
        U8(u->acted); U8(u->moved); U8(u->is_leader); U8(u->is_summoned); I32(u->summon_upkeep); I32(u->map_unit_index);
        U32(u->tactical_status); feed_bytes(f, u->tactical_status_turns, sizeof u->tactical_status_turns);
        U8(u->aoo_used);
    }
    U64(s->stack_count);
    for (size_t i = 0; i < s->stack_count; ++i) {
        const aow_sim_stack_t *st = &s->stacks[i];
        U32(st->id); U32(st->transporter_id); I32(st->owner); I32(st->x); I32(st->y); I32(st->level);
        U8(st->unit_count); for (size_t j = 0; j < st->unit_count; ++j) U32(st->unit_indices[j]);
        U8(st->movement_modifiers.enchanted_roads); U8(st->movement_modifiers.air_mastery);
        U8(st->movement_modifiers.enemy_air_mastery); U8(st->movement_modifiers.wind_walking);
        U8(st->movement_modifiers.pathfinding); U8(st->movement_modifiers.slow);
    }
    U64(s->hero_count); for (size_t i = 0; i < s->hero_count; ++i) feed_hero(f, &s->heroes[i]);
    feed_battle(f, &s->battle);
    U8(s->ngplus.has_leader); feed_hero(f, &s->ngplus.leader); U64(s->ngplus.veteran_count);
    for (size_t i = 0; i < s->ngplus.veteran_count; ++i) feed_hero(f, &s->ngplus.veterans[i]);
    BITS(s->ngplus.unlocked_spells); U64(s->ngplus.artifact_count);
    for (size_t i = 0; i < s->ngplus.artifact_count; ++i) I32(s->ngplus.legendary_artifacts[i]);
    U32(s->ngplus.realm_tier); U32(s->ngplus.modifiers);
    U8(s->campaign.active); STR(s->campaign.filename); I32(s->campaign.transfer_points);
    I32(s->campaign.transfer_points_spent); U64(s->campaign.selected_hero_count);
    for (size_t i = 0; i < s->campaign.selected_hero_count; ++i) U32(s->campaign.selected_heroes[i]);
    U64(s->campaign.selected_item_count);
    for (size_t i = 0; i < s->campaign.selected_item_count; ++i) I32(s->campaign.selected_items[i]);
    I32(s->campaign.campaign.current_node_id);
    U32(s->diplo_offer_count); U32(s->next_offer_id);
    for (size_t i = 0; i < s->diplo_offer_count; ++i) {
        const aow_diplo_offer_t *offer = &s->diplo_offers[i];
        U32(offer->id); U32(offer->turn_sent); I32(offer->from_player); I32(offer->to_player);
        I32(offer->amount); I32(offer->kind); U8(offer->pending);
    }
    BITS(s->event_fired);
    U8(s->story_count);
    for (size_t i = 0; i < s->story_count && i < AOW_SIM_STORY_QUEUE_MAX; ++i) {
        const aow_sim_story_popup_t *sp =
            &s->story_queue[(s->story_head + i) % AOW_SIM_STORY_QUEUE_MAX];
        U8(sp->event_type); I32(sp->player);
        I32(sp->pos.x); I32(sp->pos.y); I32(sp->pos.level);
        feed_bytes(f, sp->title, strlen(sp->title) + 1);
        feed_bytes(f, sp->body, strlen(sp->body) + 1);
    }
    feed_bytes(f, s->pending_event_song, strlen(s->pending_event_song) + 1);
    feed_bytes(f, s->pending_event_sample, strlen(s->pending_event_sample) + 1);
}
uint64_t aow_sim_hash_fnv64(const aow_sim_t *sim)
{
    sim_feeder_t f = {aow_fnv1a64_init(), NULL};
    if (sim) feed_sim(&f, sim);
    return f.fnv;
}
void aow_sim_hash_sha256(const aow_sim_t *sim, uint8_t out[32])
{
    aow_sha256_ctx_t ctx; aow_sha256_digest_t digest;
    sim_feeder_t f = {0, &ctx};
    if (!out) return;
    aow_sha256_init(&ctx); if (sim) feed_sim(&f, sim);
    aow_sha256_final(&ctx, &digest); memcpy(out, digest.bytes, sizeof digest.bytes);
}
#undef U8
#undef U32
#undef I32
#undef U64
#undef STR
#undef BITS

bool aow_sim_export_save(const aow_sim_t *sim, aow_save_t *save)
{
    aow_save_t t = {0};
    size_t i, j;
    if (!sim || !save || !sim_map_clone(&t.map, &sim->map)) return false;
    t.format_version = 3; t.is_cleanroom_ext = true;
    for (i = 0; i < sim->player_count; ++i) {
        const aow_sim_player_t *p = &sim->players[i];
        for (j = 0; j < t.map.player_count; ++j) if (t.map.players[j].player_id == p->id) {
            aow_map_player_t *m = &t.map.players[j];
            m->gold = p->gold; m->base_gold_income = p->base_gold_income;
            m->mana = p->mana; m->research_percent = p->research_percent;
            m->casting_limit = p->casting_limit;
            m->research_points = p->research_pool;
            m->researching_spell_id = p->researching_spell_id; m->status = p->alive ? 0 : 2;
            memcpy(m->diplomacy, p->diplomacy, sizeof m->diplomacy);
            break;
        }
    }
    for (i = 0; i < sim->city_count; ++i) {
        const aow_sim_city_t *c = &sim->cities[i];
        if (c->structure_index < t.map.structure_count) {
            aow_map_structure_t *m = &t.map.structures[c->structure_index];
            m->owner_player = (uint8_t)c->owner; m->city_size = (uint8_t)c->city_size;
            m->population = c->population; m->walls = c->walls;
            m->production_item_id = c->production_unit_id;
        }
    }
    for (i = 0; i < sim->unit_count; ++i) {
        const aow_sim_unit_t *u = &sim->units[i];
        if (u->map_unit_index >= 0 && (size_t)u->map_unit_index < t.map.unit_count) {
            aow_map_unit_t *m = &t.map.units[u->map_unit_index];
            m->x = (uint8_t)u->x; m->y = (uint8_t)u->y; m->level = (uint8_t)u->level;
            m->hp = u->hp; m->mp = u->mp; m->xp = u->xp; m->owner_player = (uint8_t)u->owner;
            m->spellcasting_level = u->spellcasting_level;
        }
    }
    t.turn_number = sim->turn; t.active_player = (uint8_t)sim->active_player;
    t.rng_state = aow_rng_get_state(&sim->rng); t.sim_tick = sim->sim_tick;
    if (sim->campaign.active) {
        t.has_campaign_state = true;
        if (!copy_string(&t.campaign_filename, sim->campaign.filename)) {
            aow_save_free(&t); return false;
        }
        t.campaign_node_id = sim->campaign.campaign.current_node_id;
        t.campaign_transfer_points = sim->campaign.transfer_points;
        t.campaign_difficulty = sim->campaign.campaign.difficulty;
    }
    t.map.canonical_hash = aow_map_compute_hash(&t.map);
    aow_sim_t export_sim = *sim;
    export_sim.autosave_dir = NULL;
    export_sim.autosave_slot = 0;
    if (!aow_sim_snapshot_export(&export_sim, &t.sim_snapshot, &t.sim_snapshot_size) ||
        t.sim_snapshot_size > AOW_SAVE_MAX_SIM_SNAPSHOT_BYTES) {
        aow_save_free(&t);
        return false;
    }
    t.state_hash = aow_save_compute_hash(&t);
    aow_save_free(save); *save = t; return true;
}

bool aow_sim_import_save(aow_sim_t *sim, const aow_save_t *save,
                         const aow_ruleset_t *rules, bool vanilla_rules)
{
    aow_sim_t t = {0};
    size_t i;
    if (!sim || !save) return false;
    if (save->sim_snapshot && save->sim_snapshot_size > 0) {
        char *keep_dir = sim->autosave_dir;
        uint8_t keep_slot = sim->autosave_slot;
        if (!aow_sim_snapshot_import(&t, save->sim_snapshot, save->sim_snapshot_size, rules)) return false;
        if (t.bugfixes.vanilla_rules != vanilla_rules) t.bugfixes = aow_bugfix_flags_defaults(vanilla_rules);
        aow_free(t.autosave_dir);
        t.autosave_dir = keep_dir;
        t.autosave_slot = keep_slot;
        sim->autosave_dir = NULL;
        aow_sim_free(sim);
        *sim = t;
        return true;
    }
    if (!aow_sim_init_from_map(&t, &save->map, rules,
                               save->rng_state, vanilla_rules)) return false;
    if (save->is_cleanroom_ext && save->format_version < 3)
        for (i = 0; i < save->map.player_count; ++i)
            if (save->map.players[i].status == 1) t.players[i].alive = false;
    t.turn = save->turn_number; t.active_player = save->active_player;
    ensure_active_player(&t);
    aow_rng_set_state(&t.rng, save->rng_state); t.sim_tick = save->sim_tick;
    if (save->has_campaign_state) {
        t.campaign.active = true;
        if (!copy_string(&t.campaign.filename, save->campaign_filename)) {
            aow_sim_free(&t); return false;
        }
        t.campaign.campaign.current_node_id = save->campaign_node_id;
        t.campaign.transfer_points = save->campaign_transfer_points;
        t.campaign.campaign.difficulty = save->campaign_difficulty;
    }
    aow_sim_free(sim); *sim = t; return true;
}

bool aow_sim_trigger_autosave(aow_sim_t *sim)
{
    aow_save_t save = {0};
    bool result;
    if (!sim) return false;
    if (!sim->autosave_dir || !*sim->autosave_dir) return true;
    if (!aow_mkdir_p(sim->autosave_dir) || !aow_sim_export_save(sim, &save)) return false;
    result = aow_save_write_rolling_autosave(&save, sim->autosave_dir, NULL, 0);
    sim->autosave_slot = (uint8_t)((sim->autosave_slot % AOW_SAVE_AUTOSAVE_SLOTS) + 1);
    aow_save_free(&save); return result;
}

/* One field order for both directions. The write path only reads its shallow
 * view of the simulation. The read path owns every allocation immediately. */
typedef struct {
    aow_writer_t *w;
    aow_reader_t *r;
    uint32_t version;
} snapshot_io_t;

#define REQUIRE(expr) do { if (!(expr)) return false; } while (0)
#define FIELD(type, x) do { \
    if (io->w) REQUIRE(aow_writer_write_##type(io->w, (x))); \
    else REQUIRE(aow_reader_read_##type(io->r, &(x))); \
} while (0)
#define U8(x) FIELD(u8, x)
#define U32(x) FIELD(u32, x)
#define I32(x) FIELD(i32, x)
#define U64(x) FIELD(u64, x)
#define BOOL(x) do { \
    uint8_t flag = (x); U8(flag); REQUIRE(flag <= 1); \
    if (io->r) (x) = flag != 0; \
} while (0)
#define ENUM(x) do { \
    int32_t code = (int32_t)(x); I32(code); \
    if (io->r) (x) = code; \
} while (0)
#define SIZE(x) do { \
    uint64_t length = (x); U64(length); REQUIRE(length <= SIZE_MAX); \
    if (io->r) (x) = (size_t)length; \
} while (0)
#define STRING(x) do { \
    bool present = (x) != NULL; BOOL(present); \
    if (present && io->w) REQUIRE(aow_writer_write_cstr(io->w, (x))); \
    else if (present) { \
        const char *str; \
        REQUIRE(aow_reader_read_cstr(io->r, &str) && copy_string(&(x), str)); \
    } \
} while (0)
#define BYTES(p, n) do { \
    size_t bytes = (n); \
    if (bytes) REQUIRE((io->w ? aow_writer_write_bytes(io->w, p, bytes) \
                                             : aow_reader_read_bytes(io->r, p, bytes))); \
} while (0)
/* Bound allocations by the minimum encoded record size. Publish counts
 * only after allocation so the normal destructors can unwind short reads. */
#define ALLOC(p, n, minimum) do { \
    size_t amount = (n); \
    REQUIRE(amount <= SIZE_MAX / sizeof *(p)); \
    if (amount && io->r) { \
        REQUIRE(amount <= aow_reader_remaining(io->r) / (minimum)); \
        (p) = aow_calloc(amount, sizeof *(p)); \
    } \
    REQUIRE(!amount || (p) != NULL); \
} while (0)
#define ARRAY(p, count, minimum) do { \
    size_t records = (count); SIZE(records); ALLOC(p, records, minimum); \
    if (io->r) (count) = records; \
} while (0)
#define EACH(i, n) for (size_t i = 0; i < (n); ++i)

static bool snapshot_bits(snapshot_io_t *io, aow_sim_bitset_t *b)
{
    SIZE(b->bit_count);
    size_t n = b->bit_count / 8 + (b->bit_count % 8 != 0);
    ALLOC(b->bits, n, 1);
    BYTES(b->bits, n);
    return true;
}

static bool snapshot_map(snapshot_io_t *io, aow_map_t *m)
{
    STRING(m->title); STRING(m->description); STRING(m->notes);
    STRING(m->author); STRING(m->hss_ref);
    U32(m->version); U32(m->map_class_id); BOOL(m->is_tactical); BOOL(m->is_editor_save);
    U8(m->map_width); U8(m->map_height); U8(m->level_count); U8(m->viewed_layer);
    REQUIRE(m->level_count <= AOW_MAP_MAX_LEVELS);
    I32(m->camera_x); I32(m->camera_y); I32(m->camera_z); U8(m->active_player);
    U32(m->day_turn); U32(m->rng_seed); ENUM(m->victory_condition);
    I32(m->victory_value); I32(m->victory_gold); I32(m->victory_mana);
    U8(m->independent_ai_mode); U8(m->game_type); U8(m->play_mode);
    U8(m->tactical_combat_mode); U8(m->turn_order_mode);
    I32(m->transfer_points); I32(m->transfer_gold_limit); I32(m->transfer_mana_limit);
    I32(m->max_hero_level); U64(m->canonical_hash);
    EACH(i, m->level_count) {
        aow_map_level_t *l = &m->levels[i];
        U8(l->layer_index); U32(l->class_id); U8(l->width); U8(l->height); BOOL(l->is_dark);
        size_t n = (size_t)l->width * l->height;
        ALLOC(l->hexes, n, 39);
        EACH(j, n) {
            aow_map_hex_t *h = &l->hexes[j];
            I32(h->terrain_id); U32(h->terrain_class_id); I32(h->overlay_id);
            U32(h->overlay_class_id); I32(h->road_id); U8(h->road_mask); U8(h->river_mask);
            FIELD(i8, h->elevation); FIELD(u16, h->flags); I32(h->owner_id);
            I32(h->structure_index); FIELD(u16, h->visibility_mask); U32(h->stack_count);
        }
    }
    ARRAY(m->players, m->player_count, 32);
    EACH(i, m->player_count) {
        aow_map_player_t *p = &m->players[i];
        U8(p->player_id); STRING(p->name); U8(p->race_id); U8(p->player_type);
        U8(p->status); U8(p->alignment); U32(p->team_flags); I32(p->gold); I32(p->mana);
        I32(p->research_points); I32(p->researching_spell_id); I32(p->casting_limit);
        BOOL(p->is_ai); U8(p->ai_difficulty); BOOL(p->is_independent);
        I32(p->leader_unit_idx); U8(p->camera_x); U8(p->camera_y); U8(p->camera_level);
        EACH(j, AOW_MAP_DIPLOMACY_SLOTS) ENUM(p->diplomacy[j]);
    }
    ARRAY(m->structures, m->structure_count, 48);
    EACH(i, m->structure_count) {
        aow_map_structure_t *c = &m->structures[i];
        U32(c->class_id); ENUM(c->kind); I32(c->resource_id); I32(c->structure_id);
        STRING(c->name); U8(c->x); U8(c->y); U8(c->level); U8(c->anchor_x); U8(c->anchor_y);
        U8(c->owner_player); U8(c->race_id); U8(c->city_size); I32(c->population);
        I32(c->gold_bonus); I32(c->mana_bonus); ENUM(c->walls); U8(c->state_flags);
        U8(c->defenders_mode); I32(c->production_item_id); U8(c->production_status);
        U32(c->upgrades); BOOL(c->has_link); U8(c->dst_x); U8(c->dst_y); U8(c->dst_level);
        U8(c->cave_entrance_type);
    }
    ARRAY(m->units, m->unit_count, 80);
    EACH(i, m->unit_count) {
        aow_map_unit_t *u = &m->units[i];
        U32(u->class_id); I32(u->resource_id); I32(u->unique_id);
        STRING(u->name); STRING(u->nickname); U8(u->x); U8(u->y); U8(u->level);
        U8(u->facing); U8(u->owner_player); U8(u->race_id); BOOL(u->is_hero); BOOL(u->is_leader);
        I32(u->hp); I32(u->mp); I32(u->xp); I32(u->level_num); I32(u->morale);
        I32(u->attack_bonus); I32(u->defense_bonus); I32(u->damage_bonus);
        I32(u->hp_bonus); I32(u->mp_bonus); I32(u->resistance_bonus);
        I32(u->face_index); I32(u->library_hero_id);
        BYTES(u->spell_spheres, sizeof u->spell_spheres); U8(u->sphere_count);
        U32(u->ability_count); U32(u->item_count); U32(u->stack_id);
        U8(u->dst_x); U8(u->dst_y); U8(u->dst_level);
    }
    ARRAY(m->events, m->event_count, 19);
    EACH(i, m->event_count) {
        aow_map_event_t *e = &m->events[i];
        I32(e->event_id); U32(e->class_id); ENUM(e->type); U8(e->trigger_mode);
        U8(e->x); U8(e->y); U8(e->level); U8(e->target_player);
        STRING(e->title); STRING(e->payload);
    }
    return true;
}

static bool write_map(aow_writer_t *w, aow_map_t *m)
{
    return snapshot_map(&(snapshot_io_t){.w = w}, m);
}

static bool read_map(aow_reader_t *r, aow_map_t *m)
{
    return snapshot_map(&(snapshot_io_t){.r = r}, m);
}

static bool snapshot_hero(snapshot_io_t *io, aow_sim_hero_t *h)
{
    U32(h->unit_id); I32(h->xp); I32(h->level); I32(h->skill_points); I32(h->initial_offset);
    EACH(i, AOW_SIM_EQUIPMENT_SLOTS) I32(h->equipment[i]);
    EACH(i, AOW_SIM_BACKPACK_SLOTS) I32(h->backpack[i]);
    BYTES(h->spell_spheres, sizeof h->spell_spheres); U8(h->sphere_count); I32(h->casting_points);
    return true;
}

static bool snapshot_world(snapshot_io_t *io, aow_sim_t *s)
{
    ARRAY(s->players, s->player_count, 80);
    EACH(i, s->player_count) {
        aow_sim_player_t *p = &s->players[i];
        I32(p->id); I32(p->race_id); STRING(p->name); ENUM(p->alignment);
        BOOL(p->is_ai); BOOL(p->is_independent); BOOL(p->alive); BOOL(p->defeated);
        BOOL(p->turn_ended); U8(p->ai_difficulty); U8(p->research_percent);
        I32(p->gold);
        if (io->version >= 7) I32(p->base_gold_income);
        else if (io->r) p->base_gold_income = 0;
        I32(p->mana); I32(p->power_income); I32(p->gold_income); I32(p->mana_income);
        I32(p->researching_spell_id); I32(p->research_remaining); I32(p->research_pool);
        REQUIRE(snapshot_bits(io, &p->unlocked_spells));
        if (io->version >= 4) REQUIRE(snapshot_bits(io, &p->active_global_spells));
        else if (io->r) REQUIRE(bit_init(&p->active_global_spells, p->unlocked_spells.bit_count ? p->unlocked_spells.bit_count : 64));
        I32(p->casting_points); I32(p->casting_limit); U64(p->enchantments);
        EACH(j, AOW_MAP_DIPLOMACY_SLOTS) ENUM(p->diplomacy[j]);
        if (io->version >= 4) EACH(j, AOW_MAP_DIPLOMACY_SLOTS) U32(p->truce_until_turn[j]);
        U32(p->leader_unit_id); BOOL(p->leader_alive);
        REQUIRE(snapshot_bits(io, &p->shroud));
        ALLOC(p->fog, s->hex_count, 4);
        EACH(j, s->hex_count) U32(p->fog[j]);
    }
    ARRAY(s->cities, s->city_count, 96);
    EACH(i, s->city_count) {
        aow_sim_city_t *c = &s->cities[i];
        SIZE(c->structure_index); ENUM(c->kind); STRING(c->name);
        I32(c->x); I32(c->y); I32(c->level); I32(c->owner); I32(c->race_id);
        I32(c->city_size); I32(c->population); I32(c->crops); I32(c->gold_bonus);
        I32(c->mana_bonus); ENUM(c->walls); I32(c->wall_hp); ENUM(c->action);
        I32(c->production_unit_id); I32(c->production_cost_remaining); I32(c->production_turns);
        ARRAY(c->production_queue, c->production_queue_count, 4);
        EACH(j, c->production_queue_count) I32(c->production_queue[j]);
        I32(c->migration_target_race); I32(c->migration_turns); ENUM(c->civil_status);
        I32(c->morale); BOOL(c->anarchy); BOOL(c->razed); BOOL(c->explored);
        U64(c->enchantments);
        if (io->version >= 4) { U32(c->named_enchantments); REQUIRE(snapshot_bits(io, &c->active_spells)); }
        else if (io->r) REQUIRE(bit_init(&c->active_spells, 64));
        BOOL(c->has_link); I32(c->dst_x); I32(c->dst_y); I32(c->dst_level);
        if (io->version >= 6) I32(c->spy_owner);
        else if (io->r) c->spy_owner = -1;
        if (io->version >= 4) {
        uint8_t seen[AOW_SIM_TACTICAL_WIDTH * AOW_SIM_TACTICAL_HEIGHT] = {0};
        REQUIRE(c->wall_cell_count <= AOW_SIM_TACTICAL_WIDTH * AOW_SIM_TACTICAL_HEIGHT * 2);
        uint32_t count = (uint32_t)c->wall_cell_count;
        U32(count);
        REQUIRE(count <= AOW_SIM_TACTICAL_WIDTH * AOW_SIM_TACTICAL_HEIGHT * 2);
        ALLOC(c->wall_cells, count, 6);
        if (io->r) { c->wall_cell_count = count; c->wall_cell_cap = count; }
        EACH(j, c->wall_cell_count) {
            aow_city_wall_cell_t *cell = &c->wall_cells[j];
            U8(cell->x); U8(cell->y); U8(cell->flags); U8(cell->max_hp); FIELD(i16, cell->hp);
            if (!io->w) {
                REQUIRE(cell->x < AOW_SIM_TACTICAL_WIDTH && cell->y < AOW_SIM_TACTICAL_HEIGHT);
                uint8_t flag = cell->flags & WALL_FLAGS;
                REQUIRE(flag == AOW_TC_OBS_WALL || flag == AOW_TC_OBS_GATE);
                size_t index = (size_t)cell->y * AOW_SIM_TACTICAL_WIDTH + cell->x;
                REQUIRE(!(seen[index] & flag));
                seen[index] |= flag;
            }
        }
        }
    }
    ARRAY(s->units, s->unit_count, 112);
    EACH(i, s->unit_count) {
        aow_sim_unit_t *u = &s->units[i];
        U32(u->id); U32(u->stack_id); I32(u->def_index); I32(u->resource_id);
        I32(u->owner); I32(u->x); I32(u->y); I32(u->level); I32(u->facing);
        I32(u->hp); I32(u->max_hp); I32(u->mp); I32(u->max_mp); I32(u->xp);
        I32(u->morale); I32(u->hero_index); ENUM(u->rank);
        I32(u->stats.hp); I32(u->stats.mp); I32(u->stats.attack); I32(u->stats.defense);
        I32(u->stats.damage); I32(u->stats.resistance); REQUIRE(snapshot_bits(io, &u->abilities));
        U32(u->damage_types); U32(u->protections); U32(u->immunities); U32(u->weaknesses);
        U64(u->enchantments); U8(u->movement); U8(u->transport_capacity);
        if (io->version >= 7) U8(u->spellcasting_level);
        else if (io->r) u->spellcasting_level = 0;
        I32(u->vision);
        BOOL(u->dark_vision); BOOL(u->true_sight); BOOL(u->guarding); BOOL(u->waiting);
        BOOL(u->acted); BOOL(u->moved); BOOL(u->is_leader);
        if (io->version >= 8) { BOOL(u->is_summoned); I32(u->summon_upkeep); }
        else if (io->r) { u->is_summoned = false; u->summon_upkeep = 0; }
        I32(u->map_unit_index);
        if (io->version >= 4) {
            U32(u->tactical_status); BYTES(u->tactical_status_turns, sizeof u->tactical_status_turns);
            BOOL(u->aoo_used);
        }
    }
    ARRAY(s->stacks, s->stack_count, 56);
    EACH(i, s->stack_count) {
        aow_sim_stack_t *st = &s->stacks[i];
        aow_movement_modifiers_t *mods = &st->movement_modifiers;
        U32(st->id); U32(st->transporter_id); I32(st->owner);
        I32(st->x); I32(st->y); I32(st->level); U8(st->unit_count);
        REQUIRE(st->unit_count <= AOW_SIM_STACK_MAX);
        EACH(j, AOW_SIM_STACK_MAX) U32(st->unit_indices[j]);
        BOOL(mods->enchanted_roads); BOOL(mods->air_mastery); BOOL(mods->enemy_air_mastery);
        BOOL(mods->wind_walking); BOOL(mods->pathfinding); BOOL(mods->slow);
    }
    ARRAY(s->heroes, s->hero_count, 80);
    EACH(i, s->hero_count) REQUIRE(snapshot_hero(io, &s->heroes[i]));
    return true;
}

static bool snapshot_side(snapshot_io_t *io, aow_tactical_stack_t *st)
{
    U32(st->stack_id); U8(st->unit_count); REQUIRE(st->unit_count <= AOW_SIM_STACK_MAX);
    EACH(i, AOW_SIM_STACK_MAX) {
        U32(st->unit_ids[i]); I32(st->positions[i].x);
        I32(st->positions[i].y); I32(st->positions[i].level);
    }
    return true;
}

static bool snapshot_battle(snapshot_io_t *io, aow_tactical_battle_t *b)
{
    BOOL(b->active); BOOL(b->has_map); U64(b->combat_id);
    if (b->has_map) REQUIRE(io->w ? write_map(io->w, &b->map) : read_map(io->r, &b->map));
    BYTES(b->terrain, sizeof b->terrain);
    if (io->version >= 4) {
        BYTES(b->obstacle, sizeof b->obstacle);
        EACH(y, AOW_SIM_TACTICAL_HEIGHT)
            EACH(x, AOW_SIM_TACTICAL_WIDTH) FIELD(i16, b->wall_hp_grid[y][x]);
        BYTES(b->wall_max_hp_grid, sizeof b->wall_max_hp_grid);
    }
    I32(b->attacker_player); I32(b->defender_player);
    REQUIRE(snapshot_side(io, &b->attacker) && snapshot_side(io, &b->defender));
    U8(b->attacker_reinforcement_count); U8(b->defender_reinforcement_count);
    REQUIRE(b->attacker_reinforcement_count <= AOW_SIM_REINFORCEMENTS_MAX &&
            b->defender_reinforcement_count <= AOW_SIM_REINFORCEMENTS_MAX);
    EACH(i, AOW_SIM_REINFORCEMENTS_MAX) {
        REQUIRE(snapshot_side(io, &b->attacker_reinforcements[i]));
        REQUIRE(snapshot_side(io, &b->defender_reinforcements[i]));
    }
    U32(b->round); U32(b->active_side); U32(b->active_unit_index);
    ENUM(b->wall_type); I32(b->wall_hp);
    I32(b->wall_max_hp); BOOL(b->wall_breached);
    ENUM(b->result); SIZE(b->log_count); REQUIRE(b->log_count <= AOW_SIM_COMBAT_LOG_MAX);
    EACH(i, AOW_SIM_COMBAT_LOG_MAX) {
        aow_combat_log_entry_t *e = &b->log[i];
        U32(e->round); U32(e->actor_id); U32(e->target_id); I32(e->value); U32(e->event);
    }
    U64(b->state_hash);
    return true;
}

static bool snapshot_campaign(snapshot_io_t *io, aow_campaign_session_t *session)
{
    aow_campaign_t *c = &session->campaign;
    BOOL(session->active); STRING(session->filename);
    I32(session->transfer_points); I32(session->transfer_points_spent);
    ARRAY(session->selected_heroes, session->selected_hero_count, 4);
    EACH(i, session->selected_hero_count) U32(session->selected_heroes[i]);
    ARRAY(session->selected_items, session->selected_item_count, 4);
    EACH(i, session->selected_item_count) I32(session->selected_items[i]);

    STRING(c->title); STRING(c->description); I32(c->faction_index);
    I32(c->starting_node_id); I32(c->current_node_id); ENUM(c->difficulty);
    U8(c->mode_flag); BOOL(c->is_finished);
    I32(c->transfer_points); I32(c->transfer_gold); I32(c->transfer_mana);
    ARRAY(c->visited_node_ids, c->visited_count, 4);
    EACH(i, c->visited_count) I32(c->visited_node_ids[i]);
    ARRAY(c->scenario_outcomes, c->outcome_count, 1);
    BYTES(c->scenario_outcomes, c->outcome_count);
    BOOL(c->has_embedded_save);
    ARRAY(c->embedded_save_data, c->embedded_save_size, 1);
    BYTES(c->embedded_save_data, c->embedded_save_size);
    SIZE(c->node_count); REQUIRE(c->node_count <= AOW_CAM_MAX_NODES);
    EACH(i, c->node_count) {
        aow_campaign_node_t *node = &c->nodes[i];
        I32(node->node_id); STRING(node->scenario_filename); STRING(node->music_filename);
        STRING(node->editor_id); STRING(node->title); STRING(node->rival_status);
        I32(node->map_x); I32(node->map_y); U8(node->act_stage);
        SIZE(node->branch_count); REQUIRE(node->branch_count <= AOW_CAM_MAX_BRANCHES);
        EACH(j, AOW_CAM_MAX_BRANCHES) I32(node->branch_targets[j]);
        I32(node->next_on_victory); I32(node->next_on_defeat); BOOL(node->has_scenario);
        BOOL(node->is_victory_ending); BOOL(node->is_defeat_ending);
    }
    return true;
}


static bool snapshot_state(snapshot_io_t *io, aow_sim_t *s)
{
    uint64_t rng = aow_rng_get_state(&s->rng);
    aow_ngplus_carryover_t *ng = &s->ngplus;
    U32(s->turn); I32(s->active_player); BOOL(s->simultaneous_turns); BOOL(s->game_over);
    I32(s->winner_player); U64(s->sim_tick); U64(s->next_combat_id); U64(rng);
    if (io->r) aow_rng_set_state(&s->rng, rng);
    BOOL(s->bugfixes.fix_mapviewer_showscene_crash);
    BOOL(s->bugfixes.fix_ai_blocked_gate_freeze);
    BOOL(s->bugfixes.fix_simturn_combat_spell_desync); BOOL(s->bugfixes.vanilla_rules);
    SIZE(s->hex_count); STRING(s->autosave_dir); U8(s->autosave_slot);
    if (io->version >= 4) {
    ALLOC(s->hex_overlays, s->hex_count, 1);
    BYTES(s->hex_overlays, s->hex_count);
    ALLOC(s->hex_overlay_owner, s->hex_count, 4);
    EACH(j, s->hex_count) I32(s->hex_overlay_owner[j]);
    ALLOC(s->hex_overlay_spell, s->hex_count, 4);
    EACH(j, s->hex_count) I32(s->hex_overlay_spell[j]);
    if (io->r) EACH(j, s->hex_count) REQUIRE(s->hex_overlays[j] <= AOW_HEX_OV_POISON);
    } else if (io->r && s->hex_count) {
        s->hex_overlays = aow_calloc(s->hex_count, 1);
        s->hex_overlay_owner = aow_calloc(s->hex_count, sizeof *s->hex_overlay_owner);
        s->hex_overlay_spell = aow_calloc(s->hex_count, sizeof *s->hex_overlay_spell);
        REQUIRE(s->hex_overlays && s->hex_overlay_owner && s->hex_overlay_spell);
        EACH(j, s->hex_count) { s->hex_overlay_owner[j] = -1; s->hex_overlay_spell[j] = -1; }
    }
    REQUIRE(io->w ? write_map(io->w, &s->map) : read_map(io->r, &s->map));
    REQUIRE(snapshot_world(io, s) && snapshot_battle(io, &s->battle));
    if (io->r && s->battle.active) {
        aow_sim_stack_t *defender = NULL;
        aow_sim_city_t *city = NULL;
        for (size_t i = 0; i < s->stack_count; ++i)
            if (s->stacks[i].id == s->battle.defender.stack_id) { defender = &s->stacks[i]; break; }
        if (defender) for (size_t i = 0; i < s->city_count; ++i) {
            aow_sim_city_t *c = &s->cities[i];
            if (c->kind == AOW_STRUCTURE_CITY && c->x == defender->x && c->y == defender->y &&
                c->level == defender->level) { city = c; break; }
        }
        if (city) {
            size_t new_unique = 0;
            for (int y = 0; y < AOW_SIM_TACTICAL_HEIGHT; ++y)
                for (int x = 0; x < AOW_SIM_TACTICAL_WIDTH; ++x) {
                    if (s->battle.wall_max_hp_grid[y][x] <= 0) continue;
                    uint8_t flags = s->battle.obstacle[y][x] & WALL_FLAGS;
                    if (!flags) flags = (uint8_t)((s->battle.obstacle[y][x] >> BREACHED_WALL_SHIFT) & WALL_FLAGS);
                    size_t i = 0;
                    while (i < city->wall_cell_count &&
                           (city->wall_cells[i].x != x || city->wall_cells[i].y != y ||
                            (city->wall_cells[i].flags & WALL_FLAGS) != flags)) ++i;
                    if (i == city->wall_cell_count) ++new_unique;
                }
            size_t need = city->wall_cell_count + new_unique;
            if (need > city->wall_cell_cap) {
                aow_city_wall_cell_t *next = aow_calloc(need, sizeof *next);
                REQUIRE(next);
                if (city->wall_cell_count)
                    memcpy(next, city->wall_cells, city->wall_cell_count * sizeof *next);
                aow_free(city->wall_cells);
                city->wall_cells = next;
                city->wall_cell_cap = need;
            }
        }
    }
    BOOL(ng->has_leader); REQUIRE(snapshot_hero(io, &ng->leader));
    ARRAY(ng->veterans, ng->veteran_count, 80);
    EACH(i, ng->veteran_count) REQUIRE(snapshot_hero(io, &ng->veterans[i]));
    REQUIRE(snapshot_bits(io, &ng->unlocked_spells));
    ARRAY(ng->legendary_artifacts, ng->artifact_count, 4);
    EACH(i, ng->artifact_count) I32(ng->legendary_artifacts[i]);
    U32(ng->realm_tier); U32(ng->modifiers);
    REQUIRE(snapshot_campaign(io, &s->campaign));
    if (io->version >= 4) {
    U32(s->diplo_offer_count); U32(s->next_offer_id);
    REQUIRE(s->diplo_offer_count <= AOW_SIM_DIPLO_OFFERS_MAX);
    EACH(i, s->diplo_offer_count) {
        aow_diplo_offer_t *offer = &s->diplo_offers[i];
        U32(offer->id); U32(offer->turn_sent); I32(offer->from_player); I32(offer->to_player);
        I32(offer->amount); ENUM(offer->kind);
        REQUIRE((uint32_t)offer->kind <= AOW_DIPLO_OFFER_IMPERSONATE);
        BOOL(offer->pending);
    }
    } else if (io->r) { s->diplo_offer_count = 0; s->next_offer_id = 1; }
    if (io->version >= 5) {
        REQUIRE(snapshot_bits(io, &s->event_fired));
        U8(s->story_head); U8(s->story_count);
        REQUIRE(s->story_head < AOW_SIM_STORY_QUEUE_MAX &&
                s->story_count <= AOW_SIM_STORY_QUEUE_MAX);
        EACH(i, AOW_SIM_STORY_QUEUE_MAX) {
            aow_sim_story_popup_t *sp = &s->story_queue[i];
            U8(sp->event_type); I32(sp->player);
            I32(sp->pos.x); I32(sp->pos.y); I32(sp->pos.level);
            BYTES(sp->title, sizeof sp->title);
            BYTES(sp->body, sizeof sp->body);
            if (io->r) {
                sp->title[sizeof sp->title - 1] = '\0';
                sp->body[sizeof sp->body - 1] = '\0';
            }
        }
        BYTES(s->pending_event_song, sizeof s->pending_event_song);
        BYTES(s->pending_event_sample, sizeof s->pending_event_sample);
        if (io->r) {
            s->pending_event_song[sizeof s->pending_event_song - 1] = '\0';
            s->pending_event_sample[sizeof s->pending_event_sample - 1] = '\0';
        }
    } else if (io->r) {
        REQUIRE(bit_init(&s->event_fired, s->map.event_count));
        s->story_head = s->story_count = 0;
        s->pending_event_song[0] = '\0';
        s->pending_event_sample[0] = '\0';
    }
    return true;
}

#undef EACH
#undef ARRAY
#undef ALLOC
#undef BYTES
#undef STRING
#undef SIZE
#undef ENUM
#undef BOOL
#undef U64
#undef I32
#undef U32
#undef U8
#undef FIELD
#undef REQUIRE

/* Internal wire snapshots export AOWSIM01 v8 and import v1, v4, v5, v6, v7, or v8 for PBEM/network sync
 * and determinism tests (persistent disk saves use aow_sim_export_save/import_save). */
bool aow_sim_snapshot_export(const aow_sim_t *sim, uint8_t **out, size_t *size)
{
    aow_writer_t w;
    if (!sim || !out || !size) return false;
    aow_sim_t view = *sim;
    aow_writer_init(&w);
    if (!aow_writer_write_bytes(&w, "AOWSIM01", 8) || !aow_writer_write_u32(&w, 8) ||
        !snapshot_state(&(snapshot_io_t){.w = &w, .version = 8}, &view) || aow_writer_error(&w)) {
        aow_writer_destroy(&w);
        return false;
    }
    *out = aow_writer_detach(&w, size);
    return true;
}

bool aow_sim_snapshot_import(aow_sim_t *sim, const void *data, size_t size,
                             const aow_ruleset_t *rules)
{
    aow_sim_t t = {0};
    aow_reader_t r;
    char magic[8];
    uint32_t version;
    if (!sim || !data) return false;
    aow_reader_init(&r, data, size);
    if (!aow_reader_read_bytes(&r, magic, sizeof magic) || memcmp(magic, "AOWSIM01", 8) ||
        !aow_reader_read_u32(&r, &version) ||
        (version != 1 && version != 4 && version != 5 && version != 6 && version != 7 && version != 8) ||
        !snapshot_state(&(snapshot_io_t){.r = &r, .version = version}, &t) ||
        aow_reader_error(&r) || aow_reader_remaining(&r) != 0) {
        aow_sim_free(&t);
        return false;
    }
    t.rules = rules;
    aow_sim_sync_rules_cache(&t);
    aow_sim_free(sim);
    *sim = t;
    return true;
}
