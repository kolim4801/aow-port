/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "audio/aow_audio.h"

#include <SDL.h>
#include <limits.h>
#include <stdalign.h>
#include <string.h>

#define TRACK(id, stem, ext, name, title, cue, tag) \
    {id, stem, "Songs/" stem ext, name ".mp3", name ".ogg", title, AOW_MUSIC_CUE_##cue, tag}

static const aow_music_track_info_t tracks[] = {
    TRACK(0, "TITLE", ".IT", "Title", "Age of Wonders Title", TITLE, "title"),
    TRACK(1, "CARVED", ".IT", "Carved", "Carved In Stone", STRATEGIC_PEACE, "dwarf"),
    TRACK(2, "CLOUDS", ".IT", "Clouds", "Clouds And Feuds", STRATEGIC_PEACE, "peace"),
    TRACK(3, "CONTENT", ".IT", "Content", "Content Workforce", STRATEGIC_PEACE, "peace"),
    TRACK(4, "Combat/DEFEND", ".IT", "Combat_defend", "Defenders", COMBAT_DEFEND, "combat"),
    TRACK(5, "Combat/OUTNUM", ".IT", "Combat_outnum", "Outnumbered", COMBAT_OUTNUM, "combat"),
    TRACK(6, "Combat/RACES", ".IT", "Combat_races", "Races At War", COMBAT_RACES, "combat"),
    TRACK(7, "DAMN", ".IT", "Damn", "Tranquil", STRATEGIC_PEACE, "peace"),
    TRACK(8, "Decept", ".it", "Decept", "Peacefully Deceptive", STRATEGIC_PEACE, "peace"),
    TRACK(9, "HEARTWOO", ".IT", "Heartwoo", "Heartwood Forest", STRATEGIC_PEACE, "elf"),
    TRACK(10, "HIGHMEN", ".IT", "Highmen", "Highmen Theme", STRATEGIC_PEACE, "highmen"),
    TRACK(11, "Lovdeath", ".it", "Lovdeath", "Love & Death", STRATEGIC_TENSION, "tension"),
    TRACK(12, "MACABRE", ".IT", "Macabre", "Battle Macabre", STRATEGIC_TENSION, "undead"),
    TRACK(13, "MIRAGES", ".IT", "Mirages", "Mirages", STRATEGIC_PEACE, "desert"),
    TRACK(14, "MOUNTAIN", ".IT", "Mountain", "Mountain Song", STRATEGIC_PEACE, "dwarf"),
    TRACK(15, "NATURE", ".IT", "Nature", "Nature's Embrace", STRATEGIC_PEACE, "elf"),
    TRACK(16, "PASTPRES", ".IT", "Pastpres", "Of Past And Present Times", STRATEGIC_PEACE, "peace"),
    TRACK(17, "PERIL", ".IT", "Peril", "Perilous Quest", STRATEGIC_TENSION, "tension"),
    TRACK(18, "REMARCH", ".IT", "Remarch", "March Of The Halflings", STRATEGIC_PEACE, "halfling"),
    TRACK(19, "Ruins", ".it", "Ruins", "Ruins", STRATEGIC_TENSION, "tension"),
    TRACK(20, "SNOWSCAP", ".IT", "Snowscap", "Snowscapes", STRATEGIC_PEACE, "frostling"),
    TRACK(21, "Special/Sunset", ".it", "Special_Sunset", "Victory Sunset", VICTORY_SUNSET, "victory"),
    TRACK(22, "THROUGH", ".IT", "Through", "Through Hostile Territory", STRATEGIC_TENSION, "tension"),
    TRACK(23, "Truth", ".it", "Truth", "Truth", STRATEGIC_PEACE, "peace")
};
#undef TRACK
_Static_assert(SDL_arraysize(tracks) == AOW_MUSIC_TRACK_COUNT, "track count");

size_t aow_music_track_count(void)
{
    return SDL_arraysize(tracks);
}

const aow_music_track_info_t *aow_music_track_by_index(size_t index)
{
    return index < aow_music_track_count() ? &tracks[index] : NULL;
}

const aow_music_track_info_t *aow_music_track_find_stem(const char *path)
{
    if (!path) return NULL;
    path += strspn(path, "/\\");
    size_t n = strlen(path);
    while (n && (path[n - 1] == '/' || path[n - 1] == '\\')) --n;
    if (!n || n >= 64) return NULL;

    char key[64];
    for (size_t i = 0; i < n; ++i) key[i] = path[i] == '\\' ? '/' : path[i];
    key[n] = '\0';
    char *ext = strrchr(key, '.');
    if (ext && (!SDL_strcasecmp(ext, ".it") || !SDL_strcasecmp(ext, ".mp3") ||
                !SDL_strcasecmp(ext, ".ogg"))) *ext = '\0';
    const char *stem = SDL_strncasecmp(key, "Songs/", 6) == 0 ? key + 6 : key;
    n = strlen(stem);
    for (size_t i = 0; i < aow_music_track_count(); ++i) {
        const aow_music_track_info_t *t = &tracks[i];
        if (!SDL_strcasecmp(stem, t->stem) ||
            (strlen(t->mp3_name) == n + 4 && !SDL_strncasecmp(stem, t->mp3_name, n)))
            return t;
    }
    return NULL;
}

size_t aow_music_tracks_for_cue(aow_music_cue_t cue,
                                const aow_music_track_info_t **out_tracks,
                                size_t max_tracks)
{
    size_t count = 0;
    for (size_t i = 0; i < aow_music_track_count(); ++i) {
        if (tracks[i].cue != cue) continue;
        if (out_tracks && count < max_tracks) out_tracks[count] = &tracks[i];
        ++count;
    }
    return count;
}

bool aow_music_parse_source(const char *name, aow_music_source_t *out_source)
{
    if (!name || !out_source) return false;
    if (!SDL_strcasecmp(name, "auto"))
        *out_source = AOW_MUSIC_SOURCE_AUTO;
    else if (!SDL_strcasecmp(name, "tracker") || !SDL_strcasecmp(name, "it"))
        *out_source = AOW_MUSIC_SOURCE_TRACKER;
    else if (!SDL_strcasecmp(name, "soundtrack") || !SDL_strcasecmp(name, "mp3") ||
             !SDL_strcasecmp(name, "ogg"))
        *out_source = AOW_MUSIC_SOURCE_SOUNDTRACK;
    else return false;
    return true;
}

/* Runtime ABI. Successful loads stay resident for the process lifetime. */
typedef struct mpg123_handle_struct mpg123_handle;
enum {
    MPG123_OK = 0, MPG123_NEED_MORE = -10, MPG123_NEW_FORMAT = -11, MPG123_DONE = -12,
    MPG123_ADD_FLAGS = 2, MPG123_QUIET = 0x20, MPG123_ENC_SIGNED_16 = 0x0d0
};

static struct {
    int (*init)(void);
    mpg123_handle *(*create)(const char *, int *);
    int (*param)(mpg123_handle *, int, long, double);
    int (*open_feed)(mpg123_handle *);
    int (*feed)(mpg123_handle *, const unsigned char *, size_t);
    int (*read)(mpg123_handle *, unsigned char *, size_t, size_t *);
    int (*getformat)(mpg123_handle *, long *, int *, int *);
    int (*format_none)(mpg123_handle *);
    int (*format)(mpg123_handle *, long, int, int);
    int (*close)(mpg123_handle *);
    void (*destroy)(mpg123_handle *);
} mp;

typedef struct {
    size_t (*read_func)(void *, size_t, size_t, void *);
    int (*seek_func)(void *, int64_t, int);
    int (*close_func)(void *);
    long (*tell_func)(void *);
} ov_callbacks;

typedef struct OggVorbis_File OggVorbis_File;
typedef struct vorbis_info vorbis_info;
typedef struct { int version, channels; long rate; } info_prefix;

static struct {
    int (*open_callbacks)(void *, OggVorbis_File *, const char *, long, ov_callbacks);
    vorbis_info *(*info)(OggVorbis_File *, int);
    long (*read)(OggVorbis_File *, char *, int, int, int, int, int *);
    int (*pcm_seek)(OggVorbis_File *, int64_t);
    int (*clear)(OggVorbis_File *);
} ov;

#define LOAD(fn, name) do { \
    void *sym = SDL_LoadFunction(lib, name); \
    if (!sym) return false; \
    _Static_assert(sizeof(fn) == sizeof sym, "function pointer size"); \
    memcpy(&(fn), &sym, sizeof sym); \
} while (0)

static bool bind_mp3(void *lib)
{
    LOAD(mp.init, "mpg123_init");
    LOAD(mp.create, "mpg123_new");
    LOAD(mp.param, "mpg123_param");
    LOAD(mp.open_feed, "mpg123_open_feed");
    LOAD(mp.feed, "mpg123_feed");
    LOAD(mp.read, "mpg123_read");
    LOAD(mp.getformat, "mpg123_getformat");
    LOAD(mp.format_none, "mpg123_format_none");
    LOAD(mp.format, "mpg123_format");
    LOAD(mp.close, "mpg123_close");
    LOAD(mp.destroy, "mpg123_delete");
    return mp.init() == MPG123_OK;
}

static bool bind_ogg(void *lib)
{
    LOAD(ov.open_callbacks, "ov_open_callbacks");
    LOAD(ov.info, "ov_info");
    LOAD(ov.read, "ov_read");
    LOAD(ov.pcm_seek, "ov_pcm_seek");
    LOAD(ov.clear, "ov_clear");
    return true;
}
#undef LOAD

bool aow_stream_codec_available(aow_stream_codec_t codec)
{
    static const char *const names[][4] = {
        { "libmpg123.so.0", "libmpg123.so", "libmpg123.dylib", "libmpg123-0.dll" },
        { "libvorbisfile.so.3", "libvorbisfile.so", "libvorbisfile.dylib", "libvorbisfile-3.dll" }
    };
    static SDL_SpinLock lock;
    static bool tried[2], loaded[2];
    if (codec != AOW_STREAM_CODEC_MP3 && codec != AOW_STREAM_CODEC_OGG) return false;
    unsigned idx = codec == AOW_STREAM_CODEC_MP3 ? 0 : 1;
    SDL_AtomicLock(&lock);
    if (!tried[idx]) {
        tried[idx] = true;
        for (size_t i = 0; i < SDL_arraysize(names[idx]); ++i) {
            void *lib = SDL_LoadObject(names[idx][i]);
            if (!lib) continue;
            loaded[idx] = idx ? bind_ogg(lib) : bind_mp3(lib);
            if (loaded[idx]) break;
            SDL_UnloadObject(lib);
        }
    }
    bool ok = loaded[idx];
    SDL_AtomicUnlock(&lock);
    return ok;
}

typedef struct { int16_t left, right; } stereo_frame;

struct aow_music_stream {
    aow_stream_codec_t codec;
    uint8_t *data;
    size_t size, offset;
    mpg123_handle *mh;
    alignas(max_align_t) uint8_t vf_storage[2048];
    OggVorbis_File *vf;
    uint32_t source_rate, target_rate;
    int channels;
    int16_t pcm[4096];
    size_t pos, count;
    stereo_frame current, next;
    uint64_t phase;
    bool looping, have_current, have_next;
};

static size_t mem_read(void *dst, size_t size, size_t count, void *ctx)
{
    aow_music_stream_t *s = ctx;
    if (!size) return 0;
    size_t available = (s->size - s->offset) / size;
    if (count > available) count = available;
    memcpy(dst, s->data + s->offset, count * size);
    s->offset += count * size;
    return count;
}

static int mem_seek(void *ctx, int64_t offset, int whence)
{
    aow_music_stream_t *s = ctx;
    int64_t base;
    switch (whence) {
    case SEEK_SET: base = 0; break;
    case SEEK_CUR: base = (int64_t)s->offset; break;
    case SEEK_END: base = (int64_t)s->size; break;
    default: return -1;
    }
    if (offset < -base || offset > (int64_t)s->size - base) return -1;
    s->offset = (size_t)(base + offset);
    return 0;
}

static int mem_close(void *ctx)
{
    (void)ctx;
    return 0;
}

static long mem_tell(void *ctx)
{
    return (long)((aow_music_stream_t *)ctx)->offset;
}

static bool check_format(aow_music_stream_t *s, long rate, int channels)
{
    if (rate <= 0 || (unsigned long)rate > UINT32_MAX ||
        (channels != 1 && channels != 2)) return false;
    if (s->source_rate)
        return s->source_rate == (uint32_t)rate && s->channels == channels;
    s->source_rate = (uint32_t)rate;
    s->channels = channels;
    return true;
}

static size_t read_mp3(aow_music_stream_t *s)
{
    for (;;) {
        size_t bytes = 0;
        int rc = mp.read(s->mh, (unsigned char *)s->pcm, sizeof s->pcm, &bytes);
        if (rc == MPG123_NEW_FORMAT || (!s->source_rate && bytes)) {
            long rate;
            int channels, encoding;
            if (mp.getformat(s->mh, &rate, &channels, &encoding) != MPG123_OK ||
                encoding != MPG123_ENC_SIGNED_16 || !check_format(s, rate, channels))
                return 0;
        }
        if (rc == MPG123_DONE) return bytes;
        if (rc != MPG123_OK && rc != MPG123_NEW_FORMAT && rc != MPG123_NEED_MORE)
            return 0;
        if (bytes) return bytes;
        if (rc == MPG123_NEW_FORMAT) continue;
        size_t chunk = s->size - s->offset;
        if (chunk > 4096) chunk = 4096;
        if (!chunk || mp.feed(s->mh, s->data + s->offset, chunk) != MPG123_OK)
            return 0;
        s->offset += chunk;
    }
}

static size_t read_ogg(aow_music_stream_t *s)
{
    int link = 0;
    long bytes = ov.read(s->vf, (char *)s->pcm, sizeof s->pcm,
                         SDL_BYTEORDER == SDL_BIG_ENDIAN, 2, 1, &link);
    if (bytes <= 0) return 0;
    const vorbis_info *info = ov.info(s->vf, link);
    if (!info) return 0;
    info_prefix prefix;
    memcpy(&prefix, info, sizeof prefix);
    if (!check_format(s, prefix.rate, prefix.channels)) return 0;
    return (size_t)bytes;
}

static bool refill(aow_music_stream_t *s)
{
    size_t bytes = s->mh ? read_mp3(s) : read_ogg(s);
    s->pos = s->count = 0;
    if (!bytes || !s->channels || bytes % (sizeof(int16_t) * s->channels)) return false;
    s->count = bytes / sizeof(int16_t);
    return true;
}

static bool open_mp3(aow_music_stream_t *s)
{
    static const long rates[] = {8000, 11025, 12000, 16000, 22050, 24000,
                                 32000, 44100, 48000};
    s->mh = mp.create(NULL, NULL);
    if (!s->mh || mp.param(s->mh, MPG123_ADD_FLAGS, MPG123_QUIET, 0.0) != MPG123_OK ||
        mp.format_none(s->mh) != MPG123_OK) return false;
    for (size_t i = 0; i < SDL_arraysize(rates); ++i) {
        if (mp.format(s->mh, rates[i], 1 | 2, MPG123_ENC_SIGNED_16) != MPG123_OK)
            return false;
    }
    return mp.open_feed(s->mh) == MPG123_OK;
}

static bool open_ogg(aow_music_stream_t *s)
{
    const ov_callbacks callbacks = {mem_read, mem_seek, mem_close, mem_tell};
    OggVorbis_File *vf = (OggVorbis_File *)(void *)s->vf_storage;
    if (s->size > LONG_MAX || ov.open_callbacks(s, vf, NULL, 0, callbacks) != 0)
        return false;
    s->vf = vf;
    return true;
}

void aow_stream_close(aow_music_stream_t *s)
{
    if (!s) return;
    if (s->mh) {
        mp.close(s->mh);
        mp.destroy(s->mh);
    }
    if (s->vf) ov.clear(s->vf);
    aow_free(s->data);
    aow_free(s);
}

static aow_music_stream_t *open_owned(uint8_t *data, size_t size,
                                      aow_stream_codec_t codec, uint32_t target_rate)
{
    if (codec == AOW_STREAM_CODEC_NONE) {
        if (size >= 4 && !memcmp(data, "OggS", 4))
            codec = AOW_STREAM_CODEC_OGG;
        else if ((size >= 3 && !memcmp(data, "ID3", 3)) ||
                 (size >= 2 && data[0] == 0xff && (data[1] & 0xe0) == 0xe0))
            codec = AOW_STREAM_CODEC_MP3;
    }
    aow_music_stream_t *s = NULL;
    if (size && aow_stream_codec_available(codec)) s = aow_calloc(1, sizeof *s);
    if (!s) {
        aow_free(data);
        return NULL;
    }
    s->data = data;
    s->size = size;
    s->codec = codec;
    s->target_rate = target_rate ? target_rate : AOW_AUDIO_DEFAULT_SAMPLE_RATE;
    bool opened = codec == AOW_STREAM_CODEC_MP3 ? open_mp3(s) : open_ogg(s);
    /* Keep the first decoded block so probing never drops samples. */
    if (!opened || !refill(s)) {
        aow_stream_close(s);
        return NULL;
    }
    return s;
}

aow_music_stream_t *aow_stream_open_memory(const uint8_t *data, size_t size,
                                            aow_stream_codec_t hint, uint32_t rate)
{
    if (!data || !size) return NULL;
    uint8_t *copy = aow_malloc(size);
    if (!copy) return NULL;
    memcpy(copy, data, size);
    return open_owned(copy, size, hint, rate);
}

aow_music_stream_t *aow_stream_open_vfs(const aow_vfs_t *vfs, const char *path,
                                         uint32_t rate)
{
    uint8_t *data;
    size_t size;
    if (!vfs || !path || !aow_vfs_read_file(vfs, path, SIZE_MAX, &data, &size, NULL))
        return NULL;
    return open_owned(data, size, AOW_STREAM_CODEC_NONE, rate);
}

aow_stream_codec_t aow_stream_get_codec(const aow_music_stream_t *s)
{
    return s ? s->codec : AOW_STREAM_CODEC_NONE;
}

uint32_t aow_stream_get_source_rate(const aow_music_stream_t *s)
{
    return s ? s->source_rate : 0;
}

void aow_stream_set_looping(aow_music_stream_t *s, bool loop)
{
    if (s) s->looping = loop;
}

static bool rewind_decoder(aow_music_stream_t *s)
{
    s->pos = s->count = 0;
    if (s->mh) {
        s->offset = 0;
        if (mp.close(s->mh) != MPG123_OK || mp.open_feed(s->mh) != MPG123_OK)
            return false;
    } else if (ov.pcm_seek(s->vf, 0) != 0) return false;
    return refill(s);
}

bool aow_stream_reset(aow_music_stream_t *s)
{
    if (!s) return false;
    s->phase = 0;
    s->have_current = s->have_next = false;
    return rewind_decoder(s);
}

static bool take_frame(aow_music_stream_t *s, stereo_frame *frame)
{
    if (s->pos == s->count && !refill(s)) return false;
    frame->left = s->pcm[s->pos++];
    frame->right = s->channels == 1 ? frame->left : s->pcm[s->pos++];
    return true;
}

/* Phase is in units of 1/target_rate source frames. Preserve the fractional
 * remainder across render calls and loop boundaries. */
static size_t render(aow_music_stream_t *s, float *f32, int16_t *s16, size_t frames)
{
    if (!s || (!f32 && !s16) || !frames) return 0;
    if (!s->have_current) {
        s->have_current = take_frame(s, &s->current);
        if (!s->have_current) return 0;
        s->have_next = take_frame(s, &s->next);
    }
    for (size_t i = 0; i < frames; ++i) {
        while (s->phase) {
            if (!s->have_next && s->looping && rewind_decoder(s))
                s->have_next = take_frame(s, &s->next);
            if (s->phase < s->target_rate) break;
            if (!s->have_next) return i;
            s->phase -= s->target_rate;
            s->current = s->next;
            s->have_next = take_frame(s, &s->next);
        }
        stereo_frame a = s->current, b = s->have_next ? s->next : a;
        float t = (float)s->phase / s->target_rate;
        float left = a.left + (b.left - a.left) * t;
        float right = a.right + (b.right - a.right) * t;
        if (f32) {
            *f32++ = left / 32768.0f;
            *f32++ = right / 32768.0f;
        } else {
            *s16++ = (int16_t)left;
            *s16++ = (int16_t)right;
        }
        s->phase += s->source_rate;
    }
    return frames;
}

size_t aow_stream_render_f32(aow_music_stream_t *s, float *out, size_t frames)
{
    return render(s, out, NULL, frames);
}

size_t aow_stream_render_s16(aow_music_stream_t *s, int16_t *out, size_t frames)
{
    return render(s, NULL, out, frames);
}
