/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _POSIX_C_SOURCE 200809L
#include "render/aow_render.h"

#include <dirent.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return false; } } while (0)
#define CHECK_CLEAN(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); goto cleanup; } } while (0)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static char temp_dir[] = "/srv/storage/tmp/aow-l2-XXXXXX";
static const aow_color_t white = {255, 255, 255, 255};
static const aow_color_t black = {0, 0, 0, 255};

static void cleanup(void)
{
    DIR *dir = opendir(temp_dir);
    if (dir) {
        struct dirent *entry;
        while ((entry = readdir(dir)) != NULL) {
            char path[1024];
            if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
            if (snprintf(path, sizeof(path), "%s/%s", temp_dir, entry->d_name) > 0) (void)remove(path);
        }
        closedir(dir);
    }
    (void)rmdir(temp_dir);
}

static uint64_t surface_hash(const aow_surface_t *s)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    for (uint32_t y = 0; y < s->height; ++y)
        for (size_t x = 0; x < (size_t)s->width * 4; ++x) {
            hash ^= s->rgba[(size_t)y * s->stride + x];
            hash *= UINT64_C(1099511628211);
        }
    return hash;
}

static bool png_valid(const char *path, size_t minimum)
{
    static const unsigned char signature[] = {137, 'P', 'N', 'G', 13, 10, 26, 10};
    FILE *f = fopen(path, "rb");
    unsigned char head[8], chunk[8];
    size_t total = 8;
    bool metadata = false, ended = false;
    if (!f) return false;
    if (fread(head, 1, 8, f) != 8 || memcmp(head, signature, 8)) { fclose(f); return false; }
    while (fread(chunk, 1, 8, f) == 8) {
        uint32_t len = ((uint32_t)chunk[0] << 24) | ((uint32_t)chunk[1] << 16) |
                       ((uint32_t)chunk[2] << 8) | chunk[3];
        unsigned char *data = malloc((size_t)len + 1);
        if (!data || fread(data, 1, len, f) != len) { free(data); break; }
        data[len] = 0;
        if (!memcmp(chunk + 4, "tEXt", 4)) {
            for (uint32_t i = 0; i + 8 <= len; ++i)
                if (!memcmp(data + i, "aow-port", 8)) metadata = true;
        }
        free(data);
        if (fread(head, 1, 4, f) != 4) break;
        total += (size_t)len + 12;
        if (!memcmp(chunk + 4, "IEND", 4)) { ended = true; break; }
    }
    fclose(f);
    return ended && metadata && total > minimum;
}

static bool test_camera_pan_zoom_culling(void)
{
    aow_camera_t cam;
    double x, y, sx, sy, x0, y0, z, ix, iy, iz;
    int32_t col2, row2;
    const double zooms[] = {0.5, 2.5, 4.0};
    static const int offsets[2][6][2] = {
        {{0,-1},{1,-1},{1,0},{0,1},{-1,0},{-1,-1}},
        {{0,-1},{1,0},{1,1},{0,1},{-1,1},{-1,0}}
    };
    for (int32_t col = 4; col <= 5; ++col) for (unsigned d = 0; d < 6; ++d) {
        int32_t nx, ny, back_x, back_y;
        aow_render_hex_neighbor(col, 4, d, &nx, &ny);
        CHECK(nx == col + offsets[col & 1][d][0] && ny == 4 + offsets[col & 1][d][1]);
        aow_render_hex_neighbor(nx, ny, (d + 3) % 6, &back_x, &back_y);
        CHECK(back_x == col && back_y == 4);
    }
    aow_camera_init(&cam, 640, 480, 0.1);
    CHECK(cam.zoom == 0.5);
    aow_camera_zoom_at(&cam, 9.0, 100, 150, true); CHECK(cam.zoom == 4.0);
    for (size_t i = 0; i < COUNT(zooms); ++i) {
        aow_camera_screen_to_world(&cam, 213, 147, &x0, &y0);
        aow_camera_zoom_at(&cam, zooms[i], 213, 147, true);
        aow_camera_screen_to_world(&cam, 213, 147, &x, &y);
        CHECK(fabs(x - x0) < 1e-6 && fabs(y - y0) < 1e-6);
    }
    aow_camera_init(&cam, 640, 480, 1);
    aow_camera_pan_to(&cam, 100, 80, false); aow_camera_step(&cam, 0.1);
    CHECK(cam.x > 0 && cam.x < 100 && cam.y > 0 && cam.y < 80);
    aow_camera_interpolated(&cam, 0, &x, &y, &z); CHECK(x == 0 && y == 0 && z == 1);
    aow_camera_interpolated(&cam, 0.5, &ix, &iy, &iz);
    aow_camera_interpolated(&cam, 1, &x, &y, &z);
    CHECK(fabs(ix * 2 - x) < 1e-6 && fabs(iy * 2 - y) < 1e-6 && iz == z);
    aow_camera_world_to_hex(&cam, 23.0, 0.0, &col2, &row2); CHECK(col2 == 0 && row2 == 0);
    aow_camera_world_to_hex(&cam, 25.0, 16.0, &col2, &row2); CHECK(col2 == 1 && row2 == 0);
    for (int32_t row = 2; row <= 3; ++row) {
        aow_camera_hex_to_world(&cam, 5, row, &x, &y);
        aow_camera_world_to_hex(&cam, x, y, &col2, &row2); CHECK(col2 == 5 && row2 == row);
        aow_camera_world_to_screen(&cam, x, y, &sx, &sy);
        aow_camera_screen_to_world(&cam, sx, sy, &x0, &y0);
        CHECK(fabs(x - x0) < 1e-6 && fabs(y - y0) < 1e-6);
        aow_camera_screen_to_hex(&cam, sx, sy, &col2, &row2); CHECK(col2 == 5 && row2 == row);
    }
    aow_camera_init(&cam, 640, 480, 0.5); aow_camera_pan_to(&cam, 500, 400, true);
    aow_hex_bounds_t wide = aow_camera_visible_hex_rect(&cam, 100, 100);
    aow_camera_zoom_at(&cam, 4, 0, 0, true);
    aow_hex_bounds_t narrow = aow_camera_visible_hex_rect(&cam, 100, 100);
    CHECK(narrow.max_col - narrow.min_col < wide.max_col - wide.min_col);
    CHECK(narrow.max_row - narrow.min_row < wide.max_row - wide.min_row);
    aow_camera_pan_to(&cam, -5000, -5000, true);
    wide = aow_camera_visible_hex_rect(&cam, 24, 18);
    CHECK(wide.max_col < wide.min_col || wide.max_row < wide.min_row);
    aow_camera_pan_to(&cam, 50000, 50000, true);
    wide = aow_camera_visible_hex_rect(&cam, 24, 18);
    CHECK(wide.max_col < wide.min_col || wide.max_row < wide.min_row);
    aow_camera_pan_to(&cam, -20, -20, true);
    wide = aow_camera_visible_hex_rect(&cam, 24, 18);
    CHECK(wide.min_col == 0 && wide.min_row == 0 && wide.max_col < 24 && wide.max_row < 18);
    aow_camera_pan_to(&cam, 700, 450, true);
    wide = aow_camera_visible_hex_rect(&cam, 24, 18);
    CHECK(wide.max_col == 23 && wide.max_row == 17 && wide.min_col >= 0 && wide.min_row >= 0);
    return true;
}

static bool test_aspect_and_ui_scale(void)
{
    const int sizes[][2] = {{1920,1080}, {1920,1200}, {1280,720}, {800,600}};
    const int integer[][2] = {{1280,960}, {1280,960}, {640,480}, {640,480}};
    const int smooth[][2] = {{1440,1080}, {1600,1200}, {960,720}, {800,600}};
    for (size_t i = 0; i < COUNT(sizes); ++i) {
        for (int mode = 0; mode < 3; ++mode) {
            aow_rect_t r = aow_camera_compute_aspect_viewport(sizes[i][0], sizes[i][1], (aow_aspect_mode_t)mode, 640, 480);
            int w = mode == 0 ? integer[i][0] : mode == 1 ? smooth[i][0] : sizes[i][0];
            int h = mode == 0 ? integer[i][1] : mode == 1 ? smooth[i][1] : sizes[i][1];
            CHECK(r.w == w && r.h == h && r.x == (sizes[i][0] - w) / 2 && r.y == (sizes[i][1] - h) / 2);
        }
    }
    CHECK(aow_ui_scale_clamp(0) == 100 && aow_ui_scale_clamp(200) == 150 && aow_ui_scale_clamp(125) == 125);
    CHECK(aow_ui_scale_px(20, 100) == 20 && aow_ui_scale_px(20, 125) == 25 && aow_ui_scale_px(20, 150) == 30);
    for (int i = 0; i < 4; ++i) { aow_crt_mode_t m; CHECK(aow_crt_mode_parse(aow_crt_mode_name((aow_crt_mode_t)i), &m) && m == (aow_crt_mode_t)i); }
    for (int i = 0; i < 3; ++i) {
        aow_aspect_mode_t a; aow_render_backend_t b;
        CHECK(aow_aspect_mode_parse(aow_aspect_mode_name((aow_aspect_mode_t)i), &a) && a == (aow_aspect_mode_t)i);
        CHECK(aow_render_backend_parse(aow_render_backend_name((aow_render_backend_t)i), &b) && b == (aow_render_backend_t)i);
    }
    { aow_crt_mode_t m; aow_aspect_mode_t a; aow_render_backend_t b;
      CHECK(!aow_crt_mode_parse("bad", &m) && !aow_aspect_mode_parse("bad", &a) && !aow_render_backend_parse("bad", &b)); }
    return true;
}

static bool init_renderer(aow_renderer_t *r, unsigned w, unsigned h, aow_crt_mode_t mode)
{
    aow_render_config_t cfg;
    aow_render_config_defaults(&cfg); cfg.width = w; cfg.height = h; cfg.headless = true;
    cfg.backend = AOW_RENDER_BACKEND_SOFTWARE; cfg.aspect_mode = AOW_ASPECT_WIDESCREEN_EXPAND;
    cfg.crt_mode = mode; cfg.screenshot_dir = temp_dir; cfg.vsync = false;
    return aow_renderer_init(r, &cfg);
}

static bool test_shaders_and_postfx(void)
{
    uint64_t hashes[4]; aow_renderer_t r = {0}; bool ok = false;
    for (int i = 0; i < 5; ++i) {
        const char *v = aow_shader_vertex_src((aow_shader_kind_t)i), *f = aow_shader_fragment_src((aow_shader_kind_t)i);
        CHECK_CLEAN(v && *v && strstr(v, "#ifdef GL_ES") && f && *f && strstr(f, "#ifdef GL_ES"));
    }
    for (int i = 0; i < 4; ++i) {

        CHECK_CLEAN(aow_shader_crt_mode_to_kind((aow_crt_mode_t)i) == (aow_shader_kind_t)(i + 1));
        CHECK_CLEAN(init_renderer(&r, 128, 96, (aow_crt_mode_t)i));
        for (int pass = 0; pass < 2; ++pass) {
            aow_renderer_begin_frame(&r, black);
            for (int y = 0; y < 96; y += 8) for (int x = 0; x < 128; x += 8)
                aow_renderer_fill_rect(&r, (aow_rect_t){x,y,8,8}, (aow_color_t){(uint8_t)(x*2), (uint8_t)(y*2), (uint8_t)(x+y), 255});
            CHECK_CLEAN(aow_renderer_end_frame(&r));
            uint64_t h = aow_renderer_framebuffer_hash(&r);
            CHECK_CLEAN(h != 0); if (!pass) hashes[i] = h; else CHECK_CLEAN(h == hashes[i]);
        }
        aow_renderer_shutdown(&r);
        for (int j = 0; j < i; ++j) CHECK_CLEAN(hashes[i] != hashes[j]);
    }
    ok = true;
cleanup:
    aow_renderer_shutdown(&r); return ok;
}

static bool test_soft_blit_fastpaths(void)
{
    uint8_t pixels[2][16] = {
        {0,0,0,255, 255,255,255,255, 0,0,0,255, 255,255,255,255},
        {200,40,80,255, 20,220,60,128, 100,50,240,0, 40,80,200,0}
    };
    static const uint8_t expected[2][2][2][6][4] = {
        {
            {{{0,0,0,255},{255,255,255,255},{255,255,255,255},
              {0,0,0,255},{255,255,255,255},{255,255,255,255}},
             {{4,7,11,255},{84,133,51,255},{84,133,51,255},
              {4,7,11,255},{84,133,51,255},{84,133,51,255}}},
            {{{200,40,80,255},{15,120,45,255},{15,120,45,255},
              {10,20,30,255},{10,20,30,255},{10,20,30,255}},
             {{66,27,24,255},{10,68,25,255},{10,68,25,255},
              {10,20,30,255},{10,20,30,255},{10,20,30,255}}}
        },
        {
            {{{0,0,0,255},{128,128,128,255},{255,255,255,255},
              {0,0,0,255},{128,128,128,255},{255,255,255,255}},
             {{4,7,11,255},{44,70,31,255},{84,133,51,255},
              {4,7,11,255},{44,70,31,255},{84,133,51,255}}},
            {{{200,40,80,255},{108,80,62,255},{15,120,45,255},
              {105,30,55,255},{59,50,46,255},{13,70,38,255}},
             {{66,27,24,255},{38,47,24,255},{10,68,25,255},
              {38,23,27,255},{24,34,27,255},{10,44,28,255}}}
        }
    };
    static const uint64_t hashes[2][2][2] = {
        {{UINT64_C(0x3980752aa0d9a815), UINT64_C(0x306ec4912ed91db9)},
         {UINT64_C(0x8f6da7ad9a6b0ac1), UINT64_C(0xb82cfd7ab0234bde)}},
        {{UINT64_C(0xe591604e9b3a9e9d), UINT64_C(0xe21ee6bb4ae18a7d)},
         {UINT64_C(0xe0f9366ba7a8dfeb), UINT64_C(0x92563eb3b3c4b5b9)}}
    };
    const aow_color_t tints[2] = {{255,255,255,255}, {128,200,64,160}};
    uint8_t framebuffer[64];
    aow_surface_t src = {NULL, 2, 2, 8, false};
    aow_surface_t dst = {framebuffer, 4, 4, 16, false};
    for (size_t filter = 0; filter < 2; ++filter)
        for (size_t image = 0; image < 2; ++image)
            for (size_t tint = 0; tint < 2; ++tint) {
                src.rgba = pixels[image];
                aow_soft_clear(&dst, (aow_color_t){10,20,30,255});
                aow_soft_blit_clipped(&dst, &src, (aow_rect_t){0,0,2,2},
                    (aow_rect_t){0,0,3,3}, (aow_rect_t){0,0,3,2}, tints[tint],
                    filter ? AOW_FILTER_BILINEAR : AOW_FILTER_NEAREST);
                for (size_t y = 0; y < 2; ++y)
                    for (size_t x = 0; x < 3; ++x)
                        CHECK(memcmp(framebuffer + y * 16 + x * 4,
                                     expected[filter][image][tint][y * 3 + x], 4) == 0);
                CHECK(surface_hash(&dst) == hashes[filter][image][tint]);
            }
    return true;
}

static bool test_soft_blitter_and_text(void)
{
    bool ok = false;
    aow_surface_t src = {0}, dst = {0}; uint64_t hashes[3]; size_t counts[3];
    CHECK_CLEAN(aow_soft_create(&src, 2, 2) && aow_soft_create(&dst, 160, 80));
    aow_soft_clear(&src, (aow_color_t){255, 0, 0, 128});
    aow_soft_fill_rect(&src, (aow_rect_t){1,0,1,1}, (aow_color_t){0,255,0,255});
    aow_soft_clear(&dst, black);
    aow_soft_blit(&dst, &src, (aow_rect_t){0,0,2,2}, (aow_rect_t){0,0,20,20}, white, AOW_FILTER_NEAREST);
    CHECK_CLEAN(dst.rgba[0] > 0 && dst.rgba[0] < 255);
    uint64_t nearest = surface_hash(&dst);
    aow_soft_clear(&dst, black);
    aow_soft_blit(&dst, &src, (aow_rect_t){0,0,2,2}, (aow_rect_t){0,0,20,20}, white, AOW_FILTER_BILINEAR);
    CHECK_CLEAN(surface_hash(&dst) != nearest);
    aow_soft_clear(&dst, black);
    aow_soft_blit_clipped(&dst, &src, (aow_rect_t){0,0,2,2}, (aow_rect_t){0,0,20,20}, (aow_rect_t){10,10,10,10}, (aow_color_t){128,255,255,255}, AOW_FILTER_NEAREST);
    CHECK_CLEAN(dst.rgba[0] == 0 && dst.rgba[10 * dst.stride + 10 * 4] > 0);
    aow_soft_stroke_rect(&dst, (aow_rect_t){30,2,20,20}, white);
    aow_soft_line(&dst, 30, 25, 50, 35, white);
    aow_soft_draw_hex(&dst, 70, 20, 25, 25, white, (aow_color_t){30,80,100,255});
    CHECK_CLEAN(dst.rgba[2 * dst.stride + 30 * 4] != 0);
    for (int i = 0; i < 3; ++i) {
        aow_soft_clear(&dst, black); aow_soft_draw_text_builtin(&dst, "AOW 123", 2, 2, 100 + i * 25, white);
        counts[i] = 0;
        for (uint32_t y = 0; y < dst.height; ++y) for (uint32_t x = 0; x < dst.width; ++x)
            if (dst.rgba[(size_t)y * dst.stride + x * 4]) ++counts[i];
        hashes[i] = surface_hash(&dst);
    }
    CHECK_CLEAN(counts[0] < counts[1] && counts[1] < counts[2]);
    CHECK_CLEAN(hashes[0] != hashes[1] && hashes[1] != hashes[2] && hashes[0] != hashes[2]);
    ok = true;
cleanup:
    aow_soft_destroy(&src); aow_soft_destroy(&dst); return ok;
}

static void deleted_texture(void *data, uint32_t texture) { *(uint32_t *)data = texture; }

static bool test_sprite_cache_lru(void)
{
    aow_sprite_cache_t cache; uint32_t deleted = 0;
    aow_surface_t surface = {0}, large = {0}; bool ok = false;
    aow_sprite_cache_init(&cache, 4096); aow_sprite_cache_set_texture_delete(&cache, deleted_texture, &deleted);
    for (int i = 0; i < 5; ++i) {
        char key[] = {'s', (char)('0' + i), 0}; aow_sprite_t *sprite;
        if (i == 4) CHECK_CLEAN(aow_sprite_cache_get(&cache, "s0"));
        CHECK_CLEAN(aow_soft_create(&surface, 16, 16));
        sprite = aow_sprite_cache_put(&cache, key, &surface, 0, 0); CHECK_CLEAN(sprite); sprite->gl_tex = (uint32_t)i + 1;
    }
    CHECK_CLEAN(!aow_sprite_cache_get(&cache, "s1") && aow_sprite_cache_get(&cache, "s0"));
    CHECK_CLEAN(cache.bytes_used <= 4096 && cache.evictions >= 1 && deleted == 2);
    { CHECK_CLEAN(aow_soft_create(&large, 33, 33));
      CHECK_CLEAN(!aow_sprite_cache_put(&cache, "large", &large, 0, 0) && large.rgba); aow_soft_destroy(&large); }
    ok = true;
cleanup:
    aow_soft_destroy(&surface); aow_soft_destroy(&large);
    aow_sprite_cache_destroy(&cache); return ok;
}

static void make_map(aow_hex_render_map_t *map, aow_hex_render_cell_t cells[3][32 * 24], unsigned w, unsigned h)
{
    memset(map, 0, sizeof(*map)); map->width = w; map->height = h;
    for (unsigned l = 0; l < 3; ++l) {
        map->layers[l] = cells[l];
        for (unsigned y = 0; y < h; ++y) for (unsigned x = 0; x < w; ++x) {
            unsigned n = x + y * w;
            cells[l][n] = (aow_hex_render_cell_t){.terrain = (aow_hex_terrain_t)((x + y + l) % 8),
                .feature = (aow_hex_feature_t)((x * 3 + y + l) % 7), .fog = (aow_hex_fog_t)((x + 2 * y) % 3),
                .variant = (x + y) % 4, .owner = (x + l) % 8, .elevation = (uint8_t)(y % 8),
                .flags = (x % 5 == 0 ? AOW_CELL_FLAG_ROAD | AOW_CELL_FLAG_BRIDGE : 0) |
                         (y % 7 == 0 ? AOW_CELL_FLAG_RIVER | AOW_CELL_FLAG_GATEWAY_DOWN : 0)};
        }
    }
    map->show_grid = true; map->show_fog = true; map->has_selection = true; map->selected_col = 3; map->selected_row = 3;
}

static bool draw_map(aow_renderer_t *r, aow_hex_renderer_t *hex, aow_hex_render_map_t *map)
{
    static const aow_radial_item_t items[] = {{"Move", 1, true}, {"Wait", 2, true}, {"Cast", 3, false}};
    static const aow_cheat_binding_t bindings[] = {{"A", "Attack"}, {"B", "Back"}};
    aow_radial_overlay_t menu = {items, COUNT(items), 350, 240, 60, 0, true};
    aow_cheat_sheet_t sheet = {"Controller", bindings, COUNT(bindings), true};
    aow_renderer_begin_frame(r, black);
    CHECK(aow_hex_renderer_draw(hex, map, &r->camera));
    CHECK(aow_hex_renderer_draw_minimap(hex, map, &r->camera, (aow_rect_t){10, 10, 120, 90}));
    aow_hex_renderer_draw_hud(hex, "Synthetic", "Turn 1", map->active_layer, r->camera.zoom);
    aow_renderer_draw_radial_menu(r, &menu); aow_renderer_draw_cheat_sheet(r, &sheet);
    return aow_renderer_end_frame(r);
}

static bool test_hex_multilayer_overlays_png(void)
{
    bool ok = false;
    aow_renderer_t r = {0}; aow_hex_renderer_t hex = {0}; aow_hex_render_map_t map;
    aow_hex_render_cell_t cells[3][32 * 24]; uint64_t hashes[3], water;
    aow_hex_render_unit_t units[3]; aow_hex_path_step_t path[6]; char file[1024], capture[1024];
    make_map(&map, cells, 24, 18);
    for (int i = 0; i < 3; ++i) {
        units[i] = (aow_hex_render_unit_t){.col = 3, .row = 3, .layer = (aow_hex_layer_t)i, .owner = (uint32_t)i,
            .selected = true, .hp_pips = 3, .hp_max = 5, .mp_pips = 2, .mp_max = 4, .stack_count = 3};
        path[2*i] = (aow_hex_path_step_t){.col = 3, .row = 3, .layer = (aow_hex_layer_t)i};
        path[2*i+1] = (aow_hex_path_step_t){.col = 4, .row = 3, .layer = (aow_hex_layer_t)i};
        cells[i][3 + 3 * 24].fog = AOW_FOG_VISIBLE; cells[i][4 + 3 * 24].fog = AOW_FOG_VISIBLE;
    }
    map.units = units; map.unit_count = COUNT(units); map.path = path; map.path_count = COUNT(path);
    CHECK_CLEAN(init_renderer(&r, 800, 600, AOW_CRT_NONE)); CHECK_CLEAN(aow_hex_renderer_init(&hex, &r, NULL));
    aow_camera_pan_to(&r.camera, -40, -40, true);
    CHECK_CLEAN(draw_map(&r, &hex, &map));
    uint64_t minimap_baseline = aow_renderer_framebuffer_hash(&r);
    map.minimap_filters = AOW_MINIMAP_HIDE_TERRAIN;
    CHECK_CLEAN(draw_map(&r, &hex, &map) && aow_renderer_framebuffer_hash(&r) != minimap_baseline);
    map.minimap_filters = 0;
    {
        const aow_hex_path_step_t preview[] = {
            {.col = 3, .row = 3, .layer = AOW_LAYER_SURFACE},
            {.col = 4, .row = 3, .layer = AOW_LAYER_SURFACE},
            {.col = 5, .row = 3, .layer = AOW_LAYER_SURFACE, .turn_index = 1, .is_attack = true}
        };
        uint64_t baseline, path_hash;
        cells[0][5 + 3 * 24].fog = AOW_FOG_VISIBLE;
        map.path = NULL; map.path_count = 0;
        CHECK_CLEAN(draw_map(&r, &hex, &map)); baseline = aow_renderer_framebuffer_hash(&r);
        map.path = preview; map.path_count = COUNT(preview);
        CHECK_CLEAN(draw_map(&r, &hex, &map)); path_hash = aow_renderer_framebuffer_hash(&r);
        CHECK_CLEAN(path_hash != baseline);
        map.has_hover = true; map.hover_col = 4; map.hover_row = 3;
        CHECK_CLEAN(draw_map(&r, &hex, &map) && aow_renderer_framebuffer_hash(&r) != path_hash);
        map.path = path; map.path_count = COUNT(path); map.has_hover = false;
    }
    for (int i = 0; i < 3; ++i) {
        map.active_layer = (aow_hex_layer_t)i; CHECK_CLEAN(draw_map(&r, &hex, &map)); hashes[i] = aow_renderer_framebuffer_hash(&r); CHECK_CLEAN(hashes[i]);
        for (int j = 0; j < i; ++j) CHECK_CLEAN(hashes[i] != hashes[j]);
    }
    map.water_anim_frame = 3; CHECK_CLEAN(draw_map(&r, &hex, &map)); water = aow_renderer_framebuffer_hash(&r); CHECK_CLEAN(water != hashes[2]);
    CHECK_CLEAN(aow_renderer_capture_f12(&r, capture, sizeof(capture)) && png_valid(capture, 8));
    (void)snprintf(file, sizeof(file), "%s/internal.png", temp_dir);
    CHECK_CLEAN(aow_renderer_capture_internal(&r, file, 42) && png_valid(file, 8));
    ok = true;
cleanup:
    aow_hex_renderer_destroy(&hex); aow_renderer_shutdown(&r); return ok;
}

static bool test_track20_animation_sequences(void)
{
    const char *dir = getenv("AOW_DATA_DIR");
    const int32_t frames[] = {0, 1, 2};
    const char *keys[4];
    bool ok = false;
    aow_vfs_t *vfs = NULL;
    aow_renderer_t r = {0};
    aow_hex_renderer_t hex = {0};
    aow_hex_render_map_t map;
    aow_hex_render_cell_t cells[3][32 * 24];
    aow_image_sequence_t seq = {.library = "Images/Effects/FireSm.ILB", .mode = 1};
    uint64_t hash;
    if (!dir || !*dir) { puts("SKIP track20 animations (AOW_DATA_DIR unset)"); return true; }
    vfs = aow_vfs_create();
    CHECK_CLEAN(vfs && aow_vfs_mount_dir(vfs, 0, "owner", dir));
    CHECK_CLEAN(init_renderer(&r, 640, 480, AOW_CRT_NONE));
    CHECK_CLEAN(aow_hex_renderer_init(&hex, &r, vfs));
    CHECK_CLEAN(hex.has_amshell && hex.amshell.slot_count == 25);
    CHECK_CLEAN(hex.has_firesm && hex.firesm.slot_count > 0);
    CHECK_CLEAN(hex.has_smoke && hex.smoke.slot_count > 0);
    CHECK_CLEAN(hex.has_gnd_holy && hex.gnd_holy.slot_count > 0);
    CHECK_CLEAN(hex.has_gnd_unholy && hex.gnd_unholy.slot_count > 0);
    CHECK_CLEAN(hex.has_gnd_poison && hex.gnd_poison.slot_count > 0);
    keys[0] = aow_hex_renderer_eval_sequence(&hex, &seq, 0, false, NULL, NULL);
    keys[1] = aow_hex_renderer_eval_sequence(&hex, &seq, 3, false, NULL, NULL);
    CHECK_CLEAN(keys[0] && keys[1] && strcmp(keys[0], keys[1]) != 0);
    seq = (aow_image_sequence_t){.library = "Images/GND_HOLY.ILB", .mode = 4,
        .frame_delay = 1, .frames = {frames, COUNT(frames)}};
    for (size_t i = 0; i < 3; ++i)
        keys[i] = aow_hex_renderer_eval_sequence(&hex, &seq, (uint32_t)i * 6u, false, NULL, NULL);
    keys[3] = aow_hex_renderer_eval_sequence(&hex, &seq, 18, false, NULL, NULL);
    CHECK_CLEAN(keys[0] && keys[1] && keys[2] && keys[3]);
    CHECK_CLEAN(strcmp(keys[0], keys[1]) && strcmp(keys[1], keys[2]) && strcmp(keys[0], keys[2]));
    CHECK_CLEAN(strcmp(keys[0], keys[3]) == 0);
    keys[3] = aow_hex_renderer_eval_sequence(&hex, &seq, 18, true, NULL, NULL);
    CHECK_CLEAN(keys[3] && strcmp(keys[2], keys[3]) == 0);
    seq.library = "Images/GND_POIS.ILB"; seq.mode = 5; seq.frame_delay = 0;
    for (size_t i = 0; i < 4; ++i)
        keys[i] = aow_hex_renderer_eval_sequence(&hex, &seq, (uint32_t)i * 3u, false, NULL, NULL);
    CHECK_CLEAN(keys[0] && keys[1] && keys[2] && keys[3]);
    CHECK_CLEAN(strcmp(keys[0], keys[1]) && strcmp(keys[1], keys[2]) && strcmp(keys[0], keys[2]));
    CHECK_CLEAN(strcmp(keys[1], keys[3]) == 0);
    seq = (aow_image_sequence_t){.library = "Images/AMShell.ILB", .mode = 0, .frame_or_count = 0};
    CHECK_CLEAN(aow_hex_renderer_eval_sequence(&hex, &seq, 0, false, NULL, NULL));
    make_map(&map, cells, 8, 8);
    map.show_fog = false;
    cells[0][3 + 3 * 8].cell_fx_flags = AOW_CELL_FX_AMSHELL | AOW_CELL_FX_FIREWALL |
        AOW_CELL_FX_SMOKE | AOW_CELL_FX_THORNS;
    aow_camera_pan_to(&r.camera, -40, -40, true);
    CHECK_CLEAN(draw_map(&r, &hex, &map));
    hash = aow_renderer_framebuffer_hash(&r);
    map.anim_tick = 18;
    CHECK_CLEAN(draw_map(&r, &hex, &map) && aow_renderer_framebuffer_hash(&r) != hash);
    ok = true;
cleanup:
    aow_hex_renderer_destroy(&hex); aow_renderer_shutdown(&r); aow_vfs_destroy(vfs);
    return ok;
}

static bool test_owner_corpus_1080p(void)
{
    const char *dir = getenv("AOW_DATA_DIR"); char png[1024]; bool ok = false;
    aow_renderer_t r = {0}; aow_hex_renderer_t hex = {0}; aow_hex_render_map_t map; aow_hex_render_cell_t cells[3][32 * 24];
    aow_render_config_t cfg; struct timespec start, end; aow_vfs_t *vfs = NULL; double ms; size_t rss; uint64_t frame0;
    if (!dir) { puts("SKIP owner corpus (AOW_DATA_DIR unset)"); return true; }
    CHECK_CLEAN(snprintf(png, sizeof(png), "%s/owner_1080p.png", temp_dir) < (int)sizeof(png));
    vfs = aow_vfs_create(); CHECK_CLEAN(vfs && aow_vfs_mount_dir(vfs, 0, "owner", dir));
    aow_render_config_defaults(&cfg); cfg.width = 1920; cfg.height = 1080; cfg.headless = true;
    cfg.backend = AOW_RENDER_BACKEND_SOFTWARE; cfg.aspect_mode = AOW_ASPECT_WIDESCREEN_EXPAND;
    cfg.crt_mode = AOW_CRT_APERTURE; cfg.ui_scale_percent = 125; cfg.sprite_cache_budget_bytes = 32u * 1024u * 1024u;
    cfg.screenshot_dir = temp_dir; cfg.vsync = false;
    CHECK_CLEAN(aow_renderer_init(&r, &cfg) && aow_hex_renderer_init(&hex, &r, vfs));
    CHECK_CLEAN(hex.earth.slot_count > 0 && hex.water.slot_count > 0 && hex.city.slot_count > 0 && hex.flags.slot_count > 0 && hex.font.slot_count > 0 && hex.hextrans.slot_count > 0);
    CHECK_CLEAN(hex.water_anim.slot_count > 0 && hex.unit_shadow.slot_count > 0);
    CHECK_CLEAN(hex.targhex.slot_count > 0 && hex.icon_move.slot_count > 0);
    CHECK_CLEAN(hex.scan_obj.slot_count > 0);
    make_map(&map, cells, 32, 24); aow_camera_pan_to(&r.camera, -40, -40, true);
    cells[0][2 + 2 * 32].terrain = AOW_TERRAIN_WATER;
    cells[0][2 + 2 * 32].fog = AOW_FOG_VISIBLE;
    cells[0][2 + 1 * 32].terrain = AOW_TERRAIN_GRASS;
    cells[0][2 + 1 * 32].fog = AOW_FOG_VISIBLE;
    CHECK_CLEAN(clock_gettime(CLOCK_MONOTONIC, &start) == 0 && draw_map(&r, &hex, &map) && clock_gettime(CLOCK_MONOTONIC, &end) == 0);
    frame0 = aow_renderer_framebuffer_hash(&r);
    map.water_anim_frame = 5;
    CHECK_CLEAN(draw_map(&r, &hex, &map) && aow_renderer_framebuffer_hash(&r) != frame0);
    ms = (end.tv_sec - start.tv_sec) * 1000.0 + (end.tv_nsec - start.tv_nsec) / 1000000.0;
    rss = aow_render_current_rss_bytes(); CHECK_CLEAN(rss > 0 && rss < 128u * 1024u * 1024u);
    CHECK_CLEAN(aow_renderer_capture_internal(&r, png, 1) && png_valid(png, 10u * 1024u));
    printf("owner 1080p: %.2f ms, rss=%.2f MiB, cache=%zu bytes, hash=%016" PRIx64 "\n",
           ms, rss / 1048576.0, r.cache.bytes_used, aow_renderer_framebuffer_hash(&r));
    CHECK_CLEAN(remove(png) == 0);
    ok = true;
cleanup:
    aow_hex_renderer_destroy(&hex); aow_renderer_shutdown(&r); aow_vfs_destroy(vfs); return ok;
}

int main(void)
{
    if (!mkdtemp(temp_dir) || atexit(cleanup) != 0) return 1;
    if (!test_camera_pan_zoom_culling() || !test_aspect_and_ui_scale() || !test_shaders_and_postfx() ||
        !test_soft_blit_fastpaths() || !test_soft_blitter_and_text() || !test_sprite_cache_lru() || !test_hex_multilayer_overlays_png() ||
        !test_track20_animation_sequences() || !test_owner_corpus_1080p()) return 1;
    puts("L2 render tests passed"); return 0;
}
