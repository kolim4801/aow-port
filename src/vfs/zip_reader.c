/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifdef _WIN32
#define zip_seek _fseeki64
#define zip_tell _ftelli64
#else
#define _POSIX_C_SOURCE 200809L
#define _FILE_OFFSET_BITS 64
#define zip_seek fseeko
#define zip_tell ftello
#endif

#include "vfs/aow_vfs.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <zlib.h>

typedef struct {
    char *name;
    uint32_t offset, compressed, size, crc;
    uint16_t flags, method;
} zip_entry_t;

struct aow_zip {
    FILE *file;
    uint8_t *memory;
    uint64_t size, cd_offset;
    zip_entry_t *entries;
    size_t count;
    aow_hashmap_t index;
};

static uint16_t le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8));
}

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)le16(p) | ((uint32_t)le16(p + 2) << 16);
}

static bool read_at(const aow_zip_t *zip, uint64_t offset, void *buffer, size_t size)
{
    if (offset > zip->size || size > zip->size - offset) return false;
    if (zip->file) {
        if (zip_seek(zip->file, (int64_t)offset, SEEK_SET) != 0) return false;
        return size == 0 || fread(buffer, 1, size, zip->file) == size;
    }
    if (size) memcpy(buffer, zip->memory + (size_t)offset, size);
    return true;
}

static bool parse_zip(aow_zip_t *zip)
{
    size_t tail_size = zip->size < 65557 ? (size_t)zip->size : 65557;
    uint8_t *tail = NULL, *dir = NULL;
    size_t eocd, pos, i, count;
    uint32_t dir_size, dir_offset;
    bool ok = false;
    if (tail_size < 22 || !(tail = aow_malloc(tail_size))) goto done;
    if (!read_at(zip, zip->size - tail_size, tail, tail_size)) goto done;
    eocd = tail_size - 22;
    for (;;) {
        if (le32(tail + eocd) == 0x06054b50U &&
            (size_t)le16(tail + eocd + 20) == tail_size - eocd - 22) {
            count = le16(tail + eocd + 10);
            dir_size = le32(tail + eocd + 12);
            dir_offset = le32(tail + eocd + 16);
            /* ZIP64 and split archives are not supported. */
            if (!le16(tail + eocd + 4) && !le16(tail + eocd + 6) &&
                le16(tail + eocd + 8) == count && count != 0xffff &&
                dir_offset != UINT32_MAX && dir_size <= 64U * 1024U * 1024U &&
                dir_size >= (uint64_t)count * 46 &&
                (uint64_t)dir_offset + dir_size <= zip->size - tail_size + eocd) break;
        }
        if (eocd == 0) goto done;
        --eocd;
    }
    zip->cd_offset = dir_offset;
    dir = aow_malloc(dir_size);
    if (!dir || !read_at(zip, dir_offset, dir, dir_size)) goto done;
    zip->entries = aow_calloc(count, sizeof *zip->entries);
    if (!zip->entries && count) goto done;
    pos = 0;
    for (i = 0; i < count; ++i) {
        size_t name_len, extra_len, comment_len, record_len;
        zip_entry_t *entry;
        char *raw, *name;
        if (pos > dir_size || dir_size - pos < 46 || le32(dir + pos) != 0x02014b50U) goto done;
        name_len = le16(dir + pos + 28);
        extra_len = le16(dir + pos + 30);
        comment_len = le16(dir + pos + 32);
        record_len = 46 + name_len + extra_len + comment_len;
        if (record_len > dir_size - pos || !name_len || le16(dir + pos + 34) ||
            le32(dir + pos + 20) == UINT32_MAX || le32(dir + pos + 24) == UINT32_MAX ||
            le32(dir + pos + 42) == UINT32_MAX || memchr(dir + pos + 46, 0, name_len)) goto done;
        if (dir[pos + 46 + name_len - 1] == '/' || dir[pos + 46 + name_len - 1] == '\\') {
            pos += record_len;
            continue;
        }
        raw = aow_strndup((const char *)dir + pos + 46, name_len);
        name = aow_malloc(name_len + 1);
        if (!raw || !name) { aow_free(raw); aow_free(name); goto done; }
        /* Absolute paths must not be made relative by the normalizer. */
        if (raw[0] == '/' || raw[0] == '\\' || !aow_vfs_normalize_path(raw, name, name_len + 1) ||
            aow_hashmap_contains(&zip->index, name)) {
            aow_free(raw); aow_free(name); goto done;
        }
        aow_free(raw);
        entry = &zip->entries[zip->count];
        entry->name = name;
        entry->flags = le16(dir + pos + 8);
        entry->method = le16(dir + pos + 10);
        entry->crc = le32(dir + pos + 16);
        entry->compressed = le32(dir + pos + 20);
        entry->size = le32(dir + pos + 24);
        entry->offset = le32(dir + pos + 42);
        ++zip->count;
        if (!aow_hashmap_set(&zip->index, name, entry)) goto done;
        pos += record_len;
    }
    if (pos != dir_size) goto done;
    ok = true;
done:
    aow_free(tail);
    aow_free(dir);
    return ok;
}

static aow_zip_t *new_zip(void)
{
    aow_zip_t *zip = aow_calloc(1, sizeof *zip);
    if (zip) aow_hashmap_init(&zip->index, NULL);
    return zip;
}

aow_zip_t *aow_zip_open_file(const char *path)
{
    aow_zip_t *zip;
    int64_t size;
    if (!path || !(zip = new_zip())) return NULL;
    zip->file = fopen(path, "rb");
    if (!zip->file || zip_seek(zip->file, 0, SEEK_END) != 0 ||
        (size = zip_tell(zip->file)) < 0) { aow_zip_close(zip); return NULL; }
    zip->size = (uint64_t)size;
    if (!parse_zip(zip)) { aow_zip_close(zip); return NULL; }
    return zip;
}

aow_zip_t *aow_zip_open_memory(const uint8_t *data, size_t size)
{
    aow_zip_t *zip;
    if ((!data && size) || !(zip = new_zip())) return NULL;
    zip->memory = aow_malloc(size);
    if (!zip->memory) { aow_zip_close(zip); return NULL; }
    if (size) memcpy(zip->memory, data, size);
    zip->size = size;
    if (!parse_zip(zip)) { aow_zip_close(zip); return NULL; }
    return zip;
}

void aow_zip_close(aow_zip_t *zip)
{
    size_t i;
    if (!zip) return;
    if (zip->file) fclose(zip->file);
    for (i = 0; i < zip->count; ++i) aow_free(zip->entries[i].name);
    aow_hashmap_destroy(&zip->index);
    aow_free(zip->entries);
    aow_free(zip->memory);
    aow_free(zip);
}

size_t aow_zip_entry_count(const aow_zip_t *zip) { return zip ? zip->count : 0; }
const char *aow_zip_entry_name(const aow_zip_t *zip, size_t index)
{
    return zip && index < zip->count ? zip->entries[index].name : NULL;
}

static const zip_entry_t *find_entry(const aow_zip_t *zip, const char *path)
{
    size_t len;
    char *normalized;
    const zip_entry_t *entry;
    if (!zip || !path) return NULL;
    len = strlen(path);
    if (len == SIZE_MAX || !(normalized = aow_malloc(len + 1))) return NULL;
    entry = aow_vfs_normalize_path(path, normalized, len + 1) ?
        aow_hashmap_get(&zip->index, normalized) : NULL;
    aow_free(normalized);
    return entry;
}

bool aow_zip_entry_size(const aow_zip_t *zip, const char *path, uint64_t *out_size)
{
    const zip_entry_t *entry = find_entry(zip, path);
    if (!entry || !out_size) return false;
    *out_size = entry->size;
    return true;
}

bool aow_zip_contains(const aow_zip_t *zip, const char *path)
{
    return find_entry(zip, path) != NULL;
}

bool aow_zip_read_entry(const aow_zip_t *zip, const char *path, size_t max_bytes,
                        uint8_t **out_data, size_t *out_size)
{
    const zip_entry_t *entry = find_entry(zip, path);
    uint8_t header[30], input[16384], *data = NULL;
    uint64_t offset, remaining;
    bool ok = false;
    if (!out_data || !out_size) return false;
    *out_data = NULL; *out_size = 0;
    if (!entry || (entry->flags & 1) || (entry->method != 0 && entry->method != 8)) return false;
    if (!max_bytes) max_bytes = 256U * 1024U * 1024U;
    if (entry->size > max_bytes || (uint64_t)entry->size + 1 > SIZE_MAX ||
        (uint64_t)entry->offset + sizeof header > zip->cd_offset ||
        !read_at(zip, entry->offset, header, sizeof header) || le32(header) != 0x04034b50U ||
        le16(header + 6) != entry->flags || le16(header + 8) != entry->method) return false;
    if (!(entry->flags & 0x0008U) &&
        (le32(header + 14) != entry->crc || le32(header + 18) != entry->compressed ||
         le32(header + 22) != entry->size)) return false;
    offset = (uint64_t)entry->offset + 30 + le16(header + 26) + le16(header + 28);
    if (offset > zip->cd_offset || entry->compressed > zip->cd_offset - offset) return false;
    data = aow_malloc((size_t)entry->size + 1);
    if (!data) return false;
    if (entry->method == 0) {
        ok = entry->compressed == entry->size && read_at(zip, offset, data, entry->size);
    } else {
        z_stream zs;
        int result = Z_OK;
        memset(&zs, 0, sizeof zs);
        remaining = entry->compressed;
        if (inflateInit2(&zs, -MAX_WBITS) == Z_OK) {
            zs.next_out = data;
            zs.avail_out = entry->size + 1U;
            while (result == Z_OK) {
                if (!zs.avail_in && remaining) {
                    size_t chunk = remaining < sizeof input ? (size_t)remaining : sizeof input;
                    if (!read_at(zip, offset, input, chunk)) break;
                    offset += chunk; remaining -= chunk;
                    zs.next_in = input; zs.avail_in = (uInt)chunk;
                }
                result = inflate(&zs, Z_NO_FLUSH);
            }
            ok = result == Z_STREAM_END && zs.total_out == entry->size &&
                 remaining == 0 && zs.avail_in == 0;
            inflateEnd(&zs);
        }
    }
    if (ok && aow_crc32(data, entry->size) == entry->crc) {
        data[entry->size] = 0;
        *out_data = data; *out_size = entry->size;
        return true;
    }
    aow_free(data);
    return false;
}

bool aow_zip_archive_sha256(const aow_zip_t *zip, aow_sha256_digest_t *out_digest)
{
    if (!zip || !out_digest) return false;
    if (zip->file) {
        uint8_t buf[16384];
        aow_sha256_ctx_t ctx;
        if (zip_seek(zip->file, 0, SEEK_SET) != 0) return false;
        aow_sha256_init(&ctx);
        size_t n;
        while ((n = fread(buf, 1, sizeof buf, zip->file)) != 0)
            aow_sha256_update(&ctx, buf, n);
        if (ferror(zip->file)) return false;
        aow_sha256_final(&ctx, out_digest);
        return true;
    }
    aow_sha256_bytes(zip->memory, (size_t)zip->size, out_digest);
    return true;
}
