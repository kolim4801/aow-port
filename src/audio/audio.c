/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "audio/aow_audio.h"

#include <SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct aow_sfx { int16_t *samples; uint32_t frames, rate; uint8_t channels; };
typedef struct {
    const aow_sfx_t *sfx; double pos; float volume, pan, pitch;
    bool loop; uint32_t generation; uint64_t age;
} voice_t;
typedef struct {
    aow_it_module_t *it; aow_music_stream_t *stream;
    float gain, target, step; const aow_music_track_info_t *track;
    bool loop;
} deck_t;
typedef struct pcm_chunk {
    struct pcm_chunk *next; size_t frames; uint32_t rate; uint8_t channels;
    bool silent; size_t last_audible_frame;
    int16_t samples[];
} pcm_chunk_t;
struct aow_audio {
    uint32_t sample_rate; const aow_vfs_t *vfs; SDL_AudioDeviceID device;
    bool owns_sdl, muted; float master, music, sfx_volume;
    aow_music_source_t source; voice_t voices[AOW_AUDIO_SFX_CHANNELS];
    uint64_t age; deck_t active, outgoing;
    char *current_path; bool current_loop;
    pcm_chunk_t *pcm_head, *pcm_tail; double pcm_pos;
};

static float clampf_safe(float x, float lo, float hi)
{ if (!isfinite(x)) return lo; return x < lo ? lo : (x > hi ? hi : x); }
static void lock_audio(const aow_audio_t *a) { if (a->device) SDL_LockAudioDevice(a->device); }
static void unlock_audio(const aow_audio_t *a) { if (a->device) SDL_UnlockAudioDevice(a->device); }
static bool deck_valid(const deck_t *d) { return d->it || d->stream; }
static void deck_clear(deck_t *d)
{ if (d->it) aow_it_destroy(d->it); if (d->stream) aow_stream_close(d->stream); memset(d, 0, sizeof(*d)); }
static float fade_step(const aow_audio_t *a, float seconds)
{ return isfinite(seconds) && seconds > 0.0f ? (float)(1.0 / ((double)seconds * a->sample_rate)) : 1.0f; }
static void transition(aow_audio_t *a, deck_t *next, float seconds)
{
    deck_clear(&a->outgoing);
    if (seconds > 0.0f && isfinite(seconds) && deck_valid(&a->active)) {
        a->outgoing = a->active; a->outgoing.target = 0.0f;
        a->outgoing.step = fade_step(a, seconds);
    } else deck_clear(&a->active);
    a->active = *next;
    if (deck_valid(&a->active)) {
        a->active.gain = seconds > 0.0f && isfinite(seconds) ? 0.0f : 1.0f;
        a->active.target = 1.0f; a->active.step = fade_step(a, seconds);
    }
}

static int16_t decode_law(uint8_t v, bool alaw)
{
    int t, seg;
    if (alaw) {
        v ^= 0x55U; t = (v & 15U) << 4; seg = (v & 0x70U) >> 4;
        if (seg == 0) t += 8; else { t += 0x108; if (seg > 1) t <<= seg - 1; }
        return (int16_t)((v & 0x80U) ? t : -t);
    }
    v = (uint8_t)~v; t = ((v & 15U) << 3) + 0x84;
    t <<= (v & 0x70U) >> 4;
    return (int16_t)((v & 0x80U) ? 0x84 - t : t - 0x84);
}
aow_sfx_t *aow_sfx_create_pcm(const int16_t *samples, uint32_t frames, uint32_t rate, uint8_t channels)
{
    size_t count, bytes; aow_sfx_t *s;
    if (!samples || !frames || !rate || (channels != 1 && channels != 2) ||
        aow_mul_size_overflow(frames, channels, &count) || aow_mul_size_overflow(count, sizeof(*samples), &bytes)) return NULL;
    s = malloc(sizeof(*s)); if (!s) return NULL;
    s->samples = malloc(bytes); if (!s->samples) { free(s); return NULL; }
    memcpy(s->samples, samples, bytes); s->frames = frames; s->rate = rate; s->channels = channels; return s;
}
aow_sfx_t *aow_sfx_load_wav_memory(const uint8_t *data, size_t size)
{
    aow_reader_t r, p; uint8_t id[4]; uint32_t riff, n, rate = 0, data_size = 0;
    uint16_t tag = 0, channels = 0, bits = 0, align = 0, dummy16; uint32_t dummy32;
    size_t end, data_offset = 0, count, bytes, i; bool have_fmt = false, have_data = false;
    int16_t *pcm; aow_sfx_t *s;
    if (!data || size < 12) return NULL;
    aow_reader_init(&r, data, size);
    if (!aow_reader_read_bytes(&r,id,4) || memcmp(id,"RIFF",4) || !aow_reader_read_u32(&r,&riff) ||
        riff < 4 || (uint64_t)riff + 8U > size || !aow_reader_read_bytes(&r,id,4) || memcmp(id,"WAVE",4)) return NULL;
    end = (size_t)riff + 8;
    while (aow_reader_tell(&r) < end) {
        size_t start, padded;
        if (end - aow_reader_tell(&r) < 8 || !aow_reader_read_bytes(&r,id,4) || !aow_reader_read_u32(&r,&n)) return NULL;
        start = aow_reader_tell(&r); padded = (size_t)n + (n & 1U);
        if (padded < n || padded > end - start) return NULL;
        if (!memcmp(id,"fmt ",4) && !have_fmt) {
            if (n < 16 || !aow_reader_read_u16(&r,&tag) || !aow_reader_read_u16(&r,&channels) ||
                !aow_reader_read_u32(&r,&rate) || !aow_reader_read_u32(&r,&dummy32) ||
                !aow_reader_read_u16(&r,&align) || !aow_reader_read_u16(&r,&bits)) return NULL;
            have_fmt = true;
        } else if (!memcmp(id,"data",4) && !have_data) { data_offset = start; data_size = n; have_data = true; }
        if (!aow_reader_seek(&r,start + padded)) return NULL;
    }
    (void)dummy16;
    if (!have_fmt || !have_data || !rate || (channels != 1 && channels != 2) ||
        !((tag == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32)) ||
          (tag == 3 && bits == 32) || ((tag == 6 || tag == 7) && bits == 8)) ||
        align != channels * (bits / 8U) || !data_size || data_size % align) return NULL;
    count = data_size / (bits / 8U);
    if (aow_mul_size_overflow(count, sizeof(*pcm), &bytes)) return NULL;
    pcm = malloc(bytes); if (!pcm) return NULL;
    aow_reader_init(&p,data + data_offset,data_size);
    for (i = 0; i < count; ++i) {
        uint8_t b; uint16_t u16; uint32_t u32; float f;
        if (tag == 6 || tag == 7) { if (!aow_reader_read_u8(&p,&b)) goto bad; pcm[i] = decode_law(b,tag == 6); }
        else if (tag == 3) { if (!aow_reader_read_f32(&p,&f)) goto bad; f = clampf_safe(f,-1.0f,1.0f); pcm[i] = (int16_t)(f < 0 ? f * 32768.0f : f * 32767.0f); }
        else if (bits == 8) { if (!aow_reader_read_u8(&p,&b)) goto bad; pcm[i] = (int16_t)(((int)b - 128) * 256); }
        else if (bits == 16) { if (!aow_reader_read_u16(&p,&u16)) goto bad; pcm[i] = (int16_t)(u16 < 32768U ? (int32_t)u16 : (int32_t)u16 - 65536); }
        else if (bits == 24) { uint8_t x[3]; if (!aow_reader_read_bytes(&p,x,3)) goto bad; u16 = (uint16_t)((uint16_t)x[1] | ((uint16_t)x[2] << 8)); pcm[i] = (int16_t)(u16 < 32768U ? (int32_t)u16 : (int32_t)u16 - 65536); }
        else { if (!aow_reader_read_u32(&p,&u32)) goto bad; u16 = (uint16_t)(u32 >> 16); pcm[i] = (int16_t)(u16 < 32768U ? (int32_t)u16 : (int32_t)u16 - 65536); }
    }
    s = aow_sfx_create_pcm(pcm,data_size / align,rate,(uint8_t)channels); free(pcm); return s;
bad: free(pcm); return NULL;
}
aow_sfx_t *aow_sfx_load_wav_vfs(const aow_vfs_t *vfs, const char *path)
{ uint8_t *data; size_t size; aow_sfx_t *s; if (!vfs || !path || !aow_vfs_read_file(vfs,path,SIZE_MAX,&data,&size,NULL)) return NULL; s = aow_sfx_load_wav_memory(data,size); aow_free(data); return s; }
void aow_sfx_destroy(aow_sfx_t *s) { if (s) { free(s->samples); free(s); } }
uint32_t aow_sfx_frame_count(const aow_sfx_t *s) { return s ? s->frames : 0; }
uint32_t aow_sfx_sample_rate(const aow_sfx_t *s) { return s ? s->rate : 0; }
uint8_t aow_sfx_channels(const aow_sfx_t *s) { return s ? s->channels : 0; }

static void mix_internal(aow_audio_t *a, int16_t *out, size_t frames)
{
    size_t base;
    for (base = 0; base < frames;) {
        float accum[512] = {0}, temp[512]; size_t n = frames - base, i, j; deck_t *decks[2] = {&a->active,&a->outgoing};
        if (n > 256) n = 256;
        for (j = 0; j < 2; ++j) {
            deck_t *d = decks[j]; size_t got;
            if (!deck_valid(d)) continue;
            memset(temp,0,n * 2 * sizeof(*temp));
            got = d->it ? aow_it_render_f32(d->it,temp,n) : aow_stream_render_f32(d->stream,temp,n);
            if (got > n) got = n;
            for (i = 0; i < got; ++i) {
                accum[2*i] += temp[2*i] * d->gain * a->music;
                accum[2*i+1] += temp[2*i+1] * d->gain * a->music;
                if (d->gain < d->target) { d->gain += d->step; if (d->gain > d->target) d->gain = d->target; }
                else if (d->gain > d->target) { d->gain -= d->step; if (d->gain < d->target) d->gain = d->target; }
            }
            if (got < n || (d->target == 0.0f && d->gain <= 0.0f) || (d->it && aow_it_finished(d->it))) deck_clear(d);
        }
        for (j = 0; j < AOW_AUDIO_SFX_CHANNELS; ++j) {
            voice_t *v = &a->voices[j]; const aow_sfx_t *s = v->sfx; float l, r;
            if (!s) continue;
            if (s->channels == 1) { float angle = (v->pan + 1.0f) * 0.7853981633974483f; l = cosf(angle); r = sinf(angle); }
            else { l = v->pan > 0 ? 1.0f - v->pan : 1.0f; r = v->pan < 0 ? 1.0f + v->pan : 1.0f; }
            l *= v->volume * a->sfx_volume / 32768.0f; r *= v->volume * a->sfx_volume / 32768.0f;
            for (i = 0; i < n; ++i) {
                size_t idx, next; float frac, left, right;
                if (v->pos >= s->frames) { if (!v->loop) { v->sfx = NULL; break; } v->pos = fmod(v->pos,(double)s->frames); }
                idx = (size_t)v->pos; next = idx + 1 < s->frames ? idx + 1 : (v->loop ? 0 : idx); frac = (float)(v->pos - idx);
                left = s->samples[idx*s->channels] * (1.0f-frac) + s->samples[next*s->channels] * frac;
                right = s->channels == 2 ? s->samples[idx*2+1] * (1.0f-frac) + s->samples[next*2+1] * frac : left;
                accum[2*i] += left*l; accum[2*i+1] += right*r;
                v->pos += (double)s->rate * v->pitch / a->sample_rate;
            }
            if (!v->loop && v->pos >= s->frames) v->sfx = NULL;
        }
        for (i = 0; i < n && a->pcm_head; ++i) {
            double rem = 1.0;
            double sum_l = 0.0, sum_r = 0.0;
            while (rem > 1e-12 && a->pcm_head) {
                pcm_chunk_t *p = a->pcm_head;
                double step = (double)p->rate / (double)a->sample_rate;
                double span = rem * step;
                double avail = (double)p->frames - a->pcm_pos;
                double take = span < avail ? span : avail;
                if (take > 0.0) {
                    if (!p->silent) {
                        double cur = a->pcm_pos;
                        double end = cur + take;
                        size_t idx = (size_t)cur;
                        while (idx < p->frames && cur < end) {
                            double next_edge = (double)(idx + 1);
                            if (next_edge > end) next_edge = end;
                            double seg = next_edge - cur;
                            if (seg > 0.0) {
                                double w = seg / step;
                                sum_l += (double)p->samples[idx * p->channels] * w;
                                sum_r += (double)p->samples[idx * p->channels + (p->channels == 2)] * w;
                            }
                            cur = next_edge;
                            ++idx;
                        }
                    }
                    a->pcm_pos += take;
                    rem -= take / step;
                }
                if (a->pcm_pos >= (double)p->frames - 1e-12) {
                    a->pcm_pos = 0.0;
                    a->pcm_head = p->next;
                    if (!a->pcm_head) a->pcm_tail = NULL;
                    free(p);
                }
            }
            accum[2 * i] += (float)(sum_l * (a->sfx_volume / 32768.0));
            accum[2 * i + 1] += (float)(sum_r * (a->sfx_volume / 32768.0));
        }
        for (i = 0; i < n*2; ++i) { float x = a->muted ? 0.0f : accum[i]*a->master; x = clampf_safe(x,-1.0f,1.0f); out[base*2+i] = (int16_t)(x < 0 ? x*32768.0f : x*32767.0f); }
        base += n;
    }
}
static void audio_callback(void *userdata, Uint8 *stream, int len)
{ aow_audio_t *a = userdata; size_t frames = (size_t)len / (2 * sizeof(int16_t)); memset(stream,0,(size_t)len); mix_internal(a,(int16_t *)(void *)stream,frames); }
aow_audio_t *aow_audio_create(const aow_audio_config_t *config)
{
    aow_audio_t *a = calloc(1,sizeof(*a)); SDL_AudioSpec want, got;
    if (!a) return NULL;
    a->sample_rate = config && config->sample_rate ? config->sample_rate : AOW_AUDIO_DEFAULT_SAMPLE_RATE;
    if (a->sample_rate > (uint32_t)INT32_MAX) { free(a); return NULL; }
    a->vfs = config ? config->vfs : NULL; a->master = a->music = a->sfx_volume = 1.0f;
    if (config && config->options) aow_audio_apply_options(a,config->options);
    if (config && !config->headless) {
        SDL_SetMainReady();
        if (!(SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO) && SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) a->owns_sdl = true;
        if (SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO) {
            SDL_zero(want); want.freq = (int)a->sample_rate; want.format = AUDIO_S16SYS; want.channels = 2;
            want.samples = config->buffer_frames ? config->buffer_frames : 1024; want.callback = audio_callback; want.userdata = a;
            a->device = SDL_OpenAudioDevice(NULL,0,&want,&got,0);
            if (a->device) SDL_PauseAudioDevice(a->device,0);
        }
    }
    return a;
}
void aow_audio_destroy(aow_audio_t *a)
{ if (!a) return; if (a->device) { SDL_CloseAudioDevice(a->device); a->device = 0; } aow_audio_clear_pcm(a); deck_clear(&a->active); deck_clear(&a->outgoing); free(a->current_path); if (a->owns_sdl) SDL_QuitSubSystem(SDL_INIT_AUDIO); free(a); }
bool aow_audio_queue_pcm(aow_audio_t *a, const int16_t *samples, size_t frames,
                         uint32_t rate, uint8_t channels)
{
    size_t count, bytes; pcm_chunk_t *p;
    if (!a || !samples || !frames || !rate || rate > 192000u || (channels != 1 && channels != 2) ||
        aow_mul_size_overflow(frames, channels, &count) ||
        aow_mul_size_overflow(count, sizeof(*samples), &bytes) || bytes > SIZE_MAX - sizeof(*p)) return false;
    size_t last_audible = 0;
    for (size_t i = count; i > 0; --i) {
        if (samples[i - 1] != 0) {
            last_audible = (i - 1) / (size_t)channels + 1;
            break;
        }
    }
    bool silent = last_audible == 0;
    p = malloc(sizeof(*p) + (silent ? 0 : bytes)); if (!p) return false;
    p->next = NULL; p->frames = frames; p->rate = rate;
    p->channels = silent ? 1 : channels; p->silent = silent; p->last_audible_frame = last_audible;
    if (!silent) memcpy(p->samples, samples, bytes);
    lock_audio(a);
    if (a->pcm_tail) a->pcm_tail->next = p; else a->pcm_head = p;
    a->pcm_tail = p; unlock_audio(a); return true;
}
bool aow_audio_queue_silence(aow_audio_t *a, size_t frames, uint32_t rate)
{
    pcm_chunk_t *p;
    if (!a || !frames || !rate || rate > 192000u || (uint64_t)frames > (uint64_t)rate * 600u) return false;
    p = malloc(sizeof(*p));
    if (!p) return false;
    p->next = NULL; p->frames = frames; p->rate = rate; p->channels = 1; p->silent = true; p->last_audible_frame = 0;
    lock_audio(a);
    if (a->pcm_tail) a->pcm_tail->next = p; else a->pcm_head = p;
    a->pcm_tail = p; unlock_audio(a);
    return true;
}
void aow_audio_clear_pcm(aow_audio_t *a)
{
    pcm_chunk_t *p;
    if (!a) return;
    lock_audio(a);
    while ((p = a->pcm_head) != NULL) { a->pcm_head = p->next; free(p); }
    a->pcm_tail = NULL; a->pcm_pos = 0; unlock_audio(a);
}
void aow_audio_trim_pcm_to(aow_audio_t *a, double max_seconds)
{
    double total = 0.0, drop;
    pcm_chunk_t *p;
    if (!a || !isfinite(max_seconds)) return;
    if (max_seconds <= 0.0) { aow_audio_clear_pcm(a); return; }
    lock_audio(a);
    for (p = a->pcm_head; p; p = p->next) {
        double rem_frames = p == a->pcm_head ? (double)p->frames - a->pcm_pos : (double)p->frames;
        if (rem_frames > 0.0 && p->rate > 0) total += rem_frames / (double)p->rate;
    }
    if (total > max_seconds) {
        drop = total - max_seconds;
        while (a->pcm_head && drop > 1e-12) {
            double rem_frames;
            double chunk_sec;
            p = a->pcm_head;
            rem_frames = (double)p->frames - a->pcm_pos;
            if (rem_frames <= 0.0 || p->rate == 0) {
                a->pcm_head = p->next;
                if (!a->pcm_head) a->pcm_tail = NULL;
                a->pcm_pos = 0.0;
                free(p);
                continue;
            }
            chunk_sec = rem_frames / (double)p->rate;
            if (drop >= chunk_sec - 1e-12) {
                drop -= chunk_sec;
                a->pcm_head = p->next;
                if (!a->pcm_head) a->pcm_tail = NULL;
                a->pcm_pos = 0.0;
                free(p);
            } else {
                a->pcm_pos += drop * (double)p->rate;
                if (a->pcm_pos >= (double)p->frames) {
                    a->pcm_head = p->next;
                    if (!a->pcm_head) a->pcm_tail = NULL;
                    a->pcm_pos = 0.0;
                    free(p);
                }
                break;
            }
        }
    }
    unlock_audio(a);
}
bool aow_audio_pcm_pending(const aow_audio_t *a)
{
    bool pending;
    if (!a) return false;
    lock_audio(a);
    pending = a->pcm_head != NULL;
    unlock_audio(a);
    return pending;
}
bool aow_audio_pcm_has_audible(const aow_audio_t *a)
{
    bool found = false;
    if (!a) return false;
    lock_audio(a);
    for (const pcm_chunk_t *p = a->pcm_head; p; p = p->next) {
        if (p->silent) continue;
        size_t start_frame = (p == a->pcm_head && a->pcm_pos > 0.0) ? (size_t)a->pcm_pos : 0;
        if (start_frame < p->last_audible_frame) { found = true; break; }
    }
    unlock_audio(a);
    return found;
}
bool aow_audio_device_open(const aow_audio_t *a) { return a && a->device != 0; }
void aow_audio_set_paused(aow_audio_t *a, bool paused) { if (a && a->device) SDL_PauseAudioDevice(a->device, paused ? 1 : 0); }
uint32_t aow_audio_sample_rate(const aow_audio_t *a) { return a ? a->sample_rate : 0; }
void aow_audio_apply_options(aow_audio_t *a, const aow_options_t *o)
{ aow_music_source_t source; if (!a || !o) return; lock_audio(a); a->master = clampf_safe(o->audio.master_volume / 100.0f,0,1); a->music = clampf_safe(o->audio.music_volume / 100.0f,0,1); a->sfx_volume = clampf_safe(o->audio.sfx_volume / 100.0f,0,1); a->muted = o->audio.muted; if (aow_music_parse_source(o->audio.music_source,&source)) a->source = source; unlock_audio(a); }
void aow_audio_set_master_volume(aow_audio_t *a,float v) { if (a) { lock_audio(a); a->master = clampf_safe(v,0,1); unlock_audio(a); } }
void aow_audio_set_music_volume(aow_audio_t *a,float v) { if (a) { lock_audio(a); a->music = clampf_safe(v,0,1); unlock_audio(a); } }
void aow_audio_set_sfx_volume(aow_audio_t *a,float v) { if (a) { lock_audio(a); a->sfx_volume = clampf_safe(v,0,1); unlock_audio(a); } }
void aow_audio_set_muted(aow_audio_t *a,bool v) { if (a) { lock_audio(a); a->muted = v; unlock_audio(a); } }
void aow_audio_set_music_source(aow_audio_t *a,aow_music_source_t v) { if (a && v >= AOW_MUSIC_SOURCE_AUTO && v <= AOW_MUSIC_SOURCE_SOUNDTRACK) { lock_audio(a); a->source = v; unlock_audio(a); } }
aow_music_source_t aow_audio_get_music_source(const aow_audio_t *a) { aow_music_source_t s; if (!a) return AOW_MUSIC_SOURCE_AUTO; lock_audio(a); s=a->source; unlock_audio(a); return s; }
aow_music_source_t aow_audio_get_active_music_source(const aow_audio_t *a) { aow_music_source_t s; if (!a) return AOW_MUSIC_SOURCE_AUTO; lock_audio(a); s=a->active.it ? AOW_MUSIC_SOURCE_TRACKER : (a->active.stream ? AOW_MUSIC_SOURCE_SOUNDTRACK : AOW_MUSIC_SOURCE_AUTO); unlock_audio(a); return s; }
static voice_t *find_voice(aow_audio_t *a, aow_sfx_handle_t h)
{ unsigned slot = h & 255U; if (!h || slot >= AOW_AUDIO_SFX_CHANNELS || !a->voices[slot].sfx || a->voices[slot].generation != (h >> 8)) return NULL; return &a->voices[slot]; }
aow_sfx_handle_t aow_audio_play_sfx(aow_audio_t *a,const aow_sfx_t *s,const aow_sfx_play_params_t *p)
{
    size_t i, slot = 0; voice_t *v; if (!a || !s) return 0; lock_audio(a);
    for (i=0;i<AOW_AUDIO_SFX_CHANNELS;++i) { if (!a->voices[i].sfx) { slot=i; break; } if ((a->voices[slot].loop && !a->voices[i].loop) || (a->voices[slot].loop == a->voices[i].loop && a->voices[i].age < a->voices[slot].age)) slot=i; }
    v=&a->voices[slot]; v->generation = (v->generation + 1U) & 0xffffffU; if (!v->generation) v->generation=1;
    v->sfx=s; v->pos=0; v->age=++a->age; v->volume=clampf_safe(p ? p->volume : 1,0,4); v->pan=clampf_safe(p ? p->pan : 0,-1,1); v->pitch=clampf_safe(p ? p->pitch : 1,0.125f,4); v->loop=p && p->loop;
    { aow_sfx_handle_t h=(v->generation << 8) | (uint32_t)slot; unlock_audio(a); return h; }
}
bool aow_audio_sfx_is_playing(const aow_audio_t *a,aow_sfx_handle_t h) { bool b; if (!a) return false;
    lock_audio(a); b=find_voice((aow_audio_t *)a,h)!=NULL; unlock_audio(a); return b; }
void aow_audio_sfx_set_params(aow_audio_t *a,aow_sfx_handle_t h,float volume,float pan,float pitch) { voice_t *v; if (!a) return; lock_audio(a); v=find_voice(a,h); if (v) { v->volume=clampf_safe(volume,0,4); v->pan=clampf_safe(pan,-1,1); v->pitch=clampf_safe(pitch,0.125f,4); } unlock_audio(a); }
void aow_audio_stop_sfx(aow_audio_t *a,aow_sfx_handle_t h) { voice_t *v; if (!a) return; lock_audio(a); v=find_voice(a,h); if (v) v->sfx=NULL; unlock_audio(a); }
void aow_audio_stop_sfx_buffer(aow_audio_t *a,const aow_sfx_t *s) { size_t i; if (!a || !s) return; lock_audio(a); for(i=0;i<AOW_AUDIO_SFX_CHANNELS;++i) if(a->voices[i].sfx==s) a->voices[i].sfx=NULL; unlock_audio(a); }
void aow_audio_stop_all_sfx(aow_audio_t *a) { size_t i; if (!a) return; lock_audio(a); for(i=0;i<AOW_AUDIO_SFX_CHANNELS;++i) a->voices[i].sfx=NULL; unlock_audio(a); }
size_t aow_audio_active_sfx_count(const aow_audio_t *a) { size_t i,n=0; if (!a) return 0; lock_audio(a); for(i=0;i<AOW_AUDIO_SFX_CHANNELS;++i) if(a->voices[i].sfx) ++n; unlock_audio(a); return n; }
static bool install_music(aow_audio_t *a, deck_t *d, const char *path, float fade, bool loop)
{
    char *copy = NULL; size_t len;
    if (!deck_valid(d)) return false;
    if (path) { len = strlen(path); if (len == SIZE_MAX || !(copy = malloc(len+1))) { deck_clear(d); return false; } memcpy(copy,path,len+1); }
    if (d->it) aow_it_set_looping(d->it,loop); else aow_stream_set_looping(d->stream,loop);
    d->loop=loop; lock_audio(a); transition(a,d,fade); free(a->current_path); a->current_path=copy; a->current_loop=loop; unlock_audio(a); return true;
}
static aow_music_stream_t *open_soundtrack(const aow_audio_t *a,const char *name)
{
    char *path; size_t len; aow_music_stream_t *s;
    if (!name || !*name || !a->vfs) return NULL;
    len=strlen(name); if (len > SIZE_MAX-12) return NULL; path=malloc(len+12); if (!path) return NULL;
    memcpy(path,"Soundtrack/",11); memcpy(path+11,name,len+1);
    s=aow_stream_open_vfs(a->vfs,path,a->sample_rate); free(path);
    if (!s) s=aow_stream_open_vfs(a->vfs,name,a->sample_rate);
    return s;
}
bool aow_audio_play_music_track(aow_audio_t *a,const char *path,float fade,bool loop)
{
    deck_t d={0}; const aow_music_track_info_t *track; aow_music_source_t source;
    if (!a || !path || !a->vfs) return false;
    track=aow_music_track_find_stem(path); source=aow_audio_get_music_source(a);
    if (track) {
        if (source != AOW_MUSIC_SOURCE_TRACKER) { d.stream=open_soundtrack(a,track->mp3_name); if (!d.stream) d.stream=open_soundtrack(a,track->ogg_name); }
        if (!d.stream && track->it_path) d.it=aow_it_load_vfs(a->vfs,track->it_path,a->sample_rate);
    } else {
        if (source != AOW_MUSIC_SOURCE_TRACKER) d.stream=aow_stream_open_vfs(a->vfs,path,a->sample_rate);
        if (!d.stream) d.it=aow_it_load_vfs(a->vfs,path,a->sample_rate);
        if (!d.it && !d.stream && source == AOW_MUSIC_SOURCE_TRACKER) d.stream=aow_stream_open_vfs(a->vfs,path,a->sample_rate);
    }
    d.track=track; return install_music(a,&d,path,fade,loop);
}
bool aow_audio_play_music_cue(aow_audio_t *a,aow_music_cue_t cue,uint32_t variant,float fade)
{
    const aow_music_track_info_t *tracks[AOW_MUSIC_TRACK_COUNT]; size_t count=aow_music_tracks_for_cue(cue,tracks,AOW_MUSIC_TRACK_COUNT);
    if (!count) return false;
    if (count > AOW_MUSIC_TRACK_COUNT) count=AOW_MUSIC_TRACK_COUNT;
    return aow_audio_play_music_track(a,tracks[variant % count]->stem,fade,cue != AOW_MUSIC_CUE_VICTORY_SUNSET);
}
bool aow_audio_toggle_music_source(aow_audio_t *a,float fade)
{
    aow_music_source_t source; char *path=NULL; bool loop, result=true; size_t len;
    if (!a) return false;
    lock_audio(a);
    source=a->source == AOW_MUSIC_SOURCE_AUTO ? (a->active.stream ? AOW_MUSIC_SOURCE_TRACKER : AOW_MUSIC_SOURCE_SOUNDTRACK) : (a->source == AOW_MUSIC_SOURCE_TRACKER ? AOW_MUSIC_SOURCE_SOUNDTRACK : AOW_MUSIC_SOURCE_TRACKER);
    if (a->current_path && deck_valid(&a->active)) { len=strlen(a->current_path); path=malloc(len+1); if (!path) { unlock_audio(a); return false; } memcpy(path,a->current_path,len+1); }
    loop=a->current_loop; a->source=source; unlock_audio(a);
    if (path) { result=aow_audio_play_music_track(a,path,fade,loop); free(path); } return result;
}
bool aow_audio_play_music_it_memory(aow_audio_t *a,const uint8_t *data,size_t size,float fade,bool loop)
{ deck_t d={0}; if (!a || !data) return false; d.it=aow_it_load_memory(data,size,a->sample_rate); return install_music(a,&d,NULL,fade,loop); }
bool aow_audio_play_music_stream_memory(aow_audio_t *a,const uint8_t *data,size_t size,aow_stream_codec_t codec,float fade,bool loop)
{ deck_t d={0}; if (!a || !data) return false; d.stream=aow_stream_open_memory(data,size,codec,a->sample_rate); return install_music(a,&d,NULL,fade,loop); }
void aow_audio_stop_music(aow_audio_t *a,float fade)
{ deck_t empty={0}; if (!a) return; lock_audio(a); transition(a,&empty,fade); free(a->current_path); a->current_path=NULL; unlock_audio(a); }
bool aow_audio_music_is_playing(const aow_audio_t *a)
{ bool playing; if (!a) return false;
    lock_audio(a); playing=deck_valid(&a->active) || deck_valid(&a->outgoing); unlock_audio(a); return playing; }
const aow_music_track_info_t *aow_audio_current_track(const aow_audio_t *a)
{ const aow_music_track_info_t *track; if (!a) return NULL; lock_audio(a); track=a->active.track; unlock_audio(a); return track; }
void aow_audio_mix_frames(aow_audio_t *a,int16_t *out,size_t frames)
{ if (!a || !out || frames > SIZE_MAX/(2*sizeof(*out))) return; lock_audio(a); mix_internal(a,out,frames); unlock_audio(a); }
