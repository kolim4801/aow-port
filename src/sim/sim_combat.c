/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/sim_internal.h"

#include <stdio.h>
#include <string.h>
#include <ctype.h>

#define TEAM_MAX ((AOW_SIM_REINFORCEMENTS_MAX + 1) * AOW_SIM_STACK_MAX)

static aow_sim_unit_t *unit(aow_sim_t *s, uint32_t id)
{
    for (size_t i = 0; i < s->unit_count; ++i) if (s->units[i].id == id) return &s->units[i];
    return NULL;
}
static aow_sim_stack_t *stack(aow_sim_t *s, uint32_t id)
{
    for (size_t i = 0; i < s->stack_count; ++i) if (s->stacks[i].id == id) return &s->stacks[i];
    return NULL;
}
static aow_sim_city_t *city_at(aow_sim_t *s, const aow_sim_stack_t *st)
{
    if (!st) return NULL;
    for (size_t i = 0; i < s->city_count; ++i) {
        aow_sim_city_t *c = &s->cities[i];
        if (c->kind == AOW_STRUCTURE_CITY && c->x == st->x && c->y == st->y && c->level == st->level) return c;
    }
    return NULL;
}
static bool contains_name(const char *text, const char *name)
{
    if (!text) return false;
    for (; *text; ++text) {
        const char *a = text, *b = name;
        while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) { ++a; ++b; }
        if (!*b) return true;
    }
    return false;
}
static bool ability_matching(const aow_sim_t *s, const aow_sim_unit_t *u, const char *name,
                             const char *excluded)
{
    if (!s->rules) return false;
    for (size_t i = 0; i < s->rules->ability_count; ++i) {
        const aow_ability_def_t *a = &s->rules->abilities[i];
        if (a->id < 0 || !contains_name(a->description, name) ||
            (excluded && contains_name(a->description, excluded))) continue;
        size_t id = (size_t)a->id;
        if ((u->abilities.bits && id < u->abilities.bit_count && (u->abilities.bits[id / 8] & (1u << (id % 8)))) ||
            (id < 64 && (u->enchantments & (UINT64_C(1) << id)))) return true;
    }
    return false;
}
static bool ability(const aow_sim_t *s, const aow_sim_unit_t *u, const char *name)
{
    return ability_matching(s, u, name, NULL);
}
static int32_t marksmanship_level(const aow_sim_t *s, const aow_sim_unit_t *u)
{
    int32_t level = 0;
    if (!s->rules) return 0;
    for (size_t i = 0; i < s->rules->ability_count; ++i) {
        const aow_ability_def_t *a = &s->rules->abilities[i];
        if (a->id < 0 || !contains_name(a->description, "marksmanship")) continue;
        size_t id = (size_t)a->id;
        if ((u->abilities.bits && id < u->abilities.bit_count && (u->abilities.bits[id / 8] & (1u << (id % 8)))) ||
            (id < 64 && (u->enchantments & (UINT64_C(1) << id)))) {
            int32_t value = a->value > 0 ? a->value : 1;
            if (value > level) level = value;
        }
    }
    return level > 4 ? 4 : level;
}
static int32_t clamp_int32(int64_t value)
{
    if (value < INT32_MIN) return INT32_MIN;
    if (value > INT32_MAX) return INT32_MAX;
    return (int32_t)value;
}
static aow_combatant_t build_combatant(const aow_sim_t *s, const aow_sim_unit_t *u, bool defending, bool has_charge)
{
    aow_combatant_t c = {0};
    c.stats = u->stats; c.stats.hp = u->hp; c.stats.mp = u->mp;
    int morale = aow_unit_morale(u->morale, 0, 0, false);
    int mod = morale <= 20 ? -2 : morale <= 40 ? -1 : 0;
    c.stats.defense += mod + (defending ? 2 : 0); c.stats.resistance += mod;
    aow_unit_stats_t rb = aow_combat_rank_bonuses((int32_t)u->rank);
    c.stats.attack += rb.attack; c.stats.defense += rb.defense;
    c.stats.damage += rb.damage; c.stats.resistance += rb.resistance;
    c.damage_types = u->damage_types ? u->damage_types : AOW_DAMAGE_PHYSICAL;
    c.protections = u->protections; c.immunities = u->immunities; c.weaknesses = u->weaknesses;
    c.strike_mp = u->mp; c.can_retaliate = true;
    c.extra_strike = ability(s,u,"extra strike"); c.first_strike = ability(s,u,"first strike");
    c.charge = has_charge && ability(s,u,"charge"); c.parry = ability(s,u,"parry");
    c.polearm = ability(s,u,"polearm"); c.backstab = ability(s,u,"backstab");
    c.max_hp = u->max_hp;
    c.dragon_slaying = ability(s,u,"dragon slaying");
    c.holy_champion = ability_matching(s,u,"holy champion","unholy champion");
    c.unholy_champion = ability(s,u,"unholy champion");
    c.life_steal = ability(s,u,"life steal");
    c.is_dragon = ability_matching(s,u,"dragon","slaying");
    c.is_machine = ability(s,u,"machine");
    if (u->def_index >= 0 && s->rules && (size_t)u->def_index < s->rules->unit_count) {
        int32_t align = s->rules->units[u->def_index].alignment;
        c.is_good = align == AOW_ALIGN_PURE_GOOD || align == AOW_ALIGN_GOOD;
        c.is_evil = align == AOW_ALIGN_EVIL || align == AOW_ALIGN_PURE_EVIL;
    }
    return c;
}
static size_t team(aow_tactical_battle_t *b, unsigned side, aow_tactical_stack_t **out)
{
    size_t n = 0; out[n++] = side ? &b->defender : &b->attacker;
    unsigned count = side ? b->defender_reinforcement_count : b->attacker_reinforcement_count;
    for (unsigned i = 0; i < count && i < AOW_SIM_REINFORCEMENTS_MAX; ++i)
        out[n++] = side ? &b->defender_reinforcements[i] : &b->attacker_reinforcements[i];
    return n;
}
static aow_sim_unit_t *participant(aow_sim_t *s, uint32_t id, unsigned *side, aow_sim_pos_t **pos)
{
    aow_tactical_stack_t *list[AOW_SIM_REINFORCEMENTS_MAX + 1];
    for (unsigned t = 0; t < 2; ++t) {
        size_t n = team(&s->battle, t, list);
        for (size_t j = 0; j < n; ++j) for (unsigned i = 0; i < list[j]->unit_count && i < AOW_SIM_STACK_MAX; ++i)
            if (list[j]->unit_ids[i] == id) { if (side) *side = t; if (pos) *pos = &list[j]->positions[i]; return unit(s,id); }
    }
    return NULL;
}
static unsigned living(aow_sim_t *s, unsigned side)
{
    aow_tactical_stack_t *list[AOW_SIM_REINFORCEMENTS_MAX + 1]; unsigned count = 0;
    size_t n = team(&s->battle, side, list);
    for (size_t j = 0; j < n; ++j) for (unsigned i = 0; i < list[j]->unit_count; ++i) {
        aow_sim_unit_t *u = unit(s,list[j]->unit_ids[i]); if (u && u->hp > 0) ++count;
    }
    return count;
}
static void fill_stack(aow_sim_t *s, aow_tactical_stack_t *out, const aow_sim_stack_t *in, unsigned dir, int shift)
{
    out->stack_id = in->id;
    for (unsigned i = 0; i < in->unit_count && i < AOW_SIM_STACK_MAX; ++i) {
        uint32_t ix = in->unit_indices[i]; if (ix >= s->unit_count || s->units[ix].hp <= 0) continue;
        aow_sim_unit_t *u = &s->units[ix]; unsigned k = out->unit_count++;
        out->unit_ids[k] = u->id; out->positions[k] = (aow_sim_pos_t){aow_sim_def_pos[dir][k].x, aow_sim_def_pos[dir][k].y + shift, 0};
        u->mp = u->max_mp; u->acted = false; u->waiting = false; u->guarding = false; u->moved = false;
    }
}
static void award(aow_sim_t *s, aow_sim_unit_t *u, int xp)
{
    if (!u || u->hp <= 0) return;
    if (xp > 0 && u->xp > INT32_MAX - xp) u->xp = INT32_MAX;
    else u->xp += xp;
    /* Unit definitions do not yet expose a rank base; preserve the 20/60 thresholds. */
    int32_t rank_base = 10;
    aow_unit_rank_t rank = (aow_unit_rank_t)aow_combat_rank_for_xp(u->xp, rank_base);
    if (rank > u->rank) {
        int bonus = aow_combat_rank_bonuses((int32_t)rank).hp -
                    aow_combat_rank_bonuses((int32_t)u->rank).hp;
        u->max_hp += bonus; u->hp += bonus; u->rank = rank;
    }
    if (u->hero_index >= 0 && (size_t)u->hero_index < s->hero_count) {
        aow_sim_hero_award_xp(s, u->owner, (aow_sim_pos_t){u->x, u->y, u->level},
                              &s->heroes[u->hero_index], xp);
    }
}
static void log_event(aow_tactical_battle_t *b, const aow_sim_cmd_t *c, int value)
{
    if (b->log_count >= AOW_SIM_COMBAT_LOG_MAX) { memmove(b->log,b->log+1,(AOW_SIM_COMBAT_LOG_MAX-1)*sizeof b->log[0]); b->log_count = AOW_SIM_COMBAT_LOG_MAX-1; }
    b->log[b->log_count++] = (aow_combat_log_entry_t){b->round,c->actor_id,c->target_id,value,(uint32_t)c->kind};
}

bool aow_sim_combat_begin(aow_sim_t *s, uint32_t attacker_stack, uint32_t defender_stack, const aow_map_t *map)
{
    if (!s || s->battle.active) return false;
    aow_sim_stack_t *a = stack(s,attacker_stack), *d = stack(s,defender_stack);
    if (!a || !d || a->owner == d->owner) return false;
    bool al = false, dl = false;
    for (unsigned i=0;i<a->unit_count && i<AOW_SIM_STACK_MAX;++i) if (a->unit_indices[i]<s->unit_count && s->units[a->unit_indices[i]].hp>0) al=true;
    for (unsigned i=0;i<d->unit_count && i<AOW_SIM_STACK_MAX;++i) if (d->unit_indices[i]<s->unit_count && s->units[d->unit_indices[i]].hp>0) dl=true;
    if (!al || !dl) return false;
    if (s->battle.has_map) aow_map_free(&s->battle.map);
    memset(&s->battle,0,sizeof s->battle); aow_tactical_battle_t *b=&s->battle;
    b->active=true; b->combat_id=s->next_combat_id++; b->attacker_player=a->owner; b->defender_player=d->owner; b->round=1; b->result=AOW_COMBAT_ONGOING;
    if (map && map->level_count && map->levels[0].hexes) {
        const aow_map_level_t *l=&map->levels[0];
        for (unsigned y=0;y<l->height && y<AOW_SIM_TACTICAL_HEIGHT;++y) for (unsigned x=0;x<l->width && x<AOW_SIM_TACTICAL_WIDTH;++x) b->terrain[y][x]=(uint8_t)l->hexes[y*l->width+x].terrain_id;
    } else { const aow_map_hex_t *h=aow_map_hex_at(&s->map,d->x,d->y,d->level); if (h) memset(b->terrain,(uint8_t)h->terrain_id,sizeof b->terrain); }
    aow_sim_city_t *c=city_at(s,d); if(c) { b->wall_type=c->walls; b->wall_max_hp=c->walls==AOW_WALL_STONE?13:c->walls==AOW_WALL_WOOD?7:0; b->wall_hp=c->wall_hp; b->wall_breached=b->wall_hp<=0; } else b->wall_breached=true;
    fill_stack(s,&b->attacker,a,3,4); fill_stack(s,&b->defender,d,0,0);
    for (size_t i=0;i<s->stack_count;++i) { aow_sim_stack_t *r=&s->stacks[i];
        if (r==a || r==d || r->level!=d->level || aow_hex_distance((aow_hex_t){r->x,r->y},(aow_hex_t){d->x,d->y})!=1) continue;
        if (r->owner==a->owner && b->attacker_reinforcement_count<AOW_SIM_REINFORCEMENTS_MAX) { unsigned n=b->attacker_reinforcement_count++; fill_stack(s,&b->attacker_reinforcements[n],r,(n+1)%6,6+(int)n*2); }
        else if (r->owner==d->owner && b->defender_reinforcement_count<AOW_SIM_REINFORCEMENTS_MAX) { unsigned n=b->defender_reinforcement_count++; fill_stack(s,&b->defender_reinforcements[n],r,(n+1)%6,-4-(int)n*2); }
    }
    b->state_hash=aow_sim_combat_hash(b); (void)aow_sim_trigger_autosave(s); return true;
}
static void advance(aow_sim_t *s)
{
    aow_tactical_stack_t *list[AOW_SIM_REINFORCEMENTS_MAX+1]; unsigned side=s->battle.active_side;
    size_t n=team(&s->battle,side,list); bool all=true;
    for(size_t j=0;j<n;++j) for(unsigned i=0;i<list[j]->unit_count;++i) { aow_sim_unit_t *u=unit(s,list[j]->unit_ids[i]); if(u && u->hp>0 && !u->acted && !u->waiting) all=false; }
    if (!all) return;
    bool waiting=false;
    for(size_t j=0;j<n;++j) for(unsigned i=0;i<list[j]->unit_count;++i) { aow_sim_unit_t *u=unit(s,list[j]->unit_ids[i]); if(u && u->hp>0 && u->waiting && !u->acted) { u->waiting=false; waiting=true; } }
    if(waiting) return;
    s->battle.active_side=1-side; s->battle.active_unit_index=0;
    if(side==1) { ++s->battle.round; for(unsigned t=0;t<2;++t) { n=team(&s->battle,t,list); for(size_t j=0;j<n;++j) for(unsigned i=0;i<list[j]->unit_count;++i) { aow_sim_unit_t *u=unit(s,list[j]->unit_ids[i]); if(u && u->hp>0) { u->acted=false; u->waiting=false; u->guarding=false; u->moved=false; u->mp=u->max_mp; } } } }
}
static int damage(aow_sim_t *s, const aow_combatant_t *a, aow_sim_unit_t *target, int penalty)
{
    aow_combatant_t d=build_combatant(s,target,target->guarding,false);
    int64_t bonus=(a->dragon_slaying && d.is_dragon ? 3 : 0) +
              (a->holy_champion && d.is_evil ? 2 : 0) +
              (a->unholy_champion && d.is_good ? 2 : 0);
    int64_t atk=(int64_t)a->stats.attack-penalty;
    int64_t dmg=a->stats.damage;
    atk+=bonus; dmg+=bonus;
    if(atk<INT32_MIN) atk=INT32_MIN;
    if(atk>INT32_MAX) atk=INT32_MAX;
    if(dmg<INT32_MIN) dmg=INT32_MIN;
    if(dmg>INT32_MAX) dmg=INT32_MAX;
    int amount=aow_combat_roll_damage(&s->rng,(int32_t)dmg,(int32_t)atk,d.stats.defense,a->damage_types,d.immunities,d.protections,d.weaknesses);
    return aow_combat_apply_damage(&target->hp,amount);
}
bool aow_sim_combat_step(aow_sim_t *s, const aow_sim_cmd_t *cmd)
{
    if(!s || !cmd || !s->battle.active || s->battle.result!=AOW_COMBAT_ONGOING) return false;
    aow_tactical_battle_t *b=&s->battle; unsigned as=0,ds=0; aow_sim_pos_t *ap=NULL,*dp=NULL;
    aow_sim_unit_t *a=participant(s,cmd->actor_id,&as,&ap), *d=participant(s,cmd->target_id,&ds,&dp); int value=0;
    if(cmd->kind==AOW_CMD_TACTICAL_CAST) {
        bool present=d!=NULL, alive=present && d->hp>0, stale=!present;
        if(!aow_bugfix_spell_guard(&s->bugfixes,b->combat_id,cmd->combat_id,present,alive,stale)) return false;
    }
    if(cmd->kind==AOW_CMD_TACTICAL_RETREAT) { log_event(b,cmd,0); return aow_sim_combat_end(s,AOW_COMBAT_FLED); }
    if(!a || a->hp<=0 || as!=b->active_side || a->acted || cmd->player!=a->owner) return false;
    switch(cmd->kind) {
    case AOW_CMD_TACTICAL_MOVE: {
        aow_sim_pos_t to=cmd->destination;
        if(to.x<0 || to.y<0 || to.x>=AOW_SIM_TACTICAL_WIDTH || to.y>=AOW_SIM_TACTICAL_HEIGHT) return false;
        uint64_t dist=aow_hex_distance((aow_hex_t){ap->x,ap->y},(aow_hex_t){to.x,to.y});
        if(!dist || dist>(uint64_t)(a->mp>0?a->mp/2:0)) { aow_turn_progress_t p={ap->x,ap->y,0,a->mp,a->id,0}; (void)aow_sim_gate_step_guard(s,p,p,false,false); return false; }
        a->mp-=(int32_t)(dist*2); *ap=to; a->moved=true; value=(int)dist; break;
    }
    case AOW_CMD_TACTICAL_ATTACK: {
        if(!d || d->hp<=0 || as==ds) return false;
        if(cmd->argument==1 && !b->wall_breached) { value=aow_combat_roll_damage(&s->rng,6,6,0,AOW_DAMAGE_FIRE|AOW_DAMAGE_WALL,0,0,0); aow_combat_apply_damage(&b->wall_hp,value); if(b->wall_hp<=0) b->wall_breached=true; }
        else {
            uint64_t dist=aow_hex_distance((aow_hex_t){ap->x,ap->y},(aow_hex_t){dp->x,dp->y}); if(!dist) return false;
            aow_combatant_t ac=build_combatant(s,a,a->guarding,a->moved), dc=build_combatant(s,d,d->guarding,d->moved);
            if(dist==1) { aow_melee_result_t r=aow_combat_melee(&s->rng,&ac,&dc); a->hp=ac.stats.hp; d->hp=dc.stats.hp; value=r.damage_to_defender; if(r.damage_to_attacker>0) award(s,d,a->hp<=0?20:5); }
            else if(cmd->argument==2) {
                aow_hex_t tiles[32]; aow_hex_direction_t dir=AOW_HEX_N; uint64_t best=UINT64_MAX;
                for(int k=0;k<6;++k) { aow_hex_t probe[32]; size_t n=aow_combat_breath_mask((aow_hex_t){ap->x,ap->y},(aow_hex_direction_t)k,probe,32); for(size_t i=0;i<n && i<32;++i) { uint64_t x=aow_hex_distance(probe[i],(aow_hex_t){dp->x,dp->y}); if(x<best) { best=x; dir=(aow_hex_direction_t)k; } } }
                size_t n=aow_combat_breath_mask((aow_hex_t){ap->x,ap->y},dir,tiles,32); aow_tactical_stack_t *list[AOW_SIM_REINFORCEMENTS_MAX+1]; size_t count=team(b,ds,list);
                for(size_t j=0;j<count;++j) for(unsigned i=0;i<list[j]->unit_count;++i) { aow_sim_unit_t *v=unit(s,list[j]->unit_ids[i]); aow_sim_pos_t p=list[j]->positions[i]; if(!v || v->hp<=0) continue; for(size_t k=0;k<n && k<32;++k) if(tiles[k].x==p.x && tiles[k].y==p.y) { int hit=damage(s,&ac,v,(int)(dist/4)+(b->wall_hp>0 && !b->wall_breached?2:0)); value+=hit; if(hit) award(s,a,v->hp<=0?20:5); break; } }
            } else {
                int32_t m_atk = 0, m_dmg = 0;
                aow_combat_marksmanship_bonus(marksmanship_level(s, a), &m_atk, &m_dmg);
                ac.stats.attack = clamp_int32((int64_t)ac.stats.attack + m_atk);
                ac.stats.damage = clamp_int32((int64_t)ac.stats.damage + m_dmg);
                value=damage(s,&ac,d,(int)(dist/4)+(b->wall_hp>0 && !b->wall_breached?2:0));
            }
            if(value>0 && cmd->argument!=2) award(s,a,d->hp<=0?20:5);
        }
        a->acted=true; break;
    }
    case AOW_CMD_TACTICAL_DEFEND: a->guarding=true; a->acted=true; break;
    case AOW_CMD_TACTICAL_WAIT: if(a->waiting) return false; a->waiting=true; break;
    case AOW_CMD_TACTICAL_CAST: {
        if(!d || d->hp<=0 || !s->rules || (cmd->argument==1 ? as!=ds : as==ds)) return false;
        const aow_spell_def_t *spell=NULL; for(size_t i=0;i<s->rules->spell_count;++i) if(s->rules->spells[i].id==cmd->value) { spell=&s->rules->spells[i]; break; }
        aow_sim_player_t *p=NULL; for(size_t i=0;i<s->player_count;++i) if(s->players[i].id==cmd->player) { p=&s->players[i]; break; }
        if(!spell || !p) return false;
        int cost=aow_spell_cast_cost(spell); if(cost<0 || p->mana<cost || p->casting_points<cost) return false;
        p->mana-=cost; p->casting_points-=cost;
        if(cmd->argument==1) { value=spell->damage>0?spell->damage:6; if(value>d->max_hp-d->hp) value=d->max_hp-d->hp; d->hp+=value; }
        else { aow_combatant_t dc=build_combatant(s,d,d->guarding,false); if(!aow_combat_spell_resisted(&s->rng,spell->power,dc.stats.resistance)) { int power=spell->damage+((s->ngplus.modifiers&AOW_NGPLUS_ELEMENTAL_SURGE)?2:0); aow_damage_type_t type=spell->sphere==3?AOW_DAMAGE_PHYSICAL:spell->sphere==4?AOW_DAMAGE_LIGHTNING:spell->sphere==5?AOW_DAMAGE_FIRE:spell->sphere==6?AOW_DAMAGE_COLD:spell->sphere==2?AOW_DAMAGE_DEATH:AOW_DAMAGE_MAGIC; value=aow_combat_roll_damage(&s->rng,power,spell->power,dc.stats.defense,type,dc.immunities,dc.protections,dc.weaknesses); value=aow_combat_apply_damage(&d->hp,value); } }
        a->acted=true; break;
    }
    default: return false;
    }
    log_event(b,cmd,value); unsigned ac=living(s,0), dc=living(s,1);
    if(!ac || !dc) return aow_sim_combat_end(s,!ac && !dc?AOW_COMBAT_DRAW:ac?AOW_COMBAT_ATTACKER_WON:AOW_COMBAT_DEFENDER_WON);
    advance(s); b->state_hash=aow_sim_combat_hash(b); return true;
}

bool aow_sim_combat_end(aow_sim_t *s, aow_combat_result_t result)
{
    if (!s || !s->battle.active) return false;
    aow_tactical_battle_t *b = &s->battle;
    aow_sim_stack_t *defender = stack(s, b->defender.stack_id);
    aow_sim_city_t *city = city_at(s, defender);
    int32_t def_x = defender ? defender->x : 0;
    int32_t def_y = defender ? defender->y : 0;
    int32_t def_level = defender ? defender->level : 0;
    if (city) city->wall_hp = b->wall_hp;

    for (unsigned side = 0; side < 2; ++side) {
        aow_tactical_stack_t *list[AOW_SIM_REINFORCEMENTS_MAX + 1];
        size_t count = team(b, side, list);
        for (size_t j = 0; j < count; ++j) {
            aow_sim_stack_t *st = stack(s, list[j]->stack_id);
            if (!st) continue;
            unsigned kept = 0;
            for (unsigned i = 0; i < st->unit_count && i < AOW_SIM_STACK_MAX; ++i) {
                uint32_t ix = st->unit_indices[i];
                if (ix < s->unit_count && s->units[ix].hp <= 0) {
                    for (size_t p = 0; p < s->player_count; ++p)
                        if (s->players[p].leader_unit_id == s->units[ix].id)
                            s->players[p].leader_alive = false;
                } else {
                    st->unit_indices[kept++] = ix;
                }
            }
            st->unit_count = (uint8_t)kept;
        }
    }
    if (result == AOW_COMBAT_ATTACKER_WON && defender) {
        aow_sim_stack_t *attacker = stack(s, b->attacker.stack_id);
        if (attacker && attacker->unit_count) {
            attacker->x = def_x; attacker->y = def_y; attacker->level = def_level;
            for (unsigned i = 0; i < attacker->unit_count; ++i) {
                uint32_t ix = attacker->unit_indices[i];
                if (ix < s->unit_count && s->units[ix].hp > 0) {
                    s->units[ix].x = def_x; s->units[ix].y = def_y; s->units[ix].level = def_level;
                }
            }
        }
        if (city) {
            if (city->owner != b->attacker_player) { char msg[64]; snprintf(msg,sizeof msg,"Captured %s",city->name && *city->name ? city->name : "city"); aow_sim_push_event(s,b->attacker_player,AOW_SIM_EV_CITY_CAPTURED,(aow_sim_pos_t){city->x,city->y,city->level},city->city_size,msg); }
            city->owner = b->attacker_player;
            if (city->structure_index < s->map.structure_count)
                s->map.structures[city->structure_index].owner_player = (uint8_t)b->attacker_player;
            aow_sim_update_city_morale(s, city);
        }
    }
    b->active = false; b->result = result;
    b->state_hash = aow_sim_combat_hash(b);
    aow_sim_update_vision(s);
    return true;
}

bool aow_sim_combat_auto_resolve(aow_sim_t *s)
{
    if (!s || !s->battle.active || s->battle.result != AOW_COMBAT_ONGOING) return false;
    aow_tactical_battle_t *b = &s->battle;
    aow_combatant_t atk[TEAM_MAX], def[TEAM_MAX];
    aow_sim_unit_t *atk_u[TEAM_MAX], *def_u[TEAM_MAX];
    size_t atk_n = 0, def_n = 0;
    for (unsigned side = 0; side < 2; ++side) {
        aow_tactical_stack_t *list[AOW_SIM_REINFORCEMENTS_MAX + 1];
        size_t count = team(b, side, list);
        for (size_t j = 0; j < count; ++j) {
            for (unsigned i = 0; i < list[j]->unit_count && i < AOW_SIM_STACK_MAX; ++i) {
                aow_sim_unit_t *u = unit(s, list[j]->unit_ids[i]);
                if (!u || u->hp <= 0) continue;
                if (side == 0 && atk_n < TEAM_MAX) {
                    atk_u[atk_n] = u; atk[atk_n++] = build_combatant(s, u, false, false);
                } else if (side == 1 && def_n < TEAM_MAX) {
                    def_u[def_n] = u; def[def_n++] = build_combatant(s, u, false, false);
                }
            }
        }
    }
    int wall_state = (b->wall_hp > 0 && !b->wall_breached) ? 2 : 0;
    (void)aow_combat_fast_score(atk, atk_n, 0, wall_state);
    (void)aow_combat_fast_score(def, def_n, 0, 0);
    aow_melee_result_t res = aow_combat_fast_resolve(&s->rng, atk, atk_n, def, def_n, wall_state);
    size_t atk_alive = 0, def_alive = 0;
    for (size_t i = 0; i < atk_n; ++i) { atk_u[i]->hp = atk[i].stats.hp; if (atk_u[i]->hp > 0) ++atk_alive; }
    for (size_t i = 0; i < def_n; ++i) { def_u[i]->hp = def[i].stats.hp; if (def_u[i]->hp > 0) ++def_alive; }
    aow_combat_result_t result = atk_alive && !def_alive ? AOW_COMBAT_ATTACKER_WON :
        def_alive && !atk_alive ? AOW_COMBAT_DEFENDER_WON : AOW_COMBAT_DRAW;
    for (size_t i = 0; i < atk_n; ++i) award(s, atk_u[i], result == AOW_COMBAT_ATTACKER_WON ? 10 : 5);
    for (size_t i = 0; i < def_n; ++i) award(s, def_u[i], result == AOW_COMBAT_DEFENDER_WON ? 10 : 5);
    aow_sim_cmd_t cmd = {0}; cmd.kind = AOW_CMD_TACTICAL_AUTO_RESOLVE;
    log_event(b, &cmd, res.damage_to_defender - res.damage_to_attacker);
    return aow_sim_combat_end(s, result);
}
