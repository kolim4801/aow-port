/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "audio/aow_audio.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s:%d: %s failed\n", __func__, __LINE__, #expr); \
    goto cleanup; \
} } while (0)

static void put16(uint8_t *p, unsigned v)
{ p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v)
{ put16(p, v); put16(p + 2, v >> 16); }

static bool make_it(aow_writer_t *w, bool instrument, int variant)
{
    uint8_t h[192] = {0}, ins[550] = {0}, smp[80] = {0};
    const uint8_t pat[] = {129, 15, 60, 1, 64, 1, 6, 0, 0, 0, 0};
    uint32_t instoff = 192 + 1 + (instrument ? 12 : 8);
    uint32_t smpoff = instoff + (instrument ? 550 : 0);
    uint32_t patoff = smpoff + 80, pcmoff = patoff + 8 + sizeof pat;
    memcpy(h, "IMPM", 4); put16(h + 32, 1); put16(h + 34, instrument ? 1 : 0);
    put16(h + 36, 1); put16(h + 38, 1); put16(h + 40, 0x214);
    put16(h + 42, 0x214); put16(h + 44, instrument ? 5 : 1);
    h[48] = 128; h[49] = 64; h[50] = 6; h[51] = 125; h[52] = 128;
    memset(h + 64, 32, 64); memset(h + 128, 64, 64);
    memcpy(ins, "IMPI", 4); ins[17] = 1; ins[24] = 128; ins[25] = 32;
    for (unsigned i = 0; i < 120; ++i) { ins[64 + i * 2] = (uint8_t)i; ins[65 + i * 2] = 1; }
    ins[304] = 1; ins[305] = 2; ins[310] = 64; ins[313] = 64; put16(ins + 314, 20);
    memcpy(smp, "IMPS", 4); smp[17] = 64; smp[18] = instrument ? 0x19 : 0x13;
    smp[19] = 64; smp[46] = 1; smp[47] = 32; put32(smp + 48, 64);
    put32(smp + 56, 64); put32(smp + 60, 8363); put32(smp + 72, pcmoff);
    if (!aow_writer_write_bytes(w, h, sizeof h) || !aow_writer_write_u8(w, 0) ||
        (instrument && !aow_writer_write_u32(w, instoff)) ||
        !aow_writer_write_u32(w, smpoff) || !aow_writer_write_u32(w, patoff) ||
        (instrument && !aow_writer_write_bytes(w, ins, sizeof ins)) ||
        !aow_writer_write_bytes(w, smp, sizeof smp) ||
        !aow_writer_write_u16(w, sizeof pat) || !aow_writer_write_u16(w, 4) ||
        !aow_writer_write_u32(w, 0) || !aow_writer_write_bytes(w, pat, sizeof pat)) return false;
    if (instrument) {
        uint8_t packed[72] = {0};
        for (unsigned i = 0; i < 64; ++i) {
            unsigned value = i < 32 ? 3 : 253;
            for (unsigned b = 0; b < 9; ++b)
                if (value & (1U << b)) packed[(i * 9 + b) / 8] |= (uint8_t)(1U << ((i * 9 + b) % 8));
        }
        return aow_writer_write_u16(w, sizeof packed) && aow_writer_write_bytes(w, packed, sizeof packed);
    }
    for (int i = 0; i < 64; ++i) {
        int value = (i < 32 ? i : 63 - i) * 900 - 14000;
        if (variant) value = -value;
        if (!aow_writer_write_i16(w, (int16_t)value)) return false;
    }
    return true;
}

static bool nonzero(const int16_t *p, size_t n)
{ for (size_t i = 0; i < n; ++i) if (p[i]) return true; return false; }

static bool centered(const int16_t *pcm, size_t frames)
{
    for (size_t i = 0; i < frames; ++i)
        if (pcm[i * 2] != pcm[i * 2 + 1]) return false;
    return true;
}

static bool test_it(void)
{
    bool ok = false; aow_writer_t w, wi; aow_it_module_t *m = NULL, *mi = NULL;
    int16_t *pcm = NULL; uint64_t hash;
    aow_writer_init(&w); aow_writer_init(&wi);
    CHECK(make_it(&w, false, 0) && make_it(&wi, true, 0));
    w.data[64] = 0;
    CHECK((m = aow_it_load_memory(w.data, w.size, 44100)) != NULL);
    CHECK((pcm = malloc(44100 * 2 * sizeof *pcm)) != NULL);
    CHECK(aow_it_render_s16(m, pcm, 44100) == 44100 && nonzero(pcm, 88200));
    CHECK(!centered(pcm, 44100));
    hash = aow_fnv1a64(pcm, 88200 * sizeof *pcm); aow_it_reset(m);
    CHECK(aow_it_render_s16(m, pcm, 44100) == 44100);
    CHECK(hash == aow_fnv1a64(pcm, 88200 * sizeof *pcm));
    aow_it_reset(m); aow_it_set_looping(m, false);
    (void)aow_it_render_s16(m, pcm, 44100); CHECK(aow_it_finished(m));
    aow_it_destroy(m);
    w.data[44] &= ~1U;
    CHECK((m = aow_it_load_memory(w.data, w.size, 44100)) != NULL);
    CHECK(aow_it_render_s16(m, pcm, 44100) == 44100 && nonzero(pcm, 88200));
    CHECK(centered(pcm, 44100));
    CHECK((mi = aow_it_load_memory(wi.data, wi.size, 44100)) != NULL);
    CHECK(aow_it_render_s16(mi, pcm, 44100) == 44100 && nonzero(pcm, 88200));
    ok = true;
cleanup:
    free(pcm); aow_it_destroy(m); aow_it_destroy(mi); aow_writer_destroy(&w); aow_writer_destroy(&wi); return ok;
}

static bool test_compressed(void)
{
    bool ok = false; uint8_t block[32]; int16_t out[4]; size_t used;
    for (unsigned mode = 0; mode < 3; ++mode) {
        unsigned width = mode ? 17 : 9, bit = 0; memset(block, 0, sizeof block);
        /* Switch from maximum width to one less, then encode four deltas. */
        unsigned values[] = { (1U << (width - 1)) | (width - 2), 1, 2, 3, 4 };
        for (unsigned i = 0; i < 5; ++i) {
            unsigned bits = i ? width - 1 : width;
            for (unsigned j = 0; j < bits; ++j, ++bit)
                if (values[i] & (1U << j)) block[2 + bit / 8] |= (uint8_t)(1U << (bit % 8));
        }
        size_t bytes = (bit + 7) / 8; put16(block, (unsigned)bytes);
        CHECK(aow_it_decompress_sample(block, bytes + 2, mode != 0, mode == 2, out, 4, &used));
        CHECK(used == bytes + 2);
        CHECK(out[0] == (mode ? 1 : 256) && out[1] == (mode == 2 ? 4 : mode ? 3 : 768));
        CHECK(out[2] == (mode == 2 ? 10 : mode ? 6 : 1536));
        CHECK(out[3] == (mode == 2 ? 20 : mode ? 10 : 2560));
        CHECK(!aow_it_decompress_sample(block, bytes + 1, mode != 0, mode == 2, out, 4, &used));
    }
    ok = true;
cleanup: return ok;
}

static bool make_wav(aow_writer_t *w, unsigned tag, unsigned channels, unsigned bits)
{
    uint8_t samples[16]; unsigned align = channels * bits / 8, n = align * 4;
    memset(samples, tag == 1 && bits == 8 ? 200 : 0x44, sizeof samples);
    return aow_writer_write_bytes(w, "RIFF", 4) && aow_writer_write_u32(w, 36 + n + (tag == 7 ? 12 : 0)) &&
        aow_writer_write_bytes(w, "WAVEfmt ", 8) && aow_writer_write_u32(w, 16) &&
        aow_writer_write_u16(w, (uint16_t)tag) && aow_writer_write_u16(w, (uint16_t)channels) &&
        aow_writer_write_u32(w, 44100) && aow_writer_write_u32(w, 44100 * align) &&
        aow_writer_write_u16(w, (uint16_t)align) && aow_writer_write_u16(w, (uint16_t)bits) &&
        (tag != 7 || (aow_writer_write_bytes(w, "fact", 4) && aow_writer_write_u32(w, 4) && aow_writer_write_u32(w, 4))) &&
        aow_writer_write_bytes(w, "data", 4) && aow_writer_write_u32(w, n) && aow_writer_write_bytes(w, samples, n);
}

static bool test_wav(void)
{
    bool ok = false; aow_writer_t w; aow_sfx_t *s = NULL; aow_audio_t *a = NULL;
    int16_t pcm[8]; const unsigned tags[] = {1, 1, 7, 6}, channels[] = {1, 2, 2, 1}, bits[] = {8, 16, 8, 8};
    aow_writer_init(&w); aow_audio_config_t config = {44100, 512, true, NULL, NULL};
    CHECK((a = aow_audio_create(&config)) != NULL);
    for (unsigned i = 0; i < 4; ++i) {
        aow_writer_clear(&w); CHECK(make_wav(&w, tags[i], channels[i], bits[i]));
        CHECK((s = aow_sfx_load_wav_memory(w.data, w.size)) != NULL);
        CHECK(aow_sfx_frame_count(s) == 4 && aow_sfx_sample_rate(s) == 44100 && aow_sfx_channels(s) == channels[i]);
        CHECK(aow_audio_play_sfx(a, s, NULL)); aow_audio_mix_frames(a, pcm, 4); CHECK(nonzero(pcm, 8));
        aow_audio_stop_all_sfx(a); aow_sfx_destroy(s); s = NULL;
        CHECK(aow_sfx_load_wav_memory(w.data, w.size - 1) == NULL);
        w.data[0] = 'X'; CHECK(aow_sfx_load_wav_memory(w.data, w.size) == NULL);
    }
    ok = true;
cleanup: aow_sfx_destroy(s); aow_audio_destroy(a); aow_writer_destroy(&w); return ok;
}

static bool test_mixer(void)
{
    bool ok = false; aow_audio_t *a = NULL; aow_sfx_t *s = NULL; aow_writer_t w, w2;
    int16_t tone[2048], pcm[4096]; aow_options_t options;
    aow_audio_config_t config = {44100, 512, true, NULL, NULL};
    aow_sfx_play_params_t params = {1.0f, 0.0f, 1.0f, true};
    aow_writer_init(&w); aow_writer_init(&w2); aow_options_defaults(&options);
    for (size_t i = 0; i < 2048; ++i) tone[i] = 16000;
    CHECK((a = aow_audio_create(&config)) != NULL);
    CHECK((s = aow_sfx_create_pcm(tone, 2048, 44100, 1)) != NULL);
    for (int pan = -1; pan <= 1; ++pan) {
        params.pan = (float)pan; CHECK(aow_audio_play_sfx(a, s, &params));
        aow_audio_mix_frames(a, pcm, 64);
        for (size_t i = 0; i < 64; ++i) {
            if (pan < 0) CHECK(pcm[i * 2] > 0 && pcm[i * 2 + 1] == 0);
            else if (pan > 0) CHECK(pcm[i * 2] == 0 && pcm[i * 2 + 1] > 0);
            else CHECK(pcm[i * 2] > 0 && pcm[i * 2] == pcm[i * 2 + 1]);
        }
        aow_audio_stop_all_sfx(a);
    }
    params.pan = 0;
    for (int i = 0; i < 36; ++i) CHECK(aow_audio_play_sfx(a, s, &params));
    CHECK(aow_audio_active_sfx_count(a) == 32); aow_audio_mix_frames(a, pcm, 1024);
    for (size_t i = 0; i < 2048; ++i) CHECK(pcm[i] > 0);
    aow_audio_stop_all_sfx(a); CHECK(aow_audio_active_sfx_count(a) == 0);
    options.audio.muted = true; aow_audio_apply_options(a, &options);
    CHECK(aow_audio_play_sfx(a, s, &params)); aow_audio_mix_frames(a, pcm, 64);
    CHECK(!nonzero(pcm, 128)); options.audio.muted = false; aow_audio_apply_options(a, &options);
    aow_audio_mix_frames(a, pcm, 64); CHECK(nonzero(pcm, 128)); aow_audio_stop_all_sfx(a);
    CHECK(make_it(&w, false, 0) && make_it(&w2, false, 1));
    CHECK(aow_audio_play_music_it_memory(a, w.data, w.size, 0, true));
    aow_audio_mix_frames(a, pcm, 512); CHECK(nonzero(pcm, 1024));
    CHECK(aow_audio_play_music_it_memory(a, w2.data, w2.size, 0.05f, true));
    for (int i = 0; i < 6; ++i) { aow_audio_mix_frames(a, pcm, 512); CHECK(nonzero(pcm, 1024)); }
    ok = true;
cleanup:
    aow_audio_destroy(a); aow_sfx_destroy(s); aow_writer_destroy(&w); aow_writer_destroy(&w2); aow_options_free(&options); return ok;
}

static bool test_mapping(void)
{
    bool ok = false; size_t total = 0; char name[256]; aow_music_source_t source;
    const char *names[] = {"auto", "tracker", "it", "soundtrack", "mp3", "ogg"};
    const aow_music_source_t expected[] = {AOW_MUSIC_SOURCE_AUTO, AOW_MUSIC_SOURCE_TRACKER,
        AOW_MUSIC_SOURCE_TRACKER, AOW_MUSIC_SOURCE_SOUNDTRACK, AOW_MUSIC_SOURCE_SOUNDTRACK, AOW_MUSIC_SOURCE_SOUNDTRACK};
    CHECK(aow_music_track_count() == 24);
    for (size_t i = 0; i < 24; ++i) {
        const aow_music_track_info_t *t = aow_music_track_by_index(i);
        CHECK(t && t->stem && *t->stem && t->it_path && *t->it_path && t->mp3_name && *t->mp3_name &&
              t->ogg_name && *t->ogg_name && t->title && *t->title && t->theme_tag && *t->theme_tag && t->cue != AOW_MUSIC_CUE_NONE);
        const char *paths[] = {t->stem, t->it_path, t->mp3_name, t->ogg_name};
        for (size_t j = 0; j < 4; ++j) {
            CHECK(aow_music_track_find_stem(paths[j]) == t); CHECK(strlen(paths[j]) < sizeof name);
            size_t k; for (k = 0; paths[j][k]; ++k) name[k] = paths[j][k] == '/' ? '\\' : (char)toupper((unsigned char)paths[j][k]);
            name[k] = '\0'; CHECK(aow_music_track_find_stem(name) == t);
        }
    }
    for (int cue = AOW_MUSIC_CUE_TITLE; cue <= AOW_MUSIC_CUE_VICTORY_SUNSET; ++cue) {
        size_t n = aow_music_tracks_for_cue((aow_music_cue_t)cue, NULL, 0); CHECK(n > 0); total += n;
    }
    CHECK(total == 24);
    for (size_t i = 0; i < sizeof names / sizeof names[0]; ++i)
        CHECK(aow_music_parse_source(names[i], &source) && source == expected[i]);
    CHECK(!aow_music_parse_source("invalid", &source)); ok = true;
cleanup: return ok;
}

static bool wav_extension(const char *path)
{
    size_t n = strlen(path);
    return n >= 4 && path[n - 4] == '.' && tolower((unsigned char)path[n - 3]) == 'w' &&
        tolower((unsigned char)path[n - 2]) == 'a' && tolower((unsigned char)path[n - 1]) == 'v';
}

static bool test_corpus(void)
{
    bool ok = false; const char *dir = getenv("AOW_DATA_DIR"), *zip = getenv("AOW_SOUNDTRACK_ZIP");
    bool have_dir = dir && *dir, have_zip = zip && *zip;
    aow_vfs_t *vfs = NULL; aow_it_module_t *it = NULL; aow_sfx_t *s = NULL;
    aow_music_stream_t *stream = NULL; aow_audio_t *audio = NULL; aow_vfs_list_t list = {0};
    int16_t *pcm = NULL;
    if (!have_dir) fprintf(stderr, "SKIP: AOW_DATA_DIR is unset\n");
    if (!have_zip) fprintf(stderr, "SKIP: AOW_SOUNDTRACK_ZIP is unset\n");
    if (!have_dir && !have_zip) return true;
    CHECK((vfs = aow_vfs_create()) != NULL); CHECK((pcm = malloc(22050 * 2 * sizeof *pcm)) != NULL);
    if (have_dir) {
        CHECK(aow_vfs_mount_dir(vfs, 0, "data", dir));
        for (size_t i = 0; i < 24; ++i) {
            const aow_music_track_info_t *t = aow_music_track_by_index(i); CHECK(t);
            fprintf(stderr, "corpus IT: %s\n", t->it_path);
            CHECK((it = aow_it_load_vfs(vfs, t->it_path, 44100)) != NULL);
            CHECK(aow_it_render_s16(it, pcm, 22050) == 22050 && nonzero(pcm, 44100));
            aow_it_info_t info;
            aow_it_get_info(it, &info);
            if (!info.stereo_output) {
                CHECK(centered(pcm, 22050));
                fprintf(stderr, "corpus IT centered: %s\n", t->it_path);
            }
            aow_it_destroy(it); it = NULL;
        }
        CHECK(aow_vfs_list(vfs, "Sfx", &list));
        size_t count = 0;
        for (size_t i = 0; i < list.count; ++i) if (wav_extension(list.items[i].path)) {
            fprintf(stderr, "corpus WAV: %s\n", list.items[i].path);
            CHECK((s = aow_sfx_load_wav_vfs(vfs, list.items[i].path)) != NULL);
            CHECK(aow_sfx_frame_count(s) > 0); aow_sfx_destroy(s); s = NULL; ++count;
        }
        CHECK(count > 0);
    }
    if (have_zip) {
        CHECK(aow_vfs_mount_zip(vfs, 1, "soundtrack", zip));
        for (size_t i = 0; i < 24; ++i) { const aow_music_track_info_t *t = aow_music_track_by_index(i); CHECK(t && aow_vfs_exists(vfs, t->mp3_name)); }
        if (aow_stream_codec_available(AOW_STREAM_CODEC_MP3)) {
            const char *names[] = {"Title.mp3", "Combat_defend.mp3", "Special_Sunset.mp3"};
            for (size_t i = 0; i < 3; ++i) {
                CHECK((stream = aow_stream_open_vfs(vfs, names[i], 44100)) != NULL);
                CHECK(aow_stream_get_source_rate(stream) == 44100);
                CHECK(aow_stream_render_s16(stream, pcm, 22050) == 22050 && nonzero(pcm, 44100));
                aow_stream_close(stream); stream = NULL;
            }
            if (have_dir) {
                aow_audio_config_t config = {44100, 512, true, vfs, NULL};
                CHECK((audio = aow_audio_create(&config)) != NULL);
                aow_audio_set_music_source(audio, AOW_MUSIC_SOURCE_AUTO);
                CHECK(aow_audio_play_music_track(audio, "TITLE", 0, true));
                CHECK(aow_audio_get_active_music_source(audio) == AOW_MUSIC_SOURCE_SOUNDTRACK);
                aow_audio_mix_frames(audio, pcm, 22050); CHECK(nonzero(pcm, 44100));
                CHECK(aow_audio_toggle_music_source(audio, 0.05f));
                CHECK(aow_audio_get_active_music_source(audio) == AOW_MUSIC_SOURCE_TRACKER);
                aow_audio_mix_frames(audio, pcm, 22050); CHECK(nonzero(pcm, 44100));
                CHECK(aow_audio_toggle_music_source(audio, 0.05f));
                CHECK(aow_audio_get_active_music_source(audio) == AOW_MUSIC_SOURCE_SOUNDTRACK);
                aow_audio_mix_frames(audio, pcm, 22050); CHECK(nonzero(pcm, 44100));
            }
        } else fprintf(stderr, "SKIP: MP3 codec unavailable\n");
    }
    ok = true;
cleanup:
    aow_audio_destroy(audio); aow_stream_close(stream); aow_sfx_destroy(s); aow_it_destroy(it);
    aow_vfs_list_free(&list); aow_vfs_destroy(vfs); free(pcm); return ok;
}

int main(void)
{
    const struct { const char *name; bool (*run)(void); } tests[] = {
        {"IT", test_it}, {"compressed", test_compressed}, {"WAV", test_wav},
        {"mixer", test_mixer}, {"mapping", test_mapping}, {"corpus", test_corpus}
    };
    for (size_t i = 0; i < sizeof tests / sizeof tests[0]; ++i) {
        if (!tests[i].run()) { fprintf(stderr, "FAIL: %s\n", tests[i].name); return 1; }
        fprintf(stderr, "PASS: %s\n", tests[i].name);
    }
    return 0;
}
