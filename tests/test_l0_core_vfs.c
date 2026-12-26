/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "core/aow_core.h"
#include "platform/aow_platform.h"
#include "vfs/aow_vfs.h"

#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#endif
#include <errno.h>
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#ifndef AOW_SOURCE_DIR
#define AOW_SOURCE_DIR "."
#endif

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s:%d: %s failed\n", __func__, __LINE__, #expr); \
    goto cleanup; \
} } while (0)

static char root[96];

static bool test_sha256(void)
{
    static const char *const messages[] = {
        "", "abc", "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"
    };
    static const char *const hashes[] = {
        "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1",
        "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"
    };
    bool ok = false;
    char hex[65], block[1000], path[128];
    aow_sha256_digest_t digest, expected;
    aow_sha256_ctx_t ctx;
    memset(block, 'a', sizeof block);
    aow_sha256_init(&ctx);
    for (unsigned i = 0; i < 1000; ++i) aow_sha256_update(&ctx, block, sizeof block);
    for (unsigned i = 0; i < 4; ++i) {
        if (i == 3) aow_sha256_final(&ctx, &digest);
        else aow_sha256_bytes(messages[i], strlen(messages[i]), &digest);
        aow_sha256_to_hex(&digest, hex);
        CHECK(!strcmp(hex, hashes[i]));
        CHECK(aow_sha256_from_hex(hex, &expected) && aow_sha256_equal(&digest, &expected));
    }
    snprintf(path, sizeof path, "%s/abc", root);
    CHECK(aow_file_write_all(path, "abc", 3) && aow_sha256_file(path, &digest));
    CHECK(!aow_sha256_equal(&digest, &expected));
    CHECK(aow_sha256_from_hex(hashes[1], &expected) && aow_sha256_equal(&digest, &expected));
    hex[20] = 'g';
    CHECK(!aow_sha256_from_hex(hex, &expected) && !aow_sha256_from_hex("ab", &expected));
    ok = true;
cleanup:
    return ok;
}

static bool test_crc32(void)
{
    const char *s = "123456789";
    uint32_t crc = aow_crc32_update(aow_crc32_init(), s, 4);
    CHECK(aow_crc32("", 0) == 0 && aow_crc32(s, 9) == 0xcbf43926U);
    CHECK(aow_crc32_final(aow_crc32_update(crc, s + 4, 5)) == aow_crc32(s, 9));
    return true;
cleanup:
    return false;
}

static bool test_rng_and_fnv1a64(void)
{
    const uint8_t bytes[] = {1,2,3,4,5,6,7,8,9,10,11,12,'x',0};
    uint64_t hash = aow_fnv1a64_init();
    CHECK(aow_fnv1a64("", 0) == 0xcbf29ce484222325ULL);
    CHECK(aow_fnv1a64("a", 1) == 0xaf63dc4c8601ec8cULL);
    CHECK(aow_fnv1a64("foobar", 6) == 0x85944171f73967e8ULL);
    hash = aow_fnv1a64_update_u32_le(hash, 0x04030201);
    hash = aow_fnv1a64_update_u64_le(hash, 0x0c0b0a0908070605ULL);
    CHECK(aow_fnv1a64_update_str(hash, "x") == aow_fnv1a64(bytes, sizeof bytes));
    aow_rng_t a, b;
    aow_rng_seed(&a, 42);
    aow_rng_seed(&b, 42);
    for (unsigned i = 0; i < 128; ++i) CHECK(aow_rng_next_u64(&a) == aow_rng_next_u64(&b));
    uint64_t state = aow_rng_get_state(&a);
    uint64_t next = aow_rng_next_u64(&a);
    aow_rng_set_state(&a, state);
    CHECK(aow_rng_next_u64(&a) == next);
    for (unsigned i = 0; i < 4096; ++i) {
        uint32_t n = aow_rng_next_range_u32(&a, 7, 23);
        double x = aow_rng_next_f64(&a);
        CHECK(n >= 7 && n < 23 && x >= 0 && x < 1);
    }
    return true;
cleanup:
    return false;
}

static bool test_mem_and_arena(void)
{
    bool ok = false;
    size_t size;
    aow_arena_t arena;
    aow_arena_init(&arena, 128);
    char *p = aow_malloc(4), *z = aow_calloc(4, 1);
    char *s = aow_strdup("hello"), *t = aow_strndup("hello", 3);
    CHECK(aow_mul_size_overflow(SIZE_MAX, 2, &size));
    CHECK(!aow_mul_size_overflow(6, 7, &size) && size == 42);
    CHECK(p && z && !memcmp(z, "\0\0\0", 4) && s && t && !strcmp(s,"hello") && !strcmp(t,"hel"));
    memcpy(p, "abc", 4);
    char *grown = aow_realloc(p, 128);
    CHECK(grown);
    p = grown;
    CHECK(!strcmp(p, "abc"));
    char *first = aow_arena_alloc(&arena, 17, 16);
    CHECK(first && (uintptr_t)first % 16 == 0);
    *first = 'x';
    aow_arena_mark_t mark = aow_arena_mark(&arena);
    for (unsigned i = 0; i < 8; ++i) {
        void *block = aow_arena_alloc(&arena, 4096, 64);
        CHECK(block && (uintptr_t)block % 64 == 0);
    }
    CHECK(aow_arena_bytes_used(&arena) >= 32768 && *first == 'x');
    CHECK(aow_arena_rewind(&arena, mark) && aow_arena_mark(&arena) == mark && *first == 'x');
    aow_arena_reset(&arena);
    CHECK(!aow_arena_bytes_used(&arena));
    ok = true;
cleanup:
    aow_arena_destroy(&arena);
    aow_free(p);
    aow_free(z);
    aow_free(s);
    aow_free(t);
    return ok;
}

static bool test_stream(void)
{
    bool ok = false;
    aow_writer_t w;
    aow_reader_t r;
    uint8_t *data = NULL;
    size_t size;
    const uint8_t le[] = {1,255,2,3,254,255,4,5,6,7,253,255,255,255,8,9,10,11,12,13,14,15};
    aow_writer_init(&w);
    CHECK(aow_writer_write_u8(&w, 1) && aow_writer_write_i8(&w, -1));
    CHECK(aow_writer_write_u16(&w, 0x0302) && aow_writer_write_i16(&w, -2));
    CHECK(aow_writer_write_u32(&w, 0x07060504) && aow_writer_write_i32(&w, -3));
    CHECK(aow_writer_write_u64(&w, 0x0f0e0d0c0b0a0908ULL) && aow_writer_write_i64(&w, -4));
    CHECK(aow_writer_write_f32(&w, 1.5f) && aow_writer_write_f64(&w, -2.25));
    CHECK(aow_writer_write_bytes(&w, "abhi\0_", 6) && aow_writer_write_cstr(&w, "end"));
    data = aow_writer_detach(&w, &size);
    CHECK(data && size == 52 && !aow_writer_size(&w) && !memcmp(data, le, sizeof le));
    aow_reader_init(&r, data, size);
    CHECK(aow_reader_skip(&r, 3) && aow_reader_tell(&r) == 3 && aow_reader_remaining(&r) == size-3);
    CHECK(aow_reader_seek(&r, 0));
#define READ(type, suffix, value) do { type v; CHECK(aow_reader_read_##suffix(&r, &v) && v == (value)); } while (0)
    READ(uint8_t,u8,1); READ(int8_t,i8,-1);
    READ(uint16_t,u16,0x0302); READ(int16_t,i16,-2);
    READ(uint32_t,u32,0x07060504); READ(int32_t,i32,-3);
    READ(uint64_t,u64,0x0f0e0d0c0b0a0908ULL); READ(int64_t,i64,-4);
    READ(float,f32,1.5f); READ(double,f64,-2.25);
#undef READ
    char buf[4];
    const char *str;
    CHECK(aow_reader_read_bytes(&r, buf, 2) && !memcmp(buf,"ab",2));
    CHECK(aow_reader_read_fixed_str(&r, buf, sizeof buf, 4) && !strcmp(buf,"hi"));
    CHECK(aow_reader_read_cstr(&r, &str) && !strcmp(str,"end") && !aow_reader_remaining(&r));
    CHECK(aow_reader_seek(&r, size-1));
    uint16_t sentinel = 42;
    uint8_t byte;
    CHECK(!aow_reader_read_u16(&r, &sentinel) && sentinel == 42 && aow_reader_error(&r));
    CHECK(!aow_reader_read_u8(&r, &byte) && aow_reader_tell(&r) == size-1);
    ok = true;
cleanup:
    aow_free(data);
    aow_writer_destroy(&w);
    return ok;
}

static unsigned destroyed;

static void destroy_value(void *ptr)
{
    ++destroyed;
    aow_free(ptr);
}

static bool put_number(aow_hashmap_t *map, const char *key, unsigned n)
{
    unsigned *value = aow_malloc(sizeof *value);
    if (!value) return false;
    *value = n;
    if (aow_hashmap_set(map, key, value)) return true;
    aow_free(value);
    return false;
}

static bool test_hashmap_stress(void)
{
    bool ok = false;
    aow_hashmap_t map;
    char key[32];
    destroyed = 0;
    aow_hashmap_init(&map, destroy_value);
    for (unsigned i = 0; i < 2048; ++i) {
        snprintf(key, sizeof key, "KeY%u", i);
        CHECK(put_number(&map, key, i));
    }
    unsigned *same = aow_hashmap_get(&map, "key2047");
    CHECK(same && aow_hashmap_set(&map, "key2047", same) && destroyed == 0);
    CHECK(aow_hashmap_get(&map, "key2047") == same && *same == 2047);
    CHECK(put_number(&map, "key2047", 9999) && destroyed == 1);
    for (unsigned i = 0; i < 2048; ++i) {
        snprintf(key, sizeof key, "KEY%u", i);
        unsigned *v = aow_hashmap_get(&map, key);
        CHECK(aow_hashmap_contains(&map, key) && v && *v == (i == 2047 ? 9999 : i));
        if (i < 1024) CHECK(aow_hashmap_remove(&map, key));
    }
    CHECK(destroyed == 1025 && aow_hashmap_count(&map) == 1024);
    for (unsigned i = 0; i < 2048; ++i) {
        snprintf(key, sizeof key, "key%u", i);
        CHECK(aow_hashmap_contains(&map, key) == (i >= 1024));
        if (i < 1024) CHECK(!aow_hashmap_get(&map, key) && put_number(&map, key, i));
    }
    aow_hashmap_iter_t it = aow_hashmap_iter_init();
    const char *name;
    void *value;
    unsigned count = 0;
    bool seen[2048] = {false};
    while (aow_hashmap_iter_next(&map, &it, &name, &value)) {
        unsigned n = *(unsigned *)value;
        if (n == 9999) n = 2047;
        CHECK(n < 2048 && !seen[n]);
        seen[n] = true;
        snprintf(key, sizeof key, n < 1024 ? "key%u" : "KeY%u", n);
        CHECK(!strcmp(name, key));
        ++count;
    }
    CHECK(count == 2048 && aow_hashmap_count(&map) == count);
    ok = true;
cleanup:
    aow_hashmap_destroy(&map);
    return ok && destroyed == 3073;
}

static bool test_options_toml(void)
{
    bool ok = false;
    aow_options_t a, b;
    char *text = NULL, *copy = NULL, *disk = NULL;
    char path[128];
    aow_options_defaults(&a);
    aow_options_defaults(&b);
    CHECK(a.display.width == 1280 && a.display.height == 720 && a.display.vsync &&
          a.display.ui_scale == 100 && a.display.zoom == 1 && a.audio.master_volume == 80 &&
          a.input.edge_scroll && a.gameplay.sim_hz == 20 && !a.mods.count);
    CHECK(aow_options_parse(&a, "[display]\nwidth=1_280\nrenderer='auto'\n"));
    CHECK(a.display.width == 1280 && !strcmp(a.display.renderer, "auto"));
    CHECK(aow_options_parse(&a, "[display]\nui_scale=50\nzoom=0.1\n"));
    CHECK(a.display.ui_scale == 100 && a.display.zoom == 0.5);
    CHECK(aow_options_parse(&a, "# custom\n[display]\nui_scale=200\nzoom=9.0\n"
          "crt_shader=true\nunknown=123\n[audio]\nmaster_volume=34 # comment\n"
          "[input]\nedge_scroll=false\n[gameplay]\nvanilla_rules=true\nsmart_ai=true\n"
          "sim_hz=60\n[mods]\nenabled=[\"Alpha\", \"Beta.zip\"]\n"));
    CHECK(a.display.ui_scale == 150 && a.display.zoom == 4 && a.display.crt_shader);
    CHECK(a.audio.master_volume == 34 && !a.input.edge_scroll && a.gameplay.vanilla_rules &&
          a.gameplay.smart_ai && a.gameplay.sim_hz == 60);
    CHECK(a.mods.count == 2 && !strcmp(a.mods.enabled[0],"Alpha") && !strcmp(a.mods.enabled[1],"Beta.zip"));
    text = aow_options_serialize(&a);
    CHECK(text && !aow_options_parse(&a, "[display]\nwidth=800\ncrt_shader=invalid\n"));
    copy = aow_options_serialize(&a);
    CHECK(copy && !strcmp(text, copy));
    aow_free(copy);
    copy = NULL;
    CHECK(aow_options_parse(&b, text));
    copy = aow_options_serialize(&b);
    CHECK(copy && !strcmp(text, copy));
    snprintf(path, sizeof path, "%s/options.toml", root);
    CHECK(aow_options_save(&a, path) && aow_options_parse(&b, "[audio]\nmuted=true\n"));
    CHECK(aow_options_load(&b, path));
    disk = aow_options_serialize(&b);
    CHECK(disk && !strcmp(text, disk));
    ok = true;
cleanup:
    aow_free(text);
    aow_free(copy);
    aow_free(disk);
    aow_options_free(&a);
    aow_options_free(&b);
    return ok;
}

static bool test_platform(void)
{
    bool ok = false;
    aow_platform_t plat = {0};
    aow_platform_config_t cfg = {.headless = true};
    aow_dir_list_t list = {0};
    aow_file_info_t info;
    char dir[128], path[160];
    uint8_t *data = NULL;
    size_t size;
    char *user = aow_user_data_dir(root), *profile = aow_profile_dir(root, "Player");
    char *bad = aow_profile_dir(root, "../escape"), *base = aow_save_dir(root, NULL);
    char *mod = aow_save_dir(root, "0123456789abcdef");
    char *paths[] = {profile, base, mod};
    for (size_t i = 0; i < 3; ++i)
        for (char *p = paths[i]; p && *p; ++p) if (*p == '\\') *p = '/';
    CHECK(user && !strcmp(user, root) && profile && strstr(profile, "/profiles/Player") && !bad);
    CHECK(base && strstr(base, "/saves/base") && mod && strstr(mod, "/saves/mods/0123456789abcdef"));
    CHECK(aow_platform_init(&plat, &cfg) && aow_platform_is_headless(&plat));
    uint64_t now = aow_time_ns();
    CHECK(aow_time_ns() >= now);
    for (unsigned hz = 20; hz <= 60; hz += 40) {
        aow_tick_clock_t clk;
        CHECK(aow_tick_clock_init(&clk, hz, 100));
        aow_tick_clock_advance(&clk, 125000100);
        unsigned ticks = hz == 20 ? 2 : 7;
        for (unsigned i = 0; i < ticks; ++i) CHECK(aow_tick_clock_consume(&clk));
        CHECK(!aow_tick_clock_consume(&clk) && clk.tick_count == ticks);
        double alpha = aow_tick_clock_alpha(&clk);
        CHECK(alpha >= 0 && alpha < 1 && alpha > 0.49 && alpha < 0.51);
        CHECK(aow_tick_clock_init(&clk, hz, 0));
        aow_tick_clock_add_delta_ns(&clk, 1000000000);
        CHECK(clk.accumulator_ns == clk.max_frame_ns && clk.max_frame_ns == 250000000);
        for (unsigned i = 0; i < hz/4; ++i) CHECK(aow_tick_clock_consume(&clk));
        CHECK(!aow_tick_clock_consume(&clk));
    }
    snprintf(dir, sizeof dir, "%s/sub/tree", root);
    snprintf(path, sizeof path, "%s/file", dir);
    CHECK(aow_mkdir_p(dir) && aow_path_is_dir(dir) && aow_file_write_all(path, "a\0b", 3));
    CHECK(aow_file_stat(path, &info) && info.exists && info.is_file && info.size == 3);
    CHECK(aow_file_read_all(path, 3, &data, &size) && size == 3 && !memcmp(data,"a\0b",3));
    CHECK(aow_dir_list(dir, &list) && list.count == 1 && !strcmp(list.items[0].name,"file") &&
          !list.items[0].is_dir && list.items[0].size == 3);
    ok = true;
cleanup:
    aow_platform_shutdown(&plat);
    aow_dir_list_free(&list);
    aow_free(data);
    aow_free(user);
    aow_free(profile);
    aow_free(bad);
    aow_free(base);
    aow_free(mod);
    return ok && !plat.initialized;
}

static bool make_layer(char dir[128], unsigned n, const char *value)
{
    char path[160];
    snprintf(dir, 128, "%s/layer%u", root, n);
    snprintf(path, sizeof path, "%s/Release", dir);
    if (!aow_mkdir_p(path)) return false;
    snprintf(path, sizeof path, "%s/Release/Release.hss", dir);
    return aow_file_write_all(path, value, strlen(value));
}

static bool reads(aow_vfs_t *vfs, const char *path, unsigned layer, const char *expected)
{
    uint8_t *data = NULL;
    size_t size;
    unsigned source;
    bool ok = aow_vfs_read_file(vfs, path, 0, &data, &size, &source) &&
              source == layer && size == strlen(expected) && !memcmp(data, expected, size);
    aow_free(data);
    return ok;
}

#define RELEASE "RELEASE\\RELEASE.HSS"

static bool test_vfs_16_layers_and_case(void)
{
    bool ok = false;
    aow_vfs_t *vfs = aow_vfs_create();
    aow_vfs_list_t all = {0}, filtered = {0};
    char dir[128], path[160], value[16];
    CHECK(vfs);
    for (unsigned i = 0; i < 16; ++i) {
        snprintf(value, sizeof value, "layer%u", i);
        CHECK(make_layer(dir, i, value));
        if (!i) {
            snprintf(path, sizeof path, "%s/Other.txt", dir);
            CHECK(aow_file_write_all(path, "x", 1));
        }
        CHECK(aow_vfs_mount_dir(vfs, i, value, dir) && reads(vfs, RELEASE, i, value));
    }
    CHECK(reads(vfs, "release/release.hss", 15, "layer15"));
    CHECK(reads(vfs, "./ReLeAsE\\rElEaSe.HsS", 15, "layer15"));
    CHECK(!aow_vfs_normalize_path("../x", path, sizeof path));
    CHECK(!aow_vfs_normalize_path("a/../../b", path, sizeof path));
    CHECK(!aow_vfs_normalize_path("C:\\foo", path, sizeof path));
    CHECK(aow_vfs_list(vfs, NULL, &all) && all.count == 2);
    CHECK(aow_vfs_list(vfs, "release", &filtered) && filtered.count == 1 &&
          filtered.items[0].layer_index == 15 && reads(vfs, filtered.items[0].path, 15, "layer15"));
    for (unsigned i = 15; i; --i) {
        snprintf(value, sizeof value, "layer%u", i-1);
        CHECK(aow_vfs_unmount(vfs, i) && reads(vfs, RELEASE, i-1, value));
    }
    ok = true;
cleanup:
    aow_vfs_list_free(&all);
    aow_vfs_list_free(&filtered);
    aow_vfs_destroy(vfs);
    return ok;
}

typedef struct {
    const char *name;
    const uint8_t *data;
    size_t size;
    bool deflated;
    uint32_t offset, compressed, crc, payload_offset;
} zip_fixture_entry_t;

static bool make_zip(aow_writer_t *w, zip_fixture_entry_t *entries, size_t count)
{
    uint8_t compressed[8192];
    for (size_t i = 0; i < count; ++i) {
        zip_fixture_entry_t *e = &entries[i];
        const uint8_t *payload = e->data;
        size_t payload_size = e->size, name_len = strlen(e->name);
        if (e->deflated) {
            z_stream zs = {0};
            if (deflateInit2(&zs, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS,
                             8, Z_DEFAULT_STRATEGY) != Z_OK) return false;
            zs.next_in = (Bytef *)e->data;
            zs.avail_in = (uInt)e->size;
            zs.next_out = compressed;
            zs.avail_out = sizeof compressed;
            int result = deflate(&zs, Z_FINISH);
            payload_size = zs.total_out;
            deflateEnd(&zs);
            if (result != Z_STREAM_END) return false;
            payload = compressed;
        }
        e->offset = (uint32_t)aow_writer_size(w);
        e->compressed = (uint32_t)payload_size;
        e->crc = aow_crc32(e->data, e->size);
        if (!aow_writer_write_u32(w, 0x04034b50) || !aow_writer_write_u16(w, 20) ||
            !aow_writer_write_u16(w, 0) || !aow_writer_write_u16(w, e->deflated ? 8 : 0) ||
            !aow_writer_write_u32(w, 0) || !aow_writer_write_u32(w, e->crc) ||
            !aow_writer_write_u32(w, e->compressed) || !aow_writer_write_u32(w, (uint32_t)e->size) ||
            !aow_writer_write_u16(w, (uint16_t)name_len) || !aow_writer_write_u16(w, 0) ||
            !aow_writer_write_bytes(w, e->name, name_len)) return false;
        e->payload_offset = (uint32_t)aow_writer_size(w);
        if (!aow_writer_write_bytes(w, payload, payload_size)) return false;
    }
    uint32_t dir_offset = (uint32_t)aow_writer_size(w);
    for (size_t i = 0; i < count; ++i) {
        zip_fixture_entry_t *e = &entries[i];
        size_t name_len = strlen(e->name);
        if (!aow_writer_write_u32(w, 0x02014b50) || !aow_writer_write_u16(w, 20) ||
            !aow_writer_write_u16(w, 20) || !aow_writer_write_u16(w, 0) ||
            !aow_writer_write_u16(w, e->deflated ? 8 : 0) || !aow_writer_write_u32(w, 0) ||
            !aow_writer_write_u32(w, e->crc) || !aow_writer_write_u32(w, e->compressed) ||
            !aow_writer_write_u32(w, (uint32_t)e->size) || !aow_writer_write_u16(w, (uint16_t)name_len) ||
            !aow_writer_write_u16(w, 0) || !aow_writer_write_u16(w, 0) ||
            !aow_writer_write_u16(w, 0) || !aow_writer_write_u16(w, 0) ||
            !aow_writer_write_u32(w, 0) || !aow_writer_write_u32(w, e->offset) ||
            !aow_writer_write_bytes(w, e->name, name_len)) return false;
    }
    uint32_t dir_size = (uint32_t)aow_writer_size(w) - dir_offset;
    return aow_writer_write_u32(w, 0x06054b50) && aow_writer_write_u16(w, 0) &&
           aow_writer_write_u16(w, 0) && aow_writer_write_u16(w, (uint16_t)count) &&
           aow_writer_write_u16(w, (uint16_t)count) && aow_writer_write_u32(w, dir_size) &&
           aow_writer_write_u32(w, dir_offset) && aow_writer_write_u16(w, 0);
}

static bool test_vfs_zip_layer(void)
{
    bool ok = false;
    uint8_t payload[4096], *data = NULL, *copy = NULL;
    size_t size;
    unsigned layer;
    char base[128], top[128], path[160];
    aow_writer_t w;
    aow_writer_init(&w);
    aow_zip_t *zip = NULL, *corrupt = NULL;
    aow_vfs_t *vfs = aow_vfs_create();
    memset(payload, 'Q', sizeof payload);
    zip_fixture_entry_t entries[] = {
        {.name="Release/Stored.txt", .data=(const uint8_t *)"stored", .size=6},
        {.name="Music/Track01.txt", .data=payload, .size=sizeof payload, .deflated=true},
        {.name="Release/Release.hss", .data=(const uint8_t *)"zip", .size=3}
    };
    CHECK(vfs && make_zip(&w, entries, 3));
    zip = aow_zip_open_memory(aow_writer_data(&w), aow_writer_size(&w));
    CHECK(zip && aow_zip_entry_count(zip) == 3);
    CHECK(aow_zip_read_entry(zip, "release/stored.txt", 0, &data, &size) &&
          size == 6 && !memcmp(data, "stored", size));
    aow_free(data); data = NULL;
    CHECK(aow_zip_read_entry(zip, "MUSIC\\TRACK01.TXT", 0, &data, &size) &&
          size == sizeof payload && !memcmp(data, payload, size));
    aow_free(data); data = NULL;
    copy = aow_malloc(aow_writer_size(&w));
    CHECK(copy);
    memcpy(copy, aow_writer_data(&w), aow_writer_size(&w));
    copy[entries[0].payload_offset] ^= 1;
    corrupt = aow_zip_open_memory(copy, aow_writer_size(&w));
    CHECK(corrupt && !aow_zip_read_entry(corrupt, entries[0].name, 0, &data, &size));
    snprintf(path, sizeof path, "%s/mod.aowmod", root);
    CHECK(aow_file_write_all(path, aow_writer_data(&w), aow_writer_size(&w)));
    CHECK(make_layer(base, 0, "base") && make_layer(top, 10, "top"));
    CHECK(aow_vfs_mount_dir(vfs, 0, "base", base) &&
          aow_vfs_mount_zip(vfs, 5, "zip", path) && reads(vfs, RELEASE, 5, "zip"));
    CHECK(aow_vfs_mount_dir(vfs, 10, "top", top) && reads(vfs, RELEASE, 10, "top"));
    CHECK(reads(vfs, "Release/Stored.txt", 5, "stored"));
    CHECK(aow_vfs_read_file(vfs, "MUSIC\\TRACK01.TXT", 0, &data, &size, &layer) &&
          layer == 5 && size == sizeof payload && !memcmp(data, payload, size));
    ok = true;
cleanup:
    aow_free(data); aow_free(copy);
    aow_zip_close(corrupt); aow_zip_close(zip);
    aow_vfs_destroy(vfs); aow_writer_destroy(&w);
    return ok;
}

static bool test_vfs_mod_stack_hash(void)
{
    bool ok = false;
    char a[128], b[128];
    char *base = NULL, *one = NULL, *ab = NULL, *ba = NULL, *again = NULL;
    aow_vfs_t *vfs = aow_vfs_create(), *fresh = aow_vfs_create();
    CHECK(vfs && fresh && make_layer(a, 1, "mod A") && make_layer(b, 2, "mod B"));
    base = aow_vfs_mod_save_relpath(vfs);
    CHECK(base && !strcmp(base, "saves/base/") && aow_vfs_active_mod_count(vfs) == 0);
    CHECK(aow_vfs_mount_dir(vfs, 1, "A", a));
    one = aow_vfs_mod_save_relpath(vfs);
    CHECK(one && aow_vfs_active_mod_count(vfs) == 1 && strlen(one) == 28 &&
          !strncmp(one, "saves/mods/", 11) && one[27] == '/');
    for (size_t i = 11; i < 27; ++i) CHECK((one[i] >= '0' && one[i] <= '9') || (one[i] >= 'a' && one[i] <= 'f'));
    CHECK(aow_vfs_mount_dir(vfs, 2, "B", b));
    ab = aow_vfs_mod_save_relpath(vfs);
    CHECK(ab && aow_vfs_active_mod_count(vfs) == 2 && strcmp(one, ab));
    CHECK(aow_vfs_unmount(vfs, 1) && aow_vfs_unmount(vfs, 2) &&
          aow_vfs_mount_dir(vfs, 1, "B", b) && aow_vfs_mount_dir(vfs, 2, "A", a));
    ba = aow_vfs_mod_save_relpath(vfs);
    CHECK(ba && strcmp(ab, ba));
    CHECK(aow_vfs_mount_dir(fresh, 1, "A", a) && aow_vfs_mount_dir(fresh, 2, "B", b));
    again = aow_vfs_mod_save_relpath(fresh);
    CHECK(again && !strcmp(ab, again));
    ok = true;
cleanup:
    aow_free(base); aow_free(one); aow_free(ab); aow_free(ba); aow_free(again);
    aow_vfs_destroy(vfs); aow_vfs_destroy(fresh);
    return ok;
}

static bool test_manifest_and_owner_corpus(void)
{
    bool ok = false;
    aow_manifest_t real = {0}, synthetic = {0};
    aow_manifest_report_t report = {0};
    aow_vfs_t *vfs = aow_vfs_create(), *owner = NULL;
    aow_writer_t w;
    aow_writer_init(&w);
    char dir[128], sub[160], alpha[192], icon[192], text[256], h1[65], h2[65];
    uint8_t *data = NULL;
    size_t size;
    aow_sha256_digest_t digest;
    const char *owner_dir = getenv("AOW_DATA_DIR");
    zip_fixture_entry_t entry = {.name="Sub/Alpha.txt", .data=(const uint8_t *)"alpha", .size=5};
    CHECK(vfs && aow_manifest_load(AOW_SOURCE_DIR "/manifests/aow_v1.36.sha256.txt", &real));
    CHECK(real.entry_count == 978 && real.installer_size == 194681768 &&
          real.has_installer_sha256 && real.extra_count == 2);
    snprintf(dir, sizeof dir, "%s/mtest", root);
    snprintf(sub, sizeof sub, "%s/Sub", dir);
    snprintf(alpha, sizeof alpha, "%s/Alpha.txt", sub);
    snprintf(icon, sizeof icon, "%s/Age of Wonders.ico", dir);
    CHECK(aow_mkdir_p(sub) && aow_file_write_all(alpha, "alpha", 5) && aow_file_write_all(icon, "icon", 4));
    aow_sha256_bytes("alpha", 5, &digest); aow_sha256_to_hex(&digest, h1);
    aow_sha256_bytes("icon", 4, &digest); aow_sha256_to_hex(&digest, h2);
    snprintf(text, sizeof text, "%s  Sub/Alpha.txt\n%s  Age of Wonders.ico\n", h1, h2);
    CHECK(aow_manifest_parse(text, &synthetic));
    CHECK(aow_manifest_verify_dir(&synthetic, dir, NULL, NULL, &report) &&
          report.matched == 2 && !report.missing && !report.mismatched);
    CHECK(make_zip(&w, &entry, 1) && aow_vfs_mount_dir(vfs, 0, "base", dir) &&
          aow_vfs_mount_zip_memory(vfs, 1, "mod", aow_writer_data(&w), aow_writer_size(&w)) &&
          aow_manifest_verify_vfs(&synthetic, vfs, NULL, NULL, &report) &&
          report.matched == 2 && !report.missing && !report.mismatched);
    CHECK(remove(alpha) == 0 && !aow_manifest_verify_dir(&synthetic, dir, NULL, NULL, &report) &&
          report.missing == 1 && report.matched == 1);
    CHECK(aow_file_write_all(alpha, "alpha", 5) && aow_file_write_all(icon, "Icon", 4) &&
          !aow_manifest_verify_dir(&synthetic, dir, NULL, NULL, &report) &&
          report.mismatched == 1 && report.matched == 1);
    if (owner_dir && *owner_dir) {
        CHECK(aow_manifest_verify_dir(&real, owner_dir, NULL, NULL, &report) &&
              report.total == 978 && report.matched == 978 && !report.missing &&
              !report.mismatched && !report.io_errors);
        owner = aow_vfs_create();
        CHECK(owner && aow_vfs_mount_dir(owner, 0, "base", owner_dir) &&
              aow_vfs_exists(owner, RELEASE) && aow_vfs_read_file(owner, RELEASE, 0, &data, &size, NULL));
    }
    ok = true;
cleanup:
    aow_free(data); aow_vfs_destroy(owner); aow_vfs_destroy(vfs);
    aow_manifest_free(&real); aow_manifest_free(&synthetic); aow_writer_destroy(&w);
    return ok;
}

int main(void)
{
    const struct { const char *name; bool (*run)(void); } tests[] = {
        {"test_sha256", test_sha256}, {"test_crc32", test_crc32},
        {"test_rng_and_fnv1a64", test_rng_and_fnv1a64}, {"test_mem_and_arena", test_mem_and_arena},
        {"test_stream", test_stream}, {"test_hashmap_stress", test_hashmap_stress},
        {"test_options_toml", test_options_toml}, {"test_platform", test_platform},
        {"test_vfs_16_layers_and_case", test_vfs_16_layers_and_case},
        {"test_vfs_zip_layer", test_vfs_zip_layer}, {"test_vfs_mod_stack_hash", test_vfs_mod_stack_hash},
        {"test_manifest_and_owner_corpus", test_manifest_and_owner_corpus}
    };
    bool ok = true;
    for (uint64_t id = aow_time_ns(); ; ++id) {
        snprintf(root, sizeof root, "/srv/storage/tmp/aow-test-%" PRIu64, id);
        if (aow_path_exists(root)) continue;
#ifdef _WIN32
        if (_mkdir(root) == 0) break;
#else
        if (mkdir(root, 0700) == 0) break;
#endif
        if (errno == EEXIST) continue;
        fprintf(stderr, "Failed to create %s\n", root);
        return 1;
    }
    for (size_t i = 0; i < sizeof tests / sizeof tests[0]; ++i) {
        bool passed = tests[i].run();
        printf("%s: %s\n", passed ? "PASS" : "FAIL", tests[i].name);
        if (!passed) ok = false;
    }
    if (!aow_rmdir_recursive(root)) ok = false;
    return ok ? 0 : 1;
}
