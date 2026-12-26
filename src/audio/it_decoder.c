/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "audio/aow_audio.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct { int8_t value; uint16_t tick; } it_node_t;
typedef struct {
    uint8_t flags, count, loop_begin, loop_end, sustain_begin, sustain_end;
    it_node_t nodes[25];
} it_envelope_t;
typedef struct {
    uint8_t nna, dct, dca, pps, ppc, gbv, dfp, rv, rp;
    uint8_t old_flags, old_vls, old_vle, old_sls, old_sle, old_dnc;
    uint16_t fadeout;
    uint8_t keyboard[120][2], old_envelope[200], old_nodes[50];
    it_envelope_t volume, pan, pitch;
} it_instrument_t;
typedef struct {
    uint8_t gvl, flags, volume, cvt, dfp, vis, vid, vir, vit;
    uint32_t length, loop_begin, loop_end, c5_speed, sustain_begin, sustain_end, sample_ptr;
    int16_t *pcm;
} it_sample_t;
typedef struct { uint8_t mask, note, instrument, volume, command, parameter; } it_cell_t;
typedef struct { uint16_t rows; it_cell_t *cells; } it_pattern_t;
typedef struct {
    unsigned tick;
    bool done, enabled;
    double value;
} it_cursor_t;

typedef struct {
    bool active, background, key_off, fading, reverse;
    unsigned owner, sample, instrument, note, nna, auto_phase, ramp;
    uint64_t age;
    int volume, pan, chan_vol, fadeout;
    double pos, base_freq, freq, auto_depth;
    double gain_l, gain_r, target_l, target_r;
    it_cursor_t env[3];
} it_voice_t;

typedef struct {
    unsigned voice, instrument, sample, note, high_off, loop_row, loops;
    unsigned phase[3], wave[3], tremor, retrig, delay;
    int volume, pan, chan_vol, vol_mod, pan_mod;
    double target, pitch_mod;
    uint8_t memory[27], column_memory[6];
    it_cell_t cell;
} it_play_channel_t;
struct aow_it_module {
    aow_it_info_t info;
    uint8_t pwd, channel_pan[64], channel_volume[64], *orders;
    it_instrument_t *instruments;
    it_sample_t *samples;
    it_pattern_t *patterns;
    bool looping, finished;
    it_play_channel_t channels[64];
    unsigned order, row, tick, speed, tempo, global_volume;
    it_voice_t voices[64];
    uint64_t age;
    uint32_t rng;
    unsigned delay;
    int jump, break_row, loop_row;
    double tick_left;
};

static bool span(size_t size, size_t offset, size_t count)
{ return offset <= size && count <= size - offset; }
static uint16_t le16(const uint8_t *p)
{ return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8)); }
static uint32_t le32(const uint8_t *p)
{ return (uint32_t)le16(p) | ((uint32_t)le16(p + 2) << 16); }
static int32_t signed_bits(uint32_t value, unsigned width)
{
    uint32_t sign = UINT32_C(1) << (width - 1);
    return (int32_t)(value ^ sign) - (int32_t)sign;
}
typedef struct { const uint8_t *data; size_t size, bit; } bit_reader_t;
static bool read_bits(bit_reader_t *r, unsigned n, uint32_t *value)
{
    uint32_t v = 0;
    for (unsigned i = 0; i < n; ++i) {
        if (r->bit / 8 >= r->size) return false;
        v |= (uint32_t)((r->data[r->bit / 8] >> (r->bit % 8)) & 1U) << i;
        ++r->bit;
    }
    *value = v;
    return true;
}

bool aow_it_decompress_sample(const uint8_t *src, size_t src_size, bool is_16bit,
                              bool is_it215, int16_t *dst_samples,
                              size_t sample_count, size_t *out_bytes_consumed)
{
    size_t pos = 0, done = 0;
    const unsigned max_width = is_16bit ? 17U : 9U;
    const size_t block_samples = is_16bit ? 0x4000U : 0x8000U;
    if (out_bytes_consumed) *out_bytes_consumed = 0;
    if (sample_count && (!src || !dst_samples)) return false;
    while (done < sample_count) {
        unsigned width = max_width;
        uint16_t first = 0, second = 0;
        size_t count = sample_count - done;
        if (count > block_samples) count = block_samples;
        if (!span(src_size, pos, 2)) return false;
        size_t bytes = le16(src + pos);
        pos += 2;
        if (!span(src_size, pos, bytes)) return false;
        bit_reader_t bits = { src + pos, bytes, 0 };
        pos += bytes;
        for (size_t i = 0; i < count;) {
            uint32_t value, next = 0;
            bool change = false;
            int32_t delta;
            if (!read_bits(&bits, width, &value)) return false;
            if (width <= 6 && value == (UINT32_C(1) << (width - 1))) {
                if (!read_bits(&bits, is_16bit ? 4U : 3U, &next)) return false;
                ++next;
                if (next >= width) ++next;
                change = true;
            } else if (width >= 7 && width < max_width) {
                uint32_t half = UINT32_C(1) << (width - 1);
                uint32_t border = half - (is_16bit ? 8U : 4U);
                uint32_t range = is_16bit ? 16U : 8U;
                if (value >= border && value - border < range) {
                    next = value - border + 1;
                    if (next >= width) ++next;
                    change = true;
                }
            } else if (width == max_width && (value & (UINT32_C(1) << (width - 1)))) {
                next = (value & ((UINT32_C(1) << (width - 1)) - 1)) + 1;
                change = true;
            }
            if (change) {
                if (!next || next > max_width) return false;
                width = (unsigned)next;
                continue;
            }
            delta = signed_bits(value, width == max_width ? width - 1 : width);
            if (is_16bit) {
                first = (uint16_t)((uint32_t)first + (uint32_t)delta);
                second = (uint16_t)((uint32_t)second + first);
                uint16_t result = is_it215 ? second : first;
                dst_samples[done + i] = (int16_t)signed_bits(result, 16);
            } else {
                first = (uint8_t)((uint32_t)first + (uint32_t)delta);
                second = (uint8_t)((uint32_t)second + first);
                uint8_t result = (uint8_t)(is_it215 ? second : first);
                dst_samples[done + i] = (int16_t)(signed_bits(result, 8) * 256);
            }
            ++i;
        }
        done += count;
    }
    if (out_bytes_consumed) *out_bytes_consumed = pos;
    return true;
}

static bool parse_envelope(it_envelope_t *env, const uint8_t *p)
{
    env->flags = p[0]; env->count = p[1]; env->loop_begin = p[2];
    env->loop_end = p[3]; env->sustain_begin = p[4]; env->sustain_end = p[5];
    if (env->count > 25) return false;
    for (size_t i = 0; i < 25; ++i) {
        env->nodes[i].value = (int8_t)signed_bits(p[6 + i * 3], 8);
        env->nodes[i].tick = le16(p + 7 + i * 3);
    }
    return true;
}
static bool parse_instrument(it_instrument_t *ins, const uint8_t *data,
                             size_t size, uint32_t offset, uint16_t cmwt)
{
    if (!span(size, offset, cmwt >= 0x200 ? 550 : 554) || memcmp(data + offset, "IMPI", 4)) return false;
    const uint8_t *p = data + offset;
    memcpy(ins->keyboard, p + 64, sizeof(ins->keyboard));
    if (cmwt >= 0x200) {
        ins->nna = p[17]; ins->dct = p[18]; ins->dca = p[19];
        ins->fadeout = le16(p + 20); ins->pps = p[22]; ins->ppc = p[23];
        ins->gbv = p[24]; ins->dfp = p[25]; ins->rv = p[26]; ins->rp = p[27];
        return parse_envelope(&ins->volume, p + 304) &&
               parse_envelope(&ins->pan, p + 386) && parse_envelope(&ins->pitch, p + 468);
    }
    ins->old_flags = p[17]; ins->old_vls = p[18]; ins->old_vle = p[19];
    ins->old_sls = p[20]; ins->old_sle = p[21]; ins->fadeout = le16(p + 24);
    ins->nna = p[26]; ins->old_dnc = p[27];
    memcpy(ins->old_envelope, p + 304, 200);
    memcpy(ins->old_nodes, p + 504, 50);
    return true;
}
static uint32_t clamp_pos(uint32_t value, uint32_t length)
{ return value > length ? length : value; }
static bool parse_sample(it_sample_t *s, const uint8_t *data, size_t size, uint32_t offset)
{
    if (!span(size, offset, 80) || memcmp(data + offset, "IMPS", 4)) return false;
    const uint8_t *p = data + offset;
    s->gvl = p[17]; s->flags = p[18]; s->volume = p[19]; s->cvt = p[46]; s->dfp = p[47];
    s->length = le32(p + 48); s->loop_begin = clamp_pos(le32(p + 52), s->length);
    s->loop_end = clamp_pos(le32(p + 56), s->length); s->c5_speed = le32(p + 60);
    s->sustain_begin = clamp_pos(le32(p + 64), s->length);
    s->sustain_end = clamp_pos(le32(p + 68), s->length); s->sample_ptr = le32(p + 72);
    s->vis = p[76]; s->vid = p[77]; s->vir = p[78]; s->vit = p[79];
    if (!(s->flags & 1) || !s->length) return true;
    size_t channels = (s->flags & 4) ? 2 : 1;
    size_t frames = s->length;
    if (frames > SIZE_MAX / channels / sizeof(*s->pcm)) return false;
    size_t total = frames * channels;
    s->pcm = malloc(total * sizeof(*s->pcm));
    if (!s->pcm) return false;
    bool sixteen = (s->flags & 2) != 0;
    size_t pos = s->sample_ptr;
    if (s->flags & 8) {
        if (frames > SIZE_MAX / sizeof(int16_t)) return false;
        int16_t *temp = malloc(frames * sizeof(*temp));
        if (!temp) return false;
        for (size_t c = 0; c < channels; ++c) {
            size_t consumed;
            if (pos > size || !aow_it_decompress_sample(data + pos, size - pos, sixteen,
                    (s->cvt & 4) != 0, temp, frames, &consumed)) { free(temp); return false; }
            pos += consumed;
            for (size_t i = 0; i < frames; ++i) s->pcm[i * channels + c] = temp[i];
        }
        free(temp);
    } else {
        size_t bytes_per_sample = sixteen ? 2 : 1;
        if (total > SIZE_MAX / bytes_per_sample || !span(size, pos, total * bytes_per_sample)) return false;
        for (size_t c = 0; c < channels; ++c) {
            uint16_t accumulator = 0;
            for (size_t i = 0; i < frames; ++i) {
                uint16_t value = sixteen ? le16(data + pos) : data[pos];
                pos += bytes_per_sample;
                if (!(s->cvt & 1)) value ^= sixteen ? 0x8000U : 0x80U;
                if (s->cvt & 4) {
                    accumulator = (uint16_t)((uint32_t)accumulator + value);
                    if (!sixteen) accumulator = (uint8_t)accumulator;
                    value = accumulator;
                }
                s->pcm[i * channels + c] = sixteen ? (int16_t)signed_bits(value, 16) :
                    (int16_t)(signed_bits(value, 8) * 256);
            }
        }
    }
    return true;
}
static bool parse_pattern(it_pattern_t *pat, const uint8_t *data, size_t size, uint32_t offset)
{
    uint16_t packed = 0;
    size_t pos = 0, end = 0;
    pat->rows = 64;
    if (offset) {
        if (!span(size, offset, 8)) return false;
        packed = le16(data + offset); pat->rows = le16(data + offset + 2);
        if (!pat->rows || pat->rows > 200 || !span(size, (size_t)offset + 8, packed)) return false;
        pos = (size_t)offset + 8; end = pos + packed;
    }
    pat->cells = calloc((size_t)pat->rows * 64, sizeof(*pat->cells));
    if (!pat->cells) return false;
    if (!offset) return true;
    uint8_t masks[64] = {0};
    it_cell_t last[64] = {{0}};
    size_t row = 0;
    while (row < pat->rows) {
        if (pos >= end) break;
        uint8_t channel = data[pos++];
        if (!channel) { ++row; continue; }
        unsigned ch = (channel - 1U) & 63U;
        if (channel & 128U) { if (pos >= end) return false; masks[ch] = data[pos++]; }
        uint8_t mask = masks[ch];
        it_cell_t *cell = &pat->cells[row * 64 + ch];
        if (mask & 1) { if (pos >= end) return false; last[ch].note = data[pos++]; last[ch].mask |= 1; }
        if (mask & 2) { if (pos >= end) return false; last[ch].instrument = data[pos++]; last[ch].mask |= 2; }
        if (mask & 4) { if (pos >= end) return false; last[ch].volume = data[pos++]; last[ch].mask |= 4; }
        if (mask & 8) { if (!span(end, pos, 2)) return false; last[ch].command = data[pos++]; last[ch].parameter = data[pos++]; last[ch].mask |= 8; }
        uint8_t present = (uint8_t)((mask & 15U) | ((mask >> 4) & last[ch].mask));
        if (present & 1) cell->note = last[ch].note;
        if (present & 2) cell->instrument = last[ch].instrument;
        if (present & 4) cell->volume = last[ch].volume;
        if (present & 8) { cell->command = last[ch].command; cell->parameter = last[ch].parameter; }
        cell->mask |= present;
    }
    return true;
}

aow_it_module_t *aow_it_load_memory(const uint8_t *data, size_t size, uint32_t sample_rate)
{
    if (!data || size < 192 || memcmp(data, "IMPM", 4)) return NULL;
    aow_it_module_t *mod = calloc(1, sizeof(*mod));
    if (!mod) return NULL;
    aow_it_info_t *info = &mod->info;
    memcpy(info->title, data + 4, 26); info->title[26] = '\0';
    info->ord_num = le16(data + 32); info->ins_num = le16(data + 34);
    info->smp_num = le16(data + 36); info->pat_num = le16(data + 38);
    info->cwtv = le16(data + 40); info->cmwt = le16(data + 42);
    info->flags = le16(data + 44); info->special = le16(data + 46);
    info->global_volume = data[48]; info->mix_volume = data[49];
    info->initial_speed = data[50]; info->initial_tempo = data[51];
    info->pan_separation = data[52]; mod->pwd = data[53];
    info->stereo_output = (info->flags & 1) != 0;
    info->uses_instruments = (info->flags & 4) != 0;
    info->linear_slides = (info->flags & 8) != 0;
    info->sample_rate = sample_rate ? sample_rate : AOW_AUDIO_DEFAULT_SAMPLE_RATE;
    memcpy(mod->channel_pan, data + 64, 64);
    memcpy(mod->channel_volume, data + 128, 64);
    size_t pos = 192;
    size_t table_count = (size_t)info->ins_num + info->smp_num + info->pat_num;
    if (!span(size, pos, (size_t)info->ord_num + table_count * 4)) goto fail;
    if (info->ord_num) {
        mod->orders = malloc(info->ord_num);
        if (!mod->orders) goto fail;
        memcpy(mod->orders, data + pos, info->ord_num);
    }
    pos += info->ord_num;
    if (info->ins_num) {
        mod->instruments = calloc(info->ins_num, sizeof(*mod->instruments));
        if (!mod->instruments) goto fail;
        for (size_t i = 0; i < info->ins_num; ++i, pos += 4) {
            uint32_t offset = le32(data + pos);
            if (offset && !parse_instrument(&mod->instruments[i], data, size, offset, info->cmwt)) goto fail;
        }
    }
    if (info->smp_num) {
        mod->samples = calloc(info->smp_num, sizeof(*mod->samples));
        if (!mod->samples) goto fail;
        for (size_t i = 0; i < info->smp_num; ++i, pos += 4) {
            uint32_t offset = le32(data + pos);
            if (offset && !parse_sample(&mod->samples[i], data, size, offset)) goto fail;
        }
    }
    if (info->pat_num) {
        mod->patterns = calloc(info->pat_num, sizeof(*mod->patterns));
        if (!mod->patterns) goto fail;
        for (size_t i = 0; i < info->pat_num; ++i, pos += 4)
            if (!parse_pattern(&mod->patterns[i], data, size, le32(data + pos))) goto fail;
    }
    mod->looping = true;
    aow_it_reset(mod);
    return mod;
fail:
    aow_it_destroy(mod);
    return NULL;
}
aow_it_module_t *aow_it_load_vfs(const aow_vfs_t *vfs, const char *virtual_path,
                                  uint32_t sample_rate)
{
    uint8_t *data;
    size_t size;
    if (!vfs || !virtual_path || !aow_vfs_read_file(vfs, virtual_path, SIZE_MAX, &data, &size, NULL)) return NULL;
    aow_it_module_t *mod = aow_it_load_memory(data, size, sample_rate);
    aow_free(data);
    return mod;
}
void aow_it_destroy(aow_it_module_t *mod)
{
    if (!mod) return;
    if (mod->samples) for (size_t i = 0; i < mod->info.smp_num; ++i) free(mod->samples[i].pcm);
    if (mod->patterns) for (size_t i = 0; i < mod->info.pat_num; ++i) free(mod->patterns[i].cells);
    free(mod->orders); free(mod->instruments); free(mod->samples); free(mod->patterns); free(mod);
}
void aow_it_get_info(const aow_it_module_t *mod, aow_it_info_t *out_info)
{
    if (out_info) {
        if (mod) *out_info = mod->info;
        else memset(out_info, 0, sizeof(*out_info));
    }
}
static int limit(int x, int low, int high)
{ return x < low ? low : x > high ? high : x; }

static bool it_select_order(aow_it_module_t *m)
{
    bool restarted = false;
    for (;;) {
        if (m->order >= m->info.ord_num || m->orders[m->order] == 255) {
            if (restarted || !m->looping || !m->info.ord_num) return false;
            restarted = true;
            m->order = 0;
        } else {
            unsigned pat = m->orders[m->order];
            if (pat != 254 && pat < m->info.pat_num) {
                if (m->row >= m->patterns[pat].rows) m->row = 0;
                return true;
            }
            ++m->order;
        }
    }
}

void aow_it_reset(aow_it_module_t *m)
{
    if (!m) return;
    memset(m->channels, 0, sizeof(m->channels));
    memset(m->voices, 0, sizeof(m->voices));
    for (unsigned i = 0; i < 64; ++i) {
        it_play_channel_t *c = &m->channels[i];
        c->voice = 64;
        c->volume = 64;
        c->chan_vol = limit(m->channel_volume[i], 0, 64);
        int pan = m->channel_pan[i] & 127;
        c->pan = pan <= 64 || pan == 100 ? pan : 32;
    }
    m->order = m->row = m->tick = m->delay = 0;
    m->age = 0;
    m->rng = 1;
    m->speed = m->info.initial_speed ? m->info.initial_speed : 6;
    m->tempo = m->info.initial_tempo >= 32 ? m->info.initial_tempo : 125;
    m->global_volume = limit(m->info.global_volume, 0, 128);
    m->tick_left = 0;
    m->finished = !it_select_order(m);
}

void aow_it_set_looping(aow_it_module_t *mod, bool loop)
{ if (mod) mod->looping = loop; }
bool aow_it_finished(const aow_it_module_t *mod)
{ return !mod || mod->finished; }

static it_voice_t *foreground(aow_it_module_t *m, unsigned ch)
{
    unsigned i = m->channels[ch].voice;
    if (i >= 64) return NULL;
    it_voice_t *v = &m->voices[i];
    return v->active && !v->background && v->owner == ch ? v : NULL;
}

static unsigned allocate_voice(aow_it_module_t *m)
{
    unsigned oldest = 0, quiet = 64;
    double level = 0;
    for (unsigned i = 0; i < 64; ++i) {
        it_voice_t *v = &m->voices[i];
        if (!v->active) return i;
        if (v->age < m->voices[oldest].age) oldest = i;
        double gain = fabs(v->target_l) + fabs(v->target_r);
        if (v->background && (quiet == 64 || gain < level)) {
            quiet = i;
            level = gain;
        }
    }
    return quiet < 64 ? quiet : oldest;
}

static void release_voice(it_voice_t *v, unsigned action)
{
    if (action == 0) v->active = false;
    if (action == 2) {
        v->key_off = true;
        v->reverse = false;
    }
    if (action == 3) v->fading = true;
}

static void trigger(aow_it_module_t *m, unsigned ch, bool porta)
{
    it_play_channel_t *c = &m->channels[ch];
    it_cell_t cell = c->cell;
    it_voice_t *old = foreground(m, ch);
    bool set_ins = (cell.mask & 2) && cell.instrument;
    if (set_ins) c->instrument = cell.instrument;
    if ((cell.mask & 1) && cell.note >= 120) {
        if (old) release_voice(old, cell.note == 254 ? 0 : cell.note == 255 ? 2 : 3);
        return;
    }
    if (!(cell.mask & 1) && !set_ins) return;
    if (cell.mask & 1) c->note = cell.note;
    unsigned note = c->note, sample = c->instrument;
    const it_instrument_t *ins = NULL;
    if (m->info.uses_instruments) {
        if (!c->instrument || c->instrument > m->info.ins_num) return;
        ins = &m->instruments[c->instrument - 1];
        sample = ins->keyboard[note][1];
        note = ins->keyboard[note][0];
    }
    if (!sample || sample > m->info.smp_num || note >= 120) return;
    const it_sample_t *s = &m->samples[sample - 1];
    if (set_ins) {
        c->volume = limit(s->volume, 0, 64);
        if (ins && !(ins->dfp & 128)) c->pan = limit(ins->dfp, 0, 64);
        if (s->dfp & 128) c->pan = limit(s->dfp & 127, 0, 64);
    }
    c->sample = sample;
    if (!(cell.mask & 1)) return;
    c->target = (s->c5_speed ? s->c5_speed : 8363) * exp2(((double)note - 60) / 12);
    if (porta && old) return;

    it_voice_t next = { .active = s->pcm != NULL, .owner = ch, .sample = sample,
        .instrument = ins ? c->instrument : 0, .note = note, .fadeout = 1024,
        .base_freq = c->target, .age = ++m->age };
    if (ins) {
        next.nna = ins->nna & 3;
        const it_envelope_t *env[] = { &ins->volume, &ins->pan, &ins->pitch };
        for (unsigned i = 0; i < 3; ++i) {
            if (old && old->instrument == c->instrument && (env[i]->flags & 8))
                next.env[i] = old->env[i];
            next.env[i].enabled = (env[i]->flags & 1) != 0;
        }
    }
    if (old) {
        old->background = true;
        release_voice(old, old->nna);
    }
    c->voice = allocate_voice(m);
    m->voices[c->voice] = next;
    c->retrig = c->tremor = 0;
    memset(c->phase, 0, sizeof(c->phase));
}

static double envelope(const it_envelope_t *e, it_cursor_t *cur, bool off, int fallback)
{
    if (!cur->enabled || !e->count) return fallback;
    unsigned i = 0;
    while (i + 1 < e->count && e->nodes[i + 1].tick <= cur->tick) ++i;
    const it_node_t *a = &e->nodes[i];
    cur->value = a->value;
    if (i + 1 < e->count && cur->tick > a->tick)
        cur->value += (double)(cur->tick - a->tick) * (a[1].value - a->value) /
                      (a[1].tick - a->tick);
    bool sustain = !off && (e->flags & 4) && e->sustain_begin <= e->sustain_end &&
                   e->sustain_end < e->count;
    unsigned start = sustain ? e->sustain_begin : e->loop_begin;
    unsigned end = sustain ? e->sustain_end : e->loop_end;
    if ((sustain || (e->flags & 2)) && start <= end && end < e->count &&
        cur->tick >= e->nodes[end].tick)
        cur->tick = e->nodes[start].tick;
    else if (i + 1 == e->count && cur->tick >= a->tick) cur->done = true;
    else ++cur->tick;
    return fmax(fallback ? 0 : -32, fmin(fallback ? 64 : 32, cur->value));
}

static double waveform(aow_it_module_t *m, unsigned wave, unsigned phase)
{
    phase &= 255;
    switch (wave & 3) {
    case 1: return 1 - phase / 128.0;
    case 2: return phase < 128 ? 1 : -1;
    case 3:
        m->rng = m->rng * UINT32_C(1664525) + UINT32_C(1013904223);
        return (m->rng >> 16) / 32768.0 - 1;
    default: return sin(phase * (6.283185307179586 / 256));
    }
}

/* Slide units are quarter steps of the regular E/F parameter. */
static double slide(const aow_it_module_t *m, double freq, double units)
{
    if (m->info.linear_slides) freq *= exp2(units / 3072);
    else {
        const double clock = 8363.0 * 1712;
        double period = clock / freq - units;
        freq = period > 0 ? clock / period : 1e12;
    }
    return fmax(0.01, fmin(freq, 1e12));
}

static void porta_step(aow_it_module_t *m, it_play_channel_t *c, it_voice_t *v, int speed)
{
    if (!v || !c->target || !speed) return;
    if (v->base_freq < c->target)
        v->base_freq = fmin(c->target, slide(m, v->base_freq, speed * 4));
    else v->base_freq = fmax(c->target, slide(m, v->base_freq, -speed * 4));
}

static int volume_delta(int p, bool first)
{
    int up = p >> 4, down = p & 15;
    if (down == 15 && up) return first ? up : 0;
    if (up == 15 && down) return first ? -down : 0;
    return first || (up && down) ? 0 : up - down;
}

static double oscillator(aow_it_module_t *m, it_play_channel_t *c, unsigned i, int p)
{
    double value = waveform(m, c->wave[i], c->phase[i]);
    c->phase[i] = (c->phase[i] + (unsigned)(p >> 4) * (i == 2 ? 1U : 4U)) & 255;
    return value * (p & 15);
}

static void volume_column(aow_it_module_t *m, it_play_channel_t *c, it_voice_t *v,
                          int col, bool first)
{
    static const int speeds[] = {0, 1, 4, 8, 16, 32, 64, 96, 128, 255};
    if (col <= 64) {
        if (first) c->volume = col;
    } else if (col <= 124) {
        int type = (col - 65) / 10, value = (col - 65) % 10;
        if (value) c->column_memory[type] = (uint8_t)value;
        else value = c->column_memory[type];
        if (type & 1) value = -value;
        if (type < 4) {
            if (first == (type < 2)) c->volume = limit(c->volume + value, 0, 64);
        } else if (!first && v) v->base_freq = slide(m, v->base_freq, -value * 16);
    } else if (col >= 128 && col <= 192) {
        if (first) c->pan = col - 128;
    } else if (col >= 193 && col <= 202) {
        if (col != 193) c->memory[7] = (uint8_t)speeds[col - 193];
        if (!first) porta_step(m, c, v, c->memory[7]);
    } else if (col >= 203 && col <= 212) {
        if (col != 203) c->memory[8] = (uint8_t)((c->memory[8] & 240) | (col - 203));
        c->pitch_mod += oscillator(m, c, 0, c->memory[8]) * 4;
    }
}

static void extended(aow_it_module_t *m, unsigned ch, it_voice_t *v, int p)
{
    it_play_channel_t *c = &m->channels[ch];
    unsigned x = p & 15;
    switch (p >> 4) {
    case 3: case 4: case 5: c->wave[(p >> 4) - 3] = x & 3; break;
    case 7:
        if (x <= 2) {
            for (unsigned i = 0; i < 64; ++i) {
                it_voice_t *past = &m->voices[i];
                if (past->active && past->background && past->owner == ch)
                    release_voice(past, x ? x + 1 : 0);
            }
        } else if (v && x <= 6) v->nna = x - 3;
        else if (v && x <= 12) v->env[(x - 7) / 2].enabled = !(x & 1);
        break;
    case 8: c->pan = (int)x * 64 / 15; break;
    case 9:
        if (x == 1) c->pan = 100;
        else if (!x && c->pan == 100) c->pan = 32;
        break;
    case 10: c->high_off = x; break;
    case 11:
        if (!x) c->loop_row = m->row;
        else {
            if (!c->loops) c->loops = x;
            else --c->loops;
            if (c->loops) m->loop_row = c->loop_row;
        }
        break;
    case 14: m->delay = x; break;
    default: break;
    }
}

static void retrigger(it_play_channel_t *c, it_voice_t *v, int mode)
{
    static const int change[] = {0,-1,-2,-4,-8,-16,0,0,0,1,2,4,8,16,0,0};
    int vol = c->volume;
    switch (mode) {
    case 6: vol = vol * 2 / 3; break;
    case 7: vol /= 2; break;
    case 14: vol = vol * 3 / 2; break;
    case 15: vol *= 2; break;
    default: vol += change[mode]; break;
    }
    c->volume = limit(vol, 0, 64);
    v->pos = 0;
    v->reverse = false;
    c->retrig = 0;
}

static void channel_tick(aow_it_module_t *m, unsigned ch, const it_cell_t *row)
{
    it_play_channel_t *c = &m->channels[ch];
    c->pitch_mod = 0;
    c->vol_mod = c->pan_mod = 0;
    if (!m->tick) {
        c->cell = row[ch];
        unsigned cmd = c->cell.command;
        uint8_t p = c->cell.parameter;
        if (cmd >= 1 && cmd <= 26 && strchr("DEFGHIJKNOPQRSTUWYL", 'A' + (int)cmd - 1)) {
            unsigned slot = cmd == 11 || cmd == 12 ? 4 : cmd;
            if (cmd == 8 || cmd == 18 || cmd == 21 || cmd == 25) {
                if (!(p & 15)) p |= c->memory[slot] & 15;
                if (!(p & 240)) p |= c->memory[slot] & 240;
            }
            if (p) c->memory[slot] = p;
            c->cell.parameter = c->memory[slot];
        }
        c->delay = cmd == 19 && (c->cell.parameter >> 4) == 13 ? c->cell.parameter & 15 : 0;
    }
    if (m->tick < c->delay || c->delay >= m->speed) return;
    bool first = m->tick == c->delay;
    int cmd = c->cell.command, p = c->cell.parameter, x = p >> 4, y = p & 15;
    int col = (c->cell.mask & 4) ? c->cell.volume : -1;
    if (first) trigger(m, ch, cmd == 7 || cmd == 12 || (col >= 193 && col <= 202));
    it_voice_t *v = foreground(m, ch);
    if (col >= 0) volume_column(m, c, v, col, first);
    int delta = volume_delta(p, first);
    switch (cmd) {
    case 1: if (first && p) m->speed = (unsigned)p; break;
    case 2: if (first) m->jump = p; break;
    case 3: if (first) m->break_row = p; break;
    case 4: case 11: case 12:
        c->volume = limit(c->volume + delta, 0, 64);
        if (cmd == 11) c->pitch_mod += oscillator(m, c, 0, c->memory[8]) * 4;
        if (cmd == 12 && !first) porta_step(m, c, v, c->memory[7]);
        break;
    case 5: case 6:
        if (v && first == (x >= 14)) {
            int amount = x == 14 ? y : x == 15 ? y * 4 : p * 4;
            v->base_freq = slide(m, v->base_freq, cmd == 5 ? -amount : amount);
        }
        break;
    case 7: if (!first) porta_step(m, c, v, p); break;
    case 8: case 21: c->pitch_mod += oscillator(m, c, 0, p) * (cmd == 8 ? 4 : 1); break;
    case 9: {
        unsigned extra = (m->info.flags & 16) ? 1 : 0;
        unsigned on = (unsigned)x + extra, off = (unsigned)y + extra;
        if (!on) on = 1;
        if (!off) off = 1;
        if (c->tremor++ % (on + off) >= on) c->vol_mod = -64;
        break;
    }
    case 10:
        c->pitch_mod += 256 * (m->tick % 3 == 1 ? x : m->tick % 3 == 2 ? y : 0);
        break;
    case 13: if (first) c->chan_vol = limit(p, 0, 64); break;
    case 14: c->chan_vol = limit(c->chan_vol + delta, 0, 64); break;
    case 15:
        if (first && v && (c->cell.mask & 1) && c->cell.note < 120) {
            v->pos = c->high_off * 65536U + (unsigned)p * 256U;
            if (v->pos >= m->samples[v->sample - 1].length) v->active = false;
        }
        break;
    case 16: if (delta) c->pan = limit((c->pan == 100 ? 32 : c->pan) - delta, 0, 64); break;
    case 17:
        if (v && y && c->retrig >= (unsigned)y) retrigger(c, v, x);
        ++c->retrig;
        break;
    case 18: c->vol_mod = (int)oscillator(m, c, 1, p); break;
    case 19:
        if (first) extended(m, ch, v, p);
        if (v && x == 12 && m->tick == (unsigned)y) v->active = false;
        break;
    case 20:
        if (first && p >= 32) m->tempo = (unsigned)p;
        if (!first && p < 32) m->tempo = limit((int)m->tempo + (x ? y : -y), 32, 255);
        break;
    case 22: if (first) m->global_volume = limit(p, 0, 128); break;
    case 23: m->global_volume = limit((int)m->global_volume + delta, 0, 128); break;
    case 24: if (first) c->pan = p * 64 / 255; break;
    case 25: c->pan_mod = (int)oscillator(m, c, 2, p); break;
    case 26: break; /* MIDI macros have no external destination. */
    default: break;
    }
    if (v) {
        v->volume = c->volume;
        v->pan = c->pan;
    }
}

static void voice_tick(aow_it_module_t *m, it_voice_t *v)
{
    const it_sample_t *s = &m->samples[v->sample - 1];
    const it_play_channel_t *c = &m->channels[v->owner];
    int vol = v->volume, pan = v->pan;
    double pitch = 0, balance = 0, gain = 1;
    if (!v->background) {
        vol = limit(vol + c->vol_mod, 0, 64);
        if (pan != 100) pan = limit(pan + c->pan_mod, 0, 64);
        pitch = c->pitch_mod;
    }
    v->chan_vol = c->chan_vol;
    if (v->instrument) {
        const it_instrument_t *ins = &m->instruments[v->instrument - 1];
        double level = envelope(&ins->volume, &v->env[0], v->key_off, 64);
        balance = envelope(&ins->pan, &v->env[1], v->key_off, 0);
        if (!(ins->pitch.flags & 128))
            pitch += 128 * envelope(&ins->pitch, &v->env[2], v->key_off, 0);
        gain *= level / 64 * limit(ins->gbv, 0, 128) / 128;
        if (v->env[0].enabled && v->env[0].done) {
            v->fading = true;
            if (level == 0) v->fadeout = 0;
        }
        if (v->key_off || v->fading)
            v->fadeout = limit(v->fadeout - (int)ins->fadeout, 0, 1024);
    }
    if (s->vid && s->vis) {
        v->auto_depth = s->vir ? fmin(s->vid, v->auto_depth + s->vir / 256.0) : s->vid;
        pitch += waveform(m, s->vit, v->auto_phase) * v->auto_depth;
        v->auto_phase = (v->auto_phase + s->vis) & 255;
    }
    v->freq = v->base_freq * exp2(pitch / 3072);
    gain *= (double)vol / 64 * v->chan_vol / 64 * limit(s->gvl, 0, 64) / 64 *
            m->global_volume / 128 * limit(m->info.mix_volume, 0, 128) / 128 *
            v->fadeout / 1024;
    if (m->channel_pan[v->owner] & 128) gain = 0;
    double left = gain, right = gain;
    if (m->info.stereo_output) {
        double offset = pan == 100 ? 0 : pan - 32;
        offset += balance * (32 - fabs(offset)) / 32;
        offset *= limit(m->info.pan_separation, 0, 128) / 4096.0;
        left *= 1 - offset;
        right *= pan == 100 ? -(1 + offset) : 1 + offset;
    }
    if (left != v->target_l || right != v->target_r) {
        v->target_l = left;
        v->target_r = right;
        v->ramp = 32;
    }
}

static void advance_tick(aow_it_module_t *m)
{
    if (++m->tick < m->speed * (1 + m->delay)) return;
    m->tick = m->delay = 0;
    if (m->jump >= 0 || m->break_row >= 0) {
        m->order = m->jump >= 0 ? (unsigned)m->jump : m->order + 1;
        m->row = m->break_row >= 0 ? (unsigned)m->break_row : 0;
    } else if (m->loop_row >= 0) {
        m->row = (unsigned)m->loop_row;
        return;
    } else {
        if (++m->row < m->patterns[m->orders[m->order]].rows) return;
        ++m->order;
        m->row = 0;
    }
    for (unsigned i = 0; i < 64; ++i)
        m->channels[i].loops = m->channels[i].loop_row = 0;
    m->finished = !it_select_order(m);
}

static void it_tick(aow_it_module_t *m)
{
    if (!m->tick) m->jump = m->break_row = m->loop_row = -1;
    const it_pattern_t *pat = &m->patterns[m->orders[m->order]];
    for (unsigned i = 0; i < 64; ++i)
        channel_tick(m, i, &pat->cells[m->row * 64]);
    for (unsigned i = 0; i < 64; ++i)
        if (m->voices[i].active) voice_tick(m, &m->voices[i]);
    m->tick_left += (double)m->info.sample_rate * 2.5 / m->tempo;
}

static void it_mix_voice(aow_it_module_t *mod, unsigned ch, double *left, double *right)
{
    it_voice_t *v = &mod->voices[ch];
    if (!v->active) return;
    const it_sample_t *s = &mod->samples[v->sample - 1];
    uint32_t begin = 0, end = s->length;
    bool loop = false, ping = false;
    if (!v->key_off && (s->flags & 32) && s->sustain_end > s->sustain_begin) {
        begin = s->sustain_begin; end = s->sustain_end; loop = true; ping = (s->flags & 128) != 0;
    } else if ((s->flags & 16) && s->loop_end > s->loop_begin) {
        begin = s->loop_begin; end = s->loop_end; loop = true; ping = (s->flags & 64) != 0;
    }
    if (v->pos >= end || v->pos < 0) {
        if (!loop) { v->active = false; return; }
        double length = (double)(end - begin);
        if (ping && length > 1) {
            double width = length - 1;
            double phase = fmod(v->pos - begin, 2 * width);
            if (phase < 0) phase += 2 * width;
            v->reverse = phase > width;
            v->pos = begin + (v->reverse ? 2 * width - phase : phase);
        } else {
            double phase = fmod(v->pos - begin, length);
            if (phase < 0) phase += length;
            v->pos = begin + phase;
            v->reverse = false;
        }
    }
    if (!(v->pos >= 0 && v->pos < end)) { v->active = false; return; }
    size_t index = (size_t)v->pos;
    size_t next = index + 1 < end ? index + 1 : (loop && !ping ? begin : index);
    unsigned count = (s->flags & 4) ? 2 : 1;
    double frac = v->pos - index;
    double l = (s->pcm[index * count] * (1 - frac) + s->pcm[next * count] * frac) / 32768.0;
    double r = count == 2 ? (s->pcm[index * count + 1] * (1 - frac) + s->pcm[next * count + 1] * frac) / 32768.0 : l;
    if (count == 2 && !mod->info.stereo_output)
        l = r = (l + r) * 0.5;
    if (v->ramp) {
        v->gain_l += (v->target_l - v->gain_l) / v->ramp;
        v->gain_r += (v->target_r - v->gain_r) / v->ramp;
        --v->ramp;
    } else if (!v->fadeout) {
        v->active = false;
        return;
    }
    *left += l * v->gain_l; *right += r * v->gain_r;
    double step = v->freq / mod->info.sample_rate;
    v->pos += v->reverse ? -step : step;
    if (loop && ping && end - begin > 1 && (v->pos > end - 1.0 || (v->reverse && v->pos < begin))) {
        double width = (double)(end - begin - 1);
        double phase = v->reverse ? 2 * width - (v->pos - begin) : v->pos - begin;
        phase = fmod(phase, 2 * width);
        v->reverse = phase > width;
        v->pos = begin + (v->reverse ? 2 * width - phase : phase);
    }
}

size_t aow_it_render_f32(aow_it_module_t *mod, float *out, size_t frames)
{
    if (!out || frames > SIZE_MAX / sizeof(*out) / 2) return 0;
    size_t done = 0;
    while (done < frames && mod && !mod->finished) {
        while (mod->tick_left <= 0 && !mod->finished) {
            it_tick(mod);
            if (mod->tick_left <= 0) advance_tick(mod);
        }
        if (mod->finished) break;
        double l = 0, r = 0;
        for (unsigned ch = 0; ch < 64; ++ch) it_mix_voice(mod, ch, &l, &r);
        out[done * 2] = (float)l; out[done * 2 + 1] = (float)r;
        ++done; mod->tick_left -= 1;
        if (mod->tick_left <= 0) advance_tick(mod);
    }
    for (size_t i = done; i < frames; ++i) out[i * 2] = out[i * 2 + 1] = 0;
    return done;
}

size_t aow_it_render_s16(aow_it_module_t *mod, int16_t *out, size_t frames)
{
    if (!out || frames > SIZE_MAX / sizeof(*out) / 2) return 0;
    size_t total = 0;
    while (total < frames) {
        float buffer[512];
        size_t count = frames - total;
        if (count > 256) count = 256;
        size_t rendered = aow_it_render_f32(mod, buffer, count);
        for (size_t i = 0; i < count * 2; ++i) {
            double value = buffer[i];
            if (value > 1) value = 1;
            if (value < -1) value = -1;
            out[total * 2 + i] = (int16_t)(value < 0 ? value * 32768 : value * 32767);
        }
        total += count;
        if (rendered < count) {
            for (size_t i = total; i < frames; ++i) out[i * 2] = out[i * 2 + 1] = 0;
            return total - count + rendered;
        }
    }
    return total;
}
