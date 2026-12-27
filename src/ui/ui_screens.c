/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui/aow_ui.h"
#include "platform/aow_platform.h"
#include <SDL.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef aow_ui_session_t Session;
typedef struct {
    Session *s;
    aow_ui_ctx_t *ui;
    int x, y, width, step;
} Page;

static void copy_string(char *dst, size_t cap, const char *src)
{
    snprintf(dst, cap, "%s", src ? src : "");
}

static void notice(Session *s, const char *msg)
{
    copy_string(s->status, sizeof s->status, aow_ui_tr(s, msg));
    s->status_until_ms = aow_time_ms() + 4000;
}

static aow_rect_t area(Page p, int col, int row, int width, int height)
{
    return (aow_rect_t){p.x + p.width * col / 12, p.y + row * p.step,
                         p.width * width / 12 - 4, height * p.step - 3};
}

static Page scene_page(Session *s, bool draw, const char *title, aow_ui_asset_id_t asset, int slot)
{
    aow_ui_ctx_t *u = &s->ui;
    u->drawing = draw;
    u->interactive = !draw;
    u->item_count = 0;
    int w = (int)s->renderer.framebuffer.width, h = (int)s->renderer.framebuffer.height;
    if (!w) w = s->config.width ? (int)s->config.width : 800;
    if (!h) h = s->config.height ? (int)s->config.height : 600;
    int width = aow_ui_scaled(u, 860);
    if (width > w - 24) width = w - 24;
    Page p = {s, u, (w-width)/2, 6, width, (h-12)/13};
    aow_rect_t full = {0,0,w,h};
    if (asset == AOW_UI_ASSET_WMBACKG)
        aow_ui_draw_backdrop(u, &s->assets[asset], full);
    else if (draw && !aow_ui_draw_asset_slot(u, &s->assets[asset], (uint32_t)slot, full) &&
        !aow_ui_draw_asset_slot(u, &s->assets[asset], 0, full))
        aow_ui_draw_backdrop(u, &s->assets[AOW_UI_ASSET_WMBACKG], full);
    aow_ui_draw_panel(u, area(p,0,0,12,13), (aow_color_t){25,28,34,asset == AOW_UI_ASSET_WMBACKG ? 235 : 180});
    aow_ui_draw_stone_frame(u, &s->assets[AOW_UI_ASSET_GENERICF], area(p,0,0,12,13), false);
    aow_ui_draw_banner(u, area(p,0,0,12,1), aow_ui_tr(s,title));
    if (draw && s->status_until_ms > aow_time_ms())
        aow_ui_draw_label(u, area(p,0,12,9,1), s->status, (aow_color_t){255,220,140,255});
    return p;
}

static Page page(Session *s, bool draw, const char *title)
{
    return scene_page(s, draw, title, AOW_UI_ASSET_WMBACKG, 0);
}

static Page title_page(Session *s, bool draw, const char *title)
{
    aow_ui_ctx_t *u = &s->ui;
    u->drawing = draw;
    u->interactive = !draw;
    u->item_count = 0;
    int w = (int)s->renderer.framebuffer.width, h = (int)s->renderer.framebuffer.height;
    if (!w) w = s->config.width ? (int)s->config.width : 800;
    if (!h) h = s->config.height ? (int)s->config.height : 600;
    int width = aow_ui_scaled(u, 420);
    if (width > w - 24) width = w - 24;
    Page p = {s, u, (w-width)/2, 6, width, (h-12)/13};
    aow_ui_draw_backdrop(u, &s->assets[AOW_UI_ASSET_WMBACKG], (aow_rect_t){0,0,w,h});
    aow_ui_draw_panel(u, area(p,0,0,12,13), (aow_color_t){25,28,34,190});
    aow_ui_draw_banner(u, area(p,0,0,12,1), aow_ui_tr(s,title));
    if (draw && s->status_until_ms > aow_time_ms())
        aow_ui_draw_label(u, area(p,0,12,9,1), s->status, (aow_color_t){255,220,140,255});
    return p;
}

static void label(Page p, int x, int y, int w, const char *str)
{
    aow_ui_draw_label(p.ui, area(p,x,y,w,1), str, (aow_color_t){246,235,201,255});
}

static bool button(Page p, int x, int y, int w, const char *str)
{
    return aow_ui_button(p.ui, area(p,x,y,w,1), aow_ui_tr(p.s,str));
}

static bool slide(Page p, int x, int y, const char *str, int *v, int lo, int hi)
{
    return aow_ui_slider(p.ui, area(p,x,y,6,1), aow_ui_tr(p.s,str), v, lo, hi);
}

static bool check(Page p, int x, int y, const char *str, bool *v)
{
    return aow_ui_checkbox(p.ui, area(p,x,y,6,1), aow_ui_tr(p.s,str), v);
}

static void back(Page p)
{
    if (button(p,9,12,3,"Back") || (p.ui->interactive && p.ui->cancel)) {
        if (p.ui->interactive) aow_ui_session_play_ui_sfx(p.s,"Sfx/Int/Btn2.WAV");
        p.ui->cancel = false;
        aow_ui_session_set_screen(p.s,AOW_SCREEN_TITLE);
    }
}

static void do_title(Session *s, bool draw)
{
    if (s->assets[AOW_UI_ASSET_TITLE].loaded) {
        aow_ui_ctx_t *u = &s->ui;
        int w = (int)s->renderer.framebuffer.width, h = (int)s->renderer.framebuffer.height;
        if (!w) w = s->config.width ? (int)s->config.width : 800;
        if (!h) h = s->config.height ? (int)s->config.height : 600;
        u->drawing = draw;
        u->interactive = !draw;
        u->item_count = 0;
        int logo_h = h * 175 / 480, logo_w = logo_h * 331 / 175;
        if (draw) {
            aow_renderer_fill_rect(&s->renderer, (aow_rect_t){0,0,w,h}, (aow_color_t){0,0,0,255});
            int pano_h = (int)((int64_t)h * 432 / 480);
            int crop_w = (int)((int64_t)432 * w / (pano_h > 0 ? pano_h : 1));
            if (crop_w > 1514) crop_w = 1514;
            int max_x = 1514 - crop_w;
            int pan_x = max_x > 0 ? (int)((s->frame_count * 1) % (uint64_t)(max_x * 2 + 1)) : 0;
            if (pan_x > max_x) pan_x = max_x * 2 - pan_x;
            if (s->frame_count <= 10) pan_x = max_x / 3;
            aow_ui_draw_asset_slot_crop(u, &s->assets[AOW_UI_ASSET_TITLE], 0,
                (aow_rect_t){pan_x,0,crop_w,432}, (aow_rect_t){0,0,w,pano_h});
            aow_ui_draw_asset_slot(u, &s->assets[AOW_UI_ASSET_TITLE], 1,
                (aow_rect_t){(w-logo_w)/2,h*10/480,logo_w,logo_h});
            const aow_ilb_t *font = s->assets[AOW_UI_ASSET_FONT_SMALL].loaded ? &s->assets[AOW_UI_ASSET_FONT_SMALL].library : NULL;
            const char *ver = "Version: 1.36.0053";
            int vx = w - aow_ui_measure_text(u, font, ver) - 16;
            aow_ui_draw_text_shadowed(u, font, vx < 0 ? 0 : vx, h-22, ver, (aow_color_t){200,195,165,255});
            if (s->status_until_ms > aow_time_ms())
                aow_ui_draw_text(u, 8, h-22, s->status, (aow_color_t){255,220,140,255});
        }
        static const char *const orb_names[] = {"Scenario","Campaign","Random Map","Load Game","Quit"};
        static const aow_ui_screen_t orb_screens[] = {AOW_SCREEN_SCENARIO,AOW_SCREEN_CAMPAIGN,
            AOW_SCREEN_RMG_SETUP,AOW_SCREEN_TITLE,AOW_SCREEN_TITLE};
        int orb_h = h * 125 / 480, orb_w = orb_h * 82 / 125;
        int margin = w / 10;
        if (orb_w > (w - 2 * margin) / 5) {
            orb_w = (w - 2 * margin) / 5;
            orb_h = orb_w * 125 / 82;
        }
        int orb_y = h - orb_h - h * 18 / 480;
        for (int i = 0; i < 5; ++i) {
            aow_rect_t orb = {margin + i * (w - 2 * margin - orb_w) / 4,orb_y,orb_w,orb_h};
            bool hovered = u->mouse_valid && u->mouse_x >= orb.x && u->mouse_x < orb.x+orb.w &&
                u->mouse_y >= orb.y && u->mouse_y < orb.y+orb.h;
            u->drawing = false;
            bool hit = aow_ui_button(u, orb, "");
            u->drawing = draw;
            if (draw) {
                uint32_t slot = (uint32_t)(10+i*3+(hovered ? (u->down ? 2 : 1) : 0));
                if (!aow_ui_draw_asset_slot(u, &s->assets[AOW_UI_ASSET_TITLE], slot, orb)) {
                    aow_ui_draw_panel(u, orb, (aow_color_t){68,76,56,255});
                    aow_ui_draw_label(u, orb, aow_ui_tr(s,orb_names[i]), (aow_color_t){246,235,201,255});
                }
                if (hovered) {
                    const aow_ilb_t *saved = u->font;
                    if (s->assets[AOW_UI_ASSET_FONT_GOLD].loaded)
                        u->font = &s->assets[AOW_UI_ASSET_FONT_GOLD].library;
                    else if (s->assets[AOW_UI_ASSET_FONT_BOLD].loaded)
                        u->font = &s->assets[AOW_UI_ASSET_FONT_BOLD].library;
                    int label_w = orb.w + 80, label_h = h < 22 ? h : 22;
                    if (label_w > w - 8) label_w = w > 8 ? w - 8 : 0;
                    int label_x = orb.x + (orb.w - label_w) / 2;
                    if (label_x < 4) label_x = 4;
                    if (label_x + label_w > w - 4) label_x = w - 4 - label_w;
                    int label_y = orb.y + orb.h - h * 6 / 480;
                    if (label_y > h - label_h) label_y = h - label_h;
                    if (label_y < 0) label_y = 0;
                    aow_ui_draw_label(u, (aow_rect_t){label_x,label_y,label_w,label_h},
                        aow_ui_tr(s,orb_names[i]), (aow_color_t){255,255,255,255});
                    u->font = saved;
                }
            }
            if (hit) {
                if (!draw) aow_ui_session_play_ui_sfx(s,"Sfx/Int/Btn1.WAV");
                if (i == 3) {
                    if (!aow_ui_session_quickload(s)) notice(s,"Cannot load saved game");
                } else if (i == 4) s->quit_requested = true;
                else aow_ui_session_set_screen(s,orb_screens[i]);
                return;
            }
        }
        static const char *const extra_names[] = {"Multiplayer","Editor","Mods","Settings","NG+","Hall of Fame"};
        static const aow_ui_screen_t extra_screens[] = {AOW_SCREEN_MP_LOBBY,AOW_SCREEN_EDITOR,
            AOW_SCREEN_MOD_MANAGER,AOW_SCREEN_SETTINGS,AOW_SCREEN_NGPLUS_SETUP,AOW_SCREEN_HALL_OF_FAME};
        for (int i = 0; i < 6; ++i) {
            aow_rect_t r = {w-96,8+i*22,88,20};
            bool hot = !u->modal_open && u->mouse_valid && u->mouse_x >= r.x &&
                u->mouse_x < r.x+r.w && u->mouse_y >= r.y && u->mouse_y < r.y+r.h;
            u->drawing = false;
            bool hit = aow_ui_button(u, r, "");
            u->drawing = draw;
            if (draw) {
                aow_soft_fill_rect(&s->renderer.framebuffer, r, (aow_color_t){28,34,24,hot ? 235 : 185});
                aow_soft_stroke_rect(&s->renderer.framebuffer, r,
                    hot ? (aow_color_t){196,178,112,240} : (aow_color_t){112,102,68,200});
                const aow_ilb_t *saved = u->font;
                if (s->assets[AOW_UI_ASSET_FONT_SMALL].loaded)
                    u->font = &s->assets[AOW_UI_ASSET_FONT_SMALL].library;
                aow_ui_draw_label(u, r, aow_ui_tr(s,extra_names[i]), (aow_color_t){230,220,185,255});
                u->font = saved;
            }
            if (hit) {
                aow_ui_session_play_ui_sfx(s,"Sfx/Int/Btn1.WAV");
                aow_ui_session_set_screen(s,extra_screens[i]);
                return;
            }
        }
        return;
    }
    Page p = title_page(s,draw,"Age of Wonders");
    static const char *const names[] = {"Campaign","Scenarios","Random Map","Endless Realm (NG+)",
        "Multiplayer","Load Game","Scenario & Rules Editor","Mod Manager","Settings","Quit"};
    static const aow_ui_screen_t screens[] = {AOW_SCREEN_CAMPAIGN,AOW_SCREEN_SCENARIO,
        AOW_SCREEN_RMG_SETUP,AOW_SCREEN_NGPLUS_SETUP,AOW_SCREEN_MP_LOBBY,AOW_SCREEN_TITLE,
        AOW_SCREEN_EDITOR,AOW_SCREEN_MOD_MANAGER,AOW_SCREEN_SETTINGS,AOW_SCREEN_TITLE};
    for (int i = 0; i < 10; ++i) {
        if (!button(p,2,i+1,8,names[i])) continue;
        if (!draw && (i==0 || i==1 || i==2 || i==5 || i==9))
            aow_ui_session_play_ui_sfx(s,"Sfx/Int/Btn1.WAV");
        if (i == 5) {
            if (!aow_ui_session_quickload(s)) notice(s,"Cannot load saved game");
        } else if (i == 9) s->quit_requested = true;
        else aow_ui_session_set_screen(s,screens[i]);
        return;
    }
}

static bool read_asset(Session *s, const char *path, uint8_t **data, size_t *size)
{
    return s->vfs && aow_vfs_read_file(s->vfs,path,0,data,size,NULL);
}

static void scan_campaigns(Session *s)
{
    static const char *const paths[2][3] = {
        {"Keepers.CAM","Scenario/Campaign/Keepers.CAM","Campaign/Keepers.CAM"},
        {"Storm.CAM","Scenario/Campaign/Storm.CAM","Campaign/Storm.CAM"}};
    aow_ui_campaign_state_t *c = &s->campaign_ui;
    for (int i = 0; i < 2; ++i) {
        aow_ui_campaign_entry_t *e = &c->entries[i];
        for (int j = 0; j < 3; ++j) {
            uint8_t *data;
            size_t size;
            if (!read_asset(s,paths[i][j],&data,&size)) continue;
            e->loaded = aow_campaign_load_cam_memory(data,size,&e->data);
            aow_free(data);
            if (e->loaded) {
                e->path = paths[i][j];
                e->data.current_node_id = e->data.starting_node_id;
                break;
            }
        }
    }
    c->selected = !c->entries[0].loaded && c->entries[1].loaded;
    c->scanned = true;
}

static void load_campaign_briefing(Session *s, aow_ui_campaign_state_t *c,
                                   const aow_campaign_node_t *node)
{
    int node_id = node ? node->node_id : -1;
    if (c->briefing_campaign == c->selected + 1 && c->briefing_node_id == node_id) return;
    if (c->has_briefing_map) {
        aow_map_free(&c->briefing_map);
        c->briefing_map = (aow_map_t){0};
        c->has_briefing_map = false;
    }
    c->briefing_campaign = c->selected + 1;
    c->briefing_node_id = node_id;
    if (!node || !node->scenario_filename || !node->scenario_filename[0] || !s->vfs) return;
    static const char *const dirs[] = {"", "Scenario/Campaign/", "Campaign/", "Scenario/"};
    for (int i = 0; i < 4; ++i) {
        char path[1024];
        uint8_t *data = NULL;
        size_t size = 0;
        if (snprintf(path, sizeof path, "%s%s", dirs[i], node->scenario_filename) >= (int)sizeof path)
            continue;
        if (!read_asset(s, path, &data, &size)) continue;
        c->has_briefing_map = aow_map_load_hsm_memory(data, size, &c->briefing_map);
        aow_free(data);
        if (c->has_briefing_map) break;
    }
}

static void briefing_lines(aow_ui_ctx_t *ui, aow_rect_t r, const char *str, int *line,
                           int scroll, int max_lines, int step, aow_color_t color)
{
    if (!str || !*str) return;
    int chars = (r.w - 10) / aow_ui_scaled(ui, 8);
    if (chars < 1) return;
    while (*str) {
        size_t n = strcspn(str, "\r\n");
        if (n > (size_t)chars) {
            n = (size_t)chars;
            while (n && str[n] != ' ') --n;
            if (!n) n = (size_t)chars;
        }
        if (*line >= scroll && *line < scroll + max_lines) {
            char buf[512];
            snprintf(buf, sizeof buf, "%.*s", (int)n, str);
            aow_ui_draw_label(ui, (aow_rect_t){r.x, r.y + (*line - scroll) * step, r.w, step},
                              buf, color);
        }
        str += n;
        str += strspn(str, " \r\n");
        ++(*line);
    }
}

static void briefing(Page p, const aow_campaign_t *cam, const aow_campaign_node_t *node,
                     const aow_map_t *scen, bool has_scen, int faction_index, int *scroll)
{
    aow_rect_t r = area(p, 8, 3, 4, 7);
    aow_ui_draw_panel(p.ui, r, (aow_color_t){35, 29, 25, 220});
    aow_ui_draw_stone_frame(p.ui, &p.s->assets[AOW_UI_ASSET_GENERICF], r, false);
    r.x += 8; r.y += 8; r.w -= 16; r.h -= 16;
    int step = aow_ui_scaled(p.ui, 18);
    if (step < 12) step = 12;
    int max_lines = r.h / step;
    if (max_lines < 1) return;
    if (p.ui->interactive && p.ui->mouse_valid && p.ui->mouse_x >= r.x &&
        p.ui->mouse_x < r.x + r.w && p.ui->mouse_y >= r.y && p.ui->mouse_y < r.y + r.h) {
        if (p.ui->wheel > 0 && *scroll) --*scroll;
        if (p.ui->wheel < 0) ++*scroll;
        p.ui->wheel = 0;
    }
    int line = 0;
    char tmp[256];
    aow_color_t head_ink = {248, 224, 152, 255};
    aow_color_t body_ink = {240, 227, 198, 255};
    static const char *const diff_names[] = {"Easy", "Normal", "Hard"};
    const char *diff = (unsigned)cam->difficulty < 3u ? diff_names[cam->difficulty] : "Normal";
    const char *faction = faction_index ? "Cult of Storms" : "Keepers";
    if (node) {
        const char *tag = node->is_victory_ending ? " [Victory]" :
                          node->is_defeat_ending ? " [Defeat]" : "";
        const char *ntitle = node->title && node->title[0] ? node->title :
                             node->scenario_filename && node->scenario_filename[0] ? node->scenario_filename : "Ending";
        if (node->act_stage)
            snprintf(tmp, sizeof tmp, "Act %u: %s%s", (unsigned)node->act_stage, ntitle, tag);
        else
            snprintf(tmp, sizeof tmp, "%s%s", ntitle, tag);
        briefing_lines(p.ui, r, tmp, &line, *scroll, max_lines, step, head_ink);
    }
    snprintf(tmp, sizeof tmp, "%s - %s", faction, diff);
    briefing_lines(p.ui, r, tmp, &line, *scroll, max_lines, step, body_ink);
    if (node && node->rival_status && node->rival_status[0]) {
        snprintf(tmp, sizeof tmp, "Rival: %s", node->rival_status);
        briefing_lines(p.ui, r, tmp, &line, *scroll, max_lines, step, body_ink);
    }
    if (has_scen && scen) {
        if (scen->title && scen->title[0]) {
            snprintf(tmp, sizeof tmp, "Map: %s", scen->title);
            briefing_lines(p.ui, r, tmp, &line, *scroll, max_lines, step, head_ink);
        }
        snprintf(tmp, sizeof tmp, "%ux%u, %uL, %zu players",
                 (unsigned)scen->map_width, (unsigned)scen->map_height,
                 (unsigned)scen->level_count, scen->player_count);
        briefing_lines(p.ui, r, tmp, &line, *scroll, max_lines, step, body_ink);
        int32_t pts = scen->transfer_points > 0 ? scen->transfer_points : cam->transfer_points;
        if (pts > 0 || scen->max_hero_level > 0) {
            snprintf(tmp, sizeof tmp, "Carryover: %d pts, Hero Lv%d",
                     pts > 0 ? pts : 0, scen->max_hero_level > 0 ? scen->max_hero_level : 0);
            briefing_lines(p.ui, r, tmp, &line, *scroll, max_lines, step, body_ink);
        }
        briefing_lines(p.ui, r,
                       scen->description && scen->description[0] ? scen->description : cam->description,
                       &line, *scroll, max_lines, step, body_ink);
    } else {
        briefing_lines(p.ui, r, cam->description, &line, *scroll, max_lines, step, body_ink);
    }
    if (p.ui->interactive && *scroll > (line > max_lines ? line - max_lines : 0))
        *scroll = line > max_lines ? line - max_lines : 0;
}

static void campaign_map(Page p, aow_rect_t map, aow_campaign_t *cam)
{
    if (!cam->node_count || map.w < 24 || map.h < 24) return;
    int32_t minx = cam->nodes[0].map_x, maxx = minx, miny = cam->nodes[0].map_y, maxy = miny;
    int x[AOW_CAM_MAX_NODES], y[AOW_CAM_MAX_NODES];
    size_t count = cam->node_count < AOW_CAM_MAX_NODES ? cam->node_count : AOW_CAM_MAX_NODES;
    for (size_t i = 1; i < count; ++i) {
        if (cam->nodes[i].map_x < minx) minx = cam->nodes[i].map_x;
        if (cam->nodes[i].map_x > maxx) maxx = cam->nodes[i].map_x;
        if (cam->nodes[i].map_y < miny) miny = cam->nodes[i].map_y;
        if (cam->nodes[i].map_y > maxy) maxy = cam->nodes[i].map_y;
    }
    for (size_t i = 0; i < count; ++i) {
        x[i] = map.x + 12 + (maxx == minx ? (map.w - 24) / 2 :
            (int)(((int64_t)cam->nodes[i].map_x - minx) * (map.w - 24) / ((int64_t)maxx - minx)));
        y[i] = map.y + 12 + (maxy == miny ? (map.h - 24) / 2 :
            (int)(((int64_t)cam->nodes[i].map_y - miny) * (map.h - 24) / ((int64_t)maxy - miny)));
    }
    if (p.ui->drawing && p.ui->renderer) {
        for (size_t i = 0; i < count; ++i) for (size_t j = 0; j < count; ++j) {
            bool edge = cam->nodes[i].next_on_victory == cam->nodes[j].node_id;
            for (size_t k = 0; k < cam->nodes[i].branch_count && k < AOW_CAM_MAX_BRANCHES; ++k)
                if (cam->nodes[i].branch_targets[k] == cam->nodes[j].node_id) edge = true;
            if (edge) aow_soft_line(&p.ui->renderer->framebuffer,x[i],y[i],x[j],y[j],(aow_color_t){184,153,95,255});
        }
        p.ui->renderer->sw_dirty = true;
    }
    const aow_campaign_node_t *current = aow_campaign_find_node(cam, cam->current_node_id);
    size_t selected_idx = count;
    for (size_t i = 0; i < count; ++i) {
        bool visited = false, reachable = cam->nodes[i].node_id == cam->starting_node_id;
        for (size_t j = 0; j < cam->visited_count; ++j) if (cam->visited_node_ids[j] == cam->nodes[i].node_id) visited = true;
        if (current) {
            if (current->next_on_victory == cam->nodes[i].node_id) reachable = true;
            for (size_t j = 0; j < current->branch_count && j < AOW_CAM_MAX_BRANCHES; ++j)
                if (current->branch_targets[j] == cam->nodes[i].node_id) reachable = true;
        }
        bool selected = cam->current_node_id == cam->nodes[i].node_id;
        if (selected) { selected_idx = i; continue; }
        aow_color_t color = visited ? (aow_color_t){230,185,55,255} :
            reachable ? (aow_color_t){105,200,100,255} : (aow_color_t){75,70,65,255};
        aow_rect_t marker = {x[i]-5,y[i]-5,11,11};
        aow_ui_draw_panel(p.ui,marker,color);
    }
    if (selected_idx < count) {
        aow_rect_t marker = {x[selected_idx]-5,y[selected_idx]-5,11,11};
        aow_ui_draw_panel(p.ui,marker,(aow_color_t){255,245,(uint8_t)(150 + (aow_time_ms()/400 % 2)*80),255});
    }
    if (p.ui->interactive && !p.ui->modal_open && p.ui->clicked) {
        size_t hits[AOW_CAM_MAX_NODES], hit_count = 0, pick = 0;
        for (size_t i = 0; i < count; ++i) {
            aow_rect_t marker = {x[i]-5,y[i]-5,11,11};
            if (p.ui->click_x >= marker.x && p.ui->click_x < marker.x+marker.w &&
                p.ui->click_y >= marker.y && p.ui->click_y < marker.y+marker.h)
                hits[hit_count++] = i;
        }
        if (hit_count) {
            for (size_t h = 0; h < hit_count; ++h) {
                if (cam->nodes[hits[h]].node_id == cam->current_node_id) {
                    pick = (h + 1) % hit_count;
                    break;
                }
            }
            cam->current_node_id = cam->nodes[hits[pick]].node_id;
            p.ui->clicked = false;
        }
    }
}

static void do_campaign(Session *s, bool draw)
{
    aow_ui_campaign_state_t *c = &s->campaign_ui;
    if (!draw && !c->scanned) scan_campaigns(s);
    Page p = scene_page(s,draw,"Campaign",AOW_UI_ASSET_FACTIONS,c->selected ? 2 : 1);
    aow_rect_t crest = area(p,5,2,2,1);
    (void)aow_ui_draw_asset_slot(p.ui,&s->assets[AOW_UI_ASSET_FACTIONS],c->selected ? 4 : 3,crest);
    aow_rect_t map = area(p,4,3,4,7);
    (void)aow_ui_draw_asset_slot(p.ui,&s->assets[c->selected ? AOW_UI_ASSET_UCMAP : AOW_UI_ASSET_FSMAP],0,map);
    aow_ui_draw_stone_frame(p.ui,&s->assets[AOW_UI_ASSET_GENERICF],map,false);
    for (int i = 0; i < 2; ++i) {
        const char *name = c->entries[i].data.title;
        if (button(p,6*i,1,6,name ? name : i ? "Storm" : "Keepers")) {
            c->selected = i;
            c->node_scroll = c->briefing_scroll = 0;
        }
    }
    aow_ui_campaign_entry_t *e = &c->entries[c->selected];
    aow_campaign_t *cam = &e->data;
    if (e->loaded) {
        campaign_map(p,map,cam);
        label(p,8,2,4,cam->title ? cam->title : e->path);
        const aow_campaign_node_t *selected_node = aow_campaign_find_node(cam,cam->current_node_id);
        if (!draw) load_campaign_briefing(s,c,selected_node);
        briefing(p,cam,selected_node,&c->briefing_map,c->has_briefing_map,c->selected,&c->briefing_scroll);
        aow_ui_list_begin(p.ui,area(p,0,2,4,8),(int)cam->node_count,&c->node_scroll);
        for (size_t i = 0; i < cam->node_count; ++i) {
            aow_campaign_node_t *node = &cam->nodes[i];
            const char *name = node->title ? node->title : node->scenario_filename;
            if (aow_ui_list_item(p.ui,(int)i,name ? name : "Ending",cam->current_node_id == node->node_id)) {
                if (cam->current_node_id != node->node_id) c->briefing_scroll = 0;
                cam->current_node_id = node->node_id;
            }
        }
        selected_node = aow_campaign_find_node(cam,cam->current_node_id);
        const char *file = selected_node ? selected_node->scenario_filename : NULL;
        if (button(p,0,10,6,"Launch Scenario")) {
            bool ok = false;
            if (cam->current_node_id == cam->starting_node_id) {
                ok = aow_ui_session_start_campaign(s,e->path);
                if (ok) {
                    char *name = aow_strdup(e->path);
                    if (name) {
                        aow_free(s->campaign.filename);
                        s->campaign.filename = name;
                    }
                    if (s->has_sim && s->sim.campaign.active) {
                        char *sim_name = aow_strdup(e->path);
                        if (sim_name) {
                            aow_free(s->sim.campaign.filename);
                            s->sim.campaign.filename = sim_name;
                        }
                    }
                }
            } else if (file) {
                const char *dirs[] = {"","Scenario/Campaign/","Campaign/","Scenario/"};
                for (int i = 0; i < 4 && !ok; ++i) {
                    char path[1024];
                    if (snprintf(path,sizeof path,"%s%s",dirs[i],file) < (int)sizeof path &&
                        aow_vfs_exists(s->vfs,path)) ok = aow_ui_session_start_scenario_vfs(s,path);
                }
                if (ok && s->has_sim) {
                    if (s->campaign.active && s->campaign.filename && e->path &&
                        SDL_strcasecmp(s->campaign.filename,e->path) == 0) {
                        (void)aow_ui_session_sync_campaign_to_sim(s);
                        if (s->sim.campaign.active)
                            s->sim.campaign.campaign.current_node_id = cam->current_node_id;
                    } else if (aow_campaign_session_init(&s->campaign, cam)) {
                        s->campaign.filename = e->path ? aow_strdup(e->path) : NULL;
                        s->campaign.campaign.current_node_id = cam->current_node_id;
                        (void)aow_ui_session_sync_campaign_to_sim(s);
                    }
                }
            }
            if (!ok) notice(s,"Scenario unavailable");
            return;
        }
        const aow_campaign_session_t *active = (s->has_sim && s->sim.campaign.active) ?
            &s->sim.campaign : &s->campaign;
        bool matches_active = active->active && active->filename && e->path &&
            SDL_strcasecmp(active->filename, e->path) == 0;
        if (matches_active && (active->transfer_points > 0 ||
            active->selected_hero_count || active->selected_item_count)) {
            char summary[128];
            snprintf(summary,sizeof summary,"Carryover: %zu heroes, %zu items, %d/%d pts",
                     active->selected_hero_count,active->selected_item_count,
                     active->transfer_points_spent,active->transfer_points);
            label(p,0,11,12,summary);
        }
    } else label(p,0,2,12,"Campaign unavailable");
    back(p);
}

static void preview(Session *s, int i)
{
    aow_ui_scenario_state_t *b = &s->scenario;
    if (b->has_preview) aow_map_free(&b->preview);
    b->preview = (aow_map_t){0};
    b->selected = i;
    b->has_preview = false;
    uint8_t *data;
    size_t size;
    if (read_asset(s,b->files.items[i].path,&data,&size)) {
        b->has_preview = aow_map_load_hsm_memory(data,size,&b->preview);
        aow_free(data);
    }
}

static void scan_maps(Session *s)
{
    aow_ui_scenario_state_t *b = &s->scenario;
    b->scanned = true;
    const char *roots[] = {"Scenario","Mods"};
    for (int j = 0; s->vfs && j < 2; ++j) {
        aow_vfs_list_t list = {0};
        if (!aow_vfs_list(s->vfs,roots[j],&list)) continue;
        size_t total = b->files.count + list.count;
        aow_vfs_stat_t *items = total ? aow_realloc(b->files.items,total*sizeof *items) : NULL;
        if (items) {
            b->files.items = items;
            for (size_t i = 0; i < list.count; ++i) {
                const char *ext = strrchr(list.items[i].path,'.');
                if (!ext || SDL_strcasecmp(ext,".hsm")) continue;
                items[b->files.count++] = list.items[i];
                list.items[i].path = NULL;
            }
        }
        aow_vfs_list_free(&list);
    }
    if (b->files.count) preview(s,0);
}

static void do_scenario(Session *s, bool draw)
{
    Page p = scene_page(s,draw,"Scenarios",AOW_UI_ASSET_LSETUP,0);
    aow_ui_scenario_state_t *b = &s->scenario;
    if (!draw && !b->scanned) scan_maps(s);
    aow_ui_list_begin(p.ui,area(p,0,1,6,10),(int)b->files.count,&b->scroll);
    for (int i = 0; i < (int)b->files.count; ++i) {
        const char *path = b->files.items[i].path, *base = strrchr(path,'/');
        if (aow_ui_list_item(p.ui,i,base ? base+1 : path,b->selected == i)) preview(s,i);
    }
    aow_rect_t card = area(p,6,1,6,9);
    aow_ui_draw_panel(p.ui,card,(aow_color_t){35,29,25,220});
    aow_ui_draw_stone_frame(p.ui,&s->assets[AOW_UI_ASSET_GENERICF],card,false);
    if (b->has_preview) {
        aow_map_t *m = &b->preview;
        char info[128];
        aow_rect_t line = {card.x+8,card.y+p.step,card.w-16,p.step-3};
        aow_color_t color = {246,235,201,255};
        if (m->title && m->title[0]) aow_ui_draw_label(p.ui,line,m->title,color);
        snprintf(info,sizeof info,"%d x %d, %d layers, %zu players",
                 m->map_width,m->map_height,m->level_count,m->player_count);
        line.y += p.step; aow_ui_draw_label(p.ui,line,info,color);
        line.y += p.step;
        if (m->author && m->author[0]) {
            snprintf(info,sizeof info,"Author: %s",m->author);
            aow_ui_draw_label(p.ui,line,info,color);
        }
        line.y += p.step;
        switch (m->victory_condition) {
        case AOW_VICTORY_CAPTURE_LOCATIONS: snprintf(info,sizeof info,"Victory: Capture sites"); break;
        case AOW_VICTORY_GOLD: snprintf(info,sizeof info,"Victory: Gold %d",m->victory_gold); break;
        case AOW_VICTORY_MANA: snprintf(info,sizeof info,"Victory: Mana %d",m->victory_mana); break;
        default: snprintf(info,sizeof info,"Victory: Defeat enemies"); break;
        }
        aow_ui_draw_label(p.ui,line,info,color);
        const char *desc = m->description;
        line.y += p.step;
        for (int row=0; desc && *desc && row<3; ++row, line.y+=p.step) {
            size_t n=0, last_space=0;
            while (*desc == ' ' || *desc == '\n' || *desc == '\r') ++desc;
            while (desc[n] && desc[n]!='\n' && desc[n]!='\r' && n+1<sizeof info) {
                info[n]=desc[n]; info[n+1]='\0';
                if (aow_ui_measure_text(p.ui,NULL,info)>line.w-2*aow_ui_scaled(p.ui,5)) break;
                if (desc[n]==' ') last_space=n;
                ++n;
            }
            if (desc[n] && desc[n]!=' ' && desc[n]!='\n' && desc[n]!='\r' && last_space) n=last_space;
            if (!n && *desc) n=1;
            memcpy(info,desc,n); info[n]='\0';
            aow_ui_draw_label(p.ui,line,info,color);
            desc+=n;
        }
    } else {
        aow_ui_draw_label(p.ui,(aow_rect_t){card.x+8,card.y+p.step,card.w-16,p.step-3},
                          b->files.count ? "Preview unavailable" : "No scenarios found",(aow_color_t){246,235,201,255});
    }
    if (b->files.count && button(p,6,10,6,"Launch")) {
        if (!aow_ui_session_start_scenario_vfs(s,b->files.items[b->selected].path))
            notice(s,"Cannot launch scenario");
        return;
    }
    back(p);
}

static void do_rmg(Session *s, bool draw)
{
    Page p = scene_page(s,draw,"Random Map Setup",AOW_UI_ASSET_LSETUP,0);
    aow_ui_rmg_state_t *u = &s->rmg;
    if (!u->initialized) { aow_rmg_config_defaults(&s->rmg_config); snprintf(u->seed,sizeof u->seed,"%" PRIu64,s->rmg_config.seed); u->initialized=true; }
    if (button(p,0,1,2,"General")) u->tab = 0;
    if (button(p,2,1,2,"World")) u->tab = 1;
    if (button(p,4,1,2,"Leader")) u->tab = 2;
    aow_rmg_config_t *c = &s->rmg_config;
    if (u->tab == 0) {
        aow_ui_text_field(p.ui,area(p,0,2,6,1),"Seed",u->seed,sizeof u->seed,false);
        int size = c->width == 40 ? 0 : c->width == 64 ? 1 : c->width == 96 ? 2 : 3;
        if (button(p,0,3,6,"Map Size")) { static const int sizes[]={40,64,96,128}; c->width=sizes[(size+1)%4]; c->height=c->width; }
        if (slide(p,0,4,"Layers",&c->num_layers,1,3)) {}
        if (slide(p,0,5,"Players",&c->num_players,2,12)) {}
        check(p,0,6,"Symmetric MP",&c->symmetric_mp); check(p,0,7,"Water",&c->allow_water_maps);
        slide(p,0,8,"Water %",&c->water_percent,0,60);
    } else if (u->tab == 1) {
        int climate[]={ (int)c->climate.temperate,(int)c->climate.frozen,(int)c->climate.desert,
                        (int)c->climate.tropical,(int)c->climate.wasteland,(int)c->climate.underground };
        static const char *const names[]={"Temperate","Frozen","Desert","Tropical","Wasteland","Underground"};
        for(int i=0;i<6;i++) slide(p,0,2+i,names[i],&climate[i],0,100);
        c->climate=(aow_rmg_climate_weights_t){(uint32_t)climate[0],(uint32_t)climate[1],(uint32_t)climate[2],
            (uint32_t)climate[3],(uint32_t)climate[4],(uint32_t)climate[5]};
        slide(p,6,2,"Magic Nodes",&c->magic_node_density,0,100); slide(p,6,3,"Neutral Sites",&c->neutral_site_density,0,100);
        slide(p,6,4,"Heroes/Items",&c->hero_item_density,0,100);
    } else {
        aow_ui_leader_custom_t *lc = &s->leader_custom;
        if (!lc->name[0]) {
            snprintf(lc->name, sizeof lc->name, "Wanderer");
            lc->alignment = 2;
            lc->spheres[0] = 0; lc->spheres[1] = 1; lc->spheres[2] = 4;
        }
        check(p,0,2,"Custom Leader",&lc->enabled);
        aow_ui_text_field(p.ui,area(p,0,3,6,1),"Name",lc->name,sizeof lc->name,false);
        static const char *const aligns[] = {"Pure Good","Good","Pure Neutral","Neutral","Evil","Pure Evil"};
        static const char *const spheres[] = {"Cosmos","Life","Death","Earth","Air","Fire","Water"};
        const char *race_names[16];
        int race_count = 0;
        for (size_t i = 0; i < s->rules.race_count && race_count < 16; ++i)
            race_names[race_count++] = s->rules.races[i].name ? s->rules.races[i].name : "Race";
        if (race_count > 0) {
            if (lc->race_index < 0 || lc->race_index >= race_count) lc->race_index = 0;
            (void)aow_ui_cycle(p.ui,area(p,0,4,6,1),"Race",&lc->race_index,race_names,race_count);
        }
        if (lc->alignment < 0 || lc->alignment >= 6) lc->alignment = 2;
        (void)aow_ui_cycle(p.ui,area(p,0,5,6,1),"Align",&lc->alignment,aligns,6);
        for (int i = 0; i < 3; ++i) {
            int sp = (int)(lc->spheres[i] % 7);
            char lbl[16];
            snprintf(lbl, sizeof lbl, "Sphere %d", i + 1);
            if (aow_ui_cycle(p.ui,area(p,0,6+i,6,1),lbl,&sp,spheres,7))
                lc->spheres[i] = (uint8_t)sp;
        }
        int32_t race_id = (race_count > 0 && lc->race_index < (int)s->rules.race_count) ?
            s->rules.races[lc->race_index].resource.id : 0;
        if (race_id < 0) race_id = 0;
        aow_rect_t portrait = area(p,7,2,2,4);
        aow_ui_draw_stone_frame(p.ui,&s->assets[AOW_UI_ASSET_GENERICF],portrait,false);
        if (draw) {
            const char *pk = aow_hex_renderer_ensure_sprite(&s->hex_renderer,"Images/Faces/R_Faces.ILB",(uint32_t)(race_id%12));
            if (!pk) pk = aow_hex_renderer_ensure_sprite(&s->hex_renderer,"Images/Faces/R_Faces.ILB",UINT32_MAX);
            aow_sprite_t *sp = pk ? aow_sprite_cache_get(&s->renderer.cache,pk) : NULL;
            if (sp) aow_renderer_draw_sprite(&s->renderer,sp,(aow_rect_t){portrait.x+4,portrait.y+4,portrait.w-8,portrait.h-8},(aow_color_t){255,255,255,255});
        }
        (void)aow_ui_draw_asset_slot(p.ui,&s->assets[AOW_UI_ASSET_SHIELDSM],(uint32_t)(26+race_id%13),area(p,9,2,2,3));
        label(p,7,6,4,lc->enabled ? "Applied on launch" : "Using map default");
    }
    if (button(p,6,10,3,"Generate & Play")) {
        char *end=NULL; errno=0; uint64_t seed=strtoull(u->seed,&end,0);
        if (!errno && end != u->seed && !*end) c->seed=seed;
        aow_rmg_config_sanitize(c);
        if (!aow_ui_session_start_rmg(s)) notice(s,"Cannot generate map");
        return;
    }
    back(p);
}

static void do_ngplus(Session *s, bool draw)
{
    Page p=page(s,draw,"Endless Realm"); aow_ui_ngplus_state_t *u=&s->ngplus;
    if (!u->initialized) { u->tier=1; u->modifiers=AOW_REALM_MOD_ETERNAL_NIGHT; u->initialized=true; }
    slide(p,0,2,"Realm Tier",&u->tier,1,10);
    bool night=(u->modifiers&AOW_REALM_MOD_ETERNAL_NIGHT)!=0, surge=(u->modifiers&AOW_REALM_MOD_ELEMENTAL_SURGE)!=0;
    bool corrupt=(u->modifiers&AOW_REALM_MOD_CORRUPTED_DOMAINS)!=0, hostile=(u->modifiers&AOW_REALM_MOD_HOSTILE_NODES)!=0;
    check(p,0,3,"Eternal Night",&night); check(p,0,4,"Elemental Surge",&surge);
    check(p,0,5,"Corrupted Domains",&corrupt); check(p,0,6,"Hostile Nodes",&hostile);
    u->modifiers=(night?AOW_REALM_MOD_ETERNAL_NIGHT:0)|(surge?AOW_REALM_MOD_ELEMENTAL_SURGE:0)|
        (corrupt?AOW_REALM_MOD_CORRUPTED_DOMAINS:0)|(hostile?AOW_REALM_MOD_HOSTILE_NODES:0);
    char summary[160]; snprintf(summary,sizeof summary,"Carryover: %zu veterans, %zu spells, %zu artifacts",
        s->sim.ngplus.veteran_count,s->sim.ngplus.unlocked_spells.bit_count,s->sim.ngplus.artifact_count);
    label(p,0,8,9,summary);
    if (button(p,5,10,4,"Launch Endless Realm")) {
        s->rmg_config.realm_tier=u->tier; s->rmg_config.realm_modifiers=u->modifiers;
        if (!aow_ui_session_start_rmg(s)) notice(s,"Cannot start realm");
        return;
    }
    back(p);
}

static void do_settings(Session *s, bool draw)
{
    Page p=page(s,draw,"Settings"); aow_options_t *o=&s->options;
    static const char *const crt[]={"none","crt_aperture","crt_composite","lcd_subpixel"};
    static const char *const aspect[]={"integer_4_3","smooth_4_3","widescreen_expand"};
    static const char *const music[]={"auto","tracker","soundtrack"};
    static const char *const labels[]={"CRT mode","Aspect mode","Music Source"};
    char *values[]={o->display.crt_mode,o->display.aspect_mode,o->audio.music_source};
    const char *const *choices[]={crt,aspect,music}; const int counts[]={4,3,3}; int rows[]={1,2,9};
    for(int k=0;k<3;k++) if(button(p,0,rows[k],6,labels[k])) { int i=0; while(i<counts[k] && strcmp(values[k],choices[k][i])) i++; snprintf(values[k],AOW_OPTIONS_MODE_SIZE,"%s",choices[k][(i+1)%counts[k]]); }
    int v=(int)o->display.ui_scale; slide(p,0,3,"UI Scale",&v,100,150); o->display.ui_scale=(unsigned)v;
    v=(int)(o->display.zoom*100.0); slide(p,0,4,"Zoom",&v,50,400); o->display.zoom=v/100.0;
    v=(int)o->audio.master_volume; if (slide(p,0,5,"Master",&v,0,100)) { o->audio.master_volume=(unsigned)v; if (!draw) aow_audio_apply_options(s->audio,o); }
    v=(int)o->audio.music_volume; if (slide(p,0,6,"Music",&v,0,100)) { o->audio.music_volume=(unsigned)v; if (!draw) aow_audio_apply_options(s->audio,o); }
    v=(int)o->audio.sfx_volume; if (slide(p,0,7,"SFX",&v,0,100)) { o->audio.sfx_volume=(unsigned)v; if (!draw) aow_audio_apply_options(s->audio,o); }
    if (s->assets[AOW_UI_ASSET_AUDIOIMG].loaded) {
        aow_rect_t r=area(p,6,5,6,3);
        int height=r.h < 76 ? r.h : 76, width=height*51/76;
        (void)aow_ui_draw_asset_slot(p.ui,&s->assets[AOW_UI_ASSET_AUDIOIMG],0,(aow_rect_t){r.x+r.w/4-width/2,r.y,width,height});
        (void)aow_ui_draw_asset_slot(p.ui,&s->assets[AOW_UI_ASSET_AUDIOIMG],1,(aow_rect_t){r.x+3*r.w/4-width/2,r.y,width,height});
    }
    check(p,6,3,"Smart AI",&o->gameplay.smart_ai); check(p,6,4,"Vanilla Rules",&o->gameplay.vanilla_rules);
    if(button(p,6,10,3,"Save & Apply")) {
        aow_crt_mode_t cm; aow_aspect_mode_t am;
        if(aow_crt_mode_parse(o->display.crt_mode,&cm)) aow_renderer_set_crt_mode(&s->renderer,cm);
        if(aow_aspect_mode_parse(o->display.aspect_mode,&am)) aow_renderer_set_aspect_mode(&s->renderer,am);
        aow_renderer_set_ui_scale(&s->renderer,(int)o->display.ui_scale);
        aow_audio_apply_options(s->audio,o); aow_input_apply_options(&s->input,o);
        char *path=aow_options_path(s->config.user_dir);
        if(path) { if(!aow_options_save(o,path)) notice(s,"Could not save options"); aow_free(path); }
        return;
    }
    if (button(p,9,12,3,"Back") || (p.ui->interactive && p.ui->cancel)) {
        if (!draw) aow_ui_session_play_ui_sfx(s,"Sfx/Int/Btn2.WAV");
        p.ui->cancel=false;
        aow_ui_screen_t target=s->settings_return_screen==AOW_SCREEN_STRATEGIC && s->has_sim ? AOW_SCREEN_STRATEGIC : AOW_SCREEN_TITLE;
        s->settings_return_screen=AOW_SCREEN_TITLE;
        aow_ui_session_set_screen(s,target);
    }
}

static void do_mp_lobby(Session *s, bool draw)
{
    Page p = page(s,draw,"Multiplayer");
    aow_ui_mp_state_t *m = &s->mp;
    aow_mp_session_config_t *c = &s->mp_config;
    if (!m->initialized && !draw) {
        copy_string(m->port,sizeof m->port,"2300");
        copy_string(m->endpoint,sizeof m->endpoint,"127.0.0.1:2300");
        snprintf(m->pbem_path,sizeof m->pbem_path,"%s/turn.aowpbem",
                 s->config.user_dir ? s->config.user_dir : "/srv/storage/tmp");
        copy_string(m->passphrase,sizeof m->passphrase,s->config.pbem_passphrase);
        if (c->player_count < 2) aow_mp_session_config_init(c,2);
        m->initialized = true;
    }
    if (button(p,0,1,4,"Hotseat/Co-op")) m->tab = 0;
    if (button(p,4,1,4,"PBEM")) m->tab = 1;
    if (button(p,8,1,4,"LAN")) m->tab = 2;
    if (m->tab != 1) {
        static const char *const modes[] = {"Classic","Simultaneous"};
        int mode = c->turn_mode;
        if (aow_ui_cycle(p.ui,area(p,0,2,6,1),"Turn Mode",&mode,modes,2))
            c->turn_mode = (aow_turn_mode_t)mode;
    }
    if (!m->tab) {
        int count = c->player_count;
        if (slide(p,0,3,"Player Count",&count,2,12)) {
            aow_mp_session_config_init(c,(uint8_t)count);
            m->seat = m->recipient = 0;
        }
        check(p,0,4,"Hotseat Handover",&c->hotseat_handover);
        check(p,0,5,"Allied Co-op",&m->allied_coop);
        aow_ui_list_begin(p.ui,area(p,6,2,6,8),count,&m->seat_scroll);
        for (int i = 0; i < count; ++i) {
            char row[64];
            snprintf(row,sizeof row,"Seat %d  %s  Team %d",i,
                     c->players[i].kind == AOW_MP_AI ? "AI" : "Human",c->players[i].team_id);
            if (aow_ui_list_item(p.ui,i,row,i == m->seat)) m->seat = i;
        }
        aow_mp_player_t *seat = &c->players[m->seat];
        bool human = seat->kind == AOW_MP_HUMAN;
        if (check(p,0,7,"Human (off = AI)",&human)) seat->kind = human ? AOW_MP_HUMAN : AOW_MP_AI;
        int team = seat->team_id;
        if (slide(p,0,8,"Team ID",&team,0,11)) {
            seat->team_id = (uint8_t)team;
            c->allied_team_masks[team] |= 1u << team;
        }
        if (!draw) c->fog_of_war_privacy_mask = c->hotseat_handover ? (1u << count)-1u : 0;
        if (button(p,3,10,6,"Start Hotseat")) {
            aow_hotseat_handover_t handover = {0};
            if (!aow_hotseat_advance(c,s->sim.turn,AOW_MP_NO_PLAYER,&handover)) {
                notice(s,"Select a human player");
                return;
            }
            if (!s->has_sim) {
                s->rmg_config.num_players = count;
                if (!aow_ui_session_start_rmg(s)) { notice(s,"Cannot generate map"); return; }
            }
            s->sim.simultaneous_turns = c->turn_mode == AOW_TURN_SIMULTANEOUS;
            aow_turn_coordinator_init(&s->turn_coord,c,(1u << count)-1u,s->sim.turn);
            handover.turn_number = s->sim.turn;
            handover.pending = c->hotseat_handover;
            s->handover = handover;
            aow_ui_session_set_screen(s,handover.pending ? AOW_SCREEN_HOTSEAT_HANDOVER : AOW_SCREEN_STRATEGIC);
            return;
        }
    } else if (m->tab == 1) {
        slide(p,0,2,"Recipient",&m->recipient,0,c->player_count-1);
        aow_ui_text_field(p.ui,area(p,0,3,12,1),"Passphrase",m->passphrase,sizeof m->passphrase,true);
        aow_ui_text_field(p.ui,area(p,0,4,12,1),"PBEM Path",m->pbem_path,sizeof m->pbem_path,false);
        uint8_t *data = NULL;
        size_t size = 0, len = strlen(m->passphrase);
        aow_pbem_info_t info = {0};
        if (button(p,0,6,6,"Export .aowpbem")) {
            if (!m->has_session_id)
                m->has_session_id = aow_net_random_bytes(m->session_id,sizeof m->session_id);
            memcpy(info.session_id,m->session_id,sizeof info.session_id);
            info.config = *c;
            info.turn_number = s->sim.turn;
            info.sender_player = (uint8_t)s->sim.active_player;
            info.recipient_player = (uint8_t)m->recipient;
            bool ok = s->has_sim && m->has_session_id && aow_sim_snapshot_export(&s->sim,&data,&size) &&
                aow_pbem_export_file(m->pbem_path,&info,data,size,m->passphrase,len) == AOW_PBEM_OK;
            notice(s,ok ? "Turn exported" : "Cannot export turn");
            aow_free(data);
        }
        if (button(p,6,6,6,"Import .aowpbem")) {
            bool ok = aow_pbem_import_file(m->pbem_path,m->passphrase,len,&info,&data,&size) == AOW_PBEM_OK &&
                info.config.player_count >= 2 &&
                aow_sim_snapshot_import(&s->sim,data,size,s->has_rules ? &s->rules : NULL);
            aow_free(data);
            if (ok) {
                s->has_sim = m->has_session_id = true;
                memcpy(m->session_id,info.session_id,sizeof m->session_id);
                *c = info.config;
                m->seat = m->recipient = info.recipient_player;
                aow_turn_coordinator_init(&s->turn_coord,c,(1u << c->player_count)-1u,s->sim.turn);
                aow_ui_session_set_screen(s,AOW_SCREEN_STRATEGIC);
                return;
            }
            notice(s,"Cannot import turn");
        }
    } else {
        aow_ui_text_field(p.ui,area(p,0,3,6,1),"Port",m->port,sizeof m->port,false);
        bool host = button(p,6,3,6,"Host LAN");
        aow_ui_text_field(p.ui,area(p,0,4,6,1),"Endpoint",m->endpoint,sizeof m->endpoint,false);
        bool join = button(p,6,4,6,"Join LAN");
        bool discover = button(p,0,5,6,"Discover LAN");
        if ((host || join || discover) && !m->net_initialized)
            m->net_initialized = aow_net_global_init();
        const uint16_t udp = AOW_LAN_DEFAULT_UDP_PORT;
        if ((host || join || discover) && !m->net_initialized) notice(s,"Network unavailable");
        else if (host) {
            char *end;
            long port = strtol(m->port,&end,10);
            if (port < AOW_LAN_PORT_MIN || port > AOW_LAN_PORT_MAX || *end) {
                notice(s,"Port must be 2300 to 2400");
                return;
            }
            aow_lan_announcement_t ad = {.game_name="Age of Wonders",.map_name="Random Map",
                .player_count=1,.max_players=c->player_count,.turn_mode=c->turn_mode,.tcp_port=(uint16_t)port};
            if (!aow_net_random_bytes(ad.session_id,sizeof ad.session_id)) {
                notice(s,"Cannot create session");
                return;
            }
            aow_lan_discovery_host_close(s->lan_disc_host);
            aow_lan_host_close(s->lan_host);
            s->lan_host = aow_lan_host_open(ad.tcp_port);
            s->lan_disc_host = s->lan_host ? aow_lan_discovery_host_open(udp,NULL,udp,&ad) : NULL;
            if (s->lan_disc_host) {
                memcpy(m->session_id,ad.session_id,sizeof m->session_id);
                m->has_session_id = true;
                aow_lan_discovery_host_announce(s->lan_disc_host);
                notice(s,"Hosting LAN game");
            } else {
                aow_lan_host_close(s->lan_host);
                s->lan_host = NULL;
                notice(s,"Cannot host LAN game");
            }
        } else if (join) {
            char ip[AOW_LAN_IPV4_SIZE];
            uint16_t port;
            if (aow_lan_parse_endpoint(m->endpoint,ip,&port)) {
                aow_lan_client_close(s->lan_client);
                s->lan_client = aow_lan_client_open(ip,port);
                notice(s,s->lan_client ? "Connecting" : "Cannot join LAN game");
            } else notice(s,"Invalid endpoint");
        } else if (discover) {
            if (!s->lan_disc_client) s->lan_disc_client = aow_lan_discovery_client_open(0,10000);
            if (!s->lan_disc_client || !aow_lan_discovery_client_probe(s->lan_disc_client,NULL,udp))
                notice(s,"Discovery failed");
        }
        if (!draw) {
            if (s->lan_host) aow_lan_host_poll(s->lan_host,0);
            if (s->lan_client) aow_lan_client_poll(s->lan_client,0);
            if (s->lan_disc_host) aow_lan_discovery_host_poll(s->lan_disc_host);
            if (s->lan_disc_client) aow_lan_discovery_client_poll(s->lan_disc_client,aow_time_ms());
        }
        if (s->lan_disc_client) {
            size_t count = 0;
            const aow_lan_discovered_t *hosts = aow_lan_discovery_client_hosts(s->lan_disc_client,&count);
            aow_ui_list_begin(p.ui,area(p,0,6,12,6),(int)count,&m->host_scroll);
            for (size_t i = 0; i < count; ++i) {
                char endpoint[32], row[128];
                snprintf(endpoint,sizeof endpoint,"%s:%u",hosts[i].ip,hosts[i].announcement.tcp_port);
                snprintf(row,sizeof row,"%s  %s",hosts[i].announcement.game_name,endpoint);
                if (aow_ui_list_item(p.ui,(int)i,row,!strcmp(endpoint,m->endpoint)))
                    copy_string(m->endpoint,sizeof m->endpoint,endpoint);
            }
        }
    }
    back(p);
}

static bool mod_enabled(const aow_options_t *o, const char *name)
{
    for (size_t i = 0; i < o->mods.count; ++i)
        if (o->mods.enabled[i] && !strcmp(o->mods.enabled[i], name)) return true;
    return false;
}

static void mod_set_enabled(aow_options_t *o, const char *name, bool enabled)
{
    size_t i = 0;
    while (i < o->mods.count && (!o->mods.enabled[i] || strcmp(o->mods.enabled[i], name))) ++i;
    if (enabled && i == o->mods.count && o->mods.count < AOW_OPTIONS_MAX_MODS) {
        char *copy = aow_strdup(name);
        if (copy) o->mods.enabled[o->mods.count++] = copy;
    } else if (!enabled && i < o->mods.count) {
        aow_free(o->mods.enabled[i]);
        for (; i + 1 < o->mods.count; ++i) o->mods.enabled[i] = o->mods.enabled[i + 1];
        o->mods.enabled[--o->mods.count] = NULL;
    }
}

static void mod_move(aow_options_t *o, const char *name, int direction)
{
    size_t i = 0;
    while (i < o->mods.count && (!o->mods.enabled[i] || strcmp(o->mods.enabled[i], name))) ++i;
    if (i >= o->mods.count || (direction < 0 && !i) ||
        (direction > 0 && i + 1 >= o->mods.count)) return;
    size_t j = direction < 0 ? i - 1 : i + 1;
    char *tmp = o->mods.enabled[i];
    o->mods.enabled[i] = o->mods.enabled[j];
    o->mods.enabled[j] = tmp;
}

static void mod_manifest_value(char *dst, size_t cap, const char *text, const char *key)
{
    char needle[64];
    snprintf(needle, sizeof needle, "%s", key);
    const char *line = text;
    while (line && *line) {
        const char *end = strchr(line, '\n');
        size_t len = end ? (size_t)(end - line) : strlen(line);
        const char *p = line;
        while ((size_t)(p - line) < len && (*p == ' ' || *p == '\t')) ++p;
        size_t key_len = strlen(needle);
        if ((size_t)(p - line) + key_len < len && !strncmp(p, needle, key_len)) {
            p += key_len;
            while ((size_t)(p - line) < len && (*p == ' ' || *p == '\t')) ++p;
            if ((size_t)(p - line) < len && *p++ == '=') {
                while ((size_t)(p - line) < len && (*p == ' ' || *p == '\t')) ++p;
                if ((size_t)(p - line) < len && (*p == '\"' || *p == '\'')) {
                    char quote = *p++; size_t n = 0;
                    while ((size_t)(p - line) < len && *p != quote && n + 1 < cap) dst[n++] = *p++;
                    dst[n] = '\0'; return;
                }
            }
        }
        line = end ? end + 1 : NULL;
    }
}

static void do_mod_manager(Session *s, bool draw)
{
    Page p = page(s, draw, "Mod Manager");
    aow_ui_mod_state_t *m = &s->mods;
    if (!m->scanned && !draw) {
        char *owned = s->config.mods_dir ? NULL : aow_mods_dir(s->config.user_dir);
        const char *dir = s->config.mods_dir ? s->config.mods_dir : owned;
        if (dir) (void)aow_dir_list(dir, &m->entries);
        aow_free(owned);
        m->scanned = true;
    }
    int count = 0;
    for (size_t i = 0; i < m->entries.count; ++i) if (m->entries.items[i].is_dir) ++count;
    aow_ui_list_begin(p.ui, area(p, 0, 1, 6, 9), count, &m->scroll);
    int row = 0;
    for (size_t i = 0; i < m->entries.count; ++i) {
        aow_dir_entry_t *entry = &m->entries.items[i];
        if (!entry->is_dir) continue;
        char text[160];
        snprintf(text, sizeof text, "%s  %s", mod_enabled(&s->options, entry->name) ? "[ON]" : "[OFF]", entry->name);
        if (aow_ui_list_item(p.ui, row, text, m->selected == row)) m->selected = row;
        ++row;
    }
    int selected = -1; row = 0;
    for (size_t i = 0; i < m->entries.count; ++i) if (m->entries.items[i].is_dir) {
        if (row++ == m->selected) { selected = (int)i; break; }
    }
    if (selected >= 0) {
        aow_dir_entry_t *entry = &m->entries.items[selected];
        char *owned = s->config.mods_dir ? NULL : aow_mods_dir(s->config.user_dir);
        const char *dir = s->config.mods_dir ? s->config.mods_dir : owned;
        char *mod_dir = dir ? aow_path_join(dir, entry->name) : NULL;
        char *manifest = mod_dir ? aow_path_join(mod_dir, "mod.toml") : NULL;
        uint8_t *data = NULL; size_t size = 0;
        m->name[0] = m->version[0] = m->description[0] = '\0';
        if (manifest && aow_file_read_all(manifest, 65536, &data, &size)) {
            mod_manifest_value(m->name, sizeof m->name, (const char *)data, "name");
            mod_manifest_value(m->version, sizeof m->version, (const char *)data, "version");
            mod_manifest_value(m->description, sizeof m->description, (const char *)data, "description");
        }
        aow_free(data); aow_free(manifest); aow_free(mod_dir); aow_free(owned);
        label(p, 6, 1, 6, m->name[0] ? m->name : entry->name);
        label(p, 6, 2, 6, m->version);
        label(p, 6, 3, 6, m->description);
        bool on = mod_enabled(&s->options, entry->name);
        if (button(p, 6, 5, 3, on ? "Disable" : "Enable")) mod_set_enabled(&s->options, entry->name, !on);
        if (button(p, 9, 5, 3, "Move Up")) mod_move(&s->options, entry->name, -1);
        if (button(p, 6, 6, 3, "Move Down")) mod_move(&s->options, entry->name, 1);
    }
    char *rel = aow_vfs_mod_save_relpath(s->vfs);
    copy_string(m->save_path, sizeof m->save_path, rel ? rel : "saves/base/");
    aow_free(rel);
    label(p, 6, 8, 6, m->save_path);
    if (button(p, 6, 10, 6, "Apply & Save")) {
        char *owned = s->config.mods_dir ? NULL : aow_mods_dir(s->config.user_dir);
        const char *dir = s->config.mods_dir ? s->config.mods_dir : owned;
        if (s->vfs) (void)aow_vfs_mount_mods_dir(s->vfs, dir,
            (const char *const *)s->options.mods.enabled, s->options.mods.count);
        aow_free(owned);
        rel = aow_vfs_mod_save_relpath(s->vfs);
        copy_string(m->save_path, sizeof m->save_path, rel ? rel : "saves/base/");
        aow_free(rel);
        char *path = aow_options_path(s->config.user_dir);
        if (path && !aow_options_save(&s->options, path)) notice(s, "Could not save options");
        aow_free(path);
        m->dirty = false;
    }
    back(p);
}

static void do_hall_of_fame(Session *s, bool draw)
{
    Page p = page(s, draw, "Hall of Fame");
    aow_ui_hof_entry_t entries[20];
    size_t count = aow_ui_hof_load(s->config.user_dir, entries, 20);
    label(p, 0, 1, 12, "Rank   Winner              Scenario                 Turns    Score");
    if (!count) {
        label(p, 2, 3, 8, "No victories recorded yet. Complete a scenario to enter the chronicle.");
    } else {
        for (size_t i = 0; i < count && i < 10; ++i) {
            char line[192];
            snprintf(line, sizeof line, "#%-2zu    %-18.18s  %-22.22s %6" PRIu32 "   %6" PRId32,
                     i + 1, entries[i].winner, entries[i].map_name, entries[i].turns, entries[i].score);
            label(p, 0, (int)i + 2, 12, line);
        }
    }
    back(p);
}

void aow_ui_screens_free(aow_ui_session_t *session)
{
    if (!session) return;
    for (size_t i = 0; i < 2; ++i) aow_campaign_free(&session->campaign_ui.entries[i].data);
    if (session->campaign_ui.has_briefing_map) {
        aow_map_free(&session->campaign_ui.briefing_map);
        session->campaign_ui.has_briefing_map = false;
    }
    aow_vfs_list_free(&session->scenario.files);
    if (session->scenario.has_preview) aow_map_free(&session->scenario.preview);
    aow_dir_list_free(&session->mods.entries);
    aow_lan_discovery_client_close(session->lan_disc_client); session->lan_disc_client = NULL;
    aow_lan_discovery_host_close(session->lan_disc_host); session->lan_disc_host = NULL;
    aow_lan_client_close(session->lan_client); session->lan_client = NULL;
    aow_lan_host_close(session->lan_host); session->lan_host = NULL;
    if (session->mp.net_initialized) { aow_net_global_shutdown(); session->mp.net_initialized = false; }
}

#define UI_SCREEN_WRAPPERS(name, fn) \
    void aow_ui_##name##_update(aow_ui_session_t *session) { fn(session, false); } \
    void aow_ui_##name##_render(aow_ui_session_t *session) { fn(session, true); }
UI_SCREEN_WRAPPERS(title, do_title)
UI_SCREEN_WRAPPERS(campaign, do_campaign)
UI_SCREEN_WRAPPERS(scenario, do_scenario)
UI_SCREEN_WRAPPERS(rmg_setup, do_rmg)
UI_SCREEN_WRAPPERS(ngplus_setup, do_ngplus)
UI_SCREEN_WRAPPERS(mp_lobby, do_mp_lobby)
UI_SCREEN_WRAPPERS(mod_manager, do_mod_manager)
UI_SCREEN_WRAPPERS(settings, do_settings)
UI_SCREEN_WRAPPERS(hall_of_fame, do_hall_of_fame)
#undef UI_SCREEN_WRAPPERS
