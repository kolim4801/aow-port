/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "rmg/aow_rmg.h"

#include "core/aow_core.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

typedef struct { uint8_t x, y, level, city_size; } throne_t;

static void fail(aow_rmg_validate_result_t *res, const char *fmt, ...)
{
    if (res->error_msg[0]) return;
    va_list ap;
    va_start(ap, fmt);
    (void)vsnprintf(res->error_msg, sizeof(res->error_msg), fmt, ap);
    va_end(ap);
}

static const aow_map_hex_t *hex_at(const aow_map_t *map, int x, int y, int z)
{
    if (!map || x < 0 || y < 0 || z < 0 || z >= map->level_count ||
        z >= AOW_MAP_MAX_LEVELS || x >= map->map_width || y >= map->map_height ||
        !map->levels[z].hexes) return NULL;
    return &map->levels[z].hexes[(size_t)y * map->levels[z].width + (size_t)x];
}

static bool passable(const aow_map_hex_t *h)
{
    if (!h) return false;
    const aow_movement_tile_t t = {(uint8_t)h->terrain_id, (uint8_t)h->overlay_id,
        h->elevation, (h->road_mask & 1u) != 0, h->river_mask != 0,
        (h->road_mask & 2u) != 0};
    return aow_movement_cost(AOW_MOVE_WALK, t, t, (aow_movement_modifiers_t){0}) !=
        AOW_MOVE_IMPASSABLE;
}

static bool paired_gate(const aow_map_t *map, const aow_map_structure_t *s)
{
    if (!s->has_link || s->dst_x != s->x || s->dst_y != s->y ||
        s->dst_level >= map->level_count ||
        !(s->dst_level == s->level + 1 || (s->level > 0 && s->dst_level == s->level - 1)) ||
        !passable(hex_at(map, s->x, s->y, s->level)) ||
        !passable(hex_at(map, s->dst_x, s->dst_y, s->dst_level))) return false;
    const aow_map_hex_t *h = hex_at(map, s->dst_x, s->dst_y, s->dst_level);
    if (!h || h->structure_index < 0 || (size_t)h->structure_index >= map->structure_count)
        return false;
    const aow_map_structure_t *p = &map->structures[h->structure_index];
    return p != s && p->kind == AOW_STRUCTURE_CAVE && p->has_link &&
        p->x == s->dst_x && p->y == s->dst_y && p->level == s->dst_level &&
        p->dst_x == s->x && p->dst_y == s->y && p->dst_level == s->level;
}

static bool walk_edge(const aow_map_hex_t *a, const aow_map_hex_t *b)
{
    if (!a || !b) return false;
    const aow_movement_tile_t x = {(uint8_t)a->terrain_id, (uint8_t)a->overlay_id,
        a->elevation, (a->road_mask & 1u) != 0, a->river_mask != 0, (a->road_mask & 2u) != 0};
    const aow_movement_tile_t y = {(uint8_t)b->terrain_id, (uint8_t)b->overlay_id,
        b->elevation, (b->road_mask & 1u) != 0, b->river_mask != 0, (b->road_mask & 2u) != 0};
    return aow_movement_cost(AOW_MOVE_WALK, x, y, (aow_movement_modifiers_t){0}) !=
        AOW_MOVE_IMPASSABLE;
}

bool aow_rmg_validate(const aow_map_t *map, const aow_rmg_config_t *cfg,
                      bool check_hsm_roundtrip, aow_rmg_validate_result_t *out_result)
{
    aow_rmg_validate_result_t res = {0};
    throne_t thrones[AOW_RMG_MAX_PLAYERS] = {{0}};
    const aow_map_player_t *active[AOW_RMG_MAX_PLAYERS] = {0};
    int players = 0, active_count = 0;
    int configured_players = cfg ? cfg->num_players : 0;
    res.symmetric_fairness_valid = true;
    res.hsm_roundtrip_valid = !check_hsm_roundtrip;
    if (!map || map->map_width < AOW_RMG_MIN_SIZE || map->map_width > AOW_RMG_MAX_SIZE ||
        map->map_height < AOW_RMG_MIN_SIZE || map->map_height > AOW_RMG_MAX_SIZE ||
        map->level_count < 1 || map->level_count > AOW_MAP_MAX_LEVELS) {
        fail(&res, "invalid map dimensions or layer count");
        goto done;
    }
    res.dimensions_valid = true;
    res.layers_valid = true;
    for (int z = 0; z < map->level_count; ++z) {
        const aow_map_level_t *l = &map->levels[z];
        if (!l->hexes || l->width != map->map_width || l->height != map->map_height ||
            l->layer_index != z) {
            res.layers_valid = false;
            fail(&res, "layer %d has invalid storage or dimensions", z);
        }
    }
    if (cfg) {
        aow_rmg_config_t clean = *cfg;
        aow_rmg_config_sanitize(&clean);
        configured_players = clean.num_players;
        if (clean.width != map->map_width || clean.height != map->map_height ||
            clean.num_layers != map->level_count) {
            res.layers_valid = false;
            fail(&res, "sanitized configuration dimensions do not match map");
        }
    }
    if (!res.layers_valid) goto done;
    if (map->player_count && !map->players) { fail(&res, "missing player array"); goto done; }
    if (map->structure_count && !map->structures) { fail(&res, "missing structures"); goto done; }
    if (map->unit_count && !map->units) { fail(&res, "missing units"); goto done; }
    for (size_t i = 0; i < map->player_count; ++i)
        if (!map->players[i].is_independent && map->players[i].player_id > 0) {
            if (players < AOW_RMG_MAX_PLAYERS) active[players++] = &map->players[i];
            ++active_count;
        }
    if (active_count < AOW_RMG_MIN_PLAYERS || active_count > AOW_RMG_MAX_PLAYERS ||
        (cfg && active_count != configured_players)) {
        fail(&res, "active player count %d is invalid", active_count);
        goto done;
    }
    res.players_valid = true;
    for (int i = 0; i < players; ++i) {
        const aow_map_player_t *p = active[i];
        const aow_map_structure_t *city = NULL;
        for (size_t j = 0; j < map->structure_count; ++j) {
            const aow_map_structure_t *s = &map->structures[j];
            if (s->kind == AOW_STRUCTURE_CITY && s->owner_player == p->player_id) { city = s; break; }
        }
        if (!city || !passable(hex_at(map, city->x, city->y, city->level))) {
            res.players_valid = false; fail(&res, "player %u has no passable starting city", p->player_id); break;
        }
        thrones[i] = (throne_t){city->x, city->y, city->level, city->city_size};
        if (p->leader_unit_idx < 0 || (size_t)p->leader_unit_idx >= map->unit_count || !map->units) {
            res.players_valid = false; fail(&res, "player %u has invalid leader index", p->player_id); break;
        }
        const aow_map_unit_t *u = &map->units[p->leader_unit_idx];
        if (!u->is_leader || u->owner_player != p->player_id ||
            !passable(hex_at(map, u->x, u->y, u->level))) {
            res.players_valid = false; fail(&res, "player %u has invalid leader", p->player_id); break;
        }
    }
    if (!res.players_valid) goto done;
    res.gateways_valid = true;
    bool links[2] = {false, false};
    for (size_t i = 0; i < map->structure_count; ++i) {
        const aow_map_structure_t *s = &map->structures[i];
        if (s->kind != AOW_STRUCTURE_CAVE) continue;
        if (!paired_gate(map, s)) { ++res.unpaired_gateways; res.gateways_valid = false; }
        else if (s->level < 2 && s->dst_level == s->level + 1) links[s->level] = true;
    }
    if ((map->level_count >= 2 && !links[0]) || (map->level_count >= 3 && !links[1])) {
        res.gateways_valid = false; fail(&res, "required layer gateway pair is missing");
    } else if (!res.gateways_valid) fail(&res, "%d cave gateway(s) are unpaired", res.unpaired_gateways);

    {
        size_t cells = (size_t)map->level_count * map->map_width * map->map_height;
        uint8_t *visited = aow_calloc(cells, sizeof(*visited));
        size_t *queue = aow_malloc(cells * sizeof(*queue));
        if (!visited || !queue) {
            aow_free(visited); aow_free(queue);
            fail(&res, "unable to allocate connectivity workspace");
            goto done;
        }
        size_t head = 0, tail = 0;
        size_t start = ((size_t)thrones[0].level * map->map_height + thrones[0].y) * map->map_width + thrones[0].x;
        visited[start] = 1; queue[tail++] = start;
        while (head < tail) {
            size_t index = queue[head++];
            int x = (int)(index % map->map_width);
            int y = (int)((index / map->map_width) % map->map_height);
            int z = (int)(index / ((size_t)map->map_width * map->map_height));
            const aow_map_hex_t *from = hex_at(map, x, y, z);
            for (int d = 0; d < 6; ++d) {
                aow_hex_t n = aow_hex_neighbor((aow_hex_t){x, y}, (aow_hex_direction_t)d);
                const aow_map_hex_t *to = hex_at(map, n.x, n.y, z);
                size_t ni = ((size_t)z * map->map_height + (size_t)n.y) * map->map_width + (size_t)n.x;
                if (to && !visited[ni] && walk_edge(from, to)) { visited[ni] = 1; queue[tail++] = ni; }
            }
            if (from->structure_index >= 0 && (size_t)from->structure_index < map->structure_count) {
                const aow_map_structure_t *s = &map->structures[from->structure_index];
                if (s->kind == AOW_STRUCTURE_CAVE && paired_gate(map, s)) {
                    int dx = s->dst_x, dy = s->dst_y, dz = s->dst_level;
                    size_t ni = ((size_t)dz * map->map_height + (size_t)dy) * map->map_width + (size_t)dx;
                    if (!visited[ni]) { visited[ni] = 1; queue[tail++] = ni; }
                }
            }
        }
        bool layers[AOW_MAP_MAX_LEVELS] = {false};
        for (size_t i = 0; i < cells; ++i) if (visited[i]) {
            layers[i / ((size_t)map->map_width * map->map_height)] = true;
        }
        for (int z = 0; z < map->level_count; ++z) res.reachable_layers += layers[z];
        for (int i = 0; i < players; ++i) {
            size_t ti = ((size_t)thrones[i].level * map->map_height + thrones[i].y) * map->map_width + thrones[i].x;
            res.reachable_players += visited[ti] != 0;
        }
        res.trapped_players = players - res.reachable_players;
        res.connectivity_valid = res.reachable_players == players && res.reachable_layers == map->level_count;
        if (!res.connectivity_valid) fail(&res, "connectivity reaches %d/%d players and %d/%u layers",
            res.reachable_players, players, res.reachable_layers, map->level_count);
        aow_free(visited); aow_free(queue);
    }
    if (cfg && cfg->symmetric_mp) {
        res.symmetric_fairness_valid = true;
        for (int i = 1; i < players; ++i)
            if (thrones[i].city_size != thrones[0].city_size) res.symmetric_fairness_valid = false;
        aow_rmg_stats_t st;
        aow_rmg_compute_stats(map, &st);
        int nearest_min = INT32_MAX, nearest_max = INT32_MIN;
        for (int i = 0; i < players; ++i) {
            int d = st.player_nearest_enemy_dist[i];
            if (d < nearest_min) nearest_min = d;
            if (d > nearest_max) nearest_max = d;
        }
        /* Hex-grid rounding can move ring starts by several cells for odd
         * player counts and larger rings. Keep the bound at that geometric
         * tolerance while still rejecting materially uneven placements. */
        if (st.max_resource_delta > 1 || nearest_max - nearest_min > (players == 2 ? 1 : 8))
            res.symmetric_fairness_valid = false;
        if (!res.symmetric_fairness_valid) fail(&res, "symmetric multiplayer fairness check failed");
    }
    if (check_hsm_roundtrip) {
        uint8_t *buf = NULL;
        size_t size = 0;
        aow_map_t reloaded = {0};
        bool saved = aow_map_save_hsm_memory(map, &buf, &size);
        bool loaded = saved && aow_map_load_hsm_memory(buf, size, &reloaded);
        res.hsm_roundtrip_valid = loaded &&
            reloaded.canonical_hash == aow_map_compute_hash(map) &&
            reloaded.level_count == map->level_count && reloaded.player_count == map->player_count &&
            reloaded.structure_count == map->structure_count && reloaded.unit_count == map->unit_count;
        aow_free(buf);
        aow_map_free(&reloaded);
        if (!res.hsm_roundtrip_valid) fail(&res, "HSM round-trip parity failed");
    }
done:
    res.ok = res.dimensions_valid && res.layers_valid && res.players_valid && res.gateways_valid &&
        res.connectivity_valid && res.symmetric_fairness_valid && res.hsm_roundtrip_valid;
    if (out_result) *out_result = res;
    return res.ok;
}
