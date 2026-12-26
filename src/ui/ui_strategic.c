/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui/aow_ui.h"
#include "platform/aow_platform.h"
#include "vfs/aow_vfs.h"
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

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
    if (src->terrain_id >= 0 && src->terrain_id < 16) return id_map[src->terrain_id];
    if (rules) for (size_t i = 0; i < rules->terrain_count; ++i) {
        const aow_terrain_def_t *t = &rules->terrains[i];
        if (t->resource.id != src->terrain_id && t->resource.class_id != src->terrain_class_id) continue;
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

static const char *resolve_unit_sprite_key(aow_ui_session_t *s, const aow_sim_unit_t *u)
{
    const aow_unit_def_t *def = NULL;
    const aow_gfx_def_t *gfx = NULL;
    if (!s || !u || !s->has_rules || !s->vfs) return NULL;
    if (u->def_index >= 0 && (size_t)u->def_index < s->rules.unit_count)
        def = &s->rules.units[u->def_index];
    else for (size_t i = 0; i < s->rules.unit_count; ++i)
        if (s->rules.units[i].resource.id == u->resource_id) { def = &s->rules.units[i]; break; }
    if (def) {
        for (size_t i = 0; i < s->rules.unit_gfx_count; ++i)
            if (s->rules.unit_gfx[i].resource.id == def->gfx_id) { gfx = &s->rules.unit_gfx[i]; break; }
        if (gfx) {
            for (size_t i = 0; i < gfx->images.count; ++i) {
                const aow_image_sequence_t *seq = gfx->images.slots[i];
                if (!seq || !seq->library || !*seq->library) continue;
                uint32_t slot = seq->frames.count ? (uint32_t)seq->frames.values[0] :
                                (seq->frame_or_count > 0 ? (uint32_t)seq->frame_or_count : 0);
                const char *key = aow_hex_renderer_ensure_sprite(&s->hex_renderer, seq->library, slot);
                if (key) return key;
            }
            if (gfx->library && *gfx->library && gfx->sprite_index >= 0) {
                const char *key = aow_hex_renderer_ensure_sprite(&s->hex_renderer, gfx->library,
                    (uint32_t)gfx->sprite_index);
                if (key) return key;
            }
            for (size_t i = 0; i < gfx->images.count; ++i) {
                const aow_image_sequence_t *seq = gfx->images.slots[i];
                if (!seq || !seq->library || !*seq->library) continue;
                const char *key = aow_hex_renderer_ensure_sprite(&s->hex_renderer, seq->library, UINT32_MAX);
                if (key) return key;
            }
            if (gfx->library && *gfx->library) {
                const char *key = aow_hex_renderer_ensure_sprite(&s->hex_renderer, gfx->library, UINT32_MAX);
                if (key) return key;
            }
        }
        if (def->race_id >= 0 && (size_t)def->race_id < s->rules.race_count) {
            const char *library = s->rules.races[def->race_id].library;
            if (library && *library)
                return aow_hex_renderer_ensure_sprite(&s->hex_renderer, library, UINT32_MAX);
        }
    }
    return NULL;
}

void aow_ui_strategic_free(aow_ui_session_t *s)
{
    if (!s) return;
    for (size_t i = 0; i < AOW_LAYER_COUNT; ++i) {
        aow_free(s->strategic.map.layers[i]);
        s->strategic.map.layers[i] = NULL;
    }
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

bool aow_ui_strategic_sync_map(aow_ui_session_t *s)
{
    if (!s) return false;
    aow_sim_t *sim = &s->sim;
    aow_ui_strategic_state_t *ui = &s->strategic;
    size_t cells = (size_t)sim->map.map_width * sim->map.map_height;
    if (sim->map.map_width && cells / sim->map.map_width != sim->map.map_height) return false;
    if (cells != ui->cell_cap) {
        aow_hex_render_cell_t *layers[AOW_LAYER_COUNT] = {0};
        for (size_t l = 0; l < AOW_LAYER_COUNT; ++l) {
            if (cells) {
                layers[l] = aow_calloc(cells, sizeof *layers[l]);
                if (!layers[l]) {
                    for (size_t j = 0; j < AOW_LAYER_COUNT; ++j) aow_free(layers[j]);
                    return false;
                }
            }
        }
        for (size_t l = 0; l < AOW_LAYER_COUNT; ++l) {
            aow_free(ui->map.layers[l]);
            ui->map.layers[l] = layers[l];
        }
        ui->cell_cap = cells;
    }
    ui->map.width = sim->map.map_width;
    ui->map.height = sim->map.map_height;
    aow_sim_player_t *player = strategic_player(s);
    size_t layer_count = sim->map.level_count < AOW_LAYER_COUNT ? sim->map.level_count : AOW_LAYER_COUNT;
    for (size_t l = 0; l < AOW_LAYER_COUNT; ++l) {
        if (cells) memset(ui->map.layers[l], 0, cells * sizeof *ui->map.layers[l]);
        if (l >= layer_count) continue;
        aow_map_level_t *level = &sim->map.levels[l];
        for (uint32_t y = 0; y < level->height && y < ui->map.height; ++y) {
            for (uint32_t x = 0; x < level->width && x < ui->map.width; ++x) {
                size_t idx = (size_t)y * ui->map.width + x;
                const aow_map_hex_t *src = &level->hexes[idx];
                aow_hex_render_cell_t *dst = &ui->map.layers[l][idx];
                dst->terrain = strategic_terrain(src, sim->rules);
                dst->feature = AOW_FEATURE_NONE;
                dst->fog = AOW_FOG_EXPLORED;
                dst->owner = src->owner_id < 0 ? UINT32_MAX : (uint32_t)src->owner_id;
                dst->elevation = (uint8_t)(src->elevation < 0 ? 0 : src->elevation);
                if (src->road_id > 0 || (src->road_mask & 1u)) dst->flags |= AOW_CELL_FLAG_ROAD;
                if (src->road_mask & 6u) dst->flags |= AOW_CELL_FLAG_BRIDGE;
                if (src->river_mask && dst->terrain != AOW_TERRAIN_WATER) dst->flags |= AOW_CELL_FLAG_RIVER;
                for (size_t c = 0; c < sim->city_count; ++c) {
                    aow_sim_city_t *site = &sim->cities[c];
                    if (site->x != (int32_t)x || site->y != (int32_t)y || site->level != (int32_t)l || site->razed) continue;
                    if (site->kind == AOW_STRUCTURE_CITY) dst->feature = AOW_FEATURE_CITY;
                    else if (site->kind == AOW_STRUCTURE_CAVE || site->kind == AOW_STRUCTURE_TELEPORT) {
                        dst->feature = AOW_FEATURE_GATEWAY;
                        if (site->level > 0) dst->flags |= AOW_CELL_FLAG_GATEWAY_UP;
                        if (site->level + 1 < sim->map.level_count) dst->flags |= AOW_CELL_FLAG_GATEWAY_DOWN;
                    } else if (site->kind == AOW_STRUCTURE_EXPLORATION || site->kind == AOW_STRUCTURE_DUNGEON)
                        dst->feature = AOW_FEATURE_RUINS;
                }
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
                if (player) {
                    size_t fi = 0;
                    for (size_t k = 0; k < l; ++k) fi += (size_t)sim->map.levels[k].width * sim->map.levels[k].height;
                    fi += (size_t)y * level->width + x;
                    if (fi < player->shroud.bit_count && player->shroud.bits &&
                        (player->shroud.bits[fi >> 3] & (uint8_t)(1u << (fi & 7)))) dst->fog = AOW_FOG_SHROUD;
                    else if (player->fog && fi < sim->hex_count)
                        dst->fog = player->fog[fi] ? AOW_FOG_VISIBLE : AOW_FOG_EXPLORED;
                }
            }
        }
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
        aow_sim_unit_t *lead = strategic_lead(s, st);
        unsigned hp = lead && lead->max_hp > 0 ? (unsigned)(lead->hp * 8 / lead->max_hp) : 0;
        unsigned mp = lead && lead->max_mp > 0 ? (unsigned)(lead->mp * 8 / lead->max_mp) : 0;
        ui->render_units[units++] = (aow_hex_render_unit_t){.col=st->x,.row=st->y,.layer=(aow_hex_layer_t)st->level,
            .owner=st->owner < 0 ? UINT32_MAX : (uint32_t)st->owner,.selected=st->id==ui->stack_id,
            .hp_pips=(uint8_t)(hp>8?8:hp),.hp_max=8,.mp_pips=(uint8_t)(mp>8?8:mp),.mp_max=8,
            .stack_count=st->unit_count,.sprite_key=resolve_unit_sprite_key(s, lead)};
    }
    ui->map.units = ui->render_units;
    ui->map.unit_count = units;
    if (ui->path.count > ui->render_path_cap) {
        aow_hex_path_step_t *p = aow_realloc(ui->render_path, ui->path.count * sizeof *p);
        if (!p && ui->path.count) return false;
        ui->render_path = p;
        ui->render_path_cap = ui->path.count;
    }
    for (size_t i = 0; i < ui->path.count; ++i)
        ui->render_path[i] = (aow_hex_path_step_t){ui->path.steps[i].x,ui->path.steps[i].y,(aow_hex_layer_t)ui->path.steps[i].level};
    ui->map.path = ui->render_path;
    ui->map.path_count = ui->path.count;
    ui->map.active_layer = (aow_hex_layer_t)(sim->map.viewed_layer < AOW_LAYER_COUNT ? sim->map.viewed_layer : 0);
    ui->map.has_selection = strategic_stack(s,ui->stack_id) != NULL;
    ui->map.selected_col = ui->selection.x;
    ui->map.selected_row = ui->selection.y;
    ui->map.show_grid = ui->show_grid;
    ui->map.show_fog = true;
    ui->map.water_anim_frame = (uint32_t)(s->frame_count / 8);
    return true;
}

static void strategic_command(aow_ui_session_t *s, aow_sim_cmd_kind_t kind, uint32_t actor,
                              aow_sim_pos_t dst)
{
    aow_sim_cmd_t cmd = {.kind=kind,.player=s->sim.active_player,.actor_id=actor,.destination=dst,
                         .tick=s->sim.sim_tick};
    (void)aow_sim_exec_cmd(&s->sim,&cmd);
}

static void do_strategic(aow_ui_session_t *s, bool draw)
{
    if (!s || !s->has_sim || (draw && !aow_ui_strategic_sync_map(s))) return;
    aow_ui_strategic_state_t *st = &s->strategic;
    aow_ui_ctx_t *u = &s->ui;
    uint32_t w=s->renderer.framebuffer.width, h=s->renderer.framebuffer.height;
    if (!w) w=s->config.width ? s->config.width : 800;
    if (!h) h=s->config.height ? s->config.height : 600;
    u->drawing = draw; u->interactive = !draw; u->item_count = 0;
    if (draw) {
        (void)aow_hex_renderer_draw(&s->hex_renderer,&st->map,&s->renderer.camera);
        aow_ui_draw_panel(u,strategic_rect(4,4,(int)w-8,38),(aow_color_t){22,24,32,235});
    }
    aow_sim_player_t *p=strategic_player(s);
    char info[192];
    snprintf(info,sizeof info,"Gold %d  Mana %d  Turn %" PRIu32 "  %s",
             p?p->gold:0,p?p->mana:0,s->sim.turn,p&&p->name?p->name:"Player");
    aow_ui_draw_label(u,strategic_rect(8,8,300,30),info,(aow_color_t){255,240,200,255});
    char layer[24]; snprintf(layer,sizeof layer,"Layer %u",s->sim.map.viewed_layer);
    if (aow_ui_button(u,strategic_rect(310,8,76,30),layer)) s->sim.map.viewed_layer=(uint8_t)((s->sim.map.viewed_layer+1)%AOW_LAYER_COUNT);
    if (aow_ui_button(u,strategic_rect(390,8,82,30),"Spellbook")) aow_ui_session_set_screen(s,AOW_SCREEN_SPELLBOOK);
    if (aow_ui_button(u,strategic_rect(476,8,86,30),"Diplomacy")) aow_ui_session_set_screen(s,AOW_SCREEN_DIPLOMACY);
    if (aow_ui_button(u,strategic_rect(566,8,60,30),"Hero")) aow_ui_session_set_screen(s,AOW_SCREEN_HERO);
    if (aow_ui_button(u,strategic_rect(630,8,60,30),"Menu")) aow_ui_session_set_screen(s,AOW_SCREEN_TITLE);
    if (aow_ui_button(u,strategic_rect(694,8,90,30),"End Turn") && p) {
        int32_t old=s->sim.active_player;
        strategic_command(s,AOW_CMD_END_TURN,0,(aow_sim_pos_t){0});
        unsigned loops=0;
        while (!s->sim.game_over && !s->sim.battle.active && loops++<32) {
            aow_sim_player_t *now=strategic_player(s);
            if (!now || !now->is_ai || !s->ai_hook.run_strategic_turn) break;
            if (!s->ai_hook.run_strategic_turn(&s->sim,now->id,s->config.smart_ai,s->ai_hook.user)) break;
        }
        if (s->sim.game_over) aow_ui_session_set_screen(s,AOW_SCREEN_VICTORY);
        else if (s->sim.battle.active) {
            if (s->vfs && !s->sim.battle.has_map) {
                const aow_sim_stack_t *battle_stack = strategic_stack(s, s->sim.battle.defender.stack_id);
                if (!battle_stack) battle_stack = strategic_stack(s, s->sim.battle.attacker.stack_id);
                int32_t battle_layer = battle_stack ? battle_stack->level : (int32_t)s->sim.map.viewed_layer;
                const char *path = s->sim.battle.wall_type == AOW_WALL_STONE ? "TCMaps/CiyW2.HSM" :
                                   s->sim.battle.wall_type == AOW_WALL_WOOD ? "TCMaps/CiyW1.HSM" :
                                   battle_layer > 0 ? "TCMaps/CaveE000.hsm" : "TCMaps/Blank000.HSM";
                uint8_t *data = NULL;
                size_t size = 0;
                aow_map_t arena = {0};
                if (aow_vfs_read_file(s->vfs, path, SIZE_MAX, &data, &size, NULL) &&
                    aow_map_load_hsm_memory(data, size, &arena)) {
                    if (arena.level_count && arena.levels[0].hexes) {
                        const aow_map_level_t *level = &arena.levels[0];
                        uint32_t height = level->height < AOW_SIM_TACTICAL_HEIGHT ? level->height : AOW_SIM_TACTICAL_HEIGHT;
                        uint32_t width = level->width < AOW_SIM_TACTICAL_WIDTH ? level->width : AOW_SIM_TACTICAL_WIDTH;
                        memset(s->sim.battle.terrain, 0, sizeof s->sim.battle.terrain);
                        for (uint32_t y = 0; y < height; ++y) for (uint32_t x = 0; x < width; ++x)
                            s->sim.battle.terrain[y][x] = (uint8_t)level->hexes[(size_t)y * level->width + x].terrain_id;
                        s->sim.battle.has_map = true;
                    }
                }
                aow_free(data);
                aow_map_free(&arena);
            }
            aow_ui_session_set_screen(s,AOW_SCREEN_TACTICAL);
        }
        else if (s->mp_config.hotseat_handover && old!=s->sim.active_player) {
            s->handover=(aow_hotseat_handover_t){.turn_number=s->sim.turn,
                .outgoing_player=(uint8_t)old,.incoming_player=(uint8_t)s->sim.active_player,
                .pending=true,.hide_fog_of_war=true};
            aow_ui_session_set_screen(s,AOW_SCREEN_HOTSEAT_HANDOVER);
        }
    }
    st->minimap_rect=strategic_rect((int)w-174,48,160,120);
    if (!draw && st->show_minimap && u->clicked && u->click_x>=st->minimap_rect.x && u->click_y>=st->minimap_rect.y &&
        u->click_x<st->minimap_rect.x+st->minimap_rect.w && u->click_y<st->minimap_rect.y+st->minimap_rect.h) {
        double x=(double)(u->click_x-st->minimap_rect.x)/st->minimap_rect.w*s->sim.map.map_width;
        double y=(double)(u->click_y-st->minimap_rect.y)/st->minimap_rect.h*s->sim.map.map_height;
        aow_camera_hex_to_world(&s->renderer.camera,(int32_t)x,(int32_t)y,&x,&y);
        aow_camera_pan_to(&s->renderer.camera,x,y,true);
    } else if (!draw && u->clicked && u->click_y>42 && u->click_y<(int)h-90) {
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
        if (st->stack_id && chosen && chosen->id==st->stack_id) {
            aow_sim_path_t path={0};
            if (aow_sim_find_path(&s->sim,chosen,pos,&path)) { aow_free(st->path.steps); st->path=path; }
        } else if (st->stack_id && (chosen || col>=0)) {
            aow_sim_stack_t *moving=strategic_stack(s,st->stack_id);
            if (moving && moving->owner==s->sim.active_player) {
                bool gate=false;
                for(size_t i=0;i<s->sim.city_count;i++) if(s->sim.cities[i].x==col && s->sim.cities[i].y==row && s->sim.cities[i].level==pos.level && (s->sim.cities[i].kind==AOW_STRUCTURE_CAVE || s->sim.cities[i].kind==AOW_STRUCTURE_TELEPORT)) gate=true;
                strategic_command(s,gate?AOW_CMD_ENTER_CAVE:AOW_CMD_MOVE_STACK,moving->id,pos);
            }
        } else if (chosen && chosen->owner==s->sim.active_player) { st->stack_id=chosen->id; st->selection=pos; }
    }
    if (draw && st->show_minimap)
        (void)aow_hex_renderer_draw_minimap(&s->hex_renderer,&st->map,&s->renderer.camera,st->minimap_rect);
    if (draw) aow_ui_draw_panel(u,strategic_rect(4,(int)h-86,(int)w-8,82),(aow_color_t){22,24,32,235});
    aow_sim_stack_t *stack=strategic_stack(s,st->stack_id);
    aow_sim_unit_t *lead=strategic_lead(s,stack);
    if (stack && lead) {
        snprintf(info,sizeof info,"Stack %u  Units %u  HP %d/%d  MP %d/%d",stack->id,stack->unit_count,lead->hp,lead->max_hp,lead->mp,lead->max_mp);
        aow_ui_draw_label(u,strategic_rect(12,(int)h-74,(int)w-24,24),info,(aow_color_t){255,240,200,255});
        if (aow_ui_button(u,strategic_rect(12,(int)h-42,80,30),"Guard")) strategic_command(s,AOW_CMD_GUARD,stack->id,(aow_sim_pos_t){0});
        if (aow_ui_button(u,strategic_rect(98,(int)h-42,80,30),"Wait")) strategic_command(s,AOW_CMD_WAIT,stack->id,(aow_sim_pos_t){0});
        if (lead->hero_index>=0 && aow_ui_button(u,strategic_rect(184,(int)h-42,96,30),"Hero Sheet")) {
            s->hero.index=(size_t)lead->hero_index;
            aow_ui_session_set_screen(s,AOW_SCREEN_HERO);
        }
        aow_ui_progress_bar(u,strategic_rect(280,(int)h-42,140,20),lead->max_hp>0?(double)lead->hp/lead->max_hp:0.0);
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
    if (detail_button(page,11,0,1,"Back") || (page.ui->interactive && page.ui->cancel))
        aow_ui_session_set_screen(s,AOW_SCREEN_STRATEGIC);
}

static bool detail_command(aow_ui_session_t *s, aow_sim_cmd_kind_t kind, uint32_t actor,
                           uint32_t target, int32_t value, int32_t argument)
{
    aow_sim_cmd_t cmd={.kind=kind,.tick=s->sim.sim_tick,.player=s->sim.active_player,
        .actor_id=actor,.target_id=target,.value=value,.argument=argument,
        .destination=s->strategic.selection};
    if (kind==AOW_CMD_CAST_STRATEGIC_SPELL && !strategic_stack(s,s->strategic.stack_id))
        cmd.destination.level=-1;
    return aow_sim_exec_cmd(&s->sim,&cmd);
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
    snprintf(buf,sizeof buf,"%s   Population %d   Gold %+d   Mana %+d",
             c->name?c->name:"City",c->population,c->gold_bonus,c->mana_bonus);
    detail_label(page,0,buf);
    snprintf(buf,sizeof buf,"Walls %s   Morale %d   Civil status %s",
             c->walls==AOW_WALL_STONE?"Stone":c->walls==AOW_WALL_WOOD?"Wood":"None",
             c->morale,(unsigned)c->civil_status<7?civil[c->civil_status]:"Unknown");
    detail_label(page,1,buf);
    detail_label(page,2,"Production");
    aow_ui_list_begin(page.ui,detail_area(page,3,7,0,1),(int)s->rules.unit_count,&s->city.scroll);
    for (int i=page.ui->list_first;i<page.ui->list_first+page.ui->list_rows;i++) {
        const aow_unit_def_t *unit=&s->rules.units[i];
        snprintf(buf,sizeof buf,"%s  #%d   %d gold",unit->name?unit->name:"Unit",unit->resource.id,unit->gold_cost);
        if (aow_ui_list_item(page.ui,i,buf,c->action==AOW_CITY_PRODUCE && c->production_unit_id==unit->resource.id))
            detail_command(s,AOW_CMD_CITY_SET_PRODUCTION,actor,0,unit->resource.id,0);
    }
    if (detail_button(page,10,0,5,"Upgrade")) detail_command(s,AOW_CMD_CITY_UPGRADE,actor,0,0,0);
    if (detail_button(page,10,1,5,"Fortify")) detail_command(s,AOW_CMD_CITY_UPGRADE,actor,0,0,1);
    if (detail_button(page,10,2,5,"Migrate")) detail_command(s,AOW_CMD_CITY_MIGRATE,actor,0,p->race_id,0);
    if (detail_button(page,10,3,5,"Pillage")) detail_command(s,AOW_CMD_CITY_PILLAGE,actor,0,0,0);
    if (detail_button(page,10,4,5,"Raze") && detail_command(s,AOW_CMD_CITY_RAZE,actor,0,0,0))
        aow_ui_session_set_screen(s,AOW_SCREEN_STRATEGIC);
    detail_back(s,page);
}

void aow_ui_city_update(aow_ui_session_t *s) { do_city(s,false); }
void aow_ui_city_render(aow_ui_session_t *s) { do_city(s,true); }

static void do_spellbook(aow_ui_session_t *s, bool draw)
{
    if (!s || !s->has_sim) return;
    detail_page_t page=detail_begin(s,draw,AOW_UI_ASSET_BOOKWIN);
    aow_sim_player_t *p=strategic_player(s);
    if (!p) { detail_back(s,page); return; }
    char buf[192];
    snprintf(buf,sizeof buf,"Mana %d   Casting points %d   Research remaining %d",
             p->mana,p->casting_points,p->research_remaining);
    detail_label(page,0,buf);
    snprintf(buf,sizeof buf,"Active enchantments 0x%016" PRIx64,p->enchantments);
    detail_label(page,1,buf);
    static const char *const spheres[]={"Cosmos","Life","Death","Earth","Air","Fire","Water"};
    aow_ui_detail_state_t *book=&s->spellbook;
    for (int i=0;i<7;i++) {
        snprintf(buf,sizeof buf,"%s%s",i==book->tab?"* ":"",spheres[i]);
        if (detail_button(page,2,i,7,buf)) { book->tab=i; book->scroll=0; }
    }
    int count=0;
    size_t selected=s->rules.spell_count;
    for (size_t i=0;i<s->rules.spell_count;i++) {
        if (s->rules.spells[i].sphere!=book->tab) continue;
        if (!count || i==book->index) selected=i;
        count++;
    }
    aow_ui_list_begin(page.ui,detail_area(page,3,7,0,1),count,&book->scroll);
    int row=0;
    for (size_t i=0;i<s->rules.spell_count;i++) {
        const aow_spell_def_t *d=&s->rules.spells[i];
        if (d->sphere!=book->tab) continue;
        snprintf(buf,sizeof buf,"#%d   Research %d   Cast %d   %s",d->id,d->research_cost,
                 d->cast_cost,d->description?d->description:"");
        if (aow_ui_list_item(page.ui,row++,buf,i==selected)) selected=i;
    }
    if (!draw) book->index=selected;
    if (count) {
        const aow_spell_def_t *d=&s->rules.spells[selected];
        if (detail_button(page,10,0,2,"Research")) detail_command(s,AOW_CMD_SET_RESEARCH,0,0,d->id,0);
        if (detail_button(page,10,1,2,"Cast")) {
            aow_sim_unit_t *lead=strategic_lead(s,strategic_stack(s,s->strategic.stack_id));
            uint32_t target=lead && lead->owner==p->id?lead->id:p->leader_unit_id;
            if (d->category==AOW_SPELL_CITY) target=(uint32_t)owned_city(s);
            detail_command(s,AOW_CMD_CAST_STRATEGIC_SPELL,0,target,d->id,0);
        }
    } else detail_label(page,10,"No spells in this sphere");
    detail_back(s,page);
}

void aow_ui_spellbook_update(aow_ui_session_t *s) { do_spellbook(s,false); }
void aow_ui_spellbook_render(aow_ui_session_t *s) { do_spellbook(s,true); }

static void do_diplomacy(aow_ui_session_t *s, bool draw)
{
    if (!s || !s->has_sim) return;
    detail_page_t page=detail_begin(s,draw,AOW_UI_ASSET_RELFR);
    const aow_sim_player_t *p=strategic_player(s);
    detail_label(page,0,"Diplomacy");
    if (!p) { detail_back(s,page); return; }
    static const char *const alignment[]={"Pure good","Good","Pure neutral","Neutral","Evil","Pure evil","None"};
    size_t count=s->sim.player_count<12?s->sim.player_count:12;
    size_t selected=s->diplomacy.index;
    if (selected>=count || s->sim.players[selected].id==p->id) {
        selected=0;
        while (selected<count && s->sim.players[selected].id==p->id) selected++;
    }
    aow_ui_list_begin(page.ui,detail_area(page,1,9,0,1),(int)count,&s->diplomacy.scroll);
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
        if (aow_ui_list_item(page.ui,(int)i,buf,i==selected) && other->id!=p->id) selected=i;
    }
    if (!draw) s->diplomacy.index=selected;
    if (selected<count) {
        static const char *const labels[]={"Peace","Alliance","War"};
        static const aow_diplomacy_t states[]={AOW_DIPLOMACY_PEACE,AOW_DIPLOMACY_ALLIANCE,AOW_DIPLOMACY_WAR};
        for (int i=0;i<3;i++)
            if (detail_button(page,10,i,3,labels[i]))
                detail_command(s,AOW_CMD_DIPLO_SET_STATE,0,(uint32_t)s->sim.players[selected].id,states[i],0);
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
    snprintf(buf,sizeof buf,"Hero #%" PRIu32 "   Level %d   XP %d   Skill points %d",
             hero->unit_id,hero->level,hero->xp,hero->skill_points);
    detail_label(page,1,buf);
    const aow_unit_stats_t *stats=&unit->stats;
    static const char *const names[]={"Attack","Defense","Damage","Resistance","HP","MP"};
    int values[]={stats->attack,stats->defense,stats->damage,stats->resistance,stats->hp,stats->mp};
    for (int i=0;i<6;i++) {
        snprintf(buf,sizeof buf,"%s %d  +",names[i],values[i]);
        if (detail_button(page,2+i/3,i%3,3,buf))
            detail_command(s,AOW_CMD_HERO_UPGRADE_STAT,hero->unit_id,0,i,0);
    }
    static const char *const slots[]={"Head","Torso","Weapon","Shield","Left ring","Right ring"};
    int slot=(unsigned)s->hero.tab<AOW_SIM_EQUIPMENT_SLOTS?s->hero.tab:0;
    int bag=(unsigned)s->hero.scroll<AOW_SIM_BACKPACK_SLOTS?s->hero.scroll:0;
    detail_label(page,4,"Equipment");
    detail_label(page,7,"Backpack");
    for (int i=0;i<AOW_SIM_EQUIPMENT_SLOTS+AOW_SIM_BACKPACK_SLOTS;i++) {
        bool gear=i<AOW_SIM_EQUIPMENT_SLOTS;
        int n=gear?i:i-AOW_SIM_EQUIPMENT_SLOTS;
        int id=gear?hero->equipment[n]:hero->backpack[n];
        char item[48]="Empty";
        if (id>=0) {
            snprintf(item,sizeof item,"#%d",id);
            for (size_t j=0;j<s->rules.item_count;j++) {
                if (s->rules.items[j].id==id && s->rules.items[j].name) {
                    snprintf(item,sizeof item,"%s",s->rules.items[j].name);
                    break;
                }
            }
        }
        snprintf(buf,sizeof buf,"%s%s%s%s",n==(gear?slot:bag)?"* ":"",
                 gear?slots[n]:"",gear?"  ":"",item);
        int cols=gear?3:4;
        if (detail_button(page,(gear?5:8)+n/cols,n%cols,cols,buf)) {
            if (gear) s->hero.tab=slot=n;
            else s->hero.scroll=bag=n;
        }
    }
    if (detail_button(page,10,0,1,"Equip") && hero->backpack[bag]>=0)
        detail_command(s,AOW_CMD_HERO_EQUIP_ITEM,hero->unit_id,0,hero->backpack[bag],slot);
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
