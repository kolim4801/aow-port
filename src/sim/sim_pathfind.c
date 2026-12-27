/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/aow_sim.h"

#include <string.h>

static bool valid(const aow_sim_t *sim, aow_sim_pos_t p)
{
    if (!sim || p.level < 0 || p.level >= sim->map.level_count ||
        p.level >= AOW_MAP_MAX_LEVELS) return false;
    const aow_map_level_t *l = &sim->map.levels[p.level];
    return l->hexes && p.x >= 0 && p.y >= 0 && p.x < l->width && p.y < l->height;
}

static bool same(aow_sim_pos_t a, aow_sim_pos_t b)
{
    return a.x == b.x && a.y == b.y && a.level == b.level;
}

static const aow_sim_unit_t *transporter(const aow_sim_t *sim, const aow_sim_stack_t *stack)
{
    if (!sim || !stack || stack->transporter_id == AOW_SIM_NO_ID) return NULL;
    for (size_t i = 0; i < sim->unit_count; ++i)
        if (sim->units[i].id == stack->transporter_id && sim->units[i].hp > 0)
            return &sim->units[i];
    return NULL;
}

uint8_t aow_sim_stack_capabilities(const aow_sim_t *sim, const aow_sim_stack_t *stack)
{
    if (!sim || !stack) return AOW_MOVE_WALK;
    const aow_sim_unit_t *transport = transporter(sim, stack);
    if (transport) return transport->movement;
    uint8_t mask = UINT8_MAX;
    bool any = false;
    for (size_t i = 0; i < stack->unit_count && i < AOW_SIM_STACK_MAX; ++i) {
        uint32_t n = stack->unit_indices[i];
        if (n >= sim->unit_count || sim->units[n].hp <= 0) continue;
        mask &= sim->units[n].movement;
        any = true;
    }
    return any && mask ? mask : AOW_MOVE_WALK;
}

static bool portal(const aow_sim_city_t *c)
{
    return c->kind == AOW_STRUCTURE_CAVE || c->kind == AOW_STRUCTURE_TELEPORT;
}

static aow_sim_pos_t city_pos(const aow_sim_city_t *c)
{
    return (aow_sim_pos_t){c->x, c->y, c->level};
}

static bool connects(const aow_sim_t *sim, aow_sim_pos_t from, aow_sim_pos_t to)
{
    for (size_t i = 0; i < sim->city_count; ++i) {
        const aow_sim_city_t *c = &sim->cities[i];
        if (!portal(c)) continue;
        aow_sim_pos_t p = city_pos(c);
        aow_sim_pos_t dst = {c->dst_x, c->dst_y, c->dst_level};
        if (c->has_link && ((same(p, from) && same(dst, to)) ||
                            (same(p, to) && same(dst, from)))) return true;
        if (same(p, from) && from.x == to.x && from.y == to.y &&
            (from.level + 1 == to.level || to.level + 1 == from.level)) return true;
    }
    return false;
}

static aow_movement_tile_t tile(const aow_sim_t *sim, aow_sim_pos_t p)
{
    const aow_map_level_t *l = &sim->map.levels[p.level];
    const aow_map_hex_t *h = &l->hexes[(size_t)p.y * l->width + (size_t)p.x];
    return (aow_movement_tile_t){(uint8_t)(h->terrain_id & 15),
        (uint8_t)(h->overlay_id >= 0 ? h->overlay_id & 15 : 0), h->elevation,
        h->road_id >= 0 || h->road_mask != 0, h->river_mask != 0, h->overlay_id == 6};
}

static uint8_t move_cost_with_spells(const aow_sim_t *sim, const aow_sim_stack_t *stack,
                                      aow_sim_pos_t from, aow_sim_pos_t to,
                                      bool has_water_mastery, bool flood_active)
{
    if (!stack || !valid(sim, from) || !valid(sim, to)) return AOW_MOVE_IMPASSABLE;
    if (from.level != to.level) return connects(sim, from, to) ? 2 : AOW_MOVE_IMPASSABLE;
    if (aow_hex_distance((aow_hex_t){from.x, from.y}, (aow_hex_t){to.x, to.y}) != 1)
        return AOW_MOVE_IMPASSABLE;
    aow_movement_tile_t a = tile(sim, from), b = tile(sim, to);
    const aow_map_level_t *tl = &sim->map.levels[to.level];
    const aow_map_hex_t *th = &tl->hexes[(size_t)to.y * tl->width + (size_t)to.x];
    uint8_t to_terr = (uint8_t)(th->terrain_id & 15);
    bool tunnel_ok = to.level > 0 && to_terr != 0 && to_terr != 9 && to_terr != 10 && to_terr != 14;
    const aow_sim_unit_t *transport = transporter(sim, stack);
    if (stack->transporter_id != AOW_SIM_NO_ID) {
        if (!transport) return AOW_MOVE_IMPASSABLE;
        uint8_t tc = aow_movement_cost(transport->movement, a, b, stack->movement_modifiers);
        if (tunnel_ok && aow_sim_unit_has_tunneling(sim, transport) && (to_terr == 11 || tc == AOW_MOVE_IMPASSABLE))
            return 4;
        return tc;
    }
    uint8_t cost = 0;
    bool any = false, all_tunnel = tunnel_ok && to_terr == 11;
    for (size_t i = 0; i < stack->unit_count && i < AOW_SIM_STACK_MAX; ++i) {
        uint32_t n = stack->unit_indices[i];
        if (n >= sim->unit_count || sim->units[n].hp <= 0) continue;
        uint8_t caps = sim->units[n].movement;
        if (has_water_mastery) caps |= AOW_MOVE_SWIM;
        uint8_t c = aow_movement_cost(caps, a, b, stack->movement_modifiers);
        if (c != AOW_MOVE_IMPASSABLE && flood_active && to.level == 0 &&
            !(caps & (AOW_MOVE_FLY | AOW_MOVE_SWIM)) && to_terr != 0 && to_terr != 10 && to_terr != 14) {
            c = c < AOW_MOVE_IMPASSABLE - 2 ? (uint8_t)(c + 2) : (uint8_t)(AOW_MOVE_IMPASSABLE - 1);
        }
        if (c == AOW_MOVE_IMPASSABLE) {
            if (tunnel_ok && aow_sim_unit_has_tunneling(sim, &sim->units[n])) c = 4;
            else return c;
        } else if (tunnel_ok && to_terr == 11) {
            if (aow_sim_unit_has_tunneling(sim, &sim->units[n])) c = 4;
            else all_tunnel = false;
        }
        if (c > cost) cost = c;
        any = true;
    }
    if (all_tunnel && any) return 4;
    return any ? cost : AOW_MOVE_IMPASSABLE;
}

aow_gate_result_t aow_sim_gate_step_guard(const aow_sim_t *sim,
    aow_turn_progress_t before, aow_turn_progress_t after, bool legal, bool replanned)
{
    return aow_bugfix_gate_guard(sim ? &sim->bugfixes : NULL, before, after, legal, replanned);
}

typedef struct {
    aow_sim_pos_t pos;
    uint64_t g, f;
    size_t parent, heap_index;
    bool closed;
} node_t;

static inline node_t *touch(node_t *nodes, uint8_t *seen, size_t idx, aow_sim_pos_t pos)
{
    uint8_t mask = (uint8_t)(1u << (idx & 7u));
    if (!(seen[idx >> 3] & mask)) {
        seen[idx >> 3] |= mask;
        nodes[idx] = (node_t){.pos = pos, .g = UINT64_MAX, .f = UINT64_MAX,
            .parent = SIZE_MAX, .heap_index = SIZE_MAX, .closed = false};
    }
    return &nodes[idx];
}

typedef struct { node_t *nodes; size_t *items, count; } heap_t;

static bool less(const node_t *a, const node_t *b)
{
    if (a->f != b->f) return a->f < b->f;
    if (a->g != b->g) return a->g < b->g;
    if (a->pos.level != b->pos.level) return a->pos.level < b->pos.level;
    if (a->pos.y != b->pos.y) return a->pos.y < b->pos.y;
    return a->pos.x < b->pos.x;
}

static void swap(heap_t *h, size_t a, size_t b)
{
    size_t t = h->items[a]; h->items[a] = h->items[b]; h->items[b] = t;
    h->nodes[h->items[a]].heap_index = a;
    h->nodes[h->items[b]].heap_index = b;
}

static void push_or_update(heap_t *h, size_t n)
{
    size_t i = h->nodes[n].heap_index;
    if (i == SIZE_MAX) { i = h->count++; h->items[i] = n; h->nodes[n].heap_index = i; }
    while (i) {
        size_t p = (i - 1) / 2;
        if (!less(&h->nodes[h->items[i]], &h->nodes[h->items[p]])) break;
        swap(h, i, p); i = p;
    }
}

static size_t pop(heap_t *h)
{
    size_t result = h->items[0];
    h->nodes[result].heap_index = SIZE_MAX;
    if (--h->count) {
        h->items[0] = h->items[h->count]; h->nodes[h->items[0]].heap_index = 0;
        size_t i = 0;
        for (;;) {
            size_t l = i * 2 + 1, r = l + 1, best = i;
            if (l < h->count && less(&h->nodes[h->items[l]], &h->nodes[h->items[best]])) best = l;
            if (r < h->count && less(&h->nodes[h->items[r]], &h->nodes[h->items[best]])) best = r;
            if (best == i) break;
            swap(h, i, best); i = best;
        }
    }
    return result;
}

static size_t index_of(const aow_sim_t *sim, aow_sim_pos_t p)
{
    size_t n = 0;
    for (int32_t z = 0; z < p.level; ++z)
        n += (size_t)sim->map.levels[z].width * sim->map.levels[z].height;
    return n + (size_t)p.y * sim->map.levels[p.level].width + (size_t)p.x;
}

static uint64_t heuristic(aow_sim_pos_t p, aow_sim_pos_t goal)
{
    if (p.level == goal.level)
        return 2 * aow_hex_distance((aow_hex_t){p.x, p.y}, (aow_hex_t){goal.x, goal.y});
    return 2 * (uint64_t)(p.level > goal.level ? p.level - goal.level : goal.level - p.level);
}

static void stack_move_spell_flags(const aow_sim_t *sim, const aow_sim_stack_t *stack,
                                   bool *has_water_mastery, bool *flood_active)
{
    *flood_active = aow_sim_global_spell_active(sim, "flood");
    *has_water_mastery = false;
    if (stack && stack->owner >= 0) {
        for (size_t pi = 0; pi < sim->player_count; ++pi)
            if (sim->players[pi].id == stack->owner && sim->players[pi].alive) {
                *has_water_mastery = aow_sim_player_has_named_spell(sim, &sim->players[pi], "water mastery");
                break;
            }
    }
}

uint8_t aow_sim_stack_move_cost(const aow_sim_t *sim, const aow_sim_stack_t *stack,
                                aow_sim_pos_t from, aow_sim_pos_t to)
{
    bool has_water_mastery = false, flood_active = false;
    stack_move_spell_flags(sim, stack, &has_water_mastery, &flood_active);
    return move_cost_with_spells(sim, stack, from, to, has_water_mastery, flood_active);
}

static void relax(const aow_sim_t *sim, const aow_sim_stack_t *stack, aow_sim_pos_t goal,
                  heap_t *heap, uint8_t *seen, const uint8_t *hostile_bits,
                  bool has_water_mastery, bool flood_active,
                  size_t current, aow_sim_pos_t next)
{
    node_t *a = &heap->nodes[current];
    if (!valid(sim, next)) return;
    size_t idx = index_of(sim, next);
    if (!same(next, goal) && (hostile_bits[idx >> 3] & (1u << (idx & 7u)))) return;
    uint8_t cost = move_cost_with_spells(sim, stack, a->pos, next, has_water_mastery, flood_active);
    if (cost == AOW_MOVE_IMPASSABLE) return;
    node_t *b = touch(heap->nodes, seen, idx, next);
    uint64_t g = a->g + cost;
    if (g >= b->g) return;
    b->g = g; b->f = g + heuristic(next, goal); b->parent = current; b->closed = false;
    push_or_update(heap, idx);
}

bool aow_sim_find_path(const aow_sim_t *sim, const aow_sim_stack_t *stack,
                       aow_sim_pos_t goal, aow_sim_path_t *out)
{
    if (!sim || !stack || !out) return false;
    aow_sim_pos_t start = {stack->x, stack->y, stack->level};
    if (!valid(sim, start) || !valid(sim, goal)) return false;
    size_t count = 0;
    for (size_t z = 0; z < sim->map.level_count && z < AOW_MAP_MAX_LEVELS; ++z)
        count += (size_t)sim->map.levels[z].width * sim->map.levels[z].height;
    if (!count || count > SIZE_MAX - 7 || count > SIZE_MAX / sizeof(node_t) ||
        count > SIZE_MAX / sizeof(size_t)) return false;
    node_t *nodes = aow_malloc(count * sizeof(*nodes));
    size_t *items = aow_malloc(count * sizeof(*items));
    size_t bit_bytes = (count + 7) / 8;
    uint8_t *seen = aow_calloc(bit_bytes, 1);
    uint8_t *hostile_bits = aow_calloc(bit_bytes, 1);
    size_t portal_stack[64], *portal_indices = portal_stack, portal_count = 0;
    for (size_t i = 0; i < sim->city_count; ++i)
        if (portal(&sim->cities[i])) ++portal_count;
    if (portal_count > 64) {
        if (portal_count > SIZE_MAX / sizeof(*portal_indices)) portal_indices = NULL;
        else portal_indices = aow_malloc(portal_count * sizeof(*portal_indices));
    }
    if (!nodes || !items || !seen || !hostile_bits || !portal_indices) {
        if (portal_indices != portal_stack) aow_free(portal_indices);
        aow_free(hostile_bits); aow_free(seen); aow_free(items); aow_free(nodes);
        return false;
    }
    size_t portal_n = 0;
    for (size_t i = 0; i < sim->city_count; ++i)
        if (portal(&sim->cities[i])) portal_indices[portal_n++] = i;
    for (size_t i = 0; i < sim->stack_count; ++i) {
        const aow_sim_stack_t *s = &sim->stacks[i];
        aow_sim_pos_t p = {s->x, s->y, s->level};
        if (s->owner == stack->owner || !valid(sim, p)) continue;
        size_t idx = index_of(sim, p);
        uint8_t mask = (uint8_t)(1u << (idx & 7u));
        if (seen[idx >> 3] & mask) continue;
        seen[idx >> 3] |= mask;
        bool is_hostile = true;
        for (size_t j = 0; j < sim->player_count; ++j)
            if (sim->players[j].id == stack->owner && s->owner >= 0 &&
                s->owner < AOW_MAP_DIPLOMACY_SLOTS) {
                is_hostile = sim->players[j].diplomacy[s->owner] == AOW_DIPLOMACY_WAR;
                break;
            }
        if (is_hostile) hostile_bits[idx >> 3] |= mask;
    }
    memset(seen, 0, bit_bytes);
    heap_t heap = {nodes, items, 0};
    size_t origin = index_of(sim, start), target = index_of(sim, goal);
    node_t *initial = touch(nodes, seen, origin, start);
    initial->g = 0; initial->f = heuristic(start, goal);
    push_or_update(&heap, origin);
    size_t limit = sim->hex_count > (SIZE_MAX - 64) / 4 ? SIZE_MAX : sim->hex_count * 4 + 64;
    bool found = false;
    bool has_water_mastery = false, flood_active = false;
    stack_move_spell_flags(sim, stack, &has_water_mastery, &flood_active);
    for (size_t expanded = 0; heap.count && expanded < limit; ++expanded) {
        size_t n = pop(&heap);
        if (n == target) { found = true; break; }
        nodes[n].closed = true;
        aow_sim_pos_t p = nodes[n].pos;
        for (int d = 0; d < 6; ++d) {
            aow_hex_t q = aow_hex_neighbor((aow_hex_t){p.x, p.y}, (aow_hex_direction_t)d);
            relax(sim, stack, goal, &heap, seen, hostile_bits, has_water_mastery, flood_active, n, (aow_sim_pos_t){q.x, q.y, p.level});
        }
        for (size_t i = 0; i < portal_count; ++i) {
            const aow_sim_city_t *c = &sim->cities[portal_indices[i]];
            aow_sim_pos_t cp = city_pos(c), dst = {c->dst_x, c->dst_y, c->dst_level};
            if (c->has_link && same(cp, p) && dst.level != p.level) relax(sim, stack, goal, &heap, seen, hostile_bits, has_water_mastery, flood_active, n, dst);
            if (c->has_link && same(dst, p) && cp.level != p.level) relax(sim, stack, goal, &heap, seen, hostile_bits, has_water_mastery, flood_active, n, cp);
            if (same(cp, p)) {
                relax(sim, stack, goal, &heap, seen, hostile_bits, has_water_mastery, flood_active, n, (aow_sim_pos_t){p.x, p.y, p.level - 1});
                relax(sim, stack, goal, &heap, seen, hostile_bits, has_water_mastery, flood_active, n, (aow_sim_pos_t){p.x, p.y, p.level + 1});
            }
        }
    }
    if (found) {
        node_t *result = touch(nodes, seen, target, goal);
        size_t length = 0;
        for (size_t n = target; n != origin; n = nodes[n].parent) ++length;
        aow_sim_pos_t *steps = length ? aow_malloc(length * sizeof(*steps)) : NULL;
        if (length && !steps) found = false;
        else {
            size_t n = target;
            for (size_t i = length; i > 0; --i) { steps[i - 1] = nodes[n].pos; n = nodes[n].parent; }
            *out = (aow_sim_path_t){steps, length, result->g};
        }
    }
    if (portal_indices != portal_stack) aow_free(portal_indices);
    aow_free(hostile_bits); aow_free(seen); aow_free(items); aow_free(nodes);
    return found;
}
