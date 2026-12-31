/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui/aow_ui.h"
#include "core/aow_core.h"
#include <SDL.h>
#include <stdio.h>
#include <string.h>

static const aow_color_t gold = {225, 187, 105, 255};
static const aow_color_t ink = {246, 235, 201, 255};
static const aow_color_t dark = {31, 32, 39, 255};
static const aow_color_t active = {80, 68, 51, 255};

static int bound(int64_t v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : (int)v;
}

static bool inside(aow_rect_t r, int x, int y)
{
    return x >= r.x && y >= r.y && (int64_t)x - r.x < r.w && (int64_t)y - r.y < r.h;
}

static bool hover(const aow_ui_ctx_t *c, aow_rect_t r)
{
    return c->mouse_valid && inside(r, c->mouse_x, c->mouse_y);
}

static bool paint(const aow_ui_ctx_t *c)
{
    return c && c->drawing && c->renderer;
}

static bool live(const aow_ui_ctx_t *c)
{
    return c->interactive && !c->modal_open;
}

static void pointer_at(aow_ui_ctx_t *c, int x, int y)
{
    c->mouse_valid = true;
    c->mouse_x = x;
    c->mouse_y = y;
}

void aow_ui_ctx_action(aow_ui_ctx_t *c, const aow_input_action_t *a)
{
    if (!c || !a) return;
    switch (a->type) {
    case AOW_INPUT_ACTION_SELECT_OR_MOVE:
        pointer_at(c, a->x, a->y);
        c->click_x = a->x;
        c->click_y = a->y;
        c->clicked = true;
        c->touch_tap = a->source == AOW_INPUT_SOURCE_TOUCH;
        return;
    case AOW_INPUT_ACTION_CONFIRM: c->confirm = true; break;
    case AOW_INPUT_ACTION_INSPECT_OR_CONTEXT:
    case AOW_INPUT_ACTION_CANCEL_OR_MENU:
    case AOW_INPUT_ACTION_PAUSE_MENU: c->cancel = true; break;
    case AOW_INPUT_ACTION_NAV_UP:
    case AOW_INPUT_ACTION_CYCLE_PREV: c->direction_y = -1; break;
    case AOW_INPUT_ACTION_NAV_DOWN:
    case AOW_INPUT_ACTION_CYCLE_NEXT: c->direction_y = 1; break;
    case AOW_INPUT_ACTION_NAV_LEFT: c->direction_x = -1; break;
    case AOW_INPUT_ACTION_NAV_RIGHT: c->direction_x = 1; break;
    default: return;
    }
    c->mouse_valid = false;
}

/* Only append complete UTF-8 characters. */
static size_t append_text(char *dst, size_t cap, const char *src)
{
    size_t used = strlen(dst), n = strlen(src);
    if (used >= cap) return 0;
    if (n >= cap - used) {
        n = cap - used - 1;
        while (n && ((unsigned char)src[n] & 0xc0) == 0x80) --n;
    }
    memcpy(dst + used, src, n);
    dst[used + n] = 0;
    return n;
}

bool aow_ui_ctx_event(aow_ui_ctx_t *c, const union SDL_Event *e)
{
    if (!c || !e) return false;
    switch (e->type) {
    case SDL_MOUSEMOTION:
        pointer_at(c, e->motion.x, e->motion.y);
        break;
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
        if (e->type == SDL_MOUSEBUTTONDOWN && e->button.button == SDL_BUTTON_RIGHT) {
            c->right_clicked = true;
            pointer_at(c, e->button.x, e->button.y);
            c->right_x = c->mouse_x; c->right_y = c->mouse_y;
            return true;
        }
        if (e->button.button != SDL_BUTTON_LEFT) return false;
        pointer_at(c, e->button.x, e->button.y);
        c->down = e->type == SDL_MOUSEBUTTONDOWN;
        c->drag_item = -1;
        if (c->down) {
            c->click_x = c->mouse_x;
            c->click_y = c->mouse_y;
        }
        break;
    case SDL_MOUSEWHEEL:
        c->wheel = bound(c->wheel + (int64_t)e->wheel.y *
                         (e->wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1 : 1),
                         INT32_MIN, INT32_MAX);
        break;
    case SDL_TEXTINPUT:
        append_text(c->text_input, sizeof c->text_input, e->text.text);
        break;
    case SDL_KEYDOWN:
        if (e->key.keysym.sym != SDLK_BACKSPACE) return false;
        c->backspace = true;
        break;
    case SDL_WINDOWEVENT:
        if (e->window.event != SDL_WINDOWEVENT_FOCUS_LOST) return false;
        c->mouse_valid = c->down = false;
        c->drag_item = -1;
        break;
    default: return false;
    }
    return true;
}

void aow_ui_ctx_begin(aow_ui_ctx_t *c, aow_renderer_t *r, int scale, const aow_ilb_t *font)
{
    c->renderer = r;
    c->font = font;
    c->ui_scale = aow_ui_scale_clamp(scale);
    c->drawing = r != NULL;
    c->interactive = true;
    c->item_count = 0;
    c->tooltip[0] = 0;
    if (!c->down) c->drag_item = -1;
}

void aow_ui_ctx_end(aow_ui_ctx_t *c)
{
    if (!c->interactive) return;
    if (!c->modal_open) {
        c->previous_items = c->item_count;
        if (c->focus >= c->item_count || c->focus < 0) c->focus = 0;
    }
    c->clicked = c->touch_tap = c->confirm = c->cancel = c->backspace = false;
    c->right_clicked = false;
    c->direction_x = c->direction_y = c->wheel = 0;
    memset(c->text_input, 0, sizeof c->text_input);
}

int32_t aow_ui_scaled(const aow_ui_ctx_t *c, int32_t px)
{
    return aow_ui_scale_px(px, c->ui_scale);
}

void aow_ui_draw_panel(aow_ui_ctx_t *c, aow_rect_t r, aow_color_t color)
{
    if (!paint(c) || r.w <= 0 || r.h <= 0) return;
    aow_renderer_fill_rect(c->renderer, r, color);
    aow_soft_stroke_rect(&c->renderer->framebuffer, r, gold);
}

void aow_ui_draw_text(aow_ui_ctx_t *c, int32_t x, int32_t y, const char *s, aow_color_t color)
{
    if (!paint(c) || !s) return;
    aow_surface_t *dst = &c->renderer->framebuffer;
    if (c->font) aow_soft_draw_text_ilb(dst, c->font, s, x, y, c->ui_scale, color);
    else aow_soft_draw_text_builtin(dst, s, x, y, c->ui_scale, color);
}

int32_t aow_ui_measure_text(const aow_ui_ctx_t *c, const aow_ilb_t *font, const char *s)
{
    if (!c || !s) return 0;
    font = font ? font : c->font;
    uint32_t width = 0;
    if (font && aow_ilb_font_measure(font, s, 0, AOW_ILB_FONT_NORMAL, &width))
        return aow_ui_scaled(c, (int32_t)width);
    size_t len = strlen(s);
    return aow_ui_scaled(c, (int32_t)(len > INT32_MAX / 8 ? INT32_MAX : len * 8));
}

void aow_ui_draw_text_shadowed(aow_ui_ctx_t *c, const aow_ilb_t *font,
                               int32_t x, int32_t y, const char *s, aow_color_t color)
{
    if (!paint(c) || !s) return;
    font = font ? font : c->font;
    aow_surface_t *dst = &c->renderer->framebuffer;
    if (299 * color.r + 587 * color.g + 114 * color.b > 90000) {
        aow_color_t shadow = {0, 0, 0, 200};
        if (font) aow_soft_draw_text_ilb(dst, font, s, x + 1, y + 1, c->ui_scale, shadow);
        else aow_soft_draw_text_builtin(dst, s, x + 1, y + 1, c->ui_scale, shadow);
    }
    if (font) aow_soft_draw_text_ilb(dst, font, s, x, y, c->ui_scale, color);
    else aow_soft_draw_text_builtin(dst, s, x, y, c->ui_scale, color);
}

void aow_ui_draw_label(aow_ui_ctx_t *c, aow_rect_t r, const char *s, aow_color_t color)
{
    if (!paint(c) || !s) return;
    int pad = aow_ui_scaled(c, 5), available = r.w - 2 * pad;
    if (available <= 0) return;
    char line[512] = {0};
    size_t used = 0;
    while (*s) {
        size_t n = 1;
        unsigned char ch = (unsigned char)*s;
        if ((ch & 0xe0) == 0xc0) n = 2;
        else if ((ch & 0xf0) == 0xe0) n = 3;
        else if ((ch & 0xf8) == 0xf0) n = 4;
        size_t i = 1;
        while (i < n && s[i] && ((unsigned char)s[i] & 0xc0) == 0x80) ++i;
        if (i != n || used + n >= sizeof line) break;
        memcpy(line + used, s, n);
        line[used + n] = '\0';
        if (aow_ui_measure_text(c, NULL, line) > available) { line[used] = '\0'; break; }
        used += n;
        s += n;
    }
    uint32_t height = c->font ? aow_ilb_font_line_height(c->font) : 0;
    if (!height) height = 10;
    aow_ui_draw_text_shadowed(c, NULL, r.x + pad,
                              r.y + (r.h - aow_ui_scaled(c, (int32_t)height)) / 2, line, color);
}

void aow_ui_draw_banner(aow_ui_ctx_t *c, aow_rect_t r, const char *title)
{
    aow_ui_draw_panel(c, r, dark);
    aow_ui_draw_label(c, r, title, gold);
}

void aow_ui_draw_backdrop(aow_ui_ctx_t *c, aow_ui_asset_t *a, aow_rect_t r)
{
    if (!paint(c)) return;
    aow_renderer_t *renderer = c->renderer;
    aow_sprite_t *sprite = a && a->loaded ?
        aow_sprite_cache_load_ilb_slot(&renderer->cache, &a->library, a->sprite_key, a->slot) : NULL;
    if (sprite) aow_renderer_draw_sprite(renderer, sprite, r, (aow_color_t){255,255,255,255});
    else aow_renderer_fill_rect(renderer, r, dark);
}

bool aow_ui_draw_asset_slot(aow_ui_ctx_t *ctx, aow_ui_asset_t *asset, uint32_t slot, aow_rect_t dst)
{
    if (!paint(ctx) || !asset || !asset->loaded || dst.w <= 0 || dst.h <= 0) return false;
    char prefix[80];
    snprintf(prefix, sizeof prefix, "ui-%s", asset->sprite_key);
    aow_sprite_t *sp = aow_sprite_cache_load_ilb_slot(&ctx->renderer->cache, &asset->library, prefix, slot);
    if (!sp) return false;
    aow_renderer_draw_sprite(ctx->renderer, sp, dst, (aow_color_t){255,255,255,255});
    return true;
}

bool aow_ui_draw_cursor(aow_ui_ctx_t *ctx, aow_ui_asset_t *cursors, aow_ui_cursor_t cursor)
{
    /* Retail Images/Cursors.ilb slots (49x49/56x55 centered hotspot) */
    static const uint32_t slots[] = {0, 64, 50, 62, 65, 80, 52, 66, 68, 67, 69};
    if (!paint(ctx) || !ctx->mouse_valid || !cursors || !cursors->loaded) return false;
    uint32_t index = (unsigned)cursor < sizeof slots / sizeof slots[0] ? slots[cursor] : 0;
    if (cursor == AOW_CURSOR_ATTACK)
        index = 49u + (uint32_t)((ctx->renderer->telemetry.frame_count / 6u) % 3u);
    else if (cursor == AOW_CURSOR_RANGED)
        index = 80u + (uint32_t)((ctx->renderer->telemetry.frame_count / 5u) % 4u);
    else if (cursor == AOW_CURSOR_SPELL)
        index = 52u + (uint32_t)((ctx->renderer->telemetry.frame_count / 5u) % 4u);
    char prefix[80];
    snprintf(prefix, sizeof prefix, "ui-%s", cursors->sprite_key);
    aow_sprite_t *sp = aow_sprite_cache_load_ilb_slot(&ctx->renderer->cache, &cursors->library, prefix, index);
    if (!sp && index) {
        index = 0;
        sp = aow_sprite_cache_load_ilb_slot(&ctx->renderer->cache, &cursors->library, prefix, index);
    }
    if (!sp) return false;
    const aow_ilb_slot_t *slot = aow_ilb_resolve_slot(&cursors->library, index);
    int x = (int)sp->surface.width / 2;
    int y = (int)sp->surface.height / 2;
    if (slot && (slot->image.shift_x || slot->image.shift_y)) {
        x = slot->image.shift_x;
        y = slot->image.shift_y;
    }
    aow_renderer_draw_sprite(ctx->renderer, sp,
        (aow_rect_t){ctx->mouse_x-x, ctx->mouse_y-y, (int)sp->surface.width, (int)sp->surface.height},
        (aow_color_t){255,255,255,255});
    return true;
}

bool aow_ui_draw_asset_slot_crop(aow_ui_ctx_t *ctx, aow_ui_asset_t *asset, uint32_t slot,
                                 aow_rect_t src_crop, aow_rect_t dst)
{
    if (!paint(ctx) || !asset || !asset->loaded || dst.w <= 0 || dst.h <= 0) return false;
    char prefix[80];
    snprintf(prefix, sizeof prefix, "ui-%s", asset->sprite_key);
    aow_sprite_t *sp = aow_sprite_cache_load_ilb_slot(&ctx->renderer->cache, &asset->library, prefix, slot);
    if (!sp || !sp->surface.rgba || !sp->surface.width || !sp->surface.height) return false;
    int64_t x0 = src_crop.x, y0 = src_crop.y;
    int64_t x1 = x0 + src_crop.w, y1 = y0 + src_crop.h;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > sp->surface.width) x1 = sp->surface.width;
    if (y1 > sp->surface.height) y1 = sp->surface.height;
    if (x1 <= x0 || y1 <= y0) return false;
    aow_surface_t sub = sp->surface;
    sub.rgba += (size_t)y0 * sub.stride + (size_t)x0 * 4;
    sub.width = (uint32_t)(x1 - x0);
    sub.height = (uint32_t)(y1 - y0);
    sub.owned = false;
    aow_sprite_t tmp = *sp;
    tmp.surface = sub;
    tmp.gl_tex = 0;
    aow_gles2_t *gles2 = ctx->renderer->gles2;
    ctx->renderer->gles2 = NULL;
    ctx->renderer->sw_dirty = true;
    aow_renderer_draw_sprite(ctx->renderer, &tmp, dst, (aow_color_t){255,255,255,255});
    ctx->renderer->gles2 = gles2;
    return true;
}

static void tile_h_slot(aow_ui_ctx_t *ctx, aow_ui_asset_t *asset, uint32_t slot, aow_rect_t dst)
{
    char prefix[80];
    snprintf(prefix, sizeof prefix, "ui-%s", asset->sprite_key);
    aow_sprite_t *sp = aow_sprite_cache_load_ilb_slot(&ctx->renderer->cache, &asset->library, prefix, slot);
    if (!sp || !sp->surface.rgba || !sp->surface.width || !sp->surface.height) return;
    while (dst.w > 0) {
        int width = sp->surface.width < (uint32_t)dst.w ? (int)sp->surface.width : dst.w;
        aow_sprite_t tile = *sp;
        tile.surface.width = (uint32_t)width;
        tile.surface.owned = false;
        tile.gl_tex = 0;
        aow_renderer_draw_sprite(ctx->renderer, &tile, (aow_rect_t){dst.x, dst.y, width, dst.h},
                                 (aow_color_t){255,255,255,255});
        dst.x += width;
        dst.w -= width;
    }
}

static void tile_v_slot(aow_ui_ctx_t *ctx, aow_ui_asset_t *asset, uint32_t slot, aow_rect_t dst)
{
    char prefix[80];
    snprintf(prefix, sizeof prefix, "ui-%s", asset->sprite_key);
    aow_sprite_t *sp = aow_sprite_cache_load_ilb_slot(&ctx->renderer->cache, &asset->library, prefix, slot);
    if (!sp || !sp->surface.rgba || !sp->surface.width || !sp->surface.height) return;
    while (dst.h > 0) {
        int height = sp->surface.height < (uint32_t)dst.h ? (int)sp->surface.height : dst.h;
        aow_sprite_t tile = *sp;
        tile.surface.height = (uint32_t)height;
        tile.surface.owned = false;
        tile.gl_tex = 0;
        aow_renderer_draw_sprite(ctx->renderer, &tile, (aow_rect_t){dst.x, dst.y, dst.w, height},
                                 (aow_color_t){255,255,255,255});
        dst.y += height;
        dst.h -= height;
    }
}

void aow_ui_draw_tiled_slot(aow_ui_ctx_t *ctx, aow_ui_asset_t *asset, uint32_t slot, aow_rect_t dst)
{
    if (!paint(ctx) || !asset || !asset->loaded || dst.w <= 0 || dst.h <= 0) return;
    char prefix[80];
    snprintf(prefix, sizeof prefix, "ui-%s", asset->sprite_key);
    aow_sprite_t *sp = aow_sprite_cache_load_ilb_slot(&ctx->renderer->cache, &asset->library, prefix, slot);
    if (!sp || !sp->surface.rgba || !sp->surface.width || !sp->surface.height) return;
    aow_gles2_t *gles2 = ctx->renderer->gles2;
    aow_scale_filter_t filter = ctx->renderer->config.scale_filter;
    ctx->renderer->gles2 = NULL;
    ctx->renderer->config.scale_filter = AOW_FILTER_NEAREST;
    ctx->renderer->sw_dirty = true;
    for (int y = dst.y; y < dst.y + dst.h; ) {
        int height = dst.y + dst.h - y;
        if ((uint32_t)height > sp->surface.height) height = (int)sp->surface.height;
        for (int x = dst.x; x < dst.x + dst.w; ) {
            int width = dst.x + dst.w - x;
            if ((uint32_t)width > sp->surface.width) width = (int)sp->surface.width;
            aow_sprite_t tile = *sp;
            tile.surface.width = (uint32_t)width;
            tile.surface.height = (uint32_t)height;
            tile.surface.owned = false;
            tile.gl_tex = 0;
            aow_renderer_draw_sprite(ctx->renderer, &tile, (aow_rect_t){x, y, width, height},
                                     (aow_color_t){255,255,255,255});
            x += width;
        }
        y += height;
    }
    ctx->renderer->config.scale_filter = filter;
    ctx->renderer->gles2 = gles2;
}

void aow_ui_draw_stone_frame(aow_ui_ctx_t *ctx, aow_ui_asset_t *genericf, aow_rect_t rect, bool greek_key)
{
    if (!paint(ctx) || rect.w < 8 || rect.h < 8) return;
    if (!genericf || !genericf->loaded) {
        aow_soft_stroke_rect(&ctx->renderer->framebuffer, rect, (aow_color_t){190,175,115,255});
        ctx->renderer->sw_dirty = true;
        return;
    }
    uint32_t base = greek_key ? 8 : 0;
    int t = greek_key ? 10 : 6;
    char prefix[80];
    snprintf(prefix, sizeof prefix, "ui-%s", genericf->sprite_key);
    aow_sprite_t *edge = aow_sprite_cache_load_ilb_slot(&ctx->renderer->cache, &genericf->library, prefix, base + 1);
    if (edge && edge->surface.height < (uint32_t)t) t = (int)edge->surface.height;
    edge = aow_sprite_cache_load_ilb_slot(&ctx->renderer->cache, &genericf->library, prefix, base + 3);
    if (edge && edge->surface.width < (uint32_t)t) t = (int)edge->surface.width;
    if (t > rect.w / 2) t = rect.w / 2;
    if (t > rect.h / 2) t = rect.h / 2;
    if (t <= 0) return;
    aow_gles2_t *gles2 = ctx->renderer->gles2;
    aow_scale_filter_t filter = ctx->renderer->config.scale_filter;
    ctx->renderer->gles2 = NULL;
    ctx->renderer->config.scale_filter = AOW_FILTER_NEAREST;
    ctx->renderer->sw_dirty = true;
    tile_h_slot(ctx, genericf, base + 1, (aow_rect_t){rect.x + t, rect.y, rect.w - 2*t, t});
    tile_h_slot(ctx, genericf, base + 6, (aow_rect_t){rect.x + t, rect.y + rect.h - t, rect.w - 2*t, t});
    tile_v_slot(ctx, genericf, base + 3, (aow_rect_t){rect.x, rect.y + t, t, rect.h - 2*t});
    tile_v_slot(ctx, genericf, base + 4, (aow_rect_t){rect.x + rect.w - t, rect.y + t, t, rect.h - 2*t});
    aow_ui_draw_asset_slot(ctx, genericf, base + 0, (aow_rect_t){rect.x, rect.y, t, t});
    aow_ui_draw_asset_slot(ctx, genericf, base + 2, (aow_rect_t){rect.x + rect.w - t, rect.y, t, t});
    aow_ui_draw_asset_slot(ctx, genericf, base + 5, (aow_rect_t){rect.x, rect.y + rect.h - t, t, t});
    aow_ui_draw_asset_slot(ctx, genericf, base + 7, (aow_rect_t){rect.x + rect.w - t, rect.y + rect.h - t, t, t});
    ctx->renderer->config.scale_filter = filter;
    ctx->renderer->gles2 = gles2;
}

/* Defer navigation until the caller has selected the pass flags. */
static int reserve_items(aow_ui_ctx_t *c, int count)
{
    int base = c->item_count;
    if (!base && count && live(c) && c->previous_items > 0) {
        int n = c->previous_items;
        if (c->focus < 0 || c->focus >= n) c->focus = 0;
        c->focus += c->direction_y;
        if (c->focus < 0) c->focus = n - 1;
        if (c->focus >= n) c->focus = 0;
        c->direction_y = 0;
    }
    c->item_count += count;
    return base;
}

static bool activate(aow_ui_ctx_t *c, int id, aow_rect_t r)
{
    if (!live(c)) return false;
    if (c->clicked && inside(r, c->click_x, c->click_y)) {
        c->focus = id;
        c->clicked = false;
        return true;
    }
    if (c->focus != id || !c->confirm) return false;
    c->confirm = false;
    return true;
}

static void face(aow_ui_ctx_t *c, int id, aow_rect_t r, const char *s, bool selected)
{
    if (!paint(c)) return;
    bool hot = !c->modal_open && (c->focus == id || hover(c, r));
    aow_ui_draw_panel(c, r, hot || selected ? active : dark);
    aow_ui_draw_label(c, r, s, hot ? gold : ink);
}

bool aow_ui_button(aow_ui_ctx_t *c, aow_rect_t r, const char *label)
{
    int id = reserve_items(c, 1);
    bool hit = activate(c, id, r);
    if (paint(c) && label && *label) {
        bool hot = !c->modal_open && hover(c, r);
        bool focused = !c->modal_open && c->focus == id;
        bool held = hot && c->down;
        bool slices = false;
        if (c->genericb && c->genericb->loaded && r.w >= 28 && r.h >= 18) {
            uint32_t base = (hot || focused || held) ? 3u : 0u;
            int cap = r.h * 13 / 23;
            if (cap > r.w / 2) cap = r.w / 2;
            bool left = aow_ui_draw_asset_slot(c, c->genericb, base, (aow_rect_t){r.x,r.y,cap,r.h});
            bool middle = aow_ui_draw_asset_slot(c, c->genericb, base+1, (aow_rect_t){r.x+cap,r.y,r.w-2*cap,r.h});
            bool right = aow_ui_draw_asset_slot(c, c->genericb, base+2, (aow_rect_t){r.x+r.w-cap,r.y,cap,r.h});
            slices = left && middle && right;
        }
        if (!slices) aow_ui_draw_panel(c, r, hot || focused ? active : dark);
        else if (held || hot || focused) {
            aow_rect_t inner = {r.x + 2, r.y + 2, r.w - 4, r.h - 4};
            aow_renderer_fill_rect(c->renderer, inner,
                                   held ? (aow_color_t){0, 0, 0, 45}
                                        : (aow_color_t){255, 235, 170, 32});
        }
        int label_w = aow_ui_measure_text(c, NULL, label) + 2 * aow_ui_scaled(c, 5);
        aow_rect_t label_rect = r;
        if (label_w < r.w) { label_rect.x += (r.w-label_w)/2; label_rect.w = label_w; }
        if (slices && held) { ++label_rect.x; ++label_rect.y; }
        aow_color_t label_color = slices
            ? (hot || focused ? (aow_color_t){255, 244, 210, 255}
                              : (aow_color_t){242, 230, 194, 255})
            : (hot || focused ? gold : ink);
        aow_ui_draw_label(c, label_rect, label, label_color);
    }
    return hit;
}

bool aow_ui_checkbox(aow_ui_ctx_t *c, aow_rect_t r, const char *label, bool *v)
{
    if (!v) return false;
    int id = reserve_items(c, 1);
    bool hit = activate(c, id, r);
    if (hit) *v = !*v;
    char s[256];
    snprintf(s, sizeof s, "[%c] %s", *v ? 'x' : ' ', label ? label : "");
    face(c, id, r, s, *v);
    return hit;
}

bool aow_ui_cycle(aow_ui_ctx_t *c, aow_rect_t r, const char *label,
                  int *index, const char *const *choices, int count)
{
    if (!index || !choices || count <= 0) return false;
    int id = reserve_items(c, 1), old = *index, i = bound(old, 0, count - 1);
    bool click = c->clicked && inside(r, c->click_x, c->click_y);
    int step = activate(c, id, r) ? (click && c->click_x < r.x + r.w / 2 ? -1 : 1) : 0;
    if (live(c)) {
        if (id == c->focus && c->direction_x) step = c->direction_x;
        if (step < 0) i = i ? i - 1 : count - 1;
        if (step > 0) i = i == count - 1 ? 0 : i + 1;
        *index = i;
    }
    char s[256];
    snprintf(s, sizeof s, "%s < %s >", label ? label : "", choices[i] ? choices[i] : "");
    face(c, id, r, s, false);
    return old != *index;
}

void aow_ui_progress_bar(aow_ui_ctx_t *c, aow_rect_t r, double fraction)
{
    if (!paint(c)) return;
    aow_ui_draw_panel(c, r, dark);
    if (!(fraction > 0) || r.w <= 2 || r.h <= 2) return;
    r.x++;
    r.y++;
    r.h -= 2;
    r.w = (int)((r.w - 2) * (fraction > 1 ? 1 : fraction));
    if (r.w) aow_renderer_fill_rect(c->renderer, r, gold);
}

bool aow_ui_slider(aow_ui_ctx_t *c, aow_rect_t r, const char *label,
                   int *value, int min, int max)
{
    if (!value || max < min) return false;
    int id = reserve_items(c, 1), old = *value, v = bound(old, min, max);
    int64_t span = (int64_t)max - min;
    if (live(c)) {
        bool click = c->clicked && inside(r, c->click_x, c->click_y);
        if (c->down && c->drag_item < 0 && inside(r, c->click_x, c->click_y))
            c->drag_item = id;
        if (click || (c->down && c->drag_item == id)) {
            c->focus = id;
            c->clicked = false;
            int width = r.w > 1 ? r.w - 1 : 1;
            int x = bound((int64_t)(c->down ? c->mouse_x : c->click_x) - r.x, 0, width);
            v = (int)(min + (span * x + width / 2) / width);
        } else if (id == c->focus) {
            v = bound((int64_t)v + c->direction_x, min, max);
        }
        *value = v;
    }
    char s[256];
    snprintf(s, sizeof s, "%s  %d", label ? label : "", v);
    face(c, id, r, s, false);
    if (paint(c) && span && r.w > 4) {
        int y = r.y + r.h - 3;
        int w = (int)(((int64_t)v - min) * (r.w - 4) / span);
        aow_soft_line(&c->renderer->framebuffer, r.x + 2, y, r.x + 2 + w, y, gold);
    }
    return old != *value;
}

bool aow_ui_text_field(aow_ui_ctx_t *c, aow_rect_t r, const char *label,
                       char *text, size_t cap, bool secret)
{
    if (!text || !cap || !memchr(text, 0, cap)) return false;
    int id = reserve_items(c, 1);
    activate(c, id, r);
    bool changed = false;
    if (live(c) && c->focus == id) {
        size_t n = strlen(text);
        if (n && c->backspace) {
            do { --n; } while (n && ((unsigned char)text[n] & 0xc0) == 0x80);
            text[n] = 0;
            changed = true;
        }
        if (append_text(text, cap, c->text_input)) changed = true;
        c->backspace = false;
        memset(c->text_input, 0, sizeof c->text_input);
    }
    if (paint(c)) {
        char s[512];
        snprintf(s, sizeof s, "%s ", label ? label : "");
        if (secret) {
            size_t n = strlen(s);
            for (const char *p = text; *p && n + 1 < sizeof s; ++p)
                if (((unsigned char)*p & 0xc0) != 0x80) s[n++] = '*';
            s[n] = 0;
        } else append_text(s, sizeof s, text);
        if (id == c->focus) append_text(s, sizeof s, "_");
        face(c, id, r, s, false);
    }
    return changed;
}

void aow_ui_list_begin(aow_ui_ctx_t *c, aow_rect_t r, int count, int *scroll)
{
    count = bound(count, 0, INT32_MAX - c->item_count);
    c->list_rect = r;
    c->list_count = count;
    c->list_rows = bound(r.h / aow_ui_scaled(c, 24), 0, count);
    c->list_base = reserve_items(c, c->list_rows ? count : 0);
    int limit = count - c->list_rows;
    int first = bound(scroll ? *scroll : 0, 0, limit);
    if (live(c) && c->list_rows) {
        int pos = c->focus - c->list_base;
        if (hover(c, r) && c->wheel) {
            first = bound((int64_t)first - c->wheel, 0, limit);
            c->wheel = 0;
            if (pos >= 0 && pos < count)
                c->focus = c->list_base + bound(pos, first, first + c->list_rows - 1);
        } else if (pos >= 0 && pos < count) {
            first = bound(first, pos - c->list_rows + 1, pos);
        }
        if (scroll) *scroll = first;
    }
    c->list_first = first;
    aow_ui_draw_panel(c, r, dark);
    if (paint(c) && count > c->list_rows && c->list_rows > 0 && r.w > 12 && r.h > 4) {
        const int sb_w = 6;
        aow_rect_t track = {r.x + r.w - sb_w - 1, r.y + 1, sb_w, r.h - 2};
        int thumb_h = bound((int64_t)track.h * c->list_rows / count,
                            track.h < 12 ? track.h : 12, track.h);
        int max_travel = track.h - thumb_h;
        int thumb_y = bound((int64_t)track.y + (limit > 0 ?
                            (int64_t)max_travel * first / limit : 0),
                            track.y, track.y + max_travel);
        aow_rect_t thumb = {track.x, thumb_y, track.w, thumb_h};
        aow_renderer_fill_rect(c->renderer, track, (aow_color_t){18, 16, 12, 220});
        aow_renderer_fill_rect(c->renderer, thumb, (aow_color_t){184, 152, 84, 240});
        aow_soft_stroke_rect(&c->renderer->framebuffer, thumb, (aow_color_t){210, 185, 125, 255});
    }
}

bool aow_ui_list_item(aow_ui_ctx_t *c, int index, const char *label, bool selected)
{
    if (index < c->list_first || index - c->list_first >= c->list_rows) return false;
    aow_rect_t r = c->list_rect;
    r.h = aow_ui_scaled(c, 24);
    r.y += (index - c->list_first) * r.h;
    if (c->list_count > c->list_rows && c->list_rows > 0 && r.w > 12) r.w -= 8;
    int id = c->list_base + index;
    bool hit = activate(c, id, r);
    if (paint(c)) {
        bool hot = !c->modal_open && (c->focus == id || hover(c, r));
        aow_ui_draw_panel(c, r, hot || selected ? active : dark);
        if (!c->modal_open && !selected && hover(c, r))
            aow_renderer_fill_rect(c->renderer, r, (aow_color_t){255, 235, 170, 24});
        aow_ui_draw_label(c, r, label, hot ? gold : ink);
    }
    return hit;
}

bool aow_ui_modal(aow_ui_ctx_t *c, const char *message)
{
    int w = c->renderer ? (int)c->renderer->framebuffer.width : 640;
    int h = c->renderer ? (int)c->renderer->framebuffer.height : 480;
    int width = bound(aow_ui_scaled(c, 440), 0, w);
    int height = bound(aow_ui_scaled(c, 120), 0, h);
    aow_rect_t box = {(w-width)/2, (h-height)/2, width, height};
    aow_rect_t ok = {box.x + width/3, box.y + height*2/3, width/3, height/4};
    aow_ui_draw_panel(c, box, dark);
    box.h = height*2/3;
    aow_ui_draw_label(c, box, message, ink);
    aow_ui_draw_panel(c, ok, active);
    aow_ui_draw_label(c, ok, "OK", gold);
    if (!c->interactive) return false;
    bool close = c->confirm || c->cancel || (c->clicked && inside(ok, c->click_x, c->click_y));
    c->modal_open = !close;
    c->confirm = c->cancel = c->clicked = false;
    c->drag_item = -1;
    return close;
}

void aow_ui_tooltip(aow_ui_ctx_t *c, aow_rect_t r, const char *text)
{
    if (!c->modal_open && text && c->mouse_valid && hover(c, r)) {
        c->tooltip[0] = 0;
        append_text(c->tooltip, sizeof c->tooltip, text);
    }
}

void aow_ui_draw_tooltip(aow_ui_ctx_t *c)
{
    if (!paint(c) || c->modal_open || !c->tooltip[0]) return;
    int w = (int)c->renderer->framebuffer.width, h = (int)c->renderer->framebuffer.height;
    int offset = aow_ui_scaled(c, 16);
    int max_width = w > 8 ? w - 8 : 0;
    int min_width = w >= 40 ? bound(aow_ui_scaled(c, 40), 0, max_width) : 0;
    aow_rect_t r = {0, 0, bound((int64_t)aow_ui_measure_text(c, NULL, c->tooltip) + offset, min_width, max_width),
                    bound(aow_ui_scaled(c, 22), 0, h > 4 ? h - 4 : 0)};
    r.x = c->mouse_valid ? bound((int64_t)c->mouse_x + offset, 0, w-r.w) : (w-r.w)/2;
    r.y = c->mouse_valid ? bound((int64_t)c->mouse_y + offset, 0, h-r.h) : h-r.h;
    aow_rect_t shadow = {bound((int64_t)r.x + 2, 0, w), bound((int64_t)r.y + 2, 0, h), r.w, r.h};
    shadow.w = bound(shadow.w, 0, w - shadow.x);
    shadow.h = bound(shadow.h, 0, h - shadow.y);
    aow_renderer_fill_rect(c->renderer, shadow, (aow_color_t){0, 0, 0, 110});
    aow_renderer_fill_rect(c->renderer, r, (aow_color_t){30, 28, 22, 235});
    aow_soft_stroke_rect(&c->renderer->framebuffer, r, (aow_color_t){200, 175, 110, 255});
    aow_ui_draw_label(c, r, c->tooltip, (aow_color_t){246, 235, 201, 255});
}

const char *aow_ui_tr(const aow_ui_session_t *s, const char *key)
{
    if (!key) return "";
    if (!s) return key;
    const char *t = s->dict_aow ? aow_mld_translate(s->dict_aow, 0, key) : NULL;
    if ((!t || !strcmp(t, key)) && s->dict_resstr)
        t = aow_mld_translate(s->dict_resstr, 0, key);
    return t ? t : key;
}

void aow_ui_assets_free(aow_ui_session_t *s)
{
    if (!s) return;
    if (s->dict_aow) aow_mld_free(s->dict_aow);
    if (s->dict_resstr) aow_mld_free(s->dict_resstr);
    s->dict_aow = s->dict_resstr = NULL;
    for (int i = 0; i < AOW_UI_ASSET_COUNT; ++i) {
        aow_ui_asset_t *a = &s->assets[i];
        if (s->ui.font == &a->library) s->ui.font = NULL;
        if (s->ui.genericb == a) s->ui.genericb = NULL;
        if (a->loaded) aow_ilb_free(&a->library);
        *a = (aow_ui_asset_t){0};
    }
}

static void load_dict(aow_vfs_t *vfs, const char *path, aow_mld_t **out)
{
    uint8_t *data = NULL;
    size_t size = 0;
    if (aow_vfs_read_file(vfs, path, 0, &data, &size, NULL)) {
        aow_mld_load(data, size, out);
        aow_free(data);
    }
}

void aow_ui_assets_load(aow_ui_session_t *s)
{
    static const char *const paths[AOW_UI_ASSET_COUNT] = {
        [AOW_UI_ASSET_WMBACKG] = "Int/Scenes/WMBackg.ILB",
        [AOW_UI_ASSET_CITYWIN] = "Int/Scenes/CityWin.ILB",
        [AOW_UI_ASSET_FACTIONS] = "Int/Scenes/FactionS.ILB",
        [AOW_UI_ASSET_BOOKWIN] = "Int/Scenes/BookWin.ILB",
        [AOW_UI_ASSET_RELFR] = "Int/Scenes/RelFr.ILB",
        [AOW_UI_ASSET_VICTORY] = "Int/Scenes/Victory.ILB",
        [AOW_UI_ASSET_AGE10TB] = "Int/Fonts/Age10tb.ILB",
        [AOW_UI_ASSET_TITLE] = "Int/Scenes/title.ilb",
        [AOW_UI_ASSET_TBWIN] = "Int/TBWin.ILB",
        [AOW_UI_ASSET_TBTURNBT] = "Int/TBTurnBt.ILB",
        [AOW_UI_ASSET_SCANWIN] = "Int/ScanWin.ilb",
        [AOW_UI_ASSET_GENERICF] = "Int/GenericF.ILB",
        [AOW_UI_ASSET_GENERICT] = "Int/GenericT.ilb",
        [AOW_UI_ASSET_SHIELDSM] = "Int/ShieldsM.ILB",
        [AOW_UI_ASSET_EVENTICN] = "Int/EventIcn.ILB",
        [AOW_UI_ASSET_DRAGMENU] = "Int/DragMenu.ILB",
        [AOW_UI_ASSET_MENUS] = "Int/Menus.ILB",
        [AOW_UI_ASSET_AUDIOIMG] = "Int/AudioImg.ILB",
        [AOW_UI_ASSET_UGPASSG] = "Int/Scenes/UGPassg.ILB",
        [AOW_UI_ASSET_FONT_SMALL] = "Int/Fonts/Age8.ILB",
        [AOW_UI_ASSET_FONT_NORMAL] = "Int/Fonts/Age10.ILB",
        [AOW_UI_ASSET_FONT_BOLD] = "Int/Fonts/Age10b.ILB",
        [AOW_UI_ASSET_FONT_GOLD] = "Int/Fonts/Age14G.ILB",
        [AOW_UI_ASSET_FONT_HEADER] = "Int/Fonts/Age15WhGr.ILB",
        [AOW_UI_ASSET_CURSORS] = "Images/Cursors.ilb",
        [AOW_UI_ASSET_GENERICB] = "Int/GenericB.ILB",
        [AOW_UI_ASSET_PRODWIN] = "Int/ProdWin.ILB",
        [AOW_UI_ASSET_PRODICON] = "Int/ProdIcon.ILB",
        [AOW_UI_ASSET_SPELLICN] = "Images/SpellIcn.ILB",
        [AOW_UI_ASSET_GEMPILE] = "Int/GemPile.ILB",
        [AOW_UI_ASSET_UNITWIN] = "Int/UnitWin.ILB",
        [AOW_UI_ASSET_UNITBGS] = "Int/UnitBgs.ILB",
        [AOW_UI_ASSET_ICONS] = "Int/Icons.ILB",
        [AOW_UI_ASSET_FSMAP] = "Int/Scenes/FSMap.ILB",
        [AOW_UI_ASSET_UCMAP] = "Int/Scenes/UCMap.ILB",
        [AOW_UI_ASSET_LSETUP] = "Int/Scenes/LSetup.ILB",
        [AOW_UI_ASSET_ENDSCENE] = "Int/Scenes/EndScene.ILB",
        [AOW_UI_ASSET_COMBAT] = "Images/Combat.ILB",
        [AOW_UI_ASSET_ITEM_HEAD] = "Images/Items/I_Head.ILB",
        [AOW_UI_ASSET_ITEM_BODY] = "Images/Items/I_Body.ILB",
        [AOW_UI_ASSET_ITEM_ATTACK] = "Images/Items/I_Attack.ILB",
        [AOW_UI_ASSET_ITEM_DEFEND] = "Images/Items/I_Defend.ILB",
        [AOW_UI_ASSET_ITEM_RINGS] = "Images/Items/I_Rings.ILB",
        [AOW_UI_ASSET_ITEM_SCROLL] = "Images/Items/I_Scroll.ILB",
        [AOW_UI_ASSET_ITEM_USE] = "Images/Items/I_Use.ILB"
    };
    if (!s || !s->vfs) return;
    aow_ui_assets_free(s);
    load_dict(s->vfs, "Dict/AoW.mld", &s->dict_aow);
    load_dict(s->vfs, "Dict/ResStr.mld", &s->dict_resstr);
    for (int i = 0; i < AOW_UI_ASSET_COUNT; ++i) {
        aow_ui_asset_t *a = &s->assets[i];
        uint8_t *data = NULL;
        size_t size = 0;
        if (!aow_vfs_read_file(s->vfs, paths[i], 0, &data, &size, NULL)) continue;
        bool parsed = aow_ilb_load(data, size, &a->library);
        aow_free(data);
        if (!parsed) continue;
        if (i == AOW_UI_ASSET_AGE10TB ||
            (i >= AOW_UI_ASSET_FONT_SMALL && i <= AOW_UI_ASSET_FONT_HEADER))
            (void)aow_ilb_font_prepare(&a->library);
        for (uint32_t j = 0; j < a->library.slot_count; ++j) {
            const aow_ilb_slot_t *slot = aow_ilb_resolve_slot(&a->library, j);
            if (!slot || !slot->image.width || !slot->image.height ||
                (slot->image.class_id == AOW_ILB_CLASS_NODE &&
                 i != AOW_UI_ASSET_AGE10TB && i != AOW_UI_ASSET_SPELLICN && i != AOW_UI_ASSET_ITEM_SCROLL &&
                 (i < AOW_UI_ASSET_FONT_SMALL || i > AOW_UI_ASSET_FONT_HEADER))) continue;
            a->slot = j;
            a->loaded = true;
            snprintf(a->sprite_key, sizeof a->sprite_key, "%s", paths[i]);
            break;
        }
        if (!a->loaded) aow_ilb_free(&a->library);
    }
}
