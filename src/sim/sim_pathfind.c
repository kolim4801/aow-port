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

uint8_t aow_sim_stack_move_cost(const aow_sim_t *sim, const aow_sim_stack_t *stack,
                                aow_sim_pos_t from, aow_sim_pos_t to)
{
    if (!stack || !valid(sim, from) || !valid(sim, to)) return AOW_MOVE_IMPASSABLE;
    if (from.level != to.level) return connects(sim, from, to) ? 2 : AOW_MOVE_IMPASSABLE;
    if (aow_hex_distance((aow_hex_t){from.x, from.y}, (aow_hex_t){to.x, to.y}) != 1)
        return AOW_MOVE_IMPASSABLE;
    aow_movement_tile_t a = tile(sim, from), b = tile(sim, to);
    const aow_sim_unit_t *transport = transporter(sim, stack);
    if (stack->transporter_id != AOW_SIM_NO_ID)
        return transport ? aow_movement_cost(transport->movement, a, b, stack->movement_modifiers)
                         : AOW_MOVE_IMPASSABLE;
    uint8_t cost = 0;
    bool any = false;
    for (size_t i = 0; i < stack->unit_count && i < AOW_SIM_STACK_MAX; ++i) {
        uint32_t n = stack->unit_indices[i];
        if (n >= sim->unit_count || sim->units[n].hp <= 0) continue;
        uint8_t c = aow_movement_cost(sim->units[n].movement, a, b, stack->movement_modifiers);
        if (c == AOW_MOVE_IMPASSABLE) return c;
        if (c > cost) cost = c;
        any = true;
    }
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

static bool hostile(const aow_sim_t *sim, const aow_sim_stack_t *stack, aow_sim_pos_t p)
{
    for (size_t i = 0; i < sim->stack_count; ++i) {
        const aow_sim_stack_t *s = &sim->stacks[i];
        if (s->owner == stack->owner || s->x != p.x || s->y != p.y || s->level != p.level) continue;
        for (size_t j = 0; j < sim->player_count; ++j)
            if (sim->players[j].id == stack->owner && s->owner >= 0 &&
                s->owner < AOW_MAP_DIPLOMACY_SLOTS)
                return sim->players[j].diplomacy[s->owner] == AOW_DIPLOMACY_WAR;
        return true;
    }
    return false;
}

static void relax(const aow_sim_t *sim, const aow_sim_stack_t *stack, aow_sim_pos_t goal,
                  heap_t *heap, size_t current, aow_sim_pos_t next)
{
    node_t *a = &heap->nodes[current];
    if (!valid(sim, next) || (!same(next, goal) && hostile(sim, stack, next))) return;
    uint8_t cost = aow_sim_stack_move_cost(sim, stack, a->pos, next);
    if (cost == AOW_MOVE_IMPASSABLE) return;
    size_t idx = index_of(sim, next);
    node_t *b = &heap->nodes[idx];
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
    if (!count || count > SIZE_MAX / sizeof(node_t) || count > SIZE_MAX / sizeof(size_t)) return false;
    node_t *nodes = aow_malloc(count * sizeof(*nodes));
    size_t *items = aow_malloc(count * sizeof(*items));
    if (!nodes || !items) { aow_free(nodes); aow_free(items); return false; }
    memset(nodes, 0, count * sizeof(*nodes));
    for (size_t i = 0; i < count; ++i) { nodes[i].g = UINT64_MAX; nodes[i].heap_index = SIZE_MAX; }
    for (size_t z = 0; z < sim->map.level_count && z < AOW_MAP_MAX_LEVELS; ++z)
        for (int32_t y = 0; y < sim->map.levels[z].height; ++y)
            for (int32_t x = 0; x < sim->map.levels[z].width; ++x) {
                aow_sim_pos_t p = {x, y, (int32_t)z}; nodes[index_of(sim, p)].pos = p;
            }
    heap_t heap = {nodes, items, 0};
    size_t origin = index_of(sim, start), target = index_of(sim, goal);
    nodes[origin].g = 0; nodes[origin].f = heuristic(start, goal); nodes[origin].parent = SIZE_MAX;
    push_or_update(&heap, origin);
    size_t limit = sim->hex_count > (SIZE_MAX - 64) / 4 ? SIZE_MAX : sim->hex_count * 4 + 64;
    bool found = false;
    for (size_t expanded = 0; heap.count && expanded < limit; ++expanded) {
        size_t n = pop(&heap);
        if (n == target) { found = true; break; }
        nodes[n].closed = true;
        aow_sim_pos_t p = nodes[n].pos;
        for (int d = 0; d < 6; ++d) {
            aow_hex_t q = aow_hex_neighbor((aow_hex_t){p.x, p.y}, (aow_hex_direction_t)d);
            relax(sim, stack, goal, &heap, n, (aow_sim_pos_t){q.x, q.y, p.level});
        }
        for (size_t i = 0; i < sim->city_count; ++i) {
            const aow_sim_city_t *c = &sim->cities[i];
            if (!portal(c)) continue;
            aow_sim_pos_t cp = city_pos(c), dst = {c->dst_x, c->dst_y, c->dst_level};
            if (c->has_link && same(cp, p) && dst.level != p.level) relax(sim, stack, goal, &heap, n, dst);
            if (c->has_link && same(dst, p) && cp.level != p.level) relax(sim, stack, goal, &heap, n, cp);
            if (same(cp, p)) {
                relax(sim, stack, goal, &heap, n, (aow_sim_pos_t){p.x, p.y, p.level - 1});
                relax(sim, stack, goal, &heap, n, (aow_sim_pos_t){p.x, p.y, p.level + 1});
            }
        }
    }
    if (found) {
        size_t length = 0;
        for (size_t n = target; n != origin; n = nodes[n].parent) ++length;
        aow_sim_pos_t *steps = length ? aow_malloc(length * sizeof(*steps)) : NULL;
        if (length && !steps) found = false;
        else {
            size_t n = target;
            for (size_t i = length; i > 0; --i) { steps[i - 1] = nodes[n].pos; n = nodes[n].parent; }
            *out = (aow_sim_path_t){steps, length, nodes[target].g};
        }
    }
    aow_free(items); aow_free(nodes);
    return found;
}
