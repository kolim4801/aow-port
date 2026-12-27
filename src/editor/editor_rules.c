/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "editor/aow_editor.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>

static void *ra(aow_ruleset_t *r, size_t n, size_t w)
{
    size_t z;
    if (aow_mul_size_overflow(n, w, &z)) return NULL;
    return n ? aow_arena_alloc_zero(&r->storage, z, _Alignof(max_align_t)) : NULL;
}
static const char *rs(aow_ruleset_t *r, const char *s)
{
    return s ? aow_arena_strdup(&r->storage, s) : NULL;
}
static bool str(aow_ruleset_t *r, const char **p)
{
    if (*p) { const char *q = rs(r, *p); if (!q) return false; *p = q; }
    return true;
}
static bool ints(aow_ruleset_t *r, aow_rule_int_list_t *l)
{
    if (!l->count) { l->values = NULL; return true; }
    int32_t *p = ra(r, l->count, sizeof *p);
    if (!p) return false;
    memcpy(p, l->values, l->count * sizeof *p); l->values = p; return true;
}
static bool terrains(aow_ruleset_t *r, aow_rule_terrain_list_t *l)
{
    if (!l->count) { l->values = NULL; return true; }
    uint16_t *p = ra(r, l->count, sizeof *p);
    if (!p) return false;
    memcpy(p, l->values, l->count * sizeof *p); l->values = p; return true;
}
static bool source(aow_ruleset_t *r, aow_rule_source_t *s)
{
    if (!s->size) { s->data = NULL; return true; }
    uint8_t *p = ra(r, s->size, 1);
    if (!p) return false;
    memcpy(p, s->data, s->size); s->data = p; return true;
}
static bool abilities(aow_ruleset_t *r, aow_ability_set_t *a)
{
    size_t bytes = a->bit_count / 8 + (a->bit_count % 8 != 0);
    if (bytes) { uint8_t *p = ra(r, bytes, 1); if (!p) return false; memcpy(p, a->bits, bytes); a->bits = p; }
    else a->bits = NULL;
    if (a->data_count) {
        aow_ability_data_t *p = ra(r, a->data_count, sizeof *p); if (!p) return false;
        memcpy(p, a->data, a->data_count * sizeof *p); a->data = p;
        for (size_t i = 0; i < a->data_count; ++i) if (!source(r, &p[i].source)) return false;
    } else a->data = NULL;
    return true;
}
static const aow_image_sequence_t *sequence(aow_ruleset_t *r, const aow_image_sequence_t *s)
{
    if (!s) return NULL;
    aow_image_sequence_t *p = ra(r, 1, sizeof *p); if (!p) return NULL;
    *p = *s; p->library = rs(r, s->library); p->overlay = NULL;
    if (s->library && !p->library) return NULL;
    if (!ints(r, &p->frames)) return NULL;
    p->overlay = sequence(r, s->overlay);
    if (s->overlay && !p->overlay) return NULL;
    return p;
}
static bool images(aow_ruleset_t *r, aow_image_list_t *l)
{
    if (!l->count) { l->slots = NULL; return true; }
    const aow_image_sequence_t **p = ra(r, l->count, sizeof *p); if (!p) return false;
    for (size_t i = 0; i < l->count; ++i) {
        p[i] = sequence(r, l->slots[i]); if (l->slots[i] && !p[i]) return false;
    }
    l->slots = p; return true;
}
#define TABLE(name, count, type) do { \
    if (s->count) { d->name = ra(d, s->count, sizeof(type)); \
        if (!d->name) goto fail; \
        memcpy(d->name, s->name, s->count * sizeof(type)); } \
} while (0)
static bool clone_rules(aow_ruleset_t *d, const aow_ruleset_t *s)
{
    memset(d, 0, sizeof *d); aow_arena_init(&d->storage, 65536); *d = *s;
    memset(&d->storage, 0, sizeof d->storage); aow_arena_init(&d->storage, 65536);
    d->release_dict = d->resstr_dict = NULL;
    d->races = NULL; d->abilities = NULL; d->units = NULL; d->spells = NULL;
    d->items = NULL; d->heroes = NULL; d->hero_resources = NULL; d->terrains = NULL;
    d->structures = NULL; d->lookup = NULL; d->unit_gfx = d->face_gfx = d->item_gfx = NULL;
    d->combat_resources = NULL; d->texts = NULL;
    if (!str(d, &d->name)) goto fail;
    d->effects = s->effects;
    TABLE(races,race_count,aow_race_def_t); TABLE(abilities,ability_count,aow_ability_def_t);
    TABLE(units,unit_count,aow_unit_def_t); TABLE(spells,spell_count,aow_spell_def_t);
    TABLE(items,item_count,aow_item_def_t); TABLE(heroes,hero_count,aow_hero_def_t);
    TABLE(hero_resources,hero_resource_count,aow_hero_resource_def_t);
    TABLE(terrains,terrain_count,aow_terrain_def_t); TABLE(structures,structure_count,aow_structure_def_t);
    TABLE(unit_gfx,unit_gfx_count,aow_gfx_def_t); TABLE(face_gfx,face_gfx_count,aow_gfx_def_t);
    TABLE(item_gfx,item_gfx_count,aow_gfx_def_t); TABLE(combat_resources,combat_resource_count,aow_combat_resource_def_t);
    TABLE(texts,text_count,aow_rule_text_def_t);
    for (size_t i=0;i<d->race_count;i++) { aow_race_def_t *p=&d->races[i];
        if (!str(d,&p->name)||!str(d,&p->plural)||!str(d,&p->adjective)||!str(d,&p->library)||!str(d,&p->description)||!source(d,&p->resource.source)||!ints(d,&p->diplomatic_relations)||!ints(d,&p->parameters)||!ints(d,&p->terrain_preferences)||!ints(d,&p->unit_pool)||!ints(d,&p->hero_pool)) goto fail; }
    for(size_t i=0;i<d->ability_count;i++){aow_ability_def_t*p=&d->abilities[i];if(!str(d,&p->description)||!source(d,&p->source)||!images(d,&p->images))goto fail;}
    for(size_t i=0;i<d->unit_count;i++){aow_unit_def_t*p=&d->units[i];if(!str(d,&p->name)||!str(d,&p->race_prefix)||!str(d,&p->description)||!str(d,&p->library)||!source(d,&p->resource.source)||!abilities(d,&p->abilities)||!abilities(d,&p->silver_abilities)||!abilities(d,&p->gold_abilities))goto fail;}
    for(size_t i=0;i<d->spell_count;i++){aow_spell_def_t*p=&d->spells[i];if(!str(d,&p->description)||!source(d,&p->source)||!images(d,&p->images))goto fail;}
    for(size_t i=0;i<d->item_count;i++){aow_item_def_t*p=&d->items[i];if(!str(d,&p->name)||!str(d,&p->secondary_name)||!str(d,&p->description)||!str(d,&p->library)||!source(d,&p->source)||!abilities(d,&p->abilities))goto fail;}
    for(size_t i=0;i<d->hero_count;i++){aow_hero_def_t*p=&d->heroes[i];if(!str(d,&p->name)||!str(d,&p->nickname)||!str(d,&p->portrait_library)||!source(d,&p->source)||!abilities(d,&p->abilities)||!ints(d,&p->spheres))goto fail;}
    for(size_t i=0;i<d->hero_resource_count;i++){aow_hero_resource_def_t*p=&d->hero_resources[i];if(!str(d,&p->name)||!source(d,&p->resource.source)||!abilities(d,&p->abilities))goto fail;}
    for(size_t i=0;i<d->terrain_count;i++){aow_terrain_def_t*p=&d->terrains[i];if(!str(d,&p->label)||!source(d,&p->resource.source)||!terrains(d,&p->terrains)||!images(d,&p->images)||!images(d,&p->secondary_images))goto fail;}
    for(size_t i=0;i<d->structure_count;i++){aow_structure_def_t*p=&d->structures[i];if(!str(d,&p->map.label)||!source(d,&p->map.resource.source)||!terrains(d,&p->map.terrains)||!images(d,&p->map.images)||!images(d,&p->map.secondary_images)||!str(d,&p->name)||!str(d,&p->description)||!ints(d,&p->garrison)||!ints(d,&p->production)||!ints(d,&p->exploration)||!ints(d,&p->prisoners))goto fail;}
    for(size_t k=0;k<3;k++){aow_gfx_def_t *v=k==0?d->unit_gfx:k==1?d->face_gfx:d->item_gfx;size_t n=k==0?d->unit_gfx_count:k==1?d->face_gfx_count:d->item_gfx_count;for(size_t i=0;i<n;i++)if(!str(d,&v[i].name)||!str(d,&v[i].library)||!source(d,&v[i].resource.source)||!images(d,&v[i].images))goto fail;}
    for(size_t i=0;i<d->combat_resource_count;i++){aow_terrain_def_t*p=&d->combat_resources[i].map;if(!str(d,&p->label)||!source(d,&p->resource.source)||!terrains(d,&p->terrains)||!images(d,&p->images)||!images(d,&p->secondary_images))goto fail;}
    for(size_t i=0;i<d->text_count;i++){aow_rule_text_def_t*p=&d->texts[i];if(!str(d,&p->title)||!str(d,&p->body)||!source(d,&p->resource.source))goto fail;}
    if (!images(d, &d->effects)) goto fail;
    d->canonical_hash = aow_ruleset_compute_hash(d);
    return true;
fail:aow_ruleset_free(d);return false;
}
#undef TABLE
bool aow_editor_set_base_ruleset(aow_editor_t *ed,const aow_ruleset_t *base)
{
    if (!ed || !base) return false;
    aow_ruleset_t a,b;
    if(!clone_rules(&a,base))return false;
    if(!clone_rules(&b,base)){aow_ruleset_free(&a);return false;}
    if(ed->has_ruleset){aow_ruleset_free(&ed->ruleset);aow_ruleset_free(&ed->baseline_ruleset);}
    ed->ruleset=a;ed->baseline_ruleset=b;ed->has_ruleset=true;ed->rules_dirty=false;ed->dirty=ed->map_dirty;return true;
}
static void changed(aow_editor_t *e){e->ruleset.canonical_hash=aow_ruleset_compute_hash(&e->ruleset);e->rules_dirty=e->ruleset.canonical_hash!=e->baseline_ruleset.canonical_hash;e->dirty=e->map_dirty||e->rules_dirty;}
#define FIND(table,count,expr) for(size_t i=0;i<e->ruleset.count;i++)if((expr)==id)
bool aow_editor_edit_race(aow_editor_t*e,int32_t id,const aow_race_def_t*v){if(!e||!e->has_ruleset||!v)return false;FIND(races,race_count,e->ruleset.races[i].resource.id){aow_race_def_t*p=&e->ruleset.races[i];p->alignment=v->alignment;p->city_growth=v->city_growth;p->gold_modifier=v->gold_modifier;p->mana_modifier=v->mana_modifier;p->parameter=v->parameter;changed(e);return true;}return false;}
bool aow_editor_set_race_alignment(aow_editor_t*e,int32_t id,int32_t x){if(!e||!e->has_ruleset)return false;FIND(races,race_count,e->ruleset.races[i].resource.id){e->ruleset.races[i].alignment=x;changed(e);return true;}return false;}
bool aow_editor_set_race_economy(aow_editor_t*e,int32_t id,int32_t g,int32_t gold,int32_t mana){if(!e||!e->has_ruleset)return false;FIND(races,race_count,e->ruleset.races[i].resource.id){aow_race_def_t*p=&e->ruleset.races[i];p->city_growth=g;p->gold_modifier=gold;p->mana_modifier=mana;changed(e);return true;}return false;}
bool aow_editor_set_race_relation(aow_editor_t*e,int32_t id,size_t j,int32_t x){if(!e||!e->has_ruleset||j==SIZE_MAX)return false;FIND(races,race_count,e->ruleset.races[i].resource.id){aow_race_def_t*p=&e->ruleset.races[i];size_t n=j+1>p->diplomatic_relations.count?j+1:p->diplomatic_relations.count;int32_t*q=ra(&e->ruleset,n,sizeof*q);if(!q)return false;if(p->diplomatic_relations.count)memcpy(q,p->diplomatic_relations.values,p->diplomatic_relations.count*sizeof*q);q[j]=x;p->diplomatic_relations=(aow_rule_int_list_t){q,n};changed(e);return true;}return false;}
bool aow_editor_edit_unit(aow_editor_t*e,int32_t id,const aow_unit_def_t*v){if(!e||!e->has_ruleset||!v)return false;FIND(units,unit_count,e->ruleset.units[i].resource.id){aow_unit_def_t*p=&e->ruleset.units[i];p->stats=v->stats;p->race_id=v->race_id;p->alignment=v->alignment;p->tier=v->tier;p->gold_cost=v->gold_cost;p->mana_cost=v->mana_cost;p->upkeep=v->upkeep;p->vision=v->vision;p->movement_flags=v->movement_flags;p->type=v->type;p->rank_behavior=v->rank_behavior;p->gender=v->gender;p->transport_capacity=v->transport_capacity;p->size=v->size;p->rank_flag=v->rank_flag;if(v->name){p->name=rs(&e->ruleset,v->name);if(!p->name)return false;}if(v->description){p->description=rs(&e->ruleset,v->description);if(!p->description)return false;}changed(e);return true;}return false;}
#undef FIND

static bool set_ability_bit(aow_ruleset_t *r, aow_ability_set_t *a, int32_t ability_id, bool enabled)
{
    if (ability_id < 0 || ability_id >= 65536) return false;
    size_t new_bits = (size_t)ability_id + 1 > a->bit_count ? (size_t)ability_id + 1 : a->bit_count;
    size_t new_bytes = new_bits / 8 + (new_bits % 8 != 0);
    size_t old_bytes = a->bit_count / 8 + (a->bit_count % 8 != 0);
    uint8_t *buf = ra(r, new_bytes, 1);
    if (!buf) return false;
    if (old_bytes) memcpy(buf, a->bits, old_bytes);
    if (enabled) buf[ability_id / 8] |= (uint8_t)(1u << (ability_id % 8));
    else buf[ability_id / 8] &= (uint8_t)~(uint8_t)(1u << (ability_id % 8));
    a->bits = buf; a->bit_count = new_bits;
    return true;
}

bool aow_editor_set_unit_ability(aow_editor_t *ed, int32_t id, int32_t ability_id, bool enabled)
{
    if (!ed || !ed->has_ruleset) return false;
    for (size_t i = 0; i < ed->ruleset.unit_count; ++i) if (ed->ruleset.units[i].resource.id == id) {
        if (!set_ability_bit(&ed->ruleset, &ed->ruleset.units[i].abilities, ability_id, enabled)) return false;
        changed(ed); return true;
    }
    return false;
}

bool aow_editor_add_unit(aow_editor_t *ed, int32_t id, const aow_unit_def_t *value)
{
    if (!ed || !ed->has_ruleset || !value) return false;
    size_t at = 0;
    while (at < ed->ruleset.unit_count && ed->ruleset.units[at].resource.id < id) ++at;
    if (at < ed->ruleset.unit_count && ed->ruleset.units[at].resource.id == id) return false;
    size_t count = ed->ruleset.unit_count;
    aow_unit_def_t *arr = ra(&ed->ruleset, count + 1, sizeof *arr);
    if (!arr) return false;
    if (at) memcpy(arr, ed->ruleset.units, at * sizeof *arr);
    arr[at] = *value; arr[at].resource.id = id;
    if (at < count) memcpy(arr + at + 1, ed->ruleset.units + at, (count - at) * sizeof *arr);
    aow_unit_def_t *u = &arr[at];
    if (!str(&ed->ruleset, &u->name) || !str(&ed->ruleset, &u->race_prefix) ||
        !str(&ed->ruleset, &u->description) || !str(&ed->ruleset, &u->library) ||
        !source(&ed->ruleset, &u->resource.source) || !abilities(&ed->ruleset, &u->abilities) ||
        !abilities(&ed->ruleset, &u->silver_abilities) || !abilities(&ed->ruleset, &u->gold_abilities)) return false;
    ed->ruleset.units = arr; ++ed->ruleset.unit_count; changed(ed); return true;
}

bool aow_editor_clone_unit(aow_editor_t *ed, int32_t source_id, int32_t new_id, const char *name)
{
    if (!ed || !ed->has_ruleset) return false;
    for (size_t i = 0; i < ed->ruleset.unit_count; ++i) if (ed->ruleset.units[i].resource.id == source_id) {
        aow_unit_def_t copy = ed->ruleset.units[i]; if (name) copy.name = name;
        return aow_editor_add_unit(ed, new_id, &copy);
    }
    return false;
}

bool aow_editor_edit_spell(aow_editor_t *ed, int32_t id, const aow_spell_def_t *value)
{
    if (!ed || !ed->has_ruleset || !value) return false;
    for (size_t i = 0; i < ed->ruleset.spell_count; ++i) if (ed->ruleset.spells[i].id == id) {
        aow_spell_def_t *p = &ed->ruleset.spells[i];
        p->sphere=value->sphere; p->tier=value->tier; p->category=value->category;
        p->research_cost=value->research_cost; p->cast_cost=value->cast_cost; p->upkeep=value->upkeep;
        p->power=value->power; p->damage=value->damage; p->target_mask=value->target_mask;
        if (value->description && !(p->description=rs(&ed->ruleset,value->description))) return false;
        changed(ed); return true;
    }
    return false;
}

bool aow_editor_edit_hero(aow_editor_t *ed, int32_t id, const aow_hero_def_t *value)
{
    if (!ed || !ed->has_ruleset || !value) return false;
    for (size_t i = 0; i < ed->ruleset.hero_count; ++i) if (ed->ruleset.heroes[i].id == id) {
        aow_hero_def_t *p = &ed->ruleset.heroes[i];
        p->race_id=value->race_id; p->xp=value->xp; p->level=value->level;
        p->casting_points=value->casting_points; p->gender=value->gender;
        p->base_stats=value->base_stats; p->bonuses=value->bonuses;
        if (value->name && !(p->name=rs(&ed->ruleset,value->name))) return false;
        if (value->nickname && !(p->nickname=rs(&ed->ruleset,value->nickname))) return false;
        changed(ed); return true;
    }
    return false;
}

bool aow_editor_set_hero_ability(aow_editor_t *ed, int32_t id, int32_t ability_id, bool enabled)
{
    if (!ed || !ed->has_ruleset) return false;
    for (size_t i = 0; i < ed->ruleset.hero_count; ++i) if (ed->ruleset.heroes[i].id == id) {
        if (!set_ability_bit(&ed->ruleset, &ed->ruleset.heroes[i].abilities, ability_id, enabled)) return false;
        changed(ed); return true;
    }
    return false;
}

bool aow_editor_edit_item(aow_editor_t *ed, int32_t id, const aow_item_def_t *value)
{
    if (!ed || !ed->has_ruleset || !value) return false;
    for (size_t i = 0; i < ed->ruleset.item_count; ++i) if (ed->ruleset.items[i].id == id) {
        aow_item_def_t *p = &ed->ruleset.items[i];
        p->library_id=value->library_id; p->gfx_id=value->gfx_id; p->slot=value->slot;
        p->gold_cost=value->gold_cost; p->parameter=value->parameter; p->icon_index=value->icon_index;
        p->availability=value->availability; p->flag=value->flag; p->bonuses=value->bonuses;
        if (value->name && !(p->name=rs(&ed->ruleset,value->name))) return false;
        if (value->secondary_name && !(p->secondary_name=rs(&ed->ruleset,value->secondary_name))) return false;
        if (value->description && !(p->description=rs(&ed->ruleset,value->description))) return false;
        changed(ed); return true;
    }
    return false;
}

static bool appendf(aow_writer_t *w, const char *fmt, ...)
{
    char buf[256]; va_list ap; va_start(ap, fmt); int n = vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    return n >= 0 && (size_t)n < sizeof buf && aow_writer_write_bytes(w, buf, (size_t)n);
}

bool aow_editor_generate_rules_delta_toml(const aow_editor_t *ed, char **out)
{
    if (!ed || !out) return false;
    *out = NULL;
    if (!ed->has_ruleset) { *out = aow_strdup(""); return *out != NULL; }
    aow_writer_t w; size_t sz; aow_writer_init(&w);
    for (size_t i=0;i<ed->ruleset.race_count;i++) { const aow_race_def_t *p=&ed->ruleset.races[i], *b=NULL;
        for (size_t j = 0; j < ed->baseline_ruleset.race_count; ++j)
            if (ed->baseline_ruleset.races[j].resource.id == p->resource.id) b = &ed->baseline_ruleset.races[j];
        if (!b) continue;
        bool any=p->alignment!=b->alignment||p->city_growth!=b->city_growth||p->gold_modifier!=b->gold_modifier||p->mana_modifier!=b->mana_modifier||p->parameter!=b->parameter;
        if(any && (!appendf(&w,"[race.%" PRId32 "]\n",p->resource.id) || (p->alignment!=b->alignment&&!appendf(&w,"alignment = %" PRId32 "\n",p->alignment)) || (p->city_growth!=b->city_growth&&!appendf(&w,"city_growth = %" PRId32 "\n",p->city_growth)) || (p->gold_modifier!=b->gold_modifier&&!appendf(&w,"gold_modifier = %" PRId32 "\n",p->gold_modifier)) || (p->mana_modifier!=b->mana_modifier&&!appendf(&w,"mana_modifier = %" PRId32 "\n",p->mana_modifier)) || (p->parameter!=b->parameter&&!appendf(&w,"parameter = %" PRId32 "\n",p->parameter))))goto fail;
    }
    for (size_t i = 0; i < ed->ruleset.race_count; ++i) {
        const aow_race_def_t *p = &ed->ruleset.races[i], *b = NULL;
        for (size_t j = 0; j < ed->baseline_ruleset.race_count; ++j)
            if (ed->baseline_ruleset.races[j].resource.id == p->resource.id) b = &ed->baseline_ruleset.races[j];
        if (b && p->diplomatic_relations.count != b->diplomatic_relations.count) {
            if (!appendf(&w, "# editor-ext: race %" PRId32 " diplomatic_relations\n", p->resource.id)) goto fail;
        } else if (b && p->diplomatic_relations.count && memcmp(p->diplomatic_relations.values, b->diplomatic_relations.values, p->diplomatic_relations.count * sizeof *p->diplomatic_relations.values)) {
            if (!appendf(&w, "# editor-ext: race %" PRId32 " diplomatic_relations\n", p->resource.id)) goto fail;
        }
    }
    for (size_t i = 0; i < ed->ruleset.unit_count; ++i) {
        const aow_unit_def_t *p = &ed->ruleset.units[i], *b = NULL;
        for (size_t j = 0; j < ed->baseline_ruleset.unit_count; ++j)
            if (ed->baseline_ruleset.units[j].resource.id == p->resource.id) b = &ed->baseline_ruleset.units[j];
        if (!b) { if (!appendf(&w, "# editor-ext: custom unit %" PRId32 "\n", p->resource.id)) goto fail; continue; }
        bool header = false;
#define UNIT_FIELD(member, key) do { \
    if (p->member != b->member) { \
        if (!header && !appendf(&w, "[unit.%" PRId32 "]\n", p->resource.id)) goto fail; \
        header = true; \
        if (!appendf(&w, #key " = %" PRId32 "\n", (int32_t)p->member)) goto fail; \
    } \
} while (0)
#define UNITOUT(f) UNIT_FIELD(f, f)
        UNITOUT(race_id); UNITOUT(alignment); UNITOUT(tier); UNITOUT(gold_cost);
        UNITOUT(mana_cost); UNITOUT(upkeep); UNITOUT(vision); UNITOUT(movement_flags);
        UNITOUT(gfx_id); UNITOUT(sprite_index); UNITOUT(type); UNITOUT(rank_behavior);
        UNITOUT(gender); UNITOUT(transport_capacity); UNITOUT(size); UNITOUT(rank_flag);
#undef UNITOUT
#define STATOUT(f) UNIT_FIELD(stats.f, f)
        STATOUT(hp); STATOUT(mp); STATOUT(attack); STATOUT(defense); STATOUT(damage); STATOUT(resistance);
#undef STATOUT
#undef UNIT_FIELD
        if (p->abilities.bit_count != b->abilities.bit_count || p->abilities.data_count != b->abilities.data_count ||
            (p->abilities.bit_count && memcmp(p->abilities.bits, b->abilities.bits, p->abilities.bit_count / 8 + (p->abilities.bit_count % 8 != 0))))
            if (!appendf(&w, "# editor-ext: unit %" PRId32 " abilities\n", p->resource.id)) goto fail;
    }
    for (size_t i = 0; i < ed->ruleset.spell_count; ++i) {
        const aow_spell_def_t *p = &ed->ruleset.spells[i], *b = NULL;
        for (size_t j = 0; j < ed->baseline_ruleset.spell_count; ++j) if (ed->baseline_ruleset.spells[j].id == p->id) b = &ed->baseline_ruleset.spells[j];
        if (!b) continue;
#define SD(f) (p->f != b->f)
        if (SD(sphere)||SD(tier)||SD(category)||SD(research_cost)||SD(cast_cost)||SD(upkeep)||SD(power)||SD(damage)||SD(target_mask)) {
            if (!appendf(&w, "[spell.%" PRId32 "]\n", p->id)) goto fail;
#define SO(f) if (SD(f) && !appendf(&w, #f " = %" PRId32 "\n", (int32_t)p->f)) goto fail
            SO(sphere); SO(tier); SO(category); SO(research_cost); SO(cast_cost); SO(upkeep); SO(power); SO(damage); SO(target_mask);
#undef SO
        }
#undef SD
    }
    for (size_t i = 0; i < ed->ruleset.ability_count; ++i) {
        const aow_ability_def_t *p = &ed->ruleset.abilities[i], *b = NULL;
        for (size_t j = 0; j < ed->baseline_ruleset.ability_count; ++j) if (ed->baseline_ruleset.abilities[j].id == p->id) b = &ed->baseline_ruleset.abilities[j];
        if (!b) continue;
#define AD(f) (p->f != b->f)
        if (AD(type)||AD(value)||AD(cost)||AD(damage_type)||AD(flags)) {
            if (!appendf(&w, "[ability.%" PRId32 "]\n", p->id)) goto fail;
#define AO(f) if (AD(f) && !appendf(&w, #f " = %" PRId32 "\n", (int32_t)p->f)) goto fail
            AO(type); AO(value); AO(cost); AO(damage_type); AO(flags);
#undef AO
        }
#undef AD
    }
    for (size_t i = 0; i < ed->ruleset.item_count; ++i) {
        const aow_item_def_t *p = &ed->ruleset.items[i], *b = NULL;
        for (size_t j = 0; j < ed->baseline_ruleset.item_count; ++j) if (ed->baseline_ruleset.items[j].id == p->id) b = &ed->baseline_ruleset.items[j];
        if (!b) continue;
#define ID(f) (p->f != b->f)
        bool any = ID(library_id)||ID(gfx_id)||ID(slot)||ID(gold_cost)||ID(parameter)||ID(icon_index)||ID(availability)||p->bonuses.hp!=b->bonuses.hp||p->bonuses.mp!=b->bonuses.mp||p->bonuses.attack!=b->bonuses.attack||p->bonuses.defense!=b->bonuses.defense||p->bonuses.damage!=b->bonuses.damage||p->bonuses.resistance!=b->bonuses.resistance;
        if (any) {
            if (!appendf(&w, "[item.%" PRId32 "]\n", p->id)) goto fail;
#define IO(f) if (ID(f) && !appendf(&w, #f " = %" PRId32 "\n", (int32_t)p->f)) goto fail
            IO(library_id); IO(gfx_id); IO(slot); IO(gold_cost); IO(parameter); IO(icon_index); IO(availability);
#undef IO
#define IB(f) if (p->bonuses.f != b->bonuses.f && !appendf(&w, #f " = %" PRId32 "\n", p->bonuses.f)) goto fail
            IB(hp); IB(mp); IB(attack); IB(defense); IB(damage); IB(resistance);
#undef IB
        }
#undef ID
    }
    for (size_t i = 0; i < ed->ruleset.terrain_count; ++i) {
        const aow_terrain_def_t *p = &ed->ruleset.terrains[i], *b = NULL;
        for (size_t j = 0; j < ed->baseline_ruleset.terrain_count; ++j) if (ed->baseline_ruleset.terrains[j].resource.id == p->resource.id) b = &ed->baseline_ruleset.terrains[j];
        if (!b) continue;
#define TD(f) (p->f != b->f)
        if (TD(kind)||TD(flags)||TD(terrain_class)||TD(movement_cost)||TD(priority)||TD(category)||TD(variant)) {
            if (!appendf(&w, "[terrain.%" PRId32 "]\n", p->resource.id)) goto fail;
#define TO(f) if (TD(f) && !appendf(&w, #f " = %" PRId32 "\n", (int32_t)p->f)) goto fail
            TO(kind); TO(flags); TO(terrain_class); TO(movement_cost); TO(priority); TO(category); TO(variant);
#undef TO
        }
#undef TD
    }
    for (size_t i = 0; i < ed->ruleset.hero_count; ++i) {
        const aow_hero_def_t *p = &ed->ruleset.heroes[i], *b = NULL;
        for (size_t j = 0; j < ed->baseline_ruleset.hero_count; ++j) if (ed->baseline_ruleset.heroes[j].id == p->id) b = &ed->baseline_ruleset.heroes[j];
        if (b && memcmp(p, b, sizeof *p) != 0 && !appendf(&w, "# editor-ext: hero %" PRId32 " edits\n", p->id)) goto fail;
    }
    if (!aow_writer_write_u8(&w, 0)) goto fail;
    *out = (char *)aow_writer_detach(&w, &sz);
    return *out != NULL;
fail:aow_writer_destroy(&w);return false;
}
