/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aow_core.h"

#include <float.h>
#include <string.h>

_Static_assert(sizeof(float) == sizeof(uint32_t) && FLT_RADIX == 2 &&
               FLT_MANT_DIG == 24 && FLT_MAX_EXP == 128,
               "Streams require binary32 float");
_Static_assert(sizeof(double) == sizeof(uint64_t) && FLT_RADIX == 2 &&
               DBL_MANT_DIG == 53 && DBL_MAX_EXP == 1024,
               "Streams require binary64 double");

void aow_reader_init(aow_reader_t *reader, const void *data, size_t size)
{
    *reader = (aow_reader_t){ .data = data, .size = size };
}

size_t aow_reader_tell(const aow_reader_t *reader)
{
    return reader->pos;
}

size_t aow_reader_size(const aow_reader_t *reader)
{
    return reader->size;
}

size_t aow_reader_remaining(const aow_reader_t *reader)
{
    return reader->pos <= reader->size ? reader->size - reader->pos : 0;
}

bool aow_reader_error(const aow_reader_t *reader)
{
    return reader->error;
}

static bool reader_check(aow_reader_t *reader, size_t needed, bool valid)
{
    if (reader->error || !valid || reader->pos > reader->size ||
        reader->size - reader->pos < needed || (needed != 0 && !reader->data)) {
        reader->error = true;
        return false;
    }
    return true;
}

bool aow_reader_seek(aow_reader_t *reader, size_t offset)
{
    if (!reader_check(reader, 0, offset <= reader->size))
        return false;
    reader->pos = offset;
    return true;
}

bool aow_reader_skip(aow_reader_t *reader, size_t size)
{
    if (!reader_check(reader, size, true))
        return false;
    reader->pos += size;
    return true;
}

static uint64_t reader_read_le(aow_reader_t *reader, size_t size)
{
    uint64_t value = 0;
    for (size_t i = 0; i < size; ++i)
        value |= (uint64_t)reader->data[reader->pos + i] << (8 * i);
    reader->pos += size;
    return value;
}

bool aow_reader_read_u8(aow_reader_t *reader, uint8_t *out)
{
    if (!reader_check(reader, sizeof *out, out != NULL))
        return false;
    *out = (uint8_t)reader_read_le(reader, sizeof *out);
    return true;
}

/* Exact-width signed types in C11 use two's-complement representation. */
bool aow_reader_read_i8(aow_reader_t *reader, int8_t *out)
{
    if (!reader_check(reader, sizeof *out, out != NULL))
        return false;
    uint8_t bits = (uint8_t)reader_read_le(reader, sizeof *out);
    memcpy(out, &bits, sizeof bits);
    return true;
}

bool aow_reader_read_u16(aow_reader_t *reader, uint16_t *out)
{
    if (!reader_check(reader, sizeof *out, out != NULL))
        return false;
    *out = (uint16_t)reader_read_le(reader, sizeof *out);
    return true;
}

bool aow_reader_read_i16(aow_reader_t *reader, int16_t *out)
{
    if (!reader_check(reader, sizeof *out, out != NULL))
        return false;
    uint16_t bits = (uint16_t)reader_read_le(reader, sizeof *out);
    memcpy(out, &bits, sizeof bits);
    return true;
}

bool aow_reader_read_u32(aow_reader_t *reader, uint32_t *out)
{
    if (!reader_check(reader, sizeof *out, out != NULL))
        return false;
    *out = (uint32_t)reader_read_le(reader, sizeof *out);
    return true;
}

bool aow_reader_read_i32(aow_reader_t *reader, int32_t *out)
{
    if (!reader_check(reader, sizeof *out, out != NULL))
        return false;
    uint32_t bits = (uint32_t)reader_read_le(reader, sizeof *out);
    memcpy(out, &bits, sizeof bits);
    return true;
}

bool aow_reader_read_u64(aow_reader_t *reader, uint64_t *out)
{
    if (!reader_check(reader, sizeof *out, out != NULL))
        return false;
    *out = (uint64_t)reader_read_le(reader, sizeof *out);
    return true;
}

bool aow_reader_read_i64(aow_reader_t *reader, int64_t *out)
{
    if (!reader_check(reader, sizeof *out, out != NULL))
        return false;
    uint64_t bits = (uint64_t)reader_read_le(reader, sizeof *out);
    memcpy(out, &bits, sizeof bits);
    return true;
}

bool aow_reader_read_f32(aow_reader_t *reader, float *out)
{
    if (!reader_check(reader, sizeof(uint32_t), out != NULL))
        return false;
    uint32_t bits = (uint32_t)reader_read_le(reader, sizeof bits);
    memcpy(out, &bits, sizeof bits);
    return true;
}

bool aow_reader_read_f64(aow_reader_t *reader, double *out)
{
    if (!reader_check(reader, sizeof(uint64_t), out != NULL))
        return false;
    uint64_t bits = reader_read_le(reader, sizeof bits);
    memcpy(out, &bits, sizeof bits);
    return true;
}

bool aow_reader_read_bytes(aow_reader_t *reader, void *out, size_t size)
{
    if (!reader_check(reader, size, size == 0 || out != NULL))
        return false;
    if (size != 0)
        memmove(out, reader->data + reader->pos, size);
    reader->pos += size;
    return true;
}

static size_t string_length(const uint8_t *bytes, size_t limit)
{
    size_t length = 0;
    while (length < limit && bytes[length] != 0)
        ++length;
    return length;
}

bool aow_reader_read_fixed_str(aow_reader_t *reader, char *out, size_t capacity,
                               size_t field_size)
{
    if (!reader_check(reader, field_size, out != NULL && capacity != 0))
        return false;
    const uint8_t *field = field_size ? reader->data + reader->pos : NULL;
    size_t length = string_length(field, field_size);
    if (length >= capacity) {
        reader->error = true;
        return false;
    }
    if (length != 0)
        memmove(out, field, length);
    out[length] = '\0';
    reader->pos += field_size;
    return true;
}

bool aow_reader_read_cstr(aow_reader_t *reader, const char **out)
{
    if (!reader_check(reader, 1, out != NULL))
        return false;
    const uint8_t *start = reader->data + reader->pos;
    size_t remaining = reader->size - reader->pos;
    size_t length = string_length(start, remaining);
    if (length == remaining) {
        reader->error = true;
        return false;
    }
    *out = (const char *)start;
    reader->pos += length + 1;
    return true;
}

void aow_writer_init(aow_writer_t *writer)
{
    *writer = (aow_writer_t){0};
}

void aow_writer_destroy(aow_writer_t *writer)
{
    aow_free(writer->data);
    aow_writer_init(writer);
}

const uint8_t *aow_writer_data(const aow_writer_t *writer)
{
    return writer->data;
}

size_t aow_writer_size(const aow_writer_t *writer)
{
    return writer->size;
}

size_t aow_writer_capacity(const aow_writer_t *writer)
{
    return writer->capacity;
}

bool aow_writer_error(const aow_writer_t *writer)
{
    return writer->error;
}

bool aow_writer_reserve(aow_writer_t *writer, size_t capacity)
{
    if (writer->error)
        return false;
    if (capacity <= writer->capacity)
        return true;

    size_t grown = writer->capacity ? writer->capacity : 64;
    while (grown < capacity && grown <= SIZE_MAX / 2)
        grown *= 2;
    if (grown < capacity)
        grown = capacity;

    uint8_t *data = aow_realloc(writer->data, grown);
    if (!data) {
        writer->error = true;
        return false;
    }
    writer->data = data;
    writer->capacity = grown;
    return true;
}

void aow_writer_clear(aow_writer_t *writer)
{
    writer->size = 0;
    writer->error = false;
}

bool aow_writer_write_bytes(aow_writer_t *writer, const void *data, size_t size)
{
    if (SIZE_MAX - writer->size < size || (size != 0 && !data)) {
        writer->error = true;
        return false;
    }
    if (!aow_writer_reserve(writer, writer->size + size))
        return false;
    if (size != 0)
        memcpy(writer->data + writer->size, data, size);
    writer->size += size;
    return true;
}

static bool writer_write_le(aow_writer_t *writer, uint64_t value, size_t size)
{
    uint8_t bytes[8];
    for (size_t i = 0; i < size; ++i) {
        bytes[i] = (uint8_t)value;
        value >>= 8;
    }
    return aow_writer_write_bytes(writer, bytes, size);
}

bool aow_writer_write_u8(aow_writer_t *writer, uint8_t value)
{
    return writer_write_le(writer, value, sizeof value);
}

bool aow_writer_write_i8(aow_writer_t *writer, int8_t value)
{
    return aow_writer_write_u8(writer, (uint8_t)value);
}

bool aow_writer_write_u16(aow_writer_t *writer, uint16_t value)
{
    return writer_write_le(writer, value, sizeof value);
}

bool aow_writer_write_i16(aow_writer_t *writer, int16_t value)
{
    return aow_writer_write_u16(writer, (uint16_t)value);
}

bool aow_writer_write_u32(aow_writer_t *writer, uint32_t value)
{
    return writer_write_le(writer, value, sizeof value);
}

bool aow_writer_write_i32(aow_writer_t *writer, int32_t value)
{
    return aow_writer_write_u32(writer, (uint32_t)value);
}

bool aow_writer_write_u64(aow_writer_t *writer, uint64_t value)
{
    return writer_write_le(writer, value, sizeof value);
}

bool aow_writer_write_i64(aow_writer_t *writer, int64_t value)
{
    return aow_writer_write_u64(writer, (uint64_t)value);
}

bool aow_writer_write_f32(aow_writer_t *writer, float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof bits);
    return aow_writer_write_u32(writer, bits);
}

bool aow_writer_write_f64(aow_writer_t *writer, double value)
{
    uint64_t bits;
    memcpy(&bits, &value, sizeof bits);
    return aow_writer_write_u64(writer, bits);
}

bool aow_writer_write_cstr(aow_writer_t *writer, const char *str)
{
    if (writer->error || !str) {
        writer->error = true;
        return false;
    }
    return aow_writer_write_bytes(writer, str, strlen(str) + 1);
}

uint8_t *aow_writer_detach(aow_writer_t *writer, size_t *size)
{
    uint8_t *data = writer->data;
    if (size)
        *size = writer->size;
    aow_writer_init(writer);
    return data;
}
