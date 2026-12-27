/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOW_MOUNTAIN_SLOTS_H
#define AOW_MOUNTAIN_SLOTS_H

#include "render/aow_render.h"

static inline uint32_t aow_mountain_slot(aow_hex_terrain_t terrain, aow_hex_feature_t feature,
                                         uint32_t x, uint32_t y)
{
    uint32_t base;
    switch (terrain) {
    case AOW_TERRAIN_DESERT: base = 0; break;
    case AOW_TERRAIN_GRASS: base = 5; break;
    case AOW_TERRAIN_SNOW: base = 10; break;
    case AOW_TERRAIN_PLAINS: base = 15; break;
    case AOW_TERRAIN_WASTELAND: base = 20; break;
    case AOW_TERRAIN_UNDERGROUND: case AOW_TERRAIN_LAVA: base = 25; break;
    default: return UINT32_MAX;
    }
    if (feature == AOW_FEATURE_MOUNTAIN) return base + 3u + ((x + y) & 1u);
    if (feature == AOW_FEATURE_HILLS) return base + ((x * 3u + y * 5u) % 3u);
    return UINT32_MAX;
}

#endif
