/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "render/aow_render.h"
#include "render/mountain_slots.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

static const aow_color_t owners[] = {
    {210, 58, 48, 255}, {65, 110, 220, 255}, {65, 175, 85, 255},
    {225, 195, 55, 255}, {165, 90, 190, 255}, {225, 135, 45, 255},
    {90, 195, 195, 255}, {210, 210, 210, 255}
};

void aow_render_hex_neighbor(int32_t col, int32_t row, unsigned dir, int32_t *out_col, int32_t *out_row)
{
    static const int dx[6] = {0, 1, 1, 0, -1, -1};
    static const int dy[2][6] = {{-1, -1, 0, 1, 0, -1}, {-1, 0, 1, 1, 1, 0}};
    if (dir >= 6) { *out_col = col; *out_row = row; return; }
    int64_t next_col = (int64_t)col + dx[dir];
    int64_t next_row = (int64_t)row + dy[col & 1][dir];
    *out_col = (int32_t)(next_col < INT32_MIN ? INT32_MIN : next_col > INT32_MAX ? INT32_MAX : next_col);
    *out_row = (int32_t)(next_row < INT32_MIN ? INT32_MIN : next_row > INT32_MAX ? INT32_MAX : next_row);
}

static aow_color_t shade(aow_color_t c, double f)
{
    c.r = (uint8_t)fmin(255.0, c.r * f);
    c.g = (uint8_t)fmin(255.0, c.g * f);
    c.b = (uint8_t)fmin(255.0, c.b * f);
    return c;
}

static aow_color_t terrain_color(aow_hex_terrain_t terrain, aow_hex_layer_t layer,
                                 uint8_t elevation, bool dim)
{
    static const aow_color_t colors[] = {
        {74, 133, 65, 255}, {166, 157, 105, 255}, {194, 170, 105, 255},
        {205, 220, 224, 255}, {42, 100, 160, 255}, {126, 91, 77, 255},
        {99, 98, 91, 255}, {190, 70, 35, 255}
    };
    unsigned int i = (unsigned int)terrain;
    aow_color_t c = colors[i < sizeof(colors) / sizeof(colors[0]) ? i : 0];
    double f = 1.0 + fmin((double)elevation, 8.0) * 0.035;
    if (layer == AOW_LAYER_UNDERGROUND) { c.r = (uint8_t)(c.r * 0.85); c.g = (uint8_t)(c.g * 0.88); }
    if (layer == AOW_LAYER_DEEP_CAVES) { c.r = (uint8_t)(c.r * 0.75); c.g = (uint8_t)(c.g * 0.77); c.b = (uint8_t)(c.b * 0.88); }
    return shade(c, f * (dim ? 0.55 : 1.0));
}

static bool load_library(aow_vfs_t *vfs, const char *path, aow_ilb_t *lib)
{
    uint8_t *data = NULL;
    size_t size = 0;
    bool ok;
    if (!vfs || !aow_vfs_read_file(vfs, path, SIZE_MAX, &data, &size, NULL)) return false;
    ok = aow_ilb_load(data, size, lib);
    free(data);
    return ok;
}

bool aow_hex_renderer_init(aow_hex_renderer_t *hex, aow_renderer_t *renderer, aow_vfs_t *vfs)
{
    static const char *const terrain_paths[] = {
        "Images/TCombat/Base_hex/H_Gr.ILB", "Images/TCombat/Base_hex/H_Dr.ILB",
        "Images/TCombat/Base_hex/H_De.ILB", "Images/TCombat/Base_hex/H_Sn.ILB",
        "Images/TCombat/Base_hex/H_Wa.ILB", "Images/TCombat/Base_hex/H_Wl.ILB",
        "Images/TCombat/Base_hex/H_St.ILB", "Images/TCombat/Base_hex/H_La.ILB"
    };
    static const char *const feature_paths[] = {
        NULL, "Images/TCombat/Gr/zgr_Pine.ILB", "Images/Mountain/MOUNTAIN.ILB",
        "Images/Mountain/MOUNTAIN.ILB", NULL, "Images/EPL_DUNG.ILB", "Images/Str_cave.ILB"
    };
    static const char *const paths[] = {"Images/City1.ILB", "Images/City2.ILB", "Images/City3.ILB", "Images/City4.ILB"};
    size_t i;
    if (!hex || !renderer) return false;
    memset(hex, 0, sizeof(*hex));
    hex->renderer = renderer;
    hex->vfs = vfs;
    for (i = 0; i <= AOW_TERRAIN_LAVA; ++i)
        hex->has_terrain[i] = load_library(vfs, terrain_paths[i], &hex->terrain[i]);
    hex->has_earth = load_library(vfs, "Images/EARTHHEX.ILB", &hex->earth);
    hex->has_water = load_library(vfs, "Images/Waterhex.ILB", &hex->water);
    hex->has_water_anim = load_library(vfs, "Images/WaterAnm.ILB", &hex->water_anim);
    hex->has_unit_shadow = load_library(vfs, "Images/UShadow.ILB", &hex->unit_shadow);
    hex->has_amshell = load_library(vfs, "Images/AMShell.ILB", &hex->amshell);
    hex->has_firesm = load_library(vfs, "Images/Effects/FireSm.ILB", &hex->firesm);
    hex->has_smoke = load_library(vfs, "Images/SMOKE.ILB", &hex->smoke);
    hex->has_gnd_holy = load_library(vfs, "Images/GND_HOLY.ILB", &hex->gnd_holy);
    hex->has_gnd_unholy = load_library(vfs, "Images/GNDUHOLY.ILB", &hex->gnd_unholy);
    hex->has_gnd_poison = load_library(vfs, "Images/GND_POIS.ILB", &hex->gnd_poison);
    hex->has_targhex = load_library(vfs, "Images/Targhex.ILB", &hex->targhex);
    hex->has_icon_move = load_library(vfs, "Int/IconMove.ILB", &hex->icon_move);
    hex->has_scan_obj = load_library(vfs, "Int/ScanObj.ilb", &hex->scan_obj);
    hex->has_hextrans = load_library(vfs, "Images/HEXTRANS.ILB", &hex->hextrans);
    for (i = 0; i < sizeof feature_paths / sizeof feature_paths[0]; ++i)
        if (feature_paths[i]) hex->has_features[i] = load_library(vfs, feature_paths[i], &hex->features[i]);
    for (i = 0; i < 4; ++i) hex->has_cities[i] = load_library(vfs, paths[i], &hex->cities[i]);
    hex->city = hex->cities[0]; /* Borrowed view of the first city library. */
    hex->has_city = hex->has_cities[0];
    hex->has_shields = load_library(vfs, "Int/ShieldsM.ILB", &hex->shields);
    hex->has_flags = load_library(vfs, "Images/Flags.ilb", &hex->flags);
    hex->has_font = load_library(vfs, "Int/Fonts/Age10tb.ILB", &hex->font);
    if (hex->has_font) (void)aow_ilb_font_prepare(&hex->font);
    {
        static const char *const paths_overlay[7] = {
            NULL, "Images/IceHex.ILB", "Images/EARTHHEX.ILB", NULL,
            "Images/GND_HOLY.ILB", "Images/GNDUHOLY.ILB", "Images/GND_POIS.ILB"
        };
        const char *key;
        for (i = 1; i < 7; ++i) if (paths_overlay[i]) {
            key = aow_hex_renderer_ensure_sprite(hex, paths_overlay[i], UINT32_MAX);
            if (key) (void)snprintf(hex->terraform_keys[i], sizeof hex->terraform_keys[i], "%s", key);
        }
        for (i = 0; i < 8; ++i) {
            key = aow_hex_renderer_ensure_sprite(hex, "Images/Effects/Enchant.ILB", (uint32_t)i);
            if (!key) key = aow_hex_renderer_ensure_sprite(hex, "Images/Effects/Enchant.ILB", UINT32_MAX);
            if (key) (void)snprintf(hex->enchant_keys[i], sizeof hex->enchant_keys[i], "%s", key);
        }
    }
    return true;
}

void aow_hex_renderer_destroy(aow_hex_renderer_t *hex)
{
    size_t i;
    if (!hex) return;
    aow_soft_destroy(&hex->minimap_cache);
    aow_ilb_free(&hex->earth); aow_ilb_free(&hex->water);
    aow_ilb_free(&hex->water_anim); aow_ilb_free(&hex->unit_shadow);
    aow_ilb_free(&hex->amshell); aow_ilb_free(&hex->firesm); aow_ilb_free(&hex->smoke);
    aow_ilb_free(&hex->gnd_holy); aow_ilb_free(&hex->gnd_unholy); aow_ilb_free(&hex->gnd_poison);
    aow_ilb_free(&hex->hextrans);
    aow_ilb_free(&hex->targhex); aow_ilb_free(&hex->icon_move);
    aow_ilb_free(&hex->scan_obj);
    for (i = 0; i <= AOW_TERRAIN_LAVA; ++i) aow_ilb_free(&hex->terrain[i]);
    for (i = 0; i < 7; ++i) aow_ilb_free(&hex->features[i]);
    aow_ilb_free(&hex->shields); aow_ilb_free(&hex->flags); aow_ilb_free(&hex->font);
    for (i = 0; i < 4; ++i) aow_ilb_free(&hex->cities[i]);
    for (i = 0; i < hex->extra_lib_count; ++i) {
        aow_free(hex->extra_libs[i].path);
        aow_ilb_free(&hex->extra_libs[i].lib);
    }
    aow_free(hex->extra_libs);
    free(hex->unit_head); free(hex->unit_next);
    memset(hex, 0, sizeof(*hex));
}

static aow_ilb_t *extra_lib_store(aow_hex_renderer_t *hex, const char *key, aow_ilb_t *tmp,
                                  const char **cache_path)
{
    char *copy;
    if (hex->extra_lib_count == hex->extra_lib_cap) {
        size_t cap = hex->extra_lib_cap;
        struct aow_hex_extra_lib *next;
        if (cap > SIZE_MAX / 2) return NULL;
        cap = cap ? cap * 2 : 32;
        if (cap > SIZE_MAX / sizeof(*hex->extra_libs)) return NULL;
        next = aow_realloc(hex->extra_libs, cap * sizeof(*hex->extra_libs));
        if (!next) return NULL;
        hex->extra_libs = next;
        hex->extra_lib_cap = cap;
    }
    copy = aow_strdup(key);
    if (!copy) return NULL;
    hex->extra_libs[hex->extra_lib_count].path = copy;
    hex->extra_libs[hex->extra_lib_count].lib = *tmp;
    *cache_path = copy;
    return &hex->extra_libs[hex->extra_lib_count++].lib;
}

static bool ilb_path_equal(const char *lhs, const char *rhs)
{
    const unsigned char *a = (const unsigned char *)lhs;
    const unsigned char *b = (const unsigned char *)rhs;
    while (*a && *b && tolower(*a) == tolower(*b)) { ++a; ++b; }
    return !*a && !*b;
}

static aow_ilb_t *find_or_load_extra_lib(aow_hex_renderer_t *hex, const char *ilb_path,
                                       const char **out_cache_path)
{
    char norm[256], key[260];
    size_t i, n;
    if (!hex || !hex->renderer || !ilb_path || !*ilb_path) return NULL;
    n = strlen(ilb_path);
    if (n >= sizeof norm) return NULL;
    for (i = 0; i <= n; ++i) norm[i] = ilb_path[i] == '\\' ? '/' : ilb_path[i];
    memcpy(key, "vfs:", 4);
    memcpy(key + 4, norm, n + 1);
    for (i = 0; i < hex->extra_lib_count; ++i) {
        if (ilb_path_equal(hex->extra_libs[i].path, key)) {
            *out_cache_path = hex->extra_libs[i].path;
            return &hex->extra_libs[i].lib;
        }
    }
    const struct { const char *path; aow_ilb_t *lib; } loaded_fx[] = {
        {"vfs:Images/AMShell.ILB", &hex->amshell},
        {"vfs:Images/Effects/FireSm.ILB", &hex->firesm},
        {"vfs:Images/SMOKE.ILB", &hex->smoke},
        {"vfs:Images/GND_HOLY.ILB", &hex->gnd_holy},
        {"vfs:Images/GNDUHOLY.ILB", &hex->gnd_unholy},
        {"vfs:Images/GND_POIS.ILB", &hex->gnd_poison}
    };
    for (i = 0; i < sizeof loaded_fx / sizeof loaded_fx[0]; ++i) {
        if (loaded_fx[i].lib->slot_count && ilb_path_equal(loaded_fx[i].path, key)) {
            *out_cache_path = loaded_fx[i].path;
            return loaded_fx[i].lib;
        }
    }
    aow_ilb_t tmp = {0};
    bool loaded = load_library(hex->vfs, norm, &tmp);
    if (!loaded) {
        char alt[320];
        (void)snprintf(alt, sizeof alt, "Images/%s", norm);
        loaded = load_library(hex->vfs, alt, &tmp);
        if (!loaded) {
            (void)snprintf(alt, sizeof alt, "Int/%s", norm);
            loaded = load_library(hex->vfs, alt, &tmp);
        }
    }
    aow_ilb_t *lib = loaded && tmp.slot_count ? extra_lib_store(hex, key, &tmp, out_cache_path) : NULL;
    if (!lib) aow_ilb_free(&tmp);
    return lib;
}

const char *aow_hex_renderer_ensure_sprite(aow_hex_renderer_t *hex, const char *ilb_path, uint32_t slot_index)
{
    char key_prefix[300];
    const char *cache_path;
    aow_ilb_t *lib = find_or_load_extra_lib(hex, ilb_path, &cache_path);
    aow_sprite_t *sp;
    if (!lib || !lib->slot_count) return NULL;
    (void)snprintf(key_prefix, sizeof key_prefix, "ext:%s", cache_path);
    if (slot_index != UINT32_MAX) {
        sp = aow_sprite_cache_load_ilb_slot(&hex->renderer->cache, lib, key_prefix, slot_index);
        return sp ? sp->key : NULL;
    }
    sp = aow_sprite_cache_load_ilb_slot(&hex->renderer->cache, lib, key_prefix, 101);
    if (!sp && lib->slots) {
        for (size_t s = 0; s < lib->slot_count && !sp; ++s)
            if (lib->slots[s].image.class_id || lib->slots[s].alias_index != AOW_ILB_NO_ALIAS)
                sp = aow_sprite_cache_load_ilb_slot(&hex->renderer->cache, lib, key_prefix, lib->slots[s].index);
    }
    return sp ? sp->key : NULL;
}

const char *aow_hex_renderer_eval_sequence(aow_hex_renderer_t *hex,
    const aow_image_sequence_t *seq, uint32_t anim_tick, bool clamp_end,
    int32_t *out_ox, int32_t *out_oy)
{
    if (!hex || !seq || !seq->library || !*seq->library) return NULL;
    if (out_ox) *out_ox = seq->offset_x;
    if (out_oy) *out_oy = seq->offset_y;
    uint32_t step = ((uint32_t)seq->frame_delay + 1u) * 3u;
    uint32_t frame_step = anim_tick / step;
    if (seq->mode == 1) {
        char key_prefix[300];
        const char *cache_path;
        aow_ilb_t *lib = find_or_load_extra_lib(hex, seq->library, &cache_path);
        if (!lib || !lib->slot_count) return NULL;
        size_t idx = clamp_end ? (frame_step < lib->slot_count ? frame_step : lib->slot_count - 1u)
                               : frame_step % lib->slot_count;
        (void)snprintf(key_prefix, sizeof key_prefix, "ext:%s", cache_path);
        aow_sprite_t *sp = aow_sprite_cache_load_ilb_slot(&hex->renderer->cache, lib,
                                                        key_prefix, lib->slots[idx].index);
        return sp ? sp->key : NULL;
    }

    uint32_t index;
    size_t count = seq->frames.count;
    if (seq->mode == 5 && count > 0) {
        size_t fidx = 0;
        if (count > 1) {
            size_t period = 2u * (count - 1u);
            size_t pos = clamp_end ? (frame_step < period ? frame_step : period) : frame_step % period;
            fidx = pos < count ? pos : period - pos;
        }
        index = (uint32_t)seq->frames.values[fidx];
    } else if (count > 0) {
        size_t fidx = clamp_end ? (frame_step < count ? frame_step : count - 1u) : frame_step % count;
        index = (uint32_t)seq->frames.values[fidx];
    } else {
        index = seq->frame_or_count >= 0 ? (uint32_t)seq->frame_or_count : UINT32_MAX;
    }
    if (index == UINT32_MAX && seq->mode != 0) return NULL;
    const char *key = aow_hex_renderer_ensure_sprite(hex, seq->library, index);
    if (!key && seq->mode == 0 && index != UINT32_MAX)
        key = aow_hex_renderer_ensure_sprite(hex, seq->library, UINT32_MAX);
    return key;
}

static int32_t offset_delta(int32_t overlay, int32_t base)
{
    int64_t delta = (int64_t)overlay - base;
    return (int32_t)(delta < INT32_MIN ? INT32_MIN : delta > INT32_MAX ? INT32_MAX : delta);
}

bool aow_hex_renderer_resolve_unit_frame(aow_hex_renderer_t *hex,
    const aow_ruleset_t *rules, const aow_gfx_def_t *gfx,
    const aow_unit_def_t *unit_def, int32_t facing,
    aow_unit_anim_state_t anim, uint32_t anim_tick, aow_unit_anim_frame_t *out)
{
    size_t i;
    if (!out) return false;
    *out = (aow_unit_anim_frame_t){0};
    if (!hex || !rules) return false;
    bool clamp_end = anim == AOW_UNIT_ANIM_DEATH;
    if (gfx) {
        size_t valid_count = 0;
        size_t preferred_slot = 0;
        size_t count = gfx->images.slots ? gfx->images.count : 0;
        for (i = 0; i < count; ++i) {
            const aow_image_sequence_t *seq = gfx->images.slots[i];
            if (seq && seq->library && *seq->library) ++valid_count;
        }
        if (valid_count > 0) {
            if (count >= 24) {
                size_t dir = (size_t)(facing >= 0 ? facing : 2) % 6u;
                switch (anim) {
                case AOW_UNIT_ANIM_IDLE:   preferred_slot = dir; break;
                case AOW_UNIT_ANIM_WALK:   preferred_slot = 6u + dir; break;
                case AOW_UNIT_ANIM_ATTACK: preferred_slot = 12u + dir; break;
                case AOW_UNIT_ANIM_CAST:
                case AOW_UNIT_ANIM_HURT:   preferred_slot = 18u + dir; break;
                case AOW_UNIT_ANIM_DEATH:
                    preferred_slot = count >= 31 ? 30u : (count == 25 ? 24u : 18u + dir);
                    break;
                default: preferred_slot = dir; break;
                }
                if (count >= 30)
                    out->shadow_key = aow_hex_renderer_eval_sequence(hex, gfx->images.slots[24u + dir],
                                                                    anim_tick, clamp_end, NULL, NULL);
            } else {
                size_t target_ord = (size_t)anim % valid_count;
                size_t ord = 0;
                for (i = 0; i < count; ++i) {
                    const aow_image_sequence_t *seq = gfx->images.slots[i];
                    if (!seq || !seq->library || !*seq->library) continue;
                    if (ord == target_ord) { preferred_slot = i; break; }
                    ++ord;
                }
            }
            for (size_t pass = 0; pass < count; ++pass) {
                size_t idx = (preferred_slot + pass) % count;
                const aow_image_sequence_t *seq = gfx->images.slots[idx];
                int32_t ox, oy;
                out->sprite_key = aow_hex_renderer_eval_sequence(hex, seq, anim_tick, clamp_end, &ox, &oy);
                if (!out->sprite_key) continue;
                out->offset_x = ox;
                out->offset_y = oy;
                if (seq->overlay) {
                    int32_t ov_ox, ov_oy;
                    out->overlay_key = aow_hex_renderer_eval_sequence(hex, seq->overlay, anim_tick,
                                                                     clamp_end, &ov_ox, &ov_oy);
                    if (out->overlay_key) {
                        out->overlay_ox = offset_delta(ov_ox, ox);
                        out->overlay_oy = offset_delta(ov_oy, oy);
                    }
                }
                return true;
            }
        }
        if (gfx->library && *gfx->library && gfx->sprite_index >= 0) {
            out->sprite_key = aow_hex_renderer_ensure_sprite(hex, gfx->library,
                (uint32_t)gfx->sprite_index);
            if (out->sprite_key) return true;
        }
        for (i = 0; i < count; ++i) {
            const aow_image_sequence_t *seq = gfx->images.slots[i];
            if (!seq || !seq->library || !*seq->library) continue;
            out->sprite_key = aow_hex_renderer_ensure_sprite(hex, seq->library, UINT32_MAX);
            if (out->sprite_key) return true;
        }
        if (gfx->library && *gfx->library) {
            out->sprite_key = aow_hex_renderer_ensure_sprite(hex, gfx->library, UINT32_MAX);
            if (out->sprite_key) return true;
        }
    }
    if (unit_def && unit_def->race_id >= 0 && (size_t)unit_def->race_id < rules->race_count) {
        const char *library = rules->races[unit_def->race_id].library;
        if (library && *library)
            out->sprite_key = aow_hex_renderer_ensure_sprite(hex, library, UINT32_MAX);
    }
    return out->sprite_key != NULL;
}

const char *aow_hex_renderer_resolve_unit_anim(aow_hex_renderer_t *hex,
    const aow_ruleset_t *rules, const aow_gfx_def_t *gfx,
    const aow_unit_def_t *unit_def, int32_t facing,
    aow_unit_anim_state_t anim, uint32_t anim_tick)
{
    aow_unit_anim_frame_t frame;
    return aow_hex_renderer_resolve_unit_frame(hex, rules, gfx, unit_def, facing, anim, anim_tick, &frame)
        ? frame.sprite_key : NULL;
}

const char *aow_hex_renderer_ensure_inline_sprite(aow_hex_renderer_t *hex, const char *cache_id,
    const uint8_t *ilb_bytes, size_t ilb_size, uint32_t slot_index)
{
    const char *cache_path = NULL;
    aow_ilb_t *lib = NULL;
    aow_sprite_t *sp;
    char key[296], prefix[300];
    if (!hex || !hex->renderer || !cache_id || !*cache_id || !ilb_bytes || !ilb_size ||
        strlen(cache_id) >= sizeof key - 4) return NULL;
    (void)snprintf(key, sizeof key, "inl:%s", cache_id);
    for (size_t i = 0; i < hex->extra_lib_count; ++i) {
        if (strcmp(hex->extra_libs[i].path, key) == 0) { lib = &hex->extra_libs[i].lib; cache_path = hex->extra_libs[i].path; break; }
    }
    if (!lib) {
        aow_ilb_t tmp = {0};
        if (!aow_ilb_load(ilb_bytes, ilb_size, &tmp) || !tmp.slot_count) { aow_ilb_free(&tmp); return NULL; }
        lib = extra_lib_store(hex, key, &tmp, &cache_path);
        if (!lib) { aow_ilb_free(&tmp); return NULL; }
    }
    (void)snprintf(prefix, sizeof prefix, "ext:%s", cache_path);
    sp = aow_sprite_cache_load_ilb_slot(&hex->renderer->cache, lib, prefix,
                                        slot_index == UINT32_MAX ? 0 : slot_index);
    if (slot_index == UINT32_MAX && !sp && lib->slots)
        for (size_t i = 0; i < lib->slot_count && !sp; ++i)
            if (lib->slots[i].image.class_id || lib->slots[i].alias_index != AOW_ILB_NO_ALIAS)
                sp = aow_sprite_cache_load_ilb_slot(&hex->renderer->cache, lib, prefix, lib->slots[i].index);
    return sp ? sp->key : NULL;
}

static bool valid_map(const aow_hex_render_map_t *map)
{
    return map && (unsigned int)map->active_layer < AOW_LAYER_COUNT &&
           map->layers[map->active_layer] && map->width && map->height &&
           (size_t)map->width <= SIZE_MAX / (size_t)map->height;
}

static const aow_hex_render_cell_t *cell_at(const aow_hex_render_map_t *map, int32_t col, int32_t row)
{
    if (col < 0 || row < 0 || (uint32_t)col >= map->width || (uint32_t)row >= map->height) return NULL;
    return &map->layers[map->active_layer][(size_t)(uint32_t)row * map->width + (uint32_t)col];
}

static bool shrouded(const aow_hex_render_map_t *map, const aow_hex_render_cell_t *cell)
{
    return map->show_fog && cell->fog == AOW_FOG_SHROUD;
}

static aow_sprite_t *slot(aow_renderer_t *renderer, const aow_ilb_t *lib, const char *prefix, uint32_t index)
{
    if (!lib->slot_count) return NULL;
    aow_sprite_t *sp = aow_sprite_cache_load_ilb_slot(&renderer->cache, lib, prefix, index);
    if (!sp && lib->slots) {
        sp = aow_sprite_cache_load_ilb_slot(&renderer->cache, lib, prefix,
                                            lib->slots[index % lib->slot_count].index);
        for (size_t s = 0; s < lib->slot_count && !sp; ++s) {
            if (lib->slots[s].image.class_id || lib->slots[s].alias_index != AOW_ILB_NO_ALIAS) {
                sp = aow_sprite_cache_load_ilb_slot(&renderer->cache, lib, prefix, lib->slots[s].index);
            }
        }
    }
    return sp;
}

static int32_t clamp_i32(double v)
{
    if (isnan(v)) return 0;
    if (v <= INT32_MIN / 2) return INT32_MIN / 2;
    if (v >= INT32_MAX / 2) return INT32_MAX / 2;
    return (int32_t)v;
}

static aow_surface_t map_view(aow_renderer_t *r)
{
    aow_surface_t view = r->framebuffer;
    aow_rect_t v = r->viewport;
    view.rgba += (size_t)v.y * view.stride + (size_t)v.x * 4;
    view.width = v.w; view.height = v.h; view.owned = false;
    return view;
}

static void line(aow_surface_t *s, double x1, double y1, double x2, double y2, aow_color_t c)
{
    aow_soft_line(s, clamp_i32(round(x1)), clamp_i32(round(y1)), clamp_i32(round(x2)), clamp_i32(round(y2)), c);
}

static void sprite_center(aow_renderer_t *r, aow_sprite_t *sprite, double x, double y,
                          double w, double h, aow_color_t tint)
{
    aow_rect_t dst = {clamp_i32(floor(x - w / 2) + r->viewport.x), clamp_i32(floor(y - h / 2) + r->viewport.y),
                      clamp_i32(fmax(1.0, ceil(w))), clamp_i32(fmax(1.0, ceil(h)))};
    aow_renderer_draw_sprite(r, sprite, dst, tint);
}

static void sprite_center_flip(aow_renderer_t *r, aow_sprite_t *sprite, double x, double y,
                               double w, double h, aow_color_t tint)
{
    if (!r || !sprite || !sprite->surface.rgba || !sprite->surface.width || !sprite->surface.height ||
        !r->framebuffer.rgba) return;
    aow_rect_t dst = {clamp_i32(floor(x - w / 2) + r->viewport.x), clamp_i32(floor(y - h / 2) + r->viewport.y),
                      clamp_i32(fmax(1.0, ceil(w))), clamp_i32(fmax(1.0, ceil(h)))};
    int32_t vx0 = r->viewport.x, vy0 = r->viewport.y;
    int32_t vx1 = vx0 + r->viewport.w, vy1 = vy0 + r->viewport.h;
    if (vx0 < 0) vx0 = 0;
    if (vy0 < 0) vy0 = 0;
    if (vx1 > (int32_t)r->framebuffer.width) vx1 = (int32_t)r->framebuffer.width;
    if (vy1 > (int32_t)r->framebuffer.height) vy1 = (int32_t)r->framebuffer.height;
    int32_t x0 = dst.x < vx0 ? vx0 : dst.x;
    int32_t y0 = dst.y < vy0 ? vy0 : dst.y;
    int32_t x1 = dst.x + dst.w > vx1 ? vx1 : dst.x + dst.w;
    int32_t y1 = dst.y + dst.h > vy1 ? vy1 : dst.y + dst.h;
    if (x0 >= x1 || y0 >= y1 || dst.w <= 0 || dst.h <= 0) return;
    const aow_surface_t *src = &sprite->surface;
    for (int32_t dy = y0; dy < y1; ++dy) {
        uint32_t sy = (uint32_t)(((int64_t)(dy - dst.y) * src->height) / dst.h);
        if (sy >= src->height) sy = src->height - 1u;
        const uint8_t *srow = src->rgba + (size_t)sy * src->stride;
        uint8_t *drow = r->framebuffer.rgba + (size_t)dy * r->framebuffer.stride;
        for (int32_t dx = x0; dx < x1; ++dx) {
            uint32_t sx = (uint32_t)(((int64_t)(dst.w - 1 - (dx - dst.x)) * src->width) / dst.w);
            if (sx >= src->width) sx = src->width - 1u;
            const uint8_t *sp = srow + (size_t)sx * 4u;
            uint32_t sa = ((uint32_t)sp[3] * tint.a + 127u) / 255u;
            if (!sa) continue;
            uint8_t *dp = drow + (size_t)dx * 4u;
            uint32_t sr = ((uint32_t)sp[0] * tint.r + 127u) / 255u;
            uint32_t sg = ((uint32_t)sp[1] * tint.g + 127u) / 255u;
            uint32_t sb = ((uint32_t)sp[2] * tint.b + 127u) / 255u;
            if (sa == 255u) {
                dp[0] = (uint8_t)sr; dp[1] = (uint8_t)sg; dp[2] = (uint8_t)sb; dp[3] = 255u;
            } else {
                uint32_t ia = 255u - sa;
                dp[0] = (uint8_t)((sr * sa + dp[0] * ia + 127u) / 255u);
                dp[1] = (uint8_t)((sg * sa + dp[1] * ia + 127u) / 255u);
                dp[2] = (uint8_t)((sb * sa + dp[2] * ia + 127u) / 255u);
                dp[3] = (uint8_t)(sa + (dp[3] * ia + 127u) / 255u);
            }
        }
    }
    r->sw_dirty = true;
}

typedef struct {
    double w, h, col_step, row_step, half_row, origin_x, origin_y;
} hex_proj_t;

static inline void proj_hex(const hex_proj_t *p, int32_t col, int32_t row, double *x, double *y)
{
    *x = p->origin_x + (double)col * p->col_step;
    *y = p->origin_y + (double)row * p->row_step + ((col & 1) ? p->half_row : 0.0);
}

static void target_hex(aow_hex_renderer_t *hex, aow_surface_t *s, const hex_proj_t *proj,
                       double x, double y, uint32_t index, aow_color_t color)
{
    aow_sprite_t *sp = hex->has_targhex ? slot(hex->renderer, &hex->targhex, "hex-target", index) : NULL;
    double w = proj->w, h = proj->h;
    if (sp) sprite_center(hex->renderer, sp, x, y, w, h, color);
    else aow_soft_draw_hex(s, x, y, w, h, color, (aow_color_t){0, 0, 0, 0});
}

typedef enum { DRAW_TERRAIN, DRAW_TRANSITIONS, DRAW_ROADS, DRAW_OBJECTS } draw_cell_pass_t;

static bool draw_anim_seq_chain(aow_hex_renderer_t *hex, const aow_camera_t *cam,
                                const aow_image_sequence_t *seq, uint32_t tick,
                                double x, double anchor_y, aow_color_t tint)
{
    int32_t base_ox = 0, base_oy = 0;
    bool drawn = false;
    for (unsigned depth = 0; seq && depth < 4; ++depth, seq = seq->overlay) {
        int32_t ox, oy;
        const char *key = aow_hex_renderer_eval_sequence(hex, seq, tick, false, &ox, &oy);
        if (!key) continue;
        aow_sprite_t *sp = aow_sprite_cache_get(&hex->renderer->cache, key);
        if (!sp) continue;
        double sw = sp->surface.width * cam->zoom, sh = sp->surface.height * cam->zoom;
        if (!drawn) {
            base_ox = ox;
            base_oy = oy;
            drawn = true;
        }
        sprite_center(hex->renderer, sp, x + offset_delta(ox, base_ox) * cam->zoom,
                      anchor_y - sh * 0.5 + offset_delta(oy, base_oy) * cam->zoom, sw, sh, tint);
    }
    return drawn;
}

static void draw_cell(aow_hex_renderer_t *hex, const aow_hex_render_map_t *map,
                      const aow_camera_t *cam, const hex_proj_t *proj, int32_t col, int32_t row, draw_cell_pass_t pass)
{
    aow_renderer_t *r = hex->renderer;
    const aow_hex_render_cell_t *c = cell_at(map, col, row);
    if (!c) return;
    uint32_t tick = map->anim_tick ? map->anim_tick : map->water_anim_frame * 8u;
    bool hidden = shrouded(map, c);
    if (pass != DRAW_TERRAIN && hidden) return;
    if (pass == DRAW_TRANSITIONS && col != 0 && row != 0 &&
        (uint32_t)col != map->width - 1 && (uint32_t)row != map->height - 1 &&
        (!hex->has_hextrans || (c->terrain != AOW_TERRAIN_WATER && c->terrain != AOW_TERRAIN_LAVA))) return;
    if (pass == DRAW_ROADS && !map->show_grid && !c->road_sprite_key && c->owner == UINT32_MAX &&
        !(c->flags & (AOW_CELL_FLAG_ROAD | AOW_CELL_FLAG_BRIDGE | AOW_CELL_FLAG_RIVER)) &&
        !c->road_arm_keys[0] && !c->road_arm_keys[1] && !c->road_arm_keys[2] &&
        !c->road_arm_keys[3] && !c->road_arm_keys[4] && !c->road_arm_keys[5]) return;
    if (pass == DRAW_OBJECTS && !c->overlay_sprite_key && !c->structure_sprite_key &&
        !c->overlay_anim_seq && !c->structure_anim_seq && !c->cell_fx_flags &&
        c->feature == AOW_FEATURE_NONE && !c->enchanted &&
        !(c->flags & (AOW_CELL_FLAG_GATEWAY_UP | AOW_CELL_FLAG_GATEWAY_DOWN | AOW_CELL_FLAG_EVENT_SIGN))) return;
    aow_surface_t view = map_view(r), *s = &view;
    r->sw_dirty = true;
    double x, y, w = proj->w, h = proj->h;
    double terrain_bleed = cam->zoom != 1.0 ? 3.0 : 0.0;
    bool dim = map->show_fog && c->fog == AOW_FOG_EXPLORED;
    aow_color_t dark = {24, 28, 33, 255}, white = {255, 255, 255, 255};
    aow_color_t base = terrain_color(c->terrain, map->active_layer, c->elevation, dim);
    aow_color_t tint = shade(white, dim ? 0.55 : 1.0);
    aow_sprite_t *sp = NULL;
    proj_hex(proj, col, row, &x, &y);
    if (hidden) {
        aow_color_t no_stroke = {0, 0, 0, 0}, opaque_black = {0, 0, 0, 255};
        if (pass == DRAW_TERRAIN) aow_soft_draw_hex(s, x, y, w, h, no_stroke, opaque_black);
        return;
    }
    if (map->active_layer == AOW_LAYER_UNDERGROUND) { tint.r = (uint8_t)(tint.r * 0.85); tint.g = (uint8_t)(tint.g * 0.88); }
    if (map->active_layer == AOW_LAYER_DEEP_CAVES) { tint.r = (uint8_t)(tint.r * 0.75); tint.g = (uint8_t)(tint.g * 0.77); tint.b = (uint8_t)(tint.b * 0.88); }
    if (pass == DRAW_OBJECTS) goto draw_objects;
    if (pass == DRAW_ROADS) goto draw_roads;
    if (pass == DRAW_TRANSITIONS) {
        if (hex->has_hextrans && (c->terrain == AOW_TERRAIN_WATER || c->terrain == AOW_TERRAIN_LAVA)) {
            for (unsigned d = 0; d < 6; ++d) {
                int32_t nx, ny;
                uint32_t base_index = 0;
                aow_render_hex_neighbor(col, row, d, &nx, &ny);
                const aow_hex_render_cell_t *n = cell_at(map, nx, ny);
                if (!n || shrouded(map, n) || n->terrain == AOW_TERRAIN_WATER || n->terrain == AOW_TERRAIN_LAVA) continue;
                if (c->terrain == AOW_TERRAIN_LAVA) base_index = 96;
                else if (map->active_layer != AOW_LAYER_SURFACE) base_index = 96;
                else switch (n->terrain) {
                    case AOW_TERRAIN_GRASS: base_index = 16; break;
                    case AOW_TERRAIN_DESERT: base_index = 32; break;
                    case AOW_TERRAIN_SNOW: base_index = 48; break;
                    case AOW_TERRAIN_PLAINS: base_index = 64; break;
                    case AOW_TERRAIN_WASTELAND: base_index = 80; break;
                    default: break;
                }
                uint32_t index = base_index + ((d + 1u) % 6u);
                if (index < hex->hextrans.slot_count) {
                    sp = slot(r, &hex->hextrans, "hex-trans", index);
                    if (sp) {
                        double sw = sp->surface.width * cam->zoom, sh = sp->surface.height * cam->zoom;
                        double tpad = cam->zoom != 1.0 ? 0.5 : 0.0;
                        sprite_center(r, sp, x + 3.0 * cam->zoom, y + 4.0 * cam->zoom, sw + tpad, sh + tpad, tint);
                    }
                }
            }
        }
        if (col == 0 || row == 0 || (uint32_t)col == map->width - 1 || (uint32_t)row == map->height - 1) {
            static const double vx[] = {-0.375, 0.375, 1.0, 0.375, -0.375, -1.0};
            static const double vy[] = {-1.0, -1.0, 0.0, 1.0, 1.0, 0.0};
            for (unsigned d = 0; d < 6; ++d) {
                int32_t nx, ny;
                aow_render_hex_neighbor(col, row, d, &nx, &ny);
                if (!cell_at(map, nx, ny))
                    line(s, x + w * 0.5 * vx[d], y + h * 0.5 * vy[d],
                         x + w * 0.5 * vx[(d + 1) % 6], y + h * 0.5 * vy[(d + 1) % 6],
                         (aow_color_t){0, 0, 0, 110});
            }
        }
        return;
    }
    if (c->terrain == AOW_TERRAIN_WATER) {
        if (hex->has_terrain[AOW_TERRAIN_WATER])
            sp = slot(r, &hex->terrain[AOW_TERRAIN_WATER], "hex-terrain-water", c->variant);
        if (sp) sprite_center(r, sp, x, y, w + terrain_bleed, h + terrain_bleed, tint);
        else {
            double offset = (double)(map->water_anim_frame % 4) * h / 32.0;
            aow_soft_draw_hex(s, x, y, w, h, shade(base, 0.8), base);
            line(s, x - w * 0.22, y + offset, x + w * 0.13, y + offset, shade(base, 1.35));
        }
        if (hex->has_water_anim && hex->water_anim.slot_count && hex->water_anim.slots) {
            size_t idx = (tick / 4u + (uint32_t)col * 7u + (uint32_t)row * 13u) % hex->water_anim.slot_count;
            sp = slot(r, &hex->water_anim, "hex-water-anim", hex->water_anim.slots[idx].index);
            tint.a = 180;
            if (sp) sprite_center(r, sp, x, y, w, h * 34.0 / 32.0, tint);
        }
        goto terrain_overlay;
    }
    sp = c->terrain_sprite_key ? aow_sprite_cache_get(&r->cache, c->terrain_sprite_key) : NULL;
    if (!sp && (unsigned)c->terrain <= AOW_TERRAIN_LAVA && hex->has_terrain[c->terrain] &&
        hex->terrain[c->terrain].slot_count) {
        char tpfx[24];
        snprintf(tpfx, sizeof tpfx, "hex-terrain-%u", (unsigned)c->terrain);
        sp = aow_sprite_cache_load_ilb_slot(&r->cache, &hex->terrain[c->terrain], tpfx, c->variant);
    }
    if (!sp && hex->has_earth)
        sp = slot(r, &hex->earth, "hex-earth", c->variant);
    if (sp) {
        sprite_center(r, sp, x, y, w + terrain_bleed, h + terrain_bleed, tint);
    } else {
        aow_soft_draw_hex(s, x, y, w, h, shade(base, 0.8), base);
    }
terrain_overlay:
    if (c->terraform_overlay > 0 && c->terraform_overlay <= 6) {
        static const aow_color_t colors[7] = {
            {0, 0, 0, 0}, {155, 220, 255, 80}, {190, 150, 90, 70},
            {80, 195, 95, 55}, {245, 230, 130, 75}, {110, 45, 130, 80},
            {95, 190, 55, 75}
        };
        const aow_ilb_t *lib = NULL;
        const char *pfx = NULL;
        if (c->terraform_overlay == 4 && hex->has_gnd_holy) {
            lib = &hex->gnd_holy;
            pfx = "hex-gnd-holy";
        } else if (c->terraform_overlay == 5 && hex->has_gnd_unholy) {
            lib = &hex->gnd_unholy;
            pfx = "hex-gnd-unholy";
        } else if (c->terraform_overlay == 6 && hex->has_gnd_poison) {
            lib = &hex->gnd_poison;
            pfx = "hex-gnd-poison";
        }
        sp = NULL;
        if (lib && lib->slot_count && lib->slots) {
            size_t idx = (tick / 6u + (uint32_t)col * 3u + (uint32_t)row * 7u) % lib->slot_count;
            sp = slot(r, lib, pfx, lib->slots[idx].index);
        }
        if (!sp) {
            const char *key = hex->terraform_keys[c->terraform_overlay];
            sp = *key ? aow_sprite_cache_get(&r->cache, key) : NULL;
        }
        if (sp) sprite_center(r, sp, x, y, w, h, shade(white, dim ? 0.55 : 1.0));
        else aow_soft_draw_hex(s, x, y, w, h, (aow_color_t){0, 0, 0, 0},
                               shade(colors[c->terraform_overlay], dim ? 0.55 : 1.0));
    }
    return;
draw_roads:
    ; bool road_drawn = false, bridge_drawn = false;
    for (unsigned d = 0; d < 6; ++d) {
        sp = c->road_arm_keys[d] ? aow_sprite_cache_get(&r->cache, c->road_arm_keys[d]) : NULL;
        if (sp) { sprite_center(r, sp, round(x), round(y), sp->surface.width * cam->zoom, sp->surface.height * cam->zoom, tint); road_drawn = true; }
    }
    sp = !road_drawn && c->road_sprite_key ? aow_sprite_cache_get(&r->cache, c->road_sprite_key) : NULL;
    if (sp) { sprite_center(r, sp, round(x), round(y), sp->surface.width * cam->zoom, sp->surface.height * cam->zoom, tint); road_drawn = true; if (c->flags & AOW_CELL_FLAG_BRIDGE) bridge_drawn = true; }
    if (c->flags & AOW_CELL_FLAG_RIVER) { aow_color_t river = shade((aow_color_t){48, 130, 195, 255}, dim ? 0.55 : 1); river.a = 180; line(s, x - w * 0.35, y - h * 0.15, x + w * 0.35, y + h * 0.15, river); }
    if (!road_drawn && (c->flags & AOW_CELL_FLAG_ROAD)) { aow_color_t road = shade((aow_color_t){195, 165, 115, 255}, dim ? 0.55 : 1); road.a = 180; line(s, x - w * 0.35, y + h * 0.15, x + w * 0.35, y - h * 0.15, road); }
    if ((c->flags & AOW_CELL_FLAG_BRIDGE) && !bridge_drawn) {
        aow_color_t stone = shade((aow_color_t){175, 170, 155, 255}, dim ? 0.55 : 1.0);
        aow_color_t shadow = shade((aow_color_t){85, 82, 75, 255}, dim ? 0.55 : 1.0);
        line(s, x - w * 0.20, y + h * 0.14, x - w * 0.10, y - h * 0.01, stone);
        line(s, x - w * 0.10, y - h * 0.01, x + w * 0.10, y - h * 0.10, stone);
        line(s, x + w * 0.10, y - h * 0.10, x + w * 0.20, y - h * 0.06, stone);
        line(s, x - w * 0.14, y + h * 0.14, x - w * 0.06, y + h * 0.04, shadow);
        line(s, x - w * 0.06, y + h * 0.04, x + w * 0.09, y - h * 0.03, shadow);
        line(s, x + w * 0.09, y - h * 0.03, x + w * 0.14, y, shadow);
    }
    if (c->owner != UINT32_MAX) {
        static const double vx[] = {-0.375, 0.375, 1.0, 0.375, -0.375, -1.0};
        static const double vy[] = {-1.0, -1.0, 0.0, 1.0, 1.0, 0.0};
        aow_color_t border = shade(owners[c->owner % 8], dim ? 0.65 : 1.0);
        border.a = 155;
        for (unsigned d = 0; d < 6; ++d) {
            int32_t nx, ny;
            aow_render_hex_neighbor(col, row, d, &nx, &ny);
            const aow_hex_render_cell_t *nb = cell_at(map, nx, ny);
            if (!nb || nb->owner != c->owner) {
                line(s, x + w * 0.5 * vx[d], y + h * 0.5 * vy[d],
                     x + w * 0.5 * vx[(d + 1) % 6], y + h * 0.5 * vy[(d + 1) % 6], border);
            }
        }
    }
    if (map->show_grid) aow_soft_draw_hex(s, x, y, w, h, (aow_color_t){20, 25, 20, 180}, (aow_color_t){0, 0, 0, 0});
    return;
draw_objects:;
    aow_sprite_t *osp = c->overlay_sprite_key ? aow_sprite_cache_get(&r->cache, c->overlay_sprite_key) : NULL;
    if (osp) {
        double sw = osp->surface.width * cam->zoom, sh = osp->surface.height * cam->zoom;
        sprite_center(r, osp, x, y + h * 0.45 - sh * 0.5, sw, sh, tint);
    }
    bool overlay_drawn = c->overlay_anim_seq &&
        draw_anim_seq_chain(hex, cam, c->overlay_anim_seq, tick, x, y + h * 0.45, tint);
    bool has_overlay = overlay_drawn || osp != NULL;
    aow_sprite_t *ssp = c->structure_sprite_key ? aow_sprite_cache_get(&r->cache, c->structure_sprite_key) : NULL;
    if (ssp) {
        double sw = ssp->surface.width * cam->zoom, sh = ssp->surface.height * cam->zoom;
        sprite_center(r, ssp, x, y + h * 0.48 - sh * 0.5, sw, sh, tint);
    }
    bool struct_drawn = c->structure_anim_seq &&
        draw_anim_seq_chain(hex, cam, c->structure_anim_seq, tick, x, y + h * 0.48, tint);
    bool has_structure = struct_drawn || ssp != NULL;
    if (has_structure && c->feature == AOW_FEATURE_CITY && c->owner != UINT32_MAX) {
        aow_color_t banner = shade(owners[c->owner % 8], dim ? 0.55 : 1.0);
        uint32_t frame = 22u + ((tick / 6u + (uint32_t)col + (uint32_t)row) % 12u);
        sp = hex->has_flags ? aow_sprite_cache_load_ilb_slot(&r->cache, &hex->flags, "hex-flags", frame) : NULL;
        if (!sp && hex->has_flags) sp = aow_sprite_cache_load_ilb_slot(&r->cache, &hex->flags, "hex-flags", c->owner);
        if (sp) sprite_center(r, sp, x + w * 0.12, y - h * 0.22, w * 0.22, h * 0.25, banner);
        else aow_soft_fill_rect(s, (aow_rect_t){clamp_i32(x + w * 0.05), clamp_i32(y - h * 0.28), clamp_i32(fmax(1, w * 0.2)), clamp_i32(fmax(1, h * 0.12))}, banner);
    }
    if (!has_structure && c->feature == AOW_FEATURE_CITY) {
        unsigned int n = c->variant % 4;
        char prefix[24];
        snprintf(prefix, sizeof(prefix), "hex-city-%u", n);
        sp = hex->has_cities[n] ? slot(r, &hex->cities[n], prefix, c->variant) : NULL;
        if (sp) sprite_center(r, sp, x, y, w * 0.7, h * 0.7, shade(white, dim ? 0.55 : 1));
        else {
            aow_soft_fill_rect(s, (aow_rect_t){clamp_i32(x - w * 0.22), clamp_i32(y - h * 0.13), clamp_i32(w * 0.44), clamp_i32(h * 0.28)}, shade((aow_color_t){185, 180, 160, 255}, dim ? 0.55 : 1));
            aow_soft_stroke_rect(s, (aow_rect_t){clamp_i32(x - w * 0.22), clamp_i32(y - h * 0.13), clamp_i32(w * 0.44), clamp_i32(h * 0.28)}, dark);
        }
        if (c->owner != UINT32_MAX) {
            aow_color_t banner = shade(owners[c->owner % 8], dim ? 0.55 : 1);
            uint32_t frame = 22u + ((tick / 6u + (uint32_t)col + (uint32_t)row) % 12u);
            sp = hex->has_flags ? aow_sprite_cache_load_ilb_slot(&r->cache, &hex->flags, "hex-flags", frame) : NULL;
            if (!sp && hex->has_flags) sp = aow_sprite_cache_load_ilb_slot(&r->cache, &hex->flags, "hex-flags", c->owner);
            if (sp) sprite_center(r, sp, x + w * 0.12, y - h * 0.22, w * 0.22, h * 0.25, banner);
            else aow_soft_fill_rect(s, (aow_rect_t){clamp_i32(x + w * 0.05), clamp_i32(y - h * 0.28), clamp_i32(fmax(1, w * 0.2)), clamp_i32(fmax(1, h * 0.12))}, banner);
        }
    } else if (!has_structure && c->feature != AOW_FEATURE_NONE &&
               (!has_overlay || (c->feature != AOW_FEATURE_FOREST && c->feature != AOW_FEATURE_HILLS && c->feature != AOW_FEATURE_MOUNTAIN))) {
        if ((unsigned)c->feature < 7 && hex->has_features[c->feature]) {
            char fpfx[24];
            snprintf(fpfx, sizeof fpfx, "hex-feature-%u", (unsigned)c->feature);
            if (c->feature == AOW_FEATURE_HILLS || c->feature == AOW_FEATURE_MOUNTAIN) {
                uint32_t index = aow_mountain_slot(c->terrain, c->feature, (uint32_t)col, (uint32_t)row);
                sp = index < 30u ? aow_sprite_cache_load_ilb_slot(&r->cache,
                    &hex->features[c->feature], fpfx, index) : NULL;
            } else {
                sp = slot(r, &hex->features[c->feature], fpfx, c->variant);
            }
            if (sp) {
                if (c->feature == AOW_FEATURE_FOREST)
                    sprite_center(r, sp, x, y - h * 0.22, w * 1.15, h * 1.45, shade(white, dim ? 0.55 : 1));
                else
                    sprite_center(r, sp, x, y, w * 0.88, h * 0.92, shade(white, dim ? 0.55 : 1));
                goto feature_done;
            }
        }
        aow_color_t feature = shade((aow_color_t){50, 66, 45, 255}, dim ? 0.55 : 1);
        if (c->feature == AOW_FEATURE_MOUNTAIN || c->feature == AOW_FEATURE_HILLS) feature = shade((aow_color_t){135, 130, 115, 255}, dim ? 0.55 : 1);
        if (c->feature == AOW_FEATURE_RUINS || c->feature == AOW_FEATURE_GATEWAY) feature = shade((aow_color_t){190, 180, 145, 255}, dim ? 0.55 : 1);
        line(s, x - w * 0.2, y + h * 0.12, x, y - h * 0.2, feature);
        line(s, x, y - h * 0.2, x + w * 0.2, y + h * 0.12, feature);
        line(s, x - w * 0.2, y + h * 0.12, x + w * 0.2, y + h * 0.12, feature);
feature_done:;
    }
    if (c->flags & (AOW_CELL_FLAG_GATEWAY_UP | AOW_CELL_FLAG_GATEWAY_DOWN)) {
        double d = (c->flags & AOW_CELL_FLAG_GATEWAY_UP) ? -1.0 : 1.0;
        aow_color_t marker = shade((aow_color_t){245, 220, 100, 255}, dim ? 0.55 : 1);
        line(s, x, y - d * h * 0.08, x, y + d * h * 0.13, marker);
        line(s, x, y + d * h * 0.13, x - w * 0.08, y + d * h * 0.05, marker);
        line(s, x, y + d * h * 0.13, x + w * 0.08, y + d * h * 0.05, marker);
    }
    if (c->flags & AOW_CELL_FLAG_EVENT_SIGN) {
        int32_t sx = clamp_i32(x - w * 0.25), sy = clamp_i32(y + h * 0.15);
        aow_color_t post = shade((aow_color_t){120, 86, 48, 255}, dim ? 0.55 : 1.0);
        aow_color_t scroll = shade((aow_color_t){236, 218, 168, 255}, dim ? 0.55 : 1.0);
        aow_color_t ink = shade((aow_color_t){74, 52, 26, 255}, dim ? 0.55 : 1.0);
        aow_soft_fill_rect(s, (aow_rect_t){sx + 2, sy + 2, 2, 6}, post);
        aow_soft_fill_rect(s, (aow_rect_t){sx - 2, sy - 3, 9, 6}, scroll);
        aow_soft_stroke_rect(s, (aow_rect_t){sx - 2, sy - 3, 9, 6}, ink);
        aow_soft_fill_rect(s, (aow_rect_t){sx, sy - 1, 5, 1}, ink);
        aow_soft_fill_rect(s, (aow_rect_t){sx, sy + 1, 4, 1}, ink);
    }
    if (c->enchanted) {
        uint32_t frame = (map->water_anim_frame + (uint32_t)col * 3u + (uint32_t)row * 7u) % 8u;
        const char *key = hex->enchant_keys[frame];
        sp = *key ? aow_sprite_cache_get(&r->cache, key) : NULL;
        if (sp) {
            sprite_center(r, sp, x, y, sp->surface.width * cam->zoom,
                          sp->surface.height * cam->zoom, tint);
        } else {
            static const double dx[4] = {-0.20, 0.16, -0.08, 0.23};
            static const double dy[4] = {-0.16, -0.10, 0.14, 0.12};
            for (unsigned i = 0; i < 4; ++i) {
                aow_color_t glint = {255, 220, 105, (uint8_t)(100u + ((frame + i * 2u) % 8u) * 20u)};
                glint = shade(glint, dim ? 0.55 : 1.0);
                aow_soft_fill_rect(s, (aow_rect_t){clamp_i32(x + w * dx[i]),
                    clamp_i32(y + h * dy[i]), 2, 2}, glint);
            }
        }
    }
    if ((c->cell_fx_flags & AOW_CELL_FX_SMOKE) && hex->has_smoke && hex->smoke.slot_count && hex->smoke.slots) {
        size_t idx = (tick / 4u + (uint32_t)col * 5u + (uint32_t)row * 11u) % hex->smoke.slot_count;
        sp = slot(r, &hex->smoke, "hex-fx-smoke", hex->smoke.slots[idx].index);
        if (sp) {
            aow_color_t fx = tint;
            fx.a = 210;
            sprite_center(r, sp, x, y - h * 0.35, sp->surface.width * cam->zoom, sp->surface.height * cam->zoom, fx);
        }
    }
    if ((c->cell_fx_flags & AOW_CELL_FX_FIREWALL) && hex->has_firesm && hex->firesm.slot_count && hex->firesm.slots) {
        size_t idx = (tick / 4u + (uint32_t)col * 3u + (uint32_t)row * 9u) % hex->firesm.slot_count;
        sp = slot(r, &hex->firesm, "hex-fx-firesm", hex->firesm.slots[idx].index);
        if (sp) {
            aow_color_t fx = tint;
            fx.a = 220;
            sprite_center(r, sp, x, y - h * 0.10, sp->surface.width * cam->zoom, sp->surface.height * cam->zoom, fx);
        }
    }
    if ((c->cell_fx_flags & AOW_CELL_FX_AMSHELL) && hex->has_amshell && hex->amshell.slot_count && hex->amshell.slots) {
        size_t idx = (tick / 4u + (uint32_t)col * 7u + (uint32_t)row * 5u) % hex->amshell.slot_count;
        sp = slot(r, &hex->amshell, "hex-fx-amshell", hex->amshell.slots[idx].index);
        if (sp) {
            aow_color_t fx = tint;
            fx.a = 165;
            sprite_center(r, sp, x, y - h * 0.15, sp->surface.width * cam->zoom, sp->surface.height * cam->zoom, fx);
        }
    }
    if (c->cell_fx_flags & AOW_CELL_FX_THORNS) {
        unsigned phase = (tick / 4u) % 12u;
        unsigned step = phase <= 6u ? phase : 12u - phase;
        aow_color_t thorn = shade((aow_color_t){58, 165, 58, (uint8_t)(160u + step * 14u)}, dim ? 0.55 : 1.0);
        aow_soft_draw_hex(s, x, y, w * 0.92, h * 0.92, thorn, (aow_color_t){0, 0, 0, 0});
    }
}

bool aow_hex_renderer_draw(aow_hex_renderer_t *hex, const aow_hex_render_map_t *map, const aow_camera_t *camera)
{
    aow_hex_bounds_t b;
    aow_surface_t view, *s;
    int32_t row, col;
    size_t i, head_stack[64], next_stack[256], *head = NULL, *next = NULL;
    int32_t vis_rows;
    if (!hex || !hex->renderer || !valid_map(map) || !camera || camera->zoom <= 0) return false;
    double col_world = camera->hex_w * 0.6875;
    hex_proj_t proj = {
        .w = camera->hex_w * camera->zoom,
        .h = camera->hex_h * camera->zoom,
        .col_step = col_world * camera->zoom,
        .row_step = camera->hex_row_step * camera->zoom,
        .half_row = 0.5 * camera->hex_row_step * camera->zoom,
        .origin_x = (double)camera->viewport_x - camera->x * camera->zoom - (double)hex->renderer->viewport.x,
        .origin_y = (double)camera->viewport_y - camera->y * camera->zoom - (double)hex->renderer->viewport.y
    };
    view = map_view(hex->renderer); s = &view;
    hex->renderer->sw_dirty = true;
    b = aow_camera_visible_hex_rect(camera, map->width, map->height);
    if (b.max_row >= b.min_row && (int64_t)b.max_row - b.min_row + 1 > INT32_MAX) return false;
    vis_rows = b.max_row >= b.min_row ? b.max_row - b.min_row + 1 : 0;
    if (map->units && map->unit_count && vis_rows > 0) {
        if ((size_t)vis_rows > SIZE_MAX / sizeof(*head) ||
            map->unit_count > SIZE_MAX / sizeof(*next)) return false;
        if ((size_t)vis_rows > hex->unit_head_cap) {
            size_t *p = realloc(hex->unit_head, (size_t)vis_rows * sizeof(*p));
            if (p) { hex->unit_head = p; hex->unit_head_cap = (size_t)vis_rows; }
        }
        if (map->unit_count > hex->unit_next_cap) {
            size_t *p = realloc(hex->unit_next, map->unit_count * sizeof(*p));
            if (p) { hex->unit_next = p; hex->unit_next_cap = map->unit_count; }
        }
        head = (size_t)vis_rows <= hex->unit_head_cap ? hex->unit_head :
               vis_rows <= 64 ? head_stack : NULL;
        next = map->unit_count <= hex->unit_next_cap ? hex->unit_next :
               map->unit_count <= 256 ? next_stack : NULL;
        if (!head || !next) return false;
        for (i = 0; i < (size_t)vis_rows; ++i) head[i] = SIZE_MAX;
        for (i = map->unit_count; i-- > 0;) {
            int32_t unit_row = map->units[i].row;
            if (unit_row >= b.min_row && unit_row <= b.max_row) {
                size_t r = (size_t)(unit_row - b.min_row);
                next[i] = head[r]; head[r] = i;
            }
        }
    }
    if (head && hex->has_unit_shadow) {
        (void)slot(hex->renderer, &hex->unit_shadow, "hex-unit-shadow", 0);
    }
    for (row = b.min_row; row <= b.max_row; ++row)
        for (col = b.min_col; col <= b.max_col; ++col) draw_cell(hex, map, camera, &proj, col, row, DRAW_TERRAIN);
    for (row = b.min_row; row <= b.max_row; ++row)
        for (col = b.min_col; col <= b.max_col; ++col) draw_cell(hex, map, camera, &proj, col, row, DRAW_TRANSITIONS);
    for (row = b.min_row; row <= b.max_row; ++row)
        for (col = b.min_col; col <= b.max_col; ++col) draw_cell(hex, map, camera, &proj, col, row, DRAW_ROADS);
    for (row = b.min_row; row <= b.max_row; ++row)
        for (col = b.min_col; col <= b.max_col; ++col) draw_cell(hex, map, camera, &proj, col, row, DRAW_OBJECTS);
    unsigned int pulse_phase = map->water_anim_frame % 12u;
    unsigned int pulse_step = pulse_phase <= 6u ? pulse_phase : 12u - pulse_phase;
    uint8_t pulse_alpha = (uint8_t)(190u + (pulse_step * 65u) / 6u);
    uint8_t halo_alpha = (uint8_t)(55u + (pulse_step * 55u) / 6u);
    if (map->has_selection && map->selected_col >= b.min_col && map->selected_col <= b.max_col &&
        map->selected_row >= b.min_row && map->selected_row <= b.max_row) {
        const aow_hex_render_cell_t *c = cell_at(map, map->selected_col, map->selected_row);
        if (c && !shrouded(map, c)) {
            double x, y;
            proj_hex(&proj, map->selected_col, map->selected_row, &x, &y);
            aow_soft_draw_hex(s, x, y, proj.w + 2.0, proj.h + 2.0,
                              (aow_color_t){255, 225, 90, halo_alpha}, (aow_color_t){0, 0, 0, 0});
            aow_soft_draw_hex(s, x, y, proj.w, proj.h,
                              (aow_color_t){255, 225, 70, pulse_alpha}, (aow_color_t){0, 0, 0, 0});
        }
    }
    if (map->has_hover) {
        const aow_hex_render_cell_t *c = cell_at(map, map->hover_col, map->hover_row);
        if (c && !shrouded(map, c)) {
            double x, y;
            proj_hex(&proj, map->hover_col, map->hover_row, &x, &y);
            target_hex(hex, s, &proj, x, y,
                       0, (aow_color_t){255, 240, 175, 190});
        }
    }
    if (map->path) for (i = 1; i < map->path_count; ++i) {
        const aow_hex_path_step_t *a = &map->path[i - 1], *p = &map->path[i];
        const aow_hex_render_cell_t *ca = cell_at(map, a->col, a->row), *cb = cell_at(map, p->col, p->row);
        double x1, y1, x2, y2;
        aow_color_t color = p->is_attack ? (aow_color_t){255, 75, 75, 255} :
            p->turn_index == 0 ? (aow_color_t){110, 235, 110, 255} :
            p->turn_index == 1 ? (aow_color_t){255, 225, 80, 255} : (aow_color_t){255, 130, 70, 255};
        if (p->layer != map->active_layer || !cb || shrouded(map, cb)) continue;
        proj_hex(&proj, p->col, p->row, &x2, &y2);
        if (a->layer == map->active_layer && ca && !shrouded(map, ca)) {
            proj_hex(&proj, a->col, a->row, &x1, &y1);
            line(s, x1, y1, x2, y2, color);
        } else if (i + 1 != map->path_count) continue;
        if (i + 1 == map->path_count) target_hex(hex, s, &proj, x2, y2, p->is_attack ? 1 : 0, color);
        else aow_soft_fill_rect(s, (aow_rect_t){clamp_i32(x2 - 2), clamp_i32(y2 - 2), 5, 5}, color);
        if (p->turn_index > 0 && (i == 1 || p->turn_index != a->turn_index)) {
            char number[4];
            int32_t tx = clamp_i32(x2 + 5), ty = clamp_i32(y2 - 12);
            (void)snprintf(number, sizeof(number), "%u", (unsigned)p->turn_index + 1);
            aow_soft_draw_text_builtin(s, number, tx + 1, ty + 1, 100, (aow_color_t){0, 0, 0, 255});
            aow_soft_draw_text_builtin(s, number, tx, ty, 100, color);
        }
    }
    for (row = b.min_row; row <= b.max_row; ++row) {
    if (head) for (i = head[(size_t)(row - b.min_row)]; i != SIZE_MAX; i = next[i]) {
        const aow_hex_render_unit_t *u = &map->units[i];
        const aow_hex_render_cell_t *c = cell_at(map, u->col, u->row);
        aow_sprite_t *sp;
        aow_color_t banner = owners[u->owner % 8];
        double x, y, w = proj.w, h = proj.h;
        unsigned int j;
        char count[4];
        if (u->layer != map->active_layer || u->row != row || !c || shrouded(map, c) ||
            ((u->offset_x == 0.0 && u->offset_y == 0.0) && (u->col < b.min_col || u->col > b.max_col))) continue;
        proj_hex(&proj, u->col, u->row, &x, &y);
        x += u->offset_x * camera->zoom;
        y += u->offset_y * camera->zoom;
        if (u->selected) {
            aow_soft_draw_hex(s, x, y, w * 0.8, h * 0.55,
                              (aow_color_t){255, 230, 80, (uint8_t)(110u + (pulse_step * 60u) / 6u)},
                              (aow_color_t){0, 0, 0, 0});
        }
        aow_sprite_t *sh = u->shadow_sprite_key ? aow_sprite_cache_get(&hex->renderer->cache, u->shadow_sprite_key) : NULL;
        if (sh) {
            if (u->flip_x)
                sprite_center_flip(hex->renderer, sh, x, y - h * 0.18, w * 1.1, h * 1.35, (aow_color_t){255, 255, 255, 255});
            else
                sprite_center(hex->renderer, sh, x, y - h * 0.18, w * 1.1, h * 1.35, (aow_color_t){255, 255, 255, 255});
        } else if (hex->has_unit_shadow) {
            sp = aow_sprite_cache_get(&hex->renderer->cache, "hex-unit-shadow#0");
            if (!sp) sp = slot(hex->renderer, &hex->unit_shadow, "hex-unit-shadow", 0);
            if (sp) sprite_center(hex->renderer, sp, x, y - h * 0.18, w * 1.1, h * 1.35, (aow_color_t){255, 255, 255, 255});
        }
        sp = u->sprite_key ? aow_sprite_cache_get(&hex->renderer->cache, u->sprite_key) : NULL;
        if (sp) {
            if (u->flip_x)
                sprite_center_flip(hex->renderer, sp, x, y - h * 0.52, w * 1.35, h * 2.0, (aow_color_t){255, 255, 255, 255});
            else
                sprite_center(hex->renderer, sp, x, y - h * 0.52, w * 1.35, h * 2.0, (aow_color_t){255, 255, 255, 255});
        }
        else {
            aow_soft_draw_hex(s, x, y - h * 0.1, w * 0.48, h * 0.58, (aow_color_t){220, 220, 210, 255}, banner);
            line(s, x, y - h * 0.3, x, y + h * 0.08, (aow_color_t){235, 225, 180, 255});
        }
        if (u->overlay_sprite_key) {
            aow_sprite_t *ov = aow_sprite_cache_get(&hex->renderer->cache, u->overlay_sprite_key);
            if (ov) {
                double ox = x + (u->flip_x ? -(double)u->overlay_ox : u->overlay_ox) * camera->zoom;
                double oy = y - h * 0.52 + u->overlay_oy * camera->zoom;
                if (u->flip_x)
                    sprite_center_flip(hex->renderer, ov, ox, oy, w * 1.35, h * 2.0, (aow_color_t){255, 255, 255, 255});
                else
                    sprite_center(hex->renderer, ov, ox, oy, w * 1.35, h * 2.0, (aow_color_t){255, 255, 255, 255});
            }
        }
        aow_sprite_t *shield_sp = hex->has_shields ? slot(hex->renderer, &hex->shields, "hex-shields", (uint32_t)(u->race_id % 13)) : NULL;
        if (shield_sp) {
            double shield_x = x - w * 0.36, shield_y = y - h * 0.62;
            sprite_center(hex->renderer, shield_sp, shield_x, shield_y, 16.0 * camera->zoom, 19.0 * camera->zoom, (aow_color_t){255,255,255,255});
            if (u->is_leader) {
                int32_t cx = clamp_i32(round(shield_x - 5.0 * camera->zoom));
                int32_t cy = clamp_i32(round(shield_y - 12.0 * camera->zoom));
                int32_t cw = clamp_i32(fmax(7, round(10.0 * camera->zoom)));
                int32_t ch = clamp_i32(fmax(3, round(4.0 * camera->zoom)));
                aow_color_t c_edge = {64, 42, 8, 255};
                aow_color_t c_gold = {246, 210, 68, 255};
                aow_soft_fill_rect(s, (aow_rect_t){cx, cy + ch - 2, cw, 2}, c_edge);
                aow_soft_fill_rect(s, (aow_rect_t){cx + 1, cy + ch - 2, cw - 2, 1}, c_gold);
                aow_soft_fill_rect(s, (aow_rect_t){cx, cy, 2, ch}, c_gold);
                aow_soft_fill_rect(s, (aow_rect_t){cx + cw / 2 - 1, cy, 2, ch}, c_gold);
                aow_soft_fill_rect(s, (aow_rect_t){cx + cw - 2, cy, 2, ch}, c_gold);
            }
            if (u->stack_count > 1 || u->is_leader) {
                snprintf(count, sizeof(count), "%u", (unsigned int)u->stack_count);
                /* Built-in digits occupy five pixels in an eight-pixel cell. */
                double count_width = (double)strlen(count) * 8.0 - 3.0;
                int32_t tx = clamp_i32(round(shield_x - count_width / 2.0 - 1.0));
                int32_t ty = clamp_i32(round(shield_y - 3.5));
                aow_color_t outline = {0, 0, 0, 255};
                if (camera->zoom >= 1.0)
                    aow_soft_draw_text_builtin(s, count, tx + 1, ty + 1, 100, (aow_color_t){0, 0, 0, 128});
                aow_soft_draw_text_builtin(s, count, tx - 1, ty, 100, outline);
                aow_soft_draw_text_builtin(s, count, tx + 1, ty, 100, outline);
                aow_soft_draw_text_builtin(s, count, tx, ty - 1, 100, outline);
                aow_soft_draw_text_builtin(s, count, tx, ty + 1, 100, outline);
                aow_soft_draw_text_builtin(s, count, tx, ty, 100, (aow_color_t){255,255,255,255});
            }
        }
        for (j = 0; j < u->hp_max && j < 8; ++j)
            aow_soft_fill_rect(s, (aow_rect_t){clamp_i32(x - w * 0.3 + j * fmax(2, w * 0.07)), clamp_i32(y + h * 0.23), clamp_i32(fmax(1, w * 0.05)), clamp_i32(fmax(1, h * 0.04))}, j < u->hp_pips ? (aow_color_t){70, 225, 80, 255} : (aow_color_t){55, 55, 55, 255});
        for (j = 0; j < u->mp_max && j < 8; ++j)
            aow_soft_fill_rect(s, (aow_rect_t){clamp_i32(x - w * 0.3 + j * fmax(2, w * 0.07)), clamp_i32(y + h * 0.29), clamp_i32(fmax(1, w * 0.05)), clamp_i32(fmax(1, h * 0.04))}, j < u->mp_pips ? (aow_color_t){80, 160, 255, 255} : (aow_color_t){55, 55, 55, 255});
        if (!shield_sp && u->stack_count > 1) {
            snprintf(count, sizeof(count), "%u", (unsigned int)u->stack_count);
            aow_soft_draw_text_builtin(s, count, clamp_i32(x + w * 0.2), clamp_i32(y - h * 0.25), 100, (aow_color_t){255, 255, 255, 255});
        }
    }
    }
    for (row = b.min_row; row <= b.max_row; ++row) for (col = b.min_col; col <= b.max_col; ++col) {
        const aow_hex_render_cell_t *c = cell_at(map, col, row);
        const int dx[] = {0, 0, 1, 1, -1, -1};
        const int dy[] = {-1, 1, (col & 1) ? 0 : -1, (col & 1) ? 1 : 0,
                          (col & 1) ? 0 : -1, (col & 1) ? 1 : 0};
        double x, y;
        if (!c || !shrouded(map, c)) continue;
        proj_hex(&proj, col, row, &x, &y);
        for (size_t n = 0; n < 6; ++n) {
            const aow_hex_render_cell_t *neighbor = cell_at(map, col + dx[n], row + dy[n]);
            if (neighbor && !shrouded(map, neighbor)) {
                aow_soft_draw_hex(s, x, y, proj.w + 16 * camera->zoom,
                                  proj.h + 16 * camera->zoom,
                                  (aow_color_t){0,0,0,0}, (aow_color_t){0,0,0,70});
                aow_soft_draw_hex(s, x, y, proj.w + 9 * camera->zoom,
                                  proj.h + 9 * camera->zoom,
                                  (aow_color_t){0,0,0,0}, (aow_color_t){0,0,0,145});
                break;
            }
        }
    }
    for (row = b.min_row; row <= b.max_row; ++row) for (col = b.min_col; col <= b.max_col; ++col) {
        const aow_hex_render_cell_t *c = cell_at(map, col, row);
        double x, y;
        if (!c || !shrouded(map, c)) continue;
        proj_hex(&proj, col, row, &x, &y);
        aow_soft_draw_hex(s, x, y, proj.w + 4 * camera->zoom, proj.h + 4 * camera->zoom,
                          (aow_color_t){0,0,0,0}, (aow_color_t){0,0,0,255});
    }
    return true;
}

static uint64_t minimap_hash_value(uint64_t hash, uint64_t value)
{
    for (unsigned int i = 0; i < 8; ++i) {
        hash = (hash ^ (value & 0xffu)) * UINT64_C(1099511628211);
        value >>= 8;
    }
    return hash;
}

bool aow_hex_renderer_draw_minimap(aow_hex_renderer_t *hex, const aow_hex_render_map_t *map,
                                   const aow_camera_t *camera, aow_rect_t dst_rect)
{
    aow_surface_t *s, *base;
    uint32_t x, y;
    size_t i;
    double sx, sy, wx1, wy1, wx2, wy2, world_w, world_h;
    aow_rect_t inner, base_rect;
    aow_color_t bg;
    uint64_t hash = UINT64_C(14695981039346656037);
    bool size_changed, cached;
    if (!hex || !hex->renderer || !valid_map(map) || !camera || camera->zoom <= 0 || dst_rect.w < 3 || dst_rect.h < 3 || camera->hex_w <= 0 || camera->hex_row_step <= 0) return false;
    s = &hex->renderer->framebuffer;
    bg = map->parchment_shroud ? (aow_color_t){156, 131, 96, 255} : (aow_color_t){0, 0, 0, 255};
    hex->renderer->sw_dirty = true;
    aow_soft_stroke_rect(s, dst_rect, (aow_color_t){190, 180, 145, 255});
    inner = (aow_rect_t){dst_rect.x + 1, dst_rect.y + 1, dst_rect.w - 2, dst_rect.h - 2};
    sx = (double)inner.w / map->width; sy = (double)inner.h / map->height;
    hash = minimap_hash_value(hash, map->width);
    hash = minimap_hash_value(hash, map->height);
    hash = minimap_hash_value(hash, map->active_layer);
    hash = minimap_hash_value(hash, map->show_fog);
    hash = minimap_hash_value(hash, map->parchment_shroud);
    hash = minimap_hash_value(hash, map->minimap_filters);
    hash = minimap_hash_value(hash, (uint32_t)inner.w);
    hash = minimap_hash_value(hash, (uint32_t)inner.h);
    const aow_hex_render_cell_t *cells = map->layers[map->active_layer];
    size_t cell_count = (size_t)map->width * (size_t)map->height;
    for (size_t idx = 0; idx < cell_count; ++idx) {
        const aow_hex_render_cell_t *c = &cells[idx];
        uint64_t packed = ((uint64_t)(uint32_t)c->owner << 32) |
                          ((uint64_t)(uint8_t)c->feature << 24) |
                          ((uint64_t)c->elevation << 16) |
                          ((uint64_t)(uint8_t)c->fog << 8) |
                          (uint64_t)(uint8_t)c->terrain;
        hash ^= packed;
        hash *= UINT64_C(1099511628211);
    }
    size_changed = hex->minimap_w != (uint32_t)inner.w || hex->minimap_h != (uint32_t)inner.h;
    if (size_changed || !hex->minimap_cache.rgba) {
        aow_soft_destroy(&hex->minimap_cache);
        hex->has_minimap_cache = false;
        if (aow_soft_create(&hex->minimap_cache, (uint32_t)inner.w, (uint32_t)inner.h)) {
            hex->minimap_w = (uint32_t)inner.w;
            hex->minimap_h = (uint32_t)inner.h;
        } else {
            hex->minimap_w = hex->minimap_h = 0;
        }
    }
    cached = hex->minimap_cache.rgba != NULL;
    base = cached ? &hex->minimap_cache : s;
    base_rect = cached ? (aow_rect_t){0, 0, inner.w, inner.h} : inner;
    if (!cached || !hex->has_minimap_cache || hash != hex->minimap_hash) {
    aow_soft_fill_rect(base, base_rect, bg);
    for (y = 0; y < map->height; ++y) for (x = 0; x < map->width; ++x) {
        const aow_hex_render_cell_t *c = &map->layers[map->active_layer][(size_t)y * map->width + x];
        bool explored = map->show_fog && c->fog == AOW_FOG_EXPLORED;
        aow_color_t color = shrouded(map, c) ? bg : terrain_color(c->terrain, map->active_layer, c->elevation, explored);
        if (!shrouded(map, c) && (map->minimap_filters & AOW_MINIMAP_HIDE_TERRAIN) && c->terrain != AOW_TERRAIN_WATER && c->terrain != AOW_TERRAIN_LAVA)
            color = shade((aow_color_t){122, 104, 78, 255}, explored ? 0.55 : 1.0);
        aow_rect_t pixel = {base_rect.x + clamp_i32(x * sx), base_rect.y + clamp_i32(y * sy), (int32_t)fmax(1, ceil((x + 1) * sx) - floor(x * sx)), (int32_t)fmax(1, ceil((y + 1) * sy) - floor(y * sy))};
        aow_soft_fill_rect(base, pixel, color);
    }
    if (!(map->minimap_filters & AOW_MINIMAP_HIDE_CITIES)) for (y = 0; y < map->height; ++y) for (x = 0; x < map->width; ++x) {
        const aow_hex_render_cell_t *c = &map->layers[map->active_layer][(size_t)y * map->width + x];
        if (!shrouded(map, c) && c->feature == AOW_FEATURE_CITY) {
            bool explored = map->show_fog && c->fog == AOW_FOG_EXPLORED;
            aow_color_t city_color = c->owner == UINT32_MAX ? (aow_color_t){165, 160, 145, 255} : owners[c->owner % 8];
            aow_rect_t marker = {base_rect.x + clamp_i32(x * sx), base_rect.y + clamp_i32(y * sy), 3, 3};
            marker.w = inner.w < marker.w ? inner.w : marker.w;
            marker.h = inner.h < marker.h ? inner.h : marker.h;
            if (marker.x > base_rect.x + inner.w - marker.w) marker.x = base_rect.x + inner.w - marker.w;
            if (marker.y > base_rect.y + inner.h - marker.h) marker.y = base_rect.y + inner.h - marker.h;
            aow_soft_fill_rect(base, marker, (aow_color_t){35, 30, 25, 255});
            aow_soft_fill_rect(base, (aow_rect_t){marker.x + (marker.w > 1), marker.y + (marker.h > 1), 1, 1}, shade(city_color, explored ? 0.55 : 1.0));
        }
    }
    if (cached) {
        hex->minimap_hash = hash;
        hex->has_minimap_cache = true;
    }
    }
    if (cached) aow_soft_blit(s, &hex->minimap_cache, (aow_rect_t){0, 0, inner.w, inner.h},
                              inner, (aow_color_t){255, 255, 255, 255}, AOW_FILTER_NEAREST);
    if (!(map->minimap_filters & AOW_MINIMAP_HIDE_UNITS) && map->units) for (i = 0; i < map->unit_count; ++i) {
        const aow_hex_render_unit_t *u = &map->units[i];
        const aow_hex_render_cell_t *c = cell_at(map, u->col, u->row);
        if (u->layer == map->active_layer && c && !shrouded(map, c)) {
            int32_t mx = inner.x + clamp_i32(u->col * sx), my = inner.y + clamp_i32(u->row * sy);
            aow_color_t owner = u->owner == UINT32_MAX ? (aow_color_t){165, 160, 145, 255} : owners[u->owner % 8];
            aow_rect_t marker = {mx, my, u->is_leader ? 3 : 2, u->is_leader ? 3 : 2};
            marker.w = inner.w < marker.w ? inner.w : marker.w;
            marker.h = inner.h < marker.h ? inner.h : marker.h;
            if (marker.x > inner.x + inner.w - marker.w) marker.x = inner.x + inner.w - marker.w;
            if (marker.y > inner.y + inner.h - marker.h) marker.y = inner.y + inner.h - marker.h;
            if (u->is_leader) {
                aow_soft_fill_rect(s, marker, (aow_color_t){255, 255, 255, 255});
                aow_soft_fill_rect(s, (aow_rect_t){marker.x + (marker.w > 1), marker.y + (marker.h > 1), 1, 1}, owner);
            } else aow_soft_fill_rect(s, marker, owner);
        }
    }
    aow_camera_screen_to_world(camera, camera->viewport_x, camera->viewport_y, &wx1, &wy1);
    aow_camera_screen_to_world(camera, camera->viewport_x + camera->viewport_w, camera->viewport_y + camera->viewport_h, &wx2, &wy2);
    world_w = (double)(map->width - 1) * (camera->hex_w * 0.6875) + camera->hex_w;
    world_h = ((double)map->height + (map->width > 1 ? 0.5 : 0.0)) * camera->hex_row_step;
    wx1 = fmax(0, fmin(world_w, wx1 + camera->hex_w * 0.5)); wx2 = fmax(0, fmin(world_w, wx2 + camera->hex_w * 0.5));
    wy1 = fmax(0, fmin(world_h, wy1 + camera->hex_row_step * 0.5)); wy2 = fmax(0, fmin(world_h, wy2 + camera->hex_row_step * 0.5));
    aow_rect_t vp = {inner.x + clamp_i32(wx1 / world_w * inner.w),
                     inner.y + clamp_i32(wy1 / world_h * inner.h),
                     clamp_i32(fmax(1, (wx2 - wx1) / world_w * inner.w)),
                     clamp_i32(fmax(1, (wy2 - wy1) / world_h * inner.h))};
    if (vp.x >= inner.x + inner.w) vp.x = inner.x + inner.w - 1;
    if (vp.y >= inner.y + inner.h) vp.y = inner.y + inner.h - 1;
    if (vp.x < inner.x) vp.x = inner.x;
    if (vp.y < inner.y) vp.y = inner.y;
    if (vp.w > inner.x + inner.w - vp.x) vp.w = inner.x + inner.w - vp.x;
    if (vp.h > inner.y + inner.h - vp.y) vp.h = inner.y + inner.h - vp.y;
    aow_rect_t outer = vp;
    if (outer.x > inner.x) { --outer.x; ++outer.w; }
    if (outer.y > inner.y) { --outer.y; ++outer.h; }
    if (outer.x + outer.w < inner.x + inner.w) ++outer.w;
    if (outer.y + outer.h < inner.y + inner.h) ++outer.h;
    aow_soft_stroke_rect(s, outer, (aow_color_t){16, 14, 10, 235});
    aow_soft_stroke_rect(s, vp, (aow_color_t){255, 250, 220, 255});
    return true;
}

static void hud_text(const aow_hex_renderer_t *hex, const char *text, int32_t x, int32_t y, int scale)
{
    aow_color_t color = {245, 235, 200, 255};
    if (!text) return;
    if (hex->has_font) aow_soft_draw_text_ilb(&hex->renderer->framebuffer, &hex->font, text, x, y, scale, color);
    else aow_soft_draw_text_builtin(&hex->renderer->framebuffer, text, x, y, scale, color);
}

void aow_hex_renderer_draw_hud(const aow_hex_renderer_t *hex, const char *title, const char *status,
                               aow_hex_layer_t layer, double zoom)
{
    static const char *const names[] = {"Surface", "Underground", "Deep Caves"};
    aow_surface_t *s;
    int scale, bar, margin;
    char info[96];
    if (!hex || !hex->renderer) return;
    s = &hex->renderer->framebuffer;
    hex->renderer->sw_dirty = true;
    scale = aow_ui_scale_clamp(hex->renderer->config.ui_scale_percent);
    bar = aow_ui_scale_px(22, scale); margin = aow_ui_scale_px(4, scale);
    aow_soft_fill_rect(s, (aow_rect_t){0, 0, (int32_t)s->width, bar}, (aow_color_t){20, 22, 30, 200});
    aow_soft_fill_rect(s, (aow_rect_t){0, (int32_t)s->height - bar, (int32_t)s->width, bar}, (aow_color_t){20, 22, 30, 200});
    hud_text(hex, title, margin, margin, scale);
    snprintf(info, sizeof(info), "%s  %.0f%%", (unsigned int)layer < AOW_LAYER_COUNT ? names[layer] : "Unknown", zoom * 100.0);
    hud_text(hex, info, (int32_t)s->width / 2, margin, scale);
    hud_text(hex, status, margin, (int32_t)s->height - bar + margin, scale);
}
