/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOW_CORE_H
#define AOW_CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifndef AOW_VERSION_MAJOR
#define AOW_VERSION_MAJOR 0
#endif
#ifndef AOW_VERSION_MINOR
#define AOW_VERSION_MINOR 1
#endif
#ifndef AOW_VERSION_PATCH
#define AOW_VERSION_PATCH 0
#endif

const char *aow_version_string(void);
const char *aow_build_info(void);

typedef enum {
    AOW_LOG_TRACE, AOW_LOG_DEBUG, AOW_LOG_INFO,
    AOW_LOG_WARN, AOW_LOG_ERROR, AOW_LOG_FATAL
} aow_log_level_t;

/* The message is valid during the callback. A sink replaces FILE output. */
typedef void (*aow_log_sink_fn)(aow_log_level_t level, const char *subsystem,
                               const char *message, void *userdata);
void aow_log_set_level(aow_log_level_t level);
aow_log_level_t aow_log_get_level(void);
const char *aow_log_level_name(aow_log_level_t level);
bool aow_log_parse_level(const char *text, aow_log_level_t *level);
void aow_log_set_sink(aow_log_sink_fn sink, void *userdata);
void aow_log_set_file(FILE *file); /* Borrowed stream. NULL restores stderr. */
void aow_logf(aow_log_level_t level, const char *subsystem, const char *fmt, ...);

/* Allocation failure calls the optional hook and returns NULL. Zero sizes
 * request one byte. A failed realloc leaves the original allocation owned. */
typedef void (*aow_oom_fn)(size_t size, void *userdata);
void aow_set_oom_hook(aow_oom_fn hook, void *userdata);
void *aow_malloc(size_t size);
void *aow_calloc(size_t count, size_t size);
void *aow_realloc(void *ptr, size_t size);
void aow_free(void *ptr);
char *aow_strdup(const char *str);
char *aow_strndup(const char *str, size_t limit);
bool aow_mul_size_overflow(size_t count, size_t size, size_t *result);

struct aow_arena_block;
typedef struct {
    struct aow_arena_block *block;
    size_t block_size;
    size_t used;
} aow_arena_t;
typedef size_t aow_arena_mark_t;

void aow_arena_init(aow_arena_t *arena, size_t block_size);
void aow_arena_destroy(aow_arena_t *arena);
/* Alignment must be a nonzero power of two. Allocations stay stable until
 * rewound or reset. Marks belong to the current allocation history. */
void *aow_arena_alloc(aow_arena_t *arena, size_t size, size_t alignment);
void *aow_arena_alloc_zero(aow_arena_t *arena, size_t size, size_t alignment);
char *aow_arena_strdup(aow_arena_t *arena, const char *str);
aow_arena_mark_t aow_arena_mark(const aow_arena_t *arena);
bool aow_arena_rewind(aow_arena_t *arena, aow_arena_mark_t mark);
void aow_arena_reset(aow_arena_t *arena);
size_t aow_arena_bytes_used(const aow_arena_t *arena); /* Includes padding. */

typedef struct {
    const uint8_t *data;
    size_t size;
    size_t pos;
    bool error;
} aow_reader_t;

/* Reader failures set a sticky error and preserve the cursor and outputs. */
void aow_reader_init(aow_reader_t *reader, const void *data, size_t size);
size_t aow_reader_tell(const aow_reader_t *reader);
size_t aow_reader_size(const aow_reader_t *reader);
size_t aow_reader_remaining(const aow_reader_t *reader);
bool aow_reader_error(const aow_reader_t *reader);
bool aow_reader_seek(aow_reader_t *reader, size_t offset);
bool aow_reader_skip(aow_reader_t *reader, size_t size);
bool aow_reader_read_u8(aow_reader_t *reader, uint8_t *out);
bool aow_reader_read_i8(aow_reader_t *reader, int8_t *out);
bool aow_reader_read_u16(aow_reader_t *reader, uint16_t *out);
bool aow_reader_read_i16(aow_reader_t *reader, int16_t *out);
bool aow_reader_read_u32(aow_reader_t *reader, uint32_t *out);
bool aow_reader_read_i32(aow_reader_t *reader, int32_t *out);
bool aow_reader_read_u64(aow_reader_t *reader, uint64_t *out);
bool aow_reader_read_i64(aow_reader_t *reader, int64_t *out);
bool aow_reader_read_f32(aow_reader_t *reader, float *out);
bool aow_reader_read_f64(aow_reader_t *reader, double *out);
bool aow_reader_read_bytes(aow_reader_t *reader, void *out, size_t size);
/* Copies through the first NUL or field end, consumes the full field, and
 * terminates out. A destination that is too small causes a reader failure. */
bool aow_reader_read_fixed_str(aow_reader_t *reader, char *out, size_t capacity,
                               size_t field_size);
/* Borrows the NUL-terminated string directly from the reader's input. */
bool aow_reader_read_cstr(aow_reader_t *reader, const char **out);

typedef struct {
    uint8_t *data;
    size_t size;
    size_t capacity;
    bool error;
} aow_writer_t;

void aow_writer_init(aow_writer_t *writer);
void aow_writer_destroy(aow_writer_t *writer);
const uint8_t *aow_writer_data(const aow_writer_t *writer);
size_t aow_writer_size(const aow_writer_t *writer);
size_t aow_writer_capacity(const aow_writer_t *writer);
bool aow_writer_error(const aow_writer_t *writer);
/* Reserves total capacity. Clear resets the sticky error and retains storage. */
bool aow_writer_reserve(aow_writer_t *writer, size_t capacity);
void aow_writer_clear(aow_writer_t *writer);
bool aow_writer_write_u8(aow_writer_t *writer, uint8_t value);
bool aow_writer_write_i8(aow_writer_t *writer, int8_t value);
bool aow_writer_write_u16(aow_writer_t *writer, uint16_t value);
bool aow_writer_write_i16(aow_writer_t *writer, int16_t value);
bool aow_writer_write_u32(aow_writer_t *writer, uint32_t value);
bool aow_writer_write_i32(aow_writer_t *writer, int32_t value);
bool aow_writer_write_u64(aow_writer_t *writer, uint64_t value);
bool aow_writer_write_i64(aow_writer_t *writer, int64_t value);
bool aow_writer_write_f32(aow_writer_t *writer, float value);
bool aow_writer_write_f64(aow_writer_t *writer, double value);
/* Input must not point into writer storage. */
bool aow_writer_write_bytes(aow_writer_t *writer, const void *data, size_t size);
bool aow_writer_write_cstr(aow_writer_t *writer, const char *str);
/* Transfers storage to the caller and reinitializes the writer. */
uint8_t *aow_writer_detach(aow_writer_t *writer, size_t *size);

#define AOW_SHA256_SIZE 32
#define AOW_SHA256_HEX_SIZE 65

typedef struct {
    uint32_t state[8];
    uint64_t length;
    uint8_t block[64];
} aow_sha256_ctx_t;
typedef struct {
    uint8_t bytes[AOW_SHA256_SIZE];
} aow_sha256_digest_t;

void aow_sha256_init(aow_sha256_ctx_t *ctx);
void aow_sha256_update(aow_sha256_ctx_t *ctx, const void *data, size_t size);
void aow_sha256_final(aow_sha256_ctx_t *ctx, aow_sha256_digest_t *digest);
void aow_sha256_bytes(const void *data, size_t size, aow_sha256_digest_t *digest);
bool aow_sha256_file(const char *path, aow_sha256_digest_t *digest);
void aow_sha256_to_hex(const aow_sha256_digest_t *digest, char hex[AOW_SHA256_HEX_SIZE]);
bool aow_sha256_from_hex(const char *hex, aow_sha256_digest_t *digest);
bool aow_sha256_equal(const aow_sha256_digest_t *left, const aow_sha256_digest_t *right);

uint32_t aow_crc32_init(void);
uint32_t aow_crc32_update(uint32_t state, const void *data, size_t size);
uint32_t aow_crc32_final(uint32_t state);
uint32_t aow_crc32(const void *data, size_t size);

typedef struct {
    uint64_t state;
} aow_rng_t;
void aow_rng_seed(aow_rng_t *rng, uint64_t seed);
uint64_t aow_rng_next_u64(aow_rng_t *rng);
uint32_t aow_rng_next_u32(aow_rng_t *rng);
/* Uniform [min, max), or min without a draw if max <= min. */
uint32_t aow_rng_next_range_u32(aow_rng_t *rng, uint32_t min, uint32_t max);
double aow_rng_next_f64(aow_rng_t *rng); /* [0, 1) */
uint64_t aow_rng_get_state(const aow_rng_t *rng);
void aow_rng_set_state(aow_rng_t *rng, uint64_t state);

uint64_t aow_fnv1a64_init(void);
uint64_t aow_fnv1a64_update(uint64_t state, const void *data, size_t size);
uint64_t aow_fnv1a64_update_u32_le(uint64_t state, uint32_t value);
uint64_t aow_fnv1a64_update_u64_le(uint64_t state, uint64_t value);
/* Includes the NUL terminator to distinguish adjacent strings. */
uint64_t aow_fnv1a64_update_str(uint64_t state, const char *str);
uint64_t aow_fnv1a64(const void *data, size_t size);

struct aow_hashmap_entry;
typedef void (*aow_hashmap_destroy_fn)(void *value);
typedef struct {
    struct aow_hashmap_entry *entries;
    size_t capacity;
    size_t count;
    size_t tombstones;
    aow_hashmap_destroy_fn destroy_value;
} aow_hashmap_t;
typedef struct {
    size_t index;
} aow_hashmap_iter_t;

void aow_hashmap_init(aow_hashmap_t *map, aow_hashmap_destroy_fn destroy_value);
void aow_hashmap_destroy(aow_hashmap_t *map);
/* A successful set transfers value ownership and preserves the first casing.
 * Replacement and removal destroy non-NULL old values when a hook is set.
 * Without a hook, callers retain responsibility for value lifetimes. */
bool aow_hashmap_set(aow_hashmap_t *map, const char *key, void *value);
void *aow_hashmap_get(const aow_hashmap_t *map, const char *key);
bool aow_hashmap_remove(aow_hashmap_t *map, const char *key);
bool aow_hashmap_contains(const aow_hashmap_t *map, const char *key);
size_t aow_hashmap_count(const aow_hashmap_t *map);
/* Mutating the map invalidates iterators and borrowed keys. */
aow_hashmap_iter_t aow_hashmap_iter_init(void);
bool aow_hashmap_iter_next(const aow_hashmap_t *map, aow_hashmap_iter_t *iter,
                          const char **key, void **value);

#define AOW_OPTIONS_MAX_MODS 15
#define AOW_OPTIONS_MODE_SIZE 64

typedef struct {
    struct {
        unsigned width, height;
        bool fullscreen, vsync;
        char aspect_mode[AOW_OPTIONS_MODE_SIZE];
        unsigned ui_scale;
        double zoom;
        bool crt_shader;
        char crt_mode[AOW_OPTIONS_MODE_SIZE], renderer[AOW_OPTIONS_MODE_SIZE];
    } display;
    struct {
        unsigned master_volume, music_volume, sfx_volume;
        bool muted;
        char music_source[AOW_OPTIONS_MODE_SIZE];
        unsigned sample_rate;
    } audio;
    struct {
        bool edge_scroll;
        unsigned scroll_speed;
        bool controller_enabled, touch_enabled, radial_menu;
    } input;
    struct {
        bool vanilla_rules, smart_ai, simultaneous_turns;
        unsigned autosave_slots, sim_hz;
    } gameplay;
    struct {
        size_t count;
        char *enabled[AOW_OPTIONS_MAX_MODS]; /* Owned strings. */
    } mods;
} aow_options_t;

/* Initialize fresh storage with defaults. Free owned strings before reinit. */
void aow_options_defaults(aow_options_t *options);
/* Parse/load replace initialized options on success, using defaults for
 * omitted settings. The schema accepts bare keys and single-line strings.
 * Unknown keys are ignored. Invalid known settings fail transactionally. */
bool aow_options_parse(aow_options_t *options, const char *text);
bool aow_options_load(aow_options_t *options, const char *path);
char *aow_options_serialize(const aow_options_t *options);
bool aow_options_save(const aow_options_t *options, const char *path);
void aow_options_free(aow_options_t *options);

#endif
