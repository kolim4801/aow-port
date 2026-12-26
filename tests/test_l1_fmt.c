/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "fmt/aow_fmt.h"
#include "platform/aow_platform.h"

#include <ctype.h>
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
static const char *current_file;

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s:%d: %s failed (%s)\n", __func__, __LINE__, #expr, \
            current_file ? current_file : "synthetic"); \
    exit(EXIT_FAILURE); \
} } while (0)

/* Independent fixture writer. Only MLD uses big-endian fields. */
typedef struct {
    uint8_t data[8192];
    size_t size;
    bool big;
} fixture_t;

static void append(fixture_t *f, const void *data, size_t size)
{
    CHECK(size <= sizeof(f->data) - f->size);
    memcpy(f->data + f->size, data, size);
    f->size += size;
}

static void patch(fixture_t *f, size_t pos, uint32_t value, unsigned width)
{
    CHECK(pos <= f->size && width <= f->size - pos);
    for (unsigned i = 0; i < width; ++i)
        f->data[pos + (f->big ? width - i - 1 : i)] = (uint8_t)(value >> (8 * i));
}

static void put(fixture_t *f, uint32_t value, unsigned width)
{
    CHECK(width <= sizeof(f->data) - f->size);
    f->size += width;
    patch(f, f->size - width, value, width);
}

static void u8(fixture_t *f, uint8_t v) { put(f, v, 1); }
static void u16(fixture_t *f, uint16_t v) { put(f, v, 2); }
static void u32(fixture_t *f, uint32_t v) { put(f, v, 4); }

static void test_cfs(void)
{
    uint8_t input[32768] = {0};
    const unsigned levels[] = {0, 1, 6, 9};
    uint8_t *raw, *encoded;
    size_t n, size;
    input[8096] = 123;
    CHECK(aow_cfs_decompress(input, sizeof input, 0, &raw, &n));
    CHECK(raw != input && n == sizeof input && !memcmp(input, raw, n));
    aow_free(raw);
    CHECK(!aow_cfs_decompress(input, sizeof input, 1, &raw, &n));
    CHECK(!aow_cfs_decompress("CFS\0", 4, 0, &raw, &n));
    CHECK(!aow_cfs_compress(input, sizeof input, 10, &encoded, &size));
    for (size_t i = 0; i < COUNT(levels); ++i) {
        CHECK(aow_cfs_compress(input, sizeof input, levels[i], &encoded, &size));
        CHECK(aow_cfs_is_compressed(encoded, size) && encoded[4] == levels[i]);
        CHECK(aow_cfs_decompress(encoded, size, sizeof input, &raw, &n));
        CHECK(n == sizeof input && !memcmp(input, raw, n));
        aow_free(raw);
        CHECK(!aow_cfs_decompress(encoded, size, sizeof input - 1, &raw, &n));
        if (levels[i]) {
            CHECK(!aow_cfs_decompress(encoded, size - 1, 0, &raw, &n));
            encoded = aow_realloc(encoded, size + 1);
            CHECK(encoded);
            encoded[size] = 1;
            CHECK(!aow_cfs_decompress(encoded, size + 1, 0, &raw, &n));
        }
        aow_free(encoded);
    }
}

static void test_crc(const uint8_t *table, size_t size)
{
    aow_fmt_bytes_t view;
    uint8_t *frame;
    size_t length;
    CHECK(aow_pfs_wrap_crc(table, size, &frame, &length));
    CHECK(length == size + 8 && aow_pfs_verify_crc_file(frame, length, &view));
    CHECK(view.data == frame + 4 && view.size == size && !memcmp(view.data, table, size));
    frame[4] ^= 1;
    CHECK(!aow_pfs_verify_crc_file(frame, length, &view));
    aow_free(frame);

    fixture_t single = {0};
    u32(&single, 8);
    u32(&single, 42);
    append(&single, table, size);
    u32(&single, aow_crc32(single.data, single.size));
    CHECK(aow_pfs_verify_single_crc(single.data, single.size, &view));
    CHECK(view.data == single.data + 8 && view.size == size);
    single.data[8] ^= 1;
    CHECK(!aow_pfs_verify_single_crc(single.data, single.size, &view));
}

static void test_storage(void)
{
    const char lines[] = "one\r\n\ntwo\r\n";
    const int32_t aux[] = {INT32_MIN, 0, INT32_MAX};
    uint8_t large[255], bytes[3];
    memset(large, 0xab, sizeof large);
    aow_pfs_writer_t w;
    CHECK(aow_pfs_writer_init(&w));
    CHECK(aow_pfs_write_bool(&w, 1, true));
    CHECK(aow_pfs_write_u8(&w, 2, 255));
    CHECK(!aow_pfs_write_u8(&w, 2, 1));
    CHECK(aow_pfs_write_i8(&w, 3, -120));
    CHECK(aow_pfs_write_u16(&w, 4, 65534));
    CHECK(aow_pfs_write_i32(&w, 5, INT32_MIN));
    CHECK(aow_pfs_write_bool(&w, 6, false));
    CHECK(aow_pfs_write_string(&w, 7, "abc", 3));
    CHECK(aow_pfs_write_string(&w, 800, large, sizeof large));
    CHECK(aow_pfs_write_strings(&w, 8, lines, sizeof lines - 1));
    CHECK(!aow_pfs_write_strings_ex(&w, 9, lines, sizeof lines - 1, aux, 2));
    CHECK(aow_pfs_write_strings_ex(&w, 9, lines, sizeof lines - 1, aux, COUNT(aux)));
    CHECK(aow_pfs_write_raw_bytes(&w, 10, "a\0b", 3));
    CHECK(aow_pfs_write_child_object(&w, 11));
    CHECK(aow_pfs_write_children_list(&w, 12));
    CHECK(aow_pfs_write_created_object(&w, 0, 0));
    CHECK(aow_pfs_write_created_object(&w, 1, 0xf0000001));
    CHECK(aow_pfs_write_i32(&w, 7, -9));
    for (int i = 0; i < 3; ++i) CHECK(aow_pfs_writer_pop(&w));
    CHECK(!aow_pfs_writer_pop(&w));
    CHECK(aow_pfs_write_bool(&w, 13, true));
    uint8_t *data;
    size_t size;
    CHECK(aow_pfs_writer_finish(&w, &data, &size));
    CHECK((data[0] & 127) && (data[0] & 128));
    test_crc(data, size);
    aow_pfs_reader_t r;
    CHECK(aow_pfs_reader_init(&r, data, size));
    CHECK(aow_pfs_reader_count(&r) == 12);
    CHECK(aow_pfs_dump_table(&r, stdout));
    bool present;
    uint8_t b;
    int8_t sb;
    uint16_t word;
    int32_t number;
    CHECK(aow_pfs_read_bool(&r, 1, &present) && present);
    CHECK(aow_pfs_read_bool(&r, 6, &present) && !present);
    CHECK(aow_pfs_read_bool(&r, 13, &present) && present);
    CHECK(aow_pfs_read_u8(&r, 2, &b) && b == 255);
    CHECK(aow_pfs_read_i8(&r, 3, &sb) && sb == -120);
    CHECK(aow_pfs_read_u16(&r, 4, &word) && word == 65534);
    CHECK(aow_pfs_read_i32(&r, 5, &number) && number == INT32_MIN);
    CHECK(aow_pfs_read_i32(&r, 99, &number) && !number);
    CHECK(!aow_pfs_read_u16(&r, 2, &word));
    aow_fmt_bytes_t view;
    CHECK(aow_pfs_read_string(&r, 7, &view) && view.size == 3 && !memcmp(view.data, "abc", 3));
    CHECK(aow_pfs_read_string(&r, 800, &view) && view.size == sizeof large);
    CHECK(!memcmp(view.data, large, sizeof large));
    CHECK(aow_pfs_read_strings(&r, 8, &view) && view.size == sizeof lines - 1);
    CHECK(!memcmp(view.data, lines, view.size));
    int32_t *values;
    size_t count;
    CHECK(aow_pfs_read_strings_ex(&r, 9, &view, &values, &count));
    CHECK(count == COUNT(aux) && !memcmp(values, aux, sizeof aux));
    aow_free(values);
    CHECK(aow_pfs_read_raw_bytes(&r, 10, bytes, 3) && !memcmp(bytes, "a\0b", 3));
    CHECK(aow_pfs_read_child_object(&r, 11, &present) && present);
    CHECK(aow_pfs_read_children_list(&r, 12, &present) && present);
    uint32_t id;
    CHECK(aow_pfs_read_created_object(&r, 0, &id) && !id && r.depth == 3);
    CHECK(aow_pfs_read_created_object(&r, 1, &id) && id == 0xf0000001);
    CHECK(aow_pfs_read_i32(&r, 7, &number) && number == -9);
    for (int i = 0; i < 3; ++i) CHECK(aow_pfs_reader_pop(&r));

    aow_writer_t stream = {0};
    CHECK(aow_pfs_write_object_stream(&stream, NULL));
    CHECK(aow_pfs_write_object_stream(&stream, &w));
    aow_reader_t source;
    aow_reader_init(&source, stream.data, stream.size - 1);
    CHECK(aow_pfs_read_object_stream(&r, &source, &present) && !present);
    CHECK(!aow_pfs_read_object_stream(&r, &source, &present) && source.pos == 4);
    source.size = stream.size;
    CHECK(aow_pfs_read_object_stream(&r, &source, &present) && present);
    CHECK(source.pos == stream.size && aow_pfs_read_u8(&r, 2, &b) && b == 255);
    aow_pfs_reader_destroy(&r);
    aow_writer_destroy(&stream);
    aow_pfs_writer_destroy(&w);
    aow_free(data);

    const uint8_t duplicate[] = {2, 3, 0, 3, 0};
    const uint8_t high[] = {1, 255, 0};
    const uint8_t invalid[] = {1, 1, 1};
    CHECK(aow_pfs_validate_table(high, sizeof high));
    CHECK(!aow_pfs_validate_table(duplicate, sizeof duplicate));
    CHECK(!aow_pfs_validate_table(invalid, sizeof invalid));
    CHECK(!aow_pfs_validate_table(high, sizeof high - 1));
    CHECK(!aow_pfs_validate_table("\x80\0\0\1\0", 5));
}

static void palette(fixture_t *f, uint8_t red)
{
    u32(f, AOW_ILB_PIXEL_RGBX);
    for (unsigned i = 0; i < 256; ++i) {
        u8(f, red);
        u8(f, (uint8_t)i);
        u8(f, 99);
        u8(f, 0);
    }
}

static void ilb_header(fixture_t *f, unsigned version)
{
    append(f, "\004ILB\0\0\0\0", 8);
    u32(f, version);
    u32(f, version == 0x40800000 ? 24 : 16);
    if (version == 0x40800000) {
        u32(f, 0);
        u32(f, 0);
    }
}

static void image_header(fixture_t *f, uint32_t type, uint32_t width,
                         uint32_t size, uint32_t shift, uint32_t offset)
{
    u32(f, type);
    u8(f, 3);
    u32(f, 1);
    u8(f, 'x');
    u32(f, width);
    u32(f, 1);
    u32(f, shift);
    u32(f, 0);
    u32(f, 0);
    u8(f, 0);
    u32(f, size);
    u32(f, offset);
    u32(f, width + shift);
    u32(f, 1);
    u32(f, 0);
    u32(f, 0);
}

static void crop(fixture_t *f, uint32_t width, uint32_t x)
{
    u32(f, width);
    u32(f, 1);
    u32(f, x);
    u32(f, 0);
}

static void picture(fixture_t *f, uint32_t type, uint32_t format, uint16_t color)
{
    image_header(f, type, 1, 2, 0, UINT32_MAX);
    u32(f, format);
    u16(f, color);
}

static void check_pixels(const aow_ilb_t *lib, uint32_t index,
                         uint32_t width, const uint8_t *expected)
{
    uint8_t *pixels;
    uint32_t w, h;
    CHECK(aow_ilb_decode_rgba(lib, index, &pixels, &w, &h));
    CHECK(w == width && h == 1 && !memcmp(pixels, expected, (size_t)w * 4));
    aow_free(pixels);
}

static void test_old_ilb(void)
{
    const uint32_t versions[] = {0x3fc00000, 0x40000000, 0x40400000};
    const uint8_t red[] = {255, 0, 0, 255};
    for (unsigned i = 0; i < COUNT(versions); ++i) {
        fixture_t f = {0};
        ilb_header(&f, versions[i]);
        if (i) u32(&f, 0);
        u32(&f, i == 2 ? 0 : 1);
        u32(&f, AOW_ILB_CLASS_PICTURE16);
        u8(&f, 0);
        u32(&f, 0);
        u32(&f, 1);
        u32(&f, 1);
        for (int j = 0; j < 3; ++j) u32(&f, 0);
        u8(&f, 0);
        u32(&f, 2);
        u32(&f, AOW_ILB_PIXEL_RGB565);
        u16(&f, 0xf800);
        if (i) u32(&f, UINT32_MAX);
        if (i == 2) u32(&f, UINT32_MAX);
        aow_ilb_t lib;
        CHECK(aow_ilb_load(f.data, f.size, &lib));
        CHECK(lib.slot_count == 1);
        check_pixels(&lib, 0, 1, red);
        aow_ilb_free(&lib);
    }
}

static void test_fonts(const aow_ilb_t *lib)
{
    CHECK(aow_ilb_font_line_height(lib) == 1);
    uint32_t width;
    CHECK(aow_ilb_font_measure(lib, "A?", 2, AOW_ILB_FONT_NORMAL, &width) && width == 10);
    CHECK(aow_ilb_font_measure(lib, "a", 1, AOW_ILB_FONT_UPPERCASE, &width) && width == 2);
    CHECK(aow_ilb_font_measure(lib, "A", 1, AOW_ILB_FONT_LOWERCASE, &width) && width == 3);
    uint8_t dst[32] = {0};
    CHECK(aow_ilb_font_draw_rgba(lib, "?B", 1, AOW_ILB_FONT_NORMAL, dst, 8, 1, 32, 0, 0));
    CHECK(dst[24] == 255 && dst[27] == 255 && !dst[3]);
    CHECK(aow_ilb_font_draw_rgba(lib, "a", 0, AOW_ILB_FONT_UPPERCASE, dst, 8, 1, 32, 0, 0));
    CHECK(dst[0] == 255 && dst[3] == 255);
    CHECK(aow_ilb_font_draw_rgba(lib, "A", 0, AOW_ILB_FONT_LOWERCASE, dst, 8, 1, 32, 2, 0));
    CHECK(dst[8] == 42 && dst[9] == 7 && dst[11] == 255 && !dst[15]);
}

static void test_ilb(void)
{
    fixture_t f = {0};
    ilb_header(&f, 0x40800000);
    u32(&f, 1);
    palette(&f, 11);
    u32(&f, 1);
    image_header(&f, 1, 1, 1, 0, 0);
    u8(&f, 0);
    u32(&f, 0);
    u32(&f, UINT32_MAX);
    u32(&f, 'a');
    image_header(&f, 2, 2, 7, 0, UINT32_MAX);
    u8(&f, 1);
    palette(&f, 42);
    crop(&f, 2, 0);
    u32(&f, 0);
    u32(&f, 0);
    size_t rle8 = f.size;
    u32(&f, 7);
    u8(&f, 7);
    u8(&f, 0);
    u8(&f, 1);
    u32(&f, UINT32_MAX);
    u32(&f, 'A');
    picture(&f, 0x10, AOW_ILB_PIXEL_RGB565, 0xf800);
    u32(&f, UINT32_MAX);
    u32(&f, 0x10);
    picture(&f, 0x10, AOW_ILB_PIXEL_RGB555, 0x4210);
    u32(&f, UINT32_MAX);
    size_t rle16 = 0;
    for (unsigned type = 0x11; type <= 0x12; ++type) {
        u32(&f, type);
        image_header(&f, type, 2, 12, 0, UINT32_MAX);
        u32(&f, AOW_ILB_PIXEL_RGB565);
        crop(&f, 2, 0);
        u32(&f, 0);
        u32(&f, 0);
        rle16 = f.size;
        u32(&f, 10);
        u16(&f, 0x0400);
        u16(&f, 0);
        u16(&f, 2);
        u16(&f, 0);
        u32(&f, UINT32_MAX);
    }
    for (unsigned type = 0x13; type <= 0x14; ++type) {
        u32(&f, type);
        image_header(&f, type, 2, 4, 0, UINT32_MAX);
        crop(&f, 2, 0);
        u32(&f, 0x80000000);
        u32(&f, UINT32_MAX);
    }
    u32(&f, 0x15);
    picture(&f, 0x15, AOW_ILB_PIXEL_RGB565, 31);
    u32(&f, UINT32_MAX);
    u32(&f, 0x16);
    image_header(&f, 0x16, 3, 4, 1, UINT32_MAX);
    u32(&f, AOW_ILB_PIXEL_RGB565);
    crop(&f, 2, 1);
    u32(&f, 0x1234);
    u16(&f, 31);
    u16(&f, 0x1234);
    u32(&f, UINT32_MAX);
    u32(&f, 0x100);
    u32(&f, 0x100);
    picture(&f, 0x10, AOW_ILB_PIXEL_RGB565, 0xf800);
    u32(&f, 0x100);
    picture(&f, 0x15, AOW_ILB_PIXEL_RGB565, 31);
    u32(&f, 0);
    u32(&f, 0);
    u32(&f, UINT32_MAX);
    u32(&f, 'B');
    u32(&f, 0);
    size_t alias = f.size;
    u32(&f, 'A');
    u32(&f, 'C');
    u32(&f, 0);
    u32(&f, 'B');
    u32(&f, UINT32_MAX);
    patch(&f, 16, (uint32_t)f.size, 4);
    u8(&f, 7);
    patch(&f, 20, (uint32_t)f.size, 4);

    aow_ilb_t lib;
    CHECK(aow_ilb_load(f.data, f.size, &lib));
    CHECK(lib.version == AOW_ILB_VERSION_4_0 && lib.slot_count == 13);
    CHECK(aow_ilb_resolve_slot(&lib, 'C') == aow_ilb_resolve_slot(&lib, 'A'));
    check_pixels(&lib, 1, 1, (uint8_t[]){11,7,99,255});
    check_pixels(&lib, 'a', 2, (uint8_t[]){42,7,99,255, 0,0,0,0});
    check_pixels(&lib, 'C', 1, (uint8_t[]){255,0,0,255});
    check_pixels(&lib, 0x10, 1, (uint8_t[]){132,132,132,255});
    check_pixels(&lib, 0x11, 2, (uint8_t[]){0,130,0,255, 0,0,0,0});
    check_pixels(&lib, 0x12, 2, (uint8_t[]){0,130,0,128, 0,0,0,0});
    check_pixels(&lib, 0x13, 2, (uint8_t[]){255,255,255,255, 0,0,0,0});
    check_pixels(&lib, 0x14, 2, (uint8_t[]){0,0,0,128, 0,0,0,0});
    check_pixels(&lib, 0x15, 1, (uint8_t[]){0,0,255,128});
    check_pixels(&lib, 0x16, 4, (uint8_t[]){0,0,0,0, 0,0,0,0, 0,0,255,255, 0,0,0,0});
    check_pixels(&lib, 0x100, 1, (uint8_t[]){127,0,128,255});
    test_fonts(&lib);
    aow_ilb_free(&lib);
    f.data[alias] = 'C';
    CHECK(!aow_ilb_load(f.data, f.size, &lib));
    f.data[alias] = 'A';
    f.data[rle8 + 6] = 0;
    CHECK(!aow_ilb_load(f.data, f.size, &lib));
    f.data[rle8 + 6] = 1;
    f.data[rle16 + 8] = 3;
    CHECK(!aow_ilb_load(f.data, f.size, &lib));
    f.data[rle16 + 8] = 2;
    f.data[rle16] = 9;
    CHECK(!aow_ilb_load(f.data, f.size, &lib));
    CHECK(!aow_ilb_load(f.data, rle16 + 6, &lib));
    test_old_ilb();
}

static void mld_text(fixture_t *f, unsigned width, const char *s)
{
    u16(f, (uint16_t)strlen(s));
    while (*s) put(f, (unsigned char)*s++, width);
}

static void mld_section(fixture_t *f, size_t field, uint16_t count)
{
    patch(f, field, count, 2);
    patch(f, field + 2, (uint32_t)f->size, 4);
}

static void mld_record(fixture_t *f, unsigned version, unsigned width, bool locale)
{
    size_t start = f->size;
    if (version == 3) u16(f, 0);
    for (unsigned i = 0; i < 2; ++i) {
        u16(f, i ? 1 : 9);
        if (version >= 2) {
            put(f, i ? 'U' : 'e', width);
            put(f, i ? 'S' : 'n', width);
        }
    }
    if (!locale) {
        mld_text(f, width, "A");
        if (version >= 2) mld_text(f, width, "B");
    }
    if (version == 3) u16(f, 12);
    u16(f, 1252);
    u8(f, 0);
    if (locale) {
        for (int i = 0; i < 6; ++i) mld_text(f, width, "locale");
        u8(f, 1);
        mld_text(f, width, "$");
        put(f, 0, 3);
        put(f, ',', width);
        put(f, '.', width);
        put(f, '/', width);
        mld_text(f, width, "dd");
        mld_text(f, width, "yyyy");
        put(f, ':', width);
        mld_text(f, width, "AM");
        mld_text(f, width, "PM");
        for (int i = 0; i < 7; ++i) u8(f, 0);
        for (int i = 0; i < 38; ++i) mld_text(f, width, "day");
    } else {
        mld_text(f, width, "English");
        mld_text(f, width, "Local");
        mld_text(f, width, "");
        u8(f, 0);
    }
    if (version == 3) {
        u8(f, 0xaa);
        patch(f, start, (uint32_t)(f->size - start), 2);
    }
}

static void mld_case(unsigned version, unsigned width, bool big, unsigned mode)
{
    fixture_t f = {.size = 42, .big = big};
    memcpy(f.data, "MLD", 3);
    f.data[3] = (uint8_t)version;
    f.data[4] = !big;
    f.data[version == 1 ? 7 : 5] = width == 1;
    f.data[6] = (uint8_t)mode;
    mld_section(&f, 12, 2);
    mld_record(&f, version, width, false);
    mld_record(&f, version, width, false);
    mld_section(&f, 18, 3);
    size_t translation = 0;
    for (int i = 0; i < 3; ++i) {
        mld_text(&f, width, i == 1 ? "empty" : "key");
        if (mode == 1 || mode == 3) mld_text(&f, width, i ? "" : "form");
        if (mode == 1 || mode == 2) mld_text(&f, width, i ? "" : "component");
        if (i) {
            mld_text(&f, width, i == 1 ? "" : "plain");
        } else {
            translation = f.size;
            if (width == 1) mld_text(&f, width, "\x80");
            else {
                u16(&f, 2);
                u16(&f, 0xd83d);
                u16(&f, 0xde00);
            }
        }
    }
    mld_section(&f, 24, 1);
    mld_record(&f, version, width, true);
    if (version > 1) {
        size_t start = f.size;
        mld_section(&f, 30, 0);
        mld_text(&f, width, "description");
        mld_text(&f, width, "owner");
        u16(&f, 1);
        mld_text(&f, width, "user");
        u8(&f, 29);
        u8(&f, 2);
        u16(&f, 2024);
        u8(&f, 23);
        u8(&f, 59);
        u8(&f, 58);
        patch(&f, 30, (uint32_t)(f.size - start), 2);
    }
    aow_mld_t *d;
    CHECK(aow_mld_load(f.data, f.size, &d));
    CHECK(aow_mld_language_count(d) == 2 && aow_mld_entry_count(d) == 3);
    const aow_mld_language_t *lang = aow_mld_language_info(d, 1);
    CHECK(lang && lang->code_page == 1252 && !strcmp(lang->name, "English"));
    CHECK(!strcmp(lang->iso_language, version == 1 ? "" : "en"));
    const char *expected = width == 1 ? "\xe2\x82\xac" : "\xf0\x9f\x98\x80";
    CHECK(!strcmp(aow_mld_translate_ctx(d, 1, "key", "form", "component"), expected));
    CHECK(!strcmp(aow_mld_translate(d, 1, "key"), mode ? "plain" : expected));
    CHECK(!strcmp(aow_mld_translate(d, 0, "key"), "key"));
    CHECK(!strcmp(aow_mld_translate(d, 2, "key"), "key"));
    CHECK(!strcmp(aow_mld_translate(d, 1, "empty"), "empty"));
    CHECK(!strcmp(aow_mld_translate(d, 1, "missing"), "missing"));
    if (mode) CHECK(!strcmp(aow_mld_translate_ctx(d, 1, "key", "x", "y"), "key"));
    aow_mld_free(d);
    CHECK(!aow_mld_load(f.data, f.size - 1, &d));
    if (version > 1) {
        f.data[7] = 1;
        CHECK(!aow_mld_load(f.data, f.size, &d));
        f.data[7] = 0;
    }
    patch(&f, translation, UINT16_MAX, 2);
    CHECK(!aow_mld_load(f.data, f.size, &d));
}

static void test_mld(void)
{
    for (unsigned v = 1; v <= 3; ++v)
        for (unsigned mode = 0; mode < 4; ++mode) {
            mld_case(v, 1, false, mode);
            mld_case(v, 2, false, mode);
            mld_case(v, 2, true, mode);
        }
}

static void wav_case(uint16_t tag, uint16_t channels, uint16_t bits,
                     const uint8_t *input, size_t size, const int16_t *expected)
{
    fixture_t f = {0};
    append(&f, "RIFF", 4);
    u32(&f, 0);
    append(&f, "WAVEJUNK", 8);
    u32(&f, 3);
    append(&f, "odd\0fmt ", 8);
    u32(&f, 16);
    u16(&f, tag);
    size_t channel_pos = f.size;
    u16(&f, channels);
    u32(&f, 22050);
    uint16_t align = (uint16_t)(channels * bits / 8);
    u32(&f, 22050u * align);
    u16(&f, align);
    u16(&f, bits);
    append(&f, "data", 4);
    u32(&f, (uint32_t)size);
    append(&f, input, size);
    if (size % 2) u8(&f, 0);
    patch(&f, 4, (uint32_t)f.size - 8, 4);
    aow_wav_t wav;
    CHECK(aow_wav_decode(f.data, f.size, &wav));
    CHECK(wav.format_tag == tag && wav.channels == channels && wav.bits_per_sample == bits);
    CHECK(wav.sample_rate == 22050 && wav.frame_count == size / align);
    CHECK(!memcmp(wav.samples, expected, wav.frame_count * channels * sizeof(int16_t)));
    aow_wav_free(&wav);
    CHECK(!aow_wav_decode(f.data, f.size - 1, &wav));
    patch(&f, channel_pos, 0, 2);
    CHECK(!aow_wav_decode(f.data, f.size, &wav));
    patch(&f, channel_pos, channels, 2);
    patch(&f, 16, UINT32_MAX, 4);
    CHECK(!aow_wav_decode(f.data, f.size, &wav));
}

static void test_wav(void)
{
    wav_case(1, 1, 8, (uint8_t[]){0,128,255}, 3, (int16_t[]){-32768,0,32512});
    wav_case(1, 2, 16, (uint8_t[]){0,128,255,127,255,255,1,0}, 8,
             (int16_t[]){-32768,32767,-1,1});
    wav_case(7, 2, 8, (uint8_t[]){0,128,127,255}, 4, (int16_t[]){-32124,32124,0,0});
}

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static void test_png(void)
{
    const uint8_t pixels[] = {1,2,3,4, 5,6,7,8, 99,99, 9,10,11,12, 13,14,15,16};
    const aow_png_text_t text = {"Slot", "42"};
    uint8_t *png, *disk;
    size_t size, disk_size;
    CHECK(aow_png_encode_rgba(pixels, 2, 2, 10, &text, 1, &png, &size));
    char path[128];
    snprintf(path, sizeof path, "/srv/storage/tmp/aow-l1-%" PRIu64 ".png", aow_time_ns());
    CHECK(!aow_path_exists(path));
    bool written = aow_png_write_rgba(path, pixels, 2, 2, 10, &text, 1);
    bool read_ok = written && aow_file_read_all(path, 0, &disk, &disk_size);
    CHECK(aow_file_remove(path));
    CHECK(read_ok && size == disk_size && !memcmp(png, disk, size));
    aow_free(disk);
    CHECK(size >= 8 && !memcmp(png, "\x89PNG\r\n\x1a\n", 8));
    bool header = false, metadata = false, end = false;
    fixture_t idat = {0};
    for (size_t pos = 8; pos < size;) {
        CHECK(size - pos >= 12);
        size_t n = be32(png + pos);
        CHECK(n <= size - pos - 12);
        const uint8_t *type = png + pos + 4, *body = type + 4;
        CHECK(n <= UINT32_MAX - 4 && crc32(0, type, (uInt)n + 4) == be32(body + n));
        if (!memcmp(type, "IHDR", 4)) {
            CHECK(pos == 8 && n == 13 && be32(body) == 2 && be32(body + 4) == 2);
            CHECK(body[8] == 8 && body[9] == 6);
            header = true;
        } else if (!memcmp(type, "tEXt", 4)) {
            CHECK(n == 7 && !memcmp(body, "Slot\0" "42", 7));
            metadata = true;
        } else if (!memcmp(type, "IDAT", 4)) {
            append(&idat, body, n);
        } else if (!memcmp(type, "IEND", 4)) {
            CHECK(n == 0 && pos + 12 == size);
            end = true;
        }
        pos += 12 + n;
    }
    CHECK(header && metadata && end && idat.size);
    uint8_t rows[18];
    uLongf length = sizeof rows;
    CHECK(uncompress(rows, &length, idat.data, idat.size) == Z_OK && length == sizeof rows);
    CHECK(!rows[0] && !rows[9] && !memcmp(rows + 1, pixels, 8) &&
          !memcmp(rows + 10, pixels + 10, 8));
    aow_free(png);
}

enum format { ILB, MLD, WAV, HSM, CSM, HSS, PFS, CAM, FORMAT_COUNT };
static const char *const extensions[] = {"ilb","mld","wav","hsm","csm","hss","pfs","cam"};

typedef struct {
    size_t files[FORMAT_COUNT], slots, rendered, images, rows, lookups;
    size_t versions[41], classes[AOW_ILB_CLASS_NODE + 1];
    size_t pcm, mulaw, framed, raw, stubs;
} corpus_t;

static void count_image(corpus_t *stats, const aow_ilb_image_t *image)
{
    CHECK(image->class_id > 0 && image->class_id <= AOW_ILB_CLASS_NODE);
    ++stats->images;
    ++stats->classes[image->class_id];
    for (size_t i = 0; i < image->child_count; ++i)
        count_image(stats, &image->children[i]);
}

static void corpus_ilb(const char *path, corpus_t *stats)
{
    aow_ilb_t lib;
    CHECK(aow_ilb_load_file(path, &lib));
    CHECK(lib.version == AOW_ILB_VERSION_3_0 || lib.version == AOW_ILB_VERSION_4_0);
    ++stats->versions[lib.version];
    stats->slots += lib.slot_count;
    for (size_t i = 0; i < lib.slot_count; ++i) {
        const aow_ilb_slot_t *slot = &lib.slots[i];
        if (slot->image.class_id) count_image(stats, &slot->image);
        CHECK(aow_ilb_resolve_slot(&lib, slot->index));
        uint8_t *rgba;
        uint32_t width, height;
        CHECK(aow_ilb_decode_rgba(&lib, slot->index, &rgba, &width, &height));
        CHECK(rgba && width && height);
        aow_free(rgba);
        ++stats->rendered;
    }
    aow_ilb_free(&lib);
}

/* Sample a shipped ANSI row without embedding dictionary text in the test. */
static void corpus_mld(const char *path, corpus_t *stats)
{
    aow_mld_t *d;
    CHECK(aow_mld_load_file(path, &d) && aow_mld_language_count(d) == 6);
    size_t entries = aow_mld_entry_count(d);
    stats->rows += entries;
    uint8_t *data;
    size_t size;
    CHECK(aow_file_read_all(path, 0, &data, &size));
    aow_reader_t r;
    aow_reader_init(&r, data, size);
    uint32_t offset;
    CHECK(aow_reader_seek(&r, 20) && aow_reader_read_u32(&r, &offset));
    CHECK(aow_reader_seek(&r, offset));
    for (size_t i = 0; i < entries; ++i) {
        char fields[8][128];
        bool usable = true;
        for (size_t j = 0; j < COUNT(fields); ++j) {
            uint16_t n;
            CHECK(aow_reader_read_u16(&r, &n));
            if (n >= sizeof fields[j]) {
                CHECK(aow_reader_skip(&r, n));
                usable = false;
                continue;
            }
            CHECK(aow_reader_read_bytes(&r, fields[j], n));
            fields[j][n] = 0;
            for (size_t k = 0; k < n; ++k)
                if (!fields[j][k] || (unsigned char)fields[j][k] > 127) usable = false;
        }
        if (!usable || !fields[0][0]) continue;
        CHECK(aow_mld_translate(d, 1, fields[0]) != NULL);
        for (size_t lang = 1; lang < 6; ++lang) {
            const char *value = fields[lang + 2];
            if (!*value || !strcmp(value, fields[0])) continue;
            const char *result = aow_mld_translate_ctx(d, lang, fields[0], fields[1], fields[2]);
            CHECK(result && !strcmp(result, value));
            ++stats->lookups;
            break;
        }
        if (stats->lookups) break;
    }
    aow_free(data);
    aow_mld_free(d);
}

static void corpus_storage(const char *path, enum format kind, corpus_t *stats)
{
    uint8_t *data;
    size_t size;
    CHECK(aow_file_read_all(path, 0, &data, &size));
    aow_fmt_bytes_t view = {data, size};
    if (kind == PFS) {
        if (size == 5) {
            CHECK(!memcmp(data, "\0\0\0\0\0", 5));
            ++stats->stubs;
        } else if (size >= 4 && !memcmp(data, "\x1c\xdf\x44\x21", 4)) {
            CHECK(aow_pfs_verify_crc_file(data, size, &view));
            ++stats->framed;
        } else {
            CHECK(size >= 3 && !memcmp(data, "\1\0\0", 3));
            ++stats->raw;
        }
    } else if (kind == HSS) {
        CHECK(aow_pfs_verify_single_crc(data, size, &view) && view.data == data + 52);
    } else {
        bool compressed = aow_cfs_is_compressed(data, size);
        CHECK(kind == CAM || compressed);
        if (compressed) {
            uint8_t *decoded;
            size_t length;
            CHECK(aow_cfs_decompress(data, size, 0, &decoded, &length));
            aow_free(data);
            data = decoded;
            view = (aow_fmt_bytes_t){decoded, length};
        }
        if (kind != CAM) {
            CHECK(view.size > 16 && !memcmp(view.data, "\x10\0\0\0HSM\0", 8));
            view.data += 16;
            view.size -= 16;
        }
    }
    aow_pfs_reader_t reader;
    CHECK(aow_pfs_reader_init(&reader, view.data, view.size));
    CHECK(aow_pfs_reader_count(&reader) == (kind == PFS && size == 5 ? 0u : 1u));
    aow_pfs_reader_destroy(&reader);
    aow_free(data);
}

static void walk_corpus(const char *dir, corpus_t *stats, unsigned depth)
{
    aow_dir_list_t list;
    current_file = dir;
    CHECK(depth < 128 && aow_dir_list(dir, &list));
    for (size_t i = 0; i < list.count; ++i) {
        const aow_dir_entry_t *entry = &list.items[i];
        enum format kind = FORMAT_COUNT;
        if (!entry->is_dir) {
            const char *dot = strrchr(entry->name, '.');
            if (!dot || strlen(dot + 1) != 3) continue;
            char ext[4] = {0};
            for (size_t j = 0; j < 3; ++j)
                ext[j] = (char)tolower((unsigned char)dot[j + 1]);
            for (unsigned j = 0; j < FORMAT_COUNT; ++j)
                if (!strcmp(ext, extensions[j])) kind = (enum format)j;
            if (kind == FORMAT_COUNT) continue;
            ++stats->files[kind];
        }
        char *path = aow_path_join(dir, entry->name);
        CHECK(path);
        current_file = path;
        if (entry->is_dir) walk_corpus(path, stats, depth + 1);
        else if (kind == ILB) corpus_ilb(path, stats);
        else if (kind == MLD) corpus_mld(path, stats);
        else if (kind == WAV) {
            aow_wav_t wav;
            CHECK(aow_wav_load_file(path, &wav));
            CHECK(wav.samples && wav.frame_count);
            if (wav.format_tag == 1) ++stats->pcm;
            else {
                CHECK(wav.format_tag == 7);
                ++stats->mulaw;
            }
            aow_wav_free(&wav);
        } else corpus_storage(path, kind, stats);
        current_file = dir;
        aow_free(path);
    }
    aow_dir_list_free(&list);
}

static void test_corpus(const char *root)
{
    corpus_t stats = {0};
    walk_corpus(root, &stats, 0);
    const size_t expected[] = {538,8,216,82,41,1,12,2};
    for (unsigned i = 0; i < FORMAT_COUNT; ++i) {
        printf("%s=%zu ", extensions[i], stats.files[i]);
        CHECK(stats.files[i] == expected[i]);
    }
    printf("\nILB slots=%zu rendered=%zu records=%zu v1.5=%zu v2.0=%zu v3.0=%zu v4.0=%zu\n",
           stats.slots, stats.rendered, stats.images, stats.versions[15], stats.versions[20],
           stats.versions[30], stats.versions[40]);
    const unsigned classes[] = {1,2,0x10,0x11,0x12,0x13,0x14,0x15,0x16,0x100};
    for (size_t i = 0; i < COUNT(classes); ++i)
        printf("0x%02x=%zu ", classes[i], stats.classes[classes[i]]);
    printf("\nMLD rows=%zu WAV tag1=%zu tag7=%zu PFS framed=%zu raw=%zu stub=%zu\n",
           stats.rows, stats.pcm, stats.mulaw, stats.framed, stats.raw, stats.stubs);
    CHECK(stats.slots == 23209 && stats.rendered == stats.slots && stats.images == 24187);
    CHECK(stats.versions[30] == 3 && stats.versions[40] == 535);
    CHECK(stats.rows == 6683 && stats.lookups > 0);
    CHECK(stats.pcm == 215 && stats.mulaw == 1);
    CHECK(stats.framed == 9 && stats.raw == 2 && stats.stubs == 1);
    current_file = NULL;
    puts("Owner corpus passed (0 failures)");
}

int main(void)
{
    test_cfs();
    test_storage();
    test_ilb();
    test_mld();
    test_wav();
    test_png();
    puts("Synthetic format tests passed");
    const char *dir = getenv("AOW_DATA_DIR");
    if (dir && *dir) test_corpus(dir);
    return EXIT_SUCCESS;
}
