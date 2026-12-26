/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aow_fmt.h"

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

static uint32_t load32(const uint8_t *p)
{
    if (!p) return 0;
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void store32(uint8_t *p, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i)
        p[i] = (uint8_t)(value >> (8 * i));
}

bool aow_pfs_verify_crc_file(const void *data, size_t size, aow_fmt_bytes_t *out)
{
    const uint8_t *bytes = data;
    if (!out || !bytes || size <= 8 ||
        load32(bytes) != aow_crc32(bytes + 4, size - 4) ||
        load32(bytes + size - 4) != aow_crc32(bytes + 4, size - 8))
        return false;
    *out = (aow_fmt_bytes_t){bytes + 4, size - 8};
    return true;
}

bool aow_pfs_wrap_crc(const void *data, size_t size, uint8_t **out_data,
                      size_t *out_size)
{
    if (!out_data || !out_size) return false;
    *out_data = NULL;
    *out_size = 0;
    if ((!data && size) || size > SIZE_MAX - 8) return false;
    uint8_t *bytes = aow_malloc(size + 8);
    if (!bytes) return false;
    if (size) memcpy(bytes + 4, data, size);
    store32(bytes + 4 + size, aow_crc32(bytes + 4, size));
    store32(bytes, aow_crc32(bytes + 4, size + 4));
    *out_data = bytes;
    *out_size = size + 8;
    return true;
}

bool aow_pfs_verify_single_crc(const void *data, size_t size, aow_fmt_bytes_t *out)
{
    const uint8_t *bytes = data;
    if (!bytes || !out || size < 8) return false;
    uint32_t header = load32(bytes);
    if (header < 4 || header > size - 4 ||
        load32(bytes + size - 4) != aow_crc32(bytes, size - 4))
        return false;
    *out = (aow_fmt_bytes_t){bytes + header, size - 4 - header};
    return true;
}

typedef struct {
    int32_t id;
    size_t offset, end;
} entry_t;

typedef struct aow_pfs_read_frame {
    struct aow_pfs_read_frame *parent;
    const uint8_t *base;
    size_t count;
    entry_t entries[];
} read_frame_t;

static int compare_offset(const void *left, const void *right)
{
    const entry_t *a = left, *b = right;
    return (a->offset > b->offset) - (a->offset < b->offset);
}

static int compare_id(const void *left, const void *right)
{
    const entry_t *a = left, *b = right;
    return (a->id > b->id) - (a->id < b->id);
}

static size_t lower_bound(const entry_t *entries, size_t count, int32_t id)
{
    size_t low = 0;
    while (low < count) {
        size_t mid = low + (count - low) / 2;
        if (entries[mid].id < id) low = mid + 1;
        else count = mid;
    }
    return low;
}

static read_frame_t *parse_table(const uint8_t *data, size_t size)
{
    if (!data || !size) return NULL;
    size_t compact = data[0] & 0x7fu;
    size_t pos = 1;
    uint32_t wide = 0;
    if (data[0] & 0x80u) {
        if (size < 5) return NULL;
        wide = load32(data + 1);
        if (wide > UINT16_MAX) return NULL;
        pos += 4;
    }
    if (compact > (size - pos) / 2) return NULL;
    size_t base = pos + compact * 2;
    if (wide > (size - base) / 8) return NULL;
    base += (size_t)wide * 8;
    size_t count = compact + wide;
    if (count > (SIZE_MAX - sizeof(read_frame_t)) / sizeof(entry_t)) return NULL;
    read_frame_t *frame = aow_malloc(sizeof(*frame) + count * sizeof(entry_t));
    if (!frame) return NULL;
    frame->base = data + base;
    frame->count = count;
    entry_t *entries = frame->entries;
    for (size_t i = 0; i < count; ++i) {
        uint32_t id, offset;
        if (i < compact) {
            id = data[pos++];
            offset = data[pos++];
        } else {
            id = load32(data + pos);
            offset = load32(data + pos + 4);
            pos += 8;
        }
        if (id > INT32_MAX || offset > INT32_MAX || offset > size - base)
            goto invalid;
        entries[i] = (entry_t){(int32_t)id, offset, 0};
    }

    /* Equal offsets share a bound, even when the group ends the table. */
    qsort(entries, count, sizeof(*entries), compare_offset);
    size_t end = size - base;
    for (size_t i = count; i > 0; --i) {
        if (i < count && entries[i - 1].offset != entries[i].offset)
            end = entries[i].offset;
        entries[i - 1].end = end;
    }
    qsort(entries, count, sizeof(*entries), compare_id);
    for (size_t i = 1; i < count; ++i)
        if (entries[i - 1].id == entries[i].id) goto invalid;
    return frame;

invalid:
    aow_free(frame);
    return NULL;
}

bool aow_pfs_validate_table(const void *data, size_t size)
{
    read_frame_t *frame = parse_table(data, size);
    if (!frame) return false;
    aow_free(frame);
    return true;
}

bool aow_pfs_reader_push(aow_pfs_reader_t *reader, const void *data, size_t size)
{
    if (!reader || reader->depth >= AOW_PFS_MAX_DEPTH) return false;
    read_frame_t *frame = parse_table(data, size);
    if (!frame) return false;
    frame->parent = reader->frame;
    reader->frame = frame;
    ++reader->depth;
    return true;
}

bool aow_pfs_reader_init(aow_pfs_reader_t *reader, const void *data, size_t size)
{
    if (!reader) return false;
    *reader = (aow_pfs_reader_t){0};
    return aow_pfs_reader_push(reader, data, size);
}

static void release_reader_frame(aow_pfs_reader_t *reader)
{
    read_frame_t *frame = reader->frame;
    if (!frame) return;
    reader->frame = frame->parent;
    --reader->depth;
    aow_free(frame);
}

bool aow_pfs_reader_pop(aow_pfs_reader_t *reader)
{
    if (!reader || !reader->frame || !reader->frame->parent) return false;
    release_reader_frame(reader);
    return true;
}

void aow_pfs_reader_destroy(aow_pfs_reader_t *reader)
{
    if (reader)
        while (reader->frame) release_reader_frame(reader);
}

size_t aow_pfs_reader_count(const aow_pfs_reader_t *reader)
{
    return reader && reader->frame ? reader->frame->count : 0;
}

bool aow_pfs_reader_entry(const aow_pfs_reader_t *reader, size_t index,
                          int32_t *out_id, size_t *out_offset)
{
    if (!out_id || !out_offset || index >= aow_pfs_reader_count(reader)) return false;
    const entry_t *entry = &reader->frame->entries[index];
    *out_id = entry->id;
    *out_offset = entry->offset;
    return true;
}

bool aow_pfs_dump_table(const aow_pfs_reader_t *reader, FILE *file)
{
    if (!reader || !reader->frame || !file) return false;
    for (size_t i = 0; i < reader->frame->count; ++i) {
        const entry_t *entry = &reader->frame->entries[i];
        if (fprintf(file, "id=%" PRId32 " offset=%zu size=%zu\n",
                    entry->id, entry->offset, entry->end - entry->offset) < 0)
            return false;
    }
    return !ferror(file);
}

/* A NULL view denotes absence. Present zero-byte properties have a valid address. */
static bool lookup(const aow_pfs_reader_t *reader, int32_t id, aow_fmt_bytes_t *view)
{
    if (!reader || !reader->frame || id < 0 || !view) return false;
    const read_frame_t *frame = reader->frame;
    size_t i = lower_bound(frame->entries, frame->count, id);
    *view = (aow_fmt_bytes_t){0};
    if (i < frame->count && frame->entries[i].id == id) {
        const entry_t *entry = &frame->entries[i];
        view->data = frame->base + entry->offset;
        view->size = entry->end - entry->offset;
    }
    return true;
}

bool aow_pfs_reader_property(const aow_pfs_reader_t *reader, int32_t id,
                             aow_fmt_bytes_t *out)
{
    return lookup(reader, id, out) && out->data;
}

bool aow_pfs_read_bool(const aow_pfs_reader_t *reader, int32_t id, bool *out)
{
    aow_fmt_bytes_t view;
    if (!out || !lookup(reader, id, &view)) return false;
    *out = view.data != NULL;
    return true;
}

bool aow_pfs_read_raw_bytes(const aow_pfs_reader_t *reader, int32_t id,
                            void *out, size_t size)
{
    aow_fmt_bytes_t view;
    if ((!out && size) || !lookup(reader, id, &view)) return false;
    if (!size) return true;
    if (!view.data) memset(out, 0, size);
    else if (size > view.size) return false;
    else memcpy(out, view.data, size);
    return true;
}

bool aow_pfs_read_u8(const aow_pfs_reader_t *reader, int32_t id, uint8_t *out)
{
    return aow_pfs_read_raw_bytes(reader, id, out, 1);
}

bool aow_pfs_read_i8(const aow_pfs_reader_t *reader, int32_t id, int8_t *out)
{
    return aow_pfs_read_raw_bytes(reader, id, out, 1);
}

bool aow_pfs_read_u16(const aow_pfs_reader_t *reader, int32_t id, uint16_t *out)
{
    uint8_t bytes[2];
    if (!out || !aow_pfs_read_raw_bytes(reader, id, bytes, 2)) return false;
    *out = (uint16_t)(bytes[0] | (uint32_t)bytes[1] << 8);
    return true;
}

bool aow_pfs_read_i32(const aow_pfs_reader_t *reader, int32_t id, int32_t *out)
{
    uint8_t bytes[4];
    if (!out || !aow_pfs_read_raw_bytes(reader, id, bytes, 4)) return false;
    uint32_t bits = load32(bytes);
    memcpy(out, &bits, sizeof(bits));
    return true;
}

static size_t line_count(const uint8_t *data, size_t size)
{
    size_t lines = 0;
    for (size_t i = 0; i < size; ++i) {
        if (data[i] == '\r') {
            if (i + 1 < size && data[i + 1] == '\n') ++i;
            ++lines;
        } else if (data[i] == '\n' || i + 1 == size) {
            ++lines;
        }
    }
    return lines;
}

static bool read_text(const aow_pfs_reader_t *reader, int32_t id, bool tagged,
                      aow_fmt_bytes_t *out, aow_reader_t *source)
{
    aow_fmt_bytes_t view;
    if (!out || !lookup(reader, id, &view)) return false;
    aow_reader_init(source, view.data, view.size);
    if (!view.data) {
        *out = view;
        return true;
    }
    uint8_t tag = 0xff;
    if (tagged && !aow_reader_read_u8(source, &tag)) return false;
    uint32_t length = tag;
    if (tag == 0xff && !aow_reader_read_u32(source, &length)) return false;
    const uint8_t *text = view.data + source->pos;
    if (!aow_reader_skip(source, length)) return false;
    *out = (aow_fmt_bytes_t){text, length};
    return true;
}

bool aow_pfs_read_string(const aow_pfs_reader_t *reader, int32_t id,
                         aow_fmt_bytes_t *out)
{
    aow_reader_t source;
    return read_text(reader, id, true, out, &source);
}

bool aow_pfs_read_strings(const aow_pfs_reader_t *reader, int32_t id,
                          aow_fmt_bytes_t *out)
{
    aow_reader_t source;
    return read_text(reader, id, false, out, &source);
}

bool aow_pfs_read_strings_ex(const aow_pfs_reader_t *reader, int32_t id,
                             aow_fmt_bytes_t *out, int32_t **out_values,
                             size_t *out_count)
{
    if (!out || !out_values || !out_count) return false;
    *out_values = NULL;
    *out_count = 0;
    aow_reader_t source;
    aow_fmt_bytes_t text;
    if (!read_text(reader, id, false, &text, &source)) return false;
    size_t count = line_count(text.data, text.size);
    if (count > aow_reader_remaining(&source) / 4) return false;
    if (count) {
        int32_t *values = aow_malloc(count * sizeof(*values));
        if (!values) return false;
        for (size_t i = 0; i < count; ++i) {
            if (!aow_reader_read_i32(&source, &values[i])) {
                aow_free(values);
                return false;
            }
        }
        *out_values = values;
    }
    *out = text;
    *out_count = count;
    return true;
}

bool aow_pfs_read_child_object(aow_pfs_reader_t *reader, int32_t id,
                               bool *out_present)
{
    aow_fmt_bytes_t view;
    if (!out_present || !lookup(reader, id, &view)) return false;
    if (view.data && !aow_pfs_reader_push(reader, view.data, view.size)) return false;
    *out_present = view.data != NULL;
    return true;
}

bool aow_pfs_read_children_list(aow_pfs_reader_t *reader, int32_t id,
                                bool *out_present)
{
    return aow_pfs_read_child_object(reader, id, out_present);
}

bool aow_pfs_read_created_object(aow_pfs_reader_t *reader, int32_t id,
                                 uint32_t *out_class_id)
{
    aow_fmt_bytes_t view;
    if (!out_class_id || !lookup(reader, id, &view)) return false;
    if (view.data && view.size < 4) return false;
    uint32_t class_id = view.data ? load32(view.data) : 0;
    if (class_id && !aow_pfs_reader_push(reader, view.data + 4, view.size - 4))
        return false;
    *out_class_id = class_id;
    return true;
}

bool aow_pfs_read_object_stream(aow_pfs_reader_t *reader, aow_reader_t *source,
                                bool *out_present)
{
    if (!reader || !source || !out_present) return false;
    aow_reader_t cursor = *source;
    uint32_t length;
    if (!aow_reader_read_u32(&cursor, &length)) return false;
    const uint8_t *data = cursor.data + cursor.pos;
    if (!aow_reader_skip(&cursor, length) ||
        (length && !aow_pfs_reader_push(reader, data, length))) return false;
    *source = cursor;
    *out_present = length != 0;
    return true;
}

typedef struct aow_pfs_write_frame {
    struct aow_pfs_write_frame *parent;
    int32_t id;
    uint32_t class_id;
    entry_t *entries;
    size_t count, capacity, compact;
    aow_writer_t payload;
} write_frame_t;

static bool can_add(const write_frame_t *frame, int32_t id, size_t *index)
{
    if (!frame || id < 0 || frame->payload.size > INT32_MAX) return false;
    *index = lower_bound(frame->entries, frame->count, id);
    if (*index < frame->count && frame->entries[*index].id == id) return false;
    return frame->count - frame->compact < UINT16_MAX ||
           (id <= 127 && frame->payload.size <= 255 && frame->compact < 127);
}

static bool push_frame(aow_pfs_writer_t *writer, int32_t id, uint32_t class_id)
{
    if (!writer || writer->depth >= AOW_PFS_MAX_DEPTH) return false;
    size_t index;
    if (writer->frame && !can_add(writer->frame, id, &index)) return false;
    write_frame_t *frame = aow_calloc(1, sizeof(*frame));
    if (!frame) return false;
    frame->parent = writer->frame;
    frame->id = id;
    frame->class_id = class_id;
    aow_writer_init(&frame->payload);
    writer->frame = frame;
    ++writer->depth;
    return true;
}

bool aow_pfs_writer_init(aow_pfs_writer_t *writer)
{
    if (!writer) return false;
    *writer = (aow_pfs_writer_t){0};
    return push_frame(writer, 0, 0);
}

static void release_writer_frame(aow_pfs_writer_t *writer)
{
    write_frame_t *frame = writer->frame;
    writer->frame = frame->parent;
    --writer->depth;
    aow_writer_destroy(&frame->payload);
    aow_free(frame->entries);
    aow_free(frame);
}

void aow_pfs_writer_destroy(aow_pfs_writer_t *writer)
{
    if (writer)
        while (writer->frame) release_writer_frame(writer);
}

bool aow_pfs_writer_push(aow_pfs_writer_t *writer, int32_t id)
{
    return writer && writer->frame && push_frame(writer, id, 0);
}

/* Reserve all storage before committing the entry and its payload extent. */
static bool add_property(write_frame_t *frame, int32_t id, size_t size, uint8_t **out)
{
    size_t index;
    if (!can_add(frame, id, &index)) return false;
    size_t offset = frame->payload.size;
    if (size > SIZE_MAX - offset) return false;
    if (frame->count == frame->capacity) {
        size_t capacity = frame->capacity ? frame->capacity * 2 : 8;
        if (capacity > SIZE_MAX / sizeof(entry_t)) return false;
        entry_t *entries = aow_realloc(frame->entries, capacity * sizeof(*entries));
        if (!entries) return false;
        frame->entries = entries;
        frame->capacity = capacity;
    }
    if (!aow_writer_reserve(&frame->payload, offset + size)) return false;
    entry_t *slot = frame->entries + index;
    memmove(slot + 1, slot, (frame->count - index) * sizeof(*slot));
    *slot = (entry_t){id, offset, offset + size};
    ++frame->count;
    if (id <= 127 && offset <= 255 && frame->compact < 127) ++frame->compact;
    frame->payload.size += size;
    *out = size ? frame->payload.data + offset : NULL;
    return true;
}

static bool encode_frame(const write_frame_t *frame, uint8_t **out, size_t *size)
{
    size_t wide = frame->count - frame->compact;
    size_t header = wide ? 5 : 1;
    size_t wide_pos = header + 2 * frame->compact;
    size_t base = wide_pos + 8 * wide;
    if (frame->payload.size > SIZE_MAX - base) return false;
    uint8_t *bytes = aow_malloc(base + frame->payload.size);
    if (!bytes) return false;
    bytes[0] = (uint8_t)(frame->compact | (wide ? 0x80u : 0));
    if (wide) store32(bytes + 1, (uint32_t)wide);
    size_t compact_pos = header;
    /* The seven-bit count can represent only 127 of the 128 eligible IDs. */
    for (size_t i = 0; i < frame->count; ++i) {
        const entry_t *entry = &frame->entries[i];
        if (entry->id <= 127 && entry->offset <= 255 && compact_pos < base - 8 * wide) {
            bytes[compact_pos++] = (uint8_t)entry->id;
            bytes[compact_pos++] = (uint8_t)entry->offset;
        } else {
            store32(bytes + wide_pos, (uint32_t)entry->id);
            store32(bytes + wide_pos + 4, (uint32_t)entry->offset);
            wide_pos += 8;
        }
    }
    if (frame->payload.size)
        memcpy(bytes + base, frame->payload.data, frame->payload.size);
    *out = bytes;
    *size = base + frame->payload.size;
    return true;
}

bool aow_pfs_writer_pop(aow_pfs_writer_t *writer)
{
    if (!writer || !writer->frame || !writer->frame->parent) return false;
    write_frame_t *frame = writer->frame;
    uint8_t *table, *dest;
    size_t size;
    if (!encode_frame(frame, &table, &size)) return false;
    size_t prefix = frame->class_id ? 4 : 0;
    bool ok = size <= SIZE_MAX - prefix &&
              add_property(frame->parent, frame->id, prefix + size, &dest);
    if (ok) {
        if (prefix) store32(dest, frame->class_id);
        memcpy(dest + prefix, table, size);
        release_writer_frame(writer);
    }
    aow_free(table);
    return ok;
}

bool aow_pfs_writer_finish(const aow_pfs_writer_t *writer, uint8_t **out_data,
                           size_t *out_size)
{
    if (!out_data || !out_size) return false;
    *out_data = NULL;
    *out_size = 0;
    return writer && writer->frame && writer->depth == 1 &&
           encode_frame(writer->frame, out_data, out_size);
}

bool aow_pfs_write_raw_bytes(aow_pfs_writer_t *writer, int32_t id,
                             const void *data, size_t size)
{
    uint8_t *dest;
    if (!writer || (!data && size) || !add_property(writer->frame, id, size, &dest))
        return false;
    if (size) memcpy(dest, data, size);
    return true;
}

static bool write_scalar(aow_pfs_writer_t *writer, int32_t id, uint32_t value,
                         size_t width)
{
    if (!writer || !writer->frame || id < 0) return false;
    if (!value) return true;
    uint8_t bytes[4];
    store32(bytes, value);
    return aow_pfs_write_raw_bytes(writer, id, bytes, width);
}

bool aow_pfs_write_u8(aow_pfs_writer_t *writer, int32_t id, uint8_t value)
{
    return write_scalar(writer, id, value, 1);
}

bool aow_pfs_write_i8(aow_pfs_writer_t *writer, int32_t id, int8_t value)
{
    return write_scalar(writer, id, (uint8_t)value, 1);
}

bool aow_pfs_write_u16(aow_pfs_writer_t *writer, int32_t id, uint16_t value)
{
    return write_scalar(writer, id, value, 2);
}

bool aow_pfs_write_i32(aow_pfs_writer_t *writer, int32_t id, int32_t value)
{
    return write_scalar(writer, id, (uint32_t)value, 4);
}

bool aow_pfs_write_bool(aow_pfs_writer_t *writer, int32_t id, bool value)
{
    return write_scalar(writer, id, value, 0);
}

static bool write_text(aow_pfs_writer_t *writer, int32_t id, bool tagged,
                       const void *data, size_t size, const int32_t *values, size_t count)
{
    if (!writer || !writer->frame || id < 0 || size > UINT32_MAX ||
        (!data && size) || (!values && count)) return false;
    if (!size) return count == 0;
    size_t prefix = tagged ? (size < 255 ? 1 : 5) : 4;
    if (size > SIZE_MAX - prefix || count > (SIZE_MAX - prefix - size) / 4)
        return false;
    if (!data) return false;
    uint8_t *dest;
    if (!add_property(writer->frame, id, prefix + size + count * 4, &dest))
        return false;
    if (tagged) dest[0] = size < 255 ? (uint8_t)size : 0xff;
    if (prefix >= 4) store32(dest + prefix - 4, (uint32_t)size);
    memcpy(dest + prefix, data, size);
    for (size_t i = 0; i < count; ++i)
        store32(dest + prefix + size + i * 4, (uint32_t)values[i]);
    return true;
}

bool aow_pfs_write_string(aow_pfs_writer_t *writer, int32_t id,
                          const void *data, size_t size)
{
    return write_text(writer, id, true, data, size, NULL, 0);
}

bool aow_pfs_write_strings(aow_pfs_writer_t *writer, int32_t id,
                           const void *data, size_t size)
{
    return write_text(writer, id, false, data, size, NULL, 0);
}

bool aow_pfs_write_strings_ex(aow_pfs_writer_t *writer, int32_t id,
                              const void *data, size_t size,
                              const int32_t *values, size_t count)
{
    if ((!data && size) || size > UINT32_MAX || count != line_count(data, size))
        return false;
    return write_text(writer, id, false, data, size, values, count);
}

bool aow_pfs_write_child_object(aow_pfs_writer_t *writer, int32_t id)
{
    return aow_pfs_writer_push(writer, id);
}

bool aow_pfs_write_created_object(aow_pfs_writer_t *writer, int32_t id,
                                  uint32_t class_id)
{
    if (!class_id) {
        const uint8_t zero[4] = {0};
        return aow_pfs_write_raw_bytes(writer, id, zero, sizeof(zero));
    }
    return writer && writer->frame && push_frame(writer, id, class_id);
}

bool aow_pfs_write_children_list(aow_pfs_writer_t *writer, int32_t id)
{
    return aow_pfs_writer_push(writer, id);
}

bool aow_pfs_write_object_stream(aow_writer_t *destination,
                                 const aow_pfs_writer_t *object)
{
    if (!destination) return false;
    if (!object) return aow_writer_write_u32(destination, 0);
    uint8_t *table;
    size_t size;
    if (!aow_pfs_writer_finish(object, &table, &size)) return false;
    bool ok = size <= UINT32_MAX && size <= SIZE_MAX - 4 &&
              destination->size <= SIZE_MAX - 4 - size &&
              aow_writer_reserve(destination, destination->size + 4 + size) &&
              aow_writer_write_u32(destination, (uint32_t)size) &&
              aow_writer_write_bytes(destination, table, size);
    aow_free(table);
    return ok;
}
