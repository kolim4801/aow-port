/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "input/aow_input.h"
#include "platform/aow_platform.h"
#include <SDL.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s:%d: %s failed\n", __func__, __LINE__, #expr); \
    goto cleanup; \
} } while (0)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define ACT(name) AOW_INPUT_ACTION_##name
#define BTN(name) AOW_CONTROLLER_BUTTON_##name
#define MODE(name) AOW_INPUT_MODE_##name
#define NEAR(a, b) (fabsf((a) - (b)) < 0.0001f)

static void init(aow_input_ctx_t *ctx)
{
    aow_input_init(ctx);
    aow_input_set_viewport(ctx, 800, 600);
    aow_input_set_mode(ctx, MODE(STRATEGIC));
}

static bool take(aow_input_ctx_t *ctx, aow_input_action_type_t type,
                 aow_input_source_t source, uint32_t seat, aow_input_action_t *out)
{
    aow_input_action_t a;
    if (!aow_input_pop_action(ctx, &a)) return false;
    if (out) *out = a;
    return a.type == type && a.source == source && a.seat_id == seat && a.mode == ctx->mode;
}

static bool key(aow_input_ctx_t *ctx, SDL_Keycode code, bool down)
{
    SDL_Event e = {.key = {.type = down ? SDL_KEYDOWN : SDL_KEYUP, .keysym.sym = code}};
    return aow_input_handle_sdl_event(ctx, &e);
}

static bool motion(aow_input_ctx_t *ctx, int x, int y)
{
    SDL_Event e = {.motion = {.type = SDL_MOUSEMOTION, .x = x, .y = y}};
    return aow_input_handle_sdl_event(ctx, &e);
}

static bool test_kbm_actions_and_modes(void)
{
    bool ok = false;
    aow_input_ctx_t c;
    init(&c);
    aow_input_action_t a;
    const SDL_Keycode arrows[] = {SDLK_UP, SDLK_DOWN, SDLK_LEFT, SDLK_RIGHT};
    const int dx[] = {0, 0, -1, 1}, dy[] = {-1, 1, 0, 0};
    const aow_input_action_type_t nav[] = {ACT(NAV_UP), ACT(NAV_DOWN), ACT(NAV_LEFT), ACT(NAV_RIGHT)};
    for (int i = 0; i < MODE(COUNT); ++i) {
        const aow_input_mode_t mode = (aow_input_mode_t)i;
        const bool camera = mode == MODE(STRATEGIC) || mode == MODE(TACTICAL) || mode == MODE(EDITOR);
        aow_input_set_mode(&c, mode);
        CHECK(c.mode == mode && aow_input_is_camera_mode(mode) == camera);
        for (size_t j = 0; j < COUNT(arrows); ++j) {
            CHECK(key(&c, arrows[j], true));
            aow_input_update(&c, 0.01f, 0);
            CHECK(c.pan_x == (camera ? dx[j] * c.edge_scroll_speed : 0));
            CHECK(c.pan_y == (camera ? dy[j] * c.edge_scroll_speed : 0));
            if (!camera) CHECK(take(&c, nav[j], AOW_INPUT_SOURCE_KBM, 0, NULL));
            CHECK(!aow_input_pending_count(&c));
            CHECK(key(&c, arrows[j], false));
        }
        if (mode == MODE(STRATEGIC) || mode == MODE(MENU) || mode == MODE(TACTICAL)) {
            for (int j = 0; j < 2; ++j) {
                CHECK(key(&c, j ? SDLK_SPACE : SDLK_RETURN, true));
                CHECK(take(&c, mode == MODE(STRATEGIC) ? ACT(END_TURN) : ACT(CONFIRM),
                           AOW_INPUT_SOURCE_KBM, 0, NULL));
            }
        }
    }
    aow_input_set_mode(&c, MODE(STRATEGIC));
    SDL_Event e = {.button = {.type = SDL_MOUSEBUTTONDOWN, .button = SDL_BUTTON_LEFT,
                              .x = 400, .y = 300}};
    CHECK(aow_input_handle_sdl_event(&c, &e));
    CHECK(take(&c, ACT(SELECT_OR_MOVE), AOW_INPUT_SOURCE_KBM, 0, &a) && a.x == 400 && a.y == 300);
    e.button.button = SDL_BUTTON_RIGHT;
    CHECK(aow_input_handle_sdl_event(&c, &e));
    CHECK(take(&c, ACT(INSPECT_OR_CONTEXT), AOW_INPUT_SOURCE_KBM, 0, &a) && a.x == 400 && a.y == 300);
    e.button.button = SDL_BUTTON_MIDDLE;
    CHECK(aow_input_handle_sdl_event(&c, &e) && c.radial.open);
    CHECK(c.radial.center_deadzone == 24.0f);
    CHECK(motion(&c, 400, 200) && c.radial.highlighted == 0);
    e.button.type = SDL_MOUSEBUTTONUP;
    e.button.y = 200;
    CHECK(aow_input_handle_sdl_event(&c, &e) && !c.radial.open);
    CHECK(take(&c, ACT(GUARD), AOW_INPUT_SOURCE_RADIAL, 0, NULL));
    e.button.type = SDL_MOUSEBUTTONDOWN;
    CHECK(aow_input_handle_sdl_event(&c, &e));
    c.cheat_sheet_visible = true;
    CHECK(key(&c, SDLK_ESCAPE, true) && !c.radial.open && c.cheat_sheet_visible);
    CHECK(key(&c, SDLK_ESCAPE, true) && !c.cheat_sheet_visible && !c.action_count);

    static const struct { SDL_Keycode code; aow_input_action_type_t type; } shortcuts[] = {
        {SDLK_TAB, ACT(NEXT_UNIT)}, {SDLK_n, ACT(NEXT_UNIT)}, {SDLK_g, ACT(GUARD)},
        {SDLK_c, ACT(CAST_SPELL)}, {SDLK_m, ACT(TOGGLE_MINIMAP)}, {SDLK_F12, ACT(SCREENSHOT)},
        {SDLK_F5, ACT(QUICKSAVE)}, {SDLK_F9, ACT(QUICKLOAD)}, {SDLK_ESCAPE, ACT(CANCEL_OR_MENU)}
    };
    for (size_t i = 0; i < COUNT(shortcuts); ++i) {
        CHECK(key(&c, shortcuts[i].code, true));
        CHECK(take(&c, shortcuts[i].type, AOW_INPUT_SOURCE_KBM, 0, NULL));
    }
    CHECK(c.current_layer == 0);
    for (int i = 1; i <= 3; ++i) {
        CHECK(key(&c, SDLK_u, true));
        CHECK(take(&c, ACT(TOGGLE_LAYER), AOW_INPUT_SOURCE_KBM, 0, &a));
        CHECK(a.layer == i % 3 && c.current_layer == a.layer);
    }
    const SDL_Keycode wasd[] = {SDLK_w, SDLK_s, SDLK_a, SDLK_d};
    const aow_input_action_type_t orders[] = {ACT(WAIT), ACT(OPEN_SPELLBOOK), ACT(NONE), ACT(OPEN_DIPLOMACY)};
    for (size_t i = 0; i < COUNT(wasd); ++i) {
        CHECK(key(&c, wasd[i], true));
        if (orders[i]) CHECK(take(&c, orders[i], AOW_INPUT_SOURCE_KBM, 0, NULL));
        aow_input_update(&c, 0.1f, 1);
        CHECK(!c.action_count && c.pan_x == dx[i] * c.edge_scroll_speed && c.pan_y == dy[i] * c.edge_scroll_speed);
        CHECK(key(&c, wasd[i], false));
        aow_input_update(&c, 0.1f, 2);
        CHECK(!c.pan_x && !c.pan_y);
    }
    CHECK(key(&c, SDLK_PLUS, true) && c.zoom > 1);
    CHECK(take(&c, ACT(ZOOM_IN), AOW_INPUT_SOURCE_KBM, 0, &a) && a.zoom == c.zoom);
    CHECK(key(&c, SDLK_MINUS, true) && NEAR(c.zoom, 1.0f));
    CHECK(take(&c, ACT(ZOOM_OUT), AOW_INPUT_SOURCE_KBM, 0, &a) && a.zoom == c.zoom);
    e = (SDL_Event){.wheel = {.type = SDL_MOUSEWHEEL, .y = 100}};
    for (int i = 0; i < 2; ++i) {
        CHECK(aow_input_handle_sdl_event(&c, &e));
        CHECK(take(&c, ACT(ZOOM_SET), AOW_INPUT_SOURCE_KBM, 0, &a));
        CHECK(c.zoom == (i ? 0.5f : 4.0f) && a.zoom == c.zoom);
        e.wheel.y = -100;
    }
    c.edge_scroll_margin_px = 32;
    c.edge_scroll_speed = 237;
    for (size_t i = 0; i < 4; ++i) {
        CHECK(motion(&c, 400 + dx[i] * 375, 300 + dy[i] * 275));
        aow_input_update(&c, 0.1f, 3);
        CHECK(c.pan_x == dx[i] * 237 && c.pan_y == dy[i] * 237);
    }
    CHECK(motion(&c, 400, 300));
    aow_input_update(&c, 0.1f, 4);
    CHECK(!c.pan_x && !c.pan_y);
    aow_options_t opt = {.input = {.edge_scroll = false, .scroll_speed = 237}, .display.zoom = 1};
    aow_input_apply_options(&c, &opt);
    CHECK(motion(&c, 1, 1));
    aow_input_update(&c, 0.1f, 5);
    CHECK(!c.pan_x && !c.pan_y && !c.action_count);
    ok = true;
cleanup:
    aow_input_destroy(&c);
    return ok;
}

static bool test_touch_mouseid_dedup(void)
{
    bool ok = false;
    aow_input_ctx_t c;
    init(&c);
    CHECK(motion(&c, 300, 250));
    SDL_Event events[] = {
        {.motion = {.type = SDL_MOUSEMOTION, .which = SDL_TOUCH_MOUSEID, .x = 1, .y = 2}},
        {.button = {.type = SDL_MOUSEBUTTONDOWN, .which = SDL_TOUCH_MOUSEID, .button = SDL_BUTTON_LEFT, .x = 3}},
        {.button = {.type = SDL_MOUSEBUTTONUP, .which = SDL_TOUCH_MOUSEID, .button = SDL_BUTTON_LEFT, .x = 4}},
        {.wheel = {.type = SDL_MOUSEWHEEL, .which = SDL_TOUCH_MOUSEID, .y = 1}}
    };
    for (size_t i = 0; i < COUNT(events); ++i) {
        CHECK(aow_input_is_touch_mouse_event(&events[i]));
        CHECK(!aow_input_handle_sdl_event(&c, &events[i]));
        CHECK(!c.action_count && c.mouse_x == 300 && c.mouse_y == 250 && c.zoom == 1);
    }
    events[0].motion.which = events[1].button.which = events[2].button.which = events[3].wheel.which = 0;
    for (size_t i = 0; i < COUNT(events); ++i) {
        CHECK(!aow_input_is_touch_mouse_event(&events[i]));
        (void)aow_input_handle_sdl_event(&c, &events[i]);
        if (!i) CHECK(c.mouse_x == 1 && c.mouse_y == 2);
    }
    CHECK(c.mouse_x == 4 && c.zoom > 1 && c.action_count == 2);
    CHECK(take(&c, ACT(SELECT_OR_MOVE), AOW_INPUT_SOURCE_KBM, 0, NULL));
    CHECK(take(&c, ACT(ZOOM_SET), AOW_INPUT_SOURCE_KBM, 0, NULL));
    ok = true;
cleanup:
    aow_input_destroy(&c);
    return ok;
}

static bool finger(aow_input_ctx_t *ctx, Uint32 type, SDL_FingerID id, float x, float y)
{
    SDL_Event e = {.tfinger = {.type = type, .touchId = 7, .fingerId = id, .x = x, .y = y}};
    return aow_input_handle_sdl_event(ctx, &e);
}

static bool test_touch_gestures(void)
{
    bool ok = false;
    aow_input_ctx_t c;
    init(&c);
    aow_touch_state_t s;
    aow_touch_init(&s);
    aow_touch_finger_down(&s, 1, 10, 10, 0);
    CHECK(aow_touch_finger_up(&s, 1, 10, 10, 20).type == AOW_TOUCH_GESTURE_TAP);
    aow_touch_finger_down(&s, 2, 14, 11, 100);
    CHECK(aow_touch_finger_up(&s, 2, 14, 11, 120).type == AOW_TOUCH_GESTURE_DOUBLE_TAP);
    for (uint64_t t = 500; t <= 1000; t += 500) {
        aow_touch_finger_down(&s, 1, 10, 10, t);
        CHECK(aow_touch_finger_up(&s, 1, 10, 10, t + 10).type == AOW_TOUCH_GESTURE_TAP);
    }
    aow_touch_reset(&s);
    aow_touch_finger_down(&s, 1, 10, 10, 0);
    CHECK(aow_touch_finger_motion(&s, 1, 12, 12, 100).type == AOW_TOUCH_GESTURE_NONE);
    CHECK(aow_touch_update(&s, 0, 449).type == AOW_TOUCH_GESTURE_NONE);
    CHECK(aow_touch_update(&s, 0, 450).type == AOW_TOUCH_GESTURE_LONG_PRESS);
    CHECK(aow_touch_finger_up(&s, 1, 12, 12, 451).type == AOW_TOUCH_GESTURE_NONE);
    aow_touch_finger_down(&s, 1, 10, 40, 500);
    aow_touch_gesture_t g = aow_touch_finger_motion(&s, 1, 40, 20, 600);
    CHECK(g.type == AOW_TOUCH_GESTURE_PAN && g.dx == 30 && g.dy == -20);
    CHECK(aow_touch_update(&s, 0, 950).type == AOW_TOUCH_GESTURE_NONE);
    CHECK(aow_touch_finger_up(&s, 1, 40, 20, 951).type == AOW_TOUCH_GESTURE_NONE);
    float speed = hypotf(s.velocity_x, s.velocity_y);
    CHECK(speed > 300);
    for (unsigned i = 0; i < 100 && speed > 0; ++i) {
        g = aow_touch_update(&s, 0.05f, 1000 + i * 50);
        CHECK(g.type == AOW_TOUCH_GESTURE_PAN && g.dx > 0 && g.dy < 0);
        CHECK(NEAR(hypotf(g.dx, g.dy), speed * 0.05f));
        CHECK(hypotf(s.velocity_x, s.velocity_y) < speed);
        speed = hypotf(s.velocity_x, s.velocity_y);
    }
    CHECK(speed == 0 && aow_touch_update(&s, 0.05f, 6000).type == AOW_TOUCH_GESTURE_NONE);
    aow_touch_reset(&s);
    aow_touch_finger_down(&s, 1, 100, 100, 0);
    aow_touch_finger_down(&s, 2, 200, 100, 1);
    const float positions[] = {250, 300, 175, 110, 700};
    const float zooms[] = {1.5f, 2, 0.75f, 0.5f, 4};
    for (size_t i = 0; i < COUNT(positions); ++i) {
        g = aow_touch_finger_motion(&s, 2, positions[i], 100, 10 + i);
        CHECK(g.type == AOW_TOUCH_GESTURE_PINCH_ZOOM && NEAR(g.zoom, zooms[i]));
        CHECK(g.x == (100 + positions[i]) / 2 && g.y == 100);
    }
    CHECK(aow_touch_finger_up(&s, 2, 700, 100, 20).type == AOW_TOUCH_GESTURE_NONE);
    CHECK(aow_touch_finger_up(&s, 1, 100, 100, 21).type == AOW_TOUCH_GESTURE_NONE);
    aow_touch_finger_down(&s, 1, 100, 100, 30);
    aow_touch_finger_down(&s, 2, 200, 100, 31);
    CHECK(aow_touch_finger_up(&s, 1, 100, 100, 50).type == AOW_TOUCH_GESTURE_NONE);
    g = aow_touch_finger_up(&s, 2, 200, 100, 51);
    CHECK(g.type == AOW_TOUCH_GESTURE_TWO_FINGER_TAP && g.x == 150 && g.y == 100);
    CHECK(finger(&c, SDL_FINGERDOWN, 1, 0.25f, 0.5f));
    CHECK(finger(&c, SDL_FINGERDOWN, 2, 0.75f, 0.5f));
    CHECK(finger(&c, SDL_FINGERUP, 1, 0.25f, 0.5f) && !c.radial.open);
    CHECK(finger(&c, SDL_FINGERUP, 2, 0.75f, 0.5f) && c.radial.open);
    CHECK(c.radial.center_deadzone == 24.0f);
    CHECK(c.radial.center_x == 400 && c.radial.center_y == 300 && !c.action_count);
    CHECK(finger(&c, SDL_FINGERDOWN, 3, 0.5f, 0.5f));
    CHECK(finger(&c, SDL_FINGERMOTION, 3, 0.5f, 0.25f) && c.radial.highlighted == 0);
    CHECK(finger(&c, SDL_FINGERUP, 3, 0.5f, 0.25f) && !c.radial.open);
    CHECK(take(&c, ACT(GUARD), AOW_INPUT_SOURCE_RADIAL, 0, NULL) && !c.action_count);
    ok = true;
cleanup:
    aow_input_destroy(&c);
    return ok;
}

static bool tap_button(aow_input_ctx_t *ctx, int32_t id, aow_controller_button_t button)
{
    const bool down = aow_input_controller_button(ctx, id, button, true, ctx->now_ms);
    const bool up = aow_input_controller_button(ctx, id, button, false, ctx->now_ms);
    return down && up;
}

static bool test_controller_deadzone_radial_cheatsheet(void)
{
    bool ok = false;
    aow_input_ctx_t c;
    init(&c);
    float x, y;
    aow_controller_apply_radial_deadzone(1000, -1000, 0.15f, 0.95f, &x, &y);
    CHECK(!x && !y);
    aow_controller_apply_radial_deadzone(-16384, 0, 0.15f, 0.95f, &x, &y);
    CHECK(NEAR(x, -0.4375f) && !y);
    aow_controller_apply_radial_deadzone(32767, 0, 0.15f, 0.95f, &x, &y);
    CHECK(x == 1 && !y);
    aow_controller_apply_radial_deadzone(32767, -32768, 0.15f, 0.95f, &x, &y);
    CHECK(NEAR(hypotf(x, y), 1) && NEAR(x, -y) && x > 0);
    size_t count = 0;
    for (int i = 0; i < MODE(COUNT); ++i) {
        const aow_cheat_sheet_entry_t *sheet = aow_input_cheat_sheet_for_mode((aow_input_mode_t)i, &count);
        CHECK(sheet && count);
        for (size_t j = 0; j < count; ++j) {
            CHECK(sheet[j].glyph && *sheet[j].glyph && sheet[j].label && *sheet[j].label);
            CHECK((unsigned)sheet[j].button < BTN(COUNT));
        }
    }
    CHECK(!aow_input_cheat_sheet_for_mode(MODE(COUNT), &count) && !count);
    CHECK(aow_input_controller_connect(&c, 42) && aow_input_adopt_controller(&c, 0, 42));
    CHECK(aow_input_controller_button(&c, 42, BTN(DPAD_UP), true, 10));
    CHECK(take(&c, ACT(NAV_UP), AOW_INPUT_SOURCE_CONTROLLER, 0, NULL));
    for (uint64_t t = 330; t <= 520; t += 95) {
        aow_input_update(&c, 0, t - 1);
        CHECK(!c.action_count);
        aow_input_update(&c, 0, t);
        CHECK(take(&c, ACT(NAV_UP), AOW_INPUT_SOURCE_CONTROLLER, 0, NULL) && !c.action_count);
    }
    CHECK(aow_input_controller_button(&c, 42, BTN(DPAD_UP), false, 521));
    aow_input_update(&c, 0, 1000);
    CHECK(!c.action_count);
    static const struct { aow_controller_button_t button; aow_input_action_type_t type; } cases[] = {
        {BTN(A), ACT(SELECT_OR_MOVE)}, {BTN(B), ACT(INSPECT_OR_CONTEXT)},
        {BTN(X), ACT(HERO_ABILITIES)}, {BTN(Y), ACT(OPEN_SPELLBOOK)},
        {BTN(LB), ACT(CYCLE_PREV)}, {BTN(RB), ACT(CYCLE_NEXT)}, {BTN(RT), ACT(END_TURN)},
        {BTN(START), ACT(PAUSE_MENU)}, {BTN(BACK), ACT(TOGGLE_CHEAT_SHEET)}
    };
    aow_input_action_t a;
    for (size_t i = 0; i < COUNT(cases); ++i) {
        CHECK(tap_button(&c, 42, cases[i].button));
        CHECK(take(&c, cases[i].type, AOW_INPUT_SOURCE_CONTROLLER, 0, &a));
        if (i < 2) CHECK(a.x == 400 && a.y == 300);
    }
    CHECK(c.cheat_sheet_visible && tap_button(&c, 42, BTN(BACK)) && !c.cheat_sheet_visible);
    CHECK(take(&c, ACT(TOGGLE_CHEAT_SHEET), AOW_INPUT_SOURCE_CONTROLLER, 0, NULL));
    CHECK(aow_input_controller_trigger(&c, 42, BTN(LT), 16000, 1010) && c.radial.open);
    CHECK(c.radial.center_deadzone == 0.25f);
    CHECK(aow_input_controller_axis(&c, 42, AOW_CONTROLLER_AXIS_RIGHT_Y, -32768));
    CHECK(c.radial.highlighted == 0);
    CHECK(aow_input_controller_trigger(&c, 42, BTN(LT), 13000, 1020) && c.radial.open);
    CHECK(aow_input_controller_trigger(&c, 42, BTN(LT), 12000, 1030) && !c.radial.open);
    CHECK(take(&c, ACT(GUARD), AOW_INPUT_SOURCE_RADIAL, 0, NULL));
    CHECK(aow_input_controller_axis(&c, 42, AOW_CONTROLLER_AXIS_LEFT_X, 32767));
    c.edge_scroll_speed = 200;
    aow_input_update(&c, 0.1f, 1100);
    CHECK(take(&c, ACT(PAN_DELTA), AOW_INPUT_SOURCE_CONTROLLER, 0, &a) && a.dx == 20 && !a.dy);
    CHECK(take(&c, ACT(ZOOM_SET), AOW_INPUT_SOURCE_CONTROLLER, 0, &a) && NEAR(a.zoom, 1.12f));
    CHECK(tap_button(&c, 42, BTN(A)));
    CHECK(take(&c, ACT(SELECT_OR_MOVE), AOW_INPUT_SOURCE_CONTROLLER, 0, &a) && a.x == 420);
    CHECK(aow_input_controller_button(&c, 42, BTN(DPAD_LEFT), true, 1110));
    CHECK(take(&c, ACT(NAV_LEFT), AOW_INPUT_SOURCE_CONTROLLER, 0, NULL));
    aow_input_set_mode(&c, MODE(TACTICAL));
    aow_input_update(&c, 0.1f, 2000);
    CHECK(!c.action_count && !c.controllers[0].pressed[BTN(DPAD_LEFT)] && !c.controllers[0].repeat_at_ms[2]);
    CHECK(tap_button(&c, 42, BTN(X)) && take(&c, ACT(ATTACK), AOW_INPUT_SOURCE_CONTROLLER, 0, NULL));
    CHECK(tap_button(&c, 42, BTN(Y)) && take(&c, ACT(CAST_SPELL), AOW_INPUT_SOURCE_CONTROLLER, 0, NULL));
    CHECK(tap_button(&c, 42, BTN(RT)) && take(&c, ACT(FAST_FORWARD), AOW_INPUT_SOURCE_CONTROLLER, 0, NULL));
    CHECK(aow_input_controller_button(&c, 42, BTN(LT), true, 2010) && c.radial.open);
    CHECK(aow_input_controller_disconnect(&c, 42) && !c.radial.open);
    CHECK(!tap_button(&c, 42, BTN(A)) && !c.action_count);
    ok = true;
cleanup:
    aow_input_destroy(&c);
    return ok;
}

static void aim_degrees(aow_radial_menu_t *menu, float degrees)
{
    const float angle = degrees * (3.14159265f / 180.0f);
    aow_radial_aim(menu, sinf(angle), -cosf(angle));
}

static bool test_radial_menu(void)
{
    static const struct {
        aow_input_mode_t mode;
        aow_input_action_type_t actions[8];
    } menus[] = {
        {MODE(STRATEGIC), {ACT(GUARD), ACT(WAIT), ACT(CAST_SPELL), ACT(HERO_ABILITIES),
                           ACT(SPLIT_MERGE_STACK), ACT(BUILD_OR_EXPLORE), ACT(TOGGLE_LAYER), ACT(END_TURN)}},
        {MODE(TACTICAL), {ACT(ATTACK), ACT(DEFEND), ACT(WAIT), ACT(CAST_SPELL),
                          ACT(SPECIAL_ABILITY), ACT(RETREAT), ACT(AUTO_COMBAT), ACT(END_UNIT_TURN)}}
    };
    aow_radial_menu_t menu = {0};
    aow_input_action_type_t action = ACT(NONE);
    for (size_t m = 0; m < COUNT(menus); ++m) {
        aow_radial_open(&menu, menus[m].mode, 0, 0, 0.25f);
        CHECK(menu.open && menu.slices && menu.count == 8);
        for (size_t i = 0; i < menu.count; ++i) {
            CHECK(menu.slices[i].action == menus[m].actions[i]);
            aim_degrees(&menu, 45.0f * i);
            CHECK(menu.highlighted == (int)i);
        }
        aow_radial_aim(&menu, 0.1f, 0.1f);
        CHECK(menu.highlighted == -1);
        CHECK(!aow_radial_confirm_release(&menu, &action) && !menu.open);
    }
    aow_radial_open(&menu, MODE(STRATEGIC), 0, 0, 0.25f);
    aim_degrees(&menu, 0);
    CHECK(menu.highlighted == 0);
    aim_degrees(&menu, 25);
    CHECK(menu.highlighted == 0);
    aim_degrees(&menu, 35);
    CHECK(menu.highlighted == 1);
    CHECK(aow_radial_confirm_release(&menu, &action) && action == ACT(WAIT) && !menu.open);
    return true;
cleanup:
    return false;
}

static bool controller_blocked(aow_input_ctx_t *ctx, uint32_t seat, int32_t id)
{
    return !aow_input_seat_can_act(ctx, seat) &&
           aow_input_device_seat(ctx, AOW_INPUT_SOURCE_CONTROLLER, id) == AOW_INPUT_NO_SEAT &&
           !tap_button(ctx, id, BTN(A)) && !aow_input_pending_count(ctx);
}

static bool test_seats_hotseat_and_coop(void)
{
    bool ok = false;
    aow_input_ctx_t c;
    init(&c);
    aow_input_seat_t seat = {.active = true, .human = true, .controller_instance_id = -1};
    for (seat.seat_id = 0; seat.seat_id < 12; ++seat.seat_id) {
        seat.team_id = seat.seat_id / 2;
        CHECK(aow_input_configure_seat(&c, &seat));
    }
    CHECK(!aow_input_configure_seat(&c, &seat));
    for (int32_t id = 100; id <= 102; ++id) {
        CHECK(aow_input_controller_connect(&c, id));
        CHECK(aow_input_adopt_controller(&c, (uint32_t)(id - 100), id));
    }
    aow_input_set_seat_mode(&c, AOW_SEAT_MODE_HOTSEAT);
    CHECK(aow_input_set_active_seat(&c, 0));
    CHECK(tap_button(&c, 100, BTN(A)));
    CHECK(take(&c, ACT(SELECT_OR_MOVE), AOW_INPUT_SOURCE_CONTROLLER, 0, NULL));
    CHECK(controller_blocked(&c, 1, 101));
    CHECK(controller_blocked(&c, 2, 102));
    CHECK(aow_input_set_active_seat(&c, 1));
    CHECK(tap_button(&c, 101, BTN(A)));
    CHECK(take(&c, ACT(SELECT_OR_MOVE), AOW_INPUT_SOURCE_CONTROLLER, 1, NULL));
    CHECK(controller_blocked(&c, 0, 100));

    aow_input_set_seat_mode(&c, AOW_SEAT_MODE_ALLIED_COOP);
    aow_input_set_active_team(&c, 0);
    CHECK(aow_input_controller_button(&c, 100, BTN(A), true, 10));
    CHECK(aow_input_controller_button(&c, 101, BTN(A), true, 10));
    CHECK(aow_input_pending_count(&c) == 2);
    CHECK(take(&c, ACT(SELECT_OR_MOVE), AOW_INPUT_SOURCE_CONTROLLER, 0, NULL));
    CHECK(take(&c, ACT(SELECT_OR_MOVE), AOW_INPUT_SOURCE_CONTROLLER, 1, NULL));
    CHECK(controller_blocked(&c, 2, 102));
    ok = true;
cleanup:
    aow_input_destroy(&c);
    return ok;
}

static bool same_action(const aow_input_action_t *a, const aow_input_action_t *b)
{
    return a->type == b->type && a->mode == b->mode && a->source == b->source &&
           a->seat_id == b->seat_id && a->tick == b->tick && a->x == b->x && a->y == b->y &&
           a->dx == b->dx && a->dy == b->dy && a->q == b->q && a->r == b->r &&
           a->layer == b->layer && a->zoom == b->zoom && a->hash == b->hash &&
           strncmp(a->text, b->text, sizeof(a->text)) == 0;
}

static bool test_input_script(void)
{
    static const char path[] = "/srv/storage/tmp/aow_test_l2_script.txt";
    static const char text[] =
        "# Input sequence\n"
        "tick 0\nkey g # guard\nclick 120 240\nrclick 300 400\n"
        "wait 5\nhex 10 -4\nhex 3 7 2\n"
        "order guard\norder wait\norder move\norder attack\norder cast\n"
        "order end_turn\norder city_build\nscreenshot /srv/storage/tmp/frame01.png\n"
        "tick 12\nassert_hash 0x0123456789abcdef\n";
    static const aow_input_action_t expected[] = {
        {.type = ACT(GUARD)},
        {.type = ACT(SELECT_OR_MOVE), .x = 120, .y = 240},
        {.type = ACT(INSPECT_OR_CONTEXT), .x = 300, .y = 400},
        {.tick = 5, .type = ACT(HEX_TARGET), .q = 10, .r = -4},
        {.tick = 5, .type = ACT(HEX_TARGET), .q = 3, .r = 7, .layer = 2},
        {.tick = 5, .type = ACT(GUARD)},
        {.tick = 5, .type = ACT(WAIT)},
        {.tick = 5, .type = ACT(SELECT_OR_MOVE)},
        {.tick = 5, .type = ACT(ATTACK)},
        {.tick = 5, .type = ACT(CAST_SPELL)},
        {.tick = 5, .type = ACT(END_TURN)},
        {.tick = 5, .type = ACT(CITY_BUILD)},
        {.tick = 5, .type = ACT(SCREENSHOT), .text = "/srv/storage/tmp/frame01.png"},
        {.tick = 12, .type = ACT(ASSERT_HASH), .hash = UINT64_C(0x0123456789abcdef)}
    };
    static const struct { const char *text; size_t line; } invalid[] = {
        {"unknown command", 1}, {"key g\nkey unknown", 2},
        {"# comment\n\norder unknown", 3}, {"tick 5\nkey g\ntick 4", 3},
        {"wait 1\nhex 3 7 3", 2}, {"assert_hash xyz", 1}
    };
    bool ok = false;
    aow_input_ctx_t c;
    init(&c);
    aow_input_script_t script = {0};
    char error[128];
    size_t line = 0;
    CHECK(aow_input_script_parse(&script, text, &line, error, sizeof(error)));
    CHECK(script.count == COUNT(expected) && !aow_input_script_is_done(&script));
    size_t next = 0;
    for (uint64_t tick = 0; tick <= 12; ++tick) {
        if (tick == 1) {
            const aow_input_script_t saved = script;
            for (size_t i = 0; i < COUNT(invalid); ++i) {
                CHECK(!aow_input_script_parse(&script, invalid[i].text, &line, error, sizeof(error)));
                CHECK(line == invalid[i].line && error[0]);
                CHECK(script.commands == saved.commands && script.count == saved.count &&
                      script.next == saved.next);
            }
        }
        const size_t start = next;
        const size_t emitted = aow_input_script_step(&script, &c, tick);
        while (next < COUNT(expected) && expected[next].tick == tick) {
            aow_input_action_t actual, want = expected[next++];
            want.mode = MODE(STRATEGIC);
            want.source = AOW_INPUT_SOURCE_SCRIPT;
            CHECK(aow_input_pop_action(&c, &actual) && same_action(&actual, &want));
        }
        CHECK(emitted == next - start && !aow_input_pending_count(&c));
        CHECK(aow_input_script_is_done(&script) == (tick == 12));
    }
    CHECK(next == COUNT(expected));
    CHECK(aow_file_write_all(path, text, sizeof(text) - 1));
    CHECK(aow_input_script_load(&script, path, &line, error, sizeof(error)));
    CHECK(script.count == COUNT(expected) && script.next == 0);
    CHECK(aow_input_script_step(&script, &c, 0) == 3);
    CHECK(take(&c, ACT(GUARD), AOW_INPUT_SOURCE_SCRIPT, 0, NULL));
    ok = true;
cleanup:
    if (remove(path) != 0 && ok) ok = false;
    aow_input_script_free(&script);
    aow_input_destroy(&c);
    return ok;
}

static bool same_replay(const aow_replay_t *a, const aow_replay_t *b)
{
    if (a->rng_seed != b->rng_seed || a->map_hash != b->map_hash || a->flags != b->flags ||
        a->frame_count != b->frame_count || a->checkpoint_count != b->checkpoint_count)
        return false;
    for (size_t i = 0; i < a->frame_count; ++i) {
        if (!same_action(&a->frames[i], &b->frames[i])) return false;
    }
    for (size_t i = 0; i < a->checkpoint_count; ++i) {
        if (a->checkpoints[i].tick != b->checkpoints[i].tick ||
            a->checkpoints[i].expected_hash != b->checkpoints[i].expected_hash)
            return false;
    }
    return true;
}

static bool test_replay_roundtrip(void)
{
    static const char path[] = "/srv/storage/tmp/aow_test_l2.aowrep";
    static const aow_input_action_t frames[] = {
        {.tick = 0, .mode = MODE(STRATEGIC), .source = AOW_INPUT_SOURCE_KBM,
         .type = ACT(SELECT_OR_MOVE), .x = 120, .y = 240},
        {.tick = 2, .mode = MODE(STRATEGIC), .source = AOW_INPUT_SOURCE_CONTROLLER,
         .type = ACT(PAN_DELTA), .seat_id = 1, .dx = -3.25f, .dy = 8.5f},
        {.tick = 2, .mode = MODE(STRATEGIC), .source = AOW_INPUT_SOURCE_SCRIPT,
         .type = ACT(HEX_TARGET), .seat_id = 1, .q = 10, .r = -4, .layer = 2},
        {.tick = 3, .mode = MODE(STRATEGIC), .source = AOW_INPUT_SOURCE_TOUCH,
         .type = ACT(ZOOM_SET), .zoom = 1.75f},
        {.tick = 5, .mode = MODE(STRATEGIC), .source = AOW_INPUT_SOURCE_SCRIPT,
         .type = ACT(SCREENSHOT), .text = "/srv/storage/tmp/frame01.png"},
        {.tick = 5, .mode = MODE(STRATEGIC), .source = AOW_INPUT_SOURCE_SCRIPT,
         .type = ACT(ASSERT_HASH), .hash = UINT64_C(0x0123456789abcdef)}
    };
    bool ok = false;
    aow_input_ctx_t c;
    init(&c);
    aow_replay_t recorded = {.rng_seed = UINT64_C(0xDEADBEEFCAFEBABE),
                             .map_hash = UINT64_C(0x1122334455667788), .flags = 7};
    aow_replay_t decoded = {0}, loaded = {0};
    aow_writer_t writer;
    aow_writer_init(&writer);
    uint64_t digest = aow_fnv1a64_init();
    for (size_t i = 0; i < COUNT(frames); ++i) {
        CHECK(aow_replay_record_action(&recorded, &frames[i]));
        CHECK(same_action(&recorded.frames[i], &frames[i]));
        /* Playback replaces the source tag, which contributes to the hash. */
        aow_input_action_t played = frames[i];
        played.source = AOW_INPUT_SOURCE_REPLAY;
        digest = aow_fnv1a64_update_u64_le(digest, aow_replay_hash_action(&played));
        if (i + 1 == COUNT(frames) || frames[i + 1].tick != played.tick)
            CHECK(aow_replay_record_checkpoint(&recorded, played.tick, digest));
    }
    CHECK(recorded.frame_count == COUNT(frames) && recorded.checkpoint_count == 4);
    CHECK(aow_replay_serialize(&recorded, &writer));
    CHECK(writer.size >= 8 && !memcmp(writer.data, "AOWR", 4));
    CHECK(!memcmp(writer.data + 4, "\x01\x00\x00\x00", 4));
    aow_reader_t reader;
    aow_reader_init(&reader, writer.data, writer.size);
    CHECK(aow_replay_deserialize(&decoded, &reader) && same_replay(&decoded, &recorded));
    CHECK(aow_replay_save(&recorded, path));
    CHECK(aow_replay_load(&loaded, path) && same_replay(&loaded, &recorded));

    digest = aow_fnv1a64_init();
    size_t next = 0;
    for (uint64_t tick = 0; tick <= 5; ++tick) {
        const size_t start = next;
        const size_t emitted = aow_replay_play_tick(&loaded, &c, tick);
        while (next < COUNT(frames) && frames[next].tick == tick) {
            aow_input_action_t actual, want = frames[next++];
            want.source = AOW_INPUT_SOURCE_REPLAY;
            CHECK(aow_input_pop_action(&c, &actual) && same_action(&actual, &want));
            digest = aow_fnv1a64_update_u64_le(digest, aow_replay_hash_action(&actual));
        }
        CHECK(emitted == next - start && !aow_input_pending_count(&c));
        uint64_t expected_hash = 0;
        CHECK(aow_replay_verify_checkpoint(&loaded, tick, digest, NULL));
        if (emitted) {
            CHECK(!aow_replay_verify_checkpoint(&loaded, tick, digest ^ 1, &expected_hash));
            CHECK(expected_hash == digest);
        } else {
            CHECK(aow_replay_verify_checkpoint(&loaded, tick, digest ^ 1, &expected_hash));
            CHECK(expected_hash == 0);
        }
    }
    CHECK(next == COUNT(frames));

    memcpy(writer.data, "BAD!", 4);
    aow_reader_init(&reader, writer.data, writer.size);
    CHECK(!aow_replay_deserialize(&decoded, &reader));
    memcpy(writer.data, "AOWR", 4);
    writer.data[4] = 99;
    aow_reader_init(&reader, writer.data, writer.size);
    CHECK(!aow_replay_deserialize(&decoded, &reader));
    writer.data[4] = 1;
    aow_reader_init(&reader, writer.data, writer.size - 1);
    CHECK(!aow_replay_deserialize(&decoded, &reader));
    CHECK(same_replay(&decoded, &recorded));
    ok = true;
cleanup:
    if (remove(path) != 0 && ok) ok = false;
    aow_writer_destroy(&writer);
    aow_replay_free(&loaded);
    aow_replay_free(&decoded);
    aow_replay_free(&recorded);
    aow_input_destroy(&c);
    return ok;
}

int main(void)
{
    aow_platform_t platform;
    const aow_platform_config_t config = {.headless = true};
    if (!aow_platform_init(&platform, &config)) {
        fprintf(stderr, "SDL initialization failed: %s\n", SDL_GetError());
        return 1;
    }

    bool (*const tests[])(void) = {
        test_kbm_actions_and_modes,
        test_touch_mouseid_dedup,
        test_touch_gestures,
        test_controller_deadzone_radial_cheatsheet,
        test_radial_menu,
        test_seats_hotseat_and_coop,
        test_input_script,
        test_replay_roundtrip,
    };
    size_t passed = 0;
    for (size_t i = 0; i < COUNT(tests); ++i) {
        if (tests[i]()) ++passed;
    }
    aow_platform_shutdown(&platform);
    printf("L2 input tests: %zu/%zu passed\n", passed, COUNT(tests));
    return passed == COUNT(tests) ? 0 : 1;
}
