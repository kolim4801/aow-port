/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOW_AUDIO_H
#define AOW_AUDIO_H

#include "core/aow_core.h"
#include "vfs/aow_vfs.h"

#define AOW_AUDIO_DEFAULT_SAMPLE_RATE 44100U
#define AOW_AUDIO_SFX_CHANNELS 32U
#define AOW_AUDIO_IT_MAX_CHANNELS 64U
#define AOW_MUSIC_TRACK_COUNT 24U

typedef enum {
    AOW_MUSIC_CUE_NONE = 0,
    AOW_MUSIC_CUE_TITLE,
    AOW_MUSIC_CUE_STRATEGIC_PEACE,
    AOW_MUSIC_CUE_STRATEGIC_TENSION,
    AOW_MUSIC_CUE_COMBAT_DEFEND,
    AOW_MUSIC_CUE_COMBAT_OUTNUM,
    AOW_MUSIC_CUE_COMBAT_RACES,
    AOW_MUSIC_CUE_VICTORY_SUNSET
} aow_music_cue_t;

typedef enum {
    AOW_MUSIC_SOURCE_AUTO = 0,
    AOW_MUSIC_SOURCE_TRACKER,
    AOW_MUSIC_SOURCE_SOUNDTRACK
} aow_music_source_t;

typedef enum {
    AOW_STREAM_CODEC_NONE = 0,
    AOW_STREAM_CODEC_MP3,
    AOW_STREAM_CODEC_OGG
} aow_stream_codec_t;

typedef struct {
    uint32_t id;
    const char *stem;
    const char *it_path;
    const char *mp3_name;
    const char *ogg_name;
    const char *title;
    aow_music_cue_t cue;
    const char *theme_tag;
} aow_music_track_info_t;

size_t aow_music_track_count(void);
const aow_music_track_info_t *aow_music_track_by_index(size_t index);
const aow_music_track_info_t *aow_music_track_find_stem(const char *stem_or_path);
size_t aow_music_tracks_for_cue(aow_music_cue_t cue,
                                const aow_music_track_info_t **out_tracks,
                                size_t max_tracks);
bool aow_music_parse_source(const char *name, aow_music_source_t *out_source);

typedef struct aow_it_module aow_it_module_t;
typedef struct {
    char title[27];
    uint16_t ord_num, ins_num, smp_num, pat_num, cwtv, cmwt, flags, special;
    uint8_t global_volume, mix_volume, initial_speed, initial_tempo, pan_separation;
    bool uses_instruments, linear_slides, stereo_output;
    uint32_t sample_rate;
} aow_it_info_t;

aow_it_module_t *aow_it_load_memory(const uint8_t *data, size_t size,
                                     uint32_t sample_rate);
aow_it_module_t *aow_it_load_vfs(const aow_vfs_t *vfs, const char *virtual_path,
                                  uint32_t sample_rate);
void aow_it_destroy(aow_it_module_t *mod);
void aow_it_get_info(const aow_it_module_t *mod, aow_it_info_t *out_info);
void aow_it_reset(aow_it_module_t *mod);
void aow_it_set_looping(aow_it_module_t *mod, bool loop);
bool aow_it_finished(const aow_it_module_t *mod);
size_t aow_it_render_f32(aow_it_module_t *mod, float *interleaved_stereo,
                         size_t frames);
size_t aow_it_render_s16(aow_it_module_t *mod, int16_t *interleaved_stereo,
                         size_t frames);
bool aow_it_decompress_sample(const uint8_t *src, size_t src_size, bool is_16bit,
                              bool is_it215, int16_t *dst_samples,
                              size_t sample_count, size_t *out_bytes_consumed);

typedef struct aow_music_stream aow_music_stream_t;
bool aow_stream_codec_available(aow_stream_codec_t codec);
aow_music_stream_t *aow_stream_open_memory(const uint8_t *data, size_t size,
                                            aow_stream_codec_t codec_hint,
                                            uint32_t target_sample_rate);
aow_music_stream_t *aow_stream_open_vfs(const aow_vfs_t *vfs,
                                         const char *virtual_path,
                                         uint32_t target_sample_rate);
void aow_stream_close(aow_music_stream_t *stream);
void aow_stream_set_looping(aow_music_stream_t *stream, bool loop);
bool aow_stream_reset(aow_music_stream_t *stream);
aow_stream_codec_t aow_stream_get_codec(const aow_music_stream_t *stream);
uint32_t aow_stream_get_source_rate(const aow_music_stream_t *stream);
size_t aow_stream_render_f32(aow_music_stream_t *stream, float *interleaved_stereo,
                             size_t frames);
size_t aow_stream_render_s16(aow_music_stream_t *stream, int16_t *interleaved_stereo,
                             size_t frames);

typedef struct aow_sfx aow_sfx_t;
aow_sfx_t *aow_sfx_create_pcm(const int16_t *samples, uint32_t frame_count,
                               uint32_t sample_rate, uint8_t channels);
aow_sfx_t *aow_sfx_load_wav_memory(const uint8_t *data, size_t size);
aow_sfx_t *aow_sfx_load_wav_vfs(const aow_vfs_t *vfs, const char *virtual_path);
void aow_sfx_destroy(aow_sfx_t *sfx);
uint32_t aow_sfx_frame_count(const aow_sfx_t *sfx);
uint32_t aow_sfx_sample_rate(const aow_sfx_t *sfx);
uint8_t aow_sfx_channels(const aow_sfx_t *sfx);

typedef struct aow_audio aow_audio_t;
typedef uint32_t aow_sfx_handle_t;
typedef struct {
    uint32_t sample_rate;
    uint16_t buffer_frames;
    bool headless;
    const aow_vfs_t *vfs;
    const aow_options_t *options;
} aow_audio_config_t;
typedef struct {
    float volume;
    float pan;
    float pitch;
    bool loop;
} aow_sfx_play_params_t;

aow_audio_t *aow_audio_create(const aow_audio_config_t *config);
void aow_audio_destroy(aow_audio_t *audio);
bool aow_audio_device_open(const aow_audio_t *audio);
void aow_audio_set_paused(aow_audio_t *audio, bool paused);
uint32_t aow_audio_sample_rate(const aow_audio_t *audio);
void aow_audio_apply_options(aow_audio_t *audio, const aow_options_t *options);
void aow_audio_set_master_volume(aow_audio_t *audio, float volume);
void aow_audio_set_music_volume(aow_audio_t *audio, float volume);
void aow_audio_set_sfx_volume(aow_audio_t *audio, float volume);
void aow_audio_set_muted(aow_audio_t *audio, bool muted);
void aow_audio_set_music_source(aow_audio_t *audio, aow_music_source_t source);
aow_music_source_t aow_audio_get_music_source(const aow_audio_t *audio);
aow_music_source_t aow_audio_get_active_music_source(const aow_audio_t *audio);
bool aow_audio_toggle_music_source(aow_audio_t *audio, float crossfade_sec);
aow_sfx_handle_t aow_audio_play_sfx(aow_audio_t *audio, const aow_sfx_t *sfx,
                                     const aow_sfx_play_params_t *params);
bool aow_audio_sfx_is_playing(const aow_audio_t *audio, aow_sfx_handle_t handle);
void aow_audio_sfx_set_params(aow_audio_t *audio, aow_sfx_handle_t handle,
                              float volume, float pan, float pitch);
void aow_audio_stop_sfx(aow_audio_t *audio, aow_sfx_handle_t handle);
void aow_audio_stop_sfx_buffer(aow_audio_t *audio, const aow_sfx_t *sfx);
void aow_audio_stop_all_sfx(aow_audio_t *audio);
bool aow_audio_queue_pcm(aow_audio_t *audio, const int16_t *samples, size_t frames,
                         uint32_t rate, uint8_t channels);
bool aow_audio_queue_silence(aow_audio_t *audio, size_t frames, uint32_t rate);
void aow_audio_clear_pcm(aow_audio_t *audio);
void aow_audio_trim_pcm_to(aow_audio_t *audio, double max_seconds);
bool aow_audio_pcm_pending(const aow_audio_t *audio);
bool aow_audio_pcm_has_audible(const aow_audio_t *audio);
size_t aow_audio_active_sfx_count(const aow_audio_t *audio);
bool aow_audio_play_music_track(aow_audio_t *audio, const char *stem_or_path,
                                float crossfade_sec, bool loop);
bool aow_audio_play_music_cue(aow_audio_t *audio, aow_music_cue_t cue,
                              uint32_t variant_index, float crossfade_sec);
bool aow_audio_play_music_it_memory(aow_audio_t *audio, const uint8_t *data,
                                    size_t size, float crossfade_sec, bool loop);
bool aow_audio_play_music_stream_memory(aow_audio_t *audio, const uint8_t *data,
                                        size_t size, aow_stream_codec_t codec_hint,
                                        float crossfade_sec, bool loop);
void aow_audio_stop_music(aow_audio_t *audio, float fade_out_sec);
bool aow_audio_music_is_playing(const aow_audio_t *audio);
const aow_music_track_info_t *aow_audio_current_track(const aow_audio_t *audio);
void aow_audio_mix_frames(aow_audio_t *audio, int16_t *interleaved_stereo,
                          size_t frames);

#endif
