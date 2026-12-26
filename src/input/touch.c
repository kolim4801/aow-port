/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aow_input.h"

#include <math.h>

static aow_touch_point_t *find_point(aow_touch_state_t *state, int64_t finger_id)
{
    for (size_t i = 0; i < AOW_TOUCH_MAX_POINTS; ++i) {
        if (state->points[i].active && state->points[i].finger_id == finger_id)
            return &state->points[i];
    }
    return NULL;
}

static aow_touch_point_t *other_point(aow_touch_state_t *state,
                                      const aow_touch_point_t *point)
{
    for (size_t i = 0; i < AOW_TOUCH_MAX_POINTS; ++i) {
        if (state->points[i].active && &state->points[i] != point)
            return &state->points[i];
    }
    return NULL;
}

static bool beyond_slop(const aow_touch_state_t *state,
                         const aow_touch_point_t *point, float x, float y)
{
    return hypotf(x - point->start_x, y - point->start_y) > state->slop;
}

void aow_touch_init(aow_touch_state_t *state)
{
    if (state) {
        *state = (aow_touch_state_t){
            .slop = 12.0f,
            .double_tap_distance = 28.0f,
            .inertia_damping = 6.0f,
            .zoom = 1.0f,
            .long_press_ms = 450,
            .double_tap_ms = 320,
        };
    }
}

void aow_touch_reset(aow_touch_state_t *state)
{
    aow_touch_init(state);
}

void aow_touch_finger_down(aow_touch_state_t *state, int64_t finger_id,
                           float x, float y, uint64_t now_ms)
{
    if (!state || state->count >= AOW_TOUCH_MAX_POINTS ||
        find_point(state, finger_id))
        return;

    aow_touch_point_t *point = state->points;
    while (point < state->points + AOW_TOUCH_MAX_POINTS && point->active)
        ++point;
    if (point == state->points + AOW_TOUCH_MAX_POINTS)
        return;
    *point = (aow_touch_point_t){
        .finger_id = finger_id,
        .start_x = x, .start_y = y,
        .x = x, .y = y,
        .prev_x = x, .prev_y = y,
        .down_time_ms = now_ms,
        .last_motion_ms = now_ms,
        .active = true,
    };
    state->velocity_x = 0.0f;
    state->velocity_y = 0.0f;
    ++state->count;

    if (state->count == 2) {
        aow_touch_point_t *other = other_point(state, point);
        if (!other) return;
        const bool fresh_pair = !state->pair_active;
        state->pair_active = true;
        state->pair_tap_possible = fresh_pair;
        state->pinching = false;
        state->pair_start_ms = now_ms;
        state->pinch_distance = hypotf(x - other->x, y - other->y);
        state->pinch_zoom = state->zoom;
        state->mid_x = 0.5f * (x + other->x);
        state->mid_y = 0.5f * (y + other->y);
        point->suppress_tap = true;
        other->suppress_tap = true;
    } else if (state->count >= 3) {
        state->pair_tap_possible = false;
        state->pinching = false;
        point->suppress_tap = true;
    }
}

aow_touch_gesture_t aow_touch_finger_motion(aow_touch_state_t *state,
                                            int64_t finger_id, float x, float y,
                                            uint64_t now_ms)
{
    aow_touch_gesture_t gesture = {0};
    aow_touch_point_t *point = state ? find_point(state, finger_id) : NULL;
    if (!point)
        return gesture;

    point->prev_x = point->x;
    point->prev_y = point->y;
    point->x = x;
    point->y = y;
    if (beyond_slop(state, point, x, y)) {
        point->moved_beyond_slop = true;
        point->suppress_tap = true;
    }

    if (state->count == 1 && !state->pair_active &&
        point->moved_beyond_slop && !point->long_pressed) {
        gesture.type = AOW_TOUCH_GESTURE_PAN;
        gesture.x = x;
        gesture.y = y;
        gesture.dx = x - point->prev_x;
        gesture.dy = y - point->prev_y;
        if (now_ms > point->last_motion_ms) {
            const float scale = 1000.0f / (float)(now_ms - point->last_motion_ms);
            state->velocity_x = gesture.dx * scale;
            state->velocity_y = gesture.dy * scale;
        }
    } else if (state->count == 2 && state->pair_active) {
        const aow_touch_point_t *other = other_point(state, point);
        if (!other) return gesture;
        const float distance = hypotf(x - other->x, y - other->y);
        const float mid_x = 0.5f * (x + other->x);
        const float mid_y = 0.5f * (y + other->y);
        if (point->moved_beyond_slop || other->moved_beyond_slop ||
            fabsf(distance - state->pinch_distance) > state->slop * 0.5f) {
            state->pair_tap_possible = false;
            state->pinching = true;
        }
        if (state->pinching && state->pinch_distance > 1.0f) {
            state->zoom = aow_input_clamp_zoom(state->pinch_zoom *
                                             (distance / state->pinch_distance));
            gesture = (aow_touch_gesture_t){
                .type = AOW_TOUCH_GESTURE_PINCH_ZOOM,
                .x = mid_x, .y = mid_y,
                .dx = mid_x - state->mid_x, .dy = mid_y - state->mid_y,
                .zoom = state->zoom,
            };
        }
        state->mid_x = mid_x;
        state->mid_y = mid_y;
    } else if (state->pair_active && point->moved_beyond_slop) {
        state->pair_tap_possible = false;
    }

    point->last_motion_ms = now_ms;
    return gesture;
}

aow_touch_gesture_t aow_touch_finger_up(aow_touch_state_t *state,
                                        int64_t finger_id, float x, float y,
                                        uint64_t now_ms)
{
    aow_touch_gesture_t gesture = {0};
    aow_touch_point_t *point = state ? find_point(state, finger_id) : NULL;
    if (!point)
        return gesture;

    point->active = false;
    --state->count;
    if (state->pair_active) {
        if (beyond_slop(state, point, x, y))
            state->pair_tap_possible = false;
        if (state->count == 0) {
            if (state->pair_tap_possible && !state->pinching &&
                now_ms >= state->pair_start_ms &&
                now_ms - state->pair_start_ms <= state->double_tap_ms) {
                gesture.type = AOW_TOUCH_GESTURE_TWO_FINGER_TAP;
                gesture.x = state->mid_x;
                gesture.y = state->mid_y;
            }
            state->pair_active = false;
            state->pair_tap_possible = false;
            state->pinching = false;
        }
        return gesture;
    }

    if (!point->moved_beyond_slop && !point->suppress_tap && !point->long_pressed &&
        !beyond_slop(state, point, x, y) && now_ms >= point->down_time_ms &&
        now_ms - point->down_time_ms < state->long_press_ms) {
        gesture.x = x;
        gesture.y = y;
        if (state->has_last_tap && now_ms >= state->last_tap_ms &&
            now_ms - state->last_tap_ms <= state->double_tap_ms &&
            hypotf(x - state->last_tap_x, y - state->last_tap_y) <=
                state->double_tap_distance) {
            state->has_last_tap = false;
            gesture.type = AOW_TOUCH_GESTURE_DOUBLE_TAP;
        } else {
            state->last_tap_x = x;
            state->last_tap_y = y;
            state->last_tap_ms = now_ms;
            state->has_last_tap = true;
            gesture.type = AOW_TOUCH_GESTURE_TAP;
        }
    }
    return gesture;
}

aow_touch_gesture_t aow_touch_update(aow_touch_state_t *state, float dt_sec,
                                     uint64_t now_ms)
{
    aow_touch_gesture_t gesture = {0};
    if (!state)
        return gesture;

    if (state->count == 1 && !state->pair_active) {
        aow_touch_point_t *point = other_point(state, NULL);
        if (!point) return gesture;
        if (!point->moved_beyond_slop && !point->long_pressed &&
            !point->suppress_tap && now_ms >= point->down_time_ms &&
            now_ms - point->down_time_ms >= state->long_press_ms) {
            point->long_pressed = true;
            point->suppress_tap = true;
            gesture.type = AOW_TOUCH_GESTURE_LONG_PRESS;
            gesture.x = point->x;
            gesture.y = point->y;
        }
    } else if (state->count == 0 && dt_sec > 0.0f &&
               hypotf(state->velocity_x, state->velocity_y) > 5.0f) {
        const float damping = expf(-state->inertia_damping * dt_sec);
        gesture.type = AOW_TOUCH_GESTURE_PAN;
        gesture.dx = state->velocity_x * dt_sec;
        gesture.dy = state->velocity_y * dt_sec;
        state->velocity_x *= damping;
        state->velocity_y *= damping;
        if (hypotf(state->velocity_x, state->velocity_y) <= 5.0f) {
            state->velocity_x = 0.0f;
            state->velocity_y = 0.0f;
        }
    }
    return gesture;
}
