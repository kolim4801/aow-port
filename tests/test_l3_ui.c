// SPDX-License-Identifier: GPL-3.0-or-later
#define _POSIX_C_SOURCE 200809L
#include "ui/aow_ui.h"
#include "ui/ui_video.h"
#include "platform/aow_platform.h"
#include <SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define UI_TEST_ASAN 1
#endif
#endif

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s:%d: %s failed\n", __func__, __LINE__, #expr); \
    return false; \
} } while (0)

typedef aow_ui_session_t Session;
typedef struct { uint64_t title, strategic; } Hashes;

static bool count_turn(aow_sim_t *sim, int32_t player, bool smart, void *user)
{
    (void)sim;
    (void)player;
    (void)smart;
    ++*(unsigned *)user;
    return true;
}

static bool frame(Session *s)
{
    CHECK(aow_ui_session_step_frame(s, aow_time_ns()));
    CHECK(aow_ui_session_render(s));
    CHECK(aow_renderer_framebuffer_hash(&s->renderer) != 0);
    return true;
}

static bool screen(Session *s, aow_ui_screen_t target)
{
    aow_ui_session_set_screen(s, target);
    CHECK(frame(s));
    CHECK(s->screen == target);
    return true;
}

static bool game(Session *s)
{
    s->rmg_config.width = s->rmg_config.height = 40;
    s->rmg_config.num_layers = 3;
    s->rmg_config.num_players = 2;
    s->rmg_config.seed = 4242;
    CHECK(aow_ui_session_start_rmg(s));
    CHECK(s->sim.map.level_count == 3 && s->sim.map.map_width == 40 &&
          s->sim.map.map_height == 40);
    return true;
}

static bool starting_zoom(Session *s)
{
    CHECK(game(s));
    aow_camera_t *cam = &s->renderer.camera;
    double expected = fmin(2.0, fmax(1.0, fmin(cam->viewport_w / 426.0,
                                               cam->viewport_h / 432.0)));
    CHECK(fabs(cam->zoom - expected) < 1e-9 && cam->prev_zoom == cam->zoom &&
          cam->target_zoom == cam->zoom);
    CHECK(cam->zoom >= cam->min_zoom && cam->zoom <= cam->max_zoom);
    int32_t col, row;
    aow_camera_screen_to_hex(cam, cam->viewport_x + cam->viewport_w / 2.0,
                             cam->viewport_y + cam->viewport_h / 2.0, &col, &row);
    bool found = false;
    for (size_t i = 0; i < s->sim.stack_count; ++i) {
        const aow_sim_stack_t *stack = &s->sim.stacks[i];
        if (stack->owner != s->sim.active_player || stack->x != col || stack->y != row ||
            stack->level != s->sim.map.viewed_layer) continue;
        for (size_t j = 0; j < stack->unit_count; ++j)
            if (s->sim.units[stack->unit_indices[j]].is_leader) found = true;
    }
    CHECK(found);
    aow_camera_zoom_at(cam, 1.25, 6, 6, true);
    aow_ui_strategic_update(s);
    CHECK(cam->zoom == 1.25 && cam->target_zoom == 1.25);
    return true;
}

static bool layer_switcher(Session *s)
{
    CHECK(game(s));
    CHECK(screen(s, AOW_SCREEN_STRATEGIC));
    for (uint8_t layers = 1; layers <= 3; ++layers) {
        s->sim.map.level_count = layers;
        s->sim.map.viewed_layer = 2;
        aow_ui_strategic_update(s);
        CHECK(s->sim.map.viewed_layer < layers);
        CHECK(aow_ui_session_render(s));
        CHECK(s->sim.map.viewed_layer < layers);
    }
    s->sim.map.level_count = 3;
    return true;
}

static bool minimap_right_pan(Session *s)
{
    CHECK(game(s) && screen(s, AOW_SCREEN_STRATEGIC));
    aow_ui_ctx_end(&s->ui);
    s->strategic.show_minimap = true;
    aow_camera_pan_to(&s->renderer.camera, 0, 0, true);
    s->ui.right_clicked = true;
    s->ui.right_x = s->strategic.minimap_rect.x + s->strategic.minimap_rect.w - 1;
    s->ui.right_y = s->strategic.minimap_rect.y + s->strategic.minimap_rect.h - 1;
    double old_x = s->renderer.camera.x, old_y = s->renderer.camera.y;
    aow_ui_strategic_update(s);
    CHECK(!s->strategic.inspect_open && !s->ui.right_clicked);
    CHECK(s->renderer.camera.target_x != old_x || s->renderer.camera.target_y != old_y);
    CHECK(s->renderer.camera.x == old_x && s->renderer.camera.y == old_y);
    return true;
}

static bool wheel_zoom(Session *s)
{
    CHECK(game(s) && screen(s, AOW_SCREEN_STRATEGIC));
    aow_ui_ctx_end(&s->ui);
    aow_camera_t *cam = &s->renderer.camera;
    cam->zoom = cam->target_zoom = 1.0;
    s->ui.mouse_valid = true;
    s->ui.mouse_x = cam->viewport_x + cam->viewport_w / 2;
    s->ui.mouse_y = cam->viewport_y + cam->viewport_h / 2;
    s->ui.wheel = 2;
    aow_ui_strategic_update(s);
    CHECK(fabs(cam->target_zoom - 1.15 * 1.15) < 1e-9 && cam->zoom == 1.0);
    s->ui.wheel = 100;
    aow_ui_strategic_update(s);
    CHECK(cam->target_zoom == 4.0 && cam->zoom == 1.0);
    s->ui.wheel = -100;
    aow_ui_strategic_update(s);
    CHECK(cam->target_zoom == 0.5 && cam->zoom == 1.0);
    s->ui.mouse_x = 0;
    s->ui.wheel = 1;
    aow_ui_strategic_update(s);
    CHECK(cam->target_zoom == 0.5);
    return true;
}

static bool queued_actions(Session *s)
{
    CHECK(game(s) && screen(s, AOW_SCREEN_STRATEGIC));
    aow_camera_t *cam = &s->renderer.camera;
    cam->smooth_speed = 0;
    for (int positioned = 0; positioned < 2; ++positioned) {
        aow_camera_t expected = *cam;
        double x = positioned ? 0 : cam->viewport_x + cam->viewport_w * 0.5;
        double y = positioned ? 0 : cam->viewport_y + cam->viewport_h * 0.5;
        aow_camera_zoom_at(&expected, cam->target_zoom * 1.2, x, y, false);
        aow_input_action_t a = {.type = AOW_INPUT_ACTION_ZOOM_IN,
            .mode = s->input.mode, .source = AOW_INPUT_SOURCE_KBM, .has_pos = positioned != 0};
        CHECK(aow_input_push_action(&s->input, &a) && frame(s));
        CHECK(fabs(cam->target_x - expected.target_x) < 1e-9 &&
              fabs(cam->target_y - expected.target_y) < 1e-9);
    }
    for (size_t i = 0; i < s->sim.player_count; ++i)
        s->sim.players[i].is_ai = false;
    s->mp_config.hotseat_handover = false;
    int32_t old = s->sim.active_player;
    s->strategic.req_queue[0] = s->strategic.req_queue[1] = 4;
    s->strategic.req_count = 2;
    aow_ui_strategic_update(s);
    CHECK(s->screen == AOW_SCREEN_STRATEGIC && s->sim.active_player != old &&
          s->strategic.req_count == 0);
    CHECK(strncmp(s->status, "Day ", 4) == 0 && s->status_until_ms > aow_time_ms());
    return true;
}

static bool toast_pixels(Session *s)
{
    CHECK(game(s) && screen(s, AOW_SCREEN_STRATEGIC));
    s->status[0] = '\0';
    CHECK(aow_ui_session_render(s));
    uint64_t cleared = aow_renderer_framebuffer_hash(&s->renderer);
    snprintf(s->status, sizeof s->status, "Toast test");
    s->status_until_ms = aow_time_ms() + 10000;
    CHECK(aow_ui_session_render(s));
    CHECK(aow_renderer_framebuffer_hash(&s->renderer) != cleared);
    s->status_until_ms = 0;
    CHECK(aow_ui_session_render(s));
    CHECK(aow_renderer_framebuffer_hash(&s->renderer) == cleared);
    return true;
}

static bool move_glide(Session *s)
{
    CHECK(game(s) && screen(s, AOW_SCREEN_STRATEGIC));
    aow_sim_stack_t *stack = NULL;
    for (size_t i = 0; i < s->sim.stack_count; ++i)
        if (s->sim.stacks[i].owner == s->sim.active_player &&
            s->sim.stacks[i].level >= 0 && s->sim.stacks[i].level < AOW_LAYER_COUNT) {
            stack = &s->sim.stacks[i];
            break;
        }
    CHECK(stack);
    aow_ui_strategic_state_t *ui = &s->strategic;
    ui->stack_id = ui->move_anim_stack_id = stack->id;
    ui->move_anim_from_x = 10.0; ui->move_anim_from_y = 20.0;
    ui->move_anim_to_x = 0.0; ui->move_anim_to_y = 0.0;
    ui->move_anim_t = 0.0f;
    ui->move_anim_active = true;
    double previous_x = 11.0, previous_y = 21.0;
    for (int frame_index = 0; frame_index < 12; ++frame_index) {
        aow_ui_strategic_update(s);
        CHECK(aow_ui_strategic_sync_map(s));
        const aow_hex_render_unit_t *unit = NULL;
        for (size_t i = 0; i < ui->map.unit_count; ++i)
            if (ui->render_units[i].selected) { unit = &ui->render_units[i]; break; }
        CHECK(unit && unit->offset_x >= 0.0 && unit->offset_y >= 0.0);
        if (frame_index == 0) CHECK(unit->offset_x > 0.0 && unit->offset_y > 0.0);
        CHECK(unit->offset_x <= previous_x && unit->offset_y <= previous_y);
        previous_x = unit->offset_x; previous_y = unit->offset_y;
    }
    CHECK(!ui->move_anim_active && ui->move_anim_t == 1.0f);
    CHECK(previous_x == 0.0 && previous_y == 0.0);
    return true;
}

static bool action(Session *s, aow_input_action_type_t type, aow_input_source_t source)
{
    aow_input_action_t a = {.type = type, .mode = s->input.mode, .source = source,
                            .seat_id = 0, .x = 2, .y = 2};
    CHECK(aow_input_push_action(&s->input, &a));
    return frame(s);
}

static bool battle(Session *s)
{
    for (size_t i = 0; i < s->sim.stack_count; ++i) {
        const aow_sim_stack_t *a = &s->sim.stacks[i];
        for (size_t j = i + 1; j < s->sim.stack_count; ++j) {
            const aow_sim_stack_t *b = &s->sim.stacks[j];
            if (a->owner != b->owner && aow_sim_combat_begin(&s->sim, a->id, b->id, NULL))
                return true;
        }
    }
    return false;
}

static bool music_cues(Session *s)
{
    CHECK(s->audio && s->has_music_cue && s->music_cue == AOW_MUSIC_CUE_TITLE);
    aow_ui_session_play_ui_sfx(NULL, "Sfx/Int/Btn1.WAV");
    aow_ui_session_play_ui_sfx(s, NULL);
    aow_ui_session_play_ui_sfx(s, "Sfx/Int/Btn1.WAV");
    if (s->config.data_dir) {
        aow_ui_session_play_ui_sfx(s, "Sfx/Events/NEWTURN.WAV");
        aow_ui_session_play_ui_sfx(s, "Sfx/Moves/FStep1.wav");
        aow_ui_session_play_ui_sfx(s, "Sfx/Attack/Magic01.WAV");
    }
    CHECK(game(s));
    CHECK(s->music_cue == AOW_MUSIC_CUE_STRATEGIC_PEACE);
    s->sim.map.viewed_layer = 1;
    aow_ui_session_sync_music_cue(s);
    CHECK(s->music_cue == AOW_MUSIC_CUE_STRATEGIC_TENSION);
    aow_ui_session_set_screen(s, AOW_SCREEN_TACTICAL);
    CHECK(s->music_cue == AOW_MUSIC_CUE_COMBAT_DEFEND);
    s->sim.battle.active = true;
    s->sim.battle.attacker.unit_count = 2;
    s->sim.battle.defender.unit_count = 1;
    aow_ui_session_sync_music_cue(s);
    CHECK(s->music_cue == AOW_MUSIC_CUE_COMBAT_OUTNUM);
    aow_ui_session_set_screen(s, AOW_SCREEN_VICTORY);
    CHECK(s->music_cue == AOW_MUSIC_CUE_VICTORY_SUNSET);
    s->sim.battle.active = false;
    return true;
}

static bool edit(Session *s)
{
    aow_editor_t *ed = &s->editor;
    uint8_t *data = NULL;
    size_t size = 0;
    CHECK(screen(s, AOW_SCREEN_EDITOR));
    CHECK(s->editor_initialized && ed->has_map);
    CHECK(aow_map_save_hsm_memory(&ed->map, &data, &size));
    bool loaded = aow_editor_load_map_memory(ed, data, size);
    aow_free(data);
    CHECK(loaded && !ed->map_dirty);
    uint64_t before = ed->map.canonical_hash;
    CHECK(aow_editor_paint_terrain(ed, 2, 3, 0, 0, 9, 47));
    uint64_t after = ed->map.canonical_hash;
    CHECK(ed->map_dirty && before != after && frame(s));
    CHECK(aow_editor_undo(ed) && !ed->map_dirty && ed->map.canonical_hash == before);
    CHECK(aow_editor_redo(ed) && ed->map_dirty && ed->map.canonical_hash == after);
    return frame(s);
}

static bool flow(Session *s)
{
    CHECK(game(s));
    for (int i = AOW_SCREEN_TITLE; i <= AOW_SCREEN_STRATEGIC; ++i)
        CHECK(screen(s, (aow_ui_screen_t)i));
    s->strategic.tome_open = true;
    for (int tab = 0; tab < 5; ++tab) {
        s->strategic.tome_tab = tab;
        aow_ui_strategic_update(s);
        aow_ui_strategic_render(s);
    }
    s->ui.cancel = true;
    aow_ui_strategic_update(s);
    CHECK(!s->strategic.tome_open);
    s->ui.cancel = false;
    if (s->sim.hex_overlays && s->sim.hex_count > 0) {
        s->sim.hex_overlays[0] = AOW_HEX_OV_ICE;
        aow_ui_strategic_render(s);
        s->sim.hex_overlays[0] = AOW_HEX_OV_NONE;
    }
    CHECK(s->sim.map.viewed_layer == 0);
    for (unsigned layer = 1; layer <= 2; ++layer) {
        CHECK(action(s, AOW_INPUT_ACTION_TOGGLE_LAYER, AOW_INPUT_SOURCE_KBM));
        CHECK(s->sim.map.viewed_layer == layer);
    }
    bool minimap = s->strategic.show_minimap;
    CHECK(action(s, AOW_INPUT_ACTION_TOGGLE_MINIMAP, AOW_INPUT_SOURCE_KBM));
    CHECK(s->strategic.show_minimap != minimap);
    double zoom = s->renderer.camera.target_zoom;
    aow_input_action_t zoom_action = {.type = AOW_INPUT_ACTION_ZOOM_IN,
        .mode = s->input.mode, .source = AOW_INPUT_SOURCE_KBM, .x = 0, .y = 0};
    CHECK(aow_input_push_action(&s->input, &zoom_action) && frame(s));
    CHECK(s->renderer.camera.target_zoom > zoom);
    for (int i = AOW_SCREEN_CITY; i <= AOW_SCREEN_HERO; ++i)
        CHECK(screen(s, (aow_ui_screen_t)i));
    CHECK(battle(s));
    CHECK(screen(s, AOW_SCREEN_TACTICAL) && frame(s) && s->sim.battle.active);
    aow_tactical_battle_t *b = &s->sim.battle;
    CHECK(b->attacker.unit_count && b->defender.unit_count && b->log_count < AOW_SIM_COMBAT_LOG_MAX);
    b->wall_max_hp_grid[0][0]=10;
    b->wall_hp_grid[0][0]=0;
    CHECK(aow_ui_session_render(s));
    aow_sim_pos_t origin=b->active_side?b->defender.positions[b->active_unit_index]:b->attacker.positions[b->active_unit_index];
    aow_hex_t neighbor=aow_hex_neighbor((aow_hex_t){origin.x,origin.y},0);
    double hx,hy;
    aow_camera_hex_to_screen(&s->renderer.camera,neighbor.x,neighbor.y,&hx,&hy);
    s->ui.mouse_valid=true; s->ui.mouse_x=(int32_t)hx; s->ui.mouse_y=(int32_t)hy;
    aow_ui_tactical_update(s);
    if (neighbor.x>=0 && neighbor.x<AOW_SIM_TACTICAL_WIDTH && neighbor.y>=0 && neighbor.y<AOW_SIM_TACTICAL_HEIGHT && hy>=66 && hy<(double)s->renderer.framebuffer.height-116) {
        aow_sim_path_t p={0};
        if (aow_sim_combat_find_path(&s->sim,s->tactical.unit_id,(aow_sim_pos_t){neighbor.x,neighbor.y,0},&p) && p.count)
            CHECK(s->tactical.hover_path_valid);
        aow_free(p.steps);
    }
    s->ui.clicked=true; s->ui.click_x=(int32_t)s->renderer.framebuffer.width/3+5;
    s->ui.click_y=(int32_t)s->renderer.framebuffer.height-20;
    aow_ui_tactical_update(s);
    CHECK(s->tactical.spell_picker_open);
    s->ui.clicked=false; s->ui.cancel=true; aow_ui_tactical_update(s);
    CHECK(!s->tactical.spell_picker_open);
    s->ui.cancel=false;
    aow_camera_hex_to_screen(&s->renderer.camera,origin.x,origin.y,&hx,&hy);
    if (hy>=66 && hy<(double)s->renderer.framebuffer.height-116) {
        s->ui.right_clicked=true; s->ui.right_x=(int32_t)hx; s->ui.right_y=(int32_t)hy;
        aow_ui_tactical_update(s); CHECK(s->tactical.inspect_open);
        s->ui.right_clicked=false; s->ui.cancel=true; aow_ui_tactical_update(s);
        CHECK(!s->tactical.inspect_open); s->ui.cancel=false;
    }
    b->log[b->log_count++] = (aow_combat_log_entry_t){.round=b->round,
        .actor_id=b->attacker.unit_ids[0], .target_id=b->defender.unit_ids[0],
        .value=5, .event=AOW_CMD_TACTICAL_ATTACK};
    aow_ui_tactical_update(s);
    unsigned active=0;
    for (size_t i=0;i<16;i++) if (s->tactical.fx[i].active) active++;
    CHECK(active>=2 && active<=6 && s->tactical.last_log_count==b->log_count);
    CHECK(aow_ui_session_render(s));
    aow_ui_tactical_update(s);
    CHECK(s->tactical.fx[0].active && s->tactical.fx[0].frame==1);
    for (int i=0;i<30;i++) aow_ui_tactical_update(s);
    for (size_t i=0;i<16;i++) CHECK(!s->tactical.fx[i].active);
    CHECK(aow_sim_combat_auto_resolve(&s->sim) && !s->sim.battle.active);
    s->handover.pending = true;
    s->handover.incoming_player = (uint8_t)s->sim.active_player;
    CHECK(screen(s, AOW_SCREEN_HOTSEAT_HANDOVER));
    const aow_surface_t *fb = &s->renderer.framebuffer;
    for (uint32_t y = 0; y < fb->height; ++y)
        for (uint32_t x = 0; x < fb->width; ++x)
            CHECK(fb->rgba[y * fb->stride + 4u * x + 3u] == 255);
    CHECK(aow_input_press_key(&s->input, "enter", AOW_INPUT_SOURCE_KBM, 0, s->sim_ticks));
    CHECK(frame(s) && !s->handover.pending && s->screen == AOW_SCREEN_STRATEGIC);
    CHECK(edit(s));
    return screen(s, AOW_SCREEN_VICTORY);
}

static bool navigation(Session *s)
{
    const aow_controller_button_t buttons[] = {AOW_CONTROLLER_BUTTON_DPAD_DOWN,
        AOW_CONTROLLER_BUTTON_DPAD_UP, AOW_CONTROLLER_BUTTON_A};
    CHECK(screen(s, AOW_SCREEN_TITLE));
    CHECK(aow_input_controller_connect(&s->input, 42));
    CHECK(aow_input_adopt_controller(&s->input, 0, 42));
    for (unsigned i = 0; i < 3; ++i) {
        CHECK(aow_input_controller_button(&s->input, 42, buttons[i], true, 10 * i));
        CHECK(aow_input_controller_button(&s->input, 42, buttons[i], false, 10 * i + 1));
        CHECK(frame(s));
        if (i < 2) CHECK(s->ui.focus == (i == 0 ? 1 : 0));
    }
    CHECK(s->screen == AOW_SCREEN_CAMPAIGN);
    CHECK(screen(s, AOW_SCREEN_TITLE));
    CHECK(aow_input_press_key(&s->input, "down", AOW_INPUT_SOURCE_KBM, 0, s->sim_ticks));
    CHECK(frame(s) && s->ui.focus == 1);
    CHECK(action(s, AOW_INPUT_ACTION_SELECT_OR_MOVE, AOW_INPUT_SOURCE_TOUCH));
    CHECK(game(s) && frame(s));
    for (int i = 0; i < 2; ++i) {
        CHECK(action(s, AOW_INPUT_ACTION_TOGGLE_RADIAL, AOW_INPUT_SOURCE_CONTROLLER));
        CHECK(s->input.radial.open == (i == 0));
    }
    for (int i = 0; i < 2; ++i) {
        CHECK(action(s, AOW_INPUT_ACTION_TOGGLE_CHEAT_SHEET, AOW_INPUT_SOURCE_CONTROLLER));
        CHECK(s->input.cheat_sheet_visible == (i == 0));
    }
    return true;
}

static bool png(const char *path)
{
    static const unsigned char signature[] = {137,80,78,71,13,10,26,10};
    unsigned char bytes[101];
    FILE *file = fopen(path, "rb");
    CHECK(file);
    size_t n = fread(bytes, 1, sizeof bytes, file);
    CHECK(fclose(file) == 0);
    CHECK(n == sizeof bytes && !memcmp(bytes, signature, sizeof signature));
    return true;
}

static bool exports(Session *s)
{
    CHECK(game(s) && frame(s) && frame(s));
    CHECK(s->capture_internal_done && png(s->config.capture_internal_path));
    CHECK(aow_ui_session_autosave(s));
    uint32_t turn = s->sim.turn;
    CHECK(aow_ui_session_quicksave(s));
    ++s->sim.turn;
    CHECK(screen(s, AOW_SCREEN_TITLE));
    CHECK(aow_ui_session_quickload(s));
    CHECK(s->sim.turn == turn && s->screen == AOW_SCREEN_STRATEGIC && frame(s));
    CHECK(aow_ui_session_capture_f12(s));
    return png(s->screenshot_path);
}

static bool hashes(Session *s, Hashes *out)
{
    CHECK(screen(s, AOW_SCREEN_TITLE));
    out->title = aow_renderer_framebuffer_hash(&s->renderer);
    CHECK(game(s) && screen(s, AOW_SCREEN_STRATEGIC));
    out->strategic = aow_renderer_framebuffer_hash(&s->renderer);
    return true;
}

static bool pause_menu(Session *s)
{
    CHECK(game(s) && screen(s, AOW_SCREEN_STRATEGIC));
    for (int i=0; i<2; ++i) {
        aow_ui_ctx_end(&s->ui);
        s->ui.cancel=true;
        aow_ui_strategic_update(s);
        CHECK(s->screen==AOW_SCREEN_STRATEGIC && s->strategic.pause_menu_open==(i==0));
        CHECK(!s->ui.cancel && !s->ui.modal_open);
    }
    s->settings_return_screen=AOW_SCREEN_STRATEGIC;
    CHECK(screen(s, AOW_SCREEN_SETTINGS));
    s->ui.cancel=true;
    aow_ui_settings_update(s);
    CHECK(s->screen==AOW_SCREEN_STRATEGIC && s->settings_return_screen==AOW_SCREEN_TITLE);
    return true;
}

static bool inspection(Session *s)
{
    CHECK(game(s) && screen(s, AOW_SCREEN_STRATEGIC));
    const unsigned widths[]={640,1280,1920,2560}, heights[]={480,720,1080,1440};
    for (size_t r=0;r<sizeof widths/sizeof widths[0];r++) {
        aow_renderer_resize(&s->renderer,widths[r],heights[r]);
        aow_ui_strategic_update(s);
        aow_rect_t mini=s->strategic.minimap_rect;
        CHECK(mini.x>=0 && mini.y>=0 && mini.w>0 && mini.h>0);
        CHECK(mini.x+mini.w<=(int)widths[r] && mini.y+mini.h<=(int)heights[r]);
        CHECK(s->renderer.camera.viewport_w>0 && s->renderer.camera.viewport_h>0);
        CHECK(s->renderer.camera.viewport_x+s->renderer.camera.viewport_w<=mini.x);
        double sx,sy;
        aow_camera_hex_to_screen(&s->renderer.camera,0,0,&sx,&sy);
        aow_camera_pan_to(&s->renderer.camera,0,0,true);
        aow_camera_hex_to_screen(&s->renderer.camera,0,0,&sx,&sy);
        SDL_Event e={0}; e.type=SDL_MOUSEBUTTONDOWN; e.button.button=SDL_BUTTON_RIGHT;
        e.button.x=(int)sx; e.button.y=(int)sy;
        CHECK(aow_ui_ctx_event(&s->ui,&e));
        aow_ui_strategic_update(s);
        CHECK(s->strategic.inspect_open && s->strategic.inspect_pos.x==0 && s->strategic.inspect_pos.y==0);
        CHECK(aow_ui_session_render(s));
        if (r==0) {
            aow_sim_player_t *p=NULL;
            aow_sim_stack_t *enemy=NULL;
            for (size_t i=0;i<s->sim.player_count;i++) if (s->sim.players[i].id==s->sim.active_player) p=&s->sim.players[i];
            for (size_t i=0;i<s->sim.stack_count;i++) if (s->sim.stacks[i].owner!=s->sim.active_player && s->sim.stacks[i].unit_count) { enemy=&s->sim.stacks[i]; break; }
            CHECK(p && p->shroud.bits && p->fog && enemy && enemy->unit_indices[0]<s->sim.unit_count);
            aow_sim_stack_t saved=*enemy;
            aow_sim_unit_t *unit=&s->sim.units[enemy->unit_indices[0]], saved_unit=*unit;
            uint8_t shroud=p->shroud.bits[0]; uint32_t visibility=p->fog[0];
            s->strategic.modal_fade = 1.0f;
            for (int hidden=0;hidden<2;hidden++) {
                if (hidden==0) p->shroud.bits[0]|=1u; else p->shroud.bits[0]&=(uint8_t)~1u;
                p->fog[0]=0;
                enemy->x=-1;
                aow_ui_strategic_update(s);
                int items=s->ui.item_count;
                CHECK(aow_ui_session_render(s));
                uint64_t before=aow_renderer_framebuffer_hash(&s->renderer);
                enemy->x=enemy->y=enemy->level=0;
                unit->owner=s->sim.active_player; unit->hero_index=0;
                aow_ui_strategic_update(s);
                CHECK(s->ui.item_count==items);
                CHECK(aow_ui_session_render(s));
                CHECK(aow_renderer_framebuffer_hash(&s->renderer)==before);
            }
            *enemy=saved; *unit=saved_unit; p->shroud.bits[0]=shroud; p->fog[0]=visibility;
        }
        s->ui.cancel=true;
        aow_ui_strategic_update(s);
        CHECK(!s->strategic.inspect_open && !s->strategic.pause_menu_open && !s->ui.cancel);
        aow_ui_ctx_end(&s->ui);
    }
    return true;
}

static bool detail_cancel(Session *s)
{
    static const aow_ui_screen_t screens[]={AOW_SCREEN_CITY,AOW_SCREEN_SPELLBOOK,
        AOW_SCREEN_DIPLOMACY,AOW_SCREEN_HERO};
    void (*const updates[])(Session *)={aow_ui_city_update,aow_ui_spellbook_update,
        aow_ui_diplomacy_update,aow_ui_hero_update};
    CHECK(game(s));
    for (size_t i=0;i<sizeof screens/sizeof screens[0];i++) {
        CHECK(screen(s,screens[i]));
        s->ui.cancel=true;
        updates[i](s);
        CHECK(s->screen==AOW_SCREEN_STRATEGIC && !s->ui.cancel);
        aow_ui_strategic_update(s);
        CHECK(!s->strategic.pause_menu_open && !s->ui.cancel);
    }
    return true;
}

static bool corpus(Session *s)
{
    CHECK(s->assets[AOW_UI_ASSET_UGPASSG].loaded && s->assets[AOW_UI_ASSET_UGPASSG].library.slot_count == 1);
    CHECK(s->assets[AOW_UI_ASSET_MENUS].loaded && s->assets[AOW_UI_ASSET_MENUS].library.slot_count==28);
    CHECK(s->assets[AOW_UI_ASSET_AUDIOIMG].loaded && s->assets[AOW_UI_ASSET_AUDIOIMG].library.slot_count==3);
    const aow_ui_asset_id_t scene_assets[] = { AOW_UI_ASSET_FSMAP, AOW_UI_ASSET_UCMAP,
        AOW_UI_ASSET_LSETUP, AOW_UI_ASSET_ENDSCENE };
    for (size_t i = 0; i < sizeof scene_assets / sizeof scene_assets[0]; ++i)
        CHECK(s->assets[scene_assets[i]].loaded && s->assets[scene_assets[i]].library.slot_count > 0);
    CHECK(screen(s, AOW_SCREEN_CAMPAIGN));
    CHECK(screen(s, AOW_SCREEN_SCENARIO));
    CHECK(s->rules.unit_count > 100 && s->dict_aow && s->assets[AOW_UI_ASSET_WMBACKG].loaded);
    CHECK(s->assets[AOW_UI_ASSET_CURSORS].loaded && s->assets[AOW_UI_ASSET_CURSORS].library.slot_count > 0);
    CHECK(s->assets[AOW_UI_ASSET_COMBAT].loaded && s->assets[AOW_UI_ASSET_COMBAT].library.slot_count > 0);
    const aow_ui_asset_id_t city_assets[] = { AOW_UI_ASSET_GENERICB, AOW_UI_ASSET_CITYWIN,
        AOW_UI_ASSET_PRODWIN, AOW_UI_ASSET_PRODICON };
    for (size_t i = 0; i < sizeof city_assets / sizeof city_assets[0]; ++i)
        CHECK(s->assets[city_assets[i]].loaded && s->assets[city_assets[i]].library.slot_count > 0);
    const aow_ui_asset_id_t book_assets[] = { AOW_UI_ASSET_BOOKWIN, AOW_UI_ASSET_SPELLICN, AOW_UI_ASSET_GEMPILE };
    for (size_t i = 0; i < sizeof book_assets / sizeof book_assets[0]; ++i)
        CHECK(s->assets[book_assets[i]].loaded && s->assets[book_assets[i]].library.slot_count > 0);
    const aow_ui_asset_id_t hero_assets[] = { AOW_UI_ASSET_UNITWIN, AOW_UI_ASSET_UNITBGS, AOW_UI_ASSET_ICONS };
    for (size_t i = 0; i < sizeof hero_assets / sizeof hero_assets[0]; ++i)
        CHECK(s->assets[hero_assets[i]].loaded && s->assets[hero_assets[i]].library.slot_count > 0);
    for (int i = AOW_UI_ASSET_FONT_SMALL; i <= AOW_UI_ASSET_FONT_HEADER; ++i)
        CHECK(s->assets[i].loaded && s->assets[i].library.slot_count > 0);
    const aow_ilb_t *bold = &s->assets[AOW_UI_ASSET_FONT_BOLD].library;
    CHECK(aow_ui_measure_text(&s->ui, bold, "iiii") < aow_ui_measure_text(&s->ui, bold, "WWWW"));
    CHECK(aow_ui_tr(s, "OK") != NULL);
    CHECK(aow_ui_session_start_scenario_vfs(s, "Scenario/Custom/Reign of Chaos.hsm"));
    CHECK(screen(s, AOW_SCREEN_VICTORY));
    CHECK(screen(s, AOW_SCREEN_DIPLOMACY));
    CHECK(screen(s, AOW_SCREEN_STRATEGIC));
    s->ui.down = true;
    s->ui.mouse_valid = true;
    s->ui.mouse_x = s->strategic.minimap_rect.x + s->strategic.minimap_rect.w - 1;
    s->ui.mouse_y = s->strategic.minimap_rect.y + s->strategic.minimap_rect.h - 1;
    s->ui.click_x = s->ui.mouse_x;
    s->ui.click_y = s->ui.mouse_y;
    aow_camera_t expected = s->renderer.camera;
    double wx, wy;
    aow_camera_hex_to_world(&expected, (int32_t)s->sim.map.map_width - 1, (int32_t)s->sim.map.map_height - 1, &wx, &wy);
    aow_camera_pan_to(&expected, wx - expected.viewport_w / (2.0 * expected.zoom),
                      wy - expected.viewport_h / (2.0 * expected.zoom), true);
    aow_ui_strategic_update(s);
    CHECK(s->renderer.camera.target_x == expected.target_x && s->renderer.camera.target_y == expected.target_y);
    s->ui.mouse_x = s->strategic.minimap_rect.x;
    s->ui.mouse_y = s->strategic.minimap_rect.y;
    aow_camera_hex_to_world(&expected, 0, 0, &wx, &wy);
    aow_camera_pan_to(&expected, wx - expected.viewport_w / (2.0 * expected.zoom),
                      wy - expected.viewport_h / (2.0 * expected.zoom), true);
    aow_ui_strategic_update(s);
    CHECK(s->renderer.camera.target_x == expected.target_x && s->renderer.camera.target_y == expected.target_y);
    s->ui.down = false;
    s->ui.mouse_valid = true;
    s->ui.mouse_x = 20;
    s->ui.mouse_y = 20;
    CHECK(frame(s));
    CHECK(s->strategic.map.has_hover);
    CHECK(aow_ui_strategic_sync_map(s));
    size_t sprites = 0, cities = 0;
    for (size_t l = 0; l < s->sim.map.level_count && l < AOW_LAYER_COUNT; ++l)
        for (size_t i = 0; i < (size_t)s->strategic.map.width * s->strategic.map.height; ++i)
            if (s->strategic.map.layers[l][i].structure_sprite_key) ++sprites;
    CHECK(sprites >= 5);
    for (size_t i = 0; i < s->sim.city_count; ++i) {
        const aow_sim_city_t *site = &s->sim.cities[i];
        if (site->kind != AOW_STRUCTURE_CITY || site->razed || site->level < 0 ||
            site->level >= AOW_LAYER_COUNT || site->x < 0 || site->y < 0 ||
            (uint32_t)site->x >= s->strategic.map.width || (uint32_t)site->y >= s->strategic.map.height) continue;
        const char *key = s->strategic.map.layers[site->level][(size_t)site->y * s->strategic.map.width + (size_t)site->x].structure_sprite_key;
        CHECK(key);
        size_t len = strlen(key);
        CHECK(!(len >= 2 && !strcmp(key + len - 2, ":6")) &&
              !(len >= 3 && !strcmp(key + len - 3, ":46")));
        ++cities;
    }
    CHECK(cities > 0);
    CHECK(aow_ui_session_start_scenario_vfs(s, "Scenario/Campaign/Halfling1.csm"));
    CHECK(aow_ui_strategic_sync_map(s));
    size_t other_sites = 0;
    cities = 0;
    for (size_t i = 0; i < s->sim.city_count; ++i) {
        const aow_sim_city_t *site = &s->sim.cities[i];
        if (site->level < 0 || site->level >= AOW_LAYER_COUNT || site->x < 0 || site->y < 0 ||
            (uint32_t)site->x >= s->strategic.map.width || (uint32_t)site->y >= s->strategic.map.height) continue;
        const char *key = s->strategic.map.layers[site->level][(size_t)site->y * s->strategic.map.width + (size_t)site->x].structure_sprite_key;
        if (key) {
            if (site->kind == AOW_STRUCTURE_CITY) ++cities;
            else ++other_sites;
        }
    }
    CHECK(cities > 0 && other_sites > 0);
    CHECK(screen(s, AOW_SCREEN_TITLE));
    CHECK(aow_ui_session_start_scenario_vfs(s, "Scenario/Campaign/Elf1.csm"));
    CHECK(screen(s, AOW_SCREEN_STRATEGIC));
    CHECK(screen(s, AOW_SCREEN_CITY));
    CHECK(screen(s, AOW_SCREEN_SPELLBOOK));
    CHECK(screen(s, AOW_SCREEN_HERO));
    if (battle(s)) {
        aow_map_t ciyw1 = {0};
        uint8_t *adata = NULL;
        size_t asize = 0;
        CHECK(aow_vfs_read_file(s->vfs, "TCMaps/CiyW1.HSM", SIZE_MAX, &adata, &asize, NULL));
        CHECK(aow_map_load_hsm_memory(adata, asize, &ciyw1) && ciyw1.level_count && ciyw1.levels[0].hexes);
        s->sim.battle.wall_type = AOW_WALL_STONE;
        s->sim.battle.has_map = false;
        s->sim.battle.round = 1;
        s->sim.battle.log_count = 0;
        CHECK(aow_sim_combat_apply_arena(&s->sim, &ciyw1));
        CHECK(s->sim.battle.has_map && s->sim.battle.wall_type == AOW_WALL_STONE);
        aow_free(adata);
        aow_map_free(&ciyw1);
        static const char *const tc_samples[] = {
            "TCMaps/CiyW1.HSM", "TCMaps/BGuil000.hsm", "TCMaps/SYard000.hsm",
            "TCMaps/RPool000.hsm", "TCMaps/Slife000.hsm", "TCMaps/TFort000.hsm",
            "TCMaps/Telep000.hsm", "TCMaps/TeleN000.hsm", "TCMaps/FNode000.HSM",
            "TCMaps/NodeA000.HSM", "TCMaps/NodeC000.HSM", "TCMaps/NodeD000.HSM",
            "TCMaps/NodeE000.HSM", "TCMaps/NodeF000.HSM", "TCMaps/NodeL000.HSM",
            "TCMaps/NodeW000.HSM", "TCMaps/eMrLr000.HSM", "TCMaps/eMrLr001.hsm",
            "TCMaps/eMrLr002.hsm", "TCMaps/eMrLr003.hsm", "TCMaps/eRuin000.HSM",
            "TCMaps/eRuin001.hsm", "TCMaps/eDung000.HSM", "TCMaps/eDung001.hsm",
            "TCMaps/eCrpt000.HSM", "TCMaps/eCrpt001.hsm", "TCMaps/eZigg000.HSM",
            "TCMaps/eZigg001.hsm", "TCMaps/BrLaA000.hsm", "TCMaps/BrLaB000.HSM",
            "TCMaps/BrLaC000.hsm", "TCMaps/BrIcA000.hsm", "TCMaps/BrIcB000.hsm",
            "TCMaps/BrIcC000.hsm", "TCMaps/BrWaA000.hsm", "TCMaps/BrWaB000.hsm",
            "TCMaps/BrWaC000.hsm", "TCMaps/BrUiA000.hsm", "TCMaps/BrUiB000.hsm",
            "TCMaps/BrUiC000.hsm", "TCMaps/BrUWA000.hsm", "TCMaps/BrUwB000.hsm",
            "TCMaps/BrUWC000.hsm", "TCMaps/0126c000.HSM", "TCMaps/012xc000.hsm",
            "TCMaps/023xc000.HSM", "TCMaps/02xxc000.hsm", "TCMaps/0345c000.hsm",
            "TCMaps/034xc000.hsm", "TCMaps/056xc000.hsm", "TCMaps/05xxc000.hsm",
            "TCMaps/0xxxc000.hsm", "TCMaps/CaveE000.hsm", "TCMaps/CaveN000.hsm",
            "TCMaps/Farmx000.hsm", "TCMaps/Innxx000.hsm", "TCMaps/Minex000.hsm",
            "TCMaps/Blank000.HSM"
        };
        for (size_t i = 0; i < sizeof tc_samples / sizeof tc_samples[0]; ++i) {
            uint8_t *td = NULL;
            size_t ts = 0;
            aow_map_t tm = {0};
            CHECK(aow_vfs_read_file(s->vfs, tc_samples[i], SIZE_MAX, &td, &ts, NULL));
            CHECK(aow_map_load_hsm_memory(td, ts, &tm) && tm.level_count && tm.levels[0].hexes);
            aow_free(td);
            aow_map_free(&tm);
        }
        CHECK(screen(s, AOW_SCREEN_TACTICAL));
    } else {
        /* An update without an active battle immediately leaves Tactical. */
        aow_ui_session_set_screen(s, AOW_SCREEN_TACTICAL);
        CHECK(aow_ui_session_render(s) && aow_renderer_framebuffer_hash(&s->renderer));
    }
    size_t rss = aow_render_current_rss_bytes();
    printf("1080p RSS %.2f MiB\n", rss / 1048576.0);
#if defined(__SANITIZE_ADDRESS__) || defined(UI_TEST_ASAN)
    /* Allow for ASan's default 256 MiB quarantine. */
    CHECK(rss > 0 && rss < 512u * 1024u * 1024u);
#else
    CHECK(rss > 0 && rss < 128u * 1024u * 1024u);
#endif
    return true;
}

static bool run(const aow_ui_config_t *cfg, bool (*test)(Session *), Hashes *out)
{
    Session *s = calloc(1, sizeof *s);
    CHECK(s);
    bool ok = aow_ui_session_init(s, cfg);
    if (ok) {
        ok = out ? hashes(s, out) : test(s);
        aow_ui_session_destroy(s);
    }
    free(s);
    CHECK(ok);
    return true;
}

static bool round_s19(Session *s)
{
    CHECK(game(s));
    for (int i = 0; i < 2; ++i) {
        int scroll = i ? 999 : -5;
        aow_ui_ctx_begin(&s->ui, &s->renderer, 100, NULL);
        s->ui.focus = -1;
        s->ui.previous_items = 0;
        s->ui.modal_open = false;
        s->ui.wheel = 0;
        aow_ui_list_begin(&s->ui, (aow_rect_t){0, 0, 120, 100}, 40, &scroll);
        CHECK(s->ui.list_count == 40 && s->ui.list_rows > 0 &&
              scroll == (i ? 40 - s->ui.list_rows : 0));
        (void)aow_ui_list_item(&s->ui, scroll, "Scrollbar row", false);
        aow_ui_ctx_end(&s->ui);
    }
    size_t city = 0;
    while (city < s->sim.city_count &&
           (s->sim.cities[city].kind != AOW_STRUCTURE_CITY || s->sim.cities[city].razed ||
            s->sim.cities[city].owner != s->sim.active_player)) ++city;
    CHECK(city < s->sim.city_count);
    s->city.index = city;
    size_t hero = 0;
    for (; hero < s->sim.hero_count; ++hero) {
        size_t unit = 0;
        while (unit < s->sim.unit_count &&
               (s->sim.units[unit].id != s->sim.heroes[hero].unit_id ||
                s->sim.units[unit].owner != s->sim.active_player)) ++unit;
        if (unit < s->sim.unit_count) break;
    }
    CHECK(hero < s->sim.hero_count);
    s->hero.index = hero;
    s->sim.heroes[hero].skill_points = 0;
    const aow_ui_screen_t screens[] = {AOW_SCREEN_CITY, AOW_SCREEN_HERO};
    for (size_t i = 0; i < sizeof screens / sizeof screens[0]; ++i) {
        aow_ui_session_set_screen(s, screens[i]);
        SDL_ClearError();
        CHECK(aow_ui_session_render(s));
        CHECK(SDL_GetError()[0] == '\0');
        const aow_surface_t *fb = &s->renderer.framebuffer;
        bool pixels = false;
        for (uint32_t y = 0; y < fb->height && !pixels; ++y)
            for (uint32_t x = 0; x < fb->width && !pixels; ++x) {
                const uint8_t *p = &fb->rgba[y * fb->stride + 4u * x];
                pixels = p[0] || p[1] || p[2];
            }
        CHECK(pixels);
    }
    CHECK(screen(s, AOW_SCREEN_STRATEGIC));
    s->status[0] = '\0';
    CHECK(aow_ui_session_render(s));
    uint64_t empty = aow_renderer_framebuffer_hash(&s->renderer);
    snprintf(s->status, sizeof s->status, "Toast test");
    s->status_until_ms = aow_time_ms() - 1;
    CHECK(aow_ui_session_render(s));
    CHECK(aow_renderer_framebuffer_hash(&s->renderer) == empty);
    s->status_until_ms = aow_time_ms() + 1000;
    CHECK(aow_ui_session_render(s));
    CHECK(aow_renderer_framebuffer_hash(&s->renderer) != empty);
    return true;
}

static bool test_gapfix_ui_and_economy(aow_ui_session_t *s)
{
    CHECK(s->assets[AOW_UI_ASSET_GENERICT].loaded);
    CHECK(aow_ui_session_start_scenario_vfs(s, "Reign of Chaos.hsm"));
    CHECK(s->screen == AOW_SCREEN_STRATEGIC);
    CHECK(s->strategic.stack_id == AOW_SIM_NO_ID);
    const aow_sim_player_t *p = NULL;
    for (size_t i = 0; i < s->sim.player_count; ++i)
        if (s->sim.players[i].id == s->sim.active_player) { p = &s->sim.players[i]; break; }
    CHECK(p != NULL);
    CHECK(s->sim.turn == 1);
    CHECK(p->gold == 175 && p->gold_income == 1);
    CHECK(p->mana == 15 && p->mana_income == 7);
    const aow_sim_unit_t *leader = NULL;
    for (size_t i = 0; i < s->sim.unit_count; ++i)
        if (s->sim.units[i].id == p->leader_unit_id) { leader = &s->sim.units[i]; break; }
    CHECK(leader != NULL && leader->resource_id >= 0);
    bool matched_hero_res = false;
    for (size_t i = 0; i < s->rules.hero_resource_count; ++i)
        if (s->rules.hero_resources[i].resource.id == leader->resource_id) { matched_hero_res = true; break; }
    CHECK(matched_hero_res);
    CHECK(aow_ui_session_render(s));
    CHECK(s->strategic.cached_portrait_race == 4);
    /* Track 10: verify real 0x20169 mountains are classified as AOW_FEATURE_MOUNTAIN */
    size_t mountain_cells = 0;
    size_t l0_n = (size_t)s->strategic.map.width * s->strategic.map.height;
    for (size_t ci = 0; ci < l0_n && s->strategic.map.layers[0]; ++ci)
        if (s->strategic.map.layers[0][ci].feature == AOW_FEATURE_MOUNTAIN) ++mountain_cells;
    CHECK(mountain_cells > 20);
    /* Verify Keepers loads Elric portrait (H_Faces slot 121) & preserves 250 +0 / 10 +5 */
    CHECK(aow_ui_session_start_campaign(s, "keepers"));
    CHECK(aow_ui_session_render(s));
    CHECK(s->strategic.cached_portrait_race == 1121);
    const aow_sim_player_t *ep = NULL;
    for (size_t i = 0; i < s->sim.player_count; ++i)
        if (s->sim.players[i].id == s->sim.active_player) { ep = &s->sim.players[i]; break; }
    CHECK(ep && ep->gold == 250 && ep->gold_income == 0 && ep->mana == 10 && ep->mana_income == 5);
    /* Track 11: exercise City, Spellbook, Diplomacy, and Hero retail screens cleanly */
    aow_ui_session_set_screen(s, AOW_SCREEN_CITY);
    CHECK(aow_ui_session_render(s));
    aow_ui_session_set_screen(s, AOW_SCREEN_SPELLBOOK);
    CHECK(aow_ui_session_render(s));
    aow_ui_session_set_screen(s, AOW_SCREEN_DIPLOMACY);
    CHECK(aow_ui_session_render(s));
    aow_ui_session_set_screen(s, AOW_SCREEN_HERO);
    CHECK(aow_ui_session_render(s));
    /* Track 12: verify new retail cursor enum values render cleanly */
    aow_ui_ctx_begin(&s->ui, &s->renderer, 100, NULL);
    s->ui.drawing = true;
    s->ui.mouse_valid = true;
    s->ui.mouse_x = 120;
    s->ui.mouse_y = 120;
    CHECK(aow_ui_draw_cursor(&s->ui, &s->assets[AOW_UI_ASSET_CURSORS], AOW_CURSOR_RANGED));
    CHECK(aow_ui_draw_cursor(&s->ui, &s->assets[AOW_UI_ASSET_CURSORS], AOW_CURSOR_SPELL));
    CHECK(aow_ui_draw_cursor(&s->ui, &s->assets[AOW_UI_ASSET_CURSORS], AOW_CURSOR_MOVE_WATER));
    CHECK(aow_ui_draw_cursor(&s->ui, &s->assets[AOW_UI_ASSET_CURSORS], AOW_CURSOR_MOVE_FLY));
    /* Track 12: verify retail Images/Scenes/Intro.avi decode (memory kept alive until close) */
    if (s->vfs && aow_ui_video_available() && aow_vfs_exists(s->vfs, "Images/Scenes/Intro.avi")) {
        uint8_t *avi = NULL;
        size_t avi_sz = 0;
        CHECK(aow_vfs_read_file(s->vfs, "Images/Scenes/Intro.avi", 128u * 1024u * 1024u, &avi, &avi_sz, NULL));
        aow_ui_video_t *vid = aow_ui_video_open_memory_ex(avi, avi_sz, false);
        CHECK(vid != NULL);
        aow_surface_t fb = {0};
        CHECK(aow_soft_create(&fb, 320, 240));
        aow_soft_clear(&fb, (aow_color_t){0, 0, 0, 255});
        int frames_ok = 0;
        uint32_t distinct_frames = 0;
        uint64_t prev_hash = 0;
        for (int f = 0; f < 5; ++f) {
            if (aow_ui_video_step(vid, 1.0 / 15.0, &fb)) {
                ++frames_ok;
                uint64_t h = 1469598103934665603ULL;
                for (size_t pi = 0; pi < (size_t)fb.width * (size_t)fb.height * 4u; ++pi)
                    h = (h ^ fb.rgba[pi]) * 1099511628211ULL;
                if (f == 0 || h != prev_hash) ++distinct_frames;
                prev_hash = h;
            }
        }
        CHECK(!aow_ui_video_failed(vid));
        CHECK(frames_ok == 5);
        CHECK(distinct_frames >= 2);
        uint32_t non_black = 0;
        for (size_t pi = 0; pi < (size_t)fb.width * (size_t)fb.height; ++pi)
            if ((fb.rgba[pi * 4] | fb.rgba[pi * 4 + 1] | fb.rgba[pi * 4 + 2]) != 0) ++non_black;
        CHECK(non_black > 0);
        aow_ui_video_drop_audio(vid);
        aow_ui_video_close(vid);
        aow_soft_destroy(&fb);
        aow_free(avi);
    }
    return true;
}

static bool test_track20_animations(Session *s)
{
    const aow_gfx_def_t *gfx = NULL;
    aow_unit_anim_frame_t unit_frame;
    const aow_ui_cursor_t cursors[] = {AOW_CURSOR_ATTACK, AOW_CURSOR_RANGED, AOW_CURSOR_SPELL};
    CHECK(game(s));
    for (size_t i = 0; i < s->rules.unit_gfx_count; ++i) {
        const aow_gfx_def_t *candidate = &s->rules.unit_gfx[i];
        if (candidate->images.count && candidate->images.slots && candidate->images.slots[0] &&
            candidate->images.slots[0]->overlay) {
            gfx = candidate;
            break;
        }
    }
    CHECK(gfx != NULL);
    CHECK(aow_hex_renderer_resolve_unit_frame(&s->hex_renderer, &s->rules, gfx, NULL, 0,
                                              AOW_UNIT_ANIM_IDLE, 0, &unit_frame));
    CHECK(unit_frame.sprite_key && unit_frame.overlay_key);
    s->frame_count = 123;
    CHECK(aow_ui_strategic_sync_map(s));
    CHECK(s->strategic.map.anim_tick == (uint32_t)s->frame_count);
    aow_ui_ctx_begin(&s->ui, &s->renderer, 100, NULL);
    s->ui.drawing = true;
    s->ui.mouse_valid = true;
    s->ui.mouse_x = 120;
    s->ui.mouse_y = 120;
    for (size_t tick = 0; tick < 12; ++tick) {
        s->renderer.telemetry.frame_count = tick;
        for (size_t i = 0; i < sizeof cursors / sizeof cursors[0]; ++i)
            CHECK(aow_ui_draw_cursor(&s->ui, &s->assets[AOW_UI_ASSET_CURSORS], cursors[i]));
    }
    s->strategic.strat_fx[0] = (aow_ui_strat_fx_t){.col = 5, .row = 5, .level = 0,
        .frame = 0, .max_frames = 2, .effect_id = 3, .active = true};
    aow_ui_strategic_update(s);
    CHECK(s->strategic.strat_fx[0].active);
    aow_ui_strategic_update(s);
    CHECK(!s->strategic.strat_fx[0].active);
    return true;
}

static bool suite(const char *root, const char *capture)
{
    aow_ui_ctx_t text_ctx = {.ui_scale = 150};
    CHECK(aow_ui_measure_text(&text_ctx, NULL, "test") == aow_ui_scaled(&text_ctx, 32));
    unsigned calls = 0;
    aow_ui_config_t cfg;
    aow_ui_config_defaults(&cfg);
    cfg.headless = true;
    cfg.width = 960;
    cfg.height = 540;
    cfg.user_dir = cfg.screenshot_dir = root;
    cfg.capture_internal_enabled = true;
    cfg.capture_internal_frame = 2;
    cfg.capture_internal_path = capture;
    cfg.ai_hook = (aow_ui_ai_hook_t){count_turn, count_turn, &calls};
    CHECK(run(&cfg, starting_zoom, NULL));
    CHECK(run(&cfg, music_cues, NULL));
    CHECK(run(&cfg, layer_switcher, NULL));
    CHECK(run(&cfg, wheel_zoom, NULL));
    CHECK(run(&cfg, minimap_right_pan, NULL));
    CHECK(run(&cfg, queued_actions, NULL));
    CHECK(run(&cfg, toast_pixels, NULL));
    CHECK(run(&cfg, move_glide, NULL));
    CHECK(run(&cfg, flow, NULL));
    CHECK(remove(capture) == 0);
    cfg.capture_internal_enabled = false;
    CHECK(run(&cfg, navigation, NULL));
    cfg.capture_internal_enabled = true;
    CHECK(run(&cfg, exports, NULL));
    cfg.capture_internal_enabled = false;
    cfg.width = 640;
    cfg.height = 480;
    CHECK(run(&cfg, starting_zoom, NULL));
    CHECK(run(&cfg, pause_menu, NULL));
    CHECK(run(&cfg, detail_cancel, NULL));
    CHECK(run(&cfg, inspection, NULL));
    Hashes a = {0}, b = {0};
    CHECK(run(&cfg, NULL, &a) && run(&cfg, NULL, &b));
    CHECK(a.title && a.title == b.title && a.strategic && a.strategic == b.strategic);
    cfg.width = 1280;
    cfg.height = 720;
    CHECK(run(&cfg, starting_zoom, NULL));
    cfg.width = 1920;
    cfg.height = 1080;
    CHECK(run(&cfg, starting_zoom, NULL));
    cfg.data_dir = getenv("AOW_DATA_DIR");
    if (!cfg.data_dir || !aow_path_is_dir(cfg.data_dir)) {
        puts("[SKIP] owner-corpus test (AOW_DATA_DIR not set)");
        return true;
    }
    cfg.width = 1920;
    cfg.height = 1080;
    CHECK(run(&cfg, music_cues, NULL));
    CHECK(run(&cfg, test_gapfix_ui_and_economy, NULL));
    CHECK(run(&cfg, test_track20_animations, NULL));
    return run(&cfg, corpus, NULL);
}

static bool test_hall_of_fame(const char *root)
{
    aow_ui_hof_entry_t entries[4];
    CHECK(aow_ui_hof_record(root, "Alaric", "Reign of Chaos", 1200, 14));
    CHECK(aow_ui_hof_record(root, "Lyra", "Keepers", 2450, 9));
    size_t n = aow_ui_hof_load(root, entries, 4);
    CHECK(n == 2 && entries[0].score == 2450 && entries[1].score == 1200 &&
          strcmp(entries[0].winner, "Lyra") == 0);
    return true;
}

int main(void)
{
    char root[] = "/srv/storage/tmp/aow-test-l3-ui-XXXXXX";
    if (!mkdtemp(root)) { perror("mkdtemp"); return EXIT_FAILURE; }
    char *capture = aow_path_join(root, "internal.png");
    aow_ui_config_t cfg;
    aow_ui_config_defaults(&cfg);
    cfg.headless = true;
    cfg.width = 640;
    cfg.height = 480;
    cfg.user_dir = cfg.screenshot_dir = root;
    bool ok = capture && test_hall_of_fame(root) && run(&cfg, round_s19, NULL) && suite(root, capture);
    aow_free(capture);
    if (!aow_rmdir_recursive(root)) ok = false;
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
