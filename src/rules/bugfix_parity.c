/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aow_rules.h"

aow_bugfix_flags_t aow_bugfix_flags_defaults(bool vanilla_rules)
{
    return (aow_bugfix_flags_t){
        .fix_mapviewer_showscene_crash = !vanilla_rules,
        .fix_ai_blocked_gate_freeze = !vanilla_rules,
        .fix_simturn_combat_spell_desync = !vanilla_rules,
        .vanilla_rules = vanilla_rules
    };
}

static bool rectangle_end(aow_scene_rect_t rect, int64_t *right, int64_t *bottom)
{
    *right = (int64_t)rect.x + rect.width;
    *bottom = (int64_t)rect.y + rect.height;
    return rect.width > 0 && rect.height > 0 &&
           *right <= INT32_MAX && *bottom <= INT32_MAX;
}

bool aow_bugfix_scene_guard(const aow_bugfix_flags_t *flags, bool viewer_live,
                            bool map_live, bool surface_live, bool layer_live,
                            bool callback_requested, bool callback_live,
                            aow_scene_rect_t scene, aow_scene_rect_t viewport,
                            aow_scene_rect_t *draw)
{
    int64_t right, bottom;
    if (!draw || !viewer_live || !map_live || !surface_live || !layer_live ||
        (callback_requested && !callback_live) ||
        !rectangle_end(scene, &right, &bottom))
        return false;

    if (!flags || (!flags->vanilla_rules && flags->fix_mapviewer_showscene_crash)) {
        int64_t view_right, view_bottom;
        if (!rectangle_end(viewport, &view_right, &view_bottom)) return false;
        int32_t x = scene.x > viewport.x ? scene.x : viewport.x;
        int32_t y = scene.y > viewport.y ? scene.y : viewport.y;
        if (right > view_right) right = view_right;
        if (bottom > view_bottom) bottom = view_bottom;
        if (right <= x || bottom <= y) return false;
        scene = (aow_scene_rect_t){x, y, (int32_t)(right - x), (int32_t)(bottom - y)};
    }
    *draw = scene;
    return true;
}

aow_gate_result_t aow_bugfix_gate_guard(const aow_bugfix_flags_t *flags,
                                        aow_turn_progress_t before,
                                        aow_turn_progress_t after,
                                        bool legal_action_exists, bool replanned)
{
    if (flags && (flags->vanilla_rules || !flags->fix_ai_blocked_gate_freeze))
        return AOW_GATE_CONTINUE;
    if (!legal_action_exists) return AOW_GATE_DONE;
    if (before.x != after.x || before.y != after.y ||
        before.level != after.level || after.movement < before.movement)
        return AOW_GATE_CONTINUE;
    return replanned ? AOW_GATE_DONE : AOW_GATE_REPLAN;
}

bool aow_bugfix_spell_guard(const aow_bugfix_flags_t *flags, uint64_t combat_id,
                            uint64_t target_combat_id, bool target_present,
                            bool target_alive, bool target_stale)
{
    if (!target_present) return false;
    if (flags && (flags->vanilla_rules || !flags->fix_simturn_combat_spell_desync))
        return true;
    return combat_id == target_combat_id && target_alive && !target_stale;
}
