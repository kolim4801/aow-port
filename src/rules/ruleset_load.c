/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "rules/aow_rules.h"

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

#define RULE_FILE_LIMIT (32u * 1024u * 1024u)
#define RULE_STORAGE_LIMIT (64u * 1024u * 1024u)
#define RULE_LIST_LIMIT (1024u * 1024u)

struct aow_ruleset_lookup {
    aow_rule_id_index_t *terrain_id, *terrain_uid, *structure_id, *structure_uid;
    aow_rule_id_index_t *unit_id, *unit_uid, *race_id, *spell_id, *item_id;
    aow_rule_id_index_t entries[];
};

static int compare_id_index(const void *a, const void *b)
{
    const aow_rule_id_index_t *x = a, *y = b;
    if (x->id != y->id) return x->id < y->id ? -1 : 1;
    return (x->index > y->index) - (x->index < y->index);
}

static bool rebuild_lookup(aow_ruleset_t *r)
{
    size_t total = 0;
    const size_t counts[] = {r->terrain_count, r->terrain_count,
        r->structure_count, r->structure_count, r->unit_count, r->unit_count,
        r->race_count, r->spell_count, r->item_count};
    for (size_t i = 0; i < sizeof counts / sizeof counts[0]; ++i) {
        if (counts[i] > SIZE_MAX - total) goto fail;
        total += counts[i];
    }
    if (total > (SIZE_MAX - sizeof(struct aow_ruleset_lookup)) / sizeof(aow_rule_id_index_t)) goto fail;
    struct aow_ruleset_lookup *lookup = aow_calloc(1, sizeof *lookup + total * sizeof *lookup->entries);
    if (!lookup) goto fail;
    size_t offset = 0;
#define MAP(field, table, count, key) do { \
    lookup->field = lookup->entries + offset; \
    for (size_t i = 0; i < r->count; ++i) \
        lookup->field[i] = (aow_rule_id_index_t){r->table[i].key, i}; \
    if (r->count > 1) qsort(lookup->field, r->count, sizeof *lookup->field, compare_id_index); \
    offset += r->count; \
} while (0)
    MAP(terrain_id, terrains, terrain_count, resource.id);
    MAP(terrain_uid, terrains, terrain_count, resource.unique_id);
    MAP(structure_id, structures, structure_count, map.resource.id);
    MAP(structure_uid, structures, structure_count, map.resource.unique_id);
    MAP(unit_id, units, unit_count, resource.id);
    MAP(unit_uid, units, unit_count, resource.unique_id);
    MAP(race_id, races, race_count, resource.id);
    MAP(spell_id, spells, spell_count, id);
    MAP(item_id, items, item_count, id);
#undef MAP
    aow_free(r->lookup); r->lookup = lookup;
    return true;
fail:
    aow_free(r->lookup); r->lookup = NULL;
    return false;
}

static size_t lookup_id(const aow_rule_id_index_t *map, size_t count, int32_t id)
{
    size_t lo = 0, hi = count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (map[mid].id < id) lo = mid + 1; else hi = mid;
    }
    return lo < count && map[lo].id == id ? map[lo].index : SIZE_MAX;
}

#define FIND_RESOURCE(name, type, table, count, prefix) \
const type *aow_ruleset_find_##name(const aow_ruleset_t *r, int32_t id, bool by_unique) \
{ \
    if (!r) return NULL; \
    if (r->lookup) { \
        size_t i = lookup_id(by_unique ? r->lookup->name##_uid : r->lookup->name##_id, r->count, id); \
        return i == SIZE_MAX ? NULL : &r->table[i]; \
    } \
    for (size_t i = 0; i < r->count; ++i) \
        if ((by_unique ? r->table[i].prefix.unique_id : r->table[i].prefix.id) == id) return &r->table[i]; \
    return NULL; \
}
FIND_RESOURCE(terrain, aow_terrain_def_t, terrains, terrain_count, resource)
FIND_RESOURCE(structure, aow_structure_def_t, structures, structure_count, map.resource)
FIND_RESOURCE(unit, aow_unit_def_t, units, unit_count, resource)
#undef FIND_RESOURCE

#define FIND_ID(name, type, table, count, key) \
const type *aow_ruleset_find_##name(const aow_ruleset_t *r, int32_t id) \
{ \
    if (!r) return NULL; \
    if (r->lookup) { \
        size_t i = lookup_id(r->lookup->name##_id, r->count, id); \
        return i == SIZE_MAX ? NULL : &r->table[i]; \
    } \
    for (size_t i = 0; i < r->count; ++i) if (r->table[i].key == id) return &r->table[i]; \
    return NULL; \
}
FIND_ID(race, aow_race_def_t, races, race_count, resource.id)
FIND_ID(spell, aow_spell_def_t, spells, spell_count, id)
FIND_ID(item, aow_item_def_t, items, item_count, id)
#undef FIND_ID

static void *rule_array(aow_ruleset_t *rules, size_t count, size_t width)
{
    size_t size;
    size_t used = aow_arena_bytes_used(&rules->storage);
    if (used > RULE_STORAGE_LIMIT || aow_mul_size_overflow(count, width, &size) ||
        size > RULE_STORAGE_LIMIT - used)
        return NULL;
    return aow_arena_alloc_zero(&rules->storage, size, _Alignof(max_align_t));
}

#define ARRAY(rules, count, type) rule_array(rules, count, sizeof(type))

static bool copy_string(aow_ruleset_t *rules, const uint8_t *bytes, size_t size,
                        const char **out)
{
    if (size >= RULE_STORAGE_LIMIT)
        return false;
    char *text = ARRAY(rules, size + 1, char);
    if (!text)
        return false;
    if (size)
        memcpy(text, bytes, size);
    *out = text;
    return true;
}

static bool read_string(aow_ruleset_t *rules, const aow_pfs_reader_t *reader,
                        int32_t id, bool lines, const char **out)
{
    aow_fmt_bytes_t view;
    if (!(lines ? aow_pfs_read_strings(reader, id, &view)
                : aow_pfs_read_string(reader, id, &view)))
        return false;
    if (!view.size) {
        *out = "";
        return true;
    }
    return copy_string(rules, view.data, view.size, out);
}

static bool open_property(const aow_pfs_reader_t *reader, int32_t id,
                          aow_reader_t *stream)
{
    aow_fmt_bytes_t view;
    if (!aow_pfs_reader_property(reader, id, &view))
        return false;
    aow_reader_init(stream, view.data, view.size);
    return true;
}

static bool integer_list(aow_ruleset_t *rules, const aow_pfs_reader_t *reader,
                         int32_t id, aow_rule_int_list_t *out)
{
    aow_reader_t stream;
    if (!open_property(reader, id, &stream))
        return true;
    int32_t marker, count;
    if (!aow_reader_read_i32(&stream, &marker) ||
        !aow_reader_read_i32(&stream, &count) || count < 0 ||
        (uint32_t)count > RULE_LIST_LIMIT)
        return false;
    if (!count)
        return true;
    int32_t *values = ARRAY(rules, (size_t)count, int32_t);
    if (!values)
        return false;
    for (int32_t i = 0; i < count;) {
        int32_t value, run = 1;
        if (!aow_reader_read_i32(&stream, &value) ||
            (value == marker && !aow_reader_read_i32(&stream, &run)) ||
            run <= 0 || run > count - i)
            return false;
        while (run--)
            values[i++] = value;
    }
    *out = (aow_rule_int_list_t){values, (size_t)count};
    return true;
}

static bool terrain_list(aow_ruleset_t *rules, const aow_pfs_reader_t *reader,
                         int32_t id, aow_rule_terrain_list_t *out)
{
    aow_reader_t stream;
    if (!open_property(reader, id, &stream))
        return true;
    uint32_t count;
    if (!aow_reader_read_u32(&stream, &count) || count > RULE_LIST_LIMIT ||
        count > aow_reader_remaining(&stream) / 2)
        return false;
    if (!count)
        return true;
    uint16_t *values = ARRAY(rules, count, uint16_t);
    if (!values)
        return false;
    for (size_t i = 0; i < count; ++i)
        if (!aow_reader_read_u16(&stream, &values[i]))
            return false;
    *out = (aow_rule_terrain_list_t){values, count};
    return true;
}

static bool image_sequence(aow_ruleset_t *rules, aow_reader_t *stream,
                           unsigned depth, const aow_image_sequence_t **out)
{
    uint32_t length;
    if (depth >= AOW_PFS_MAX_DEPTH || !aow_reader_read_u32(stream, &length) ||
        length > aow_reader_remaining(stream))
        return false;
    aow_image_sequence_t *seq = ARRAY(rules, 1, aow_image_sequence_t);
    if (!seq || !copy_string(rules, stream->data + stream->pos, length, &seq->library) ||
        !aow_reader_skip(stream, length) ||
        !aow_reader_read_u8(stream, &seq->flags) ||
        !aow_reader_read_u8(stream, &seq->frame_delay) ||
        !aow_reader_read_u8(stream, &seq->mode) ||
        !aow_reader_read_i32(stream, &seq->frame_or_count) ||
        !aow_reader_read_i32(stream, &seq->offset_x) ||
        !aow_reader_read_i32(stream, &seq->offset_y))
        return false;
    if (seq->mode == 4 || seq->mode == 5) {
        uint32_t count;
        if (!aow_reader_read_i32(stream, &seq->frame_table_param) ||
            !aow_reader_read_u32(stream, &count) || count > RULE_LIST_LIMIT ||
            count > aow_reader_remaining(stream) / 4)
            return false;
        int32_t *frames = count ? ARRAY(rules, count, int32_t) : NULL;
        if (count && !frames)
            return false;
        for (size_t i = 0; i < count; ++i)
            if (!aow_reader_read_i32(stream, &frames[i]))
                return false;
        seq->frames = (aow_rule_int_list_t){frames, count};
    }
    uint8_t overlay;
    if (!aow_reader_read_u8(stream, &overlay) ||
        (overlay && !image_sequence(rules, stream, depth + 1, &seq->overlay)))
        return false;
    *out = seq;
    return true;
}

static bool image_list(aow_ruleset_t *rules, const aow_pfs_reader_t *reader,
                       int32_t id, aow_image_list_t *out)
{
    aow_reader_t stream;
    if (!open_property(reader, id, &stream))
        return true;
    uint32_t count;
    if (!aow_reader_read_u32(&stream, &count) || count > RULE_LIST_LIMIT ||
        count > aow_reader_remaining(&stream))
        return false;
    if (!count)
        return true;
    const aow_image_sequence_t **slots = ARRAY(rules, count, aow_image_sequence_t *);
    if (!slots)
        return false;
    for (size_t i = 0; i < count; ++i) {
        uint8_t is_null;
        if (!aow_reader_read_u8(&stream, &is_null) ||
            (!is_null && !image_sequence(rules, &stream, 0, &slots[i])))
            return false;
    }
    *out = (aow_image_list_t){slots, count};
    return true;
}

static aow_rule_source_t rule_source(aow_pfs_reader_t *reader, aow_fmt_bytes_t table)
{
    uint64_t hash = aow_fnv1a64_init();
    for (size_t i = 0; i < aow_pfs_reader_count(reader); ++i) {
        int32_t id;
        size_t offset;
        aow_fmt_bytes_t view;
        if (aow_pfs_reader_entry(reader, i, &id, &offset) &&
            aow_pfs_reader_property(reader, id, &view)) {
            hash = aow_fnv1a64_update_u32_le(hash, (uint32_t)id);
            hash = aow_fnv1a64_update_u64_le(hash, view.size);
            hash = aow_fnv1a64_update(hash, view.data, view.size);
        }
    }
    return (aow_rule_source_t){table.data, table.size, hash};
}

bool aow_ability_set_contains(const aow_ability_set_t *set, int32_t id)
{
    return set && set->bits && id >= 0 && (size_t)id < set->bit_count &&
           (set->bits[(size_t)id / 8] & (1u << ((unsigned)id % 8))) != 0;
}

static bool ability_set(aow_ruleset_t *rules, aow_pfs_reader_t *reader,
                        aow_ability_set_t *out)
{
    int32_t bits;
    if (!aow_pfs_read_i32(reader, 2, &bits) || bits < 0 ||
        (uint32_t)bits > RULE_LIST_LIMIT)
        return false;
    if (bits) {
        aow_fmt_bytes_t view;
        size_t bytes = ((size_t)bits + 7) / 8;
        if (!aow_pfs_reader_property(reader, 3, &view) || view.size < bytes)
            return false;
        out->bit_count = (size_t)bits;
        out->bits = view.data;
    }
    aow_rule_int_list_t ids = {0};
    if (!integer_list(rules, reader, 49, &ids))
        return false;
    if (!ids.count)
        return true;
    aow_ability_data_t *data = ARRAY(rules, ids.count, aow_ability_data_t);
    if (!data)
        return false;
    for (size_t i = 0; i < ids.count; ++i) {
        int32_t id = ids.values[i];
        aow_fmt_bytes_t object;
        uint32_t class_id;
        if (id < 0 || id > INT32_MAX - 50 ||
            !aow_pfs_reader_property(reader, 50 + id, &object) ||
            !aow_pfs_read_created_object(reader, 50 + id, &class_id))
            return false;
        if (class_id) {
            aow_fmt_bytes_t table = {object.data + 4, object.size - 4};
            data[out->data_count++] = (aow_ability_data_t){id, class_id,
                                                       rule_source(reader, table)};
            aow_pfs_reader_pop(reader);
        }
    }
    out->data = data;
    return true;
}

static bool embedded_abilities(aow_ruleset_t *rules, aow_pfs_reader_t *reader,
                               int32_t id, aow_ability_set_t *out)
{
    bool present;
    if (!aow_pfs_read_child_object(reader, id, &present))
        return false;
    if (!present)
        return true;
    bool ok = ability_set(rules, reader, out);
    aow_pfs_reader_pop(reader);
    return ok;
}

static bool byte_as_int(const aow_pfs_reader_t *reader, int32_t id, int32_t *out)
{
    uint8_t value;
    if (!aow_pfs_read_u8(reader, id, &value))
        return false;
    *out = value;
    return true;
}

#define INT(id, field) aow_pfs_read_i32(reader, id, &(field))
#define BYTE(id, field) aow_pfs_read_u8(reader, id, &(field))
#define SMALL(id, field) byte_as_int(reader, id, &(field))
#define BOOL(id, field) aow_pfs_read_bool(reader, id, &(field))
#define STRING(id, field) read_string(rules, reader, id, false, &(field))
#define LINES(id, field) read_string(rules, reader, id, true, &(field))
#define INTS(id, field) integer_list(rules, reader, id, &(field))
#define IMAGES(id, field) image_list(rules, reader, id, &(field))
#define ABILITIES(id, field) embedded_abilities(rules, reader, id, &(field))

static bool resource_fields(aow_pfs_reader_t *reader, aow_resource_def_t *out)
{
    return INT(1, out->unique_id) && INT(2, out->group_id) && INT(3, out->index);
}

static bool stat_bytes(aow_pfs_reader_t *reader, int32_t first, aow_unit_stats_t *stats)
{
    return SMALL(first, stats->attack) && SMALL(first + 1, stats->defense) &&
           SMALL(first + 2, stats->damage) && SMALL(first + 3, stats->hp) &&
           SMALL(first + 4, stats->mp) && SMALL(first + 5, stats->resistance);
}

static bool read_race(aow_ruleset_t *rules, aow_pfs_reader_t *reader, aow_race_def_t *out)
{
    out->city_growth = out->gold_modifier = out->mana_modifier = AOW_RULE_UNKNOWN;
    return resource_fields(reader, &out->resource) &&
           STRING(5, out->name) && STRING(6, out->plural) &&
           STRING(7, out->adjective) && STRING(8, out->library) &&
           SMALL(9, out->alignment) && INTS(10, out->diplomatic_relations) &&
           INTS(11, out->parameters) && INT(12, out->parameter) &&
           LINES(13, out->description);
}

static bool read_ability(aow_ruleset_t *rules, aow_pfs_reader_t *reader,
                         aow_ability_def_t *out)
{
    out->type = out->value = out->damage_type = AOW_RULE_UNKNOWN;
    return LINES(5, out->description) && INT(6, out->cost) &&
           IMAGES(8, out->images) && aow_pfs_read_u16(reader, 9, &out->flags);
}

static bool read_spell(aow_ruleset_t *rules, aow_pfs_reader_t *reader, aow_spell_def_t *out)
{
    aow_fmt_bytes_t view;
    out->category = out->power = out->damage = out->target_mask = AOW_RULE_UNKNOWN;
    out->research_cost = 1;
    return LINES(10, out->description) && IMAGES(12, out->images) &&
           INT(13, out->cast_cost) && INT(14, out->upkeep) &&
           (!aow_pfs_reader_property(reader, 15, &view) || INT(15, out->research_cost)) &&
           SMALL(16, out->sphere) && SMALL(17, out->tier);
}

static bool read_unit(aow_ruleset_t *rules, aow_pfs_reader_t *reader, aow_unit_def_t *out)
{
    out->mana_cost = out->vision = out->movement_flags = out->sprite_index = AOW_RULE_UNKNOWN;
    if (!resource_fields(reader, &out->resource) ||
        !INT(8, out->gfx_id) || !STRING(10, out->name) || !STRING(11, out->race_prefix) ||
        !SMALL(12, out->alignment) || !SMALL(13, out->race_id) ||
        !stat_bytes(reader, 14, &out->stats) || !SMALL(20, out->tier) ||
        !BYTE(21, out->type) || !BYTE(22, out->rank_behavior) ||
        !BYTE(23, out->gender) || !BYTE(24, out->transport_capacity) ||
        !ABILITIES(25, out->abilities) || !LINES(26, out->description) ||
        !INT(27, out->gold_cost) || !BYTE(28, out->size) || !BYTE(29, out->rank_flag) ||
        !ABILITIES(30, out->silver_abilities) || !ABILITIES(31, out->gold_abilities))
        return false;
    out->upkeep = (out->tier + 1) * 2;
    return true;
}

static bool read_hero_resource(aow_ruleset_t *rules, aow_pfs_reader_t *reader,
                                aow_hero_resource_def_t *out)
{
    if (!resource_fields(reader, &out->resource) ||
        !INT(8, out->gfx_id) || !STRING(10, out->name) ||
        !SMALL(11, out->race_id) || !BYTE(12, out->type) ||
        !SMALL(13, out->alignment) || !BOOL(14, out->flag) ||
        !stat_bytes(reader, 15, &out->stats) || !ABILITIES(29, out->abilities) ||
        !INT(30, out->gold_cost))
        return false;
    if (out->alignment > AOW_ALIGN_NONE)
        out->alignment = AOW_ALIGN_NEUTRAL;
    return true;
}

static bool read_hero(aow_ruleset_t *rules, aow_pfs_reader_t *reader, aow_hero_def_t *out)
{
    aow_fmt_bytes_t view;
    out->library_id = -1;
    out->portrait_index = AOW_RULE_UNKNOWN;
    out->base_stats = (aow_unit_stats_t){AOW_RULE_UNKNOWN, AOW_RULE_UNKNOWN,
        AOW_RULE_UNKNOWN, AOW_RULE_UNKNOWN, AOW_RULE_UNKNOWN, AOW_RULE_UNKNOWN};
    return ability_set(rules, reader, &out->abilities) &&
           INT(7, out->face_id) && INT(8, out->resource_id) &&
           STRING(10, out->name) && STRING(11, out->nickname) &&
           SMALL(12, out->race_id) && BYTE(13, out->casting_points) &&
           BYTE(15, out->gender) && stat_bytes(reader, 16, &out->bonuses) &&
           BYTE(22, out->level) && INT(24, out->xp) &&
           (!aow_pfs_reader_property(reader, 35, &view) || INT(35, out->library_id));
}

static bool read_item(aow_ruleset_t *rules, aow_pfs_reader_t *reader, aow_item_def_t *out)
{
    aow_fmt_bytes_t view;
    out->library_id = -1;
    out->icon_index = AOW_RULE_UNKNOWN;
    return ability_set(rules, reader, &out->abilities) && INT(7, out->gfx_id) &&
           STRING(8, out->name) && STRING(9, out->secondary_name) &&
           BYTE(10, out->availability) && SMALL(11, out->bonuses.attack) &&
           SMALL(12, out->bonuses.defense) && SMALL(13, out->bonuses.damage) &&
           SMALL(14, out->bonuses.resistance) && SMALL(15, out->slot) &&
           BOOL(16, out->flag) && INT(17, out->parameter) &&
           STRING(18, out->description) && INT(19, out->gold_cost) &&
           (!aow_pfs_reader_property(reader, 21, &view) || INT(21, out->library_id));
}

static bool read_gfx(aow_ruleset_t *rules, aow_pfs_reader_t *reader, aow_gfx_def_t *out)
{
    if (!resource_fields(reader, &out->resource))
        return false;
    switch (out->resource.class_id) {
    case 0x20210:
        return IMAGES(5, out->images) && STRING(6, out->library) &&
               STRING(7, out->name) && INT(8, out->sprite_index) && BYTE(10, out->type);
    case 0x20269:
        return STRING(6, out->library) && INT(7, out->sprite_index) &&
               BYTE(8, out->type) && BOOL(9, out->flag);
    case 0x20270:
        return STRING(5, out->library) && INT(6, out->sprite_index) && BOOL(7, out->flag);
    default:
        return false;
    }
}

static bool read_text(aow_ruleset_t *rules, aow_pfs_reader_t *reader, aow_rule_text_def_t *out)
{
    return resource_fields(reader, &out->resource) && INT(9, out->text_id) &&
           LINES(10, out->body) && STRING(11, out->title);
}

static bool read_map_object(aow_ruleset_t *rules, aow_pfs_reader_t *reader,
                            aow_terrain_def_t *out)
{
    aow_fmt_bytes_t view;
    bool secondary;
    /* Some map objects store an inline ILB in property 8. Its bytes are
     * retained in the resource source, with no sequence list to decode. */
    bool inline_ilb = aow_pfs_reader_property(reader, 8, &view) &&
                      view.size >= 16 && !memcmp(view.data, "\004ILB\0", 5);
    if (inline_ilb) {
        aow_ilb_t library;
        if (!aow_ilb_load(view.data, view.size, &library))
            return false;
        aow_ilb_free(&library);
    }
    out->priority = 26;
    out->terrain_class = out->movement_cost = AOW_RULE_UNKNOWN;
    return resource_fields(reader, &out->resource) && INT(4, out->flags) &&
           (!aow_pfs_reader_property(reader, 5, &view) || BYTE(5, out->priority)) &&
           STRING(6, out->label) && terrain_list(rules, reader, 7, &out->terrains) &&
           (inline_ilb || IMAGES(8, out->images)) && BOOL(9, secondary) &&
           (!secondary || IMAGES(10, out->secondary_images));
}

static bool read_terrain(aow_ruleset_t *rules, aow_pfs_reader_t *reader,
                         aow_terrain_def_t *out)
{
    return read_map_object(rules, reader, out) &&
           (out->resource.class_id != 0x20167 ||
            (BYTE(17, out->category) && BYTE(18, out->variant) &&
             INT(20, out->terrain_class)));
}

static bool read_structure(aow_ruleset_t *rules, aow_pfs_reader_t *reader,
                            aow_structure_def_t *out)
{
    return read_map_object(rules, reader, &out->map) &&
           BOOL(20, out->flag) && STRING(21, out->name) &&
           LINES(22, out->description) && INT(23, out->variant_index) &&
           INTS(28, out->garrison) && INTS(18, out->production) &&
           INTS(25, out->exploration) && INTS(30, out->prisoners);
}

static bool read_combat_resource(aow_ruleset_t *rules, aow_pfs_reader_t *reader,
                                  aow_combat_resource_def_t *out)
{
    switch (out->map.resource.class_id) {
    case 0x220501: case 0x22051F: case 0x22050B: case 0x220598:
        out->map.kind = AOW_MAP_GROUND;
        break;
    case 0x220503:
        out->map.kind = AOW_MAP_ROAD;
        break;
    case 0x220167: case 0x220137:
        out->map.kind = AOW_MAP_TERRAIN;
        break;
    case 0x220505: case 0x220507: case 0x220513: case 0x22051D:
        out->map.kind = AOW_MAP_STRUCTURE;
        break;
    default:
        out->map.kind = AOW_MAP_OVERLAY;
        break;
    }
    return read_map_object(rules, reader, &out->map) &&
           (out->map.resource.class_id != 0x220167 ||
            (BYTE(20, out->defense) && BYTE(21, out->parameter) &&
             BYTE(22, out->variant) && BOOL(23, out->flag)));
}

static bool map_kind(uint32_t class_id, aow_map_resource_kind_t *out)
{
    switch (class_id) {
    case 0x20153: case 0x20558: case 0x20171: case 0x2073E:
        *out = AOW_MAP_GROUND;
        return true;
    case 0x20167: case 0x20169: case 0x2016B:
        *out = AOW_MAP_TERRAIN;
        return true;
    case 0x10154: case 0x10155: case 0x2009D: case 0x203AF: case 0x2036B:
    case 0x21240: case 0x2077F: case 0x2039F: case 0x20394: case 0x20392:
    case 0x203BF: case 0x2056C: case 0x21243: case 0x2056E:
        *out = AOW_MAP_OVERLAY;
        return true;
    case 0x20165:
        *out = AOW_MAP_ROAD;
        return true;
    case 0x20175: case 0x2087B:
        *out = AOW_MAP_BRIDGE;
        return true;
    case 0x20109:
        *out = AOW_MAP_CITY;
        return true;
    case 0x2019B: case 0x20372: case 0x204AF: case 0x203DF: case 0x204B4:
    case 0x204CF: case 0x2094F:
        *out = AOW_MAP_NODE;
        return true;
    case 0x2037B:
        *out = AOW_MAP_MINE;
        return true;
    case 0x203C2: case 0x2039B: case 0x2038F: case 0x2032B: case 0x2032F:
    case 0x2030B: case 0x2043F: case 0x2089F:
        *out = AOW_MAP_EXPLORATION;
        return true;
    case 0x2034B: case 0x203BB: case 0x20107: case 0x2036F: case 0x2037F:
    case 0x2092F: case 0x204BF: case 0x20105: case 0x20101: case 0x20131:
    case 0x20234: case 0x2030D: case 0x2023E: case 0x20236: case 0x2023B:
    case 0x2024C: case 0x20103: case 0x2089D: case 0x2063F: case 0x2089B:
        *out = AOW_MAP_STRUCTURE;
        return true;
    default:
        return false;
    }
}

static bool resource_entry(aow_pfs_reader_t *reader, size_t index,
                           int32_t *id, uint32_t *class_id, aow_fmt_bytes_t *table)
{
    size_t offset;
    aow_reader_t stream;
    if (!aow_pfs_reader_entry(reader, index, id, &offset) ||
        !open_property(reader, *id, &stream) ||
        !aow_reader_read_u32(&stream, class_id))
        return false;
    *table = (aow_fmt_bytes_t){stream.data + stream.pos, aow_reader_remaining(&stream)};
    return true;
}

static bool read_map_list(aow_ruleset_t *rules, aow_pfs_reader_t *reader)
{
    bool present;
    if (!aow_pfs_read_children_list(reader, 1, &present))
        return false;
    if (!present)
        return true;

    size_t terrains = 0, structures = 0;
    size_t count = aow_pfs_reader_count(reader);
    for (size_t i = 0; i < count; ++i) {
        int32_t id;
        uint32_t class_id;
        aow_fmt_bytes_t table;
        aow_map_resource_kind_t kind;
        if (!resource_entry(reader, i, &id, &class_id, &table))
            return false;
        if (!class_id)
            continue;
        if (!map_kind(class_id, &kind))
            return false;
        if (kind < AOW_MAP_STRUCTURE)
            ++terrains;
        else
            ++structures;
    }
    if (terrains && !(rules->terrains = ARRAY(rules, terrains, aow_terrain_def_t)))
        return false;
    if (structures && !(rules->structures = ARRAY(rules, structures, aow_structure_def_t)))
        return false;

    for (size_t i = 0; i < count; ++i) {
        int32_t id;
        uint32_t class_id;
        aow_fmt_bytes_t table;
        aow_map_resource_kind_t kind;
        if (!resource_entry(reader, i, &id, &class_id, &table))
            return false;
        if (!class_id)
            continue;
        if (!map_kind(class_id, &kind) || !aow_pfs_reader_push(reader, table.data, table.size))
            return false;
        aow_structure_def_t *structure = NULL;
        aow_terrain_def_t *map;
        if (kind < AOW_MAP_STRUCTURE)
            map = &rules->terrains[rules->terrain_count++];
        else {
            structure = &rules->structures[rules->structure_count++];
            map = &structure->map;
        }
        map->kind = kind;
        map->resource = (aow_resource_def_t){.id = id, .class_id = class_id,
                                           .source = rule_source(reader, table)};
        if (!(structure ? read_structure(rules, reader, structure)
                        : read_terrain(rules, reader, map)))
            return false;
        aow_pfs_reader_pop(reader);
    }
    return aow_pfs_reader_pop(reader);
}

/* Typed readers share enumeration, class validation and source initialization. */
#define CHILD_TABLES(X) \
    X(RACE, races, race, 0x20201, resource, read_race) \
    X(UNIT, units, unit, 0x20212, resource, read_unit) \
    X(UNIT_GFX, unit_gfx, unit_gfx, 0x20210, resource, read_gfx) \
    X(HERO_RESOURCE, hero_resources, hero_resource, 0x20231, resource, read_hero_resource) \
    X(ITEM_GFX, item_gfx, item_gfx, 0x20269, resource, read_gfx) \
    X(FACE_GFX, face_gfx, face_gfx, 0x20270, resource, read_gfx) \
    X(COMBAT, combat_resources, combat_resource, 0, map.resource, read_combat_resource) \
    X(TEXT, texts, text, 0x2029A, resource, read_text) \
    X(HERO, heroes, hero, 0x20230, , read_hero) \
    X(ITEM, items, item, 0x20268, , read_item)

#define TABLE_ENUM(kind, table, count, class_id, resource, read) RULE_##kind,
typedef enum {
    CHILD_TABLES(TABLE_ENUM)
    RULE_ABILITY, RULE_SPELL
} rule_table_t;
#undef TABLE_ENUM

static bool reserve_table(aow_ruleset_t *rules, rule_table_t kind, size_t count)
{
    if (!count)
        return true;
    switch (kind) {
#define RESERVE(kind, table, count_field, class_id, resource, read) \
    case RULE_##kind: \
        rules->table = rule_array(rules, count, sizeof *rules->table); \
        return rules->table != NULL;
    CHILD_TABLES(RESERVE)
    RESERVE(ABILITY, abilities, ability, 0, , read_ability)
    RESERVE(SPELL, spells, spell, 0, , read_spell)
#undef RESERVE
    }
    return false;
}

static bool decode_child(aow_ruleset_t *rules, aow_pfs_reader_t *reader,
                         rule_table_t kind, int32_t id, uint32_t class_id,
                         aow_fmt_bytes_t table)
{
    switch (kind) {
#define SET_SOURCE(out) ((out).id = id, (out).source = rule_source(reader, table))
#define WITH_RESOURCE(out, resource) \
    (SET_SOURCE((out).resource), (out).resource.class_id = class_id)
#define WITHOUT_RESOURCE(out, resource) SET_SOURCE(out)
#define DECODE(kind, member, count, expected, resource, read, initialize) \
    case RULE_##kind: \
        if ((expected) ? class_id != (expected) : (class_id >> 16) != 0x22) \
            return false; \
        initialize(rules->member[rules->count##_count], resource); \
        return read(rules, reader, &rules->member[rules->count##_count++]);
#define DECODE_RESOURCE(kind, member, count, expected, resource, read) \
    DECODE(kind, member, count, expected, resource, read, WITH_RESOURCE)
#define DECODE_LIBRARY(kind, member, count, expected, resource, read) \
    DECODE(kind, member, count, expected, resource, read, WITHOUT_RESOURCE)
    DECODE_RESOURCE(RACE, races, race, 0x20201, resource, read_race)
    DECODE_RESOURCE(UNIT, units, unit, 0x20212, resource, read_unit)
    DECODE_RESOURCE(UNIT_GFX, unit_gfx, unit_gfx, 0x20210, resource, read_gfx)
    DECODE_RESOURCE(HERO_RESOURCE, hero_resources, hero_resource, 0x20231, resource, read_hero_resource)
    DECODE_RESOURCE(ITEM_GFX, item_gfx, item_gfx, 0x20269, resource, read_gfx)
    DECODE_RESOURCE(FACE_GFX, face_gfx, face_gfx, 0x20270, resource, read_gfx)
    DECODE_RESOURCE(COMBAT, combat_resources, combat_resource, 0, map.resource, read_combat_resource)
    DECODE_RESOURCE(TEXT, texts, text, 0x2029A, resource, read_text)
    DECODE_LIBRARY(HERO, heroes, hero, 0x20230, , read_hero)
    DECODE_LIBRARY(ITEM, items, item, 0x20268, , read_item)
#undef DECODE_LIBRARY
#undef DECODE_RESOURCE
#undef DECODE
#undef WITHOUT_RESOURCE
#undef WITH_RESOURCE
#undef SET_SOURCE
    default:
        return false;
    }
}

#undef CHILD_TABLES

static bool read_container(aow_ruleset_t *rules, aow_pfs_reader_t *reader, rule_table_t kind)
{
    if ((kind == RULE_HERO && !INT(21, rules->next_hero_id)) ||
        (kind == RULE_ITEM && !INT(21, rules->next_item_id)))
        return false;

    bool inline_objects = kind == RULE_ABILITY || kind == RULE_SPELL;
    if (!inline_objects) {
        bool present;
        if (!aow_pfs_read_children_list(reader, 1, &present))
            return false;
        if (!present)
            return true;
    }
    size_t count = aow_pfs_reader_count(reader);
    if (!reserve_table(rules, kind, count))
        return false;
    for (size_t i = 0; i < count; ++i) {
        int32_t id;
        aow_fmt_bytes_t table;
        bool ok;
        if (inline_objects) {
            size_t offset;
            if (!aow_pfs_reader_entry(reader, i, &id, &offset))
                return false;
            if (id < 10)
                continue;
            if (!aow_pfs_reader_property(reader, id, &table) ||
                !aow_pfs_reader_push(reader, table.data, table.size))
                return false;
            if (kind == RULE_ABILITY) {
                aow_ability_def_t *ability = &rules->abilities[rules->ability_count++];
                ability->id = id - 10;
                ability->source = rule_source(reader, table);
                ok = read_ability(rules, reader, ability);
            } else {
                aow_spell_def_t *spell = &rules->spells[rules->spell_count++];
                spell->id = id - 10;
                spell->source = rule_source(reader, table);
                ok = read_spell(rules, reader, spell);
            }
        } else {
            uint32_t class_id;
            if (!resource_entry(reader, i, &id, &class_id, &table))
                return false;
            if (!class_id)
                continue;
            if (!aow_pfs_reader_push(reader, table.data, table.size))
                return false;
            ok = decode_child(rules, reader, kind, id, class_id, table);
        }
        if (!ok)
            return false;
        aow_pfs_reader_pop(reader);
    }
    return inline_objects || aow_pfs_reader_pop(reader);
}

static const struct {
    const char *path;
    rule_table_t kind;
    int32_t inline_id;
} rule_files[] = {
    {"Release/Ability.pfs", RULE_ABILITY, 0x6F},
    {"Release/Spells.pfs", RULE_SPELL, 0x70},
    {"Release/Unitres.pfs", RULE_UNIT, 0x71},
    {"Release/Unitgfx.pfs", RULE_UNIT_GFX, 0x72},
    {"Release/HERORES.PFS", RULE_HERO_RESOURCE, 0x73},
    {"Release/ITEMGFX.PFS", RULE_ITEM_GFX, 0x74},
    {"Release/FACERES.PFS", RULE_FACE_GFX, 0x75},
    {"Release/comb_res.pfs", RULE_COMBAT, 0x76},
    {"Release/TEXT.pfs", RULE_TEXT, 0x77},
    {"Release/HEROES.PFS", RULE_HERO, 0},
    {"Release/ITEMS.PFS", RULE_ITEM, 0},
};

static bool read_rule_file(aow_ruleset_t *rules, const aow_vfs_t *vfs, const char *path,
                           aow_fmt_bytes_t *file)
{
    uint8_t *bytes;
    size_t size;
    unsigned layer;
    if (!aow_vfs_read_file(vfs, path, RULE_FILE_LIMIT, &bytes, &size, &layer))
        return false;
    uint8_t *copy = ARRAY(rules, size, uint8_t);
    if (copy && size)
        memcpy(copy, bytes, size);
    aow_free(bytes);
    if (!copy)
        return false;
    *file = (aow_fmt_bytes_t){copy, size};
    rules->mod_delta.source_overrides += layer != 0;
    return true;
}

static bool load_pfs(aow_ruleset_t *rules, const aow_vfs_t *vfs, size_t index)
{
    aow_fmt_bytes_t file;
    if (!read_rule_file(rules, vfs, rule_files[index].path, &file) ||
        (rule_files[index].inline_id && !aow_pfs_verify_crc_file(file.data, file.size, &file)))
        return false;

    if (file.size >= 4 && memcmp(file.data, "\x01\0\0", 3) == 0) {
        file.data += 3;
        file.size -= 3;
    }
    aow_pfs_reader_t reader;
    if (!aow_pfs_reader_init(&reader, file.data, file.size))
        return false;
    bool ok = read_container(rules, &reader, rule_files[index].kind);
    aow_pfs_reader_destroy(&reader);
    return ok;
}

static bool read_hss(aow_ruleset_t *rules, const aow_vfs_t *vfs, aow_pfs_reader_t *reader,
                     const uint8_t *header)
{
    uint8_t mode;
    bool present;
    if (!BYTE(2, mode) || !STRING(4, rules->name) ||
        (!*rules->name && !copy_string(rules, header + 10, header[9], &rules->name)) ||
        !IMAGES(18, rules->effects) || !aow_pfs_read_child_object(reader, 5, &present))
        return false;
    if (present && (!read_map_list(rules, reader) || !aow_pfs_reader_pop(reader)))
        return false;
    if (!aow_pfs_read_child_object(reader, 10, &present))
        return false;
    if (present && (!read_container(rules, reader, RULE_RACE) || !aow_pfs_reader_pop(reader)))
        return false;

    /* Release also sets bit 2 in the root container flags. Inline tables
     * distinguish an embedded ruleset from the sibling-file release. */
    bool embedded = false;
    aow_fmt_bytes_t view;
    for (size_t i = 0; i < sizeof rule_files / sizeof *rule_files; ++i) {
        int32_t id = rule_files[i].inline_id;
        if ((mode & 0x04) && id && aow_pfs_reader_property(reader, id, &view)) {
            embedded = true;
            break;
        }
    }
    for (size_t i = 0; i < sizeof rule_files / sizeof *rule_files; ++i) {
        int32_t id = rule_files[i].inline_id;
        if (embedded && id) {
            if (!aow_pfs_read_child_object(reader, id, &present))
                return false;
            if (present && (!read_container(rules, reader, rule_files[i].kind) ||
                            !aow_pfs_reader_pop(reader)))
                return false;
        } else if (!load_pfs(rules, vfs, i)) {
            return false;
        }
    }
    return true;
}

static bool load_hss(aow_ruleset_t *rules, const aow_vfs_t *vfs)
{
    aow_fmt_bytes_t file, stream;
    if (!read_rule_file(rules, vfs, "Release/Release.hss", &file) ||
        !aow_pfs_verify_single_crc(file.data, file.size, &stream) ||
        stream.data - file.data != 52 || stream.size < 4 ||
        memcmp(file.data + 4, "\x04HSS\0", 5) != 0 || file.data[9] > 40 ||
        memcmp(stream.data, "\x01\0\0", 3) != 0)
        return false;
    aow_pfs_reader_t reader;
    if (!aow_pfs_reader_init(&reader, stream.data + 3, stream.size - 3))
        return false;
    bool ok = read_hss(rules, vfs, &reader, file.data);
    aow_pfs_reader_destroy(&reader);
    return ok;
}

static bool link_ruleset(aow_ruleset_t *rules)
{
    for (size_t i = 0; i < rules->unit_count; ++i)
        for (size_t j = 0; j < rules->unit_gfx_count; ++j)
            if (rules->units[i].gfx_id == rules->unit_gfx[j].resource.id) {
                rules->units[i].library = rules->unit_gfx[j].library;
                rules->units[i].sprite_index = rules->unit_gfx[j].sprite_index;
                break;
            }
    for (size_t i = 0; i < rules->item_count; ++i)
        for (size_t j = 0; j < rules->item_gfx_count; ++j)
            if (rules->items[i].gfx_id == rules->item_gfx[j].resource.id) {
                rules->items[i].library = rules->item_gfx[j].library;
                rules->items[i].icon_index = rules->item_gfx[j].sprite_index;
                break;
            }
    for (size_t i = 0; i < rules->hero_count; ++i) {
        aow_hero_def_t *hero = &rules->heroes[i];
        for (size_t j = 0; j < rules->face_gfx_count; ++j)
            if (hero->face_id == rules->face_gfx[j].resource.id) {
                hero->portrait_library = rules->face_gfx[j].library;
                hero->portrait_index = rules->face_gfx[j].sprite_index;
                break;
            }
        for (size_t j = 0; j < rules->hero_resource_count; ++j)
            if (hero->resource_id == rules->hero_resources[j].resource.id) {
                hero->base_stats = rules->hero_resources[j].stats;
                break;
            }
    }
    for (size_t i = 0; i < rules->race_count; ++i) {
        aow_race_def_t *race = &rules->races[i];
        size_t units = 0, heroes = 0;
        for (size_t j = 0; j < rules->unit_count; ++j)
            units += rules->units[j].race_id == race->resource.id;
        for (size_t j = 0; j < rules->hero_count; ++j)
            heroes += rules->heroes[j].race_id == race->resource.id;
        int32_t *up = units ? ARRAY(rules, units, int32_t) : NULL;
        int32_t *hp = heroes ? ARRAY(rules, heroes, int32_t) : NULL;
        if ((units && !up) || (heroes && !hp)) return false;
        units = heroes = 0;
        for (size_t j = 0; j < rules->unit_count; ++j)
            if (rules->units[j].race_id == race->resource.id && up) up[units++] = rules->units[j].resource.id;
        for (size_t j = 0; j < rules->hero_count; ++j)
            if (rules->heroes[j].race_id == race->resource.id && hp) hp[heroes++] = rules->heroes[j].id;
        race->unit_pool = (aow_rule_int_list_t){up, units};
        race->hero_pool = (aow_rule_int_list_t){hp, heroes};
    }
    return true;
}

static void hash_num(uint64_t *h, uint64_t v)
{
    for (unsigned i = 0; i < 8; ++i) { *h ^= (uint8_t)v; *h *= UINT64_C(1099511628211); v >>= 8; }
}
static void hash_bytes(uint64_t *h, const void *data, size_t size)
{
    const uint8_t *p = data;
    hash_num(h, size);
    for (size_t i = 0; i < size; ++i) { *h ^= p[i]; *h *= UINT64_C(1099511628211); }
}
static void hash_string(uint64_t *h, const char *s)
{
    hash_num(h, s != NULL);
    if (s) hash_bytes(h, s, strlen(s));
}
#define H(x) hash_num(h, (uint64_t)(x))
#define S(x) hash_string(h, (x))
static void hash_source(uint64_t *h, aow_rule_source_t s) { hash_bytes(h, s.data, s.size); H(s.property_hash); }
static void hash_resource(uint64_t *h, aow_resource_def_t r)
{ H(r.id); H(r.unique_id); H(r.group_id); H(r.index); H(r.class_id); hash_source(h, r.source); }
static void hash_stats(uint64_t *h, aow_unit_stats_t s)
{ H(s.hp); H(s.mp); H(s.attack); H(s.defense); H(s.damage); H(s.resistance); }
static void hash_ints(uint64_t *h, aow_rule_int_list_t l)
{ H(l.count); for (size_t i = 0; i < l.count; ++i) H(l.values[i]); }
static void hash_abilities(uint64_t *h, aow_ability_set_t a)
{
    H(a.bit_count); hash_bytes(h, a.bits, a.bit_count / 8 + (a.bit_count % 8 != 0)); H(a.data_count);
    for (size_t i = 0; i < a.data_count; ++i) { H(a.data[i].id); H(a.data[i].class_id); hash_source(h, a.data[i].source); }
}
static void hash_sequence(uint64_t *h, const aow_image_sequence_t *s)
{
    H(s != NULL); if (!s) return;
    S(s->library); H(s->flags); H(s->frame_delay); H(s->mode); H(s->frame_or_count);
    H(s->offset_x); H(s->offset_y); H(s->frame_table_param); hash_ints(h, s->frames);
    hash_sequence(h, s->overlay);
}
static void hash_images(uint64_t *h, aow_image_list_t l)
{ H(l.count); for (size_t i = 0; i < l.count; ++i) hash_sequence(h, l.slots[i]); }
static void hash_terrain(uint64_t *h, const aow_terrain_def_t *t)
{
    hash_resource(h, t->resource); H(t->kind); H(t->flags); H(t->terrain_class); H(t->movement_cost);
    H(t->priority); H(t->category); H(t->variant); S(t->label); H(t->terrains.count);
    for (size_t i = 0; i < t->terrains.count; ++i) H(t->terrains.values[i]);
    hash_images(h, t->images); hash_images(h, t->secondary_images);
}
static void hash_gfx(uint64_t *h, const aow_gfx_def_t *g)
{ hash_resource(h, g->resource); S(g->name); S(g->library); H(g->sprite_index); H(g->type); H(g->flag); hash_images(h, g->images); }
uint64_t aow_ruleset_compute_hash(const aow_ruleset_t *r)
{
    if (!r) return 0;
    uint64_t value = UINT64_C(14695981039346656037), *h = &value;
    H(r->bugfix_flags.fix_mapviewer_showscene_crash); H(r->bugfix_flags.fix_ai_blocked_gate_freeze);
    H(r->bugfix_flags.fix_simturn_combat_spell_desync); H(r->bugfix_flags.vanilla_rules);
    S(r->name); H(r->next_hero_id); H(r->next_item_id);
    H(r->race_count); for (size_t i=0;i<r->race_count;++i) { const aow_race_def_t *p=&r->races[i]; hash_resource(h,p->resource); S(p->name); S(p->plural); S(p->adjective); S(p->library); S(p->description); H(p->alignment); H(p->city_growth); H(p->gold_modifier); H(p->mana_modifier); H(p->parameter); hash_ints(h,p->diplomatic_relations); hash_ints(h,p->parameters); hash_ints(h,p->terrain_preferences); hash_ints(h,p->unit_pool); hash_ints(h,p->hero_pool); }
    H(r->ability_count); for(size_t i=0;i<r->ability_count;++i) { const aow_ability_def_t *p=&r->abilities[i]; H(p->id); H(p->type); H(p->value); H(p->cost); H(p->damage_type); H(p->flags); S(p->description); hash_images(h,p->images); hash_source(h,p->source); }
    H(r->unit_count); for(size_t i=0;i<r->unit_count;++i) { const aow_unit_def_t *p=&r->units[i]; hash_resource(h,p->resource); S(p->name); S(p->race_prefix); S(p->description); H(p->race_id); H(p->alignment); H(p->tier); H(p->gold_cost); H(p->mana_cost); H(p->upkeep); H(p->vision); H(p->movement_flags); H(p->gfx_id); H(p->sprite_index); S(p->library); H(p->type); H(p->rank_behavior); H(p->gender); H(p->transport_capacity); H(p->size); H(p->rank_flag); hash_stats(h,p->stats); hash_abilities(h,p->abilities); hash_abilities(h,p->silver_abilities); hash_abilities(h,p->gold_abilities); }
    H(r->spell_count); for(size_t i=0;i<r->spell_count;++i) { const aow_spell_def_t *p=&r->spells[i]; H(p->id); H(p->sphere); H(p->tier); H(p->category); H(p->research_cost); H(p->cast_cost); H(p->upkeep); H(p->power); H(p->damage); H(p->target_mask); S(p->description); hash_images(h,p->images); hash_source(h,p->source); }
    H(r->item_count); for(size_t i=0;i<r->item_count;++i) { const aow_item_def_t *p=&r->items[i]; H(p->id); H(p->library_id); H(p->gfx_id); H(p->slot); H(p->gold_cost); H(p->parameter); H(p->icon_index); H(p->availability); H(p->flag); S(p->name); S(p->secondary_name); S(p->description); S(p->library); hash_stats(h,p->bonuses); hash_abilities(h,p->abilities); hash_source(h,p->source); }
    H(r->hero_count); for(size_t i=0;i<r->hero_count;++i) { const aow_hero_def_t *p=&r->heroes[i]; H(p->id); H(p->library_id); H(p->race_id); H(p->resource_id); H(p->face_id); H(p->portrait_index); H(p->xp); S(p->name); S(p->nickname); S(p->portrait_library); H(p->level); H(p->casting_points); H(p->gender); hash_stats(h,p->base_stats); hash_stats(h,p->bonuses); hash_abilities(h,p->abilities); hash_ints(h,p->spheres); hash_source(h,p->source); }
    H(r->hero_resource_count); for(size_t i=0;i<r->hero_resource_count;++i) { const aow_hero_resource_def_t *p=&r->hero_resources[i]; hash_resource(h,p->resource); S(p->name); H(p->race_id); H(p->gfx_id); H(p->alignment); H(p->gold_cost); H(p->type); H(p->flag); hash_stats(h,p->stats); hash_abilities(h,p->abilities); }
    H(r->terrain_count); for(size_t i=0;i<r->terrain_count;++i) hash_terrain(h,&r->terrains[i]);
    H(r->structure_count); for(size_t i=0;i<r->structure_count;++i) { const aow_structure_def_t *p=&r->structures[i]; hash_terrain(h,&p->map); S(p->name); S(p->description); H(p->flag); H(p->variant_index); hash_ints(h,p->garrison); hash_ints(h,p->production); hash_ints(h,p->exploration); hash_ints(h,p->prisoners); }
    H(r->unit_gfx_count); for(size_t i=0;i<r->unit_gfx_count;++i) hash_gfx(h,&r->unit_gfx[i]);
    H(r->face_gfx_count); for(size_t i=0;i<r->face_gfx_count;++i) hash_gfx(h,&r->face_gfx[i]);
    H(r->item_gfx_count); for(size_t i=0;i<r->item_gfx_count;++i) hash_gfx(h,&r->item_gfx[i]);
    H(r->combat_resource_count); for(size_t i=0;i<r->combat_resource_count;++i) { const aow_combat_resource_def_t *p=&r->combat_resources[i]; hash_terrain(h,&p->map); H(p->defense); H(p->parameter); H(p->variant); H(p->flag); }
    H(r->text_count); for(size_t i=0;i<r->text_count;++i) { const aow_rule_text_def_t *p=&r->texts[i]; hash_resource(h,p->resource); H(p->text_id); S(p->title); S(p->body); }
    hash_images(h,r->effects); return value;
}
#undef H
#undef S

typedef struct { const char *name; size_t offset, width; } delta_field_t;
#define FIELD(t, f) {#f, offsetof(t, f), sizeof(((t *)0)->f)}
#define STAT(t, member, f) {#f, offsetof(t, member) + offsetof(aow_unit_stats_t, f), sizeof(int32_t)}
#define STATS(t, m) STAT(t,m,hp), STAT(t,m,mp), STAT(t,m,attack), STAT(t,m,defense), STAT(t,m,damage), STAT(t,m,resistance)
static const delta_field_t unit_fields[] = {
    FIELD(aow_unit_def_t,race_id), FIELD(aow_unit_def_t,alignment), FIELD(aow_unit_def_t,tier), FIELD(aow_unit_def_t,gold_cost), FIELD(aow_unit_def_t,mana_cost), FIELD(aow_unit_def_t,upkeep), FIELD(aow_unit_def_t,vision), FIELD(aow_unit_def_t,movement_flags), FIELD(aow_unit_def_t,gfx_id), FIELD(aow_unit_def_t,sprite_index), FIELD(aow_unit_def_t,type), FIELD(aow_unit_def_t,rank_behavior), FIELD(aow_unit_def_t,gender), FIELD(aow_unit_def_t,transport_capacity), FIELD(aow_unit_def_t,size), FIELD(aow_unit_def_t,rank_flag), STATS(aow_unit_def_t,stats)
};
static const delta_field_t spell_fields[] = { FIELD(aow_spell_def_t,id), FIELD(aow_spell_def_t,sphere), FIELD(aow_spell_def_t,tier), FIELD(aow_spell_def_t,category), FIELD(aow_spell_def_t,research_cost), FIELD(aow_spell_def_t,cast_cost), FIELD(aow_spell_def_t,upkeep), FIELD(aow_spell_def_t,power), FIELD(aow_spell_def_t,damage), FIELD(aow_spell_def_t,target_mask) };
static const delta_field_t race_fields[] = { FIELD(aow_race_def_t,alignment), FIELD(aow_race_def_t,city_growth), FIELD(aow_race_def_t,gold_modifier), FIELD(aow_race_def_t,mana_modifier), FIELD(aow_race_def_t,parameter) };
static const delta_field_t ability_fields[] = { FIELD(aow_ability_def_t,id), FIELD(aow_ability_def_t,type), FIELD(aow_ability_def_t,value), FIELD(aow_ability_def_t,cost), FIELD(aow_ability_def_t,damage_type), FIELD(aow_ability_def_t,flags) };
static const delta_field_t item_fields[] = { FIELD(aow_item_def_t,id), FIELD(aow_item_def_t,library_id), FIELD(aow_item_def_t,gfx_id), FIELD(aow_item_def_t,slot), FIELD(aow_item_def_t,gold_cost), FIELD(aow_item_def_t,parameter), FIELD(aow_item_def_t,icon_index), FIELD(aow_item_def_t,availability), STATS(aow_item_def_t,bonuses) };
static const delta_field_t terrain_fields[] = { FIELD(aow_terrain_def_t,kind), FIELD(aow_terrain_def_t,flags), FIELD(aow_terrain_def_t,terrain_class), FIELD(aow_terrain_def_t,movement_cost), FIELD(aow_terrain_def_t,priority), FIELD(aow_terrain_def_t,category), FIELD(aow_terrain_def_t,variant) };
#undef FIELD
#undef STAT
#undef STATS
static char *delta_space(char *p) { while (*p == ' ' || *p == '\t' || *p == '\r') ++p; return p; }
static bool delta_number(char **p, int32_t *value)
{
    char *s = *p; bool negative = false; uint64_t n = 0;
    if (*s == '+' || *s == '-') negative = *s++ == '-';
    if (*s < '0' || *s > '9') return false;
    while (*s >= '0' && *s <= '9') {
        unsigned digit = (unsigned)(*s++ - '0');
        if (n > (UINT64_C(2147483648) - digit) / 10) return false;
        n = n * 10 + digit;
    }
    if ((!negative && n > INT32_MAX) || (negative && n > UINT64_C(2147483648))) return false;
    *value = negative ? (int32_t)(-(int64_t)n) : (int32_t)n; *p = s; return true;
}
typedef struct { unsigned char *dest; size_t width; int32_t value; } delta_write_t;
static bool delta_pass(aow_ruleset_t *r, const char *text, delta_write_t *writes, size_t *assignments)
{
    void *object = NULL; const delta_field_t *fields = NULL; size_t field_count = 0, count = 0;
    while (*text) {
        const char *end = strchr(text, '\n'); size_t len = end ? (size_t)(end-text) : strlen(text);
        if (len >= 512) return false;
        char line[512]; memcpy(line,text,len); line[len]='\0'; text = end ? end+1 : text+len;
        char *comment = strchr(line,'#'); if (comment) *comment='\0';
        char *p = delta_space(line); if (!*p) continue;
        if (*p == '[') {
            char *kind = ++p; while ((*p >= 'a' && *p <= 'z') || *p == '_') ++p;
            if (*p != '.') return false;
            *p++='\0'; int32_t id; if (!delta_number(&p,&id) || *p++ != ']' || *delta_space(p)) return false;
            object=NULL; fields=NULL; field_count=0;
#define SECTION(label, table, n, idexpr, f) \
            if (!strcmp(kind,label)) { fields=f; field_count=sizeof(f)/sizeof(*(f)); for(size_t i=0;i<r->n;++i) if ((idexpr)==id) { object=&r->table[i]; break; } }
            SECTION("unit",units,unit_count,r->units[i].resource.id,unit_fields)
            else SECTION("spell",spells,spell_count,r->spells[i].id,spell_fields)
            else SECTION("race",races,race_count,r->races[i].resource.id,race_fields)
            else SECTION("ability",abilities,ability_count,r->abilities[i].id,ability_fields)
            else SECTION("item",items,item_count,r->items[i].id,item_fields)
            else SECTION("terrain",terrains,terrain_count,r->terrains[i].resource.id,terrain_fields)
#undef SECTION
            if (!object) return false;
        } else {
            if (!object) return false;
            char *key=p; while ((*p >= 'a' && *p <= 'z') || *p == '_' || (*p >= '0' && *p <= '9')) ++p;
            char *key_end=p; p=delta_space(p); if (*p++ != '=') return false; *key_end='\0'; p=delta_space(p);
            int32_t v; if (!delta_number(&p,&v) || *delta_space(p)) return false;
            const delta_field_t *f=NULL; for(size_t i=0;i<field_count;++i) if (!strcmp(key,fields[i].name)) { f=&fields[i]; break; }
            if (!f || (f->width == 1 && (v < 0 || v > UINT8_MAX)) || (f->width == 2 && (v < 0 || v > UINT16_MAX))) return false;
            if (writes) writes[count]=(delta_write_t){(unsigned char *)object+f->offset,f->width,v};
            ++count;
        }
    }
    *assignments=count; return true;
}
bool aow_ruleset_apply_toml_delta(aow_ruleset_t *ruleset, const char *toml_text)
{
    size_t count, applied;
    if (!ruleset || !toml_text || !delta_pass(ruleset,toml_text,NULL,&count) ||
        ruleset->mod_delta.documents == SIZE_MAX || count > SIZE_MAX-ruleset->mod_delta.assignments) return false;
    if (count > SIZE_MAX / sizeof(delta_write_t)) return false;
    delta_write_t *writes=count ? malloc(count * sizeof *writes) : NULL;
    if (count && !writes) return false;
    if (!delta_pass(ruleset,toml_text,writes,&applied)) { free(writes); return false; }
    for (size_t i=0;i<applied;++i) {
        delta_write_t *w=&writes[i];
        if (w->width == 1) { uint8_t x=(uint8_t)w->value; memcpy(w->dest,&x,1); }
        else if (w->width == 2) { uint16_t x=(uint16_t)w->value; memcpy(w->dest,&x,2); }
        else memcpy(w->dest,&w->value,sizeof w->value);
    }
    free(writes);
    (void)rebuild_lookup(ruleset);
    ++ruleset->mod_delta.documents; ruleset->mod_delta.assignments += applied;
    ruleset->canonical_hash=aow_ruleset_compute_hash(ruleset); return true;
}

void aow_ruleset_free(aow_ruleset_t *ruleset)
{
    if (!ruleset) return;
    aow_free(ruleset->lookup);
    aow_mld_free(ruleset->release_dict); aow_mld_free(ruleset->resstr_dict);
    aow_arena_destroy(&ruleset->storage); memset(ruleset,0,sizeof *ruleset);
}
static bool load_dictionary(const aow_vfs_t *vfs, const char *path, aow_mld_t **out)
{
    if (!aow_vfs_exists(vfs,path)) return true;
    uint8_t *data; size_t size;
    if (!aow_vfs_read_file(vfs,path,RULE_FILE_LIMIT,&data,&size,NULL)) return false;
    bool ok=aow_mld_load(data,size,out); aow_free(data); return ok;
}
bool aow_ruleset_load(aow_ruleset_t *out, const aow_vfs_t *vfs, bool vanilla_rules)
{
    if (!out) return false;
    memset(out,0,sizeof *out); aow_arena_init(&out->storage,64u*1024u);
    out->bugfix_flags=aow_bugfix_flags_defaults(vanilla_rules);
    if (!vfs || !load_hss(out,vfs) || !link_ruleset(out) ||
        !load_dictionary(vfs,"Dict/Release.mld",&out->release_dict) ||
        !load_dictionary(vfs,"Dict/ResStr.mld",&out->resstr_dict)) goto fail;
    if (aow_vfs_exists(vfs,"Mods/rules_delta.toml")) {
        aow_fmt_bytes_t file; const char *text;
        if (!read_rule_file(out,vfs,"Mods/rules_delta.toml",&file) ||
            memchr(file.data,0,file.size) || !copy_string(out,file.data,file.size,&text) ||
            !aow_ruleset_apply_toml_delta(out,text)) goto fail;
    }
    if (!out->lookup && !rebuild_lookup(out)) goto fail;
    out->canonical_hash=aow_ruleset_compute_hash(out); return true;
fail:
    aow_ruleset_free(out); return false;
}
bool aow_ruleset_init_synthetic(aow_ruleset_t *out, bool vanilla_rules)
{
    if (!out) return false;
    memset(out,0,sizeof *out); aow_arena_init(&out->storage,64u*1024u);
    out->bugfix_flags=aow_bugfix_flags_defaults(vanilla_rules); out->name="synthetic";
#define SYN(table, count, type, n) do { out->count=(n); out->table=ARRAY(out,(n),type); if (!out->table) goto fail; } while (0)
    SYN(races,race_count,aow_race_def_t,2); SYN(units,unit_count,aow_unit_def_t,2);
    SYN(abilities,ability_count,aow_ability_def_t,1); SYN(spells,spell_count,aow_spell_def_t,1);
    SYN(items,item_count,aow_item_def_t,1); SYN(heroes,hero_count,aow_hero_def_t,1);
    SYN(hero_resources,hero_resource_count,aow_hero_resource_def_t,1);
    SYN(terrains,terrain_count,aow_terrain_def_t,1); SYN(structures,structure_count,aow_structure_def_t,1);
    SYN(unit_gfx,unit_gfx_count,aow_gfx_def_t,1); SYN(face_gfx,face_gfx_count,aow_gfx_def_t,1);
    SYN(item_gfx,item_gfx_count,aow_gfx_def_t,1); SYN(combat_resources,combat_resource_count,aow_combat_resource_def_t,1);
    SYN(texts,text_count,aow_rule_text_def_t,1);
#undef SYN
    out->races[0].name="race_0"; out->races[1].name="race_1"; out->races[1].resource.id=1;
    out->units[0].name="unit_0"; out->units[1].name="unit_1"; out->units[1].resource.id=1; out->units[1].race_id=1;
    out->spells[0].id=1; out->spells[0].description="spell_1";
    out->abilities[0].description="ability_0"; out->items[0].name="item_0";
    out->heroes[0].name="hero_0"; out->hero_resources[0].name="hero_resource_0";
    out->terrains[0].label="terrain_0"; out->structures[0].name="structure_0";
    out->unit_gfx[0].name="unit_gfx_0"; out->face_gfx[0].name="face_gfx_0"; out->item_gfx[0].name="item_gfx_0";
    out->combat_resources[0].map.label="combat_resource_0"; out->texts[0].title="text_0";
    aow_image_sequence_t *effect=ARRAY(out,1,aow_image_sequence_t);
    const aow_image_sequence_t **slots=ARRAY(out,1,const aow_image_sequence_t *);
    if (!effect || !slots) goto fail;
    slots[0]=effect; out->effects=(aow_image_list_t){slots,1};
    out->next_hero_id=1; out->next_item_id=1;
    if (!link_ruleset(out)) goto fail;
    if (!rebuild_lookup(out)) goto fail;
    out->canonical_hash=aow_ruleset_compute_hash(out); return true;
fail:
    aow_ruleset_free(out); return false;
}
