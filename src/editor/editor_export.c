/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "editor/aow_editor.h"
#include "platform/aow_platform.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <zlib.h>

static bool put_text(aow_writer_t *w, const char *s)
{
    return aow_writer_write_bytes(w, s, strlen(s));
}

static bool put_field(aow_writer_t *w, const char *key, const char *value)
{
    if (!put_text(w, key) || !put_text(w, " = \"")) return false;
    for (const unsigned char *p = (const unsigned char *)value; *p; ++p) {
        const char *escape;
        char unicode[7];
        switch (*p) {
        case '\\': escape = "\\\\"; break;
        case '"': escape = "\\\""; break;
        case '\n': escape = "\\n"; break;
        case '\r': escape = "\\r"; break;
        case '\t': escape = "\\t"; break;
        default:
            if (*p >= 0x20 && *p != 0x7f) {
                if (!aow_writer_write_u8(w, *p)) return false;
                continue;
            }
            snprintf(unicode, sizeof unicode, "\\u%04X", (unsigned)*p);
            escape = unicode;
        }
        if (!put_text(w, escape)) return false;
    }
    return put_text(w, "\"\n");
}

bool aow_editor_generate_mod_toml(const aow_mod_manifest_t *manifest, char **out)
{
    if (!out) return false;
    *out = NULL;
    if (!manifest || !manifest->id || !*manifest->id || !manifest->name ||
        !*manifest->name || manifest->layer_priority > 90) return false;

    char priority[32];
    snprintf(priority, sizeof priority, "layer_priority = %u\n", manifest->layer_priority);
    aow_writer_t w;
    aow_writer_init(&w);
    size_t size;
    if (put_text(&w, "[mod]\n") &&
        put_field(&w, "id", manifest->id) &&
        put_field(&w, "name", manifest->name) &&
        put_field(&w, "version", manifest->version ? manifest->version : "1.0.0") &&
        put_field(&w, "author", manifest->author ? manifest->author : "") &&
        put_field(&w, "description", manifest->description ? manifest->description : "") &&
        put_text(&w, priority) && aow_writer_write_u8(&w, 0))
        *out = (char *)aow_writer_detach(&w, &size);
    aow_writer_destroy(&w);
    return *out != NULL;
}

bool aow_editor_export_scenario(const aow_editor_t *ed, const char *path)
{
    return ed && ed->has_map && path && *path && aow_map_save_hsm(path, &ed->map);
}

typedef struct {
    const char *name;
    const void *data;
    size_t size;
} export_entry_t;

typedef struct {
    char *mod, *delta, *scenario;
    uint8_t *hsm;
    export_entry_t entries[4];
    uint16_t count;
} export_bundle_t;

static void free_bundle(export_bundle_t *bundle)
{
    aow_free(bundle->mod);
    aow_free(bundle->delta);
    aow_free(bundle->scenario);
    aow_free(bundle->hsm);
}

static char *scenario_path(const char *stem)
{
    static const char prefix[] = "Scenario/Custom/";
    if (strstr(stem, "..")) return NULL;
    for (const unsigned char *p = (const unsigned char *)stem; *p; ++p)
        if (*p == '/' || *p == '\\' || *p < 0x20 || *p == 0x7f) return NULL;
    size_t n = strlen(stem);
    if (n > SIZE_MAX - sizeof prefix - 4) return NULL;
    const char *suffix = n >= 4 && !strcmp(stem + n - 4, ".hsm") ? "" : ".hsm";
    char *path = aow_malloc(sizeof prefix + n + 4);
    if (path) {
        memcpy(path, prefix, sizeof prefix - 1);
        memcpy(path + sizeof prefix - 1, stem, n);
        strcpy(path + sizeof prefix - 1 + n, suffix);
    }
    return path;
}

static bool prepare_bundle(export_bundle_t *bundle, const aow_editor_t *ed,
                           const aow_mod_manifest_t *manifest, const char *stem)
{
    if (!ed || !aow_editor_generate_mod_toml(manifest, &bundle->mod) ||
        !aow_editor_generate_rules_delta_toml(ed, &bundle->delta)) return false;
    bundle->entries[0] = (export_entry_t){"mod.toml", bundle->mod, strlen(bundle->mod)};
    bundle->entries[1] = (export_entry_t){"rules_delta.toml", bundle->delta, strlen(bundle->delta)};
    bundle->entries[2] = bundle->entries[1];
    bundle->entries[2].name = "Mods/rules_delta.toml";
    bundle->count = 3;
    if (stem && *stem) {
        if (!ed->has_map) return false;
        bundle->scenario = scenario_path(stem);
        size_t size;
        if (!bundle->scenario || !aow_map_save_hsm_memory(&ed->map, &bundle->hsm, &size))
            return false;
        bundle->entries[bundle->count++] = (export_entry_t){bundle->scenario, bundle->hsm, size};
    }
    return true;
}

static bool make_subdir(const char *base, const char *name)
{
    char *path = aow_path_join(base, name);
    bool ok = path && aow_mkdir_p(path);
    aow_free(path);
    return ok;
}

bool aow_editor_export_aowmod_dir(const aow_editor_t *ed, const aow_mod_manifest_t *manifest,
                                  const char *dir_path, const char *scenario_name)
{
    export_bundle_t bundle = {0};
    bool ok = dir_path && *dir_path && prepare_bundle(&bundle, ed, manifest, scenario_name) &&
              aow_mkdir_p(dir_path) && make_subdir(dir_path, "Mods") &&
              (!bundle.scenario || make_subdir(dir_path, "Scenario/Custom"));
    for (size_t i = 0; ok && i < bundle.count; ++i) {
        const export_entry_t *entry = &bundle.entries[i];
        char *path = aow_path_join(dir_path, entry->name);
        ok = path && aow_file_write_all(path, entry->data, entry->size);
        aow_free(path);
    }
    free_bundle(&bundle);
    return ok;
}

typedef struct {
    uint32_t offset, crc, packed;
    uint16_t method;
} zip_record_t;

/* A buffer the size of the input suffices because only smaller streams are kept. */
static bool write_local(aow_writer_t *w, const export_entry_t *entry, zip_record_t *record)
{
    if (entry->size > UINT32_MAX || entry->size > UINT_MAX ||
        strlen(entry->name) > UINT16_MAX || aow_writer_size(w) > UINT32_MAX) return false;
    record->offset = (uint32_t)aow_writer_size(w);
    record->crc = aow_crc32(entry->data, entry->size);
    record->packed = (uint32_t)entry->size;
    record->method = 0;
    uint8_t *compressed = NULL;
    if (entry->size) {
        compressed = aow_malloc(entry->size);
        if (!compressed) return false;
        z_stream zs = {0};
        if (deflateInit2(&zs, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8,
                         Z_DEFAULT_STRATEGY) != Z_OK) {
            aow_free(compressed);
            return false;
        }
        zs.next_in = (Bytef *)entry->data;
        zs.avail_in = (uInt)entry->size;
        zs.next_out = compressed;
        zs.avail_out = (uInt)entry->size;
        int result = deflate(&zs, Z_FINISH);
        if (result == Z_STREAM_END && zs.total_out < entry->size) {
            record->method = 8;
            record->packed = (uint32_t)zs.total_out;
        }
        deflateEnd(&zs);
    }
    bool ok = aow_writer_write_u32(w, 0x04034b50) &&
              aow_writer_write_u16(w, 20) && aow_writer_write_u16(w, 0) &&
              aow_writer_write_u16(w, record->method) && aow_writer_write_u32(w, 0) &&
              aow_writer_write_u32(w, record->crc) && aow_writer_write_u32(w, record->packed) &&
              aow_writer_write_u32(w, (uint32_t)entry->size) &&
              aow_writer_write_u16(w, (uint16_t)strlen(entry->name)) &&
              aow_writer_write_u16(w, 0) && put_text(w, entry->name) &&
              aow_writer_write_bytes(w, record->method ? compressed : entry->data, record->packed);
    aow_free(compressed);
    return ok;
}

static bool write_central(aow_writer_t *w, const export_entry_t *entry, const zip_record_t *record)
{
    return aow_writer_write_u32(w, 0x02014b50) &&
           aow_writer_write_u16(w, 20) && aow_writer_write_u16(w, 20) &&
           aow_writer_write_u16(w, 0) && aow_writer_write_u16(w, record->method) &&
           aow_writer_write_u32(w, 0) && aow_writer_write_u32(w, record->crc) &&
           aow_writer_write_u32(w, record->packed) && aow_writer_write_u32(w, (uint32_t)entry->size) &&
           aow_writer_write_u16(w, (uint16_t)strlen(entry->name)) &&
           aow_writer_write_u32(w, 0) && aow_writer_write_u32(w, 0) &&
           aow_writer_write_u32(w, 0) && aow_writer_write_u32(w, record->offset) &&
           put_text(w, entry->name);
}

static bool build_zip(aow_writer_t *w, const export_bundle_t *bundle)
{
    zip_record_t records[4];
    for (size_t i = 0; i < bundle->count; ++i)
        if (!write_local(w, &bundle->entries[i], &records[i])) return false;
    size_t offset = aow_writer_size(w);
    if (offset > UINT32_MAX) return false;
    for (size_t i = 0; i < bundle->count; ++i)
        if (!write_central(w, &bundle->entries[i], &records[i])) return false;
    if (aow_writer_size(w) > UINT32_MAX - 22) return false;
    uint32_t size = (uint32_t)(aow_writer_size(w) - offset);
    return aow_writer_write_u32(w, 0x06054b50) && aow_writer_write_u32(w, 0) &&
           aow_writer_write_u16(w, bundle->count) && aow_writer_write_u16(w, bundle->count) &&
           aow_writer_write_u32(w, size) && aow_writer_write_u32(w, (uint32_t)offset) &&
           aow_writer_write_u16(w, 0);
}

bool aow_editor_export_aowmod_zip(const aow_editor_t *ed, const aow_mod_manifest_t *manifest,
                                  const char *zip_path, const char *scenario_name)
{
    export_bundle_t bundle = {0};
    aow_writer_t w;
    aow_writer_init(&w);
    bool ok = zip_path && *zip_path && prepare_bundle(&bundle, ed, manifest, scenario_name) &&
              build_zip(&w, &bundle) &&
              aow_file_write_all(zip_path, aow_writer_data(&w), aow_writer_size(&w));
    aow_writer_destroy(&w);
    free_bundle(&bundle);
    return ok;
}
