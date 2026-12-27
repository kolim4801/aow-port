/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui/aow_ui.h"
#include "platform/aow_platform.h"
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum {
    FIELD_W=AOW_SIM_TACTICAL_WIDTH, FIELD_H=AOW_SIM_TACTICAL_HEIGHT,
    CELLS=FIELD_W*FIELD_H, TEAM=(1+AOW_SIM_REINFORCEMENTS_MAX)*AOW_SIM_STACK_MAX
};

typedef struct {
    const aow_sim_unit_t *unit;
    aow_sim_pos_t pos;
    unsigned side;
} fighter_t;

typedef struct {
    fighter_t roster[2*TEAM];
    int count;
    const fighter_t *actor, *enemy;
    int16_t occupied[CELLS]; /* One-based roster indices. */
    bool has_hover;
} field_t;

static const aow_color_t text_color={255,240,200,255}, panel={18,22,32,240};

static int32_t owner_race(const aow_sim_t *sim, int32_t owner)
{
    for (size_t i=0;i<sim->player_count;i++)
        if (sim->players[i].id==owner) return sim->players[i].race_id;
    return -1;
}

static const aow_unit_def_t *unit_def(const aow_ruleset_t *rules, const aow_sim_unit_t *u)
{
    if (u->is_leader || u->hero_index>=0) return NULL;
    if (u->def_index>=0 && (size_t)u->def_index<rules->unit_count) return &rules->units[u->def_index];
    if (u->resource_id) for (size_t i=0;i<rules->unit_count;i++)
        if (rules->units[i].resource.unique_id==u->resource_id) return &rules->units[i];
    for (size_t i=0;i<rules->unit_count;i++)
        if (rules->units[i].resource.id==u->resource_id) return &rules->units[i];
    return NULL;
}

static const char *resolve_unit_sprite_key(aow_ui_session_t *s, const aow_sim_unit_t *u)
{
    const aow_unit_def_t *def = NULL;
    const aow_gfx_def_t *gfx = NULL;
    if (!s || !u || !s->has_rules || !s->vfs) return NULL;
    int32_t gfx_id=0;
    bool has_gfx=false;
    if (u->is_leader || u->hero_index>=0) {
        int32_t race=owner_race(&s->sim,u->owner);
        if (race>=0) for (size_t i=0;i<s->rules.hero_resource_count;i++)
            if (s->rules.hero_resources[i].race_id==race) {
                gfx_id=s->rules.hero_resources[i].gfx_id; has_gfx=true; break;
            }
    } else {
        def=unit_def(&s->rules,u);
        if (def) { gfx_id=def->gfx_id; has_gfx=true; }
    }
    if (has_gfx) {
        if (gfx_id) for (size_t i=0;i<s->rules.unit_gfx_count;i++)
            if (s->rules.unit_gfx[i].resource.unique_id==gfx_id) { gfx=&s->rules.unit_gfx[i]; break; }
        if (!gfx)
        for (size_t i = 0; i < s->rules.unit_gfx_count; ++i)
            if (s->rules.unit_gfx[i].resource.id == gfx_id) { gfx = &s->rules.unit_gfx[i]; break; }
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
        if (def && def->race_id >= 0 && (size_t)def->race_id < s->rules.race_count) {
            const char *library = s->rules.races[def->race_id].library;
            if (library && *library)
                return aow_hex_renderer_ensure_sprite(&s->hex_renderer, library, UINT32_MAX);
        }
    }
    return NULL;
}

static aow_rect_t begin_page(aow_ui_session_t *s, bool draw)
{
    s->ui.drawing=draw;
    s->ui.interactive=!draw;
    s->ui.item_count=0;
    int w=(int)s->renderer.framebuffer.width, h=(int)s->renderer.framebuffer.height;
    if (!w) w=s->config.width?(int)s->config.width:800;
    if (!h) h=s->config.height?(int)s->config.height:600;
    return (aow_rect_t){0,0,w,h};
}

static const aow_sim_unit_t *find_unit(const aow_sim_t *sim, uint32_t id)
{
    if (id<sim->unit_count && sim->units[id].id==id) return &sim->units[id];
    for (size_t i=0;i<sim->unit_count;i++) if (sim->units[i].id==id) return &sim->units[i];
    return NULL;
}

static const aow_sim_player_t *find_player(const aow_sim_t *sim, int32_t id)
{
    for (size_t i=0;i<sim->player_count;i++) if (sim->players[i].id==id) return &sim->players[i];
    return NULL;
}

void aow_ui_tactical_free(aow_ui_session_t *s)
{
    if (!s) return;
    aow_ui_tactical_state_t *t=&s->tactical;
    for (size_t i=0;i<AOW_LAYER_COUNT;i++) aow_free(t->map.layers[i]);
    aow_free(t->render_units);
    aow_free(t->render_path);
    aow_free(t->highlights.bits);
    *t=(aow_ui_tactical_state_t){0};
}

static bool allocate_field(aow_ui_session_t *s)
{
    aow_ui_tactical_state_t *t=&s->tactical;
    if (t->cell_cap==CELLS) return true;
    t->map.layers[0]=aow_calloc(CELLS,sizeof *t->map.layers[0]);
    t->render_units=aow_calloc(2*TEAM,sizeof *t->render_units);
    t->highlights.bits=aow_calloc((CELLS+7)/8,1);
    if (!t->map.layers[0] || !t->render_units || !t->highlights.bits) {
        aow_ui_tactical_free(s);
        return false;
    }
    t->highlights.bit_count=t->cell_cap=CELLS;
    t->render_unit_cap=2*TEAM;
    t->map.width=FIELD_W;
    t->map.height=FIELD_H;
    t->map.show_grid=true;
    t->map.units=t->render_units;
    return true;
}

static bool inside(int x, int y)
{
    return (unsigned)x<FIELD_W && (unsigned)y<FIELD_H;
}

static uint64_t distance_to(const fighter_t *a, int x, int y)
{
    return aow_hex_distance((aow_hex_t){a->pos.x,a->pos.y},(aow_hex_t){x,y});
}

static void collect_team(const aow_sim_t *sim, field_t *field, unsigned side)
{
    const aow_tactical_battle_t *b=&sim->battle;
    const aow_tactical_stack_t *base=side?&b->defender:&b->attacker;
    const aow_tactical_stack_t *extra=side?b->defender_reinforcements:b->attacker_reinforcements;
    unsigned count=side?b->defender_reinforcement_count:b->attacker_reinforcement_count;
    int first=field->count;
    for (unsigned j=0;j<=count && j<=AOW_SIM_REINFORCEMENTS_MAX;j++) {
        const aow_tactical_stack_t *stack=j?&extra[j-1]:base;
        for (unsigned i=0;i<stack->unit_count && i<AOW_SIM_STACK_MAX;i++) {
            const aow_sim_unit_t *unit=find_unit(sim,stack->unit_ids[i]);
            aow_sim_pos_t pos=stack->positions[i];
            if (!unit || !inside(pos.x,pos.y)) continue;
            field->roster[field->count++]=(fighter_t){unit,pos,side};
            if (unit->hp>0) field->occupied[pos.y*FIELD_W+pos.x]=(int16_t)field->count;
        }
    }
    if (side!=b->active_side) return;
    unsigned n=(unsigned)(field->count-first);
    unsigned start=b->active_unit_index<n?b->active_unit_index:0;
    for (unsigned i=0;i<n;i++) {
        const fighter_t *f=&field->roster[first+(start+i)%n];
        if (f->unit->hp<=0 || f->unit->acted) continue;
        if (!field->actor || !f->unit->waiting) field->actor=f;
        if (!f->unit->waiting) break;
    }
}

static uint8_t pips(int value, int maximum)
{
    if (value<=0 || maximum<=0) return 0;
    return value>=maximum?8:(uint8_t)(((int64_t)value*8+maximum-1)/maximum);
}

static void sync_field(aow_ui_session_t *s, field_t *field)
{
    aow_ui_tactical_state_t *t=&s->tactical;
    aow_hex_render_map_t *map=&t->map;
    const aow_tactical_battle_t *b=&s->sim.battle;
    collect_team(&s->sim,field,0);
    collect_team(&s->sim,field,1);
    const fighter_t *a=field->actor;
    t->unit_id=a?a->unit->id:AOW_SIM_NO_ID;
    map->has_selection=a!=NULL;
    map->selected_col=a?a->pos.x:0;
    map->selected_row=a?a->pos.y:0;
    map->unit_count=0;
    map->water_anim_frame=(uint32_t)(s->frame_count/8);
    uint64_t nearest=UINT64_MAX;
    for (int i=0;i<field->count;i++) {
        const fighter_t *f=&field->roster[i];
        const aow_sim_unit_t *u=f->unit;
        if (u->hp<=0) continue;
        const aow_unit_def_t *def=s->has_rules?unit_def(&s->rules,u):NULL;
        int32_t race=def?def->race_id:owner_race(&s->sim,u->owner);
        if (race<0) race=owner_race(&s->sim,u->owner);
        t->render_units[map->unit_count++]=(aow_hex_render_unit_t){
            .col=f->pos.x,.row=f->pos.y,.owner=(uint32_t)u->owner,.selected=f==a,
            .race_id=(uint8_t)(race<0?0:race>UINT8_MAX?UINT8_MAX:race),
            .is_leader=u->is_leader || u->hero_index>=0,
            .hp_pips=pips(u->hp,u->max_hp),.mp_pips=pips(u->mp,u->max_mp),
            .hp_max=8,.mp_max=8,.stack_count=1,.sprite_key=resolve_unit_sprite_key(s, u)};
        if (t->move_active && u->id==t->move_unit_id) {
            float remaining=1.0f-t->move_t;
            double inv=(double)(remaining*remaining*remaining);
            t->render_units[map->unit_count-1].offset_x=(t->move_from_x-t->move_to_x)*inv;
            t->render_units[map->unit_count-1].offset_y=(t->move_from_y-t->move_to_y)*inv;
        }
        if (a && f->side!=a->side) {
            uint64_t d=distance_to(a,f->pos.x,f->pos.y);
            if (d && d<nearest) { nearest=d; field->enemy=f; }
        }
    }
    t->target_id=field->enemy?field->enemy->unit->id:AOW_SIM_NO_ID;
    memset(t->highlights.bits,0,(CELLS+7)/8);
    for (int y=0;y<FIELD_H;y++) for (int x=0;x<FIELD_W;x++) {
        int k=y*FIELD_W+x;
        map->layers[0][k]=(aow_hex_render_cell_t){.terrain=(aow_hex_terrain_t)(b->terrain[y][x]%8),
            .fog=AOW_FOG_VISIBLE,.owner=UINT32_MAX};
        if (!a || (x==a->pos.x && y==a->pos.y)) continue;
        int occupant=field->occupied[k];
        bool valid=occupant?field->roster[occupant-1].side!=a->side:
            a->unit->mp>=2 && distance_to(a,x,y)<=(uint64_t)(a->unit->mp/2);
        if (valid) t->highlights.bits[k/8]|=(uint8_t)(1u<<(k%8));
    }
}

static bool wall_at(const aow_tactical_battle_t *b, int x, int y)
{
    /* The simulation has one shared wall HP pool and no wall coordinates. */
    return b->wall_type && !b->wall_breached && y==30 && x>=27 && x<=37;
}

static void spawn_fx(aow_ui_tactical_state_t *t, aow_ui_tc_fx_kind_t kind,
                     int32_t fc, int32_t fr, int32_t col, int32_t row,
                     int32_t val, uint16_t max_frames)
{
    static size_t next_slot;
    size_t slot=16;
    for (size_t i=0;i<16;i++) {
        if (!t->fx[i].active) { slot=i; break; }
    }
    if (slot==16) { slot=next_slot; next_slot=(next_slot+1)%16; }
    t->fx[slot]=(aow_ui_tactical_fx_t){col,row,fc,fr,val,0,max_frames,kind,true};
}

static void update_fx(aow_ui_session_t *s, aow_ui_tactical_state_t *t, const aow_tactical_battle_t *b,
                      const field_t *field)
{
    for (size_t i=0;i<16;i++)
        if (t->fx[i].active && ++t->fx[i].frame>=t->fx[i].max_frames)
            t->fx[i].active=false;
    if (b->log_count<t->last_log_count) t->last_log_count=0;
    size_t count=b->log_count<AOW_SIM_COMBAT_LOG_MAX?b->log_count:AOW_SIM_COMBAT_LOG_MAX;
    for (size_t i=t->last_log_count;i<count;i++) {
        const aow_combat_log_entry_t *e=&b->log[i];
        if (e->event!=AOW_CMD_TACTICAL_ATTACK && e->event!=AOW_CMD_TACTICAL_CAST) continue;
        const fighter_t *a=NULL, *d=NULL;
        for (int j=0;j<field->count;j++) {
            if (field->roster[j].unit->id==e->actor_id) a=&field->roster[j];
            if (field->roster[j].unit->id==e->target_id) d=&field->roster[j];
        }
        if (!a || !d) continue;
        bool heal=e->event==AOW_CMD_TACTICAL_CAST && a->side==d->side;
        if (!heal && e->value>0) {
            t->flash_unit_id=e->target_id;
            t->flash_frames=6;
        }
        aow_ui_tc_fx_kind_t kind=e->event==AOW_CMD_TACTICAL_CAST?
            (heal?AOW_TC_FX_HEAL:AOW_TC_FX_FIRE):
            (distance_to(a,d->pos.x,d->pos.y)>1?AOW_TC_FX_RANGED:AOW_TC_FX_MELEE);
        spawn_fx(t,kind,a->pos.x,a->pos.y,d->pos.x,d->pos.y,0,30);
        int32_t value=e->value>0?(heal?e->value:-e->value):0;
        spawn_fx(t,AOW_TC_FX_DAMAGE_TEXT,a->pos.x,a->pos.y,d->pos.x,d->pos.y,value,30);
        if (d->unit->hp<=0) {
            spawn_fx(t,AOW_TC_FX_DEATH,a->pos.x,a->pos.y,d->pos.x,d->pos.y,0,30);
            bool later_hit=false;
            for (size_t j=i+1;j<count;j++) {
                const aow_combat_log_entry_t *later=&b->log[j];
                if ((later->event==AOW_CMD_TACTICAL_ATTACK || later->event==AOW_CMD_TACTICAL_CAST) &&
                    later->target_id==e->target_id) { later_hit=true; break; }
            }
            if (!heal && (e->value>0 || e->event==AOW_CMD_TACTICAL_ATTACK) && !later_hit)
                aow_ui_session_play_ui_sfx(s,"Sfx/Hit_Death/D_Norm1.WAV");
        }
    }
    t->last_log_count=b->log_count;
}

static void draw_fx(aow_ui_session_t *s)
{
    static const char *const paths[]={"Images/SMOKE.ILB",NULL,"Images/A_FIRE.ILB",
        "Images/A_ICE.ILB","Images/A_lghtn.ILB","Images/A_death.ILB","Images/A_LIFE.ILB"};
    static const unsigned counts[]={42,0,45,33,6,12,30};
    static const aow_color_t colors[]={ {245,220,160,255},{255,220,100,255},
        {255,100,30,255},{100,200,255,255},{255,255,120,255},
        {160,100,180,255},{100,255,130,255} };
    aow_camera_t *cam=&s->renderer.camera;
    for (size_t i=0;i<16;i++) {
        const aow_ui_tactical_fx_t *fx=&s->tactical.fx[i];
        if (!fx->active) continue;
        double x,y;
        aow_camera_hex_to_screen(cam,fx->col,fx->row,&x,&y);
        if (fx->kind==AOW_TC_FX_DAMAGE_TEXT) {
            char text[32];
            if (fx->value) snprintf(text,sizeof text,"%+" PRId32,fx->value);
            else snprintf(text,sizeof text,"MISS");
            const aow_ilb_t *font=s->assets[AOW_UI_ASSET_FONT_BOLD].loaded?
                &s->assets[AOW_UI_ASSET_FONT_BOLD].library:NULL;
            aow_color_t color=fx->value<0?(aow_color_t){255,80,80,255}:
                fx->value>0?(aow_color_t){80,255,100,255}:(aow_color_t){180,180,180,255};
            aow_ui_draw_text_shadowed(&s->ui,font,(int)x-aow_ui_measure_text(&s->ui,font,text)/2,
                                      (int)y-(int)fx->frame*2,text,color);
            continue;
        }
        if ((unsigned)fx->kind>=AOW_TC_FX_DAMAGE_TEXT) continue;
        if (fx->kind==AOW_TC_FX_RANGED) {
            double sx,sy, fraction=fx->max_frames?(double)fx->frame/fx->max_frames:1;
            aow_camera_hex_to_screen(cam,fx->from_col,fx->from_row,&sx,&sy);
            x=sx+(x-sx)*fraction; y=sy+(y-sy)*fraction;
        }
        const char *key=paths[fx->kind]?aow_hex_renderer_ensure_sprite(&s->hex_renderer,
            paths[fx->kind],fx->max_frames?
                (unsigned)fx->frame*counts[fx->kind]/fx->max_frames:0):NULL;
        aow_sprite_t *sprite=key?aow_sprite_cache_get(&s->renderer.cache,key):NULL;
        if (sprite) {
            int w=(int)(60*cam->zoom), h=(int)(65*cam->zoom);
            if (fx->kind==AOW_TC_FX_LIGHTNING) { w=(int)(43*cam->zoom); h=(int)(49*cam->zoom); }
            aow_renderer_draw_sprite(&s->renderer,sprite,(aow_rect_t){(int)x-w/2,(int)y-h/2,w,h},
                                     (aow_color_t){255,255,255,255});
        } else {
            int radius=fx->kind==AOW_TC_FX_RANGED?3:6+(fx->frame%5);
            aow_renderer_fill_rect(&s->renderer,(aow_rect_t){(int)x-radius,(int)y-1,2*radius+1,3},colors[fx->kind]);
            aow_renderer_fill_rect(&s->renderer,(aow_rect_t){(int)x-1,(int)y-radius,3,2*radius+1},colors[fx->kind]);
        }
    }
}

static void draw_field(aow_ui_session_t *s, const field_t *field)
{
    const aow_tactical_battle_t *b=&s->sim.battle;
    aow_camera_t *cam=&s->renderer.camera;
    (void)aow_hex_renderer_draw(&s->hex_renderer,&s->tactical.map,cam);
    if (field->actor && s->assets[AOW_UI_ASSET_COMBAT].loaded) {
        double x,y;
        aow_camera_hex_to_screen(cam,field->actor->pos.x,field->actor->pos.y,&x,&y);
        int w=(int)(39*cam->zoom), h=(int)(37*cam->zoom);
        (void)aow_ui_draw_asset_slot(&s->ui,&s->assets[AOW_UI_ASSET_COMBAT],2,
                                    (aow_rect_t){(int)x-w/2,(int)y-h/2,w,h});
    }
    aow_hex_bounds_t bounds=aow_camera_visible_hex_rect(cam,FIELD_W,FIELD_H);
    for (int y=bounds.min_row;y<=bounds.max_row;y++) for (int x=bounds.min_col;x<=bounds.max_col;x++) {
        if (!inside(x,y)) continue;
        int k=y*FIELD_W+x;
        bool wall=wall_at(b,x,y);
        bool valid=(s->tactical.highlights.bits[k/8]>>(k%8))&1;
        if (!valid && !wall) continue;
        double sx,sy;
        aow_camera_hex_to_screen(cam,x,y,&sx,&sy);
        int px=(int)sx, py=(int)sy;
        if (wall) {
            const char *wall_path=b->wall_type==AOW_WALL_STONE?"Images/TCombat/City/c_Swall1.ILB":"Images/TCombat/City/c_Wwall1.ILB";
            const char *key=aow_hex_renderer_ensure_sprite(&s->hex_renderer,wall_path,0);
            if (!key) key=aow_hex_renderer_ensure_sprite(&s->hex_renderer,wall_path,UINT32_MAX);
            aow_sprite_t *sprite=key?aow_sprite_cache_get(&s->renderer.cache,key):NULL;
            if (sprite) {
                int width=(int)(cam->hex_w*cam->zoom), height=(int)(cam->hex_h*cam->zoom);
                aow_renderer_draw_sprite(&s->renderer,sprite,
                    (aow_rect_t){px-width/2,py-height/2,width,height},(aow_color_t){255,255,255,255});
            }
            else {
                aow_color_t color=b->wall_type==AOW_WALL_STONE?(aow_color_t){190,190,195,255}:
                                                               (aow_color_t){172,107,52,255};
                int width=(int)(cam->hex_w*cam->zoom);
                aow_renderer_fill_rect(&s->renderer,(aow_rect_t){px-width/2,py-4,width-1,8},color);
            }
        }
        if (!valid) continue;
        if (field->occupied[k])
            aow_soft_stroke_rect(&s->renderer.framebuffer,(aow_rect_t){px-14,py-14,29,29},
                                 (aow_color_t){255,85,65,255});
        else aow_renderer_fill_rect(&s->renderer,(aow_rect_t){px-2,py-2,5,5},(aow_color_t){96,237,175,255});
    }
    if (field->has_hover && field->actor) {
        int x=s->tactical.hover.x, y=s->tactical.hover.y, k=y*FIELD_W+x;
        int occupant=field->occupied[k];
        const fighter_t *target=occupant?&field->roster[occupant-1]:NULL;
        bool enemy=target && target->unit->hp>0 && target->side!=field->actor->side;
        bool move=!occupant && ((s->tactical.highlights.bits[k/8]>>(k%8))&1);
        if (enemy || move) {
            double sx,sy;
            aow_camera_hex_to_screen(cam,x,y,&sx,&sy);
            aow_color_t stroke=enemy?(aow_color_t){255,85,70,240}:(aow_color_t){190,235,110,210};
            aow_color_t fill=enemy?(aow_color_t){220,45,45,36}:(aow_color_t){60,200,90,28};
            aow_soft_draw_hex(&s->renderer.framebuffer,sx,sy,cam->hex_w*cam->zoom,
                              cam->hex_h*cam->zoom,stroke,fill);
        }
    }
    draw_fx(s);
    if (s->tactical.flash_frames>0) for (int i=0;i<field->count;i++) {
        const fighter_t *f=&field->roster[i];
        if (f->unit->id!=s->tactical.flash_unit_id || f->unit->hp<=0) continue;
        double x,y;
        aow_camera_hex_to_screen(cam,f->pos.x,f->pos.y,&x,&y);
        if (s->tactical.move_active && f->unit->id==s->tactical.move_unit_id) {
            float remaining=1.0f-s->tactical.move_t;
            double inv=(double)(remaining*remaining*remaining);
            x+=(s->tactical.move_from_x-s->tactical.move_to_x)*inv*cam->zoom;
            y+=(s->tactical.move_from_y-s->tactical.move_to_y)*inv*cam->zoom;
        }
        aow_soft_draw_hex(&s->renderer.framebuffer,x,y,cam->hex_w*cam->zoom,cam->hex_h*cam->zoom,
                          (aow_color_t){0,0,0,0},(aow_color_t){190,24,44,255});
        aow_soft_draw_hex(&s->renderer.framebuffer,x,y,cam->hex_w*cam->zoom-2,cam->hex_h*cam->zoom-2,
                          (aow_color_t){0,0,0,0},(aow_color_t){255,205,70,255});
        break;
    }
}

static void overlays(aow_ui_session_t *s)
{
    aow_ui_ctx_t *u=&s->ui;
    if (s->input.radial.open) {
        aow_radial_item_t items[AOW_RADIAL_MAX_SLICES];
        size_t count=s->input.radial.count < AOW_RADIAL_MAX_SLICES ? s->input.radial.count : AOW_RADIAL_MAX_SLICES;
        for (size_t i=0;i<count;i++) items[i]=(aow_radial_item_t){s->input.radial.slices[i].label,(uint32_t)s->input.radial.slices[i].action,true};
        aow_radial_overlay_t menu={.items=items,.item_count=count,
            .center_x=(int32_t)s->input.radial.center_x,.center_y=(int32_t)s->input.radial.center_y,
            .radius=aow_ui_scaled(u,72),.selected_index=s->input.radial.highlighted,.visible=true};
        aow_renderer_draw_radial_menu(&s->renderer,&menu);
    }
    if (s->input.cheat_sheet_visible) {
        aow_cheat_binding_t bindings[16]; size_t count=0;
        const aow_cheat_sheet_entry_t *entries=aow_input_cheat_sheet_for_mode(s->input.mode,&count);
        if (count>16) count=16;
        for (size_t i=0;i<count;i++) bindings[i]=(aow_cheat_binding_t){entries[i].glyph,entries[i].label};
        aow_cheat_sheet_t sheet={.title="Controls",.bindings=bindings,.binding_count=count,.visible=true};
        aow_renderer_draw_cheat_sheet(&s->renderer,&sheet);
    }
}

static const char *const actions[]={"Move","Attack","Defend","Wait","Cast","Retreat","Auto-Combat"};

static void combat_log(aow_ui_session_t *s, aow_rect_t area)
{
    const aow_tactical_battle_t *b=&s->sim.battle;
    int count=(int)(b->log_count>AOW_SIM_COMBAT_LOG_MAX?AOW_SIM_COMBAT_LOG_MAX:b->log_count);
    aow_ui_list_begin(&s->ui,area,count,&s->tactical.log_scroll);
    for (int i=0;i<count;i++) {
        const aow_combat_log_entry_t *entry=&b->log[count-1-i];
        const char *name=entry->event>=AOW_CMD_TACTICAL_MOVE && entry->event<=AOW_CMD_TACTICAL_AUTO_RESOLVE?
                         actions[entry->event-AOW_CMD_TACTICAL_MOVE]:"Event";
        char line[128];
        snprintf(line,sizeof line,"R%u   #%u  %s  #%u   %d",entry->round,entry->actor_id,
                 name,entry->target_id,entry->value);
        (void)aow_ui_list_item(&s->ui,i,line,false);
    }
}

static void act(aow_ui_session_t *s, const field_t *field, aow_sim_cmd_kind_t kind,
                uint32_t target, aow_sim_pos_t pos, int argument)
{
    aow_sim_t *sim=&s->sim;
    if (kind==AOW_CMD_TACTICAL_AUTO_RESOLVE) {
        (void)aow_sim_combat_auto_resolve(sim);
        return;
    }
    if (!field->actor) return;
    const aow_sim_unit_t *actor=field->actor->unit;
    double from_x=0,from_y=0;
    if (kind==AOW_CMD_TACTICAL_MOVE)
        aow_camera_hex_to_world(&s->renderer.camera,field->actor->pos.x,field->actor->pos.y,&from_x,&from_y);
    aow_sim_cmd_t cmd={.kind=kind,.tick=sim->sim_tick,.combat_id=sim->battle.combat_id,
        .actor_id=actor->id,.player=actor->owner,.target_id=target,.destination=pos,.argument=argument};
    if (kind==AOW_CMD_TACTICAL_CAST) {
        if (!sim->rules || !sim->rules->spell_count || !field->enemy) return;
        size_t index=s->spellbook.index<sim->rules->spell_count?s->spellbook.index:0;
        cmd.value=sim->rules->spells[index].id;
    }
    /* The defending side can act during another player's strategic turn. */
    if (aow_sim_combat_step(sim,&cmd)) {
        if (kind==AOW_CMD_TACTICAL_MOVE) {
            if (s->tactical.move_active && s->tactical.move_unit_id==actor->id) {
                float remaining=1.0f-s->tactical.move_t;
                double inv=(double)(remaining*remaining*remaining);
                from_x=s->tactical.move_to_x+(s->tactical.move_from_x-s->tactical.move_to_x)*inv;
                from_y=s->tactical.move_to_y+(s->tactical.move_from_y-s->tactical.move_to_y)*inv;
            }
            s->tactical.move_unit_id=actor->id;
            s->tactical.move_from_x=from_x; s->tactical.move_from_y=from_y;
            aow_camera_hex_to_world(&s->renderer.camera,pos.x,pos.y,
                                    &s->tactical.move_to_x,&s->tactical.move_to_y);
            s->tactical.move_t=0.0f; s->tactical.move_active=true;
            aow_ui_session_play_ui_sfx(s,"Sfx/Moves/FStep1.wav");
        }
        else if (kind==AOW_CMD_TACTICAL_ATTACK)
            aow_ui_session_play_ui_sfx(s,argument ? "Sfx/Attack/Arrow01.WAV" : "Sfx/Attack/A_Sword1.WAV");
        else if (kind==AOW_CMD_TACTICAL_CAST) aow_ui_session_play_ui_sfx(s,"Sfx/Attack/Magic01.WAV");
    }
}

static void field_click(aow_ui_session_t *s, const field_t *field)
{
    aow_ui_tactical_state_t *t=&s->tactical;
    aow_sim_pos_t pos={0};
    aow_camera_screen_to_hex(&s->renderer.camera,s->ui.click_x,s->ui.click_y,&pos.x,&pos.y);
    if (!inside(pos.x,pos.y)) return;
    t->hover=pos;
    int k=pos.y*FIELD_W+pos.x;
    int occupant=field->occupied[k];
    if (!occupant && wall_at(&s->sim.battle,pos.x,pos.y) && field->enemy && !field->actor->side) {
        act(s,field,AOW_CMD_TACTICAL_ATTACK,t->target_id,pos,1);
        return;
    }
    if (!(t->highlights.bits[k/8]&(1u<<(k%8)))) return;
    if (occupant) {
        t->target_id=field->roster[occupant-1].unit->id;
        act(s,field,AOW_CMD_TACTICAL_ATTACK,t->target_id,pos,0);
    } else act(s,field,AOW_CMD_TACTICAL_MOVE,AOW_SIM_NO_ID,pos,0);
}

static void battle_header(aow_ui_session_t *s, const field_t *field, int width)
{
    const aow_tactical_battle_t *b=&s->sim.battle;
    aow_ui_ctx_t *u=&s->ui;
    char line[160];
    const aow_ilb_t *saved_font=u->font;
    if (s->assets[AOW_UI_ASSET_FONT_BOLD].loaded) u->font=&s->assets[AOW_UI_ASSET_FONT_BOLD].library;
    aow_ui_draw_panel(u,(aow_rect_t){0,0,width,66},panel);
    aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],(aow_rect_t){0,0,width,66},false);
    int living[2]={0,0};
    for (int i=0;i<field->count;i++) if (field->roster[i].unit->hp>0) living[field->roster[i].side]++;
    if (b->wall_type!=AOW_WALL_NONE)
        snprintf(line,sizeof line,"Siege   Round %u   %s walls %d/%d %s",b->round,
                 b->wall_type==AOW_WALL_STONE?"Stone":"Wood",b->wall_hp,b->wall_max_hp,
                 b->wall_breached?"(breached)":"");
    else snprintf(line,sizeof line,"Battle   Round %u",b->round);
    aow_ui_draw_label(u,(aow_rect_t){112,3,width-120,24},line,text_color);
    if (!b->active || !field->actor) {
        snprintf(line,sizeof line,"%s   Attacker %d vs Defender %d",b->active?"Waiting":"Battle ended",living[0],living[1]);
        aow_ui_draw_label(u,(aow_rect_t){112,30,width-120,26},line,text_color);
        u->font=saved_font;
        return;
    }
    const aow_sim_unit_t *unit=field->actor->unit;
    aow_rect_t portrait={8,7,48,52};
    (void)aow_ui_draw_asset_slot(u,&s->assets[AOW_UI_ASSET_UNITBGS],0,portrait);
    if (u->drawing) {
        const char *key=resolve_unit_sprite_key(s,unit);
        aow_sprite_t *sprite=key?aow_sprite_cache_get(&s->renderer.cache,key):NULL;
        if (sprite) aow_renderer_draw_sprite(&s->renderer,sprite,portrait,(aow_color_t){255,255,255,255});
    }
    aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],portrait,false);
    const aow_unit_def_t *def=s->has_rules?unit_def(&s->rules,unit):NULL;
    int race=def?def->race_id:owner_race(&s->sim,unit->owner);
    if (race<0) race=owner_race(&s->sim,unit->owner);
    (void)aow_ui_draw_asset_slot(u,&s->assets[AOW_UI_ASSET_SHIELDSM],(uint32_t)(26+(race<0?0:race%13)),(aow_rect_t){62,10,40,44});
    snprintf(line,sizeof line,"%s #%u   Attacker %d vs Defender %d",b->active_side?"Defender":"Attacker",unit->id,living[0],living[1]);
    aow_ui_draw_label(u,(aow_rect_t){112,23,width-120,18},line,text_color);
    const char *names[]={"HP","MP","AT","DF","DM","RS"};
    int values[]={unit->hp,unit->mp,unit->stats.attack,unit->stats.defense,unit->stats.damage,unit->stats.resistance};
    const int slots[]={4,5,0,1,2,3};
    int stat_width=(width-120)/6;
    for (int i=0;i<6 && stat_width>0;i++) {
        int x=112+i*stat_width;
        (void)aow_ui_draw_asset_slot(u,&s->assets[AOW_UI_ASSET_ICONS],(uint32_t)slots[i],(aow_rect_t){x,43,14,16});
        if (i<2) snprintf(line,sizeof line,"%s %d/%d",names[i],values[i],i?unit->max_mp:unit->max_hp);
        else snprintf(line,sizeof line,"%s %d",names[i],values[i]);
        aow_ui_draw_label(u,(aow_rect_t){x+15,41,stat_width-15,20},line,text_color);
    }
    u->font=saved_font;
}

static void do_tactical(aow_ui_session_t *s, bool draw)
{
    if (!s || !s->has_sim) return;
    aow_rect_t page=begin_page(s,draw);
    aow_ui_ctx_t *u=&s->ui;
    aow_tactical_battle_t *b=&s->sim.battle;
    bool first=!s->tactical.cell_cap;
    if (!allocate_field(s)) return;
    if (!draw) {
        if (s->tactical.move_active) {
            s->tactical.move_t+=0.12f;
            if (s->tactical.move_t>=1.0f) {
                s->tactical.move_active=false;
                s->tactical.move_t=1.0f;
            }
        }
        if (s->tactical.flash_frames>0) --s->tactical.flash_frames;
    }
    field_t field={0};
    sync_field(s,&field);
    if (!draw) update_fx(s,&s->tactical,b,&field);
    aow_camera_t *cam=&s->renderer.camera;
    if (first && cam->zoom>0) {
        double x,y;
        aow_camera_hex_to_world(cam,FIELD_W/2,31,&x,&y);
        aow_camera_pan_to(cam,x-cam->viewport_w/(2*cam->zoom),y-(cam->viewport_h-96)/(2*cam->zoom),true);
    }
    bool blocked=s->input.radial.open || s->input.cheat_sheet_visible || u->modal_open;
    int top=page.h-44-3*aow_ui_scaled(u,24);
    if (top<66) top=66;
    bool battlefield=u->mouse_valid && u->mouse_x>=0 && u->mouse_x<page.w &&
                     u->mouse_y>=66 && u->mouse_y<top;
    if (battlefield && !blocked) {
        int32_t hx,hy;
        aow_camera_screen_to_hex(cam,u->mouse_x,u->mouse_y,&hx,&hy);
        s->tactical.hover.x=hx;
        s->tactical.hover.y=hy;
        field.has_hover=inside(hx,hy);
    }
    if (battlefield || blocked) {
        u->tooltip[0]='\0';
        if (field.has_hover && field.actor) {
            int k=s->tactical.hover.y*FIELD_W+s->tactical.hover.x;
            int occupant=field.occupied[k];
            const fighter_t *enemy=occupant?&field.roster[occupant-1]:NULL;
            if (enemy && enemy->unit->hp>0 && enemy->side!=field.actor->side) {
                const aow_unit_def_t *def=s->has_rules?unit_def(&s->rules,enemy->unit):NULL;
                const char *target_name=def && def->name?def->name:"Unit";
                bool is_ranged=distance_to(field.actor,enemy->pos.x,enemy->pos.y)>1;
                snprintf(u->tooltip,sizeof u->tooltip,"%s HP %d/%d | Att %d vs Def %d [%s]",
                         target_name,enemy->unit->hp,enemy->unit->max_hp,
                         field.actor->unit->stats.attack,enemy->unit->stats.defense,
                         is_ranged?"Ranged":"Melee");
            }
        }
    }
    const aow_sim_player_t *player=find_player(&s->sim,b->active_side?b->defender_player:b->attacker_player);
    bool ai=b->active && player && player->is_ai && s->ai_hook.run_tactical_turn;
    if (draw) draw_field(s,&field);
    battle_header(s,&field,page.w);
    if (draw) {
        unsigned living[2]={0,0};
        for (int i=0;i<field.count;i++)
            if (field.roster[i].unit->hp>0) ++living[field.roster[i].side];
        const aow_sim_unit_t *unit=field.actor?field.actor->unit:NULL;
        const aow_unit_def_t *def=unit && s->has_rules?unit_def(&s->rules,unit):NULL;
        char line[256];
        snprintf(line,sizeof line,"Round %u  |  Active: %s (HP %d/%d, MP %d/%d)  |  Att %u vs Def %u",
                 b->round,unit?(def && def->name?def->name:"Unit"):"None",
                 unit?unit->hp:0,unit?unit->max_hp:0,unit?unit->mp:0,unit?unit->max_mp:0,
                 living[0],living[1]);
        aow_rect_t strip={0,4,page.w,24};
        aow_ui_draw_panel(u,strip,panel);
        aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],strip,false);
        aow_ui_draw_label(u,(aow_rect_t){8,4,page.w-16,24},line,text_color);
    }
    aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],(aow_rect_t){0,66,page.w,top-66},true);
    u->interactive=!draw && !blocked;
    combat_log(s,(aow_rect_t){0,top,page.w,page.h-44-top});
    aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],(aow_rect_t){0,top,page.w,page.h-44-top},false);
    int width=page.w/6;
    int action=-1;
    u->interactive=!draw && !blocked && b->active && !ai;
    for (int i=0;i<5;i++) {
        aow_rect_t button={i*width+2,page.h-40,width-4,36};
        if (aow_ui_button(u,button,actions[i+2])) action=i;
        aow_ui_tooltip(u,button,actions[i+2]);
    }
    u->interactive=!draw && !blocked;
    bool back=aow_ui_button(u,(aow_rect_t){5*width,page.h-40,width-3,36},"Return");
    aow_ui_tooltip(u,(aow_rect_t){5*width,page.h-40,width-3,36},"Return to the strategic map");
    aow_ui_draw_tooltip(u);
    u->interactive=!draw;
    if (draw) { overlays(s); return; }
    if (blocked) return;
    if (back || !b->active) {
        aow_ui_session_set_screen(s,s->sim.game_over?AOW_SCREEN_VICTORY:AOW_SCREEN_STRATEGIC);
        return;
    }
    if (ai)
        (void)s->ai_hook.run_tactical_turn(&s->sim,b->active_side,s->config.smart_ai,s->ai_hook.user);
    else if (action>=0)
        act(s,&field,(aow_sim_cmd_kind_t)(AOW_CMD_TACTICAL_DEFEND+action),
            s->tactical.target_id,(aow_sim_pos_t){0},0);
    else if (field.actor && u->clicked && u->click_y>=66 && u->click_y<top)
        field_click(s,&field);
    if (!b->active)
        aow_ui_session_set_screen(s,s->sim.game_over?AOW_SCREEN_VICTORY:AOW_SCREEN_STRATEGIC);
}

void aow_ui_tactical_update(aow_ui_session_t *s) { do_tactical(s,false); }
void aow_ui_tactical_render(aow_ui_session_t *s) { do_tactical(s,true); }

static void do_victory(aow_ui_session_t *s, bool draw)
{
    if (!s || !s->has_sim) return;
    aow_rect_t page=begin_page(s,draw);
    aow_ui_ctx_t *u=&s->ui;
    bool victory=s->sim.winner_player>=0;
    if (draw && (victory || !aow_ui_draw_asset_slot(u,&s->assets[AOW_UI_ASSET_ENDSCENE],30,page)) &&
        !aow_ui_draw_asset_slot(u,&s->assets[AOW_UI_ASSET_VICTORY],0,page))
        aow_ui_draw_backdrop(u,&s->assets[AOW_UI_ASSET_VICTORY],page);
    aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],page,false);
    bool campaign=s->sim.campaign.active || s->campaign.active;
    aow_campaign_session_t *transfer=s->sim.campaign.active?&s->sim.campaign:&s->campaign;
    const aow_sim_player_t *winner=find_player(&s->sim,s->sim.winner_player);
    const char *title_text=victory?"Victory":"Defeat";
    const aow_ilb_t *gold=s->assets[AOW_UI_ASSET_FONT_GOLD].loaded ?
        &s->assets[AOW_UI_ASSET_FONT_GOLD].library : NULL;
    int title_w=aow_ui_measure_text(u,gold,title_text);
    aow_ui_draw_text_shadowed(u,gold,(page.w-title_w)/2,20,title_text,text_color);
    if (draw && winner) {
        uint32_t race=(uint32_t)(winner->race_id>=0 ? winner->race_id : 0);
        const char *key=aow_hex_renderer_ensure_sprite(&s->hex_renderer,"Images/Faces/R_Faces.ILB",race%12);
        if (!key) key=aow_hex_renderer_ensure_sprite(&s->hex_renderer,"Images/Faces/R_Faces.ILB",UINT32_MAX);
        aow_sprite_t *portrait=key?aow_sprite_cache_get(&s->renderer.cache,key):NULL;
        aow_rect_t face={page.w/16,60,page.w/8,page.h/4};
        if (portrait) aow_renderer_draw_sprite(&s->renderer,portrait,face,(aow_color_t){255,255,255,255});
        aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],face,false);
        (void)aow_ui_draw_asset_slot(u,&s->assets[AOW_UI_ASSET_SHIELDSM],26+race%13,
                                    (aow_rect_t){page.w*13/16,60,page.w/8,page.w/8});
    }
    char line[192];
    snprintf(line,sizeof line,"Winner: %s",winner && winner->name?winner->name:"Unknown");
    aow_ui_draw_label(u,(aow_rect_t){page.w/4,60,page.w/2,28},line,text_color);
    snprintf(line,sizeof line,"Turns elapsed: %" PRIu32,s->sim.turn);
    aow_ui_draw_label(u,(aow_rect_t){page.w/4,88,page.w/2,28},line,text_color);

    int button_y=page.h-48;
    int button_w=(page.w-24)/3;
    bool ngplus=aow_ui_button(u,(aow_rect_t){8,button_y,button_w,40},"Endless Realm (NG+)");
    bool title=aow_ui_button(u,(aow_rect_t){16+button_w,button_y,button_w,40},"Return to Title");
    bool cont=false;
    if (campaign) {
        snprintf(line,sizeof line,"Campaign Transfer Points: %d / %d",
                 transfer->transfer_points_spent,transfer->transfer_points);
        aow_ui_draw_label(u,(aow_rect_t){page.w/4,120,page.w/2,28},line,text_color);
        size_t rows=s->sim.hero_count;
        size_t items=0;
        for (size_t i=0;i<rows;i++) {
            const aow_sim_hero_t *hero=&s->sim.heroes[i];
            for (size_t j=0;j<AOW_SIM_EQUIPMENT_SLOTS;j++) if (hero->equipment[j]>=0) items++;
            for (size_t j=0;j<AOW_SIM_BACKPACK_SLOTS;j++) if (hero->backpack[j]>=0) items++;
        }
        size_t total=rows+items;
        int scroll=s->victory.scroll;
        aow_rect_t list={page.w/4,152,page.w/2,button_y-160};
        aow_ui_list_begin(u,list,total>INT32_MAX?INT32_MAX:(int)total,&scroll);
        s->victory.scroll=scroll;
        int index=0;
        for (size_t i=0;i<rows;i++) {
            const aow_sim_hero_t *hero=&s->sim.heroes[i];
            const aow_sim_unit_t *unit=find_unit(&s->sim,hero->unit_id);
            const char *name="Hero";
            if (unit && s->sim.rules && unit->def_index>=0 &&
                (size_t)unit->def_index<s->sim.rules->hero_count &&
                s->sim.rules->heroes[unit->def_index].name)
                name=s->sim.rules->heroes[unit->def_index].name;
            snprintf(line,sizeof line,"Hero: %s (%u)",name,hero->unit_id);
            bool selected=false;
            for (size_t j=0;j<transfer->selected_hero_count;j++)
                if (transfer->selected_heroes[j]==hero->unit_id) selected=true;
            if (aow_ui_list_item(u,index,line,selected) && aow_campaign_transfer_select_hero(transfer,hero->unit_id))
                selected=true;
            index++;
            for (size_t slot=0;slot<AOW_SIM_EQUIPMENT_SLOTS+AOW_SIM_BACKPACK_SLOTS;slot++) {
                int32_t item=slot<AOW_SIM_EQUIPMENT_SLOTS?hero->equipment[slot]:hero->backpack[slot-AOW_SIM_EQUIPMENT_SLOTS];
                if (item<0) continue;
                const char *item_name="Item";
                if (s->sim.rules)
                    for (size_t k=0;k<s->sim.rules->item_count;k++)
                        if (s->sim.rules->items[k].id==item && s->sim.rules->items[k].name) { item_name=s->sim.rules->items[k].name; break; }
                snprintf(line,sizeof line,"  Item: %s (%d)",item_name,item);
                selected=false;
                for (size_t j=0;j<transfer->selected_item_count;j++)
                    if (transfer->selected_items[j]==item) selected=true;
                if (aow_ui_list_item(u,index,line,selected) && aow_campaign_transfer_select_item(transfer,item))
                    selected=true;
                index++;
            }
        }
        cont=aow_ui_button(u,(aow_rect_t){16+button_w*2,button_y,button_w,40},"Continue Campaign");
    }
    if (draw) return;
    if (ngplus) aow_ui_session_set_screen(s,AOW_SCREEN_NGPLUS_SETUP);
    else if (title) aow_ui_session_set_screen(s,AOW_SCREEN_TITLE);
    else if (cont) aow_ui_session_set_screen(s,AOW_SCREEN_CAMPAIGN);
}

void aow_ui_victory_update(aow_ui_session_t *s) { do_victory(s,false); }
void aow_ui_victory_render(aow_ui_session_t *s) { do_victory(s,true); }
