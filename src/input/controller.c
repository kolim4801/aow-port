/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aow_input.h"
#include <SDL.h>
#include <math.h>
#include <string.h>

static float normalized(int16_t value)
{
    return (float)value / (value < 0 ? 32768.0f : 32767.0f);
}

void aow_controller_apply_radial_deadzone(int16_t raw_x, int16_t raw_y,
                                          float inner_dz, float outer_dz,
                                          float *out_x, float *out_y)
{
    if (!out_x || !out_y) return;
    if (!isfinite(inner_dz)) inner_dz = 0.15f;
    inner_dz = fminf(0.95f, fmaxf(0.0f, inner_dz));
    if (!isfinite(outer_dz) || outer_dz <= inner_dz + 0.01f)
        outer_dz = inner_dz + 0.01f < 0.95f ? 0.95f : 1.0f;
    outer_dz = fminf(outer_dz, 1.0f);

    const float x = normalized(raw_x), y = normalized(raw_y);
    const float mag = hypotf(x, y);
    if (mag <= inner_dz || mag <= 1e-6f) {
        *out_x = *out_y = 0.0f;
        return;
    }
    const float scale = fminf(1.0f, (mag - inner_dz) / (outer_dz - inner_dz));
    *out_x = (x / mag) * scale;
    *out_y = (y / mag) * scale;
}

static aow_input_controller_t *lookup(aow_input_ctx_t *ctx, int32_t id)
{
    if (!ctx || id < 0) return NULL;
    for (size_t i = 0; i < AOW_INPUT_MAX_CONTROLLERS; ++i) {
        aow_input_controller_t *pad = &ctx->controllers[i];
        if (pad->connected && pad->instance_id == id) return pad;
    }
    return NULL;
}

static bool owns_radial(const aow_input_ctx_t *ctx, int32_t id)
{
    return ctx->radial.open && ctx->radial_source == AOW_INPUT_SOURCE_CONTROLLER &&
           ctx->radial_device == id;
}

static uint32_t live_seat(const aow_input_ctx_t *ctx, int32_t id)
{
    return ctx->controller_enabled
        ? aow_input_device_seat(ctx, AOW_INPUT_SOURCE_CONTROLLER, id)
        : AOW_INPUT_NO_SEAT;
}

bool aow_input_controller_connect(aow_input_ctx_t *ctx, int32_t instance_id)
{
    if (!ctx || instance_id < 0) return false;
    if (lookup(ctx, instance_id)) return true;
    for (size_t i = 0; i < AOW_INPUT_MAX_CONTROLLERS; ++i) {
        if (ctx->controllers[i].connected) continue;
        ctx->controllers[i] = (aow_input_controller_t){
            .connected = true, .instance_id = instance_id,
            .cursor_valid = ctx->width && ctx->height,
            .cursor_x = ctx->width * 0.5f, .cursor_y = ctx->height * 0.5f
        };
        return true;
    }
    return false;
}

bool aow_input_controller_disconnect(aow_input_ctx_t *ctx, int32_t instance_id)
{
    aow_input_controller_t *pad = lookup(ctx, instance_id);
    if (!pad) return false;
    if (owns_radial(ctx, instance_id)) aow_input_cancel_radial(ctx);
    if (pad->handle) SDL_GameControllerClose(pad->handle);
    *pad = (aow_input_controller_t){0};
    return true;
}

static bool open_device(aow_input_ctx_t *ctx, int index)
{
    if (index < 0 || !SDL_IsGameController(index)) return false;
    SDL_GameController *handle = SDL_GameControllerOpen(index);
    if (!handle) return false;
    SDL_Joystick *joystick = SDL_GameControllerGetJoystick(handle);
    const SDL_JoystickID id = joystick ? SDL_JoystickInstanceID(joystick) : -1;
    if (!aow_input_controller_connect(ctx, id)) {
        SDL_GameControllerClose(handle);
        return false;
    }
    aow_input_controller_t *pad = lookup(ctx, id);
    if (pad->handle) SDL_GameControllerClose(handle);
    else pad->handle = handle;
    return true;
}

bool aow_input_controller_start(aow_input_ctx_t *ctx)
{
    if (!ctx) return false;
    /* Take one SDL reference per context, even when another caller started SDL. */
    if (!ctx->controller_subsystem) {
        SDL_SetMainReady();
        if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) return false;
        ctx->controller_subsystem = true;
    }
    const int count = SDL_NumJoysticks();
    for (int i = 0; i < count; ++i) (void)open_device(ctx, i);
    return true;
}

void aow_input_controller_stop(aow_input_ctx_t *ctx)
{
    if (!ctx) return;
    for (size_t i = 0; i < AOW_INPUT_MAX_CONTROLLERS; ++i) {
        aow_input_controller_t *pad = &ctx->controllers[i];
        if (pad->connected) aow_input_controller_disconnect(ctx, pad->instance_id);
    }
    if (ctx->controller_subsystem) SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
    ctx->controller_subsystem = false;
}

static void clear_repeats(aow_input_controller_t *pad)
{
    memset(pad->repeat_at_ms, 0, sizeof(pad->repeat_at_ms));
}

void aow_input_controller_reset(aow_input_ctx_t *ctx)
{
    if (!ctx) return;
    for (size_t i = 0; i < AOW_INPUT_MAX_CONTROLLERS; ++i) {
        aow_input_controller_t *pad = &ctx->controllers[i];
        if (!pad->connected) continue;
        memset(pad->axes, 0, sizeof(pad->axes));
        memset(pad->pressed, 0, sizeof(pad->pressed));
        clear_repeats(pad);
        if (owns_radial(ctx, pad->instance_id)) aow_input_cancel_radial(ctx);
    }
}

static void stick(const aow_input_controller_t *pad, aow_controller_axis_t first,
                  float *x, float *y)
{
    aow_controller_apply_radial_deadzone(pad->axes[first], pad->axes[first + 1],
                                         0.15f, 0.95f, x, y);
}

static void aim(aow_input_ctx_t *ctx, const aow_input_controller_t *pad)
{
    float x, y;
    stick(pad, AOW_CONTROLLER_AXIS_RIGHT_X, &x, &y);
    aow_radial_aim(&ctx->radial, x, y);
}

bool aow_input_controller_axis(aow_input_ctx_t *ctx, int32_t instance_id,
                               aow_controller_axis_t axis, int16_t value)
{
    aow_input_controller_t *pad = lookup(ctx, instance_id);
    if (!pad || (unsigned)axis >= AOW_CONTROLLER_AXIS_COUNT) return false;
    pad->axes[axis] = value;
    const uint32_t seat = live_seat(ctx, instance_id);
    if (seat == AOW_INPUT_NO_SEAT) return false;
    if (axis >= AOW_CONTROLLER_AXIS_RIGHT_X && owns_radial(ctx, instance_id) &&
        ctx->radial_seat == seat) aim(ctx, pad);
    return true;
}

static const aow_input_action_type_t nav[] = {
    AOW_INPUT_ACTION_NAV_UP, AOW_INPUT_ACTION_NAV_DOWN,
    AOW_INPUT_ACTION_NAV_LEFT, AOW_INPUT_ACTION_NAV_RIGHT
};

static bool emit(aow_input_ctx_t *ctx, uint32_t seat, aow_input_action_t action)
{
    return aow_input_emit(ctx, action, AOW_INPUT_SOURCE_CONTROLLER, seat, ctx->tick);
}

static float pixel(float position, unsigned extent)
{
    return extent ? fminf(fmaxf(position, 0.0f), (float)(extent - 1)) : 0.0f;
}

static void move_cursor(const aow_input_ctx_t *ctx, aow_input_controller_t *pad,
                        float dx, float dy)
{
    if (!pad->cursor_valid && ctx->width && ctx->height) {
        pad->cursor_x = ctx->width * 0.5f;
        pad->cursor_y = ctx->height * 0.5f;
        pad->cursor_valid = true;
    }
    pad->cursor_x = pixel(pad->cursor_x + dx, ctx->width);
    pad->cursor_y = pixel(pad->cursor_y + dy, ctx->height);
}

bool aow_input_controller_button(aow_input_ctx_t *ctx, int32_t instance_id,
                                 aow_controller_button_t button, bool pressed,
                                 uint64_t now_ms)
{
    aow_input_controller_t *pad = lookup(ctx, instance_id);
    if (!pad || (unsigned)button >= AOW_CONTROLLER_BUTTON_COUNT) return false;
    const uint32_t seat = live_seat(ctx, instance_id);
    const bool changed = pad->pressed[button] != pressed;
    pad->pressed[button] = pressed;
    if (owns_radial(ctx, instance_id) && seat != ctx->radial_seat)
        aow_input_cancel_radial(ctx);
    if (seat == AOW_INPUT_NO_SEAT) {
        clear_repeats(pad);
        return false;
    }
    if (!changed) return true;
    if (button >= AOW_CONTROLLER_BUTTON_DPAD_UP && button <= AOW_CONTROLLER_BUTTON_DPAD_RIGHT) {
        const unsigned dir = button - AOW_CONTROLLER_BUTTON_DPAD_UP;
        pad->repeat_at_ms[dir] = pressed && now_ms <= UINT64_MAX - 320 ? now_ms + 320 : 0;
        return !pressed || emit(ctx, seat, (aow_input_action_t){.type = nav[dir]});
    }
    if (!pressed) {
        if (button == AOW_CONTROLLER_BUTTON_LT && owns_radial(ctx, instance_id))
            (void)aow_input_release_radial(ctx);
        return true;
    }

    move_cursor(ctx, pad, 0.0f, 0.0f);
    const bool camera = aow_input_is_camera_mode(ctx->mode);
    aow_input_action_t action = {0};
    switch (button) {
    case AOW_CONTROLLER_BUTTON_A:
        action.type = camera ? AOW_INPUT_ACTION_SELECT_OR_MOVE : AOW_INPUT_ACTION_CONFIRM;
        break;
    case AOW_CONTROLLER_BUTTON_B:
        if (owns_radial(ctx, instance_id)) {
            aow_input_cancel_radial(ctx);
            return true;
        }
        if (ctx->cheat_sheet_visible) {
            ctx->cheat_sheet_visible = false;
            return true;
        }
        action.type = camera ? AOW_INPUT_ACTION_INSPECT_OR_CONTEXT : AOW_INPUT_ACTION_CANCEL_OR_MENU;
        break;
    case AOW_CONTROLLER_BUTTON_X:
        action.type = ctx->mode == AOW_INPUT_MODE_TACTICAL ? AOW_INPUT_ACTION_ATTACK :
                      ctx->mode == AOW_INPUT_MODE_STRATEGIC ? AOW_INPUT_ACTION_HERO_ABILITIES :
                      AOW_INPUT_ACTION_CONFIRM;
        break;
    case AOW_CONTROLLER_BUTTON_Y:
        switch (ctx->mode) {
        case AOW_INPUT_MODE_TACTICAL: action.type = AOW_INPUT_ACTION_CAST_SPELL; break;
        case AOW_INPUT_MODE_STRATEGIC:
        case AOW_INPUT_MODE_CITY:
        case AOW_INPUT_MODE_SPELLBOOK: action.type = AOW_INPUT_ACTION_OPEN_SPELLBOOK; break;
        case AOW_INPUT_MODE_EDITOR: action.type = AOW_INPUT_ACTION_TOGGLE_MINIMAP; break;
        default: return false;
        }
        break;
    case AOW_CONTROLLER_BUTTON_LB: action.type = AOW_INPUT_ACTION_CYCLE_PREV; break;
    case AOW_CONTROLLER_BUTTON_RB: action.type = AOW_INPUT_ACTION_CYCLE_NEXT; break;
    case AOW_CONTROLLER_BUTTON_LT:
        if (!aow_input_open_radial(ctx, AOW_INPUT_SOURCE_CONTROLLER, seat, instance_id,
                                   pad->cursor_x, pad->cursor_y)) return false;
        ctx->radial.center_deadzone = 0.25f;
        aim(ctx, pad);
        return true;
    case AOW_CONTROLLER_BUTTON_RT:
        action.type = ctx->mode == AOW_INPUT_MODE_STRATEGIC ? AOW_INPUT_ACTION_END_TURN :
                      ctx->mode == AOW_INPUT_MODE_TACTICAL ? AOW_INPUT_ACTION_FAST_FORWARD :
                      AOW_INPUT_ACTION_CONFIRM;
        break;
    case AOW_CONTROLLER_BUTTON_BACK:
        ctx->cheat_sheet_visible = !ctx->cheat_sheet_visible;
        action.type = AOW_INPUT_ACTION_TOGGLE_CHEAT_SHEET;
        break;
    case AOW_CONTROLLER_BUTTON_START: action.type = AOW_INPUT_ACTION_PAUSE_MENU; break;
    default: return false;
    }
    if (camera && (button == AOW_CONTROLLER_BUTTON_A || button == AOW_CONTROLLER_BUTTON_B)) {
        action.x = (int32_t)pad->cursor_x;
        action.y = (int32_t)pad->cursor_y;
    }
    return emit(ctx, seat, action);
}

bool aow_input_controller_trigger(aow_input_ctx_t *ctx, int32_t instance_id,
                                  aow_controller_button_t trigger, int16_t value,
                                  uint64_t now_ms)
{
    aow_input_controller_t *pad = lookup(ctx, instance_id);
    if (!pad || (trigger != AOW_CONTROLLER_BUTTON_LT && trigger != AOW_CONTROLLER_BUTTON_RT))
        return false;
    const bool pressed = pad->pressed[trigger] ? value > 12000 : value >= 16000;
    return aow_input_controller_button(ctx, instance_id, trigger, pressed, now_ms);
}

static void repeat_dpad(aow_input_ctx_t *ctx, aow_input_controller_t *pad,
                        uint32_t seat, uint64_t now_ms)
{
    for (unsigned dir = 0; dir < 4; ++dir) {
        uint64_t *next = &pad->repeat_at_ms[dir];
        if (!pad->pressed[AOW_CONTROLLER_BUTTON_DPAD_UP + dir] || !*next || now_ms < *next)
            continue;
        /* Preserve the repeat phase, dropping excess events after a long stall. */
        const uint64_t overdue = now_ms - *next;
        const uint64_t due = 1 + overdue / 95;
        for (unsigned n = 0; n < 4 && n < due; ++n)
            if (!emit(ctx, seat, (aow_input_action_t){.type = nav[dir]})) break;
        const uint64_t delay = 95 - overdue % 95;
        *next = now_ms <= UINT64_MAX - delay ? now_ms + delay : 0;
    }
}

void aow_input_controller_update(aow_input_ctx_t *ctx, float dt_sec, uint64_t now_ms)
{
    if (!ctx) return;
    const bool camera = aow_input_is_camera_mode(ctx->mode);
    for (size_t i = 0; i < AOW_INPUT_MAX_CONTROLLERS; ++i) {
        aow_input_controller_t *pad = &ctx->controllers[i];
        if (!pad->connected) continue;
        const uint32_t seat = live_seat(ctx, pad->instance_id);
        if (owns_radial(ctx, pad->instance_id) && seat != ctx->radial_seat)
            aow_input_cancel_radial(ctx);
        if (seat == AOW_INPUT_NO_SEAT) {
            clear_repeats(pad);
            continue;
        }
        repeat_dpad(ctx, pad, seat, now_ms);
        float x, y;
        stick(pad, AOW_CONTROLLER_AXIS_LEFT_X, &x, &y);
        if (dt_sec > 0.0f && (x != 0.0f || y != 0.0f)) {
            const float distance = ctx->edge_scroll_speed * dt_sec;
            move_cursor(ctx, pad, x * distance, y * distance);
            if (camera)
                emit(ctx, seat, (aow_input_action_t){
                    .type = AOW_INPUT_ACTION_PAN_DELTA, .dx = x * distance, .dy = y * distance
                });
        }
        if (owns_radial(ctx, pad->instance_id)) {
            aim(ctx, pad);
        } else if (camera && dt_sec > 0.0f) {
            stick(pad, AOW_CONTROLLER_AXIS_RIGHT_X, &x, &y);
            if (fabsf(y) > 0.0f) {
                ctx->zoom = aow_input_clamp_zoom(ctx->zoom * (1.0f - y * 1.2f * dt_sec));
                ctx->touch.zoom = ctx->zoom;
                emit(ctx, seat, (aow_input_action_t){
                    .type = AOW_INPUT_ACTION_ZOOM_SET, .zoom = ctx->zoom
                });
            }
        }
    }
}

static aow_controller_button_t map_button(Uint8 button)
{
    switch (button) {
    case SDL_CONTROLLER_BUTTON_A: return AOW_CONTROLLER_BUTTON_A;
    case SDL_CONTROLLER_BUTTON_B: return AOW_CONTROLLER_BUTTON_B;
    case SDL_CONTROLLER_BUTTON_X: return AOW_CONTROLLER_BUTTON_X;
    case SDL_CONTROLLER_BUTTON_Y: return AOW_CONTROLLER_BUTTON_Y;
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return AOW_CONTROLLER_BUTTON_LB;
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return AOW_CONTROLLER_BUTTON_RB;
    case SDL_CONTROLLER_BUTTON_BACK: return AOW_CONTROLLER_BUTTON_BACK;
    case SDL_CONTROLLER_BUTTON_START: return AOW_CONTROLLER_BUTTON_START;
    case SDL_CONTROLLER_BUTTON_DPAD_UP: return AOW_CONTROLLER_BUTTON_DPAD_UP;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return AOW_CONTROLLER_BUTTON_DPAD_DOWN;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return AOW_CONTROLLER_BUTTON_DPAD_LEFT;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return AOW_CONTROLLER_BUTTON_DPAD_RIGHT;
    default: return AOW_CONTROLLER_BUTTON_COUNT;
    }
}

bool aow_input_controller_handle_sdl(aow_input_ctx_t *ctx, const union SDL_Event *ev)
{
    if (!ctx || !ev) return false;
    switch (ev->type) {
    case SDL_CONTROLLERDEVICEADDED:
        return open_device(ctx, ev->cdevice.which);
    case SDL_CONTROLLERDEVICEREMOVED:
        return aow_input_controller_disconnect(ctx, ev->cdevice.which);
    case SDL_CONTROLLERBUTTONDOWN:
    case SDL_CONTROLLERBUTTONUP:
        return aow_input_controller_button(ctx, ev->cbutton.which, map_button(ev->cbutton.button),
                                           ev->type == SDL_CONTROLLERBUTTONDOWN, ctx->now_ms);
    case SDL_CONTROLLERAXISMOTION: {
        const SDL_ControllerAxisEvent *event = &ev->caxis;
        aow_controller_axis_t axis;
        switch (event->axis) {
        case SDL_CONTROLLER_AXIS_LEFTX: axis = AOW_CONTROLLER_AXIS_LEFT_X; break;
        case SDL_CONTROLLER_AXIS_LEFTY: axis = AOW_CONTROLLER_AXIS_LEFT_Y; break;
        case SDL_CONTROLLER_AXIS_RIGHTX: axis = AOW_CONTROLLER_AXIS_RIGHT_X; break;
        case SDL_CONTROLLER_AXIS_RIGHTY: axis = AOW_CONTROLLER_AXIS_RIGHT_Y; break;
        case SDL_CONTROLLER_AXIS_TRIGGERLEFT:
        case SDL_CONTROLLER_AXIS_TRIGGERRIGHT:
            return aow_input_controller_trigger(ctx, event->which,
                event->axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT
                    ? AOW_CONTROLLER_BUTTON_LT : AOW_CONTROLLER_BUTTON_RT,
                event->value, ctx->now_ms);
        default: return false;
        }
        return aow_input_controller_axis(ctx, event->which, axis, event->value);
    }
    default: return false;
    }
}

#define ENTRY(key, label) { #key, AOW_CONTROLLER_BUTTON_##key, label }
#define COMMON_BUTTONS \
    ENTRY(LB, "Previous"), ENTRY(RB, "Next"), ENTRY(LT, "Hold for quick orders"), \
    ENTRY(BACK, "Toggle controls"), ENTRY(START, "Pause menu"), \
    { "D-pad Up", AOW_CONTROLLER_BUTTON_DPAD_UP, "Navigate up" }, \
    { "D-pad Down", AOW_CONTROLLER_BUTTON_DPAD_DOWN, "Navigate down" }, \
    { "D-pad Left", AOW_CONTROLLER_BUTTON_DPAD_LEFT, "Navigate left" }, \
    { "D-pad Right", AOW_CONTROLLER_BUTTON_DPAD_RIGHT, "Navigate right" }
#define UI_BUTTONS \
    ENTRY(A, "Confirm"), ENTRY(B, "Cancel or menu"), ENTRY(X, "Confirm"), \
    ENTRY(RT, "Confirm"), COMMON_BUTTONS
#define MAP_BUTTONS ENTRY(A, "Select or move"), ENTRY(B, "Inspect or context"), COMMON_BUTTONS

static const aow_cheat_sheet_entry_t ui[] = { UI_BUTTONS };
static const aow_cheat_sheet_entry_t magic[] = { UI_BUTTONS, ENTRY(Y, "Open spellbook") };
static const aow_cheat_sheet_entry_t strategic[] = {
    MAP_BUTTONS, ENTRY(X, "Hero abilities"), ENTRY(Y, "Open spellbook"), ENTRY(RT, "End turn")
};
static const aow_cheat_sheet_entry_t tactical[] = {
    MAP_BUTTONS, ENTRY(X, "Attack"), ENTRY(Y, "Cast spell"), ENTRY(RT, "Fast forward")
};
static const aow_cheat_sheet_entry_t editor[] = {
    MAP_BUTTONS, ENTRY(X, "Confirm"), ENTRY(Y, "Toggle minimap"), ENTRY(RT, "Confirm")
};

#define SHEET(entries) { entries, sizeof(entries) / sizeof((entries)[0]) }

const aow_cheat_sheet_entry_t *aow_input_cheat_sheet_for_mode(aow_input_mode_t mode,
                                                              size_t *out_count)
{
    static const struct {
        const aow_cheat_sheet_entry_t *entries;
        size_t count;
    } sheets[AOW_INPUT_MODE_COUNT] = {
        [AOW_INPUT_MODE_MENU] = SHEET(ui),
        [AOW_INPUT_MODE_STRATEGIC] = SHEET(strategic),
        [AOW_INPUT_MODE_TACTICAL] = SHEET(tactical),
        [AOW_INPUT_MODE_CITY] = SHEET(magic),
        [AOW_INPUT_MODE_SPELLBOOK] = SHEET(magic),
        [AOW_INPUT_MODE_DIPLOMACY] = SHEET(ui),
        [AOW_INPUT_MODE_EDITOR] = SHEET(editor),
        [AOW_INPUT_MODE_MODAL] = SHEET(ui)
    };
    if ((unsigned)mode >= AOW_INPUT_MODE_COUNT) {
        if (out_count) *out_count = 0;
        return NULL;
    }
    if (out_count) *out_count = sheets[mode].count;
    return sheets[mode].entries;
}
