/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aow_fmt.h"
#include "platform/aow_platform.h"

#include <string.h>

static uint16_t wav_le16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (uint32_t)p[1] << 8);
}

static uint32_t wav_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int16_t wav_signed16(uint16_t sample)
{
    return (int16_t)((int32_t)sample - (sample >= 32768u ? 65536 : 0));
}

static int16_t wav_mulaw(uint8_t sample)
{
    unsigned code = sample ^ 0xffu;
    int32_t magnitude = (int32_t)(((code & 15u) * 8u + 132u) << ((code >> 4) & 7u));
    return (int16_t)((code & 128u) ? 132 - magnitude : magnitude - 132);
}

bool aow_wav_decode(const void *data, size_t size, aow_wav_t *out)
{
    if (!out) return false;
    *out = (aow_wav_t){0};
    const uint8_t *bytes = data;
    if (!bytes || size < 12 || memcmp(bytes, "RIFF", 4) ||
        memcmp(bytes + 8, "WAVE", 4)) return false;
    uint32_t riff_size = wav_le32(bytes + 4);
    if (riff_size < 4 || riff_size > size - 8) return false;
    size_t end = (size_t)riff_size + 8;

    const uint8_t *fmt = NULL, *audio = NULL;
    size_t fmt_size = 0, audio_size = 0;
    for (size_t offset = 12; offset < end;) {
        if (end - offset < 8) return false;
        const uint8_t *chunk = bytes + offset;
        uint32_t length = wav_le32(chunk + 4);
        offset += 8;
        if (length > end - offset || (length == end - offset && (length & 1u)))
            return false;
        if (!memcmp(chunk, "fmt ", 4)) {
            if (fmt) return false;
            fmt = bytes + offset;
            fmt_size = length;
        } else if (!memcmp(chunk, "data", 4)) {
            if (audio) return false;
            audio = bytes + offset;
            audio_size = length;
        }
        offset += (size_t)length + (length & 1u);
    }

    if (!fmt || fmt_size < 16 || !audio ||
        (fmt_size > 16 && (fmt_size < 18 || wav_le16(fmt + 16) > fmt_size - 18)))
        return false;
    uint16_t tag = wav_le16(fmt);
    uint16_t channels = wav_le16(fmt + 2);
    uint32_t rate = wav_le32(fmt + 4);
    uint16_t align = wav_le16(fmt + 12);
    uint16_t bits = wav_le16(fmt + 14);
    if (!channels || !rate) return false;
    switch (tag) {
    case 1:
        if (bits != 8 && bits != 16 && bits != 24 && bits != 32) return false;
        break;
    case 7:
        if (bits != 8) return false;
        break;
    default:
        return false;
    }

    size_t sample_size = bits / 8u;
    if (!align || (uint32_t)channels * sample_size != align || audio_size % align)
        return false;
    size_t count = audio_size / sample_size;
    size_t allocation;
    if (aow_mul_size_overflow(count, sizeof(int16_t), &allocation)) return false;
    int16_t *samples = aow_malloc(allocation);
    if (!samples) return false;
    for (size_t i = 0; i < count; ++i, audio += sample_size) {
        if (tag == 7) samples[i] = wav_mulaw(*audio);
        else if (bits == 8) samples[i] = (int16_t)(((int32_t)*audio - 128) * 256);
        else samples[i] = wav_signed16(wav_le16(audio + sample_size - 2));
    }

    *out = (aow_wav_t){
        .format_tag = tag, .bits_per_sample = bits, .channels = channels,
        .sample_rate = rate, .frame_count = audio_size / align, .samples = samples
    };
    return true;
}

bool aow_wav_load_file(const char *path, aow_wav_t *out)
{
    if (!out) return false;
    *out = (aow_wav_t){0};
    uint8_t *data;
    size_t size;
    if (!path || !aow_file_read_all(path, 0, &data, &size)) return false;
    bool ok = aow_wav_decode(data, size, out);
    aow_free(data);
    return ok;
}

void aow_wav_free(aow_wav_t *wav)
{
    if (!wav) return;
    aow_free(wav->samples);
    *wav = (aow_wav_t){0};
}
