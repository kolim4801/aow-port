/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOW_FMT_H
#define AOW_FMT_H

#include "core/aow_core.h"

/* Owned byte buffers returned by this API are released with aow_free. */
typedef struct {
    const uint8_t *data;
    size_t size;
} aow_fmt_bytes_t;

#define AOW_CFS_DEFAULT_MAX_OUTPUT (64u * 1024u * 1024u)

/* Identifies the CFS magic, including stored and truncated CFS wrappers. */
bool aow_cfs_is_compressed(const void *data, size_t size);
/* A zero limit selects the default. Raw input is copied into owned storage. */
bool aow_cfs_decompress(const void *data, size_t size, size_t max_output,
                        uint8_t **out_data, size_t *out_size);
/* Level 0 stores the bytes verbatim. Levels 1–9 use zlib. */
bool aow_cfs_compress(const void *data, size_t size, unsigned level,
                      uint8_t **out_data, size_t *out_size);

#define AOW_PFS_MAX_DEPTH 64u

struct aow_pfs_read_frame;
struct aow_pfs_write_frame;
typedef struct {
    struct aow_pfs_read_frame *frame;
    unsigned depth;
} aow_pfs_reader_t;

typedef struct {
    struct aow_pfs_write_frame *frame;
    unsigned depth;
} aow_pfs_writer_t;

/* Both verifiers borrow their output from the input. The single CRC form
 * returns the stream after the sized header and before the trailing CRC. */
bool aow_pfs_verify_crc_file(const void *data, size_t size, aow_fmt_bytes_t *out);
bool aow_pfs_wrap_crc(const void *data, size_t size, uint8_t **out_data,
                      size_t *out_size);
bool aow_pfs_verify_single_crc(const void *data, size_t size, aow_fmt_bytes_t *out);

/* Validate one table within a caller-provided extent. Its schema determines
 * which entries point to nested tables. */
bool aow_pfs_validate_table(const void *data, size_t size);
bool aow_pfs_dump_table(const aow_pfs_reader_t *reader, FILE *file);
bool aow_pfs_reader_init(aow_pfs_reader_t *reader, const void *data, size_t size);
void aow_pfs_reader_destroy(aow_pfs_reader_t *reader);
bool aow_pfs_reader_push(aow_pfs_reader_t *reader, const void *data, size_t size);
bool aow_pfs_reader_pop(aow_pfs_reader_t *reader);
size_t aow_pfs_reader_count(const aow_pfs_reader_t *reader);
/* Enumerates IDs in ascending order. Offsets are relative to the data base. */
bool aow_pfs_reader_entry(const aow_pfs_reader_t *reader, size_t index,
                          int32_t *out_id, size_t *out_offset);
/* View ends at the next distinct offset or the end of the enclosing table. */
bool aow_pfs_reader_property(const aow_pfs_reader_t *reader, int32_t id,
                             aow_fmt_bytes_t *out);

/* Missing values read as zero, false or empty. String views contain raw
 * ANSI bytes and carry an explicit length. Raw reads require the exact
 * requested number of bytes to fit, with an absent property reading zeros. */
bool aow_pfs_read_u8(const aow_pfs_reader_t *reader, int32_t id, uint8_t *out);
bool aow_pfs_read_i8(const aow_pfs_reader_t *reader, int32_t id, int8_t *out);
bool aow_pfs_read_u16(const aow_pfs_reader_t *reader, int32_t id, uint16_t *out);
bool aow_pfs_read_i32(const aow_pfs_reader_t *reader, int32_t id, int32_t *out);
bool aow_pfs_read_bool(const aow_pfs_reader_t *reader, int32_t id, bool *out);
bool aow_pfs_read_string(const aow_pfs_reader_t *reader, int32_t id,
                         aow_fmt_bytes_t *out);
bool aow_pfs_read_strings(const aow_pfs_reader_t *reader, int32_t id,
                          aow_fmt_bytes_t *out);
/* Auxiliary values are owned by the caller. */
bool aow_pfs_read_strings_ex(const aow_pfs_reader_t *reader, int32_t id,
                             aow_fmt_bytes_t *out, int32_t **out_values,
                             size_t *out_count);
bool aow_pfs_read_raw_bytes(const aow_pfs_reader_t *reader, int32_t id,
                            void *out, size_t size);
/* A present child pushes a context. Pop it when done. A missing child or
 * class ID zero succeeds without pushing. Children lists index created
 * objects by their child ID. */
bool aow_pfs_read_child_object(aow_pfs_reader_t *reader, int32_t id,
                               bool *out_present);
bool aow_pfs_read_created_object(aow_pfs_reader_t *reader, int32_t id,
                                 uint32_t *out_class_id);
bool aow_pfs_read_children_list(aow_pfs_reader_t *reader, int32_t id,
                                bool *out_present);
/* On success the sequential source advances past the entire envelope. */
bool aow_pfs_read_object_stream(aow_pfs_reader_t *reader, aow_reader_t *source,
                                bool *out_present);

bool aow_pfs_writer_init(aow_pfs_writer_t *writer);
void aow_pfs_writer_destroy(aow_pfs_writer_t *writer);
bool aow_pfs_writer_push(aow_pfs_writer_t *writer, int32_t id);
bool aow_pfs_writer_pop(aow_pfs_writer_t *writer);
bool aow_pfs_writer_finish(const aow_pfs_writer_t *writer, uint8_t **out_data,
                           size_t *out_size);
/* Zero, false and empty strings omit the property. IDs must be unique
 * within a table. */
bool aow_pfs_write_u8(aow_pfs_writer_t *writer, int32_t id, uint8_t value);
bool aow_pfs_write_i8(aow_pfs_writer_t *writer, int32_t id, int8_t value);
bool aow_pfs_write_u16(aow_pfs_writer_t *writer, int32_t id, uint16_t value);
bool aow_pfs_write_i32(aow_pfs_writer_t *writer, int32_t id, int32_t value);
bool aow_pfs_write_bool(aow_pfs_writer_t *writer, int32_t id, bool value);
bool aow_pfs_write_string(aow_pfs_writer_t *writer, int32_t id,
                          const void *data, size_t size);
bool aow_pfs_write_strings(aow_pfs_writer_t *writer, int32_t id,
                           const void *data, size_t size);
bool aow_pfs_write_strings_ex(aow_pfs_writer_t *writer, int32_t id,
                              const void *data, size_t size,
                              const int32_t *values, size_t count);
bool aow_pfs_write_raw_bytes(aow_pfs_writer_t *writer, int32_t id,
                             const void *data, size_t size);
/* These open a nested writer for a subsequent pop. Class ID zero writes
 * a null object directly. */
bool aow_pfs_write_child_object(aow_pfs_writer_t *writer, int32_t id);
bool aow_pfs_write_created_object(aow_pfs_writer_t *writer, int32_t id,
                                  uint32_t class_id);
bool aow_pfs_write_children_list(aow_pfs_writer_t *writer, int32_t id);
/* Appends a size-prefixed completed object. NULL writes an empty envelope. */
bool aow_pfs_write_object_stream(aow_writer_t *destination,
                                 const aow_pfs_writer_t *object);

typedef enum {
    AOW_ILB_VERSION_1_5 = 15, AOW_ILB_VERSION_2_0 = 20,
    AOW_ILB_VERSION_3_0 = 30, AOW_ILB_VERSION_4_0 = 40
} aow_ilb_version_t;

typedef enum {
    AOW_ILB_CLASS_NONE = 0,
    AOW_ILB_CLASS_PICTURE8 = 0x01, AOW_ILB_CLASS_RLE8 = 0x02,
    AOW_ILB_CLASS_PICTURE16 = 0x10, AOW_ILB_CLASS_RLE16 = 0x11,
    AOW_ILB_CLASS_TRANSPARENT_RLE16 = 0x12, AOW_ILB_CLASS_MASK = 0x13,
    AOW_ILB_CLASS_SHADOW = 0x14, AOW_ILB_CLASS_TRANSPARENT_PICTURE16 = 0x15,
    AOW_ILB_CLASS_SPRITE16 = 0x16, AOW_ILB_CLASS_NODE = 0x100
} aow_ilb_class_t;

/* uint32_t also represents on-disk format IDs outside the C11 enum range. */
typedef uint32_t aow_ilb_pixel_format_t;
#define AOW_ILB_PIXEL_INDEX8 UINT32_C(0x00000008)
#define AOW_ILB_PIXEL_RGB565 UINT32_C(0x56509310)
#define AOW_ILB_PIXEL_RGB555 UINT32_C(0x55509310)
#define AOW_ILB_PIXEL_BGR24 UINT32_C(0x88809318)
#define AOW_ILB_PIXEL_RGBX UINT32_C(0x88801b18)
#define AOW_ILB_NO_ALIAS UINT32_MAX

typedef struct {
    aow_ilb_pixel_format_t pixel_format;
    uint8_t entries[256][4];
} aow_ilb_palette_t;

typedef struct aow_ilb_image {
    aow_ilb_class_t class_id;
    uint8_t record_version, load_mode;
    char *name;
    uint32_t width, height, original_width, original_height;
    int32_t shift_x, shift_y;
    uint32_t extra, relative_data_offset;
    uint8_t show_info[8];
    aow_ilb_pixel_format_t pixel_format;
    uint32_t palette_index;
    aow_ilb_palette_t *own_palette;
    uint32_t crop_width, crop_height;
    int32_t crop_x, crop_y;
    uint32_t color_key, rle_extra;
    aow_fmt_bytes_t pixels;
    struct aow_ilb_image *children;
    size_t child_count;
} aow_ilb_image_t;

typedef struct {
    uint32_t index, alias_index;
    aow_ilb_image_t image;
} aow_ilb_slot_t;

typedef struct {
    uint8_t *rgba;
    uint32_t width, height;
    uint32_t advance;
    bool present;
} aow_ilb_glyph_t;

typedef struct aow_ilb_font_cache {
    aow_ilb_glyph_t glyphs[256];
    uint32_t line_height;
    bool monochrome;
} aow_ilb_font_cache_t;

typedef struct {
    aow_ilb_version_t version;
    aow_ilb_palette_t *palettes;
    size_t palette_count;
    aow_ilb_slot_t *slots;
    size_t slot_count;
    bool slots_sorted;
    uint8_t *storage;
    aow_ilb_font_cache_t *font_cache;
} aow_ilb_t;

typedef enum {
    AOW_ILB_FONT_NORMAL, AOW_ILB_FONT_UPPERCASE, AOW_ILB_FONT_LOWERCASE
} aow_ilb_font_case_t;

bool aow_ilb_load(const void *data, size_t size, aow_ilb_t *out);
bool aow_ilb_load_file(const char *path, aow_ilb_t *out);
void aow_ilb_free(aow_ilb_t *library);
const aow_ilb_slot_t *aow_ilb_resolve_slot(const aow_ilb_t *library, uint32_t index);
/* Returns an owned, tightly packed RGBA8 image. */
bool aow_ilb_decode_rgba(const aow_ilb_t *library, uint32_t index,
                         uint8_t **out_rgba, uint32_t *out_width,
                         uint32_t *out_height);
uint32_t aow_ilb_font_line_height(const aow_ilb_t *library);
bool aow_ilb_font_prepare(aow_ilb_t *library);
const aow_ilb_glyph_t *aow_ilb_font_glyph(const aow_ilb_t *library, unsigned char ch);
bool aow_ilb_font_measure(const aow_ilb_t *library, const char *text, int spacing,
                          aow_ilb_font_case_t case_mode, uint32_t *out_width);
bool aow_ilb_font_draw_rgba(const aow_ilb_t *library, const char *text, int spacing,
                            aow_ilb_font_case_t case_mode, uint8_t *rgba,
                            uint32_t width, uint32_t height, size_t stride,
                            int32_t x, int32_t y);

typedef struct aow_mld aow_mld_t;
typedef struct {
    uint16_t lang_id, sublang_id, code_page, extension;
    uint8_t options, charset;
    const char *iso_language, *iso_country;
    const char *name, *local_name;
    const char *metadata_a, *metadata_b, *metadata_e;
} aow_mld_language_t;

bool aow_mld_load(const void *data, size_t size, aow_mld_t **out);
bool aow_mld_load_file(const char *path, aow_mld_t **out);
void aow_mld_free(aow_mld_t *dictionary);
size_t aow_mld_language_count(const aow_mld_t *dictionary);
size_t aow_mld_entry_count(const aow_mld_t *dictionary);
const aow_mld_language_t *aow_mld_language_info(const aow_mld_t *dictionary,
                                                size_t language);
/* Borrowed UTF-8. Missing translations fall back to the supplied native text. */
const char *aow_mld_translate(const aow_mld_t *dictionary, size_t language,
                              const char *native);
const char *aow_mld_translate_ctx(const aow_mld_t *dictionary, size_t language,
                                  const char *native, const char *form,
                                  const char *component);

typedef struct {
    uint16_t format_tag, bits_per_sample, channels;
    uint32_t sample_rate;
    size_t frame_count;
    int16_t *samples; /* Owned native-endian, interleaved signed PCM16. */
} aow_wav_t;

bool aow_wav_decode(const void *data, size_t size, aow_wav_t *out);
bool aow_wav_load_file(const char *path, aow_wav_t *out);
void aow_wav_free(aow_wav_t *wav);

typedef struct {
    const char *key;
    const char *value;
} aow_png_text_t;

/* RGBA8 with a byte stride. Optional text is PNG tEXt (Latin-1). */
bool aow_png_encode_rgba(const uint8_t *rgba, uint32_t width, uint32_t height,
                         size_t stride, const aow_png_text_t *text,
                         size_t text_count, uint8_t **out_data, size_t *out_size);
bool aow_png_write_rgba(const char *path, const uint8_t *rgba, uint32_t width,
                        uint32_t height, size_t stride,
                        const aow_png_text_t *text, size_t text_count);

#endif
