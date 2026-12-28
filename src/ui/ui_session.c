/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui/aow_ui.h"
#include "ui/ui_video.h"
#include "platform/aow_platform.h"
#include "vfs/aow_vfs.h"
#include <SDL.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define strcasecmp _stricmp
#else
#include <strings.h>
#endif

static aow_sfx_t *ui_sfx_cache[24];
static char *ui_sfx_paths[24];
static size_t ui_sfx_count;

static void finish_intro(aow_ui_session_t *s, bool clear_audio)
{
    if (clear_audio) aow_audio_clear_pcm(s->audio);
    aow_audio_set_paused(s->audio, false);
    aow_ui_video_close(s->intro_video);
    s->intro_video = NULL;
    aow_free(s->intro_data);
    s->intro_data = NULL;
    s->intro_active = false;
    s->intro_music_pending = !clear_audio && aow_audio_device_open(s->audio) && aow_audio_pcm_has_audible(s->audio);
    if (!s->intro_music_pending && !clear_audio) aow_audio_clear_pcm(s->audio);
    if (!s->intro_music_pending) aow_ui_session_sync_music_cue(s);
}

static void drain_intro_audio(aow_ui_session_t *s)
{
    int16_t *pcm; size_t frames; int rate, channels;
    if (aow_ui_video_take_audio_resync(s->intro_video))
        aow_audio_clear_pcm(s->audio);
    while (aow_ui_video_read_audio(s->intro_video, &pcm, &frames, &rate, &channels)) {
        if (aow_audio_device_open(s->audio) && rate > 0 && (channels == 1 || channels == 2)) {
            bool queued = pcm ?
                aow_audio_queue_pcm(s->audio, pcm, frames, (uint32_t)rate, (uint8_t)channels) :
                aow_audio_queue_silence(s->audio, frames, (uint32_t)rate);
            if (!queued && pcm)
                queued = aow_audio_queue_silence(s->audio, frames, (uint32_t)rate);
            if (!queued) {
                aow_audio_clear_pcm(s->audio);
                aow_ui_video_drop_audio(s->intro_video);
                free(pcm);
                return;
            }
        }
        free(pcm);
    }
    if (aow_audio_device_open(s->audio))
        aow_audio_trim_pcm_to(s->audio, aow_ui_video_audio_ahead_sec(s->intro_video) + 0.15);
}

static aow_input_mode_t screen_input_mode(aow_ui_screen_t screen)
{
    switch (screen) {
    case AOW_SCREEN_STRATEGIC: return AOW_INPUT_MODE_STRATEGIC;
    case AOW_SCREEN_TACTICAL: return AOW_INPUT_MODE_TACTICAL;
    case AOW_SCREEN_CITY: return AOW_INPUT_MODE_CITY;
    case AOW_SCREEN_SPELLBOOK: return AOW_INPUT_MODE_SPELLBOOK;
    case AOW_SCREEN_DIPLOMACY: return AOW_INPUT_MODE_DIPLOMACY;
    case AOW_SCREEN_EDITOR: return AOW_INPUT_MODE_EDITOR;
    default: return AOW_INPUT_MODE_MENU;
    }
}

static aow_music_cue_t screen_music_cue(const aow_ui_session_t *s, aow_ui_screen_t screen)
{
    if (screen == AOW_SCREEN_TACTICAL) {
        if (s && s->has_sim && s->sim.battle.active) {
            unsigned a = s->sim.battle.attacker.unit_count, d = s->sim.battle.defender.unit_count;
            if (a && d && (a >= 2u * d || d >= 2u * a)) return AOW_MUSIC_CUE_COMBAT_OUTNUM;
        }
        return AOW_MUSIC_CUE_COMBAT_DEFEND;
    }
    if (screen == AOW_SCREEN_VICTORY) return AOW_MUSIC_CUE_VICTORY_SUNSET;
    if (screen >= AOW_SCREEN_STRATEGIC && screen <= AOW_SCREEN_EDITOR)
        return s && s->has_sim && s->sim.map.viewed_layer > 0 ?
            AOW_MUSIC_CUE_STRATEGIC_TENSION : AOW_MUSIC_CUE_STRATEGIC_PEACE;
    return AOW_MUSIC_CUE_TITLE;
}

static void dispatch_update(aow_ui_session_t *s)
{
    switch (s->screen) {
    case AOW_SCREEN_TITLE: aow_ui_title_update(s); break;
    case AOW_SCREEN_CAMPAIGN: aow_ui_campaign_update(s); break;
    case AOW_SCREEN_SCENARIO: aow_ui_scenario_update(s); break;
    case AOW_SCREEN_RMG_SETUP: aow_ui_rmg_setup_update(s); break;
    case AOW_SCREEN_NGPLUS_SETUP: aow_ui_ngplus_setup_update(s); break;
    case AOW_SCREEN_MP_LOBBY: aow_ui_mp_lobby_update(s); break;
    case AOW_SCREEN_MOD_MANAGER: aow_ui_mod_manager_update(s); break;
    case AOW_SCREEN_SETTINGS: aow_ui_settings_update(s); break;
    case AOW_SCREEN_STRATEGIC: aow_ui_strategic_update(s); break;
    case AOW_SCREEN_CITY: aow_ui_city_update(s); break;
    case AOW_SCREEN_SPELLBOOK: aow_ui_spellbook_update(s); break;
    case AOW_SCREEN_DIPLOMACY: aow_ui_diplomacy_update(s); break;
    case AOW_SCREEN_HERO: aow_ui_hero_update(s); break;
    case AOW_SCREEN_TACTICAL: aow_ui_tactical_update(s); break;
    case AOW_SCREEN_HOTSEAT_HANDOVER: aow_ui_hotseat_handover_update(s); break;
    case AOW_SCREEN_EDITOR: aow_ui_editor_update(s); break;
    case AOW_SCREEN_VICTORY: aow_ui_victory_update(s); break;
    case AOW_SCREEN_HALL_OF_FAME: aow_ui_hall_of_fame_update(s); break;
    }
}

static void dispatch_render(aow_ui_session_t *s)
{
    switch (s->screen) {
    case AOW_SCREEN_TITLE: aow_ui_title_render(s); break;
    case AOW_SCREEN_CAMPAIGN: aow_ui_campaign_render(s); break;
    case AOW_SCREEN_SCENARIO: aow_ui_scenario_render(s); break;
    case AOW_SCREEN_RMG_SETUP: aow_ui_rmg_setup_render(s); break;
    case AOW_SCREEN_NGPLUS_SETUP: aow_ui_ngplus_setup_render(s); break;
    case AOW_SCREEN_MP_LOBBY: aow_ui_mp_lobby_render(s); break;
    case AOW_SCREEN_MOD_MANAGER: aow_ui_mod_manager_render(s); break;
    case AOW_SCREEN_SETTINGS: aow_ui_settings_render(s); break;
    case AOW_SCREEN_STRATEGIC: aow_ui_strategic_render(s); break;
    case AOW_SCREEN_CITY: aow_ui_city_render(s); break;
    case AOW_SCREEN_SPELLBOOK: aow_ui_spellbook_render(s); break;
    case AOW_SCREEN_DIPLOMACY: aow_ui_diplomacy_render(s); break;
    case AOW_SCREEN_HERO: aow_ui_hero_render(s); break;
    case AOW_SCREEN_TACTICAL: aow_ui_tactical_render(s); break;
    case AOW_SCREEN_HOTSEAT_HANDOVER: aow_ui_hotseat_handover_render(s); break;
    case AOW_SCREEN_EDITOR: aow_ui_editor_render(s); break;
    case AOW_SCREEN_VICTORY: aow_ui_victory_render(s); break;
    case AOW_SCREEN_HALL_OF_FAME: aow_ui_hall_of_fame_render(s); break;
    }
}

void aow_ui_config_defaults(aow_ui_config_t *config)
{
    if (!config) return;
    memset(config, 0, sizeof(*config));
    config->width = 960;
    config->height = 540;
    config->host_port = AOW_LAN_DEFAULT_TCP_PORT;
}

bool aow_ui_session_init(aow_ui_session_t *s, const aow_ui_config_t *config)
{
    aow_render_config_t rc;
    aow_audio_config_t ac = {0};
    char *options_path = NULL;
    size_t i;
    bool ok = false;
    if (!s || !config) return false;
    memset(s, 0, sizeof(*s));
    s->config = *config;
    s->ai_hook = config->ai_hook;
    if (config->options) {
        aow_options_defaults(&s->options);
        s->options = *config->options;
        for (i = 0; i < config->options->mods.count; ++i)
            s->options.mods.enabled[i] = config->options->mods.enabled[i]
                ? aow_strdup(config->options->mods.enabled[i]) : NULL;
    } else {
        aow_options_defaults(&s->options);
        if (config->user_dir) {
            options_path = aow_options_path(config->user_dir);
            if (options_path && aow_path_is_file(options_path))
                (void)aow_options_load(&s->options, options_path);
        }
        aow_free(options_path);
    }
    if (config->vanilla_rules) s->options.gameplay.vanilla_rules = true;
    if (config->smart_ai) s->options.gameplay.smart_ai = true;
    if (config->width) s->options.display.width = config->width;
    if (config->height) s->options.display.height = config->height;
    s->vfs = config->vfs;
    if (!s->vfs) {
        s->vfs = aow_vfs_create();
        if (!s->vfs) goto done;
        s->owns_vfs = true;
        if (config->data_dir && !aow_vfs_mount_auto(s->vfs, 0, "data", config->data_dir)) goto done;
        if (config->mods_dir) (void)aow_vfs_mount_mods_dir(s->vfs, config->mods_dir,
            (const char *const *)s->options.mods.enabled, s->options.mods.count);
    }
    if (!aow_ruleset_load(&s->rules, s->vfs, s->options.gameplay.vanilla_rules) &&
        !aow_ruleset_init_synthetic(&s->rules, s->options.gameplay.vanilla_rules)) goto done;
    s->has_rules = true;
    aow_render_config_defaults(&rc);
    rc.width = s->options.display.width;
    rc.height = s->options.display.height;
    if (!config->headless) {
        SDL_DisplayMode dm;
        SDL_SetMainReady();
        if (SDL_InitSubSystem(SDL_INIT_VIDEO) == 0) {
            if (SDL_GetDesktopDisplayMode(0, &dm) == 0 && dm.w > 0 && dm.h > 0 &&
                rc.width > 0 && rc.height > 0 &&
                (rc.width > (uint32_t)dm.w || rc.height > (uint32_t)dm.h)) {
                double sx = (double)dm.w / (double)rc.width;
                double sy = (double)dm.h / (double)rc.height;
                double scale = sx < sy ? sx : sy;
                uint32_t nw = (uint32_t)((double)rc.width * scale + 0.5);
                uint32_t nh = (uint32_t)((double)rc.height * scale + 0.5);
                if (nw < 1) nw = 1;
                if (nh < 1) nh = 1;
                if (nw > (uint32_t)dm.w) nw = (uint32_t)dm.w;
                if (nh > (uint32_t)dm.h) nh = (uint32_t)dm.h;
                rc.width = nw;
                rc.height = nh;
            }
            SDL_QuitSubSystem(SDL_INIT_VIDEO);
        }
    }
    /* UI mixes direct software draws with renderer sprite calls. */
    rc.backend = AOW_RENDER_BACKEND_SOFTWARE;
    rc.headless = config->headless;
    rc.vsync = s->options.display.vsync;
    rc.ui_scale_percent = (int)s->options.display.ui_scale;
    rc.initial_zoom = s->options.display.zoom;
    rc.screenshot_dir = config->screenshot_dir;
    (void)aow_crt_mode_parse(s->options.display.crt_mode, &rc.crt_mode);
    rc.aspect_mode = AOW_ASPECT_WIDESCREEN_EXPAND;
    (void)aow_aspect_mode_parse(s->options.display.aspect_mode, &rc.aspect_mode);
    snprintf(s->options.display.aspect_mode, sizeof s->options.display.aspect_mode,
             "%s", aow_aspect_mode_name(rc.aspect_mode));
    if (!aow_renderer_init(&s->renderer, &rc)) goto done;
    if (s->renderer.window && s->options.display.fullscreen &&
        SDL_SetWindowFullscreen(s->renderer.window, SDL_WINDOW_FULLSCREEN_DESKTOP) != 0)
        aow_logf(AOW_LOG_WARN, "ui", "Unable to enable fullscreen: %s", SDL_GetError());
    if (!aow_hex_renderer_init(&s->hex_renderer, &s->renderer, s->vfs)) goto done;
    ac.vfs = s->vfs;
    ac.options = &s->options;
    ac.headless = config->headless;
    s->audio = aow_audio_create(&ac);
    if (!s->audio) goto done;
    aow_input_init(&s->input);
    aow_input_set_viewport(&s->input, rc.width, rc.height);
    aow_input_apply_options(&s->input, &s->options);
    aow_rmg_config_defaults(&s->rmg_config);
    aow_mp_session_config_init(&s->mp_config, 2);
    if (!aow_tick_clock_init(&s->clock, s->options.gameplay.sim_hz, aow_time_ns())) goto done;
    aow_ui_assets_load(s);
    if (config->input_script_path) {
        size_t line = 0;
        char error[128] = {0};
        if (!aow_input_script_load(&s->input_script, config->input_script_path,
                                   &line, error, sizeof error)) {
            aow_logf(AOW_LOG_ERROR, "input", "%s (line %zu): %s", config->input_script_path,
                     line, error);
            goto done;
        }
        s->has_input_script = true;
    }
    if (config->replay_path) {
        if (!aow_replay_load(&s->replay, config->replay_path)) {
            aow_logf(AOW_LOG_ERROR, "replay", "Unable to load %s", config->replay_path);
            goto done;
        }
        s->has_replay = true;
    }
    s->strategic.show_minimap = true;
    s->running = true;
    if (!config->headless && !config->start_in_editor && !s->has_input_script &&
        !s->has_replay && !s->intro_played && aow_ui_video_available()) {
        size_t size = 0;
        if (aow_vfs_read_file(s->vfs, "Images/Scenes/Intro.avi", (128u * 1024u * 1024u),
                              &s->intro_data, &size, NULL))
            s->intro_video = aow_ui_video_open_memory_ex(s->intro_data, size, aow_audio_device_open(s->audio));
        if (s->intro_video) s->intro_active = s->intro_played = true;
        else {
            aow_free(s->intro_data);
            s->intro_data = NULL;
        }
    }
    aow_ui_session_set_screen(s, config->start_in_editor ? AOW_SCREEN_EDITOR : AOW_SCREEN_TITLE);
    ok = true;
done:
    if (!ok) aow_ui_session_destroy(s);
    return ok;
}

static bool race_name_has_ci(const char *name, const char *needle)
{
    if (!name || !needle || !*needle) return false;
    size_t nlen = strlen(needle);
    for (const char *p = name; *p; ++p) {
        size_t i = 0;
        while (i < nlen && p[i] && SDL_tolower((unsigned char)p[i]) == SDL_tolower((unsigned char)needle[i])) ++i;
        if (i == nlen) return true;
    }
    return false;
}

static const char *pick_strategic_music_stem(const aow_ui_session_t *s, aow_music_cue_t cue)
{
    if (!s || !s->has_sim || !s->has_rules) return NULL;
    if (cue != AOW_MUSIC_CUE_STRATEGIC_PEACE && cue != AOW_MUSIC_CUE_STRATEGIC_TENSION) return NULL;
    const aow_sim_player_t *p = NULL;
    for (size_t i = 0; i < s->sim.player_count; ++i)
        if (s->sim.players[i].id == s->sim.active_player) { p = &s->sim.players[i]; break; }
    if (!p) return NULL;
    const char *rname = NULL;
    for (size_t i = 0; i < s->rules.race_count; ++i)
        if (s->rules.races[i].resource.id == p->race_id) { rname = s->rules.races[i].name; break; }
    if (!rname) return NULL;
    if (cue == AOW_MUSIC_CUE_STRATEGIC_TENSION) {
        if (race_name_has_ci(rname, "undead")) return "MACABRE";
        if (race_name_has_ci(rname, "dwarf")) return "MOUNTAIN";
        return NULL;
    }
    if (race_name_has_ci(rname, "elf")) return "HEARTWOO";
    if (race_name_has_ci(rname, "dwarf")) return "CARVED";
    if (race_name_has_ci(rname, "halfling")) return "REMARCH";
    if (race_name_has_ci(rname, "highmen") || race_name_has_ci(rname, "high men")) return "HIGHMEN";
    if (race_name_has_ci(rname, "frostling")) return "SNOWSCAP";
    if (race_name_has_ci(rname, "azrac") || race_name_has_ci(rname, "desert")) return "MIRAGES";
    if (race_name_has_ci(rname, "undead")) return "MACABRE";
    return NULL;
}

void aow_ui_session_sync_music_cue(aow_ui_session_t *s)
{
    if (!s || s->intro_active) return;
    if (s->intro_music_pending) {
        if (s->screen == AOW_SCREEN_TITLE) return;
        aow_audio_clear_pcm(s->audio);
        s->intro_music_pending = false;
    }
    aow_music_cue_t cue = screen_music_cue(s, s->screen);
    const char *stem = pick_strategic_music_stem(s, cue);
    bool stem_changed = ((s->music_stem == NULL) != (stem == NULL)) ||
                        (stem && s->music_stem && strcmp(s->music_stem, stem) != 0);
    if (s->audio && (!s->has_music_cue || s->music_cue != cue || stem_changed)) {
        if (!stem || !aow_audio_play_music_track(s->audio, stem, 0.5f, true))
            (void)aow_audio_play_music_cue(s->audio, cue, 0, 0.5f);
        s->music_cue = cue;
        s->music_stem = stem;
        s->has_music_cue = true;
    }
}

void aow_ui_session_set_screen(aow_ui_session_t *s, aow_ui_screen_t screen)
{
    if (!s) return;
    if (s->frame_count > 0 && s->screen != screen) s->screen_fade = 0.65f;
    if (s->screen != AOW_SCREEN_VICTORY && screen == AOW_SCREEN_VICTORY)
        s->victory.finalized = false;
    s->prev_screen = s->screen;
    s->screen = screen;
    aow_input_set_mode(&s->input, screen_input_mode(screen));
    s->ui.focus = 0;
    s->ui.previous_items = 0;
    aow_ui_session_sync_music_cue(s);
}

bool aow_ui_session_step_frame(aow_ui_session_t *s, uint64_t now_ns)
{
    aow_input_action_t action;
    uint64_t tick;
    if (!s || !s->running) return false;
    if (s->intro_active) {
        bool first_step = s->frame_count == 0;
        bool was_anchored = s->clock.has_last_time;
        double dt = !first_step && was_anchored && now_ns >= s->clock.last_time_ns ?
            (double)(now_ns - s->clock.last_time_ns) / 1000000000.0 : 0.0;
        if (!first_step) aow_tick_clock_advance(&s->clock, now_ns);
        while (aow_input_pop_action(&s->input, &action))
            aow_ui_ctx_action(&s->ui, &action);
        if (s->ui.clicked || s->ui.confirm || s->ui.cancel)
            finish_intro(s, true);
        else {
            if (!aow_ui_video_step(s->intro_video, dt, NULL)) {
                bool err = aow_ui_video_failed(s->intro_video);
                if (!err) drain_intro_audio(s);
                finish_intro(s, err);
            } else {
                if (first_step) {
                    aow_audio_set_paused(s->audio, true);
                    drain_intro_audio(s);
                } else {
                    drain_intro_audio(s);
                    if (!was_anchored) aow_audio_set_paused(s->audio, false);
                }
            }
        }
        s->ui.clicked = s->ui.touch_tap = s->ui.confirm = s->ui.cancel = false;
        if (s->quit_requested) s->running = false;
        ++s->frame_count;
        return s->running;
    }
    if (s->intro_music_pending && !aow_audio_pcm_has_audible(s->audio)) {
        aow_audio_clear_pcm(s->audio);
        s->intro_music_pending = false;
        aow_ui_session_sync_music_cue(s);
    }
    if (s->screen_fade > 0.0f) {
        s->screen_fade -= 0.08f;
        if (s->screen_fade < 0.0f) s->screen_fade = 0.0f;
    }
    aow_tick_clock_advance(&s->clock, now_ns);
    if (s->clock.accumulator_ns < s->clock.step_ns)
        aow_tick_clock_add_delta_ns(&s->clock, s->clock.step_ns);
    if (aow_tick_clock_consume(&s->clock)) {
        tick = ++s->sim_ticks;
        aow_input_set_tick(&s->input, tick);
        if (s->has_input_script) (void)aow_input_script_step(&s->input_script, &s->input, tick);
        if (s->has_replay) (void)aow_replay_play_tick(&s->replay, &s->input, tick);
        aow_input_update(&s->input, (float)s->clock.step_ns / 1000000000.0f, now_ns / 1000000U);
        aow_camera_step(&s->renderer.camera, (double)s->clock.step_ns / 1000000000.0);
    }
    while (aow_input_pop_action(&s->input, &action)) {
        switch (action.type) {
        case AOW_INPUT_ACTION_SCREENSHOT: s->capture_requested = true; break;
        case AOW_INPUT_ACTION_QUICKSAVE:
        case AOW_INPUT_ACTION_QUICKLOAD: {
            bool save = action.type == AOW_INPUT_ACTION_QUICKSAVE;
            bool ok = save ? aow_ui_session_quicksave(s) : aow_ui_session_quickload(s);
            snprintf(s->status, sizeof s->status, "%s", save ?
                     (ok ? "Game saved" : "Cannot save game") :
                     (ok ? "Game loaded" : "Cannot load saved game"));
            s->status_until_ms = aow_time_ms() + 3000;
            if (ok) aow_ui_session_play_ui_sfx(s, "Sfx/Int/Btn1.WAV");
            break;
        }
        case AOW_INPUT_ACTION_TOGGLE_MINIMAP: s->strategic.show_minimap = !s->strategic.show_minimap; break;
        case AOW_INPUT_ACTION_TOGGLE_LAYER:
            if (s->has_sim && s->sim.map.level_count > 0) {
                s->sim.map.viewed_layer = (uint8_t)((s->sim.map.viewed_layer + 1u) % s->sim.map.level_count);
                aow_ui_session_sync_music_cue(s);
            }
            break;
        case AOW_INPUT_ACTION_ZOOM_IN:
        case AOW_INPUT_ACTION_ZOOM_OUT: {
            aow_camera_t *cam = &s->renderer.camera;
            double x = action.x, y = action.y;
            if (!action.has_pos) {
                x = cam->viewport_x + cam->viewport_w * 0.5;
                y = cam->viewport_y + cam->viewport_h * 0.5;
            }
            aow_camera_zoom_at(cam, action.type == AOW_INPUT_ACTION_ZOOM_IN ?
                               cam->target_zoom * 1.2 : cam->target_zoom / 1.2, x, y, false);
            break;
        }
        case AOW_INPUT_ACTION_NEXT_UNIT:
        case AOW_INPUT_ACTION_GUARD:
        case AOW_INPUT_ACTION_WAIT:
        case AOW_INPUT_ACTION_END_TURN:
            if (s->screen == AOW_SCREEN_STRATEGIC && s->has_sim &&
                !s->strategic.pause_menu_open && !s->strategic.inspect_open) {
                if (s->strategic.req_count < 16)
                    s->strategic.req_queue[s->strategic.req_count++] =
                        action.type == AOW_INPUT_ACTION_NEXT_UNIT ? 1 :
                        action.type == AOW_INPUT_ACTION_GUARD ? 2 :
                        action.type == AOW_INPUT_ACTION_WAIT ? 3 : 4;
            }
            break;
        case AOW_INPUT_ACTION_ZOOM_SET: aow_camera_zoom_at(&s->renderer.camera, action.zoom, action.x, action.y, false); break;
        case AOW_INPUT_ACTION_PAN_DELTA: aow_camera_pan(&s->renderer.camera, action.dx, action.dy, false); break;
        case AOW_INPUT_ACTION_TOGGLE_RADIAL:
            if (s->input.radial.open) aow_input_cancel_radial(&s->input);
            else aow_input_open_radial(&s->input, action.source, action.seat_id, 0,
                (float)s->renderer.framebuffer.width * 0.5f,
                (float)s->renderer.framebuffer.height * 0.5f);
            break;
        case AOW_INPUT_ACTION_TOGGLE_CHEAT_SHEET: s->input.cheat_sheet_visible = !s->input.cheat_sheet_visible; break;
        case AOW_INPUT_ACTION_OPEN_SPELLBOOK: aow_ui_session_set_screen(s, AOW_SCREEN_SPELLBOOK); break;
        case AOW_INPUT_ACTION_OPEN_DIPLOMACY: aow_ui_session_set_screen(s, AOW_SCREEN_DIPLOMACY); break;
        default: break;
        }
        aow_ui_ctx_action(&s->ui, &action);
    }
    aow_ui_ctx_begin(&s->ui, &s->renderer, (int)s->options.display.ui_scale,
                     s->assets[AOW_UI_ASSET_FONT_NORMAL].loaded ? &s->assets[AOW_UI_ASSET_FONT_NORMAL].library : NULL);
    s->ui.genericb = s->assets[AOW_UI_ASSET_GENERICB].loaded ? &s->assets[AOW_UI_ASSET_GENERICB] : NULL;
    if (s->modal_message[0] && aow_ui_modal(&s->ui, s->modal_message)) s->modal_message[0] = '\0';
    else dispatch_update(s);
    aow_ui_ctx_end(&s->ui);
    if (s->quit_requested) s->running = false;
    ++s->frame_count;
    return s->running;
}

bool aow_ui_session_render(aow_ui_session_t *s)
{
    bool ok;
    if (!s) return false;
    aow_renderer_begin_frame(&s->renderer, (aow_color_t){0, 0, 0, 255});
    if (s->intro_active) {
        if (aow_ui_video_step(s->intro_video, 0.0, &s->renderer.framebuffer))
            return aow_renderer_end_frame(&s->renderer);
        bool err = aow_ui_video_failed(s->intro_video);
        if (!err) drain_intro_audio(s);
        finish_intro(s, err);
    }
    s->ui.drawing = true;
    s->ui.interactive = false;
    s->ui.item_count = 0;
    s->ui.font = s->assets[AOW_UI_ASSET_FONT_NORMAL].loaded ? &s->assets[AOW_UI_ASSET_FONT_NORMAL].library : NULL;
    dispatch_render(s);
    if (s->modal_message[0]) (void)aow_ui_modal(&s->ui, s->modal_message);
    else aow_ui_draw_tooltip(&s->ui);
    if (s->screen_fade > 0.01f)
        aow_renderer_fill_rect(&s->renderer,
            (aow_rect_t){0, 0, (int)s->renderer.framebuffer.width, (int)s->renderer.framebuffer.height},
            (aow_color_t){0, 0, 0, (uint8_t)(s->screen_fade * 255.0f)});
    ok = aow_renderer_end_frame(&s->renderer);
    if (s->capture_requested) {
        s->capture_requested = false;
        (void)aow_ui_session_capture_f12(s);
    }
    if (s->config.capture_internal_enabled && !s->capture_internal_done &&
        s->frame_count >= s->config.capture_internal_frame)
        s->capture_internal_done = aow_renderer_capture_internal(&s->renderer,
            s->config.capture_internal_path, s->frame_count);
    return ok;
}

static int checkpoint_order(const void *left, const void *right)
{
    const aow_replay_checkpoint_t *a = left, *b = right;
    return (a->tick > b->tick) - (a->tick < b->tick);
}

int aow_ui_session_run_loop(aow_ui_session_t *s)
{
    SDL_Event event;
    size_t checkpoint = 0;
    if (!s) return 1;
    if (s->replay.checkpoint_count > 1)
        qsort(s->replay.checkpoints, s->replay.checkpoint_count,
              sizeof(*s->replay.checkpoints), checkpoint_order);
    const bool automated = s->config.capture_internal_enabled || s->has_input_script || s->has_replay;
    const bool batch = s->config.headless && (automated || (!s->lan_host && !s->lan_client));
    do {
        while (checkpoint < s->replay.checkpoint_count &&
               s->replay.checkpoints[checkpoint].tick <= s->sim_ticks) {
            const aow_replay_checkpoint_t *expected = &s->replay.checkpoints[checkpoint++];
            uint64_t hash = s->has_sim ? aow_sim_hash_fnv64(&s->sim) : 0;
            if (hash != expected->expected_hash) {
                aow_logf(AOW_LOG_ERROR, "replay",
                         "Tick %" PRIu64 " expected %016" PRIx64 ", got %016" PRIx64,
                         expected->tick, expected->expected_hash, hash);
                return 1;
            }
        }
        const bool finished = (!s->config.capture_internal_enabled || s->capture_internal_done) &&
            (!s->has_input_script || aow_input_script_is_done(&s->input_script)) &&
            s->replay.next_frame == s->replay.frame_count && checkpoint == s->replay.checkpoint_count;
        if (batch && s->renderer.telemetry.frame_count && finished) return 0;
        if (!s->running) return batch && !finished ? 1 : 0;

        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) s->quit_requested = true;
            if (s->intro_active && (event.type == SDL_KEYDOWN ||
                                    event.type == SDL_MOUSEBUTTONDOWN)) {
                finish_intro(s, true);
                continue;
            }
            if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_RESIZED) {
                aow_renderer_resize(&s->renderer, (uint32_t)event.window.data1, (uint32_t)event.window.data2);
                aow_input_set_viewport(&s->input, event.window.data1, event.window.data2);
            }
            aow_ui_ctx_event(&s->ui, &event);
            (void)aow_input_handle_sdl_event(&s->input, &event);
        }
        if (s->config.capture_internal_enabled && !s->frame_count &&
            s->config.capture_internal_frame == 0 && !s->capture_internal_done) {
            if (!aow_ui_session_render(s) || !s->capture_internal_done) return 1;
            if (batch && !s->has_input_script && !s->has_replay) return 0;
        }
        uint64_t now = batch ? s->clock.last_time_ns + s->clock.step_ns : aow_time_ns();
        (void)aow_ui_session_step_frame(s, now);
        if (!aow_ui_session_render(s)) return 1;
        if (s->config.capture_internal_enabled && !s->capture_internal_done &&
            s->frame_count >= s->config.capture_internal_frame) {
            aow_logf(AOW_LOG_ERROR, "render", "Unable to write %s", s->config.capture_internal_path);
            return 1;
        }
        if (s->config.headless && s->config.join_endpoint &&
            aow_lan_client_state(s->lan_client) == AOW_LAN_DISCONNECTED) return 1;
        if (!batch) aow_sleep_ms(1);
    } while (true);
}

void aow_ui_session_destroy(aow_ui_session_t *s)
{
    size_t i;
    if (!s) return;
    s->running = false;
    aow_ui_video_close(s->intro_video);
    aow_free(s->intro_data);
    if (s->audio) {
        for (i = 0; i < ui_sfx_count; ++i) {
            if (ui_sfx_cache[i]) {
                aow_audio_stop_sfx_buffer(s->audio, ui_sfx_cache[i]);
                aow_sfx_destroy(ui_sfx_cache[i]);
            }
            aow_free(ui_sfx_paths[i]);
            ui_sfx_cache[i] = NULL;
            ui_sfx_paths[i] = NULL;
        }
    }
    ui_sfx_count = 0;
    aow_ui_screens_free(s);
    aow_ui_strategic_free(s);
    aow_free(s->tactical.hover_path);
    aow_free(s->tactical.hover_path_cost);
    s->tactical.hover_path = NULL;
    s->tactical.hover_path_cost = NULL;
    s->tactical.hover_path_cap = s->tactical.hover_path_len = 0;
    aow_ui_tactical_free(s);
    if (s->has_sim) aow_sim_free(&s->sim);
    aow_campaign_free(&s->campaign.campaign);
    aow_free(s->campaign.filename);
    aow_free(s->campaign.selected_heroes);
    aow_free(s->campaign.selected_items);
    if (s->editor_initialized) aow_editor_free(&s->editor);
    if (s->has_input_script) aow_input_script_free(&s->input_script);
    if (s->has_replay) aow_replay_free(&s->replay);
    aow_ui_assets_free(s);
    if (s->audio) aow_audio_destroy(s->audio);
    aow_hex_renderer_destroy(&s->hex_renderer);
    aow_renderer_shutdown(&s->renderer);
    aow_input_destroy(&s->input);
    if (s->has_rules) aow_ruleset_free(&s->rules);
    if (s->owns_vfs) aow_vfs_destroy(s->vfs);
    aow_options_free(&s->options);
    memset(s, 0, sizeof(*s));
}

static aow_sim_pos_t strategic_start(const aow_sim_t *sim)
{
    uint32_t leader = AOW_SIM_NO_ID;
    for (size_t i = 0; i < sim->player_count; ++i)
        if (sim->players[i].id == sim->active_player) {
            leader = sim->players[i].leader_unit_id;
            break;
        }

    for (int pass = 0; pass < 2; ++pass) {
        const bool surface_only = pass == 0;
        const aow_sim_stack_t *first = NULL;
        for (size_t i = 0; i < sim->stack_count; ++i) {
            const aow_sim_stack_t *stack = &sim->stacks[i];
            if (stack->owner != sim->active_player ||
                (surface_only && stack->level != AOW_LAYER_SURFACE)) continue;
            if (!first) first = stack;
            for (size_t j = 0; j < stack->unit_count; ++j) {
                const aow_sim_unit_t *unit = &sim->units[stack->unit_indices[j]];
                if (unit->id == leader || unit->is_leader)
                    return (aow_sim_pos_t){stack->x, stack->y, stack->level};
            }
        }
        if (first) return (aow_sim_pos_t){first->x, first->y, first->level};
        for (size_t i = 0; i < sim->city_count; ++i) {
            const aow_sim_city_t *city = &sim->cities[i];
            if (city->owner == sim->active_player && city->kind == AOW_STRUCTURE_CITY &&
                !city->razed && (!surface_only || city->level == AOW_LAYER_SURFACE))
                return (aow_sim_pos_t){city->x, city->y, city->level};
        }
    }
    return (aow_sim_pos_t){sim->map.map_width / 2, sim->map.map_height / 2, AOW_LAYER_SURFACE};
}

static bool begin_map_session(aow_ui_session_t *s, aow_map_t *map)
{
    char *udir, *dir;
    if (!s || !map || !s->has_rules) return false;
    if (s->has_sim) { aow_sim_free(&s->sim); s->has_sim = false; }
    if (!aow_sim_init_from_map(&s->sim, map, &s->rules, s->rmg_config.seed,
                               s->options.gameplay.vanilla_rules)) return false;
    if (s->leader_custom.enabled && s->sim.player_count) {
        const aow_ui_leader_custom_t *lc = &s->leader_custom;
        aow_sim_player_t *p = NULL;
        for (size_t i = 0; i < s->sim.player_count; ++i) {
            if (!s->sim.players[i].is_ai && !s->sim.players[i].is_independent) {
                p = &s->sim.players[i];
                break;
            }
        }
        if (!p) p = &s->sim.players[0];
        if (lc->name[0]) {
            char *cname = aow_strdup(lc->name);
            if (cname) { aow_free(p->name); p->name = cname; }
        }
        if (s->rules.race_count && lc->race_index >= 0 && (size_t)lc->race_index < s->rules.race_count)
            p->race_id = s->rules.races[lc->race_index].resource.id;
        if (lc->alignment >= 0 && lc->alignment < 6)
            p->alignment = (aow_alignment_t)lc->alignment;
        for (size_t i = 0; i < s->sim.hero_count; ++i) {
            if (s->sim.heroes[i].unit_id != p->leader_unit_id) continue;
            uint8_t count = 0;
            for (int k = 0; k < 3; ++k) {
                uint8_t sp = (uint8_t)(lc->spheres[k] % 7);
                bool dup = false;
                for (uint8_t m = 0; m < count; ++m)
                    if (s->sim.heroes[i].spell_spheres[m] == sp) dup = true;
                if (!dup && count < 8) s->sim.heroes[i].spell_spheres[count++] = sp;
            }
            s->sim.heroes[i].sphere_count = count;
            break;
        }
    }
    s->strategic.terrain_baked = false;
    s->strategic.stack_id = AOW_SIM_NO_ID;
    s->strategic.split_stack_id = AOW_SIM_NO_ID;
    s->strategic.split_mask = 0;
    s->hof_recorded = false;
    s->sim.turn = 1;
    for (size_t i = 0; i < s->sim.player_count; ++i) {
        aow_sim_player_t *p = &s->sim.players[i];
        if (p->alive && !p->is_independent && p->mana == 0 && p->leader_alive && p->power_income > 0)
            p->mana = p->power_income;
    }
    s->has_sim = true;
    udir = aow_user_data_dir(s->config.user_dir);
    dir = aow_vfs_mod_save_dir(s->vfs, udir);
    aow_free(udir);
    if (dir) {
        if (aow_mkdir_p(dir)) {
            aow_free(s->sim.autosave_dir);
            s->sim.autosave_dir = dir;
        }
        else aow_free(dir);
    }
    const aow_sim_pos_t start = strategic_start(&s->sim);
    s->sim.map.viewed_layer = (uint8_t)start.level;
    s->strategic.map.active_layer = (aow_hex_layer_t)start.level;
    aow_camera_t *camera = &s->renderer.camera;
    int w = (int)s->renderer.framebuffer.width, h = (int)s->renderer.framebuffer.height;
    if (!w) w = s->config.width ? (int)s->config.width : 800;
    if (!h) h = s->config.height ? (int)s->config.height : 600;
    int map_w = (w > 214 + 64 ? w - 214 : w) - 12;
    int map_h = (h > 48 + 64 ? h - 48 : h) - 12;
    aow_camera_set_viewport(camera, (aow_rect_t){6, 6, map_w, map_h});
    double auto_zoom = fmin((double)map_w / 426.0, (double)map_h / 432.0);
    auto_zoom = fmin(2.0, fmax(1.0, auto_zoom));
    aow_camera_zoom_at(camera, auto_zoom, 6.0, 6.0, true);
    double x, y;
    aow_camera_hex_to_world(camera, start.x, start.y, &x, &y);
    aow_camera_pan_to(camera, x - map_w / (2 * camera->zoom),
                      y - map_h / (2 * camera->zoom), true);
    (void)aow_ui_session_autosave(s);
    (void)aow_ui_strategic_sync_map(s);
    aow_ui_session_set_screen(s, AOW_SCREEN_STRATEGIC);
    return true;
}

bool aow_ui_session_start_rmg(aow_ui_session_t *s)
{
    aow_map_t map = {0};
    bool ok;
    if (!s || !aow_rmg_generate(&s->rmg_config, &s->rules, &map, &s->rmg.stats)) return false;
    ok = begin_map_session(s, &map);
    aow_map_free(&map);
    return ok;
}

static bool start_scenario_vfs_exact(aow_ui_session_t *s, const char *path, bool *found)
{
    uint8_t *data = NULL;
    size_t size = 0;
    aow_map_t map = {0};
    bool ok;
    if (found) *found = false;
    if (!aow_vfs_read_file(s->vfs, path, SIZE_MAX, &data, &size, NULL)) return false;
    if (found) *found = true;
    ok = aow_map_load_hsm_memory(data, size, &map);
    aow_free(data);
    if (ok) ok = begin_map_session(s, &map);
    aow_map_free(&map);
    return ok;
}

bool aow_ui_session_start_scenario_vfs(aow_ui_session_t *s, const char *path)
{
    static const char *prefixes[] = {"Scenario/Custom/", "Scenario/Campaign/"};
    bool found = false;
    bool ok;
    if (!s || !path) return false;
    ok = start_scenario_vfs_exact(s, path, &found);
    if (ok || found) return ok;
    if (!found && !strchr(path, '/') && !strchr(path, '\\')) {
        for (size_t i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); ++i) {
            char *candidate = aow_path_join(prefixes[i], path);
            ok = candidate && start_scenario_vfs_exact(s, candidate, &found);
            aow_free(candidate);
            if (ok || found) break;
        }
    }
    return ok;
}

bool aow_ui_session_start_scenario_file(aow_ui_session_t *s, const char *path)
{
    aow_map_t map = {0};
    bool ok = s && aow_map_load_hsm(path, &map) && begin_map_session(s, &map);
    aow_map_free(&map);
    return ok;
}

static bool copy_campaign_session(aow_campaign_session_t *dst, const aow_campaign_session_t *src)
{
    if (!dst || !src || !src->active) return false;
    if (!aow_campaign_session_init(dst, &src->campaign)) return false;
    if (src->filename) {
        dst->filename = aow_strdup(src->filename);
        if (!dst->filename) return false;
    }
    dst->transfer_points = src->transfer_points;
    dst->transfer_points_spent = src->transfer_points_spent;
    if (src->selected_hero_count && src->selected_heroes) {
        dst->selected_heroes = aow_malloc(src->selected_hero_count * sizeof(*dst->selected_heroes));
        if (!dst->selected_heroes) return false;
        memcpy(dst->selected_heroes, src->selected_heroes,
               src->selected_hero_count * sizeof(*dst->selected_heroes));
        dst->selected_hero_count = src->selected_hero_count;
    }
    if (src->selected_item_count && src->selected_items) {
        dst->selected_items = aow_malloc(src->selected_item_count * sizeof(*dst->selected_items));
        if (!dst->selected_items) return false;
        memcpy(dst->selected_items, src->selected_items,
               src->selected_item_count * sizeof(*dst->selected_items));
        dst->selected_item_count = src->selected_item_count;
    }
    return true;
}

bool aow_ui_session_sync_campaign_to_sim(aow_ui_session_t *s)
{
    if (!s || !s->has_sim || !s->campaign.active) return false;
    return copy_campaign_session(&s->sim.campaign, &s->campaign);
}

bool aow_ui_session_sync_campaign_from_sim(aow_ui_session_t *s)
{
    if (!s || !s->has_sim || !s->sim.campaign.active) return false;
    if (!copy_campaign_session(&s->campaign, &s->sim.campaign)) return false;
    const aow_campaign_t *sc = &s->sim.campaign.campaign;
    for (int i = 0; i < 2; ++i) {
        aow_ui_campaign_entry_t *e = &s->campaign_ui.entries[i];
        if (!e->loaded || !e->path || !s->sim.campaign.filename) continue;
        if (strcasecmp(e->path, s->sim.campaign.filename) != 0) continue;
        int32_t *visited = NULL;
        uint8_t *outcomes = NULL;
        if (sc->visited_count && sc->visited_node_ids) {
            visited = aow_malloc(sc->visited_count * sizeof(*visited));
            if (visited) memcpy(visited, sc->visited_node_ids, sc->visited_count * sizeof(*visited));
        }
        if (sc->outcome_count && sc->scenario_outcomes) {
            outcomes = aow_malloc(sc->outcome_count);
            if (outcomes) memcpy(outcomes, sc->scenario_outcomes, sc->outcome_count);
        }
        if ((!sc->visited_count || visited) && (!sc->outcome_count || outcomes)) {
            aow_free(e->data.visited_node_ids);
            aow_free(e->data.scenario_outcomes);
            e->data.visited_node_ids = visited;
            e->data.visited_count = sc->visited_count;
            e->data.scenario_outcomes = outcomes;
            e->data.outcome_count = sc->outcome_count;
            e->data.current_node_id = sc->current_node_id;
            e->data.is_finished = sc->is_finished;
        } else {
            aow_free(visited);
            aow_free(outcomes);
        }
    }
    return true;
}

bool aow_ui_session_start_campaign(aow_ui_session_t *s, const char *path)
{
    uint8_t *data = NULL;
    size_t size = 0;
    aow_campaign_t campaign = {0};
    bool ok;
    if (!s || !path) return false;
    if (!strcasecmp(path, "keepers")) path = "Scenario/Campaign/Keepers.CAM";
    else if (!strcasecmp(path, "storm")) path = "Scenario/Campaign/Storm.CAM";
    if (!aow_vfs_read_file(s->vfs, path, SIZE_MAX, &data, &size, NULL)) return false;
    ok = aow_campaign_load_cam_memory(data, size, &campaign);
    aow_free(data);
    if (ok) {
        aow_campaign_free(&s->campaign.campaign);
        aow_free(s->campaign.filename);
        aow_free(s->campaign.selected_heroes);
        aow_free(s->campaign.selected_items);
        s->campaign = (aow_campaign_session_t){0};
        ok = aow_campaign_session_init(&s->campaign, &campaign);
        if (ok) {
            s->campaign.filename = aow_strdup(path);
            ok = false;
            const aow_campaign_node_t *node = aow_campaign_find_node(&s->campaign.campaign,
                s->campaign.campaign.starting_node_id);
            static const char *prefixes[] = {"", "Scenario/Campaign/", "Campaign/", "Scenario/"};
            size_t max_nodes = s->campaign.campaign.node_count;
            int32_t *visited = max_nodes ? aow_calloc(max_nodes, sizeof *visited) : NULL;
            const aow_campaign_node_t **queue = max_nodes ? aow_calloc(max_nodes, sizeof *queue) : NULL;
            if (max_nodes && (!visited || !queue)) {
                aow_free(queue);
                aow_free(visited);
                aow_campaign_free(&campaign);
                return false;
            }
            size_t head = 0, tail = 0, visited_count = 0;
            if (node && max_nodes) {
                queue[tail++] = node;
                visited[visited_count++] = node->node_id;
            }
            const char *slash = strrchr(path, '/'), *backslash = strrchr(path, '\\');
            const char *separator = slash;
            char *cam_dir = NULL;
            if (!separator || (backslash && backslash > separator)) separator = backslash;
            if (separator) {
                size_t len = (size_t)(separator - path);
                if (len == 0) len = 1;
                cam_dir = aow_malloc(len + 1);
                if (cam_dir) {
                    memcpy(cam_dir, path, len);
                    cam_dir[len] = '\0';
                }
            }
            while (head < tail) {
                const aow_campaign_node_t *cur = queue[head++];
                if (cur->scenario_filename && *cur->scenario_filename) {
                    if (cam_dir) {
                        char *candidate = aow_path_join(cam_dir, cur->scenario_filename);
                        if (candidate) ok = start_scenario_vfs_exact(s, candidate, NULL);
                        aow_free(candidate);
                    }
                    for (size_t i = 0; !ok && i < sizeof(prefixes) / sizeof(prefixes[0]); ++i) {
                        char *candidate = aow_path_join(prefixes[i], cur->scenario_filename);
                        if (candidate) ok = start_scenario_vfs_exact(s, candidate, NULL);
                        aow_free(candidate);
                    }
                    if (ok) {
                        s->campaign.campaign.current_node_id = cur->node_id;
                        break;
                    }
                }
                for (size_t n = 0; n <= cur->branch_count; ++n) {
                    int32_t id = n == 0 ? cur->next_on_victory : cur->branch_targets[n - 1];
                    bool revisited = false;
                    if (id <= 0) continue;
                    for (size_t j = 0; j < visited_count; ++j) if (visited[j] == id) { revisited = true; break; }
                    if (revisited) continue;
                    const aow_campaign_node_t *cand = aow_campaign_find_node(&s->campaign.campaign, id);
                    if (cand && visited_count < max_nodes && tail < max_nodes) {
                        visited[visited_count++] = cand->node_id;
                        queue[tail++] = cand;
                    }
                }
            }
            aow_free(cam_dir);
            aow_free(queue);
            aow_free(visited);
        }
    }
    if (ok && s->has_sim) (void)aow_ui_session_sync_campaign_to_sim(s);
    aow_campaign_free(&campaign);
    return ok;
}

static bool valid_save_name(const char *name)
{
    if (!name || !name[0] || name[0] == '.' || strstr(name, "..")) return false;
    for (const char *p = name; *p; ++p) {
        unsigned char c = (unsigned char)*p;
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
        if (!ok) return false;
    }
    return true;
}

bool aow_ui_session_save_slot(aow_ui_session_t *s, const char *name)
{
    aow_save_t save = {0};
    char *dir, *path, filename[64];
    bool ok;
    if (!s || !s->has_sim || !valid_save_name(name)) return false;
    size_t len = strlen(name);
    if (len >= 4 && strcasecmp(name + len - 4, ".sav") == 0)
        snprintf(filename, sizeof filename, "%s", name);
    else if (snprintf(filename, sizeof filename, "%s.sav", name) >= (int)sizeof filename)
        return false;
    if (!aow_sim_export_save(&s->sim, &save)) return false;
    {
        char *udir = aow_user_data_dir(s->config.user_dir);
        dir = aow_vfs_mod_save_dir(s->vfs, udir);
        aow_free(udir);
    }
    path = dir ? aow_path_join(dir, filename) : NULL;
    ok = path && aow_mkdir_p(dir) && aow_save_save_sav(path, &save);
    aow_free(path); aow_free(dir); aow_save_free(&save);
    return ok;
}

bool aow_ui_session_load_file(aow_ui_session_t *s, const char *filename)
{
    char *dir, *path;
    aow_save_t save = {0};
    bool ok;
    if (!s || !s->has_rules || !valid_save_name(filename)) return false;
    {
        char *udir = aow_user_data_dir(s->config.user_dir);
        dir = aow_vfs_mod_save_dir(s->vfs, udir);
        aow_free(udir);
    }
    path = dir ? aow_path_join(dir, filename) : NULL;
    ok = path && aow_save_load_sav(path, &save);
    if (ok) {
        if (s->has_sim) aow_sim_free(&s->sim);
        ok = aow_sim_import_save(&s->sim, &save, &s->rules, s->options.gameplay.vanilla_rules);
        s->has_sim = ok;
        if (ok) {
            s->strategic.terrain_baked = false;
            (void)aow_ui_strategic_sync_map(s);
            aow_ui_session_set_screen(s, AOW_SCREEN_STRATEGIC);
        }
    }
    aow_save_free(&save); aow_free(path); aow_free(dir);
    return ok;
}

static int hof_cmp(const void *a, const void *b)
{
    const aow_ui_hof_entry_t *ea = a, *eb = b;
    if (eb->score != ea->score) return (eb->score > ea->score) - (eb->score < ea->score);
    return (ea->turns > eb->turns) - (ea->turns < eb->turns);
}

static void hof_sanitize(char *dst, size_t cap, const char *src, const char *fallback)
{
    const char *p = (src && *src) ? src : fallback;
    size_t n = 0;
    while (p[n] && n + 1 < cap) {
        char ch = p[n];
        dst[n] = (ch == '\t' || ch == '\r' || ch == '\n') ? ' ' : ch;
        ++n;
    }
    dst[n] = '\0';
}

size_t aow_ui_hof_load(const char *user_dir, aow_ui_hof_entry_t *out, size_t max_entries)
{
    if (!out || !max_entries) return 0;
    char *udir = aow_user_data_dir(user_dir);
    char *path = udir ? aow_path_join(udir, "hall_of_fame.txt") : NULL;
    aow_free(udir);
    if (!path) return 0;
    FILE *fp = fopen(path, "r");
    aow_free(path);
    if (!fp) return 0;
    size_t count = 0;
    char line[256];
    while (count < max_entries && fgets(line, sizeof line, fp)) {
        aow_ui_hof_entry_t e = {0};
        char *t1 = strchr(line, '\t');
        if (!t1) continue;
        *t1++ = '\0';
        char *t2 = strchr(t1, '\t');
        if (!t2) continue;
        *t2++ = '\0';
        char *t3 = strchr(t2, '\t');
        if (!t3) continue;
        *t3++ = '\0';
        hof_sanitize(e.winner, sizeof e.winner, line, "Unknown");
        hof_sanitize(e.map_name, sizeof e.map_name, t1, "Scenario");
        e.score = (int32_t)strtol(t2, NULL, 10);
        e.turns = (uint32_t)strtoul(t3, NULL, 10);
        out[count++] = e;
    }
    fclose(fp);
    if (count > 1) qsort(out, count, sizeof *out, hof_cmp);
    return count;
}

bool aow_ui_hof_record(const char *user_dir, const char *winner, const char *map_name,
                       int32_t score, uint32_t turns)
{
    aow_ui_hof_entry_t entries[21];
    size_t count = aow_ui_hof_load(user_dir, entries, 20);
    aow_ui_hof_entry_t ne = {0};
    hof_sanitize(ne.winner, sizeof ne.winner, winner, "Unknown");
    hof_sanitize(ne.map_name, sizeof ne.map_name, map_name, "Scenario");
    ne.score = score;
    ne.turns = turns;
    entries[count++] = ne;
    qsort(entries, count, sizeof *entries, hof_cmp);
    if (count > 20) count = 20;
    char *udir = aow_user_data_dir(user_dir);
    if (!udir || !aow_mkdir_p(udir)) { aow_free(udir); return false; }
    char *path = aow_path_join(udir, "hall_of_fame.txt");
    aow_free(udir);
    if (!path) return false;
    FILE *fp = fopen(path, "w");
    aow_free(path);
    if (!fp) return false;
    for (size_t i = 0; i < count; ++i)
        fprintf(fp, "%s\t%s\t%" PRId32 "\t%" PRIu32 "\n",
                entries[i].winner, entries[i].map_name, entries[i].score, entries[i].turns);
    return fclose(fp) == 0;
}

bool aow_ui_session_delete_save(aow_ui_session_t *s, const char *filename)
{
    char *dir, *path;
    bool ok;
    if (!s || !valid_save_name(filename)) return false;
    {
        char *udir = aow_user_data_dir(s->config.user_dir);
        dir = aow_vfs_mod_save_dir(s->vfs, udir);
        aow_free(udir);
    }
    path = dir ? aow_path_join(dir, filename) : NULL;
    ok = path && remove(path) == 0;
    aow_free(path); aow_free(dir);
    return ok;
}

bool aow_ui_session_quicksave(aow_ui_session_t *s)
{
    return aow_ui_session_save_slot(s, "quicksave.sav");
}

bool aow_ui_session_quickload(aow_ui_session_t *s)
{
    return aow_ui_session_load_file(s, "quicksave.sav");
}

bool aow_ui_session_autosave(aow_ui_session_t *s)
{
    return s && s->has_sim && aow_sim_trigger_autosave(&s->sim);
}

bool aow_ui_session_capture_f12(aow_ui_session_t *s)
{
    if (!s) return false;
    return aow_renderer_capture_f12(&s->renderer, s->screenshot_path, sizeof(s->screenshot_path));
}

void aow_ui_session_play_ui_sfx(aow_ui_session_t *s, const char *path)
{
    size_t i;
    aow_sfx_t *sfx;
    aow_sfx_play_params_t params = {.volume = 1.0f, .pan = 0.0f, .pitch = 1.0f, .loop = false};
    if (!s || !s->audio || !path) return;
    for (i = 0; i < ui_sfx_count; ++i) if (strcasecmp(ui_sfx_paths[i], path) == 0) {
        (void)aow_audio_play_sfx(s->audio, ui_sfx_cache[i], &params);
        return;
    }
    if (ui_sfx_count >= sizeof(ui_sfx_cache) / sizeof(ui_sfx_cache[0])) return;
    sfx = aow_sfx_load_wav_vfs(s->vfs, path);
    if (!sfx) return;
    ui_sfx_paths[ui_sfx_count] = aow_strdup(path);
    if (!ui_sfx_paths[ui_sfx_count]) { aow_sfx_destroy(sfx); return; }
    ui_sfx_cache[ui_sfx_count++] = sfx;
    (void)aow_audio_play_sfx(s->audio, sfx, &params);
}
