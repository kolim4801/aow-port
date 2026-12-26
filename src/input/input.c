/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aow_input.h"
#include <SDL.h>
#include <string.h>

#define PAN_W 1u
#define PAN_S 2u
#define PAN_A 4u
#define PAN_D 8u
#define PAN_UP 16u
#define PAN_DOWN 32u
#define PAN_LEFT 64u
#define PAN_RIGHT 128u

bool aow_input_is_camera_mode(aow_input_mode_t mode)
{
    return mode == AOW_INPUT_MODE_STRATEGIC || mode == AOW_INPUT_MODE_TACTICAL ||
           mode == AOW_INPUT_MODE_EDITOR;
}

float aow_input_clamp_zoom(float zoom)
{
    if (!(zoom >= AOW_INPUT_MIN_ZOOM)) return AOW_INPUT_MIN_ZOOM;
    if (zoom > AOW_INPUT_MAX_ZOOM) return AOW_INPUT_MAX_ZOOM;
    return zoom;
}

void aow_input_init(aow_input_ctx_t *ctx)
{
    if (!ctx) return;
    memset(ctx, 0, sizeof(*ctx));
    ctx->zoom = 1.0f;
    ctx->edge_scroll_margin_px = 16;
    ctx->edge_scroll_speed = 100.0f;
    ctx->edge_scroll_enabled = true;
    ctx->controller_enabled = true;
    ctx->touch_enabled = true;
    ctx->radial_menu = true;
    ctx->radial_seat = AOW_INPUT_NO_SEAT;
    for (size_t i = 0; i < AOW_INPUT_MAX_SEATS; ++i) {
        ctx->seats[i].seat_id = (uint32_t)i;
        ctx->seats[i].controller_instance_id = -1;
    }
    ctx->seats[0].active = true;
    ctx->seats[0].human = true;
    ctx->seats[0].owns_kbm = true;
    ctx->seats[0].owns_touch = true;
    aow_touch_init(&ctx->touch);
}

void aow_input_destroy(aow_input_ctx_t *ctx)
{
    if (!ctx) return;
    aow_input_controller_stop(ctx);
    memset(ctx, 0, sizeof(*ctx));
}

void aow_input_set_mode(aow_input_ctx_t *ctx, aow_input_mode_t mode)
{
    if (!ctx || (unsigned)mode >= AOW_INPUT_MODE_COUNT) return;
    if (ctx->mode != mode) {
        aow_input_cancel_radial(ctx);
        aow_input_controller_reset(ctx);
        ctx->pan_keys = 0;
        ctx->pan_x = ctx->pan_y = 0.0f;
        ctx->mode = mode;
    }
}
void aow_input_set_tick(aow_input_ctx_t *ctx, uint64_t tick) { if (ctx) ctx->tick = tick; }
void aow_input_set_viewport(aow_input_ctx_t *ctx, unsigned width, unsigned height)
{
    if (ctx) { ctx->width = width; ctx->height = height; }
}
void aow_input_apply_options(aow_input_ctx_t *ctx, const aow_options_t *opt)
{
    if (!ctx || !opt) return;
    ctx->edge_scroll_enabled = opt->input.edge_scroll;
    ctx->edge_scroll_speed = (float)opt->input.scroll_speed;
    ctx->controller_enabled = opt->input.controller_enabled;
    ctx->touch_enabled = opt->input.touch_enabled;
    ctx->radial_menu = opt->input.radial_menu;
    ctx->zoom = aow_input_clamp_zoom((float)opt->display.zoom);
    ctx->touch.zoom = ctx->zoom;
    if (!ctx->radial_menu) aow_input_cancel_radial(ctx);
}

bool aow_input_push_action(aow_input_ctx_t *ctx, const aow_input_action_t *action)
{
    if (!ctx || !action || ctx->action_count >= AOW_INPUT_ACTION_CAPACITY) return false;
    ctx->actions[(ctx->action_head + ctx->action_count) % AOW_INPUT_ACTION_CAPACITY] = *action;
    ++ctx->action_count;
    return true;
}
bool aow_input_pop_action(aow_input_ctx_t *ctx, aow_input_action_t *out)
{
    if (!ctx || !ctx->action_count) return false;
    if (out) *out = ctx->actions[ctx->action_head];
    ctx->action_head = (ctx->action_head + 1) % AOW_INPUT_ACTION_CAPACITY;
    --ctx->action_count;
    return true;
}
size_t aow_input_pending_count(const aow_input_ctx_t *ctx) { return ctx ? ctx->action_count : 0; }
void aow_input_clear_actions(aow_input_ctx_t *ctx) { if (ctx) { ctx->action_head = 0; ctx->action_count = 0; } }
bool aow_input_emit(aow_input_ctx_t *ctx, aow_input_action_t action,
                    aow_input_source_t source, uint32_t seat_id, uint64_t tick)
{
    if (!ctx) return false;
    action.mode = ctx->mode; action.source = source; action.seat_id = seat_id; action.tick = tick;
    return aow_input_push_action(ctx, &action);
}

bool aow_input_configure_seat(aow_input_ctx_t *ctx, const aow_input_seat_t *seat)
{
    if (!ctx || !seat || seat->seat_id >= AOW_INPUT_MAX_SEATS) return false;
    aow_input_seat_t copy = *seat;
    for (size_t i = 0; i < AOW_INPUT_MAX_SEATS; ++i) {
        if (i == copy.seat_id) continue;
        if (copy.owns_kbm) ctx->seats[i].owns_kbm = false;
        if (copy.owns_touch) ctx->seats[i].owns_touch = false;
        if (copy.controller_instance_id >= 0 && ctx->seats[i].controller_instance_id == copy.controller_instance_id)
            ctx->seats[i].controller_instance_id = -1;
    }
    ctx->seats[copy.seat_id] = copy;
    return true;
}
bool aow_input_set_active_seat(aow_input_ctx_t *ctx, uint32_t seat_id)
{
    if (!ctx || seat_id >= AOW_INPUT_MAX_SEATS || !ctx->seats[seat_id].active) return false;
    ctx->active_seat = seat_id;
    ctx->active_team = ctx->seats[seat_id].team_id;
    return true;
}
void aow_input_set_active_team(aow_input_ctx_t *ctx, uint32_t team_id) { if (ctx) ctx->active_team = team_id; }
void aow_input_set_seat_mode(aow_input_ctx_t *ctx, aow_input_seat_mode_t mode)
{
    if (ctx && (unsigned)mode <= AOW_SEAT_MODE_ALLIED_COOP) ctx->seat_mode = mode;
}
bool aow_input_adopt_controller(aow_input_ctx_t *ctx, uint32_t seat_id, int32_t instance_id)
{
    if (!ctx || seat_id >= AOW_INPUT_MAX_SEATS || instance_id < 0 || !ctx->seats[seat_id].active) return false;
    for (size_t i = 0; i < AOW_INPUT_MAX_SEATS; ++i)
        if (ctx->seats[i].controller_instance_id == instance_id) ctx->seats[i].controller_instance_id = -1;
    ctx->seats[seat_id].controller_instance_id = instance_id;
    return true;
}
bool aow_input_adopt_kbm(aow_input_ctx_t *ctx, uint32_t seat_id)
{
    if (!ctx || seat_id >= AOW_INPUT_MAX_SEATS || !ctx->seats[seat_id].active) return false;
    for (size_t i = 0; i < AOW_INPUT_MAX_SEATS; ++i) ctx->seats[i].owns_kbm = false;
    ctx->seats[seat_id].owns_kbm = true;
    ctx->pan_keys = 0;
    return true;
}
bool aow_input_adopt_touch(aow_input_ctx_t *ctx, uint32_t seat_id)
{
    if (!ctx || seat_id >= AOW_INPUT_MAX_SEATS || !ctx->seats[seat_id].active) return false;
    for (size_t i = 0; i < AOW_INPUT_MAX_SEATS; ++i) ctx->seats[i].owns_touch = false;
    ctx->seats[seat_id].owns_touch = true;
    aow_touch_reset(&ctx->touch); ctx->touch.zoom = ctx->zoom; ctx->touch_device_valid = false;
    return true;
}
bool aow_input_seat_can_act(const aow_input_ctx_t *ctx, uint32_t seat_id)
{
    if (!ctx || seat_id >= AOW_INPUT_MAX_SEATS || !ctx->seats[seat_id].active || !ctx->seats[seat_id].human) return false;
    return ctx->seat_mode == AOW_SEAT_MODE_ALLIED_COOP ? ctx->seats[seat_id].team_id == ctx->active_team : seat_id == ctx->active_seat;
}
uint32_t aow_input_device_seat(const aow_input_ctx_t *ctx, aow_input_source_t source, int32_t instance_id)
{
    if (!ctx) return AOW_INPUT_NO_SEAT;
    for (size_t i = 0; i < AOW_INPUT_MAX_SEATS; ++i) {
        const aow_input_seat_t *s = &ctx->seats[i];
        if (((source == AOW_INPUT_SOURCE_KBM && s->owns_kbm) ||
             (source == AOW_INPUT_SOURCE_TOUCH && s->owns_touch) ||
             (source == AOW_INPUT_SOURCE_CONTROLLER && instance_id >= 0 && s->controller_instance_id == instance_id)) &&
            aow_input_seat_can_act(ctx, (uint32_t)i)) return (uint32_t)i;
    }
    return AOW_INPUT_NO_SEAT;
}

bool aow_input_open_radial(aow_input_ctx_t *ctx, aow_input_source_t source,
                           uint32_t seat_id, int32_t device, float x, float y)
{
    if (!ctx || !ctx->radial_menu || ctx->radial.open || !aow_input_seat_can_act(ctx, seat_id)) return false;
    aow_radial_open(&ctx->radial, ctx->mode, x, y, 24.0f);
    if (!ctx->radial.open) return false;
    ctx->radial_source = source; ctx->radial_seat = seat_id; ctx->radial_device = device;
    return true;
}
void aow_input_cancel_radial(aow_input_ctx_t *ctx)
{
    if (!ctx) return;
    aow_radial_close(&ctx->radial); ctx->radial_seat = AOW_INPUT_NO_SEAT; ctx->radial_finger_valid = false;
}
bool aow_input_release_radial(aow_input_ctx_t *ctx)
{
    aow_input_action_type_t type;
    if (!ctx || !ctx->radial.open) return false;
    uint32_t seat = ctx->radial_seat;
    bool selected = aow_radial_confirm_release(&ctx->radial, &type);
    ctx->radial_seat = AOW_INPUT_NO_SEAT; ctx->radial_finger_valid = false;
    if (!selected || !aow_input_seat_can_act(ctx, seat)) return false;
    return aow_input_emit(ctx, (aow_input_action_t){.type = type}, AOW_INPUT_SOURCE_RADIAL, seat, ctx->tick);
}

static bool key_equal(const char *a, const char *b)
{
    if (!a || !b) return false;
    while (*a && *b) {
        unsigned char x = (unsigned char)*a++, y = (unsigned char)*b++;
        if (x >= 'A' && x <= 'Z') x = (unsigned char)(x + ('a' - 'A'));
        if (y >= 'A' && y <= 'Z') y = (unsigned char)(y + ('a' - 'A'));
        if (x != y) return false;
    }
    return *a == *b;
}
static aow_input_action_type_t key_action(const char *name)
{
    static const struct { const char *name; aow_input_action_type_t action; } keys[] = {
        {"enter", AOW_INPUT_ACTION_CONFIRM}, {"return", AOW_INPUT_ACTION_CONFIRM}, {"space", AOW_INPUT_ACTION_CONFIRM},
        {"tab", AOW_INPUT_ACTION_NEXT_UNIT}, {"n", AOW_INPUT_ACTION_NEXT_UNIT},
        {"g", AOW_INPUT_ACTION_GUARD}, {"w", AOW_INPUT_ACTION_WAIT}, {"a", AOW_INPUT_ACTION_ATTACK},
        {"s", AOW_INPUT_ACTION_OPEN_SPELLBOOK}, {"d", AOW_INPUT_ACTION_OPEN_DIPLOMACY},
        {"c", AOW_INPUT_ACTION_CAST_SPELL}, {"u", AOW_INPUT_ACTION_TOGGLE_LAYER},
        {"m", AOW_INPUT_ACTION_TOGGLE_MINIMAP}, {"f12", AOW_INPUT_ACTION_SCREENSHOT},
        {"f5", AOW_INPUT_ACTION_QUICKSAVE}, {"f9", AOW_INPUT_ACTION_QUICKLOAD},
        {"esc", AOW_INPUT_ACTION_CANCEL_OR_MENU}, {"escape", AOW_INPUT_ACTION_CANCEL_OR_MENU},
        {"up", AOW_INPUT_ACTION_NAV_UP}, {"down", AOW_INPUT_ACTION_NAV_DOWN},
        {"left", AOW_INPUT_ACTION_NAV_LEFT}, {"right", AOW_INPUT_ACTION_NAV_RIGHT},
        {"+", AOW_INPUT_ACTION_ZOOM_IN}, {"=", AOW_INPUT_ACTION_ZOOM_IN}, {"-", AOW_INPUT_ACTION_ZOOM_OUT}
    };
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i)
        if (key_equal(name, keys[i].name)) return keys[i].action;
    return AOW_INPUT_ACTION_NONE;
}
bool aow_input_key_known(const char *name) { return key_action(name) != AOW_INPUT_ACTION_NONE; }
bool aow_input_press_key(aow_input_ctx_t *ctx, const char *name,
                         aow_input_source_t source, uint32_t seat_id, uint64_t tick)
{
    aow_input_action_type_t type = key_action(name);
    if (!ctx || type == AOW_INPUT_ACTION_NONE) return false;
    if (type == AOW_INPUT_ACTION_CANCEL_OR_MENU) {
        if (ctx->radial.open) { aow_input_cancel_radial(ctx); return true; }
        if (ctx->cheat_sheet_visible) { ctx->cheat_sheet_visible = false; return true; }
    }
    if (type == AOW_INPUT_ACTION_CONFIRM && ctx->mode == AOW_INPUT_MODE_STRATEGIC)
        type = AOW_INPUT_ACTION_END_TURN;
    aow_input_action_t action = {.type = type};
    if (type == AOW_INPUT_ACTION_TOGGLE_LAYER)
        action.layer = (ctx->current_layer + 1) % 3;
    if (type == AOW_INPUT_ACTION_ZOOM_IN || type == AOW_INPUT_ACTION_ZOOM_OUT)
        action.zoom = aow_input_clamp_zoom(type == AOW_INPUT_ACTION_ZOOM_IN
                                           ? ctx->zoom * 1.1f : ctx->zoom / 1.1f);
    if (!aow_input_emit(ctx, action, source, seat_id, tick)) return false;
    if (type == AOW_INPUT_ACTION_TOGGLE_LAYER) ctx->current_layer = action.layer;
    if (action.zoom) ctx->touch.zoom = ctx->zoom = action.zoom;
    return true;
}

bool aow_input_is_touch_mouse_event(const union SDL_Event *ev)
{
    if (!ev) return false;
    switch (ev->type) {
    case SDL_MOUSEMOTION: return ev->motion.which == SDL_TOUCH_MOUSEID;
    case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP: return ev->button.which == SDL_TOUCH_MOUSEID;
    case SDL_MOUSEWHEEL: return ev->wheel.which == SDL_TOUCH_MOUSEID;
    default: return false;
    }
}
static void touch_gesture(aow_input_ctx_t *ctx, aow_touch_gesture_t g, uint32_t seat)
{
    aow_input_action_t a = {.x = (int32_t)g.x, .y = (int32_t)g.y, .dx = g.dx, .dy = g.dy};
    switch (g.type) {
    case AOW_TOUCH_GESTURE_TAP: case AOW_TOUCH_GESTURE_DOUBLE_TAP: a.type = AOW_INPUT_ACTION_SELECT_OR_MOVE; break;
    case AOW_TOUCH_GESTURE_TWO_FINGER_TAP:
        if (aow_input_open_radial(ctx, AOW_INPUT_SOURCE_TOUCH, seat, -1, g.x, g.y)) return;
        a.type = AOW_INPUT_ACTION_INSPECT_OR_CONTEXT;
        break;
    case AOW_TOUCH_GESTURE_LONG_PRESS: a.type = AOW_INPUT_ACTION_INSPECT_OR_CONTEXT; break;
    case AOW_TOUCH_GESTURE_PAN: a.type = AOW_INPUT_ACTION_PAN_DELTA; break;
    case AOW_TOUCH_GESTURE_PINCH_ZOOM:
        ctx->zoom = aow_input_clamp_zoom(g.zoom); a.zoom = ctx->zoom; a.type = AOW_INPUT_ACTION_ZOOM_SET; break;
    default: return;
    }
    (void)aow_input_emit(ctx, a, AOW_INPUT_SOURCE_TOUCH, seat, ctx->tick);
}
static unsigned key_pan(SDL_Keycode key)
{
    switch (key) {
    case SDLK_w: return PAN_W; case SDLK_s: return PAN_S; case SDLK_a: return PAN_A; case SDLK_d: return PAN_D;
    case SDLK_UP: return PAN_UP; case SDLK_DOWN: return PAN_DOWN; case SDLK_LEFT: return PAN_LEFT; case SDLK_RIGHT: return PAN_RIGHT;
    default: return 0;
    }
}
static const char *sdl_key_name(SDL_Keycode key)
{
    switch (key) {
    case SDLK_RETURN: case SDLK_KP_ENTER: return "enter"; case SDLK_SPACE: return "space";
    case SDLK_TAB: return "tab"; case SDLK_ESCAPE: return "esc";
    case SDLK_UP: return "up"; case SDLK_DOWN: return "down"; case SDLK_LEFT: return "left"; case SDLK_RIGHT: return "right";
    case SDLK_PLUS: case SDLK_EQUALS: case SDLK_KP_PLUS: return "+"; case SDLK_MINUS: case SDLK_KP_MINUS: return "-";
    case SDLK_F12: return "f12"; case SDLK_F5: return "f5"; case SDLK_F9: return "f9";
    case SDLK_n: return "n"; case SDLK_g: return "g"; case SDLK_w: return "w"; case SDLK_a: return "a";
    case SDLK_s: return "s"; case SDLK_d: return "d"; case SDLK_c: return "c"; case SDLK_u: return "u"; case SDLK_m: return "m";
    default: return NULL;
    }
}

bool aow_input_handle_sdl_event(aow_input_ctx_t *ctx, const union SDL_Event *ev)
{
    if (!ctx || !ev || aow_input_is_touch_mouse_event(ev)) return false;
    uint32_t seat = aow_input_device_seat(ctx, AOW_INPUT_SOURCE_KBM, -1);
    switch (ev->type) {
    case SDL_KEYDOWN: case SDL_KEYUP: {
        unsigned bit = key_pan(ev->key.keysym.sym);
        if (ev->type == SDL_KEYUP) { ctx->pan_keys &= ~bit; return bit != 0; }
        if (seat == AOW_INPUT_NO_SEAT) return false;
        if (bit && aow_input_is_camera_mode(ctx->mode)) {
            ctx->pan_keys |= bit;
            if (bit == PAN_A || bit >= PAN_UP || ev->key.repeat) return true;
        }
        const char *name = sdl_key_name(ev->key.keysym.sym);
        return name && aow_input_press_key(ctx, name, AOW_INPUT_SOURCE_KBM, seat, ctx->tick);
    }
    case SDL_MOUSEMOTION:
        if (seat == AOW_INPUT_NO_SEAT) return false;
        ctx->mouse_x = ev->motion.x; ctx->mouse_y = ev->motion.y; ctx->mouse_valid = true;
        if (ctx->radial.open && ctx->radial_source == AOW_INPUT_SOURCE_KBM && ctx->radial_seat == seat)
            aow_radial_aim(&ctx->radial, (float)ctx->mouse_x - ctx->radial.center_x, (float)ctx->mouse_y - ctx->radial.center_y);
        return true;
    case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP:
        if (seat == AOW_INPUT_NO_SEAT) return false;
        ctx->mouse_x = ev->button.x; ctx->mouse_y = ev->button.y; ctx->mouse_valid = true;
        if (ev->button.button == SDL_BUTTON_MIDDLE) {
            if (ev->type == SDL_MOUSEBUTTONDOWN) return aow_input_open_radial(ctx, AOW_INPUT_SOURCE_KBM, seat, (int32_t)ev->button.which, (float)ev->button.x, (float)ev->button.y);
            if (ctx->radial.open && ctx->radial_source == AOW_INPUT_SOURCE_KBM && ctx->radial_seat == seat && ctx->radial_device == (int32_t)ev->button.which) {
                aow_radial_aim(&ctx->radial, (float)ev->button.x - ctx->radial.center_x, (float)ev->button.y - ctx->radial.center_y);
                (void)aow_input_release_radial(ctx); return true;
            }
            return false;
        }
        if (ev->type == SDL_MOUSEBUTTONDOWN && (ev->button.button == SDL_BUTTON_LEFT || ev->button.button == SDL_BUTTON_RIGHT)) {
            aow_input_action_t a = {.type = ev->button.button == SDL_BUTTON_LEFT ? AOW_INPUT_ACTION_SELECT_OR_MOVE : AOW_INPUT_ACTION_INSPECT_OR_CONTEXT, .x = ev->button.x, .y = ev->button.y};
            return aow_input_emit(ctx, a, AOW_INPUT_SOURCE_KBM, seat, ctx->tick);
        }
        return false;
    case SDL_MOUSEWHEEL: {
        if (seat == AOW_INPUT_NO_SEAT || !ev->wheel.y) return false;
        int y = ev->wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -ev->wheel.y : ev->wheel.y;
        float zoom = ctx->zoom;
        while (y > 0 && zoom < AOW_INPUT_MAX_ZOOM) { zoom = aow_input_clamp_zoom(zoom * 1.1f); --y; }
        while (y < 0 && zoom > AOW_INPUT_MIN_ZOOM) { zoom = aow_input_clamp_zoom(zoom / 1.1f); ++y; }
        ctx->zoom = zoom; ctx->touch.zoom = zoom;
        return aow_input_emit(ctx, (aow_input_action_t){.type = AOW_INPUT_ACTION_ZOOM_SET, .zoom = zoom}, AOW_INPUT_SOURCE_KBM, seat, ctx->tick);
    }
    case SDL_FINGERDOWN: case SDL_FINGERMOTION: case SDL_FINGERUP: {
        seat = aow_input_device_seat(ctx, AOW_INPUT_SOURCE_TOUCH, -1);
        if (!ctx->touch_enabled || seat == AOW_INPUT_NO_SEAT) return false;
        if (ctx->touch_device_valid && ctx->touch_device != (int64_t)ev->tfinger.touchId) return false;
        float x = ev->tfinger.x * (float)ctx->width, y = ev->tfinger.y * (float)ctx->height;
        int64_t finger = (int64_t)ev->tfinger.fingerId;
        if (ev->type == SDL_FINGERDOWN) {
            ctx->touch_device = (int64_t)ev->tfinger.touchId; ctx->touch_device_valid = true;
            if (ctx->radial.open && ctx->radial_source == AOW_INPUT_SOURCE_TOUCH &&
                !ctx->radial_finger_valid && ctx->radial_seat == seat) {
                ctx->radial_finger = finger;
                ctx->radial_finger_valid = true;
                return true;
            }
            aow_touch_finger_down(&ctx->touch, finger, x, y, ctx->now_ms);
        } else if (ev->type == SDL_FINGERMOTION) {
            if (ctx->radial.open && ctx->radial_source == AOW_INPUT_SOURCE_TOUCH && ctx->radial_finger_valid && ctx->radial_finger == finger)
                aow_radial_aim(&ctx->radial, x - ctx->radial.center_x, y - ctx->radial.center_y);
            else
                touch_gesture(ctx, aow_touch_finger_motion(&ctx->touch, finger, x, y, ctx->now_ms), seat);
        } else {
            aow_touch_gesture_t gesture = aow_touch_finger_up(&ctx->touch, finger, x, y, ctx->now_ms);
            if (ctx->radial.open && ctx->radial_source == AOW_INPUT_SOURCE_TOUCH && ctx->radial_finger_valid && ctx->radial_finger == finger) {
                aow_radial_aim(&ctx->radial, x - ctx->radial.center_x, y - ctx->radial.center_y); (void)aow_input_release_radial(ctx);
            } else touch_gesture(ctx, gesture, seat);
            if (!ctx->touch.count) ctx->touch_device_valid = false;
        }
        return true;
    }
    default: return aow_input_controller_handle_sdl(ctx, ev);
    }
}
void aow_input_update(aow_input_ctx_t *ctx, float dt_sec, uint64_t now_ms)
{
    if (!ctx) return;
    ctx->now_ms = now_ms;
    ctx->pan_x = ctx->pan_y = 0.0f;
    if (aow_input_is_camera_mode(ctx->mode) && !ctx->radial.open && aow_input_device_seat(ctx, AOW_INPUT_SOURCE_KBM, -1) != AOW_INPUT_NO_SEAT) {
        int x = !!(ctx->pan_keys & (PAN_D | PAN_RIGHT)) - !!(ctx->pan_keys & (PAN_A | PAN_LEFT));
        int y = !!(ctx->pan_keys & (PAN_S | PAN_DOWN)) - !!(ctx->pan_keys & (PAN_W | PAN_UP));
        if (ctx->edge_scroll_enabled && ctx->mouse_valid && ctx->width && ctx->height && ctx->mouse_x >= 0 && ctx->mouse_y >= 0 && (unsigned)ctx->mouse_x < ctx->width && (unsigned)ctx->mouse_y < ctx->height) {
            x += ((unsigned)ctx->mouse_x >= ctx->width - (ctx->edge_scroll_margin_px < ctx->width ? ctx->edge_scroll_margin_px : ctx->width)) - ((unsigned)ctx->mouse_x < ctx->edge_scroll_margin_px);
            y += ((unsigned)ctx->mouse_y >= ctx->height - (ctx->edge_scroll_margin_px < ctx->height ? ctx->edge_scroll_margin_px : ctx->height)) - ((unsigned)ctx->mouse_y < ctx->edge_scroll_margin_px);
        }
        ctx->pan_x = (float)((x > 0) - (x < 0)) * ctx->edge_scroll_speed;
        ctx->pan_y = (float)((y > 0) - (y < 0)) * ctx->edge_scroll_speed;
    }
    uint32_t seat = aow_input_device_seat(ctx, AOW_INPUT_SOURCE_TOUCH, -1);
    if (ctx->touch_enabled && seat != AOW_INPUT_NO_SEAT) touch_gesture(ctx, aow_touch_update(&ctx->touch, dt_sec, now_ms), seat);
    aow_input_controller_update(ctx, dt_sec, now_ms);
}
