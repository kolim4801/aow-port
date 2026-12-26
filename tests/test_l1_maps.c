/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _POSIX_C_SOURCE 200809L
#include "fmt/aow_map_fmt.h"
#include "platform/aow_platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define ROOT "/srv/storage/tmp/aow-l1-maps-check"
#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s:%d: %s failed (%s)\n", __FILE__, __LINE__, #expr, context); \
    exit(EXIT_FAILURE); } } while (0)
static const char *context = "synthetic";

#define EQ(f) CHECK(a->f == b->f)
#define TEXT(f) CHECK((!a->f && !b->f) || (a->f && b->f && !strcmp(a->f, b->f)))
#define ARRAY(f) CHECK(!memcmp(a->f, b->f, sizeof(a->f)))

static void compare_hex(const aow_map_hex_t *a, const aow_map_hex_t *b)
{
    EQ(terrain_id); EQ(terrain_class_id); EQ(overlay_id); EQ(overlay_class_id);
    EQ(road_id); EQ(road_mask); EQ(river_mask); EQ(elevation); EQ(flags);
    EQ(owner_id); EQ(structure_index); EQ(visibility_mask); EQ(stack_count);
}

static void compare_player(const aow_map_player_t *a, const aow_map_player_t *b)
{
    EQ(player_id); TEXT(name); EQ(race_id); EQ(player_type); EQ(status); EQ(alignment);
    EQ(team_flags); EQ(gold); EQ(mana); EQ(research_points); EQ(researching_spell_id);
    EQ(casting_limit); EQ(is_ai); EQ(ai_difficulty); EQ(is_independent);
    EQ(leader_unit_idx); EQ(camera_x); EQ(camera_y); EQ(camera_level); ARRAY(diplomacy);
}

static void compare_site(const aow_map_structure_t *a, const aow_map_structure_t *b)
{
    EQ(class_id); EQ(kind); EQ(resource_id); EQ(structure_id); TEXT(name);
    EQ(x); EQ(y); EQ(level); EQ(anchor_x); EQ(anchor_y); EQ(owner_player);
    EQ(race_id); EQ(city_size); EQ(population); EQ(gold_bonus); EQ(mana_bonus);
    EQ(walls); EQ(state_flags); EQ(defenders_mode); EQ(production_item_id);
    EQ(production_status); EQ(upgrades); EQ(has_link); EQ(dst_x); EQ(dst_y);
    EQ(dst_level); EQ(cave_entrance_type);
}

static void compare_unit(const aow_map_unit_t *a, const aow_map_unit_t *b)
{
    EQ(class_id); EQ(resource_id); EQ(unique_id); TEXT(name); TEXT(nickname);
    EQ(x); EQ(y); EQ(level); EQ(facing); EQ(owner_player); EQ(race_id);
    EQ(is_hero); EQ(is_leader); EQ(hp); EQ(mp); EQ(xp); EQ(level_num); EQ(morale);
    EQ(attack_bonus); EQ(defense_bonus); EQ(damage_bonus); EQ(hp_bonus); EQ(mp_bonus);
    EQ(resistance_bonus); EQ(face_index); EQ(library_hero_id); ARRAY(spell_spheres);
    EQ(sphere_count); EQ(ability_count); EQ(item_count); EQ(stack_id);
    EQ(dst_x); EQ(dst_y); EQ(dst_level);
}

static void compare_event(const aow_map_event_t *a, const aow_map_event_t *b)
{
    EQ(event_id); EQ(class_id); EQ(type); EQ(trigger_mode); EQ(x); EQ(y);
    EQ(level); EQ(target_player); TEXT(title); TEXT(payload);
}

static void compare_map(const aow_map_t *a, const aow_map_t *b)
{
    TEXT(title); TEXT(description); TEXT(notes); TEXT(author); TEXT(hss_ref);
    EQ(version); EQ(map_class_id); EQ(is_tactical); EQ(is_editor_save);
    EQ(map_width); EQ(map_height); EQ(level_count); EQ(viewed_layer);
    EQ(camera_x); EQ(camera_y); EQ(camera_z); EQ(active_player); EQ(day_turn);
    EQ(rng_seed); EQ(victory_condition); EQ(victory_value); EQ(victory_gold);
    EQ(victory_mana); EQ(independent_ai_mode); EQ(game_type); EQ(play_mode);
    EQ(tactical_combat_mode); EQ(turn_order_mode); EQ(transfer_points);
    EQ(transfer_gold_limit); EQ(transfer_mana_limit); EQ(max_hero_level);
    EQ(player_count); EQ(structure_count); EQ(unit_count); EQ(event_count);
    for (size_t i = 0; i < a->level_count; ++i) {
        EQ(levels[i].layer_index); EQ(levels[i].class_id); EQ(levels[i].width);
        EQ(levels[i].height); EQ(levels[i].is_dark);
        for (size_t j = 0; j < (size_t)a->levels[i].width * a->levels[i].height; ++j)
            compare_hex(&a->levels[i].hexes[j], &b->levels[i].hexes[j]);
    }
    for (size_t i = 0; i < a->player_count; ++i) compare_player(&a->players[i], &b->players[i]);
    for (size_t i = 0; i < a->structure_count; ++i) compare_site(&a->structures[i], &b->structures[i]);
    for (size_t i = 0; i < a->unit_count; ++i) compare_unit(&a->units[i], &b->units[i]);
    for (size_t i = 0; i < a->event_count; ++i) compare_event(&a->events[i], &b->events[i]);
    EQ(canonical_hash);
    CHECK(b->canonical_hash && b->canonical_hash == aow_map_compute_hash(b));
}

static void compare_save(const aow_save_t *a, const aow_save_t *b)
{
    EQ(format_version); EQ(is_cleanroom_ext); TEXT(save_name); EQ(turn_number);
    EQ(active_player); EQ(rng_state); EQ(sim_tick); EQ(has_campaign_state);
    TEXT(campaign_filename); EQ(campaign_node_id); EQ(campaign_transfer_points);
    EQ(campaign_difficulty); compare_map(&a->map, &b->map); EQ(state_hash);
    CHECK(b->state_hash && b->state_hash == aow_save_compute_hash(b));
}

static void compare_node(const aow_campaign_node_t *a, const aow_campaign_node_t *b)
{
    EQ(node_id); TEXT(scenario_filename); TEXT(music_filename); TEXT(editor_id);
    TEXT(title); TEXT(rival_status); EQ(map_x); EQ(map_y); EQ(act_stage);
    ARRAY(branch_targets); EQ(branch_count); EQ(next_on_victory); EQ(next_on_defeat);
    EQ(has_scenario); EQ(is_victory_ending); EQ(is_defeat_ending);
}

static void compare_campaign(const aow_campaign_t *a, const aow_campaign_t *b)
{
    TEXT(title); TEXT(description); EQ(faction_index); EQ(starting_node_id);
    EQ(current_node_id); EQ(difficulty); EQ(mode_flag); EQ(is_finished);
    EQ(transfer_points); EQ(transfer_gold); EQ(transfer_mana); EQ(visited_count);
    EQ(outcome_count); EQ(has_embedded_save); EQ(embedded_save_size); EQ(node_count);
    CHECK(!a->visited_count || !memcmp(a->visited_node_ids, b->visited_node_ids, a->visited_count * sizeof(int32_t)));
    CHECK(!a->outcome_count || !memcmp(a->scenario_outcomes, b->scenario_outcomes, a->outcome_count));
    CHECK(!a->embedded_save_size || !memcmp(a->embedded_save_data, b->embedded_save_data, a->embedded_save_size));
    for (size_t i = 0; i < a->node_count; ++i) compare_node(&a->nodes[i], &b->nodes[i]);
}

static char *copy_text(const char *text)
{
    char *copy = aow_strdup(text);
    CHECK(copy);
    return copy;
}

static void populate_map(aow_map_t *m, bool tactical)
{
    aow_map_init(m);
    m->version = 16;
    m->is_tactical = tactical;
    m->map_class_id = tactical ? AOW_MAP_CLASS_TACTICAL : AOW_MAP_CLASS_STRATEGIC;
    m->title = copy_text("Test valley");
    m->description = copy_text("One\r\nTwo");
    m->notes = copy_text("Synthetic");
    m->author = copy_text("Fixture");
    m->hss_ref = copy_text("fixture.hss");
    m->map_width = 12; m->map_height = 10; m->level_count = tactical ? 1 : 3;
    m->viewed_layer = m->level_count - 1;
    m->camera_x = 5; m->camera_y = 6; m->camera_z = m->viewed_layer;
    m->day_turn = 513; m->active_player = 2; m->rng_seed = 0xfedcba98u;
    m->is_editor_save = true; m->victory_condition = AOW_VICTORY_GOLD;
    m->victory_value = 9; m->victory_gold = 1200; m->victory_mana = 400;
    m->independent_ai_mode = 1; m->game_type = 2; m->play_mode = 3;
    m->tactical_combat_mode = 1; m->turn_order_mode = 2; m->transfer_points = 35;
    m->transfer_gold_limit = 80; m->transfer_mana_limit = 60; m->max_hero_level = 11;
    for (int z = 0; z < m->level_count; ++z) {
        aow_map_level_t *l = &m->levels[z];
        l->layer_index = z; l->class_id = tactical ? 0x220102 : 0x20013;
        l->width = m->map_width; l->height = m->map_height; l->is_dark = z != 0;
        l->hexes = aow_calloc(120, sizeof(*l->hexes));
        CHECK(l->hexes);
        for (int i = 0; i < 120; ++i) {
            aow_map_hex_t *h = &l->hexes[i];
            h->terrain_id = 1 + (i + z) % 7;
            h->terrain_class_id = tactical ? 0x220500 : 0x20152;
            h->owner_id = h->structure_index = -1;
            h->flags = 0x8000 | i; h->visibility_mask = 1u << (i % 12);
            if (i % 5 == 0) {
                h->river_mask = 3; h->elevation = -1;
                if (!tactical) h->terrain_class_id = 0x2073d;
            } else if (i % 3 == 0) {
                h->overlay_id = 10 + i; h->elevation = 1 + i % 2;
                h->overlay_class_id = i % 2 ? 0x2016a : 0x20168;
            }
            if (i % 4 == 0) { h->road_id = 7; h->road_mask = h->river_mask ? 4 : 1; }
        }
    }
    if (tactical) { m->canonical_hash = aow_map_compute_hash(m); return; }
    m->player_count = 3; m->players = aow_calloc(3, sizeof(*m->players));
    m->unit_count = 6; m->units = aow_calloc(6, sizeof(*m->units));
    CHECK(m->players && m->units);
    for (int i = 0; i < 3; ++i) {
        aow_map_player_t *p = &m->players[i];
        *p = (aow_map_player_t){.player_id = i, .name = copy_text(i ? (i == 1 ? "Red" : "Blue") : "Neutral"),
            .race_id = i + 2, .player_type = i, .status = 1, .alignment = i + 1,
            .team_flags = 1u << i, .gold = 300 + i, .mana = 150 + i, .research_points = 27 + i,
            .researching_spell_id = 43, .casting_limit = 65, .is_ai = i != 1, .ai_difficulty = i,
            .is_independent = !i, .leader_unit_idx = i ? (i - 1) * 3 : -1,
            .camera_x = i + 3, .camera_y = 5, .camera_level = i};
        for (int j = 0; j < AOW_MAP_DIPLOMACY_SLOTS; ++j)
            p->diplomacy[j] = j == i ? AOW_DIPLOMACY_ALLIANCE :
                              j >= 3 ? AOW_DIPLOMACY_UNKNOWN : i && j ? AOW_DIPLOMACY_WAR : AOW_DIPLOMACY_PEACE;
    }
    for (int i = 0; i < 6; ++i) {
        int team = 1 + i / 3, role = i % 3;
        aow_map_unit_t *u = &m->units[i];
        *u = (aow_map_unit_t){.class_id = role == 0 ? 0x20232 : role == 1 ? 0x20230 : 0x20213,
            .resource_id = 30 + i, .unique_id = 100 + i, .name = copy_text("Scout"),
            .nickname = copy_text("Swift"), .x = team + 2, .y = 7, .level = 2 - team,
            .facing = team, .owner_player = team, .race_id = team + 2, .is_hero = role != 2,
            .is_leader = !role, .hp = 45, .mp = 12, .xp = 700 + i, .level_num = 4,
            .morale = 9, .attack_bonus = 2, .defense_bonus = 3, .damage_bonus = 4,
            .hp_bonus = 5, .mp_bonus = 6, .resistance_bonus = 7, .face_index = 8,
            .library_hero_id = 13, .spell_spheres = {1, 3, 5}, .sphere_count = 3,
            .ability_count = 4, .item_count = 2, .stack_id = 50 + team,
            .dst_x = 9, .dst_y = 2, .dst_level = 2};
        aow_map_hex_at_mut(m, u->x, u->y, u->level)->stack_count++;
    }
    static const uint32_t classes[] = {0x20108,0x20108,0x2037e,0x2037e,0x2037e,0x2037e,0x20104,0x2032a,0x203c1,0x20102};
    static const aow_structure_kind_t kinds[] = {AOW_STRUCTURE_CITY,AOW_STRUCTURE_CITY,AOW_STRUCTURE_CAVE,AOW_STRUCTURE_CAVE,AOW_STRUCTURE_CAVE,AOW_STRUCTURE_CAVE,AOW_STRUCTURE_TELEPORT,AOW_STRUCTURE_DUNGEON,AOW_STRUCTURE_EXPLORATION,AOW_STRUCTURE_SIGN};
    m->structure_count = sizeof(classes)/sizeof(classes[0]);
    m->structures = aow_calloc(m->structure_count, sizeof(*m->structures)); CHECK(m->structures);
    for (size_t i = 0; i < m->structure_count; ++i) {
        aow_map_structure_t *s = &m->structures[i];
        *s = (aow_map_structure_t){.class_id=classes[i], .kind=kinds[i], .resource_id=(int)i+10,
            .structure_id=(int)i+20, .name=copy_text("Site"), .x=(uint8_t)(i+1), .y=2,
            .level=(uint8_t)(i%3), .anchor_x=(uint8_t)(i+1), .anchor_y=2, .owner_player=1,
            .race_id=3, .city_size=2, .population=1000, .gold_bonus=12, .mana_bonus=3,
            .walls=AOW_WALL_STONE, .production_item_id=44, .production_status=2, .upgrades=7};
        if (i >= 2 && i <= 6) { s->has_link=true; s->dst_x=(uint8_t)(i+2); s->dst_y=3; s->dst_level=(uint8_t)((i+1)%3); s->cave_entrance_type=1; }
    }
    static const uint32_t event_classes[] = {0x2056d,0x2056b,0x2054b,0x2055d,0x2054d,0x20102};
    m->event_count=6; m->events=aow_calloc(m->event_count,sizeof(*m->events)); CHECK(m->events);
    for (size_t i=0;i<m->event_count;++i) m->events[i]=(aow_map_event_t){.event_id=(int)i+1,
        .class_id=event_classes[i], .type=(aow_map_event_type_t)(i+1), .trigger_mode=1,
        .x=(uint8_t)i, .y=4, .level=(uint8_t)(i%3), .target_player=1,
        .title=copy_text("Event"), .payload=copy_text("Payload")};
    m->canonical_hash=aow_map_compute_hash(m);
}

static void test_maps(void)
{
    for (int tactical=0;tactical<2;++tactical) {
        aow_map_t a,b; uint8_t *bytes=NULL; size_t size=0;
        populate_map(&a,tactical != 0);
        CHECK(aow_map_save_hsm_memory(&a,&bytes,&size)); CHECK(size>16);
        CHECK(aow_map_load_hsm_memory(bytes,size,&b)); compare_map(&a,&b); aow_map_free(&b);
        CHECK(!aow_map_load_hsm_memory(bytes, size/2, &b));
        CHECK(!aow_map_load_hsm_memory("bad",3,&b));
        aow_free(bytes); aow_map_free(&a);
    }
    puts("Synthetic maps: OK");
}

static void populate_save(aow_save_t *s)
{
    aow_save_init(s); populate_map(&s->map,false);
    s->format_version=2; s->is_cleanroom_ext=true; s->save_name=copy_text("Fixture save");
    s->turn_number=23; s->active_player=2; s->rng_state=0x123456789abcdef0ULL; s->sim_tick=9123;
    s->has_campaign_state=true; s->campaign_filename=copy_text("fixture.cam");
    s->campaign_node_id=1; s->campaign_transfer_points=18; s->campaign_difficulty=AOW_CAM_NORMAL;
    s->state_hash=aow_save_compute_hash(s);
}

static void test_saves(void)
{
    aow_save_t a,b; aow_map_t m; uint8_t *bytes=NULL; size_t size=0;
    populate_save(&a);
    CHECK(aow_save_save_sav_memory(&a,&bytes,&size));
    CHECK(aow_save_load_sav_memory(bytes,size,&b)); compare_save(&a,&b); aow_save_free(&b);
    CHECK(aow_map_load_hsm_memory(bytes,size,&m)); compare_map(&a.map,&m); aow_map_free(&m); aow_free(bytes);
    CHECK(aow_map_save_hsm_memory(&a.map,&bytes,&size));
    CHECK(aow_save_load_sav_memory(bytes,size,&b)); CHECK(b.format_version==1 && !b.is_cleanroom_ext);
    compare_map(&a.map,&b.map); aow_save_free(&b); aow_free(bytes);
    for (unsigned turn=1;turn<=7;++turn) { a.turn_number=turn; CHECK(aow_save_write_rolling_autosave(&a,ROOT "/testrun",NULL,0)); }
    for (int i=1;i<=5;++i) { char path[256]; snprintf(path,sizeof(path),ROOT "/testrun/autosave_%d.sav",i);
        CHECK(aow_save_load_sav(path,&b)); CHECK(b.turn_number==(unsigned)(8-i)); aow_save_free(&b); CHECK(remove(path)==0); }
    aow_save_free(&a); puts("Synthetic saves: OK");
}

static void test_campaigns(void)
{
    aow_campaign_t a,b; aow_save_t s,loaded; uint8_t *bytes=NULL; size_t size=0;
    populate_save(&s); aow_campaign_init(&a); a.title=copy_text("Campaign"); a.description=copy_text("Branching");
    a.starting_node_id=0; a.current_node_id=1; a.transfer_points=18; a.difficulty=AOW_CAM_NORMAL; a.node_count=3;
    for (int i=0;i<3;++i) { aow_campaign_node_t *n=&a.nodes[i]; n->node_id=i;
        n->scenario_filename=copy_text(i==2?"":"test.csm"); n->has_scenario=i!=2;
        n->title=copy_text("Node"); n->editor_id=copy_text("id"); n->music_filename=copy_text("music"); n->rival_status=copy_text("rival"); }
    a.nodes[0].branch_targets[0]=1; a.nodes[0].branch_targets[1]=2; a.nodes[0].branch_count=2;
    a.nodes[0].next_on_victory=1; a.nodes[0].next_on_defeat=2;
    a.nodes[1].is_victory_ending=true; a.nodes[2].is_defeat_ending=true;
    CHECK(aow_save_save_sav_memory(&s,&a.embedded_save_data,&a.embedded_save_size)); a.has_embedded_save=true;
    CHECK(aow_campaign_validate_graph(&a)); CHECK(aow_campaign_save_cam_memory(&a,&bytes,&size));
    CHECK(aow_campaign_load_cam_memory(bytes,size,&b)); compare_campaign(&a,&b); aow_campaign_free(&b);
    CHECK(aow_save_load_sav_memory(bytes,size,&loaded)); compare_save(&s,&loaded); aow_save_free(&loaded); aow_free(bytes);
    a.nodes[0].branch_targets[0]=99; CHECK(!aow_campaign_validate_graph(&a));
    a.nodes[0].branch_targets[0]=1; a.nodes[1].node_id=0; CHECK(!aow_campaign_validate_graph(&a));
    aow_campaign_free(&a); aow_save_free(&s); puts("Synthetic campaigns: OK");
}

typedef struct {
    size_t maps, strategic, tactical, layers, hexes, structures, cities, units, heroes, leaders, players, events;
} totals_t;

static bool has_suffix(const char *name, const char *suffix)
{
    size_t n=strlen(name), s=strlen(suffix); return n>=s && !strcasecmp(name+n-s,suffix);
}

static void corpus_maps(const char *dir, const char *suffix, size_t expected, totals_t *t, bool *save_checked)
{
    aow_dir_list_t list; size_t count=0; CHECK(aow_dir_list(dir,&list));
    for (size_t i=0;i<list.count;++i) {
        if (list.items[i].is_dir || !has_suffix(list.items[i].name,suffix)) continue;
        char *path=aow_path_join(dir,list.items[i].name); CHECK(path); context=path;
        aow_map_t m; CHECK(aow_map_load_hsm(path,&m)); ++count; ++t->maps;
        CHECK(m.map_width && m.map_height && m.level_count>=1 && m.level_count<=3 && m.canonical_hash);
        if (m.is_tactical) ++t->tactical; else { ++t->strategic; CHECK(m.player_count>=2); }
        t->layers+=m.level_count; t->structures+=m.structure_count; t->units+=m.unit_count;
        t->players+=m.player_count; t->events+=m.event_count;
        size_t terrain=0;
        for (size_t z=0;z<m.level_count;++z) { const aow_map_level_t *l=&m.levels[z];
            CHECK(l->hexes && l->width && l->height); size_t n=(size_t)l->width*l->height; t->hexes+=n;
            for (size_t j=0;j<n;++j) if (l->hexes[j].terrain_id) ++terrain; }
        CHECK(terrain);
        for (size_t j=0;j<m.structure_count;++j) { const aow_map_structure_t *s=&m.structures[j];
            CHECK(s->level<m.level_count && s->x<m.map_width && s->y<m.map_height);
            if (s->kind==AOW_STRUCTURE_CITY) ++t->cities; }
        for (size_t j=0;j<m.unit_count;++j) { const aow_map_unit_t *u=&m.units[j];
            CHECK(u->level<m.level_count && u->x<m.map_width && u->y<m.map_height);
            t->heroes+=u->is_hero; t->leaders+=u->is_leader; }
        if (!m.is_tactical && !*save_checked) { aow_save_t s; CHECK(aow_save_load_sav(path,&s));
            CHECK(s.format_version==1 && !s.is_cleanroom_ext); aow_save_free(&s); *save_checked=true; }
        aow_map_free(&m); context="corpus"; aow_free(path);
    }
    CHECK(count==expected); aow_dir_list_free(&list);
}

static void test_corpus(const char *data_dir)
{
    totals_t t={0}; bool save_checked=false; char *custom=aow_path_join(data_dir,"Scenario/Custom");
    char *tactical=aow_path_join(data_dir,"TCMaps"); char *campaign=aow_path_join(data_dir,"Scenario/Campaign");
    CHECK(custom && tactical && campaign); context="corpus";
    /* The two HSM directories together contain 82 maps. */
    aow_dir_list_t l; CHECK(aow_dir_list(custom,&l)); size_t custom_count=0;
    for (size_t i=0;i<l.count;++i) if (!l.items[i].is_dir && has_suffix(l.items[i].name,".hsm")) ++custom_count;
    aow_dir_list_free(&l); CHECK(custom_count<=82);
    corpus_maps(custom,".hsm",custom_count,&t,&save_checked);
    corpus_maps(tactical,".hsm",82-custom_count,&t,&save_checked);
    corpus_maps(campaign,".csm",41,&t,&save_checked);
    CHECK(t.maps==123 && t.strategic==64 && save_checked);
    CHECK(aow_dir_list(campaign,&l)); size_t cams=0;
    for (size_t i=0;i<l.count;++i) {
        if (l.items[i].is_dir || !has_suffix(l.items[i].name,".cam")) continue;
        char *path=aow_path_join(campaign,l.items[i].name); CHECK(path); context=path;
        aow_campaign_t c; CHECK(aow_campaign_load_cam(path,&c)); CHECK(c.node_count==42 && aow_campaign_validate_graph(&c));
        size_t victories=0, defeats=0;
        for (size_t j=0;j<c.node_count;++j) { const aow_campaign_node_t *n=&c.nodes[j];
            victories+=n->is_victory_ending; defeats+=n->is_defeat_ending;
            if (n->scenario_filename && *n->scenario_filename) { bool found=false;
                for (size_t k=0;k<l.count;++k) if (!l.items[k].is_dir && !strcasecmp(n->scenario_filename,l.items[k].name)) { found=true; break; }
                CHECK(found); }
        }
        CHECK(victories && defeats); ++cams; aow_campaign_free(&c); context="corpus"; aow_free(path);
    }
    CHECK(cams==2); aow_dir_list_free(&l);
    printf("Corpus: maps=%zu strategic=%zu tactical=%zu layers=%zu hexes=%zu structures=%zu cities=%zu units=%zu heroes=%zu leaders=%zu players=%zu events=%zu campaigns=%zu\n",
        t.maps,t.strategic,t.tactical,t.layers,t.hexes,t.structures,t.cities,t.units,t.heroes,t.leaders,t.players,t.events,cams);
    aow_free(custom); aow_free(tactical); aow_free(campaign); context="synthetic";
}

int main(void)
{
    CHECK(aow_mkdir_p(ROOT "/testrun")); test_maps(); test_saves(); test_campaigns();
    const char *data_dir=getenv("AOW_DATA_DIR"); if (data_dir && *data_dir) test_corpus(data_dir);
    CHECK(remove(ROOT "/testrun")==0); return 0;
}
