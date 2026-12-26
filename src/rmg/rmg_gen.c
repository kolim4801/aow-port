/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "rmg/aow_rmg.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

enum {
    Q16 = 65536, UNOWNED = 255,
    WATER = 0, GRASS, DESERT, SNOW, STEPPE, WASTELAND, ICE, EARTH, ROCK,
    LAVA, CAVE_WATER, DIRT = 12, CAVE_ICE, COAST,
    LEADER = 0x20232, HERO = 0x20230, UNIT = 0x20213
};

typedef enum {
    THRONE, CITY, GATE, MINE, SPRING, NODE, RUINS, INN, TOWER, ITEM, DUNGEON,
    SITE_COUNT
} site_t;

static const struct {
    uint32_t class_id;
    aow_structure_kind_t kind;
    const char *name;
} sites[SITE_COUNT] = {
    [THRONE] = {0x20108, AOW_STRUCTURE_CITY, "Throne City"},
    [CITY] = {0x20108, AOW_STRUCTURE_CITY, "Neutral City"},
    [GATE] = {0x2037e, AOW_STRUCTURE_CAVE, "Cave Gateway"},
    [MINE] = {0x203ba, AOW_STRUCTURE_PRODUCTION, "Gold Mine"},
    [SPRING] = {0x203ba, AOW_STRUCTURE_PRODUCTION, "Mana Spring"},
    [NODE] = {0x203ba, AOW_STRUCTURE_PRODUCTION, "Magic Node"},
    [RUINS] = {0x203c1, AOW_STRUCTURE_EXPLORATION, "Ancient Ruins"},
    [INN] = {0x203c1, AOW_STRUCTURE_EXPLORATION, "Inn"},
    [TOWER] = {0x203c1, AOW_STRUCTURE_EXPLORATION, "Watchtower"},
    [ITEM] = {0x203f3, AOW_STRUCTURE_ITEM_SITE, "Item Site"},
    [DUNGEON] = {0x2032a, AOW_STRUCTURE_DUNGEON, "Dungeon"}
};

static const uint8_t spheres[] = {
    AOW_SPHERE_LIFE, AOW_SPHERE_DEATH, AOW_SPHERE_FIRE,
    AOW_SPHERE_WATER, AOW_SPHERE_AIR, AOW_SPHERE_EARTH
};

typedef struct {
    aow_rmg_config_t cfg;
    const aow_ruleset_t *rules;
    aow_map_t *map;
    aow_rng_t rng;
    aow_rmg_noise_t noise;
    aow_hex_t hub, starts[AOW_RMG_MAX_PLAYERS];
    size_t site_capacity, unit_capacity;
    int start_terrain;
    uint8_t start_sphere;
} generator_t;

static int32_t clamp(int32_t value, int32_t low, int32_t high)
{
    return value < low ? low : value > high ? high : value;
}

void aow_rmg_config_defaults(aow_rmg_config_t *cfg)
{
    if (!cfg) return;
    *cfg = (aow_rmg_config_t){
        .seed = 1, .width = AOW_RMG_SIZE_MEDIUM, .height = AOW_RMG_SIZE_MEDIUM,
        .num_layers = 3, .num_players = 4,
        .climate = {40, 15, 15, 15, 10, 5},
        .magic_node_density = 50, .elements = {1, 1, 1, 1, 1, 1},
        .neutral_site_density = 50, .hero_item_density = 25,
        .allow_water_maps = true, .water_percent = 25
    };
    for (int i = 0; i < AOW_RMG_MAX_PLAYERS; ++i)
        cfg->player_races[i] = AOW_RMG_RACE_RANDOM;
}

void aow_rmg_config_sanitize(aow_rmg_config_t *cfg)
{
    if (!cfg) return;
    aow_rmg_config_t defaults;
    aow_rmg_config_defaults(&defaults);
    cfg->width = clamp(cfg->width, AOW_RMG_MIN_SIZE, AOW_RMG_MAX_SIZE);
    cfg->height = clamp(cfg->height, AOW_RMG_MIN_SIZE, AOW_RMG_MAX_SIZE);
    cfg->num_layers = clamp(cfg->num_layers, 1, AOW_MAP_MAX_LEVELS);
    cfg->num_players = clamp(cfg->num_players, AOW_RMG_MIN_PLAYERS, AOW_RMG_MAX_PLAYERS);
    cfg->magic_node_density = clamp(cfg->magic_node_density, 0, 100);
    cfg->neutral_site_density = clamp(cfg->neutral_site_density, 0, 100);
    cfg->hero_item_density = clamp(cfg->hero_item_density, 0, 100);
    cfg->water_percent = clamp(cfg->water_percent, 0, 100);
    cfg->realm_tier = clamp(cfg->realm_tier, 0, INT32_MAX / 4);
    cfg->realm_modifiers &= AOW_REALM_MOD_ETERNAL_NIGHT | AOW_REALM_MOD_ELEMENTAL_SURGE |
        AOW_REALM_MOD_CORRUPTED_DOMAINS | AOW_REALM_MOD_HOSTILE_NODES;
    const aow_rmg_climate_weights_t *c = &cfg->climate;
    if (!(c->temperate || c->frozen || c->desert || c->tropical || c->wasteland || c->underground))
        cfg->climate = defaults.climate;
    const aow_rmg_element_weights_t *e = &cfg->elements;
    if (!(e->life || e->death || e->fire || e->water || e->air || e->earth))
        cfg->elements = defaults.elements;
    for (int i = 0; i < AOW_RMG_MAX_PLAYERS; ++i)
        if (cfg->player_races[i] < AOW_RMG_RACE_RANDOM ||
            cfg->player_races[i] >= AOW_RMG_RACE_COUNT)
            cfg->player_races[i] = AOW_RMG_RACE_RANDOM;
}

static bool modifier(const generator_t *g, aow_realm_modifier_t mod)
{
    return (g->cfg.realm_modifiers & (uint32_t)mod) != 0;
}

static uint32_t roll(generator_t *g, uint32_t limit)
{
    return aow_rng_next_range_u32(&g->rng, 0, limit);
}

static bool passable(const aow_map_hex_t *h)
{
    aow_movement_tile_t tile = {
        .terrain = (uint8_t)h->terrain_id, .overlay = (uint8_t)h->overlay_id,
        .elevation = h->elevation, .road = (h->road_mask & 1u) != 0,
        .bridge = (h->road_mask & 2u) != 0, .river = h->river_mask != 0
    };
    return aow_movement_cost(AOW_MOVE_WALK, tile, tile,
                             (aow_movement_modifiers_t){0}) != AOW_MOVE_IMPASSABLE;
}

static bool tagged(const aow_map_structure_t *s, site_t tag)
{
    return s->kind == sites[tag].kind && s->name && strcmp(s->name, sites[tag].name) == 0;
}

static bool paired_gate(const aow_map_t *map, const aow_map_structure_t *s)
{
    if (s->kind != AOW_STRUCTURE_CAVE || !s->has_link || s->dst_level != s->level + 1 ||
        s->dst_x != s->x || s->dst_y != s->y)
        return false;
    const aow_map_hex_t *h = aow_map_hex_at(map, s->x, s->y, s->dst_level);
    if (!h || h->structure_index < 0 || (size_t)h->structure_index >= map->structure_count)
        return false;
    const aow_map_structure_t *other = &map->structures[h->structure_index];
    return other->kind == AOW_STRUCTURE_CAVE && other->has_link &&
        other->x == s->x && other->y == s->y && other->level == s->dst_level &&
        other->dst_x == s->x && other->dst_y == s->y && other->dst_level == s->level;
}

void aow_rmg_compute_stats(const aow_map_t *map, aow_rmg_stats_t *out_stats)
{
    if (!out_stats) return;
    *out_stats = (aow_rmg_stats_t){0};
    if (!map) return;
    aow_rmg_stats_t *st = out_stats;
    st->width = map->map_width;
    st->height = map->map_height;
    st->layer_count = map->level_count;
    st->canonical_hash = map->canonical_hash;
    st->total_structures = (int32_t)map->structure_count;
    st->total_units = (int32_t)map->unit_count;
    for (int z = 0; z < map->level_count && z < AOW_MAP_MAX_LEVELS; ++z) {
        const aow_map_level_t *l = &map->levels[z];
        st->total_hexes[z] = l->width * l->height;
        if (l->hexes)
            for (int i = 0; i < st->total_hexes[z]; ++i)
                st->passable_hexes[z] += passable(&l->hexes[i]);
    }
    for (size_t i = 0; i < map->unit_count; ++i)
        st->neutral_guard_units += map->units[i].owner_player == 0;
    for (size_t i = 0; i < map->structure_count; ++i) {
        const aow_map_structure_t *s = &map->structures[i];
        st->neutral_cities += s->kind == AOW_STRUCTURE_CITY &&
            (s->owner_player == 0 || s->owner_player == UNOWNED);
        st->dungeons += s->kind == AOW_STRUCTURE_DUNGEON;
        st->item_sites += s->kind == AOW_STRUCTURE_ITEM_SITE;
        st->gold_mines += tagged(s, MINE);
        st->mana_springs += tagged(s, SPRING);
        st->magic_nodes += tagged(s, NODE);
        st->ancient_ruins += tagged(s, RUINS);
        st->inns += tagged(s, INN);
        st->watchtowers += tagged(s, TOWER);
        if (paired_gate(map, s)) {
            st->surface_underground_gateways += s->level == 0;
            st->underground_deep_gateways += s->level == 1;
        }
    }

    aow_hex_t starts[AOW_RMG_MAX_PLAYERS];
    int count = 0;
    for (size_t i = 0; i < map->player_count && count < AOW_RMG_MAX_PLAYERS; ++i) {
        const aow_map_player_t *p = &map->players[i];
        if (!p->player_id || p->is_independent) continue;
        aow_hex_t start = {p->camera_x, p->camera_y};
        int level = p->camera_level;
        for (size_t j = 0; j < map->structure_count; ++j) {
            const aow_map_structure_t *s = &map->structures[j];
            if (s->owner_player == p->player_id && tagged(s, THRONE)) {
                start = (aow_hex_t){s->x, s->y};
                level = s->level;
                break;
            }
        }
        starts[count] = start;
        st->player_start_x[count] = start.x;
        st->player_start_y[count] = start.y;
        st->player_start_level[count] = level;
        for (size_t j = 0; j < map->structure_count; ++j) {
            const aow_map_structure_t *s = &map->structures[j];
            if (s->level != level || tagged(s, THRONE) ||
                aow_hex_distance(start, (aow_hex_t){s->x, s->y}) > AOW_RMG_NEARBY_RADIUS)
                continue;
            if (tagged(s, MINE)) ++st->player_nearby_mines[count];
            else if (tagged(s, NODE)) ++st->player_nearby_nodes[count];
            else ++st->player_nearby_sites[count];
        }
        ++count;
    }

    int minimum = INT32_MAX;
    for (int i = 0; i < count; ++i) {
        int nearest = INT32_MAX;
        for (int j = 0; j < count; ++j) {
            if (j != i && st->player_start_level[i] == st->player_start_level[j]) {
                int dist = (int)aow_hex_distance(starts[i], starts[j]);
                if (dist < nearest) nearest = dist;
                if (dist > st->max_start_distance) st->max_start_distance = dist;
            }
            int mine = st->player_nearby_mines[i] - st->player_nearby_mines[j];
            int node = st->player_nearby_nodes[i] - st->player_nearby_nodes[j];
            int site = st->player_nearby_sites[i] - st->player_nearby_sites[j];
            if (mine > st->max_resource_delta) st->max_resource_delta = mine;
            if (node > st->max_resource_delta) st->max_resource_delta = node;
            if (site > st->max_resource_delta) st->max_resource_delta = site;
        }
        if (nearest < minimum) minimum = nearest;
        st->player_nearest_enemy_dist[i] = nearest == INT32_MAX ? 0 : nearest;
    }
    st->min_start_distance = minimum == INT32_MAX ? 0 : minimum;
}

static aow_map_hex_t *hex(const generator_t *g, aow_hex_t p, int z)
{
    return aow_map_hex_at_mut(g->map, p.x, p.y, z);
}

static aow_hex_t random_hex(generator_t *g)
{
    int x = (int)roll(g, (uint32_t)g->cfg.width);
    int y = (int)roll(g, (uint32_t)g->cfg.height);
    return (aow_hex_t){x, y};
}

static unsigned weighted(const uint64_t weights[6], uint32_t fraction)
{
    uint64_t total = 0;
    for (unsigned i = 0; i < 6; ++i) total += weights[i];
    uint64_t n = total * fraction / Q16;
    for (unsigned i = 0; i < 5; ++i) {
        if (n < weights[i]) return i;
        n -= weights[i];
    }
    return 5;
}

static uint8_t element(generator_t *g)
{
    const aow_rmg_element_weights_t *e = &g->cfg.elements;
    const uint64_t weights[] = {e->life, e->death, e->fire, e->water, e->air, e->earth};
    return spheres[weighted(weights, roll(g, Q16))];
}

static int climate(const generator_t *g, int value)
{
    const aow_rmg_climate_weights_t *c = &g->cfg.climate;
    uint64_t weights[] = {c->temperate, c->frozen, c->desert,
                          c->tropical, c->wasteland, c->underground};
    if (modifier(g, AOW_REALM_MOD_ETERNAL_NIGHT)) {
        uint64_t shift = (weights[0] + weights[2] + weights[3]) / 2 + 1;
        weights[1] += shift;
        weights[4] += shift;
    }
    static const int terrain[] = {GRASS, SNOW, DESERT, STEPPE, WASTELAND, WASTELAND};
    return terrain[weighted(weights, (uint32_t)value)];
}

static void overlay(aow_map_hex_t *h, int id)
{
    static const uint32_t classes[] = {0, 0x20166, 0x20168, 0x2016a, 0x20166};
    h->overlay_id = id;
    h->overlay_class_id = classes[id];
    h->elevation = id == 2 ? 1 : id == 3 ? 2 : 0;
}

static int noise(const generator_t *g, aow_hex_t p, int channel, int frequency)
{
    int x = p.x * Q16 * frequency / g->cfg.width;
    int y = p.y * Q16 * frequency / g->cfg.height;
    return aow_rmg_noise_fbm2d(&g->noise, x + channel * 11 * Q16,
                                y + channel * 17 * Q16, 4);
}

static void rivers(generator_t *g)
{
    int count = 1 + g->cfg.width * g->cfg.height / 2200;
    for (int i = 0; i < count; ++i) {
        aow_hex_t p = random_hex(g);
        p.x = (p.x + g->hub.x) / 2;
        p.y = (p.y + g->hub.y) / 2;
        aow_hex_t end = p;
        switch (roll(g, 4)) {
        case 0: end.x = 0; break;
        case 1: end.x = g->cfg.width - 1; break;
        case 2: end.y = 0; break;
        default: end.y = g->cfg.height - 1; break;
        }
        while (aow_hex_distance(p, end)) {
            aow_map_hex_t *h = hex(g, p, 0);
            if (h->terrain_id == WATER || h->terrain_id == ICE || h->terrain_id == LAVA)
                break;
            int best = Q16;
            int direction = 0;
            aow_hex_t next = p;
            for (int d = 0; d < 6; ++d) {
                aow_hex_t q = aow_hex_neighbor(p, (aow_hex_direction_t)d);
                if (!hex(g, q, 0) || aow_hex_distance(q, end) >= aow_hex_distance(p, end))
                    continue;
                int value = noise(g, q, 0, 5);
                if (value < best) {
                    best = value;
                    next = q;
                    direction = d;
                }
            }
            if (best == Q16) break;
            h->river_mask |= (uint8_t)(1u << direction);
            hex(g, next, 0)->river_mask |= (uint8_t)(1u << ((direction + 3) % 6));
            p = next;
        }
    }
}

static bool build_terrain(generator_t *g)
{
    aow_map_t *m = g->map;
    int area = g->cfg.width * g->cfg.height;
    for (int z = 0; z < m->level_count; ++z) {
        aow_map_level_t *l = &m->levels[z];
        l->layer_index = (uint8_t)z;
        l->class_id = 0x20013;
        l->width = m->map_width;
        l->height = m->map_height;
        l->is_dark = z != 0 || modifier(g, AOW_REALM_MOD_ETERNAL_NIGHT);
        l->hexes = aow_calloc((size_t)area, sizeof(*l->hexes));
        if (!l->hexes) return false;

        int histogram[256] = {0};
        for (int y = 0; y < l->height; ++y) {
            for (int x = 0; x < l->width; ++x) {
                aow_hex_t p = {x, y};
                aow_map_hex_t *h = hex(g, p, z);
                h->owner_id = h->structure_index = -1;
                h->terrain_class_id = 0x20152;
                int relief = noise(g, p, z * 3, 5);
                int detail = noise(g, p, z * 3 + 1, 9);
                if (z) {
                    h->terrain_id = relief < 31000 - z * 2500 ? EARTH : ROCK;
                    if (detail > 47000) h->terrain_id = LAVA;
                    if (detail < 17000) h->terrain_id =
                        l->is_dark && modifier(g, AOW_REALM_MOD_ETERNAL_NIGHT) ? CAVE_ICE : CAVE_WATER;
                    continue;
                }
                int mask = aow_rmg_radial_continent_mask(x, y, l->width, l->height);
                int elevation = (3 * relief + 2 * mask) / 5;
                h->flags = (uint16_t)(elevation / 256); /* Height bucket until water is assigned. */
                ++histogram[h->flags];
                int band = clamp(2 * noise(g, p, 2, 4) - Q16 / 2, 0, Q16 - 1);
                h->terrain_id = climate(g, band);
                if (modifier(g, AOW_REALM_MOD_CORRUPTED_DOMAINS) && detail > 43000)
                    h->terrain_id = detail > 50000 ? LAVA : WASTELAND;
                else if (relief > 49000) overlay(h, 3);
                else if (relief > 41400) overlay(h, 2);
                else if (detail > 36700 && (h->terrain_id == GRASS || h->terrain_id == STEPPE ||
                                             h->terrain_id == SNOW)) overlay(h, 1);
                else if (detail < 24000) overlay(h, 4);
            }
        }
        if (z) continue;
        int wet = g->cfg.allow_water_maps ? area * g->cfg.water_percent / 100 : 0;
        unsigned cutoff = 0;
        while (cutoff < 255 && wet > histogram[cutoff]) wet -= histogram[cutoff++];
        for (int i = 0; i < area; ++i) {
            aow_map_hex_t *h = &l->hexes[i];
            if (h->flags < cutoff || (h->flags == cutoff && wet > 0)) {
                if (h->flags == cutoff) --wet;
                h->terrain_id = h->terrain_id == SNOW ? ICE : WATER;
                overlay(h, 0);
            }
            h->flags = 0;
        }
        for (int i = 0; i < area; ++i) {
            aow_map_hex_t *h = &l->hexes[i];
            if (h->terrain_id != GRASS && h->terrain_id != STEPPE) continue;
            aow_hex_t p = {i % l->width, i / l->width};
            for (int d = 0; d < 6; ++d) {
                const aow_map_hex_t *other = hex(g, aow_hex_neighbor(p, (aow_hex_direction_t)d), 0);
                if (other && other->terrain_id == WATER) {
                    h->terrain_id = COAST;
                    break;
                }
            }
        }
        if (g->cfg.allow_water_maps && g->cfg.water_percent) rivers(g);
    }
    return true;
}

static aow_map_structure_t *push_site(generator_t *g)
{
    aow_map_t *m = g->map;
    if (m->structure_count == g->site_capacity) {
        size_t n = g->site_capacity ? g->site_capacity * 2 : 32;
        if (n < g->site_capacity || n > SIZE_MAX / sizeof(*m->structures)) return NULL;
        aow_map_structure_t *p = aow_realloc(m->structures, n * sizeof(*p));
        if (!p) return NULL;
        m->structures = p;
        g->site_capacity = n;
    }
    aow_map_structure_t *s = &m->structures[m->structure_count++];
    *s = (aow_map_structure_t){.structure_id = -1, .resource_id = -1,
                               .production_item_id = -1};
    return s;
}

static aow_map_unit_t *push_unit(generator_t *g)
{
    aow_map_t *m = g->map;
    if (m->unit_count == g->unit_capacity) {
        size_t n = g->unit_capacity ? g->unit_capacity * 2 : 32;
        if (n < g->unit_capacity || n > SIZE_MAX / sizeof(*m->units)) return NULL;
        aow_map_unit_t *p = aow_realloc(m->units, n * sizeof(*p));
        if (!p) return NULL;
        m->units = p;
        g->unit_capacity = n;
    }
    aow_map_unit_t *u = &m->units[m->unit_count++];
    *u = (aow_map_unit_t){.library_hero_id = -1};
    return u;
}

static char lower_ascii(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c + ('a' - 'A')) : c;
}

static bool has_substring(const char *text, const char *part)
{
    if (!text || !part || !*part) return false;
    for (; *text; ++text) {
        const char *a = text, *b = part;
        while (*a && *b && lower_ascii(*a) == lower_ascii(*b)) { ++a; ++b; }
        if (!*b) return true;
    }
    return false;
}

static uint8_t resolve_race_id(generator_t *g, int cfg_race, int player_idx)
{
    static const char *names[AOW_RMG_RACE_COUNT] = {
        "Human", "High Elf", "Wood Elf", "Dwarf", "Halfling", "Gnome",
        "Orc", "Goblin", "Undead", "Dark Elf", "Lizardman", "Archon", "Frostling"
    };
    int race = cfg_race;
    if (race == AOW_RMG_RACE_RANDOM)
        race = (int)roll(g, AOW_RMG_RACE_COUNT);
    if (g->rules && g->rules->race_count) {
        size_t idx = (size_t)race % g->rules->race_count;
        for (size_t i = 0; i < g->rules->race_count; ++i)
            if (has_substring(g->rules->races[i].name, names[race])) { idx = i; break; }
        (void)player_idx;
        return (uint8_t)g->rules->races[idx].resource.id;
    }
    (void)player_idx;
    return (uint8_t)race;
}

static int32_t resolve_unit_res(const generator_t *g, uint8_t race_id, int tier_hint)
{
    if (g->rules && g->rules->unit_count) {
        size_t fallback = (size_t)(race_id + (uint8_t)tier_hint) % g->rules->unit_count;
        for (size_t i = 0; i < g->rules->unit_count; ++i)
            if (g->rules->units[i].race_id == race_id && g->rules->units[i].tier == tier_hint)
                return g->rules->units[i].resource.id;
        for (size_t i = 0; i < g->rules->unit_count; ++i)
            if (g->rules->units[i].race_id == race_id) return g->rules->units[i].resource.id;
        return g->rules->units[fallback].resource.id;
    }
    return 1 + (int32_t)(race_id % 12) * 4 + tier_hint;
}

static int32_t resolve_item_id(const generator_t *g, int tier_hint)
{
    if (g->rules && g->rules->item_count)
        return g->rules->items[(size_t)tier_hint % g->rules->item_count].id;
    return 100 + tier_hint;
}

static aow_map_hex_t *ensure_passable(generator_t *g, aow_hex_t p, int z, int fallback_terrain)
{
    aow_map_hex_t *h = hex(g, p, z);
    if (!h) return NULL;
    if (!passable(h)) {
        h->terrain_id = z == 0 ? fallback_terrain : DIRT;
        overlay(h, 0);
        h->road_mask = 0;
        h->road_id = 0;
    }
    return h;
}

static void carve_chamber(generator_t *g, aow_hex_t center, int z, int radius, int terrain)
{
    for (int y = center.y - radius; y <= center.y + radius; ++y)
        for (int x = center.x - radius; x <= center.x + radius; ++x) {
            aow_hex_t p = {x, y};
            if (aow_hex_distance(center, p) <= (unsigned)radius)
                (void)ensure_passable(g, p, z, terrain);
        }
}

static void carve_path(generator_t *g, aow_hex_t a, aow_hex_t b, int z, bool lay_road)
{
    aow_hex_t p = a;
    unsigned guard = (unsigned)(g->cfg.width * g->cfg.height + 1);
    while (aow_hex_distance(p, b) && guard--) {
        aow_hex_t best = p;
        unsigned distance = aow_hex_distance(p, b);
        for (int d = 0; d < 6; ++d) {
            aow_hex_t q = aow_hex_neighbor(p, (aow_hex_direction_t)d);
            if (!hex(g, q, z)) continue;
            unsigned next = aow_hex_distance(q, b);
            if (next < distance) { best = q; distance = next; }
        }
        if (best.x == p.x && best.y == p.y) break;
        p = best;
        aow_map_hex_t *h = hex(g, p, z);
        if (z) { h->terrain_id = DIRT; overlay(h, 0); }
        else if (lay_road) {
            if (h->terrain_id == WATER || h->terrain_id == LAVA) h->road_mask |= 2;
            else {
                if (h->terrain_id == ICE) h->terrain_id = SNOW;
                if (h->overlay_id == 3) overlay(h, 0);
                h->road_mask |= 1;
            }
            h->road_id = 1;
        }
        if (z || lay_road) (void)ensure_passable(g, p, z, z ? DIRT : GRASS);
    }
}

static bool add_site(generator_t *g, site_t tag, aow_hex_t p, int z,
                     uint8_t owner, uint8_t race_id, uint8_t sphere)
{
    aow_map_hex_t *h = hex(g, p, z);
    if (!h || h->structure_index != -1) return false;
    if (!ensure_passable(g, p, z, z ? DIRT : GRASS)) return false;
    size_t idx = g->map->structure_count;
    aow_map_structure_t *s = push_site(g);
    if (!s) return false;
    s->class_id = sites[tag].class_id;
    s->kind = sites[tag].kind;
    s->name = aow_strdup(sites[tag].name);
    if (!s->name) { --g->map->structure_count; return false; }
    s->x = s->anchor_x = (uint8_t)p.x;
    s->y = s->anchor_y = (uint8_t)p.y;
    s->level = (uint8_t)z;
    s->owner_player = owner;
    s->race_id = race_id;
    s->production_item_id = -1;
    s->structure_id = (int32_t)idx;
    s->resource_id = (int32_t)tag;
    if (tag == THRONE) { s->city_size = 2; s->population = 3500; s->walls = AOW_WALL_WOOD; s->defenders_mode = 3; }
    else if (tag == CITY) { s->city_size = 1; s->population = 1500; s->walls = AOW_WALL_NONE; s->defenders_mode = 3; }
    else if (tag == MINE) s->gold_bonus = 10;
    else if (tag == SPRING) s->mana_bonus = 10;
    else if (tag == NODE) { s->mana_bonus = 10 + (modifier(g, AOW_REALM_MOD_ELEMENTAL_SURGE) ? 5 : 0) + (z == 2 ? 5 : 0); s->upgrades = sphere; }
    else if (tag == ITEM) s->production_item_id = resolve_item_id(g, z + g->cfg.realm_tier);
    h->structure_index = (int32_t)idx;
    h->owner_id = owner == UNOWNED ? -1 : (int32_t)owner;
    return true;
}

static bool add_unit(generator_t *g, uint32_t cls, aow_hex_t p, int z, uint8_t owner,
                     uint8_t race_id, uint32_t stack_id, const char *name, int tier_bonus)
{
    aow_map_hex_t *h = ensure_passable(g, p, z, z ? DIRT : GRASS);
    if (!h || h->stack_count >= 8) return false;
    size_t idx = g->map->unit_count;
    aow_map_unit_t *u = push_unit(g);
    if (!u) return false;
    u->class_id = cls;
    u->is_leader = cls == LEADER;
    u->is_hero = cls != UNIT;
    u->facing = 3;
    u->dst_x = u->dst_y = u->dst_level = 255;
    u->unique_id = (int32_t)idx + 1;
    u->resource_id = resolve_unit_res(g, race_id, tier_bonus);
    u->hp = 20 + tier_bonus * 5;
    u->mp = 28;
    u->level_num = 1 + tier_bonus;
    u->morale = 50;
    u->attack_bonus = tier_bonus;
    u->defense_bonus = tier_bonus;
    u->damage_bonus = tier_bonus;
    u->hp_bonus = tier_bonus * 5;
    u->mp_bonus = tier_bonus;
    u->resistance_bonus = tier_bonus;
    u->spell_spheres[0] = g->start_sphere;
    u->sphere_count = cls == LEADER ? 2 : 0;
    u->x = (uint8_t)p.x; u->y = (uint8_t)p.y; u->level = (uint8_t)z;
    u->owner_player = owner; u->race_id = race_id; u->stack_id = stack_id;
    u->name = name ? aow_strdup(name) : NULL;
    if (name && !u->name) { --g->map->unit_count; return false; }
    ++h->stack_count;
    return true;
}

static bool add_guards(generator_t *g, aow_hex_t p, int z, int count, int extra_tier)
{
    count = clamp(count, 1, 6);
    int tier = g->cfg.realm_tier + extra_tier +
        (modifier(g, AOW_REALM_MOD_CORRUPTED_DOMAINS) ? 1 : 0);
    aow_map_hex_t *h = hex(g, p, z);
    if (!h) return false;
    uint32_t stack = (uint32_t)g->map->unit_count;
    int room = 8 - h->stack_count;
    if (room <= 0) return true;
    if (count > room) count = room;
    for (int i = 0; i < count; ++i)
        if (!add_unit(g, UNIT, p, z, 0, 0, stack, "Neutral Guard", tier)) return false;
    return true;
}

static bool add_gateway_pair(generator_t *g, aow_hex_t p, int z_upper)
{
    aow_map_hex_t *upper = hex(g, p, z_upper);
    aow_map_hex_t *lower = hex(g, p, z_upper + 1);
    if (!upper || !lower || upper->structure_index != -1 || lower->structure_index != -1)
        return false;
    if (!add_site(g, GATE, p, z_upper, UNOWNED, 0, 0)) return false;
    aow_map_structure_t *a = &g->map->structures[g->map->structure_count - 1];
    a->has_link = true; a->dst_x = (uint8_t)p.x; a->dst_y = (uint8_t)p.y;
    a->dst_level = (uint8_t)(z_upper + 1); a->cave_entrance_type = 1;
    if (!add_site(g, GATE, p, z_upper + 1, UNOWNED, 0, 0)) return false;
    aow_map_structure_t *b = &g->map->structures[g->map->structure_count - 1];
    b->has_link = true; b->dst_x = (uint8_t)p.x; b->dst_y = (uint8_t)p.y;
    b->dst_level = (uint8_t)z_upper; b->cave_entrance_type = 2;
    carve_chamber(g, p, z_upper, 2, DIRT);
    carve_chamber(g, p, z_upper + 1, 2, DIRT);
    return true;
}

static bool add_neutral_site(generator_t *g, site_t tag, aow_hex_t p, int z,
                             int guards, int tier)
{
    if (!add_site(g, tag, p, z, UNOWNED, 0, element(g))) return false;
    if (tag == NODE) guards += modifier(g, AOW_REALM_MOD_HOSTILE_NODES);
    return guards <= 0 || add_guards(g, p, z, guards, tier);
}

static bool near_start(const generator_t *g, aow_hex_t p)
{
    for (int i = 0; i < g->cfg.num_players; ++i)
        if (aow_hex_distance(g->starts[i], p) <= AOW_RMG_NEARBY_RADIUS) return true;
    return false;
}

static aow_hex_t find_free(generator_t *g, aow_hex_t origin, int z, unsigned min_dist,
                           unsigned max_dist, bool avoid_starts)
{
    for (unsigned attempt = 0; attempt < (unsigned)(g->cfg.width * g->cfg.height); ++attempt) {
        aow_hex_t p = random_hex(g);
        unsigned d = aow_hex_distance(origin, p);
        aow_map_hex_t *h = hex(g, p, z);
        if (h && h->structure_index == -1 && d >= min_dist && d <= max_dist &&
            (!avoid_starts || !near_start(g, p))) return p;
    }
    return (aow_hex_t){-1, -1};
}

static bool place_background(generator_t *g)
{
    int area = g->cfg.width * g->cfg.height;
    int scale = area / 1800 + 1;
    int base_nodes = scale / 4;
    int target_nodes = base_nodes;
    if (modifier(g, AOW_REALM_MOD_ELEMENTAL_SURGE)) target_nodes = (base_nodes * 3 + 1) / 2;
    for (int i = 0; i < scale; ++i) {
        aow_hex_t p = find_free(g, g->hub, 0, 5, (unsigned)area, true);
        if (p.x < 0) break;
        site_t tag = i % 4 == 0 ? CITY : i % 4 == 1 ? MINE : i % 4 == 2 ? SPRING : NODE;
        if (tag == NODE && !g->cfg.magic_node_density) tag = MINE;
        if (tag == CITY || tag == MINE || tag == SPRING || tag == NODE) {
            if (!add_neutral_site(g, tag, p, 0,
                                  tag == CITY ? 2 : tag == NODE ? 2 : 0,
                                  tag == NODE ? 1 : 0)) return false;
            carve_path(g, g->hub, p, 0, true);
        }
    }
    int sites_count = scale * g->cfg.neutral_site_density / 25;
    for (int i = 0; i < sites_count; ++i) {
        aow_hex_t p = find_free(g, g->hub, 0, 5, (unsigned)area, true);
        if (p.x < 0) break;
        site_t tag = (site_t)(RUINS + (int)roll(g, 5));
        if (!add_neutral_site(g, tag, p, 0, tag == DUNGEON ? 4 : 2, 1)) return false;
    }
    int items = scale * g->cfg.hero_item_density / 50;
    for (int i = 0; i < items; ++i) {
        aow_hex_t p = find_free(g, g->hub, 0, 5, (unsigned)area, true);
        if (p.x < 0) break;
        if (!add_neutral_site(g, ITEM, p, 0, 2, 1)) return false;
    }
    for (int i = base_nodes; i < target_nodes; ++i) {
        aow_hex_t p = find_free(g, g->hub, 0, 5, (unsigned)area, true);
        if (p.x < 0) break;
        if (!add_neutral_site(g, NODE, p, 0, 2, 1)) return false;
        carve_path(g, g->hub, p, 0, true);
    }
    return true;
}

static bool start_taken(const generator_t *g, aow_hex_t p, int upto)
{
    for (int i = 0; i < upto; ++i)
        if (g->starts[i].x == p.x && g->starts[i].y == p.y) return true;
    return false;
}

static aow_hex_t nearest_start_hex(generator_t *g, aow_hex_t origin, int upto)
{
    for (unsigned d = 0; d < (unsigned)(g->cfg.width + g->cfg.height); ++d)
        for (int y = 0; y < g->cfg.height; ++y)
            for (int x = 0; x < g->cfg.width; ++x) {
                aow_hex_t p = {x, y};
                aow_map_hex_t *h = hex(g, p, 0);
                if (aow_hex_distance(origin, p) == d && h && passable(h) &&
                    !start_taken(g, p, upto)) return p;
            }
    return origin;
}

static bool generate_starts(generator_t *g)
{
    int n = g->cfg.num_players, w = g->cfg.width, h = g->cfg.height;
    g->hub = (aow_hex_t){(w / 2) & ~1, h / 2};
    int r = g->hub.x - 4;
    if (r > w - 5 - g->hub.x) r = w - 5 - g->hub.x;
    if (r > g->hub.y - 4) r = g->hub.y - 4;
    if (r > h - 5 - g->hub.y) r = h - 5 - g->hub.y;
    if (r < 4) r = 4;
    uint64_t ring0 = 1 + 3 * (uint64_t)r * ((uint64_t)r - 1);
    uint64_t perim = 6 * (uint64_t)r;
    g->start_terrain = climate(g, (int)roll(g, Q16));
    g->start_sphere = element(g);
    for (int i = 0; i < n; ++i) {
        aow_hex_t rel = {0, 0};
        aow_hn_to_hx(ring0 + ((uint64_t)i * perim) / (uint64_t)n, &rel);
        aow_hex_t p = {clamp(g->hub.x + rel.x, 1, w - 2),
                       clamp(g->hub.y + rel.y, 1, h - 2)};
        if (!g->cfg.symmetric_mp) {
            p.x = clamp(p.x + (int)roll(g, 5) - 2, 3, w-4);
            p.y = clamp(p.y + (int)roll(g, 5) - 2, 3, h-4);
        }
        if (start_taken(g, p, i)) p = nearest_start_hex(g, p, i);
        g->starts[i] = p;
        carve_chamber(g, p, 0, AOW_RMG_NEARBY_RADIUS, g->start_terrain);
    }
    g->map->player_count = (size_t)n + 1;
    g->map->players = aow_calloc(g->map->player_count, sizeof(*g->map->players));
    if (!g->map->players) return false;
    aow_map_player_t *ind = &g->map->players[0];
    ind->player_id = 0; ind->name = aow_strdup("Independent");
    ind->is_independent = true; ind->is_ai = true; ind->leader_unit_idx = -1;
    for (int j = 1; j < AOW_MAP_DIPLOMACY_SLOTS; ++j) ind->diplomacy[j] = AOW_DIPLOMACY_WAR;
    if (!ind->name) return false;
    for (int i = 0; i < n; ++i) {
        uint8_t race = resolve_race_id(g, g->cfg.player_races[i], i);
        aow_map_player_t *pl = &g->map->players[i+1];
        pl->player_id = (uint8_t)(i+1); pl->race_id = race;
        pl->name = aow_strdup("Faction");
        pl->is_ai = i > 0; pl->player_type = i > 0 ? 2 : 0; pl->ai_difficulty = i > 0 ? 2 : 0;
        pl->gold = 250; pl->mana = 50; pl->casting_limit = 50; pl->leader_unit_idx = -1;
        pl->camera_x = (uint8_t)g->starts[i].x; pl->camera_y = (uint8_t)g->starts[i].y;
        for (int j = 0; j < AOW_MAP_DIPLOMACY_SLOTS; ++j) pl->diplomacy[j] = AOW_DIPLOMACY_WAR;
        pl->diplomacy[0] = AOW_DIPLOMACY_WAR;
        if (pl->player_id < AOW_MAP_DIPLOMACY_SLOTS)
            pl->diplomacy[pl->player_id] = AOW_DIPLOMACY_ALLIANCE;
        if (!pl->name || !add_site(g, THRONE, g->starts[i], 0, (uint8_t)(i+1), race, g->start_sphere)) return false;
        uint32_t stack = (uint32_t)g->map->unit_count;
        size_t leader = g->map->unit_count;
        if (!add_unit(g, LEADER, g->starts[i], 0, (uint8_t)(i+1), race, stack, "Leader", 0) ||
            !add_unit(g, UNIT, g->starts[i], 0, (uint8_t)(i+1), race, stack, "Warrior", 0) ||
            !add_unit(g, UNIT, g->starts[i], 0, (uint8_t)(i+1), race, stack, "Warrior", 0)) return false;
        if (g->cfg.hero_item_density >= 60 &&
            !add_unit(g, HERO, g->starts[i], 0, (uint8_t)(i+1), race, stack, "Hero", 0)) return false;
        pl->leader_unit_idx = (int32_t)leader;
    }
    for (int i = 0; i < n; ++i) {
        carve_path(g, g->starts[i], g->hub, 0, true);
        carve_path(g, g->starts[i], g->starts[(i+1)%n], 0, true);
    }
    if (g->cfg.symmetric_mp) {
        for (int i = 0; i < n; ++i) {
            static const int ox[18] = {2,1,-1,-2,-1,1, 2,0,-2,-2,0,2, 1,2,1,-1,-2,-1};
            static const int oy[18] = {0,2,2,0,-2,-2, 1,2,1,-1,-2,-1, 1,0,-1,-1,0,1};
            site_t tags[4] = {MINE, NODE, RUINS, ITEM};
            bool enabled[4] = {true, g->cfg.magic_node_density > 0,
                g->cfg.neutral_site_density >= 25, g->cfg.hero_item_density >= 50};
            int cursor = 0;
            for (int k = 0; k < 4; ++k) if (enabled[k]) {
                bool placed = false;
                for (; cursor < 18; ++cursor) {
                    aow_hex_t p = {g->starts[i].x + ox[cursor], g->starts[i].y + oy[cursor]};
                    aow_map_hex_t *tile = hex(g, p, 0);
                    bool other_near = false;
                    for (int j = 0; j < n; ++j)
                        if (j != i && aow_hex_distance(g->starts[j], p) <= AOW_RMG_NEARBY_RADIUS)
                            other_near = true;
                    if (!tile || tile->structure_index != -1 || (other_near && cursor < 6)) continue;
                    if (!add_neutral_site(g, tags[k], p, 0, tags[k] == MINE ? 2 : 2, 1)) return false;
                    placed = true; ++cursor; break;
                }
                if (!placed) break;
            }
        }
    }
    return true;
}

static aow_hex_t midpoint(aow_hex_t a, aow_hex_t b)
{
    return (aow_hex_t){(a.x + b.x) / 2, (a.y + b.y) / 2};
}

static bool build_underground(generator_t *g)
{
    carve_chamber(g, g->hub, 1, 3, DIRT);
    int made = 0;
    for (int i = 0; i < g->cfg.num_players; ++i) {
        aow_hex_t p = midpoint(g->starts[i], g->hub);
        aow_map_hex_t *a = hex(g, p, 0), *b = hex(g, p, 1);
        if (!a || !b || a->structure_index != -1 || b->structure_index != -1) {
            p = find_free(g, g->hub, 0, 1, (unsigned)(g->cfg.width + g->cfg.height), false);
            a = hex(g, p, 0); b = hex(g, p, 1);
        }
        if (!a || !b || a->structure_index != -1 || b->structure_index != -1) continue;
        if (!add_gateway_pair(g, p, 0)) return false;
        carve_path(g, g->starts[i], p, 0, true); carve_path(g, p, g->hub, 0, true);
        carve_path(g, p, g->hub, 1, false); ++made;
    }
    if (!made) {
        aow_hex_t p = find_free(g, g->hub, 0, 1, (unsigned)(g->cfg.width + g->cfg.height), false);
        if (p.x < 0 || !add_gateway_pair(g, p, 0)) return false;
        carve_path(g, p, g->hub, 0, true); carve_path(g, p, g->hub, 1, false);
    }
    int area = g->cfg.width * g->cfg.height;
    int scale = area / 2400 + 1;
    for (int i = 0; i < scale * g->cfg.neutral_site_density / 25; ++i) {
        aow_hex_t p = find_free(g, g->hub, 1, 4, (unsigned)area, false);
        if (p.x < 0) break;
        site_t tag = i % 4 == 0 ? CITY : i % 4 == 1 ? MINE : i % 4 == 2 ? SPRING : NODE;
        if (tag == NODE && !g->cfg.magic_node_density) tag = MINE;
        if (!add_neutral_site(g, tag, p, 1, tag == CITY ? 2 : tag == NODE ? 2 : 0, 1)) return false;
        carve_chamber(g, p, 1, 2, DIRT); carve_path(g, p, g->hub, 1, false);
    }
    for (int i = 0; i < scale * g->cfg.hero_item_density / 50; ++i) {
        aow_hex_t p = find_free(g, g->hub, 1, 4, (unsigned)area, false);
        if (p.x < 0) break;
        if (!add_neutral_site(g, i & 1 ? ITEM : DUNGEON, p, 1, 3, 1)) return false;
        carve_chamber(g, p, 1, 2, DIRT); carve_path(g, p, g->hub, 1, false);
    }
    return true;
}

static bool build_deep_caves(generator_t *g)
{
    carve_chamber(g, g->hub, 2, 3, DIRT);
    int wanted = g->cfg.num_players / 2;
    if (wanted < 2) wanted = 2;
    int made = 0;
    for (int i = 0; i < g->cfg.width * g->cfg.height && made < wanted; ++i) {
        aow_hex_t p = random_hex(g);
        aow_map_hex_t *a = hex(g, p, 1), *b = hex(g, p, 2);
        if (!a || !b || a->structure_index != -1 || b->structure_index != -1) continue;
        if (!add_gateway_pair(g, p, 1)) return false;
        carve_path(g, p, g->hub, 1, false); carve_path(g, p, g->hub, 2, false); ++made;
    }
    int area = g->cfg.width * g->cfg.height;
    int nodes = (area / 3000 + 1) * (g->cfg.magic_node_density + 49) / 50;
    if (modifier(g, AOW_REALM_MOD_ELEMENTAL_SURGE)) nodes = (nodes * 3 + 1) / 2;
    for (int i = 0; i < nodes; ++i) {
        aow_hex_t p = find_free(g, g->hub, 2, 4, (unsigned)area, false);
        if (p.x < 0) break;
        if (!add_neutral_site(g, NODE, p, 2, 4, 3)) return false;
        carve_chamber(g, p, 2, 2, DIRT); carve_path(g, p, g->hub, 2, false);
    }
    for (int i = 0; i < area / 3500 + 1; ++i) {
        aow_hex_t p = find_free(g, g->hub, 2, 4, (unsigned)area, false);
        if (p.x < 0) break;
        if (!add_neutral_site(g, DUNGEON, p, 2, 4 + (int)roll(g, 2), 2)) return false;
        carve_chamber(g, p, 2, 2, DIRT); carve_path(g, p, g->hub, 2, false);
    }
    for (int i = 0; i < area / 5000 + 1; ++i) {
        aow_hex_t p = find_free(g, g->hub, 2, 4, (unsigned)area, false);
        if (p.x < 0) break;
        if (!add_neutral_site(g, ITEM, p, 2, 3 + (int)roll(g, 2), 2)) return false;
        carve_chamber(g, p, 2, 2, DIRT); carve_path(g, p, g->hub, 2, false);
    }
    return true;
}

bool aow_rmg_generate(const aow_rmg_config_t *cfg, const aow_ruleset_t *rules,
                      aow_map_t *out_map, aow_rmg_stats_t *out_stats)
{
    if (!out_map) return false;
    aow_map_init(out_map);
    generator_t g = {.map = out_map, .rules = rules};
    if (cfg) g.cfg = *cfg; else aow_rmg_config_defaults(&g.cfg);
    aow_rmg_config_sanitize(&g.cfg);
    aow_rng_seed(&g.rng, g.cfg.seed);
    aow_rmg_noise_init(&g.noise, g.cfg.seed);
    char title[128], description[256], notes[256];
    (void)snprintf(title, sizeof(title), "Generated Realm (%" PRIu64 ")", g.cfg.seed);
    (void)snprintf(description, sizeof(description), "%dx%d, %d layers, %d players, symmetric %s",
                   g.cfg.width, g.cfg.height, g.cfg.num_layers, g.cfg.num_players,
                   g.cfg.symmetric_mp ? "yes" : "no");
    (void)snprintf(notes, sizeof(notes), "aow-port; realm tier %d; modifiers 0x%08" PRIx32,
                   g.cfg.realm_tier, g.cfg.realm_modifiers);
    out_map->title = aow_strdup(title);
    out_map->description = aow_strdup(description);
    out_map->notes = aow_strdup(notes);
    out_map->author = aow_strdup("aow-port");
    out_map->version = 16; out_map->map_class_id = AOW_MAP_CLASS_STRATEGIC;
    out_map->day_turn = 1; out_map->max_hero_level = 30; out_map->active_player = 1;
    out_map->map_width = (uint8_t)g.cfg.width; out_map->map_height = (uint8_t)g.cfg.height;
    out_map->level_count = (uint8_t)g.cfg.num_layers; out_map->rng_seed = (uint32_t)g.cfg.seed;
    bool ok = out_map->title && out_map->description && out_map->notes && out_map->author &&
              build_terrain(&g) && generate_starts(&g) && place_background(&g);
    if (ok && g.cfg.num_layers >= 2) ok = build_underground(&g);
    if (ok && g.cfg.num_layers >= 3) ok = build_deep_caves(&g);
    if (!ok) { aow_map_free(out_map); return false; }
    out_map->canonical_hash = aow_map_compute_hash(out_map);
    if (out_stats) aow_rmg_compute_stats(out_map, out_stats);
    return true;
}
