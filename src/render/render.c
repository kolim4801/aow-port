/* SPDX-License-Identifier: GPL-3.0-or-later */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "render/aow_render.h"

#include <SDL.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <string.h>
#include <time.h>
#if defined(__linux__)
#include <unistd.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#elif defined(_WIN32)
#include <windows.h>
#include <psapi.h>
#endif

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static const char *const crt_names[] = {"none", "crt_aperture", "crt_composite", "lcd_subpixel"};
static const char *const aspect_names[] = {"integer_4_3", "smooth_4_3", "widescreen_expand"};
static const char *const backend_names[] = {"auto", "gles2", "software"};

static int lookup(const char *text, const char *const *names, size_t count)
{
    if (text)
        for (size_t i = 0; i < count; ++i)
            if (!SDL_strcasecmp(text, names[i])) return (int)i;
    return -1;
}

const char *aow_crt_mode_name(aow_crt_mode_t mode)
{
    return (unsigned)mode < COUNT(crt_names) ? crt_names[mode] : "unknown";
}

const char *aow_aspect_mode_name(aow_aspect_mode_t mode)
{
    return (unsigned)mode < COUNT(aspect_names) ? aspect_names[mode] : "unknown";
}

const char *aow_render_backend_name(aow_render_backend_t backend)
{
    return (unsigned)backend < COUNT(backend_names) ? backend_names[backend] : "unknown";
}

bool aow_crt_mode_parse(const char *text, aow_crt_mode_t *out)
{
    static const char *const aliases[] = {"none", "aperture", "composite", "lcd"};
    int i = lookup(text, crt_names, COUNT(crt_names));
    if (i < 0) i = lookup(text, aliases, COUNT(aliases));
    if (!out || i < 0) return false;
    *out = (aow_crt_mode_t)i;
    return true;
}

bool aow_aspect_mode_parse(const char *text, aow_aspect_mode_t *out)
{
    int i = lookup(text, aspect_names, COUNT(aspect_names));
    if (text && !SDL_strcasecmp(text, "4:3")) i = AOW_ASPECT_INTEGER_4_3;
    if (text && !SDL_strcasecmp(text, "widescreen")) i = AOW_ASPECT_WIDESCREEN_EXPAND;
    if (!out || i < 0) return false;
    *out = (aow_aspect_mode_t)i;
    return true;
}

bool aow_render_backend_parse(const char *text, aow_render_backend_t *out)
{
    int i = lookup(text, backend_names, COUNT(backend_names));
    if (text && !SDL_strcasecmp(text, "opengl")) i = AOW_RENDER_BACKEND_GLES2;
    if (!out || i < 0) return false;
    *out = (aow_render_backend_t)i;
    return true;
}

void aow_sprite_cache_init(aow_sprite_cache_t *c, size_t budget)
{
    if (!c) return;
    *c = (aow_sprite_cache_t){.budget_bytes = budget ? budget : AOW_SPRITE_CACHE_DEFAULT_BYTES};
    aow_hashmap_init(&c->index, NULL);
}

void aow_sprite_cache_set_texture_delete(aow_sprite_cache_t *c, aow_texture_delete_fn fn, void *data)
{
    if (!c) return;
    c->delete_texture = fn;
    c->delete_userdata = data;
}

static void detach(aow_sprite_cache_t *c, aow_sprite_entry_t *e)
{
    if (e->prev) e->prev->next = e->next;
    else c->head = e->next;
    if (e->next) e->next->prev = e->prev;
    else c->tail = e->prev;
}

static void prepend(aow_sprite_cache_t *c, aow_sprite_entry_t *e)
{
    e->sprite.last_used_tick = ++c->tick;
    e->prev = NULL;
    e->next = c->head;
    if (c->head) c->head->prev = e;
    else c->tail = e;
    c->head = e;
}

static void release_entry(aow_sprite_cache_t *c, aow_sprite_entry_t *e)
{
    detach(c, e);
    c->bytes_used -= e->sprite.bytes;
    --c->entry_count;
    if (e->sprite.gl_tex && c->delete_texture)
        c->delete_texture(c->delete_userdata, e->sprite.gl_tex);
    aow_soft_destroy(&e->sprite.surface);
    aow_free(e->sprite.key);
    aow_free(e);
}

bool aow_sprite_cache_remove(aow_sprite_cache_t *c, const char *key)
{
    aow_sprite_entry_t *e = c && key ? aow_hashmap_get(&c->index, key) : NULL;
    if (!e || !aow_hashmap_remove(&c->index, key)) return false;
    release_entry(c, e);
    return true;
}

void aow_sprite_cache_clear(aow_sprite_cache_t *c)
{
    if (!c) return;
    while (c->tail) release_entry(c, c->tail);
    aow_hashmap_destroy(&c->index);
    aow_hashmap_init(&c->index, NULL);
}

void aow_sprite_cache_destroy(aow_sprite_cache_t *c)
{
    if (!c) return;
    aow_sprite_cache_clear(c);
    *c = (aow_sprite_cache_t){0};
}

aow_sprite_t *aow_sprite_cache_get(aow_sprite_cache_t *c, const char *key)
{
    if (!c || !key) return NULL;
    aow_sprite_entry_t *e = aow_hashmap_get(&c->index, key);
    if (!e) {
        ++c->misses;
        return NULL;
    }
    ++c->hits;
    detach(c, e);
    prepend(c, e);
    return &e->sprite;
}

aow_sprite_t *aow_sprite_cache_put(aow_sprite_cache_t *c, const char *key, aow_surface_t *s,
                                   int32_t origin_x, int32_t origin_y)
{
    size_t row, bytes;
    if (!c || !key || !s || !s->rgba || !s->width || !s->height ||
        aow_mul_size_overflow(s->width, 4, &row) || s->stride < row ||
        aow_mul_size_overflow(s->height, s->stride, &bytes) || bytes > c->budget_bytes)
        return NULL;
    aow_sprite_entry_t *old = aow_hashmap_get(&c->index, key);
    if (old && old->sprite.surface.rgba == s->rgba) return NULL;
    aow_sprite_entry_t *e = aow_calloc(1, sizeof(*e));
    if (!e) return NULL;
    e->sprite.key = aow_strdup(key);
    /* Finish all fallible allocations before replacing or evicting anything. */
    if (!e->sprite.key || !aow_hashmap_set(&c->index, key, e)) {
        aow_free(e->sprite.key);
        aow_free(e);
        return NULL;
    }
    e->sprite.surface = *s;
    *s = (aow_surface_t){0};
    e->sprite.bytes = bytes;
    e->sprite.origin_x = origin_x;
    e->sprite.origin_y = origin_y;
    if (old) release_entry(c, old);
    while (c->bytes_used > c->budget_bytes - bytes) {
        aow_sprite_cache_remove(c, c->tail->sprite.key);
        ++c->evictions;
    }
    prepend(c, e);
    c->bytes_used += bytes;
    ++c->entry_count;
    return &e->sprite;
}

aow_sprite_t *aow_sprite_cache_load_ilb_slot(aow_sprite_cache_t *c, const aow_ilb_t *lib,
                                             const char *prefix, uint32_t slot)
{
    if (!c || !lib || !prefix) return NULL;
    char stack_key[128];
    int len = snprintf(stack_key, sizeof stack_key, "%s#%u", prefix, (unsigned)slot);
    if (len < 0) return NULL;
    char *key = stack_key;
    if ((size_t)len >= sizeof stack_key) {
        key = aow_malloc((size_t)len + 1);
        if (!key) return NULL;
        snprintf(key, (size_t)len + 1, "%s#%u", prefix, (unsigned)slot);
    }
    aow_sprite_t *sprite = aow_sprite_cache_get(c, key);
    aow_surface_t s = {0};
    if (!sprite && aow_ilb_decode_rgba(lib, slot, &s.rgba, &s.width, &s.height)) {
        s.stride = (size_t)s.width * 4;
        s.owned = true;
        sprite = aow_sprite_cache_put(c, key, &s, 0, 0);
        aow_free(s.rgba);
    }
    if (key != stack_key) aow_free(key);
    return sprite;
}

size_t aow_render_current_rss_bytes(void)
{
#if defined(__linux__)
    FILE *file = fopen("/proc/self/statm", "r");
    if (!file) return 0;
    size_t total, resident;
    int fields = fscanf(file, "%zu %zu", &total, &resident);
    fclose(file);
    long page = sysconf(_SC_PAGESIZE);
    if (fields == 2 && page > 0 && resident <= SIZE_MAX / (size_t)page)
        return resident * (size_t)page;
#elif defined(__APPLE__)
    mach_task_basic_info_data_t info;
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, (task_info_t)&info, &count) == KERN_SUCCESS)
        return (size_t)info.resident_size;
#elif defined(_WIN32)
    PROCESS_MEMORY_COUNTERS info;
    if (GetProcessMemoryInfo(GetCurrentProcess(), &info, sizeof(info))) return info.WorkingSetSize;
#endif
    return 0;
}

void aow_render_config_defaults(aow_render_config_t *cfg)
{
    if (!cfg) return;
    *cfg = (aow_render_config_t){
        .width = 1280, .height = 720, .backend = AOW_RENDER_BACKEND_AUTO,
        .aspect_mode = AOW_ASPECT_INTEGER_4_3, .crt_mode = AOW_CRT_NONE,
        .scale_filter = AOW_FILTER_NEAREST, .ui_scale_percent = 100, .initial_zoom = 1.0,
        .sprite_cache_budget_bytes = AOW_SPRITE_CACHE_DEFAULT_BYTES, .vsync = true,
        .screenshot_dir = "screenshots", .window_title = "aow-port"
    };
}

static void update_view(aow_renderer_t *r)
{
    r->viewport = aow_camera_compute_aspect_viewport(r->config.width, r->config.height,
                                                     r->config.aspect_mode, 640, 480);
    if (!r->viewport.w || !r->viewport.h)
        r->viewport = (aow_rect_t){0, 0, (int32_t)r->config.width, (int32_t)r->config.height};
    aow_camera_set_viewport(&r->camera, r->viewport);
}

static bool resize_buffers(aow_renderer_t *r, uint32_t w, uint32_t h)
{
    aow_surface_t next = {0};
    if (!w || !h || w > INT_MAX / 4 || h > INT_MAX || !aow_soft_create(&next, w, h)) return false;
    SDL_Texture *texture = NULL;
    if (r->sdl_renderer) {
        texture = SDL_CreateTexture(r->sdl_renderer, SDL_PIXELFORMAT_RGBA32,
                                    SDL_TEXTUREACCESS_STREAMING, (int)w, (int)h);
        if (!texture) {
            aow_soft_destroy(&next);
            return false;
        }
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_NONE);
    }
    if (r->texture) SDL_DestroyTexture(r->texture);
    aow_soft_destroy(&r->framebuffer);
    r->framebuffer = next;
    r->texture = texture;
    r->config.width = w;
    r->config.height = h;
    update_view(r);
    return true;
}

static bool open_platform(aow_renderer_t *r)
{
    const aow_render_config_t *cfg = &r->config;
    bool want_gl = !cfg->headless && cfg->backend != AOW_RENDER_BACKEND_SOFTWARE;
    r->owns_platform = !cfg->platform;
    r->platform = cfg->platform ? cfg->platform : &r->local_platform;
    aow_platform_t *p = r->platform;
    if (!r->owns_platform) {
        if (cfg->headless || p->headless) return true;
        r->window = p->window;
        r->sdl_renderer = p->renderer;
        if (want_gl && r->window && !r->sdl_renderer &&
            (SDL_GetWindowFlags(r->window) & SDL_WINDOW_OPENGL))
            r->gles2 = aow_gles2_create(r->window, cfg);
        if (r->window && !r->gles2 && !r->sdl_renderer) {
            r->sdl_renderer = SDL_CreateRenderer(r->window, -1, SDL_RENDERER_SOFTWARE);
            if (!r->sdl_renderer) return false;
        }
        return true;
    }
    SDL_SetMainReady();
    if (want_gl && SDL_InitSubSystem(SDL_INIT_VIDEO) == 0) {
        SDL_Window *window = SDL_CreateWindow(cfg->window_title, SDL_WINDOWPOS_CENTERED,
            SDL_WINDOWPOS_CENTERED, (int)cfg->width, (int)cfg->height, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE);
        if (window) {
            r->gles2 = aow_gles2_create(window, cfg);
            if (r->gles2) {
                *p = (aow_platform_t){.initialized = true, .sdl_subsystems = SDL_INIT_VIDEO, .window = window};
                r->window = window;
                return true;
            }
            SDL_DestroyWindow(window);
        }
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }
    aow_platform_config_t pc = {.headless = cfg->headless, .window_title = cfg->window_title,
                                .width = cfg->width, .height = cfg->height, .vsync = cfg->vsync};
    if (!aow_platform_init(p, &pc)) return false;
    r->window = p->window;
    r->sdl_renderer = p->renderer;
    return true;
}

bool aow_renderer_init(aow_renderer_t *r, const aow_render_config_t *config)
{
    if (!r) return false;
    aow_render_config_t cfg;
    aow_render_config_defaults(&cfg);
    if (config) cfg = *config;
    *r = (aow_renderer_t){0};
    if (!cfg.width || !cfg.height || cfg.width > INT_MAX / 4 || cfg.height > INT_MAX) return false;
    if (!cfg.window_title) cfg.window_title = "aow-port";
    if (!cfg.screenshot_dir || !*cfg.screenshot_dir) cfg.screenshot_dir = "screenshots";
    cfg.ui_scale_percent = aow_ui_scale_clamp(cfg.ui_scale_percent);
    aow_camera_init(&r->camera, cfg.width, cfg.height, cfg.initial_zoom);
    cfg.initial_zoom = r->camera.zoom;
    aow_sprite_cache_init(&r->cache, cfg.sprite_cache_budget_bytes);
    cfg.sprite_cache_budget_bytes = r->cache.budget_bytes;
    r->config = cfg;
    if (!open_platform(r) || !resize_buffers(r, cfg.width, cfg.height)) {
        aow_renderer_shutdown(r);
        return false;
    }
    r->config.headless = !r->window;
    r->telemetry.active_backend = r->gles2 ? AOW_RENDER_BACKEND_GLES2 : AOW_RENDER_BACKEND_SOFTWARE;
    if (r->gles2) aow_sprite_cache_set_texture_delete(&r->cache, aow_gles2_delete_texture, r->gles2);
    r->start_ns = r->frame_start_ns = aow_time_ns();
    return true;
}

void aow_renderer_shutdown(aow_renderer_t *r)
{
    if (!r) return;
    aow_sprite_cache_destroy(&r->cache);
    aow_gles2_destroy(r->gles2);
    if (r->texture) SDL_DestroyTexture(r->texture);
    aow_soft_destroy(&r->framebuffer);
    if (r->owns_platform) aow_platform_shutdown(&r->local_platform);
    else if (r->sdl_renderer && r->platform && r->sdl_renderer != r->platform->renderer)
        SDL_DestroyRenderer(r->sdl_renderer);
    *r = (aow_renderer_t){0};
}

void aow_renderer_resize(aow_renderer_t *r, uint32_t width, uint32_t height)
{
    if (r && (width != r->config.width || height != r->config.height))
        resize_buffers(r, width, height);
}

void aow_renderer_set_crt_mode(aow_renderer_t *r, aow_crt_mode_t mode)
{
    if (r && (unsigned)mode < COUNT(crt_names)) r->config.crt_mode = mode;
}

void aow_renderer_set_aspect_mode(aow_renderer_t *r, aow_aspect_mode_t mode)
{
    if (!r || (unsigned)mode >= COUNT(aspect_names)) return;
    r->config.aspect_mode = mode;
    update_view(r);
}

void aow_renderer_set_ui_scale(aow_renderer_t *r, int percent)
{
    if (r) r->config.ui_scale_percent = aow_ui_scale_clamp(percent);
}

bool aow_gles2_draw_overlay(aow_gles2_t *g, const aow_surface_t *surface, aow_rect_t viewport);

static aow_surface_t view_surface(const aow_renderer_t *r)
{
    aow_rect_t v = r->viewport;
    aow_surface_t s = r->framebuffer;
    s.rgba += (size_t)v.y * s.stride + (size_t)v.x * 4;
    s.width = v.w;
    s.height = v.h;
    s.owned = false;
    return s;
}

void aow_renderer_begin_frame(aow_renderer_t *r, aow_color_t clear)
{
    if (!r || !r->framebuffer.rgba) return;
    r->frame_start_ns = aow_time_ns();
    r->telemetry.draw_calls = r->telemetry.quads_submitted = 0;
    if (r->gles2) {
        aow_soft_clear(&r->framebuffer, (aow_color_t){0, 0, 0, 0});
        r->sw_dirty = false;
        aow_gles2_begin(r->gles2, r->viewport, clear);
    } else {
        aow_soft_clear(&r->framebuffer, (aow_color_t){0, 0, 0, 255});
        aow_surface_t view = view_surface(r);
        aow_soft_clear(&view, clear);
    }
}

void aow_renderer_draw_sprite(aow_renderer_t *r, aow_sprite_t *sprite, aow_rect_t dst, aow_color_t tint)
{
    if (!r || !sprite || !tint.a || dst.w <= 0 || dst.h <= 0) return;
    if (r->gles2) {
        if (!sprite->gl_tex) sprite->gl_tex = aow_gles2_upload_texture(r->gles2, &sprite->surface);
        if (!sprite->gl_tex || (int64_t)dst.x + dst.w <= r->viewport.x ||
            (int64_t)dst.y + dst.h <= r->viewport.y) return;
        dst.x -= r->viewport.x;
        dst.y -= r->viewport.y;
        aow_gles2_draw_sprite(r->gles2, sprite, dst, tint);
    } else {
        aow_rect_t src = {0, 0, (int32_t)sprite->surface.width, (int32_t)sprite->surface.height};
        aow_soft_blit_clipped(&r->framebuffer, &sprite->surface, src, dst, r->viewport,
                              tint, r->config.scale_filter);
    }
    ++r->telemetry.draw_calls;
    ++r->telemetry.quads_submitted;
}

void aow_renderer_fill_rect(aow_renderer_t *r, aow_rect_t rect, aow_color_t color)
{
    if (!r || !color.a || rect.w <= 0 || rect.h <= 0) return;
    if (r->gles2) {
        uint8_t white[] = {255, 255, 255, 255};
        aow_sprite_t solid = {.surface = {white, 1, 1, 4, false}};
        aow_renderer_draw_sprite(r, &solid, rect, color);
        aow_gles2_delete_texture(r->gles2, solid.gl_tex);
    } else {
        aow_rect_t v = r->viewport;
        if ((int64_t)rect.x + rect.w <= v.x || (int64_t)rect.y + rect.h <= v.y) return;
        rect.x -= v.x;
        rect.y -= v.y;
        aow_surface_t view = view_surface(r);
        aow_soft_fill_rect(&view, rect, color);
        ++r->telemetry.draw_calls;
        ++r->telemetry.quads_submitted;
    }
}

bool aow_renderer_end_frame(aow_renderer_t *r)
{
    if (!r || !r->framebuffer.rgba) return false;
    if (r->gles2) {
        if (r->sw_dirty && !aow_gles2_draw_overlay(r->gles2, &r->framebuffer, r->viewport)) return false;
        if (!aow_gles2_present(r->gles2, r->config.crt_mode)) return false;
    } else {
        aow_surface_t view = view_surface(r);
        aow_soft_apply_postfx(&view, r->config.crt_mode);
        if (r->sdl_renderer) {
            if (SDL_UpdateTexture(r->texture, NULL, r->framebuffer.rgba, (int)r->framebuffer.stride) ||
                SDL_RenderCopy(r->sdl_renderer, r->texture, NULL, NULL)) return false;
            SDL_RenderPresent(r->sdl_renderer);
        }
    }
    uint64_t now = aow_time_ns();
    aow_render_telemetry_t *t = &r->telemetry;
    ++t->frame_count;
    t->last_frame_ms = (now - r->frame_start_ns) / 1e6;
    t->avg_fps = now > r->start_ns ? t->frame_count * 1e9 / (now - r->start_ns) : 0;
    t->rss_bytes = aow_render_current_rss_bytes();
    t->sprite_cache_bytes = r->cache.bytes_used;
    t->sprite_cache_entries = r->cache.entry_count;
    return true;
}

const aow_render_telemetry_t *aow_renderer_telemetry(const aow_renderer_t *r)
{
    return r ? &r->telemetry : NULL;
}

static bool frame_image(const aow_renderer_t *r, aow_surface_t *image)
{
    if (!r || !r->framebuffer.rgba) return false;
    if (r->gles2) return aow_gles2_readback(r->gles2, image);
    *image = r->framebuffer;
    image->owned = false;
    return true;
}

uint64_t aow_renderer_framebuffer_hash(const aow_renderer_t *r)
{
    aow_surface_t image = {0};
    if (!frame_image(r, &image)) return 0;
    uint64_t hash = aow_fnv1a64_init();
    for (uint32_t y = 0; y < image.height; ++y)
        hash = aow_fnv1a64_update(hash, image.rgba + y * image.stride, (size_t)image.width * 4);
    if (image.owned) aow_soft_destroy(&image);
    return hash;
}

bool aow_renderer_capture_internal(const aow_renderer_t *r, const char *path, uint64_t sim_frame)
{
    aow_surface_t image = {0};
    if (!path || !frame_image(r, &image)) return false;
    char frame[32];
    snprintf(frame, sizeof frame, "%" PRIu64, sim_frame);
    const aow_png_text_t text[] = {{"Software", "aow-port"}, {"Frame", frame},
                                   {"CRT", aow_crt_mode_name(r->config.crt_mode)}};
    bool ok = aow_png_write_rgba(path, image.rgba, image.width, image.height, image.stride,
                                 text, COUNT(text));
    if (image.owned) aow_soft_destroy(&image);
    return ok;
}

bool aow_renderer_screenshot(aow_renderer_t *r, const char *path)
{
    return r && aow_renderer_capture_internal(r, path, r->telemetry.frame_count);
}

bool aow_renderer_capture_f12(const aow_renderer_t *r, char *out_path, size_t out_cap)
{
    if (!r || !out_path || !out_cap || !r->config.screenshot_dir) return false;
    time_t now = time(NULL);
    struct tm *stamp = localtime(&now);
    char name[32];
    if (!stamp || !strftime(name, sizeof name, "%Y-%m-%d_%H-%M-%S.png", stamp)) return false;
    int n = snprintf(out_path, out_cap, "%s/%s", r->config.screenshot_dir, name);
    return n > 0 && (size_t)n < out_cap && aow_mkdir_p(r->config.screenshot_dir) &&
           aow_renderer_capture_internal(r, out_path, r->telemetry.frame_count);
}

void aow_renderer_draw_radial_menu(aow_renderer_t *r, const aow_radial_overlay_t *menu)
{
    if (!r || !menu || !menu->visible || !menu->items) return;
    r->sw_dirty = true;
    int scale = r->config.ui_scale_percent, cell = aow_ui_scale_px(8, scale);
    for (size_t i = 0; i < menu->item_count; ++i) {
        const aow_radial_item_t *item = &menu->items[i];
        if (!item->label) continue;
        double angle = 6.283185307179586 * i / menu->item_count;
        int w = ((int)strlen(item->label) + 2) * cell;
        int x = menu->center_x + (int)lround(menu->radius * sin(angle)) - w / 2;
        int y = menu->center_y - (int)lround(menu->radius * cos(angle)) - cell;
        aow_rect_t box = {x, y, w, 2 * cell};
        aow_color_t ink = item->enabled ? (aow_color_t){255,235,180,255} : (aow_color_t){150,150,150,255};
        aow_soft_fill_rect(&r->framebuffer, box, (aow_color_t){28,32,42,235});
        if ((int)i == menu->selected_index) aow_soft_stroke_rect(&r->framebuffer, box, ink);
        aow_soft_draw_text_builtin(&r->framebuffer, item->label, x + cell, y + cell / 2, scale, ink);
    }
}

void aow_renderer_draw_cheat_sheet(aow_renderer_t *r, const aow_cheat_sheet_t *sheet)
{
    if (!r || !sheet || !sheet->visible || !sheet->bindings) return;
    r->sw_dirty = true;
    int scale = r->config.ui_scale_percent, cell = aow_ui_scale_px(8, scale);
    int x = r->viewport.x + r->viewport.w - 24 * cell, y = r->viewport.y + cell;
    aow_rect_t box = {x, y, 23 * cell, (int)(sheet->binding_count + 1) * 2 * cell + cell};
    aow_soft_fill_rect(&r->framebuffer, box, (aow_color_t){22,26,38,235});
    aow_color_t gold = {255,217,126,255}, paper = {245,240,220,255};
    aow_soft_draw_text_builtin(&r->framebuffer, sheet->title, x + cell, y + cell, scale, gold);
    for (size_t i = 0; i < sheet->binding_count; ++i) {
        y += 2 * cell;
        aow_soft_draw_text_builtin(&r->framebuffer, sheet->bindings[i].key, x + cell, y + cell, scale, gold);
        aow_soft_draw_text_builtin(&r->framebuffer, sheet->bindings[i].description, x + 6 * cell, y + cell, scale, paper);
    }
}
