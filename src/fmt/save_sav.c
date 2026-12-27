/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "fmt/aow_map_fmt.h"
#include "platform/aow_platform.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#define SAVE_EXT 0x414f5780
#define CHECK(x) do { if (!(x)) return false; } while (0)

void aow_save_init(aow_save_t *save)
{
    if (!save) return;
    *save = (aow_save_t){.format_version = 2, .is_cleanroom_ext = true};
    aow_map_init(&save->map);
}

void aow_save_free(aow_save_t *save)
{
    if (!save) return;
    aow_free(save->save_name);
    aow_free(save->campaign_filename);
    aow_map_free(&save->map);
    aow_free(save->sim_snapshot);
    aow_save_init(save);
}

static uint64_t hash_number(uint64_t h, uint64_t v)
{
    for (int i = 0; i < 8; ++i, v >>= 8)
        h = (h ^ (uint8_t)v) * UINT64_C(1099511628211);
    return h;
}

static uint64_t hash_text(uint64_t h, const char *s)
{
    if (s) while (*s) h = (h ^ (uint8_t)*s++) * UINT64_C(1099511628211);
    return h * UINT64_C(1099511628211);
}

uint64_t aow_save_compute_hash(const aow_save_t *save)
{
    if (!save) return 0;
    uint64_t h = UINT64_C(14695981039346656037);
#define NUM(v) h = hash_number(h, (uint64_t)(v))
#define STR(v) h = hash_text(h, (v))
    NUM(save->format_version); NUM(save->is_cleanroom_ext); STR(save->save_name);
    NUM(save->turn_number); NUM(save->active_player); NUM(save->rng_state);
    NUM(save->sim_tick); NUM(save->has_campaign_state); STR(save->campaign_filename);
    NUM(save->campaign_node_id); NUM(save->campaign_transfer_points);
    NUM(save->campaign_difficulty); NUM(aow_map_compute_hash(&save->map));
    if (save->sim_snapshot && save->sim_snapshot_size > 0) {
        NUM(save->sim_snapshot_size);
        for (size_t i = 0; i < save->sim_snapshot_size; ++i)
            h = (h ^ save->sim_snapshot[i]) * UINT64_C(1099511628211);
    }
#undef NUM
#undef STR
    return h;
}

static bool read_string(aow_pfs_reader_t *r, int id, char **out)
{
    aow_fmt_bytes_t b;
    CHECK(aow_pfs_read_string(r, id, &b));
    if (!b.data) return true;
    CHECK(b.size < SIZE_MAX && !memchr(b.data, 0, b.size));
    *out = aow_malloc(b.size + 1);
    CHECK(*out);
    memcpy(*out, b.data, b.size);
    (*out)[b.size] = 0;
    return true;
}

static bool write_string(aow_pfs_writer_t *w, int id, const char *s)
{
    if (!s) return true;
    return *s ? aow_pfs_write_string(w, id, s, strlen(s)) :
                aow_pfs_write_raw_bytes(w, id, s, 1);
}

static bool read_u32(aow_pfs_reader_t *r, int id, uint32_t *out)
{
    int32_t n;
    CHECK(aow_pfs_read_i32(r, id, &n));
    *out = (uint32_t)n;
    return true;
}

static bool write_u32(aow_pfs_writer_t *w, int id, uint32_t value)
{
    uint8_t bytes[4] = {(uint8_t)value, (uint8_t)(value >> 8),
                        (uint8_t)(value >> 16), (uint8_t)(value >> 24)};
    return aow_pfs_write_raw_bytes(w, id, bytes, sizeof(bytes));
}

static bool read_extension(aow_pfs_reader_t *r, aow_save_t *s)
{
    uint32_t lo, hi;
    int32_t difficulty;
    CHECK(read_u32(r, 1, &s->format_version) && read_string(r, 2, &s->save_name) &&
          read_u32(r, 3, &s->turn_number) && aow_pfs_read_u8(r, 4, &s->active_player) &&
          read_u32(r, 5, &lo) && read_u32(r, 6, &hi));
    s->rng_state = (uint64_t)hi << 32 | lo;
    CHECK(read_u32(r, 7, &lo) && read_u32(r, 8, &hi));
    s->sim_tick = (uint64_t)hi << 32 | lo;
    CHECK(aow_pfs_read_bool(r, 9, &s->has_campaign_state) &&
          read_string(r, 10, &s->campaign_filename) &&
          aow_pfs_read_i32(r, 11, &s->campaign_node_id) &&
          aow_pfs_read_i32(r, 12, &s->campaign_transfer_points) &&
          aow_pfs_read_i32(r, 13, &difficulty));
    uint32_t snap_size = 0;
    aow_fmt_bytes_t snap_size_prop = {0};
    if (aow_pfs_reader_property(r, 14, &snap_size_prop) && snap_size_prop.data) {
        CHECK(read_u32(r, 14, &snap_size));
    }
    if (snap_size > 0) {
        aow_fmt_bytes_t blob = {0};
        CHECK(snap_size <= AOW_SAVE_MAX_SIM_SNAPSHOT_BYTES &&
              aow_pfs_reader_property(r, 15, &blob) &&
              blob.data && blob.size >= snap_size);
        s->sim_snapshot = aow_malloc(snap_size);
        CHECK(s->sim_snapshot);
        memcpy(s->sim_snapshot, blob.data, snap_size);
        s->sim_snapshot_size = snap_size;
    }
    s->campaign_difficulty = (aow_campaign_difficulty_t)difficulty;
    s->is_cleanroom_ext = true;
    return true;
}

static bool write_extension(aow_pfs_writer_t *w, const aow_save_t *s)
{
    return aow_pfs_write_child_object(w, SAVE_EXT) &&
           write_u32(w, 1, s->format_version ? s->format_version : 2) &&
           write_string(w, 2, s->save_name) && write_u32(w, 3, s->turn_number) &&
           aow_pfs_write_u8(w, 4, s->active_player) &&
           write_u32(w, 5, (uint32_t)s->rng_state) && write_u32(w, 6, (uint32_t)(s->rng_state >> 32)) &&
           write_u32(w, 7, (uint32_t)s->sim_tick) && write_u32(w, 8, (uint32_t)(s->sim_tick >> 32)) &&
           aow_pfs_write_bool(w, 9, s->has_campaign_state) &&
           write_string(w, 10, s->campaign_filename) &&
           aow_pfs_write_i32(w, 11, s->campaign_node_id) &&
           aow_pfs_write_i32(w, 12, s->campaign_transfer_points) &&
           aow_pfs_write_i32(w, 13, (int32_t)s->campaign_difficulty) &&
           (!(s->sim_snapshot && s->sim_snapshot_size > 0) ||
            (s->sim_snapshot_size <= AOW_SAVE_MAX_SIM_SNAPSHOT_BYTES &&
             write_u32(w, 14, (uint32_t)s->sim_snapshot_size) &&
             aow_pfs_write_raw_bytes(w, 15, s->sim_snapshot, s->sim_snapshot_size))) &&
           aow_pfs_writer_pop(w);
}

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static bool load_memory(const void *data, size_t size, aow_save_t *out, unsigned depth)
{
    static const uint8_t cam_header[] = {1, 0, 0, 0, 0x50, 0x22, 0};
    if (!data || depth > 16) return false;
    uint8_t *raw = NULL;
    size_t len = size;
    if (!(size >= sizeof(cam_header) && !memcmp(data, cam_header, sizeof(cam_header)))) {
        if (!aow_cfs_decompress(data, size, 0, &raw, &len)) return false;
        data = raw;
    }
    bool ok = false;
    if (len >= sizeof(cam_header) && !memcmp(data, cam_header, sizeof(cam_header))) {
        aow_campaign_t cam;
        if (aow_campaign_load_cam_memory(data, len, &cam)) {
            ok = cam.has_embedded_save && load_memory(cam.embedded_save_data, cam.embedded_save_size, out, depth + 1);
            if (ok) {
                out->has_campaign_state = true;
                out->campaign_node_id = cam.current_node_id;
                out->campaign_transfer_points = cam.transfer_points;
                out->campaign_difficulty = cam.difficulty;
            }
            aow_campaign_free(&cam);
        }
    } else if (raw && len >= 19 && le32(raw) == 16 && !memcmp(raw + 4, "HSM\0", 4) &&
               le32(raw + 8) == 0 && (le32(raw + 12) == AOW_MAP_CLASS_STRATEGIC ||
               le32(raw + 12) == AOW_MAP_CLASS_TACTICAL) && raw[16] == 1 && !raw[17] && !raw[18]) {
        aow_pfs_reader_t r = {0};
        bool present = false;
        ok = aow_pfs_reader_init(&r, raw + 19, len - 19) &&
             aow_map_read_pfs_root(&r, le32(raw + 12), &out->map) &&
             aow_pfs_read_child_object(&r, SAVE_EXT, &present);
        if (ok && present) ok = read_extension(&r, out) && aow_pfs_reader_pop(&r);
        if (ok && !present) {
            out->is_cleanroom_ext = false;
            out->format_version = 1;
            out->turn_number = out->map.day_turn;
            out->active_player = out->map.active_player;
            out->rng_state = out->map.rng_seed;
        }
        aow_pfs_reader_destroy(&r);
    }
    aow_free(raw);
    return ok;
}

bool aow_save_load_sav_memory(const void *data, size_t size, aow_save_t *out)
{
    CHECK(out);
    aow_save_init(out);
    if (!load_memory(data, size, out, 0)) { aow_save_free(out); return false; }
    out->state_hash = aow_save_compute_hash(out);
    return true;
}

bool aow_save_load_sav(const char *path, aow_save_t *out)
{
    uint8_t *data = NULL;
    size_t size = 0;
    CHECK(path && out && aow_file_read_all(path, 0, &data, &size));
    bool ok = aow_save_load_sav_memory(data, size, out);
    aow_free(data);
    return ok;
}

bool aow_save_save_sav_memory(const aow_save_t *save, uint8_t **out, size_t *size)
{
    CHECK(save && out && size);
    *out = NULL; *size = 0;
    aow_pfs_writer_t w;
    CHECK(aow_pfs_writer_init(&w));
    uint8_t *table = NULL;
    size_t table_size = 0;
    bool ok = aow_map_write_pfs_root(&w, &save->map) && write_extension(&w, save) &&
              aow_pfs_writer_finish(&w, &table, &table_size);
    aow_pfs_writer_destroy(&w);
    aow_writer_t raw;
    aow_writer_init(&raw);
    static const uint8_t wrapper[] = {1, 0, 0};
    uint32_t cls = save->map.is_tactical ? AOW_MAP_CLASS_TACTICAL : AOW_MAP_CLASS_STRATEGIC;
    if (ok) ok = aow_writer_write_u32(&raw, 16) && aow_writer_write_bytes(&raw, "HSM\0", 4) &&
                 aow_writer_write_u32(&raw, 0) && aow_writer_write_u32(&raw, cls) &&
                 aow_writer_write_bytes(&raw, wrapper, sizeof(wrapper)) &&
                 aow_writer_write_bytes(&raw, table, table_size) &&
                 aow_cfs_compress(raw.data, raw.size, 2, out, size);
    aow_free(table);
    aow_writer_destroy(&raw);
    return ok;
}

bool aow_save_save_sav(const char *path, const aow_save_t *save)
{
    uint8_t *data = NULL;
    size_t size = 0;
    CHECK(path && aow_save_save_sav_memory(save, &data, &size));
    bool ok = aow_file_write_all(path, data, size);
    aow_free(data);
    return ok;
}

bool aow_save_write_rolling_autosave(const aow_save_t *save, const char *dir_path,
                                     char *out_path, size_t out_path_cap)
{
    CHECK(save && dir_path && *dir_path);
    char paths[AOW_SAVE_AUTOSAVE_SLOTS + 1][4096];
    size_t len = strlen(dir_path);
    const char *sep = dir_path[len - 1] == '/' ? "" : "/";
    int n = snprintf(paths[0], sizeof(paths[0]), "%s%sautosave_tmp.sav", dir_path, sep);
    CHECK(n >= 0 && (size_t)n < sizeof(paths[0]));
    for (int i = 1; i <= AOW_SAVE_AUTOSAVE_SLOTS; ++i) {
        n = snprintf(paths[i], sizeof(paths[i]), "%s%sautosave_%d.sav", dir_path, sep, i);
        CHECK(n >= 0 && (size_t)n < sizeof(paths[i]));
    }
    CHECK(!out_path || !out_path_cap || strlen(paths[1]) < out_path_cap);
    if (!aow_save_save_sav(paths[0], save)) { remove(paths[0]); return false; }
    for (int i = AOW_SAVE_AUTOSAVE_SLOTS - 1; i >= 1; --i) {
        if (rename(paths[i], paths[i + 1]) != 0 && errno != ENOENT) {
            remove(paths[0]);
            return false;
        }
    }
    if (rename(paths[0], paths[1]) != 0) { remove(paths[0]); return false; }
    if (out_path && out_path_cap) memcpy(out_path, paths[1], strlen(paths[1]) + 1);
    return true;
}
