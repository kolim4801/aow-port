/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aow_fmt.h"
#include "platform/aow_platform.h"

#include <string.h>
#include <zlib.h>

static void png_be32(uint8_t *out, uint32_t value)
{
    out[0] = (uint8_t)(value >> 24);
    out[1] = (uint8_t)(value >> 16);
    out[2] = (uint8_t)(value >> 8);
    out[3] = (uint8_t)value;
}

static bool png_chunk(aow_writer_t *writer, const char *type,
                      const void *prefix, size_t prefix_size,
                      const void *data, size_t size)
{
    uint8_t field[4];
    if (size > INT32_MAX - prefix_size) return false;
    png_be32(field, (uint32_t)(size + prefix_size));
    if (!aow_writer_write_bytes(writer, field, sizeof(field))) return false;
    size_t start = writer->size;
    if (!aow_writer_write_bytes(writer, type, 4) ||
        !aow_writer_write_bytes(writer, prefix, prefix_size) ||
        !aow_writer_write_bytes(writer, data, size)) return false;
    png_be32(field, aow_crc32(writer->data + start, writer->size - start));
    return aow_writer_write_bytes(writer, field, sizeof(field));
}

static bool png_text(aow_writer_t *writer, const aow_png_text_t *text)
{
    if (!text->key || !text->value) return false;
    const unsigned char *key = (const unsigned char *)text->key;
    size_t length = 0;
    for (; key[length]; ++length) {
        unsigned char c = key[length];
        if (length == 79 || c < 32 || (c > 126 && c < 161) ||
            (c == 32 && (!length || key[length - 1] == 32))) return false;
    }
    return length && key[length - 1] != 32 &&
           png_chunk(writer, "tEXt", key, length + 1,
                     text->value, strlen(text->value));
}

static bool png_deflate(aow_writer_t *writer, z_stream *z,
                        const uint8_t *data, size_t size, int flush)
{
    uint8_t chunk[8096];
    int result;
    do {
        if (!z->avail_in && size) {
            uInt count = size > sizeof(chunk) ? sizeof(chunk) : (uInt)size;
            z->next_in = (z_const Bytef *)data;
            z->avail_in = count;
            data += count;
            size -= count;
        }
        z->next_out = chunk;
        z->avail_out = sizeof(chunk);
        result = deflate(z, flush);
        if (result != Z_OK && result != Z_STREAM_END) return false;
        size_t produced = sizeof(chunk) - z->avail_out;
        if (produced && !png_chunk(writer, "IDAT", NULL, 0, chunk, produced)) return false;
    } while (result != Z_STREAM_END && (size || z->avail_in || flush == Z_FINISH));
    return true;
}

bool aow_png_encode_rgba(const uint8_t *rgba, uint32_t width, uint32_t height,
                         size_t stride, const aow_png_text_t *text,
                         size_t text_count, uint8_t **out_data, size_t *out_size)
{
    if (!out_data || !out_size) return false;
    *out_data = NULL;
    *out_size = 0;
    size_t row_size, last_row;
    if (!rgba || !width || !height || width > INT32_MAX || height > INT32_MAX ||
        (!text && text_count) || text_count > SIZE_MAX / sizeof(*text) ||
        aow_mul_size_overflow(width, 4, &row_size) || stride < row_size ||
        aow_mul_size_overflow(height - 1, stride, &last_row) ||
        last_row > SIZE_MAX - row_size) return false;

    static const uint8_t signature[] = {137, 80, 78, 71, 13, 10, 26, 10};
    uint8_t header[13] = {0};
    png_be32(header, width);
    png_be32(header + 4, height);
    header[8] = 8;
    header[9] = 6;
    aow_writer_t writer;
    aow_writer_init(&writer);
    bool ok = aow_writer_write_bytes(&writer, signature, sizeof(signature)) &&
              png_chunk(&writer, "IHDR", NULL, 0, header, sizeof(header));
    for (size_t i = 0; ok && i < text_count; ++i) ok = png_text(&writer, &text[i]);

    z_stream z = {0};
    if (ok && deflateInit(&z, Z_DEFAULT_COMPRESSION) == Z_OK) {
        const uint8_t filter = 0;
        for (uint32_t y = 0; ok && y < height; ++y) {
            ok = png_deflate(&writer, &z, &filter, 1, Z_NO_FLUSH) &&
                 png_deflate(&writer, &z, rgba + (size_t)y * stride,
                             row_size, Z_NO_FLUSH);
        }
        if (ok) ok = png_deflate(&writer, &z, NULL, 0, Z_FINISH);
        deflateEnd(&z);
    } else {
        ok = false;
    }
    ok = ok && png_chunk(&writer, "IEND", NULL, 0, NULL, 0);
    if (ok) *out_data = aow_writer_detach(&writer, out_size);
    aow_writer_destroy(&writer);
    return ok;
}

bool aow_png_write_rgba(const char *path, const uint8_t *rgba, uint32_t width,
                        uint32_t height, size_t stride,
                        const aow_png_text_t *text, size_t text_count)
{
    uint8_t *data;
    size_t size;
    if (!path || !aow_png_encode_rgba(rgba, width, height, stride,
                                     text, text_count, &data, &size)) return false;
    bool ok = aow_file_write_all(path, data, size);
    aow_free(data);
    return ok;
}
