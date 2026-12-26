/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "editor/aow_editor.h"

#include <stdio.h>
#include <string.h>

enum { STRATEGIC_LEVEL = 0x20013, CAVE_CLASS = 0x2037e,
       UNIT_CLASS = 0x20213, HERO_CLASS = 0x20230, LEADER_CLASS = 0x20232,
       CAVE_DOWN = 1, CAVE_UP = 2 };

static bool copy_text(char **out, const char *text)
{
    *out = text ? aow_strdup(text) : NULL;
    return !text || *out;
}

static bool copy_unit(aow_map_unit_t *out, const aow_map_unit_t *value)
{
    *out = *value;
    out->nickname = NULL;
    return copy_text(&out->name, value->name) &&
           copy_text(&out->nickname, value->nickname);
}

static bool copy_event(aow_map_event_t *out, const aow_map_event_t *value)
{
    *out = *value;
    out->payload = NULL;
    return copy_text(&out->title, value->title) &&
           copy_text(&out->payload, value->payload);
}

static bool clone_map(aow_map_t *out, const aow_map_t *map)
{
    *out = *map;
    out->title = out->description = out->notes = out->author = out->hss_ref = NULL;
    out->players = NULL;
    out->structures = NULL;
    out->units = NULL;
    out->events = NULL;
    out->player_count = out->structure_count = out->unit_count = out->event_count = 0;
    for (size_t z = 0; z < AOW_MAP_MAX_LEVELS; ++z) out->levels[z].hexes = NULL;

    if (!copy_text(&out->title, map->title) ||
        !copy_text(&out->description, map->description) ||
        !copy_text(&out->notes, map->notes) ||
        !copy_text(&out->author, map->author) ||
        !copy_text(&out->hss_ref, map->hss_ref)) goto fail;

    for (size_t z = 0; z < AOW_MAP_MAX_LEVELS; ++z) {
        const aow_map_level_t *level = &map->levels[z];
        if (!level->hexes) continue;
        size_t bytes = (size_t)level->width * level->height * sizeof(*level->hexes);
        out->levels[z].hexes = aow_malloc(bytes);
        if (!out->levels[z].hexes) goto fail;
        memcpy(out->levels[z].hexes, level->hexes, bytes);
    }

#define ALLOC_RECORDS(field, count) do { \
    if (map->count) { \
        out->field = aow_calloc(map->count, sizeof(*out->field)); \
        if (!out->field) goto fail; \
        out->count = map->count; \
    } \
} while (0)
    ALLOC_RECORDS(players, player_count);
    for (size_t i = 0; i < map->player_count; ++i) {
        out->players[i] = map->players[i];
        if (!copy_text(&out->players[i].name, map->players[i].name)) goto fail;
    }
    ALLOC_RECORDS(structures, structure_count);
    for (size_t i = 0; i < map->structure_count; ++i) {
        out->structures[i] = map->structures[i];
        if (!copy_text(&out->structures[i].name, map->structures[i].name)) goto fail;
    }
    ALLOC_RECORDS(units, unit_count);
    for (size_t i = 0; i < map->unit_count; ++i)
        if (!copy_unit(&out->units[i], &map->units[i])) goto fail;
    ALLOC_RECORDS(events, event_count);
    for (size_t i = 0; i < map->event_count; ++i)
        if (!copy_event(&out->events[i], &map->events[i])) goto fail;
#undef ALLOC_RECORDS
    return true;

fail:
    aow_map_free(out);
    return false;
}

static void clear_history(aow_editor_history_t *history)
{
    for (size_t i = 0; i < AOW_EDITOR_UNDO_DEPTH; ++i) aow_map_free(&history->maps[i]);
    history->first = history->count = 0;
}

/* Transfers ownership of the supplied map into the ring. */
static void push_history(aow_editor_history_t *history, aow_map_t map)
{
    if (history->count == AOW_EDITOR_UNDO_DEPTH) {
        aow_map_free(&history->maps[history->first]);
        history->first = (history->first + 1) % AOW_EDITOR_UNDO_DEPTH;
        --history->count;
    }
    size_t index = (history->first + history->count++) % AOW_EDITOR_UNDO_DEPTH;
    history->maps[index] = map;
}

static void update_dirty(aow_editor_t *ed)
{
    ed->map_dirty = ed->has_map && (!ed->has_map_checkpoint ||
                                   ed->map.canonical_hash != ed->map_checkpoint);
    ed->dirty = ed->map_dirty || ed->rules_dirty;
}

static void replace_map(aow_editor_t *ed, aow_map_t map, bool checkpoint)
{
    aow_map_free(&ed->map);
    clear_history(&ed->undo);
    clear_history(&ed->redo);
    ed->map = map;
    ed->has_map = true;
    ed->active_layer = map.viewed_layer < map.level_count ? map.viewed_layer : 0;
    ed->has_map_checkpoint = checkpoint;
    ed->map_checkpoint = checkpoint ? map.canonical_hash : 0;
    update_dirty(ed);
}

/* Edits operate on a deep copy so that allocation failures leave the live
 * map and both rings intact. Commit moves the original map into undo. */
static bool commit_edit(aow_editor_t *ed, aow_map_t *map)
{
    map->canonical_hash = aow_map_compute_hash(map);
    if (map->canonical_hash == ed->map.canonical_hash) {
        aow_map_free(map);
        return true;
    }
    push_history(&ed->undo, ed->map);
    clear_history(&ed->redo);
    ed->map = *map;
    update_dirty(ed);
    return true;
}

static bool have_map(const aow_editor_t *ed)
{
    return ed && ed->has_map;
}

void aow_editor_init(aow_editor_t *ed)
{
    if (ed) {
        memset(ed, 0, sizeof(*ed));
        aow_map_init(&ed->map);
    }
}

void aow_editor_free(aow_editor_t *ed)
{
    if (!ed) return;
    aow_map_free(&ed->map);
    clear_history(&ed->undo);
    clear_history(&ed->redo);
    if (ed->has_ruleset) {
        aow_ruleset_free(&ed->ruleset);
        aow_ruleset_free(&ed->baseline_ruleset);
    }
    aow_editor_init(ed);
}

bool aow_editor_new_map(aow_editor_t *ed, unsigned w, unsigned h, unsigned layers)
{
    if (!ed || !w || w > UINT8_MAX || !h || h > UINT8_MAX ||
        !layers || layers > AOW_MAP_MAX_LEVELS) return false;

    aow_map_t map;
    aow_map_init(&map);
    map.version = 16;
    map.map_width = (uint8_t)w;
    map.map_height = (uint8_t)h;
    map.level_count = (uint8_t)layers;
    map.is_editor_save = true;
    map.active_player = 1;
    if (!copy_text(&map.title, "Untitled Scenario")) goto fail;
    for (unsigned z = 0; z < layers; ++z) {
        aow_map_level_t *level = &map.levels[z];
        *level = (aow_map_level_t){.layer_index = (uint8_t)z, .class_id = STRATEGIC_LEVEL,
                                  .width = (uint8_t)w, .height = (uint8_t)h,
                                  .is_dark = z != 0};
        size_t count = (size_t)w * h;
        level->hexes = aow_calloc(count, sizeof(*level->hexes));
        if (!level->hexes) goto fail;
        for (size_t i = 0; i < count; ++i)
            level->hexes[i] = (aow_map_hex_t){.terrain_id = 1, .owner_id = -1,
                                              .structure_index = -1};
    }
    map.players = aow_calloc(2, sizeof(*map.players));
    if (!map.players) goto fail;
    map.player_count = 2;
    for (size_t i = 0; i < map.player_count; ++i) {
        aow_map_player_t *p = &map.players[i];
        *p = (aow_map_player_t){.player_id = (uint8_t)(i + 1), .player_type = i ? 2 : 0,
            .status = 1, .gold = 250, .casting_limit = 50, .is_ai = i != 0,
            .ai_difficulty = i ? 2 : 0, .leader_unit_idx = -1};
        if (!copy_text(&p->name, i ? "Player 2" : "Player 1")) goto fail;
        for (size_t j = 0; j < AOW_MAP_DIPLOMACY_SLOTS; ++j)
            p->diplomacy[j] = AOW_DIPLOMACY_PEACE;
    }
    map.canonical_hash = aow_map_compute_hash(&map);
    replace_map(ed, map, false);
    return true;

fail:
    aow_map_free(&map);
    return false;
}

bool aow_editor_load_map(aow_editor_t *ed, const char *path)
{
    aow_map_t map = {0};
    if (!ed || !aow_map_load_hsm(path, &map)) return false;
    replace_map(ed, map, true);
    return true;
}

bool aow_editor_load_map_memory(aow_editor_t *ed, const void *data, size_t size)
{
    aow_map_t map = {0};
    if (!ed || !aow_map_load_hsm_memory(data, size, &map)) return false;
    replace_map(ed, map, true);
    return true;
}

bool aow_editor_can_undo(const aow_editor_t *ed)
{
    return have_map(ed) && ed->undo.count != 0;
}

bool aow_editor_can_redo(const aow_editor_t *ed)
{
    return have_map(ed) && ed->redo.count != 0;
}

static bool restore_history(aow_editor_t *ed, aow_editor_history_t *from,
                            aow_editor_history_t *to)
{
    size_t index = (from->first + --from->count) % AOW_EDITOR_UNDO_DEPTH;
    push_history(to, ed->map);
    ed->map = from->maps[index];
    aow_map_init(&from->maps[index]);
    update_dirty(ed);
    return true;
}

bool aow_editor_undo(aow_editor_t *ed)
{
    return aow_editor_can_undo(ed) && restore_history(ed, &ed->undo, &ed->redo);
}

bool aow_editor_redo(aow_editor_t *ed)
{
    return aow_editor_can_redo(ed) && restore_history(ed, &ed->redo, &ed->undo);
}

static void *grow_records(void *array, size_t count, size_t extra, size_t width)
{
    if (count > SIZE_MAX / width || extra > SIZE_MAX / width - count) return NULL;
    return aow_realloc(array, (count + extra) * width);
}

static size_t structure_at(const aow_map_t *map, int x, int y, int z)
{
    const aow_map_hex_t *hex = aow_map_hex_at(map, x, y, z);
    if (!hex) return SIZE_MAX;
    if (hex->structure_index >= 0 && (size_t)hex->structure_index < map->structure_count) {
        const aow_map_structure_t *s = &map->structures[hex->structure_index];
        if (s->x == x && s->y == y && s->level == z) return (size_t)hex->structure_index;
    }
    for (size_t i = map->structure_count; i > 0; --i) {
        const aow_map_structure_t *s = &map->structures[i - 1];
        if (s->x == x && s->y == y && s->level == z) return i - 1;
    }
    return SIZE_MAX;
}

static bool adjacent_layers(int a, int b)
{
    return a == b + 1 || b == a + 1;
}

static size_t cave_peer(const aow_map_t *map, const aow_map_structure_t *cave)
{
    if (cave->kind != AOW_STRUCTURE_CAVE || !cave->has_link ||
        !adjacent_layers(cave->level, cave->dst_level)) return SIZE_MAX;
    size_t index = structure_at(map, cave->dst_x, cave->dst_y, cave->dst_level);
    if (index == SIZE_MAX) return SIZE_MAX;
    const aow_map_structure_t *peer = &map->structures[index];
    if (peer->kind != AOW_STRUCTURE_CAVE || !peer->has_link ||
        peer->dst_x != cave->x || peer->dst_y != cave->y || peer->dst_level != cave->level)
        return SIZE_MAX;
    return index;
}

static void link_cave(aow_map_structure_t *cave, const aow_map_structure_t *peer)
{
    cave->has_link = true;
    cave->dst_x = peer->x;
    cave->dst_y = peer->y;
    cave->dst_level = peer->level;
    cave->cave_entrance_type = cave->level < peer->level ? CAVE_DOWN : CAVE_UP;
}

static void update_site_hex(aow_map_t *map, uint8_t x, uint8_t y, uint8_t z)
{
    aow_map_hex_t *hex = aow_map_hex_at_mut(map, x, y, z);
    if (!hex) return;
    size_t index = structure_at(map, x, y, z);
    hex->structure_index = index == SIZE_MAX ? -1 : (int32_t)index;
    hex->owner_id = index == SIZE_MAX || map->structures[index].owner_player == UINT8_MAX
                    ? -1 : map->structures[index].owner_player;
}

static void mark_site(aow_map_t *map, size_t index)
{
    const aow_map_structure_t *s = &map->structures[index];
    aow_map_hex_t *hex = aow_map_hex_at_mut(map, s->x, s->y, s->level);
    hex->structure_index = (int32_t)index;
    hex->owner_id = s->owner_player == UINT8_MAX ? -1 : s->owner_player;
}

static void remove_site(aow_map_t *map, size_t index)
{
    aow_map_structure_t removed = map->structures[index];
    aow_free(removed.name);
    --map->structure_count;
    memmove(&map->structures[index], &map->structures[index + 1],
            (map->structure_count - index) * sizeof(*map->structures));
    for (size_t i = index; i < map->structure_count; ++i) {
        const aow_map_structure_t *s = &map->structures[i];
        aow_map_hex_t *hex = aow_map_hex_at_mut(map, s->x, s->y, s->level);
        if (hex && hex->structure_index == (int32_t)(i + 1)) hex->structure_index = (int32_t)i;
    }
    aow_map_hex_t *hex = aow_map_hex_at_mut(map, removed.x, removed.y, removed.level);
    if (hex) hex->structure_index = -1;
    update_site_hex(map, removed.x, removed.y, removed.level);
}

static void remove_site_pair(aow_map_t *map, size_t index)
{
    size_t peer = cave_peer(map, &map->structures[index]);
    if (peer != SIZE_MAX && peer > index) {
        remove_site(map, peer);
        remove_site(map, index);
    } else {
        remove_site(map, index);
        if (peer != SIZE_MAX) remove_site(map, peer);
    }
}

bool aow_editor_place_cave_pair(aow_editor_t *ed, int x1, int y1, int layer1,
                                int x2, int y2, int layer2, const char *name)
{
    if (!have_map(ed) || !aow_map_hex_at(&ed->map, x1, y1, layer1) ||
        !aow_map_hex_at(&ed->map, x2, y2, layer2) || !adjacent_layers(layer1, layer2) ||
        structure_at(&ed->map, x1, y1, layer1) != SIZE_MAX ||
        structure_at(&ed->map, x2, y2, layer2) != SIZE_MAX ||
        ed->map.structure_count >= INT32_MAX) return false;

    aow_map_t map;
    if (!clone_map(&map, &ed->map)) return false;
    size_t first = map.structure_count;
    aow_map_structure_t *sites = grow_records(map.structures, first, 2, sizeof(*sites));
    if (!sites) goto fail;
    map.structures = sites;
    sites[first] = (aow_map_structure_t){.class_id = CAVE_CLASS, .kind = AOW_STRUCTURE_CAVE,
        .x = (uint8_t)x1, .y = (uint8_t)y1, .level = (uint8_t)layer1,
        .anchor_x = (uint8_t)x1, .anchor_y = (uint8_t)y1, .owner_player = UINT8_MAX,
        .race_id = UINT8_MAX, .production_item_id = -1};
    sites[first + 1] = sites[first];
    sites[first + 1].x = sites[first + 1].anchor_x = (uint8_t)x2;
    sites[first + 1].y = sites[first + 1].anchor_y = (uint8_t)y2;
    sites[first + 1].level = (uint8_t)layer2;
    map.structure_count += 2;
    if (!copy_text(&sites[first].name, name) || !copy_text(&sites[first + 1].name, name)) goto fail;
    link_cave(&sites[first], &sites[first + 1]);
    link_cave(&sites[first + 1], &sites[first]);
    mark_site(&map, first);
    mark_site(&map, first + 1);
    return commit_edit(ed, &map);

fail:
    aow_map_free(&map);
    return false;
}

bool aow_editor_place_structure(aow_editor_t *ed, const aow_map_structure_t *value)
{
    if (!have_map(ed) || !value || value->kind == AOW_STRUCTURE_CAVE ||
        !aow_map_hex_at(&ed->map, value->x, value->y, value->level) ||
        structure_at(&ed->map, value->x, value->y, value->level) != SIZE_MAX ||
        ed->map.structure_count > INT32_MAX) return false;

    aow_map_t map;
    if (!clone_map(&map, &ed->map)) return false;
    size_t index = map.structure_count;
    aow_map_structure_t *sites = grow_records(map.structures, index, 1, sizeof(*sites));
    if (!sites) goto fail;
    map.structures = sites;
    ++map.structure_count;
    sites[index] = *value;
    if (!copy_text(&sites[index].name, value->name)) goto fail;
    mark_site(&map, index);
    return commit_edit(ed, &map);

fail:
    aow_map_free(&map);
    return false;
}

bool aow_editor_edit_structure(aow_editor_t *ed, size_t index, const aow_map_structure_t *value)
{
    if (!have_map(ed) || index >= ed->map.structure_count || !value ||
        !aow_map_hex_at(&ed->map, value->x, value->y, value->level)) return false;
    const aow_map_structure_t *old = &ed->map.structures[index];
    bool moved = old->x != value->x || old->y != value->y || old->level != value->level;
    if (moved && structure_at(&ed->map, value->x, value->y, value->level) != SIZE_MAX) return false;

    size_t peer = SIZE_MAX;
    if (old->kind == AOW_STRUCTURE_CAVE || value->kind == AOW_STRUCTURE_CAVE) {
        if (old->kind != value->kind) return false;
        peer = cave_peer(&ed->map, old);
        if (peer == SIZE_MAX || !adjacent_layers(value->level, ed->map.structures[peer].level))
            return false;
    }
    aow_map_t map;
    if (!clone_map(&map, &ed->map)) return false;
    aow_map_structure_t *site = &map.structures[index];
    aow_free(site->name);
    *site = *value;
    if (!copy_text(&site->name, value->name)) {
        aow_map_free(&map);
        return false;
    }
    if (peer != SIZE_MAX) {
        link_cave(site, &map.structures[peer]);
        link_cave(&map.structures[peer], site);
    }
    if (moved) {
        update_site_hex(&map, old->x, old->y, old->level);
        mark_site(&map, index);
    } else {
        update_site_hex(&map, site->x, site->y, site->level);
    }
    return commit_edit(ed, &map);
}

bool aow_editor_delete_structure(aow_editor_t *ed, size_t index)
{
    if (!have_map(ed) || index >= ed->map.structure_count) return false;
    aow_map_t map;
    if (!clone_map(&map, &ed->map)) return false;
    remove_site_pair(&map, index);
    return commit_edit(ed, &map);
}

static void remove_unit(aow_map_t *map, size_t index)
{
    aow_map_unit_t *u = &map->units[index];
    aow_map_hex_t *hex = aow_map_hex_at_mut(map, u->x, u->y, u->level);
    if (hex && hex->stack_count) --hex->stack_count;
    aow_free(u->name);
    aow_free(u->nickname);
    --map->unit_count;
    memmove(u, u + 1, (map->unit_count - index) * sizeof(*u));
    for (size_t i = 0; i < map->player_count; ++i) {
        int32_t *leader = &map->players[i].leader_unit_idx;
        if (*leader >= 0 && (size_t)*leader == index) *leader = -1;
        else if (*leader >= 0 && (size_t)*leader > index) --*leader;
    }
}

static void remove_event(aow_map_t *map, size_t index)
{
    aow_map_event_t *event = &map->events[index];
    aow_free(event->title);
    aow_free(event->payload);
    --map->event_count;
    memmove(event, event + 1, (map->event_count - index) * sizeof(*event));
}

static bool paint(aow_editor_t *ed, int x, int y, int layer, unsigned radius,
                  aow_editor_tool_t tool, int32_t id, uint32_t class_id, uint8_t mask)
{
    if (!have_map(ed) || radius > 3 || !aow_map_hex_at(&ed->map, x, y, layer)) return false;
    aow_map_t map;
    if (!clone_map(&map, &ed->map)) return false;
    aow_map_level_t *level = &map.levels[layer];
    for (int yy = 0; yy < level->height; ++yy) for (int xx = 0; xx < level->width; ++xx) {
        if (aow_hex_distance((aow_hex_t){x, y}, (aow_hex_t){xx, yy}) > radius) continue;
        aow_map_hex_t *hex = aow_map_hex_at_mut(&map, xx, yy, layer);
        switch (tool) {
        case AOW_EDITOR_TOOL_TERRAIN_BRUSH: hex->terrain_id = id; hex->terrain_class_id = class_id; break;
        case AOW_EDITOR_TOOL_OVERLAY_BRUSH: hex->overlay_id = id; hex->overlay_class_id = class_id; break;
        case AOW_EDITOR_TOOL_ROAD_BRUSH: hex->road_id = id; hex->road_mask = mask; break;
        case AOW_EDITOR_TOOL_RIVER_BRUSH: hex->river_mask = mask; break;
        case AOW_EDITOR_TOOL_ELEVATION_BRUSH: hex->elevation = (int8_t)id; break;
        case AOW_EDITOR_TOOL_ERASE:
            hex->overlay_id = 0; hex->overlay_class_id = 0;
            hex->road_id = 0; hex->road_mask = hex->river_mask = 0; hex->elevation = 0;
            for (size_t i = map.structure_count; i > 0; --i) {
                if (i > map.structure_count) continue;
                const aow_map_structure_t *s = &map.structures[i - 1];
                if (s->x == xx && s->y == yy && s->level == layer) remove_site_pair(&map, i - 1);
            }
            for (size_t i = map.unit_count; i > 0; --i) {
                const aow_map_unit_t *u = &map.units[i - 1];
                if (u->x == xx && u->y == yy && u->level == layer) remove_unit(&map, i - 1);
            }
            for (size_t i = map.event_count; i > 0; --i) {
                const aow_map_event_t *e = &map.events[i - 1];
                if (e->x == xx && e->y == yy && e->level == layer) remove_event(&map, i - 1);
            }
            break;
        default: aow_map_free(&map); return false;
        }
    }
    return commit_edit(ed, &map);
}

bool aow_editor_brush(aow_editor_t *ed, int x, int y, int32_t id, uint32_t class_id, uint8_t mask)
{
    if (!ed || (ed->active_tool == AOW_EDITOR_TOOL_ELEVATION_BRUSH &&
                (id < INT8_MIN || id > INT8_MAX))) return false;
    return paint(ed, x, y, ed->active_layer, ed->brush_radius, ed->active_tool, id, class_id, mask);
}
bool aow_editor_paint_terrain(aow_editor_t *ed, int x, int y, int layer, unsigned radius, int32_t id, uint32_t class_id)
{ return paint(ed, x, y, layer, radius, AOW_EDITOR_TOOL_TERRAIN_BRUSH, id, class_id, 0); }
bool aow_editor_paint_overlay(aow_editor_t *ed, int x, int y, int layer, unsigned radius, int32_t id, uint32_t class_id)
{ return paint(ed, x, y, layer, radius, AOW_EDITOR_TOOL_OVERLAY_BRUSH, id, class_id, 0); }
bool aow_editor_paint_road(aow_editor_t *ed, int x, int y, int layer, unsigned radius, int32_t id, uint8_t mask)
{ return paint(ed, x, y, layer, radius, AOW_EDITOR_TOOL_ROAD_BRUSH, id, 0, mask); }
bool aow_editor_paint_river(aow_editor_t *ed, int x, int y, int layer, unsigned radius, uint8_t mask)
{ return paint(ed, x, y, layer, radius, AOW_EDITOR_TOOL_RIVER_BRUSH, 0, 0, mask); }
bool aow_editor_paint_elevation(aow_editor_t *ed, int x, int y, int layer, unsigned radius, int8_t elevation)
{ return paint(ed, x, y, layer, radius, AOW_EDITOR_TOOL_ELEVATION_BRUSH, elevation, 0, 0); }
bool aow_editor_erase(aow_editor_t *ed, int x, int y, int layer, unsigned radius)
{ return paint(ed, x, y, layer, radius, AOW_EDITOR_TOOL_ERASE, 0, 0, 0); }

static void assign_leader(aow_map_t *map, size_t index)
{
    const aow_map_unit_t *u = &map->units[index];
    if (!u->is_leader) return;
    for (size_t i = 0; i < map->player_count; ++i)
        if (map->players[i].player_id == u->owner_player) map->players[i].leader_unit_idx = (int32_t)index;
}

static bool place_unit(aow_editor_t *ed, const aow_map_unit_t *value, bool hero)
{
    if (!have_map(ed) || !value || ed->map.unit_count > INT32_MAX ||
        !aow_map_hex_at(&ed->map, value->x, value->y, value->level) ||
        aow_map_hex_at(&ed->map, value->x, value->y, value->level)->stack_count == UINT32_MAX) return false;
    aow_map_t map;
    if (!clone_map(&map, &ed->map)) return false;
    size_t index = map.unit_count;
    aow_map_unit_t *units = grow_records(map.units, index, 1, sizeof(*units));
    if (!units) { aow_map_free(&map); return false; }
    map.units = units;
    ++map.unit_count;
    if (!copy_unit(&units[index], value)) { aow_map_free(&map); return false; }
    units[index].is_hero = hero || value->is_hero || value->is_leader;
    if (!units[index].class_id) units[index].class_id = value->is_leader ? LEADER_CLASS : hero ? HERO_CLASS : UNIT_CLASS;
    ++aow_map_hex_at_mut(&map, value->x, value->y, value->level)->stack_count;
    assign_leader(&map, index);
    return commit_edit(ed, &map);
}
bool aow_editor_place_unit(aow_editor_t *ed, const aow_map_unit_t *value)
{ return place_unit(ed, value, false); }
bool aow_editor_place_hero(aow_editor_t *ed, const aow_map_unit_t *value)
{ return place_unit(ed, value, true); }

bool aow_editor_edit_map_unit(aow_editor_t *ed, size_t index, const aow_map_unit_t *value)
{
    if (!have_map(ed) || !value || index >= ed->map.unit_count ||
        !aow_map_hex_at(&ed->map, value->x, value->y, value->level)) return false;
    const aow_map_unit_t *old = &ed->map.units[index];
    bool moved = old->x != value->x || old->y != value->y || old->level != value->level;
    if (moved && aow_map_hex_at(&ed->map, value->x, value->y, value->level)->stack_count == UINT32_MAX) return false;
    aow_map_t map;
    if (!clone_map(&map, &ed->map)) return false;
    aow_map_unit_t *u = &map.units[index];
    if (moved) {
        aow_map_hex_t *hex = aow_map_hex_at_mut(&map, u->x, u->y, u->level);
        if (hex && hex->stack_count) --hex->stack_count;
        ++aow_map_hex_at_mut(&map, value->x, value->y, value->level)->stack_count;
    }
    for (size_t i = 0; i < map.player_count; ++i)
        if (map.players[i].leader_unit_idx == (int32_t)index) map.players[i].leader_unit_idx = -1;
    aow_free(u->name); aow_free(u->nickname);
    if (!copy_unit(u, value)) { aow_map_free(&map); return false; }
    assign_leader(&map, index);
    return commit_edit(ed, &map);
}
bool aow_editor_delete_unit(aow_editor_t *ed, size_t index)
{
    if (!have_map(ed) || index >= ed->map.unit_count) return false;
    aow_map_t map;
    if (!clone_map(&map, &ed->map)) return false;
    remove_unit(&map, index);
    return commit_edit(ed, &map);
}

bool aow_editor_place_event(aow_editor_t *ed, const aow_map_event_t *value)
{
    if (!have_map(ed) || !value || !aow_map_hex_at(&ed->map, value->x, value->y, value->level)) return false;
    aow_map_t map;
    if (!clone_map(&map, &ed->map)) return false;
    aow_map_event_t *events = grow_records(map.events, map.event_count, 1, sizeof(*events));
    if (!events) { aow_map_free(&map); return false; }
    map.events = events;
    size_t index = map.event_count++;
    if (!copy_event(&events[index], value)) { aow_map_free(&map); return false; }
    return commit_edit(ed, &map);
}
bool aow_editor_edit_event(aow_editor_t *ed, size_t index, const aow_map_event_t *value)
{
    if (!have_map(ed) || !value || index >= ed->map.event_count ||
        !aow_map_hex_at(&ed->map, value->x, value->y, value->level)) return false;
    aow_map_t map;
    if (!clone_map(&map, &ed->map)) return false;
    aow_free(map.events[index].title); aow_free(map.events[index].payload);
    if (!copy_event(&map.events[index], value)) { aow_map_free(&map); return false; }
    return commit_edit(ed, &map);
}
bool aow_editor_delete_event(aow_editor_t *ed, size_t index)
{
    if (!have_map(ed) || index >= ed->map.event_count) return false;
    aow_map_t map;
    if (!clone_map(&map, &ed->map)) return false;
    remove_event(&map, index);
    return commit_edit(ed, &map);
}

bool aow_editor_set_metadata(aow_editor_t *ed, const char *title, const char *description,
                             const char *notes, const char *author)
{
    if (!have_map(ed)) return false;
    aow_map_t map;
    if (!clone_map(&map, &ed->map)) return false;
    aow_free(map.title); map.title = NULL;
    aow_free(map.description); map.description = NULL;
    aow_free(map.notes); map.notes = NULL;
    aow_free(map.author); map.author = NULL;
    if (!copy_text(&map.title, title) || !copy_text(&map.description, description) ||
        !copy_text(&map.notes, notes) || !copy_text(&map.author, author)) {
        aow_map_free(&map); return false;
    }
    return commit_edit(ed, &map);
}
bool aow_editor_set_objectives(aow_editor_t *ed, aow_victory_cond_t condition,
                               int32_t value, int32_t gold, int32_t mana)
{
    if (!have_map(ed)) return false;
    aow_map_t map;
    if (!clone_map(&map, &ed->map)) return false;
    map.victory_condition = condition; map.victory_value = value;
    map.victory_gold = gold; map.victory_mana = mana;
    return commit_edit(ed, &map);
}
bool aow_editor_set_player(aow_editor_t *ed, const aow_map_player_t *value)
{
    if (!have_map(ed) || !value) return false;
    aow_map_t map;
    if (!clone_map(&map, &ed->map)) return false;
    size_t index = 0;
    while (index < map.player_count && map.players[index].player_id != value->player_id) ++index;
    if (index == map.player_count) {
        aow_map_player_t *players = grow_records(map.players, index, 1, sizeof(*players));
        if (!players) { aow_map_free(&map); return false; }
        map.players = players;
        ++map.player_count;
    } else aow_free(map.players[index].name);
    map.players[index] = *value;
    if (!copy_text(&map.players[index].name, value->name)) { aow_map_free(&map); return false; }
    return commit_edit(ed, &map);
}
bool aow_editor_set_diplomacy(aow_editor_t *ed, unsigned from, unsigned to, aow_diplomacy_t relation)
{
    if (!have_map(ed) || from < 1 || from > AOW_MAP_DIPLOMACY_SLOTS ||
        to < 1 || to > AOW_MAP_DIPLOMACY_SLOTS || relation < AOW_DIPLOMACY_PEACE ||
        relation > AOW_DIPLOMACY_UNKNOWN) return false;
    size_t a = SIZE_MAX, b = SIZE_MAX;
    for (size_t i = 0; i < ed->map.player_count; ++i) {
        if (ed->map.players[i].player_id == from) a = i;
        if (ed->map.players[i].player_id == to) b = i;
    }
    if (a == SIZE_MAX || b == SIZE_MAX) return false;
    aow_map_t map;
    if (!clone_map(&map, &ed->map)) return false;
    map.players[a].diplomacy[to - 1] = relation;
    map.players[b].diplomacy[from - 1] = relation;
    return commit_edit(ed, &map);
}

static bool validation_error(char *error, size_t capacity, const char *message)
{
    if (error && capacity) snprintf(error, capacity, "%s", message);
    return false;
}
bool aow_editor_validate_map(const aow_editor_t *ed, char *error, size_t capacity)
{
    if (error && capacity) error[0] = '\0';
    if (!have_map(ed)) return validation_error(error, capacity, "No map");
    const aow_map_t *map = &ed->map;
    if (!map->title || !map->title[0]) return validation_error(error, capacity, "Missing title");
    if (!map->map_width || !map->map_height || !map->level_count || map->level_count > AOW_MAP_MAX_LEVELS)
        return validation_error(error, capacity, "Invalid dimensions or layers");
    for (size_t i = 0; i < map->level_count; ++i) {
        const aow_map_level_t *level = &map->levels[i];
        if (!level->hexes || level->width != map->map_width || level->height != map->map_height)
            return validation_error(error, capacity, "Invalid level dimensions");
    }
    if (!aow_map_hex_at(map, map->camera_x, map->camera_y, map->camera_z))
        return validation_error(error, capacity, "Invalid camera coordinates");
    bool active = false;
    for (size_t i = 0; i < map->player_count; ++i) {
        const aow_map_player_t *p = &map->players[i];
        if (p->status && !p->is_independent) active = true;
        if (!aow_map_hex_at(map, p->camera_x, p->camera_y, p->camera_level))
            return validation_error(error, capacity, "Invalid player camera");
        if (p->leader_unit_idx >= 0 && ((size_t)p->leader_unit_idx >= map->unit_count ||
            !map->units[p->leader_unit_idx].is_leader || map->units[p->leader_unit_idx].owner_player != p->player_id))
            return validation_error(error, capacity, "Invalid player leader");
    }
    if (!active) return validation_error(error, capacity, "No active player");
    for (size_t i = 0; i < map->structure_count; ++i) {
        const aow_map_structure_t *s = &map->structures[i];
        if (!aow_map_hex_at(map, s->x, s->y, s->level)) return validation_error(error, capacity, "Invalid structure coordinates");
        if (s->kind == AOW_STRUCTURE_CAVE && cave_peer(map, s) == SIZE_MAX)
            return validation_error(error, capacity, "Invalid cave link");
    }
    for (size_t i = 0; i < map->unit_count; ++i)
        if (!aow_map_hex_at(map, map->units[i].x, map->units[i].y, map->units[i].level))
            return validation_error(error, capacity, "Invalid unit coordinates");
    for (size_t i = 0; i < map->event_count; ++i)
        if (!aow_map_hex_at(map, map->events[i].x, map->events[i].y, map->events[i].level))
            return validation_error(error, capacity, "Invalid event coordinates");
    return true;
}
