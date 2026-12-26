/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "render/aow_render.h"

#include <math.h>
#include <stdint.h>

static double clamp(double value, double low, double high)
{
    return fmin(high, fmax(low, value));
}

static double bounded_origin(double origin, double low, double high, double span)
{
    if (span >= high - low) return low + (high - low - span) * 0.5;
    return clamp(origin, low, high - span);
}

static void constrain(const aow_camera_t *cam, double *x, double *y, double zoom)
{
    if (!cam->has_bounds) return;
    *x = bounded_origin(*x, cam->world_min_x, cam->world_max_x, cam->viewport_w / zoom);
    *y = bounded_origin(*y, cam->world_min_y, cam->world_max_y, cam->viewport_h / zoom);
}

static void constrain_all(aow_camera_t *cam)
{
    constrain(cam, &cam->prev_x, &cam->prev_y, cam->prev_zoom);
    constrain(cam, &cam->x, &cam->y, cam->zoom);
    constrain(cam, &cam->target_x, &cam->target_y, cam->target_zoom);
}

void aow_camera_init(aow_camera_t *cam, int32_t width, int32_t height, double zoom)
{
    zoom = clamp(zoom, 0.5, 4.0);
    *cam = (aow_camera_t){
        .zoom = zoom, .prev_zoom = zoom, .target_zoom = zoom,
        .min_zoom = 0.5, .max_zoom = 4.0, .smooth_speed = 12.0,
        .viewport_w = width > 0 ? width : 0, .viewport_h = height > 0 ? height : 0,
        .hex_w = AOW_HEX_TILE_W, .hex_h = AOW_HEX_TILE_H, .hex_row_step = AOW_HEX_ROW_STEP
    };
}

void aow_camera_set_viewport(aow_camera_t *cam, aow_rect_t viewport)
{
    cam->viewport_x = viewport.x;
    cam->viewport_y = viewport.y;
    cam->viewport_w = viewport.w > 0 ? viewport.w : 0;
    cam->viewport_h = viewport.h > 0 ? viewport.h : 0;
    constrain_all(cam);
}

void aow_camera_set_bounds(aow_camera_t *cam, double min_x, double min_y, double max_x, double max_y)
{
    cam->world_min_x = min_x;
    cam->world_min_y = min_y;
    cam->world_max_x = max_x;
    cam->world_max_y = max_y;
    cam->has_bounds = max_x > min_x && max_y > min_y;
    constrain_all(cam);
}

void aow_camera_clear_bounds(aow_camera_t *cam)
{
    cam->has_bounds = false;
}

void aow_camera_set_hex_spacing(aow_camera_t *cam, double w, double h, double row_step)
{
    if (!(w > 0 && h > 0 && row_step > 0 && isfinite(w) && isfinite(h) && isfinite(row_step))) return;
    cam->hex_w = w;
    cam->hex_h = h;
    cam->hex_row_step = row_step;
}

void aow_camera_pan_to(aow_camera_t *cam, double x, double y, bool instant)
{
    cam->target_x = x;
    cam->target_y = y;
    constrain(cam, &cam->target_x, &cam->target_y, cam->target_zoom);
    if (instant) {
        constrain(cam, &x, &y, cam->zoom);
        cam->prev_x = cam->x = x;
        cam->prev_y = cam->y = y;
    }
}

void aow_camera_pan(aow_camera_t *cam, double dx, double dy, bool instant)
{
    aow_camera_pan_to(cam, cam->target_x + dx, cam->target_y + dy, instant);
}

void aow_camera_zoom_at(aow_camera_t *cam, double new_zoom, double screen_x, double screen_y, bool instant)
{
    double low = clamp(cam->min_zoom, 0.5, 4.0);
    cam->target_zoom = clamp(new_zoom, low, clamp(cam->max_zoom, low, 4.0));
    double delta = 1.0 / cam->zoom - 1.0 / cam->target_zoom;
    if (instant) cam->prev_zoom = cam->zoom = cam->target_zoom;
    aow_camera_pan_to(cam, cam->x + (screen_x - cam->viewport_x) * delta,
                      cam->y + (screen_y - cam->viewport_y) * delta, instant);
}

void aow_camera_step(aow_camera_t *cam, double dt_sec)
{
    cam->prev_x = cam->x;
    cam->prev_y = cam->y;
    cam->prev_zoom = cam->zoom;
    double t = -expm1(-fmax(0.0, cam->smooth_speed) * fmax(0.0, dt_sec));
    cam->zoom += (cam->target_zoom - cam->zoom) * t;
    /* Damp the screen translation (origin * zoom) with the same factor as
       zoom. This keeps a shared cursor anchor fixed throughout the step. */
    double weight = t * cam->target_zoom / cam->zoom;
    cam->x += (cam->target_x - cam->x) * weight;
    cam->y += (cam->target_y - cam->y) * weight;
    constrain(cam, &cam->x, &cam->y, cam->zoom);
}

void aow_camera_interpolated(const aow_camera_t *cam, double alpha, double *x, double *y, double *zoom)
{
    alpha = clamp(alpha, 0, 1);
    *x = cam->prev_x + (cam->x - cam->prev_x) * alpha;
    *y = cam->prev_y + (cam->y - cam->prev_y) * alpha;
    *zoom = cam->prev_zoom + (cam->zoom - cam->prev_zoom) * alpha;
}

void aow_camera_hex_to_world(const aow_camera_t *cam, int32_t col, int32_t row, double *x, double *y)
{
    double col_step = cam->hex_w * 0.6875;
    *x = col * col_step;
    *y = (row + ((col & 1) ? 0.5 : 0.0)) * cam->hex_row_step;
}

static int32_t coordinate(double value)
{
    return (int32_t)clamp(value, INT32_MIN, INT32_MAX);
}

void aow_camera_world_to_hex(const aow_camera_t *cam, double x, double y, int32_t *col, int32_t *row)
{
    double col_step = cam->hex_w * 0.6875;
    double rx = cam->hex_w * 0.5, ry = cam->hex_row_step * 0.5;
    if (!(rx > 0 && ry > 0)) { *col = 0; *row = 0; return; }
    int32_t c0 = coordinate(floor(x / col_step + 0.5));
    int32_t r0 = coordinate(floor(y / cam->hex_row_step - ((c0 & 1) ? 0.5 : 0.0) + 0.5));
    int32_t best_c = c0, best_r = r0;
    double best_d = HUGE_VAL;
    for (int dc = -1; dc <= 1; ++dc) {
        for (int dr = -1; dr <= 1; ++dr) {
            int32_t c = coordinate((double)((int64_t)c0 + dc));
            int32_t r = coordinate((double)((int64_t)r0 + dr));
            double cx, cy, dx, dy, d;
            aow_camera_hex_to_world(cam, c, r, &cx, &cy);
            dx = fabs(x - cx) / rx;
            dy = fabs(y - cy) / ry;
            d = fmax(dy, dx + 0.625 * dy);
            if (d < best_d) { best_d = d; best_c = c; best_r = r; }
        }
    }
    *col = best_c;
    *row = best_r;
}

void aow_camera_world_to_screen(const aow_camera_t *cam, double x, double y, double *sx, double *sy)
{
    *sx = cam->viewport_x + (x - cam->x) * cam->zoom;
    *sy = cam->viewport_y + (y - cam->y) * cam->zoom;
}

void aow_camera_screen_to_world(const aow_camera_t *cam, double sx, double sy, double *x, double *y)
{
    *x = cam->x + (sx - cam->viewport_x) / cam->zoom;
    *y = cam->y + (sy - cam->viewport_y) / cam->zoom;
}

void aow_camera_hex_to_screen(const aow_camera_t *cam, int32_t col, int32_t row, double *sx, double *sy)
{
    double x, y;
    aow_camera_hex_to_world(cam, col, row, &x, &y);
    aow_camera_world_to_screen(cam, x, y, sx, sy);
}

void aow_camera_screen_to_hex(const aow_camera_t *cam, double sx, double sy, int32_t *col, int32_t *row)
{
    double x, y;
    aow_camera_screen_to_world(cam, sx, sy, &x, &y);
    aow_camera_world_to_hex(cam, x, y, col, row);
}

aow_hex_bounds_t aow_camera_visible_hex_rect(const aow_camera_t *cam, uint32_t map_w, uint32_t map_h)
{
    if (!map_w || !map_h || !cam->viewport_w || !cam->viewport_h)
        return (aow_hex_bounds_t){0, 0, -1, -1};
    /* Allow a full overlap frame in either direction and the odd row offset. */
    double col_step = cam->hex_w * 0.6875;
    double mx = fmax(cam->hex_w, AOW_WATER_FRAME_W) + cam->hex_w * 0.5;
    double my = fmax(cam->hex_h, AOW_WATER_FRAME_H) + cam->hex_row_step * 0.5;
    double right = cam->x + cam->viewport_w / cam->zoom;
    double bottom = cam->y + cam->viewport_h / cam->zoom;
    double min_col = floor((cam->x - mx) / col_step);
    double min_row = floor((cam->y - my) / cam->hex_row_step);
    double max_col = ceil((right + mx) / col_step);
    double max_row = ceil((bottom + my) / cam->hex_row_step);
    if (max_col < 0 || max_row < 0 || min_col > map_w - 1 || min_row > map_h - 1)
        return (aow_hex_bounds_t){1, 1, 0, 0};
    return (aow_hex_bounds_t){
        coordinate(clamp(min_col, 0, map_w - 1)),
        coordinate(clamp(min_row, 0, map_h - 1)),
        coordinate(clamp(max_col, 0, map_w - 1)),
        coordinate(clamp(max_row, 0, map_h - 1))
    };
}

aow_rect_t aow_camera_compute_aspect_viewport(int32_t win_w, int32_t win_h, aow_aspect_mode_t mode,
                                             int32_t logical_w, int32_t logical_h)
{
    if (win_w <= 0 || win_h <= 0) return (aow_rect_t){0};
    if (mode == AOW_ASPECT_WIDESCREEN_EXPAND) return (aow_rect_t){0, 0, win_w, win_h};
    int32_t scale = win_w / 4;
    if (win_h / 3 < scale) scale = win_h / 3;
    if (mode == AOW_ASPECT_INTEGER_4_3 && logical_w > 0 && logical_h > 0 &&
        3LL * logical_w == 4LL * logical_h && logical_w <= win_w && logical_h <= win_h) {
        int32_t base = logical_w / 4;
        scale -= scale % base;
    }
    int32_t w = 4 * scale, h = 3 * scale;
    return (aow_rect_t){(win_w - w) / 2, (win_h - h) / 2, w, h};
}

int aow_ui_scale_clamp(int percent)
{
    return percent < 100 ? 100 : percent > 150 ? 150 : percent;
}

int32_t aow_ui_scale_px(int32_t pixels, int percent)
{
    int64_t scaled = (int64_t)pixels * aow_ui_scale_clamp(percent);
    return coordinate((scaled + (scaled < 0 ? -50 : 50)) / 100);
}
