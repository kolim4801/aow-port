/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "fmt/aow_map_fmt.h"
#include "platform/aow_platform.h"

#include <limits.h>
#include <string.h>

typedef aow_pfs_reader_t Reader;
typedef aow_pfs_writer_t Writer;
typedef aow_fmt_bytes_t Bytes;

#define CHECK(expr) do { if (!(expr)) return false; } while (0)

static uint32_t le32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* Validate before allocating. A four-byte run can expand to billions of items. */
static bool unpack(const uint8_t *p, size_t size, size_t width, size_t count, void *dest)
{
    uint32_t marker = width == 1 ? p[0] : le32(p);
    size_t pos = width + 4, used = 0;
    while (used < count) {
        CHECK(size - pos >= width);
        uint32_t v = width == 1 ? p[pos] : le32(p + pos);
        pos += width;
        size_t run = 1;
        if (v == marker) {
            CHECK(size - pos >= width);
            run = width == 1 ? p[pos] : le32(p + pos);
            pos += width;
            CHECK(run && run <= count - used);
        }
        if (dest && width == 1) memset((uint8_t *)dest + used, (int)v, run);
        else if (dest)
            for (size_t j = 0; j < run; ++j)
                memcpy((int32_t *)dest + used + j, &v, 4);
        used += run;
    }
    return pos == size;
}

static bool decode(const uint8_t *p, size_t size, size_t width, void **out, size_t *count)
{
    *out = NULL;
    *count = 0;
    CHECK(p && size >= width + 4);
    size_t n = le32(p + width);
    CHECK(n <= AOW_CFS_DEFAULT_MAX_OUTPUT / width && unpack(p, size, width, n, NULL));
    if (n) {
        *out = aow_malloc(n * width);
        CHECK(*out);
        unpack(p, size, width, n, *out);
    }
    *count = n;
    return true;
}

bool aow_pfs_decode_byte_list(const void *data, size_t size, uint8_t **out, size_t *count)
{
    CHECK(out && count);
    void *values;
    bool ok = decode(data, size, 1, &values, count);
    *out = values;
    return ok;
}

bool aow_pfs_encode_byte_list(aow_writer_t *out, const uint8_t *values, size_t count,
                             uint8_t marker)
{
    CHECK(out && (values || !count) && count <= INT32_MAX);
    CHECK(aow_writer_write_u8(out, marker) && aow_writer_write_i32(out, (int32_t)count));
    for (size_t i = 0; i < count;) {
        uint8_t v = values[i++];
        CHECK(aow_writer_write_u8(out, v));
        if (v == marker) {
            size_t start = i - 1;
            while (i < count && i - start < UINT8_MAX && values[i] == marker) ++i;
            CHECK(aow_writer_write_u8(out, (uint8_t)(i - start)));
        }
    }
    return true;
}

bool aow_pfs_decode_int_list(const void *data, size_t size, int32_t **out, size_t *count)
{
    CHECK(out && count);
    void *values;
    bool ok = decode(data, size, 4, &values, count);
    *out = values;
    return ok;
}

bool aow_pfs_encode_int_list(aow_writer_t *out, const int32_t *values, size_t count,
                             int32_t marker)
{
    CHECK(out && (values || !count) && count <= INT32_MAX);
    CHECK(aow_writer_write_i32(out, marker) && aow_writer_write_i32(out, (int32_t)count));
    for (size_t i = 0; i < count;) {
        int32_t v = values[i++];
        CHECK(aow_writer_write_i32(out, v));
        if (v == marker) {
            size_t start = i - 1;
            while (i < count && i - start < INT32_MAX && values[i] == marker) ++i;
            CHECK(aow_writer_write_i32(out, (int32_t)(i - start)));
        }
    }
    return true;
}

bool aow_pfs_decode_bit_list(const void *data, size_t size, uint8_t *flags,
                             uint8_t **out, size_t *bit_count)
{
    CHECK(out && bit_count);
    *out = NULL;
    *bit_count = 0;
    const uint8_t *p = data;
    CHECK(p && size >= 5);
    uint32_t n = le32(p + 1);
    CHECK(n <= INT32_MAX && (n + 7u) / 8u == size - 5);
    if (n) {
        *out = aow_malloc(size - 5);
        CHECK(*out);
        memcpy(*out, p + 5, size - 5);
    }
    if (flags) *flags = p[0];
    *bit_count = n;
    return true;
}

void aow_map_init(aow_map_t *m)
{
    if (m) *m = (aow_map_t){.map_class_id = AOW_MAP_CLASS_STRATEGIC, .max_hero_level = -1};
}

void aow_map_free(aow_map_t *m)
{
    if (!m) return;
    aow_free(m->title);
    aow_free(m->description);
    aow_free(m->notes);
    aow_free(m->author);
    aow_free(m->hss_ref);
    for (size_t i = 0; i < AOW_MAP_MAX_LEVELS; ++i) aow_free(m->levels[i].hexes);
    for (size_t i = 0; i < m->player_count; ++i) aow_free(m->players[i].name);
    for (size_t i = 0; i < m->structure_count; ++i) aow_free(m->structures[i].name);
    for (size_t i = 0; i < m->unit_count; ++i) {
        aow_free(m->units[i].name);
        aow_free(m->units[i].nickname);
    }
    for (size_t i = 0; i < m->event_count; ++i) {
        aow_free(m->events[i].title);
        aow_free(m->events[i].payload);
    }
    aow_free(m->players);
    aow_free(m->structures);
    aow_free(m->units);
    aow_free(m->events);
    aow_map_init(m);
}

static aow_map_hex_t *lookup_hex(const aow_map_t *m, int x, int y, int z)
{
    if (!m || z < 0 || z >= m->level_count || z >= AOW_MAP_MAX_LEVELS) return NULL;
    const aow_map_level_t *l = &m->levels[z];
    if (!l->hexes || x < 0 || y < 0 || x >= l->width || y >= l->height) return NULL;
    return &l->hexes[y * l->width + x];
}

const aow_map_hex_t *aow_map_hex_at(const aow_map_t *m, int x, int y, int z)
{
    return lookup_hex(m, x, y, z);
}

aow_map_hex_t *aow_map_hex_at_mut(aow_map_t *m, int x, int y, int z)
{
    return lookup_hex(m, x, y, z);
}

static uint64_t hash_number(uint64_t h, uint64_t v)
{
    for (int i = 0; i < 8; ++i, v >>= 8)
        h = (h ^ (uint8_t)v) * UINT64_C(1099511628211);
    return h;
}

static uint64_t hash_text(uint64_t h, const char *s)
{
    if (s)
        while (*s) h = (h ^ (uint8_t)*s++) * UINT64_C(1099511628211);
    return h * UINT64_C(1099511628211);
}

/* FNV-1a over little-endian 64-bit scalars and NUL-terminated strings. */
uint64_t aow_map_compute_hash(const aow_map_t *m)
{
    if (!m || m->level_count > AOW_MAP_MAX_LEVELS) return 0;
    uint64_t h = UINT64_C(14695981039346656037);
#define NUM(v) h = hash_number(h, (uint64_t)(v))
#define STR(v) h = hash_text(h, (v))
    STR(m->title); STR(m->description); STR(m->notes); STR(m->author); STR(m->hss_ref);
    NUM(m->version); NUM(m->map_class_id); NUM(m->is_tactical); NUM(m->is_editor_save);
    NUM(m->map_width); NUM(m->map_height); NUM(m->level_count); NUM(m->viewed_layer);
    NUM(m->camera_x); NUM(m->camera_y); NUM(m->camera_z); NUM(m->active_player);
    NUM(m->day_turn); NUM(m->rng_seed); NUM(m->victory_condition); NUM(m->victory_value);
    NUM(m->victory_gold); NUM(m->victory_mana); NUM(m->independent_ai_mode);
    NUM(m->game_type); NUM(m->play_mode); NUM(m->tactical_combat_mode);
    NUM(m->turn_order_mode); NUM(m->transfer_points); NUM(m->transfer_gold_limit);
    NUM(m->transfer_mana_limit); NUM(m->max_hero_level); NUM(m->player_count);
    NUM(m->structure_count); NUM(m->unit_count); NUM(m->event_count);
    for (size_t i = 0; i < m->level_count; ++i) {
        const aow_map_level_t *l = &m->levels[i];
        if (!l->hexes) return 0;
        NUM(l->layer_index); NUM(l->class_id); NUM(l->width); NUM(l->height);
        NUM(l->is_dark);
        for (size_t k = 0; k < (size_t)l->width * l->height; ++k) {
            const aow_map_hex_t *p = &l->hexes[k];
            NUM(p->terrain_id); NUM(p->terrain_class_id); NUM(p->overlay_id);
            NUM(p->overlay_class_id); NUM(p->road_id); NUM(p->road_mask);
            NUM(p->river_mask); NUM(p->elevation); NUM(p->flags); NUM(p->owner_id);
            NUM(p->structure_index); NUM(p->visibility_mask); NUM(p->stack_count);
        }
    }
    if (m->player_count && !m->players) return 0;
    for (size_t i = 0; i < m->player_count; ++i) {
        const aow_map_player_t *p = &m->players[i];
        NUM(p->player_id); STR(p->name); NUM(p->race_id); NUM(p->player_type);
        NUM(p->status); NUM(p->alignment); NUM(p->team_flags); NUM(p->gold);
        NUM(p->base_gold_income); NUM(p->mana); NUM(p->research_points);
        NUM(p->researching_spell_id); NUM(p->casting_limit); NUM(p->research_percent);
        NUM(p->is_ai); NUM(p->ai_difficulty);
        NUM(p->is_independent); NUM(p->leader_unit_idx); NUM(p->camera_x);
        NUM(p->camera_y); NUM(p->camera_level);
        for (size_t j = 0; j < AOW_MAP_DIPLOMACY_SLOTS; ++j) NUM(p->diplomacy[j]);
    }
    if (m->structure_count && !m->structures) return 0;
    for (size_t i = 0; i < m->structure_count; ++i) {
        const aow_map_structure_t *p = &m->structures[i];
        NUM(p->class_id); NUM(p->kind); NUM(p->resource_id); NUM(p->structure_id);
        STR(p->name); NUM(p->x); NUM(p->y); NUM(p->level); NUM(p->anchor_x);
        NUM(p->anchor_y); NUM(p->owner_player); NUM(p->race_id); NUM(p->city_size);
        NUM(p->population); NUM(p->gold_bonus); NUM(p->mana_bonus); NUM(p->walls);
        NUM(p->state_flags); NUM(p->defenders_mode); NUM(p->production_item_id);
        NUM(p->production_status); NUM(p->upgrades); NUM(p->has_link); NUM(p->dst_x);
        NUM(p->dst_y); NUM(p->dst_level); NUM(p->cave_entrance_type);
    }
    if (m->unit_count && !m->units) return 0;
    for (size_t i = 0; i < m->unit_count; ++i) {
        const aow_map_unit_t *p = &m->units[i];
        NUM(p->class_id); NUM(p->resource_id); NUM(p->unique_id); STR(p->name);
        STR(p->nickname); NUM(p->x); NUM(p->y); NUM(p->level); NUM(p->facing);
        NUM(p->owner_player); NUM(p->race_id); NUM(p->is_hero); NUM(p->is_leader);
        NUM(p->hp); NUM(p->mp); NUM(p->xp); NUM(p->level_num); NUM(p->morale);
        NUM(p->attack_bonus); NUM(p->defense_bonus); NUM(p->damage_bonus);
        NUM(p->hp_bonus); NUM(p->mp_bonus); NUM(p->resistance_bonus); NUM(p->face_index);
        NUM(p->library_hero_id);
        for (size_t j = 0; j < 8; ++j) NUM(p->spell_spheres[j]);
        NUM(p->sphere_count); NUM(p->spellcasting_level); NUM(p->ability_count); NUM(p->item_count);
        NUM(p->stack_id); NUM(p->dst_x); NUM(p->dst_y); NUM(p->dst_level);
    }
    if (m->event_count && !m->events) return 0;
    for (size_t i = 0; i < m->event_count; ++i) {
        const aow_map_event_t *p = &m->events[i];
        NUM(p->event_id); NUM(p->class_id); NUM(p->type); NUM(p->trigger_mode);
        NUM(p->x); NUM(p->y); NUM(p->level); NUM(p->target_player); STR(p->title);
        STR(p->payload);
    }
#undef STR
#undef NUM
    return h;
}

/* The native fields are shared by the reader and writer. High property IDs
 * carry model-only values (e.g. derived statistics and original array order).
 * They are interpreted only in streams tagged by this writer. */
enum { EXT = 0x414f5700, CITY = 0x20108, SIGN = 0x20102, TELEPORT = 0x20104,
       CAVE = 0x2037e, ARMY = 0x20217, UNIT = 0x20213, HERO = 0x20230,
       LEADER = 0x20232, ITEM = 0x20271 };

typedef struct { uint32_t *sites, *units, *events; } Order;

typedef struct {
    Order *order;
    Reader *r;
    Writer *w;
    bool extended;
} Codec;

static Bytes prop(const Reader *r, int id)
{
    Bytes v = {0};
    if (r) aow_pfs_reader_property(r, id, &v);
    return v;
}

static int key(const Reader *r, size_t i)
{
    int32_t id;
    size_t off;
    return aow_pfs_reader_entry(r, i, &id, &off) ? id : -1;
}

static bool child(Codec c, int id)
{
    bool found;
    if (c.w) return aow_pfs_writer_push(c.w, id);
    return aow_pfs_read_child_object(c.r, id, &found) && found;
}

static bool end(Codec c)
{
    return c.w ? aow_pfs_writer_pop(c.w) : aow_pfs_reader_pop(c.r);
}

static bool object(Codec c, int id, uint32_t cls)
{
    if (c.w) return cls && aow_pfs_write_created_object(c.w, id, cls);
    uint32_t actual;
    return aow_pfs_read_created_object(c.r, id, &actual) && actual == cls && actual;
}

static bool number(Codec c, int id, unsigned width, uint32_t *value)
{
    if (id >= EXT && !c.extended) return true;
    if (c.w) {
        uint32_t n = *value;
        uint8_t bytes[] = {(uint8_t)n, (uint8_t)(n >> 8), (uint8_t)(n >> 16), (uint8_t)(n >> 24)};
        return aow_pfs_write_raw_bytes(c.w, id, bytes, width);
    }
    Bytes v = prop(c.r, id);
    if (!v.data) return true;
    CHECK(v.size >= width);
    *value = width == 4 ? le32(v.data) : width == 2 ?
             v.data[0] | (uint32_t)v.data[1] << 8 : v.data[0];
    return true;
}

/* On read an absent field retains its initialized default. */
#define FIELD(id, width, var) do { \
    uint32_t bits_ = (uint32_t)(var); \
    CHECK(number(c, (id), (width), &bits_)); \
    if (c.r) (var) = bits_; \
} while (0)
#define BYTE(id, var) FIELD(id, 1, var)
#define INT(id, var) FIELD(id, 4, var)
#define EXTRA(id, var) INT(EXT + (id), var)

static bool string_field(Codec c, int id, char **s, bool lines)
{
    if (id >= EXT && !c.extended) return true;
    if (c.r) {
        Bytes v;
        CHECK(lines ? aow_pfs_read_strings(c.r, id, &v) : aow_pfs_read_string(c.r, id, &v));
        if (!v.data) return true;
        CHECK(!*s && v.size < SIZE_MAX && !memchr(v.data, 0, v.size));
        *s = aow_malloc(v.size + 1);
        CHECK(*s);
        memcpy(*s, v.data, v.size);
        (*s)[v.size] = 0;
        return true;
    }
    if (!*s) return true;
    size_t len = strlen(*s);
    if (!len) {
        const uint8_t zero[4] = {0};
        return aow_pfs_write_raw_bytes(c.w, id, zero, lines ? 4 : 1);
    }
    if (!lines) return aow_pfs_write_string(c.w, id, *s, len);
    return aow_pfs_write_strings(c.w, id, *s, len);
}

static bool byte_list(Codec c, int id, uint8_t *values, size_t cap, size_t *n, uint8_t marker)
{
    if (c.r) {
        Bytes v = prop(c.r, id);
        if (!v.data) return true;
        uint8_t *decoded = NULL;
        size_t count = 0;
        CHECK(aow_pfs_decode_byte_list(v.data, v.size, &decoded, &count));
        *n = count < cap ? count : cap;
        if (*n) memcpy(values, decoded, *n);
        aow_free(decoded);
        return true;
    }
    aow_writer_t buf;
    aow_writer_init(&buf);
    bool ok = *n <= cap && aow_pfs_encode_byte_list(&buf, values, *n, marker) &&
              aow_pfs_write_raw_bytes(c.w, id, buf.data, buf.size);
    aow_writer_destroy(&buf);
    return ok;
}

static bool metadata(Codec c, aow_map_t *m)
{
    CHECK(string_field(c, 2, &m->hss_ref, false));
    BYTE(3, m->viewed_layer);
    INT(4, m->camera_x);
    INT(5, m->camera_y);
    INT(6, m->camera_z);
    CHECK(string_field(c, 7, &m->title, false));
    CHECK(string_field(c, 11, &m->description, true));
    CHECK(string_field(c, 12, &m->notes, true));
    BYTE(13, m->independent_ai_mode);
    BYTE(16, m->active_player);
    BYTE(17, m->victory_condition);
    INT(19, m->victory_value);
    CHECK(string_field(c, 25, &m->author, false));
    BYTE(27, m->day_turn);
    INT(28, m->rng_seed);
    BYTE(31, m->is_editor_save);
    BYTE(34, m->game_type);
    BYTE(35, m->play_mode);
    BYTE(37, m->tactical_combat_mode);
    BYTE(39, m->turn_order_mode);
    INT(46, m->victory_gold);
    INT(47, m->victory_mana);
    EXTRA(1, m->version);
    EXTRA(2, m->day_turn);
    if (c.w || prop(c.r, 43).data) {
        CHECK(child(c, 43));
        INT(20, m->transfer_points);
        INT(21, m->transfer_gold_limit);
        INT(22, m->transfer_mana_limit);
        INT(23, m->max_hero_level);
        CHECK(end(c));
    }
    return true;
}

static bool player_fields(Codec c, aow_map_player_t *p)
{
    if (c.r) {
        p->gold = 250;
        p->casting_limit = 50;
        p->research_percent = 50;
        p->leader_unit_idx = -1;
        p->is_independent = p->player_id == 0;
    }
    BYTE(2, p->race_id);
    BYTE(3, p->player_type);
    INT(5, p->gold);
    INT(6, p->base_gold_income);
    BYTE(10, p->status);
    CHECK(string_field(c, 12, &p->name, false));
    BYTE(18, p->player_id);
    BYTE(20, p->camera_x);
    BYTE(21, p->camera_y);
    BYTE(22, p->camera_level);
    BYTE(25, p->alignment);
    if (c.r) {
        p->is_independent = p->player_id == 0;
        p->is_ai = p->is_independent || (p->player_type >= 1 && p->player_type <= 5);
        p->ai_difficulty = (!p->is_independent && p->player_type >= 1 &&
                            p->player_type <= 5) ? p->player_type : 0;
        uint32_t cls;
        CHECK(aow_pfs_read_created_object(c.r, 19, &cls));
        if (cls) {
            CHECK(cls == LEADER);
            if (!p->name) CHECK(string_field(c, 10, &p->name, false));
            CHECK(end(c));
        }
        if (!p->name && prop(c.r, 30).data) {
            CHECK(child(c, 30) && string_field(c, 10, &p->name, false) && end(c));
        }
    }
    uint8_t relations[AOW_MAP_DIPLOMACY_SLOTS];
    size_t n = sizeof(relations);
    for (size_t j = 0; j < n; ++j)
        relations[j] = c.w ? p->diplomacy[j] : AOW_DIPLOMACY_UNKNOWN;
    CHECK(byte_list(c, 26, relations, sizeof(relations), &n, 3));
    if (c.r) {
        /* Retail 35/20 is a four-byte empty child table, not a byte list. */
        if (!prop(c.r, 26).data && prop(c.r, 35).data) {
            CHECK(child(c, 35));
            Bytes v = prop(c.r, 20);
            if (v.data && !(v.size == 4 && le32(v.data) == 257))
                CHECK(byte_list(c, 20, relations, sizeof(relations), &n, 3));
            CHECK(end(c));
        }
        for (size_t j = 0; j < sizeof(relations); ++j) p->diplomacy[j] = relations[j];
    }
    if (c.w || prop(c.r, 31).data) {
        int32_t rp = p->research_percent;
        CHECK(child(c, 31));
        INT(20, p->mana);
        INT(21, rp);
        INT(23, p->researching_spell_id);
        INT(24, p->research_points);
        CHECK(end(c));
        if (c.r) p->research_percent = rp < 0 ? 0 : (rp > 100 ? 100 : (uint8_t)rp);
    }
    EXTRA(1, p->team_flags);
    EXTRA(2, p->is_ai);
    EXTRA(3, p->ai_difficulty);
    EXTRA(4, p->is_independent);
    EXTRA(5, p->leader_unit_idx);
    EXTRA(7, p->base_gold_income);
    EXTRA(8, p->research_percent);
    EXTRA(9, p->casting_limit);
    return true;
}

static bool players(Codec c, aow_map_t *m)
{
    if (c.w && m->is_tactical && m->player_count == 0) return true;
    if (c.r && !prop(c.r, 21).data) return true;
    CHECK(child(c, 21) && child(c, 1));
    size_t count = c.r ? aow_pfs_reader_count(c.r) : m->player_count;
    CHECK(count <= AOW_MAP_DIPLOMACY_SLOTS + 1);
    if (c.r && count) {
        m->players = aow_calloc(count, sizeof(*m->players));
        CHECK(m->players);
        m->player_count = count;
    }
    unsigned seen = 0;
    for (size_t i = 0; i < count; ++i) {
        int id = c.r ? key(c.r, i) : m->players[i].player_id;
        CHECK(id >= 0 && id <= AOW_MAP_DIPLOMACY_SLOTS && object(c, id, 0x20020));
        uint32_t index = (uint32_t)i;
        EXTRA(6, index);
        CHECK(index < count && !(seen & (1u << index)));
        seen |= 1u << index;
        aow_map_player_t p = c.r ? (aow_map_player_t){.player_id = (uint8_t)id} : m->players[i];
        bool ok = player_fields(c, &p);
        if (c.r) m->players[index] = p;
        CHECK(ok && end(c));
    }
    return end(c) && end(c);
}

/* Grow at powers of two so the public model needs no capacity fields. */
static void *grow(void *array, size_t count, size_t width)
{
    if (count && (count & (count - 1))) return array;
    size_t capacity = count ? count * 2 : 1;
    if (capacity > AOW_CFS_DEFAULT_MAX_OUTPUT / width) return NULL;
    return aow_realloc(array, capacity * width);
}

static aow_map_structure_t *push_structure(aow_map_t *m)
{
    aow_map_structure_t *p = grow(m->structures, m->structure_count, sizeof(*p));
    if (!p) return NULL;
    m->structures = p;
    return &p[m->structure_count++];
}

static aow_map_unit_t *push_unit(aow_map_t *m)
{
    aow_map_unit_t *p = grow(m->units, m->unit_count, sizeof(*p));
    if (!p) return NULL;
    m->units = p;
    return &p[m->unit_count++];
}

static aow_map_event_t *push_event(aow_map_t *m)
{
    aow_map_event_t *p = grow(m->events, m->event_count, sizeof(*p));
    if (!p) return NULL;
    m->events = p;
    return &p[m->event_count++];
}

enum { PRODUCTION = 0x203ba, EXPLORATION = 0x203c1, ITEM_SITE = 0x203f3,
       DUNGEON = 0x2032a, FLAG = 0x2056d, TUTORIAL = 0x2056b, SONG = 0x2054b,
       SAMPLE = 0x2055d, MESSAGE = 0x2054d, SITE_OBJECT = 1, EVENT_OBJECT = 2 };

static aow_structure_kind_t site_kind(uint32_t cls)
{
    switch (cls) {
    case CITY: return AOW_STRUCTURE_CITY;
    case CAVE: return AOW_STRUCTURE_CAVE;
    case TELEPORT: return AOW_STRUCTURE_TELEPORT;
    case PRODUCTION: return AOW_STRUCTURE_PRODUCTION;
    case EXPLORATION: return AOW_STRUCTURE_EXPLORATION;
    case ITEM_SITE: return AOW_STRUCTURE_ITEM_SITE;
    case DUNGEON: return AOW_STRUCTURE_DUNGEON;
    case SIGN: return AOW_STRUCTURE_SIGN;
    case ITEM: return AOW_STRUCTURE_ITEM;
    default: return AOW_STRUCTURE_OTHER;
    }
}

static bool production_fields(Codec c, int id, aow_map_structure_t *s)
{
    if (c.r && !prop(c.r, id).data) return true;
    CHECK(child(c, id));
    BYTE(23, s->production_status);
    if (c.r && prop(c.r, 20).data) {
        uint32_t cls;
        CHECK(child(c, 20) && aow_pfs_read_created_object(c.r, 17, &cls));
        if (cls) {
            INT(20, s->production_item_id);
            CHECK(end(c));
        }
        CHECK(end(c));
    }
    return end(c);
}

static bool structure_fields(Codec c, uint32_t cls, aow_map_structure_t *s)
{
    INT(1, s->resource_id);
    if (cls != ITEM) {
        BYTE(0, s->state_flags);
        BYTE(3, s->anchor_x);
        BYTE(4, s->anchor_y);
        INT(98, s->structure_id);
        if (c.w ? cls == CITY || cls == PRODUCTION || s->kind == AOW_STRUCTURE_OTHER
                : prop(c.r, 5).size == 1)
            BYTE(5, s->owner_player);
    }
    switch (cls) {
    case CITY:
        CHECK(string_field(c, 12, &s->name, false));
        BYTE(13, s->race_id);
        BYTE(15, s->walls);
        BYTE(16, s->city_size);
        CHECK(production_fields(c, 18, s));
        BYTE(22, s->state_flags);
        BYTE(27, s->defenders_mode);
        break;
    case PRODUCTION:
        CHECK(production_fields(c, 8, s));
        BYTE(9, s->defenders_mode);
        break;
    case EXPLORATION:
        if (c.w || prop(c.r, 6).size == 1) BYTE(6, s->defenders_mode);
        break;
    case ITEM_SITE: case DUNGEON:
        BYTE(9, s->defenders_mode);
        break;
    case CAVE: BYTE(6, s->cave_entrance_type); break;
    case TELEPORT:
        BYTE(7, s->dst_x);
        BYTE(8, s->dst_y);
        BYTE(9, s->dst_level);
        if (c.r) s->has_link = true;
        break;
    }
    if (!c.extended) return true;
    if (cls != CITY) CHECK(string_field(c, EXT + 30, &s->name, false));
    EXTRA(1, s->class_id); EXTRA(2, s->kind); EXTRA(3, s->structure_id);
    EXTRA(4, s->anchor_x); EXTRA(5, s->anchor_y); EXTRA(6, s->owner_player);
    EXTRA(7, s->race_id); EXTRA(8, s->city_size); EXTRA(9, s->population);
    EXTRA(10, s->gold_bonus); EXTRA(11, s->mana_bonus); EXTRA(12, s->walls);
    EXTRA(13, s->state_flags); EXTRA(14, s->defenders_mode);
    EXTRA(15, s->production_item_id); EXTRA(16, s->production_status);
    EXTRA(17, s->upgrades); EXTRA(18, s->has_link); EXTRA(19, s->dst_x);
    EXTRA(20, s->dst_y); EXTRA(21, s->dst_level); EXTRA(22, s->cave_entrance_type);
    return true;
}

static bool event_fields(Codec c, uint32_t cls, aow_map_event_t *e)
{
    if (c.r) {
        switch (cls) {
        case FLAG: e->type = AOW_EVENT_FLAG_MESSAGE; break;
        case TUTORIAL: e->type = AOW_EVENT_TUTORIAL; break;
        case SONG: e->type = AOW_EVENT_SONG; break;
        case SAMPLE: e->type = AOW_EVENT_SAMPLE; break;
        case MESSAGE: e->type = AOW_EVENT_MESSAGE; break;
        case SIGN: e->type = AOW_EVENT_SIGN; break;
        default: e->type = AOW_EVENT_OTHER; break;
        }
    }
    INT(30, e->event_id);
    BYTE(31, e->trigger_mode);
    CHECK(string_field(c, 41, &e->title, false));
    CHECK(string_field(c, cls == SIGN ? 7 : 40, &e->payload, cls != SONG && cls != SAMPLE));
    EXTRA(1, e->class_id); EXTRA(2, e->type); EXTRA(3, e->target_player);
    return true;
}

static bool unit_fields(Codec c, uint32_t cls, aow_map_unit_t *u)
{
    INT(5, u->unique_id);
    BYTE(6, u->mp);
    BYTE(47, u->owner_player);
    if (c.r) {
        uint32_t bits = 0;
        INT(2, bits);
        Bytes data = prop(c.r, 3);
        CHECK(bits <= data.size * 8);
        for (uint32_t i = 0; i < bits; ++i)
            u->ability_count += (data.data[i / 8] >> (i % 8)) & 1;
        if (bits > 0x34u && ((data.data[0x34u / 8] >> (0x34u % 8)) & 1))
            u->spellcasting_level = 1;
        if (prop(c.r, 102).data) {
            uint32_t ab_cls = 0;
            CHECK(aow_pfs_read_created_object(c.r, 102, &ab_cls));
            if (ab_cls) {
                uint8_t lvl = 0;
                BYTE(10, lvl);
                if (lvl > 0) u->spellcasting_level = lvl;
                CHECK(end(c));
            }
        }
    }
    if (cls == UNIT) {
        BYTE(7, u->hp);
        BYTE(8, u->xp);
        BYTE(9, u->morale);
        FIELD(10, 2, u->resource_id);
        if (c.r) u->resource_id = (int16_t)u->resource_id;
    } else {
        INT(7, u->face_index);
        INT(8, u->resource_id);
        if (c.r) BYTE(9, u->xp);
        BYTE(12, u->race_id);
        BYTE(16, u->attack_bonus); BYTE(17, u->defense_bonus);
        BYTE(18, u->damage_bonus); BYTE(19, u->hp_bonus);
        BYTE(20, u->mp_bonus); BYTE(21, u->resistance_bonus);
        BYTE(22, u->level_num);
        INT(24, u->xp);
        INT(35, u->library_hero_id);
        if (c.r) {
            for (int id = 36; id <= 37; ++id) {
                if (!prop(c.r, id).data) continue;
                CHECK(child(c, id));
                u->item_count += (uint32_t)aow_pfs_reader_count(c.r);
                CHECK(end(c));
            }
        }
        if (cls == LEADER) {
            size_t n = u->sphere_count;
            CHECK(byte_list(c, 46, u->spell_spheres, sizeof(u->spell_spheres), &n, 0));
            if (c.r) u->sphere_count = (uint8_t)n;
        }
    }
    CHECK(string_field(c, cls == UNIT ? EXT + 30 : 10, &u->name, false));
    CHECK(string_field(c, cls == UNIT ? EXT + 32 : 11, &u->nickname, false));
    if (!c.extended) return true;
    EXTRA(1, u->class_id); EXTRA(2, u->resource_id); EXTRA(3, u->facing);
    EXTRA(4, u->race_id); EXTRA(5, u->is_hero); EXTRA(6, u->is_leader);
    EXTRA(7, u->hp); EXTRA(8, u->mp); EXTRA(9, u->xp);
    EXTRA(10, u->level_num); EXTRA(11, u->morale);
    EXTRA(12, u->attack_bonus); EXTRA(13, u->defense_bonus);
    EXTRA(14, u->damage_bonus); EXTRA(15, u->hp_bonus);
    EXTRA(16, u->mp_bonus); EXTRA(17, u->resistance_bonus);
    EXTRA(18, u->face_index); EXTRA(19, u->library_hero_id);
    EXTRA(20, u->sphere_count); EXTRA(21, u->ability_count);
    EXTRA(22, u->item_count); EXTRA(23, u->stack_id);
    EXTRA(24, u->dst_x); EXTRA(25, u->dst_y); EXTRA(26, u->dst_level);
    EXTRA(28, u->spellcasting_level);
    CHECK(u->sphere_count <= sizeof(u->spell_spheres));
    return c.w ? aow_pfs_write_raw_bytes(c.w, EXT + 27, u->spell_spheres, 8)
               : aow_pfs_read_raw_bytes(c.r, EXT + 27, u->spell_spheres, 8);
}

static bool read_order(Codec c, uint32_t **indices, size_t index)
{
    uint32_t *p = grow(*indices, index, sizeof(*p));
    CHECK(p);
    *indices = p;
    uint32_t value = (uint32_t)index;
    EXTRA(31, value);
    p[index] = value;
    return true;
}

static bool read_army(Codec c, aow_map_t *m, uint8_t level, uint8_t x, uint8_t y)
{
    aow_map_unit_t base = {.x = x, .y = y, .level = level, .unique_id = -1,
        .resource_id = -1, .library_hero_id = -1, .stack_id = (uint32_t)m->unit_count,
        .dst_x = 255, .dst_y = 255, .dst_level = 255};
    BYTE(9, base.facing);
    if (!base.facing) base.facing = 3;
    CHECK(child(c, 10));
    BYTE(4, base.owner_player);
    BYTE(8, base.dst_x); BYTE(9, base.dst_y); BYTE(10, base.dst_level);
    if (!prop(c.r, 1).data) return end(c);
    CHECK(child(c, 1));
    size_t count = aow_pfs_reader_count(c.r);
    CHECK(count <= 8);
    for (size_t i = 0; i < count; ++i) {
        uint32_t cls;
        CHECK(aow_pfs_read_created_object(c.r, key(c.r, i), &cls));
        if (!cls) continue;
        CHECK(cls == UNIT || cls == HERO || cls == LEADER);
        aow_map_unit_t *u = push_unit(m);
        CHECK(u);
        *u = base;
        u->class_id = cls;
        u->resource_id = cls == UNIT ? 0 : -1;
        if (c.extended) CHECK(read_order(c, &c.order->units, m->unit_count - 1));
        u->is_hero = cls != UNIT;
        u->is_leader = cls == LEADER;
        CHECK(unit_fields(c, cls, u) && end(c));
        if (!c.extended && u->is_leader) {
            for (size_t j = 0; j < m->player_count; ++j) {
                aow_map_player_t *p = &m->players[j];
                if (p->player_id == u->owner_player && p->leader_unit_idx < 0)
                    p->leader_unit_idx = (int32_t)(m->unit_count - 1);
            }
        }
    }
    return end(c) && end(c);
}

static bool classify_and_read_cell_object(Reader *r, uint32_t cls, aow_map_t *m,
                                         uint8_t level, uint8_t x, uint8_t y,
                                         aow_map_hex_t *hex, bool extended, Order *order)
{
    Codec c = {.r = r, .extended = extended, .order = order};
    int32_t resource = 0;
    uint32_t tag = 0;
    EXTRA(0, tag);
    if (!tag) {
        switch (cls) {
        case 0x20152: case 0x20557: case 0x2073d: case 0x2016d: case 0x20170:
        case 0x20172: case 0x220103: case 0x220136: case 0x220166: case 0x220500:
        case 0x220502: case 0x220504: case 0x220506: case 0x22050a: case 0x220512:
        case 0x22051c: case 0x22051e: case 0x220528: case 0x22052a: case 0x220597:
        case 0x221528:
            INT(1, resource);
            hex->terrain_id = resource;
            hex->terrain_class_id = cls;
            if (cls == 0x2073d) {
                hex->river_mask = 1;
                hex->elevation = -1;
            }
            return true;
        case 0x20164: case 0x20174: case 0x2087a:
            INT(1, resource);
            hex->road_id = resource;
            hex->road_mask |= cls == 0x20164 ? 1 : cls == 0x20174 ? 2 : 4;
            return true;
        case 0x20166: case 0x20168: case 0x2016a: case 0x2009c: case 0x20106:
        case 0x2036a: case 0x2077e:
            INT(1, resource);
            hex->overlay_id = resource;
            hex->overlay_class_id = cls;
            if (cls == 0x20168) hex->elevation = 1;
            if (cls == 0x2016a) hex->elevation = 2;
            return true;
        case ARMY: return read_army(c, m, level, x, y);
        case FLAG: case TUTORIAL: case SONG: case SAMPLE: case MESSAGE: case 0x2056e:
            tag = EVENT_OBJECT;
            break;
        case 0x20100: case 0x20130: case 0x2019a: case 0x20233: case 0x20235:
        case 0x2023a: case 0x2023d: case 0x2024b: case 0x2030a: case 0x2030c:
        case 0x2032e: case 0x2034a: case 0x2034c: case 0x2036e: case 0x20371:
        case 0x2037a: case 0x2038e: case 0x20391: case 0x20393: case 0x2039a:
        case 0x2039e: case 0x203ae: case 0x203be: case 0x203de: case 0x2043e:
        case 0x204ae: case 0x204b3: case 0x204be: case 0x204ce: case 0x2063e:
        case 0x2089a: case 0x2089c: case 0x2089e: case 0x2092e: case 0x2094e:
        case 0x2123f: case 0x21242:
            tag = SITE_OBJECT;
            break;
        default:
            if (site_kind(cls) == AOW_STRUCTURE_OTHER && !prop(r, 98).data) return true;
            tag = SITE_OBJECT;
        }
    }
    if (tag == SITE_OBJECT) {
        aow_map_structure_t *s = push_structure(m);
        CHECK(s);
        *s = (aow_map_structure_t){.class_id = cls, .kind = site_kind(cls),
            .x = x, .y = y, .level = level, .anchor_x = x, .anchor_y = y,
            .race_id = 255, .city_size = cls == CITY, .defenders_mode = cls == CITY ? 3 : 0,
            .production_item_id = -1};
        if (extended) CHECK(read_order(c, &order->sites, m->structure_count - 1));
        CHECK(structure_fields(c, cls, s));
        hex->structure_index = (int32_t)(m->structure_count - 1);
        hex->owner_id = s->owner_player == 255 ? -1 : (int32_t)s->owner_player;
        if (extended || cls != SIGN || !prop(r, 7).data) return true;
    } else CHECK(tag == EVENT_OBJECT);
    aow_map_event_t *e = push_event(m);
    CHECK(e);
    *e = (aow_map_event_t){.class_id = cls, .x = x, .y = y, .level = level};
    if (extended) CHECK(read_order(c, &order->events, m->event_count - 1));
    return event_fields(c, cls, e);
}

static bool hex_fields(Codec c, aow_map_hex_t *h)
{
    FIELD(4, 2, h->flags);
    if (c.r) h->visibility_mask = h->flags;
    if (!c.extended) return true;
    EXTRA(1, h->terrain_id); EXTRA(2, h->terrain_class_id);
    EXTRA(3, h->overlay_id); EXTRA(4, h->overlay_class_id);
    EXTRA(5, h->road_id); EXTRA(6, h->road_mask); EXTRA(7, h->river_mask);
    EXTRA(8, h->elevation); EXTRA(9, h->owner_id); EXTRA(10, h->structure_index);
    EXTRA(11, h->visibility_mask); EXTRA(12, h->stack_count);
    return true;
}

static bool read_cells(Codec c, aow_map_t *m, uint8_t z)
{
    aow_map_level_t *l = &m->levels[z];
    size_t count = (size_t)l->width * l->height;
    Bytes bytes = prop(c.r, 6);
    CHECK(count && bytes.size >= count * 4);
    l->hexes = aow_calloc(count, sizeof(*l->hexes));
    CHECK(l->hexes);
    aow_reader_t source;
    aow_reader_init(&source, bytes.data, bytes.size);
    for (size_t i = 0; i < count; ++i) {
        aow_map_hex_t *h = &l->hexes[i];
        h->owner_id = h->structure_index = -1;
        bool present;
        CHECK(aow_pfs_read_object_stream(c.r, &source, &present));
        if (!present) continue;
        size_t n = aow_pfs_reader_count(c.r);
        for (size_t j = 0; j < n; ++j) {
            int id = key(c.r, j);
            if (id < 50 || (c.extended && id >= EXT && id <= EXT + 12)) continue;
            uint32_t cls;
            CHECK(aow_pfs_read_created_object(c.r, id, &cls));
            if (!cls) continue;
            ++h->stack_count;
            CHECK(classify_and_read_cell_object(c.r, cls, m, z, i % l->width,
                                                i / l->width, h, c.extended, c.order));
            CHECK(end(c));
        }
        CHECK(hex_fields(c, h) && end(c));
    }
    return !aow_reader_remaining(&source);
}

static bool level_class(uint32_t cls)
{
    return cls == 0x20013 || cls == 0x220102 || cls == 0x10102;
}

static bool read_levels(Codec c, aow_map_t *m)
{
    CHECK(child(c, 1) && object(c, 6, 0x10103));
    BYTE(3, m->map_width); BYTE(4, m->map_height); BYTE(5, m->level_count);
    CHECK(m->map_width && m->map_height && m->level_count &&
          m->level_count <= AOW_MAP_MAX_LEVELS && child(c, 1));
    CHECK(aow_pfs_reader_count(c.r) == m->level_count);
    for (uint8_t z = 0; z < m->level_count; ++z) {
        aow_map_level_t *l = &m->levels[z];
        CHECK(aow_pfs_read_created_object(c.r, z, &l->class_id) && level_class(l->class_id));
        l->layer_index = z;
        l->is_dark = z != 0;
        BYTE(3, l->width); BYTE(4, l->height); BYTE(5, l->layer_index);
        EXTRA(1, l->is_dark); EXTRA(2, l->class_id);
        CHECK(read_cells(c, m, z) && end(c));
    }
    return end(c) && end(c) && end(c);
}

static void link_caves(aow_map_t *m)
{
    for (size_t i = 0; i < m->structure_count; ++i) {
        aow_map_structure_t *a = &m->structures[i];
        if (a->kind != AOW_STRUCTURE_CAVE || a->has_link) continue;
        const aow_map_hex_t *h = lookup_hex(m, a->x, a->y, a->level + 1);
        if (!h || h->structure_index < 0 || (size_t)h->structure_index >= m->structure_count)
            continue;
        aow_map_structure_t *b = &m->structures[h->structure_index];
        if (b->kind != AOW_STRUCTURE_CAVE || b->has_link) continue;
        a->has_link = b->has_link = true;
        a->dst_x = b->dst_x = a->x;
        a->dst_y = b->dst_y = a->y;
        a->dst_level = b->level;
        b->dst_level = a->level;
    }
}

static bool write_cell(Writer *writer, const aow_map_t *m, uint8_t z,
                       uint8_t x, uint8_t y, size_t *written)
{
    Codec c = {.w = writer, .extended = true};
    aow_map_hex_t h = m->levels[z].hexes[(size_t)y * m->levels[z].width + x];
    CHECK(hex_fields(c, &h));
    int id = 50;
    if (h.terrain_class_id || h.terrain_id) {
        uint32_t cls = h.terrain_class_id ? h.terrain_class_id :
                       (m->is_tactical ? 0x220500u : 0x20152u);
        CHECK(object(c, id++, cls)); INT(1, h.terrain_id); CHECK(end(c));
    }
    if (h.road_mask || h.road_id) {
        uint32_t cls = h.road_mask & 4 ? 0x2087au : h.road_mask & 2 ? 0x20174u : 0x20164u;
        CHECK(object(c, id++, cls)); INT(1, h.road_id); CHECK(end(c));
    }
    if (h.overlay_class_id || h.overlay_id) {
        CHECK(object(c, id++, h.overlay_class_id ? h.overlay_class_id : 0x20166u));
        INT(1, h.overlay_id); CHECK(end(c));
    }
    for (size_t i = 0; i < m->structure_count; ++i) {
        aow_map_structure_t s = m->structures[i];
        if (s.level != z || s.x != x || s.y != y) continue;
        uint32_t cls = s.class_id ? s.class_id : 0x20100u;
        uint32_t tag = SITE_OBJECT, index = (uint32_t)i;
        CHECK(object(c, id++, cls)); EXTRA(0, tag); EXTRA(31, index);
        CHECK(structure_fields(c, cls, &s) && end(c));
        ++written[0];
    }
    for (size_t i = 0; i < m->unit_count; ++i) {
        const aow_map_unit_t *first = &m->units[i];
        if (first->level != z || first->x != x || first->y != y) continue;
        size_t prior = 0;
        for (size_t j = 0; j < i; ++j) {
            const aow_map_unit_t *u = &m->units[j];
            if (u->level == z && u->x == x && u->y == y && u->stack_id == first->stack_id)
                ++prior;
        }
        if (prior % 8) continue;
        CHECK(object(c, id++, ARMY));
        uint8_t facing = first->facing, owner = first->owner_player;
        uint8_t dx = first->dst_x, dy = first->dst_y, dz = first->dst_level;
        BYTE(9, facing); CHECK(child(c, 10));
        BYTE(4, owner); BYTE(8, dx); BYTE(9, dy); BYTE(10, dz);
        CHECK(child(c, 1));
        int slot = 0;
        for (size_t j = i; j < m->unit_count && slot < 8; ++j) {
            aow_map_unit_t u = m->units[j];
            if (u.level != z || u.x != x || u.y != y || u.stack_id != first->stack_id) continue;
            uint32_t cls = u.class_id ? u.class_id : (u.is_leader ? LEADER : u.is_hero ? HERO : UNIT);
            uint32_t index = (uint32_t)j;
            CHECK(object(c, slot++, cls)); EXTRA(31, index);
            CHECK(unit_fields(c, cls, &u) && end(c));
            ++written[1];
        }
        CHECK(end(c) && end(c) && end(c));
    }
    for (size_t i = 0; i < m->event_count; ++i) {
        aow_map_event_t e = m->events[i];
        if (e.level != z || e.x != x || e.y != y) continue;
        uint32_t cls = e.class_id ? e.class_id : MESSAGE;
        uint32_t tag = EVENT_OBJECT, index = (uint32_t)i;
        CHECK(object(c, id++, cls)); EXTRA(0, tag); EXTRA(31, index);
        CHECK(event_fields(c, cls, &e) && end(c));
        ++written[2];
    }
    return true;
}

static bool write_levels(Codec c, const aow_map_t *m)
{
    uint8_t width = m->map_width, height = m->map_height, count = m->level_count;
    CHECK(child(c, 1) && object(c, 6, 0x10103));
    BYTE(3, width); BYTE(4, height); BYTE(5, count);
    CHECK(child(c, 1));
    size_t written[3] = {0};
    for (uint8_t z = 0; z < count; ++z) {
        const aow_map_level_t *l = &m->levels[z];
        uint32_t cls = l->class_id ? l->class_id : (m->is_tactical ? 0x220102u : 0x20013u);
        uint8_t w = l->width, h = l->height, layer = l->layer_index;
        bool dark = l->is_dark;
        uint32_t original_class = l->class_id;
        CHECK(object(c, z, cls));
        BYTE(3, w); BYTE(4, h); if (layer || c.extended) BYTE(5, layer);
        EXTRA(1, dark); EXTRA(2, original_class);
        aow_writer_t cells;
        aow_writer_init(&cells);
        bool ok = true;
        for (unsigned y = 0; ok && y < h; ++y) {
            for (unsigned x = 0; ok && x < w; ++x) {
                Writer cell;
                if (!aow_pfs_writer_init(&cell)) { ok = false; break; }
                ok = write_cell(&cell, m, z, (uint8_t)x, (uint8_t)y, written) &&
                     aow_pfs_write_object_stream(&cells, &cell);
                aow_pfs_writer_destroy(&cell);
            }
        }
        if (ok) ok = aow_pfs_write_raw_bytes(c.w, 6, cells.data, cells.size);
        aow_writer_destroy(&cells);
        CHECK(ok && end(c));
    }
    return written[0] == m->structure_count && written[1] == m->unit_count &&
           written[2] == m->event_count && end(c) && end(c) && end(c);
}

static bool reorder(void *items, size_t count, size_t width, uint32_t *order)
{
    if (!count) return true;
    uint8_t *copy = aow_malloc(count * width);
    uint8_t *seen = aow_calloc(count, 1);
    if (!copy || !seen) { aow_free(copy); aow_free(seen); return false; }
    bool ok = true;
    for (size_t i = 0; i < count; ++i) {
        if (order[i] >= count || seen[order[i]]) { ok = false; break; }
        seen[order[i]] = 1;
        memcpy(copy + (size_t)order[i] * width, (uint8_t *)items + i * width, width);
    }
    if (ok) memcpy(items, copy, count * width);
    aow_free(copy); aow_free(seen);
    return ok;
}

bool aow_map_read_pfs_root(Reader *reader, uint32_t class_id, aow_map_t *out)
{
    CHECK(reader && out);
    memset(out, 0, sizeof(*out));
    out->map_class_id = class_id;
    out->is_tactical = class_id == AOW_MAP_CLASS_TACTICAL;
    out->version = 16;
    Order order = {0};
    Codec c = {.r = reader, .extended = prop(reader, EXT).data != NULL, .order = &order};
    bool ok = metadata(c, out) && players(c, out) && read_levels(c, out);
    if (ok && c.extended)
        ok = reorder(out->structures, out->structure_count, sizeof(*out->structures), order.sites) &&
             reorder(out->units, out->unit_count, sizeof(*out->units), order.units) &&
             reorder(out->events, out->event_count, sizeof(*out->events), order.events);
    if (ok && !c.extended) link_caves(out);
    aow_free(order.sites); aow_free(order.units); aow_free(order.events);
    if (!ok) { aow_map_free(out); return false; }
    out->canonical_hash = aow_map_compute_hash(out);
    return true;
}

bool aow_map_write_pfs_root(Writer *writer, const aow_map_t *map)
{
    CHECK(writer && map && map->level_count && map->level_count <= AOW_MAP_MAX_LEVELS &&
          map->map_width && map->map_height && (!map->player_count || map->players) &&
          (!map->structure_count || map->structures) && (!map->unit_count || map->units) &&
          (!map->event_count || map->events) && map->structure_count <= UINT32_MAX &&
          map->unit_count <= UINT32_MAX && map->event_count <= UINT32_MAX);
    for (uint8_t z = 0; z < map->level_count; ++z)
        CHECK(map->levels[z].hexes && map->levels[z].width && map->levels[z].height);
    Codec c = {.w = writer, .extended = true};
    aow_map_t copy = *map;
    return aow_pfs_write_bool(writer, EXT, true) && metadata(c, &copy) &&
           players(c, &copy) && write_levels(c, map);
}

bool aow_map_load_hsm_memory(const void *data, size_t size, aow_map_t *out)
{
    CHECK(data && out);
    uint8_t *raw = NULL;
    size_t len = 0;
    if (!aow_cfs_decompress(data, size, 0, &raw, &len)) return false;
    bool ok = len >= 19 && le32(raw) == 16 && !memcmp(raw + 4, "HSM\0", 4) &&
              le32(raw + 8) == 0 && (le32(raw + 12) == AOW_MAP_CLASS_STRATEGIC ||
              le32(raw + 12) == AOW_MAP_CLASS_TACTICAL) && raw[16] == 1 &&
              raw[17] == 0 && raw[18] == 0;
    if (ok) {
        Reader reader;
        ok = aow_pfs_reader_init(&reader, raw + 19, len - 19);
        if (ok) {
            ok = aow_map_read_pfs_root(&reader, le32(raw + 12), out);
            aow_pfs_reader_destroy(&reader);
        }
    }
    aow_free(raw);
    return ok;
}

bool aow_map_load_hsm(const char *path, aow_map_t *out)
{
    uint8_t *data = NULL;
    size_t size = 0;
    CHECK(path && out && aow_file_read_all(path, 0, &data, &size));
    bool ok = aow_map_load_hsm_memory(data, size, out);
    aow_free(data);
    return ok;
}

bool aow_map_save_hsm_memory(const aow_map_t *map, uint8_t **out, size_t *size)
{
    CHECK(map && out && size);
    *out = NULL; *size = 0;
    Writer root;
    CHECK(aow_pfs_writer_init(&root));
    uint8_t *table = NULL;
    size_t table_size = 0;
    bool ok = aow_map_write_pfs_root(&root, map) &&
              aow_pfs_writer_finish(&root, &table, &table_size);
    aow_pfs_writer_destroy(&root);
    aow_writer_t raw;
    aow_writer_init(&raw);
    uint32_t cls = map->is_tactical ? AOW_MAP_CLASS_TACTICAL : AOW_MAP_CLASS_STRATEGIC;
    static const uint8_t wrapper[] = {1, 0, 0};
    if (ok) ok = aow_writer_write_u32(&raw, 16) && aow_writer_write_bytes(&raw, "HSM\0", 4) &&
                 aow_writer_write_u32(&raw, 0) && aow_writer_write_u32(&raw, cls) &&
                 aow_writer_write_bytes(&raw, wrapper, sizeof(wrapper)) &&
                 aow_writer_write_bytes(&raw, table, table_size) &&
                 aow_cfs_compress(raw.data, raw.size, 2, out, size);
    aow_free(table); aow_writer_destroy(&raw);
    return ok;
}

bool aow_map_save_hsm(const char *path, const aow_map_t *map)
{
    uint8_t *data = NULL;
    size_t size = 0;
    CHECK(path && aow_map_save_hsm_memory(map, &data, &size));
    bool ok = aow_file_write_all(path, data, size);
    aow_free(data);
    return ok;
}
