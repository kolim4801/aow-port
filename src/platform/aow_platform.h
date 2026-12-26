/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOW_PLATFORM_H
#define AOW_PLATFORM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct SDL_Window;
struct SDL_Renderer;

typedef struct {
    bool headless;
    const char *window_title;
    unsigned width, height;
    bool fullscreen, vsync;
} aow_platform_config_t;

typedef struct {
    bool initialized, headless;
    uint32_t sdl_subsystems;
    struct SDL_Window *window;
    struct SDL_Renderer *renderer;
} aow_platform_t;

bool aow_platform_init(aow_platform_t *plat, const aow_platform_config_t *cfg);
void aow_platform_shutdown(aow_platform_t *plat);
bool aow_platform_is_headless(const aow_platform_t *plat);

typedef struct {
    uint32_t tick_hz;
    uint64_t step_ns, accumulator_ns, max_frame_ns, tick_count, last_time_ns;
    bool has_last_time;
} aow_tick_clock_t;

bool aow_tick_clock_init(aow_tick_clock_t *clk, uint32_t tick_hz, uint64_t now_ns);
bool aow_tick_clock_set_hz(aow_tick_clock_t *clk, uint32_t tick_hz);
void aow_tick_clock_advance(aow_tick_clock_t *clk, uint64_t now_ns);
void aow_tick_clock_add_delta_ns(aow_tick_clock_t *clk, uint64_t delta_ns);
bool aow_tick_clock_consume(aow_tick_clock_t *clk);
double aow_tick_clock_alpha(const aow_tick_clock_t *clk);

uint64_t aow_time_ns(void);
uint64_t aow_time_ms(void);
double aow_time_sec(void);
void aow_sleep_ms(uint32_t ms);

/* Caller owns each returned path and releases it with aow_free. */
char *aow_path_join(const char *base, const char *rel);
char *aow_user_data_dir(const char *override_dir);
char *aow_profile_dir(const char *user_dir, const char *profile_name);
char *aow_save_dir(const char *user_dir, const char *mod_hash16);
char *aow_options_path(const char *user_dir);
char *aow_mods_dir(const char *user_dir);
char *aow_screenshots_dir(const char *user_dir);

typedef struct {
    bool exists, is_dir, is_file;
    uint64_t size;
    int64_t mtime_sec;
} aow_file_info_t;

bool aow_file_stat(const char *path, aow_file_info_t *out);
bool aow_path_exists(const char *path);
bool aow_path_is_dir(const char *path);
bool aow_path_is_file(const char *path);
bool aow_mkdir_p(const char *path);

typedef struct {
    char *name;
    bool is_dir;
    uint64_t size;
} aow_dir_entry_t;

typedef struct {
    aow_dir_entry_t *items;
    size_t count;
} aow_dir_list_t;

bool aow_dir_list(const char *path, aow_dir_list_t *out);
void aow_dir_list_free(aow_dir_list_t *list);
/* Free the NUL-terminated buffer with aow_free. Size excludes the terminator.
 * A zero max_bytes selects the default 256 MiB limit. */
bool aow_file_read_all(const char *path, size_t max_bytes, uint8_t **out_data,
                       size_t *out_size);
bool aow_file_write_all(const char *path, const void *data, size_t size);
bool aow_file_remove(const char *path);
bool aow_rmdir_recursive(const char *path);

#endif
