/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "render/aow_render.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static bool valid(const aow_surface_t *s)
{
    size_t row;
    return s && s->rgba && s->width && s->height && s->width <= INT32_MAX &&
           s->height <= INT32_MAX && !aow_mul_size_overflow(s->width, 4, &row) &&
           s->stride >= row && s->height - 1 <= (SIZE_MAX - row) / s->stride;
}

bool aow_soft_create(aow_surface_t *s, uint32_t w, uint32_t h)
{
    size_t stride, bytes;
    if (!s || !w || !h || w > INT32_MAX || h > INT32_MAX ||
        aow_mul_size_overflow(w, 4, &stride) || aow_mul_size_overflow(stride, h, &bytes))
        return false;
    uint8_t *data = calloc(1, bytes);
    if (!data) return false;
    *s = (aow_surface_t){data, w, h, stride, true};
    return true;
}

void aow_soft_destroy(aow_surface_t *s)
{
    if (!s) return;
    if (s->owned) free(s->rgba);
    *s = (aow_surface_t){0};
}

static uint8_t *pixel(const aow_surface_t *s, int32_t x, int32_t y)
{
    return s->rgba + (size_t)y * s->stride + (size_t)x * 4;
}

static void store_pixel(uint8_t *p, aow_color_t c)
{
    p[0] = c.r;
    p[1] = c.g;
    p[2] = c.b;
    p[3] = c.a;
}

static inline uint8_t div255(uint32_t v)
{
    uint32_t t = v + 128u;
    return (uint8_t)((t + (t >> 8)) >> 8);
}

/* Straight-alpha source over, including transparent intermediate surfaces. */
static void blend(uint8_t *p, aow_color_t c)
{
    if (!c.a) return;
    if (c.a == 255 || !p[3]) {
        store_pixel(p, c);
        return;
    }
    if (p[3] == 255) {
        uint32_t a = c.a, inv = 255u - a;
        p[0] = div255((uint32_t)c.r * a + (uint32_t)p[0] * inv);
        p[1] = div255((uint32_t)c.g * a + (uint32_t)p[1] * inv);
        p[2] = div255((uint32_t)c.b * a + (uint32_t)p[2] * inv);
        return;
    }
    uint32_t a = c.a * 255u, b = p[3] * (255u - c.a), sum = a + b;
    p[0] = (c.r * a + p[0] * b + sum / 2) / sum;
    p[1] = (c.g * a + p[1] * b + sum / 2) / sum;
    p[2] = (c.b * a + p[2] * b + sum / 2) / sum;
    p[3] = (sum + 127) / 255;
}

static aow_rect_t bounds(const aow_surface_t *s)
{
    return (aow_rect_t){0, 0, (int32_t)s->width, (int32_t)s->height};
}

static aow_rect_t intersect(aow_rect_t a, aow_rect_t b)
{
    int32_t x = a.x > b.x ? a.x : b.x, y = a.y > b.y ? a.y : b.y;
    int64_t right = (int64_t)a.x + a.w, bottom = (int64_t)a.y + a.h;
    if (right > (int64_t)b.x + b.w) right = (int64_t)b.x + b.w;
    if (bottom > (int64_t)b.y + b.h) bottom = (int64_t)b.y + b.h;
    if (right <= x || bottom <= y) return (aow_rect_t){0};
    return (aow_rect_t){x, y, (int32_t)(right - x), (int32_t)(bottom - y)};
}

void aow_soft_clear(aow_surface_t *s, aow_color_t color)
{
    if (!valid(s)) return;
    for (uint32_t x = 0; x < s->width; ++x) store_pixel(pixel(s, x, 0), color);
    for (uint32_t y = 1; y < s->height; ++y)
        memcpy(pixel(s, 0, y), s->rgba, (size_t)s->width * 4);
}

void aow_soft_fill_rect(aow_surface_t *s, aow_rect_t rect, aow_color_t color)
{
    if (!valid(s) || !color.a) return;
    aow_rect_t r = intersect(bounds(s), rect);
    if (!r.w || !r.h) return;
    if (color.a == 255) {
        uint8_t *row = pixel(s, r.x, r.y);
        for (int32_t x = 0; x < r.w; ++x) store_pixel(row + (size_t)x * 4, color);
        for (int32_t y = r.y + 1; y < r.y + r.h; ++y)
            memcpy(pixel(s, r.x, y), row, (size_t)r.w * 4);
        return;
    }
    uint32_t a = color.a, inv = 255u - a;
    uint32_t cr = (uint32_t)color.r * a + 128u;
    uint32_t cg = (uint32_t)color.g * a + 128u;
    uint32_t cb = (uint32_t)color.b * a + 128u;
    for (int32_t y = r.y; y < r.y + r.h; ++y) {
        uint8_t *p = pixel(s, r.x, y);
        for (int32_t x = 0; x < r.w; ++x, p += 4) {
            if (p[3] == 255) {
                uint32_t tr = cr + p[0] * inv, tg = cg + p[1] * inv;
                uint32_t tb = cb + p[2] * inv;
                p[0] = (uint8_t)((tr + (tr >> 8)) >> 8);
                p[1] = (uint8_t)((tg + (tg >> 8)) >> 8);
                p[2] = (uint8_t)((tb + (tb >> 8)) >> 8);
            } else {
                blend(p, color);
            }
        }
    }
}

void aow_soft_stroke_rect(aow_surface_t *s, aow_rect_t r, aow_color_t color)
{
    if (r.w <= 0 || r.h <= 0) return;
    int64_t right = (int64_t)r.x + r.w - 1, bottom = (int64_t)r.y + r.h - 1;
    aow_soft_fill_rect(s, (aow_rect_t){r.x, r.y, r.w, 1}, color);
    if (r.h > 1 && bottom <= INT32_MAX)
        aow_soft_fill_rect(s, (aow_rect_t){r.x, (int32_t)bottom, r.w, 1}, color);
    if (r.h <= 2 || r.y == INT32_MAX) return;
    aow_soft_fill_rect(s, (aow_rect_t){r.x, r.y + 1, 1, r.h - 2}, color);
    if (r.w > 1 && right <= INT32_MAX)
        aow_soft_fill_rect(s, (aow_rect_t){(int32_t)right, r.y + 1, 1, r.h - 2}, color);
}

static bool clip_axis(double start, double delta, double limit, double *lo, double *hi)
{
    if (!delta) return start >= 0 && start <= limit;
    double a = -start / delta, b = (limit - start) / delta;
    *lo = fmax(*lo, fmin(a, b));
    *hi = fmin(*hi, fmax(a, b));
    return *lo <= *hi;
}

void aow_soft_line(aow_surface_t *s, int32_t x0, int32_t y0, int32_t x1, int32_t y1, aow_color_t c)
{
    if (!valid(s) || !c.a) return;
    double vx = (double)x1 - x0, vy = (double)y1 - y0, lo = 0, hi = 1;
    if (!clip_axis(x0, vx, s->width - 1, &lo, &hi) ||
        !clip_axis(y0, vy, s->height - 1, &lo, &hi)) return;
    x1 = (int32_t)round(x0 + hi * vx);
    y1 = (int32_t)round(y0 + hi * vy);
    x0 = (int32_t)round(x0 + lo * vx);
    y0 = (int32_t)round(y0 + lo * vy);
    int64_t dx = llabs((int64_t)x1 - x0), dy = -llabs((int64_t)y1 - y0);
    int32_t sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int64_t err = dx + dy;
    for (;;) {
        blend(pixel(s, x0, y0), c);
        if (x0 == x1 && y0 == y1) break;
        int64_t twice = 2 * err;
        if (twice >= dy) { err += dy; x0 += sx; }
        if (twice <= dx) { err += dx; y0 += sy; }
    }
}

static int32_t bounded(double n, int32_t low, int32_t high)
{
    return (int32_t)fmin(high, fmax(low, n));
}

void aow_soft_draw_hex(aow_surface_t *s, double cx, double cy, double w, double h,
                       aow_color_t stroke, aow_color_t fill)
{
    if (!valid(s) || !(w > 0 && h > 0) || !isfinite(cx) || !isfinite(cy) ||
        !isfinite(w) || !isfinite(h)) return;
    double rx = w / 2, ry = h / 2;
    if (fill.a) {
        double inv_ry = 1.0 / ry;
        uint32_t a = fill.a, inv = 255u - a;
        uint32_t cr = (uint32_t)fill.r * a + 128u;
        uint32_t cg = (uint32_t)fill.g * a + 128u;
        uint32_t cb = (uint32_t)fill.b * a + 128u;
        int32_t top = bounded(ceil(cy - ry - 0.5), 0, s->height);
        int32_t end = bounded(ceil(cy + ry - 0.5), 0, s->height);
        for (int32_t y = top; y < end; ++y) {
            double span = rx * (1.0 - 0.625 * fmin(1.0, fabs(y + 0.5 - cy) * inv_ry));
            int32_t l = bounded(ceil(cx - span - 0.5), 0, s->width);
            int32_t r = bounded(ceil(cx + span - 0.5), 0, s->width);
            uint8_t *p = pixel(s, l, y);
            if (fill.a == 255) {
                for (int32_t x = l; x < r; ++x, p += 4) store_pixel(p, fill);
            } else {
                for (int32_t x = l; x < r; ++x, p += 4) {
                    if (p[3] == 255) {
                        uint32_t t = cr + (uint32_t)p[0] * inv;
                        p[0] = (uint8_t)((t + (t >> 8)) >> 8);
                        t = cg + (uint32_t)p[1] * inv;
                        p[1] = (uint8_t)((t + (t >> 8)) >> 8);
                        t = cb + (uint32_t)p[2] * inv;
                        p[2] = (uint8_t)((t + (t >> 8)) >> 8);
                    } else {
                        blend(p, fill);
                    }
                }
            }
        }
    }
    if (!stroke.a) return;
    const double vx[] = {-0.375, 0.375, 1.0, 0.375, -0.375, -1.0}, vy[] = {-1.0, -1.0, 0.0, 1.0, 1.0, 0.0};
    int32_t x[6], y[6];
    for (int i = 0; i < 6; ++i) {
        x[i] = bounded(round(cx + rx * vx[i]), INT32_MIN, INT32_MAX);
        y[i] = bounded(round(cy + ry * vy[i]), INT32_MIN, INT32_MAX);
    }
    for (int i = 0; i < 6; ++i)
        aow_soft_line(s, x[i], y[i], x[(i + 1) % 6], y[(i + 1) % 6], stroke);
}

static uint8_t modulate(unsigned value, unsigned tint)
{
    return div255(value * tint);
}

static inline void blit_nearest_pixel(uint8_t *dp, const uint8_t *sp,
                                      aow_color_t tint, bool white)
{
    if (!sp[3]) return;
    if (white && sp[3] == 255) {
        if (dp != sp) memcpy(dp, sp, 4);
        return;
    }
    aow_color_t c = {sp[0], sp[1], sp[2], sp[3]};
    if (!white) {
        c.a = div255((unsigned)c.a * tint.a);
        if (!c.a) return;
        c.r = div255((unsigned)c.r * tint.r);
        c.g = div255((unsigned)c.g * tint.g);
        c.b = div255((unsigned)c.b * tint.b);
    }
    if (c.a == 255 || !dp[3]) {
        store_pixel(dp, c);
    } else if (dp[3] == 255) {
        uint32_t a = c.a, inv = 255u - a;
        dp[0] = div255((uint32_t)c.r * a + (uint32_t)dp[0] * inv);
        dp[1] = div255((uint32_t)c.g * a + (uint32_t)dp[1] * inv);
        dp[2] = div255((uint32_t)c.b * a + (uint32_t)dp[2] * inv);
    } else {
        blend(dp, c);
    }
}

static inline void advance_sample(int64_t *pos, int64_t *rem,
                                  int64_t step, int64_t extra, int64_t den)
{
    *pos += step;
    *rem += extra;
    if (*rem >= den) { ++*pos; *rem -= den; }
}

typedef struct {
    int32_t x_dst_off;
    size_t x0_off, x1_off;
    uint32_t fx;
} bl_col_t;

static inline bl_col_t bilinear_column(int32_t x_dst_off, double u, aow_rect_t from)
{
    double sample_x = fmax(from.x, u - 0.5);
    int32_t x0 = (int32_t)sample_x;
    int32_t x1 = x0 + (x0 + 1 < from.x + from.w);
    return (bl_col_t){x_dst_off, (size_t)x0 * 4, (size_t)x1 * 4,
                     (uint32_t)((sample_x - x0) * 256.0 + 0.5)};
}

static inline void blit_bilinear_pixel(uint8_t *out, const uint8_t *row0,
                                       const uint8_t *row1, bl_col_t col,
                                       uint32_t fy, aow_color_t tint, bool white)
{
    uint32_t fx = col.fx;
    uint32_t w0 = (256u - fx) * (256u - fy), w1 = fx * (256u - fy);
    uint32_t w2 = (256u - fx) * fy, w3 = fx * fy;
    const uint8_t *p0 = row0 + col.x0_off, *p1 = row0 + col.x1_off;
    const uint8_t *p2 = row1 + col.x0_off, *p3 = row1 + col.x1_off;
    aow_color_t c;
    if ((p0[3] & p1[3] & p2[3] & p3[3]) == 255) {
        /* Cancel the common alpha factor from the rounded color sums. */
        uint32_t r = (w0 * p0[0] + w1 * p1[0] + w2 * p2[0] + w3 * p3[0] + 32768u) >> 16;
        uint32_t g = (w0 * p0[1] + w1 * p1[1] + w2 * p2[1] + w3 * p3[1] + 32768u) >> 16;
        uint32_t b = (w0 * p0[2] + w1 * p1[2] + w2 * p2[2] + w3 * p3[2] + 32768u) >> 16;
        c = (aow_color_t){(uint8_t)r, (uint8_t)g, (uint8_t)b, 255};
        if (white) {
            store_pixel(out, c);
            return;
        }
    } else {
        const uint32_t weights[] = {w0, w1, w2, w3};
        const uint8_t *p[] = {p0, p1, p2, p3};
        uint32_t a_sum = 0;
        uint64_t red = 0, green = 0, blue = 0;
        for (int i = 0; i < 4; ++i) {
            uint32_t k = weights[i] * p[i][3];
            a_sum += k;
            red += (uint64_t)k * p[i][0];
            green += (uint64_t)k * p[i][1];
            blue += (uint64_t)k * p[i][2];
        }
        if (!a_sum) return;
        c = (aow_color_t){(red + a_sum / 2) / a_sum,
                          (green + a_sum / 2) / a_sum,
                          (blue + a_sum / 2) / a_sum,
                          (a_sum + 32768u) >> 16};
    }
    if (!white) {
        c.r = modulate(c.r, tint.r);
        c.g = modulate(c.g, tint.g);
        c.b = modulate(c.b, tint.b);
        c.a = modulate(c.a, tint.a);
    }
    blend(out, c);
}

static void blit_bilinear(aow_surface_t *dst, const aow_surface_t *src, aow_rect_t sr,
                          aow_rect_t dr, aow_rect_t from, aow_rect_t to,
                          aow_color_t tint, bool white)
{
    double du = (double)sr.w / dr.w, dv = (double)sr.h / dr.h;
    bl_col_t cols[2048];
    int32_t ncols = 0;
    bool cached = to.w <= 2048;
    if (cached) {
        for (int32_t x = to.x; x < to.x + to.w; ++x) {
            double u = sr.x + (x + 0.5 - dr.x) * du;
            if (u >= from.x && u < from.x + from.w)
                cols[ncols++] = bilinear_column(x - to.x, u, from);
        }
        if (!ncols) return;
    }
    for (int32_t y = to.y; y < to.y + to.h; ++y) {
        double v = sr.y + (y + 0.5 - dr.y) * dv;
        if (v < from.y || v >= from.y + from.h) continue;
        double sample_y = fmax(from.y, v - 0.5);
        int32_t y0 = (int32_t)sample_y;
        int32_t y1 = y0 + (y0 + 1 < from.y + from.h);
        uint32_t fy = (uint32_t)((sample_y - y0) * 256.0 + 0.5);
        const uint8_t *row0 = pixel(src, 0, y0);
        const uint8_t *row1 = pixel(src, 0, y1);
        uint8_t *out = pixel(dst, to.x, y);
        if (cached) {
            for (int32_t i = 0; i < ncols; ++i)
                blit_bilinear_pixel(out + (size_t)cols[i].x_dst_off * 4, row0, row1,
                                    cols[i], fy, tint, white);
        } else {
            for (int32_t x = to.x; x < to.x + to.w; ++x, out += 4) {
                double u = sr.x + (x + 0.5 - dr.x) * du;
                if (u < from.x || u >= from.x + from.w) continue;
                blit_bilinear_pixel(out, row0, row1, bilinear_column(x - to.x, u, from),
                                    fy, tint, white);
            }
        }
    }
}

void aow_soft_blit_clipped(aow_surface_t *dst, const aow_surface_t *src, aow_rect_t sr,
                           aow_rect_t dr, aow_rect_t clip, aow_color_t tint, aow_scale_filter_t filter)
{
    if (!valid(dst) || !valid(src) || !tint.a || dr.w <= 0 || dr.h <= 0) return;
    aow_rect_t from = intersect(bounds(src), sr);
    aow_rect_t to = intersect(intersect(bounds(dst), clip), dr);
    if (!from.w || !to.w) return;
    bool white = tint.r == 255 && tint.g == 255 && tint.b == 255 && tint.a == 255;
    bool linear = filter == AOW_FILTER_BILINEAR && (sr.w != dr.w || sr.h != dr.h);
    if (linear) {
        blit_bilinear(dst, src, sr, dr, from, to, tint, white);
        return;
    }
    if (sr.w == dr.w && sr.h == dr.h) {
        int64_t x0 = to.x, y0 = to.y, x1 = x0 + to.w, y1 = y0 + to.h;
        int64_t left = (int64_t)from.x - sr.x + dr.x;
        int64_t top = (int64_t)from.y - sr.y + dr.y;
        if (x0 < left) x0 = left;
        if (y0 < top) y0 = top;
        if (x1 > left + from.w) x1 = left + from.w;
        if (y1 > top + from.h) y1 = top + from.h;
        if (x0 >= x1 || y0 >= y1) return;
        int32_t sx0 = (int32_t)((int64_t)sr.x + x0 - dr.x);
        int32_t sy0 = (int32_t)((int64_t)sr.y + y0 - dr.y);
        for (int64_t y = 0; y < y1 - y0; ++y) {
            const uint8_t *sp = pixel(src, sx0, (int32_t)(sy0 + y));
            uint8_t *dp = pixel(dst, (int32_t)x0, (int32_t)(y0 + y));
            if (white) {
                for (int64_t x = x0; x < x1; ++x, sp += 4, dp += 4)
                    blit_nearest_pixel(dp, sp, tint, true);
            } else {
                for (int64_t x = x0; x < x1; ++x, sp += 4, dp += 4)
                    blit_nearest_pixel(dp, sp, tint, false);
            }
        }
        return;
    }
    /* These bounds also keep the fixed-point endpoint arithmetic in int64_t. */
    if (sr.w <= 32767 && sr.h <= 32767 &&
        dr.w <= 32767 && dr.h <= 32767) {
        int64_t dxden = (int64_t)dr.w * 2, dyden = (int64_t)dr.h * 2;
        int64_t unum = (2 * ((int64_t)to.x - dr.x) + 1) * sr.w * 65536;
        int64_t vnum = (2 * ((int64_t)to.y - dr.y) + 1) * sr.h * 65536;
        int64_t du = ((int64_t)sr.w << 16) / dr.w;
        int64_t dv = ((int64_t)sr.h << 16) / dr.h;
        int64_t ur = ((int64_t)sr.w << 17) % dxden;
        int64_t vr = ((int64_t)sr.h << 17) % dyden;
        int64_t u = (int64_t)sr.x * 65536 + unum / dxden, rem = unum % dxden;
        int64_t v = (int64_t)sr.y * 65536 + vnum / dyden, vrem = vnum % dyden;
        int64_t x_begin = 0;
        /* The DDA is monotone, so the valid samples form a single span. */
        for (; x_begin < to.w && u < (int64_t)from.x * 65536; ++x_begin)
            advance_sample(&u, &rem, du, ur, dxden);
        int64_t ubase = u, rbase = rem;
        int64_t x_end = x_begin;
        for (; x_end < to.w && (u >> 16) < (int64_t)from.x + from.w; ++x_end)
            advance_sample(&u, &rem, du, ur, dxden);
        if (x_begin >= x_end) return;
        int64_t x_count = x_end - x_begin;
        uint32_t sx_off[2048];
        bool cached = x_count <= 2048 && src->width <= UINT32_MAX / 4u;
        if (cached) {
            u = ubase;
            rem = rbase;
            for (int64_t x = 0; x < x_count; ++x) {
                sx_off[x] = (uint32_t)(u >> 16) * 4u;
                advance_sample(&u, &rem, du, ur, dxden);
            }
        }
        for (int64_t y = to.y; y < (int64_t)to.y + to.h; ++y) {
            int64_t sy = v / 65536;
            if (v >= (int64_t)from.y * 65536 && sy < (int64_t)from.y + from.h) {
                const uint8_t *src_row = pixel(src, 0, (int32_t)sy);
                uint8_t *dp = pixel(dst, (int32_t)(to.x + x_begin), (int32_t)y);
                if (cached && white) {
                    for (int64_t x = 0; x < x_count; ++x, dp += 4)
                        blit_nearest_pixel(dp, src_row + sx_off[x], tint, true);
                } else if (cached) {
                    for (int64_t x = 0; x < x_count; ++x, dp += 4)
                        blit_nearest_pixel(dp, src_row + sx_off[x], tint, false);
                } else {
                    u = ubase;
                    rem = rbase;
                    for (int64_t x = x_begin; x < x_end; ++x, dp += 4) {
                        blit_nearest_pixel(dp, src_row + (size_t)(u >> 16) * 4, tint, white);
                        advance_sample(&u, &rem, du, ur, dxden);
                    }
                }
            }
            advance_sample(&v, &vrem, dv, vr, dyden);
        }
        return;
    }
    double du = (double)sr.w / dr.w, dv = (double)sr.h / dr.h;
    for (int32_t y = to.y; y < to.y + to.h; ++y) {
        double v = sr.y + (y + 0.5 - dr.y) * dv;
        if (v < from.y || v >= from.y + from.h) continue;
        uint8_t *out = pixel(dst, to.x, y);
        for (int32_t x = to.x; x < to.x + to.w; ++x, out += 4) {
            double u = sr.x + (x + 0.5 - dr.x) * du;
            if (u < from.x || u >= from.x + from.w) continue;
            blit_nearest_pixel(out, pixel(src, (int32_t)u, (int32_t)v), tint, white);
        }
    }
}

void aow_soft_blit(aow_surface_t *dst, const aow_surface_t *src, aow_rect_t sr,
                   aow_rect_t dr, aow_color_t tint, aow_scale_filter_t filter)
{
    aow_soft_blit_clipped(dst, src, sr, dr, dr, tint, filter);
}

/* Eight rows per ASCII cell, most significant bit at the left. */
static const uint8_t glyphs[95][8] = {
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0}, /*   */
    {0x10, 0x10, 0x10, 0x10, 0x10, 0x00, 0x10, 0}, /* ! */
    {0x28, 0x28, 0x00, 0x00, 0x00, 0x00, 0x00, 0}, /* " */
    {0x28, 0x28, 0x7c, 0x28, 0x28, 0x7c, 0x28, 0}, /* # */
    {0x10, 0x3c, 0x50, 0x38, 0x14, 0x78, 0x10, 0}, /* $ */
    {0x44, 0x04, 0x08, 0x10, 0x20, 0x40, 0x44, 0}, /* % */
    {0x30, 0x28, 0x20, 0x30, 0x54, 0x48, 0x38, 0}, /* & */
    {0x10, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0}, /* ' */
    {0x08, 0x10, 0x20, 0x20, 0x20, 0x10, 0x08, 0}, /* ( */
    {0x20, 0x10, 0x08, 0x08, 0x08, 0x10, 0x20, 0}, /* ) */
    {0x00, 0x54, 0x28, 0x38, 0x28, 0x54, 0x00, 0}, /* * */
    {0x00, 0x00, 0x10, 0x7c, 0x10, 0x00, 0x00, 0}, /* + */
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x20, 0}, /* , */
    {0x00, 0x00, 0x00, 0x7c, 0x00, 0x00, 0x00, 0}, /* - */
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0}, /* . */
    {0x04, 0x04, 0x08, 0x10, 0x10, 0x20, 0x40, 0}, /* / */
    {0x38, 0x44, 0x4c, 0x54, 0x64, 0x44, 0x38, 0}, /* 0 */
    {0x10, 0x30, 0x10, 0x10, 0x10, 0x10, 0x38, 0}, /* 1 */
    {0x38, 0x44, 0x04, 0x08, 0x10, 0x20, 0x7c, 0}, /* 2 */
    {0x78, 0x04, 0x04, 0x38, 0x04, 0x04, 0x78, 0}, /* 3 */
    {0x08, 0x18, 0x28, 0x48, 0x7c, 0x08, 0x08, 0}, /* 4 */
    {0x7c, 0x40, 0x40, 0x78, 0x04, 0x04, 0x78, 0}, /* 5 */
    {0x18, 0x20, 0x40, 0x78, 0x44, 0x44, 0x38, 0}, /* 6 */
    {0x7c, 0x04, 0x08, 0x10, 0x20, 0x20, 0x20, 0}, /* 7 */
    {0x38, 0x44, 0x44, 0x38, 0x44, 0x44, 0x38, 0}, /* 8 */
    {0x38, 0x44, 0x44, 0x3c, 0x04, 0x08, 0x30, 0}, /* 9 */
    {0x00, 0x00, 0x10, 0x00, 0x00, 0x10, 0x00, 0}, /* : */
    {0x00, 0x00, 0x10, 0x00, 0x00, 0x10, 0x20, 0}, /* ; */
    {0x08, 0x10, 0x20, 0x40, 0x20, 0x10, 0x08, 0}, /* < */
    {0x00, 0x00, 0x7c, 0x00, 0x7c, 0x00, 0x00, 0}, /* = */
    {0x20, 0x10, 0x08, 0x04, 0x08, 0x10, 0x20, 0}, /* > */
    {0x38, 0x44, 0x04, 0x08, 0x10, 0x00, 0x10, 0}, /* ? */
    {0x38, 0x44, 0x54, 0x5c, 0x58, 0x40, 0x38, 0}, /* @ */
    {0x38, 0x44, 0x44, 0x7c, 0x44, 0x44, 0x44, 0}, /* A */
    {0x78, 0x44, 0x44, 0x78, 0x44, 0x44, 0x78, 0}, /* B */
    {0x38, 0x40, 0x40, 0x40, 0x40, 0x40, 0x38, 0}, /* C */
    {0x78, 0x44, 0x44, 0x44, 0x44, 0x44, 0x78, 0}, /* D */
    {0x7c, 0x40, 0x40, 0x78, 0x40, 0x40, 0x7c, 0}, /* E */
    {0x7c, 0x40, 0x40, 0x78, 0x40, 0x40, 0x40, 0}, /* F */
    {0x38, 0x40, 0x40, 0x5c, 0x44, 0x44, 0x38, 0}, /* G */
    {0x44, 0x44, 0x44, 0x7c, 0x44, 0x44, 0x44, 0}, /* H */
    {0x38, 0x10, 0x10, 0x10, 0x10, 0x10, 0x38, 0}, /* I */
    {0x1c, 0x08, 0x08, 0x08, 0x08, 0x48, 0x30, 0}, /* J */
    {0x44, 0x48, 0x50, 0x60, 0x50, 0x48, 0x44, 0}, /* K */
    {0x40, 0x40, 0x40, 0x40, 0x40, 0x40, 0x7c, 0}, /* L */
    {0x44, 0x6c, 0x54, 0x54, 0x44, 0x44, 0x44, 0}, /* M */
    {0x44, 0x64, 0x54, 0x4c, 0x44, 0x44, 0x44, 0}, /* N */
    {0x38, 0x44, 0x44, 0x44, 0x44, 0x44, 0x38, 0}, /* O */
    {0x78, 0x44, 0x44, 0x78, 0x40, 0x40, 0x40, 0}, /* P */
    {0x38, 0x44, 0x44, 0x44, 0x54, 0x48, 0x34, 0}, /* Q */
    {0x78, 0x44, 0x44, 0x78, 0x50, 0x48, 0x44, 0}, /* R */
    {0x3c, 0x40, 0x40, 0x38, 0x04, 0x04, 0x78, 0}, /* S */
    {0x7c, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0}, /* T */
    {0x44, 0x44, 0x44, 0x44, 0x44, 0x44, 0x38, 0}, /* U */
    {0x44, 0x44, 0x44, 0x44, 0x44, 0x28, 0x10, 0}, /* V */
    {0x44, 0x44, 0x44, 0x54, 0x54, 0x54, 0x28, 0}, /* W */
    {0x44, 0x44, 0x28, 0x10, 0x28, 0x44, 0x44, 0}, /* X */
    {0x44, 0x44, 0x28, 0x10, 0x10, 0x10, 0x10, 0}, /* Y */
    {0x7c, 0x04, 0x08, 0x10, 0x20, 0x40, 0x7c, 0}, /* Z */
    {0x38, 0x20, 0x20, 0x20, 0x20, 0x20, 0x38, 0}, /* [ */
    {0x40, 0x40, 0x20, 0x10, 0x10, 0x08, 0x04, 0}, /* \ */
    {0x38, 0x08, 0x08, 0x08, 0x08, 0x08, 0x38, 0}, /* ] */
    {0x10, 0x28, 0x44, 0x00, 0x00, 0x00, 0x00, 0}, /* ^ */
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x7c, 0}, /* _ */
    {0x20, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0}, /* ` */
    {0x00, 0x00, 0x38, 0x04, 0x3c, 0x44, 0x3c, 0}, /* a */
    {0x40, 0x40, 0x78, 0x44, 0x44, 0x44, 0x78, 0}, /* b */
    {0x00, 0x00, 0x3c, 0x40, 0x40, 0x40, 0x3c, 0}, /* c */
    {0x04, 0x04, 0x3c, 0x44, 0x44, 0x44, 0x3c, 0}, /* d */
    {0x00, 0x00, 0x38, 0x44, 0x7c, 0x40, 0x38, 0}, /* e */
    {0x0c, 0x10, 0x20, 0x78, 0x20, 0x20, 0x20, 0}, /* f */
    {0x00, 0x00, 0x3c, 0x44, 0x44, 0x3c, 0x38, 0}, /* g */
    {0x40, 0x40, 0x78, 0x44, 0x44, 0x44, 0x44, 0}, /* h */
    {0x10, 0x00, 0x30, 0x10, 0x10, 0x10, 0x38, 0}, /* i */
    {0x08, 0x00, 0x18, 0x08, 0x08, 0x08, 0x30, 0}, /* j */
    {0x40, 0x40, 0x48, 0x50, 0x60, 0x30, 0x48, 0}, /* k */
    {0x30, 0x10, 0x10, 0x10, 0x10, 0x10, 0x38, 0}, /* l */
    {0x00, 0x00, 0x68, 0x54, 0x54, 0x54, 0x54, 0}, /* m */
    {0x00, 0x00, 0x78, 0x44, 0x44, 0x44, 0x44, 0}, /* n */
    {0x00, 0x00, 0x38, 0x44, 0x44, 0x44, 0x38, 0}, /* o */
    {0x00, 0x00, 0x78, 0x44, 0x44, 0x78, 0x40, 0}, /* p */
    {0x00, 0x00, 0x3c, 0x44, 0x44, 0x3c, 0x04, 0}, /* q */
    {0x00, 0x00, 0x58, 0x64, 0x40, 0x40, 0x40, 0}, /* r */
    {0x00, 0x00, 0x3c, 0x40, 0x38, 0x04, 0x78, 0}, /* s */
    {0x20, 0x20, 0x78, 0x20, 0x20, 0x20, 0x18, 0}, /* t */
    {0x00, 0x00, 0x44, 0x44, 0x44, 0x4c, 0x3c, 0}, /* u */
    {0x00, 0x00, 0x44, 0x44, 0x44, 0x28, 0x10, 0}, /* v */
    {0x00, 0x00, 0x44, 0x44, 0x54, 0x54, 0x28, 0}, /* w */
    {0x00, 0x00, 0x44, 0x28, 0x10, 0x28, 0x44, 0}, /* x */
    {0x00, 0x00, 0x44, 0x44, 0x44, 0x3c, 0x38, 0}, /* y */
    {0x00, 0x00, 0x7c, 0x08, 0x10, 0x20, 0x7c, 0}, /* z */
    {0x0c, 0x10, 0x10, 0x20, 0x10, 0x10, 0x0c, 0}, /* { */
    {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0}, /* | */
    {0x60, 0x10, 0x10, 0x08, 0x10, 0x10, 0x60, 0}, /* } */
    {0x00, 0x24, 0x58, 0x00, 0x00, 0x00, 0x00, 0}, /* ~ */
};

void aow_soft_draw_text_builtin(aow_surface_t *dst, const char *text, int32_t x, int32_t y,
                                int percent, aow_color_t color)
{
    if (!valid(dst) || !text || !color.a) return;
    int size = aow_ui_scale_px(8, aow_ui_scale_clamp(percent));
    int64_t left = x, top = y;
    for (; *text && top < dst->height; ++text) {
        unsigned ch = (unsigned char)*text;
        if (ch == '\n') {
            top += size;
            left = x;
            continue;
        }
        if (left >= dst->width) continue;
        if (ch < 32 || ch > 126) ch = '?';
        for (int j = 0; j < size; ++j) {
            if (top + j < 0 || top + j >= dst->height) continue;
            uint8_t bits = glyphs[ch - 32][(j * 8 + 4) / size];
            for (int i = 0; i < size; ++i) {
                if (left + i < 0 || left + i >= dst->width) continue;
                if (bits & (0x80u >> ((i * 8 + 4) / size)))
                    blend(pixel(dst, (int32_t)(left + i), (int32_t)(top + j)), color);
            }
        }
        left += size;
    }
}

void aow_soft_draw_text_ilb(aow_surface_t *dst, const aow_ilb_t *font, const char *text,
                            int32_t x, int32_t y, int percent, aow_color_t tint)
{
    if (!valid(dst) || !text || !*text || !tint.a) return;
    percent = aow_ui_scale_clamp(percent);
    if (font && font->font_cache) {
        int64_t raw_x = 0;
        while (*text) {
            const aow_ilb_glyph_t *g = &font->font_cache->glyphs[(unsigned char)*text++];
            int32_t left = aow_ui_scale_px((int32_t)raw_x, percent);
            raw_x += g->advance;
            if (raw_x > INT32_MAX) break;
            if (g->present && g->rgba) {
                aow_surface_t glyph = {g->rgba, g->width, g->height, (size_t)g->width * 4, false};
                aow_rect_t dr = {x + left, y, aow_ui_scale_px((int32_t)raw_x, percent) - left,
                                 aow_ui_scale_px((int32_t)g->height, percent)};
                aow_soft_blit(dst, &glyph, bounds(&glyph), dr, tint,
                              AOW_FILTER_NEAREST);
            }
        }
        return;
    }
    uint32_t w, h = font && font->slots && font->slot_count ? aow_ilb_font_line_height(font) : 0;
    aow_surface_t tmp = {0};
    if (!h || !aow_ilb_font_measure(font, text, 0, AOW_ILB_FONT_NORMAL, &w) ||
        !aow_soft_create(&tmp, w, h)) {
        aow_soft_draw_text_builtin(dst, text, x, y, percent, tint);
        return;
    }
    if (aow_ilb_font_draw_rgba(font, text, 0, AOW_ILB_FONT_NORMAL, tmp.rgba, w, h, tmp.stride, 0, 0)) {
        bool monochrome = true;
        for (uint32_t i = 0; i < font->slot_count; ++i) {
            const aow_ilb_slot_t *slot = &font->slots[i];
            if (slot->alias_index != AOW_ILB_NO_ALIAS ||
                !slot->image.width || !slot->image.height) continue;
            aow_ilb_class_t cls = slot->image.class_id;
            if (cls != AOW_ILB_CLASS_MASK && cls != AOW_ILB_CLASS_SHADOW &&
                cls != AOW_ILB_CLASS_PICTURE8 && cls != AOW_ILB_CLASS_RLE8) {
                monochrome = false;
                break;
            }
        }
        for (uint32_t row = 0; monochrome && row < h; ++row) {
            uint8_t *p = tmp.rgba + row * tmp.stride;
            for (uint32_t col = 0; col < w; ++col, p += 4) {
                if (!p[3]) continue;
                uint8_t luma = p[0] > p[1] ? p[0] : p[1];
                if (p[2] > luma) luma = p[2];
                if (luma) p[0] = p[1] = p[2] = (uint8_t)(luma < 160 ? 180 + luma / 3 : 255);
            }
        }
        aow_rect_t dr = {x, y, aow_ui_scale_px(w, percent), aow_ui_scale_px(h, percent)};
        aow_soft_blit(dst, &tmp, bounds(&tmp), dr, tint,
                      AOW_FILTER_NEAREST);
    } else {
        aow_soft_draw_text_builtin(dst, text, x, y, percent, tint);
    }
    aow_soft_destroy(&tmp);
}

static uint8_t clamp_u8(int32_t v)
{
    return (uint8_t)(v <= 0 ? 0 : v >= 255 ? 255 : v);
}

/* Division rounded down, including for negative detail values. */
static int32_t floor_q10(int32_t v)
{
    return v >= 0 ? v / 1024 : -(((-v) + 1023) / 1024);
}

static void composite_row(uint8_t *p, uint32_t width, bool odd_row)
{
    const int32_t warm[] = {1075, 1024, 942};
    int32_t scan = odd_row ? 922 : 1024;
    uint8_t left[3];
    memcpy(left, p, 3);
    for (uint32_t x = 0; x < width; ++x, p += 4) {
        const uint8_t *right = x + 1 < width ? p + 4 : p;
        int32_t blur[3];
        int64_t detail_num = 0;
        const int32_t luma[] = {306, 601, 117};
        for (int k = 0; k < 3; ++k) {
            int32_t blur4 = left[k] + 2 * p[k] + right[k];
            blur[k] = (blur4 + 2) >> 2;
            detail_num += (int64_t)luma[k] * (4 * p[k] - blur4);
            left[k] = p[k];
        }
        int64_t scaled_detail = detail_num * 717;
        int32_t d = (int32_t)((scaled_detail + (scaled_detail >= 0 ? 2097152 : -2097152)) / 4194304);
        for (int k = 0; k < 3; ++k) {
            int32_t bloom = (blur[k] * blur[k] * 123) >> 18;
            int32_t gain = (warm[k] * scan + 512) >> 10;
            p[k] = clamp_u8(floor_q10((blur[k] + d + bloom) * gain + 512));
        }
    }
}

void aow_soft_apply_postfx(aow_surface_t *dst, aow_crt_mode_t mode)
{
    if (mode == AOW_CRT_NONE || !valid(dst)) return;
    for (uint32_t y = 0; y < dst->height; ++y) {
        uint8_t *p = pixel(dst, 0, y);
        uint32_t row = dst->height - 1 - y; /* GL fragment coordinates start at the bottom. */
        if (mode == AOW_CRT_COMPOSITE) {
            composite_row(p, dst->width, (row & 1) != 0);
            continue;
        }
        if (mode == AOW_CRT_LCD_SUBPIXEL) {
            uint16_t gain_lut[3][3];
            int32_t row_gain = row % 3 == 2 ? 799 : 1024;
            for (unsigned s = 0; s < 3; ++s) {
                int32_t stripe_gain = s == 2 ? 963 : 1024;
                for (unsigned k = 0; k < 3; ++k)
                    gain_lut[s][k] = (uint16_t)(((int64_t)row_gain * stripe_gain *
                                                  (s == k ? 1280 : 717) + (1 << 19)) >> 20);
            }
            for (uint32_t x = 0; x < dst->width; ++x, p += 4) {
                const uint16_t *gain = gain_lut[x % 3];
                for (unsigned k = 0; k < 3; ++k)
                    p[k] = clamp_u8((p[k] * gain[k] + 512) >> 10);
            }
            continue;
        }
        if (mode != AOW_CRT_APERTURE) return;
        int32_t row_gain = row & 1 ? 840 : 1024;
        int64_t dy = (((int64_t)2 * y + 1 - dst->height) * 65536) / dst->height;
        int64_t dy2 = (dy * dy) >> 16;
        for (uint32_t x = 0; x < dst->width; ++x, p += 4) {
            unsigned stripe = x % 3;
            int64_t dx = (((int64_t)2 * x + 1 - dst->width) * 65536) / dst->width;
            int64_t dx2 = (dx * dx) >> 16;
            int32_t vignette = 65536 - (int32_t)(((dx2 + dy2) * 3932) >> 16);
            int32_t gain = (int32_t)((row_gain * (int64_t)vignette + 32768) >> 16);
            for (unsigned k = 0; k < 3; ++k)
                p[k] = clamp_u8((int32_t)(((int64_t)p[k] * gain *
                                            (stripe == k ? 1167 : 840) + (1 << 19)) >> 20));
        }
    }
}
