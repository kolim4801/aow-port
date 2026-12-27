/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui/aow_ui.h"
#include "platform/aow_platform.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

static bool ed_contains_ci(const char *text, const char *part)
{
    if (!text || !part) return false;
    for (; *text; ++text) {
        const char *a = text, *b = part;
        while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) { ++a; ++b; }
        if (!*b) return true;
    }
    return false;
}

static aow_rect_t page_rect(aow_ui_session_t *s)
{
    int w=(int)s->renderer.framebuffer.width, h=(int)s->renderer.framebuffer.height;
    if (!w) w=s->config.width?(int)s->config.width:800;
    if (!h) h=s->config.height?(int)s->config.height:600;
    return (aow_rect_t){0,0,w,h};
}

static void init_editor(aow_ui_session_t *s)
{
    if (s->editor_initialized) return;
    aow_editor_init(&s->editor);
    if (s->has_rules) (void)aow_editor_set_base_ruleset(&s->editor,&s->rules);
    (void)aow_editor_new_map(&s->editor,32,32,3);
    s->editor_initialized=true;
}

static void render_map(aow_ui_session_t *s, aow_rect_t canvas)
{
    const aow_map_t *m=&s->editor.map;
    if (!m->level_count || s->editor.active_layer>=m->level_count) return;
    const aow_map_level_t *level=&m->levels[s->editor.active_layer];
    if (!level->hexes || !level->width || !level->height) return;
    size_t cells=(size_t)level->width*level->height;
    aow_hex_render_cell_t *render_cells=aow_calloc(cells,sizeof *render_cells);
    aow_hex_render_unit_t *units=m->unit_count?aow_calloc(m->unit_count,sizeof *units):NULL;
    if (!render_cells || (m->unit_count && !units)) { aow_free(render_cells); aow_free(units); return; }
    for (size_t i=0;i<cells;i++) {
        const aow_map_hex_t *src=&level->hexes[i];
        aow_hex_render_cell_t *dst=&render_cells[i];
        static const aow_hex_terrain_t terrain_map[16] = {
            AOW_TERRAIN_WATER, AOW_TERRAIN_GRASS, AOW_TERRAIN_DESERT, AOW_TERRAIN_SNOW,
            AOW_TERRAIN_PLAINS, AOW_TERRAIN_WASTELAND, AOW_TERRAIN_SNOW,
            AOW_TERRAIN_PLAINS, AOW_TERRAIN_UNDERGROUND, AOW_TERRAIN_LAVA,
            AOW_TERRAIN_WATER, AOW_TERRAIN_UNDERGROUND, AOW_TERRAIN_PLAINS,
            AOW_TERRAIN_SNOW, AOW_TERRAIN_WATER, AOW_TERRAIN_PLAINS
        };
        dst->terrain=src->terrain_id>=0 && src->terrain_id<16 ? terrain_map[src->terrain_id] : AOW_TERRAIN_GRASS;
        dst->feature=src->overlay_id ? AOW_FEATURE_FOREST : AOW_FEATURE_NONE;
        dst->fog=AOW_FOG_VISIBLE;
        dst->elevation=(uint8_t)(src->elevation<0?0:src->elevation);
        if (src->road_mask) dst->flags|=AOW_CELL_FLAG_ROAD;
        if (src->river_mask) dst->flags|=AOW_CELL_FLAG_RIVER;
    }
    for (size_t i=0;i<m->structure_count;i++) {
        const aow_map_structure_t *o=&m->structures[i];
        if (o->level!=s->editor.active_layer || o->x>=level->width || o->y>=level->height) continue;
        aow_hex_render_cell_t *cell=&render_cells[(size_t)o->y*level->width+o->x];
        cell->feature=o->kind==AOW_STRUCTURE_CITY?AOW_FEATURE_CITY:
            (o->kind==AOW_STRUCTURE_CAVE || o->kind==AOW_STRUCTURE_TELEPORT)?AOW_FEATURE_GATEWAY:AOW_FEATURE_RUINS;
    }
    size_t unit_count=0;
    for (size_t i=0;i<m->unit_count;i++) {
        const aow_map_unit_t *o=&m->units[i];
        if (o->level!=s->editor.active_layer || o->x>=level->width || o->y>=level->height) continue;
        units[unit_count++]=(aow_hex_render_unit_t){.col=o->x,.row=o->y,.layer=(aow_hex_layer_t)o->level,
            .owner=UINT32_MAX,.sprite_key=o->is_hero?"hero":NULL,.hp_max=8,.hp_pips=8,.stack_count=1};
    }
    aow_hex_render_map_t map={.width=level->width,.height=level->height,
        .active_layer=(aow_hex_layer_t)s->editor.active_layer,
        .units=units,.unit_count=unit_count,.show_grid=true};
    map.layers[s->editor.active_layer]=render_cells;
    aow_camera_t camera=s->renderer.camera;
    aow_camera_set_viewport(&camera,canvas);
    aow_camera_set_hex_spacing(&camera,s->renderer.camera.hex_w,s->renderer.camera.hex_h,s->renderer.camera.hex_row_step);
    double cx,cy;
    aow_camera_hex_to_world(&camera,(int32_t)(level->width/2),(int32_t)(level->height/2),&cx,&cy);
    aow_camera_pan_to(&camera,cx,cy,true);
    double map_w=(double)level->width*camera.hex_w;
    double map_h=(double)level->height*camera.hex_row_step+camera.hex_h;
    double zx=(double)canvas.w/map_w, zy=(double)canvas.h/map_h;
    camera.zoom=zx<zy?zx:zy;
    if (camera.zoom<0.25) camera.zoom=0.25;
    camera.prev_zoom=camera.target_zoom=camera.zoom;
    aow_rect_t old_viewport=s->renderer.viewport;
    s->renderer.viewport=canvas;
    (void)aow_hex_renderer_draw(&s->hex_renderer,&map,&camera);
    s->renderer.viewport=old_viewport;
    aow_free(render_cells); aow_free(units);
}

static void apply_click(aow_ui_session_t *s, aow_rect_t canvas)
{
    aow_ui_ctx_t *u=&s->ui;
    const aow_map_t *m=&s->editor.map;
    if (!u->clicked || u->click_x<canvas.x || u->click_y<canvas.y ||
        u->click_x>=canvas.x+canvas.w || u->click_y>=canvas.y+canvas.h ||
        !m->level_count || s->editor.active_layer>=m->level_count) return;
    const aow_map_level_t *level=&m->levels[s->editor.active_layer];
    if (!level->width || !level->height) return;
    int col=(u->click_x-canvas.x)*level->width/canvas.w;
    int row=(u->click_y-canvas.y)*level->height/canvas.h;
    aow_editor_t *ed=&s->editor;
    switch (ed->active_tool) {
    case AOW_EDITOR_TOOL_TERRAIN_BRUSH: case AOW_EDITOR_TOOL_OVERLAY_BRUSH:
    case AOW_EDITOR_TOOL_ROAD_BRUSH: case AOW_EDITOR_TOOL_RIVER_BRUSH:
    case AOW_EDITOR_TOOL_ELEVATION_BRUSH: case AOW_EDITOR_TOOL_ERASE:
        (void)aow_editor_brush(ed,col,row,s->editor_ui.palette_id,(uint32_t)s->editor_ui.palette_id,0x3fu); break;
    case AOW_EDITOR_TOOL_PLACE_STRUCTURE: {
        aow_map_structure_t v={0};
        v.kind=AOW_STRUCTURE_OTHER;
        v.owner_player=(uint8_t)(s->editor_ui.owner_player<0?0:s->editor_ui.owner_player>11?11:s->editor_ui.owner_player);
        v.x=(uint8_t)col; v.y=(uint8_t)row; v.level=ed->active_layer; v.anchor_x=v.x; v.anchor_y=v.y;
        if (s->editor_ui.palette_id>=0 && (size_t)s->editor_ui.palette_id<ed->ruleset.structure_count) {
            const aow_structure_def_t *sd=&ed->ruleset.structures[s->editor_ui.palette_id];
            v.resource_id=sd->map.resource.id;
            v.structure_id=sd->map.resource.id;
            v.name=sd->name?aow_strdup(sd->name):NULL;
            if (ed_contains_ci(sd->name,"city") || ed_contains_ci(sd->name,"town") || ed_contains_ci(sd->name,"village"))
                v.kind=AOW_STRUCTURE_CITY;
            else if (ed_contains_ci(sd->name,"cave")) v.kind=AOW_STRUCTURE_CAVE;
            else if (ed_contains_ci(sd->name,"teleport") || ed_contains_ci(sd->name,"portal")) v.kind=AOW_STRUCTURE_TELEPORT;
        } else {
            v.structure_id=s->editor_ui.palette_id;
        }
        (void)aow_editor_place_structure(ed,&v);
        aow_free(v.name);
        break;
    }
    case AOW_EDITOR_TOOL_PLACE_CAVE_PAIR:
        (void)aow_editor_place_cave_pair(ed,col,row,ed->active_layer,col,row,(ed->active_layer+1)%m->level_count,"Cave"); break;
    case AOW_EDITOR_TOOL_PLACE_UNIT: case AOW_EDITOR_TOOL_PLACE_HERO: {
        aow_map_unit_t v={0};
        v.owner_player=(uint8_t)(s->editor_ui.owner_player<0?0:s->editor_ui.owner_player>11?11:s->editor_ui.owner_player);
        if (s->editor_ui.palette_id>=0 && (size_t)s->editor_ui.palette_id<ed->ruleset.unit_count)
            v.resource_id=ed->ruleset.units[s->editor_ui.palette_id].resource.id;
        else
            v.resource_id=s->editor_ui.palette_id;
        v.x=(uint8_t)col; v.y=(uint8_t)row; v.level=ed->active_layer;
        v.is_hero=ed->active_tool==AOW_EDITOR_TOOL_PLACE_HERO;
        (void)(v.is_hero?aow_editor_place_hero(ed,&v):aow_editor_place_unit(ed,&v)); break;
    }
    case AOW_EDITOR_TOOL_PLACE_EVENT: {
        static const aow_map_event_type_t ev_types[]={
            AOW_EVENT_MESSAGE, AOW_EVENT_SIGN, AOW_EVENT_TUTORIAL,
            AOW_EVENT_FLAG_MESSAGE, AOW_EVENT_SONG, AOW_EVENT_SAMPLE
        };
        int et=s->editor_ui.event_type>=0 && s->editor_ui.event_type<6 ? s->editor_ui.event_type : 0;
        aow_map_event_t v={0};
        v.event_id=s->editor_ui.palette_id;
        v.x=(uint8_t)col; v.y=(uint8_t)row; v.level=ed->active_layer;
        v.type=ev_types[et];
        v.title=s->editor_ui.event_title[0]?s->editor_ui.event_title:NULL;
        v.payload=s->editor_ui.event_payload[0]?s->editor_ui.event_payload:NULL;
        (void)aow_editor_place_event(ed,&v); break;
    }
    case AOW_EDITOR_TOOL_SELECT: break;
    }
}

static void rules_panel(aow_ui_session_t *s, aow_rect_t panel)
{
    aow_ui_ctx_t *u=&s->ui; aow_editor_t *ed=&s->editor;
    static const char *const tabs[]={"Units","Spells","Races","Items"};
    int tab=s->editor_ui.rules_tab;
    if (aow_ui_cycle(u,(aow_rect_t){panel.x,panel.y+34,panel.w,30},"Rules",&tab,tabs,4)) s->editor_ui.rules_tab=tab;
    size_t count=tab==0?ed->ruleset.unit_count:tab==1?ed->ruleset.spell_count:tab==2?ed->ruleset.race_count:ed->ruleset.item_count;
    int scroll=s->editor_ui.rules_scroll;
    aow_ui_list_begin(u,(aow_rect_t){panel.x,panel.y+68,panel.w,panel.h-156},(int)count,&scroll);
    s->editor_ui.rules_scroll=scroll;
    for (size_t i=0;i<count;i++) {
        int32_t id=tab==0?ed->ruleset.units[i].resource.id:tab==1?ed->ruleset.spells[i].id:tab==2?ed->ruleset.races[i].resource.id:ed->ruleset.items[i].id;
        const char *name=tab==0?ed->ruleset.units[i].name:tab==1?ed->ruleset.spells[i].description:tab==2?ed->ruleset.races[i].name:ed->ruleset.items[i].name;
        char line[96]; (void)snprintf(line,sizeof line,"%d  %s",id,name?name:"(unnamed)");
        if (aow_ui_list_item(u,(int)i,line,s->editor_ui.palette_id==id)) s->editor_ui.palette_id=id;
    }
    size_t index=0;
    while (index<count) {
        int32_t id=tab==0?ed->ruleset.units[index].resource.id:tab==1?ed->ruleset.spells[index].id:tab==2?ed->ruleset.races[index].resource.id:ed->ruleset.items[index].id;
        if (id==s->editor_ui.palette_id) break;
        index++;
    }
    if (index<count) {
        int32_t id=tab==0?ed->ruleset.units[index].resource.id:tab==1?ed->ruleset.spells[index].id:tab==2?ed->ruleset.races[index].resource.id:ed->ruleset.items[index].id;
        int y=panel.y+panel.h-82; char label[80];
        if (tab==0) { aow_unit_def_t v=ed->ruleset.units[index];
            (void)snprintf(label,sizeof label,"HP %d",v.stats.hp); if (aow_ui_button(u,(aow_rect_t){panel.x,y,panel.w/2-2,28},label)) v.stats.hp++;
            (void)snprintf(label,sizeof label,"ATK %d",v.stats.attack); if (aow_ui_button(u,(aow_rect_t){panel.x+panel.w/2,y,panel.w/2,28},label)) v.stats.attack++;
            (void)snprintf(label,sizeof label,"DEF %d",v.stats.defense); if (aow_ui_button(u,(aow_rect_t){panel.x,y+30,panel.w/2-2,28},label)) v.stats.defense++;
            (void)snprintf(label,sizeof label,"Gold %d",v.gold_cost); if (aow_ui_button(u,(aow_rect_t){panel.x+panel.w/2,y+30,panel.w/2,28},label)) v.gold_cost++;
            (void)aow_editor_edit_unit(ed,id,&v);
        } else if (tab==1) { aow_spell_def_t v=ed->ruleset.spells[index];
            (void)snprintf(label,sizeof label,"Research %d",v.research_cost); if (aow_ui_button(u,(aow_rect_t){panel.x,y,panel.w/2-2,28},label)) v.research_cost++;
            (void)snprintf(label,sizeof label,"Cast %d",v.cast_cost); if (aow_ui_button(u,(aow_rect_t){panel.x+panel.w/2,y,panel.w/2,28},label)) v.cast_cost++;
            (void)snprintf(label,sizeof label,"Power %d",v.power); if (aow_ui_button(u,(aow_rect_t){panel.x,y+30,panel.w/2-2,28},label)) v.power++;
            (void)aow_editor_edit_spell(ed,id,&v);
        } else if (tab==2) { aow_race_def_t *v=&ed->ruleset.races[index];
            (void)snprintf(label,sizeof label,"Growth %d",v->city_growth); if (aow_ui_button(u,(aow_rect_t){panel.x,y,panel.w/3-2,28},label)) v->city_growth++;
            (void)snprintf(label,sizeof label,"Gold %d",v->gold_modifier); if (aow_ui_button(u,(aow_rect_t){panel.x+panel.w/3,y,panel.w/3-2,28},label)) v->gold_modifier++;
            (void)snprintf(label,sizeof label,"Mana %d",v->mana_modifier); if (aow_ui_button(u,(aow_rect_t){panel.x+2*panel.w/3,y,panel.w/3,28},label)) v->mana_modifier++;
            (void)aow_editor_set_race_economy(ed,id,v->city_growth,v->gold_modifier,v->mana_modifier);
        } else { aow_item_def_t v=ed->ruleset.items[index];
            (void)snprintf(label,sizeof label,"Gold %d",v.gold_cost); if (aow_ui_button(u,(aow_rect_t){panel.x,y,panel.w/3-2,28},label)) v.gold_cost++;
            (void)snprintf(label,sizeof label,"HP %d",v.bonuses.hp); if (aow_ui_button(u,(aow_rect_t){panel.x+panel.w/3,y,panel.w/3-2,28},label)) v.bonuses.hp++;
            (void)snprintf(label,sizeof label,"ATK %d",v.bonuses.attack); if (aow_ui_button(u,(aow_rect_t){panel.x+2*panel.w/3,y,panel.w/3,28},label)) v.bonuses.attack++;
            (void)aow_editor_edit_item(ed,id,&v);
        }
    }
}

static void do_editor(aow_ui_session_t *s, bool draw)
{
    if (!s) return;
    aow_ui_ctx_t *u=&s->ui; u->drawing=draw; u->interactive=!draw; u->item_count=0;
    init_editor(s);
    aow_rect_t page=page_rect(s); int scale=aow_ui_scaled(u,1); if (scale<1) scale=1;
    int left=150*scale,right=220*scale,top=94*scale,bottom=28*scale;
    if (left+right+100>page.w) { left=page.w/5; right=page.w/4; }
    aow_rect_t canvas={left,top,page.w-left-right,page.h-top-bottom};
    aow_rect_t lp={0,top,left,page.h-top-bottom},rp={page.w-right,top,right,page.h-top-bottom};
    if (draw) { aow_renderer_fill_rect(&s->renderer,page,(aow_color_t){12,16,24,255}); render_map(s,canvas); }
    if (draw) {
        aow_ui_draw_panel(u,lp,(aow_color_t){24,28,40,245});
        aow_ui_draw_panel(u,rp,(aow_color_t){24,28,40,245});
    }
    static const char *const tools[]={"Terrain","Overlay","Road","River","Elev","Struct","Cave","Unit","Hero","Event","Erase","Select"};
    for (int i=0;i<12;i++) { int col=i%2,row=i/2;
        if (aow_ui_button(u,(aow_rect_t){lp.x+col*(lp.w/2),lp.y+row*34*scale,lp.w/2-2,30*scale},tools[i])) {
            s->editor.active_tool=(aow_editor_tool_t)i; s->editor_ui.tool=(aow_editor_tool_t)i;
        }
    }
    static const char *const layers[]={"Surface","Underground","Deep Caves"}; int layer=s->editor.active_layer;
    int ly=lp.y+6*34*scale; if (aow_ui_cycle(u,(aow_rect_t){lp.x,ly,lp.w,30*scale},"Layer",&layer,layers,3)) s->editor.active_layer=(uint8_t)layer;
    int radius=(int)s->editor.brush_radius;
    if (aow_ui_slider(u,(aow_rect_t){lp.x,ly+34*scale,lp.w,30*scale},"Brush Radius",&radius,0,3)) { s->editor.brush_radius=(uint8_t)radius; s->editor_ui.brush_radius=(unsigned)radius; }
    (void)aow_ui_slider(u,(aow_rect_t){lp.x,ly+68*scale,lp.w,30*scale},"Owner",&s->editor_ui.owner_player,0,11);
    static const char *const right_tabs[]={"Map Palette","Rules Editor"}; int rt=s->editor_ui.rules_tab<0?0:((s->editor_ui.rules_tab>=4)?1:0);
    if (aow_ui_cycle(u,(aow_rect_t){rp.x,rp.y,rp.w,30*scale},"Panel",&rt,right_tabs,2)) s->editor_ui.rules_tab=rt?0:-1;
    if (s->editor_ui.rules_tab>=0) rules_panel(s,rp);
    else if (s->editor.active_tool==AOW_EDITOR_TOOL_PLACE_EVENT) {
        static const char *const ev_names[]={"Message","Sign","Tutorial","Flag","Song","Sample"};
        (void)aow_ui_cycle(u,(aow_rect_t){rp.x,rp.y+36*scale,rp.w,30*scale},"Type",&s->editor_ui.event_type,ev_names,6);
        aow_ui_text_field(u,(aow_rect_t){rp.x,rp.y+72*scale,rp.w,30*scale},"Title",s->editor_ui.event_title,sizeof s->editor_ui.event_title,false);
        aow_ui_text_field(u,(aow_rect_t){rp.x,rp.y+108*scale,rp.w,30*scale},"Text",s->editor_ui.event_payload,sizeof s->editor_ui.event_payload,false);
    } else {
        aow_editor_t *ed=&s->editor;
        size_t count=32;
        if (ed->active_tool==AOW_EDITOR_TOOL_TERRAIN_BRUSH && ed->ruleset.terrain_count) count=ed->ruleset.terrain_count;
        else if (ed->active_tool==AOW_EDITOR_TOOL_PLACE_STRUCTURE) count=ed->ruleset.structure_count;
        else if (ed->active_tool==AOW_EDITOR_TOOL_PLACE_UNIT || ed->active_tool==AOW_EDITOR_TOOL_PLACE_HERO) count=ed->ruleset.unit_count;
        int scroll=s->editor_ui.palette_scroll;
        aow_ui_list_begin(u,(aow_rect_t){rp.x,rp.y+36*scale,rp.w,rp.h-40*scale},(int)count,&scroll);
        s->editor_ui.palette_scroll=scroll;
        for (size_t i=0;i<count;i++) {
            char label[96];
            const char *name=NULL;
            if (ed->active_tool==AOW_EDITOR_TOOL_TERRAIN_BRUSH && i<ed->ruleset.terrain_count)
                name=ed->ruleset.terrains[i].label;
            else if (ed->active_tool==AOW_EDITOR_TOOL_PLACE_STRUCTURE && i<ed->ruleset.structure_count)
                name=ed->ruleset.structures[i].name;
            else if ((ed->active_tool==AOW_EDITOR_TOOL_PLACE_UNIT || ed->active_tool==AOW_EDITOR_TOOL_PLACE_HERO) && i<ed->ruleset.unit_count)
                name=ed->ruleset.units[i].name;
            if (name && *name) (void)snprintf(label,sizeof label,"%zu %s",i,name);
            else (void)snprintf(label,sizeof label,"ID %zu",i);
            if (aow_ui_list_item(u,(int)i,label,s->editor_ui.palette_id==(int32_t)i)) s->editor_ui.palette_id=(int32_t)i;
        }
    }
    bool undo=aow_ui_button(u,(aow_rect_t){4*scale,4*scale,56*scale,34*scale},"Undo");
    bool redo=aow_ui_button(u,(aow_rect_t){62*scale,4*scale,56*scale,34*scale},"Redo");
    bool newmap=aow_ui_button(u,(aow_rect_t){120*scale,4*scale,56*scale,34*scale},"New");
    bool validate=aow_ui_button(u,(aow_rect_t){178*scale,4*scale,64*scale,34*scale},"Check");
    bool load=aow_ui_button(u,(aow_rect_t){244*scale,4*scale,82*scale,34*scale},"Load HSM");
    bool save=aow_ui_button(u,(aow_rect_t){328*scale,4*scale,82*scale,34*scale},"Save HSM");
    bool mod=aow_ui_button(u,(aow_rect_t){412*scale,4*scale,94*scale,34*scale},"Export Mod");
    bool back=aow_ui_button(u,(aow_rect_t){page.w-70*scale,4*scale,66*scale,34*scale},"Title");
    if (!draw) {
        if (undo && aow_editor_can_undo(&s->editor)) (void)aow_editor_undo(&s->editor);
        if (redo && aow_editor_can_redo(&s->editor)) (void)aow_editor_redo(&s->editor);
        if (newmap) (void)aow_editor_new_map(&s->editor,32,32,3);
        if (validate) { char error[192]; bool ok=aow_editor_validate_map(&s->editor,error,sizeof error);
            (void)snprintf(s->status,sizeof s->status,"%s",ok?"Map is valid":error); }
        if (load) { char path[512]; const char *dir=s->config.user_dir?s->config.user_dir:"/srv/storage/tmp";
            (void)snprintf(path,sizeof path,"%s/editor_map.hsm",dir);
            bool ok=aow_editor_load_map(&s->editor,path);
            (void)snprintf(s->status,sizeof s->status,"%s %.220s",ok?"Loaded":"Load failed:",path); }
        if (save || mod) { char path[512]; const char *dir=s->config.user_dir?s->config.user_dir:"/srv/storage/tmp";
            (void)snprintf(path,sizeof path,"%s/%s",dir,save?"editor_map.hsm":"editor_mod.aowmod");
            bool ok=save?aow_editor_export_scenario(&s->editor,path):aow_editor_export_aowmod_zip(&s->editor,NULL,path,NULL);
            (void)snprintf(s->status,sizeof s->status,"%s %.220s",ok?"Exported":"Export failed:",path); }
        if (back) aow_ui_session_set_screen(s,AOW_SCREEN_TITLE);
        apply_click(s,canvas);
    }
    if (draw) {
        aow_ui_draw_label(u,(aow_rect_t){0,44*scale,page.w,24*scale},"Age of Wonders Scenario Editor",(aow_color_t){255,235,190,255});
        aow_ui_draw_label(u,(aow_rect_t){0,page.h-bottom,page.w,bottom},s->status,(aow_color_t){255,220,140,255});
    }
}

void aow_ui_editor_update(aow_ui_session_t *s) { do_editor(s,false); }
void aow_ui_editor_render(aow_ui_session_t *s) { do_editor(s,true); }
