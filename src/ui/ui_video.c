/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui/ui_video.h"

#ifdef AOW_HAVE_FFMPEG
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/dict.h>
#include <libavutil/error.h>
#include <libavutil/mem.h>
#include <libavutil/pixfmt.h>
#include <libavutil/version.h>
#include <libswscale/swscale.h>

#define AOW_VIDEO_MAX_DIM 4096
#define AOW_VIDEO_MAX_PIXELS 16777216u

typedef struct video_audio_chunk {
    struct video_audio_chunk *next;
    int16_t *pcm;
    size_t frames;
    int rate, channels;
} video_audio_chunk_t;

typedef struct { const uint8_t *data; size_t size, pos; } mem_io_t;
typedef enum { AUDIO_QUEUE_OK = 0, AUDIO_QUEUE_DEFER = 1, AUDIO_QUEUE_ERROR = 2 } audio_queue_status_t;

struct aow_ui_video {
    mem_io_t mem;
    AVFormatContext *format;
    AVIOContext *io;
    AVCodecContext *codec;
    AVFrame *frame;
    AVFrame *pending_frame;
    AVPacket *packet;
    mem_io_t audio_mem;
    AVIOContext *audio_io;
    AVFormatContext *audio_fmt;
    AVCodecContext *audio_codec;
    AVFrame *audio_frame;
    AVPacket *audio_pkt;
    bool audio_draining, audio_eof, audio_have_pending;
    bool audio_resync;
    struct SwsContext *scale;
    uint8_t *scale_buf;
    size_t scale_buf_cap;
    int video_stream, audio_stream, rate, channels;
    video_audio_chunk_t *audio_head, *audio_tail;
    size_t audio_frames_emitted;
    size_t audio_pending_offset;
    uint64_t audio_stream_frames;
    double elapsed, cur_pts, pending_pts, frame_duration, start_time;
    double cur_duration, pending_duration;
    double audio_sync_time;
    bool have_frame, have_pending, draining, failed, have_start_time, video_eof;
};

static int frame_sws_colorspace(enum AVColorSpace spc)
{
    switch (spc) {
    case AVCOL_SPC_BT709: return SWS_CS_ITU709;
    case AVCOL_SPC_FCC: return SWS_CS_FCC;
    case AVCOL_SPC_SMPTE240M: return SWS_CS_SMPTE240M;
#ifdef SWS_CS_BT2020
    case AVCOL_SPC_BT2020_NCL:
    case AVCOL_SPC_BT2020_CL: return SWS_CS_BT2020;
#endif
    case AVCOL_SPC_BT470BG:
    case AVCOL_SPC_SMPTE170M:
    default: return SWS_CS_ITU601;
    }
}

static int block_io_open(AVFormatContext *context, AVIOContext **io,
                         const char *url, int flags, AVDictionary **options)
{
    (void)context; (void)io; (void)url; (void)flags; (void)options;
    return AVERROR(EPERM);
}

static int read_memory(void *opaque, uint8_t *buf, int size)
{
    mem_io_t *m = opaque;
    size_t n = m->size - m->pos;
    if (n == 0) return AVERROR_EOF;
    if (n > (size_t)size) n = (size_t)size;
    memcpy(buf, m->data + m->pos, n);
    m->pos += n;
    return (int)n;
}

static int64_t seek_memory(void *opaque, int64_t offset, int whence)
{
    mem_io_t *m = opaque;
    int64_t base;
    if (whence == AVSEEK_SIZE) return (int64_t)m->size;
    whence &= ~AVSEEK_FORCE;
    if (whence == SEEK_SET) base = 0;
    else if (whence == SEEK_CUR) base = (int64_t)m->pos;
    else if (whence == SEEK_END) base = (int64_t)m->size;
    else return AVERROR(EINVAL);
    if (offset < -base || offset > (int64_t)m->size - base) return AVERROR(EINVAL);
    m->pos = (size_t)(base + offset);
    return (int64_t)m->pos;
}

static void open_audio_stream(aow_ui_video_t *v, const AVInputFormat *avi);
static void pump_audio_until(aow_ui_video_t *v, double end_sec);

static int find_stream_info_bounded(AVFormatContext *fmt)
{
    AVDictionary *opts[64];
    unsigned int n = fmt->nb_streams;
    int ret;
    if (n == 0) return avformat_find_stream_info(fmt, NULL);
    if (n > 64) return -1;
    memset(opts, 0, sizeof(opts));
    for (unsigned int i = 0; i < n; ++i) {
        if (av_dict_set(&opts[i], "max_pixels", "16777216", 0) < 0) {
            for (unsigned int j = 0; j < n; ++j) av_dict_free(&opts[j]);
            return -1;
        }
    }
    ret = avformat_find_stream_info(fmt, opts);
    for (unsigned int i = 0; i < n; ++i) av_dict_free(&opts[i]);
    return ret;
}

static void close_audio_stream(aow_ui_video_t *v)
{
    v->audio_resync = false;
    v->audio_have_pending = false;
    v->audio_pending_offset = 0;
    v->audio_stream_frames = 0;
    av_packet_free(&v->audio_pkt);
    av_frame_free(&v->audio_frame);
    avcodec_free_context(&v->audio_codec);
    avformat_close_input(&v->audio_fmt);
    if (v->audio_io) av_freep(&v->audio_io->buffer);
    avio_context_free(&v->audio_io);
}

static void free_audio_queue(aow_ui_video_t *v)
{
    while (v->audio_head) {
        video_audio_chunk_t *c = v->audio_head;
        v->audio_head = c->next;
        free(c->pcm);
        free(c);
    }
    v->audio_head = v->audio_tail = NULL;
}

void aow_ui_video_drop_audio(aow_ui_video_t *v)
{
    if (!v) return;
    close_audio_stream(v);
    free_audio_queue(v);
    v->audio_resync = false;
    v->audio_frames_emitted = 0;
    v->audio_eof = true;
}

void aow_ui_video_close(aow_ui_video_t *v)
{
    if (!v) return;
    aow_ui_video_drop_audio(v);
    sws_freeContext(v->scale);
    av_freep(&v->scale_buf); v->scale_buf_cap = 0;
    av_packet_free(&v->packet);
    av_frame_free(&v->frame);
    av_frame_free(&v->pending_frame);
    avcodec_free_context(&v->codec);
    avformat_close_input(&v->format);
    if (v->io) av_freep(&v->io->buffer);
    avio_context_free(&v->io);
    free(v);
}

aow_ui_video_t *aow_ui_video_open_memory_ex(const uint8_t *data, size_t size, bool load_audio)
{
    aow_ui_video_t *v;
    const AVCodec *decoder;
    const AVInputFormat *avi = av_find_input_format("avi");
    AVStream *stream;
    uint8_t *buffer;
    AVRational fps;
    if (!data || !size || size > INT64_MAX || !avi) return NULL;
    v = calloc(1, sizeof(*v));
    if (!v) return NULL;
    v->mem = (mem_io_t){data, size, 0}; v->audio_stream = -1;
    buffer = av_malloc(4096);
    if (!buffer) goto fail;
    v->io = avio_alloc_context(buffer, 4096, 0, &v->mem, read_memory, NULL, seek_memory);
    if (!v->io) { av_free(buffer); goto fail; }
    v->format = avformat_alloc_context();
    if (!v->format) goto fail;
    v->format->pb = v->io;
    v->format->flags |= AVFMT_FLAG_CUSTOM_IO;
    v->format->io_open = block_io_open;
    if (avformat_open_input(&v->format, NULL, avi, NULL) < 0 ||
        find_stream_info_bounded(v->format) < 0) goto fail;
    v->video_stream = -1;
    for (unsigned int i = 0; i < v->format->nb_streams; ++i) {
        AVStream *candidate = v->format->streams[i];
        AVCodecParameters *p;
        if (!candidate || !(p = candidate->codecpar) ||
            (candidate->disposition & AV_DISPOSITION_ATTACHED_PIC) ||
            p->codec_type != AVMEDIA_TYPE_VIDEO || !avcodec_find_decoder(p->codec_id)) continue;
        if ((p->width > 0 && p->width > AOW_VIDEO_MAX_DIM) ||
            (p->height > 0 && p->height > AOW_VIDEO_MAX_DIM) ||
            (p->width > 0 && p->height > 0 &&
             (uint64_t)p->width * (uint64_t)p->height > AOW_VIDEO_MAX_PIXELS)) continue;
        v->video_stream = (int)i;
        break;
    }
    if (v->video_stream < 0) goto fail;
    stream = v->format->streams[v->video_stream];
    if (stream->start_time != AV_NOPTS_VALUE) {
        double st = stream->start_time * av_q2d(stream->time_base);
        if (isfinite(st)) { v->start_time = st; v->have_start_time = true; }
    }
    decoder = avcodec_find_decoder(stream->codecpar->codec_id);
    if (!decoder || !(v->codec = avcodec_alloc_context3(decoder)) ||
        avcodec_parameters_to_context(v->codec, stream->codecpar) < 0) goto fail;
    v->codec->max_pixels = AOW_VIDEO_MAX_PIXELS;
    if (avcodec_open2(v->codec, decoder, NULL) < 0) goto fail;
    v->frame = av_frame_alloc(); v->pending_frame = av_frame_alloc(); v->packet = av_packet_alloc();
    if (!v->frame || !v->pending_frame || !v->packet) goto fail;
    fps = av_guess_frame_rate(v->format, stream, NULL);
    v->frame_duration = fps.num > 0 && fps.den > 0 ? av_q2d(av_inv_q(fps)) : 1.0 / 15.0;
    if (!isfinite(v->frame_duration) || v->frame_duration <= 0.0 || v->frame_duration > 10.0)
        v->frame_duration = 1.0 / 15.0;
    if (load_audio) {
      for (unsigned int i = 0; i < v->format->nb_streams; ++i) {
        AVCodecParameters *p = v->format->streams[i]->codecpar;
#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(59, 37, 100)
        int ch = p->ch_layout.nb_channels;
#else
        int ch = p->channels;
#endif
        if (p->codec_type == AVMEDIA_TYPE_AUDIO && avcodec_find_decoder(p->codec_id) != NULL &&
            p->sample_rate > 0 && (ch == 1 || ch == 2)) {
            v->audio_stream = (int)i; v->rate = p->sample_rate;
            v->channels = ch; break;
        }
      }
      if (v->audio_stream >= 0) open_audio_stream(v, avi);
    }
    return v;
fail:
    aow_ui_video_close(v);
    return NULL;
}

aow_ui_video_t *aow_ui_video_open_memory(const uint8_t *data, size_t size)
{ return aow_ui_video_open_memory_ex(data, size, true); }

static bool supported_audio_fmt(enum AVSampleFormat fmt)
{
    switch (fmt) {
    case AV_SAMPLE_FMT_U8:   case AV_SAMPLE_FMT_U8P:
    case AV_SAMPLE_FMT_S16:  case AV_SAMPLE_FMT_S16P:
    case AV_SAMPLE_FMT_S32:  case AV_SAMPLE_FMT_S32P:
#if LIBAVUTIL_VERSION_INT >= AV_VERSION_INT(55, 29, 100)
    case AV_SAMPLE_FMT_S64:  case AV_SAMPLE_FMT_S64P:
#endif
    case AV_SAMPLE_FMT_FLT:  case AV_SAMPLE_FMT_FLTP:
    case AV_SAMPLE_FMT_DBL:  case AV_SAMPLE_FMT_DBLP:
        return true;
    default:
        return false;
    }
}

static int16_t frame_sample_s16(const AVFrame *f, int ch, int idx, int channels)
{
    int planar = av_sample_fmt_is_planar((enum AVSampleFormat)f->format);
    const uint8_t *plane = planar ? f->extended_data[ch] : f->extended_data[0];
    size_t pos = planar ? (size_t)idx : (size_t)idx * (size_t)channels + (size_t)ch;
    double d;
    if (!plane) return 0;
    switch ((enum AVSampleFormat)f->format) {
    case AV_SAMPLE_FMT_U8:
    case AV_SAMPLE_FMT_U8P:
        return (int16_t)(((int)plane[pos] - 128) * 256);
    case AV_SAMPLE_FMT_S16:
    case AV_SAMPLE_FMT_S16P: {
        int16_t sample;
        memcpy(&sample, plane + pos * sizeof(sample), sizeof(sample));
        return sample;
    }
    case AV_SAMPLE_FMT_S32:
    case AV_SAMPLE_FMT_S32P: {
        int32_t sample;
        memcpy(&sample, plane + pos * sizeof(sample), sizeof(sample));
        return (int16_t)(sample >> 16);
    }
#if LIBAVUTIL_VERSION_INT >= AV_VERSION_INT(55, 29, 100)
    case AV_SAMPLE_FMT_S64:
    case AV_SAMPLE_FMT_S64P: {
        int64_t sample;
        memcpy(&sample, plane + pos * sizeof(sample), sizeof(sample));
        return (int16_t)(sample >> 48);
    }
#endif
    case AV_SAMPLE_FMT_FLT:
    case AV_SAMPLE_FMT_FLTP: {
        float x;
        memcpy(&x, plane + pos * sizeof(x), sizeof(x));
        d = (double)x;
        break;
    }
    case AV_SAMPLE_FMT_DBL:
    case AV_SAMPLE_FMT_DBLP:
        memcpy(&d, plane + pos * sizeof(d), sizeof(d));
        break;
    default:
        return 0;
    }
    if (!isfinite(d)) return 0;
    if (d > 1.0) d = 1.0;
    if (d < -1.0) d = -1.0;
    return (int16_t)(d < 0.0 ? d * 32768.0 : d * 32767.0);
}

static int16_t frame_sample_mapped(const AVFrame *f, int out_ch, int out_channels, int src_ch, int idx)
{
    int64_t sum = 0;
    int cnt = 0;
    if (src_ch == out_channels) return frame_sample_s16(f, out_ch, idx, src_ch);
    if (src_ch == 1) return frame_sample_s16(f, 0, idx, 1);
    for (int c = 0; c < src_ch; ++c) {
        if (out_channels == 1 || (c & 1) == out_ch) {
            sum += frame_sample_s16(f, c, idx, src_ch);
            ++cnt;
        }
    }
    return cnt ? (int16_t)(sum / cnt) : 0;
}

static int16_t frame_sample_resampled(const AVFrame *f, int out_ch, int out_channels,
                                      int src_ch, size_t out_idx, int dst_rate)
{
    if (f->sample_rate == dst_rate) {
        if (out_idx > (size_t)(f->nb_samples - 1)) out_idx = (size_t)(f->nb_samples - 1);
        return frame_sample_mapped(f, out_ch, out_channels, src_ch, (int)out_idx);
    }
    double step = (double)f->sample_rate / (double)dst_rate;
    double val;
    if (f->sample_rate < dst_rate) {
        double pos = (double)out_idx * step;
        int i0 = pos <= 0.0 ? 0 : (pos >= (double)(f->nb_samples - 1) ? f->nb_samples - 1 : (int)pos);
        int i1 = i0 + 1 < f->nb_samples ? i0 + 1 : i0;
        double frac = pos - (double)i0;
        if (frac < 0.0) frac = 0.0;
        else if (frac > 1.0) frac = 1.0;
        double s0 = (double)frame_sample_mapped(f, out_ch, out_channels, src_ch, i0);
        double s1 = (double)frame_sample_mapped(f, out_ch, out_channels, src_ch, i1);
        val = s0 + (s1 - s0) * frac;
    } else {
        double cur = (double)out_idx * step;
        double end = (double)(out_idx + 1) * step;
        double sum = 0.0, wsum = 0.0;
        if (cur < 0.0) cur = 0.0;
        if (end > (double)f->nb_samples) end = (double)f->nb_samples;
        int idx = (int)cur;
        while (idx < f->nb_samples && cur < end) {
            double next_edge = (double)(idx + 1);
            if (next_edge > end) next_edge = end;
            double seg = next_edge - cur;
            if (seg > 0.0) {
                sum += (double)frame_sample_mapped(f, out_ch, out_channels, src_ch, idx) * seg;
                wsum += seg;
            }
            cur = next_edge;
            ++idx;
        }
        val = wsum > 0.0 ? sum / wsum : 0.0;
    }
    if (val < -32768.0) val = -32768.0;
    else if (val > 32767.0) val = 32767.0;
    return (int16_t)(val < 0.0 ? val - 0.5 : val + 0.5);
}

static audio_queue_status_t queue_audio_frame(aow_ui_video_t *v, const AVFrame *af, size_t limit_frames)
{
#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(59, 37, 100)
    int ch = af->ch_layout.nb_channels;
#else
    int ch = af->channels;
#endif
    size_t start_idx = 0;
    size_t base_start_idx = 0;
    bool partial = false;
    size_t pkt_frames;
    size_t emitted = v->audio_frames_emitted;
    size_t count, pkt_bytes;
    uint64_t gap = 0, target_frame;
    video_audio_chunk_t *gap_chunk = NULL, *pcm_chunk = NULL;
    int16_t *pcm = NULL;
    if (v->channels <= 0 || v->rate <= 0) return AUDIO_QUEUE_ERROR;
    if (af->nb_samples <= 0 || af->sample_rate <= 0 || ch <= 0 ||
        !supported_audio_fmt((enum AVSampleFormat)af->format))
        return AUDIO_QUEUE_OK;
    if (af->sample_rate == v->rate) {
        pkt_frames = (size_t)af->nb_samples;
    } else {
        double scaled = (double)af->nb_samples * (double)v->rate / (double)af->sample_rate + 0.5;
        if (!isfinite(scaled) || scaled < 1.0 || scaled >= (double)SIZE_MAX)
            return AUDIO_QUEUE_OK;
        pkt_frames = (size_t)scaled;
    }
    if (af->best_effort_timestamp != AV_NOPTS_VALUE && v->have_start_time) {
        double pkt_time = af->best_effort_timestamp *
            av_q2d(v->audio_fmt->streams[v->audio_stream]->time_base) - v->start_time;
        if (!isfinite(pkt_time)) return AUDIO_QUEUE_ERROR;
        if (pkt_time < 0.0) {
            double lead = (-pkt_time) * (double)v->rate + 0.5;
            if (!isfinite(lead) || lead >= (double)pkt_frames) {
                v->audio_pending_offset = 0;
                return AUDIO_QUEUE_OK;
            }
            size_t drop_frames = (size_t)lead;
            start_idx += drop_frames;
            pkt_frames -= drop_frames;
            pkt_time = 0.0;
        }
        double rounded = pkt_time * (double)v->rate + 0.5;
        if (!isfinite(rounded) || rounded >= 0x1p64) return AUDIO_QUEUE_ERROR;
        target_frame = (uint64_t)rounded;
        base_start_idx = start_idx;
        if (v->audio_pending_offset >= pkt_frames) {
            v->audio_pending_offset = 0;
            return AUDIO_QUEUE_OK;
        }
        start_idx += v->audio_pending_offset;
        pkt_frames -= v->audio_pending_offset;
        if ((uint64_t)v->audio_pending_offset > UINT64_MAX - target_frame)
            return AUDIO_QUEUE_ERROR;
        target_frame += (uint64_t)v->audio_pending_offset;
    } else {
        base_start_idx = 0;
        if (v->audio_pending_offset >= pkt_frames) {
            v->audio_pending_offset = 0;
            return AUDIO_QUEUE_OK;
        }
        start_idx += v->audio_pending_offset;
        pkt_frames -= v->audio_pending_offset;
        target_frame = v->audio_stream_frames;
    }
    double elapsed_frames = v->audio_sync_time * (double)v->rate + 0.5;
    if (!isfinite(elapsed_frames) || elapsed_frames < 0.0 ||
        elapsed_frames >= 0x1p64 || elapsed_frames >= (double)SIZE_MAX)
        return AUDIO_QUEUE_ERROR;
    if (emitted < (size_t)elapsed_frames) {
        free_audio_queue(v);
        v->audio_resync = true;
        emitted = (size_t)elapsed_frames;
        v->audio_frames_emitted = emitted;
    }
    if (target_frame < (uint64_t)emitted) {
        uint64_t overlap = (uint64_t)emitted - target_frame;
        if (overlap >= pkt_frames) {
            if ((uint64_t)pkt_frames <= UINT64_MAX - target_frame) {
                uint64_t end_frame = target_frame + (uint64_t)pkt_frames;
                if (end_frame > v->audio_stream_frames) v->audio_stream_frames = end_frame;
            }
            v->audio_pending_offset = 0;
            return AUDIO_QUEUE_OK;
        }
        start_idx += (size_t)overlap;
        pkt_frames -= (size_t)overlap;
    } else {
        if (target_frame > (uint64_t)emitted) {
            gap = target_frame - (uint64_t)emitted;
            if (gap > (uint64_t)v->rate * 600u || gap > SIZE_MAX - emitted)
                return AUDIO_QUEUE_ERROR;
        }
        if (target_frame >= (uint64_t)limit_frames) return AUDIO_QUEUE_DEFER;
    }
    if (!pkt_frames) { v->audio_pending_offset = 0; return AUDIO_QUEUE_OK; }
    if (emitted > limit_frames || gap >= (uint64_t)(limit_frames - emitted))
        return AUDIO_QUEUE_DEFER;
    size_t max_emit = limit_frames - emitted - (size_t)gap;
    if (pkt_frames > max_emit) {
        pkt_frames = max_emit;
        partial = true;
    }
    if (pkt_frames > SIZE_MAX / (size_t)v->channels) return AUDIO_QUEUE_ERROR;
    count = pkt_frames * (size_t)v->channels;
    if (count > SIZE_MAX / sizeof(int16_t)) return AUDIO_QUEUE_ERROR;
    pkt_bytes = count * sizeof(int16_t);
    if (pkt_frames > SIZE_MAX - emitted - (size_t)gap) return AUDIO_QUEUE_ERROR;
    if (gap) gap_chunk = malloc(sizeof(*gap_chunk));
    if (count) {
        pcm_chunk = malloc(sizeof(*pcm_chunk));
        pcm = malloc(pkt_bytes);
    }
    if ((gap && !gap_chunk) || (count && (!pcm_chunk || !pcm))) {
        free(gap_chunk); free(pcm_chunk); free(pcm);
        return AUDIO_QUEUE_ERROR;
    }
    for (size_t i = 0; i < pkt_frames; ++i)
        for (int c = 0; c < v->channels; ++c)
            pcm[i * (size_t)v->channels + (size_t)c] =
                frame_sample_resampled(af, c, v->channels, ch, start_idx + i, v->rate);
    if (gap_chunk) {
        gap_chunk->next = NULL; gap_chunk->pcm = NULL; gap_chunk->frames = (size_t)gap;
        gap_chunk->rate = v->rate; gap_chunk->channels = 1;
        if (v->audio_tail) v->audio_tail->next = gap_chunk; else v->audio_head = gap_chunk;
        v->audio_tail = gap_chunk;
    }
    if (pcm_chunk) {
        pcm_chunk->next = NULL; pcm_chunk->pcm = pcm; pcm_chunk->frames = pkt_frames;
        pcm_chunk->rate = v->rate; pcm_chunk->channels = v->channels;
        if (v->audio_tail) v->audio_tail->next = pcm_chunk; else v->audio_head = pcm_chunk;
        v->audio_tail = pcm_chunk;
    }
    v->audio_frames_emitted = emitted + (size_t)gap + pkt_frames;
    if ((uint64_t)v->audio_frames_emitted > v->audio_stream_frames)
        v->audio_stream_frames = (uint64_t)v->audio_frames_emitted;
    if (partial) {
        v->audio_pending_offset = (start_idx - base_start_idx) + pkt_frames;
        return AUDIO_QUEUE_DEFER;
    }
    v->audio_pending_offset = 0;
    return AUDIO_QUEUE_OK;
}

static void open_audio_stream(aow_ui_video_t *v, const AVInputFormat *avi)
{
    const AVCodec *decoder;
    AVCodecParameters *params;
    uint8_t *buffer;
    v->audio_mem = v->mem;
    v->audio_mem.pos = 0;
    buffer = av_malloc(4096);
    if (!buffer) goto fail;
    v->audio_io = avio_alloc_context(buffer, 4096, 0, &v->audio_mem,
                                     read_memory, NULL, seek_memory);
    if (!v->audio_io) { av_free(buffer); goto fail; }
    v->audio_fmt = avformat_alloc_context();
    if (!v->audio_fmt) goto fail;
    v->audio_fmt->pb = v->audio_io;
    v->audio_fmt->flags |= AVFMT_FLAG_CUSTOM_IO;
    v->audio_fmt->io_open = block_io_open;
    if (avformat_open_input(&v->audio_fmt, NULL, avi, NULL) < 0) goto fail;
    for (unsigned int i = 0; i < v->audio_fmt->nb_streams; ++i)
        if (i != (unsigned)v->audio_stream && v->audio_fmt->streams[i])
            v->audio_fmt->streams[i]->discard = AVDISCARD_ALL;
    if (find_stream_info_bounded(v->audio_fmt) < 0) goto fail;
    for (unsigned int i = 0; i < v->audio_fmt->nb_streams; ++i)
        if (i != (unsigned)v->audio_stream && v->audio_fmt->streams[i])
            v->audio_fmt->streams[i]->discard = AVDISCARD_DEFAULT;
    if (v->audio_stream < 0 || (unsigned)v->audio_stream >= v->audio_fmt->nb_streams ||
        !v->audio_fmt->streams[v->audio_stream] ||
        !v->audio_fmt->streams[v->audio_stream]->codecpar) goto fail;
    params = v->audio_fmt->streams[v->audio_stream]->codecpar;
#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(59, 37, 100)
    if (params->ch_layout.nb_channels != v->channels) goto fail;
#else
    if (params->channels != v->channels) goto fail;
#endif
    if (params->codec_type != AVMEDIA_TYPE_AUDIO || params->sample_rate != v->rate) goto fail;
    decoder = avcodec_find_decoder(params->codec_id);
    if (!decoder || !(v->audio_codec = avcodec_alloc_context3(decoder)) ||
        avcodec_parameters_to_context(v->audio_codec, params) < 0 ||
        avcodec_open2(v->audio_codec, decoder, NULL) < 0) goto fail;
    v->audio_frame = av_frame_alloc();
    v->audio_pkt = av_packet_alloc();
    if (!v->audio_frame || !v->audio_pkt) goto fail;
    return;
fail:
    close_audio_stream(v);
    v->audio_eof = true;
}

static void pump_audio_until(aow_ui_video_t *v, double end_sec)
{
    unsigned int read_budget = 128;
    double target;
    size_t target_frames;
    if (!v->audio_codec || v->audio_eof || v->rate <= 0) return;
    if (!isfinite(end_sec) || end_sec <= 0.0) return;
    target = end_sec * (double)v->rate + 0.5;
    if (!isfinite(target) || target <= 0.0) return;
    target_frames = target >= (double)SIZE_MAX ? SIZE_MAX : (size_t)target;
    while (!v->audio_eof && v->audio_frames_emitted < target_frames) {
        int result;
        if (v->audio_have_pending) {
            audio_queue_status_t st = queue_audio_frame(v, v->audio_frame, target_frames);
            if (st == AUDIO_QUEUE_DEFER) break;
            v->audio_pending_offset = 0;
            av_frame_unref(v->audio_frame);
            v->audio_have_pending = false;
            if (st == AUDIO_QUEUE_ERROR) { v->audio_eof = true; break; }
            continue;
        }
        result = avcodec_receive_frame(v->audio_codec, v->audio_frame);
        if (result == 0) {
            audio_queue_status_t st = queue_audio_frame(v, v->audio_frame, target_frames);
            if (st == AUDIO_QUEUE_DEFER) { v->audio_have_pending = true; break; }
            v->audio_pending_offset = 0;
            av_frame_unref(v->audio_frame);
            if (st == AUDIO_QUEUE_ERROR) v->audio_eof = true;
            continue;
        }
        av_frame_unref(v->audio_frame);
        if (result == AVERROR_EOF || v->audio_draining) {
            v->audio_eof = true;
            break;
        }
        if (result != AVERROR(EAGAIN) && result != AVERROR_INVALIDDATA) {
            v->audio_eof = true;
            break;
        }
        if (!read_budget) break;
        --read_budget;
        result = av_read_frame(v->audio_fmt, v->audio_pkt);
        if (result < 0) {
            av_packet_unref(v->audio_pkt);
            if (result == AVERROR_EOF) {
                v->audio_draining = true;
                result = avcodec_send_packet(v->audio_codec, NULL);
                if (result < 0 && result != AVERROR(EAGAIN)) v->audio_eof = true;
            } else {
                v->audio_eof = true;
            }
            continue;
        }
        if (v->audio_pkt->stream_index != v->audio_stream) {
            av_packet_unref(v->audio_pkt);
            continue;
        }
        result = avcodec_send_packet(v->audio_codec, v->audio_pkt);
        av_packet_unref(v->audio_pkt);
        if (result < 0 && result != AVERROR(EAGAIN) && result != AVERROR_INVALIDDATA)
            v->audio_eof = true;
    }
}

static bool decode_frame_into(aow_ui_video_t *v, AVFrame *frame, double *pts, double *dur,
                              unsigned int *read_budget)
{
    av_frame_unref(frame);
    for (;;) {
        int result = avcodec_receive_frame(v->codec, frame);
        if (result == 0) {
            int64_t raw_dur;
#if LIBAVUTIL_VERSION_INT >= AV_VERSION_INT(57, 30, 100)
            raw_dur = frame->duration;
#else
            raw_dur = frame->pkt_duration;
#endif
            double d = raw_dur > 0 ? (double)raw_dur *
                av_q2d(v->format->streams[v->video_stream]->time_base) : v->frame_duration;
            if (!isfinite(d) || d <= 0.0 || d > 60.0) d = v->frame_duration;
            *dur = d;
            double step_dur = v->cur_duration > 0.0 ? v->cur_duration : v->frame_duration;
            if (frame->best_effort_timestamp != AV_NOPTS_VALUE) {
                double time = frame->best_effort_timestamp *
                    av_q2d(v->format->streams[v->video_stream]->time_base);
                if (!isfinite(time)) { v->failed = true; return false; }
                if (!v->have_start_time) {
                    v->start_time = v->have_frame ? time - (v->cur_pts + step_dur) : time;
                    v->have_start_time = true;
                }
                *pts = time - v->start_time;
            } else *pts = v->have_frame ? v->cur_pts + step_dur : 0.0;
            if (!isfinite(*pts) || *pts < -60.0 || *pts > 3600.0 ||
                (v->have_frame && *pts - v->cur_pts > 60.0)) {
                v->failed = true;
                return false;
            }
            return true;
        }
        if (result != AVERROR(EAGAIN)) {
            if (result == AVERROR_EOF) v->video_eof = true;
            else v->failed = true;
            return false;
        }
        if (v->draining) { v->failed = true; return false; }
        if (!*read_budget) return false;
        --(*read_budget);
        result = av_read_frame(v->format, v->packet);
        if (result < 0) {
            if (result != AVERROR_EOF || avcodec_send_packet(v->codec, NULL) < 0) {
                v->failed = true;
                return false;
            }
            v->draining = true;
        } else {
            if (v->packet->stream_index == v->video_stream &&
                avcodec_send_packet(v->codec, v->packet) < 0) v->failed = true;
            av_packet_unref(v->packet);
            if (v->failed) return false;
        }
    }
}

bool aow_ui_video_step(aow_ui_video_t *v, double dt, aow_framebuffer_t *dst)
{
    unsigned int video_read_budget = 128;
    unsigned int frame_budget = 4;
    uint64_t w, h;
    uint8_t *planes[4] = { NULL, NULL, NULL, NULL };
    int strides[4] = { 0, 0, 0, 0 };
    if (!v || v->failed) return false;
    if (!isfinite(dt) || dt < 0) { v->failed = true; return false; }
    if (dst && (!dst->rgba || !dst->width || !dst->height ||
                dst->width > INT_MAX / 4 || dst->height > INT_MAX ||
                dst->stride < (size_t)dst->width * 4 || dst->stride > INT_MAX))
        { v->failed = true; return false; }
    v->elapsed += dt;
    if (!isfinite(v->elapsed)) { v->failed = true; return false; }
    if (!v->have_frame && !v->video_eof) {
        if (decode_frame_into(v, v->frame, &v->cur_pts, &v->cur_duration, &video_read_budget)) {
            v->have_frame = true;
            v->have_pending = decode_frame_into(v, v->pending_frame, &v->pending_pts, &v->pending_duration, &video_read_budget);
        } else if (v->failed || v->video_eof) {
            if (v->video_eof) v->failed = true;
            return false;
        }
    } else if (v->have_frame && !v->have_pending && !v->video_eof) {
        v->have_pending = decode_frame_into(v, v->pending_frame, &v->pending_pts, &v->pending_duration, &video_read_budget);
    }
    while (v->have_pending && v->elapsed >= v->pending_pts && frame_budget > 0) {
        AVFrame *frame = v->frame;
        v->frame = v->pending_frame;
        v->pending_frame = frame;
        v->cur_pts = v->pending_pts;
        v->cur_duration = v->pending_duration;
        --frame_budget;
        v->have_pending = decode_frame_into(v, v->pending_frame, &v->pending_pts, &v->pending_duration, &video_read_budget);
    }
    if (v->failed) return false;
    if (!v->have_frame) {
        if (dst) {
            for (uint32_t y = 0; y < dst->height; ++y) {
                uint8_t *row = dst->rgba + (size_t)y * dst->stride;
                for (uint32_t x = 0; x < dst->width; ++x) {
                    row[4 * x] = row[4 * x + 1] = row[4 * x + 2] = 0;
                    row[4 * x + 3] = 255;
                }
            }
        }
        return !v->video_eof;
    }
    bool video_catching_up = v->have_pending && v->elapsed >= v->pending_pts;
    double audio_clock = video_catching_up ? v->cur_pts : v->elapsed;
    if (audio_clock < 0.0) audio_clock = 0.0;
    v->audio_sync_time = audio_clock;
    double last_dur = v->cur_duration > 0.0 ? v->cur_duration : v->frame_duration;
    bool video_done = v->have_frame && !v->have_pending && v->video_eof &&
        v->elapsed >= v->cur_pts + last_dur;
    pump_audio_until(v, v->audio_sync_time + 0.5);
    if (video_done && (!v->audio_codec || v->audio_eof)) {
        double audio_end = v->rate > 0 ? (double)v->audio_frames_emitted / (double)v->rate : 0.0;
        if (!v->audio_codec || v->elapsed >= audio_end) return false;
    }
    if (v->elapsed < v->cur_pts) {
        if (dst) {
            for (uint32_t y = 0; y < dst->height; ++y) {
                uint8_t *row = dst->rgba + (size_t)y * dst->stride;
                for (uint32_t x = 0; x < dst->width; ++x) {
                    row[4 * x] = row[4 * x + 1] = row[4 * x + 2] = 0;
                    row[4 * x + 3] = 255;
                }
            }
        }
        return true;
    }
    if (v->frame->width <= 0 || v->frame->height <= 0 ||
        v->frame->width > AOW_VIDEO_MAX_DIM || v->frame->height > AOW_VIDEO_MAX_DIM ||
        (uint64_t)v->frame->width * (uint64_t)v->frame->height > AOW_VIDEO_MAX_PIXELS)
        { v->failed = true; return false; }
    if (!dst) return true;
    AVRational sar = v->frame->sample_aspect_ratio;
    if (sar.num <= 0 || sar.den <= 0)
        sar = v->format->streams[v->video_stream]->sample_aspect_ratio;
    double aspect = (double)v->frame->width / (double)v->frame->height;
    if (sar.num > 0 && sar.den > 0)
        aspect *= (double)sar.num / (double)sar.den;
    if (!isfinite(aspect) || aspect <= 0.0) { v->failed = true; return false; }
    double dw = (double)dst->width;
    double dh = dw / aspect;
    if (!isfinite(dh)) { v->failed = true; return false; }
    if (dh > (double)dst->height) {
        dh = (double)dst->height;
        dw = dh * aspect;
        if (!isfinite(dw)) { v->failed = true; return false; }
    }
    w = (uint64_t)(dw + 0.5);
    h = (uint64_t)(dh + 0.5);
    if (!w) w = 1;
    if (!h) h = 1;
    if (w > dst->width) w = dst->width;
    if (h > dst->height) h = dst->height;
    for (uint32_t y = 0; y < dst->height; ++y) {
        uint8_t *row = dst->rgba + (size_t)y * dst->stride;
        for (uint32_t x = 0; x < dst->width; ++x) {
            row[4 * x] = row[4 * x + 1] = row[4 * x + 2] = 0; row[4 * x + 3] = 255;
        }
    }
    v->scale = sws_getCachedContext(v->scale, v->frame->width, v->frame->height,
        (enum AVPixelFormat)v->frame->format, (int)w, (int)h, AV_PIX_FMT_RGBA,
        SWS_BILINEAR, NULL, NULL, NULL);
    if (!v->scale) { v->failed = true; return false; }
    const int *src_coeffs = sws_getCoefficients(frame_sws_colorspace(v->frame->colorspace));
    const int *dst_coeffs = sws_getCoefficients(SWS_CS_DEFAULT);
    int src_range = v->frame->color_range == AVCOL_RANGE_JPEG ? 1 : 0;
    (void)sws_setColorspaceDetails(v->scale, src_coeffs, src_range, dst_coeffs, 1,
                                   0, 1 << 16, 1 << 16);
    size_t row_bytes = (size_t)w * 4;
    if (row_bytes > SIZE_MAX - 63) { v->failed = true; return false; }
    size_t sws_stride = (row_bytes + 63) & ~(size_t)63;
    if (sws_stride > (size_t)INT_MAX || (size_t)h > (SIZE_MAX - AV_INPUT_BUFFER_PADDING_SIZE) / sws_stride)
        { v->failed = true; return false; }
    size_t need = sws_stride * (size_t)h + AV_INPUT_BUFFER_PADDING_SIZE;
    if (need > v->scale_buf_cap) {
        uint8_t *nb = av_malloc(need);
        if (!nb) { v->failed = true; return false; }
        av_free(v->scale_buf);
        v->scale_buf = nb;
        v->scale_buf_cap = need;
    }
    planes[0] = v->scale_buf;
    strides[0] = (int)sws_stride;
    if (sws_scale(v->scale, (const uint8_t *const *)v->frame->data, v->frame->linesize,
                  0, v->frame->height, planes, strides) != (int)h) {
        v->failed = true;
        return false;
    }
    uint8_t *dst_base = dst->rgba + ((dst->height - (size_t)h) / 2) * dst->stride +
        ((dst->width - (size_t)w) / 2) * 4;
    for (uint64_t y = 0; y < h; ++y)
        memcpy(dst_base + (size_t)y * dst->stride, v->scale_buf + (size_t)y * sws_stride, row_bytes);
    return true;
}

bool aow_ui_video_read_audio(aow_ui_video_t *v, int16_t **out_pcm, size_t *out_frames,
                             int *out_rate, int *out_channels)
{
    video_audio_chunk_t *c;
    if (!v || !out_pcm || !out_frames || !out_rate || !out_channels || !v->audio_head) return false;
    c = v->audio_head; v->audio_head = c->next;
    if (!v->audio_head) v->audio_tail = NULL;
    *out_pcm = c->pcm; *out_frames = c->frames; *out_rate = c->rate; *out_channels = c->channels;
    free(c);
    return true;
}

bool aow_ui_video_take_audio_resync(aow_ui_video_t *v)
{
    bool flag;
    if (!v) return false;
    flag = v->audio_resync;
    v->audio_resync = false;
    return flag;
}

double aow_ui_video_audio_ahead_sec(const aow_ui_video_t *v)
{
    double emitted_sec;
    if (!v || !v->audio_codec || v->rate <= 0) return 0.0;
    emitted_sec = (double)v->audio_frames_emitted / (double)v->rate;
    return emitted_sec > v->audio_sync_time ? emitted_sec - v->audio_sync_time : 0.0;
}

bool aow_ui_video_available(void) { return true; }
bool aow_ui_video_failed(const aow_ui_video_t *v) { return !v || v->failed; }
#else

aow_ui_video_t *aow_ui_video_open_memory(const uint8_t *data, size_t size)
{ (void)data; (void)size; return NULL; }
aow_ui_video_t *aow_ui_video_open_memory_ex(const uint8_t *data, size_t size, bool load_audio)
{ (void)data; (void)size; (void)load_audio; return NULL; }
bool aow_ui_video_step(aow_ui_video_t *video, double dt_seconds, aow_framebuffer_t *dst)
{ (void)video; (void)dt_seconds; (void)dst; return false; }
bool aow_ui_video_read_audio(aow_ui_video_t *video, int16_t **out_pcm, size_t *out_frames,
                             int *out_rate, int *out_channels)
{ (void)video; (void)out_pcm; (void)out_frames; (void)out_rate; (void)out_channels; return false; }
void aow_ui_video_close(aow_ui_video_t *video) { (void)video; }
void aow_ui_video_drop_audio(aow_ui_video_t *video) { (void)video; }
bool aow_ui_video_take_audio_resync(aow_ui_video_t *video) { (void)video; return false; }
double aow_ui_video_audio_ahead_sec(const aow_ui_video_t *video) { (void)video; return 0.0; }
bool aow_ui_video_available(void) { return false; }
bool aow_ui_video_failed(const aow_ui_video_t *video) { (void)video; return true; }
#endif
