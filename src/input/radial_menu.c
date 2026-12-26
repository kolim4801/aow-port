/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aow_input.h"

#include <math.h>

static const aow_radial_slice_t strategic[] = {
    { AOW_INPUT_ACTION_GUARD, "Guard" },
    { AOW_INPUT_ACTION_WAIT, "Wait" },
    { AOW_INPUT_ACTION_CAST_SPELL, "Cast Spell" },
    { AOW_INPUT_ACTION_HERO_ABILITIES, "Hero Abilities" },
    { AOW_INPUT_ACTION_SPLIT_MERGE_STACK, "Split/Merge Stack" },
    { AOW_INPUT_ACTION_BUILD_OR_EXPLORE, "Build/Explore" },
    { AOW_INPUT_ACTION_TOGGLE_LAYER, "Layer Switch" },
    { AOW_INPUT_ACTION_END_TURN, "End Turn" },
};

static const aow_radial_slice_t tactical[] = {
    { AOW_INPUT_ACTION_ATTACK, "Attack" },
    { AOW_INPUT_ACTION_DEFEND, "Defend" },
    { AOW_INPUT_ACTION_WAIT, "Wait" },
    { AOW_INPUT_ACTION_CAST_SPELL, "Cast Spell" },
    { AOW_INPUT_ACTION_SPECIAL_ABILITY, "Special Ability" },
    { AOW_INPUT_ACTION_RETREAT, "Retreat" },
    { AOW_INPUT_ACTION_AUTO_COMBAT, "Auto-Combat" },
    { AOW_INPUT_ACTION_END_UNIT_TURN, "End Unit Turn" },
};

static const aow_radial_slice_t city[] = {
    { AOW_INPUT_ACTION_CITY_BUILD, "Build" },
    { AOW_INPUT_ACTION_CYCLE_NEXT, "Next City" },
    { AOW_INPUT_ACTION_CYCLE_PREV, "Previous City" },
    { AOW_INPUT_ACTION_CANCEL_OR_MENU, "Back" },
};

static const aow_radial_slice_t editor[] = {
    { AOW_INPUT_ACTION_SELECT_OR_MOVE, "Select" },
    { AOW_INPUT_ACTION_INSPECT_OR_CONTEXT, "Inspect" },
    { AOW_INPUT_ACTION_TOGGLE_LAYER, "Layer Switch" },
    { AOW_INPUT_ACTION_TOGGLE_MINIMAP, "Minimap" },
};

static const aow_radial_slice_t main_menu[] = {
    { AOW_INPUT_ACTION_CONFIRM, "Confirm" },
    { AOW_INPUT_ACTION_NAV_DOWN, "Down" },
    { AOW_INPUT_ACTION_CANCEL_OR_MENU, "Back" },
    { AOW_INPUT_ACTION_NAV_UP, "Up" },
};

static const aow_radial_slice_t spellbook[] = {
    { AOW_INPUT_ACTION_CAST_SPELL, "Cast Spell" },
    { AOW_INPUT_ACTION_CYCLE_NEXT, "Next Page" },
    { AOW_INPUT_ACTION_CANCEL_OR_MENU, "Back" },
    { AOW_INPUT_ACTION_CYCLE_PREV, "Previous Page" },
};

static const aow_radial_slice_t diplomacy[] = {
    { AOW_INPUT_ACTION_CONFIRM, "Confirm" },
    { AOW_INPUT_ACTION_CYCLE_NEXT, "Next Faction" },
    { AOW_INPUT_ACTION_CANCEL_OR_MENU, "Back" },
    { AOW_INPUT_ACTION_CYCLE_PREV, "Previous Faction" },
};

static const aow_radial_slice_t modal[] = {
    { AOW_INPUT_ACTION_CONFIRM, "Confirm" },
    { AOW_INPUT_ACTION_CANCEL_OR_MENU, "Cancel" },
};

#define SLICE_TABLE(slices) { slices, sizeof(slices) / sizeof((slices)[0]) }
static const struct {
    const aow_radial_slice_t *slices;
    size_t count;
} mode_tables[AOW_INPUT_MODE_COUNT] = {
    [AOW_INPUT_MODE_MENU] = SLICE_TABLE(main_menu),
    [AOW_INPUT_MODE_STRATEGIC] = SLICE_TABLE(strategic),
    [AOW_INPUT_MODE_TACTICAL] = SLICE_TABLE(tactical),
    [AOW_INPUT_MODE_CITY] = SLICE_TABLE(city),
    [AOW_INPUT_MODE_SPELLBOOK] = SLICE_TABLE(spellbook),
    [AOW_INPUT_MODE_DIPLOMACY] = SLICE_TABLE(diplomacy),
    [AOW_INPUT_MODE_EDITOR] = SLICE_TABLE(editor),
    [AOW_INPUT_MODE_MODAL] = SLICE_TABLE(modal),
};
#undef SLICE_TABLE

void aow_radial_open(aow_radial_menu_t *menu, aow_input_mode_t mode,
                     float x, float y, float center_deadzone)
{
    if (!menu)
        return;
    if ((unsigned)mode >= AOW_INPUT_MODE_COUNT) {
        aow_radial_close(menu);
        return;
    }
    *menu = (aow_radial_menu_t){
        .slices = mode_tables[mode].slices,
        .count = mode_tables[mode].count,
        .highlighted = -1,
        .open = true,
        .center_x = x,
        .center_y = y,
        .center_deadzone = center_deadzone > 0.0f ? center_deadzone : 0.25f,
        .hysteresis_rad = (8.0f * AOW_INPUT_PI) / 180.0f,
    };
}

void aow_radial_aim(aow_radial_menu_t *menu, float dx, float dy)
{
    if (!menu || !menu->open || menu->count == 0)
        return;
    if (sqrtf(dx * dx + dy * dy) < menu->center_deadzone) {
        menu->highlighted = -1;
        return;
    }

    const float full_circle = 2.0f * AOW_INPUT_PI;
    const float step = full_circle / (float)menu->count;
    float angle = atan2f(dx, -dy);
    if (!isfinite(angle))
        return;
    if (angle < 0.0f)
        angle += full_circle;

    if (menu->highlighted >= 0 && (size_t)menu->highlighted < menu->count) {
        float distance = fabsf(angle - (float)menu->highlighted * step);
        if (distance > AOW_INPUT_PI)
            distance = full_circle - distance;
        if (distance <= step * 0.5f + menu->hysteresis_rad)
            return;
    }
    menu->highlighted = (int)((size_t)(angle / step + 0.5f) % menu->count);
}

void aow_radial_close(aow_radial_menu_t *menu)
{
    if (menu) {
        menu->open = false;
        menu->highlighted = -1;
    }
}

bool aow_radial_confirm_release(aow_radial_menu_t *menu,
                                aow_input_action_type_t *out_action)
{
    const bool valid = menu && menu->open && menu->slices &&
                       menu->highlighted >= 0 &&
                       (size_t)menu->highlighted < menu->count;
    if (valid && out_action)
        *out_action = menu->slices[menu->highlighted].action;
    aow_radial_close(menu);
    return valid;
}
