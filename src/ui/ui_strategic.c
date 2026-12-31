/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui/aow_ui.h"
#include "fmt/aow_fmt.h"
#include "platform/aow_platform.h"
#include "render/mountain_slots.h"
#include "vfs/aow_vfs.h"
#include <ctype.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static bool str_has_ci(const char *text, const char *part)
{
    if (!text || !part) return false;
    for (; *text; ++text) {
        const char *a = text, *b = part;
        while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) { ++a; ++b; }
        if (!*b) return true;
    }
    return false;
}

static bool str_equal_ci(const char *text, const char *word)
{
    return strlen(text) == strlen(word) && str_has_ci(text, word);
}

static bool strategic_name_contains_word(const char *haystack, const char *word)
{
    if (!haystack || !word || !*word) return false;
    for (const char *p = haystack; *p; ++p) {
        if (p != haystack && isalpha((unsigned char)p[-1])) continue;
        const char *a = p, *b = word;
        while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) {
            ++a;
            ++b;
        }
        if (!*b && !isalpha((unsigned char)*a)) return true;
    }
    return false;
}

static void strategic_font_label(aow_ui_session_t *s, aow_ui_asset_id_t id,
                                 aow_rect_t rect, const char *text, aow_color_t color)
{
    const aow_ilb_t *saved = s->ui.font;
    if (s->assets[id].loaded) s->ui.font = &s->assets[id].library;
    aow_ui_draw_label(&s->ui, rect, text, color);
    s->ui.font = saved;
}

static void strategic_recess(aow_ui_ctx_t *u, aow_rect_t r, aow_color_t fill,
                             aow_color_t dark, aow_color_t light)
{
    if (r.w < 2 || r.h < 2) return;
    aow_renderer_fill_rect(u->renderer,r,fill);
    aow_renderer_fill_rect(u->renderer,(aow_rect_t){r.x,r.y,r.w,1},dark);
    aow_renderer_fill_rect(u->renderer,(aow_rect_t){r.x,r.y,1,r.h},dark);
    aow_renderer_fill_rect(u->renderer,(aow_rect_t){r.x,r.y+r.h-1,r.w,1},light);
    aow_renderer_fill_rect(u->renderer,(aow_rect_t){r.x+r.w-1,r.y,1,r.h},light);
}

static void strategic_centered(aow_ui_session_t *s, aow_rect_t r, const char *text,
                               aow_color_t color)
{
    aow_ui_ctx_t *u=&s->ui;
    const aow_ilb_t *saved=u->font;
    if (s->assets[AOW_UI_ASSET_FONT_NORMAL].loaded)
        u->font=&s->assets[AOW_UI_ASSET_FONT_NORMAL].library;
    int width=aow_ui_measure_text(u,NULL,text);
    uint32_t height=u->font ? aow_ilb_font_line_height(u->font) : 0;
    if (!height) height=10;
    if (width <= r.w) aow_ui_draw_text(u,r.x+(r.w-width)/2,
        r.y+(r.h-aow_ui_scaled(u,(int32_t)height))/2,text,color);
    else aow_ui_draw_label(u,r,text,color);
    u->font=saved;
}

static void strategic_income(aow_ui_session_t *s, aow_rect_t r, int amount, int income)
{
    char value[32], suffix[32];
    aow_ui_ctx_t *u=&s->ui;
    const aow_ilb_t *saved=u->font;
    if (s->assets[AOW_UI_ASSET_FONT_NORMAL].loaded)
        u->font=&s->assets[AOW_UI_ASSET_FONT_NORMAL].library;
    snprintf(value,sizeof value,"%d",amount);
    snprintf(suffix,sizeof suffix," %+d",income);
    int width=aow_ui_measure_text(u,NULL,value);
    aow_ui_draw_label(u,r,value,(aow_color_t){246,235,201,255});
    if (width < r.w)
        aow_ui_draw_label(u,(aow_rect_t){r.x+width,r.y,r.w-width,r.h},suffix,
            income>0 ? (aow_color_t){95,245,95,255} :
            income<0 ? (aow_color_t){245,95,95,255} : (aow_color_t){246,235,201,255});
    u->font=saved;
}

static void strategic_turn_indicators(aow_ui_session_t *s, int gold_x, int bar_y)
{
    static const aow_color_t colors[8]={
        {210,58,48,255}, {65,110,220,255}, {65,175,85,255},
        {225,195,55,255}, {165,90,190,255}, {225,135,45,255},
        {90,195,195,255}, {210,210,210,255}
    };
    const aow_color_t dark={58,52,32,255}, light={210,194,132,255};
    const aow_color_t brass={168,142,76,255}, sand={226,191,108,255};
    aow_ui_ctx_t *u=&s->ui;
    int clock_x=gold_x-54, hg_x=clock_x-16, n=0;
    for (size_t i=0;i<s->sim.player_count && n<8;i++)
        if (s->sim.players[i].alive && !s->sim.players[i].is_independent) n++;
    int pips_x=hg_x-(n*8+6);
    strategic_recess(u,(aow_rect_t){pips_x,bar_y+14,n*8+6,22},
                     (aow_color_t){35,34,25,255},dark,light);
    int pip=0;
    for (size_t i=0;i<s->sim.player_count && pip<n;i++) {
        const aow_sim_player_t *p=&s->sim.players[i];
        if (!p->alive || p->is_independent) continue;
        unsigned index=p->id>=0 ? (unsigned)p->id%8u : (unsigned)pip;
        aow_color_t color=colors[index];
        if (p->turn_ended) { color.r/=2; color.g/=2; color.b/=2; }
        int x=pips_x+3+pip*8;
        aow_renderer_fill_rect(u->renderer,(aow_rect_t){x+1,bar_y+19,4,12},color);
        aow_renderer_fill_rect(u->renderer,(aow_rect_t){x,bar_y+21,6,8},color);
        pip++;
    }
    int y=bar_y+17;
    aow_renderer_fill_rect(u->renderer,(aow_rect_t){hg_x,y,10,2},brass);
    aow_renderer_fill_rect(u->renderer,(aow_rect_t){hg_x,y+14,10,2},brass);
    for (int row=0;row<6;row++) {
        int inset=row<3 ? row : 5-row;
        aow_renderer_fill_rect(u->renderer,(aow_rect_t){hg_x+1+inset,y+2+row,8-2*inset,1},sand);
        aow_renderer_fill_rect(u->renderer,(aow_rect_t){hg_x+1+inset,y+13-row,8-2*inset,1},sand);
    }
    aow_rect_t clock={clock_x,bar_y+14,48,22};
    strategic_recess(u,clock,(aow_color_t){168,158,126,255},dark,light);
    char label[32], tip[64];
    if (s->config.headless) {
        snprintf(label,sizeof label,"12:00");
    } else {
        time_t now=time(NULL);
        struct tm *tm_now=localtime(&now);
        if (tm_now) snprintf(label,sizeof label,"%02d:%02d",tm_now->tm_hour,tm_now->tm_min);
        else snprintf(label,sizeof label,"12:00");
    }
    strategic_centered(s,clock,label,(aow_color_t){32,26,16,255});
    snprintf(tip,sizeof tip,"Clock (Day %" PRIu32 ")",s->sim.turn);
    aow_ui_tooltip(u,clock,tip);
}

static bool strategic_tab_colored(aow_ui_ctx_t *u, aow_rect_t r, const char *label,
                                 aow_color_t color, aow_color_t hot_color)
{
    bool hit = aow_ui_button(u, r, "");
    if (u->drawing) {
        bool hot = !u->modal_open && u->mouse_valid && u->mouse_x >= r.x &&
            u->mouse_x < r.x + r.w && u->mouse_y >= r.y && u->mouse_y < r.y + r.h;
        aow_renderer_fill_rect(u->renderer, r, hot ? hot_color : color);
        aow_renderer_fill_rect(u->renderer, (aow_rect_t){r.x,r.y,r.w,1}, (aow_color_t){224,210,150,255});
        aow_renderer_fill_rect(u->renderer, (aow_rect_t){r.x,r.y,1,r.h}, (aow_color_t){224,210,150,255});
        aow_renderer_fill_rect(u->renderer, (aow_rect_t){r.x,r.y+r.h-1,r.w,1}, (aow_color_t){58,52,32,255});
        aow_renderer_fill_rect(u->renderer, (aow_rect_t){r.x+r.w-1,r.y,1,r.h}, (aow_color_t){28,24,14,255});
        if (r.w > 2)
            aow_renderer_fill_rect(u->renderer, (aow_rect_t){r.x+r.w-2,r.y+1,1,r.h-2}, (aow_color_t){58,52,32,255});
        int width = aow_ui_measure_text(u, NULL, label);
        uint32_t height = u->font ? aow_ilb_font_line_height(u->font) : 0;
        if (!height) height = 10;
        if (width <= r.w - 4)
            aow_ui_draw_text(u, r.x+(r.w-width)/2, r.y+(r.h-aow_ui_scaled(u,(int32_t)height))/2,
                             label, (aow_color_t){32,26,16,255});
    }
    return hit;
}

static bool strategic_tab(aow_ui_ctx_t *u, aow_rect_t r, const char *label)
{
    return strategic_tab_colored(u,r,label,(aow_color_t){168,152,92,255},
                                 (aow_color_t){196,178,112,255});
}

static const aow_terrain_def_t *terrain_by_id(const aow_ruleset_t *rules, int32_t id)
{
    const aow_terrain_def_t *t = id ? aow_ruleset_find_terrain(rules, id, true) : NULL;
    return t ? t : aow_ruleset_find_terrain(rules, id, false);
}

static const aow_terrain_def_t *structure_by_id(const aow_ruleset_t *rules, int32_t id)
{
    const aow_structure_def_t *s = id ? aow_ruleset_find_structure(rules, id, true) : NULL;
    if (!s) s = aow_ruleset_find_structure(rules, id, false);
    return s ? &s->map : NULL;
}

static const aow_terrain_def_t *terrain_by_kind(const aow_ruleset_t *rules, int32_t id,
                                                 aow_map_resource_kind_t first, aow_map_resource_kind_t second)
{
    if (rules && id != 0) for (size_t i = 0; i < rules->terrain_count; ++i) {
        const aow_terrain_def_t *t = &rules->terrains[i];
        if (t->resource.unique_id == id && (t->kind == first || t->kind == second)) return t;
    }
    if (rules) for (size_t i = 0; i < rules->terrain_count; ++i) {
        const aow_terrain_def_t *t = &rules->terrains[i];
        if (t->resource.id == id && (t->kind == first || t->kind == second)) return t;
    }
    return NULL;
}

static const char *ensure_map_obj_sprite(aow_hex_renderer_t *hex, const aow_terrain_def_t *def,
                                         const char *kind, uint32_t slot_hint)
{
    aow_pfs_reader_t reader;
    aow_fmt_bytes_t view;
    const char *key = NULL;
    if (!def) return NULL;
    if (def->resource.source.data && aow_pfs_reader_init(&reader, def->resource.source.data, def->resource.source.size)) {
        if (aow_pfs_reader_property(&reader, 8, &view) && view.size >= 16 && !memcmp(view.data, "\004ILB\0", 5)) {
            char id[96];
            (void)snprintf(id, sizeof id, "inl:%s:%u:%d", kind, def->resource.class_id, def->resource.id);
            key = aow_hex_renderer_ensure_inline_sprite(hex, id, view.data, view.size, slot_hint);
            if (!key && slot_hint != UINT32_MAX)
                key = aow_hex_renderer_ensure_inline_sprite(hex, id, view.data, view.size, UINT32_MAX);
            if (key) {
                aow_pfs_reader_destroy(&reader);
                return key;
            }
        }
        aow_pfs_reader_destroy(&reader);
    }
    const aow_image_list_t *lists[] = {&def->secondary_images, &def->images};
    for (size_t n = 0; n < 2; ++n) for (size_t i = 0; i < lists[n]->count; ++i) {
        const aow_image_sequence_t *seq = lists[n]->slots[i];
        if (!seq || !seq->library || !*seq->library) continue;
        uint32_t frame = slot_hint != UINT32_MAX ? slot_hint :
            (seq->frames.count ? (uint32_t)seq->frames.values[0] : 0);
        key = aow_hex_renderer_ensure_sprite(hex, seq->library, frame);
        if (!key) key = aow_hex_renderer_ensure_sprite(hex, seq->library, UINT32_MAX);
        if (key) return key;
    }
    return NULL;
}

static bool is_animated_seq(const aow_image_sequence_t *seq)
{
    return seq && seq->library && *seq->library &&
        (seq->frames.count > 1 || seq->mode == 1 || seq->mode == 5 || seq->overlay != NULL);
}

static const aow_image_sequence_t *find_animated_map_seq(const aow_terrain_def_t *def, uint32_t slot_hint)
{
    if (!def) return NULL;
    const aow_image_list_t *lists[] = {&def->secondary_images, &def->images};
    const aow_image_sequence_t *first = NULL;
    bool has_hint = false;
    for (size_t n = 0; n < sizeof lists / sizeof lists[0]; ++n) {
        const aow_image_list_t *list = lists[n];
        if (!list->slots) continue;
        if (slot_hint != UINT32_MAX && slot_hint < list->count) {
            const aow_image_sequence_t *hint = list->slots[slot_hint];
            if (is_animated_seq(hint)) return hint;
            if (hint) has_hint = true;
        }
        if (!first && !has_hint) for (size_t i = 0; i < list->count; ++i) {
            if (!is_animated_seq(list->slots[i])) continue;
            first = list->slots[i];
            break;
        }
    }
    return has_hint ? NULL : first;
}

static bool is_volcano_overlay(const aow_terrain_def_t *def)
{
    if (!def) return false;
    if (def->resource.id == 349 || def->resource.id == 350 || str_has_ci(def->label, "WL_VOLC"))
        return true;
    const aow_image_list_t *lists[] = {&def->secondary_images, &def->images};
    for (size_t n = 0; n < sizeof lists / sizeof lists[0]; ++n) {
        const aow_image_list_t *list = lists[n];
        if (!list->slots) continue;
        for (size_t i = 0; i < list->count; ++i) {
            const aow_image_sequence_t *seq = list->slots[i];
            if (seq && (str_has_ci(seq->library, "WL_VOLC") ||
                        (seq->overlay && str_has_ci(seq->overlay->library, "WL_VOLC")))) return true;
        }
    }
    return false;
}

static const aow_image_sequence_t *first_mountain_sequence(const aow_terrain_def_t *def)
{
    if (!def) return NULL;
    const aow_image_list_t *lists[] = {&def->secondary_images, &def->images};
    for (size_t n = 0; n < 2; ++n) for (size_t i = 0; i < lists[n]->count; ++i) {
        const aow_image_sequence_t *seq = lists[n]->slots[i];
        if (!seq || !seq->library || !*seq->library) continue;
        const char *name = seq->library;
        for (const char *p = name; *p; ++p) if (*p == '/' || *p == '\\') name = p + 1;
        if (str_equal_ci(name, "MOUNTAIN.ILB") || str_equal_ci(name, "MOUNTAIN")) return seq;
    }
    return NULL;
}

static aow_hex_terrain_t strategic_terrain(const aow_map_hex_t *src, const aow_ruleset_t *rules)
{
    if (src->terrain_class_id == 0x0002073Du) return AOW_TERRAIN_WATER;
    static const aow_hex_terrain_t id_map[16] = {
        AOW_TERRAIN_WATER, AOW_TERRAIN_GRASS, AOW_TERRAIN_DESERT, AOW_TERRAIN_SNOW,
        AOW_TERRAIN_PLAINS, AOW_TERRAIN_WASTELAND, AOW_TERRAIN_SNOW,
        AOW_TERRAIN_PLAINS, AOW_TERRAIN_UNDERGROUND, AOW_TERRAIN_LAVA,
        AOW_TERRAIN_WATER, AOW_TERRAIN_UNDERGROUND, AOW_TERRAIN_PLAINS,
        AOW_TERRAIN_SNOW, AOW_TERRAIN_WATER, AOW_TERRAIN_PLAINS
    };
    if (src->terrain_class_id == 0x20170u) return AOW_TERRAIN_UNDERGROUND;
    const aow_terrain_def_t *t = terrain_by_id(rules, src->terrain_id);
    if (!t && rules) for (size_t i = 0; i < rules->terrain_count; ++i) {
        const aow_terrain_def_t *r = &rules->terrains[i];
        if (r->resource.class_id == src->terrain_class_id) { t = r; break; }
    }
    if (t) {
        if (t->label) {
            if (strstr(t->label,"water") || strstr(t->label,"Water")) return AOW_TERRAIN_WATER;
            if (strstr(t->label,"grass") || strstr(t->label,"Grass")) return AOW_TERRAIN_GRASS;
            if (strstr(t->label,"desert") || strstr(t->label,"Desert")) return AOW_TERRAIN_DESERT;
            if (strstr(t->label,"snow") || strstr(t->label,"Snow")) return AOW_TERRAIN_SNOW;
            if (strstr(t->label,"waste") || strstr(t->label,"Waste")) return AOW_TERRAIN_WASTELAND;
            if (strstr(t->label,"lava") || strstr(t->label,"Lava")) return AOW_TERRAIN_LAVA;
            if (strstr(t->label,"rock") || strstr(t->label,"Rock") || strstr(t->label,"cave")) return AOW_TERRAIN_UNDERGROUND;
            if (strstr(t->label,"steppe") || strstr(t->label,"earth") || strstr(t->label,"dirt")) return AOW_TERRAIN_PLAINS;
        }
    }
    if (src->terrain_id >= 0 && src->terrain_id < 16) return id_map[src->terrain_id];
    return src->terrain_class_id == 0x20170 ? AOW_TERRAIN_UNDERGROUND : AOW_TERRAIN_GRASS;
}

static aow_hex_feature_t strategic_overlay_feature(const aow_map_hex_t *src, const aow_ruleset_t *rules,
                                                   aow_hex_terrain_t terrain)
{
    if (terrain == AOW_TERRAIN_WATER) return AOW_FEATURE_NONE;
    if (!rules) return AOW_FEATURE_FOREST;
    for (size_t i = 0; i < rules->terrain_count; ++i) {
        const aow_terrain_def_t *t = &rules->terrains[i];
        if (t->resource.id != src->overlay_id) continue;
        if (t->category == 1 || (t->label &&
            (strstr(t->label, "forest") || strstr(t->label, "Forest") ||
             strstr(t->label, "tree") || strstr(t->label, "Tree") ||
             strstr(t->label, "wood") || strstr(t->label, "Wood") ||
             strstr(t->label, "pine") || strstr(t->label, "Pine") ||
             strstr(t->label, "jungle") || strstr(t->label, "Jungle")))) return AOW_FEATURE_FOREST;
        if (t->category == 2) return AOW_FEATURE_HILLS;
        if (t->category == 3) return AOW_FEATURE_MOUNTAIN;
        return AOW_FEATURE_NONE;
    }
    return AOW_FEATURE_NONE;
}

static aow_rect_t strategic_rect(int x, int y, int w, int h)
{
    return (aow_rect_t){x, y, w, h};
}

static aow_sim_player_t *strategic_player(aow_ui_session_t *s)
{
    for (size_t i = 0; i < s->sim.player_count; ++i)
        if (s->sim.players[i].id == s->sim.active_player) return &s->sim.players[i];
    return NULL;
}

static aow_sim_stack_t *strategic_stack(aow_ui_session_t *s, uint32_t id)
{
    for (size_t i = 0; i < s->sim.stack_count; ++i)
        if (s->sim.stacks[i].id == id) return &s->sim.stacks[i];
    return NULL;
}

static aow_sim_unit_t *strategic_lead(aow_ui_session_t *s, const aow_sim_stack_t *st)
{
    if (!st || !st->unit_count || st->unit_indices[0] >= s->sim.unit_count) return NULL;
    return &s->sim.units[st->unit_indices[0]];
}

static const aow_unit_def_t *strategic_unit_def(const aow_ruleset_t *rules, const aow_sim_unit_t *u)
{
    if (!rules || !u || u->is_leader || u->hero_index >= 0) return NULL;
    if (u->def_index >= 0 && (size_t)u->def_index < rules->unit_count) return &rules->units[u->def_index];
    const aow_unit_def_t *def = u->resource_id ? aow_ruleset_find_unit(rules, u->resource_id, true) : NULL;
    return def ? def : aow_ruleset_find_unit(rules, u->resource_id, false);
}

static int32_t strategic_owner_race(const aow_sim_t *sim, int32_t owner)
{
    for (size_t i = 0; i < sim->player_count; ++i)
        if (sim->players[i].id == owner) return sim->players[i].race_id;
    return -1;
}

static const char *resolve_portrait_key(aow_ui_session_t *s, const aow_sim_player_t *p,
                                        const aow_sim_unit_t *u, int32_t *face_out)
{
    int32_t face = -1;
    if (!u && p && p->leader_unit_id != AOW_SIM_NO_ID) {
        for (size_t i = 0; i < s->sim.unit_count; ++i)
            if (s->sim.units[i].id == p->leader_unit_id) { u = &s->sim.units[i]; break; }
    }
    if (u && u->map_unit_index >= 0 && (size_t)u->map_unit_index < s->sim.map.unit_count) {
        int32_t mf = s->sim.map.units[u->map_unit_index].face_index;
        if (mf >= 0) face = mf;
    }
    if (face_out) *face_out = face;
    if (face > 0 && (face % 30) != 0) {
        const char *pk = aow_hex_renderer_ensure_sprite(&s->hex_renderer, "Images/Faces/H_Faces.ILB", (uint32_t)face);
        if (pk) return pk;
        pk = aow_hex_renderer_ensure_sprite(&s->hex_renderer, "Images/Faces/L_Faces.ILB", (uint32_t)face);
        if (pk) return pk;
    }
    int32_t race = p ? p->race_id : (u ? strategic_owner_race(&s->sim, u->owner) : 0);
    int32_t pr = race >= 0 ? race % 12 : 0;
    const char *pk = aow_hex_renderer_ensure_sprite(&s->hex_renderer, "Images/Faces/R_Faces.ILB", (uint32_t)pr);
    return pk ? pk : aow_hex_renderer_ensure_sprite(&s->hex_renderer, "Images/Faces/R_Faces.ILB", UINT32_MAX);
}

static bool resolve_unit_frame_anim(aow_ui_session_t *s, const aow_sim_unit_t *u, int32_t facing,
                                    aow_unit_anim_state_t anim, uint32_t anim_tick, aow_unit_anim_frame_t *out)
{
    const aow_unit_def_t *def = NULL;
    const aow_gfx_def_t *gfx = NULL;
    int32_t gfx_id = 0;
    bool has_gfx_id = false;
    if (!s || !u || !s->has_rules || !s->vfs) {
        *out = (aow_unit_anim_frame_t){0};
        return false;
    }
    if (u->is_leader || u->hero_index >= 0) {
        int32_t race = strategic_owner_race(&s->sim, u->owner);
        for (size_t i = 0; i < s->rules.hero_resource_count; ++i)
            if (s->rules.hero_resources[i].resource.id == u->resource_id) {
                gfx_id = s->rules.hero_resources[i].gfx_id; has_gfx_id = true; break;
            }
        if (!has_gfx_id && race >= 0) for (size_t i = 0; i < s->rules.hero_resource_count; ++i)
            if (s->rules.hero_resources[i].race_id == race) {
                gfx_id = s->rules.hero_resources[i].gfx_id; has_gfx_id = true; break;
            }
    } else {
        def = strategic_unit_def(&s->rules, u);
        if (def) { gfx_id = def->gfx_id; has_gfx_id = true; }
    }
    if (has_gfx_id) {
        if (gfx_id != 0) for (size_t i = 0; i < s->rules.unit_gfx_count; ++i)
            if (s->rules.unit_gfx[i].resource.unique_id == gfx_id) { gfx = &s->rules.unit_gfx[i]; break; }
        if (!gfx) for (size_t i = 0; i < s->rules.unit_gfx_count; ++i)
            if (s->rules.unit_gfx[i].resource.id == gfx_id) { gfx = &s->rules.unit_gfx[i]; break; }
    }
    return aow_hex_renderer_resolve_unit_frame(&s->hex_renderer, &s->rules, gfx, def,
        facing, anim, anim_tick, out);
}

static const char *resolve_unit_sprite_key_anim(aow_ui_session_t *s, const aow_sim_unit_t *u,
                                                aow_unit_anim_state_t anim, uint32_t anim_tick)
{
    aow_unit_anim_frame_t out;
    return resolve_unit_frame_anim(s, u, u ? u->facing : 2, anim, anim_tick, &out) ? out.sprite_key : NULL;
}

static const char *resolve_unit_sprite_key(aow_ui_session_t *s, const aow_sim_unit_t *u)
{
    return resolve_unit_sprite_key_anim(s, u, AOW_UNIT_ANIM_IDLE, (uint32_t)s->frame_count);
}

void aow_ui_strategic_free(aow_ui_session_t *s)
{
    if (!s) return;
    aow_dir_list_free(&s->strategic.save_files);
    s->strategic.save_files_scanned = false;
    s->strategic.req_count = 0;
    s->strategic.modal_fade = 0.0f;
    for (size_t i = 0; i < AOW_LAYER_COUNT; ++i) {
        aow_free(s->strategic.map.layers[i]);
        s->strategic.map.layers[i] = NULL;
        aow_free(s->strategic.static_features[i]);
        aow_free(s->strategic.static_flags[i]);
        s->strategic.static_features[i] = NULL;
        s->strategic.static_flags[i] = NULL;
    }
    aow_free(s->strategic.stamped_cells);
    aow_free(s->strategic.stamped_layers);
    s->strategic.stamped_cells = NULL;
    s->strategic.stamped_layers = NULL;
    s->strategic.stamped_count = s->strategic.stamped_cap = 0;
    s->strategic.terrain_baked = false;
    s->strategic.move_anim_active = false;
    s->strategic.move_anim_t = 0.0f;
    s->strategic.move_anim_stack_id = 0;
    s->strategic.move_path_len = s->strategic.move_path_step = 0;
    memset(s->strategic.strat_fx, 0, sizeof s->strategic.strat_fx);
    s->strategic.hover_path_valid = false;
    s->strategic.hover_path_stack_id = 0;
    s->strategic.hover_path_tick = 0;
    s->strategic.cached_portrait_race = INT32_MIN;
    s->strategic.cached_portrait_key = NULL;
    s->strategic.baked_city_hash = 0;
    s->strategic.stamp_hash = 0;
    s->strategic.stamp_cache_valid = false;
    aow_free(s->strategic.render_units);
    aow_free(s->strategic.render_path);
    aow_free(s->strategic.path.steps);
    s->strategic.render_units = NULL;
    s->strategic.render_path = NULL;
    s->strategic.path.steps = NULL;
    s->strategic.render_unit_cap = 0;
    s->strategic.render_path_cap = 0;
    s->strategic.path.count = 0;
    s->strategic.path.total_cost = 0;
    s->strategic.cell_cap = 0;
    s->strategic.map.width = s->strategic.map.height = 0;
    s->strategic.map.units = NULL;
    s->strategic.map.unit_count = 0;
    s->strategic.map.path = NULL;
    s->strategic.map.path_count = 0;
}

static bool strategic_stamp_push(aow_ui_strategic_state_t *ui, size_t layer, size_t idx)
{
    if (idx > UINT32_MAX || layer > UINT8_MAX) return false;
    if (ui->stamped_count >= ui->stamped_cap) {
        size_t next_cap = ui->stamped_cap ? ui->stamped_cap * 2u : 64u;
        if (next_cap > SIZE_MAX / sizeof *ui->stamped_cells) return false;
        uint32_t *indices = aow_malloc(next_cap * sizeof *indices);
        uint8_t *layers = aow_malloc(next_cap * sizeof *layers);
        if (!indices || !layers) { aow_free(indices); aow_free(layers); return false; }
        if (ui->stamped_count) {
            memcpy(indices, ui->stamped_cells, ui->stamped_count * sizeof *indices);
            memcpy(layers, ui->stamped_layers, ui->stamped_count * sizeof *layers);
        }
        aow_free(ui->stamped_cells); aow_free(ui->stamped_layers);
        ui->stamped_cells = indices; ui->stamped_layers = layers;
        ui->stamped_cap = next_cap;
    }
    ui->stamped_cells[ui->stamped_count] = (uint32_t)idx;
    ui->stamped_layers[ui->stamped_count++] = (uint8_t)layer;
    return true;
}

bool aow_ui_strategic_sync_map(aow_ui_session_t *s)
{
    if (!s) return false;
    aow_sim_t *sim = &s->sim;
    aow_ui_strategic_state_t *ui = &s->strategic;
    size_t cells = (size_t)sim->map.map_width * sim->map.map_height;
    if (sim->map.map_width && cells / sim->map.map_width != sim->map.map_height) return false;
    if (cells != ui->cell_cap) {
        aow_hex_render_cell_t *layers[AOW_LAYER_COUNT] = {0};
        aow_hex_feature_t *features[AOW_LAYER_COUNT] = {0};
        uint32_t *flags[AOW_LAYER_COUNT] = {0};
        for (size_t l = 0; l < AOW_LAYER_COUNT; ++l) {
            if (cells) {
                layers[l] = aow_calloc(cells, sizeof *layers[l]);
                features[l] = aow_calloc(cells, sizeof *features[l]);
                flags[l] = aow_calloc(cells, sizeof *flags[l]);
                if (!layers[l] || !features[l] || !flags[l]) {
                    for (size_t j = 0; j < AOW_LAYER_COUNT; ++j) {
                        aow_free(layers[j]); aow_free(features[j]); aow_free(flags[j]);
                    }
                    return false;
                }
            }
        }
        for (size_t l = 0; l < AOW_LAYER_COUNT; ++l) {
            aow_free(ui->map.layers[l]);
            ui->map.layers[l] = layers[l];
            aow_free(ui->static_features[l]);
            aow_free(ui->static_flags[l]);
            ui->static_features[l] = features[l];
            ui->static_flags[l] = flags[l];
        }
        ui->cell_cap = cells;
        ui->terrain_baked = false;
        ui->baked_city_hash = 0;
    }
    ui->map.width = sim->map.map_width;
    ui->map.height = sim->map.map_height;
    ui->map.parchment_shroud = true;
    aow_sim_player_t *player = strategic_player(s);
    size_t layer_count = sim->map.level_count < AOW_LAYER_COUNT ? sim->map.level_count : AOW_LAYER_COUNT;
    uint64_t city_hash = aow_fnv1a64_init();
    for (size_t c = 0; c < sim->city_count; ++c) {
        const aow_sim_city_t *site = &sim->cities[c];
        if (site->kind != AOW_STRUCTURE_CITY || site->razed) continue;
        city_hash = aow_fnv1a64_update_u32_le(city_hash, (uint32_t)site->x);
        city_hash = aow_fnv1a64_update_u32_le(city_hash, (uint32_t)site->y);
        city_hash = aow_fnv1a64_update_u32_le(city_hash, (uint32_t)site->level);
        city_hash = aow_fnv1a64_update_u32_le(city_hash, (uint32_t)site->kind);
        city_hash = aow_fnv1a64_update_u32_le(city_hash, (uint32_t)site->razed);
    }
    bool need_bake = !ui->terrain_baked || ui->baked_w != sim->map.map_width ||
        ui->baked_h != sim->map.map_height || ui->baked_layers != (uint32_t)layer_count ||
        ui->baked_map_hash != sim->map.canonical_hash || ui->baked_city_hash != city_hash ||
        ui->baked_rules != sim->rules;
    if (need_bake) {
        uint8_t *city_grid = cells && layer_count ? aow_calloc(cells, 1) : NULL;
        if (cells && layer_count && !city_grid) return false;
        for (size_t l = 0; l < AOW_LAYER_COUNT; ++l) {
            if (city_grid) memset(city_grid, 0, cells);
            if (cells) memset(ui->map.layers[l], 0, cells * sizeof *ui->map.layers[l]);
            if (l >= layer_count) continue;
            aow_map_level_t *level = &sim->map.levels[l];
            for (size_t c = 0; city_grid && c < sim->city_count; ++c) {
                const aow_sim_city_t *site = &sim->cities[c];
                if (site->kind == AOW_STRUCTURE_CITY && !site->razed && site->level == (int32_t)l &&
                    site->x >= 0 && site->y >= 0 && (uint32_t)site->x < ui->map.width && (uint32_t)site->y < ui->map.height)
                    city_grid[(size_t)site->y * ui->map.width + (size_t)site->x] = true;
            }
            for (uint32_t y = 0; y < level->height && y < ui->map.height; ++y) {
                for (uint32_t x = 0; x < level->width && x < ui->map.width; ++x) {
                    size_t idx = (size_t)y * ui->map.width + x;
                    const aow_map_hex_t *src = &level->hexes[idx];
                    aow_hex_render_cell_t *dst = &ui->map.layers[l][idx];
                    const aow_terrain_def_t *terrain = terrain_by_kind(sim->rules, src->terrain_id, AOW_MAP_GROUND, AOW_MAP_GROUND);
                    dst->terrain = strategic_terrain(src, sim->rules);
                    dst->terrain_sprite_key = ensure_map_obj_sprite(&s->hex_renderer, terrain, "terrain", UINT32_MAX);
                    if (src->road_id > 0) {
                        const aow_terrain_def_t *rdef = terrain_by_kind(sim->rules, src->road_id, AOW_MAP_ROAD, AOW_MAP_BRIDGE);
                        unsigned mask = 0, road_mask = 0;
                        for (unsigned d = 0; d < 6; ++d) {
                            int32_t nx, ny;
                            aow_render_hex_neighbor((int32_t)x, (int32_t)y, d, &nx, &ny);
                            if (nx >= 0 && ny >= 0 && (uint32_t)nx < level->width && (uint32_t)ny < level->height &&
                                (uint32_t)nx < ui->map.width && (uint32_t)ny < ui->map.height) {
                                const aow_map_hex_t *n = &level->hexes[(size_t)ny * level->width + (size_t)nx];
                                if (n->road_id > 0 || (n->road_mask & 7u)) road_mask |= 1u << d;
                                if ((road_mask & (1u << d)) ||
                                    (city_grid && city_grid[(size_t)ny * ui->map.width + (size_t)nx])) mask |= 1u << d;
                            }
                        }
                        if (rdef && rdef->kind == AOW_MAP_ROAD) {
                            for (unsigned d = 0; d < 6; ++d)
                                if (mask & (1u << d)) dst->road_arm_keys[d] = ensure_map_obj_sprite(&s->hex_renderer, rdef, "road", d + 1);
                            if (!mask) dst->road_sprite_key = ensure_map_obj_sprite(&s->hex_renderer, rdef, "road", 7);
                        } else if (rdef && rdef->kind == AOW_MAP_BRIDGE) {
                            unsigned d = 0;
                            while (d < 3 && (road_mask & ((1u << d) | (1u << (d + 3)))) !=
                                                ((1u << d) | (1u << (d + 3)))) ++d;
                            if (d == 3) {
                                d = 0;
                                while (d < 6 && !(mask & (1u << d))) ++d;
                            }
                            dst->road_sprite_key = ensure_map_obj_sprite(&s->hex_renderer, rdef, "road", d < 6 ? d % 3 + 1 : 1);
                        }
                    }
                    const aow_terrain_def_t *overlay = src->overlay_class_id ?
                        terrain_by_kind(sim->rules, src->overlay_id, AOW_MAP_TERRAIN, AOW_MAP_OVERLAY) : NULL;
                    dst->feature = AOW_FEATURE_NONE;
                    dst->fog = AOW_FOG_EXPLORED;
                    dst->owner = src->owner_id < 0 ? UINT32_MAX : (uint32_t)src->owner_id;
                    dst->elevation = (uint8_t)(src->elevation < 0 ? 0 : src->elevation);
                    if (src->road_id > 0 || (src->road_mask & 1u)) dst->flags |= AOW_CELL_FLAG_ROAD;
                    if (src->road_mask & 6u) dst->flags |= AOW_CELL_FLAG_BRIDGE;
                    if (src->river_mask && dst->terrain != AOW_TERRAIN_WATER) dst->flags |= AOW_CELL_FLAG_RIVER;
                    if (src->overlay_class_id != 0) {
                        switch (src->overlay_class_id) {
                        case 0x00020168u: if (dst->feature == AOW_FEATURE_NONE) dst->feature = AOW_FEATURE_HILLS; break;
                        case 0x0002016Au: if (dst->feature == AOW_FEATURE_NONE) dst->feature = AOW_FEATURE_MOUNTAIN; break;
                        case 0x00020166u: if (dst->feature == AOW_FEATURE_NONE) dst->feature = strategic_overlay_feature(src, sim->rules, dst->terrain); break;
                        case 0x00020164u: dst->flags |= AOW_CELL_FLAG_ROAD; break;
                        case 0x00020174u: case 0x0002087Au: dst->flags |= AOW_CELL_FLAG_BRIDGE; break;
                        case 0x0002037Eu: if (dst->feature == AOW_FEATURE_NONE) dst->feature = AOW_FEATURE_GATEWAY; break;
                        case 0x0002032Au: case 0x000203C1u: case 0x000203F3u: if (dst->feature == AOW_FEATURE_NONE) dst->feature = AOW_FEATURE_RUINS; break;
                        case 0x00020108u: if (dst->feature == AOW_FEATURE_NONE) dst->feature = AOW_FEATURE_CITY; break;
                        default: break;
                        }
                    }
                    const aow_image_sequence_t *mountain_seq = first_mountain_sequence(overlay);
                    if (overlay && overlay->resource.class_id == 0x20169u) {
                        dst->feature = AOW_FEATURE_MOUNTAIN;
                        dst->elevation = 2;
                    } else if (overlay && dst->feature == AOW_FEATURE_NONE) {
                        const char *label = overlay->label;
                        if (overlay->category == 3 || (label &&
                            (strstr(label, "mount") || strstr(label, "Mount"))))
                            dst->feature = AOW_FEATURE_MOUNTAIN;
                        else if (overlay->category == 2 || (label &&
                                 (strstr(label, "hill") || strstr(label, "Hill"))) || mountain_seq)
                            dst->feature = AOW_FEATURE_HILLS;
                    }
                    bool mountain_slots = mountain_seq &&
                        (dst->feature == AOW_FEATURE_HILLS || dst->feature == AOW_FEATURE_MOUNTAIN);
                    if (mountain_slots) {
                        uint32_t slot = aow_mountain_slot(dst->terrain, dst->feature, x, y);
                        if (slot < 30u)
                            dst->overlay_sprite_key = aow_hex_renderer_ensure_sprite(&s->hex_renderer,
                                mountain_seq->library, slot);
                    }
                    if (!dst->overlay_sprite_key) {
                        dst->overlay_sprite_key = ensure_map_obj_sprite(&s->hex_renderer, overlay, "overlay", UINT32_MAX);
                    }
                    if (!mountain_slots || is_volcano_overlay(overlay))
                        dst->overlay_anim_seq = find_animated_map_seq(overlay, UINT32_MAX);
                    ui->static_features[l][idx] = dst->feature;
                    ui->static_flags[l][idx] = dst->flags;
                    dst->structure_sprite_key = NULL;
                }
            }
    }
    aow_free(city_grid);
    ui->stamped_count = 0;
    ui->baked_w = sim->map.map_width; ui->baked_h = sim->map.map_height;
    ui->baked_layers = (uint32_t)layer_count; ui->baked_map_hash = sim->map.canonical_hash;
    ui->baked_city_hash = city_hash;
    ui->baked_rules = sim->rules; ui->terrain_baked = true;
    ui->stamp_cache_valid = false;
    }
    static const int8_t city_r2_offsets[2][18][2] = {
        {{0,-2},{0,-1},{0,1},{0,2},{-1,-2},{-1,-1},{-1,0},{-1,1},
         {1,-2},{1,-1},{1,0},{1,1},{-2,-1},{-2,0},{-2,1},{2,-1},{2,0},{2,1}},
        {{0,-2},{0,-1},{0,1},{0,2},{-1,-1},{-1,0},{-1,1},{-1,2},
         {1,-1},{1,0},{1,1},{1,2},{-2,-1},{-2,0},{-2,1},{2,-1},{2,0},{2,1}}
    };
    uint64_t stamp_hash = aow_fnv1a64_init();
    stamp_hash = aow_fnv1a64_update_u32_le(stamp_hash, (uint32_t)sim->city_count);
    stamp_hash = aow_fnv1a64_update_u32_le(stamp_hash, (uint32_t)sim->map.level_count);
    stamp_hash = aow_fnv1a64_update_u32_le(stamp_hash, (uint32_t)sim->map.structure_count);
    stamp_hash = aow_fnv1a64_update_u32_le(stamp_hash, (uint32_t)sim->map.event_count);
    stamp_hash = aow_fnv1a64_update_u32_le(stamp_hash, (uint32_t)layer_count);
    for (size_t c = 0; c < sim->city_count; ++c) {
        const aow_sim_city_t *site = &sim->cities[c];
        uint32_t has_active = 0;
        if (site->kind == AOW_STRUCTURE_CITY && !site->enchantments &&
            !site->named_enchantments && site->active_spells.bits && site->active_spells.bit_count > 0) {
            size_t full_bytes = site->active_spells.bit_count / 8u;
            for (size_t b = 0; b < full_bytes; ++b)
                if (site->active_spells.bits[b] != 0) has_active = 1;
            unsigned remaining = site->active_spells.bit_count % 8u;
            if (remaining && (site->active_spells.bits[full_bytes] & ((1u << remaining) - 1u)))
                has_active = 1;
        }
        int32_t res_id = site->structure_index < sim->map.structure_count ?
            sim->map.structures[site->structure_index].resource_id : -1;
        stamp_hash = aow_fnv1a64_update_u32_le(stamp_hash, (uint32_t)site->x);
        stamp_hash = aow_fnv1a64_update_u32_le(stamp_hash, (uint32_t)site->y);
        stamp_hash = aow_fnv1a64_update_u32_le(stamp_hash, (uint32_t)site->level);
        stamp_hash = aow_fnv1a64_update_u32_le(stamp_hash, (uint32_t)site->kind);
        stamp_hash = aow_fnv1a64_update_u32_le(stamp_hash, (uint32_t)site->razed);
        stamp_hash = aow_fnv1a64_update_u32_le(stamp_hash, (uint32_t)site->walls);
        stamp_hash = aow_fnv1a64_update_u32_le(stamp_hash, (uint32_t)site->city_size);
        stamp_hash = aow_fnv1a64_update_u32_le(stamp_hash, (uint32_t)site->owner);
        stamp_hash = aow_fnv1a64_update_u32_le(stamp_hash, (uint32_t)site->structure_index);
        stamp_hash = aow_fnv1a64_update_u32_le(stamp_hash, (uint32_t)site->enchantments);
        stamp_hash = aow_fnv1a64_update_u32_le(stamp_hash, (uint32_t)(site->enchantments >> 32));
        stamp_hash = aow_fnv1a64_update_u32_le(stamp_hash, (uint32_t)site->named_enchantments);
        stamp_hash = aow_fnv1a64_update_u32_le(stamp_hash, has_active);
        stamp_hash = aow_fnv1a64_update_u32_le(stamp_hash, (uint32_t)res_id);
        if (site->level >= 0 && (size_t)site->level < layer_count && site->x >= 0 && site->y >= 0) {
            size_t l = (size_t)site->level;
            const aow_map_level_t *lvl = &sim->map.levels[l];
            if (lvl->hexes && (uint32_t)site->x < ui->map.width && (uint32_t)site->y < ui->map.height &&
                (uint32_t)site->x < lvl->width && (uint32_t)site->y < lvl->height) {
                size_t idx = (size_t)site->y * lvl->width + (size_t)site->x;
                stamp_hash = aow_fnv1a64_update_u32_le(stamp_hash, (uint32_t)lvl->hexes[idx].owner_id);
                if (site->kind == AOW_STRUCTURE_CITY && !site->razed && site->owner >= 0) {
                    for (size_t n = 0; n < 18; ++n) {
                        int32_t nx = site->x + city_r2_offsets[(unsigned)site->x & 1u][n][0];
                        int32_t ny = site->y + city_r2_offsets[(unsigned)site->x & 1u][n][1];
                        if (nx < 0 || ny < 0 || (uint32_t)nx >= ui->map.width ||
                            (uint32_t)ny >= ui->map.height || (uint32_t)nx >= lvl->width ||
                            (uint32_t)ny >= lvl->height) continue;
                        size_t nidx = (size_t)ny * lvl->width + (size_t)nx;
                        stamp_hash = aow_fnv1a64_update_u32_le(stamp_hash, (uint32_t)lvl->hexes[nidx].owner_id);
                    }
                }
            }
        }
    }
    if (sim->map.events) {
        for (size_t i = 0; i < sim->map.event_count; ++i) {
            const aow_map_event_t *ev = &sim->map.events[i];
            if (ev->type != AOW_EVENT_SIGN && ev->type != AOW_EVENT_MESSAGE && ev->type != AOW_EVENT_TUTORIAL)
                continue;
            uint32_t fired = (ev->type != AOW_EVENT_SIGN && sim->event_fired.bits &&
                i < sim->event_fired.bit_count && (sim->event_fired.bits[i / 8u] & (1u << (i % 8u)))) ? 1u : 0u;
            stamp_hash = aow_fnv1a64_update_u32_le(stamp_hash, (uint32_t)ev->type);
            stamp_hash = aow_fnv1a64_update_u32_le(stamp_hash, (uint32_t)ev->x);
            stamp_hash = aow_fnv1a64_update_u32_le(stamp_hash, (uint32_t)ev->y);
            stamp_hash = aow_fnv1a64_update_u32_le(stamp_hash, (uint32_t)ev->level);
            stamp_hash = aow_fnv1a64_update_u32_le(stamp_hash, fired);
            if (!fired && ev->level < layer_count && sim->map.levels[ev->level].hexes &&
                ev->x < sim->map.levels[ev->level].width && ev->y < sim->map.levels[ev->level].height) {
                const aow_map_level_t *lvl = &sim->map.levels[ev->level];
                size_t idx = (size_t)ev->y * lvl->width + (size_t)ev->x;
                stamp_hash = aow_fnv1a64_update_u32_le(stamp_hash, (uint32_t)lvl->hexes[idx].owner_id);
            }
        }
    }
    if (need_bake || !ui->stamp_cache_valid || ui->stamp_hash != stamp_hash) {
        ui->stamp_cache_valid = false;
        if (sim->city_count > ui->stamped_cap) {
            if (sim->city_count > SIZE_MAX / sizeof *ui->stamped_cells) return false;
            uint32_t *indices = aow_malloc(sim->city_count * sizeof *indices);
            uint8_t *layers = aow_malloc(sim->city_count * sizeof *layers);
            if (!indices || !layers) { aow_free(indices); aow_free(layers); return false; }
            if (ui->stamped_count) {
                memcpy(indices, ui->stamped_cells, ui->stamped_count * sizeof *indices);
                memcpy(layers, ui->stamped_layers, ui->stamped_count * sizeof *layers);
            }
            aow_free(ui->stamped_cells); aow_free(ui->stamped_layers);
            ui->stamped_cells = indices; ui->stamped_layers = layers;
            ui->stamped_cap = sim->city_count;
        }
        for (size_t i = 0; i < ui->stamped_count; ++i) {
            size_t l = ui->stamped_layers[i], idx = ui->stamped_cells[i];
            aow_hex_render_cell_t *dst = &ui->map.layers[l][idx];
            dst->feature = ui->static_features[l][idx];
            dst->flags = ui->static_flags[l][idx];
            dst->structure_sprite_key = NULL;
            dst->structure_anim_seq = NULL;
            dst->cell_fx_flags = 0;
            dst->enchanted = false;
            const aow_map_level_t *lvl = &sim->map.levels[l];
            size_t sx = ui->map.width ? idx % ui->map.width : 0;
            size_t sy = ui->map.width ? idx / ui->map.width : 0;
            if (lvl->hexes && sx < lvl->width && sy < lvl->height) {
                const aow_map_hex_t *src = &lvl->hexes[sy * lvl->width + sx];
                dst->owner = src->owner_id < 0 ? UINT32_MAX : (uint32_t)src->owner_id;
            } else {
                dst->owner = UINT32_MAX;
            }
        }
        ui->stamped_count = 0;
        for (size_t c = 0; c < sim->city_count; ++c) {
            aow_sim_city_t *site = &sim->cities[c];
            if (site->level < 0 || (size_t)site->level >= layer_count || site->x < 0 || site->y < 0 ||
                (uint32_t)site->x >= ui->map.width || (uint32_t)site->y >= ui->map.height ||
                (uint32_t)site->x >= sim->map.levels[site->level].width ||
                (uint32_t)site->y >= sim->map.levels[site->level].height) continue;
            size_t l = (size_t)site->level, idx = (size_t)site->y * ui->map.width + (size_t)site->x;
            if (idx > UINT32_MAX) return false;
            aow_hex_render_cell_t *dst = &ui->map.layers[l][idx];
            dst->enchanted = site->kind == AOW_STRUCTURE_CITY && (site->enchantments != 0 || site->named_enchantments != 0);
            if (site->kind == AOW_STRUCTURE_CITY && !dst->enchanted &&
                site->active_spells.bits && site->active_spells.bit_count > 0) {
                size_t full_bytes = site->active_spells.bit_count / 8u;
                for (size_t b = 0; b < full_bytes; ++b)
                    if (site->active_spells.bits[b] != 0) dst->enchanted = true;
                unsigned remaining = site->active_spells.bit_count % 8u;
                if (remaining && (site->active_spells.bits[full_bytes] & ((1u << remaining) - 1u)))
                    dst->enchanted = true;
            }
            if (!strategic_stamp_push(ui, l, idx)) return false;
            int32_t res_id = site->structure_index < sim->map.structure_count ?
                sim->map.structures[site->structure_index].resource_id : -1;
            const aow_terrain_def_t *structure = structure_by_id(sim->rules, res_id);
            uint32_t slot = UINT32_MAX;
            dst->cell_fx_flags = 0;
            if (site->kind == AOW_STRUCTURE_CITY) {
                uint32_t base = site->level > 0 ? 40u : 0u;
                slot = site->razed ? base + 6u : site->walls == AOW_WALL_STONE ? base + 3u :
                    site->walls == AOW_WALL_WOOD ? base + 2u : base;
                if (site->razed) {
                    dst->cell_fx_flags |= AOW_CELL_FX_SMOKE;
                } else {
                    uint32_t cmask = site->named_enchantments | (uint32_t)site->enchantments;
                    if (cmask & AOW_CITY_ANTI_MAGIC_SHELL) dst->cell_fx_flags |= AOW_CELL_FX_AMSHELL;
                    if (cmask & AOW_CITY_WALL_OF_FIRE) dst->cell_fx_flags |= AOW_CELL_FX_FIREWALL;
                    if (cmask & AOW_CITY_WALL_OF_THORNS) dst->cell_fx_flags |= AOW_CELL_FX_THORNS;
                }
                if (structure) dst->structure_sprite_key = ensure_map_obj_sprite(&s->hex_renderer, structure, "structure", slot);
                else {
                    static const char *const cities[] = {"Images/City1.ILB", "Images/City2.ILB", "Images/City3.ILB", "Images/City4.ILB"};
                    int32_t tier = site->city_size < 0 ? 0 : site->city_size > 3 ? 3 : site->city_size;
                    dst->structure_sprite_key = aow_hex_renderer_ensure_sprite(&s->hex_renderer, cities[tier], slot);
                }
                dst->feature = site->razed ? AOW_FEATURE_RUINS : AOW_FEATURE_CITY;
            }
            else {
                if (!structure) structure = terrain_by_id(sim->rules, res_id);
                dst->structure_sprite_key = ensure_map_obj_sprite(&s->hex_renderer, structure, "structure", UINT32_MAX);
            }
            dst->structure_anim_seq = (site->kind == AOW_STRUCTURE_CITY || site->razed)
                ? NULL : find_animated_map_seq(structure, slot);
            if (site->kind == AOW_STRUCTURE_CAVE || site->kind == AOW_STRUCTURE_TELEPORT) {
                dst->feature = AOW_FEATURE_GATEWAY;
                if (site->level > 0) dst->flags |= AOW_CELL_FLAG_GATEWAY_UP;
                if (site->level + 1 < sim->map.level_count) dst->flags |= AOW_CELL_FLAG_GATEWAY_DOWN;
            } else if (site->kind == AOW_STRUCTURE_EXPLORATION || site->kind == AOW_STRUCTURE_DUNGEON)
                dst->feature = AOW_FEATURE_RUINS;
            if (site->owner >= 0) dst->owner = (uint32_t)site->owner;
            if (site->kind == AOW_STRUCTURE_CITY && !site->razed && site->owner >= 0) {
                const aow_map_level_t *lvl = &sim->map.levels[l];
                for (size_t n = 0; n < 18; ++n) {
                    int32_t ny = site->y + city_r2_offsets[(unsigned)site->x & 1u][n][1];
                    if (ny < 0 || (uint32_t)ny >= ui->map.height || (uint32_t)ny >= lvl->height) continue;
                    int32_t nx = site->x + city_r2_offsets[(unsigned)site->x & 1u][n][0];
                    if (nx < 0 || (uint32_t)nx >= ui->map.width || (uint32_t)nx >= lvl->width) continue;
                    size_t nidx = (size_t)ny * ui->map.width + (size_t)nx;
                    aow_hex_render_cell_t *ndst = &ui->map.layers[l][nidx];
                    if (ndst->owner == UINT32_MAX) {
                        if (!strategic_stamp_push(ui, l, nidx)) return false;
                        ndst->owner = (uint32_t)site->owner;
                    }
                }
            }
        }
        if (sim->map.events) {
            for (size_t i = 0; i < sim->map.event_count; ++i) {
                const aow_map_event_t *ev = &sim->map.events[i];
                if (ev->type != AOW_EVENT_SIGN && ev->type != AOW_EVENT_MESSAGE && ev->type != AOW_EVENT_TUTORIAL)
                    continue;
                if (ev->type != AOW_EVENT_SIGN && sim->event_fired.bits && i < sim->event_fired.bit_count &&
                    (sim->event_fired.bits[i / 8u] & (1u << (i % 8u))))
                    continue;
                if (ev->level >= layer_count || ev->x >= ui->map.width || ev->y >= ui->map.height ||
                    ev->x >= sim->map.levels[ev->level].width || ev->y >= sim->map.levels[ev->level].height)
                    continue;
                size_t idx = (size_t)ev->y * ui->map.width + (size_t)ev->x;
                if (!strategic_stamp_push(ui, ev->level, idx)) return false;
                ui->map.layers[ev->level][idx].flags |= AOW_CELL_FLAG_EVENT_SIGN;
            }
        }
        ui->stamp_hash = stamp_hash;
        ui->stamp_cache_valid = true;
    }
    size_t fog_offset = 0;
    for (size_t l = 0; l < layer_count; ++l) {
        const aow_map_level_t *level = &sim->map.levels[l];
        size_t lw = level->width, lh = level->height, n = lw * lh;
        if ((lh == 0 || n / lh == lw) && fog_offset <= SIZE_MAX - n &&
            lw == ui->map.width && lh <= ui->map.height && fog_offset + n <= sim->hex_count &&
            player && player->fog && player->shroud.bits && fog_offset + n <= player->shroud.bit_count) {
            aow_hex_render_cell_t *layer_cells = ui->map.layers[l];
            const uint8_t *overlays = sim->hex_overlays;
            const uint8_t *shroud_bits = player->shroud.bits;
            const uint32_t *fog_arr = player->fog;
            for (size_t i = 0; i < n; ++i) {
                size_t fi = fog_offset + i;
                aow_hex_render_cell_t *dst = &layer_cells[i];
                dst->terraform_overlay = overlays ? overlays[fi] : 0;
                dst->fog = (shroud_bits[fi >> 3] & (uint8_t)(1u << (fi & 7u)))
                    ? AOW_FOG_SHROUD : (fog_arr[fi] ? AOW_FOG_VISIBLE : AOW_FOG_EXPLORED);
            }
        } else {
            for (uint32_t y = 0; y < level->height && y < ui->map.height; ++y) {
                for (uint32_t x = 0; x < level->width && x < ui->map.width; ++x) {
                    aow_hex_render_cell_t *dst = &ui->map.layers[l][(size_t)y * ui->map.width + x];
                    size_t fi = fog_offset + (size_t)y * level->width + x;
                    dst->terraform_overlay = sim->hex_overlays && fi < sim->hex_count ? sim->hex_overlays[fi] : 0;
                    dst->fog = AOW_FOG_EXPLORED;
                    if (player && fi < player->shroud.bit_count && player->shroud.bits &&
                        (player->shroud.bits[fi >> 3] & (uint8_t)(1u << (fi & 7)))) dst->fog = AOW_FOG_SHROUD;
                    else if (player && player->fog && fi < sim->hex_count)
                        dst->fog = player->fog[fi] ? AOW_FOG_VISIBLE : AOW_FOG_EXPLORED;
                }
            }
        }
        fog_offset += (size_t)level->width * level->height;
    }
    if (sim->stack_count > ui->render_unit_cap) {
        aow_hex_render_unit_t *p = aow_realloc(ui->render_units, sim->stack_count * sizeof *p);
        if (!p && sim->stack_count) return false;
        ui->render_units = p;
        ui->render_unit_cap = sim->stack_count;
    }
    size_t units = 0;
    for (size_t i = 0; i < sim->stack_count; ++i) {
        aow_sim_stack_t *st = &sim->stacks[i];
        if (st->level < 0 || st->level >= (int32_t)AOW_LAYER_COUNT) continue;
        if (ui->map.show_fog && st->owner != sim->active_player) {
            if ((size_t)st->level >= layer_count || st->x < 0 || st->y < 0 ||
                (uint32_t)st->x >= ui->map.width || (uint32_t)st->y >= ui->map.height ||
                !ui->map.layers[st->level] ||
                ui->map.layers[st->level][(size_t)st->y * ui->map.width + (size_t)st->x].fog != AOW_FOG_VISIBLE)
                continue;
            bool all_hidden = true;
            for (size_t j = 0; j < st->unit_count && j < AOW_SIM_STACK_MAX; ++j) {
                uint32_t idx = st->unit_indices[j];
                if (idx < sim->unit_count && sim->units[idx].hp > 0 &&
                    !aow_sim_unit_is_concealed(sim, &sim->units[idx], sim->active_player)) {
                    all_hidden = false;
                    break;
                }
            }
            if (all_hidden) continue;
        }
        aow_sim_unit_t *lead = strategic_lead(s, st);
        unsigned hp = lead && lead->max_hp > 0 ? (unsigned)(lead->hp * 8 / lead->max_hp) : 0;
        unsigned mp = lead && lead->max_mp > 0 ? (unsigned)(lead->mp * 8 / lead->max_mp) : 0;
        int32_t race = -1;
        const aow_unit_def_t *def = strategic_unit_def(sim->rules, lead);
        if (def) race = def->race_id;
        if (race < 0) race = strategic_owner_race(sim, lead ? lead->owner : st->owner);
        bool walking = ui->move_anim_active && st->id == ui->move_anim_stack_id;
        aow_unit_anim_state_t anim = walking ? AOW_UNIT_ANIM_WALK : AOW_UNIT_ANIM_IDLE;
        int32_t facing = walking ? ui->move_facing : (lead ? lead->facing : 2);
        aow_unit_anim_frame_t uframe;
        (void)resolve_unit_frame_anim(s, lead, facing, anim, (uint32_t)s->frame_count, &uframe);
        ui->render_units[units++] = (aow_hex_render_unit_t){.col=st->x,.row=st->y,.layer=(aow_hex_layer_t)st->level,
            .owner=st->owner < 0 ? UINT32_MAX : (uint32_t)st->owner,.selected=st->id==ui->stack_id,
            .hp_pips=(uint8_t)(hp>8?8:hp),.hp_max=8,.mp_pips=(uint8_t)(mp>8?8:mp),.mp_max=8,
            .stack_count=st->unit_count,.sprite_key=uframe.sprite_key,
            .shadow_sprite_key=uframe.shadow_key,.overlay_sprite_key=uframe.overlay_key,
            .overlay_ox=uframe.overlay_ox,.overlay_oy=uframe.overlay_oy,
            .race_id=(uint8_t)(race < 0 ? 0 : race > UINT8_MAX ? UINT8_MAX : race),
            .is_leader=lead && lead->is_leader,
            .flip_x=false};
        if (walking) {
            double u = 1.0 - ui->move_anim_t;
            if (ui->move_path_len > 0) {
                double final_x, final_y;
                aow_camera_hex_to_world(&s->renderer.camera, st->x, st->y, &final_x, &final_y);
                double ease = 1.0 - u * u * u;
                double cur_x = ui->move_anim_from_x + (ui->move_anim_to_x - ui->move_anim_from_x) * ease;
                double cur_y = ui->move_anim_from_y + (ui->move_anim_to_y - ui->move_anim_from_y) * ease;
                ui->render_units[units - 1].offset_x = cur_x - final_x;
                ui->render_units[units - 1].offset_y = cur_y - final_y;
            } else {
                double inv = u * u * u;
                ui->render_units[units - 1].offset_x = (ui->move_anim_from_x - ui->move_anim_to_x) * inv;
                ui->render_units[units - 1].offset_y = (ui->move_anim_from_y - ui->move_anim_to_y) * inv;
            }
        }
    }
    ui->map.units = ui->render_units;
    ui->map.unit_count = units;
    if (ui->path.count > ui->render_path_cap) {
        aow_hex_path_step_t *p = aow_realloc(ui->render_path, ui->path.count * sizeof *p);
        if (!p && ui->path.count) return false;
        ui->render_path = p;
        ui->render_path_cap = ui->path.count;
    }
    aow_sim_stack_t *selected = strategic_stack(s, ui->stack_id);
    aow_sim_unit_t *lead = strategic_lead(s, selected);
    int rem = lead ? lead->mp : 4, maxp = lead && lead->max_mp > 0 ? lead->max_mp : 4;
    unsigned turn = 0;
    aow_sim_pos_t from = selected ? (aow_sim_pos_t){selected->x, selected->y, selected->level} : (aow_sim_pos_t){0};
    for (size_t i = 0; i < ui->path.count; ++i) {
        aow_sim_pos_t to = ui->path.steps[i];
        int cost = selected ? aow_sim_stack_move_cost(sim, selected, from, to) :
            (int)(ui->path.total_cost / ui->path.count);
        if (cost > rem) { if (turn < UINT8_MAX) ++turn; rem = maxp; }
        rem -= cost;
        ui->render_path[i] = (aow_hex_path_step_t){.col=to.x,.row=to.y,
            .layer=(aow_hex_layer_t)to.level,.turn_index=(uint8_t)turn};
        from = to;
    }
    if (ui->path.count) {
        aow_sim_pos_t dst = ui->path.steps[ui->path.count-1];
        const aow_hex_render_cell_t *dst_cell = NULL;
        if ((unsigned)dst.level < layer_count && dst.x >= 0 && dst.y >= 0 &&
            (uint32_t)dst.x < ui->map.width && (uint32_t)dst.y < ui->map.height)
            dst_cell = &ui->map.layers[dst.level][(size_t)dst.y * ui->map.width + (size_t)dst.x];
        for (size_t i = 0; dst_cell && (!ui->map.show_fog || dst_cell->fog == AOW_FOG_VISIBLE) && i < sim->stack_count; ++i) {
            const aow_sim_stack_t *st = &sim->stacks[i];
            if (st->x == dst.x && st->y == dst.y && st->level == dst.level && st->owner != sim->active_player)
                ui->render_path[ui->path.count-1].is_attack = true;
        }
        for (size_t i = 0; dst_cell && (!ui->map.show_fog || dst_cell->fog != AOW_FOG_SHROUD) && i < sim->city_count; ++i) {
            const aow_sim_city_t *c = &sim->cities[i];
            if (c->x == dst.x && c->y == dst.y && c->level == dst.level &&
                c->kind == AOW_STRUCTURE_CITY && !c->razed && c->owner != sim->active_player)
                ui->render_path[ui->path.count-1].is_attack = true;
        }
    }
    ui->map.path = ui->render_path;
    ui->map.path_count = ui->path.count;
    ui->map.active_layer = (aow_hex_layer_t)(sim->map.viewed_layer < AOW_LAYER_COUNT ? sim->map.viewed_layer : 0);
    ui->map.has_selection = strategic_stack(s,ui->stack_id) != NULL;
    ui->map.selected_col = ui->selection.x;
    ui->map.selected_row = ui->selection.y;
    ui->map.hover_col = ui->hover.x;
    ui->map.hover_row = ui->hover.y;
    ui->map.show_grid = ui->show_grid;
    ui->map.show_fog = true;
    ui->map.water_anim_frame = (uint32_t)(s->frame_count / 8);
    ui->map.anim_tick = (uint32_t)s->frame_count;
    return true;
}

static void strategic_select_arena_paths(const aow_sim_t *sim,
                                         const aow_sim_stack_t *battle_stack,
                                         int32_t battle_layer,
                                         const char *paths[3])
{
    static const char *const br_ui[3] = {
        "TCMaps/BrUiA000.hsm", "TCMaps/BrUiB000.hsm", "TCMaps/BrUiC000.hsm"
    };
    static const char *const br_uw[3] = {
        "TCMaps/BrUWA000.hsm", "TCMaps/BrUwB000.hsm", "TCMaps/BrUWC000.hsm"
    };
    static const char *const br_la[3] = {
        "TCMaps/BrLaA000.hsm", "TCMaps/BrLaB000.HSM", "TCMaps/BrLaC000.hsm"
    };
    static const char *const br_ic[3] = {
        "TCMaps/BrIcA000.hsm", "TCMaps/BrIcB000.hsm", "TCMaps/BrIcC000.hsm"
    };
    static const char *const br_wa[3] = {
        "TCMaps/BrWaA000.hsm", "TCMaps/BrWaB000.hsm", "TCMaps/BrWaC000.hsm"
    };
    static const char *const lair_maps[4] = {
        "TCMaps/eMrLr000.HSM", "TCMaps/eMrLr001.hsm",
        "TCMaps/eMrLr002.hsm", "TCMaps/eMrLr003.hsm"
    };
    const char *path = "TCMaps/Blank000.HSM";
    const char *fallback = NULL;
    int32_t bx = battle_stack ? battle_stack->x : 0;
    int32_t by = battle_stack ? battle_stack->y : 0;
    uint32_t hash = (uint32_t)(bx + by);
    uint32_t v3 = hash % 3u;
    const aow_map_hex_t *hex = battle_stack ? aow_map_hex_at(&sim->map,
        bx, by, battle_layer) : NULL;
    const aow_map_structure_t *structure = hex && hex->structure_index >= 0 &&
        (size_t)hex->structure_index < sim->map.structure_count ?
        &sim->map.structures[hex->structure_index] : NULL;
    const char *name = structure ? structure->name : NULL;
    aow_structure_kind_t kind = structure ? structure->kind : AOW_STRUCTURE_OTHER;
    aow_wall_type_t walls = structure ? structure->walls : AOW_WALL_NONE;
    for (size_t i = 0; hex && i < sim->city_count; ++i) {
        const aow_sim_city_t *city = &sim->cities[i];
        if (city->x == bx && city->y == by && city->level == battle_layer) {
            walls = city->walls;
            kind = city->kind;
            if (city->name && *city->name) name = city->name;
            break;
        }
    }
    aow_wall_type_t battle_walls = sim->battle.wall_type != AOW_WALL_NONE ?
        sim->battle.wall_type : walls;
    if (battle_walls == AOW_WALL_STONE || battle_walls == AOW_WALL_WOOD) {
        path = "TCMaps/CiyW1.HSM";
    } else if (battle_layer > 0) {
        aow_hex_terrain_t terrain = hex ? strategic_terrain(hex, sim->rules) : AOW_TERRAIN_GRASS;
        bool non_city = kind != AOW_STRUCTURE_CITY;
        if (non_city && strategic_name_contains_word(name, "bridge")) {
            if (terrain == AOW_TERRAIN_SNOW) { path = br_ui[v3]; fallback = br_ui[0]; }
            else { path = br_uw[v3]; fallback = br_uw[0]; }
        } else if (non_city && (strategic_name_contains_word(name, "teleport") ||
                                strategic_name_contains_word(name, "teleporter") ||
                                strategic_name_contains_word(name, "portal"))) {
            path = "TCMaps/TeleN000.hsm";
            fallback = "TCMaps/CaveN000.hsm";
        } else {
            path = (hash & 1u) ? "TCMaps/CaveE000.hsm" : "TCMaps/CaveN000.hsm";
            fallback = (hash & 1u) ? "TCMaps/CaveN000.hsm" : "TCMaps/CaveE000.hsm";
        }
    } else if (hex) {
        aow_hex_terrain_t terrain = strategic_terrain(hex, sim->rules);
        bool non_city = kind != AOW_STRUCTURE_CITY;
        bool matched_struct = true;
        if (non_city && strategic_name_contains_word(name, "bridge")) {
            if (terrain == AOW_TERRAIN_LAVA) { path = br_la[v3]; fallback = br_la[0]; }
            else if (terrain == AOW_TERRAIN_SNOW) { path = br_ic[v3]; fallback = br_ic[0]; }
            else { path = br_wa[v3]; fallback = br_wa[0]; }
        } else if (non_city && (strategic_name_contains_word(name, "builder") ||
                                strategic_name_contains_word(name, "guild"))) {
            path = "TCMaps/BGuil000.hsm";
        } else if (non_city && strategic_name_contains_word(name, "shipyard")) {
            path = "TCMaps/SYard000.hsm";
        } else if (non_city && strategic_name_contains_word(name, "pool")) {
            path = "TCMaps/RPool000.hsm";
        } else if (non_city && strategic_name_contains_word(name, "spring")) {
            path = "TCMaps/Slife000.hsm";
        } else if (non_city && (strategic_name_contains_word(name, "fort") ||
                                strategic_name_contains_word(name, "watchtower") ||
                                strategic_name_contains_word(name, "tower"))) {
            path = "TCMaps/TFort000.hsm";
        } else if (non_city && (strategic_name_contains_word(name, "teleport") ||
                                strategic_name_contains_word(name, "teleporter") ||
                                strategic_name_contains_word(name, "portal"))) {
            path = "TCMaps/Telep000.hsm";
        } else if (non_city && strategic_name_contains_word(name, "lair")) {
            path = lair_maps[hash & 3u];
            fallback = lair_maps[0];
        } else if (non_city && strategic_name_contains_word(name, "farm")) {
            path = "TCMaps/Farmx000.hsm";
        } else if (non_city && strategic_name_contains_word(name, "inn")) {
            path = "TCMaps/Innxx000.hsm";
        } else if (non_city && strategic_name_contains_word(name, "mine")) {
            path = "TCMaps/Minex000.hsm";
        } else if (non_city && (strategic_name_contains_word(name, "ruin") ||
                                strategic_name_contains_word(name, "ruins"))) {
            path = (hash & 1u) ? "TCMaps/eRuin001.hsm" : "TCMaps/eRuin000.HSM";
            fallback = "TCMaps/eRuin000.HSM";
        } else if (non_city && strategic_name_contains_word(name, "dungeon")) {
            path = (hash & 1u) ? "TCMaps/eDung001.hsm" : "TCMaps/eDung000.HSM";
            fallback = "TCMaps/eDung000.HSM";
        } else if (non_city && strategic_name_contains_word(name, "crypt")) {
            path = (hash & 1u) ? "TCMaps/eCrpt001.hsm" : "TCMaps/eCrpt000.HSM";
            fallback = "TCMaps/eCrpt000.HSM";
        } else if (non_city && strategic_name_contains_word(name, "ziggurat")) {
            path = (hash & 1u) ? "TCMaps/eZigg001.hsm" : "TCMaps/eZigg000.HSM";
            fallback = "TCMaps/eZigg000.HSM";
        } else if (non_city && strategic_name_contains_word(name, "node")) {
            if (strategic_name_contains_word(name, "air")) path = "TCMaps/NodeA000.HSM";
            else if (strategic_name_contains_word(name, "cosmos")) path = "TCMaps/NodeC000.HSM";
            else if (strategic_name_contains_word(name, "death")) path = "TCMaps/NodeD000.HSM";
            else if (strategic_name_contains_word(name, "earth")) path = "TCMaps/NodeE000.HSM";
            else if (strategic_name_contains_word(name, "fire")) path = "TCMaps/NodeF000.HSM";
            else if (strategic_name_contains_word(name, "life")) path = "TCMaps/NodeL000.HSM";
            else if (strategic_name_contains_word(name, "water")) path = "TCMaps/NodeW000.HSM";
            else path = "TCMaps/FNode000.HSM";
            fallback = "TCMaps/NodeA000.HSM";
        } else {
            matched_struct = false;
        }
        if (!matched_struct && !structure && terrain != AOW_TERRAIN_WATER) {
            unsigned water_mask = 0;
            unsigned water_count = 0;
            for (int d = 0; d < 6; ++d) {
                aow_hex_t nb = aow_hex_neighbor((aow_hex_t){bx, by}, (aow_hex_direction_t)d);
                const aow_map_hex_t *nh = aow_map_hex_at(&sim->map, nb.x, nb.y, 0);
                if (nh && strategic_terrain(nh, sim->rules) == AOW_TERRAIN_WATER) {
                    water_mask |= (1u << (unsigned)d);
                    ++water_count;
                }
            }
            if (water_count > 0) {
                if (water_count >= 4u) {
                    path = ((water_mask & 0x1cu) == 0x1cu) ?
                        "TCMaps/0345c000.hsm" : "TCMaps/0126c000.HSM";
                } else if (water_count == 3u) {
                    static const char *const coast3[4] = {
                        "TCMaps/012xc000.hsm", "TCMaps/023xc000.HSM",
                        "TCMaps/034xc000.hsm", "TCMaps/056xc000.hsm"
                    };
                    path = coast3[(water_mask + hash) & 3u];
                } else if (water_count == 2u) {
                    path = (water_mask & 0x18u) ?
                        "TCMaps/05xxc000.hsm" : "TCMaps/02xxc000.hsm";
                } else {
                    path = "TCMaps/0xxxc000.hsm";
                }
                fallback = "TCMaps/Blank000.HSM";
            }
        }
    }
    paths[0] = path;
    paths[1] = fallback;
    paths[2] = "TCMaps/Blank000.HSM";
}

static const char *pick_place_sfx(const aow_ui_session_t *s, const aow_sim_city_t *c)
{
    if (!s || !s->vfs || !c || c->razed || c->kind == AOW_STRUCTURE_CITY) return NULL;
    const char *n = c->name ? c->name : "";
    const char *sfx = NULL;
    if (c->kind == AOW_STRUCTURE_TELEPORT) sfx = "Sfx/Places/Teleport.WAV";
    else if (c->kind == AOW_STRUCTURE_CAVE) sfx = "Sfx/Places/Gate.WAV";
    else if (str_has_ci(n, "crypt") || str_has_ci(n, "tomb")) sfx = "Sfx/Places/Crypt.WAV";
    else if (str_has_ci(n, "pyramid")) sfx = "Sfx/Places/Pyramid.WAV";
    else if (str_has_ci(n, "ziggurat")) sfx = "Sfx/Places/Ziggurat.WAV";
    else if (c->kind == AOW_STRUCTURE_DUNGEON) sfx = "Sfx/Places/Dung.WAV";
    else if (str_has_ci(n, "water node")) sfx = "Sfx/Places/WNod.wav";
    else if (str_has_ci(n, "node")) sfx = "Sfx/Places/Node.WAV";
    else if (str_has_ci(n, "mine")) sfx = "Sfx/Places/Mine.WAV";
    else if (str_has_ci(n, "farm") || str_has_ci(n, "windmill")) sfx = "Sfx/Places/Farm.WAV";
    else if (str_has_ci(n, "ruin")) sfx = "Sfx/Places/CRuin.wav";
    else if (str_has_ci(n, "lair") || str_has_ci(n, "monster")) sfx = "Sfx/Places/MLair.WAV";
    else if (str_has_ci(n, "grove")) sfx = "Sfx/Places/SGrove.WAV";
    else if (str_has_ci(n, "spring") || str_has_ci(n, "life")) sfx = "Sfx/Places/SoLife.WAV";
    else if (str_has_ci(n, "arena")) sfx = "Sfx/Places/Arena.wav";
    else if (str_has_ci(n, "guild") || str_has_ci(n, "builder")) sfx = "Sfx/Places/BGuild.WAV";
    else if (str_has_ci(n, "watchtower") || str_has_ci(n, "tower")) sfx = "Sfx/Places/WTwr.wav";
    else if (str_has_ci(n, "altar")) {
        if (str_has_ci(n, "light")) sfx = "Sfx/Places/ALight.wav";
        else if (str_has_ci(n, "dark")) sfx = "Sfx/Places/ADark.WAV";
        else if (str_has_ci(n, "ice")) sfx = "Sfx/Places/AIce.wav";
        else if (str_has_ci(n, "pest")) sfx = "Sfx/Places/APest.wav";
    } else if (str_has_ci(n, "force")) sfx = "Sfx/Places/Forcefld.wav";
    else if (str_has_ci(n, "gate")) sfx = "Sfx/Places/Gate.WAV";
    else if (str_has_ci(n, "dungeon")) sfx = "Sfx/Places/Dung.WAV";
    return (sfx && aow_vfs_exists(s->vfs, sfx)) ? sfx : NULL;
}

static int32_t strat_hex_dir(int32_t fx, int32_t fy, int32_t tx, int32_t ty)
{
    for (int32_t d = 0; d < 6; ++d) {
        aow_hex_t next = aow_hex_neighbor((aow_hex_t){fx, fy}, (aow_hex_direction_t)d);
        if (next.x == tx && next.y == ty) return d;
    }
    if (tx < fx) return ty < fy ? AOW_HEX_NW : AOW_HEX_SW;
    if (tx > fx) return ty < fy ? AOW_HEX_NE : AOW_HEX_SE;
    return ty < fy ? AOW_HEX_N : AOW_HEX_S;
}

static void set_strat_move_segment(aow_ui_strategic_state_t *ui, const aow_camera_t *cam)
{
    aow_sim_pos_t from = ui->move_path[ui->move_path_step];
    aow_sim_pos_t to = ui->move_path[ui->move_path_step + 1u];
    aow_camera_hex_to_world(cam, from.x, from.y, &ui->move_anim_from_x, &ui->move_anim_from_y);
    aow_camera_hex_to_world(cam, to.x, to.y, &ui->move_anim_to_x, &ui->move_anim_to_y);
    ui->move_facing = strat_hex_dir(from.x, from.y, to.x, to.y);
}

static void strategic_command(aow_ui_session_t *s, aow_sim_cmd_kind_t kind, uint32_t actor,
                              aow_sim_pos_t dst)
{
    aow_sim_stack_t *stack = kind == AOW_CMD_MOVE_STACK ? strategic_stack(s, actor) : NULL;
    int32_t old_x = stack ? stack->x : 0, old_y = stack ? stack->y : 0;
    int32_t old_level = stack ? stack->level : 0;
    bool had_stack = stack != NULL;
    aow_sim_cmd_t cmd = {.kind=kind,.player=s->sim.active_player,.actor_id=actor,.destination=dst,
                         .tick=s->sim.sim_tick};
    if (aow_sim_exec_cmd(&s->sim,&cmd)) {
        stack = had_stack ? strategic_stack(s, actor) : NULL;
        if (stack && (stack->x != old_x || stack->y != old_y) && stack->level == old_level) {
            aow_ui_strategic_state_t *ui = &s->strategic;
            aow_sim_pos_t new_pos = {stack->x, stack->y, stack->level};
            ui->move_path[0] = (aow_sim_pos_t){old_x, old_y, old_level};
            ui->move_path_step = 0;
            ui->move_path_len = 0;
            for (size_t i = 0; i < ui->path.count && i + 1u < sizeof ui->move_path / sizeof ui->move_path[0]; ++i) {
                aow_sim_pos_t prev = ui->move_path[i], next = ui->path.steps[i];
                if (next.level != old_level ||
                    aow_hex_distance((aow_hex_t){prev.x, prev.y}, (aow_hex_t){next.x, next.y}) != 1u)
                    break;
                ui->move_path[i + 1u] = next;
                if (next.x == new_pos.x && next.y == new_pos.y) {
                    ui->move_path_len = (uint8_t)(i + 2u);
                    break;
                }
            }
            if (!ui->move_path_len) {
                ui->move_path[1] = new_pos;
                ui->move_path_len = 2;
            }
            set_strat_move_segment(ui, &s->renderer.camera);
            ui->move_anim_stack_id = stack->id;
            ui->move_anim_t = 0.0f;
            ui->move_anim_active = true;
        }
        if (kind==AOW_CMD_END_TURN) aow_ui_session_play_ui_sfx(s,"Sfx/Events/NEWTURN.WAV");
        else if (kind==AOW_CMD_MOVE_STACK || kind==AOW_CMD_ENTER_CAVE) {
            const char *msfx=NULL;
            aow_ui_strategic_state_t *st_ui=&s->strategic;
            const aow_sim_stack_t *moved_st=strategic_stack(s,st_ui->stack_id);
            if (moved_st) {
                for (size_t ci=0;ci<s->sim.city_count && !msfx;ci++) {
                    const aow_sim_city_t *sc=&s->sim.cities[ci];
                    if (!sc->razed && sc->x==moved_st->x && sc->y==moved_st->y && sc->level==moved_st->level)
                        msfx=pick_place_sfx(s,sc);
                }
            }
            if (!msfx) {
                msfx="Sfx/Moves/FStep1.wav";
                if (moved_st) {
                    uint8_t caps=aow_sim_stack_capabilities(&s->sim,moved_st);
                    const aow_sim_unit_t *lead=strategic_lead(s,moved_st);
                    const aow_unit_def_t *ldef=lead && s->has_rules?strategic_unit_def(&s->rules,lead):NULL;
                    const char *lname=ldef && ldef->name?ldef->name:"";
                    bool on_water=false;
                    if ((unsigned)moved_st->level<AOW_LAYER_COUNT && st_ui->map.layers[moved_st->level] &&
                        moved_st->x>=0 && moved_st->y>=0 &&
                        (uint32_t)moved_st->x<st_ui->map.width && (uint32_t)moved_st->y<st_ui->map.height) {
                        on_water=st_ui->map.layers[moved_st->level][(size_t)moved_st->y*st_ui->map.width+(size_t)moved_st->x].terrain==AOW_TERRAIN_WATER;
                    }
                    if (caps & AOW_MOVE_FLY) msfx="Sfx/Moves/Wing1.WAV";
                    else if (on_water && (caps & AOW_MOVE_SWIM)) msfx="Sfx/Moves/M_Swim1.WAV";
                    else if (strstr(lname,"Horse") || strstr(lname,"Cavalry") || strstr(lname,"Knight") ||
                             strstr(lname,"Rider") || strstr(lname,"Centaur") || strstr(lname,"Unicorn"))
                        msfx="Sfx/Moves/Horse1.WAV";
                }
                if (s->vfs && !aow_vfs_exists(s->vfs,msfx)) msfx="Sfx/Moves/FStep1.wav";
            }
            aow_ui_session_play_ui_sfx(s,msfx);
        }
    }
}

static void pan_center_hex(aow_camera_t *cam, int32_t col, int32_t row, bool instant)
{
    double wx, wy, z = instant ? cam->zoom : cam->target_zoom;
    aow_camera_hex_to_world(cam, col, row, &wx, &wy);
    aow_camera_pan_to(cam, wx - cam->viewport_w / (2.0 * z),
                      wy - cam->viewport_h / (2.0 * z), instant);
}

static void spawn_strat_fx(aow_ui_strategic_state_t *ui, int32_t col, int32_t row, int32_t level,
                           uint8_t effect_id, uint16_t max_frames)
{
    size_t count = sizeof ui->strat_fx / sizeof ui->strat_fx[0];
    size_t slot = 0;
    while (slot < count && ui->strat_fx[slot].active) ++slot;
    if (slot == count) {
        size_t oldest = 0;
        for (size_t i = 1; i < count; ++i)
            if (ui->strat_fx[i].frame > ui->strat_fx[oldest].frame) oldest = i;
        slot = count - 1u;
        if (oldest < slot)
            memmove(&ui->strat_fx[oldest], &ui->strat_fx[oldest + 1u],
                    (slot - oldest) * sizeof ui->strat_fx[0]);
    }
    ui->strat_fx[slot] = (aow_ui_strat_fx_t){
        .col = col, .row = row, .level = level, .effect_id = effect_id,
        .max_frames = max_frames, .active = max_frames != 0
    };
}

static void draw_strat_fx(aow_ui_session_t *s)
{
    static const struct { const char *library; uint32_t count; } effects[] = {
        {"Images/Effects/Magic.ILB", 132},
        {"Images/Effects/Enchant.ILB", 77},
        {"Images/Effects/ExplBig.ILB", 30},
        {"Images/Effects/Destr.ILB", 18},
        {"Images/Effects/StormLgt.ILB", 35},
        {"Images/Effects/SolarFl.ilb", 14},
        {"Images/Effects/PoisnCld.ILB", 10},
        {"Images/Effects/Swarm.ILB", 22},
        {"Images/Effects/TwinkGr.ILB", 32},
        {"Images/SMOKE.ILB", 12}
    };
    const aow_ui_strategic_state_t *ui = &s->strategic;
    const aow_camera_t *cam = &s->renderer.camera;
    int32_t size = (int32_t)(64.0 * cam->zoom);
    for (size_t i = 0; i < sizeof ui->strat_fx / sizeof ui->strat_fx[0]; ++i) {
        const aow_ui_strat_fx_t *fx = &ui->strat_fx[i];
        if (!fx->active || fx->level != (int32_t)ui->map.active_layer ||
            fx->effect_id >= sizeof effects / sizeof effects[0]) continue;
        uint32_t slot = (uint32_t)fx->frame * effects[fx->effect_id].count / fx->max_frames;
        const char *key = aow_hex_renderer_ensure_sprite(&s->hex_renderer, effects[fx->effect_id].library, slot);
        aow_sprite_t *sprite = key ? aow_sprite_cache_get(&s->renderer.cache, key) : NULL;
        if (!sprite) continue;
        double x, y;
        aow_camera_hex_to_screen(cam, fx->col, fx->row, &x, &y);
        aow_rect_t rect = {(int32_t)floor(x - size / 2.0), (int32_t)floor(y - size / 2.0), size, size};
        aow_renderer_draw_sprite(&s->renderer, sprite, rect, (aow_color_t){255, 255, 255, 255});
    }
}

static void strategic_tome(aow_ui_session_t *s, int w, int h)
{
    aow_ui_ctx_t *u=&s->ui;
    aow_ui_strategic_state_t *st=&s->strategic;
    const aow_ruleset_t *r=s->sim.rules;
    static const char *const tabs[]={"Units","Spells","Abilities","Terrain","Structures"};
    int bw=w<640?w-16:624, bh=h<440?h-16:424;
    if (bw < 100 || bh < 240) {
        if (w <= 0 || h <= 0) { st->tome_open = false; return; }
        aow_ui_draw_panel(u, (aow_rect_t){0, 0, w, h}, (aow_color_t){0, 0, 0, 150});
        if (aow_ui_button(u, (aow_rect_t){0, 0, w, h}, "Close")) {
            if (!u->drawing) aow_ui_session_play_ui_sfx(s, "Sfx/Int/Btn2.WAV");
            st->tome_open = false;
        }
        return;
    }
    int x=(w-bw)/2, y=(h-bh)/2, list_w=bw/2-12, rows=(bh-120)/24;
    aow_color_t ink={246,235,201,255};
    aow_ui_draw_panel(u,(aow_rect_t){0,0,w,h},(aow_color_t){0,0,0,150});
    aow_rect_t box={x,y,bw,bh};
    aow_ui_draw_panel(u,box,(aow_color_t){55,53,45,255});
    aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],box,false);
    aow_ui_draw_label(u,(aow_rect_t){x+12,y+8,bw-24,20},"Tome of Wonders",ink);
    for (int i=0;i<5;i++)
        if (aow_ui_button(u,(aow_rect_t){x+8+i*(bw-16)/5,y+32,(bw-16)/5-2,22},tabs[i])) {
            st->tome_tab=i; st->tome_scroll=0; st->tome_selected=0;
        }
    if (st->tome_tab<0 || st->tome_tab>4) st->tome_tab=0;
    size_t count=0;
    if (r) {
        const size_t counts[]={r->unit_count,r->spell_count,r->ability_count,r->terrain_count,r->structure_count};
        count=counts[st->tome_tab];
    }
    int n=count>(size_t)INT_MAX?INT_MAX:(int)count;
    int max_scroll=n>rows?n-rows:0;
    if (!u->drawing && u->wheel && u->mouse_valid && u->mouse_x>=x && u->mouse_x<x+list_w &&
        u->mouse_y>=y+58 && u->mouse_y<y+bh-45) {
        if (u->wheel>0) st->tome_scroll--;
        else st->tome_scroll++;
    }
    if (aow_ui_button(u,(aow_rect_t){x+8,y+bh-50,32,20},"^")) st->tome_scroll--;
    if (aow_ui_button(u,(aow_rect_t){x+44,y+bh-50,32,20},"v")) st->tome_scroll++;
    if (st->tome_scroll<0) st->tome_scroll=0;
    if (st->tome_scroll>max_scroll) st->tome_scroll=max_scroll;
    if (st->tome_selected<0 || st->tome_selected>=n) st->tome_selected=0;
    for (int i=0;i<rows && i<n-st->tome_scroll;i++) {
        int j=st->tome_scroll+i; const char *name=NULL; char fallback[48];
        if (st->tome_tab==0) name=r->units[j].name;
        else if (st->tome_tab==3) name=r->terrains[j].label;
        else if (st->tome_tab==4) name=r->structures[j].name;
        else if (st->tome_tab==1) name=r->spells[j].description;
        else name=r->abilities[j].description;
        if (!name || !*name) { snprintf(fallback,sizeof fallback,"%s %d",tabs[st->tome_tab],j+1); name=fallback; }
        if (aow_ui_button(u,(aow_rect_t){x+8,y+60+i*24,list_w,22},aow_ui_tr(s,name))) st->tome_selected=j;
    }
    if (n) {
        int j=st->tome_selected, dx=x+list_w+20; char title[128], stats[192]; const char *desc=NULL, *name=NULL;
        if (st->tome_tab==0) {
            const aow_unit_def_t *d=&r->units[j]; name=d->name; desc=d->description;
            snprintf(stats,sizeof stats,"HP %d  MP %d  AT %d  DF %d  DM %d  RS %d  Gold %d  Mana %d",d->stats.hp,d->stats.mp,d->stats.attack,d->stats.defense,d->stats.damage,d->stats.resistance,d->gold_cost,d->mana_cost);
        } else if (st->tome_tab==1) {
            const aow_spell_def_t *d=&r->spells[j]; desc=d->description;
            snprintf(title,sizeof title,"Spell %d",d->id); name=title;
            snprintf(stats,sizeof stats,"Sphere %d  Cast mana %d  Research %d  Upkeep %d",d->sphere,d->cast_cost,d->research_cost,d->upkeep);
        } else if (st->tome_tab==2) {
            const aow_ability_def_t *d=&r->abilities[j]; desc=d->description;
            snprintf(title,sizeof title,"Ability %d",d->id); name=title;
            snprintf(stats,sizeof stats,"ID %d  Value %d  Cost %d",d->id,d->value,d->cost);
        } else {
            const aow_terrain_def_t *d=st->tome_tab==3?&r->terrains[j]:&r->structures[j].map;
            name=st->tome_tab==3?d->label:r->structures[j].name;
            if (st->tome_tab==4) desc=r->structures[j].description;
            snprintf(stats,sizeof stats,"ID %d  Kind %d  Movement %d  Category %u",d->resource.id,(int)d->kind,d->movement_cost,(unsigned)d->category);
        }
        aow_ui_draw_label(u,(aow_rect_t){dx,y+62,bw-list_w-30,30},aow_ui_tr(s,name?name:"Unnamed"),ink);
        aow_ui_draw_label(u,(aow_rect_t){dx,y+96,bw-list_w-30,64},stats,ink);
        if (desc) aow_ui_draw_label(u,(aow_rect_t){dx,y+164,bw-list_w-30,bh-220},aow_ui_tr(s,desc),ink);
    }
    if (aow_ui_button(u,(aow_rect_t){x+bw-90,y+bh-30,80,22},"Close")) st->tome_open=false;
}

static void do_strategic(aow_ui_session_t *s, bool draw)
{
    if (!s || !s->has_sim) return;
    int layers=s->sim.map.level_count;
    if (layers<1) layers=1;
    if (layers>3) layers=3;
    if (s->sim.map.viewed_layer>=layers) s->sim.map.viewed_layer=0;
    if (draw && !aow_ui_strategic_sync_map(s)) return;
    aow_ui_strategic_state_t *st = &s->strategic;
    if (!draw) {
        if (st->move_anim_active) {
            st->move_anim_t += 0.14f;
            if (st->move_anim_t >= 1.0f) {
                if (st->move_path_step + 2u < st->move_path_len) {
                    ++st->move_path_step;
                    st->move_anim_t -= 1.0f;
                    set_strat_move_segment(st, &s->renderer.camera);
                } else {
                    st->move_anim_active = false;
                    st->move_anim_t = 1.0f;
                    st->move_path_len = 0;
                }
            }
        }
        for (size_t i = 0; i < sizeof st->strat_fx / sizeof st->strat_fx[0]; ++i) {
            aow_ui_strat_fx_t *fx = &st->strat_fx[i];
            if (fx->active && ++fx->frame >= fx->max_frames) fx->active = false;
        }
    }
    aow_ui_ctx_t *u = &s->ui;
    uint32_t w=s->renderer.framebuffer.width, h=s->renderer.framebuffer.height;
    if (!w) w=s->config.width ? s->config.width : 800;
    if (!h) h=s->config.height ? s->config.height : 600;
    int side_w=214, bar_h=48, wm_h=236;
    int res_w=(int)w<700?88:108;
    int gold_x=(int)w-((int)w<700?270:332);
    int mana_x=(int)w-((int)w<700?180:216);
    int avail_tabs_w=(int)w-332-52;
    if ((int)w<700) avail_tabs_w=gold_x-52;
    int tab_w=(avail_tabs_w-6)/5;
    if (tab_w>92) tab_w=92;
    if (tab_w<1) tab_w=1;
    int map_pane_w=(int)w > side_w+64 ? (int)w-side_w : (int)w;
    int map_pane_h=(int)h > bar_h+64 ? (int)h-bar_h : (int)h;
    if (wm_h > map_pane_h-214) {
        wm_h=map_pane_h-214;
        if (wm_h<140) wm_h=140;
    }
    aow_rect_t map_inner={6,6,map_pane_w-12,map_pane_h-12};
    aow_rect_t wm_rect={map_pane_w,0,side_w,wm_h};
    st->minimap_rect=(aow_rect_t){wm_rect.x+22,wm_rect.y+38,side_w-44,wm_h-84};
    aow_rect_t ev_rect={map_pane_w,wm_h,side_w,map_pane_h-wm_h};
    aow_rect_t bar_rect={0,map_pane_h,(int)w,bar_h};
    aow_rect_t saved_vp=s->renderer.viewport;
    s->renderer.camera.viewport_x=map_inner.x;
    s->renderer.camera.viewport_y=map_inner.y;
    s->renderer.camera.viewport_w=map_inner.w;
    s->renderer.camera.viewport_h=map_inner.h;
    u->drawing=draw; u->interactive=!draw; u->item_count=0;
    bool was_paused=st->pause_menu_open;
    bool was_inspecting=st->inspect_open;
    bool was_tome=st->tome_open;
    bool was_story=st->story_modal_open;
    bool was_save_modal=st->save_modal_open;
    bool was_objectives=st->objectives_open;
    bool hero_offer_shown=s->sim.hero_offer.active &&
        s->sim.hero_offer.target_player==s->sim.active_player &&
        !st->pause_menu_open && !st->story_modal_open &&
        !st->save_modal_open && !st->objectives_open;
    bool consumed_cancel=false;
    if (!draw) {
        char ev_song[128] = {0}, ev_sample[128] = {0};
        if (aow_sim_take_event_audio(&s->sim, ev_song, sizeof ev_song,
                                     ev_sample, sizeof ev_sample)) {
            if (ev_song[0] && s->audio) {
                if (!aow_audio_play_music_track(s->audio, ev_song, 0.5f, true) &&
                    strncmp(ev_song, "Songs/", 6) != 0) {
                    char full_song[192];
                    snprintf(full_song, sizeof full_song, "Songs/%s", ev_song);
                    (void)aow_audio_play_music_track(s->audio, full_song, 0.5f, true);
                }
            }
            if (ev_sample[0]) {
                if (s->vfs && aow_vfs_exists(s->vfs, ev_sample)) {
                    aow_ui_session_play_ui_sfx(s, ev_sample);
                } else if (strncmp(ev_sample, "Sfx/", 4) != 0) {
                    char full_sfx[192];
                    snprintf(full_sfx, sizeof full_sfx, "Sfx/%s", ev_sample);
                    if (s->vfs && aow_vfs_exists(s->vfs, full_sfx)) {
                        aow_ui_session_play_ui_sfx(s, full_sfx);
                    } else {
                        snprintf(full_sfx, sizeof full_sfx, "Sfx/Events/%s", ev_sample);
                        aow_ui_session_play_ui_sfx(s, full_sfx);
                    }
                } else {
                    aow_ui_session_play_ui_sfx(s, ev_sample);
                }
            }
        }
        if (!st->story_modal_open && !st->pause_menu_open &&
            aow_sim_pop_story_popup(&s->sim, &st->story_modal)) {
            st->story_modal_open = true;
            st->inspect_open = false;
            st->tome_open = false;
            was_story = false;
            aow_ui_session_play_ui_sfx(s, "Sfx/Events/Message.WAV");
        }
    }
    if (!draw && st->story_modal_open && (u->cancel || u->confirm)) {
        st->story_modal_open=false;
        u->cancel=false;
        u->confirm=false;
        consumed_cancel=true;
        aow_ui_session_play_ui_sfx(s,"Sfx/Int/Btn2.WAV");
    }
    if (!draw && st->save_modal_open && u->cancel) {
        st->save_modal_open=false;
        u->cancel=false;
        consumed_cancel=true;
        aow_ui_session_play_ui_sfx(s,"Sfx/Int/Btn2.WAV");
    }
    if (!draw && st->objectives_open && u->cancel) {
        st->objectives_open=false;
        u->cancel=false;
        consumed_cancel=true;
        aow_ui_session_play_ui_sfx(s,"Sfx/Int/Btn2.WAV");
    }
    if (!draw && st->tome_open && u->cancel) {
        st->tome_open=false; u->cancel=false; consumed_cancel=true;
    }
    if (!draw && st->inspect_open && u->cancel) {
        aow_ui_session_play_ui_sfx(s,"Sfx/Int/Btn2.WAV");
        st->inspect_open=false; u->cancel=false; consumed_cancel=true;
    }
    if (!draw && u->cancel) {
        st->pause_menu_open=!st->pause_menu_open;
        aow_ui_session_play_ui_sfx(s,st->pause_menu_open ? "Sfx/Int/Btn1.WAV" : "Sfx/Int/Btn2.WAV");
        if (st->pause_menu_open) st->inspect_open=false;
        u->cancel=false;
    }
    if (!draw && !st->pause_menu_open && !st->inspect_open && !st->tome_open && !consumed_cancel &&
        st->show_minimap && u->right_clicked && s->sim.map.map_width && s->sim.map.map_height &&
        u->right_x>=st->minimap_rect.x && u->right_y>=st->minimap_rect.y &&
        u->right_x<st->minimap_rect.x+st->minimap_rect.w && u->right_y<st->minimap_rect.y+st->minimap_rect.h) {
        int32_t col=(int32_t)((double)(u->right_x-st->minimap_rect.x)/st->minimap_rect.w*s->sim.map.map_width);
        int32_t row=(int32_t)((double)(u->right_y-st->minimap_rect.y)/st->minimap_rect.h*s->sim.map.map_height);
        if (col<0) col=0;
        if ((uint32_t)col>=s->sim.map.map_width) col=(int32_t)s->sim.map.map_width-1;
        if (row<0) row=0;
        if ((uint32_t)row>=s->sim.map.map_height) row=(int32_t)s->sim.map.map_height-1;
        pan_center_hex(&s->renderer.camera,col,row,false);
        u->right_clicked=false;
    }
    if (!draw && !st->pause_menu_open && !st->tome_open && !consumed_cancel && u->right_clicked &&
        u->right_x>=map_inner.x && u->right_x<map_inner.x+map_inner.w &&
        u->right_y>=map_inner.y && u->right_y<map_inner.y+map_inner.h) {
        int32_t col,row;
        aow_camera_screen_to_hex(&s->renderer.camera,u->right_x,u->right_y,&col,&row);
        const aow_map_level_t *level=&s->sim.map.levels[s->sim.map.viewed_layer];
        if (col>=0 && row>=0 && (uint32_t)col<level->width && (uint32_t)row<level->height) {
            if (!st->inspect_open || st->inspect_pos.x!=col || st->inspect_pos.y!=row ||
                st->inspect_pos.level!=s->sim.map.viewed_layer)
                aow_ui_session_play_ui_sfx(s,"Sfx/Events/Info1.WAV");
            st->inspect_open=true;
            st->inspect_pos=(aow_sim_pos_t){col,row,s->sim.map.viewed_layer};
            st->inspect_x=u->right_x; st->inspect_y=u->right_y;
        }
        u->right_clicked=false;
    }
    if (st->inspect_open) {
        aow_sim_pos_t pos=st->inspect_pos;
        if (pos.level<0 || pos.level>=s->sim.map.level_count || pos.x<0 || pos.y<0 ||
            (uint32_t)pos.x>=s->sim.map.levels[pos.level].width ||
            (uint32_t)pos.y>=s->sim.map.levels[pos.level].height) st->inspect_open=false;
    }
    bool block_background=was_paused || st->pause_menu_open || was_inspecting || st->inspect_open || was_tome || st->tome_open || was_story || st->story_modal_open || was_save_modal || st->save_modal_open || was_objectives || st->objectives_open || hero_offer_shown;
    if (!draw && !block_background) {
        if (u->wheel && u->mouse_valid && u->mouse_x>=map_inner.x && u->mouse_y>=map_inner.y &&
            u->mouse_x<map_inner.x+map_inner.w && u->mouse_y<map_inner.y+map_inner.h) {
            aow_camera_t *cam=&s->renderer.camera;
            double next_zoom=cam->target_zoom * pow(1.15, u->wheel);
            aow_camera_zoom_at(cam, next_zoom, (double)u->mouse_x, (double)u->mouse_y, false);
        }
        if (u->direction_x || u->direction_y)
            aow_camera_pan(&s->renderer.camera, (double)u->direction_x * 96.0 / s->renderer.camera.zoom,
                           (double)u->direction_y * 96.0 / s->renderer.camera.zoom, false);
    }
    bool saved_modal=u->modal_open;
    if (block_background) u->modal_open=true;
    st->map.parchment_shroud=true;
    aow_sim_player_t *p=strategic_player(s);
    aow_sim_stack_t *stack=strategic_stack(s,st->stack_id);
    aow_sim_unit_t *lead=strategic_lead(s,stack);
    if (!draw && !block_background && (!stack || stack->owner!=s->sim.active_player)) {
        aow_free(st->path.steps); st->path=(aow_sim_path_t){0};
        st->hover_path_valid=false;
    }
    bool passage=false;
    if (stack && lead && stack->owner==s->sim.active_player) {
        for (size_t i=0;i<s->sim.city_count;i++) {
            const aow_sim_city_t *site=&s->sim.cities[i];
            if (site->x==stack->x && site->y==stack->y && site->level==stack->level &&
                (site->kind==AOW_STRUCTURE_CAVE || site->kind==AOW_STRUCTURE_TELEPORT)) {
                passage=true; break;
            }
        }
    }
    st->map.has_hover = u->mouse_valid && u->mouse_x >= map_inner.x && u->mouse_y >= map_inner.y &&
        u->mouse_x < map_inner.x + map_inner.w && u->mouse_y < map_inner.y + map_inner.h;
    if (st->map.has_hover) {
        aow_camera_screen_to_hex(&s->renderer.camera, u->mouse_x, u->mouse_y, &st->hover.x, &st->hover.y);
        st->hover.level = s->sim.map.viewed_layer;
        st->map.hover_col = st->hover.x;
        st->map.hover_row = st->hover.y;
    }
    if (!draw && !block_background && st->map.has_hover && stack &&
        stack->owner==s->sim.active_player) {
        int32_t col=st->hover.x, row=st->hover.y;
        int32_t layer=(int32_t)s->sim.map.viewed_layer;
        const aow_map_level_t *level=&s->sim.map.levels[layer];
        bool explored=col>=0 && row>=0 && (uint32_t)col<level->width && (uint32_t)row<level->height;
        if (explored && st->map.show_fog) {
            size_t fi=(size_t)row*level->width+(size_t)col;
            for (int32_t i=0;i<layer;i++) fi+=(size_t)s->sim.map.levels[i].width*s->sim.map.levels[i].height;
            if (p && p->shroud.bits && fi<p->shroud.bit_count)
                explored=!(p->shroud.bits[fi>>3] & (uint8_t)(1u<<(fi&7)));
            else if (layer<AOW_LAYER_COUNT && st->map.layers[layer] &&
                     (uint32_t)col<st->map.width && (uint32_t)row<st->map.height)
                explored=st->map.layers[layer][(size_t)row*st->map.width+(size_t)col].fog!=AOW_FOG_SHROUD;
            else explored=false;
        }
        aow_sim_pos_t goal={col,row,layer};
        if (explored && (col!=stack->x || row!=stack->y || layer!=stack->level)) {
            if (!st->hover_path_valid || st->hover_path_stack_id!=stack->id ||
                st->hover_path_tick!=s->sim.sim_tick || st->hover_path_goal.x!=col ||
                st->hover_path_goal.y!=row || st->hover_path_goal.level!=layer) {
                aow_sim_path_t path={0};
                (void)aow_sim_find_path(&s->sim,stack,goal,&path);
                aow_free(st->path.steps); st->path=path;
                st->map.path_count=0;
                st->hover_path_goal=goal;
                st->hover_path_stack_id=stack->id;
                st->hover_path_tick=s->sim.sim_tick;
                st->hover_path_valid=true;
            }
        } else {
            aow_free(st->path.steps); st->path=(aow_sim_path_t){0};
            st->map.path_count=0; st->hover_path_valid=false;
        }
    }
    aow_ui_asset_t *tb=&s->assets[AOW_UI_ASSET_TBWIN];
    char info[192];
    if (draw) {
        s->renderer.viewport=map_inner;
        (void)aow_hex_renderer_draw(&s->hex_renderer,&st->map,&s->renderer.camera);
        draw_strat_fx(s);
        s->renderer.viewport=saved_vp;
        aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],
                                (aow_rect_t){0,0,map_pane_w,map_pane_h},true);
        aow_ui_draw_panel(u,wm_rect,(aow_color_t){78,86,68,255});
        aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],wm_rect,false);
        aow_ui_draw_panel(u,(aow_rect_t){wm_rect.x+6,wm_rect.y+5,side_w-12,22},(aow_color_t){164,133,66,255});
        const char *map_title=s->sim.map.level_count<=1 ? "World Map" :
            s->sim.map.viewed_layer==0 ? "World Map - Surface" :
            s->sim.map.viewed_layer==1 ? "World Map - Caverns" : "World Map - Depths";
        int gx=wm_rect.x+9, gy=wm_rect.y+9;
        aow_renderer_fill_rect(u->renderer,(aow_rect_t){gx+2,gy,10,14},(aow_color_t){25,28,24,255});
        aow_renderer_fill_rect(u->renderer,(aow_rect_t){gx,gy+2,14,10},(aow_color_t){25,28,24,255});
        aow_renderer_fill_rect(u->renderer,(aow_rect_t){gx+3,gy+1,8,12},(aow_color_t){24,65,112,255});
        aow_renderer_fill_rect(u->renderer,(aow_rect_t){gx+1,gy+3,12,8},(aow_color_t){24,65,112,255});
        aow_renderer_fill_rect(u->renderer,(aow_rect_t){gx+3,gy+3,4,3},(aow_color_t){48,153,100,255});
        aow_renderer_fill_rect(u->renderer,(aow_rect_t){gx+6,gy+5,3,4},(aow_color_t){48,153,100,255});
        aow_renderer_fill_rect(u->renderer,(aow_rect_t){gx+9,gy+9,2,2},(aow_color_t){48,153,100,255});
        strategic_font_label(s,AOW_UI_ASSET_FONT_NORMAL,(aow_rect_t){wm_rect.x+24,wm_rect.y+5,side_w-62,22},map_title,(aow_color_t){40,31,20,255});
        aow_rect_t parchment={st->minimap_rect.x-6,st->minimap_rect.y-6,st->minimap_rect.w+12,st->minimap_rect.h+12};
        aow_ui_draw_panel(u,parchment,(aow_color_t){168,142,102,255});
        if (st->show_minimap)
            (void)aow_hex_renderer_draw_minimap(&s->hex_renderer,&st->map,&s->renderer.camera,st->minimap_rect);
        aow_ui_asset_t *scan=&s->assets[AOW_UI_ASSET_SCANWIN];
        int x=parchment.x, y=parchment.y, pw=parchment.w, ph=parchment.h, t=6;
        (void)aow_ui_draw_asset_slot(u,scan,0,(aow_rect_t){x,y,t,t});
        (void)aow_ui_draw_asset_slot(u,scan,1,(aow_rect_t){x+t,y,pw-2*t,t});
        (void)aow_ui_draw_asset_slot(u,scan,2,(aow_rect_t){x+pw-t,y,t,t});
        (void)aow_ui_draw_asset_slot(u,scan,3,(aow_rect_t){x,y+t,t,ph-2*t});
        (void)aow_ui_draw_asset_slot(u,scan,4,(aow_rect_t){x+pw-t,y+t,t,ph-2*t});
        (void)aow_ui_draw_asset_slot(u,scan,5,(aow_rect_t){x,y+ph-t,t,t});
        (void)aow_ui_draw_asset_slot(u,scan,6,(aow_rect_t){x+t,y+ph-t,pw-2*t,t});
        (void)aow_ui_draw_asset_slot(u,scan,7,(aow_rect_t){x+pw-t,y+ph-t,t,t});
        aow_renderer_fill_rect(u->renderer,(aow_rect_t){x,y+ph-1,pw,1},(aow_color_t){58,48,32,255});
        aow_renderer_fill_rect(u->renderer,(aow_rect_t){x+pw-1,y,1,ph},(aow_color_t){58,48,32,255});
        aow_ui_draw_panel(u,ev_rect,(aow_color_t){30,42,28,255});
        aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],ev_rect,false);
        aow_ui_draw_panel(u,(aow_rect_t){ev_rect.x+6,ev_rect.y+5,side_w-12,22},(aow_color_t){164,133,66,255});
        int cx=ev_rect.x+9, crown_y=ev_rect.y+10;
        aow_color_t outline={42,32,16,255}, crown={225,190,75,255};
        aow_renderer_fill_rect(u->renderer,(aow_rect_t){cx,crown_y,14,12},outline);
        aow_renderer_fill_rect(u->renderer,(aow_rect_t){cx+1,crown_y+1,2,5},crown);
        aow_renderer_fill_rect(u->renderer,(aow_rect_t){cx+6,crown_y+1,2,5},crown);
        aow_renderer_fill_rect(u->renderer,(aow_rect_t){cx+11,crown_y+1,2,5},crown);
        aow_renderer_fill_rect(u->renderer,(aow_rect_t){cx+2,crown_y+5,10,2},crown);
        aow_renderer_fill_rect(u->renderer,(aow_rect_t){cx+3,crown_y+7,8,4},crown);
        strategic_font_label(s,AOW_UI_ASSET_FONT_NORMAL,(aow_rect_t){ev_rect.x+24,ev_rect.y+5,side_w-30,22},"Events",(aow_color_t){40,31,20,255});
        int cy=ev_rect.y+30;
        aow_color_t dark={8,12,8,255}, light={78,86,60,255}, ivory={240,232,198,255};
        strategic_recess(u,(aow_rect_t){ev_rect.x+8,cy,side_w-16,68},
                         (aow_color_t){46,54,40,255},dark,light);
        aow_rect_t face={ev_rect.x+11,cy+3,54,62};
        strategic_recess(u,face,(aow_color_t){56,65,48,255},dark,light);
        int32_t pr=(p && p->race_id>=0)?p->race_id%12:0;
        int32_t lface=-1;
        if (p && p->leader_unit_id!=AOW_SIM_NO_ID) {
            for (size_t li=0;li<s->sim.unit_count;++li)
                if (s->sim.units[li].id==p->leader_unit_id) {
                    int32_t mui=s->sim.units[li].map_unit_index;
                    if (mui>=0 && (size_t)mui<s->sim.map.unit_count) lface=s->sim.map.units[mui].face_index;
                    break;
                }
        }
        int32_t cache_tag = (lface>0 && (lface%30)!=0) ? (1000+lface) : pr;
        if (!st->cached_portrait_key || st->cached_portrait_race!=cache_tag) {
            st->cached_portrait_race=cache_tag;
            st->cached_portrait_key=resolve_portrait_key(s,p,NULL,NULL);
        }
        const char *pk=st->cached_portrait_key;
        aow_sprite_t *portrait=pk?aow_sprite_cache_get(&s->renderer.cache,pk):NULL;
        if (portrait) aow_renderer_draw_sprite(&s->renderer,portrait,(aow_rect_t){face.x+1,face.y+1,face.w-2,face.h-2},(aow_color_t){255,255,255,255});
        const char *race="Unknown";
        const aow_race_def_t *race_def=p?aow_ruleset_find_race(&s->rules,p->race_id):NULL;
        if (race_def && race_def->plural && race_def->plural[0]) race=race_def->plural;
        else if (race_def && race_def->name) race=race_def->name;
        else if (race_def) for (size_t i=0;i<s->rules.race_count;i++)
            if (s->rules.races[i].resource.id==p->race_id && s->rules.races[i].name) { race=s->rules.races[i].name; break; }
        aow_rect_t center={face.x+54,cy+3,side_w-16-54-50-6,62};
        strategic_recess(u,center,(aow_color_t){28,36,26,255},dark,light);
        const char *name=p&&p->name?p->name:"Player";
        const aow_ilb_t *font=s->assets[AOW_UI_ASSET_FONT_NORMAL].loaded ?
            &s->assets[AOW_UI_ASSET_FONT_NORMAL].library : u->font;
        char title[192], second[192];
        snprintf(title,sizeof title,"%s of the %s",name,race);
        if (aow_ui_measure_text(u,font,title)<=center.w-6) {
            strategic_centered(s,(aow_rect_t){center.x+3,center.y+4,center.w-6,28},title,ivory);
        } else {
            snprintf(second,sizeof second,"%s of the",name);
            const char *first=aow_ui_measure_text(u,font,second)<=center.w-6 ? second : name;
            strategic_centered(s,(aow_rect_t){center.x+3,center.y+2,center.w-6,15},first,ivory);
            strategic_centered(s,(aow_rect_t){center.x+3,center.y+17,center.w-6,15},race,ivory);
        }
        aow_renderer_fill_rect(u->renderer,(aow_rect_t){center.x+3,center.y+34,center.w-6,1},(aow_color_t){120,108,68,255});
        snprintf(info,sizeof info,"Day %" PRIu32,s->sim.turn);
        strategic_centered(s,(aow_rect_t){center.x+3,center.y+36,center.w-6,22},info,ivory);
        aow_rect_t crest={center.x+center.w,cy+3,50,62};
        strategic_recess(u,crest,(aow_color_t){28,36,26,255},dark,light);
        (void)aow_ui_draw_asset_slot(u,&s->assets[AOW_UI_ASSET_SHIELDSM],(uint32_t)(26+(p&&p->race_id>=0?p->race_id%13:0)),(aow_rect_t){crest.x+2,crest.y+7,46,48});
        aow_ui_draw_panel(u,bar_rect,(aow_color_t){46,52,38,255});
        if (tb->loaded) {
            (void)aow_ui_draw_asset_slot(u,tb,0,(aow_rect_t){0,map_pane_h,49,48});
            char prefix[80];
            snprintf(prefix,sizeof prefix,"ui-%s",tb->sprite_key);
            aow_sprite_t *sp=aow_sprite_cache_load_ilb_slot(&s->renderer.cache,&tb->library,prefix,1);
            if (sp && sp->surface.width && sp->surface.width<=INT_MAX && sp->surface.height && sp->surface.height<=INT_MAX) {
                int tile_w=(int)sp->surface.width, tile_h=(int)sp->surface.height;
                if (tile_h>48) tile_h=48;
                for (int tile_x=49;tile_x<(int)w-155;) {
                    int width=(int)w-155-tile_x; if (width>tile_w) width=tile_w;
                    (void)aow_ui_draw_asset_slot_crop(u,tb,1,(aow_rect_t){0,0,width,tile_h},
                                                     (aow_rect_t){tile_x,map_pane_h,width,tile_h});
                    tile_x+=width;
                }
            }
            (void)aow_ui_draw_asset_slot(u,tb,2,(aow_rect_t){(int)w-155,map_pane_h,155,48});
        }
        aow_renderer_fill_rect(u->renderer,(aow_rect_t){gold_x-2,map_pane_h,(int)w-gold_x+2,1},(aow_color_t){210,194,132,255});
        aow_renderer_fill_rect(u->renderer,(aow_rect_t){gold_x-2,map_pane_h+1,(int)w-gold_x+2,1},(aow_color_t){58,52,32,255});
        if (gold_x-(52+5*tab_w)>=144)
            strategic_turn_indicators(s,gold_x,map_pane_h);
        (void)aow_ui_draw_asset_slot(u,tb,51,(aow_rect_t){gold_x,map_pane_h+12,res_w,26});
        (void)aow_ui_draw_asset_slot(u,tb,52,(aow_rect_t){mana_x,map_pane_h+12,res_w,26});
        strategic_income(s,(aow_rect_t){gold_x+28,map_pane_h+12,res_w-30,26},p?p->gold:0,p?p->gold_income:0);
        strategic_income(s,(aow_rect_t){mana_x+28,map_pane_h+12,res_w-30,26},p?p->mana:0,p?p->mana_income:0);
    }
    bool has_site_ctx = false;
    uint32_t parley_city_id = AOW_SIM_NO_ID, rebuild_city_id = AOW_SIM_NO_ID;
    uint32_t bribe_stack_id = AOW_SIM_NO_ID;
    bool ctx_inn = false, ctx_ship = false, ctx_builder = false;
    if (p && stack && lead && stack->owner == s->sim.active_player && !st->pause_menu_open) {
        for (size_t i = 0; i < s->sim.city_count; ++i) {
            const aow_sim_city_t *sc = &s->sim.cities[i];
            if (sc->kind == AOW_STRUCTURE_CITY && !sc->razed && sc->owner != p->id &&
                sc->level == stack->level && parley_city_id == AOW_SIM_NO_ID &&
                aow_hex_distance((aow_hex_t){stack->x, stack->y}, (aow_hex_t){sc->x, sc->y}) <= 1u) {
                const aow_sim_player_t *tp = NULL;
                for (size_t j = 0; j < s->sim.player_count; ++j)
                    if (s->sim.players[j].id == sc->owner) { tp = &s->sim.players[j]; break; }
                if ((tp && tp->is_independent) || (!tp && sc->owner == 0))
                    parley_city_id = (uint32_t)i;
            }
            if (sc->x == stack->x && sc->y == stack->y && sc->level == stack->level) {
                if (sc->kind == AOW_STRUCTURE_CITY && sc->razed && rebuild_city_id == AOW_SIM_NO_ID)
                    rebuild_city_id = (uint32_t)i;
                if (!sc->razed && sc->name) {
                    const char *nm = sc->name;
                    for (const char *q = nm; *q; ++q) {
                        if ((q[0]=='I'||q[0]=='i')&&(q[1]=='N'||q[1]=='n')&&(q[2]=='N'||q[2]=='n')) ctx_inn = true;
                    }
                    if (strstr(nm, "Shipyard") || strstr(nm, "shipyard")) ctx_ship = true;
                    if (strstr(nm, "Builder") || strstr(nm, "builder") || strstr(nm, "Guild") || strstr(nm, "guild")) ctx_builder = true;
                }
            }
        }
        for (size_t i = 0; i < s->sim.stack_count && bribe_stack_id == AOW_SIM_NO_ID; ++i) {
            const aow_sim_stack_t *os = &s->sim.stacks[i];
            if (!os->unit_count || os->owner == p->id || os->level != stack->level) continue;
            if (aow_hex_distance((aow_hex_t){stack->x, stack->y}, (aow_hex_t){os->x, os->y}) > 1u) continue;
            const aow_sim_player_t *tp = NULL;
            for (size_t j = 0; j < s->sim.player_count; ++j)
                if (s->sim.players[j].id == os->owner) { tp = &s->sim.players[j]; break; }
            if (tp ? tp->is_independent : os->owner == 0)
                bribe_stack_id = os->id;
        }
        has_site_ctx = (parley_city_id != AOW_SIM_NO_ID) || (rebuild_city_id != AOW_SIM_NO_ID) ||
                       (bribe_stack_id != AOW_SIM_NO_ID) || ctx_inn || ctx_ship || ctx_builder;
    }
    bool has_stack_panel = stack && lead;
    int max_y=ev_rect.y+ev_rect.h-(has_stack_panel ? ((passage?26:0)+(has_site_ctx?26:0)+176) : 10);
    int row_y=ev_rect.y+125, row_h=28;
    if (draw) {
        strategic_centered(s,(aow_rect_t){ev_rect.x+8,ev_rect.y+104,side_w-16,20},"Event History",(aow_color_t){220,200,130,255});
        aow_rect_t history={ev_rect.x+8,ev_rect.y+124,side_w-16,max_y-(ev_rect.y+124)};
        if (history.h>2) {
            strategic_recess(u,history,(aow_color_t){18,28,18,255},(aow_color_t){8,12,8,255},(aow_color_t){78,86,60,255});
            aow_rect_t inner={history.x+1,history.y+1,history.w-2,history.h-2};
            if (s->assets[AOW_UI_ASSET_GENERICT].loaded && inner.w>0 && inner.h>0) {
                aow_ui_draw_tiled_slot(u,&s->assets[AOW_UI_ASSET_GENERICT],17,inner);
            } else {
                for (int y=history.y+4;y<history.y+history.h-4;y+=24)
                    for (int x=history.x+4;x<history.x+history.w-10;x+=36)
                        for (int step=0;step<4;step++)
                            aow_renderer_fill_rect(u->renderer,(aow_rect_t){x+step*2,y+step,2,1},(aow_color_t){26,38,24,255});
            }
            for (int dy=row_y+row_h;dy<history.y+history.h-4;dy+=row_h)
                aow_renderer_fill_rect(u->renderer,(aow_rect_t){inner.x,dy,inner.w,1},(aow_color_t){12,18,12,255});
        }
    }
    if (row_y+row_h<=max_y) {
        int row=0;
        for (size_t i=s->sim.event_count; i>0 && row<3; --i) {
            const aow_sim_event_t *ev=&s->sim.events[i-1];
            if (ev->player!=s->sim.active_player) continue;
            aow_rect_t r={ev_rect.x+9,row_y+row*row_h,side_w-18,row_h};
            if (r.y+r.h>max_y) break;
            if (aow_ui_button(u,r,"")) {
                if (ev->kind==AOW_SIM_EV_RESEARCH_DONE) aow_ui_session_set_screen(s,AOW_SCREEN_SPELLBOOK);
                if (ev->x>=0 && ev->y>=0 && ev->level>=0 && ev->level<s->sim.map.level_count && ev->level<AOW_MAP_MAX_LEVELS) {
                    s->sim.map.viewed_layer=(uint8_t)ev->level;
                    aow_ui_session_sync_music_cue(s);
                    st->selection=(aow_sim_pos_t){ev->x,ev->y,ev->level};
                    pan_center_hex(&s->renderer.camera,ev->x,ev->y,false);
                }
            }
            if (draw) {
                aow_ui_asset_t *icons=&s->assets[AOW_UI_ASSET_EVENTICN];
                if (icons->loaded && icons->library.slot_count)
                    (void)aow_ui_draw_asset_slot(u,icons,(uint32_t)ev->kind%icons->library.slot_count,(aow_rect_t){r.x+4,r.y+6,32,16});
                aow_ui_draw_label(u,(aow_rect_t){r.x+36,r.y+2,r.w-37,24},ev->text,(aow_color_t){195,230,120,255});
            }
            ++row;
        }
        if (!row && draw && row_y+row_h<=max_y) {
            snprintf(info,sizeof info,"Day %" PRIu32 " dawns",s->sim.turn);
            aow_rect_t r={ev_rect.x+9,row_y,side_w-18,row_h};
            (void)aow_ui_draw_asset_slot(u,&s->assets[AOW_UI_ASSET_EVENTICN],18,(aow_rect_t){r.x+4,r.y+6,32,16});
            aow_ui_draw_label(u,(aow_rect_t){r.x+36,r.y+2,r.w-37,24},info,(aow_color_t){175,225,95,255});
        }
    }
    if (strategic_tab(u,(aow_rect_t){wm_rect.x+side_w-38,wm_rect.y+8,14,16},"?")) {
        snprintf(s->status, sizeof s->status, "World Map: click to jump, right-click to pan");
        s->status_until_ms = aow_time_ms() + 3500;
    }
    if (strategic_tab(u,(aow_rect_t){wm_rect.x+side_w-22,wm_rect.y+8,14,16},"-"))
        st->show_minimap=!st->show_minimap;
    if (u->mouse_valid) {
        char gtip[160], mtip[160];
        int32_t g_up = p ? aow_sim_player_gold_upkeep(&s->sim, p) : 0;
        int32_t m_up = p ? aow_sim_player_mana_upkeep(&s->sim, p) : 0;
        int32_t g_net = p ? p->gold_income : 0;
        int32_t g_gross = g_net + g_up;
        int32_t m_net = p ? p->mana_income : 0;
        snprintf(gtip, sizeof gtip, "Gold: %d (Gross %+d, Upkeep -%d, Net %+d)",
                 p ? p->gold : 0, g_gross, g_up, g_net);
        snprintf(mtip, sizeof mtip, "Mana: %d (Power %d, Res %u%%, Upkeep -%d, Net %+d)",
                 p ? p->mana : 0, p ? p->power_income : 0, p ? p->research_percent : 50u, m_up, m_net);
        aow_ui_tooltip(u,(aow_rect_t){gold_x,map_pane_h+12,res_w,26},gtip);
        aow_ui_tooltip(u,(aow_rect_t){mana_x,map_pane_h+12,res_w,26},mtip);
    }
    static const char *const filter_tips[]={"Toggle Terrain","Toggle Cities","Toggle Units"};
    if (draw)
        strategic_recess(u,(aow_rect_t){wm_rect.x+side_w-25,wm_rect.y+39,21,64},
                         (aow_color_t){62,58,38,255},(aow_color_t){32,28,18,255},
                         (aow_color_t){190,175,115,255});
    for (int i=0;i<3;i++) {

        aow_rect_t button={wm_rect.x+side_w-22,wm_rect.y+42+i*20,15,15};
        uint8_t bit=(uint8_t)(1u << i);
        if (aow_ui_button(u,button,"")) st->map.minimap_filters ^= bit;
        aow_ui_tooltip(u,button,filter_tips[i]);
        (void)aow_ui_draw_asset_slot(u,&s->assets[AOW_UI_ASSET_SCANWIN],(uint32_t)(8+i*2+((st->map.minimap_filters & bit)!=0)),button);
    }
    static const char *const layer_names[]={"Surface","Caverns","Depths"};
    for (int i=0;i<layers;i++) {
        int left=(side_w-16)*i/layers, right=(side_w-16)*(i+1)/layers;
        aow_rect_t r={wm_rect.x+8+left,wm_rect.y+wm_h-26,right-left,20};
        aow_color_t color=s->sim.map.viewed_layer==i ? (aow_color_t){196,178,112,255} :
                                                     (aow_color_t){142,130,82,255};
        if (strategic_tab_colored(u,r,layer_names[i],color,color) && s->sim.map.level_count>i) {
            s->sim.map.viewed_layer=(uint8_t)i; aow_ui_session_sync_music_cue(s);
        }
    }
    if (stack && lead) {
        if (st->split_stack_id != stack->id) { st->split_stack_id = stack->id; st->split_mask = 0; }
        if (stack->owner == s->sim.active_player && !st->pause_menu_open) {
            int slot_y = ev_rect.y + ev_rect.h - 144;
            int slot_w = (side_w - 16 - 7 * 2) / 8;
            if (slot_w < 14) slot_w = 14;
            unsigned selected_bits = 0;
            for (unsigned i = 0; i < stack->unit_count && i < AOW_SIM_STACK_MAX; ++i) {
                uint32_t ui_ix = stack->unit_indices[i];
                if (ui_ix >= s->sim.unit_count) continue;
                const aow_sim_unit_t *mu = &s->sim.units[ui_ix];
                bool sel = (st->split_mask & (1u << i)) != 0;
                if (sel) ++selected_bits;
                aow_rect_t sr = {ev_rect.x + 8 + (int)i * (slot_w + 2), slot_y, slot_w, 22};
                if (aow_ui_button(u, sr, "")) st->split_mask ^= (uint8_t)(1u << i);
                if (draw) {
                    aow_color_t bg = sel ? (aow_color_t){112, 92, 34, 255} : (aow_color_t){38, 42, 34, 255};
                    aow_color_t bd = sel ? (aow_color_t){245, 210, 80, 255} : (aow_color_t){108, 102, 76, 255};
                    aow_soft_fill_rect(&s->renderer.framebuffer, sr, bg);
                    aow_soft_stroke_rect(&s->renderer.framebuffer, sr, bd);
                    int hp_w = mu->max_hp > 0 ? (sr.w - 4) * (mu->hp > 0 ? mu->hp : 0) / mu->max_hp : 0;
                    if (hp_w > 0) aow_renderer_fill_rect(u->renderer, (aow_rect_t){sr.x + 2, sr.y + sr.h - 5, hp_w, 3},
                                                         mu->hp * 3 <= mu->max_hp ? (aow_color_t){220, 65, 55, 255} : (aow_color_t){95, 210, 85, 255});
                    char idx_txt[4]; snprintf(idx_txt, sizeof idx_txt, "%u", i + 1u);
                    strategic_centered(s, (aow_rect_t){sr.x, sr.y, sr.w, sr.h - 4}, idx_txt, (aow_color_t){240, 232, 198, 255});
                }
                aow_ui_tooltip(u, sr, "Toggle unit for stack split");
            }
            aow_sim_stack_t *merge_target = NULL;
            for (size_t i = 0; i < s->sim.stack_count; ++i) {
                aow_sim_stack_t *other = &s->sim.stacks[i];
                if (other->id != stack->id && other->unit_count > 0 && other->owner == stack->owner &&
                    other->x == stack->x && other->y == stack->y && other->level == stack->level &&
                    stack->unit_count + other->unit_count <= AOW_SIM_STACK_MAX) {
                    merge_target = other; break;
                }
            }
            uint32_t embark_transport = AOW_SIM_NO_ID;
            if (stack->transporter_id == AOW_SIM_NO_ID) {
                for (size_t i = 0; i < s->sim.unit_count; ++i) {
                    const aow_sim_unit_t *tu = &s->sim.units[i];
                    if (tu->owner != stack->owner || tu->hp <= 0 || tu->transport_capacity == 0 ||
                        tu->stack_id == stack->id || tu->level != stack->level ||
                        stack->unit_count > tu->transport_capacity) continue;
                    if (aow_hex_distance((aow_hex_t){stack->x, stack->y}, (aow_hex_t){tu->x, tu->y}) <= 1u) {
                        embark_transport = tu->id; break;
                    }
                }
            }
            int ctx_x = ev_rect.x + 8, ctx_y = ev_rect.y + ev_rect.h - 170;
            if (selected_bits > 0 && selected_bits < stack->unit_count) {
                if (strategic_tab(u, (aow_rect_t){ctx_x, ctx_y, 52, 22}, "Split")) {
                    size_t before_stacks = s->sim.stack_count;
                    aow_sim_cmd_t scmd = {.kind = AOW_CMD_SPLIT_STACK, .player = s->sim.active_player,
                        .actor_id = stack->id, .unit_mask = st->split_mask, .tick = s->sim.sim_tick};
                    if (aow_sim_exec_cmd(&s->sim, &scmd) && s->sim.stack_count > before_stacks) {
                        st->stack_id = s->sim.stacks[s->sim.stack_count - 1].id;
                        st->split_mask = 0;
                        stack = strategic_stack(s, st->stack_id);
                        lead = strategic_lead(s, stack);
                    }
                }
                ctx_x += 56;
            } else if (merge_target) {
                if (strategic_tab(u, (aow_rect_t){ctx_x, ctx_y, 52, 22}, "Merge")) {
                    aow_sim_cmd_t mcmd = {.kind = AOW_CMD_MERGE_STACK, .player = s->sim.active_player,
                        .actor_id = stack->id, .target_id = merge_target->id, .tick = s->sim.sim_tick};
                    if (aow_sim_exec_cmd(&s->sim, &mcmd)) {
                        st->stack_id = merge_target->id;
                        st->split_mask = 0;
                        stack = strategic_stack(s, st->stack_id);
                        lead = strategic_lead(s, stack);
                    }
                }
                ctx_x += 56;
            }
            if (stack && stack->transporter_id != AOW_SIM_NO_ID) {
                if (strategic_tab(u, (aow_rect_t){ctx_x, ctx_y, 76, 22}, "Disembark")) {
                    for (int d = 0; d < 6; ++d) {
                        aow_hex_t nb = aow_hex_neighbor((aow_hex_t){stack->x, stack->y}, (aow_hex_direction_t)d);
                        aow_sim_cmd_t dcmd = {.kind = AOW_CMD_DISEMBARK, .player = s->sim.active_player,
                            .actor_id = stack->id, .destination = {nb.x, nb.y, stack->level}, .tick = s->sim.sim_tick};
                        if (aow_sim_exec_cmd(&s->sim, &dcmd)) break;
                    }
                }
            } else if (stack && embark_transport != AOW_SIM_NO_ID) {
                if (strategic_tab(u, (aow_rect_t){ctx_x, ctx_y, 64, 22}, "Embark")) {
                    aow_sim_cmd_t ecmd = {.kind = AOW_CMD_EMBARK, .player = s->sim.active_player,
                        .actor_id = stack->id, .target_id = embark_transport, .tick = s->sim.sim_tick};
                    (void)aow_sim_exec_cmd(&s->sim, &ecmd);
                }
            }
        }
        if (has_site_ctx && !st->pause_menu_open) {
            int sx = ev_rect.x + 8, sy = ev_rect.y + ev_rect.h - 196;
            if (parley_city_id != AOW_SIM_NO_ID && strategic_tab(u, (aow_rect_t){sx, sy, 56, 22}, "Parley")) {
                aow_sim_cmd_t pcmd = {.kind = AOW_CMD_PARLEY_CITY, .player = s->sim.active_player,
                    .actor_id = stack->id, .target_id = parley_city_id, .tick = s->sim.sim_tick};
                if (!aow_sim_exec_cmd(&s->sim, &pcmd)) {
                    snprintf(s->status, sizeof s->status, "Not enough gold to parley");
                    s->status_until_ms = aow_time_ms() + 3000;
                }
            }
            if (parley_city_id != AOW_SIM_NO_ID) sx += 60;
            if (bribe_stack_id != AOW_SIM_NO_ID && strategic_tab(u, (aow_rect_t){sx, sy, 50, 22}, "Bribe")) {
                aow_sim_cmd_t bcmd = {.kind = AOW_CMD_BRIBE_ARMY, .player = s->sim.active_player,
                    .actor_id = stack->id, .target_id = bribe_stack_id, .tick = s->sim.sim_tick};
                if (!aow_sim_exec_cmd(&s->sim, &bcmd)) {
                    snprintf(s->status, sizeof s->status, "Not enough gold to bribe");
                    s->status_until_ms = aow_time_ms() + 3000;
                }
            }
            if (bribe_stack_id != AOW_SIM_NO_ID) sx += 54;
            if (rebuild_city_id != AOW_SIM_NO_ID && strategic_tab(u, (aow_rect_t){sx, sy, 62, 22}, "Rebuild")) {
                aow_sim_cmd_t rcmd = {.kind = AOW_CMD_CITY_SET_ACTION, .player = s->sim.active_player,
                    .actor_id = rebuild_city_id, .value = AOW_CITY_REBUILD, .tick = s->sim.sim_tick};
                if (!aow_sim_exec_cmd(&s->sim, &rcmd)) {
                    snprintf(s->status, sizeof s->status, "Need 100 gold to rebuild");
                    s->status_until_ms = aow_time_ms() + 3000;
                }
            }
            if (rebuild_city_id != AOW_SIM_NO_ID) sx += 66;
            if (ctx_inn && strategic_tab(u, (aow_rect_t){sx, sy, 46, 22}, "Hire")) {
                aow_sim_cmd_t hcmd = {.kind = AOW_CMD_SITE_ACTION, .player = s->sim.active_player,
                    .actor_id = stack->id, .value = 0, .tick = s->sim.sim_tick};
                if (!aow_sim_exec_cmd(&s->sim, &hcmd)) {
                    snprintf(s->status, sizeof s->status, "Need 100 gold to hire");
                    s->status_until_ms = aow_time_ms() + 3000;
                }
            }
            if (ctx_inn) sx += 50;
            if (ctx_ship && strategic_tab(u, (aow_rect_t){sx, sy, 46, 22}, "Ship")) {
                aow_sim_cmd_t scmd = {.kind = AOW_CMD_SITE_ACTION, .player = s->sim.active_player,
                    .actor_id = stack->id, .value = 1, .tick = s->sim.sim_tick};
                if (!aow_sim_exec_cmd(&s->sim, &scmd)) {
                    snprintf(s->status, sizeof s->status, "Need 100 gold and water");
                    s->status_until_ms = aow_time_ms() + 3000;
                }
            }
            if (ctx_ship) sx += 50;
            if (ctx_builder && strategic_tab(u, (aow_rect_t){sx, sy, 46, 22}, "Road")) {
                aow_sim_cmd_t bcmd = {.kind = AOW_CMD_SITE_ACTION, .player = s->sim.active_player,
                    .actor_id = stack->id, .value = 2, .tick = s->sim.sim_tick};
                (void)aow_sim_exec_cmd(&s->sim, &bcmd);
            }
            if (ctx_builder) sx += 50;
            if (ctx_builder && strategic_tab(u, (aow_rect_t){sx, sy, 50, 22}, "Tower")) {
                aow_sim_cmd_t tcmd = {.kind = AOW_CMD_SITE_ACTION, .player = s->sim.active_player,
                    .actor_id = stack->id, .value = 3, .tick = s->sim.sim_tick};
                (void)aow_sim_exec_cmd(&s->sim, &tcmd);
            }
        }
        if (passage && !st->pause_menu_open) {
            int py_pass = ev_rect.y + ev_rect.h - (has_site_ctx ? 224 : 198);
            aow_rect_t r={ev_rect.x+8,py_pass,side_w-16,24};
            if (aow_ui_button(u,r,"Passage")) {
                int old_level=stack->level;
                strategic_command(s,AOW_CMD_ENTER_CAVE,stack->id,(aow_sim_pos_t){0});
                if (stack->level!=old_level && stack->level>=0 && stack->level<s->sim.map.level_count && stack->level<AOW_MAP_MAX_LEVELS) {
                    s->sim.map.viewed_layer=(uint8_t)stack->level;
                    st->selection=(aow_sim_pos_t){stack->x,stack->y,stack->level};
                    aow_ui_session_sync_music_cue(s);
                }
            }
            if (draw && s->assets[AOW_UI_ASSET_UGPASSG].loaded)
                (void)aow_ui_draw_asset_slot(u,&s->assets[AOW_UI_ASSET_UGPASSG],0,(aow_rect_t){r.x+4,r.y+2,18,20});
            aow_ui_tooltip(u,r,"Enter underground passage");
        }
        snprintf(info,sizeof info,"Units %u HP %d/%d MP %d/%d",stack?stack->unit_count:0,lead?lead->hp:0,lead?lead->max_hp:0,lead?lead->mp:0,lead?lead->max_mp:0);
        strategic_font_label(s,AOW_UI_ASSET_FONT_SMALL,(aow_rect_t){ev_rect.x+8,ev_rect.y+ev_rect.h-118,side_w-16,24},info,(aow_color_t){246,235,201,255});
        if (strategic_tab(u,(aow_rect_t){ev_rect.x+8,ev_rect.y+ev_rect.h-88,62,26},"Guard")) strategic_command(s,AOW_CMD_GUARD,stack->id,(aow_sim_pos_t){0});
        aow_ui_tooltip(u,(aow_rect_t){ev_rect.x+8,ev_rect.y+ev_rect.h-88,62,26},"Fortify stack (+2 Defense)");
        if (strategic_tab(u,(aow_rect_t){ev_rect.x+76,ev_rect.y+ev_rect.h-88,62,26},"Wait")) strategic_command(s,AOW_CMD_WAIT,stack->id,(aow_sim_pos_t){0});
        aow_ui_tooltip(u,(aow_rect_t){ev_rect.x+76,ev_rect.y+ev_rect.h-88,62,26},"Defer stack until later this turn");
        bool points=lead->hero_index>=0 && (size_t)lead->hero_index<s->sim.hero_count &&
                    s->sim.heroes[lead->hero_index].skill_points>0;
        aow_rect_t hero_button={ev_rect.x+144,ev_rect.y+ev_rect.h-88,62,26};
        aow_color_t hero_color=points ? (aow_color_t){210,178,86,255} : (aow_color_t){168,152,92,255};
        if (strategic_tab_colored(u,hero_button,points?"Hero!":"Hero",hero_color,
                                  points ? hero_color : (aow_color_t){196,178,112,255}) &&
            lead->hero_index>=0 && (size_t)lead->hero_index<s->sim.hero_count) {
            s->hero.index=(size_t)lead->hero_index; aow_ui_session_set_screen(s,AOW_SCREEN_HERO);
        }
        if (points) {
            aow_ui_tooltip(u,hero_button,"Hero has unspent skill points");
        }
    }
    if (aow_ui_button(u,(aow_rect_t){4,map_pane_h+5,39,38},tb->loaded?"":"Menu")) {
        if (!draw && !st->pause_menu_open) aow_ui_session_play_ui_sfx(s,"Sfx/Int/Btn1.WAV");
        st->pause_menu_open=true;
        st->inspect_open=false;
        block_background=true;
        u->modal_open=true;
    } else if (!draw && was_paused && st->pause_menu_open && u->clicked &&
               u->click_x>=4 && u->click_x<43 && u->click_y>=map_pane_h+5 && u->click_y<map_pane_h+43) {
        aow_ui_session_play_ui_sfx(s,"Sfx/Int/Btn2.WAV");
        st->pause_menu_open=false;
        u->clicked=false;
    }
    aow_ui_tooltip(u,(aow_rect_t){4,map_pane_h+5,39,38},"Game Menu (Esc)");
    if (draw && tb->loaded) {
        aow_renderer_fill_rect(u->renderer,(aow_rect_t){4,map_pane_h+5,38,38},(aow_color_t){24,20,12,255});
        (void)aow_ui_draw_asset_slot(u,tb,u->down?12:9,(aow_rect_t){5,map_pane_h+6,36,36});
    }
    aow_rect_t tabs[5];
    for (int i=0;i<5;i++) tabs[i]=(aow_rect_t){52+i*tab_w,map_pane_h+2,tab_w,22};
    if (strategic_tab(u,tabs[0],"World Map")) st->show_minimap=!st->show_minimap;
    aow_ui_tooltip(u,tabs[0],"Toggle world map");
    if (strategic_tab(u,tabs[1],"Realm")) { aow_ui_session_play_ui_sfx(s,"Sfx/Int/Btn1.WAV"); aow_ui_session_set_screen(s,AOW_SCREEN_HERO); }
    aow_ui_tooltip(u,tabs[1],"Heroes & Realm Overview");
    if (strategic_tab(u,tabs[2],"Magic")) { aow_ui_session_play_ui_sfx(s,"Sfx/Int/Pagef1.WAV"); aow_ui_session_set_screen(s,AOW_SCREEN_SPELLBOOK); }
    aow_ui_tooltip(u,tabs[2],"Spellbook & Research");
    if (strategic_tab(u,tabs[3],"Relations")) { aow_ui_session_play_ui_sfx(s,"Sfx/Int/Btn1.WAV"); aow_ui_session_set_screen(s,AOW_SCREEN_DIPLOMACY); }
    aow_ui_tooltip(u,tabs[3],"Diplomacy & Alignment");
    if (strategic_tab(u,tabs[4],"Events")) {
        for (size_t i=s->sim.event_count;i>0;--i) {
            const aow_sim_event_t *ev=&s->sim.events[i-1];
            if (ev->player!=s->sim.active_player) continue;
            if (ev->level>=0 && ev->level<s->sim.map.level_count && ev->level<AOW_MAP_MAX_LEVELS &&
                ev->x>=0 && ev->y>=0 && (uint32_t)ev->x<s->sim.map.levels[ev->level].width &&
                (uint32_t)ev->y<s->sim.map.levels[ev->level].height) {
                s->sim.map.viewed_layer=(uint8_t)ev->level;
                aow_ui_session_sync_music_cue(s);
                st->selection=(aow_sim_pos_t){ev->x,ev->y,ev->level};
                pan_center_hex(&s->renderer.camera,ev->x,ev->y,false);
            }
            snprintf(s->status,sizeof s->status,"%s",ev->text);
            s->status_until_ms=aow_time_ms()+3500;
            break;
        }
    }
    aow_ui_tooltip(u,tabs[4],"Show latest event");
    aow_rect_t next_rect={(int)w-78,map_pane_h+5,26,38};
    bool next_unit=aow_ui_button(u,next_rect,tb->loaded?"":">");
    aow_ui_tooltip(u,next_rect,"Next Stack with Moves (Space)");
    if (draw && tb->loaded) {
        aow_renderer_fill_rect(u->renderer,(aow_rect_t){next_rect.x-1,next_rect.y-1,28,40},(aow_color_t){58,52,32,255});
        aow_renderer_fill_rect(u->renderer,(aow_rect_t){next_rect.x-1,next_rect.y-1,28,1},(aow_color_t){210,194,132,255});
        aow_renderer_fill_rect(u->renderer,(aow_rect_t){next_rect.x-1,next_rect.y,1,38},(aow_color_t){210,194,132,255});
        if (!aow_ui_draw_asset_slot(u,tb,u->down?4:3,next_rect))
            aow_ui_draw_label(u,next_rect,">",(aow_color_t){246,235,201,255});
    }
    aow_rect_t turn_rect={(int)w-50,map_pane_h+5,38,38};
    aow_ui_asset_t *turn=&s->assets[AOW_UI_ASSET_TBTURNBT];
    bool end_turn=aow_ui_button(u,turn_rect,turn->loaded?"":"End");
    aow_ui_tooltip(u,turn_rect,"End Turn (Ctrl+Enter)");
    if (draw && turn->loaded) {
        aow_renderer_fill_rect(u->renderer,turn_rect,(aow_color_t){24,20,12,255});
        (void)aow_ui_draw_asset_slot(u,turn,(uint32_t)((s->frame_count/4u)%16u),
                                     (aow_rect_t){turn_rect.x+1,turn_rect.y+1,36,36});
    }
    uint8_t requests[16], req_total=0;
    if (!draw && !block_background) {
        req_total=st->req_count;
        memcpy(requests,st->req_queue,req_total);
        st->req_count=0;
    }
    for (unsigned req_i=0; req_i<(unsigned)req_total+2; ++req_i) {
        uint8_t request=req_i<req_total ? requests[req_i] : req_i==req_total ? (next_unit ? 1 : 0) : (end_turn ? 4 : 0);
        if (request==1) {
            aow_ui_session_play_ui_sfx(s,"Sfx/Int/Center.WAV");
            size_t start=0;
            for (size_t i=0;i<s->sim.stack_count;i++) if (s->sim.stacks[i].id==st->stack_id) { start=i+1; break; }
            bool found=false;
            for (int pass=0;pass<2 && !found;pass++) for (size_t i=0;i<s->sim.stack_count;i++) {
                aow_sim_stack_t *next=&s->sim.stacks[(start+i)%s->sim.stack_count];
                aow_sim_unit_t *next_lead=strategic_lead(s,next);
                if (next->owner==s->sim.active_player && next->unit_count>0 && (pass || (next_lead && next_lead->mp>0))) { st->stack_id=next->id; st->selection=(aow_sim_pos_t){next->x,next->y,next->level}; if (next->level>=0 && next->level<s->sim.map.level_count) s->sim.map.viewed_layer=(uint8_t)next->level; aow_ui_session_sync_music_cue(s); pan_center_hex(&s->renderer.camera,next->x,next->y,false); found=true; break; }
            }
            stack=strategic_stack(s,st->stack_id);
            lead=strategic_lead(s,stack);
        } else if ((request==2 || request==3) && stack && lead) {
            strategic_command(s,request==2 ? AOW_CMD_GUARD : AOW_CMD_WAIT,stack->id,(aow_sim_pos_t){0});
        } else if (request==4 && (p=strategic_player(s))) {
            int32_t old=s->sim.active_player;
            strategic_command(s,AOW_CMD_END_TURN,0,(aow_sim_pos_t){0});
            unsigned loops=0;
            while (!s->sim.game_over && !s->sim.battle.active && loops++<32) {
                aow_sim_player_t *now=strategic_player(s);
                if (!now || !now->is_ai || !s->ai_hook.run_strategic_turn) break;
                if (!s->ai_hook.run_strategic_turn(&s->sim,now->id,s->config.smart_ai,s->ai_hook.user)) break;
            }
            if (old!=s->sim.active_player) {
                p=strategic_player(s);
                aow_sim_stack_t *focus=NULL;
                bool leader_found=false;
                for (size_t i=0;i<s->sim.stack_count && !leader_found;i++) {
                    aow_sim_stack_t *candidate=&s->sim.stacks[i];
                    if (candidate->owner!=s->sim.active_player || !candidate->unit_count) continue;
                    if (!focus) focus=candidate;
                    for (size_t j=0;p && j<candidate->unit_count;j++) {
                        size_t index=candidate->unit_indices[j];
                        if (index<s->sim.unit_count && s->sim.units[index].id==p->leader_unit_id &&
                            s->sim.units[index].hp>0) {
                            focus=candidate; leader_found=true; break;
                        }
                    }
                }
                st->stack_id=focus?focus->id:AOW_SIM_NO_ID;
                aow_sim_pos_t focus_pos={0,0,(int32_t)s->sim.map.viewed_layer};
                bool have_focus=false;
                if (focus) {
                    focus_pos=(aow_sim_pos_t){focus->x,focus->y,focus->level};
                    have_focus=true;
                } else for (size_t i=0;i<s->sim.city_count;i++) {
                    const aow_sim_city_t *city=&s->sim.cities[i];
                    if (city->owner==s->sim.active_player && city->kind==AOW_STRUCTURE_CITY && !city->razed) {
                        focus_pos=(aow_sim_pos_t){city->x,city->y,city->level};
                        have_focus=true; break;
                    }
                }
                st->selection=focus_pos;
                if (have_focus && focus_pos.level>=0 && focus_pos.level<s->sim.map.level_count)
                    s->sim.map.viewed_layer=(uint8_t)focus_pos.level;
                aow_ui_session_sync_music_cue(s);
                st->hover_path_valid=false;
                aow_free(st->path.steps); st->path=(aow_sim_path_t){0};
                st->map.path_count=0;
                s->hex_renderer.has_minimap_cache=false;
                if (have_focus) pan_center_hex(&s->renderer.camera,focus_pos.x,focus_pos.y,true);
            }
            if (s->sim.game_over) aow_ui_session_set_screen(s,AOW_SCREEN_VICTORY);
            else if (s->sim.battle.active) {
                if (s->vfs && !s->sim.battle.has_map) {
                    const aow_sim_stack_t *battle_stack = strategic_stack(s, s->sim.battle.defender.stack_id);
                    if (!battle_stack) battle_stack = strategic_stack(s, s->sim.battle.attacker.stack_id);
                    int32_t battle_layer = battle_stack ? battle_stack->level : (int32_t)s->sim.map.viewed_layer;
                    const char *paths[3] = {NULL, NULL, NULL};
                    strategic_select_arena_paths(&s->sim, battle_stack, battle_layer, paths);
                    for (size_t attempt = 0; attempt < sizeof paths / sizeof paths[0]; ++attempt) {
                        uint8_t *data = NULL;
                        size_t size = 0;
                        aow_map_t arena = {0};
                        if (!paths[attempt]) continue;
                        if (attempt > 0 && paths[attempt - 1] && !strcmp(paths[attempt], paths[attempt - 1])) continue;
                        bool loaded = aow_vfs_read_file(s->vfs, paths[attempt], SIZE_MAX, &data, &size, NULL) &&
                            aow_map_load_hsm_memory(data, size, &arena) &&
                            arena.level_count && arena.levels[0].hexes;
                        if (loaded) loaded = aow_sim_combat_apply_arena(&s->sim, &arena);
                        aow_free(data);
                        aow_map_free(&arena);
                        if (loaded) break;
                    }
                }
                aow_ui_session_set_screen(s,AOW_SCREEN_TACTICAL);
            }
            else if (s->mp_config.hotseat_handover && old!=s->sim.active_player) {
                s->handover=(aow_hotseat_handover_t){.turn_number=s->sim.turn,
                    .outgoing_player=(uint8_t)old,.incoming_player=(uint8_t)s->sim.active_player,
                    .pending=true,.hide_fog_of_war=true};
                aow_ui_session_set_screen(s,AOW_SCREEN_HOTSEAT_HANDOVER);
            }
            if (!s->sim.game_over && !s->sim.battle.active && s->screen==AOW_SCREEN_STRATEGIC) {
                aow_sim_player_t *dawn=strategic_player(s);
                if (dawn && !dawn->is_ai) {
                    snprintf(s->status,sizeof s->status,"Day %u - %s",s->sim.turn,dawn->name ? dawn->name : "Player");
                    s->status_until_ms=aow_time_ms()+2500;
                }
            }
            stack=strategic_stack(s,st->stack_id);
            lead=strategic_lead(s,stack);
            if (s->screen != AOW_SCREEN_STRATEGIC || old != s->sim.active_player) break;
        }
        if (s->screen != AOW_SCREEN_STRATEGIC) break;
    }
    int mx=u->clicked?u->click_x:u->mouse_x, my=u->clicked?u->click_y:u->mouse_y;
    if (!draw && !block_background && st->show_minimap && (u->clicked || (u->down && u->mouse_valid &&
        u->click_x>=st->minimap_rect.x && u->click_y>=st->minimap_rect.y &&
        u->click_x<st->minimap_rect.x+st->minimap_rect.w && u->click_y<st->minimap_rect.y+st->minimap_rect.h)) && s->sim.map.map_width && s->sim.map.map_height &&
        mx>=st->minimap_rect.x && my>=st->minimap_rect.y && mx<st->minimap_rect.x+st->minimap_rect.w && my<st->minimap_rect.y+st->minimap_rect.h) {
        int32_t col=(int32_t)((double)(mx-st->minimap_rect.x)/st->minimap_rect.w*s->sim.map.map_width);
        int32_t row=(int32_t)((double)(my-st->minimap_rect.y)/st->minimap_rect.h*s->sim.map.map_height);
        if (col<0) col=0;
        if ((uint32_t)col>=s->sim.map.map_width) col=(int32_t)s->sim.map.map_width-1;
        if (row<0) row=0;
        if ((uint32_t)row>=s->sim.map.map_height) row=(int32_t)s->sim.map.map_height-1;
        pan_center_hex(&s->renderer.camera,col,row,true);
    } else if (!draw && !block_background && u->clicked && u->click_x>=map_inner.x && u->click_x<map_inner.x+map_inner.w &&
               u->click_y>=map_inner.y && u->click_y<map_inner.y+map_inner.h) {
        int32_t col,row;
        aow_camera_screen_to_hex(&s->renderer.camera,u->click_x,u->click_y,&col,&row);
        aow_sim_pos_t pos={col,row,s->sim.map.viewed_layer};
        st->hover=pos;
        for (size_t i=0;i<s->sim.city_count;i++) {
            const aow_sim_city_t *c=&s->sim.cities[i];
            if (c->x==col && c->y==row && c->level==pos.level && !c->razed &&
                c->kind==AOW_STRUCTURE_CITY && c->owner==s->sim.active_player) {
                s->city.index=i;
                aow_ui_session_set_screen(s,AOW_SCREEN_CITY);
                return;
            }
        }
        aow_sim_stack_t *chosen=NULL;
        for(size_t i=0;i<s->sim.stack_count;i++) if(s->sim.stacks[i].x==col && s->sim.stacks[i].y==row && s->sim.stacks[i].level==pos.level) { chosen=&s->sim.stacks[i]; break; }
        aow_sim_stack_t *selected=strategic_stack(s,st->stack_id);
        bool selected_owned=selected && selected->unit_count>0 && selected->owner==s->sim.active_player;
        if (selected_owned && chosen && chosen->id==st->stack_id) {
            if (!st->hover_path_valid || st->hover_path_stack_id!=chosen->id ||
                st->hover_path_tick!=s->sim.sim_tick || st->hover_path_goal.x!=pos.x ||
                st->hover_path_goal.y!=pos.y || st->hover_path_goal.level!=pos.level) {
                aow_sim_path_t path={0};
                if (aow_sim_find_path(&s->sim,chosen,pos,&path)) { aow_free(st->path.steps); st->path=path; }
                st->hover_path_goal=pos;
                st->hover_path_stack_id=chosen->id;
                st->hover_path_tick=s->sim.sim_tick;
                st->hover_path_valid=true;
            }
        } else if (selected_owned && (chosen || col>=0)) {
            aow_sim_stack_t *moving=selected;
            bool gate=false;
            for(size_t i=0;i<s->sim.city_count;i++) if(s->sim.cities[i].x==col && s->sim.cities[i].y==row && s->sim.cities[i].level==pos.level && (s->sim.cities[i].kind==AOW_STRUCTURE_CAVE || s->sim.cities[i].kind==AOW_STRUCTURE_TELEPORT)) gate=true;
            strategic_command(s,gate?AOW_CMD_ENTER_CAVE:AOW_CMD_MOVE_STACK,moving->id,pos);
        } else if (chosen && chosen->owner==s->sim.active_player) { st->stack_id=chosen->id; st->selection=pos; }
    }
    if (!block_background && st->map.has_hover && stack && stack->owner==s->sim.active_player &&
        st->hover_path_valid && st->hover_path_stack_id==stack->id && st->path.count>0 && !u->tooltip[0]) {
        bool rendered=st->render_path && st->map.path_count==st->path.count;
        uint64_t max_mp=lead && lead->max_mp>0 ? (uint64_t)lead->max_mp : 4;
        uint64_t estimate=st->path.total_cost/max_mp+(st->path.total_cost%max_mp!=0);
        unsigned turns=rendered ? (unsigned)st->render_path[st->path.count-1].turn_index+1 :
            estimate>UINT_MAX ? UINT_MAX : estimate ? (unsigned)estimate : 1;
        bool attack=rendered && st->render_path[st->path.count-1].is_attack;
        if (attack)
            snprintf(u->tooltip,sizeof u->tooltip,"Attack! (%u turn%s, %" PRIu64 " MP)",
                     turns,turns==1?"":"s",st->path.total_cost);
        else
            snprintf(u->tooltip,sizeof u->tooltip,"Move: %u turn%s (%" PRIu64 " MP)",
                     turns,turns==1?"":"s",st->path.total_cost);
    }
    if (draw && s->input.radial.open) {
        aow_radial_item_t items[AOW_RADIAL_MAX_SLICES];
        size_t count=s->input.radial.count < AOW_RADIAL_MAX_SLICES ? s->input.radial.count : AOW_RADIAL_MAX_SLICES;
        for (size_t i=0;i<count;i++) items[i]=(aow_radial_item_t){s->input.radial.slices[i].label,(uint32_t)s->input.radial.slices[i].action,true};
        aow_radial_overlay_t menu={.items=items,.item_count=count,
            .center_x=(int32_t)s->input.radial.center_x,.center_y=(int32_t)s->input.radial.center_y,
            .radius=aow_ui_scaled(u,72),.selected_index=s->input.radial.highlighted,.visible=true};
        aow_renderer_draw_radial_menu(&s->renderer,&menu);
    }
    if (draw && s->input.cheat_sheet_visible) {
        aow_cheat_binding_t bindings[16]; size_t count=0;
        const aow_cheat_sheet_entry_t *entries=aow_input_cheat_sheet_for_mode(s->input.mode,&count);
        if (count>16) count=16;
        for (size_t i=0;i<count;i++) bindings[i]=(aow_cheat_binding_t){entries[i].glyph,entries[i].label};
        aow_cheat_sheet_t sheet={.title="Controls",.bindings=bindings,.binding_count=count,.visible=true};
        aow_renderer_draw_cheat_sheet(&s->renderer,&sheet);
    }
    u->modal_open=saved_modal;
    if (st->inspect_open) {
        if (draw) {
            float fade = st->modal_fade < 0.0f ? 0.0f : st->modal_fade > 1.0f ? 1.0f : st->modal_fade;
            aow_ui_draw_panel(u,(aow_rect_t){0,0,(int)w,(int)h},
                              (aow_color_t){0,0,0,(uint8_t)(90.0f*fade)});
        }
        aow_sim_pos_t pos=st->inspect_pos;
        const aow_map_level_t *level=&s->sim.map.levels[pos.level];
        const aow_map_hex_t *hex=&level->hexes[(size_t)pos.y*level->width+(size_t)pos.x];
        int fog=AOW_FOG_SHROUD;
        size_t fi=(size_t)pos.y*level->width+(size_t)pos.x;
        for (int i=0;i<pos.level;i++) fi+=(size_t)s->sim.map.levels[i].width*s->sim.map.levels[i].height;
        if (!st->map.show_fog) fog=AOW_FOG_VISIBLE;
        else if (p && p->shroud.bits && fi<p->shroud.bit_count) {
            if (!(p->shroud.bits[fi>>3] & (uint8_t)(1u<<(fi&7))))
                fog=p->fog && fi<s->sim.hex_count && p->fog[fi] ? AOW_FOG_VISIBLE : AOW_FOG_EXPLORED;
        } else if (pos.level<AOW_LAYER_COUNT && st->map.layers[pos.level] &&
                   (uint32_t)pos.x<st->map.width && (uint32_t)pos.y<st->map.height)
            fog=st->map.layers[pos.level][(size_t)pos.y*st->map.width+(size_t)pos.x].fog;
        int pw=(int)w-16<260?(int)w-16:260, ph=(int)h-16<210?(int)h-16:210;
        int x=st->inspect_x, y=st->inspect_y;
        if (x>(int)w-8-pw) x=(int)w-8-pw;
        if (y>(int)h-8-ph) y=(int)h-8-ph;
        if (x<8) x=8;
        if (y<8) y=8;
        aow_rect_t box={x,y,pw,ph};
        aow_ui_draw_panel(u,box,(aow_color_t){35,33,29,255});
        aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],box,false);
        aow_color_t ink={246,235,201,255};
        if (aow_ui_button(u,(aow_rect_t){x+pw-65,y+5,55,20},"Tome")) {
            st->inspect_open=false; st->pause_menu_open=false; st->tome_open=true;
        }
        char line[192];
        snprintf(line,sizeof line,"%s (%d, %d)",fog==AOW_FOG_SHROUD?"Unexplored":"Hex",pos.x,pos.y);
        aow_ui_draw_label(u,(aow_rect_t){x+12,y+12,pw-24,20},line,ink);
        size_t city_idx=s->sim.city_count;
        int hero_idx=-1;
        if (fog!=AOW_FOG_SHROUD) {
            const aow_terrain_def_t *terrain=terrain_by_id(s->sim.rules,hex->terrain_id);
            if (terrain && terrain->label && terrain->label[0]) snprintf(line,sizeof line,"%s",terrain->label);
            else snprintf(line,sizeof line,"Terrain #%d",hex->terrain_id);
            aow_ui_draw_label(u,(aow_rect_t){x+12,y+34,pw-24,20},line,ink);
            if (terrain && terrain->movement_cost>=0)
                snprintf(line,sizeof line,"Move %d  Elevation %d",terrain->movement_cost,hex->elevation);
            else snprintf(line,sizeof line,"Move ?  Elevation %d",hex->elevation);
            aow_ui_draw_label(u,(aow_rect_t){x+12,y+54,pw-24,20},line,ink);
            for (size_t i=0;i<s->sim.city_count;i++) {
                const aow_sim_city_t *c=&s->sim.cities[i];
                bool live=fog==AOW_FOG_VISIBLE || c->owner==s->sim.active_player;
                if ((!live || !c->razed) && c->x==pos.x && c->y==pos.y && c->level==pos.level) {
                    if (live) {
                        city_idx=i;
                        const char *owner="Unknown";
                        for (size_t j=0;j<s->sim.player_count;j++) if (s->sim.players[j].id==c->owner && s->sim.players[j].name) owner=s->sim.players[j].name;
                        snprintf(line,sizeof line,"%s - %s",c->name?c->name:"Structure",owner);
                    } else snprintf(line,sizeof line,"%s",c->name?c->name:"Structure");
                    aow_ui_draw_label(u,(aow_rect_t){x+12,y+76,pw-24,20},line,ink);
                    if (live) {
                        uint32_t ench=c->named_enchantments | (uint32_t)c->enchantments;
                        char ebuf[128]="";
                        if (ench & AOW_CITY_WALL_OF_FIRE) strncat(ebuf,"FireWall ",sizeof ebuf-strlen(ebuf)-1);
                        if (ench & AOW_CITY_WALL_OF_THORNS) strncat(ebuf,"Thorns ",sizeof ebuf-strlen(ebuf)-1);
                        if (ench & AOW_CITY_ANTI_MAGIC_SHELL) strncat(ebuf,"AntiMagic ",sizeof ebuf-strlen(ebuf)-1);
                        if (ench & AOW_CITY_WARMONGER) strncat(ebuf,"Warmonger ",sizeof ebuf-strlen(ebuf)-1);
                        if (ench & AOW_CITY_GOLD_RUSH) strncat(ebuf,"GoldRush ",sizeof ebuf-strlen(ebuf)-1);
                        if (ench & AOW_CITY_FOUNTAIN_OF_LIFE) strncat(ebuf,"Fountain ",sizeof ebuf-strlen(ebuf)-1);
                        if (ench & AOW_CITY_CITY_SPY) strncat(ebuf,"Spy ",sizeof ebuf-strlen(ebuf)-1);
                        if (ench & AOW_CITY_ENCHANTED_ROADS) strncat(ebuf,"Roads ",sizeof ebuf-strlen(ebuf)-1);
                        if (ebuf[0]) snprintf(line,sizeof line,"Size %d  [%s]",c->city_size,ebuf);
                        else snprintf(line,sizeof line,"Kind %d  Size %d",(int)c->kind,c->city_size);
                        aow_ui_draw_label(u,(aow_rect_t){x+12,y+96,pw-24,20},line,ink);
                    }
                    break;
                }
            }
            for (size_t i=0;i<s->sim.stack_count;i++) {
                const aow_sim_stack_t *v=&s->sim.stacks[i];
                if (v->x!=pos.x || v->y!=pos.y || v->level!=pos.level ||
                    (fog!=AOW_FOG_VISIBLE && v->owner!=s->sim.active_player)) continue;
                if (v->owner!=s->sim.active_player) {
                    bool all_hidden=true;
                    for (size_t j=0;j<v->unit_count && j<AOW_SIM_STACK_MAX;j++) {
                        uint32_t n=v->unit_indices[j];
                        if (n<s->sim.unit_count && s->sim.units[n].hp>0 &&
                            !aow_sim_unit_is_concealed(&s->sim,&s->sim.units[n],s->sim.active_player)) {
                            all_hidden=false; break;
                        }
                    }
                    if (all_hidden) continue;
                }
                const char *owner="Unknown";
                for (size_t j=0;j<s->sim.player_count;j++) if (s->sim.players[j].id==v->owner && s->sim.players[j].name) owner=s->sim.players[j].name;
                aow_sim_unit_t *first=strategic_lead(s,v);
                snprintf(line,sizeof line,"%s: %u units",owner,v->unit_count);
                aow_ui_draw_label(u,(aow_rect_t){x+12,y+118,pw-24,20},line,ink);
                if (first) {
                    int32_t stk_upk = 0;
                    for (size_t j=0;j<v->unit_count && j<AOW_SIM_STACK_MAX;j++) {
                        uint32_t un_ix=v->unit_indices[j];
                        if (un_ix<s->sim.unit_count) stk_upk+=aow_sim_unit_gold_upkeep(&s->sim,&s->sim.units[un_ix]);
                    }
                    snprintf(line,sizeof line,"Lead HP %d/%d MP %d/%d  Upk %dg",first->hp,first->max_hp,first->mp,first->max_mp,stk_upk);
                    aow_ui_draw_label(u,(aow_rect_t){x+12,y+138,pw-24,20},line,ink);
                }
                char slist[192]="";
                size_t shown=0;
                for (size_t j=0;j<v->unit_count && j<AOW_SIM_STACK_MAX && shown<4;j++) {
                    uint32_t n=v->unit_indices[j];
                    if (n>=s->sim.unit_count || s->sim.units[n].hp<=0) continue;
                    const aow_sim_unit_t *su=&s->sim.units[n];
                    const char *unm="Unit";
                    if (su->def_index>=0 && (size_t)su->def_index<s->rules.unit_count && s->rules.units[su->def_index].name)
                        unm=s->rules.units[su->def_index].name;
                    char part[40];
                    snprintf(part,sizeof part,"%s%.8s(%d) ",shown?", ":"",unm,su->hp);
                    strncat(slist,part,sizeof slist-strlen(slist)-1);
                    shown++;
                }
                if (slist[0])
                    aow_ui_draw_label(u,(aow_rect_t){x+12,y+158,pw-24,18},slist,(aow_color_t){215,212,188,255});
                for (size_t j=0;j<v->unit_count && j<AOW_SIM_STACK_MAX;j++) {
                    uint32_t n=v->unit_indices[j];
                    if (n<s->sim.unit_count && s->sim.units[n].owner==s->sim.active_player &&
                        s->sim.units[n].hero_index>=0 && (size_t)s->sim.units[n].hero_index<s->sim.hero_count) {
                        hero_idx=s->sim.units[n].hero_index; break;
                    }
                }
                break;
            }
        }
        u->item_count=0;
        if (!was_inspecting && !draw) { u->focus=0; u->previous_items=0; }
        int button_w=(pw-28)/2;
        if (city_idx<s->sim.city_count && s->sim.cities[city_idx].kind==AOW_STRUCTURE_CITY &&
            s->sim.cities[city_idx].owner==s->sim.active_player &&
            aow_ui_button(u,(aow_rect_t){x+10,y+ph-50,button_w,20},"Open City")) {
            s->city.index=city_idx; st->inspect_open=false; aow_ui_session_set_screen(s,AOW_SCREEN_CITY);
        }
        if (hero_idx>=0 && aow_ui_button(u,(aow_rect_t){x+18+button_w,y+ph-50,button_w,20},"Inspect Hero")) {
            s->hero.index=(size_t)hero_idx; st->inspect_open=false; aow_ui_session_set_screen(s,AOW_SCREEN_HERO);
        }
        if (aow_ui_button(u,(aow_rect_t){x+(pw-button_w)/2,y+ph-27,button_w,20},"Close")) {
            if (!draw) aow_ui_session_play_ui_sfx(s,"Sfx/Int/Btn2.WAV");
            st->inspect_open=false;
        }
    }
    if (st->tome_open && (draw || was_tome)) strategic_tome(s,(int)w,(int)h);
    if (st->story_modal_open && (draw || was_story)) {
        int bw=(int)w<460?(int)w-16:440, bh=(int)h<300?(int)h-16:280;
        if (bw<120) bw=(int)w>16?(int)w-16:(int)w;
        if (bh<120) bh=(int)h>16?(int)h-16:(int)h;
        int bx=((int)w-bw)/2, by=((int)h-bh)/2;
        aow_rect_t box={bx,by,bw,bh};
        float fade=st->modal_fade<0.0f?0.0f:st->modal_fade>1.0f?1.0f:st->modal_fade;
        if (draw) {
            aow_ui_draw_panel(u,(aow_rect_t){0,0,(int)w,(int)h},
                              (aow_color_t){0,0,0,(uint8_t)(145.0f*fade)});
            aow_ui_draw_panel(u,box,(aow_color_t){48,44,36,255});
            aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],box,false);
            aow_ui_draw_panel(u,(aow_rect_t){bx+8,by+8,bw-16,28},(aow_color_t){154,126,64,255});
            aow_ui_asset_t *ev_icons=&s->assets[AOW_UI_ASSET_EVENTICN];
            int tx=bx+14;
            if (ev_icons->loaded && ev_icons->library.slot_count) {
                uint32_t slot=st->story_modal.event_type==AOW_EVENT_SIGN?18u:
                    st->story_modal.event_type==AOW_EVENT_TUTORIAL?12u:0u;
                (void)aow_ui_draw_asset_slot(u,ev_icons,slot%ev_icons->library.slot_count,
                                             (aow_rect_t){bx+12,by+12,28,20});
                tx=bx+44;
            }
            const char *heading=st->story_modal.title[0]?st->story_modal.title:"Event";
            strategic_font_label(s,AOW_UI_ASSET_FONT_BOLD,
                                 (aow_rect_t){tx,by+10,bx+bw-12-tx,24},
                                 heading,(aow_color_t){38,28,16,255});
            aow_rect_t text_box={bx+14,by+44,bw-28,bh-92};
            aow_ui_draw_panel(u,text_box,(aow_color_t){30,27,22,235});
            aow_color_t body_ink={240,228,196,255};
            int line_h=aow_ui_scaled(u,18);
            if (line_h<12) line_h=12;
            int max_lines=text_box.h/line_h;
            const char *cur=st->story_modal.body;
            int row=0;
            while (cur && *cur && row<max_lines) {
                while (*cur==' ' || *cur=='\r' || *cur=='\n') ++cur;
                if (!*cur) break;
                char line_buf[256];
                size_t len=0, last_space=0;
                while (cur[len] && cur[len]!='\r' && cur[len]!='\n' && len+1<sizeof line_buf) {
                    line_buf[len]=cur[len];
                    line_buf[len+1]='\0';
                    if (aow_ui_measure_text(u,NULL,line_buf)>text_box.w-12) break;
                    if (cur[len]==' ') last_space=len;
                    ++len;
                }
                if (cur[len] && cur[len]!=' ' && cur[len]!='\r' && cur[len]!='\n' && last_space)
                    len=last_space;
                if (!len && *cur) len=1;
                memcpy(line_buf,cur,len);
                line_buf[len]='\0';
                aow_ui_draw_label(u,(aow_rect_t){text_box.x+6,text_box.y+row*line_h+2,text_box.w-12,line_h},
                                  line_buf,body_ink);
                cur+=len;
                ++row;
            }
        }
        u->item_count=0;
        if (!was_story && !draw) { u->focus=0; u->previous_items=0; }
        int ok_w=bw<120?bw-20:96;
        if (aow_ui_button(u,(aow_rect_t){bx+(bw-ok_w)/2,by+bh-38,ok_w,28},"OK")) {
            if (!draw) aow_ui_session_play_ui_sfx(s,"Sfx/Int/Btn2.WAV");
            st->story_modal_open=false;
        }
    }
    if (st->save_modal_open && (draw || was_save_modal)) {
        if (!draw && !st->save_files_scanned) {
            aow_dir_list_free(&st->save_files);
            char *udir = aow_user_data_dir(s->config.user_dir);
            char *sdir = aow_vfs_mod_save_dir(s->vfs, udir);
            aow_free(udir);
            if (sdir) (void)aow_dir_list(sdir, &st->save_files);
            aow_free(sdir);
            st->save_files_scanned = true;
            if (!st->save_name[0]) snprintf(st->save_name, sizeof st->save_name, "slot1");
        }
        int bw=(int)w<476?(int)w-16:460, bh=(int)h<356?(int)h-16:340;
        if (bw<180) bw=(int)w>16?(int)w-16:(int)w;
        if (bh<180) bh=(int)h>16?(int)h-16:(int)h;
        int bx=((int)w-bw)/2, by=((int)h-bh)/2;
        aow_rect_t box={bx,by,bw,bh};
        float fade=st->modal_fade<0.0f?0.0f:st->modal_fade>1.0f?1.0f:st->modal_fade;
        if (draw) {
            aow_ui_draw_panel(u,(aow_rect_t){0,0,(int)w,(int)h},(aow_color_t){0,0,0,(uint8_t)(145.0f*fade)});
            aow_ui_draw_panel(u,box,(aow_color_t){48,44,36,255});
            aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],box,false);
            aow_ui_draw_panel(u,(aow_rect_t){bx+8,by+8,bw-16,26},(aow_color_t){154,126,64,255});
            strategic_font_label(s,AOW_UI_ASSET_FONT_BOLD,(aow_rect_t){bx+14,by+9,bw-28,24},"Save / Load",(aow_color_t){38,28,16,255});
        }
        u->item_count=0;
        if (!was_save_modal && !draw) { u->focus=0; u->previous_items=0; }
        const char *entries[128];
        int entry_count=0;
        for (size_t i=0;i<st->save_files.count && entry_count<128;++i) {
            const aow_dir_entry_t *e=&st->save_files.items[i];
            if (e->is_dir || !e->name) continue;
            const char *ext=strrchr(e->name,'.');
            if (!ext || (!str_equal_ci(ext,".sav") && !str_equal_ci(ext,".asg"))) continue;
            entries[entry_count++]=e->name;
        }
        if (st->save_selected>=entry_count) st->save_selected=entry_count>0?entry_count-1:0;
        aow_ui_list_begin(u,(aow_rect_t){bx+14,by+42,bw-28,bh-136},entry_count,&st->save_scroll);
        for (int i=0;i<entry_count;++i) {
            if (aow_ui_list_item(u,i,entries[i],st->save_selected==i)) {
                st->save_selected=i;
                snprintf(st->save_name,sizeof st->save_name,"%s",entries[i]);
            }
        }
        (void)aow_ui_text_field(u,(aow_rect_t){bx+14,by+bh-86,bw-28,28},"Slot",st->save_name,sizeof st->save_name,false);
        int bwid=(bw-28-12)/4;
        if (aow_ui_button(u,(aow_rect_t){bx+14,by+bh-46,bwid,30},"Save")) {
            bool ok=aow_ui_session_save_slot(s,st->save_name);
            if (!draw) aow_ui_session_play_ui_sfx(s,ok?"Sfx/Int/Btn1.WAV":"Sfx/Int/Btn2.WAV");
            st->save_files_scanned=false;
            snprintf(s->status,sizeof s->status,"%s",ok?"Game saved":"Cannot save game");
            s->status_until_ms=aow_time_ms()+4000;
        }
        if (aow_ui_button(u,(aow_rect_t){bx+14+(bwid+4),by+bh-46,bwid,30},"Load")) {
            if (entry_count>0 && aow_ui_session_load_file(s,entries[st->save_selected])) {
                st->save_modal_open=false; st->stack_id=0; return;
            }
            snprintf(s->status,sizeof s->status,"Cannot load saved game");
            s->status_until_ms=aow_time_ms()+4000;
        }
        if (aow_ui_button(u,(aow_rect_t){bx+14+(bwid+4)*2,by+bh-46,bwid,30},"Delete")) {
            if (entry_count>0 && aow_ui_session_delete_save(s,entries[st->save_selected])) {
                st->save_files_scanned=false;
                snprintf(s->status,sizeof s->status,"Save deleted");
                s->status_until_ms=aow_time_ms()+3000;
            }
        }
        if (aow_ui_button(u,(aow_rect_t){bx+14+(bwid+4)*3,by+bh-46,bwid,30},"Close")) {
            if (!draw) aow_ui_session_play_ui_sfx(s,"Sfx/Int/Btn2.WAV");
            st->save_modal_open=false;
        }
    }
    if (st->objectives_open && (draw || was_objectives)) {
        int bw=(int)w<560?(int)w-16:540, bh=(int)h<380?(int)h-16:360;
        if (bw<220) bw=(int)w>16?(int)w-16:(int)w;
        if (bh<180) bh=(int)h>16?(int)h-16:(int)h;
        int bx=((int)w-bw)/2, by=((int)h-bh)/2;
        aow_rect_t box={bx,by,bw,bh};
        if (draw) {
            aow_ui_draw_panel(u,(aow_rect_t){0,0,(int)w,(int)h},(aow_color_t){0,0,0,150});
            aow_ui_draw_panel(u,box,(aow_color_t){42,40,32,255});
            aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],box,false);
            aow_ui_draw_panel(u,(aow_rect_t){bx+8,by+8,bw-16,28},(aow_color_t){154,126,64,255});
            strategic_font_label(s,AOW_UI_ASSET_FONT_BOLD,(aow_rect_t){bx+16,by+10,bw-32,24},
                                 "Objectives & Standings",(aow_color_t){38,28,16,255});
            char vbuf[160];
            const char *vdesc="Defeat all rivals";
            if (s->sim.map.victory_condition==AOW_VICTORY_GOLD) {
                snprintf(vbuf,sizeof vbuf,"Reach %d Gold  (Day %" PRIu32 ")",s->sim.map.victory_gold,s->sim.turn);
                vdesc=vbuf;
            } else if (s->sim.map.victory_condition==AOW_VICTORY_MANA) {
                snprintf(vbuf,sizeof vbuf,"Reach %d Mana  (Day %" PRIu32 ")",s->sim.map.victory_mana,s->sim.turn);
                vdesc=vbuf;
            } else if (s->sim.map.victory_condition==AOW_VICTORY_CAPTURE_LOCATIONS) {
                if (s->sim.map.victory_value>0)
                    snprintf(vbuf,sizeof vbuf,"Capture %d Cities  (Day %" PRIu32 ")",s->sim.map.victory_value,s->sim.turn);
                else
                    snprintf(vbuf,sizeof vbuf,"Control All Cities  (Day %" PRIu32 ")",s->sim.turn);
                vdesc=vbuf;
            } else {
                snprintf(vbuf,sizeof vbuf,"Defeat all rivals  (Day %" PRIu32 ")",s->sim.turn);
                vdesc=vbuf;
            }
            aow_ui_draw_label(u,(aow_rect_t){bx+14,by+42,bw-28,22},vdesc,(aow_color_t){246,235,201,255});
            aow_ui_draw_panel(u,(aow_rect_t){bx+14,by+68,bw-28,22},(aow_color_t){28,26,20,240});
            aow_ui_draw_label(u,(aow_rect_t){bx+18,by+68,bw-36,22},
                              "Player                Cities  Units   Gold   Mana  Score",
                              (aow_color_t){220,198,128,255});
            int row=0;
            for (size_t i=0;i<s->sim.player_count && row<9;i++) {
                const aow_sim_player_t *sp=&s->sim.players[i];
                if (sp->is_independent) continue;
                int cities=0, units=0;
                for (size_t j=0;j<s->sim.city_count;j++)
                    if (s->sim.cities[j].owner==sp->id && s->sim.cities[j].kind==AOW_STRUCTURE_CITY && !s->sim.cities[j].razed) cities++;
                for (size_t j=0;j<s->sim.unit_count;j++)
                    if (s->sim.units[j].owner==sp->id && s->sim.units[j].hp>0) units++;
                int score=cities*100+units*10+sp->gold/10+sp->mana/10;
                char rowtxt[128];
                snprintf(rowtxt,sizeof rowtxt,"%-18.18s %5d %6d %6d %6d %6d%s",
                         sp->name && *sp->name?sp->name:"Player",
                         cities,units,sp->gold,sp->mana,score,sp->alive?"":" (Out)");
                aow_color_t rc=sp->id==s->sim.active_player?(aow_color_t){255,228,130,255}:
                    sp->alive?(aow_color_t){230,224,200,255}:(aow_color_t){140,130,115,255};
                aow_ui_draw_label(u,(aow_rect_t){bx+18,by+94+row*22,bw-36,20},rowtxt,rc);
                row++;
            }
        }
        u->item_count=0;
        if (!was_objectives && !draw) { u->focus=0; u->previous_items=0; }
        if (aow_ui_button(u,(aow_rect_t){bx+(bw-100)/2,by+bh-38,100,28},"Close")) {
            if (!draw) aow_ui_session_play_ui_sfx(s,"Sfx/Int/Btn2.WAV");
            st->objectives_open=false;
        }
    }
    if (hero_offer_shown) {
        int bw=360, bh=168;
        if (bw>(int)w-16) bw=(int)w-16;
        int bx=((int)w-bw)/2, by=((int)h-bh)/2;
        aow_rect_t box={bx,by,bw,bh};
        if (draw) {
            aow_ui_draw_panel(u,(aow_rect_t){0,0,(int)w,(int)h},(aow_color_t){0,0,0,130});
            aow_ui_draw_panel(u,box,(aow_color_t){46,42,34,255});
            aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],box,false);
            aow_ui_draw_panel(u,(aow_rect_t){bx+8,by+8,bw-16,28},(aow_color_t){154,126,64,255});
            strategic_font_label(s,AOW_UI_ASSET_FONT_BOLD,(aow_rect_t){bx+14,by+10,bw-28,24},
                                 "Wandering Hero",(aow_color_t){38,28,16,255});
            char hmsg[128];
            snprintf(hmsg,sizeof hmsg,"%s offers to join your cause for %d gold.",
                     s->sim.hero_offer.name[0]?s->sim.hero_offer.name:"A hero",
                     s->sim.hero_offer.cost_gold);
            aow_ui_draw_label(u,(aow_rect_t){bx+18,by+52,bw-36,44},hmsg,(aow_color_t){246,235,201,255});
        }
        u->item_count=0;
        char hire_lbl[48];
        snprintf(hire_lbl,sizeof hire_lbl,"Hire (%dg)",s->sim.hero_offer.cost_gold);
        if (aow_ui_button(u,(aow_rect_t){bx+28,by+bh-44,132,28},hire_lbl)) {
            aow_sim_cmd_t hcmd={.kind=AOW_CMD_RESPOND_HERO_OFFER,.player=s->sim.active_player,
                .argument=1,.tick=s->sim.sim_tick};
            if (!aow_sim_exec_cmd(&s->sim,&hcmd)) {
                snprintf(s->status,sizeof s->status,"Not enough gold to hire hero");
                s->status_until_ms=aow_time_ms()+3000;
            }
        }
        if (aow_ui_button(u,(aow_rect_t){bx+bw-160,by+bh-44,132,28},"Decline")) {
            aow_sim_cmd_t hcmd={.kind=AOW_CMD_RESPOND_HERO_OFFER,.player=s->sim.active_player,
                .argument=0,.tick=s->sim.sim_tick};
            (void)aow_sim_exec_cmd(&s->sim,&hcmd);
        }
    }
    if (st->pause_menu_open) {
        int bw=220, bh=336;
        if (bw>(int)w-16) bw=(int)w-16;
        if (bh>(int)h-16) bh=(int)h-16;
        aow_rect_t box={((int)w-bw)/2,((int)h-bh)/2,bw,bh};
        aow_ui_asset_t *menus=&s->assets[AOW_UI_ASSET_MENUS];
        float fade = st->modal_fade < 0.0f ? 0.0f : st->modal_fade > 1.0f ? 1.0f : st->modal_fade;
        aow_ui_draw_panel(u,(aow_rect_t){0,0,(int)w,(int)h},(aow_color_t){0,0,0,(uint8_t)(160.0f*fade)});
        aow_ui_draw_panel(u,box,(aow_color_t){55,53,45,255});
        if (menus->loaded && menus->library.slot_count>=8) {
            aow_rect_t slices[8]={{box.x,box.y,10,16},{box.x+10,box.y,bw-20,16},
                {box.x+bw-10,box.y,10,16},{box.x,box.y+16,10,bh-32},
                {box.x+bw-10,box.y+16,10,bh-32},{box.x,box.y+bh-16,10,16},
                {box.x+10,box.y+bh-16,bw-20,16},{box.x+bw-10,box.y+bh-16,10,16}};
            for (uint32_t i=0;i<8;i++) (void)aow_ui_draw_asset_slot(u,menus,i,slices[i]);
        } else aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],box,false);
        (void)aow_ui_draw_asset_slot(u,&s->assets[AOW_UI_ASSET_EVENTICN],18,(aow_rect_t){box.x+18,box.y+16,32,32});
        aow_ui_draw_label(u,(aow_rect_t){box.x+52,box.y+16,bw-70,32},"Menu",(aow_color_t){246,235,201,255});
        u->item_count=0;
        if (!was_paused && !draw) { u->focus=0; u->previous_items=0; }
        int step=(bh-75)/8;
        static const char *const labels[]={"Resume","Quick Save","Quick Load","Save / Load","Objectives","Settings","Main Menu","Quit"};
        for (int i=0;i<8;i++) if (aow_ui_button(u,(aow_rect_t){box.x+25,box.y+52+i*step,bw-50,step-3},labels[i])) {
            if (i==0) { if (!draw) aow_ui_session_play_ui_sfx(s,"Sfx/Int/Btn2.WAV"); st->pause_menu_open=false; }
            else if (i==1) {
                bool ok=aow_ui_session_quicksave(s);
                if (ok) aow_ui_session_play_ui_sfx(s,"Sfx/Int/Btn1.WAV");
                snprintf(s->status,sizeof s->status,"%s",ok?"Game saved":"Cannot save game");
                s->status_until_ms=aow_time_ms()+4000;
            } else if (i==2) {
                if (aow_ui_session_quickload(s)) { st->pause_menu_open=false; st->stack_id=0; return; }
                snprintf(s->status,sizeof s->status,"Cannot load saved game");
                s->status_until_ms=aow_time_ms()+4000;
            } else if (i==3) {
                if (!draw) aow_ui_session_play_ui_sfx(s,"Sfx/Int/Btn1.WAV");
                st->pause_menu_open=false; st->save_modal_open=true; st->save_files_scanned=false;
                if (!st->save_name[0]) snprintf(st->save_name,sizeof st->save_name,"slot1");
                return;
            } else if (i==4) {
                if (!draw) aow_ui_session_play_ui_sfx(s,"Sfx/Int/Btn1.WAV");
                st->pause_menu_open=false; st->objectives_open=true; return;
            } else if (i==5) {
                if (!draw) aow_ui_session_play_ui_sfx(s,"Sfx/Int/Btn1.WAV");
                s->settings_return_screen=AOW_SCREEN_STRATEGIC; st->pause_menu_open=false;
                aow_ui_session_set_screen(s,AOW_SCREEN_SETTINGS); return;
            } else if (i==6) {
                if (!draw) aow_ui_session_play_ui_sfx(s,"Sfx/Int/Btn1.WAV");
                st->pause_menu_open=false; aow_ui_session_set_screen(s,AOW_SCREEN_TITLE); return;
            } else { s->running=false; return; }
        }
        if (s->status_until_ms>aow_time_ms())
            aow_ui_draw_label(u,(aow_rect_t){box.x+12,box.y+bh-24,bw-24,18},s->status,(aow_color_t){255,220,140,255});
    }
    if (draw && !st->pause_menu_open && s->status[0]!='\0') {
        uint64_t toast_now=aow_time_ms();
        if (s->status_until_ms>toast_now) {
            uint64_t remaining=s->status_until_ms-toast_now;
            int alpha_mul=remaining<600 ? (int)(remaining*255/600) : 255;
            if (alpha_mul>0) {
                int max_width=map_inner.w>16 ? map_inner.w-16 : 0;
                int min_width=max_width<120 ? max_width : 120;
                int text_width=aow_ui_measure_text(u,NULL,s->status);
                int pill_width=text_width>max_width-28 ? max_width : text_width+28;
                if (pill_width<min_width) pill_width=min_width;
                int pill_height=map_inner.h<40 ? (map_inner.h>12 ? map_inner.h-12 : 0) : 28;
                aow_rect_t pill={map_inner.x+(map_inner.w-pill_width)/2,map_inner.y+12,pill_width,pill_height};
                if (pill.w>0 && pill.h>0) {
                    aow_soft_fill_rect(&s->renderer.framebuffer,pill,(aow_color_t){24,22,18,(uint8_t)(215*alpha_mul/255)});
                    aow_soft_stroke_rect(&s->renderer.framebuffer,pill,(aow_color_t){168,144,88,(uint8_t)(235*alpha_mul/255)});
                    char toast_text[sizeof s->status];
                    snprintf(toast_text,sizeof toast_text,"%s",s->status);
                    size_t toast_len=strlen(toast_text);
                    while (toast_len && aow_ui_measure_text(u,NULL,toast_text)>pill.w-10) {
                        do { --toast_len; } while (toast_len && ((unsigned char)toast_text[toast_len]&0xc0)==0x80);
                        toast_text[toast_len]='\0';
                    }
                    int toast_width=aow_ui_measure_text(u,NULL,toast_text);
                    uint32_t toast_height=u->font ? aow_ilb_font_line_height(u->font) : 0;
                    if (!toast_height) toast_height=10;
                    int toast_x=pill.x+(pill.w-toast_width)/2;
                    int toast_y=pill.y+(pill.h-aow_ui_scaled(u,(int32_t)toast_height))/2;
                    aow_ui_draw_text_shadowed(u,NULL,toast_x,toast_y,toast_text,(aow_color_t){255,228,152,(uint8_t)alpha_mul});
                }
            }
        }
    }
    if (!draw) {
        if (st->pause_menu_open || st->inspect_open || st->tome_open || st->story_modal_open || st->save_modal_open) {
            st->modal_fade += 0.20f;
            if (st->modal_fade > 1.0f) st->modal_fade = 1.0f;
        } else st->modal_fade = 0.0f;
    }
    if (draw && u->mouse_valid) {
        aow_ui_cursor_t cursor = AOW_CURSOR_DEFAULT;
        if (st->map.has_hover && (unsigned)st->map.active_layer < AOW_LAYER_COUNT &&
            (unsigned)st->map.active_layer < s->sim.map.level_count && st->map.layers[st->map.active_layer] &&
            st->map.hover_col >= 0 && st->map.hover_row >= 0 &&
            (uint32_t)st->map.hover_col < st->map.width && (uint32_t)st->map.hover_row < st->map.height) {
            const aow_hex_render_cell_t *cell = &st->map.layers[st->map.active_layer][(size_t)st->map.hover_row * st->map.width + (size_t)st->map.hover_col];
            if (st->map.show_fog && cell->fog == AOW_FOG_SHROUD) cursor = AOW_CURSOR_BLOCKED;
            else {
                bool friendly = false, hostile = false;
                aow_sim_pos_t pos = st->hover;
                for (size_t i = 0; i < s->sim.stack_count; ++i) {
                    const aow_sim_stack_t *other = &s->sim.stacks[i];
                    if (other->x == pos.x && other->y == pos.y && other->level == pos.level) {
                        if (other->owner == s->sim.active_player) friendly = true;
                        else if (!st->map.show_fog || cell->fog == AOW_FOG_VISIBLE) hostile = true;
                    }
                }
                for (size_t i = 0; i < s->sim.city_count; ++i) {
                    const aow_sim_city_t *city = &s->sim.cities[i];
                    if (city->x == pos.x && city->y == pos.y && city->level == pos.level &&
                        city->kind == AOW_STRUCTURE_CITY && !city->razed) {
                        if (city->owner == s->sim.active_player) friendly = true; else hostile = true;
                    }
                }
                bool selected = stack && stack->owner == s->sim.active_player;
                if (hostile && selected) cursor = AOW_CURSOR_ATTACK;
                else if (friendly) cursor = AOW_CURSOR_INSPECT;
                else {
                    uint8_t caps = selected ? aow_sim_stack_capabilities(&s->sim, stack) : 0;
                    if (selected && cell->terrain == AOW_TERRAIN_WATER) {
                        if (caps & AOW_MOVE_FLY) cursor = AOW_CURSOR_MOVE_FLY;
                        else if (caps & AOW_MOVE_SWIM) cursor = AOW_CURSOR_MOVE_WATER;
                        else cursor = AOW_CURSOR_BLOCKED_WATER;
                    } else if (selected) {
                        cursor = (caps & AOW_MOVE_FLY) ? AOW_CURSOR_MOVE_FLY : AOW_CURSOR_MOVE;
                    }
                }
            }
        }
        (void)aow_ui_draw_cursor(u, &s->assets[AOW_UI_ASSET_CURSORS], cursor);
    }
}

void aow_ui_strategic_update(aow_ui_session_t *s) { do_strategic(s,false); }
void aow_ui_strategic_render(aow_ui_session_t *s) { do_strategic(s,true); }

typedef struct { aow_ui_ctx_t *ui; int w, h; } detail_page_t;

static aow_rect_t detail_area(detail_page_t page, int row, int rows, int col, int columns)
{
    int width=(page.w-24)/columns, height=(page.h-24)/12;
    return strategic_rect(12+col*width,12+row*height,width-4,rows*height-4);
}

static detail_page_t detail_begin(aow_ui_session_t *s, bool draw, aow_ui_asset_id_t asset)
{
    aow_ui_ctx_t *u=&s->ui;
    u->drawing=draw; u->interactive=!draw; u->item_count=0;
    int w=(int)s->renderer.framebuffer.width, h=(int)s->renderer.framebuffer.height;
    if (!w) w=s->config.width?(int)s->config.width:800;
    if (!h) h=s->config.height?(int)s->config.height:600;
    aow_rect_t full=strategic_rect(0,0,w,h);
    if (draw) aow_renderer_fill_rect(&s->renderer,full,(aow_color_t){0,0,0,255});
    if (asset != AOW_UI_ASSET_CITYWIN || !aow_ui_draw_asset_slot(u,&s->assets[asset],0,full))
        aow_ui_draw_backdrop(u,&s->assets[asset],full);
    aow_ui_draw_panel(u,full,(aow_color_t){12,16,24,205});
    return (detail_page_t){u,w,h};
}

static void detail_label(detail_page_t page, int row, const char *text)
{
    aow_ui_draw_label(page.ui,detail_area(page,row,1,0,1),text,(aow_color_t){255,240,200,255});
}

static bool detail_button(detail_page_t page, int row, int col, int columns, const char *text)
{
    return aow_ui_button(page.ui,detail_area(page,row,1,col,columns),text);
}

static void detail_back(aow_ui_session_t *s, detail_page_t page)
{
    int bw=aow_ui_scaled(page.ui,160);
    if (bw>page.w-16) bw=page.w-16;
    int bh=aow_ui_scaled(page.ui,30);
    aow_rect_t r={(page.w-bw)/2,page.h-bh-10,bw,bh};
    if (aow_ui_button(page.ui,r,"Back") || (page.ui->interactive && page.ui->cancel)) {
        page.ui->cancel=false;
        aow_ui_session_set_screen(s,AOW_SCREEN_STRATEGIC);
    }
}

static uint8_t strategic_spell_fx(const aow_spell_def_t *spell)
{
    if (!spell) return 0;
    const char *name = spell->description;
    if (str_has_ci(name, "fireball") || str_has_ci(name, "hellfire") || str_has_ci(name, "meteor")) return 2;
    if (str_has_ci(name, "earthquake") || str_has_ci(name, "raz")) return 3;
    if (str_has_ci(name, "storm") || str_has_ci(name, "lightning") || str_has_ci(name, "tempest")) return 4;
    if (str_has_ci(name, "holy") || str_has_ci(name, "sun") || str_has_ci(name, "life")) return 5;
    if (str_has_ci(name, "poison") || str_has_ci(name, "plague") ||
        str_has_ci(name, "pestilence") || str_has_ci(name, "blight")) return 6;
    if (str_has_ci(name, "swarm") || str_has_ci(name, "entangle")) return 7;
    if (str_has_ci(name, "enchant") || str_has_ci(name, "bless") ||
        str_has_ci(name, "haste") || str_has_ci(name, "spell")) return 1;
    switch (spell->sphere) {
    case AOW_SPHERE_FIRE: return 2;
    case AOW_SPHERE_AIR: return 4;
    case AOW_SPHERE_LIFE: return 5;
    default: return 0;
    }
}

static aow_sim_pos_t strategic_spell_fx_pos(const aow_sim_t *sim, uint32_t target, aow_sim_pos_t destination)
{
    if (target < sim->city_count && sim->cities[target].kind == AOW_STRUCTURE_CITY) {
        const aow_sim_city_t *city = &sim->cities[target];
        return (aow_sim_pos_t){city->x, city->y, city->level};
    }
    for (size_t i = 0; i < sim->unit_count; ++i) {
        const aow_sim_unit_t *unit = &sim->units[i];
        if (unit->id == target) return (aow_sim_pos_t){unit->x, unit->y, unit->level};
    }
    return destination;
}

static bool detail_command(aow_ui_session_t *s, aow_sim_cmd_kind_t kind, uint32_t actor,
                           uint32_t target, int32_t value, int32_t argument)
{
    aow_sim_cmd_t cmd={.kind=kind,.tick=s->sim.sim_tick,.player=s->sim.active_player,
        .actor_id=actor,.target_id=target,.value=value,.argument=argument,
        .destination=s->strategic.selection};
    if (kind==AOW_CMD_CAST_STRATEGIC_SPELL && !strategic_stack(s,s->strategic.stack_id))
        cmd.destination.level=-1;
    bool ok=aow_sim_exec_cmd(&s->sim,&cmd);
    if (ok && kind==AOW_CMD_CAST_STRATEGIC_SPELL) {
        const aow_spell_def_t *sp = s->sim.rules ? aow_ruleset_find_spell(s->sim.rules, value) : NULL;
        aow_sim_pos_t pos = strategic_spell_fx_pos(&s->sim, target, cmd.destination);
        if (pos.level >= 0)
            spawn_strat_fx(&s->strategic, pos.x, pos.y, pos.level, strategic_spell_fx(sp), 36);
        const char *sfx="Sfx/Attack/Magic01.WAV";
        if (argument==2 || argument>=100) {
            sfx="Sfx/Attack/SpellWard.wav";
        } else if (sp) {
                const char *sn=sp->description?sp->description:"";
                if (strstr(sn,"Anarchy") || strstr(sn,"anarchy") || strstr(sn,"Chaos")) sfx="Sfx/Attack/MAnarchy.WAV";
                else if (strstr(sn,"Decay") || strstr(sn,"decay")) sfx="Sfx/Attack/MDecay.wav";
                else if (strstr(sn,"Summon") || strstr(sn,"summon") || strstr(sn,"Call")) sfx="Sfx/Attack/CallHero.wav";
                else switch (sp->sphere) {
                case 0: sfx="Sfx/Attack/EnchP01.WAV"; break;
                case 1: case 4: sfx="Sfx/Attack/m_Air.wav"; break;
                case 2: sfx="Sfx/Attack/m_Death.wav"; break;
                case 3: sfx="Sfx/Attack/m_Earth.wav"; break;
                case 5: sfx="Sfx/Attack/m_Fire.wav"; break;
                case 6: sfx="Sfx/Attack/m_Water.WAV"; break;
                default: break;
                }
        }
        if (s->vfs && !aow_vfs_exists(s->vfs,sfx)) sfx="Sfx/Attack/Magic01.WAV";
        aow_ui_session_play_ui_sfx(s,sfx);
    } else if (ok && (kind==AOW_CMD_CITY_RAZE || kind==AOW_CMD_CITY_PILLAGE) &&
               actor < s->sim.city_count) {
        const aow_sim_city_t *city = &s->sim.cities[actor];
        if (kind == AOW_CMD_CITY_RAZE)
            spawn_strat_fx(&s->strategic, city->x, city->y, city->level, 3, 36);
        spawn_strat_fx(&s->strategic, city->x, city->y, city->level, 9,
                       kind == AOW_CMD_CITY_RAZE ? 48 : 36);
    } else if (ok && kind==AOW_CMD_SET_RESEARCH) {
        const char *sfx="Sfx/Events/Mana.WAV";
        if (s->vfs && !aow_vfs_exists(s->vfs,sfx)) sfx="Sfx/Int/Pagef1.WAV";
        aow_ui_session_play_ui_sfx(s,sfx);
    } else if (ok && kind==AOW_CMD_CITY_UPGRADE) {
        const char *sfx="Sfx/Places/BGuild.WAV";
        if (s->vfs && !aow_vfs_exists(s->vfs,sfx)) sfx="Sfx/Events/Gold.WAV";
        aow_ui_session_play_ui_sfx(s,sfx);
    } else if (ok && kind==AOW_CMD_CITY_SET_PRODUCTION)
        aow_ui_session_play_ui_sfx(s,"Sfx/Events/Gold.WAV");
    return ok;
}

static size_t owned_city(aow_ui_session_t *s)
{
    size_t first=s->sim.city_count;
    for (size_t i=0;i<s->sim.city_count;i++) {
        const aow_sim_city_t *c=&s->sim.cities[i];
        if (c->kind!=AOW_STRUCTURE_CITY || c->razed || c->owner!=s->sim.active_player) continue;
        if (i==s->city.index) return i;
        if (first==s->sim.city_count) first=i;
    }
    return first;
}

static void do_city(aow_ui_session_t *s, bool draw)
{
    if (!s || !s->has_sim) return;
    detail_page_t page=detail_begin(s,draw,AOW_UI_ASSET_CITYWIN);
    size_t index=owned_city(s);
    aow_sim_player_t *p=strategic_player(s);
    if (index==s->sim.city_count || !p) {
        detail_label(page,0,"No owned city");
        detail_back(s,page);
        return;
    }
    if (!draw) s->city.index=index;
    uint32_t actor=(uint32_t)index;
    const aow_sim_city_t *c=&s->sim.cities[index];
    static const char *const civil[]={"Unruly","Unrest","Stable","Oppressed","Content","Slavery","Cheerful"};
    char buf[192];
    aow_ui_ctx_t *u=page.ui;
    int w=page.w, h=page.h, margin=12, header_h=h*28/100;
    int action_h=h/12, action_y=h-action_h-margin;
    aow_rect_t header={margin,margin,w-2*margin,header_h-margin};
    aow_rect_t body={margin,header_h+4,w-2*margin,action_y-header_h-12};
    aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],(aow_rect_t){0,0,w,h},false);
    (void)aow_ui_draw_asset_slot(u,&s->assets[AOW_UI_ASSET_CITYWIN],1,header);
    (void)aow_ui_draw_asset_slot(u,&s->assets[AOW_UI_ASSET_SHIELDSM],
        (uint32_t)(26+(c->race_id>=0?c->race_id%13:0)),
        (aow_rect_t){header.x+8,header.y+8,header.h/3,header.h/3});
    aow_ui_draw_label(u,(aow_rect_t){header.x+header.h/3+12,header.y+4,header.w-header.h/3-20,header.h/3},
        c->name?c->name:"City",(aow_color_t){255,240,200,255});
    char stats[6][80];
    aow_city_rules_state_t cs={.tier=(uint8_t)(c->city_size>0?(c->city_size>4?3:c->city_size-1):0),.walls=(uint8_t)c->walls,
        .relation_tier=2,.crops=c->crops,.population=c->population,.action=c->action,
        .anarchy=c->anarchy,.razed=c->razed,
        .gold_rush=(c->enchantments&AOW_CITY_GOLD_RUSH)!=0};
    int gold=aow_city_gold_income(&cs)+c->gold_bonus+(c->action==AOW_CITY_TRADE?10+c->city_size*5:0);
    int mana=c->mana_bonus;
    snprintf(stats[0],sizeof stats[0],"Population %d",c->population);
    snprintf(stats[1],sizeof stats[1],"Gold %+d (%dc)",gold,c->crops);
    snprintf(stats[2],sizeof stats[2],"Mana %+d/turn",mana);
    snprintf(stats[3],sizeof stats[3],"Walls %s",c->walls==AOW_WALL_STONE?"Stone":c->walls==AOW_WALL_WOOD?"Wood":"None");
    snprintf(stats[4],sizeof stats[4],"Morale %d",c->morale);
    snprintf(stats[5],sizeof stats[5],"Civil %s",(unsigned)c->civil_status<7?civil[c->civil_status]:"Unknown");
    for (int i=0;i<6;i++) {
        int x=header.x+8+(i%3)*(header.w-16)/3;
        int y=header.y+header.h/3+(i/3)*(header.h/3);
        int cell=(header.w-16)/3, icon=header.h/5;
        (void)aow_ui_draw_asset_slot(u,&s->assets[AOW_UI_ASSET_PRODICON],(uint32_t)(i%4),(aow_rect_t){x,y,icon,icon});
        aow_color_t color={255,240,200,255};
        if (i==5) {
            if (c->civil_status==AOW_CIVIL_CHEERFUL || c->civil_status==AOW_CIVIL_CONTENT)
                color=(aow_color_t){130,235,145,255};
            else if (c->civil_status==AOW_CIVIL_STABLE) color=(aow_color_t){255,230,150,255};
            else if ((unsigned)c->civil_status<7) color=(aow_color_t){255,130,95,255};
        }
        aow_ui_draw_label(u,(aow_rect_t){x+icon,y,cell-icon,header.h/3},stats[i],color);
    }
    int forge_w=body.w*42/100;
    aow_rect_t forge={body.x,body.y,forge_w,body.h};
    aow_rect_t list={body.x+forge_w+8,body.y,body.w-forge_w-8,body.h};
    (void)aow_ui_draw_asset_slot(u,&s->assets[AOW_UI_ASSET_PRODWIN],0,forge);
    aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],forge,false);
    aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],list,false);
    const aow_unit_def_t *produced=NULL;
    if (c->action==AOW_CITY_PRODUCE)
        for (size_t i=0;i<s->rules.unit_count;i++)
            if (s->rules.units[i].resource.id==c->production_unit_id) { produced=&s->rules.units[i]; break; }
    const char *status="Idle - Select a unit";
    switch (c->action) {
    case AOW_CITY_TRADE: status="Trading"; break;
    case AOW_CITY_UPGRADE: status="Upgrading"; break;
    case AOW_CITY_FORTIFY: status="Fortifying"; break;
    case AOW_CITY_MIGRATE: status="Migrating..."; break;
    case AOW_CITY_LOOT: status="Looting"; break;
    case AOW_CITY_RAZE: status="Razing"; break;
    case AOW_CITY_RESEARCH: status="Researching"; break;
    case AOW_CITY_PRODUCE: status="Producing"; break;
    case AOW_CITY_PILLAGE: status="Pillaging"; break;
    case AOW_CITY_REBUILD: status="Rebuilding"; break;
    case AOW_CITY_NONE: break;
    }
    snprintf(buf,sizeof buf,"%s",produced && produced->name?produced->name:status);
    aow_ui_draw_label(u,(aow_rect_t){forge.x+8,forge.y+10,forge.w-16,body.h/5},buf,(aow_color_t){255,240,200,255});
    {
        uint32_t cmask=c->named_enchantments | (uint32_t)c->enchantments;
        char ebuf[160]="";
        static const struct { uint32_t bit; const char *name; } encs[]={
            {AOW_CITY_GOLD_RUSH,"Gold Rush"},{AOW_CITY_FOUNTAIN_OF_LIFE,"Fountain"},
            {AOW_CITY_WALL_OF_FIRE,"Wall Fire"},{AOW_CITY_WALL_OF_THORNS,"Thorns"},
            {AOW_CITY_ANTI_MAGIC_SHELL,"Anti-Magic"},{AOW_CITY_WARMONGER,"Warmonger"},
            {AOW_CITY_CITY_SPY,"City Spy"},{AOW_CITY_ENCHANTED_ROADS,"Ench. Roads"}
        };
        for (size_t ei=0;ei<sizeof encs/sizeof encs[0];ei++) {
            if (!(cmask & encs[ei].bit)) continue;
            if (ebuf[0]) strncat(ebuf,", ",sizeof ebuf-strlen(ebuf)-1);
            strncat(ebuf,encs[ei].name,sizeof ebuf-strlen(ebuf)-1);
        }
        if (ebuf[0])
            aow_ui_draw_label(u,(aow_rect_t){forge.x+8,forge.y+body.h/5+6,forge.w-16,20},
                              ebuf,(aow_color_t){160,235,195,255});
    }
    int cost=produced?(produced->gold_cost>0?produced->gold_cost:60):0;
    double progress=0.0;
    buf[0]='\0';
    if (produced) {
        int turns=aow_city_production_turns(c->production_cost_remaining,10+c->city_size*10);
        snprintf(buf,sizeof buf,"Cost %d  Rem %d",cost,c->production_cost_remaining);
        aow_ui_draw_label(u,(aow_rect_t){forge.x+8,forge.y+body.h/3,forge.w-16,body.h/6},buf,(aow_color_t){255,240,200,255});
        if (turns==0) snprintf(buf,sizeof buf,"(done)");
        else if (turns<0) snprintf(buf,sizeof buf,"(stalled)");
        else snprintf(buf,sizeof buf,"(%d %s)",turns,turns==1?"turn":"turns");
        progress=1.0-(double)c->production_cost_remaining/cost;
    } else if (c->action==AOW_CITY_MIGRATE) {
        snprintf(buf,sizeof buf,"%d %s remaining",c->migration_turns,c->migration_turns==1?"turn":"turns");
    }
    aow_ui_draw_label(u,(aow_rect_t){forge.x+8,forge.y+body.h/2,forge.w-16,body.h/6},buf,(aow_color_t){255,240,200,255});
    aow_ui_progress_bar(u,(aow_rect_t){forge.x+12,forge.y+body.h*2/3,forge.w-24,18},
        progress);
    aow_ui_list_begin(u,(aow_rect_t){list.x+8,list.y+8,list.w-16,list.h-16},(int)s->rules.unit_count,&s->city.scroll);
    for (int i=page.ui->list_first;i<page.ui->list_first+page.ui->list_rows;i++) {
        const aow_unit_def_t *unit=&s->rules.units[i];
        snprintf(buf,sizeof buf,"%s  #%d   %d gold",unit->name?unit->name:"Unit",unit->resource.id,unit->gold_cost);
        if (aow_ui_list_item(page.ui,i,buf,c->action==AOW_CITY_PRODUCE && c->production_unit_id==unit->resource.id))
            detail_command(s,AOW_CMD_CITY_SET_PRODUCTION,actor,0,unit->resource.id,0);
    }
    int bw=(w-2*margin)/9;
    if (strategic_tab(u,(aow_rect_t){margin,action_y,bw-4,action_h},"Upgrade")) detail_command(s,AOW_CMD_CITY_UPGRADE,actor,0,0,0);
    if (strategic_tab(u,(aow_rect_t){margin+bw,action_y,bw-4,action_h},"Fortify")) detail_command(s,AOW_CMD_CITY_UPGRADE,actor,0,0,1);
    if (strategic_tab_colored(u,(aow_rect_t){margin+2*bw,action_y,bw-4,action_h},"Trade",
                              c->action==AOW_CITY_TRADE?(aow_color_t){196,178,112,255}:(aow_color_t){142,130,82,255},
                              (aow_color_t){196,178,112,255}))
        detail_command(s,AOW_CMD_CITY_SET_ACTION,actor,0,AOW_CITY_TRADE,0);
    if (strategic_tab_colored(u,(aow_rect_t){margin+3*bw,action_y,bw-4,action_h},"Research",
                              c->action==AOW_CITY_RESEARCH?(aow_color_t){196,178,112,255}:(aow_color_t){142,130,82,255},
                              (aow_color_t){196,178,112,255}))
        detail_command(s,AOW_CMD_CITY_SET_ACTION,actor,0,AOW_CITY_RESEARCH,0);
    if (strategic_tab(u,(aow_rect_t){margin+4*bw,action_y,bw-4,action_h},"Migrate")) detail_command(s,AOW_CMD_CITY_MIGRATE,actor,0,p->race_id,0);
    if (strategic_tab(u,(aow_rect_t){margin+5*bw,action_y,bw-4,action_h},"Pillage")) detail_command(s,AOW_CMD_CITY_PILLAGE,actor,0,0,0);
    if (strategic_tab(u,(aow_rect_t){margin+6*bw,action_y,bw-4,action_h},"Loot")) detail_command(s,AOW_CMD_CITY_SET_ACTION,actor,0,AOW_CITY_LOOT,0);
    if (strategic_tab_colored(u,(aow_rect_t){margin+7*bw,action_y,bw-4,action_h},"Raze",
                              (aow_color_t){185,118,86,255},(aow_color_t){196,140,105,255}) &&
        detail_command(s,AOW_CMD_CITY_RAZE,actor,0,0,0))
        aow_ui_session_set_screen(s,AOW_SCREEN_STRATEGIC);
    if (strategic_tab(u,(aow_rect_t){margin+8*bw,action_y,bw-4,action_h},"Back") || (u->interactive && u->cancel)) {
        u->cancel=false;
        aow_ui_session_set_screen(s,AOW_SCREEN_STRATEGIC);
    }
}

void aow_ui_city_update(aow_ui_session_t *s) { do_city(s,false); }
void aow_ui_city_render(aow_ui_session_t *s) { do_city(s,true); }

static void do_spellbook(aow_ui_session_t *s, bool draw)
{
    if (!s || !s->has_sim) return;
    aow_ui_ctx_t *u=&s->ui;
    u->drawing=draw; u->interactive=!draw; u->item_count=0;
    int w=(int)s->renderer.framebuffer.width, h=(int)s->renderer.framebuffer.height;
    if (!w) w=s->config.width?(int)s->config.width:800;
    if (!h) h=s->config.height?(int)s->config.height:600;
    aow_rect_t full={0,0,w,h};
    if (draw) aow_renderer_fill_rect(&s->renderer,full,(aow_color_t){0,0,0,255});
    aow_ui_draw_backdrop(u,&s->assets[AOW_UI_ASSET_WMBACKG],full);
    aow_sim_player_t *p=strategic_player(s);
    if (!p) {
        if (aow_ui_button(u,(aow_rect_t){10,h-40,100,30},"Back") || (u->interactive && u->cancel)) {
            u->cancel=false;
            if (!draw) aow_ui_session_play_ui_sfx(s,"Sfx/Int/BookClse.WAV");
            aow_ui_session_set_screen(s,AOW_SCREEN_STRATEGIC);
        }
        return;
    }
    char buf[256];
    aow_color_t ink={255,240,200,255};
    unsigned enchantments=0;
    if (p->active_global_spells.bits) {
        size_t full_bytes=p->active_global_spells.bit_count/8u;
        for (size_t b=0;b<full_bytes;b++)
            for (unsigned bits=p->active_global_spells.bits[b];bits;bits>>=1) enchantments+=bits & 1u;
        unsigned remaining=p->active_global_spells.bit_count%8u;
        if (remaining)
            for (unsigned bits=p->active_global_spells.bits[full_bytes] & ((1u<<remaining)-1u);bits;bits>>=1)
                enchantments+=bits & 1u;
    }
    if (!enchantments && p->enchantments) {
        for (uint64_t legacy=p->enchantments;legacy;legacy>>=1) enchantments+=(unsigned)(legacy & 1u);
    }
    aow_power_allocation_t alloc=aow_spell_allocate_power(
        p->power_income,p->research_percent,p->is_ai?p->ai_difficulty:0,
        aow_sim_global_spell_active(&s->sim,"Power Leak"));
    int32_t m_up=aow_sim_player_mana_upkeep(&s->sim,p);
    snprintf(buf,sizeof buf,"Mana %d (%+d)  Cast %d/%d  Res %u%% (+%dR/+%dM)  Rem %d  Ench %u",
             p->mana,alloc.mana-m_up,p->casting_points,p->casting_limit,
             (unsigned)p->research_percent,alloc.research,alloc.mana,
             p->research_remaining,enchantments);
    aow_ui_draw_panel(u,(aow_rect_t){0,0,w,28},(aow_color_t){12,16,24,220});
    int alloc_btn_w=aow_ui_scaled(u,48);
    int top_lbl_w=w-alloc_btn_w*2-12;
    if (top_lbl_w<80) top_lbl_w=80;
    aow_ui_draw_label(u,(aow_rect_t){4,0,top_lbl_w,28},buf,ink);
    if (aow_ui_button(u,(aow_rect_t){w-alloc_btn_w*2-6,2,alloc_btn_w,24},"-10%")) {
        int np=(int)p->research_percent-10; if (np<0) np=0;
        p->research_percent=(uint8_t)np;
        aow_power_allocation_t na=aow_spell_allocate_power(
            p->power_income,p->research_percent,p->is_ai?p->ai_difficulty:0,
            aow_sim_global_spell_active(&s->sim,"Power Leak"));
        p->mana_income=na.mana-m_up;
    }
    if (aow_ui_button(u,(aow_rect_t){w-alloc_btn_w-2,2,alloc_btn_w,24},"+10%")) {
        int np=(int)p->research_percent+10; if (np>100) np=100;
        p->research_percent=(uint8_t)np;
        aow_power_allocation_t na=aow_spell_allocate_power(
            p->power_income,p->research_percent,p->is_ai?p->ai_difficulty:0,
            aow_sim_global_spell_active(&s->sim,"Power Leak"));
        p->mana_income=na.mana-m_up;
    }
    static const char *const spheres[]={"Cosmos","Life","Death","Earth","Air","Fire","Water"};
    aow_ui_detail_state_t *book=&s->spellbook;
    if (book->tab<0 || book->tab>=7) book->tab=0;
    for (int i=0;i<7;i++) {
        aow_color_t color=i==book->tab?(aow_color_t){196,178,112,255}:(aow_color_t){142,130,82,255};
        if (strategic_tab_colored(u,(aow_rect_t){i*w/7,30,(i+1)*w/7-i*w/7-2,26},
                                  spheres[i],color,color)) {
            book->tab=i; book->scroll=0;
        }
    }
    int bw=w, bh=(int)((int64_t)bw*384/581);
    if (bh>h-60) { bh=h-60; bw=(int)((int64_t)bh*581/384); }
    if (bw<1 || bh<1) {
        detail_back(s,(detail_page_t){u,w,h});
        return;
    }
    aow_rect_t br={(w-bw)/2,60+(h-60-bh)/2,bw,bh};
    if (draw && !aow_ui_draw_asset_slot(u,&s->assets[AOW_UI_ASSET_BOOKWIN],0,br)) {
        aow_ui_draw_panel(u,br,(aow_color_t){65,48,32,255});
        aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],br,false);
    }
    int count=0;
    size_t selected=s->rules.spell_count;
    for (size_t i=0;i<s->rules.spell_count;i++) {
        if (s->rules.spells[i].sphere!=book->tab) continue;
        if (!count || i==book->index) selected=i;
        count++;
    }
    aow_rect_t list={br.x+bw*7/100,br.y+bh*17/100,bw*39/100,bh*66/100};
    aow_ui_list_begin(u,list,count,&book->scroll);
    int row=0, row_h=aow_ui_scaled(u,24);
    aow_ui_asset_t *icons=&s->assets[AOW_UI_ASSET_SPELLICN];
    for (size_t i=0;i<s->rules.spell_count;i++) {
        const aow_spell_def_t *d=&s->rules.spells[i];
        if (d->sphere!=book->tab) continue;
        const char *description=d->description?d->description:"Spell";
        size_t len=strcspn(description,"\n\r.");
        bool truncated=len>34;
        if (truncated) len=34;
        if (truncated) while (len>0 && description[len]!=' ' && description[len-1]!=' ') --len;
        if (truncated && !len) len=34;
        while (len>0 && description[len-1]==' ') --len;
        snprintf(buf,sizeof buf,"      %.*s%s  (%d mana)",(int)len,description,truncated?"...":"",d->cast_cost);
        if (aow_ui_list_item(u,row,buf,i==selected)) selected=i;
        if (row>=u->list_first && row-u->list_first<u->list_rows && icons->loaded && icons->library.slot_count) {
            uint32_t slot=(uint32_t)d->id%icons->library.slot_count;
            (void)aow_ui_draw_asset_slot(u,icons,slot,(aow_rect_t){list.x+2,list.y+(row-u->list_first)*row_h+1,row_h,row_h-2});
        }
        row++;
    }
    if (!draw) book->index=selected;
    int rx=br.x+bw*54/100, rw=bw*38/100, top=br.y+bh*15/100;
    if (count) {
        const aow_spell_def_t *d=&s->rules.spells[selected];
        if (icons->loaded && icons->library.slot_count)
            (void)aow_ui_draw_asset_slot(u,icons,(uint32_t)d->id%icons->library.slot_count,
                (aow_rect_t){rx,top,bw*10/100,bh*15/100});
        aow_ui_asset_t *gems=&s->assets[AOW_UI_ASSET_GEMPILE];
        if (gems->loaded && gems->library.slot_count)
            (void)aow_ui_draw_asset_slot(u,gems,(uint32_t)book->tab%gems->library.slot_count,
                (aow_rect_t){rx+rw*55/100,top,rw*45/100,bh*17/100});
        (void)aow_ui_draw_asset_slot(u,&s->assets[AOW_UI_ASSET_BOOKWIN],36,
            (aow_rect_t){rx,top+bh*18/100,rw,bh*3/100});
        snprintf(buf,sizeof buf,"%s  Tier %d",spheres[book->tab],d->tier);
        aow_ui_draw_label(u,(aow_rect_t){rx,top+bh*22/100,rw,bh*7/100},buf,ink);
        snprintf(buf,sizeof buf,"Mana %d   Research %d",d->cast_cost,d->research_cost);
        aow_ui_draw_label(u,(aow_rect_t){rx,top+bh*30/100,rw,bh*7/100},buf,ink);
        aow_ui_draw_label(u,(aow_rect_t){rx,top+bh*39/100,rw,bh*9/100},d->description?d->description:"Spell",ink);
        int ay=br.y+bh*72/100, ah=bh*8/100;
        int w_res=rw*24/100, w_cast=rw*20/100, w_pct=rw*16/100;
        int w_disj=rw-w_res-w_cast-w_pct-6;
        if (aow_ui_button(u,(aow_rect_t){rx,ay,w_res,ah},"Research"))
            detail_command(s,AOW_CMD_SET_RESEARCH,0,0,d->id,0);
        if (aow_ui_button(u,(aow_rect_t){rx+w_res+2,ay,w_cast,ah},"Cast")) {
            aow_sim_unit_t *lead=strategic_lead(s,strategic_stack(s,s->strategic.stack_id));
            uint32_t target=lead && lead->owner==p->id?lead->id:p->leader_unit_id;
            if (d->category==AOW_SPELL_CITY) target=(uint32_t)owned_city(s);
            detail_command(s,AOW_CMD_CAST_STRATEGIC_SPELL,0,target,d->id,0);
        }
        static const int disj_pcts[4]={25,50,75,100};
        int dmode=(unsigned)book->mode%4u;
        int dcost=aow_spell_dispel_cost(aow_spell_cast_cost(d),(uint8_t)disj_pcts[dmode]);
        char plabel[16], dlabel[48];
        snprintf(plabel,sizeof plabel,"%d%%",disj_pcts[dmode]);
        if (aow_ui_button(u,(aow_rect_t){rx+w_res+w_cast+4,ay,w_pct,ah},plabel))
            book->mode=(dmode+1)%4;
        snprintf(dlabel,sizeof dlabel,"Disjoin (%dm)",dcost);
        if (aow_ui_button(u,(aow_rect_t){rx+w_res+w_cast+w_pct+6,ay,w_disj,ah},dlabel)) {
            uint32_t target_id=0;
            bool found=false;
            if (d->category==AOW_SPELL_GLOBAL || d->category==AOW_SPELL_ENCHANTMENT) {
                for (int pass=0;pass<2 && !found;pass++) {
                    for (size_t pi=0;pi<s->sim.player_count;pi++) {
                        const aow_sim_player_t *tp=&s->sim.players[pi];
                        if ((pass==0 && tp->id==p->id) || (pass==1 && tp->id!=p->id)) continue;
                        bool active=tp->active_global_spells.bits &&
                                    selected<tp->active_global_spells.bit_count &&
                                    ((tp->active_global_spells.bits[selected/8]>>(selected%8))&1u)!=0;
                        if (!active && s->sim.hex_overlays && s->sim.hex_overlay_owner && s->sim.hex_overlay_spell) {
                            for (size_t hi=0;hi<s->sim.hex_count;hi++) {
                                if (s->sim.hex_overlay_owner[hi]==tp->id && s->sim.hex_overlay_spell[hi]==d->id) {
                                    active=true;
                                    break;
                                }
                            }
                        }
                        if (active) { target_id=(uint32_t)tp->id; found=true; break; }
                    }
                }
            } else if (d->category==AOW_SPELL_CITY) {
                for (int pass=0;pass<2 && !found;pass++) {
                    for (size_t ci=0;ci<s->sim.city_count;ci++) {
                        const aow_sim_city_t *c=&s->sim.cities[ci];
                        if (c->razed || c->kind!=AOW_STRUCTURE_CITY) continue;
                        if ((pass==0 && c->owner==p->id) || (pass==1 && c->owner!=p->id)) continue;
                        if (aow_sim_city_has_spell(c,d,selected)) { target_id=(uint32_t)ci; found=true; break; }
                    }
                }
            }
            if (found)
                detail_command(s,AOW_CMD_CAST_STRATEGIC_SPELL,0,target_id,d->id,100+disj_pcts[dmode]);
        }
    } else aow_ui_draw_label(u,(aow_rect_t){rx,top,rw,bh/10},"No spells in this sphere",ink);
    int py=br.y+bh*85/100, pw=bw*8/100, ph=bh*9/100;
    aow_rect_t prev={br.x+bw*6/100,py,pw,ph}, next={br.x+bw*86/100,py,pw,ph};
    if (aow_ui_button(u,prev,"<") && book->scroll>0) book->scroll--;
    if (aow_ui_button(u,next,">") && book->scroll<count-u->list_rows) book->scroll++;
    (void)aow_ui_draw_asset_slot(u,&s->assets[AOW_UI_ASSET_BOOKWIN],1,prev);
    (void)aow_ui_draw_asset_slot(u,&s->assets[AOW_UI_ASSET_BOOKWIN],4,next);
    if (aow_ui_button(u,(aow_rect_t){br.x+bw*42/100,py,bw*16/100,ph},"Back") || (u->interactive && u->cancel)) {
        u->cancel=false;
        if (!draw) aow_ui_session_play_ui_sfx(s,"Sfx/Int/BookClse.WAV");
        aow_ui_session_set_screen(s,AOW_SCREEN_STRATEGIC);
    }
}

void aow_ui_spellbook_update(aow_ui_session_t *s) { do_spellbook(s,false); }
void aow_ui_spellbook_render(aow_ui_session_t *s) { do_spellbook(s,true); }

static void do_diplomacy(aow_ui_session_t *s, bool draw)
{
    if (!s || !s->has_sim) return;
    detail_page_t page=detail_begin(s,draw,AOW_UI_ASSET_RELFR);
    const aow_sim_player_t *p=strategic_player(s);
    aow_ui_draw_stone_frame(page.ui,&s->assets[AOW_UI_ASSET_GENERICF],(aow_rect_t){0,0,page.w,page.h},false);
    detail_label(page,0,"Relations");
    if (!p) { detail_back(s,page); return; }
    static const char *const alignment[]={"Pure good","Good","Pure neutral","Neutral","Evil","Pure evil","None"};
    size_t count=s->sim.player_count<12?s->sim.player_count:12;
    size_t selected=s->diplomacy.index;
    if (selected>=count || s->sim.players[selected].id==p->id ||
        s->sim.players[selected].is_independent || !s->sim.players[selected].alive) {
        selected=0;
        while (selected<count && (s->sim.players[selected].id==p->id ||
               s->sim.players[selected].is_independent || !s->sim.players[selected].alive)) selected++;
        s->diplomacy.index=selected;
    }
    aow_rect_t list=detail_area(page,1,5,0,1);
    list.w=list.w*2/3;
    aow_ui_list_begin(page.ui,list,(int)count,&s->diplomacy.scroll);
    for (size_t i=0;i<count;i++) {
        const aow_sim_player_t *other=&s->sim.players[i];
        const char *state="Unknown";
        if (other->id==p->id) state="You";
        else if ((unsigned)other->id<AOW_MAP_DIPLOMACY_SLOTS) {
            aow_diplomacy_t relation=p->diplomacy[other->id];
            state=relation==AOW_DIPLOMACY_WAR?"War":relation==AOW_DIPLOMACY_ALLIANCE?"Alliance":"Peace";
        }
        char buf[192];
        snprintf(buf,sizeof buf,"%s   %s   %s",other->name?other->name:"Player",
                 (unsigned)other->alignment<7?alignment[other->alignment]:"Unknown",state);
        if (aow_ui_list_item(page.ui,(int)i,buf,i==selected) && other->id!=p->id &&
            other->alive && !other->is_independent) selected=i;
    }
    if (!draw) s->diplomacy.index=selected;
    if (selected<count) {
        const aow_sim_player_t *rival=&s->sim.players[selected];
        int race=rival->race_id>=0?rival->race_id:0;
        aow_rect_t card={list.x+list.w+8,list.y,page.w-list.x-list.w-28,list.h};
        aow_ui_draw_panel(page.ui,card,(aow_color_t){65,69,55,255});
        aow_ui_draw_stone_frame(page.ui,&s->assets[AOW_UI_ASSET_GENERICF],card,false);
        aow_rect_t portrait={card.x+12,card.y+12,102,118};
        if (draw) {
            const char *key=resolve_portrait_key(s,rival,NULL,NULL);
            aow_sprite_t *sprite=key?aow_sprite_cache_get(&s->renderer.cache,key):NULL;
            if (sprite) aow_renderer_draw_sprite(&s->renderer,sprite,portrait,(aow_color_t){255,255,255,255});
        }
        (void)aow_ui_draw_asset_slot(page.ui,&s->assets[AOW_UI_ASSET_RELFR],0,portrait);
        (void)aow_ui_draw_asset_slot(page.ui,&s->assets[AOW_UI_ASSET_SHIELDSM],(uint32_t)(26+race%13),(aow_rect_t){card.x+120,card.y+12,48,48});
        aow_diplomacy_t relation=(unsigned)rival->id<AOW_MAP_DIPLOMACY_SLOTS?p->diplomacy[rival->id]:AOW_DIPLOMACY_PEACE;
        const char *state=relation==AOW_DIPLOMACY_WAR?"War":relation==AOW_DIPLOMACY_ALLIANCE?"Alliance":"Peace";
        aow_color_t badge=relation==AOW_DIPLOMACY_WAR?(aow_color_t){150,45,38,255}:relation==AOW_DIPLOMACY_ALLIANCE?(aow_color_t){55,130,65,255}:(aow_color_t){175,135,45,255};
        aow_rect_t badge_rect={card.x+12,card.y+145,card.w-24,28};
        const char *attitude=aow_sim_alignment_attitude(p->alignment,rival->alignment);
        char badge_txt[64];
        snprintf(badge_txt,sizeof badge_txt,"%s - %s",state,attitude);
        aow_ui_draw_panel(page.ui,badge_rect,badge);
        aow_ui_draw_label(page.ui,badge_rect,badge_txt,(aow_color_t){255,245,220,255});
        static const char *const labels[]={"Peace","War"};
        static const aow_diplomacy_t states[]={AOW_DIPLOMACY_PEACE,AOW_DIPLOMACY_WAR};
        for (int i=0;i<2;i++)
            if (detail_button(page,10,i,2,labels[i]))
                detail_command(s,AOW_CMD_DIPLO_SET_STATE,0,(uint32_t)s->sim.players[selected].id,states[i],0);
        aow_rect_t r6=detail_area(page,6,1,0,1);
        int rh=r6.h/2;
        if (rh<12) rh=12;
        int w4=r6.w/4, w5=r6.w/5;
        static const char *const offers[]={"Offer Peace","Offer Alliance","Send 50g","Send 25m"};
        static const aow_diplo_offer_kind_t kinds[]={AOW_DIPLO_OFFER_PEACE,AOW_DIPLO_OFFER_ALLIANCE,
            AOW_DIPLO_OFFER_TRIBUTE_GOLD,AOW_DIPLO_OFFER_TRIBUTE_MANA};
        static const int amounts[]={0,0,50,25};
        for (int i=0;i<4;i++)
            if (aow_ui_button(page.ui,(aow_rect_t){r6.x+i*w4,r6.y,w4-4,rh-2},offers[i]))
                detail_command(s,AOW_CMD_DIPLO_OFFER,0,(uint32_t)rival->id,kinds[i],amounts[i]);
        int first_city=-1, first_spell=-1, first_item=-1;
        for (size_t ci=0;ci<s->sim.city_count;ci++)
            if (s->sim.cities[ci].kind==AOW_STRUCTURE_CITY && !s->sim.cities[ci].razed && s->sim.cities[ci].owner==p->id)
                { first_city=(int)ci; break; }
        if (s->sim.rules && p->unlocked_spells.bits)
            for (size_t si=0;si<s->sim.rules->spell_count && si<p->unlocked_spells.bit_count;si++)
                if (p->unlocked_spells.bits[si/8u] & (1u<<(si%8u))) { first_spell=s->sim.rules->spells[si].id; break; }
        for (size_t hi=0;hi<s->sim.hero_count && first_item<0;hi++) {
            for (size_t ui=0;ui<s->sim.unit_count;ui++) {
                if (s->sim.units[ui].id!=s->sim.heroes[hi].unit_id || s->sim.units[ui].owner!=p->id) continue;
                for (size_t bk=0;bk<AOW_SIM_BACKPACK_SLOTS;bk++)
                    if (s->sim.heroes[hi].backpack[bk]>=0) { first_item=s->sim.heroes[hi].backpack[bk]; break; }
                break;
            }
        }
        if (aow_ui_button(page.ui,(aow_rect_t){r6.x,r6.y+rh,w5-4,rh-2},"Demand 50g"))
            detail_command(s,AOW_CMD_DIPLO_OFFER,0,(uint32_t)rival->id,AOW_DIPLO_OFFER_DEMAND_GOLD,50);
        if (aow_ui_button(page.ui,(aow_rect_t){r6.x+w5,r6.y+rh,w5-4,rh-2},"Give City") && first_city>=0)
            detail_command(s,AOW_CMD_DIPLO_OFFER,0,(uint32_t)rival->id,AOW_DIPLO_OFFER_TRADE_CITY,first_city);
        if (aow_ui_button(page.ui,(aow_rect_t){r6.x+2*w5,r6.y+rh,w5-4,rh-2},"Share Spell") && first_spell>=0)
            detail_command(s,AOW_CMD_DIPLO_OFFER,0,(uint32_t)rival->id,AOW_DIPLO_OFFER_TRADE_SPELL,first_spell);
        if (aow_ui_button(page.ui,(aow_rect_t){r6.x+3*w5,r6.y+rh,w5-4,rh-2},"Give Item") && first_item>=0)
            detail_command(s,AOW_CMD_DIPLO_OFFER,0,(uint32_t)rival->id,AOW_DIPLO_OFFER_TRADE_ITEM,first_item);
        if (aow_ui_button(page.ui,(aow_rect_t){r6.x+4*w5,r6.y+rh,w5-4,rh-2},"Surrender"))
            detail_command(s,AOW_CMD_DIPLO_OFFER,0,(uint32_t)rival->id,AOW_DIPLO_OFFER_SURRENDER,0);
        int third_ids[12], third_n=0;
        for (size_t ti=0;ti<count && third_n<12;ti++) {
            const aow_sim_player_t *tp=&s->sim.players[ti];
            if (tp->alive && !tp->is_independent && tp->id!=p->id && tp->id!=rival->id)
                third_ids[third_n++]=tp->id;
        }
        int tidx=third_n>0 ? ((unsigned)s->diplomacy.tab % (unsigned)third_n) : 0;
        int third_id=third_n>0 ? third_ids[tidx] : -1;
        aow_rect_t r7=detail_area(page,7,1,0,1);
        int w5b=r7.w/5;
        int r7h=r7.h/2;
        if (r7h<12) r7h=12;
        if (aow_ui_button(page.ui,(aow_rect_t){r7.x,r7.y,w5b-4,r7h-2},"Threaten"))
            detail_command(s,AOW_CMD_DIPLO_OFFER,0,(uint32_t)rival->id,AOW_DIPLO_OFFER_THREATEN,50);
        if (aow_ui_button(page.ui,(aow_rect_t){r7.x+w5b,r7.y,w5b-4,r7h-2},"Ask War") && third_id>=0)
            detail_command(s,AOW_CMD_DIPLO_OFFER,0,(uint32_t)rival->id,AOW_DIPLO_OFFER_DECLARE_WAR_ON,third_id);
        if (aow_ui_button(page.ui,(aow_rect_t){r7.x+2*w5b,r7.y,w5b-4,r7h-2},"Break Ally") && third_id>=0)
            detail_command(s,AOW_CMD_DIPLO_OFFER,0,(uint32_t)rival->id,AOW_DIPLO_OFFER_BREAK_ALLIANCE_WITH,third_id);
        if (aow_ui_button(page.ui,(aow_rect_t){r7.x+3*w5b,r7.y,w5b-4,r7h-2},"Frame") && third_id>=0)
            detail_command(s,AOW_CMD_DIPLO_OFFER,0,(uint32_t)rival->id,AOW_DIPLO_OFFER_IMPERSONATE,third_id);
        {
            char tlabel[40];
            if (third_id>=0) snprintf(tlabel,sizeof tlabel,"3rd: P%d >",third_id);
            else snprintf(tlabel,sizeof tlabel,"3rd: None");
            if (aow_ui_button(page.ui,(aow_rect_t){r7.x+4*w5b,r7.y,r7.w-4*w5b,r7h-2},tlabel) && third_n>1)
                s->diplomacy.tab=(tidx+1)%third_n;
        }
    }
    {
        aow_rect_t r7l=detail_area(page,7,1,0,1);
        int half=r7l.h/2;
        if (half<12) half=12;
        aow_ui_draw_label(page.ui,(aow_rect_t){r7l.x,r7l.y+half,r7l.w,r7l.h-half},
                          "Incoming Proposals",(aow_color_t){255,240,200,255});
    }
    size_t incoming=0;
    for (size_t i=0;i<s->sim.diplo_offer_count && i<AOW_SIM_DIPLO_OFFERS_MAX;i++)
        if (s->sim.diplo_offers[i].pending && s->sim.diplo_offers[i].to_player==s->sim.active_player) incoming++;
    aow_rect_t area=detail_area(page,8,2,0,1);
    size_t row=0;
    for (size_t i=0;i<s->sim.diplo_offer_count && i<AOW_SIM_DIPLO_OFFERS_MAX;i++) {
        const aow_diplo_offer_t *offer=&s->sim.diplo_offers[i];
        if (!offer->pending || offer->to_player!=s->sim.active_player) continue;
        int top=area.y+(int)(row*(size_t)area.h/incoming);
        int bottom=area.y+(int)((row+1)*(size_t)area.h/incoming);
        int width=area.w/4;
        char text[96];
        static const char *const names[]={"Unknown","Peace","Alliance","Gold","Mana",
            "Demand Gold","Demand Mana","Trade City","Trade Spell","Trade Item","Surrender",
            "Threaten","Ask War","Break Ally","Message"};
        unsigned kind=(unsigned)offer->kind;
        snprintf(text,sizeof text,"Player %d: %s (%d)",offer->from_player,
                 kind<sizeof names/sizeof names[0]?names[kind]:names[0],offer->amount);
        aow_ui_draw_label(page.ui,(aow_rect_t){area.x,top,width*2,bottom-top},text,(aow_color_t){255,240,200,255});
        if (aow_ui_button(page.ui,(aow_rect_t){area.x+width*2,top,width-4,bottom-top},"Accept"))
            detail_command(s,AOW_CMD_DIPLO_RESPOND,0,offer->id,0,1);
        if (aow_ui_button(page.ui,(aow_rect_t){area.x+width*3,top,width-4,bottom-top},"Decline"))
            detail_command(s,AOW_CMD_DIPLO_RESPOND,0,offer->id,0,0);
        row++;
    }
    detail_back(s,page);
}

void aow_ui_diplomacy_update(aow_ui_session_t *s) { do_diplomacy(s,false); }
void aow_ui_diplomacy_render(aow_ui_session_t *s) { do_diplomacy(s,true); }

static const aow_sim_unit_t *hero_unit(aow_ui_session_t *s, size_t index)
{
    for (size_t i=0;i<s->sim.unit_count;i++) {
        const aow_sim_unit_t *unit=&s->sim.units[i];
        if (unit->id==s->sim.heroes[index].unit_id && unit->owner==s->sim.active_player)
            return unit;
    }
    return NULL;
}

static void do_hero(aow_ui_session_t *s, bool draw)
{
    if (!s || !s->has_sim) return;
    detail_page_t page=detail_begin(s,draw,AOW_UI_ASSET_FACTIONS);
    aow_ui_ctx_t *u=page.ui;
    aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],
                            (aow_rect_t){0,0,page.w,page.h},false);
    size_t count=s->sim.hero_count, index=s->hero.index;
    if (index>=count || !hero_unit(s,index)) {
        index=0;
        while (index<count && !hero_unit(s,index)) index++;
    }
    if (index==count) {
        detail_label(page,0,"No owned heroes");
        detail_back(s,page);
        return;
    }
    bool previous=detail_button(page,0,0,2,"Previous hero");
    if (detail_button(page,0,1,2,"Next hero") || previous) {
        do { index=previous?(index?index-1:count-1):(index+1)%count; }
        while (!hero_unit(s,index));
        s->hero.tab=s->hero.scroll=0;
    }
    if (!draw) s->hero.index=index;
    const aow_sim_hero_t *hero=&s->sim.heroes[index];
    const aow_sim_unit_t *unit=hero_unit(s,index);
    if (!unit) {
        detail_label(page,0,"No owned heroes");
        detail_back(s,page);
        return;
    }
    char buf[160];
    int top=12+(page.h-24)/12, bottom=12+10*(page.h-24)/12;
    int left=page.w/4, center=page.w/4, right=page.w-left-center-36;
    int x=12, cx=x+left+4, rx=cx+center+4;
    aow_rect_t terrain={x+8,top+8,left-16,(bottom-top)*2/5};
    aow_ui_draw_panel(u,terrain,(aow_color_t){40,45,38,255});
    (void)aow_ui_draw_asset_slot(u,&s->assets[AOW_UI_ASSET_UNITBGS],0,terrain);
    if (draw) {
        const char *key=resolve_unit_sprite_key(s,unit);
        aow_sprite_t *sprite=key?aow_sprite_cache_get(&s->renderer.cache,key):NULL;
        if (sprite) aow_renderer_draw_sprite(&s->renderer,sprite,terrain,(aow_color_t){255,255,255,255});
    }
    aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],terrain,false);
    int py=terrain.y+terrain.h+8, ph=(bottom-py)/2;
    aow_rect_t portrait={x+8,py,left/2-12,ph};
    (void)aow_ui_draw_asset_slot(u,&s->assets[AOW_UI_ASSET_UNITWIN],46,portrait);
    int32_t race=strategic_owner_race(&s->sim,unit->owner);
    if (draw) {
        const char *key=resolve_portrait_key(s,NULL,unit,NULL);
        aow_sprite_t *sprite=key?aow_sprite_cache_get(&s->renderer.cache,key):NULL;
        if (sprite) aow_renderer_draw_sprite(&s->renderer,sprite,
            (aow_rect_t){portrait.x+4,portrait.y+4,portrait.w-8,portrait.h-8},(aow_color_t){255,255,255,255});
    }
    (void)aow_ui_draw_asset_slot(u,&s->assets[AOW_UI_ASSET_SHIELDSM],
        (uint32_t)(26+(race>=0?race%13:0)),(aow_rect_t){x+left/2,py,left/3,ph/2});
    snprintf(buf,sizeof buf,"Level %d",hero->level);
    aow_ui_draw_label(u,(aow_rect_t){x+8,py+ph+4,left-16,20},buf,(aow_color_t){255,240,200,255});
    snprintf(buf,sizeof buf,"XP %d   Skill points %d",hero->xp,hero->skill_points);
    aow_ui_draw_label(u,(aow_rect_t){x+8,py+ph+24,left-16,20},buf,(aow_color_t){255,240,200,255});
    int level=hero->level<1?1:hero->level>255?255:hero->level;
    int32_t low=aow_hero_xp_for_level((uint8_t)level);
    int32_t high=level<255?aow_hero_xp_for_level((uint8_t)(level+1)):low;
    aow_ui_progress_bar(u,(aow_rect_t){x+8,py+ph+48,left-16,16},
                        high>low?((double)hero->xp-low)/(high-low):1.0);
    const aow_unit_stats_t *stats=&unit->stats;
    static const char *const names[]={"Attack","Defense","Damage","Resistance","HP","MP"};
    int values[]={stats->attack,stats->defense,stats->damage,stats->resistance,stats->hp,stats->mp};
    aow_unit_stats_t costs=aow_hero_stat_upgrade_costs();
    int stat_costs[]={costs.attack,costs.defense,costs.damage,costs.resistance,costs.hp,costs.mp};
    static const int limits[]={10,10,10,10,30,50};
    for (int i=0;i<6;i++) {
        bool capped=values[i]>=limits[i];
        bool affordable=stat_costs[i]>0 && hero->skill_points>=stat_costs[i];
        if (capped) snprintf(buf,sizeof buf,"%s %d  (max)",names[i],values[i]);
        else snprintf(buf,sizeof buf,"%s %d  +(%d %s)",names[i],values[i],stat_costs[i],
                      stat_costs[i]==1?"pt":"pts");
        int row_h=(bottom-top)/6;
        aow_rect_t button={cx+24,top+i*row_h,center-32,row_h-4};
        if (!capped && affordable && aow_ui_button(u,button,buf))
            detail_command(s,AOW_CMD_HERO_UPGRADE_STAT,hero->unit_id,0,i,0);
        if (capped || !affordable) {
            aow_ui_draw_panel(u,button,(aow_color_t){42,40,36,230});
            aow_ui_draw_label(u,button,buf,(aow_color_t){160,150,130,255});
            char tip[96];
            if (capped) snprintf(tip,sizeof tip,"Stat is at maximum");
            else snprintf(tip,sizeof tip,"Requires %d skill point(s) (have %d)",
                          stat_costs[i],hero->skill_points);
            aow_ui_tooltip(u,button,tip);
        }
        aow_ui_asset_t *icons=&s->assets[AOW_UI_ASSET_ICONS];
        if (icons->loaded && icons->library.slot_count)
            (void)aow_ui_draw_asset_slot(u,icons,(uint32_t)i%icons->library.slot_count,
                (aow_rect_t){cx+4,button.y+(button.h-20)/2,15,20});
    }
    int half_r=(right-4)/2;
    if (strategic_tab_colored(u,(aow_rect_t){rx,top,half_r,22},"Equipment",
                              s->hero.mode==0?(aow_color_t){196,178,112,255}:(aow_color_t){120,110,74,255},
                              (aow_color_t){196,178,112,255})) s->hero.mode=0;
    if (strategic_tab_colored(u,(aow_rect_t){rx+half_r+4,top,right-half_r-4,22},"Skills & Spheres",
                              s->hero.mode==1?(aow_color_t){196,178,112,255}:(aow_color_t){120,110,74,255},
                              (aow_color_t){196,178,112,255})) { s->hero.mode=1; s->hero.scroll=0; }
    int rtop=top+26;
    if (s->hero.mode==1) {
        static const char *const sph_names[]={"Cosmos","Life","Death","Earth","Air","Fire","Water"};
        int sph_h=94;
        aow_rect_t sph_panel={rx,rtop,right,sph_h};
        aow_ui_draw_panel(u,sph_panel,(aow_color_t){38,40,32,240});
        aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],sph_panel,false);
        snprintf(buf,sizeof buf,"Spell Spheres (%u/5)  -  10 pts each",hero->sphere_count);
        aow_ui_draw_label(u,(aow_rect_t){rx+8,rtop+4,right-16,18},buf,(aow_color_t){255,240,200,255});
        int sw=(right-16)/4;
        for (int si=0;si<7;si++) {
            bool owned=false;
            for (uint8_t k=0;k<hero->sphere_count;k++) if (hero->spell_spheres[k]==(uint8_t)si) { owned=true; break; }
            snprintf(buf,sizeof buf,"%s%s",sph_names[si],owned?" *":"");
            aow_rect_t sb={rx+8+(si%4)*sw,rtop+26+(si/4)*30,sw-4,26};
            if (!owned && hero->sphere_count<5 && hero->skill_points>=10 && aow_ui_button(u,sb,buf))
                detail_command(s,AOW_CMD_HERO_BUY_ABILITY,hero->unit_id,0,si,1);
            else {
                aow_ui_draw_panel(u,sb,owned?(aow_color_t){74,116,64,255}:(aow_color_t){46,42,36,230});
                aow_ui_draw_label(u,sb,buf,owned?(aow_color_t){255,248,210,255}:(aow_color_t){150,142,126,255});
            }
        }
        aow_rect_t ab_panel={rx,rtop+sph_h+4,right,bottom-rtop-sph_h-4};
        aow_ui_draw_panel(u,ab_panel,(aow_color_t){34,36,30,240});
        aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],ab_panel,false);
        aow_ui_list_begin(u,(aow_rect_t){ab_panel.x+8,ab_panel.y+8,ab_panel.w-16,ab_panel.h-16},
                          (int)s->rules.ability_count,&s->hero.scroll);
        for (int i=u->list_first;i<u->list_first+u->list_rows;i++) {
            const aow_ability_def_t *ab=&s->rules.abilities[i];
            int ab_cost=ab->cost>0?ab->cost:5;
            bool has_ab=ab->id>=0 && (size_t)ab->id<unit->abilities.bit_count &&
                        unit->abilities.bits &&
                        (unit->abilities.bits[(size_t)ab->id/8u] & (1u<<((size_t)ab->id%8u)))!=0;
            snprintf(buf,sizeof buf,"%s  %s",ab->description?ab->description:"Ability",
                     has_ab?"[Owned]":"");
            if (!has_ab) snprintf(buf,sizeof buf,"%s  (%d pts)",ab->description?ab->description:"Ability",ab_cost);
            if (aow_ui_list_item(u,i,buf,has_ab) && !has_ab)
                detail_command(s,AOW_CMD_HERO_BUY_ABILITY,hero->unit_id,0,ab->id,0);
        }
    } else {
    static const char *const slots[]={"Head","Torso","Weapon","Shield","Left ring","Right ring"};
    static const aow_ui_asset_id_t gear_icons[]={AOW_UI_ASSET_ITEM_HEAD,AOW_UI_ASSET_ITEM_BODY,
        AOW_UI_ASSET_ITEM_ATTACK,AOW_UI_ASSET_ITEM_DEFEND,AOW_UI_ASSET_ITEM_RINGS,AOW_UI_ASSET_ITEM_RINGS};
    static const aow_ui_asset_id_t bag_icons[]={AOW_UI_ASSET_ITEM_ATTACK,AOW_UI_ASSET_ITEM_BODY,
        AOW_UI_ASSET_ITEM_DEFEND,AOW_UI_ASSET_ITEM_HEAD,AOW_UI_ASSET_ITEM_RINGS,
        AOW_UI_ASSET_ITEM_SCROLL,AOW_UI_ASSET_ITEM_USE};
    int slot=(unsigned)s->hero.tab<AOW_SIM_EQUIPMENT_SLOTS?s->hero.tab:0;
    int bag=(unsigned)s->hero.scroll<AOW_SIM_BACKPACK_SLOTS?s->hero.scroll:0;
    int section_h=(bottom-rtop)/2, row_h=(section_h-28)/3;
    aow_rect_t gear_panel={rx,rtop,right,section_h};
    aow_rect_t bag_panel={rx,rtop+section_h,right,section_h};
    (void)aow_ui_draw_asset_slot(u,&s->assets[AOW_UI_ASSET_UNITWIN],0,gear_panel);
    aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],gear_panel,false);
    aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],bag_panel,false);
    aow_ui_draw_label(u,(aow_rect_t){rx+8,rtop+4,right-16,20},"Equipment",(aow_color_t){255,240,200,255});
    aow_ui_draw_label(u,(aow_rect_t){rx+8,rtop+section_h+4,right-16,20},"Backpack",(aow_color_t){255,240,200,255});
    for (int i=0;i<AOW_SIM_EQUIPMENT_SLOTS+AOW_SIM_BACKPACK_SLOTS;i++) {
        bool gear=i<AOW_SIM_EQUIPMENT_SLOTS;
        int n=gear?i:i-AOW_SIM_EQUIPMENT_SLOTS;
        int id=gear?hero->equipment[n]:hero->backpack[n];
        const aow_item_def_t *def=id>=0?aow_ruleset_find_item(&s->rules,id):NULL;
        char item[48]="Empty";
        if (id>=0) {
            snprintf(item,sizeof item,"#%d",id);
            if (def && def->name) snprintf(item,sizeof item,"%s",def->name);
            else if (def) for (size_t j=0;j<s->rules.item_count;j++) {
                if (s->rules.items[j].id==id && s->rules.items[j].name) {
                    snprintf(item,sizeof item,"%s",s->rules.items[j].name);
                    break;
                }
            }
        }
        snprintf(buf,sizeof buf,"%s%s%s%s",n==(gear?slot:bag)?"* ":"",
                 gear?slots[n]:"",gear?"  ":"",item);
        int cols=gear?2:4;
        int cell_w=(right-16)/cols;
        aow_rect_t cell={rx+8+(n%cols)*cell_w,rtop+(gear?0:section_h)+26+(n/cols)*row_h,cell_w-3,row_h-4};
        if (aow_ui_button(u,cell," ")) {
            if (gear) s->hero.tab=slot=n;
            else s->hero.scroll=bag=n;
        }
        int icon_h=cell.h-6, icon_w=icon_h*41/42;
        if (icon_w>cell.w/3) { icon_w=cell.w/3; icon_h=icon_w*42/41; }
        int offset=0;
        if (id>=0 && icon_w>0 && icon_h>0) {
            aow_ui_asset_id_t aid=gear?gear_icons[n]:bag_icons[(unsigned)id%7];
            uint32_t islot=(uint32_t)id;
            if (def) {
                switch (def->slot) {
                case AOW_ITEM_HEAD:   aid=AOW_UI_ASSET_ITEM_HEAD; break;
                case AOW_ITEM_BODY:   aid=AOW_UI_ASSET_ITEM_BODY; break;
                case AOW_ITEM_WEAPON: aid=AOW_UI_ASSET_ITEM_ATTACK; break;
                case AOW_ITEM_SHIELD: aid=AOW_UI_ASSET_ITEM_DEFEND; break;
                case AOW_ITEM_RING:   aid=AOW_UI_ASSET_ITEM_RINGS; break;
                case AOW_ITEM_SCROLL: aid=AOW_UI_ASSET_ITEM_SCROLL; break;
                case AOW_ITEM_USABLE: aid=AOW_UI_ASSET_ITEM_USE; break;
                default: break;
                }
                if (def->icon_index>=0) islot=(uint32_t)def->icon_index;
            }
            aow_ui_asset_t *icon=&s->assets[aid];
            if (icon->loaded && icon->library.slot_count)
                (void)aow_ui_draw_asset_slot(u,icon,islot%icon->library.slot_count,
                    (aow_rect_t){cell.x+3,cell.y+(cell.h-icon_h)/2,icon_w,icon_h});
            offset=icon_w+3;
        }
        aow_ui_draw_label(u,(aow_rect_t){cell.x+offset,cell.y,cell.w-offset,cell.h},buf,
                          (aow_color_t){246,235,201,255});
        if (def) {
            char tip[256];
            int bonuses[]={def->bonuses.attack,def->bonuses.defense,def->bonuses.damage,
                           def->bonuses.resistance,def->bonuses.hp,def->bonuses.mp};
            static const char *const bonus_names[]={"Att","Def","Dmg","Res","HP","MP"};
            size_t used=(size_t)snprintf(tip,sizeof tip,"%s",def->name?def->name:item);
            if (used>=sizeof tip) used=sizeof tip-1;
            bool first=true;
            for (int j=0;j<6 && used<sizeof tip-1;j++) if (bonuses[j]) {
                int written=snprintf(tip+used,sizeof tip-used,"%s%+d %s",
                                     first?": ":" ",bonuses[j],bonus_names[j]);
                if (written<0) break;
                if ((size_t)written>=sizeof tip-used) { used=sizeof tip-1; break; }
                used+=(size_t)written;
                first=false;
            }
            aow_ui_tooltip(u,cell,tip);
        }
    }
    if (detail_button(page,10,0,3,"Equip") && hero->backpack[bag]>=0)
        detail_command(s,AOW_CMD_HERO_EQUIP_ITEM,hero->unit_id,0,hero->backpack[bag],slot);
    if (detail_button(page,10,1,3,"Unequip") && hero->equipment[slot]>=0)
        detail_command(s,AOW_CMD_HERO_EQUIP_ITEM,hero->unit_id,0,-1,slot);
    if (detail_button(page,10,2,3,"Use") && hero->backpack[bag]>=0)
        detail_command(s,AOW_CMD_HERO_USE_ITEM,hero->unit_id,0,hero->backpack[bag],bag);
    }
    detail_back(s,page);
}

void aow_ui_hero_update(aow_ui_session_t *s) { do_hero(s,false); }
void aow_ui_hero_render(aow_ui_session_t *s) { do_hero(s,true); }

static void do_hotseat_handover(aow_ui_session_t *s, bool draw)
{
    if (!s || !s->has_sim) return;
    detail_page_t page=detail_begin(s,draw,AOW_UI_ASSET_WMBACKG);
    const char *name="Player";
    for (size_t i=0;i<s->sim.player_count;i++) {
        const aow_sim_player_t *p=&s->sim.players[i];
        if (p->id==s->handover.incoming_player && p->name) { name=p->name; break; }
    }
    char buf[192];
    snprintf(buf,sizeof buf,"Turn %" PRIu32 "   Pass control to %s",s->handover.turn_number,name);
    aow_ui_draw_banner(page.ui,detail_area(page,4,2,0,1),buf);
    if (detail_button(page,7,1,3,"Begin Turn") &&
        aow_hotseat_accept(&s->handover,s->handover.incoming_player))
        aow_ui_session_set_screen(s,AOW_SCREEN_STRATEGIC);
}

void aow_ui_hotseat_handover_update(aow_ui_session_t *s) { do_hotseat_handover(s,false); }
void aow_ui_hotseat_handover_render(aow_ui_session_t *s) { do_hotseat_handover(s,true); }
