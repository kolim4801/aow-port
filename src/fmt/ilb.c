/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aow_fmt.h"
#include "platform/aow_platform.h"

#include <stdlib.h>
#include <string.h>

typedef aow_ilb_image_t image_t;
typedef aow_ilb_slot_t slot_t;
typedef struct {
    aow_ilb_t *lib;
    aow_reader_t meta;
    const uint8_t *pixels;
    size_t bytes, records, work;
} parser_t;

typedef struct {
    uint8_t *data;
    uint32_t width, height;
    size_t stride;
    int64_t x, y;
} canvas_t;

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static unsigned symbol(const uint8_t *p, unsigned step)
{
    return step == 1 ? p[0] : p[0] | (unsigned)p[1] << 8;
}

static void blend(const canvas_t *dst, int64_t x, int64_t y,
                  unsigned red, unsigned green, unsigned blue, unsigned alpha)
{
    x += dst->x;
    y += dst->y;
    if (x < 0 || y < 0 || x >= dst->width || y >= dst->height) return;
    uint8_t *p = dst->data + (size_t)y * dst->stride + (size_t)x * 4;
    unsigned src = alpha * 255, back = p[3] * (255 - alpha);
    unsigned total = src + back;
    p[0] = (uint8_t)((red * src + p[0] * back + total / 2) / total);
    p[1] = (uint8_t)((green * src + p[1] * back + total / 2) / total);
    p[2] = (uint8_t)((blue * src + p[2] * back + total / 2) / total);
    p[3] = (uint8_t)((total + 127) / 255);
}

static unsigned expand5(unsigned c)
{
    return (c << 3) | (c >> 2);
}

static bool render(const aow_ilb_t *lib, const image_t *im, const canvas_t *dst)
{
    if (im->class_id == AOW_ILB_CLASS_NODE) {
        for (size_t i = 0; i < im->child_count; ++i)
            if (!render(lib, &im->children[i], dst)) return false;
        return true;
    }
    bool mask = im->class_id == AOW_ILB_CLASS_MASK || im->class_id == AOW_ILB_CLASS_SHADOW;
    bool rle = im->class_id == AOW_ILB_CLASS_RLE8 || im->class_id == AOW_ILB_CLASS_RLE16 ||
               im->class_id == AOW_ILB_CLASS_TRANSPARENT_RLE16;
    bool indexed = im->pixel_format == AOW_ILB_PIXEL_INDEX8;
    bool six = im->pixel_format == AOW_ILB_PIXEL_RGB565;
    bool sprite16 = im->class_id == AOW_ILB_CLASS_SPRITE16;
    unsigned step = indexed ? 1 : 2;
    unsigned key = im->color_key & (indexed ? 255u : 65535u);
    unsigned alpha = im->class_id == AOW_ILB_CLASS_TRANSPARENT_RLE16 ||
                     im->class_id == AOW_ILB_CLASS_TRANSPARENT_PICTURE16 ? 128 : 255;
    bool blended = im->record_version >= 3 && im->show_info[0] == 2;
    unsigned blend_mode = blended ? im->show_info[1] : 0;
    unsigned blend_pct = blended ? le32(im->show_info + 4) : 100;
    if (blend_pct > 100) blend_pct = 100;
    bool glow_blend = blended && !indexed && (blend_mode == 2 || blend_mode == 3);
    if (blended && !glow_blend && (blend_mode == 1 || blend_mode == 5) && blend_pct < 100) {
        unsigned ba = (blend_pct * 255u + 50u) / 100u;
        if (ba < alpha) alpha = ba;
    }
    const aow_ilb_palette_t *palette = im->own_palette;
    if (indexed && !palette) {
        if (im->palette_index >= lib->palette_count) return false;
        palette = &lib->palettes[im->palette_index];
    }
    size_t w = im->crop_width, h = im->crop_height;
    size_t row = mask ? ((w + 31) / 32) * 4 : w * step;
    const uint8_t *data = im->pixels.data;
    size_t size = im->pixels.size, pos = 0;
    if (!rle && (row * h != size || !dst)) return row * h == size;
    int64_t ox = (int64_t)im->shift_x + im->crop_x;
    int64_t oy = (int64_t)im->shift_y + im->crop_y;
    for (size_t y = 0; y < h; ++y) {
        int64_t dy = oy + (int64_t)y + (dst ? dst->y : 0);
        uint8_t *dst_row = (dst && dy >= 0 && dy < dst->height) ?
                           dst->data + (size_t)dy * dst->stride : NULL;
        size_t end = size;
        if (rle) {
            if (size - pos < 4) return false;
            uint32_t length = le32(data + pos);
            if (length < 4 || length > size - pos) return false;
            end = pos + length;
            pos += 4;
        }
        for (size_t x = 0; x < w;) {
            if (mask) {
                uint32_t word = le32(data + y * row + x / 32 * 4);
                if (dst_row && (word & (UINT32_C(0x80000000) >> (x % 32)))) {
                    bool shadow = im->class_id == AOW_ILB_CLASS_SHADOW;
                    unsigned c = shadow ? 0 : 255;
                    int64_t dx = ox + (int64_t)x + dst->x;
                    if (shadow) {
                        blend(dst, ox + (int64_t)x, oy + (int64_t)y, c, c, c, 128);
                    } else if (dx >= 0 && dx < dst->width) {
                        uint8_t *p = dst_row + (size_t)dx * 4;
                        p[0] = p[1] = p[2] = p[3] = 255;
                    }
                }
                ++x;
                continue;
            }
            if (end - pos < step) return false;
            unsigned value = symbol(data + pos, step);
            pos += step;
            if (rle && value == key) {
                if (end - pos < step) return false;
                unsigned run = symbol(data + pos, step);
                pos += step;
                if (!run || run % step || run / step > w - x) return false;
                x += run / step;
                continue;
            }
            if (dst_row && !(sprite16 && value == key)) {
                int64_t dx = ox + (int64_t)x + dst->x;
                unsigned r, g, b;
                if (indexed) {
                    const uint8_t *rgb = palette->entries[value];
                    r = rgb[0]; g = rgb[1]; b = rgb[2];
                } else {
                    g = (value >> 5) & (six ? 63u : 31u);
                    r = expand5((value >> (six ? 11 : 10)) & 31u);
                    g = six ? (g << 2) | (g >> 4) : expand5(g);
                    b = expand5(value & 31u);
                }
                if (glow_blend) {
                    unsigned peak = r > g ? r : g;
                    if (b > peak) peak = b;
                    unsigned ga = peak ? (peak * blend_pct + 50u) / 100u : 0;
                    if (ga > 255u) ga = 255u;
                    if (ga > 0) {
                        unsigned nr = (r * 255u + peak / 2u) / peak;
                        unsigned ng = (g * 255u + peak / 2u) / peak;
                        unsigned nb = (b * 255u + peak / 2u) / peak;
                        blend(dst, ox + (int64_t)x, oy + (int64_t)y, nr, ng, nb, ga);
                    }
                } else if (alpha == 0) {
                    /* skip transparent pixel */
                } else if (alpha == 255) {
                    if (dx >= 0 && dx < dst->width) {
                        uint8_t *p = dst_row + (size_t)dx * 4;
                        p[0] = (uint8_t)r; p[1] = (uint8_t)g;
                        p[2] = (uint8_t)b; p[3] = 255;
                    }
                } else {
                    blend(dst, ox + (int64_t)x, oy + (int64_t)y, r, g, b, alpha);
                }
            }
            ++x;
        }
        if (rle) {
            if (pos != end) return false;
            size_t pad = indexed ? 0 : (4 - pos % 4) % 4;
            if (pad > size - pos) return false;
            pos += pad;
        }
    }
    return mask || pos == size;
}

static void free_image(image_t *im)
{
    for (size_t i = 0; i < im->child_count; ++i) free_image(&im->children[i]);
    aow_free(im->children);
    aow_free(im->own_palette);
    aow_free(im->name);
}

static void free_slots(aow_ilb_t *lib)
{
    for (size_t i = 0; i < lib->slot_count; ++i) free_image(&lib->slots[i].image);
    aow_free(lib->slots);
    lib->slots = NULL;
    lib->slot_count = 0;
}

void aow_ilb_free(aow_ilb_t *lib)
{
    if (!lib) return;
    if (lib->font_cache) {
        for (size_t i = 0; i < 256; ++i) aow_free(lib->font_cache->glyphs[i].rgba);
        aow_free(lib->font_cache);
        lib->font_cache = NULL;
    }
    free_slots(lib);
    aow_free(lib->palettes);
    aow_free(lib->storage);
    *lib = (aow_ilb_t){0};
}

static bool palette_read(aow_reader_t *r, aow_ilb_palette_t *pal)
{
    return pal && aow_reader_read_u32(r, &pal->pixel_format) &&
           pal->pixel_format == AOW_ILB_PIXEL_RGBX &&
           aow_reader_read_bytes(r, pal->entries, sizeof(pal->entries));
}

static bool read_image(parser_t *p, image_t *im, uint32_t type, unsigned depth)
{
    aow_reader_t *r = &p->meta;
    if (depth > 32 || ++p->records > 262144) return false;
    if (type == AOW_ILB_CLASS_NODE) {
        im->class_id = AOW_ILB_CLASS_NODE;
        uint32_t child_type;
        while (aow_reader_read_u32(r, &child_type)) {
            if (!child_type) return true;
            size_t n = im->child_count;
            if (!(n & (n - 1))) {
                image_t *items = aow_realloc(im->children, (n ? n * 2 : 1) * sizeof(*items));
                if (!items) return false;
                im->children = items;
            }
            image_t *child = &im->children[im->child_count++];
            *child = (image_t){0};
            if (!read_image(p, child, child_type, depth + 1)) return false;
            if (child->original_width > im->original_width) im->original_width = child->original_width;
            if (child->original_height > im->original_height) im->original_height = child->original_height;
            im->width = im->original_width;
            im->height = im->original_height;
        }
        return false;
    }
    if (type != 1 && type != 2 && (type < 0x10 || type > 0x16)) return false;
    im->class_id = (aow_ilb_class_t)type;
    uint32_t length, size;
    if (!aow_reader_read_u8(r, &im->record_version) || im->record_version > 3 ||
        !aow_reader_read_u32(r, &length) || length > aow_reader_remaining(r) ||
        length > 1048576) return false;
    im->name = aow_malloc((size_t)length + 1);
    if (!im->name || !aow_reader_read_bytes(r, im->name, length)) return false;
    im->name[length] = 0;
    if (!aow_reader_read_u32(r, &im->width) || !aow_reader_read_u32(r, &im->height) ||
        !aow_reader_read_i32(r, &im->shift_x) || !aow_reader_read_i32(r, &im->shift_y) ||
        !aow_reader_read_u32(r, &im->extra) || !aow_reader_read_u8(r, &im->load_mode) ||
        !aow_reader_read_u32(r, &size)) return false;
    im->relative_data_offset = UINT32_MAX;
    if (im->record_version >= 2 && !aow_reader_read_u32(r, &im->relative_data_offset))
        return false;
    if (im->record_version) {
        if (!aow_reader_read_u32(r, &im->original_width) ||
            !aow_reader_read_u32(r, &im->original_height)) return false;
    } else {
        int64_t w = (int64_t)im->width + im->shift_x, h = (int64_t)im->height + im->shift_y;
        if (w < 0 || h < 0 || w > UINT32_MAX || h > UINT32_MAX) return false;
        im->original_width = (uint32_t)w;
        im->original_height = (uint32_t)h;
    }
    if (!im->original_width) im->original_width = im->width;
    if (!im->original_height) im->original_height = im->height;
    if (im->record_version >= 3 && !aow_reader_read_bytes(r, im->show_info, 8)) return false;
    bool mask = type == AOW_ILB_CLASS_MASK || type == AOW_ILB_CLASS_SHADOW;
    if (type == AOW_ILB_CLASS_PICTURE8 || type == AOW_ILB_CLASS_RLE8) {
        uint8_t own;
        im->pixel_format = AOW_ILB_PIXEL_INDEX8;
        if (!aow_reader_read_u8(r, &own)) return false;
        if (own) {
            im->own_palette = aow_malloc(sizeof(*im->own_palette));
            if (!palette_read(r, im->own_palette)) return false;
        } else if (!aow_reader_read_u32(r, &im->palette_index) ||
                   im->palette_index >= p->lib->palette_count) return false;
    } else if (!mask) {
        if (!aow_reader_read_u32(r, &im->pixel_format) ||
            (im->pixel_format != AOW_ILB_PIXEL_RGB565 &&
             im->pixel_format != AOW_ILB_PIXEL_RGB555)) return false;
    }
    im->crop_width = im->width;
    im->crop_height = im->height;
    bool rle = type == AOW_ILB_CLASS_RLE8 || type == AOW_ILB_CLASS_RLE16 ||
               type == AOW_ILB_CLASS_TRANSPARENT_RLE16;
    if (mask || rle || type == AOW_ILB_CLASS_SPRITE16) {
        if (!aow_reader_read_u32(r, &im->crop_width) || !aow_reader_read_u32(r, &im->crop_height) ||
            !aow_reader_read_i32(r, &im->crop_x) || !aow_reader_read_i32(r, &im->crop_y) ||
            (!mask && !aow_reader_read_u32(r, &im->color_key)) ||
            (rle && !aow_reader_read_u32(r, &im->rle_extra))) return false;
    }
    if (im->width > 65536 || im->height > 65536 || im->crop_x < 0 || im->crop_y < 0 ||
        (uint64_t)im->crop_x + im->crop_width > im->width ||
        (uint64_t)im->crop_y + im->crop_height > im->height ||
        (uint64_t)im->original_width * im->original_height > 67108864 ||
        (uint64_t)im->crop_width * im->crop_height > 268435456 - p->work) return false;
    p->work += (size_t)im->crop_width * im->crop_height;
    im->pixels.size = size;
    if (p->pixels && im->relative_data_offset != UINT32_MAX) {
        size_t offset = im->relative_data_offset;
        if (offset > p->bytes || size > p->bytes - offset) return false;
        im->pixels.data = p->pixels + offset;
    } else {
        im->pixels.data = r->data + r->pos;
        if (!aow_reader_skip(r, size)) return false;
    }
    return render(p->lib, im, NULL);
}

static int compare_slots(const void *a, const void *b)
{
    const slot_t *left = a, *right = b;
    return (left->index > right->index) - (left->index < right->index);
}

const slot_t *aow_ilb_resolve_slot(const aow_ilb_t *lib, uint32_t index)
{
    if (!lib) return NULL;
    for (size_t i = 0; i < lib->slot_count; ++i) {
        const slot_t *slot = NULL;
        if (index < lib->slot_count && lib->slots[index].index == index) {
            slot = &lib->slots[index];
        } else {
            if (lib->slots_sorted) {
                const slot_t key = {.index = index};
                slot = bsearch(&key, lib->slots, lib->slot_count, sizeof(slot_t), compare_slots);
            } else {
                for (size_t j = 0; j < lib->slot_count; ++j) {
                    if (lib->slots[j].index == index) {
                        slot = &lib->slots[j];
                        break;
                    }
                }
            }
        }
        if (!slot) return NULL;
        if (slot->image.class_id) return slot;
        if (slot->alias_index == AOW_ILB_NO_ALIAS) break;
        index = slot->alias_index;
    }
    return NULL;
}

static bool slots_read(parser_t *p, bool aliases)
{
    aow_ilb_t *lib = p->lib;
    aow_reader_t *r = &p->meta;
    bool sparse = lib->version >= AOW_ILB_VERSION_3_0;
    uint32_t count = 0;
    if (!sparse && (!aow_reader_read_u32(r, &count) || count > 262144 ||
                    count > aow_reader_remaining(r) / 4)) return false;
    while (sparse || lib->slot_count < count) {
        size_t n = lib->slot_count;
        uint32_t index = (uint32_t)n, type;
        if (sparse && !aow_reader_read_u32(r, &index)) return false;
        if (index == UINT32_MAX) break;
        if (index > 0xffffff || n >= 262144 || !aow_reader_read_u32(r, &type)) return false;
        if (!(n & (n - 1))) {
            slot_t *slots = aow_realloc(lib->slots, (n ? n * 2 : 1) * sizeof(*slots));
            if (!slots) return false;
            lib->slots = slots;
        }
        slot_t *slot = &lib->slots[lib->slot_count++];
        *slot = (slot_t){.index = index, .alias_index = AOW_ILB_NO_ALIAS};
        if (type && !read_image(p, &slot->image, type, 1)) return false;
        if (aliases && !aow_reader_read_u32(r, &slot->alias_index)) return false;
    }
    if (aow_reader_remaining(r)) return false;
    if (lib->slot_count) qsort(lib->slots, lib->slot_count, sizeof(slot_t), compare_slots);
    for (size_t i = 0; i < lib->slot_count; ++i) {
        const slot_t *s = &lib->slots[i];
        if (i && lib->slots[i-1].index == s->index) return false;
        if (s->alias_index != AOW_ILB_NO_ALIAS && !aow_ilb_resolve_slot(lib, s->alias_index))
            return false;
    }
    return true;
}

static bool parse_library(aow_ilb_t *lib, size_t size)
{
    const uint8_t *data = lib->storage;
    if (size < 16 || memcmp(data, "\004ILB\0", 5)) return false;
    switch (le32(data + 8)) {
    case 0x3fc00000: lib->version = AOW_ILB_VERSION_1_5; break;
    case 0x40000000: lib->version = AOW_ILB_VERSION_2_0; break;
    case 0x40400000: lib->version = AOW_ILB_VERSION_3_0; break;
    case 0x40800000: lib->version = AOW_ILB_VERSION_4_0; break;
    default: return false;
    }
    size_t start = le32(data + 12), limit = size;
    parser_t p = {.lib = lib};
    if (lib->version == AOW_ILB_VERSION_4_0) {
        if (size < 24 || start < 24) return false;
        limit = le32(data + 16);
        size_t end = le32(data + 20);
        if (limit > end || end > size) return false;
        p.pixels = data + limit;
        p.bytes = end - limit;
    }
    if (start < 16 || start > limit) return false;
    aow_reader_init(&p.meta, data + start, limit - start);
    if (lib->version != AOW_ILB_VERSION_1_5) {
        uint32_t count;
        if (!aow_reader_read_u32(&p.meta, &count) ||
            count > aow_reader_remaining(&p.meta) / 1028) return false;
        if (count) {
            lib->palettes = aow_calloc(count, sizeof(*lib->palettes));
            if (!lib->palettes) return false;
            lib->palette_count = count;
            for (size_t i = 0; i < count; ++i)
                if (!palette_read(&p.meta, &lib->palettes[i])) return false;
        }
    }
    parser_t saved = p;
    if (slots_read(&p, lib->version != AOW_ILB_VERSION_1_5)) return true;
    if (lib->version != AOW_ILB_VERSION_2_0) return false;
    free_slots(lib);
    return slots_read(&saved, false);
}

static bool load_owned(uint8_t *data, size_t size, aow_ilb_t *out)
{
    out->storage = data;
    if (parse_library(out, size)) {
        out->slots_sorted = true;
        for (size_t i = 1; i < out->slot_count; ++i) {
            if (out->slots[i - 1].index >= out->slots[i].index) {
                out->slots_sorted = false;
                break;
            }
        }
        return true;
    }
    aow_ilb_free(out);
    return false;
}

bool aow_ilb_load(const void *data, size_t size, aow_ilb_t *out)
{
    if (!out) return false;
    *out = (aow_ilb_t){0};
    if (!data || size < 16) return false;
    uint8_t *copy = aow_malloc(size);
    if (!copy) return false;
    memcpy(copy, data, size);
    return load_owned(copy, size, out);
}

bool aow_ilb_load_file(const char *path, aow_ilb_t *out)
{
    if (!out) return false;
    *out = (aow_ilb_t){0};
    uint8_t *data;
    size_t size;
    return path && aow_file_read_all(path, 0, &data, &size) && load_owned(data, size, out);
}

typedef struct { int64_t left, top, right, bottom; } bounds_t;

/* Some sprites extend above or left of their original drawing origin. */
static void include_crops(const image_t *im, bounds_t *bounds)
{
    if (im->class_id == AOW_ILB_CLASS_NODE) {
        for (size_t i = 0; i < im->child_count; ++i)
            include_crops(&im->children[i], bounds);
        return;
    }
    if (!im->crop_width || !im->crop_height) return;
    int64_t x = (int64_t)im->shift_x + im->crop_x;
    int64_t y = (int64_t)im->shift_y + im->crop_y;
    if (x < bounds->left) bounds->left = x;
    if (y < bounds->top) bounds->top = y;
    if (x + im->crop_width > bounds->right) bounds->right = x + im->crop_width;
    if (y + im->crop_height > bounds->bottom) bounds->bottom = y + im->crop_height;
}

bool aow_ilb_decode_rgba(const aow_ilb_t *lib, uint32_t index,
                         uint8_t **out_rgba, uint32_t *out_width, uint32_t *out_height)
{
    if (!out_rgba || !out_width || !out_height) return false;
    *out_rgba = NULL;
    *out_width = *out_height = 0;
    const slot_t *slot = aow_ilb_resolve_slot(lib, index);
    if (!slot) return false;
    const image_t *im = &slot->image;
    bounds_t bounds = {0, 0, im->original_width, im->original_height};
    include_crops(im, &bounds);
    if (bounds.right - bounds.left > UINT32_MAX || bounds.bottom - bounds.top > UINT32_MAX)
        return false;
    uint32_t w = (uint32_t)(bounds.right - bounds.left);
    uint32_t h = (uint32_t)(bounds.bottom - bounds.top);
    if (!w || !h || (uint64_t)w * h > 67108864) return false;
    canvas_t dst = {aow_calloc((size_t)w * h, 4), w, h, (size_t)w * 4, -bounds.left, -bounds.top};
    if (!dst.data || !render(lib, im, &dst)) {
        aow_free(dst.data);
        return false;
    }
    *out_rgba = dst.data;
    *out_width = w;
    *out_height = h;
    return true;
}

uint32_t aow_ilb_font_line_height(const aow_ilb_t *lib)
{
    uint32_t height = 0;
    if (!lib) return 0;
    if (lib->font_cache) return lib->font_cache->line_height;
    for (size_t i = 0; i < lib->slot_count; ++i) {
        const image_t *im = &lib->slots[i].image;
        if (im->original_height > height) height = im->original_height;
    }
    return height;
}

bool aow_ilb_font_prepare(aow_ilb_t *lib)
{
    if (!lib) return false;
    if (lib->font_cache) return true;
    if (!lib->slots || !lib->slot_count) return false;
    aow_ilb_font_cache_t *cache = aow_calloc(1, sizeof *cache);
    if (!cache) return false;
    cache->line_height = aow_ilb_font_line_height(lib);
    if (!cache->line_height) { aow_free(cache); return false; }
    cache->monochrome = true;
    /* Match soft.c's class-based luma brightening to keep text output identical. */
    for (size_t i = 0; i < lib->slot_count; ++i) {
        const slot_t *slot = &lib->slots[i];
        if (slot->alias_index != AOW_ILB_NO_ALIAS ||
            !slot->image.width || !slot->image.height) continue;
        aow_ilb_class_t cls = slot->image.class_id;
        if (cls != AOW_ILB_CLASS_MASK && cls != AOW_ILB_CLASS_SHADOW &&
            cls != AOW_ILB_CLASS_PICTURE8 && cls != AOW_ILB_CLASS_RLE8) {
            cache->monochrome = false;
            break;
        }
    }
    size_t total_bytes = 0;
    const size_t max_bytes = 4u * 1024u * 1024u;
    for (unsigned c = 0; c < 256; ++c) {
        const slot_t *slot = aow_ilb_resolve_slot(lib, c);
        aow_ilb_glyph_t *g = &cache->glyphs[c];
        g->advance = slot ? slot->image.original_width : 5;
        if (!slot || !g->advance) continue;
        g->width = g->advance;
        g->height = cache->line_height;
        size_t pixels, bytes;
        if (aow_mul_size_overflow(g->width, g->height, &pixels) ||
            aow_mul_size_overflow(pixels, 4, &bytes) || bytes > max_bytes - total_bytes)
            goto fail;
        total_bytes += bytes;
        canvas_t dst = {aow_calloc(pixels, 4),
                        g->width, g->height, (size_t)g->width * 4, 0, 0};
        if (!dst.data || !render(lib, &slot->image, &dst)) {
            aow_free(dst.data);
            goto fail;
        }
        if (cache->monochrome) {
            for (size_t i = 0; i < (size_t)g->width * g->height; ++i) {
                uint8_t *p = dst.data + i * 4;
                if (!p[3]) continue;
                uint8_t luma = p[0] > p[1] ? p[0] : p[1];
                if (p[2] > luma) luma = p[2];
                if (luma) p[0] = p[1] = p[2] = (uint8_t)(luma < 160 ? 180 + luma / 3 : 255);
            }
        }
        g->rgba = dst.data;
        g->present = true;
    }
    lib->font_cache = cache;
    return true;

fail:
    for (size_t i = 0; i < 256; ++i) aow_free(cache->glyphs[i].rgba);
    aow_free(cache);
    return false;
}

const aow_ilb_glyph_t *aow_ilb_font_glyph(const aow_ilb_t *lib, unsigned char ch)
{
    return lib && lib->font_cache ? &lib->font_cache->glyphs[ch] : NULL;
}

static bool font_run(const aow_ilb_t *lib, const char *text, int spacing,
                     aow_ilb_font_case_t mode, canvas_t *dst, uint32_t *width)
{
    if (!lib || !text || (unsigned)mode > AOW_ILB_FONT_LOWERCASE) return false;
    int64_t advance = 0;
    while (*text) {
        unsigned c = (unsigned char)*text++;
        if (mode == AOW_ILB_FONT_UPPERCASE && c >= 'a' && c <= 'z') c -= 32;
        if (mode == AOW_ILB_FONT_LOWERCASE && c >= 'A' && c <= 'Z') c += 32;
        const slot_t *slot = aow_ilb_resolve_slot(lib, c);
        if (dst && slot) {
            canvas_t glyph = *dst;
            glyph.x += advance;
            if (!render(lib, &slot->image, &glyph)) return false;
        }
        advance += (int64_t)(slot ? slot->image.original_width : 5) + spacing;
        if (advance < 0 || advance > UINT32_MAX) return false;
    }
    if (width) *width = (uint32_t)advance;
    return true;
}

bool aow_ilb_font_measure(const aow_ilb_t *lib, const char *text, int spacing,
                          aow_ilb_font_case_t mode, uint32_t *out_width)
{
    if (lib && lib->font_cache) {
        if (!text || !out_width || (unsigned)mode > AOW_ILB_FONT_LOWERCASE) return false;
        int64_t advance = 0;
        while (*text) {
            unsigned c = (unsigned char)*text++;
            if (mode == AOW_ILB_FONT_UPPERCASE && c >= 'a' && c <= 'z') c -= 32;
            if (mode == AOW_ILB_FONT_LOWERCASE && c >= 'A' && c <= 'Z') c += 32;
            advance += (int64_t)lib->font_cache->glyphs[c].advance + spacing;
            if (advance < 0 || advance > UINT32_MAX) return false;
        }
        *out_width = (uint32_t)advance;
        return true;
    }
    return out_width && font_run(lib, text, spacing, mode, NULL, out_width);
}

bool aow_ilb_font_draw_rgba(const aow_ilb_t *lib, const char *text, int spacing,
                            aow_ilb_font_case_t mode, uint8_t *rgba,
                            uint32_t width, uint32_t height, size_t stride,
                            int32_t x, int32_t y)
{
    size_t row;
    if (!rgba || !width || !height || aow_mul_size_overflow(width, 4, &row) ||
        stride < row || height - 1 > (SIZE_MAX - row) / stride) return false;
    canvas_t dst = {rgba, width, height, stride, x, y};
    return font_run(lib, text, spacing, mode, &dst, NULL);
}
