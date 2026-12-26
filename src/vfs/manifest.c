/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "vfs/aow_vfs.h"
#include "platform/aow_platform.h"

#include <string.h>

void aow_manifest_free(aow_manifest_t *manifest)
{
    if (!manifest) return;
    aow_free(manifest->header_line);
    aow_free(manifest->installer_name);
    for (size_t i = 0; i < manifest->extra_count; ++i) {
        aow_free(manifest->extras[i].key);
        aow_free(manifest->extras[i].name);
    }
    for (size_t i = 0; i < manifest->entry_count; ++i)
        aow_free(manifest->entries[i].path);
    aow_free(manifest->extras);
    aow_free(manifest->entries);
    *manifest = (aow_manifest_t){0};
}

static char *skip_space(char *s)
{
    return s + strspn(s, " \t");
}

static bool parse_installer(char *value, aow_manifest_t *m)
{
    /* The installer name itself can contain parentheses. */
    char *open = strrchr(value, '(');
    if (!open || open == value || open[-1] != ' ' || m->installer_name) return false;
    open[-1] = '\0';
    char *p = open + 1;
    if (!*value || *p < '0' || *p > '9') return false;
    uint64_t size = 0;
    while (*p >= '0' && *p <= '9') {
        unsigned digit = (unsigned)(*p++ - '0');
        if (size > (UINT64_MAX - digit) / 10) return false;
        size = size * 10 + digit;
    }
    if (strcmp(p, " bytes)") != 0) return false;
    m->installer_size = size;
    m->installer_name = aow_strdup(value);
    return m->installer_name != NULL;
}

static char *parse_checksum(char *line, aow_sha256_digest_t *digest)
{
    if (strlen(line) < 67 || line[64] != ' ' ||
        (line[65] != ' ' && line[65] != '*')) return NULL;
    line[64] = '\0';
    return aow_sha256_from_hex(line, digest) ? line + 66 : NULL;
}

static bool parse_comment(char *s, aow_manifest_t *m)
{
    s = skip_space(s);
    size_t len = strlen(s);
    while (len && (s[len - 1] == ' ' || s[len - 1] == '\t')) s[--len] = '\0';
    if (!m->header_line && strncmp(s, "aow-port:", 9) == 0) {
        m->header_line = aow_strdup(s);
        return m->header_line != NULL;
    }
    char *colon = strchr(s, ':');
    if (!colon) return true;
    *colon = '\0';
    char *value = skip_space(colon + 1);
    if (strcmp(s, "Installer") == 0) return parse_installer(value, m);
    if (strcmp(s, "Installer-SHA256") == 0) {
        m->has_installer_sha256 = aow_sha256_from_hex(value, &m->installer_sha256);
        return m->has_installer_sha256;
    }
    size_t n = (size_t)(colon - s);
    if (n <= 14 || strncmp(s, "Extras-", 7) || strcmp(colon - 7, "-SHA256"))
        return true;

    aow_sha256_digest_t digest;
    char *name = parse_checksum(value, &digest);
    if (!name || m->extra_count >= SIZE_MAX / sizeof *m->extras) return false;
    aow_manifest_extra_t *extras = aow_realloc(m->extras,
                                               (m->extra_count + 1) * sizeof *extras);
    if (!extras) return false;
    m->extras = extras;
    aow_manifest_extra_t *extra = &extras[m->extra_count++];
    extra->key = aow_strdup(s);
    extra->name = aow_strdup(name);
    extra->sha256 = digest;
    return extra->key && extra->name;
}

static bool parse_entry(char *line, aow_manifest_t *m, size_t *capacity)
{
    aow_sha256_digest_t digest;
    char *path = parse_checksum(line, &digest);
    if (!path) return false;
    if (m->entry_count == *capacity) {
        if (*capacity > SIZE_MAX / sizeof *m->entries / 2) return false;
        size_t next = *capacity ? *capacity * 2 : 32;
        aow_manifest_entry_t *entries = aow_realloc(m->entries, next * sizeof *entries);
        if (!entries) return false;
        m->entries = entries;
        *capacity = next;
    }
    size_t cap = strlen(path) + 1;
    char *normalized = aow_malloc(cap);
    if (!normalized || !aow_vfs_normalize_path(path, normalized, cap)) {
        aow_free(normalized);
        return false;
    }
    m->entries[m->entry_count++] = (aow_manifest_entry_t){normalized, digest};
    return true;
}

bool aow_manifest_parse(const char *text, aow_manifest_t *out)
{
    if (!out) return false;
    *out = (aow_manifest_t){0};
    if (!text) return false;
    size_t capacity = 0;
    while (*text) {
        size_t len = strcspn(text, "\n");
        char *line = aow_strndup(text, len);
        if (!line) goto fail;
        text += len;
        if (*text) ++text;
        if (len && line[len - 1] == '\r') line[len - 1] = '\0';
        char *start = skip_space(line);
        bool ok = *start == '#' ? parse_comment(start + 1, out) :
                  !*start || parse_entry(line, out, &capacity);
        aow_free(line);
        if (!ok) goto fail;
    }
    return true;
fail:
    aow_manifest_free(out);
    return false;
}

bool aow_manifest_load(const char *path, aow_manifest_t *out)
{
    uint8_t *data;
    size_t size;
    if (!out) return false;
    *out = (aow_manifest_t){0};
    if (!path || !aow_file_read_all(path, 0, &data, &size)) return false;
    bool ok = !memchr(data, 0, size) && aow_manifest_parse((const char *)data, out);
    aow_free(data);
    return ok;
}

static bool index_dir(aow_hashmap_t *index, const char *dir, const char *prefix)
{
    aow_dir_list_t list;
    if (!aow_dir_list(dir, &list)) return false;
    bool ok = true;
    for (size_t i = 0; i < list.count && ok; ++i) {
        const aow_dir_entry_t *item = &list.items[i];
        char *disk = aow_path_join(dir, item->name);
        char *rel = aow_path_join(prefix, item->name);
        if (!disk || !rel) {
            ok = false;
        } else if (item->is_dir) {
            ok = index_dir(index, disk, rel);
        } else if (aow_path_is_file(disk)) {
            size_t cap = strlen(rel) + 1;
            char *key = aow_malloc(cap);
            if (!key) ok = false;
            else if (aow_vfs_normalize_path(rel, key, cap)) {
                ok = aow_hashmap_set(index, key, disk);
                if (ok) disk = NULL; /* The index owns the disk path. */
            }
            aow_free(key);
        }
        aow_free(rel);
        aow_free(disk);
    }
    aow_dir_list_free(&list);
    return ok;
}

typedef struct {
    const char *root;
    aow_hashmap_t index;
    bool attempted, complete;
} dir_source_t;

static aow_verify_status_t hash_disk(dir_source_t *src, const char *path,
                                     aow_sha256_digest_t *digest)
{
    char *direct = aow_path_join(src->root, path);
    if (!direct) return AOW_VERIFY_IO_ERROR;
    aow_file_info_t info;
    if (aow_file_stat(direct, &info) && info.is_file) {
        bool ok = aow_sha256_file(direct, digest);
        aow_free(direct);
        return ok ? AOW_VERIFY_OK : AOW_VERIFY_IO_ERROR;
    }
    aow_free(direct);
    if (!src->attempted) {
        src->attempted = true;
        src->complete = index_dir(&src->index, src->root, "");
    }
    const char *disk = aow_hashmap_get(&src->index, path);
    if (!disk) return src->complete ? AOW_VERIFY_MISSING : AOW_VERIFY_IO_ERROR;
    return aow_sha256_file(disk, digest) ? AOW_VERIFY_OK : AOW_VERIFY_IO_ERROR;
}

static aow_verify_status_t hash_virtual(const aow_vfs_t *vfs, const char *path,
                                        aow_sha256_digest_t *digest)
{
    uint8_t *data;
    size_t size;
    if (!aow_vfs_exists(vfs, path)) return AOW_VERIFY_MISSING;
    if (!aow_vfs_read_file(vfs, path, SIZE_MAX, &data, &size, NULL)) return AOW_VERIFY_IO_ERROR;
    aow_sha256_bytes(data, size, digest);
    aow_free(data);
    return AOW_VERIFY_OK;
}

static bool verify(const aow_manifest_t *manifest, dir_source_t *dir, const aow_vfs_t *vfs,
                   aow_manifest_verify_cb cb, void *userdata, aow_manifest_report_t *report)
{
    aow_manifest_report_t result = {0};
    if (report) *report = result;
    if (!manifest || (!dir && !vfs) || (dir && (!dir->root || !*dir->root))) return false;
    for (size_t i = 0; i < manifest->entry_count; ++i) {
        const aow_manifest_entry_t *entry = &manifest->entries[i];
        aow_sha256_digest_t digest;
        aow_verify_status_t status = dir ? hash_disk(dir, entry->path, &digest) :
                                           hash_virtual(vfs, entry->path, &digest);
        if (status == AOW_VERIFY_OK && !aow_sha256_equal(&digest, &entry->sha256))
            status = AOW_VERIFY_MISMATCH;
        ++result.total;
        switch (status) {
        case AOW_VERIFY_OK: ++result.matched; break;
        case AOW_VERIFY_MISSING: ++result.missing; break;
        case AOW_VERIFY_MISMATCH: ++result.mismatched; break;
        case AOW_VERIFY_IO_ERROR: ++result.io_errors; break;
        }
        if (cb) cb(entry->path, status, userdata);
    }
    if (report) *report = result;
    return result.total == result.matched;
}

bool aow_manifest_verify_dir(const aow_manifest_t *manifest, const char *root_dir,
                             aow_manifest_verify_cb cb, void *userdata,
                             aow_manifest_report_t *report)
{
    dir_source_t dir = {.root = root_dir};
    aow_hashmap_init(&dir.index, aow_free);
    bool ok = verify(manifest, &dir, NULL, cb, userdata, report);
    aow_hashmap_destroy(&dir.index);
    return ok;
}

bool aow_manifest_verify_vfs(const aow_manifest_t *manifest, const struct aow_vfs *vfs,
                             aow_manifest_verify_cb cb, void *userdata,
                             aow_manifest_report_t *report)
{
    return verify(manifest, NULL, vfs, cb, userdata, report);
}
