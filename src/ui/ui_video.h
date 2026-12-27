/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOW_UI_VIDEO_H
#define AOW_UI_VIDEO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "render/aow_render.h"

typedef aow_surface_t aow_framebuffer_t;
typedef struct aow_ui_video aow_ui_video_t;
/* The input bytes must remain valid until close. */
aow_ui_video_t *aow_ui_video_open_memory(const uint8_t *data, size_t size);
aow_ui_video_t *aow_ui_video_open_memory_ex(const uint8_t *data, size_t size, bool load_audio);
bool aow_ui_video_step(aow_ui_video_t *video, double dt_seconds, aow_framebuffer_t *dst);
/* A NULL *out_pcm denotes *out_frames silent frames; otherwise free() it. */
bool aow_ui_video_read_audio(aow_ui_video_t *video, int16_t **out_pcm,
                             size_t *out_frames, int *out_rate, int *out_channels);
void aow_ui_video_drop_audio(aow_ui_video_t *video);
bool aow_ui_video_take_audio_resync(aow_ui_video_t *video);
double aow_ui_video_audio_ahead_sec(const aow_ui_video_t *video);
void aow_ui_video_close(aow_ui_video_t *video);
bool aow_ui_video_available(void);
bool aow_ui_video_failed(const aow_ui_video_t *video);
#endif
