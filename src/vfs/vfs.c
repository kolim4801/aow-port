/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "vfs/aow_vfs.h"
#include "platform/aow_platform.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char *path, *disk;
    uint64_t size;
} file_t;

typedef struct {
    aow_vfs_layer_kind_t kind;
    char *name;
    aow_hashmap_t files;
    aow_zip_t *zip;
    aow_sha256_digest_t fingerprint;
} layer_t;

struct aow_vfs {
    layer_t layers[AOW_VFS_MAX_LAYERS];
};

bool aow_vfs_normalize_path(const char *input, char *out, size_t out_cap)
{
    if (!input || !out || !out_cap) return false;
    size_t used = 0;
    while (*input) {
        if (*input == '/' || *input == '\\') {
            ++input;
            continue;
        }
        const char *start = input;
        while (*input && *input != '/' && *input != '\\') {
            unsigned char c = (unsigned char)*input++;
            if (c < 0x20 || c == 0x7f) return false;
        }
        size_t n = (size_t)(input - start);
        if (n == 1 && start[0] == '.') continue;
        if (n == 2 && start[0] == '.' && start[1] == '.') return false;
        if (!used && n >= 2 && isalpha((unsigned char)start[0]) && start[1] == ':')
            return false;
        if (used) out[used++] = '/';
        if (n >= out_cap - used) return false;
        memmove(out + used, start, n);
        used += n;
    }
    out[used] = '\0';
    return used != 0;
}

static char *normalized_buf(const char *path, char *stack, size_t stack_cap, bool *heap_owned)
{
    if (!path) return NULL;
    size_t len = strlen(path);
    bool heap = len >= stack_cap;
    size_t cap = heap ? len + 1 : stack_cap;
    char *copy = heap ? aow_malloc(cap) : stack;
    if (!aow_vfs_normalize_path(path, copy, cap)) {
        if (heap) aow_free(copy);
        return NULL;
    }
    *heap_owned = heap;
    return copy;
}

static unsigned char lower_ascii(unsigned char c)
{
    return c >= 'A' && c <= 'Z' ? (unsigned char)(c + 'a' - 'A') : c;
}

static bool matches_prefix(const char *path, const char *prefix)
{
    if (!prefix) return true;
    while (*prefix) {
        if (lower_ascii(*path++) != lower_ascii(*prefix++)) return false;
    }
    return !*path || *path == '/';
}

static void free_file(void *value)
{
    file_t *file = value;
    aow_free(file->path);
    aow_free(file->disk);
    aow_free(file);
}

static void clear_layer(layer_t *layer)
{
    aow_hashmap_destroy(&layer->files);
    aow_zip_close(layer->zip);
    aow_free(layer->name);
    *layer = (layer_t){0};
}

aow_vfs_t *aow_vfs_create(void)
{
    return aow_calloc(1, sizeof(aow_vfs_t));
}

void aow_vfs_destroy(aow_vfs_t *vfs)
{
    if (!vfs) return;
    for (unsigned i = 0; i < AOW_VFS_MAX_LAYERS; ++i)
        clear_layer(&vfs->layers[i]);
    aow_free(vfs);
}

aow_vfs_layer_kind_t aow_vfs_layer_kind(const aow_vfs_t *vfs, unsigned layer_index)
{
    return vfs && layer_index < AOW_VFS_MAX_LAYERS ?
           vfs->layers[layer_index].kind : AOW_VFS_LAYER_NONE;
}

bool aow_vfs_layer_active(const aow_vfs_t *vfs, unsigned layer_index)
{
    return aow_vfs_layer_kind(vfs, layer_index) != AOW_VFS_LAYER_NONE;
}

const char *aow_vfs_layer_name(const aow_vfs_t *vfs, unsigned layer_index)
{
    return aow_vfs_layer_active(vfs, layer_index) ? vfs->layers[layer_index].name : NULL;
}

bool aow_vfs_unmount(aow_vfs_t *vfs, unsigned layer_index)
{
    if (!aow_vfs_layer_active(vfs, layer_index)) return false;
    clear_layer(&vfs->layers[layer_index]);
    return true;
}

static bool add_file(layer_t *layer, const char *path, const char *disk, uint64_t size)
{
    file_t *file = aow_malloc(sizeof *file);
    if (!file) return false;
    bool heap_norm = false;
    file->path = normalized_buf(path, NULL, 0, &heap_norm);
    file->disk = disk ? aow_strdup(disk) : NULL;
    file->size = size;
    if (!file->path || (disk && !file->disk) ||
        aow_hashmap_contains(&layer->files, file->path) ||
        !aow_hashmap_set(&layer->files, file->path, file)) {
        free_file(file);
        return false;
    }
    return true;
}

static bool index_dir(layer_t *layer, const char *dir, const char *prefix)
{
    aow_dir_list_t list;
    if (!aow_dir_list(dir, &list)) return false;
    bool ok = true;
    for (size_t i = 0; ok && i < list.count; ++i) {
        const aow_dir_entry_t *item = &list.items[i];
        char *disk = aow_path_join(dir, item->name);
        char *path = aow_path_join(prefix, item->name);
        ok = disk && path;
        if (ok && item->is_dir) {
            ok = index_dir(layer, disk, path);
        } else if (ok) {
            aow_file_info_t info;
            ok = aow_file_stat(disk, &info);
            if (ok && info.is_file) ok = add_file(layer, path, disk, info.size);
        }
        aow_free(path);
        aow_free(disk);
    }
    aow_dir_list_free(&list);
    return ok;
}

static bool index_zip(layer_t *layer)
{
    for (size_t i = 0; i < aow_zip_entry_count(layer->zip); ++i) {
        const char *path = aow_zip_entry_name(layer->zip, i);
        uint64_t size;
        if (!aow_zip_entry_size(layer->zip, path, &size) ||
            !add_file(layer, path, NULL, size)) return false;
    }
    return true;
}

static void hash_u64(aow_sha256_ctx_t *ctx, uint64_t value)
{
    uint8_t bytes[8];
    for (unsigned i = 0; i < 8; ++i) bytes[i] = (uint8_t)(value >> (8 * i));
    aow_sha256_update(ctx, bytes, sizeof bytes);
}

static int compare_paths(const void *a, const void *b)
{
    const aow_vfs_stat_t *left = a, *right = b;
    return strcmp(left->path, right->path);
}

void aow_vfs_list_free(aow_vfs_list_t *list)
{
    if (!list) return;
    for (size_t i = 0; i < list->count; ++i) aow_free(list->items[i].path);
    aow_free(list->items);
    *list = (aow_vfs_list_t){0};
}

static bool fingerprint_dir(layer_t *layer)
{
    size_t count = aow_hashmap_count(&layer->files);
    aow_vfs_list_t list = {0};
    list.items = aow_calloc(count, sizeof *list.items);
    if (count && !list.items) return false;
    aow_hashmap_iter_t iter = aow_hashmap_iter_init();
    void *value;
    while (aow_hashmap_iter_next(&layer->files, &iter, NULL, &value)) {
        const file_t *file = value;
        char *path = aow_strdup(file->path);
        if (!path) {
            aow_vfs_list_free(&list);
            return false;
        }
        for (unsigned char *p = (unsigned char *)path; *p; ++p) *p = lower_ascii(*p);
        list.items[list.count++] = (aow_vfs_stat_t){path, file->size, 0};
    }
    if (count > 1) qsort(list.items, count, sizeof *list.items, compare_paths);
    aow_sha256_ctx_t ctx;
    aow_sha256_init(&ctx);
    hash_u64(&ctx, count);
    for (size_t i = 0; i < count; ++i) {
        const char *path = list.items[i].path;
        aow_sha256_update(&ctx, path, strlen(path) + 1);
        hash_u64(&ctx, list.items[i].size);
        const file_t *file = aow_hashmap_get(&layer->files, path);
        aow_sha256_digest_t digest;
        if (!file || !aow_sha256_file(file->disk, &digest)) {
            aow_vfs_list_free(&list);
            return false;
        }
        aow_sha256_update(&ctx, digest.bytes, sizeof digest.bytes);
    }
    aow_vfs_list_free(&list);
    aow_sha256_final(&ctx, &layer->fingerprint);
    return true;
}

/* Take ownership of zip even on failure. Freeze mod identity at mount time. */
static bool mount_layer(aow_vfs_t *vfs, unsigned index, const char *name,
                        const char *dir, aow_zip_t *zip)
{
    layer_t next = {.zip = zip, .kind = zip ? AOW_VFS_LAYER_ZIP : AOW_VFS_LAYER_DIR};
    aow_hashmap_init(&next.files, free_file);
    bool heap_norm = false;
    next.name = normalized_buf(name, NULL, 0, &heap_norm);
    if (!next.name || !(zip ? index_zip(&next) : index_dir(&next, dir, "")) ||
        (index && !(zip ? aow_zip_archive_sha256(zip, &next.fingerprint)
                       : fingerprint_dir(&next)))) {
        clear_layer(&next);
        return false;
    }
    clear_layer(&vfs->layers[index]);
    vfs->layers[index] = next;
    return true;
}

bool aow_vfs_mount_dir(aow_vfs_t *vfs, unsigned layer_index, const char *name,
                       const char *dir_path)
{
    return vfs && layer_index < AOW_VFS_MAX_LAYERS && dir_path &&
           mount_layer(vfs, layer_index, name, dir_path, NULL);
}

bool aow_vfs_mount_zip(aow_vfs_t *vfs, unsigned layer_index, const char *name,
                       const char *zip_path)
{
    if (!vfs || layer_index >= AOW_VFS_MAX_LAYERS) return false;
    aow_zip_t *zip = aow_zip_open_file(zip_path);
    return zip && mount_layer(vfs, layer_index, name, NULL, zip);
}

bool aow_vfs_mount_zip_memory(aow_vfs_t *vfs, unsigned layer_index, const char *name,
                              const uint8_t *data, size_t size)
{
    if (!vfs || layer_index >= AOW_VFS_MAX_LAYERS) return false;
    aow_zip_t *zip = aow_zip_open_memory(data, size);
    return zip && mount_layer(vfs, layer_index, name, NULL, zip);
}

bool aow_vfs_mount_auto(aow_vfs_t *vfs, unsigned layer_index, const char *name,
                        const char *path)
{
    aow_file_info_t info;
    if (!aow_file_stat(path, &info)) return false;
    if (info.is_dir) return aow_vfs_mount_dir(vfs, layer_index, name, path);
    return info.is_file && aow_vfs_mount_zip(vfs, layer_index, name, path);
}

unsigned aow_vfs_mount_mods_dir(aow_vfs_t *vfs, const char *mods_dir,
                                const char *const *enabled_names, size_t enabled_count)
{
    if (!vfs) return 0;
    for (unsigned i = 1; i < AOW_VFS_MAX_LAYERS; ++i) aow_vfs_unmount(vfs, i);
    if (!mods_dir || !*mods_dir) return 0;
    aow_dir_list_t list = {0};
    if (!enabled_names && !aow_dir_list(mods_dir, &list)) return 0;
    size_t count = enabled_names ? enabled_count : list.count;
    unsigned mounted = 0;
    for (size_t i = 0; i < count && mounted + 1 < AOW_VFS_MAX_LAYERS; ++i) {
        const char *name = enabled_names ? enabled_names[i] : list.items[i].name;
        if (!name || !*name || !strcmp(name, ".") || strpbrk(name, "/\\")) continue;
        if (enabled_names && strstr(name, "..")) continue;
        if (!enabled_names && !list.items[i].is_dir) {
            const char *ext = strrchr(name, '.');
            if (!ext || (!matches_prefix(ext, ".zip") && !matches_prefix(ext, ".aowmod")))
                continue;
        }
        char *path = aow_path_join(mods_dir, name);
        if (path && aow_vfs_mount_auto(vfs, mounted + 1, name, path)) ++mounted;
        aow_free(path);
    }
    aow_dir_list_free(&list);
    return mounted;
}

static const file_t *lookup(const aow_vfs_t *vfs, const char *path, unsigned *index)
{
    if (!vfs) return NULL;
    char norm_buf[256];
    bool heap_norm = false;
    char *key = normalized_buf(path, norm_buf, sizeof norm_buf, &heap_norm);
    if (!key) return NULL;
    const file_t *file = NULL;
    for (unsigned i = AOW_VFS_MAX_LAYERS; i-- > 0;) {
        file = aow_hashmap_get(&vfs->layers[i].files, key);
        if (file) {
            *index = i;
            break;
        }
    }
    if (heap_norm) aow_free(key);
    return file;
}

bool aow_vfs_exists(const aow_vfs_t *vfs, const char *virtual_path)
{
    unsigned index;
    return lookup(vfs, virtual_path, &index) != NULL;
}

bool aow_vfs_stat(const aow_vfs_t *vfs, const char *virtual_path, aow_vfs_stat_t *out)
{
    if (!out) return false;
    unsigned index;
    const file_t *file = lookup(vfs, virtual_path, &index);
    if (!file) return false;
    *out = (aow_vfs_stat_t){aow_strdup(file->path), file->size, index};
    return out->path != NULL;
}

bool aow_vfs_read_file(const aow_vfs_t *vfs, const char *virtual_path, size_t max_bytes,
                       uint8_t **out_data, size_t *out_size, unsigned *out_layer)
{
    if (!out_data || !out_size) return false;
    *out_data = NULL;
    *out_size = 0;
    unsigned index;
    const file_t *file = lookup(vfs, virtual_path, &index);
    if (!file) return false;
    bool ok = file->disk ? aow_file_read_all(file->disk, max_bytes, out_data, out_size) :
              aow_zip_read_entry(vfs->layers[index].zip, file->path, max_bytes, out_data, out_size);
    if (ok && out_layer) *out_layer = index;
    return ok;
}

bool aow_vfs_list(const aow_vfs_t *vfs, const char *prefix, aow_vfs_list_t *out)
{
    if (!out) return false;
    *out = (aow_vfs_list_t){0};
    if (!vfs) return false;
    char *filter = NULL;
    char norm_buf[256];
    bool heap_norm = false;
    if (prefix && *prefix &&
        !(filter = normalized_buf(prefix, norm_buf, sizeof norm_buf, &heap_norm))) return false;
    aow_hashmap_t seen;
    aow_hashmap_init(&seen, NULL);
    size_t capacity = 0;
    bool ok = false;
    for (unsigned i = AOW_VFS_MAX_LAYERS; i-- > 0;) {
        aow_hashmap_iter_t iter = aow_hashmap_iter_init();
        void *value;
        while (aow_hashmap_iter_next(&vfs->layers[i].files, &iter, NULL, &value)) {
            const file_t *file = value;
            if (!matches_prefix(file->path, filter) || aow_hashmap_contains(&seen, file->path))
                continue;
            if (!aow_hashmap_set(&seen, file->path, value)) goto done;
            if (out->count == capacity) {
                if (capacity > SIZE_MAX / sizeof *out->items / 2) goto done;
                capacity = capacity ? capacity * 2 : 32;
                aow_vfs_stat_t *items = aow_realloc(out->items, capacity * sizeof *items);
                if (!items) goto done;
                out->items = items;
            }
            char *path = aow_strdup(file->path);
            if (!path) goto done;
            out->items[out->count++] = (aow_vfs_stat_t){path, file->size, i};
        }
    }
    if (out->count > 1) qsort(out->items, out->count, sizeof *out->items, compare_paths);
    ok = true;
done:
    aow_hashmap_destroy(&seen);
    if (heap_norm) aow_free(filter);
    if (!ok) aow_vfs_list_free(out);
    return ok;
}

size_t aow_vfs_active_mod_count(const aow_vfs_t *vfs)
{
    size_t count = 0;
    for (unsigned i = 1; i < AOW_VFS_MAX_LAYERS; ++i)
        if (aow_vfs_layer_active(vfs, i)) ++count;
    return count;
}

void aow_vfs_mod_stack_hash(const aow_vfs_t *vfs, aow_sha256_digest_t *out_digest,
                            char out_hash16[AOW_VFS_MOD_HASH16_SIZE])
{
    aow_sha256_ctx_t ctx;
    aow_sha256_digest_t digest;
    aow_sha256_init(&ctx);
    for (unsigned i = 1; i < AOW_VFS_MAX_LAYERS; ++i) {
        if (!aow_vfs_layer_active(vfs, i)) continue;
        const layer_t *layer = &vfs->layers[i];
        hash_u64(&ctx, i);
        aow_sha256_update(&ctx, layer->name, strlen(layer->name) + 1);
        hash_u64(&ctx, layer->kind);
        aow_sha256_update(&ctx, layer->fingerprint.bytes, AOW_SHA256_SIZE);
    }
    aow_sha256_final(&ctx, &digest);
    if (out_digest) *out_digest = digest;
    if (out_hash16) {
        char hex[AOW_SHA256_HEX_SIZE];
        aow_sha256_to_hex(&digest, hex);
        memcpy(out_hash16, hex, 16);
        out_hash16[16] = '\0';
    }
}

char *aow_vfs_mod_save_relpath(const aow_vfs_t *vfs)
{
    if (!aow_vfs_active_mod_count(vfs)) return aow_strdup("saves/base/");
    char path[sizeof "saves/mods/" + AOW_VFS_MOD_HASH16_SIZE] = "saves/mods/";
    aow_vfs_mod_stack_hash(vfs, NULL, path + strlen(path));
    strcat(path, "/");
    return aow_strdup(path);
}

char *aow_vfs_mod_save_dir(const aow_vfs_t *vfs, const char *user_dir)
{
    char *rel = aow_vfs_mod_save_relpath(vfs);
    char *path = rel ? aow_path_join(user_dir, rel) : NULL;
    aow_free(rel);
    return path;
}
