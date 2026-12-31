/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOW_RENDER_H
#define AOW_RENDER_H

#include "core/aow_core.h"
#include "platform/aow_platform.h"
#include "vfs/aow_vfs.h"
#include "fmt/aow_fmt.h"
#include "rules/aow_rules.h"

struct SDL_Texture;

enum {
    AOW_HEX_TILE_W = 48, AOW_HEX_TILE_H = 32, AOW_HEX_ROW_STEP = 32,
    AOW_EARTH_FRAME_W = 86, AOW_EARTH_FRAME_H = 69,
    AOW_WATER_FRAME_W = 86, AOW_WATER_FRAME_H = 84
};
#define AOW_SPRITE_CACHE_DEFAULT_BYTES (32u * 1024u * 1024u)

typedef enum {
    AOW_RENDER_BACKEND_AUTO, AOW_RENDER_BACKEND_GLES2, AOW_RENDER_BACKEND_SOFTWARE
} aow_render_backend_t;
typedef enum {
    AOW_CRT_NONE, AOW_CRT_APERTURE, AOW_CRT_COMPOSITE, AOW_CRT_LCD_SUBPIXEL
} aow_crt_mode_t;
typedef enum {
    AOW_ASPECT_INTEGER_4_3, AOW_ASPECT_SMOOTH_4_3, AOW_ASPECT_WIDESCREEN_EXPAND
} aow_aspect_mode_t;
typedef enum { AOW_FILTER_NEAREST, AOW_FILTER_BILINEAR } aow_scale_filter_t;
typedef enum {
    AOW_SHADER_SPRITE_BATCH, AOW_SHADER_POST_PASSTHROUGH, AOW_SHADER_POST_CRT_APERTURE,
    AOW_SHADER_POST_CRT_COMPOSITE, AOW_SHADER_POST_LCD_SUBPIXEL
} aow_shader_kind_t;
typedef enum {
    AOW_LAYER_SURFACE = 0, AOW_LAYER_UNDERGROUND = 1, AOW_LAYER_DEEP_CAVES = 2,
    AOW_LAYER_COUNT = 3
} aow_hex_layer_t;
typedef enum {
    AOW_TERRAIN_GRASS, AOW_TERRAIN_PLAINS, AOW_TERRAIN_DESERT, AOW_TERRAIN_SNOW,
    AOW_TERRAIN_WATER, AOW_TERRAIN_WASTELAND, AOW_TERRAIN_UNDERGROUND, AOW_TERRAIN_LAVA
} aow_hex_terrain_t;
typedef enum {
    AOW_FEATURE_NONE, AOW_FEATURE_FOREST, AOW_FEATURE_MOUNTAIN, AOW_FEATURE_HILLS,
    AOW_FEATURE_CITY, AOW_FEATURE_RUINS, AOW_FEATURE_GATEWAY
} aow_hex_feature_t;
typedef enum { AOW_FOG_SHROUD = 0, AOW_FOG_EXPLORED = 1, AOW_FOG_VISIBLE = 2 } aow_hex_fog_t;

typedef struct { int32_t x, y, w, h; } aow_rect_t;
typedef struct { uint8_t r, g, b, a; } aow_color_t;
typedef struct {
    uint8_t *rgba;
    uint32_t width, height;
    size_t stride;
    bool owned;
} aow_surface_t;

typedef struct {
    uint32_t width, height;
    aow_render_backend_t backend;
    aow_aspect_mode_t aspect_mode;
    aow_crt_mode_t crt_mode;
    aow_scale_filter_t scale_filter;
    int ui_scale_percent; /* 100..150 */
    double initial_zoom; /* 0.5..4.0 */
    size_t sprite_cache_budget_bytes; /* zero selects AOW_SPRITE_CACHE_DEFAULT_BYTES */
    bool headless, vsync;
    const char *screenshot_dir, *window_title;
    aow_platform_t *platform; /* Optional, borrowed. */
} aow_render_config_t;

/* x,y locate the viewport's top left in world pixels. Hex coordinates denote centers. */
typedef struct {
    double x, y, prev_x, prev_y, target_x, target_y;
    double zoom, prev_zoom, target_zoom, min_zoom, max_zoom, smooth_speed;
    int32_t viewport_x, viewport_y, viewport_w, viewport_h;
    double world_min_x, world_min_y, world_max_x, world_max_y;
    double hex_w, hex_h, hex_row_step;
    bool has_bounds;
} aow_camera_t;
typedef struct { int32_t min_col, min_row, max_col, max_row; } aow_hex_bounds_t;

void aow_camera_init(aow_camera_t *cam, int32_t width, int32_t height, double zoom);
void aow_camera_set_viewport(aow_camera_t *cam, aow_rect_t viewport);
void aow_camera_set_bounds(aow_camera_t *cam, double min_x, double min_y, double max_x, double max_y);
void aow_camera_clear_bounds(aow_camera_t *cam);
void aow_camera_set_hex_spacing(aow_camera_t *cam, double w, double h, double row_step);
void aow_camera_pan_to(aow_camera_t *cam, double x, double y, bool instant);
void aow_camera_pan(aow_camera_t *cam, double dx, double dy, bool instant);
void aow_camera_zoom_at(aow_camera_t *cam, double new_zoom, double screen_x, double screen_y, bool instant);
void aow_camera_step(aow_camera_t *cam, double dt_sec);
void aow_camera_interpolated(const aow_camera_t *cam, double alpha, double *x, double *y, double *zoom);
void aow_camera_hex_to_world(const aow_camera_t *cam, int32_t col, int32_t row, double *x, double *y);
void aow_camera_world_to_hex(const aow_camera_t *cam, double x, double y, int32_t *col, int32_t *row);
void aow_camera_world_to_screen(const aow_camera_t *cam, double x, double y, double *sx, double *sy);
void aow_camera_screen_to_world(const aow_camera_t *cam, double sx, double sy, double *x, double *y);
void aow_camera_hex_to_screen(const aow_camera_t *cam, int32_t col, int32_t row, double *sx, double *sy);
void aow_camera_screen_to_hex(const aow_camera_t *cam, double sx, double sy, int32_t *col, int32_t *row);
/* Inclusive. An empty rectangle has max_col or max_row below its minimum. */
aow_hex_bounds_t aow_camera_visible_hex_rect(const aow_camera_t *cam, uint32_t map_w, uint32_t map_h);
aow_rect_t aow_camera_compute_aspect_viewport(int32_t win_w, int32_t win_h, aow_aspect_mode_t mode,
                                             int32_t logical_w, int32_t logical_h);
int aow_ui_scale_clamp(int percent);
int32_t aow_ui_scale_px(int32_t pixels, int percent);

typedef struct {
    char *key;
    aow_surface_t surface;
    uint32_t gl_tex;
    size_t bytes;
    uint64_t last_used_tick;
    int32_t origin_x, origin_y;
} aow_sprite_t;
typedef struct aow_sprite_entry {
    aow_sprite_t sprite;
    struct aow_sprite_entry *prev, *next;
} aow_sprite_entry_t;
typedef void (*aow_texture_delete_fn)(void *userdata, uint32_t texture);
typedef struct {
    aow_hashmap_t index;
    aow_sprite_entry_t *head, *tail;
    size_t budget_bytes, bytes_used, entry_count;
    uint64_t tick, hits, misses, evictions;
    aow_texture_delete_fn delete_texture;
    void *delete_userdata;
} aow_sprite_cache_t;

enum {
    AOW_CELL_FLAG_ROAD = 1u << 0,
    AOW_CELL_FLAG_BRIDGE = 1u << 1,
    AOW_CELL_FLAG_RIVER = 1u << 2,
    AOW_CELL_FLAG_GATEWAY_UP = 1u << 3,
    AOW_CELL_FLAG_GATEWAY_DOWN = 1u << 4,
    AOW_CELL_FLAG_EVENT_SIGN = 1u << 7
};
enum {
    AOW_CELL_FX_AMSHELL = 1u << 0,
    AOW_CELL_FX_FIREWALL = 1u << 1,
    AOW_CELL_FX_SMOKE = 1u << 2,
    AOW_CELL_FX_THORNS = 1u << 3
};
typedef struct {
    aow_hex_terrain_t terrain;
    aow_hex_feature_t feature;
    aow_hex_fog_t fog;
    uint32_t variant, owner, flags;
    uint8_t elevation;
    const char *terrain_sprite_key, *road_sprite_key, *overlay_sprite_key, *structure_sprite_key;
    const char *road_arm_keys[6];
    uint8_t terraform_overlay; /* 0=none, 1=ice, 2=barren, 3=fertile, 4=holy, 5=unholy, 6=poison */
    bool enchanted;
    const aow_image_sequence_t *overlay_anim_seq;
    const aow_image_sequence_t *structure_anim_seq;
    uint32_t cell_fx_flags;
} aow_hex_render_cell_t;
typedef struct {
    int32_t col, row;
    double offset_x, offset_y;
    aow_hex_layer_t layer;
    uint32_t owner, flags;
    const char *sprite_key;
    bool selected, is_leader, flip_x;
    uint8_t race_id;
    uint8_t hp_pips, hp_max, mp_pips, mp_max, stack_count; /* Pips 0..8, stack 1..8. */
    const char *shadow_sprite_key;
    const char *overlay_sprite_key;
    int32_t overlay_ox, overlay_oy; /* Relative to the base sprite. */
} aow_hex_render_unit_t;
typedef struct { int32_t col, row; aow_hex_layer_t layer; uint8_t turn_index; bool is_attack; } aow_hex_path_step_t;
enum { AOW_MINIMAP_HIDE_CITIES = 1u, AOW_MINIMAP_HIDE_UNITS = 2u, AOW_MINIMAP_HIDE_TERRAIN = 4u };
typedef struct {
    uint32_t width, height;
    aow_hex_layer_t active_layer;
    aow_hex_render_cell_t *layers[AOW_LAYER_COUNT]; /* Row-major, borrowed. */
    const aow_hex_render_unit_t *units;
    size_t unit_count;
    const aow_hex_path_step_t *path;
    size_t path_count;
    int32_t selected_col, selected_row;
    int32_t hover_col, hover_row; bool has_hover;
    uint32_t water_anim_frame, flags;
    uint8_t minimap_filters;
    bool has_selection, show_grid, show_fog, parchment_shroud;
    uint32_t anim_tick; /* 60 Hz frame tick; if 0 falls back to water_anim_frame * 8u */
} aow_hex_render_map_t;

typedef struct { const char *label; uint32_t action; bool enabled; } aow_radial_item_t;
typedef struct {
    const aow_radial_item_t *items;
    size_t item_count;
    int32_t center_x, center_y, radius, selected_index;
    bool visible;
} aow_radial_overlay_t;
typedef struct { const char *key, *description; } aow_cheat_binding_t;
typedef struct {
    const char *title;
    const aow_cheat_binding_t *bindings;
    size_t binding_count;
    bool visible;
} aow_cheat_sheet_t;

typedef struct {
    aow_render_backend_t active_backend;
    uint64_t frame_count;
    double last_frame_ms, avg_fps;
    uint32_t draw_calls, quads_submitted;
    size_t rss_bytes, sprite_cache_bytes, sprite_cache_entries;
} aow_render_telemetry_t;

typedef struct aow_gles2 aow_gles2_t;
typedef struct {
    aow_render_config_t config;
    aow_platform_t local_platform, *platform;
    bool owns_platform, sw_dirty;
    struct SDL_Window *window;
    struct SDL_Renderer *sdl_renderer;
    struct SDL_Texture *texture;
    aow_gles2_t *gles2;
    aow_surface_t framebuffer;
    aow_rect_t viewport;
    aow_camera_t camera;
    aow_sprite_cache_t cache;
    aow_render_telemetry_t telemetry;
    uint64_t start_ns, frame_start_ns;
} aow_renderer_t;
typedef struct {
    aow_renderer_t *renderer;
    aow_vfs_t *vfs;
    aow_ilb_t terrain[AOW_TERRAIN_LAVA + 1], features[7];
    aow_ilb_t earth, water, city, flags, font, shields, hextrans;
    aow_ilb_t water_anim, unit_shadow;
    aow_ilb_t amshell, firesm, smoke;
    aow_ilb_t gnd_holy, gnd_unholy, gnd_poison;
    aow_ilb_t targhex, icon_move;
    aow_ilb_t scan_obj;
    aow_ilb_t cities[4];
    struct aow_hex_extra_lib { char *path; aow_ilb_t lib; } *extra_libs;
    size_t extra_lib_count, extra_lib_cap;
    size_t *unit_head, *unit_next;
    size_t unit_head_cap, unit_next_cap;
    bool has_terrain[AOW_TERRAIN_LAVA + 1], has_features[7];
    bool has_earth, has_water, has_city, has_flags, has_font, has_shields, has_cities[4];
    bool has_hextrans;
    bool has_water_anim, has_unit_shadow;
    bool has_amshell, has_firesm, has_smoke;
    bool has_gnd_holy, has_gnd_unholy, has_gnd_poison;
    bool has_targhex, has_icon_move;
    bool has_scan_obj;
    aow_surface_t minimap_cache;
    uint64_t minimap_hash;
    uint32_t minimap_w, minimap_h;
    bool has_minimap_cache;
    char terraform_keys[7][320], enchant_keys[8][320];
} aow_hex_renderer_t;

bool aow_crt_mode_parse(const char *text, aow_crt_mode_t *out);
const char *aow_crt_mode_name(aow_crt_mode_t mode);
bool aow_aspect_mode_parse(const char *text, aow_aspect_mode_t *out);
const char *aow_aspect_mode_name(aow_aspect_mode_t mode);
bool aow_render_backend_parse(const char *text, aow_render_backend_t *out);
const char *aow_render_backend_name(aow_render_backend_t backend);

const char *aow_shader_vertex_src(aow_shader_kind_t kind);
const char *aow_shader_fragment_src(aow_shader_kind_t kind);
aow_shader_kind_t aow_shader_crt_mode_to_kind(aow_crt_mode_t mode);

void aow_sprite_cache_init(aow_sprite_cache_t *cache, size_t budget_bytes);
void aow_sprite_cache_set_texture_delete(aow_sprite_cache_t *cache, aow_texture_delete_fn fn, void *userdata);
void aow_sprite_cache_destroy(aow_sprite_cache_t *cache);
void aow_sprite_cache_clear(aow_sprite_cache_t *cache);
aow_sprite_t *aow_sprite_cache_get(aow_sprite_cache_t *cache, const char *key);
/* On success the cache takes ownership of the surface. */
aow_sprite_t *aow_sprite_cache_put(aow_sprite_cache_t *cache, const char *key, aow_surface_t *surface,
                                   int32_t origin_x, int32_t origin_y);
bool aow_sprite_cache_remove(aow_sprite_cache_t *cache, const char *key);
aow_sprite_t *aow_sprite_cache_load_ilb_slot(aow_sprite_cache_t *cache, const aow_ilb_t *lib,
                                             const char *prefix, uint32_t slot_index);

bool aow_soft_create(aow_surface_t *surface, uint32_t width, uint32_t height);
void aow_soft_destroy(aow_surface_t *surface);
void aow_soft_clear(aow_surface_t *surface, aow_color_t color);
void aow_soft_fill_rect(aow_surface_t *surface, aow_rect_t rect, aow_color_t color);
void aow_soft_stroke_rect(aow_surface_t *surface, aow_rect_t rect, aow_color_t color);
void aow_soft_draw_hex(aow_surface_t *surface, double cx, double cy, double w, double h,
                       aow_color_t stroke, aow_color_t fill);
void aow_soft_line(aow_surface_t *surface, int32_t x0, int32_t y0, int32_t x1, int32_t y1, aow_color_t color);
void aow_soft_blit(aow_surface_t *dst, const aow_surface_t *src, aow_rect_t src_rect,
                   aow_rect_t dst_rect, aow_color_t tint, aow_scale_filter_t filter);
void aow_soft_blit_clipped(aow_surface_t *dst, const aow_surface_t *src, aow_rect_t src_rect,
                           aow_rect_t dst_rect, aow_rect_t clip, aow_color_t tint, aow_scale_filter_t filter);
void aow_soft_draw_text_ilb(aow_surface_t *dst, const aow_ilb_t *font, const char *text,
                            int32_t x, int32_t y, int ui_scale_percent, aow_color_t tint);
void aow_soft_draw_text_builtin(aow_surface_t *dst, const char *text, int32_t x, int32_t y,
                                int ui_scale_percent, aow_color_t color);
void aow_soft_apply_postfx(aow_surface_t *dst, aow_crt_mode_t mode);

aow_gles2_t *aow_gles2_create(struct SDL_Window *window, const aow_render_config_t *config);
void aow_gles2_destroy(aow_gles2_t *gl);
uint32_t aow_gles2_upload_texture(aow_gles2_t *gl, const aow_surface_t *surface);
void aow_gles2_delete_texture(void *userdata, uint32_t texture);
void aow_gles2_begin(aow_gles2_t *gl, aow_rect_t viewport, aow_color_t clear);
void aow_gles2_draw_sprite(aow_gles2_t *gl, const aow_sprite_t *sprite, aow_rect_t dst, aow_color_t tint);
void aow_gles2_flush(aow_gles2_t *gl);
bool aow_gles2_present(aow_gles2_t *gl, aow_crt_mode_t mode);
bool aow_gles2_readback(aow_gles2_t *gl, aow_surface_t *out);

void aow_render_config_defaults(aow_render_config_t *config);
bool aow_renderer_init(aow_renderer_t *renderer, const aow_render_config_t *config);
void aow_renderer_shutdown(aow_renderer_t *renderer);
void aow_renderer_resize(aow_renderer_t *renderer, uint32_t width, uint32_t height);
void aow_renderer_set_crt_mode(aow_renderer_t *renderer, aow_crt_mode_t mode);
void aow_renderer_set_aspect_mode(aow_renderer_t *renderer, aow_aspect_mode_t mode);
void aow_renderer_set_ui_scale(aow_renderer_t *renderer, int percent);
uint64_t aow_renderer_framebuffer_hash(const aow_renderer_t *renderer);
bool aow_renderer_capture_f12(const aow_renderer_t *renderer, char *out_path, size_t out_cap);
bool aow_renderer_capture_internal(const aow_renderer_t *renderer, const char *path, uint64_t sim_frame);
size_t aow_render_current_rss_bytes(void);
void aow_renderer_begin_frame(aow_renderer_t *renderer, aow_color_t clear);
void aow_renderer_draw_sprite(aow_renderer_t *renderer, aow_sprite_t *sprite, aow_rect_t dst, aow_color_t tint);
void aow_renderer_fill_rect(aow_renderer_t *renderer, aow_rect_t rect, aow_color_t color);
void aow_renderer_draw_radial_menu(aow_renderer_t *renderer, const aow_radial_overlay_t *menu);
void aow_renderer_draw_cheat_sheet(aow_renderer_t *renderer, const aow_cheat_sheet_t *sheet);
bool aow_renderer_end_frame(aow_renderer_t *renderer);
bool aow_renderer_screenshot(aow_renderer_t *renderer, const char *path);
const aow_render_telemetry_t *aow_renderer_telemetry(const aow_renderer_t *renderer);

bool aow_hex_renderer_init(aow_hex_renderer_t *hex, aow_renderer_t *renderer, aow_vfs_t *vfs);
void aow_render_hex_neighbor(int32_t col, int32_t row, unsigned dir, int32_t *out_col, int32_t *out_row);
void aow_hex_renderer_destroy(aow_hex_renderer_t *hex);
typedef enum {
    AOW_UNIT_ANIM_IDLE = 0,
    AOW_UNIT_ANIM_WALK = 1,
    AOW_UNIT_ANIM_ATTACK = 2,
    AOW_UNIT_ANIM_CAST = 3,
    AOW_UNIT_ANIM_DEATH = 4,
    AOW_UNIT_ANIM_HURT = 5
} aow_unit_anim_state_t;

typedef struct {
    const char *sprite_key;
    const char *overlay_key;
    const char *shadow_key;
    int32_t offset_x, offset_y;
    int32_t overlay_ox, overlay_oy; /* Relative to the base sprite. */
} aow_unit_anim_frame_t;

const char *aow_hex_renderer_ensure_sprite(aow_hex_renderer_t *hex, const char *ilb_path, uint32_t slot_index);
const char *aow_hex_renderer_eval_sequence(aow_hex_renderer_t *hex,
    const aow_image_sequence_t *seq, uint32_t anim_tick, bool clamp_end,
    int32_t *out_ox, int32_t *out_oy);
bool aow_hex_renderer_resolve_unit_frame(aow_hex_renderer_t *hex,
    const aow_ruleset_t *rules, const aow_gfx_def_t *gfx,
    const aow_unit_def_t *unit_def, int32_t facing,
    aow_unit_anim_state_t anim, uint32_t anim_tick, aow_unit_anim_frame_t *out);
const char *aow_hex_renderer_resolve_unit_anim(aow_hex_renderer_t *hex,
    const aow_ruleset_t *rules, const aow_gfx_def_t *gfx,
    const aow_unit_def_t *unit_def, int32_t facing,
    aow_unit_anim_state_t anim, uint32_t anim_tick);
const char *aow_hex_renderer_ensure_inline_sprite(aow_hex_renderer_t *hex,
    const char *cache_id, const uint8_t *ilb_bytes, size_t ilb_size, uint32_t slot_index);
bool aow_hex_renderer_draw(aow_hex_renderer_t *hex, const aow_hex_render_map_t *map,
                           const aow_camera_t *camera);
bool aow_hex_renderer_draw_minimap(aow_hex_renderer_t *hex, const aow_hex_render_map_t *map,
                                   const aow_camera_t *camera, aow_rect_t dst_rect);
void aow_hex_renderer_draw_hud(const aow_hex_renderer_t *hex, const char *title, const char *status,
                               aow_hex_layer_t layer, double zoom);

#endif
