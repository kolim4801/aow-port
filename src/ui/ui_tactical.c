/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui/aow_ui.h"
#include "platform/aow_platform.h"
#include <ctype.h>
#include <inttypes.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static bool text_contains_ci(const char *text, const char *part)
{
    if (!text || !part) return false;
    for (; *text; ++text) {
        const char *a = text, *b = part;
        while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) { ++a; ++b; }
        if (!*b) return true;
    }
    return false;
}

static bool unit_is_disabled(const aow_sim_unit_t *u)
{
    return u && (u->tactical_status & (AOW_TC_ST_FROZEN | AOW_TC_ST_PARALYZED |
        AOW_TC_ST_PETRIFIED | AOW_TC_ST_WEBBED | AOW_TC_ST_PANICKED)) != 0;
}

enum {
    FIELD_W=AOW_SIM_TACTICAL_WIDTH, FIELD_H=AOW_SIM_TACTICAL_HEIGHT,
    CELLS=FIELD_W*FIELD_H, TEAM=(1+AOW_SIM_REINFORCEMENTS_MAX)*AOW_SIM_STACK_MAX
};

typedef struct {
    const aow_sim_unit_t *unit;
    aow_sim_pos_t pos;
    unsigned side;
} fighter_t;

static bool actor_can_act(const aow_tactical_battle_t *b, const fighter_t *a)
{
    return b && a && a->unit && b->result == AOW_COMBAT_ONGOING &&
           a->side == b->active_side && !a->unit->acted && !unit_is_disabled(a->unit);
}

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

static const aow_gfx_def_t *resolve_unit_gfx_def(const aow_ui_session_t *s, const aow_sim_unit_t *u,
                                                const aow_unit_def_t **out_def)
{
    const aow_unit_def_t *def = NULL;
    const aow_gfx_def_t *gfx = NULL;
    if (out_def) *out_def = NULL;
    if (!s || !u || !s->has_rules) return NULL;
    int32_t gfx_id=0;
    bool has_gfx=false;
    if (u->is_leader || u->hero_index>=0) {
        int32_t race=owner_race(&s->sim,u->owner);
        for (size_t i=0;i<s->rules.hero_resource_count;i++)
            if (s->rules.hero_resources[i].resource.id==u->resource_id) {
                gfx_id=s->rules.hero_resources[i].gfx_id; has_gfx=true; break;
            }
        if (!has_gfx && race>=0) for (size_t i=0;i<s->rules.hero_resource_count;i++)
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
        if (!gfx) for (size_t i=0;i<s->rules.unit_gfx_count;++i)
            if (s->rules.unit_gfx[i].resource.id==gfx_id) { gfx=&s->rules.unit_gfx[i]; break; }
    }
    if (out_def) *out_def = def;
    return gfx;
}

static bool resolve_unit_frame_anim(aow_ui_session_t *s, const aow_sim_unit_t *u, int32_t facing,
                                    aow_unit_anim_state_t anim, uint32_t anim_tick,
                                    aow_unit_anim_frame_t *out)
{
    if (!s || !u || !s->has_rules || !s->vfs) {
        *out = (aow_unit_anim_frame_t){0};
        return false;
    }
    const aow_unit_def_t *def;
    const aow_gfx_def_t *gfx = resolve_unit_gfx_def(s,u,&def);
    return aow_hex_renderer_resolve_unit_frame(&s->hex_renderer,&s->rules,gfx,def,
                                               facing,anim,anim_tick,out);
}

static const char *resolve_unit_sprite_key_anim(aow_ui_session_t *s, const aow_sim_unit_t *u,
                                                aow_unit_anim_state_t anim, uint32_t anim_tick)
{
    aow_unit_anim_frame_t out;
    return resolve_unit_frame_anim(s,u,u?u->facing:2,anim,anim_tick,&out) ? out.sprite_key : NULL;
}

static const char *resolve_unit_sprite_key(aow_ui_session_t *s, const aow_sim_unit_t *u)
{
    return resolve_unit_sprite_key_anim(s, u, AOW_UNIT_ANIM_IDLE, (uint32_t)s->frame_count);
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
    aow_free(t->hover_path);
    aow_free(t->hover_path_cost);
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

static uint8_t dying_frames_for(const aow_ui_tactical_state_t *t, uint32_t unit_id)
{
    for (size_t i = 0; i < 4; ++i)
        if (t->dying[i].frames > 0 && t->dying[i].unit_id == unit_id)
            return t->dying[i].frames;
    return 0;
}

static bool wall_at(const aow_tactical_battle_t *b, int x, int y)
{
    return inside(x, y) &&
           ((b->obstacle[y][x] & (AOW_TC_OBS_WALL | AOW_TC_OBS_GATE)) != 0) &&
           b->wall_hp_grid[y][x] > 0;
}

static bool actor_has_ability_ci(const aow_ui_session_t *s, const aow_sim_unit_t *u, const char *needle);

static void unit_render_offset(const aow_ui_tactical_state_t *t, const aow_camera_t *cam,
                               const fighter_t *f, bool walking, double *dx, double *dy)
{
    *dx=0.0;
    *dy=0.0;
    if (walking) {
        float remaining=1.0f-t->move_t;
        float ease=1.0f-remaining*remaining*remaining;
        double cur_x=t->move_from_x+(t->move_to_x-t->move_from_x)*ease;
        double cur_y=t->move_from_y+(t->move_to_y-t->move_from_y)*ease;
        double final_x,final_y;
        aow_camera_hex_to_world(cam,f->pos.x,f->pos.y,&final_x,&final_y);
        *dx=cur_x-final_x;
        *dy=cur_y-final_y;
    }
    if (t->lunge_frames && f->unit->id==t->lunge_unit_id) {
        float phase=(float)t->lunge_frames/8.0f;
        float amount=phase<0.5f?phase*2.0f:(1.0f-phase)*2.0f;
        *dx+=t->lunge_dx*amount;
        *dy+=t->lunge_dy*amount;
    }
}

static void sync_field(aow_ui_session_t *s, field_t *field)
{
    static const aow_hex_terrain_t tc_id_map[16] = {
        AOW_TERRAIN_WATER, AOW_TERRAIN_GRASS, AOW_TERRAIN_DESERT, AOW_TERRAIN_SNOW,
        AOW_TERRAIN_PLAINS, AOW_TERRAIN_WASTELAND, AOW_TERRAIN_SNOW,
        AOW_TERRAIN_PLAINS, AOW_TERRAIN_UNDERGROUND, AOW_TERRAIN_LAVA,
        AOW_TERRAIN_WATER, AOW_TERRAIN_UNDERGROUND, AOW_TERRAIN_PLAINS,
        AOW_TERRAIN_SNOW, AOW_TERRAIN_WATER, AOW_TERRAIN_PLAINS
    };
    aow_ui_tactical_state_t *t=&s->tactical;
    aow_hex_render_map_t *map=&t->map;
    const aow_tactical_battle_t *b=&s->sim.battle;
    collect_team(&s->sim,field,0);
    collect_team(&s->sim,field,1);
    const fighter_t *a=field->actor;
    uint32_t next_id=a?a->unit->id:AOW_SIM_NO_ID;
    if (next_id!=t->unit_id) { t->selected_spell_id=0; t->spell_picker_open=false; }
    t->unit_id=next_id;
    map->has_selection=a!=NULL;
    map->selected_col=a?a->pos.x:0;
    map->selected_row=a?a->pos.y:0;
    map->unit_count=0;
    map->water_anim_frame=(uint32_t)(s->frame_count/8);
    map->anim_tick=(uint32_t)s->frame_count;
    uint64_t nearest=UINT64_MAX;
    for (int i=0;i<field->count;i++) {
        const fighter_t *f=&field->roster[i];
        const aow_sim_unit_t *u=f->unit;
        uint8_t dframes=u->hp<=0?dying_frames_for(t,u->id):0;
        if (u->hp<=0 && !dframes) continue;
        const aow_unit_def_t *def=s->has_rules?unit_def(&s->rules,u):NULL;
        int32_t race=def?def->race_id:owner_race(&s->sim,u->owner);
        if (race<0) race=owner_race(&s->sim,u->owner);
        bool walking=t->move_active && u->id==t->move_unit_id;
        int32_t facing=walking?t->move_facing:u->facing;
        aow_unit_anim_state_t anim=AOW_UNIT_ANIM_IDLE;
        uint32_t anim_tick=map->anim_tick;
        if (dframes) {
            anim=AOW_UNIT_ANIM_DEATH;
            anim_tick=36u-dframes;
        } else if (t->hurt_frames>0 && u->id==t->hurt_unit_id)
            anim=AOW_UNIT_ANIM_HURT;
        else if (t->attack_anim_frames && u->id==t->attack_anim_unit_id)
            anim=(aow_unit_anim_state_t)t->attack_anim_kind;
        else if (walking)
            anim=AOW_UNIT_ANIM_WALK;
        aow_unit_anim_frame_t uframe;
        (void)resolve_unit_frame_anim(s,u,facing,anim,anim_tick,&uframe);
        double offset_x,offset_y;
        unit_render_offset(t,&s->renderer.camera,f,walking,&offset_x,&offset_y);
        t->render_units[map->unit_count++]=(aow_hex_render_unit_t){
            .col=f->pos.x,.row=f->pos.y,.owner=(uint32_t)u->owner,.selected=f==a,
            .race_id=(uint8_t)(race<0?0:race>UINT8_MAX?UINT8_MAX:race),
            .is_leader=u->is_leader || u->hero_index>=0,
            .flip_x=false,
            .hp_pips=pips(u->hp,u->max_hp),.mp_pips=pips(u->mp,u->max_mp),
            .hp_max=8,.mp_max=8,.stack_count=1,
            .sprite_key=uframe.sprite_key,.shadow_sprite_key=uframe.shadow_key,
            .overlay_sprite_key=uframe.overlay_key,.overlay_ox=uframe.overlay_ox,.overlay_oy=uframe.overlay_oy,
            .offset_x=offset_x,.offset_y=offset_y};
        if (a && f->side!=a->side) {
            uint64_t d=distance_to(a,f->pos.x,f->pos.y);
            if (d && d<nearest) { nearest=d; field->enemy=f; }
        }
    }
    t->target_id=field->enemy?field->enemy->unit->id:AOW_SIM_NO_ID;
    memset(t->highlights.bits,0,(CELLS+7)/8);
    bool can_act = actor_can_act(b, a);
    int budget = a ? a->unit->mp : 0;
    if (can_act && budget > 0) {
        bool is_air = (a->unit->movement & AOW_MOVE_FLY) ||
            actor_has_ability_ci(s, a->unit, "flying") || actor_has_ability_ci(s, a->unit, "floating");
        bool can_water = is_air || (a->unit->movement & AOW_MOVE_SWIM) ||
            actor_has_ability_ci(s, a->unit, "swimming") || actor_has_ability_ci(s, a->unit, "amphibious");
        bool can_land = is_air || (a->unit->movement & AOW_MOVE_WALK) || actor_has_ability_ci(s, a->unit, "amphibious") ||
            !(a->unit->movement & AOW_MOVE_SWIM);
        bool can_bypass_wall = is_air || actor_has_ability_ci(s, a->unit, "wall climbing") ||
            actor_has_ability_ci(s, a->unit, "phase") || actor_has_ability_ci(s, a->unit, "teleport") ||
            actor_has_ability_ci(s, a->unit, "pass wall") || actor_has_ability_ci(s, a->unit, "ethereal");
        int scale = 2;
        if (a->unit->tactical_status & AOW_TC_ST_HASTED) scale *= 2;
        if (a->unit->tactical_status & AOW_TC_ST_SLOWED) scale /= 2;

        int start = a->pos.y * FIELD_W + a->pos.x;
        int32_t best[CELLS];
        int next[CELLS];
        for (int i = 0; i < CELLS; ++i) best[i] = INT32_MAX;
        best[start] = 0;
        next[start] = -1;
        int heads[7] = {start, -1, -1, -1, -1, -1, -1};
        int tails[7] = {start, -1, -1, -1, -1, -1, -1};
        int pending = 1;
        /* A tile's entry cost depends only on the destination, so first discovery is optimal. */
        for (int cost = 0; pending > 0; ++cost) {
            int bucket = cost % 7;
            while (heads[bucket] >= 0) {
                int cur = heads[bucket];
                heads[bucket] = next[cur];
                if (heads[bucket] < 0) tails[bucket] = -1;
                --pending;
                int cx = cur % FIELD_W, cy = cur / FIELD_W;
                for (int dir = 0; dir < 6; ++dir) {
                    aow_hex_t neighbor = aow_hex_neighbor((aow_hex_t){cx, cy}, (aow_hex_direction_t)dir);
                    int nx = neighbor.x, ny = neighbor.y;
                    if (!inside(nx, ny)) continue;
                    int ni = ny * FIELD_W + nx;
                    if (field->occupied[ni] || best[ni] != INT32_MAX) continue;
                    uint8_t flags = b->obstacle[ny][nx];
                    if ((flags & AOW_TC_OBS_IMPASSABLE) || (!can_bypass_wall && wall_at(b, nx, ny)) ||
                        ((flags & AOW_TC_OBS_WATER) ? !can_water : !can_land)) continue;
                    int raw = (flags & ((1u << 4) | AOW_TC_OBS_WATER)) ? 3 : 2;
                    int step = (raw * 2 + scale - 1) / scale;
                    int nc = best[cur] + step;
                    if (nc > budget) continue;
                    best[ni] = nc;
                    t->highlights.bits[ni / 8] |= (uint8_t)(1u << (ni % 8));
                    int to = nc % 7;
                    if (tails[to] >= 0) next[tails[to]] = ni;
                    else heads[to] = ni;
                    tails[to] = ni;
                    next[ni] = -1;
                    ++pending;
                }
            }
        }
    }
    for (int y=0;y<FIELD_H;y++) for (int x=0;x<FIELD_W;x++) {
        int k=y*FIELD_W+x;
        const aow_map_level_t *mlvl = (b->has_map && b->map.level_count && b->map.levels[0].hexes)
            ? &b->map.levels[0] : NULL;
        const aow_map_hex_t *mh = (mlvl && (uint32_t)x < mlvl->width && (uint32_t)y < mlvl->height)
            ? &mlvl->hexes[(size_t)y * mlvl->width + (size_t)x] : NULL;
        uint8_t variant = (uint8_t)(((unsigned)x * 7u + (unsigned)y * 13u) & 3u);
        aow_hex_terrain_t terr = tc_id_map[b->terrain[y][x] & 15u];
        const char *terrain_key = NULL;
        if (b->obstacle[y][x] & AOW_TC_OBS_WATER) {
            terr = AOW_TERRAIN_WATER;
        } else if (mh && (mh->terrain_id < 0 || mh->terrain_id >= 16)) {
            const aow_terrain_def_t *tdef = s->has_rules ? aow_ruleset_find_terrain(&s->rules, mh->terrain_id, true) : NULL;
            if (!tdef && s->has_rules) tdef = aow_ruleset_find_terrain(&s->rules, mh->terrain_id, false);
            terr = AOW_TERRAIN_GRASS;
            if (tdef && tdef->label) {
                if (text_contains_ci(tdef->label, "water")) terr = AOW_TERRAIN_WATER;
                else if (text_contains_ci(tdef->label, "desert")) terr = AOW_TERRAIN_DESERT;
                else if (text_contains_ci(tdef->label, "snow") || text_contains_ci(tdef->label, "ice")) terr = AOW_TERRAIN_SNOW;
                else if (text_contains_ci(tdef->label, "waste")) terr = AOW_TERRAIN_WASTELAND;
                else if (text_contains_ci(tdef->label, "lava")) terr = AOW_TERRAIN_LAVA;
                else if (text_contains_ci(tdef->label, "rock") || text_contains_ci(tdef->label, "cave")) terr = AOW_TERRAIN_UNDERGROUND;
                else if (text_contains_ci(tdef->label, "steppe") || text_contains_ci(tdef->label, "earth") || text_contains_ci(tdef->label, "dirt")) terr = AOW_TERRAIN_PLAINS;
            }
            if (mh->terrain_class_id == 0x00220136u && b->wall_type != AOW_WALL_NONE) {
                terrain_key = aow_hex_renderer_ensure_sprite(&s->hex_renderer,
                    "Images/TCombat/Base_hex/H_Gr.ILB", variant);
            }
        }
        const char *ov_key = NULL, *st_key = NULL;
        if (b->wall_max_hp_grid[y][x] > 0) {
            static const char *const wpaths[2][3] = {
                {"Images/TCombat/City/c_Wwall1.ILB", "Images/TCombat/City/c_Wwall2.ILB", "Images/TCombat/City/c_Wwall3.ILB"},
                {"Images/TCombat/City/c_Swall1.ILB", "Images/TCombat/City/c_Swall2.ILB", "Images/TCombat/City/c_Swall3.ILB"}
            };
            int hp = b->wall_hp_grid[y][x], max = b->wall_max_hp_grid[y][x];
            const char *wall_path = wpaths[b->wall_type == AOW_WALL_STONE][hp <= 0 ? 2 : hp <= max / 2 ? 1 : 0];
            st_key = aow_hex_renderer_ensure_sprite(&s->hex_renderer, wall_path, 0);
            if (!st_key) st_key = aow_hex_renderer_ensure_sprite(&s->hex_renderer, wall_path, UINT32_MAX);
        } else if (b->obstacle[y][x] & AOW_TC_OBS_IMPASSABLE) {
            ov_key = aow_hex_renderer_ensure_sprite(&s->hex_renderer,
                "Images/TCombat/Gr/zgr_brk.ILB", (uint32_t)((x * 5 + y * 11) % 3));
            if (!ov_key) ov_key = aow_hex_renderer_ensure_sprite(&s->hex_renderer,
                "Images/TCombat/Gr/zgr_ston.ILB", (uint32_t)((x * 5 + y * 11) % 6));
        } else if ((b->obstacle[y][x] & (1u << 4)) &&
                   !(mh && mh->terrain_class_id == 0x00220136u && b->wall_type != AOW_WALL_NONE)) {
            const char *tree_path = ((x + y) & 1) ? "Images/TCombat/Gr/zgr_Pine.ILB" : "Images/TCombat/Gr/zgr_Tre.ILB";
            ov_key = aow_hex_renderer_ensure_sprite(&s->hex_renderer, tree_path, (uint32_t)((x * 3 + y * 7) % 5));
        }
        map->layers[0][k] = (aow_hex_render_cell_t){
            .terrain = terr, .variant = variant, .fog = AOW_FOG_VISIBLE, .owner = UINT32_MAX,
            .terrain_sprite_key = terrain_key,
            .overlay_sprite_key = ov_key,
            .structure_sprite_key = st_key
        };
        int occupant=field->occupied[k];
        if (!can_act || !occupant || (x==a->pos.x && y==a->pos.y)) continue;
        bool valid=field->roster[occupant-1].side!=a->side &&
            aow_sim_combat_preview(&s->sim,a->unit->id,field->roster[occupant-1].unit->id).can_attack;
        if (valid) t->highlights.bits[k/8]|=(uint8_t)(1u<<(k%8));
    }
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

static const char *pick_sfx_vfs(const aow_ui_session_t *s, const char *path, const char *fallback)
{
    if (s && s->vfs && path && aow_vfs_exists(s->vfs, path)) return path;
    return fallback;
}

static const char *pick_unit_move_sfx(const aow_ui_session_t *s, const aow_sim_unit_t *u)
{
    const aow_unit_def_t *def = s && s->has_rules && u ? unit_def(&s->rules, u) : NULL;
    const char *n = def && def->name ? def->name : "";
    if ((u && aow_sim_unit_is_machine(&s->sim, u)) || text_contains_ci(n, "catapult") ||
        text_contains_ci(n, "ballista") || text_contains_ci(n, "cannon") || text_contains_ci(n, "battering ram") ||
        text_contains_ci(n, "wagon") || text_contains_ci(n, "chariot"))
        return pick_sfx_vfs(s, "Sfx/Moves/HvyWh1.WAV", "Sfx/Moves/FStep1.wav");
    if (text_contains_ci(n, "fairy") || text_contains_ci(n, "sprite") || text_contains_ci(n, "pixie"))
        return pick_sfx_vfs(s, "Sfx/Moves/Flutter.WAV",
                            pick_sfx_vfs(s, "Sfx/Moves/Wing1.WAV", "Sfx/Moves/FStep1.wav"));
    if ((u && actor_has_ability_ci(s, u, "fly")) || text_contains_ci(n, "winged") ||
        text_contains_ci(n, "dragon") || text_contains_ci(n, "bird") || text_contains_ci(n, "wyvern") ||
        text_contains_ci(n, "giant bat") || text_contains_ci(n, "vampire bat") ||
        text_contains_ci(n, "eagle") || text_contains_ci(n, "griffin") || text_contains_ci(n, "air "))
        return pick_sfx_vfs(s, "Sfx/Moves/Wing1.WAV", "Sfx/Moves/FStep1.wav");
    if ((u && actor_has_ability_ci(s, u, "swim")) || text_contains_ci(n, "ship") ||
        text_contains_ci(n, "merman") || text_contains_ci(n, "kraken") || text_contains_ci(n, "octopus") ||
        text_contains_ci(n, "water"))
        return pick_sfx_vfs(s, "Sfx/Moves/M_Swim1.WAV", "Sfx/Moves/FStep1.wav");
    if (text_contains_ci(n, "horse") || text_contains_ci(n, "cavalry") || text_contains_ci(n, "knight") ||
        text_contains_ci(n, "centaur") || text_contains_ci(n, "unicorn") || text_contains_ci(n, "rider"))
        return pick_sfx_vfs(s, "Sfx/Moves/Horse1.WAV", "Sfx/Moves/FStep1.wav");
    if (text_contains_ci(n, "spider") || text_contains_ci(n, "insect") || text_contains_ci(n, "scarab") ||
        text_contains_ci(n, "beetle"))
        return pick_sfx_vfs(s, "Sfx/Moves/Insect1.WAV", "Sfx/Moves/FStep1.wav");
    if (text_contains_ci(n, "slime") || text_contains_ci(n, "ooze") || text_contains_ci(n, "blob"))
        return pick_sfx_vfs(s, "Sfx/Moves/SlimeS1.WAV", "Sfx/Moves/FStep1.wav");
    if (text_contains_ci(n, "crawl") || text_contains_ci(n, "snake") || text_contains_ci(n, "worm"))
        return pick_sfx_vfs(s, "Sfx/Moves/Crawl1.WAV", "Sfx/Moves/FStep1.wav");
    return "Sfx/Moves/FStep1.wav";
}

static const char *pick_unit_hit_death_sfx(const aow_ui_session_t *s, const aow_sim_unit_t *u, bool died)
{
    const aow_unit_def_t *def = s && s->has_rules && u ? unit_def(&s->rules, u) : NULL;
    const char *n = def && def->name ? def->name : "";
    if ((u && aow_sim_unit_is_undead(&s->sim, u)) || text_contains_ci(n, "undead") ||
        text_contains_ci(n, "skeleton") || text_contains_ci(n, "zombie") || text_contains_ci(n, "wraith") ||
        text_contains_ci(n, "lich") || text_contains_ci(n, "vampire") || text_contains_ci(n, "ghost"))
        return pick_sfx_vfs(s, died ? "Sfx/Hit_Death/D_Undead.WAV" : "Sfx/Hit_Death/H_Undead.WAV",
                            died ? "Sfx/Hit_Death/D_Norm1.WAV" : "Sfx/Hit_Death/H_Norm1.WAV");
    if (text_contains_ci(n, "horse") || text_contains_ci(n, "cavalry") || text_contains_ci(n, "knight") ||
        text_contains_ci(n, "centaur") || text_contains_ci(n, "unicorn"))
        return pick_sfx_vfs(s, died ? "Sfx/Hit_Death/HorseDie.WAV" : "Sfx/Hit_Death/HorseHit.WAV",
                            died ? "Sfx/Hit_Death/D_Norm1.WAV" : "Sfx/Hit_Death/H_Norm1.WAV");
    if (text_contains_ci(n, "elephant") || text_contains_ci(n, "mammoth"))
        return pick_sfx_vfs(s, died ? "Sfx/Hit_Death/ElepDie.WAV" : "Sfx/Hit_Death/ElepHit.WAV",
                            died ? "Sfx/Hit_Death/D_Norm1.WAV" : "Sfx/Hit_Death/H_Norm1.WAV");
    if (text_contains_ci(n, "bird") || text_contains_ci(n, "eagle") || text_contains_ci(n, "hawk") ||
        text_contains_ci(n, "griffin") || text_contains_ci(n, "harpy") || text_contains_ci(n, "dragon") ||
        text_contains_ci(n, "wyvern"))
        return pick_sfx_vfs(s, "Sfx/Hit_Death/BirdScr.WAV",
                            died ? "Sfx/Hit_Death/D_Norm1.WAV" : "Sfx/Hit_Death/H_Norm1.WAV");
    if (text_contains_ci(n, "wolf") || text_contains_ci(n, "hound") || text_contains_ci(n, "warg"))
        return pick_sfx_vfs(s, died ? "Sfx/Hit_Death/D_Wolf.WAV" : "Sfx/Hit_Death/H_Wolf.WAV",
                            died ? "Sfx/Hit_Death/D_Norm1.WAV" : "Sfx/Hit_Death/H_Norm1.WAV");
    if ((u && aow_sim_unit_is_machine(&s->sim, u)) || text_contains_ci(n, "catapult") ||
        text_contains_ci(n, "ballista") || text_contains_ci(n, "cannon") || text_contains_ci(n, "ram") ||
        text_contains_ci(n, "golem"))
        return pick_sfx_vfs(s, died ? "Sfx/Hit_Death/D_WoodLG.WAV" : "Sfx/Hit_Death/H_ping.wav",
                            died ? "Sfx/Hit_Death/D_Norm1.WAV" : "Sfx/Hit_Death/H_Norm1.WAV");
    if (text_contains_ci(n, "slime") || text_contains_ci(n, "ooze"))
        return pick_sfx_vfs(s, died ? "Sfx/Hit_Death/Splat.wav" : "Sfx/Hit_Death/H_Slijm.WAV",
                            died ? "Sfx/Hit_Death/D_Norm1.WAV" : "Sfx/Hit_Death/H_Norm1.WAV");
    return died ? "Sfx/Hit_Death/D_Norm1.WAV" : "Sfx/Hit_Death/H_Norm1.WAV";
}

enum {
    FX_ARROW=0, FX_JAVELIN=10, FX_POISON_DART, FX_DEATH_JAVELIN,
    FX_BOULDER, FX_STONES, FX_MUSKET, FX_DEATH_BOLT, FX_HOLY_BOLT, FX_COLD_BOLT,
    FX_LIGHTNING_BOLT, FX_MAGIC_BOLT, FX_POISON_BOLT, FX_FIRE_BREATH,
    FX_DEATH_BREATH, FX_COLD_BREATH, FX_POISON_BREATH, FX_HOLY_BREATH,
    FX_BLOOD_SMALL=30, FX_BLOOD_MEDIUM, FX_BLOOD_BIG,
    FX_ALT_BLOOD_SMALL, FX_ALT_BLOOD_MEDIUM, FX_ALT_BLOOD_BIG,
    FX_FLYING_BLOOD_SMALL, FX_FLYING_BLOOD_MEDIUM, FX_FLYING_BLOOD_BIG,
    FX_MELEE_SPARK, FX_WALL_CRUMBLE, FX_HEAL_TOUCH, FX_TURN_UNDEAD, FX_WEB,
    FX_ENTANGLE, FX_POSSESS, FX_DAZE, FX_SEDUCE, FX_CHARM
};

static int ranged_fx(const aow_ui_session_t *s, const aow_sim_unit_t *u)
{
    static const struct { const char *ability; int effect; } choices[]={
        {"boulder",FX_BOULDER}, {"catapult",FX_BOULDER},
        {"sling",FX_STONES}, {"throw stone",FX_STONES}, {"hurl stone",FX_STONES},
        {"musket",FX_MUSKET}, {"cannon",FX_MUSKET},
        {"death javelin",FX_DEATH_JAVELIN}, {"poison dart",FX_POISON_DART},
        {"javelin",FX_JAVELIN},
        {"death bolt",FX_DEATH_BOLT}, {"holy bolt",FX_HOLY_BOLT},
        {"cold bolt",FX_COLD_BOLT}, {"ice bolt",FX_COLD_BOLT},
        {"lightning bolt",FX_LIGHTNING_BOLT}, {"magic bolt",FX_MAGIC_BOLT},
        {"poison bolt",FX_POISON_BOLT},
        {"death breath",FX_DEATH_BREATH}, {"cold breath",FX_COLD_BREATH},
        {"ice breath",FX_COLD_BREATH}, {"poison breath",FX_POISON_BREATH},
        {"holy breath",FX_HOLY_BREATH}, {"fire breath",FX_FIRE_BREATH}
    };
    for (size_t i=0;i<sizeof choices/sizeof choices[0];i++)
        if (actor_has_ability_ci(s,u,choices[i].ability)) return choices[i].effect;
    return FX_ARROW;
}

static int ability_fx(const aow_ui_session_t *s, const aow_sim_unit_t *u,
                      const aow_sim_cmd_t *cmd, bool heal)
{
    if (heal) return FX_HEAL_TOUCH;
    if (cmd) {
        switch (cmd->value) {
        case 1: return FX_SEDUCE;
        case 2: return actor_has_ability_ci(s,u,"entangle") &&
                       !actor_has_ability_ci(s,u,"web") ? FX_ENTANGLE : FX_WEB;
        case 5: return FX_TURN_UNDEAD;
        default: return 0;
        }
    }
    static const struct { const char *ability; int effect; } choices[]={
        {"web",FX_WEB}, {"entangle",FX_ENTANGLE}, {"turn undead",FX_TURN_UNDEAD},
        {"possess",FX_POSSESS}, {"seduce",FX_SEDUCE}, {"charm",FX_CHARM},
        {"dominate",FX_CHARM}, {"daze",FX_DAZE}, {"stun",FX_DAZE}
    };
    for (size_t i=0;i<sizeof choices/sizeof choices[0];i++)
        if (actor_has_ability_ci(s,u,choices[i].ability)) return choices[i].effect;
    return 0;
}

static void update_fx(aow_ui_session_t *s, aow_ui_tactical_state_t *t, const aow_tactical_battle_t *b,
                      const field_t *field, const aow_sim_cmd_t *cmd)
{
    if (!cmd) for (size_t i=0;i<16;i++)
        if (t->fx[i].active && ++t->fx[i].frame>=t->fx[i].max_frames)
            t->fx[i].active=false;
    if (b->log_count<t->last_log_count) t->last_log_count=0;
    size_t count=b->log_count<AOW_SIM_COMBAT_LOG_MAX?b->log_count:AOW_SIM_COMBAT_LOG_MAX;
    if (cmd && count && t->last_log_count==count) --t->last_log_count;
    for (size_t i=t->last_log_count;i<count;i++) {
        const aow_combat_log_entry_t *e=&b->log[i];
        if (e->event!=AOW_CMD_TACTICAL_ATTACK && e->event!=AOW_CMD_TACTICAL_CAST && e->event!=AOW_CMD_TACTICAL_ABILITY) continue;
        const aow_sim_cmd_t *action=cmd && i+1==count && e->event==(uint32_t)cmd->kind &&
            e->actor_id==cmd->actor_id && e->target_id==cmd->target_id ? cmd : NULL;
        const fighter_t *a=NULL, *d=NULL;
        for (int j=0;j<field->count;j++) {
            if (field->roster[j].unit->id==e->actor_id) a=&field->roster[j];
            if (field->roster[j].unit->id==e->target_id) d=&field->roster[j];
        }
        int32_t spell_id=0;
        bool matched_cast=false;
        aow_sim_pos_t target_pos={0};
        if (e->event==AOW_CMD_TACTICAL_CAST && t->pending_cast_valid &&
            e->actor_id==t->pending_cast_actor_id && e->target_id==t->pending_cast_target_id) {
            spell_id=t->pending_cast_spell_id;
            target_pos=t->pending_cast_pos;
            matched_cast=true;
            t->pending_cast_valid=false;
        }
        if (!a) continue;
        bool wall_hit=action && action->kind==AOW_CMD_TACTICAL_ATTACK && action->argument==3;
        if (wall_hit) {
            target_pos=action->destination;
            d=NULL;
        } else if (d) target_pos=d->pos;
        else if (e->event==AOW_CMD_TACTICAL_ABILITY && e->target_id==AOW_SIM_NO_ID)
            target_pos=action && action->value==3 ? action->destination : a->pos;
        else if (!matched_cast || e->target_id!=AOW_SIM_NO_ID) continue;
        t->attack_anim_unit_id=e->actor_id;
        t->attack_anim_kind=(uint8_t)(e->event==AOW_CMD_TACTICAL_CAST?AOW_UNIT_ANIM_CAST:AOW_UNIT_ANIM_ATTACK);
        t->attack_anim_frames=12;
        bool ally=d && a->side==d->side;
        bool heal=ally && ((e->event==AOW_CMD_TACTICAL_CAST && e->value>0) ||
            (e->event==AOW_CMD_TACTICAL_ABILITY &&
             (action ? action->value==0 : actor_has_ability_ci(s,a->unit,"heal"))));
        int ability_effect=e->event==AOW_CMD_TACTICAL_ABILITY ? ability_fx(s,a->unit,action,heal) : 0;
        bool damage=d && !heal && e->value>0;
        if (e->event==AOW_CMD_TACTICAL_ABILITY) {
            if (action) damage=damage && (action->value==3 || action->value==8 || action->value==9);
            else if (ability_effect>=FX_WEB) damage=false;
        }
        if (damage) {
            t->flash_unit_id=e->target_id;
            t->flash_frames=6;
            t->hurt_unit_id=e->target_id;
            t->hurt_frames=t->flash_frames;
        }
        aow_ui_tc_fx_kind_t kind=e->event==AOW_CMD_TACTICAL_CAST?
            (heal?AOW_TC_FX_HEAL:AOW_TC_FX_FIRE):
            (distance_to(a,target_pos.x,target_pos.y)>1?AOW_TC_FX_RANGED:AOW_TC_FX_MELEE);
        int effect=0;
        uint16_t duration=30;
        if (e->event==AOW_CMD_TACTICAL_CAST && s->sim.rules && spell_id) {
            const aow_spell_def_t *spell=aow_ruleset_find_spell(s->sim.rules,spell_id);
            if (spell) {
                const char *sn=spell->description?spell->description:"";
                if (heal) {
                    kind=AOW_TC_FX_HEAL;
                    if (text_contains_ci(sn,"holy") || text_contains_ci(sn,"sun") || text_contains_ci(sn,"resurrect")) effect=5;
                    else effect=8;
                } else if (text_contains_ci(sn,"meteor") || text_contains_ci(sn,"hellfire") || text_contains_ci(sn,"fireball")) {
                    kind=AOW_TC_FX_FIRE; effect=3;
                } else if (text_contains_ci(sn,"chain lightning") || text_contains_ci(sn,"storm") || text_contains_ci(sn,"tempest")) {
                    kind=AOW_TC_FX_LIGHTNING; effect=4;
                } else if (text_contains_ci(sn,"poison") || text_contains_ci(sn,"plague") || text_contains_ci(sn,"blight") || text_contains_ci(sn,"pestilence")) {
                    kind=AOW_TC_FX_FIRE; effect=2;
                } else if (text_contains_ci(sn,"earthquake") || text_contains_ci(sn,"decay") || text_contains_ci(sn,"wrath")) {
                    kind=AOW_TC_FX_DEATH; effect=6;
                } else if (text_contains_ci(sn,"swarm") || text_contains_ci(sn,"insect") || text_contains_ci(sn,"entangle")) {
                    kind=AOW_TC_FX_FIRE; effect=7;
                } else if (text_contains_ci(sn,"charm") || text_contains_ci(sn,"dominate") || text_contains_ci(sn,"possess") || text_contains_ci(sn,"bless") || text_contains_ci(sn,"haste")) {
                    kind=AOW_TC_FX_HEAL; effect=8;
                } else switch (spell->sphere) {
                case 2: kind=AOW_TC_FX_DEATH; break;
                case 3: kind=AOW_TC_FX_FIRE; effect=2; break;
                case 4: kind=AOW_TC_FX_LIGHTNING; break;
                case 5: kind=AOW_TC_FX_FIRE; break;
                case 6: kind=AOW_TC_FX_ICE; break;
                default: kind=AOW_TC_FX_FIRE; effect=1; break;
                }
            }
        } else if (e->event==AOW_CMD_TACTICAL_ATTACK) {
            if (wall_hit || wall_at(b,target_pos.x,target_pos.y)) {
                effect=9;
                spawn_fx(t,AOW_TC_FX_MELEE,target_pos.x,target_pos.y,target_pos.x,target_pos.y,FX_WALL_CRUMBLE,24);
            } else if (kind==AOW_TC_FX_RANGED) {
                effect=ranged_fx(s,a->unit);
                if (effect==FX_MUSKET)
                    spawn_fx(t,AOW_TC_FX_FIRE,target_pos.x,target_pos.y,target_pos.x,target_pos.y,9,20);
            } else {
                effect=FX_MELEE_SPARK;
                duration=14;
            }
        } else if (ability_effect) {
            kind=heal?AOW_TC_FX_HEAL:AOW_TC_FX_MELEE;
            effect=ability_effect;
        }
        spawn_fx(t,kind,a->pos.x,a->pos.y,target_pos.x,target_pos.y,effect,duration);
        if (damage && d->unit->hp>0) {
            const aow_gfx_def_t *dgfx=resolve_unit_gfx_def(s,d->unit,NULL);
            bool alt_blood=dgfx && dgfx->type!=0;
            int tier=e->value>=10?2:e->value>=5?1:0;
            spawn_fx(t,AOW_TC_FX_MELEE,d->pos.x,d->pos.y,d->pos.x,d->pos.y,
                     (alt_blood?FX_ALT_BLOOD_SMALL:FX_BLOOD_SMALL)+tier,20);
            spawn_fx(t,AOW_TC_FX_MELEE,d->pos.x,d->pos.y,d->pos.x,d->pos.y,FX_FLYING_BLOOD_SMALL+tier,22);
        }
        if (d) {
            int32_t value=e->value>0?(heal?e->value:-e->value):0;
            spawn_fx(t,AOW_TC_FX_DAMAGE_TEXT,a->pos.x,a->pos.y,target_pos.x,target_pos.y,value,30);
        }
        if (d && d->unit->hp<=0) {
            bool later_hit=false;
            for (size_t j=i+1;j<count;j++) {
                const aow_combat_log_entry_t *later=&b->log[j];
                if ((later->event==AOW_CMD_TACTICAL_ATTACK || later->event==AOW_CMD_TACTICAL_CAST) &&
                    later->target_id==e->target_id) { later_hit=true; break; }
            }
            if (!later_hit && kind!=AOW_TC_FX_DEATH)
                spawn_fx(t,AOW_TC_FX_DEATH,a->pos.x,a->pos.y,d->pos.x,d->pos.y,0,30);
            if (!heal && !later_hit && !dying_frames_for(t,d->unit->id)) {
                size_t dslot=0;
                for (size_t di=0;di<4;di++) if (t->dying[di].frames==0) { dslot=di; break; }
                t->dying[dslot].unit_id=d->unit->id;
                t->dying[dslot].frames=36;
            }
            if (!heal && (e->value>0 || e->event==AOW_CMD_TACTICAL_ATTACK) && !later_hit)
                aow_ui_session_play_ui_sfx(s,pick_unit_hit_death_sfx(s,d->unit,true));
        } else if (damage) {
            aow_ui_session_play_ui_sfx(s,pick_unit_hit_death_sfx(s,d->unit,false));
        } else if (!heal && e->event==AOW_CMD_TACTICAL_ATTACK && e->value==0) {
            aow_ui_session_play_ui_sfx(s,pick_sfx_vfs(s,"Sfx/Attack/A_Miss1.WAV","Sfx/Attack/A_Sword1.WAV"));
        }
    }
    t->last_log_count=b->log_count;
}

static aow_sprite_t *tactical_sprite(aow_ui_session_t *s, const char *path, uint32_t slot)
{
    const char *key=aow_hex_renderer_ensure_sprite(&s->hex_renderer,path,slot);
    return key?aow_sprite_cache_get(&s->renderer.cache,key):NULL;
}

static void draw_fx(aow_ui_session_t *s)
{
    static const char arrows[]="Images/TCombat/Objects/Arrow.ILB";
    static const char balls[]="Images/TCombat/Objects/Balls.ILB";
    static const char bolts[]="Images/TCombat/Objects/Bolts.ILB";
    static const char hit_small[]="Images/TCombat/Objects/BHSml1.ILB";
    static const char hit_medium[]="Images/TCombat/Objects/BHMed1.ILB";
    static const char hit_big[]="Images/TCombat/Objects/BHBig1.ILB";
    static const char seffect[]="Images/TCombat/Objects/SEffect.ILB";
    static const char combat[]="Images/Combat.ILB";
    static const struct {
        const char *path;
        unsigned base, count;
        int size;
    } retail[]={
        [FX_ARROW]={arrows,0,24,26},
        [FX_JAVELIN]={arrows,100,24,26},
        [FX_POISON_DART]={arrows,200,24,26},
        [FX_DEATH_JAVELIN]={arrows,300,24,26},
        [FX_BOULDER]={balls,7,8,26},
        [FX_STONES]={balls,3,4,26},
        [FX_MUSKET]={balls,2,1,26},
        [FX_DEATH_BOLT]={bolts,0,10,36},
        [FX_HOLY_BOLT]={bolts,10,10,36},
        [FX_COLD_BOLT]={bolts,20,10,36},
        [FX_LIGHTNING_BOLT]={bolts,30,20,36},
        [FX_MAGIC_BOLT]={bolts,50,10,36},
        [FX_POISON_BOLT]={bolts,60,8,36},
        [FX_FIRE_BREATH]={bolts,70,8,36},
        [FX_DEATH_BREATH]={bolts,80,8,36},
        [FX_COLD_BREATH]={bolts,90,8,36},
        [FX_POISON_BREATH]={bolts,100,8,36},
        [FX_HOLY_BREATH]={bolts,110,8,36},
        [FX_BLOOD_SMALL]={hit_small,0,8,42},
        [FX_BLOOD_MEDIUM]={hit_medium,0,10,42},
        [FX_BLOOD_BIG]={hit_big,0,16,42},
        [FX_ALT_BLOOD_SMALL]={hit_small,20,7,42},
        [FX_ALT_BLOOD_MEDIUM]={hit_medium,20,9,42},
        [FX_ALT_BLOOD_BIG]={hit_big,20,8,42},
        [FX_FLYING_BLOOD_SMALL]={"Images/TCombat/Objects/BFSml1.ILB",0,12,42},
        [FX_FLYING_BLOOD_MEDIUM]={"Images/TCombat/Objects/BFMed1.ILB",0,12,42},
        [FX_FLYING_BLOOD_BIG]={"Images/TCombat/Objects/BFBig1.ILB",0,12,42},
        [FX_MELEE_SPARK]={"Images/TCombat/Misc.ILB",10,6,42},
        [FX_WALL_CRUMBLE]={"Images/TCombat/City/C_Tile.ILB",20,9,54},
        [FX_HEAL_TOUCH]={seffect,160,16,54},
        [FX_TURN_UNDEAD]={seffect,140,10,54},
        [FX_WEB]={seffect,42,4,54},
        [FX_ENTANGLE]={seffect,80,7,54},
        [FX_POSSESS]={seffect,90,22,54},
        [FX_DAZE]={seffect,20,22,54},
        [FX_SEDUCE]={combat,30,12,54},
        [FX_CHARM]={combat,99,16,54}
    };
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
        bool ranged=fx->kind==AOW_TC_FX_RANGED;
        const char *path;
        unsigned slot;
        int w=fx->kind==AOW_TC_FX_LIGHTNING?43:60;
        int h=fx->kind==AOW_TC_FX_LIGHTNING?49:65;
        int32_t value=fx->value;
        bool directional=ranged && (value==FX_ARROW || (value>=FX_JAVELIN && value<=FX_DEATH_JAVELIN));
        unsigned sector24=0;
        if (ranged) {
            double sx,sy, fraction=fx->max_frames?(double)fx->frame/fx->max_frames:1;
            aow_camera_hex_to_screen(cam,fx->from_col,fx->from_row,&sx,&sy);
            double vx=x-sx, vy=y-sy;
            x=sx+vx*fraction;
            y=sy+vy*fraction;
            if (directional && (vx!=0.0 || vy!=0.0))
                sector24=(unsigned)(((int)floor(atan2(vx,-vy)*(12.0/3.14159265358979323846)+0.5)%24+24)%24);
        }
        if (directional || (ranged && value>=FX_BOULDER && value<=FX_HOLY_BREATH) ||
            (value>=FX_BLOOD_SMALL && value<=FX_CHARM)) {
            path=retail[value].path;
            slot=retail[value].base;
            if (directional) slot+=sector24;
            else if (fx->max_frames) slot+=(unsigned)fx->frame*retail[value].count/fx->max_frames;
            w=h=retail[value].size;
        } else {
            path=paths[fx->kind];
            unsigned fcount=counts[fx->kind];
            switch (fx->value) {
            case 1: path="Images/Effects/Magic.ILB"; fcount=132; break;
            case 2: path="Images/Effects/PoisnCld.ILB"; fcount=10; break;
            case 3: path="Images/Effects/ExplBig.ILB"; fcount=30; break;
            case 4: path="Images/Effects/StormLgt.ILB"; fcount=35; break;
            case 5: path="Images/Effects/SolarFl.ilb"; fcount=14; break;
            case 6: path="Images/Effects/Destr.ILB"; fcount=18; break;
            case 7: path="Images/Effects/Swarm.ILB"; fcount=22; break;
            case 8: path="Images/Effects/Enchant.ILB"; fcount=77; break;
            case 9: path="Images/Effects/ExplTC.ILB"; fcount=27; break;
            default: break;
            }
            if (path && s->vfs && !aow_vfs_exists(s->vfs,path)) {
                if (fx->value==2 && aow_vfs_exists(s->vfs,"Images/A_pest.ILB")) {
                    path="Images/A_pest.ILB";
                    fcount=6;
                } else {
                    path=paths[fx->kind];
                    fcount=counts[fx->kind];
                }
            }
            slot=fx->max_frames?(unsigned)fx->frame*fcount/fx->max_frames:0;
        }
        aow_sprite_t *sprite=path?tactical_sprite(s,path,slot):NULL;
        if (sprite) {
            w=(int)(w*cam->zoom);
            h=(int)(h*cam->zoom);
            aow_renderer_draw_sprite(&s->renderer,sprite,(aow_rect_t){(int)x-w/2,(int)y-h/2,w,h},
                                     (aow_color_t){255,255,255,255});
        } else {
            int radius=ranged?3:6+(fx->frame%5);
            aow_renderer_fill_rect(&s->renderer,(aow_rect_t){(int)x-radius,(int)y-1,2*radius+1,3},colors[fx->kind]);
            aow_renderer_fill_rect(&s->renderer,(aow_rect_t){(int)x-1,(int)y-radius,3,2*radius+1},colors[fx->kind]);
        }
    }
}

static void unit_screen_position(const aow_ui_session_t *s, const fighter_t *f, double *x, double *y)
{
    const aow_camera_t *cam=&s->renderer.camera;
    const aow_ui_tactical_state_t *t=&s->tactical;
    double dx,dy;
    aow_camera_hex_to_screen(cam,f->pos.x,f->pos.y,x,y);
    unit_render_offset(t,cam,f,t->move_active && f->unit->id==t->move_unit_id,&dx,&dy);
    *x+=dx*cam->zoom;
    *y+=dy*cam->zoom;
}

static void draw_unit_status(aow_ui_session_t *s, const aow_sim_unit_t *u, double x, double y)
{
    static const char seffect[]="Images/TCombat/Objects/SEffect.ILB";
    static const char twinkle[]="Images/Effects/TwinkGr.ILB";
    static const struct {
        uint32_t mask;
        const char *path;
        uint32_t base,frames;
    } effects[]={
        {AOW_TC_ST_POISONED,seffect,70,8},
        {AOW_TC_ST_FROZEN,seffect,8,9},
        {AOW_TC_ST_PARALYZED,seffect,20,22},
        {AOW_TC_ST_PETRIFIED,seffect,86,6},
        {AOW_TC_ST_WEBBED,seffect,44,1},
        {AOW_TC_ST_CURSED,seffect,46,4},
        {AOW_TC_ST_PANICKED|AOW_TC_ST_SLOWED,seffect,50,16},
        {AOW_TC_ST_FIRE_HALO,"Images/Effects/FireSm2.ILB",0,14},
        {AOW_TC_ST_BLESSED|AOW_TC_ST_HASTED|AOW_TC_ST_STONE_SKIN,twinkle,0,16}
    };
    static const aow_color_t colors[]={
        {70,200,70,255},{90,220,240,255},{240,220,60,255},{150,150,150,255},
        {240,240,240,255},{180,90,200,255},{235,190,50,255},{180,90,200,255},
        {240,220,60,255},{70,120,240,255},{150,150,150,255},{255,130,40,255}
    };
    const aow_camera_t *cam=&s->renderer.camera;
    aow_rect_t pip={(int)x+10,(int)y-24,6,6};
    bool overlay_drawn=false,morale_covered=false;
    for (size_t i=0;i<sizeof effects/sizeof effects[0];i++) {
        if (!(u->tactical_status & effects[i].mask)) continue;
        uint32_t slot=effects[i].base+(uint32_t)((s->frame_count/4u)%effects[i].frames);
        aow_sprite_t *sprite=tactical_sprite(s,effects[i].path,slot);
        if (!sprite) continue;
        int w=(int)fmax(1.0,sprite->surface.width*cam->zoom);
        int h=(int)fmax(1.0,sprite->surface.height*cam->zoom);
        aow_rect_t dst={(int)x-w/2,(int)(y-cam->hex_h*cam->zoom*0.52)-h/2,w,h};
        aow_renderer_draw_sprite(&s->renderer,sprite,dst,(aow_color_t){255,255,255,255});
        overlay_drawn=true;
        if (dst.x<pip.x+pip.w && pip.x<dst.x+dst.w && dst.y<pip.y+pip.h && pip.y<dst.y+dst.h)
            morale_covered=true;
    }
    if (!overlay_drawn) {
        int n=0;
        for (size_t bit=0;bit<sizeof colors/sizeof colors[0] && n<4;bit++) {
            if (!(u->tactical_status & (1u<<bit))) continue;
            aow_renderer_fill_rect(&s->renderer,(aow_rect_t){(int)x-13+n*7,(int)y-24,6,6},colors[bit]);
            ++n;
        }
    }
    if (!morale_covered && u->morale<=40) {
        aow_color_t color=(u->tactical_status & AOW_TC_ST_PANICKED) || u->morale<=20 ?
            (aow_color_t){230,48,48,255} : (aow_color_t){235,175,45,255};
        aow_renderer_fill_rect(&s->renderer,pip,color);
    }
}

static void draw_field(aow_ui_session_t *s, const field_t *field)
{
    const aow_tactical_battle_t *b=&s->sim.battle;
    aow_camera_t *cam=&s->renderer.camera;
    (void)aow_hex_renderer_draw(&s->hex_renderer,&s->tactical.map,cam);
    aow_ui_asset_t *combat=&s->assets[AOW_UI_ASSET_COMBAT];
    if (field->actor && combat->loaded) {
        double x,y;
        unit_screen_position(s,field->actor,&x,&y);
        int pulse=(int)((s->frame_count/6u)%6u);
        if (pulse>3) pulse=6-pulse;
        int w=(int)((39+pulse*2)*cam->zoom), h=(int)((37+pulse*2)*cam->zoom);
        char prefix[80];
        snprintf(prefix,sizeof prefix,"ui-%s",combat->sprite_key);
        aow_sprite_t *ring=aow_sprite_cache_load_ilb_slot(&s->renderer.cache,&combat->library,prefix,2);
        if (ring) aow_renderer_draw_sprite(&s->renderer,ring,(aow_rect_t){(int)x-w/2,(int)y-h/2,w,h},
                                           (aow_color_t){255,255,255,(uint8_t)(225+pulse*10)});
    }
    aow_hex_bounds_t bounds=aow_camera_visible_hex_rect(cam,FIELD_W,FIELD_H);
    const aow_map_level_t *mlvl = (b->has_map && b->map.level_count && b->map.levels[0].hexes)
        ? &b->map.levels[0] : NULL;
    for (int y=bounds.min_row;y<=bounds.max_row;y++) for (int x=bounds.min_col;x<=bounds.max_col;x++) {
        if (!inside(x,y)) continue;
        int k=y*FIELD_W+x;
        bool wall=b->wall_max_hp_grid[y][x]>0;
        uint8_t obs=b->obstacle[y][x];
        bool valid=(s->tactical.highlights.bits[k/8]>>(k%8))&1;
        bool has_feat=!wall && (obs & (AOW_TC_OBS_WATER | AOW_TC_OBS_IMPASSABLE | (1u<<4)));
        if (!valid && !wall && !has_feat) continue;
        double sx,sy;
        aow_camera_hex_to_screen(cam,x,y,&sx,&sy);
        int px=(int)sx, py=(int)sy;
        if (has_feat) {
            if (obs & AOW_TC_OBS_WATER) {
                if (!s->hex_renderer.has_water_anim)
                    aow_soft_draw_hex(&s->renderer.framebuffer,sx,sy,cam->hex_w*cam->zoom,cam->hex_h*cam->zoom,
                                      (aow_color_t){40,95,155,190},(aow_color_t){30,80,140,120});
            } else if (obs & AOW_TC_OBS_IMPASSABLE) {
                if (!s->tactical.map.layers[0][k].overlay_sprite_key) {
                    aow_renderer_fill_rect(&s->renderer,(aow_rect_t){px-9,py-7,18,14},(aow_color_t){95,92,88,235});
                    aow_soft_stroke_rect(&s->renderer.framebuffer,(aow_rect_t){px-9,py-7,18,14},(aow_color_t){52,48,44,255});
                }
            } else if ((obs & (1u << 4)) && !s->tactical.map.layers[0][k].overlay_sprite_key) {
                const aow_map_hex_t *mh = (mlvl && (uint32_t)x < mlvl->width && (uint32_t)y < mlvl->height)
                    ? &mlvl->hexes[(size_t)y * mlvl->width + (size_t)x] : NULL;
                if (!(mh && mh->terrain_class_id == 0x00220136u && b->wall_type != AOW_WALL_NONE)) {
                    aow_renderer_fill_rect(&s->renderer,(aow_rect_t){px-5,py-3,4,4},(aow_color_t){64,122,52,200});
                    aow_renderer_fill_rect(&s->renderer,(aow_rect_t){px+1,py-5,5,5},(aow_color_t){78,138,58,200});
                }
            }
        }
        if (wall) {
            if (!s->tactical.map.layers[0][k].structure_sprite_key) {
                aow_color_t color=b->wall_type==AOW_WALL_STONE?(aow_color_t){190,190,195,255}:
                                                               (aow_color_t){172,107,52,255};
                int width=(int)(cam->hex_w*cam->zoom);
                aow_renderer_fill_rect(&s->renderer,(aow_rect_t){px-width/2,py-4,width-1,8},color);
            }
            if (b->obstacle[y][x]&AOW_TC_OBS_GATE)
                aow_soft_stroke_rect(&s->renderer.framebuffer,(aow_rect_t){px-5,py-9,11,12},(aow_color_t){90,70,48,255});
        }
        if (!valid) continue;
        if (field->occupied[k])
            aow_soft_stroke_rect(&s->renderer.framebuffer,(aow_rect_t){px-14,py-14,29,29},
                                 (aow_color_t){255,85,65,255});
        else aow_renderer_fill_rect(&s->renderer,(aow_rect_t){px-1,py-1,3,3},(aow_color_t){110,225,145,115});
    }
    for (int i=0;i<field->count;i++) {
        const fighter_t *f=&field->roster[i];
        double x,y;
        if (f->unit->hp<=0) {
            if (dying_frames_for(&s->tactical,f->unit->id)) continue;
            aow_camera_hex_to_screen(cam,f->pos.x,f->pos.y,&x,&y);
            aow_sprite_t *blood=tactical_sprite(s,"Images/TCombat/Objects/GndBlood.ILB",f->unit->id%8u);
            if (blood) {
                int w=(int)(28*cam->zoom), h=(int)(20*cam->zoom);
                aow_renderer_draw_sprite(&s->renderer,blood,(aow_rect_t){(int)x-w/2,(int)y-h/2,w,h},
                                         (aow_color_t){255,255,255,255});
            }
            const char *key=aow_hex_renderer_ensure_sprite(&s->hex_renderer,"Images/UNITS/DeadUnit.ILB",0);
            if (!key) key=aow_hex_renderer_ensure_sprite(&s->hex_renderer,"Images/UNITS/DeadUnit.ILB",UINT32_MAX);
            aow_sprite_t *sprite=key?aow_sprite_cache_get(&s->renderer.cache,key):NULL;
            if (sprite) aow_renderer_draw_sprite(&s->renderer,sprite,(aow_rect_t){(int)x-12,(int)y-8,24,16},(aow_color_t){255,255,255,255});
            else aow_renderer_fill_rect(&s->renderer,(aow_rect_t){(int)x-7,(int)y+4,14,3},(aow_color_t){100,72,65,255});
        } else {
            unit_screen_position(s,f,&x,&y);
            draw_unit_status(s,f->unit,x,y);
        }
    }
    if (field->actor && field->has_hover && s->tactical.hover_path_valid &&
        s->tactical.hover_path_tick == s->sim.sim_tick &&
        s->tactical.hover_path_unit_id == field->actor->unit->id &&
        s->tactical.hover_path_origin.x == field->actor->pos.x &&
        s->tactical.hover_path_origin.y == field->actor->pos.y &&
        s->tactical.hover_path_goal.x == s->tactical.hover.x &&
        s->tactical.hover_path_goal.y == s->tactical.hover.y) {
        aow_sim_pos_t prev=field->actor->pos;
        for (size_t i=0;i<s->tactical.hover_path_len;i++) {
            aow_sim_pos_t p=s->tactical.hover_path[i]; double x,y;
            aow_camera_hex_to_screen(cam,p.x,p.y,&x,&y);
            aow_color_t color=s->tactical.hover_path_cost[i]<=field->actor->unit->mp?(aow_color_t){80,230,110,255}:(aow_color_t){240,150,35,255};
            aow_renderer_fill_rect(&s->renderer,(aow_rect_t){(int)x-3,(int)y-3,6,6},color);
            for (int j=0;j<field->count;j++) {
                const fighter_t *enemy=&field->roster[j];
                if (enemy->side!=field->actor->side && enemy->unit->hp>0 && !enemy->unit->aoo_used && distance_to(enemy,prev.x,prev.y)==1 && distance_to(enemy,p.x,p.y)>1) {
                    aow_soft_stroke_rect(&s->renderer.framebuffer,(aow_rect_t){(int)x-7,(int)y-7,15,15},(aow_color_t){240,50,50,255}); break;
                }
            }
            prev=p;
        }
    }
    if (field->has_hover && s->tactical.selected_spell_id && s->sim.rules) {
        const aow_spell_def_t *sp=NULL;
        for (size_t i=0;i<s->sim.rules->spell_count;i++)
            if (s->sim.rules->spells[i].id==s->tactical.selected_spell_id) { sp=&s->sim.rules->spells[i]; break; }
        const char *sn=sp && sp->description?sp->description:"";
        bool is_aoe=text_contains_ci(sn,"fireball") || text_contains_ci(sn,"hailstorm") ||
                    text_contains_ci(sn,"pestilence") || text_contains_ci(sn,"holy word") ||
                    text_contains_ci(sn,"hellfire") || text_contains_ci(sn,"chain lightning");
        bool is_quake=text_contains_ci(sn,"earthquake");
        int hx=s->tactical.hover.x, hy=s->tactical.hover.y;
        if (is_aoe) {
            for (int dy=-1;dy<=1;dy++) for (int dx=-1;dx<=1;dx++) {
                int tx=hx+dx, ty=hy+dy;
                if (!inside(tx,ty) || aow_hex_distance((aow_hex_t){hx,hy},(aow_hex_t){tx,ty})>1u) continue;
                double sx,sy; aow_camera_hex_to_screen(cam,tx,ty,&sx,&sy);
                aow_soft_draw_hex(&s->renderer.framebuffer,sx,sy,cam->hex_w*cam->zoom,cam->hex_h*cam->zoom,
                                  (aow_color_t){255,165,45,235},(aow_color_t){255,115,30,48});
            }
        } else {
            double sx,sy; aow_camera_hex_to_screen(cam,hx,hy,&sx,&sy);
            aow_color_t sc=is_quake?(aow_color_t){245,195,60,235}:(aow_color_t){90,220,245,235};
            aow_color_t fc=is_quake?(aow_color_t){210,145,35,44}:(aow_color_t){60,185,220,40};
            aow_soft_draw_hex(&s->renderer.framebuffer,sx,sy,cam->hex_w*cam->zoom,cam->hex_h*cam->zoom,sc,fc);
        }
    } else if (field->has_hover && field->actor) {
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
        unit_screen_position(s,f,&x,&y);
        aow_soft_draw_hex(&s->renderer.framebuffer,x,y,cam->hex_w*cam->zoom,cam->hex_h*cam->zoom,
                          (aow_color_t){0,0,0,0},(aow_color_t){190,24,44,85});
        aow_soft_draw_hex(&s->renderer.framebuffer,x,y,cam->hex_w*cam->zoom-2,cam->hex_h*cam->zoom-2,
                          (aow_color_t){0,0,0,0},(aow_color_t){255,205,70,70});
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
        const char *name=entry->event==AOW_CMD_TACTICAL_ABILITY?"Ability":
            entry->event>=AOW_CMD_TACTICAL_MOVE && entry->event<=AOW_CMD_TACTICAL_AUTO_RESOLVE?
            actions[entry->event-AOW_CMD_TACTICAL_MOVE]:"Event";
        char line[128];
        snprintf(line,sizeof line,"R%u   #%u  %s  #%u   %d",entry->round,entry->actor_id,
                 name,entry->target_id,entry->value);
        (void)aow_ui_list_item(&s->ui,i,line,false);
    }
}

static int32_t tc_hex_dir(int32_t fx, int32_t fy, int32_t tx, int32_t ty)
{
    for (int32_t d=0;d<6;d++) {
        aow_hex_t next=aow_hex_neighbor((aow_hex_t){fx,fy},(aow_hex_direction_t)d);
        if (next.x==tx && next.y==ty) return d;
    }
    if (tx<fx) return ty<fy?AOW_HEX_NW:AOW_HEX_SW;
    if (tx>fx) return ty<fy?AOW_HEX_NE:AOW_HEX_SE;
    return ty<fy?AOW_HEX_N:AOW_HEX_S;
}

static void set_tc_move_segment(aow_ui_tactical_state_t *t, const aow_camera_t *cam)
{
    aow_sim_pos_t from=t->move_path[t->move_path_step];
    aow_sim_pos_t to=t->move_path[t->move_path_step+1u];
    aow_camera_hex_to_world(cam,from.x,from.y,&t->move_from_x,&t->move_from_y);
    aow_camera_hex_to_world(cam,to.x,to.y,&t->move_to_x,&t->move_to_y);
    t->move_facing=tc_hex_dir(from.x,from.y,to.x,to.y);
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
    aow_sim_pos_t old_pos=field->actor->pos;
    aow_sim_cmd_t cmd={.kind=kind,.tick=sim->sim_tick,.combat_id=sim->battle.combat_id,
        .actor_id=actor->id,.player=actor->owner,.target_id=target,.destination=pos,.argument=argument};
    if (kind==AOW_CMD_TACTICAL_CAST) {
        if (!sim->rules || !sim->rules->spell_count) return;
        size_t index=s->spellbook.index<sim->rules->spell_count?s->spellbook.index:0;
        cmd.value=s->tactical.selected_spell_id?s->tactical.selected_spell_id:sim->rules->spells[index].id;
    } else if (kind==AOW_CMD_TACTICAL_ABILITY) {
        cmd.value=argument;
        cmd.argument=0;
    }
    /* The defending side can act during another player's strategic turn. */
    if (aow_sim_combat_step(sim,&cmd)) {
        if ((kind==AOW_CMD_TACTICAL_ATTACK && cmd.argument==3) || kind==AOW_CMD_TACTICAL_ABILITY)
            update_fx(s,&s->tactical,&sim->battle,field,&cmd);
        s->tactical.selected_spell_id=0;
        s->tactical.active_ability=0;
        if (kind==AOW_CMD_TACTICAL_MOVE) {
            aow_ui_tactical_state_t *t=&s->tactical;
            size_t n=2;
            t->move_path[0]=old_pos;
            if (t->hover_path_valid && t->hover_path_unit_id==actor->id &&
                t->hover_path_origin.x==old_pos.x && t->hover_path_origin.y==old_pos.y &&
                t->hover_path_len>0) {
                aow_sim_pos_t last=t->hover_path[t->hover_path_len-1];
                if (last.x==pos.x && last.y==pos.y) {
                    size_t cap=sizeof t->move_path/sizeof t->move_path[0];
                    size_t steps=t->hover_path_len<cap?t->hover_path_len:cap-1u;
                    memcpy(t->move_path+1,t->hover_path,steps*sizeof t->move_path[0]);
                    n=steps+1u;
                }
            }
            t->move_path[n-1]=pos;
            t->move_path_step=0;
            t->move_path_len=(uint8_t)n;
            t->move_t=0.0f;
            t->move_active=true;
            t->move_unit_id=actor->id;
            set_tc_move_segment(t,&s->renderer.camera);
            aow_ui_session_play_ui_sfx(s,pick_unit_move_sfx(s,actor));
        }
        else if (kind==AOW_CMD_TACTICAL_ATTACK) {
            bool is_ranged=(argument==1);
            if (!argument) for (int i=0;i<field->count;i++) if (field->roster[i].unit->id==target) {
                int dist=distance_to(field->actor,field->roster[i].pos.x,field->roster[i].pos.y);
                if (dist>1) is_ranged=true;
                else {
                    double x,y,tx,ty;
                    aow_camera_hex_to_world(&s->renderer.camera,field->actor->pos.x,field->actor->pos.y,&x,&y);
                    aow_camera_hex_to_world(&s->renderer.camera,field->roster[i].pos.x,field->roster[i].pos.y,&tx,&ty);
                    double length=sqrt((tx-x)*(tx-x)+(ty-y)*(ty-y));
                    if (length>0) { s->tactical.lunge_unit_id=actor->id; s->tactical.lunge_dx=(float)((tx-x)/length*0.35*s->renderer.camera.hex_w); s->tactical.lunge_dy=(float)((ty-y)/length*0.35*s->renderer.camera.hex_w); s->tactical.lunge_frames=8; }
                }
                break;
            }
            const aow_unit_def_t *adef=s->has_rules?unit_def(&s->rules,actor):NULL;
            const char *aname=adef && adef->name?adef->name:"";
            const char *sfx="Sfx/Attack/A_Sword1.WAV";
            if (argument==2) {
                sfx=pick_sfx_vfs(s,"Sfx/Attack/DBreath.WAV","Sfx/Attack/Firebs.WAV");
            } else if (argument==1 || argument==3) {
                if (text_contains_ci(aname,"ballista")) sfx=pick_sfx_vfs(s,"Sfx/Attack/Ballista.WAV",pick_sfx_vfs(s,"Sfx/Attack/Arrow01.WAV","Sfx/Attack/A_Sword1.WAV"));
                else if (text_contains_ci(aname,"cannon")) sfx=pick_sfx_vfs(s,"Sfx/Attack/Cannon.WAV",pick_sfx_vfs(s,"Sfx/Attack/Catapult.WAV","Sfx/Attack/A_Sword1.WAV"));
                else if (s->vfs && aow_vfs_exists(s->vfs,"Sfx/Attack/Catapult.WAV")) sfx="Sfx/Attack/Catapult.WAV";
                else if (s->vfs && aow_vfs_exists(s->vfs,"Sfx/Attack/Cannon.WAV")) sfx="Sfx/Attack/Cannon.WAV";
            } else if (is_ranged) {
                if (text_contains_ci(aname,"musket") || text_contains_ci(aname,"gun")) sfx=pick_sfx_vfs(s,"Sfx/Attack/Musket1.WAV","Sfx/Attack/Arrow01.WAV");
                else if (text_contains_ci(aname,"sling")) sfx=pick_sfx_vfs(s,"Sfx/Attack/Sling.WAV","Sfx/Attack/Arrow01.WAV");
                else if (text_contains_ci(aname,"ballista")) sfx=pick_sfx_vfs(s,"Sfx/Attack/Ballista.WAV","Sfx/Attack/Arrow01.WAV");
                else if (text_contains_ci(aname,"cannon")) sfx=pick_sfx_vfs(s,"Sfx/Attack/Cannon.WAV","Sfx/Attack/Arrow01.WAV");
                else sfx="Sfx/Attack/Arrow01.WAV";
            } else if (actor->moved && actor_has_ability_ci(s,actor,"charge")) {
                sfx=pick_sfx_vfs(s,"Sfx/Attack/Charge.WAV","Sfx/Attack/A_Sword1.WAV");
            } else if (text_contains_ci(aname,"claw") || text_contains_ci(aname,"beast") ||
                       text_contains_ci(aname,"wolf") || text_contains_ci(aname,"bear") ||
                       text_contains_ci(aname,"dragon") || text_contains_ci(aname,"monster")) {
                sfx=pick_sfx_vfs(s,"Sfx/Attack/A_Claw1.WAV","Sfx/Attack/A_Sword1.WAV");
            } else if (text_contains_ci(aname,"fist") || text_contains_ci(aname,"punch") ||
                       text_contains_ci(aname,"monk")) {
                sfx=pick_sfx_vfs(s,"Sfx/Attack/A_Punch1.WAV","Sfx/Attack/A_Sword1.WAV");
            }
            aow_ui_session_play_ui_sfx(s,sfx);
        } else if (kind==AOW_CMD_TACTICAL_ABILITY) {
            const char *sfx="Sfx/Attack/Magic01.WAV";
            switch (argument) {
            case 0: case 6: sfx="Sfx/Attack/EnchP01.WAV"; break;
            case 1: sfx="Sfx/Attack/Seduce.WAV"; break;
            case 5: sfx="Sfx/Attack/TurnUnd.WAV"; break;
            case 8: sfx="Sfx/Attack/DBreath.WAV"; break;
            case 9: sfx="Sfx/Attack/m_Death.wav"; break;
            case 10: sfx="Sfx/Attack/Explod1.wav"; break;
            default: break;
            }
            aow_ui_session_play_ui_sfx(s,pick_sfx_vfs(s,sfx,"Sfx/Attack/Magic01.WAV"));
        } else if (kind==AOW_CMD_TACTICAL_CAST) {
            s->tactical.pending_cast_valid=true;
            s->tactical.pending_cast_actor_id=cmd.actor_id;
            s->tactical.pending_cast_target_id=cmd.target_id;
            s->tactical.pending_cast_spell_id=cmd.value;
            s->tactical.pending_cast_pos=cmd.destination;
            s->tactical.selected_spell_id=0;
            const char *sfx="Sfx/Attack/Magic01.WAV";
            const aow_spell_def_t *cast_sp=NULL;
            if (sim->rules) for (size_t i=0;i<sim->rules->spell_count;i++)
                if (sim->rules->spells[i].id==cmd.value) { cast_sp=&sim->rules->spells[i]; break; }
            const char *sn=cast_sp && cast_sp->description?cast_sp->description:"";
            if (text_contains_ci(sn,"meteor") || text_contains_ci(sn,"explod")) sfx="Sfx/Attack/Explod1.wav";
            else if (text_contains_ci(sn,"flame")) sfx="Sfx/Attack/FlameA.WAV";
            else if (text_contains_ci(sn,"fire") || text_contains_ci(sn,"hellfire")) sfx="Sfx/Attack/Firebs.WAV";
            else if (text_contains_ci(sn,"ice") || text_contains_ci(sn,"freeze") || text_contains_ci(sn,"hail")) sfx="Sfx/Attack/Ice.WAV";
            else if (text_contains_ci(sn,"lightning") || text_contains_ci(sn,"storm")) sfx="Sfx/Attack/Lightng.WAV";
            else if (text_contains_ci(sn,"earthquake") || text_contains_ci(sn,"stone")) sfx="Sfx/Attack/Earth.WAV";
            else if (text_contains_ci(sn,"anarchy") || text_contains_ci(sn,"chaos")) sfx="Sfx/Attack/MAnarchy.WAV";
            else if (text_contains_ci(sn,"decay")) sfx="Sfx/Attack/MDecay.wav";
            else if (text_contains_ci(sn,"summon") || text_contains_ci(sn,"call ")) sfx="Sfx/Attack/CallHero.wav";
            else if (text_contains_ci(sn,"turn undead")) sfx="Sfx/Attack/TurnUnd.WAV";
            else if (text_contains_ci(sn,"charm")) sfx="Sfx/Attack/Charm.WAV";
            else if (text_contains_ci(sn,"dominate") || text_contains_ci(sn,"possess")) sfx="Sfx/Attack/Dominate.WAV";
            else if (text_contains_ci(sn,"seduce")) sfx="Sfx/Attack/Seduce.WAV";
            else if (text_contains_ci(sn,"dispel")) sfx="Sfx/Attack/SpellWard.wav";
            else if (text_contains_ci(sn,"resurrect") || text_contains_ci(sn,"animate dead")) sfx="Sfx/Attack/Ressur.WAV";
            else if (text_contains_ci(sn,"heal") || text_contains_ci(sn,"cure") || text_contains_ci(sn,"bless") || text_contains_ci(sn,"haste")) sfx="Sfx/Attack/EnchP01.WAV";
            else if (cast_sp) switch (cast_sp->sphere) {
            case 0: sfx="Sfx/Attack/EnchP01.WAV"; break;
            case 1: case 4: sfx="Sfx/Attack/m_Air.wav"; break;
            case 2: sfx="Sfx/Attack/m_Death.wav"; break;
            case 3: sfx="Sfx/Attack/m_Earth.wav"; break;
            case 5: sfx="Sfx/Attack/m_Fire.wav"; break;
            case 6: sfx="Sfx/Attack/m_Water.WAV"; break;
            default: break;
            }
            if (!s->vfs || !aow_vfs_exists(s->vfs,sfx)) sfx="Sfx/Attack/Magic01.WAV";
            aow_ui_session_play_ui_sfx(s,sfx);
        }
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
    if (t->selected_spell_id) {
        act(s,field,AOW_CMD_TACTICAL_CAST,occupant?field->roster[occupant-1].unit->id:AOW_SIM_NO_ID,pos,0);
        return;
    }
    if (t->active_ability) {
        uint32_t ab_id=(uint32_t)(t->active_ability-1);
        act(s,field,AOW_CMD_TACTICAL_ABILITY,occupant?field->roster[occupant-1].unit->id:AOW_SIM_NO_ID,pos,(int)ab_id);
        return;
    }
    if (!occupant && wall_at(&s->sim.battle,pos.x,pos.y) && field->enemy && !field->actor->side) {
        act(s,field,AOW_CMD_TACTICAL_ATTACK,t->target_id,pos,3);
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
    snprintf(line,sizeof line,"%s: %s (#%u)   Att %d vs Def %d",
             b->active_side?"Defender":"Attacker",(def && def->name)?def->name:"Unit",
             unit->id,living[0],living[1]);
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

static aow_rect_t inspect_rect(const aow_ui_tactical_state_t *t, aow_rect_t page)
{
    int w=340,h=172,x=t->inspect_x,y=t->inspect_y;
    if (w>page.w) w=page.w;
    if (h>page.h) h=page.h;
    if (x>page.w-w) x=page.w-w;
    if (y>page.h-h) y=page.h-h;
    if (x<0) x=0;
    if (y<0) y=0;
    return (aow_rect_t){x,y,w,h};
}

static bool actor_has_ability_ci(const aow_ui_session_t *s, const aow_sim_unit_t *u, const char *needle)
{
    if (!s || !u || !needle || !s->sim.rules || !s->sim.rules->abilities || !u->abilities.bits) return false;
    for (size_t i=0;i<s->sim.rules->ability_count;i++) {
        const aow_ability_def_t *a=&s->sim.rules->abilities[i];
        if (a->id<0 || !text_contains_ci(a->description,needle)) continue;
        size_t id=(size_t)a->id;
        if (id<u->abilities.bit_count && (u->abilities.bits[id/8u]&(1u<<(id%8u)))) return true;
    }
    return false;
}

static void tactical_popups(aow_ui_session_t *s, aow_rect_t page, const aow_sim_player_t *player)
{
    aow_ui_tactical_state_t *t=&s->tactical;
    aow_ui_ctx_t *u=&s->ui;
    if (t->inspect_open) {
        const aow_sim_unit_t *unit=find_unit(&s->sim,t->inspect_unit_id);
        aow_rect_t r=inspect_rect(t,page);
        aow_ui_draw_panel(u,r,panel);
        aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],r,false);
        if (unit) {
            const aow_unit_def_t *def=s->has_rules?unit_def(&s->rules,unit):NULL;
            char line[256];
            snprintf(line,sizeof line,"%s #%u",def && def->name?def->name:"Unit",unit->id);
            aow_ui_draw_text(u,r.x+8,r.y+8,line,text_color);
            snprintf(line,sizeof line,"HP %d/%d  MP %d/%d  Upk %dg",unit->hp,unit->max_hp,unit->mp,unit->max_mp,aow_sim_unit_gold_upkeep(&s->sim,unit));
            aow_ui_draw_text(u,r.x+8,r.y+30,line,text_color);
            snprintf(line,sizeof line,"AT %d  DF %d  DM %d  RS %d  Morale %d",unit->stats.attack,unit->stats.defense,unit->stats.damage,unit->stats.resistance,unit->morale);
            aow_ui_draw_text(u,r.x+8,r.y+50,line,text_color);
            static const char *const dmg_names[8] = {"Fire","Cold","Lgt","Mag","Pois","Dth","Holy","Phys"};
            static const char *const labels[] = {"Prot:", "Imm:", "Weak:"};
            uint32_t u_imm = 0, u_prot = 0, u_weak = 0;
            aow_sim_unit_effective_elemental_flags(&s->sim, unit, NULL, &u_imm, &u_prot, &u_weak);
            const uint32_t flags[] = {u_prot, u_imm, u_weak};
            for (unsigned row = 0; row < 3; ++row) {
                snprintf(line, sizeof line, "%s", labels[row]);
                bool any = false;
                for (unsigned b = 0; b < 8; ++b) {
                    if (!(flags[row] & (1u << b))) continue;
                    size_t len = strlen(line);
                    snprintf(line + len, sizeof line - len, " %s", dmg_names[b]);
                    any = true;
                }
                if (!any) strncat(line, " none", sizeof line - strlen(line) - 1);
                aow_ui_draw_text(u, r.x + 8, r.y + 70 + (int)row * 18, line, text_color);
            }
            static const char *const st_names[12]={"Poison","Frozen","Paralyzed","Petrified","Webbed","Panicked","Blessed","Cursed","Hasted","Slowed","StoneSkin","FireHalo"};
            char sbuf[140]="Status: "; bool any_s=false;
            for (unsigned b=0;b<12;b++) if (unit->tactical_status & (1u<<b)) {
                strncat(sbuf,st_names[b],sizeof sbuf-strlen(sbuf)-1);
                strncat(sbuf," ",sizeof sbuf-strlen(sbuf)-1); any_s=true;
            }
            if (!any_s) strncat(sbuf,"Normal",sizeof sbuf-strlen(sbuf)-1);
            aow_ui_draw_text(u,r.x+8,r.y+124,sbuf,text_color);
            char abuf[140]="Abilities: "; int acnt=0;
            if (s->sim.rules && s->sim.rules->abilities && unit->abilities.bits)
                for (size_t ai=0;ai<s->sim.rules->ability_count && acnt<4;ai++) {
                    const aow_ability_def_t *ab=&s->sim.rules->abilities[ai];
                    if (ab->id>=0 && ab->description && (size_t)ab->id<unit->abilities.bit_count &&
                        (unit->abilities.bits[(size_t)ab->id/8u]&(1u<<((size_t)ab->id%8u)))) {
                        if (acnt++) strncat(abuf,", ",sizeof abuf-strlen(abuf)-1);
                        strncat(abuf,ab->description,sizeof abuf-strlen(abuf)-1);
                    }
                }
            if (!acnt) strncat(abuf,"None",sizeof abuf-strlen(abuf)-1);
            aow_ui_draw_text(u,r.x+8,r.y+146,abuf,(aow_color_t){215,212,188,255});
        }
    }
    if (t->spell_picker_open) {
        aow_rect_t r={page.w/4,page.h/5,page.w/2,page.h*3/5};
        aow_ui_draw_panel(u,r,panel);
        aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],r,false);
        aow_ui_draw_text(u,r.x+12,r.y+8,"Combat spells",text_color);
        int count=0;
        if (player && s->sim.rules && player->unlocked_spells.bits)
            for (size_t i=0;i<s->sim.rules->spell_count;i++)
                if (i<player->unlocked_spells.bit_count && (player->unlocked_spells.bits[i/8]&(1u<<(i%8)))) count++;
        if (!count) aow_ui_draw_text(u,r.x+12,r.y+38,"No spells unlocked",text_color);
        aow_ui_list_begin(u,(aow_rect_t){r.x+8,r.y+32,r.w-16,r.h-76},count,&t->spell_picker_scroll);
        int n=0;
        if (player && s->sim.rules && player->unlocked_spells.bits)
            for (size_t i=0;i<s->sim.rules->spell_count;i++) if (i<player->unlocked_spells.bit_count && (player->unlocked_spells.bits[i/8]&(1u<<(i%8)))) {
                const aow_spell_def_t *spell=&s->sim.rules->spells[i]; char line[192];
                const char *sn=spell->description?spell->description:"Spell";
                const char *tag="[Dmg]";
                if (text_contains_ci(sn,"heal") || text_contains_ci(sn,"cure") || text_contains_ci(sn,"resurrect") || text_contains_ci(sn,"restoration")) tag="[Heal]";
                else if (text_contains_ci(sn,"bless") || text_contains_ci(sn,"haste") || text_contains_ci(sn,"stone skin") || text_contains_ci(sn,"fire halo")) tag="[Buff]";
                else if (text_contains_ci(sn,"charm") || text_contains_ci(sn,"dominate") || text_contains_ci(sn,"possess") || text_contains_ci(sn,"seduce") || text_contains_ci(sn,"control undead") || text_contains_ci(sn,"freeze") || text_contains_ci(sn,"paralyze") || text_contains_ci(sn,"web") || text_contains_ci(sn,"slow") || text_contains_ci(sn,"curse") || text_contains_ci(sn,"panic")) tag="[Ctrl]";
                else if (text_contains_ci(sn,"fireball") || text_contains_ci(sn,"hailstorm") || text_contains_ci(sn,"pestilence") || text_contains_ci(sn,"holy word") || text_contains_ci(sn,"hellfire") || text_contains_ci(sn,"chain lightning") || text_contains_ci(sn,"earthquake")) tag="[AoE]";
                else if (text_contains_ci(sn,"teleport") || text_contains_ci(sn,"phase") || text_contains_ci(sn,"switch") || text_contains_ci(sn,"swap") || text_contains_ci(sn,"dispel") || text_contains_ci(sn,"summon")) tag="[Util]";
                snprintf(line,sizeof line,"%s %s (%d mana)",tag,sn,aow_spell_cast_cost(spell));
                if (aow_ui_list_item(u,n,line,false)) { t->selected_spell_id=spell->id; t->spell_picker_open=false; }
                n++;
            }
        if (aow_ui_button(u,(aow_rect_t){r.x+8,r.y+r.h-38,r.w-16,30},"Cancel")) { t->spell_picker_open=false; t->selected_spell_id=0; }
    }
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
        aow_ui_tactical_state_t *t=&s->tactical;
        if (t->move_active) {
            t->move_t+=0.14f;
            if (t->move_t>=1.0f) {
                if (t->move_path_step+2u<t->move_path_len) {
                    ++t->move_path_step;
                    t->move_t=fminf(fmaxf(t->move_t-1.0f,0.0f),nextafterf(1.0f,0.0f));
                    set_tc_move_segment(t,&s->renderer.camera);
                } else {
                    t->move_active=false;
                    t->move_t=1.0f;
                    t->move_path_len=0;
                }
            }
        }
        if (s->tactical.hurt_frames>0) --s->tactical.hurt_frames;
        if (s->tactical.flash_frames>0) --s->tactical.flash_frames;
        if (s->tactical.lunge_frames>0) --s->tactical.lunge_frames;
        if (s->tactical.attack_anim_frames>0) --s->tactical.attack_anim_frames;
        for (size_t di=0;di<4;di++)
            if (s->tactical.dying[di].frames>0) --s->tactical.dying[di].frames;
    }
    field_t field={0};
    sync_field(s,&field);
    if (!draw) update_fx(s,&s->tactical,b,&field,NULL);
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
    if (!draw && field.has_hover && field.actor && !field.occupied[s->tactical.hover.y*FIELD_W+s->tactical.hover.x]) {
        aow_ui_tactical_state_t *t=&s->tactical;
        if (!t->hover_path_cached || t->hover_path_unit_id!=field.actor->unit->id || t->hover_path_goal.x!=t->hover.x || t->hover_path_goal.y!=t->hover.y ||
            t->hover_path_tick!=s->sim.sim_tick || t->hover_path_origin.x!=field.actor->pos.x || t->hover_path_origin.y!=field.actor->pos.y) {
            aow_sim_path_t path={0};
            t->hover_path_valid=aow_sim_combat_find_path(&s->sim,field.actor->unit->id,t->hover,&path);
            t->hover_path_cached=true;
            t->hover_path_goal=t->hover; t->hover_path_unit_id=field.actor->unit->id;
            t->hover_path_tick=s->sim.sim_tick; t->hover_path_origin=field.actor->pos;
            if (t->hover_path_valid && path.count > t->hover_path_cap) {
                aow_sim_pos_t *steps = NULL;
                int *costs = NULL;
                if (path.count <= SIZE_MAX / sizeof(*steps) && path.count <= SIZE_MAX / sizeof(*costs)) {
                    steps = aow_realloc(t->hover_path, path.count * sizeof(*steps));
                    if (steps) {
                        t->hover_path = steps;
                        costs = aow_realloc(t->hover_path_cost, path.count * sizeof(*costs));
                    }
                }
                if (costs) { t->hover_path_cost = costs; t->hover_path_cap = path.count; }
                else { t->hover_path_valid = false; t->hover_path_cached = false; }
            }
            t->hover_path_len=t->hover_path_valid ? path.count : 0;
            int scale = 2;
            if (field.actor->unit->tactical_status & AOW_TC_ST_HASTED) scale *= 2;
            if (field.actor->unit->tactical_status & AOW_TC_ST_SLOWED) scale /= 2;
            int64_t total_cost = 0;
            for (size_t i = 0; i < t->hover_path_len; i++) {
                aow_sim_pos_t step = path.steps[i];
                t->hover_path[i] = step;
                unsigned flags = b->obstacle[step.y][step.x];
                int raw = (flags & ((1u << 4) | AOW_TC_OBS_WATER)) ? 3 : 2;
                total_cost += (raw * 2 + scale - 1) / scale;
                t->hover_path_cost[i] = total_cost > INT32_MAX ? INT32_MAX : (int)total_cost;
            }
            aow_free(path.steps);
        }
    }
    else if (!draw) {
        s->tactical.hover_path_valid = false;
        s->tactical.hover_path_cached = false;
        s->tactical.hover_path_len = 0;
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
                aow_sim_combat_preview_t pv = aow_sim_combat_preview(&s->sim, field.actor->unit->id, enemy->unit->id);
                if (pv.valid) {
                    if (!pv.can_attack) {
                        const char *reason = (b->result != AOW_COMBAT_ONGOING) ? "Battle ended" :
                                             (field.actor->side != b->active_side) ? "Not your turn" :
                                             field.actor->unit->acted ? "Already acted" :
                                             unit_is_disabled(field.actor->unit) ? "Disabled" :
                                             "Out of range";
                        snprintf(u->tooltip, sizeof u->tooltip, "%s HP %d/%d - %s",
                                 target_name, enemy->unit->hp, enemy->unit->max_hp, reason);
                    } else if (pv.is_immune) {
                        snprintf(u->tooltip, sizeof u->tooltip, "%s HP %d/%d - IMMUNE [%s]",
                                 target_name, enemy->unit->hp, enemy->unit->max_hp,
                                 pv.is_ranged ? "Ranged" : "Melee");
                    } else {
                        const char *mod_tag = (pv.is_protected && !pv.is_weak) ? " (Prot)" :
                                              ((pv.is_weak && !pv.is_protected) ? " (Weak)" : "");
                        snprintf(u->tooltip, sizeof u->tooltip,
                                 "%s HP %d/%d - Hit %d%% Dmg %d-%d%s (%d vs %d) [%s]",
                                 target_name, enemy->unit->hp, enemy->unit->max_hp,
                                 pv.hit_pct, pv.min_damage, pv.max_damage, mod_tag,
                                 pv.attack, pv.defense, pv.is_ranged ? "Ranged" : "Melee");
                    }
                }
            }
        }
    }
    const aow_sim_player_t *player=find_player(&s->sim,b->active_side?b->defender_player:b->attacker_player);
    bool ai=b->active && player && player->is_ai && s->ai_hook.run_tactical_turn;
    if (draw) draw_field(s,&field);
    /* battle_header() already renders round, walls, unit name, HP/max_hp, MP/max_mp, and AT/DF/DM/RS. */
    battle_header(s,&field,page.w);
    aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],(aow_rect_t){0,66,page.w,top-66},true);
    u->interactive=!draw && !blocked;
    combat_log(s,(aow_rect_t){0,top,page.w,page.h-44-top});
    aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],(aow_rect_t){0,top,page.w,page.h-44-top},false);
    int ab_ids[11]; int ab_count=0;
    static const char *const ab_labels[11]={"Heal","Seduce","Web","Boulder","Raise","Turn","Repair","Gaze","Breath","Death","Destruct"};
    if (b->active && !ai && field.actor) {
        const aow_sim_unit_t *au=field.actor->unit;
        if (actor_has_ability_ci(s,au,"heal")) ab_ids[ab_count++]=0;
        if (actor_has_ability_ci(s,au,"seduce")) ab_ids[ab_count++]=1;
        if (actor_has_ability_ci(s,au,"web") || actor_has_ability_ci(s,au,"net") || actor_has_ability_ci(s,au,"entangle")) ab_ids[ab_count++]=2;
        if (actor_has_ability_ci(s,au,"hurl boulder") || actor_has_ability_ci(s,au,"boulder")) ab_ids[ab_count++]=3;
        if (actor_has_ability_ci(s,au,"raise dead") || actor_has_ability_ci(s,au,"animate dead") || actor_has_ability_ci(s,au,"reanimate")) ab_ids[ab_count++]=4;
        if (actor_has_ability_ci(s,au,"turn undead")) ab_ids[ab_count++]=5;
        if (actor_has_ability_ci(s,au,"repair")) ab_ids[ab_count++]=6;
        if (actor_has_ability_ci(s,au,"stone gaze") || actor_has_ability_ci(s,au,"petrify")) ab_ids[ab_count++]=7;
        if (actor_has_ability_ci(s,au,"breath")) ab_ids[ab_count++]=8;
        if (actor_has_ability_ci(s,au,"invoke death")) ab_ids[ab_count++]=9;
        if (actor_has_ability_ci(s,au,"self destruct")) ab_ids[ab_count++]=10;
    }
    int fired_ab=-1;
    if (ab_count>0) {
        int px=4, py=top-28;
        if (py<70) py=70;
        for (int i=0;i<ab_count;i++) {
            int pw=68;
            aow_rect_t pr={px,py,pw,24};
            bool active_pill=(s->tactical.active_ability==ab_ids[i]+1);
            if (active_pill) aow_ui_draw_panel(u,pr,(aow_color_t){154,126,64,255});
            if (aow_ui_button(u,pr,ab_labels[ab_ids[i]])) {
                if (ab_ids[i]==5 || ab_ids[i]==10) fired_ab=ab_ids[i];
                else s->tactical.active_ability=(uint8_t)(active_pill?0:(ab_ids[i]+1));
            }
            px+=pw+4;
        }
    }
    int width=page.w/6;
    int action=-1;
    u->interactive=!draw && !blocked && !s->tactical.spell_picker_open && b->active && !ai;
    for (int i=0;i<5;i++) {
        aow_rect_t button={i*width+2,page.h-40,width-4,36};
        if (aow_ui_button(u,button,actions[i+2])) action=i;
        aow_ui_tooltip(u,button,actions[i+2]);
    }
    u->interactive=!draw && !blocked && !s->tactical.spell_picker_open;
    bool back=aow_ui_button(u,(aow_rect_t){5*width,page.h-40,width-3,36},"Return");
    aow_ui_tooltip(u,(aow_rect_t){5*width,page.h-40,width-3,36},"Return to the strategic map");
    aow_ui_draw_tooltip(u);
    u->interactive=!draw && !blocked;
    bool picker_was_open=s->tactical.spell_picker_open;
    tactical_popups(s,page,player);
    if (draw) {
        overlays(s);
        if (u->mouse_valid) {
            aow_ui_cursor_t cursor=AOW_CURSOR_DEFAULT;
            if (battlefield && field.has_hover && field.actor && !blocked && !s->tactical.spell_picker_open) {
                int hk=s->tactical.hover.y*FIELD_W+s->tactical.hover.x;
                int hocc=field.occupied[hk];
                const fighter_t *hf=hocc?&field.roster[hocc-1]:NULL;
                if (!actor_can_act(b, field.actor))
                    cursor=(hf && hf->unit->hp>0 && hf->side==field.actor->side)
                        ? AOW_CURSOR_INSPECT : AOW_CURSOR_BLOCKED;
                else if (s->tactical.selected_spell_id || s->tactical.active_ability) cursor=AOW_CURSOR_SPELL;
                else if (hf && hf->unit->hp>0 && hf->side!=field.actor->side) {
                    bool legal=s->tactical.highlights.bits && (size_t)hk<s->tactical.highlights.bit_count &&
                               ((s->tactical.highlights.bits[hk/8]>>(hk%8))&1u)!=0;
                    if (!legal) cursor=AOW_CURSOR_BLOCKED;
                    else cursor=distance_to(field.actor,hf->pos.x,hf->pos.y)>1?AOW_CURSOR_RANGED:AOW_CURSOR_ATTACK;
                }
                else if (hf && hf->unit->hp>0) cursor=AOW_CURSOR_INSPECT;
                else if (wall_at(b,s->tactical.hover.x,s->tactical.hover.y)) cursor=AOW_CURSOR_ATTACK;
                else if (s->tactical.hover_path_valid)
                    cursor=actor_has_ability_ci(s,field.actor->unit,"fly")?AOW_CURSOR_MOVE_FLY:AOW_CURSOR_MOVE;
                else cursor=AOW_CURSOR_BLOCKED;
            }
            (void)aow_ui_draw_cursor(u,&s->assets[AOW_UI_ASSET_CURSORS],cursor);
        }
        return;
    }
    if (u->cancel) { s->tactical.spell_picker_open=false; s->tactical.selected_spell_id=0; s->tactical.active_ability=0; s->tactical.inspect_open=false; return; }
    if (picker_was_open) return;
    if (blocked) return;
    if (fired_ab>=0) {
        act(s,&field,AOW_CMD_TACTICAL_ABILITY,AOW_SIM_NO_ID,(aow_sim_pos_t){0},fired_ab);
        if (!b->active) aow_ui_session_set_screen(s,s->sim.game_over?AOW_SCREEN_VICTORY:AOW_SCREEN_STRATEGIC);
        return;
    }
    if (u->right_clicked && u->right_y>=66 && u->right_y<top) {
        int32_t x,y; aow_camera_screen_to_hex(cam,u->right_x,u->right_y,&x,&y);
        int occupant=inside(x,y)?field.occupied[y*FIELD_W+x]:0;
        s->tactical.inspect_open=occupant!=0;
        if (occupant) { s->tactical.inspect_unit_id=field.roster[occupant-1].unit->id; s->tactical.inspect_x=u->right_x; s->tactical.inspect_y=u->right_y; }
        return;
    }
    if (s->tactical.inspect_open && u->clicked) {
        aow_rect_t r=inspect_rect(&s->tactical,page);
        if (u->click_x<r.x || u->click_x>=r.x+r.w || u->click_y<r.y || u->click_y>=r.y+r.h) s->tactical.inspect_open=false;
        else return;
    }
    if (back || !b->active) {
        aow_ui_session_set_screen(s,s->sim.game_over?AOW_SCREEN_VICTORY:AOW_SCREEN_STRATEGIC);
        return;
    }
    if (ai)
        (void)s->ai_hook.run_tactical_turn(&s->sim,b->active_side,s->config.smart_ai,s->ai_hook.user);
    else if (action==2) { s->tactical.spell_picker_open=true; s->tactical.selected_spell_id=0; }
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
    const aow_sim_player_t *winner=find_player(&s->sim,s->sim.winner_player);
    bool has_human=false;
    for (size_t i=0;i<s->sim.player_count;i++)
        if (!s->sim.players[i].is_ai && !s->sim.players[i].is_independent) { has_human=true; break; }
    bool victory=has_human ? (winner && !winner->is_ai) : (s->sim.winner_player>=0);
    if (draw && (victory || !aow_ui_draw_asset_slot(u,&s->assets[AOW_UI_ASSET_ENDSCENE],30,page)) &&
        !aow_ui_draw_asset_slot(u,&s->assets[AOW_UI_ASSET_VICTORY],0,page))
        aow_ui_draw_backdrop(u,&s->assets[AOW_UI_ASSET_VICTORY],page);
    aow_ui_draw_stone_frame(u,&s->assets[AOW_UI_ASSET_GENERICF],page,false);
    bool campaign=s->sim.campaign.active || s->campaign.active;
    aow_campaign_session_t *transfer=s->sim.campaign.active?&s->sim.campaign:&s->campaign;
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
    static const char *const align_names[]={"Pure Good","Good","Pure Neutral","Neutral","Evil","Pure Evil","None"};
    const char *race_name="Unknown";
    if (winner && s->sim.rules) {
        const aow_race_def_t *rdef=aow_ruleset_find_race(s->sim.rules,winner->race_id);
        if (rdef && rdef->name && rdef->name[0]) race_name=rdef->name;
    }
    const char *align_name=winner && (unsigned)winner->alignment<7u?align_names[winner->alignment]:"Unknown";
    size_t cities=0, armies=0;
    if (winner) {
        for (size_t i=0;i<s->sim.city_count;i++)
            if (s->sim.cities[i].owner==winner->id && s->sim.cities[i].kind==AOW_STRUCTURE_CITY &&
                !s->sim.cities[i].razed) cities++;
        for (size_t i=0;i<s->sim.unit_count;i++)
            if (s->sim.units[i].owner==winner->id && s->sim.units[i].hp>0) armies++;
        if (!draw && !s->hof_recorded) {
            int32_t score=(int32_t)(cities*100+armies*10)+(winner->gold/10)+(winner->mana/10);
            const char *mname=s->sim.map.title && s->sim.map.title[0]?s->sim.map.title:"Scenario";
            (void)aow_ui_hof_record(s->config.user_dir,
                                    winner->name && winner->name[0]?winner->name:"Winner",
                                    mname,score,s->sim.turn);
            s->hof_recorded=true;
        }
    }
    char line[192];
    snprintf(line,sizeof line,"Leader: %s (%s, %s)",
             winner && winner->name?winner->name:"Unknown",race_name,align_name);
    aow_ui_draw_label(u,(aow_rect_t){page.w/4,56,page.w/2,24},line,text_color);
    snprintf(line,sizeof line,"Turns: %" PRIu32 "  Cities: %zu  Units: %zu",
             s->sim.turn,cities,armies);
    aow_ui_draw_label(u,(aow_rect_t){page.w/4,80,page.w/2,24},line,text_color);

    int button_y=page.h-48;
    int button_w=(page.w-24)/3;
    bool ngplus=aow_ui_button(u,(aow_rect_t){8,button_y,button_w,40},"Endless Realm (NG+)");
    bool title=aow_ui_button(u,(aow_rect_t){16+button_w,button_y,button_w,40},"Return to Title");
    bool cont=false;
    if (campaign) {
        const aow_campaign_node_t *cur=aow_campaign_find_node(&transfer->campaign,
                                                              transfer->campaign.current_node_id);
        const char *epilogue=transfer->campaign.is_finished ?
            "Campaign complete. Return to review your chronicle." :
            victory ? "Victory achieved! Next campaign chapter awaits." :
            "Defeat suffered. Return to the campaign map to continue.";
        if (cur && cur->title && cur->title[0])
            snprintf(line,sizeof line,"%s - %s",cur->title,epilogue);
        else
            snprintf(line,sizeof line,"%s",epilogue);
        aow_ui_draw_label(u,(aow_rect_t){page.w/4,104,page.w/2,24},line,text_color);
        snprintf(line,sizeof line,"Campaign Transfer Points: %d / %d",
                 transfer->transfer_points_spent,transfer->transfer_points);
        aow_ui_draw_label(u,(aow_rect_t){page.w/4,128,page.w/2,24},line,text_color);
        size_t rows=s->sim.hero_count;
        size_t items=0;
        for (size_t i=0;i<rows;i++) {
            const aow_sim_hero_t *hero=&s->sim.heroes[i];
            for (size_t j=0;j<AOW_SIM_EQUIPMENT_SLOTS;j++) if (hero->equipment[j]>=0) items++;
            for (size_t j=0;j<AOW_SIM_BACKPACK_SLOTS;j++) if (hero->backpack[j]>=0) items++;
        }
        size_t total=rows+items;
        int scroll=s->victory.scroll;
        aow_rect_t list={page.w/4,156,page.w/2,button_y-164};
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
            snprintf(line,sizeof line,"Hero: %s L%d (%d pts)",name,hero->level,
                     aow_campaign_hero_transfer_cost(hero));
            bool selected=false;
            for (size_t j=0;j<transfer->selected_hero_count;j++)
                if (transfer->selected_heroes[j]==hero->unit_id) selected=true;
            if (aow_ui_list_item(u,index,line,selected)) {
                if (selected) {
                    if (aow_campaign_transfer_deselect_hero(transfer,hero->unit_id)) selected=false;
                } else if (aow_campaign_transfer_select_hero(transfer,hero->unit_id)) selected=true;
            }
            index++;
            for (size_t slot=0;slot<AOW_SIM_EQUIPMENT_SLOTS+AOW_SIM_BACKPACK_SLOTS;slot++) {
                int32_t item=slot<AOW_SIM_EQUIPMENT_SLOTS?hero->equipment[slot]:hero->backpack[slot-AOW_SIM_EQUIPMENT_SLOTS];
                if (item<0) continue;
                const char *item_name="Item";
                const aow_item_def_t *item_def=NULL;
                if (s->sim.rules)
                    for (size_t k=0;k<s->sim.rules->item_count;k++)
                        if (s->sim.rules->items[k].id==item) {
                            item_def=&s->sim.rules->items[k];
                            if (item_def->name) item_name=item_def->name;
                            break;
                        }
                snprintf(line,sizeof line,"  Item: %s (%d pts)",item_name,
                         aow_campaign_item_transfer_cost(item_def));
                selected=false;
                for (size_t j=0;j<transfer->selected_item_count;j++)
                    if (transfer->selected_items[j]==item) selected=true;
                if (aow_ui_list_item(u,index,line,selected)) {
                    if (selected) {
                        if (aow_campaign_transfer_deselect_item(transfer,item)) selected=false;
                    } else if (aow_campaign_transfer_select_item(transfer,item)) selected=true;
                }
                index++;
            }
        }
        cont=aow_ui_button(u,(aow_rect_t){16+button_w*2,button_y,button_w,40},"Continue Campaign");
    }
    if (draw) return;
    if (ngplus) aow_ui_session_set_screen(s,AOW_SCREEN_NGPLUS_SETUP);
    else if (title) aow_ui_session_set_screen(s,AOW_SCREEN_TITLE);
    else if (cont) {
        if (s->sim.campaign.active && !s->victory.finalized) {
            if (aow_campaign_session_finish_scenario(&s->sim,victory,-1)) {
                s->victory.finalized=true;
                (void)aow_ui_session_sync_campaign_from_sim(s);
            }
        }
        aow_ui_session_set_screen(s,AOW_SCREEN_CAMPAIGN);
    }
}

void aow_ui_victory_update(aow_ui_session_t *s) { do_victory(s,false); }
void aow_ui_victory_render(aow_ui_session_t *s) { do_victory(s,true); }
