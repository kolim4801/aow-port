/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOW_INPUT_H
#define AOW_INPUT_H

#include "core/aow_core.h"

union SDL_Event;
struct _SDL_GameController;

#define AOW_INPUT_MAX_SEATS 12
#define AOW_INPUT_MAX_CONTROLLERS 12
#define AOW_INPUT_ACTION_CAPACITY 256
#define AOW_INPUT_TEXT_CAPACITY 128
#define AOW_INPUT_PI 3.14159265358979323846f
#define AOW_INPUT_MIN_ZOOM 0.5f
#define AOW_INPUT_MAX_ZOOM 4.0f
#define AOW_INPUT_NO_SEAT UINT32_MAX
#define AOW_TOUCH_MAX_POINTS 10
#define AOW_RADIAL_MAX_SLICES 8
#define AOW_REPLAY_VERSION UINT32_C(1)

typedef enum {
    AOW_INPUT_MODE_MENU, AOW_INPUT_MODE_STRATEGIC, AOW_INPUT_MODE_TACTICAL,
    AOW_INPUT_MODE_CITY, AOW_INPUT_MODE_SPELLBOOK, AOW_INPUT_MODE_DIPLOMACY,
    AOW_INPUT_MODE_EDITOR, AOW_INPUT_MODE_MODAL, AOW_INPUT_MODE_COUNT
} aow_input_mode_t;

typedef enum {
    AOW_INPUT_ACTION_NONE,
    AOW_INPUT_ACTION_SELECT_OR_MOVE, AOW_INPUT_ACTION_INSPECT_OR_CONTEXT,
    AOW_INPUT_ACTION_CONFIRM, AOW_INPUT_ACTION_CANCEL_OR_MENU,
    AOW_INPUT_ACTION_NAV_UP, AOW_INPUT_ACTION_NAV_DOWN,
    AOW_INPUT_ACTION_NAV_LEFT, AOW_INPUT_ACTION_NAV_RIGHT,
    AOW_INPUT_ACTION_CYCLE_PREV, AOW_INPUT_ACTION_CYCLE_NEXT,
    AOW_INPUT_ACTION_NEXT_UNIT, AOW_INPUT_ACTION_ZOOM_IN,
    AOW_INPUT_ACTION_ZOOM_OUT, AOW_INPUT_ACTION_ZOOM_SET,
    AOW_INPUT_ACTION_PAN_DELTA, AOW_INPUT_ACTION_TOGGLE_LAYER,
    AOW_INPUT_ACTION_TOGGLE_MINIMAP, AOW_INPUT_ACTION_TOGGLE_RADIAL,
    AOW_INPUT_ACTION_TOGGLE_CHEAT_SHEET,
    AOW_INPUT_ACTION_END_TURN, AOW_INPUT_ACTION_GUARD, AOW_INPUT_ACTION_WAIT,
    AOW_INPUT_ACTION_CAST_SPELL, AOW_INPUT_ACTION_OPEN_SPELLBOOK,
    AOW_INPUT_ACTION_OPEN_DIPLOMACY, AOW_INPUT_ACTION_ATTACK,
    AOW_INPUT_ACTION_DEFEND, AOW_INPUT_ACTION_SPECIAL_ABILITY,
    AOW_INPUT_ACTION_HERO_ABILITIES, AOW_INPUT_ACTION_SPLIT_MERGE_STACK,
    AOW_INPUT_ACTION_BUILD_OR_EXPLORE, AOW_INPUT_ACTION_RETREAT,
    AOW_INPUT_ACTION_AUTO_COMBAT, AOW_INPUT_ACTION_END_UNIT_TURN,
    AOW_INPUT_ACTION_CITY_BUILD, AOW_INPUT_ACTION_FAST_FORWARD,
    AOW_INPUT_ACTION_HEX_TARGET, AOW_INPUT_ACTION_SCREENSHOT,
    AOW_INPUT_ACTION_QUICKSAVE, AOW_INPUT_ACTION_QUICKLOAD,
    AOW_INPUT_ACTION_ASSERT_HASH, AOW_INPUT_ACTION_PAUSE_MENU,
    AOW_INPUT_ACTION_COUNT
} aow_input_action_type_t;

typedef enum {
    AOW_INPUT_SOURCE_KBM, AOW_INPUT_SOURCE_CONTROLLER, AOW_INPUT_SOURCE_TOUCH,
    AOW_INPUT_SOURCE_RADIAL, AOW_INPUT_SOURCE_SCRIPT, AOW_INPUT_SOURCE_REPLAY
} aow_input_source_t;

typedef struct {
    aow_input_action_type_t type;
    aow_input_mode_t mode;
    aow_input_source_t source;
    uint32_t seat_id;
    uint64_t tick;
    int32_t x, y;
    bool has_pos;
    float dx, dy;
    int32_t q, r, layer;
    float zoom;
    uint64_t hash;
    char text[AOW_INPUT_TEXT_CAPACITY];
} aow_input_action_t;

typedef enum {
    AOW_SEAT_MODE_SINGLE, AOW_SEAT_MODE_HOTSEAT, AOW_SEAT_MODE_ALLIED_COOP
} aow_input_seat_mode_t;

typedef struct {
    uint32_t seat_id, team_id;
    bool active, human, owns_kbm, owns_touch;
    int32_t controller_instance_id;
} aow_input_seat_t;

typedef enum {
    AOW_TOUCH_GESTURE_NONE, AOW_TOUCH_GESTURE_PAN, AOW_TOUCH_GESTURE_TAP,
    AOW_TOUCH_GESTURE_DOUBLE_TAP, AOW_TOUCH_GESTURE_LONG_PRESS,
    AOW_TOUCH_GESTURE_PINCH_ZOOM, AOW_TOUCH_GESTURE_TWO_FINGER_TAP
} aow_touch_gesture_type_t;

typedef struct {
    aow_touch_gesture_type_t type;
    float x, y, dx, dy, zoom;
} aow_touch_gesture_t;

typedef struct {
    int64_t finger_id;
    float start_x, start_y, x, y, prev_x, prev_y;
    uint64_t down_time_ms, last_motion_ms;
    bool active, moved_beyond_slop, suppress_tap, long_pressed;
} aow_touch_point_t;

typedef struct {
    aow_touch_point_t points[AOW_TOUCH_MAX_POINTS];
    size_t count;
    float slop, double_tap_distance, inertia_damping, zoom;
    uint64_t long_press_ms, double_tap_ms;
    float velocity_x, velocity_y;
    float last_tap_x, last_tap_y;
    uint64_t last_tap_ms;
    bool has_last_tap;
    float pinch_distance, pinch_zoom, mid_x, mid_y;
    uint64_t pair_start_ms;
    bool pair_active, pair_tap_possible, pinching;
} aow_touch_state_t;

void aow_touch_init(aow_touch_state_t *state);
void aow_touch_reset(aow_touch_state_t *state);
void aow_touch_finger_down(aow_touch_state_t *state, int64_t finger_id,
                           float x, float y, uint64_t now_ms);
aow_touch_gesture_t aow_touch_finger_motion(aow_touch_state_t *state,
                                            int64_t finger_id, float x, float y,
                                            uint64_t now_ms);
aow_touch_gesture_t aow_touch_finger_up(aow_touch_state_t *state,
                                        int64_t finger_id, float x, float y,
                                        uint64_t now_ms);
aow_touch_gesture_t aow_touch_update(aow_touch_state_t *state, float dt_sec,
                                     uint64_t now_ms);

typedef struct {
    aow_input_action_type_t action;
    const char *label;
} aow_radial_slice_t;

typedef struct {
    const aow_radial_slice_t *slices;
    size_t count;
    int highlighted;
    bool open;
    float center_x, center_y, center_deadzone, hysteresis_rad;
} aow_radial_menu_t;

void aow_radial_open(aow_radial_menu_t *menu, aow_input_mode_t mode,
                     float x, float y, float center_deadzone);
void aow_radial_aim(aow_radial_menu_t *menu, float dx, float dy);
void aow_radial_close(aow_radial_menu_t *menu);
bool aow_radial_confirm_release(aow_radial_menu_t *menu,
                                aow_input_action_type_t *out_action);

typedef enum {
    AOW_CONTROLLER_BUTTON_A, AOW_CONTROLLER_BUTTON_B, AOW_CONTROLLER_BUTTON_X,
    AOW_CONTROLLER_BUTTON_Y, AOW_CONTROLLER_BUTTON_LB, AOW_CONTROLLER_BUTTON_RB,
    AOW_CONTROLLER_BUTTON_BACK, AOW_CONTROLLER_BUTTON_START,
    AOW_CONTROLLER_BUTTON_DPAD_UP, AOW_CONTROLLER_BUTTON_DPAD_DOWN,
    AOW_CONTROLLER_BUTTON_DPAD_LEFT, AOW_CONTROLLER_BUTTON_DPAD_RIGHT,
    AOW_CONTROLLER_BUTTON_LT, AOW_CONTROLLER_BUTTON_RT, AOW_CONTROLLER_BUTTON_COUNT
} aow_controller_button_t;

typedef enum {
    AOW_CONTROLLER_AXIS_LEFT_X, AOW_CONTROLLER_AXIS_LEFT_Y,
    AOW_CONTROLLER_AXIS_RIGHT_X, AOW_CONTROLLER_AXIS_RIGHT_Y,
    AOW_CONTROLLER_AXIS_COUNT
} aow_controller_axis_t;

typedef struct {
    const char *glyph;
    aow_controller_button_t button;
    const char *label;
} aow_cheat_sheet_entry_t;

typedef struct {
    struct _SDL_GameController *handle;
    int32_t instance_id;
    bool connected, cursor_valid;
    int16_t axes[AOW_CONTROLLER_AXIS_COUNT];
    bool pressed[AOW_CONTROLLER_BUTTON_COUNT];
    uint64_t repeat_at_ms[4];
    float cursor_x, cursor_y;
} aow_input_controller_t;

typedef struct {
    aow_input_action_t actions[AOW_INPUT_ACTION_CAPACITY];
    size_t action_head, action_count;
    aow_input_mode_t mode;
    uint64_t tick, now_ms;
    unsigned width, height, edge_scroll_margin_px;
    float edge_scroll_speed, zoom;
    float pan_x, pan_y; /* KBM camera velocity in pixels per second. */
    int32_t mouse_x, mouse_y, current_layer;
    bool mouse_valid, edge_scroll_enabled, controller_enabled, touch_enabled;
    bool radial_menu, cheat_sheet_visible, controller_subsystem;
    unsigned pan_keys;
    aow_input_seat_t seats[AOW_INPUT_MAX_SEATS];
    aow_input_seat_mode_t seat_mode;
    uint32_t active_seat, active_team;
    aow_input_controller_t controllers[AOW_INPUT_MAX_CONTROLLERS];
    aow_touch_state_t touch;
    aow_radial_menu_t radial;
    aow_input_source_t radial_source;
    uint32_t radial_seat;
    int32_t radial_device;
    int64_t touch_device, radial_finger;
    bool touch_device_valid, radial_finger_valid;
} aow_input_ctx_t;

/* Init fresh storage. Destroy before reinitializing a hardware-enabled context. */
void aow_input_init(aow_input_ctx_t *ctx);
void aow_input_destroy(aow_input_ctx_t *ctx);
void aow_input_set_mode(aow_input_ctx_t *ctx, aow_input_mode_t mode);
void aow_input_set_tick(aow_input_ctx_t *ctx, uint64_t tick);
void aow_input_set_viewport(aow_input_ctx_t *ctx, unsigned width, unsigned height);
void aow_input_apply_options(aow_input_ctx_t *ctx, const aow_options_t *opt);
/* Update the time before delivering an event batch. SDL event handlers use now_ms. */
void aow_input_update(aow_input_ctx_t *ctx, float dt_sec, uint64_t now_ms);
bool aow_input_handle_sdl_event(aow_input_ctx_t *ctx, const union SDL_Event *ev);
bool aow_input_is_touch_mouse_event(const union SDL_Event *ev);
/* A full queue rejects the newest action. pop accepts NULL to discard the head. */
bool aow_input_push_action(aow_input_ctx_t *ctx, const aow_input_action_t *action);
bool aow_input_pop_action(aow_input_ctx_t *ctx, aow_input_action_t *out);
size_t aow_input_pending_count(const aow_input_ctx_t *ctx);
void aow_input_clear_actions(aow_input_ctx_t *ctx);

bool aow_input_configure_seat(aow_input_ctx_t *ctx, const aow_input_seat_t *seat);
bool aow_input_set_active_seat(aow_input_ctx_t *ctx, uint32_t seat_id);
void aow_input_set_active_team(aow_input_ctx_t *ctx, uint32_t team_id);
void aow_input_set_seat_mode(aow_input_ctx_t *ctx, aow_input_seat_mode_t mode);
bool aow_input_adopt_controller(aow_input_ctx_t *ctx, uint32_t seat_id,
                                int32_t instance_id);
bool aow_input_adopt_kbm(aow_input_ctx_t *ctx, uint32_t seat_id);
bool aow_input_adopt_touch(aow_input_ctx_t *ctx, uint32_t seat_id);
bool aow_input_seat_can_act(const aow_input_ctx_t *ctx, uint32_t seat_id);
/* Returns AOW_INPUT_NO_SEAT if the live device cannot act. */
uint32_t aow_input_device_seat(const aow_input_ctx_t *ctx, aow_input_source_t source,
                               int32_t instance_id);

void aow_controller_apply_radial_deadzone(int16_t raw_x, int16_t raw_y,
                                          float inner_dz, float outer_dz,
                                          float *out_x, float *out_y);
/* Optional SDL hardware startup. Synthetic input needs only aow_input_init. */
bool aow_input_controller_start(aow_input_ctx_t *ctx);
bool aow_input_controller_connect(aow_input_ctx_t *ctx, int32_t instance_id);
bool aow_input_controller_disconnect(aow_input_ctx_t *ctx, int32_t instance_id);
bool aow_input_controller_button(aow_input_ctx_t *ctx, int32_t instance_id,
                                 aow_controller_button_t button, bool pressed,
                                 uint64_t now_ms);
bool aow_input_controller_axis(aow_input_ctx_t *ctx, int32_t instance_id,
                               aow_controller_axis_t axis, int16_t value);
bool aow_input_controller_trigger(aow_input_ctx_t *ctx, int32_t instance_id,
                                   aow_controller_button_t trigger, int16_t value,
                                   uint64_t now_ms);
const aow_cheat_sheet_entry_t *aow_input_cheat_sheet_for_mode(aow_input_mode_t mode,
                                                              size_t *out_count);

/* Script and replay objects use zero initialization. Parse/load/deserialize
 * replace initialized destinations on success. Free releases owned storage. */
struct aow_input_script_command;
typedef struct {
    struct aow_input_script_command *commands;
    size_t count, next;
} aow_input_script_t;

bool aow_input_script_parse(aow_input_script_t *script, const char *text,
                            size_t *error_line, char *error, size_t error_capacity);
bool aow_input_script_load(aow_input_script_t *script, const char *path,
                           size_t *error_line, char *error, size_t error_capacity);
void aow_input_script_free(aow_input_script_t *script);
/* Dispatches due commands in file order. A full queue defers pending commands.
 * Retry a blocked tick after draining the queue before advancing simulation. */
size_t aow_input_script_step(aow_input_script_t *script, aow_input_ctx_t *ctx,
                             uint64_t current_tick);
bool aow_input_script_is_done(const aow_input_script_t *script);

typedef aow_input_action_t aow_replay_frame_t;

typedef struct {
    uint64_t tick, expected_hash;
} aow_replay_checkpoint_t;

typedef struct {
    uint32_t flags;
    uint64_t rng_seed, map_hash;
    aow_replay_frame_t *frames;
    aow_replay_checkpoint_t *checkpoints;
    size_t frame_count, frame_capacity, next_frame;
    size_t checkpoint_count, checkpoint_capacity;
} aow_replay_t;

void aow_replay_free(aow_replay_t *replay);
void aow_replay_rewind(aow_replay_t *replay);
bool aow_replay_record_action(aow_replay_t *replay, const aow_input_action_t *action);
bool aow_replay_record_checkpoint(aow_replay_t *replay, uint64_t tick, uint64_t hash);
/* Same backpressure contract as script stepping. */
size_t aow_replay_play_tick(aow_replay_t *replay, aow_input_ctx_t *ctx, uint64_t tick);
/* Returns true when the digest matches or the tick has no checkpoint. */
bool aow_replay_verify_checkpoint(const aow_replay_t *replay, uint64_t tick,
                                  uint64_t actual_hash, uint64_t *expected_hash);
uint64_t aow_replay_hash_action(const aow_input_action_t *action);
bool aow_replay_serialize(const aow_replay_t *replay, aow_writer_t *writer);
bool aow_replay_deserialize(aow_replay_t *replay, aow_reader_t *reader);
bool aow_replay_save(const aow_replay_t *replay, const char *path);
bool aow_replay_load(aow_replay_t *replay, const char *path);

/* Shared input implementation entry points. Names used for scripted key presses
 * are platform-independent and consumed by the same mapping as SDL keyboard input. */
bool aow_input_is_camera_mode(aow_input_mode_t mode);
float aow_input_clamp_zoom(float zoom);
bool aow_input_emit(aow_input_ctx_t *ctx, aow_input_action_t action,
                    aow_input_source_t source, uint32_t seat_id, uint64_t tick);
bool aow_input_key_known(const char *name);
bool aow_input_press_key(aow_input_ctx_t *ctx, const char *name,
                         aow_input_source_t source, uint32_t seat_id, uint64_t tick);
bool aow_input_open_radial(aow_input_ctx_t *ctx, aow_input_source_t source,
                            uint32_t seat_id, int32_t device, float x, float y);
void aow_input_cancel_radial(aow_input_ctx_t *ctx);
bool aow_input_release_radial(aow_input_ctx_t *ctx);
void aow_input_controller_stop(aow_input_ctx_t *ctx);
void aow_input_controller_reset(aow_input_ctx_t *ctx);
void aow_input_controller_update(aow_input_ctx_t *ctx, float dt_sec, uint64_t now_ms);
bool aow_input_controller_handle_sdl(aow_input_ctx_t *ctx, const union SDL_Event *ev);

#endif
