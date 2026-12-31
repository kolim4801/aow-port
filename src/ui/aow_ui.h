/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOW_UI_H
#define AOW_UI_H

#include "input/aow_input.h"
#include "render/aow_render.h"

#include "audio/aow_audio.h"
#include "editor/aow_editor.h"
#include "net/aow_net.h"
#include "rmg/aow_rmg.h"
#include "sim/aow_sim.h"

typedef enum {
    AOW_SCREEN_TITLE, AOW_SCREEN_CAMPAIGN, AOW_SCREEN_SCENARIO,
    AOW_SCREEN_RMG_SETUP, AOW_SCREEN_NGPLUS_SETUP, AOW_SCREEN_MP_LOBBY,
    AOW_SCREEN_MOD_MANAGER, AOW_SCREEN_SETTINGS, AOW_SCREEN_STRATEGIC,
    AOW_SCREEN_CITY, AOW_SCREEN_SPELLBOOK, AOW_SCREEN_DIPLOMACY,
    AOW_SCREEN_HERO, AOW_SCREEN_TACTICAL, AOW_SCREEN_HOTSEAT_HANDOVER,
    AOW_SCREEN_EDITOR, AOW_SCREEN_VICTORY, AOW_SCREEN_HALL_OF_FAME
} aow_ui_screen_t;

typedef struct {
    char winner[48];
    char map_name[64];
    int32_t score;
    uint32_t turns;
} aow_ui_hof_entry_t;

typedef struct {
    bool (*run_strategic_turn)(aow_sim_t *sim, int32_t player, bool smart_ai, void *user);
    bool (*run_tactical_turn)(aow_sim_t *sim, int32_t side, bool smart_ai, void *user);
    void *user;
} aow_ui_ai_hook_t;

typedef struct {
    bool headless, start_in_editor, vanilla_rules, smart_ai;
    const char *data_dir, *user_dir, *mods_dir, *screenshot_dir;
    const char *input_script_path, *replay_path, *pbem_passphrase;
    uint32_t width, height;
    bool capture_internal_enabled;
    uint64_t capture_internal_frame;
    const char *capture_internal_path;
    uint16_t host_port;
    const char *join_endpoint;
    aow_vfs_t *vfs;               /* Optional, borrowed. */
    const aow_options_t *options;  /* Optional initial settings. */
    aow_ui_ai_hook_t ai_hook;
} aow_ui_config_t;

typedef enum {
    AOW_UI_ASSET_WMBACKG, AOW_UI_ASSET_CITYWIN, AOW_UI_ASSET_FACTIONS,
    AOW_UI_ASSET_BOOKWIN, AOW_UI_ASSET_RELFR, AOW_UI_ASSET_VICTORY,
    AOW_UI_ASSET_AGE10TB,
    AOW_UI_ASSET_TITLE, AOW_UI_ASSET_TBWIN, AOW_UI_ASSET_TBTURNBT,
    AOW_UI_ASSET_SCANWIN, AOW_UI_ASSET_GENERICF, AOW_UI_ASSET_GENERICT, AOW_UI_ASSET_SHIELDSM,
    AOW_UI_ASSET_EVENTICN, AOW_UI_ASSET_DRAGMENU,
    AOW_UI_ASSET_FONT_SMALL, AOW_UI_ASSET_FONT_NORMAL, AOW_UI_ASSET_FONT_BOLD, AOW_UI_ASSET_FONT_GOLD,
    AOW_UI_ASSET_FONT_HEADER, AOW_UI_ASSET_CURSORS,
    AOW_UI_ASSET_GENERICB, AOW_UI_ASSET_PRODWIN, AOW_UI_ASSET_PRODICON, AOW_UI_ASSET_SPELLICN, AOW_UI_ASSET_GEMPILE,
    AOW_UI_ASSET_UNITWIN, AOW_UI_ASSET_UNITBGS, AOW_UI_ASSET_ICONS,
    AOW_UI_ASSET_FSMAP, AOW_UI_ASSET_UCMAP, AOW_UI_ASSET_LSETUP,
    AOW_UI_ASSET_ENDSCENE, AOW_UI_ASSET_COMBAT,
    AOW_UI_ASSET_ITEM_HEAD, AOW_UI_ASSET_ITEM_BODY, AOW_UI_ASSET_ITEM_ATTACK,
    AOW_UI_ASSET_ITEM_DEFEND, AOW_UI_ASSET_ITEM_RINGS, AOW_UI_ASSET_ITEM_SCROLL,
    AOW_UI_ASSET_ITEM_USE, AOW_UI_ASSET_MENUS, AOW_UI_ASSET_AUDIOIMG, AOW_UI_ASSET_UGPASSG, AOW_UI_ASSET_COUNT
} aow_ui_asset_id_t;

typedef enum {
    AOW_CURSOR_DEFAULT = 0, AOW_CURSOR_MOVE, AOW_CURSOR_ATTACK,
    AOW_CURSOR_INSPECT, AOW_CURSOR_BLOCKED, AOW_CURSOR_RANGED,
    AOW_CURSOR_SPELL, AOW_CURSOR_MOVE_WATER, AOW_CURSOR_MOVE_FLY,
    AOW_CURSOR_BLOCKED_WATER, AOW_CURSOR_BLOCKED_FLY
} aow_ui_cursor_t;

typedef struct {
    aow_ilb_t library;
    bool loaded;
    uint32_t slot;
    char sprite_key[48];
} aow_ui_asset_t;

typedef struct aow_ui_session aow_ui_session_t;
struct aow_ui_video;

typedef struct {
    aow_renderer_t *renderer;
    const aow_ilb_t *font;
    aow_ui_asset_t *genericb;
    int ui_scale;
    int32_t mouse_x, mouse_y, click_x, click_y;
    bool right_clicked;
    int32_t right_x, right_y;
    bool mouse_valid, clicked, down, touch_tap, confirm, cancel;
    int direction_x, direction_y, wheel;
    int focus, item_count, previous_items, drag_item;
    bool drawing, interactive, modal_open;
    bool backspace;
    char text_input[AOW_INPUT_TEXT_CAPACITY];
    char tooltip[192];
    aow_rect_t list_rect;
    int list_first, list_rows, list_base, list_count;
} aow_ui_ctx_t;

/* Feed resolved actions before begin. When forwarding SDL events, use
 * aow_ui_ctx_event for text, wheel and mouse hold state, and the input context
 * for semantic actions (including click/tap). Coordinates are window pixels. */
void aow_ui_ctx_action(aow_ui_ctx_t *ctx, const aow_input_action_t *action);
bool aow_ui_ctx_event(aow_ui_ctx_t *ctx, const union SDL_Event *event);
void aow_ui_ctx_begin(aow_ui_ctx_t *ctx, aow_renderer_t *renderer,
                      int ui_scale, const aow_ilb_t *font);
void aow_ui_ctx_end(aow_ui_ctx_t *ctx);
int32_t aow_ui_scaled(const aow_ui_ctx_t *ctx, int32_t pixels);
void aow_ui_draw_panel(aow_ui_ctx_t *ctx, aow_rect_t rect, aow_color_t color);
void aow_ui_draw_banner(aow_ui_ctx_t *ctx, aow_rect_t rect, const char *title);
void aow_ui_draw_backdrop(aow_ui_ctx_t *ctx, aow_ui_asset_t *asset, aow_rect_t rect);
bool aow_ui_draw_asset_slot(aow_ui_ctx_t *ctx, aow_ui_asset_t *asset, uint32_t slot, aow_rect_t dst);
bool aow_ui_draw_cursor(aow_ui_ctx_t *ctx, aow_ui_asset_t *cursors, aow_ui_cursor_t cursor);
bool aow_ui_draw_asset_slot_crop(aow_ui_ctx_t *ctx, aow_ui_asset_t *asset, uint32_t slot, aow_rect_t src_crop, aow_rect_t dst);
void aow_ui_draw_tiled_slot(aow_ui_ctx_t *ctx, aow_ui_asset_t *asset, uint32_t slot, aow_rect_t dst);
void aow_ui_draw_stone_frame(aow_ui_ctx_t *ctx, aow_ui_asset_t *genericf, aow_rect_t rect, bool greek_key);
void aow_ui_draw_text(aow_ui_ctx_t *ctx, int32_t x, int32_t y,
                      const char *text, aow_color_t color);
int32_t aow_ui_measure_text(const aow_ui_ctx_t *ctx, const aow_ilb_t *font, const char *text);
void aow_ui_draw_text_shadowed(aow_ui_ctx_t *ctx, const aow_ilb_t *font,
                               int32_t x, int32_t y, const char *text, aow_color_t color);
void aow_ui_draw_label(aow_ui_ctx_t *ctx, aow_rect_t rect, const char *text,
                       aow_color_t color);
bool aow_ui_button(aow_ui_ctx_t *ctx, aow_rect_t rect, const char *label);
bool aow_ui_slider(aow_ui_ctx_t *ctx, aow_rect_t rect, const char *label,
                   int *value, int min, int max);
bool aow_ui_checkbox(aow_ui_ctx_t *ctx, aow_rect_t rect, const char *label, bool *value);
bool aow_ui_cycle(aow_ui_ctx_t *ctx, aow_rect_t rect, const char *label,
                  int *index, const char *const *choices, int count);
bool aow_ui_text_field(aow_ui_ctx_t *ctx, aow_rect_t rect, const char *label,
                       char *text, size_t capacity, bool secret);
void aow_ui_list_begin(aow_ui_ctx_t *ctx, aow_rect_t rect, int count, int *scroll);
bool aow_ui_list_item(aow_ui_ctx_t *ctx, int index, const char *label, bool selected);
void aow_ui_progress_bar(aow_ui_ctx_t *ctx, aow_rect_t rect, double fraction);
bool aow_ui_modal(aow_ui_ctx_t *ctx, const char *message);
void aow_ui_tooltip(aow_ui_ctx_t *ctx, aow_rect_t rect, const char *text);
void aow_ui_draw_tooltip(aow_ui_ctx_t *ctx);
const char *aow_ui_tr(const aow_ui_session_t *session, const char *key);
void aow_ui_assets_load(aow_ui_session_t *session);
void aow_ui_assets_free(aow_ui_session_t *session);

typedef struct {
    const char *path;
    aow_campaign_t data;
    bool loaded;
} aow_ui_campaign_entry_t;

typedef struct {
    aow_ui_campaign_entry_t entries[2];
    int selected, node_scroll, briefing_scroll;
    bool scanned;
    aow_map_t briefing_map;
    int briefing_node_id, briefing_campaign;
    bool has_briefing_map;
} aow_ui_campaign_state_t;

typedef struct {
    aow_vfs_list_t files;
    int selected, scroll;
    aow_map_t preview;
    bool scanned, has_preview;
} aow_ui_scenario_state_t;

typedef struct {
    char seed[24];
    bool initialized;
    int tab;
    aow_rmg_stats_t stats;
} aow_ui_rmg_state_t;

typedef struct {
    int tier;
    uint32_t modifiers;
    bool initialized;
} aow_ui_ngplus_state_t;

typedef struct {
    int tab, seat, seat_scroll, host_scroll, recipient;
    bool initialized, net_initialized, allied_coop, launch_pending;
    char port[8], endpoint[64], pbem_path[512], passphrase[128];
    uint8_t session_id[AOW_MP_SESSION_ID_SIZE];
    bool has_session_id;
    uint64_t last_probe_ms;
} aow_ui_mp_state_t;

typedef struct {
    aow_dir_list_t entries;
    int selected, scroll;
    char name[96], version[48], description[256], save_path[64];
    bool scanned, dirty;
} aow_ui_mod_state_t;

typedef struct {
    int32_t col, row, level;
    uint16_t frame, max_frames;
    uint8_t effect_id; /* 0=Magic, 1=Enchant, 2=ExplBig, 3=Destr, 4=StormLgt, 5=SolarFl, 6=PoisnCld, 7=Swarm, 8=TwinkGr, 9=Smoke */
    bool active;
} aow_ui_strat_fx_t;

typedef struct {
    aow_hex_render_map_t map;
    aow_sim_path_t path;
    aow_hex_render_unit_t *render_units;
    size_t render_unit_cap;
    aow_hex_path_step_t *render_path;
    size_t render_path_cap;
    size_t cell_cap;
    aow_hex_feature_t *static_features[AOW_LAYER_COUNT];
    uint32_t *static_flags[AOW_LAYER_COUNT];
    uint32_t *stamped_cells;
    uint8_t *stamped_layers;
    size_t stamped_count, stamped_cap;
    uint64_t baked_map_hash;
    uint64_t baked_city_hash;
    uint64_t stamp_hash;
    bool stamp_cache_valid;
    uint32_t baked_w, baked_h, baked_layers;
    const aow_ruleset_t *baked_rules;
    bool terrain_baked;
    uint32_t stack_id;
    uint8_t split_mask;
    uint32_t split_stack_id;
    uint32_t move_anim_stack_id;
    double move_anim_from_x, move_anim_from_y, move_anim_to_x, move_anim_to_y;
    float move_anim_t;
    bool move_anim_active;
    aow_sim_pos_t move_path[32];
    uint8_t move_path_len, move_path_step;
    int32_t move_facing;
    aow_ui_strat_fx_t strat_fx[8];
    aow_sim_pos_t hover, selection;
    aow_sim_pos_t hover_path_goal;
    uint32_t hover_path_stack_id;
    uint64_t hover_path_tick;
    bool hover_path_valid;
    int32_t cached_portrait_race;
    const char *cached_portrait_key;
    aow_rect_t minimap_rect;
    bool show_minimap, show_grid, pause_menu_open;
    bool inspect_open;
    bool story_modal_open;
    aow_sim_story_popup_t story_modal;
    bool save_modal_open;
    bool objectives_open;
    aow_dir_list_t save_files;
    bool save_files_scanned;
    int save_selected, save_scroll;
    char save_name[48];
    bool tome_open;
    int tome_tab;       /* 0=Units, 1=Spells, 2=Abilities, 3=Terrain, 4=Structures */
    int tome_scroll;
    int tome_selected;
    uint8_t req_queue[16]; uint8_t req_count;
    float modal_fade;
    aow_sim_pos_t inspect_pos;
    int32_t inspect_x, inspect_y;
} aow_ui_strategic_state_t;

typedef struct { size_t index; int scroll, tab, mode; } aow_ui_detail_state_t;

typedef enum {
    AOW_TC_FX_MELEE=0, AOW_TC_FX_RANGED, AOW_TC_FX_FIRE, AOW_TC_FX_ICE,
    AOW_TC_FX_LIGHTNING, AOW_TC_FX_DEATH, AOW_TC_FX_HEAL, AOW_TC_FX_DAMAGE_TEXT
} aow_ui_tc_fx_kind_t;

typedef struct {
    int32_t col, row, from_col, from_row, value;
    uint16_t frame, max_frames;
    aow_ui_tc_fx_kind_t kind;
    bool active;
} aow_ui_tactical_fx_t;

typedef struct {
    aow_hex_render_map_t map;
    aow_hex_render_unit_t *render_units;
    size_t render_unit_cap;
    aow_hex_path_step_t *render_path;
    size_t render_path_cap;
    size_t cell_cap;
    uint32_t unit_id, target_id;
    uint32_t move_unit_id;
    double move_from_x, move_from_y, move_to_x, move_to_y;
    float move_t;
    bool move_active;
    uint32_t flash_unit_id;
    uint8_t flash_frames;
    aow_sim_pos_t hover;
    aow_sim_bitset_t highlights;
    int log_scroll;
    aow_ui_tactical_fx_t fx[16];
    size_t last_log_count;
    bool spell_picker_open;
    int spell_picker_scroll;
    int32_t selected_spell_id;
    bool pending_cast_valid;
    uint32_t pending_cast_actor_id;
    uint32_t pending_cast_target_id;
    int32_t pending_cast_spell_id;
    aow_sim_pos_t pending_cast_pos;
    bool inspect_open;
    uint32_t inspect_unit_id;
    int32_t inspect_x, inspect_y;
    aow_sim_pos_t *hover_path;
    size_t hover_path_len;
    int *hover_path_cost;
    size_t hover_path_cap;
    aow_sim_pos_t hover_path_goal;
    uint32_t hover_path_unit_id;
    uint64_t hover_path_tick;
    aow_sim_pos_t hover_path_origin;
    bool hover_path_valid;
    bool hover_path_cached;
    uint32_t lunge_unit_id;
    float lunge_dx, lunge_dy;
    uint8_t lunge_frames;
    uint32_t attack_anim_unit_id;
    uint8_t attack_anim_kind;
    uint8_t attack_anim_frames;
    uint8_t active_ability; /* 0 = none, 1..9 = AOW_CMD_TACTICAL_ABILITY value+1 */
    struct { uint32_t unit_id; uint8_t frames; } dying[4];
    aow_sim_pos_t move_path[32];
    uint8_t move_path_len, move_path_step;
    int32_t move_facing;
    uint32_t hurt_unit_id;
    uint8_t hurt_frames;
} aow_ui_tactical_state_t;

typedef struct {
    int palette_scroll, rules_scroll, rules_tab;
    aow_editor_tool_t tool;
    int32_t palette_id;
    unsigned brush_radius;
    int owner_player;
    int event_type;
    char event_title[64];
    char event_payload[160];
} aow_ui_editor_state_t;

typedef struct {
    bool enabled;
    char name[48];
    int race_index, alignment, portrait_index;
    uint8_t spheres[3];
} aow_ui_leader_custom_t;

struct aow_ui_session {
    aow_ui_config_t config;
    aow_renderer_t renderer;
    aow_hex_renderer_t hex_renderer;
    aow_audio_t *audio;
    aow_input_ctx_t input;
    aow_ui_ctx_t ui;
    aow_vfs_t *vfs;
    bool owns_vfs;
    aow_ruleset_t rules;
    bool has_rules;
    aow_sim_t sim;
    bool has_sim;
    aow_campaign_session_t campaign;
    aow_editor_t editor;
    bool editor_initialized;
    aow_mp_session_config_t mp_config;
    aow_hotseat_handover_t handover;
    aow_turn_coordinator_t turn_coord;
    aow_lan_host_t *lan_host;
    aow_lan_client_t *lan_client;
    aow_lan_discovery_host_t *lan_disc_host;
    aow_lan_discovery_client_t *lan_disc_client;
    aow_sync_tracker_t sync_tracker;
    aow_rmg_config_t rmg_config;
    aow_options_t options;
    aow_mld_t *dict_aow, *dict_resstr;
    aow_ui_asset_t assets[AOW_UI_ASSET_COUNT];
    aow_ui_ai_hook_t ai_hook;
    aow_ui_screen_t screen, prev_screen, settings_return_screen;
    bool running, quit_requested;
    bool intro_active, intro_played;
    bool intro_music_pending;
    struct aow_ui_video *intro_video;
    uint8_t *intro_data;
    aow_tick_clock_t clock;
    uint64_t frame_count, sim_ticks;
    float screen_fade;
    aow_input_script_t input_script;
    aow_replay_t replay;
    bool has_input_script, has_replay, capture_requested, capture_internal_done;
    char screenshot_path[512];
    aow_music_cue_t music_cue;
    bool has_music_cue;
    const char *music_stem;
    char status[256], modal_message[256];
    uint64_t status_until_ms;
    struct { bool confirm_quit; } title;
    aow_ui_campaign_state_t campaign_ui;
    aow_ui_scenario_state_t scenario;
    aow_ui_rmg_state_t rmg;
    aow_ui_ngplus_state_t ngplus;
    aow_ui_mp_state_t mp;
    aow_ui_mod_state_t mods;
    struct { int tab; bool dirty; } settings;
    aow_ui_strategic_state_t strategic;
    aow_ui_detail_state_t city, spellbook, diplomacy, hero;
    aow_ui_tactical_state_t tactical;
    aow_ui_editor_state_t editor_ui;
    aow_ui_leader_custom_t leader_custom;
    struct { int32_t winner; uint32_t turns; int scroll; bool finalized; } victory;
    bool hof_recorded;
};

void aow_ui_config_defaults(aow_ui_config_t *config);
bool aow_ui_session_init(aow_ui_session_t *session, const aow_ui_config_t *config);
void aow_ui_session_set_screen(aow_ui_session_t *session, aow_ui_screen_t screen);
void aow_ui_session_sync_music_cue(aow_ui_session_t *session);
bool aow_ui_session_step_frame(aow_ui_session_t *session, uint64_t now_ns);
bool aow_ui_session_render(aow_ui_session_t *session);
int aow_ui_session_run_loop(aow_ui_session_t *session);
void aow_ui_session_destroy(aow_ui_session_t *session);
bool aow_ui_session_start_rmg(aow_ui_session_t *session);
bool aow_ui_session_start_scenario_vfs(aow_ui_session_t *session, const char *path);
bool aow_ui_session_start_scenario_file(aow_ui_session_t *session, const char *path);
bool aow_ui_session_start_campaign(aow_ui_session_t *session, const char *path);
bool aow_ui_session_sync_campaign_to_sim(aow_ui_session_t *session);
bool aow_ui_session_sync_campaign_from_sim(aow_ui_session_t *session);
bool aow_ui_session_start_lan(aow_ui_session_t *session, uint16_t port, const char *endpoint);
bool aow_ui_session_quicksave(aow_ui_session_t *session);
bool aow_ui_session_quickload(aow_ui_session_t *session);
bool aow_ui_session_save_slot(aow_ui_session_t *session, const char *name);
bool aow_ui_session_load_file(aow_ui_session_t *session, const char *filename);
bool aow_ui_session_delete_save(aow_ui_session_t *session, const char *filename);
size_t aow_ui_hof_load(const char *user_dir, aow_ui_hof_entry_t *out, size_t max_entries);
bool aow_ui_hof_record(const char *user_dir, const char *winner, const char *map_name,
                       int32_t score, uint32_t turns);
void aow_ui_hall_of_fame_update(aow_ui_session_t *session);
void aow_ui_hall_of_fame_render(aow_ui_session_t *session);
bool aow_ui_session_autosave(aow_ui_session_t *session);
bool aow_ui_session_capture_f12(aow_ui_session_t *session);
void aow_ui_session_play_ui_sfx(aow_ui_session_t *session, const char *path);

/* Frontend update consumes the widget input. Render only draws. Release the
 * browser allocations before destroying the session VFS. */
void aow_ui_screens_free(aow_ui_session_t *session);
void aow_ui_title_update(aow_ui_session_t *session);
void aow_ui_title_render(aow_ui_session_t *session);
void aow_ui_campaign_update(aow_ui_session_t *session);
void aow_ui_campaign_render(aow_ui_session_t *session);
void aow_ui_scenario_update(aow_ui_session_t *session);
void aow_ui_scenario_render(aow_ui_session_t *session);
void aow_ui_rmg_setup_update(aow_ui_session_t *session);
void aow_ui_rmg_setup_render(aow_ui_session_t *session);
void aow_ui_ngplus_setup_update(aow_ui_session_t *session);
void aow_ui_ngplus_setup_render(aow_ui_session_t *session);
void aow_ui_mp_lobby_update(aow_ui_session_t *session);
void aow_ui_mp_lobby_render(aow_ui_session_t *session);
void aow_ui_mod_manager_update(aow_ui_session_t *session);
void aow_ui_mod_manager_render(aow_ui_session_t *session);
void aow_ui_settings_update(aow_ui_session_t *session);
void aow_ui_settings_render(aow_ui_session_t *session);
void aow_ui_strategic_update(aow_ui_session_t *session);
void aow_ui_strategic_render(aow_ui_session_t *session);
bool aow_ui_strategic_sync_map(aow_ui_session_t *session);
void aow_ui_strategic_free(aow_ui_session_t *session);
void aow_ui_tactical_free(aow_ui_session_t *session);
void aow_ui_city_update(aow_ui_session_t *session);
void aow_ui_city_render(aow_ui_session_t *session);
void aow_ui_spellbook_update(aow_ui_session_t *session);
void aow_ui_spellbook_render(aow_ui_session_t *session);
void aow_ui_diplomacy_update(aow_ui_session_t *session);
void aow_ui_diplomacy_render(aow_ui_session_t *session);
void aow_ui_hero_update(aow_ui_session_t *session);
void aow_ui_hero_render(aow_ui_session_t *session);
void aow_ui_hotseat_handover_update(aow_ui_session_t *session);
void aow_ui_hotseat_handover_render(aow_ui_session_t *session);
void aow_ui_tactical_update(aow_ui_session_t *session);
void aow_ui_tactical_render(aow_ui_session_t *session);
void aow_ui_victory_update(aow_ui_session_t *session);
void aow_ui_victory_render(aow_ui_session_t *session);
void aow_ui_editor_update(aow_ui_session_t *session);
void aow_ui_editor_render(aow_ui_session_t *session);

#endif
