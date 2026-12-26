/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "fmt/aow_map_fmt.h"
#include "platform/aow_platform.h"

#include <string.h>

typedef aow_pfs_reader_t Reader;
typedef aow_pfs_writer_t Writer;
typedef aow_fmt_bytes_t Bytes;

#define CHECK(expr) do { if (!(expr)) return false; } while (0)
enum { DESCRIPTION = 0x414f5701, START_NODE, ENDINGS };
static const uint8_t header[] = {1, 0, 0, 0, 0x50, 0x22, 0};

void aow_campaign_init(aow_campaign_t *c)
{
    if (!c) return;
    *c = (aow_campaign_t){.starting_node_id = -1, .current_node_id = -1,
                          .difficulty = AOW_CAM_HARD, .mode_flag = 1};
    for (size_t i = 0; i < AOW_CAM_MAX_NODES; ++i)
        c->nodes[i] = (aow_campaign_node_t){.branch_targets = {-1, -1, -1},
                                            .next_on_victory = -1, .next_on_defeat = -1};
}

void aow_campaign_free(aow_campaign_t *c)
{
    if (!c) return;
    aow_free(c->title);
    aow_free(c->description);
    aow_free(c->visited_node_ids);
    aow_free(c->scenario_outcomes);
    aow_free(c->embedded_save_data);
    for (size_t i = 0; i < c->node_count && i < AOW_CAM_MAX_NODES; ++i) {
        aow_campaign_node_t *n = &c->nodes[i];
        aow_free(n->scenario_filename);
        aow_free(n->music_filename);
        aow_free(n->editor_id);
        aow_free(n->title);
        aow_free(n->rival_status);
    }
    aow_campaign_init(c);
}

const aow_campaign_node_t *aow_campaign_find_node(const aow_campaign_t *c, int32_t id)
{
    if (!c || id < 0 || c->node_count > AOW_CAM_MAX_NODES) return NULL;
    for (size_t i = 0; i < c->node_count; ++i)
        if (c->nodes[i].node_id == id) return &c->nodes[i];
    return NULL;
}

bool aow_campaign_validate_graph(const aow_campaign_t *c)
{
    CHECK(c && c->node_count && c->node_count <= AOW_CAM_MAX_NODES);
    const aow_campaign_node_t *start = aow_campaign_find_node(c, c->starting_node_id);
    CHECK(start);
    int edges[AOW_CAM_MAX_NODES][AOW_CAM_MAX_BRANCHES + 1];
    for (size_t i = 0; i < c->node_count; ++i) {
        const aow_campaign_node_t *n = &c->nodes[i];
        CHECK(aow_campaign_find_node(c, n->node_id) == n);
        for (size_t k = 0; k <= AOW_CAM_MAX_BRANCHES; ++k) {
            int32_t id = k == AOW_CAM_MAX_BRANCHES ? n->next_on_defeat : n->branch_targets[k];
            const aow_campaign_node_t *dst = aow_campaign_find_node(c, id);
            CHECK(id < 0 || dst);
            edges[i][k] = dst ? (int)(dst - c->nodes) : -1;
        }
    }
    bool visited[AOW_CAM_MAX_NODES] = {false};
    int queue[AOW_CAM_MAX_NODES] = {(int)(start - c->nodes)};
    visited[queue[0]] = true;
    size_t tail = 1;
    for (size_t head = 0; head < tail; ++head) {
        int i = queue[head];
        if (c->nodes[i].is_victory_ending) return true;
        for (size_t k = 0; k < AOW_CAM_MAX_BRANCHES; ++k) {
            int j = edges[i][k];
            if (j < 0 || visited[j]) continue;
            visited[j] = true;
            queue[tail++] = j;
        }
    }
    return false;
}

static bool read_string(Reader *r, int id, char **out)
{
    Bytes b;
    CHECK(aow_pfs_read_string(r, id, &b));
    if (!b.data) return true;
    CHECK(b.size < SIZE_MAX && !memchr(b.data, 0, b.size));
    *out = aow_malloc(b.size + 1);
    CHECK(*out);
    memcpy(*out, b.data, b.size);
    (*out)[b.size] = 0;
    return true;
}

static bool read_node(Reader *r, aow_campaign_node_t *n)
{
    CHECK(aow_pfs_read_i32(r, 9, &n->node_id) &&
          read_string(r, 10, &n->editor_id) && read_string(r, 11, &n->scenario_filename) &&
          read_string(r, 12, &n->music_filename) && read_string(r, 13, &n->title) &&
          read_string(r, 14, &n->rival_status) && aow_pfs_read_i32(r, 16, &n->map_x) &&
          aow_pfs_read_i32(r, 17, &n->map_y) && aow_pfs_read_u8(r, 22, &n->act_stage));
    Bytes b;
    if (aow_pfs_reader_property(r, 21, &b)) {
        int32_t *edges;
        size_t count;
        CHECK(aow_pfs_decode_int_list(b.data, b.size, &edges, &count));
        if (count >= 4) {
            for (size_t k = 0; k < AOW_CAM_MAX_BRANCHES; ++k) {
                n->branch_targets[k] = edges[k];
                if (edges[k] >= 0) ++n->branch_count;
            }
            n->next_on_victory = edges[0];
            n->next_on_defeat = edges[3];
        }
        aow_free(edges);
    }
    n->has_scenario = n->scenario_filename && n->scenario_filename[0];
    n->is_victory_ending = n->has_scenario && !n->branch_count;
    n->is_defeat_ending = !n->has_scenario && !n->branch_count;
    if (aow_pfs_reader_property(r, ENDINGS, &b)) {
        uint8_t flags;
        CHECK(aow_pfs_read_u8(r, ENDINGS, &flags));
        n->is_victory_ending = (flags & 1) != 0;
        n->is_defeat_ending = (flags & 2) != 0;
    }
    return true;
}

static bool read_campaign(Reader *r, aow_campaign_t *c)
{
    int32_t len;
    Bytes b;
    CHECK(aow_pfs_read_i32(r, 5, &len) && len >= 0);
    if (len) {
        CHECK(aow_pfs_reader_property(r, 6, &b) && b.size >= (size_t)len);
        c->embedded_save_data = aow_malloc((size_t)len);
        CHECK(c->embedded_save_data);
        memcpy(c->embedded_save_data, b.data, (size_t)len);
        c->embedded_save_size = (size_t)len;
        c->has_embedded_save = true;
    } else CHECK(!aow_pfs_reader_property(r, 6, &b) || !b.size);
    bool present;
    CHECK(aow_pfs_read_child_object(r, 7, &present));
    if (present)
        CHECK(aow_pfs_read_i32(r, 24, &c->transfer_gold) &&
              aow_pfs_read_i32(r, 25, &c->transfer_mana) &&
              aow_pfs_read_i32(r, 26, &c->transfer_points) && aow_pfs_reader_pop(r));
    CHECK(aow_pfs_read_child_object(r, 10, &present));
    if (present) {
        CHECK(aow_pfs_read_children_list(r, 1, &present));
        if (present) {
            size_t count = aow_pfs_reader_count(r);
            CHECK(count <= AOW_CAM_MAX_NODES);
            for (size_t i = 0; i < count; ++i) {
                int32_t key;
                size_t offset;
                uint32_t cls;
                CHECK(aow_pfs_reader_entry(r, i, &key, &offset) &&
                      aow_pfs_read_created_object(r, key, &cls) && cls == AOW_CAM_CLASS_SCENARIO);
                CHECK(read_node(r, &c->nodes[c->node_count++]) && aow_pfs_reader_pop(r));
            }
            CHECK(aow_pfs_reader_pop(r));
        }
        CHECK(aow_pfs_reader_pop(r));
    }
    CHECK(read_string(r, 12, &c->title) && read_string(r, DESCRIPTION, &c->description) &&
          aow_pfs_read_bool(r, 15, &c->is_finished) && aow_pfs_read_i32(r, 30, &c->faction_index));
    if (aow_pfs_reader_property(r, 13, &b)) CHECK(aow_pfs_read_i32(r, 13, &c->current_node_id));
    if (aow_pfs_reader_property(r, 14, &b))
        CHECK(aow_pfs_decode_int_list(b.data, b.size, &c->visited_node_ids, &c->visited_count));
    if (aow_pfs_reader_property(r, 16, &b))
        CHECK(aow_pfs_decode_byte_list(b.data, b.size, &c->scenario_outcomes, &c->outcome_count));
    if (aow_pfs_reader_property(r, 17, &b)) {
        uint8_t difficulty;
        CHECK(aow_pfs_read_u8(r, 17, &difficulty));
        c->difficulty = difficulty;
    }
    if (aow_pfs_reader_property(r, 19, &b)) CHECK(aow_pfs_read_u8(r, 19, &c->mode_flag));
    if (c->node_count) c->starting_node_id = c->nodes[0].node_id;
    if (aow_pfs_reader_property(r, START_NODE, &b))
        CHECK(aow_pfs_read_i32(r, START_NODE, &c->starting_node_id));
    return true;
}

bool aow_campaign_load_cam_memory(const void *data, size_t size, aow_campaign_t *out)
{
    CHECK(out);
    aow_campaign_init(out);
    CHECK(data);
    uint8_t *raw = NULL;
    if (aow_cfs_is_compressed(data, size)) {
        CHECK(aow_cfs_decompress(data, size, 0, &raw, &size));
        data = raw;
    }
    Reader r = {0};
    bool ok = size >= sizeof(header) && !memcmp(data, header, sizeof(header)) &&
              aow_pfs_reader_init(&r, (const uint8_t *)data + sizeof(header), size - sizeof(header)) &&
              read_campaign(&r, out);
    aow_pfs_reader_destroy(&r);
    aow_free(raw);
    if (!ok) aow_campaign_free(out);
    return ok;
}

bool aow_campaign_load_cam(const char *path, aow_campaign_t *out)
{
    uint8_t *data;
    size_t size;
    CHECK(path && out && aow_file_read_all(path, 0, &data, &size));
    bool ok = aow_campaign_load_cam_memory(data, size, out);
    aow_free(data);
    return ok;
}

static bool write_string(Writer *w, int id, const char *s)
{
    if (!s) return true;
    return *s ? aow_pfs_write_string(w, id, s, strlen(s)) : aow_pfs_write_raw_bytes(w, id, s, 1);
}

/* Zero is a valid node ID, distinct from an absent property. */
static bool write_id(Writer *w, int id, int32_t value)
{
    static const uint8_t zero[4] = {0};
    return value ? aow_pfs_write_i32(w, id, value) : aow_pfs_write_raw_bytes(w, id, zero, 4);
}

static bool write_list(Writer *w, int id, const void *values, size_t count, bool bytes)
{
    aow_writer_t buf;
    aow_writer_init(&buf);
    bool ok = bytes ? aow_pfs_encode_byte_list(&buf, values, count, 0)
                    : aow_pfs_encode_int_list(&buf, values, count, 0);
    if (ok) ok = aow_pfs_write_raw_bytes(w, id, buf.data, buf.size);
    aow_writer_destroy(&buf);
    return ok;
}

static bool write_campaign(Writer *w, const aow_campaign_t *c)
{
    CHECK(c->node_count <= AOW_CAM_MAX_NODES && c->embedded_save_size <= INT32_MAX &&
          c->has_embedded_save == (c->embedded_save_size != 0));
    if (c->has_embedded_save)
        CHECK(c->embedded_save_data && aow_pfs_write_i32(w, 5, (int32_t)c->embedded_save_size) &&
              aow_pfs_write_raw_bytes(w, 6, c->embedded_save_data, c->embedded_save_size));
    CHECK(aow_pfs_write_child_object(w, 7) && aow_pfs_write_i32(w, 24, c->transfer_gold) &&
          aow_pfs_write_i32(w, 25, c->transfer_mana) && aow_pfs_write_i32(w, 26, c->transfer_points) &&
          aow_pfs_writer_pop(w) && aow_pfs_write_child_object(w, 10) &&
          aow_pfs_write_children_list(w, 1));
    for (size_t i = 0; i < c->node_count; ++i) {
        const aow_campaign_node_t *n = &c->nodes[i];
        int32_t edges[] = {n->branch_targets[0], n->branch_targets[1],
                           n->branch_targets[2], n->next_on_defeat};
        uint8_t flags = n->is_victory_ending | (n->is_defeat_ending << 1);
        CHECK(aow_pfs_write_created_object(w, (int)i, AOW_CAM_CLASS_SCENARIO) &&
              write_id(w, 9, n->node_id) && write_string(w, 10, n->editor_id) &&
              write_string(w, 11, n->scenario_filename) && write_string(w, 12, n->music_filename) &&
              write_string(w, 13, n->title) && write_string(w, 14, n->rival_status) &&
              aow_pfs_write_i32(w, 16, n->map_x) && aow_pfs_write_i32(w, 17, n->map_y) &&
              write_list(w, 21, edges, 4, false) && aow_pfs_write_u8(w, 22, n->act_stage) &&
              aow_pfs_write_raw_bytes(w, ENDINGS, &flags, 1) && aow_pfs_writer_pop(w));
    }
    uint8_t difficulty = (uint8_t)c->difficulty;
    return aow_pfs_writer_pop(w) && aow_pfs_writer_pop(w) &&
           write_string(w, 12, c->title) && write_id(w, 13, c->current_node_id) &&
           write_list(w, 14, c->visited_node_ids, c->visited_count, false) &&
           aow_pfs_write_bool(w, 15, c->is_finished) &&
           write_list(w, 16, c->scenario_outcomes, c->outcome_count, true) &&
           aow_pfs_write_raw_bytes(w, 17, &difficulty, 1) &&
           aow_pfs_write_raw_bytes(w, 19, &c->mode_flag, 1) &&
           aow_pfs_write_i32(w, 30, c->faction_index) &&
           write_string(w, DESCRIPTION, c->description) && write_id(w, START_NODE, c->starting_node_id);
}

bool aow_campaign_save_cam_memory(const aow_campaign_t *c, uint8_t **out, size_t *size)
{
    CHECK(out && size);
    *out = NULL;
    *size = 0;
    Writer w;
    CHECK(c && aow_pfs_writer_init(&w));
    uint8_t *table = NULL;
    size_t len = 0;
    bool ok = write_campaign(&w, c) && aow_pfs_writer_finish(&w, &table, &len);
    aow_pfs_writer_destroy(&w);
    if (ok && len <= SIZE_MAX - sizeof(header)) {
        *out = aow_malloc(sizeof(header) + len);
        if (*out) {
            memcpy(*out, header, sizeof(header));
            memcpy(*out + sizeof(header), table, len);
            *size = sizeof(header) + len;
        }
    }
    aow_free(table);
    return *out != NULL;
}

bool aow_campaign_save_cam(const char *path, const aow_campaign_t *c)
{
    uint8_t *data;
    size_t size;
    CHECK(path && aow_campaign_save_cam_memory(c, &data, &size));
    bool ok = aow_file_write_all(path, data, size);
    aow_free(data);
    return ok;
}
