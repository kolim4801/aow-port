/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aow_fmt.h"

#include <string.h>
#include <zlib.h>

bool aow_cfs_is_compressed(const void *data, size_t size)
{
    return data && size >= 4 && memcmp(data, "CFS\0", 4) == 0;
}

static bool cfs_stream(aow_writer_t *writer, const uint8_t *input, size_t size,
                       size_t limit, unsigned level)
{
    z_stream z = {0};
    uint8_t chunk[8096];
    int result = level ? deflateInit(&z, (int)level) : inflateInit(&z);
    if (result != Z_OK) return false;

    bool ok = false;
    do {
        if (!z.avail_in && size) {
            uInt count = size > sizeof(chunk) ? sizeof(chunk) : (uInt)size;
            z.next_in = (z_const Bytef *)input;
            z.avail_in = count;
            input += count;
            size -= count;
        }
        z.next_out = chunk;
        z.avail_out = sizeof(chunk);
        result = level ? deflate(&z, size ? Z_NO_FLUSH : Z_FINISH)
                       : inflate(&z, Z_NO_FLUSH);
        size_t produced = sizeof(chunk) - z.avail_out;
        if ((result != Z_OK && result != Z_STREAM_END) ||
            produced > limit - writer->size ||
            !aow_writer_write_bytes(writer, chunk, produced)) break;
        if (result == Z_STREAM_END) ok = !size && !z.avail_in;
    } while (result == Z_OK);

    if (level) deflateEnd(&z);
    else inflateEnd(&z);
    return ok;
}

bool aow_cfs_decompress(const void *data, size_t size, size_t max_output,
                        uint8_t **out_data, size_t *out_size)
{
    if (!out_data || !out_size) return false;
    *out_data = NULL;
    *out_size = 0;
    if (!data && size) return false;
    if (!max_output) max_output = AOW_CFS_DEFAULT_MAX_OUTPUT;

    const uint8_t *input = data;
    bool inflate_payload = false;
    if (aow_cfs_is_compressed(data, size)) {
        if (size < 5) return false;
        inflate_payload = input[4] != 0;
        input += 5;
        size -= 5;
    }
    if (!inflate_payload) {
        if (size > max_output) return false;
        uint8_t *copy = aow_malloc(size);
        if (!copy) return false;
        if (size) memcpy(copy, input, size);
        *out_data = copy;
        *out_size = size;
        return true;
    }

    aow_writer_t writer;
    aow_writer_init(&writer);
    bool ok = cfs_stream(&writer, input, size, max_output, 0);
    if (ok && !writer.size) {
        *out_data = aow_malloc(0);
        ok = *out_data != NULL;
    } else if (ok) {
        *out_data = aow_writer_detach(&writer, out_size);
    }
    aow_writer_destroy(&writer);
    return ok;
}

bool aow_cfs_compress(const void *data, size_t size, unsigned level,
                      uint8_t **out_data, size_t *out_size)
{
    if (!out_data || !out_size) return false;
    *out_data = NULL;
    *out_size = 0;
    if ((!data && size) || level > 9 || (!level && size > SIZE_MAX - 5)) return false;

    aow_writer_t writer;
    aow_writer_init(&writer);
    bool ok = aow_writer_write_bytes(&writer, "CFS\0", 4) &&
              aow_writer_write_u8(&writer, (uint8_t)level) &&
              (level ? cfs_stream(&writer, data, size, SIZE_MAX, level)
                     : aow_writer_write_bytes(&writer, data, size));
    if (ok) *out_data = aow_writer_detach(&writer, out_size);
    aow_writer_destroy(&writer);
    return ok;
}
