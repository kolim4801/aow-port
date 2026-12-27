#include "rules/aow_rules.h"

#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdlib.h>

static int64_t floor_div2(int64_t n)
{
    return n / 2 - (n % 2 < 0);
}

static int64_t ceil_div2(int64_t n)
{
    return n / 2 + (n % 2 > 0);
}

aow_axial_t aow_hex_to_axial(aow_hex_t hex)
{
    int64_t x = hex.x, y = hex.y;
    return (aow_axial_t){(int32_t)floor_div2(x - 2 * y),
                         (int32_t)(y + ceil_div2(x))};
}

aow_hex_t aow_hex_from_axial(aow_axial_t axial)
{
    int64_t h = axial.h, v = axial.v;
    return (aow_hex_t){(int32_t)(h + v), (int32_t)floor_div2(v - h)};
}

static bool axial_to_offset64(int64_t h, int64_t v, aow_hex_t *out)
{
    int64_t x = h + v, y = floor_div2(v - h);
    if (x < INT32_MIN || x > INT32_MAX || y < INT32_MIN || y > INT32_MAX)
        return false;
    *out = (aow_hex_t){(int32_t)x, (int32_t)y};
    return true;
}

static uint64_t ring_start(uint64_t r)
{
    return 1 + 3 * r * (r - 1);
}

bool aow_hn_to_hx(uint64_t number, aow_hex_t *out)
{
    uint64_t lo = 0, hi = 1;
    if (!out) return false;
    if (!number) { *out = (aow_hex_t){0, 0}; return true; }
    while (hi < (UINT64_MAX / 3) && ring_start(hi) <= number) hi *= 2;
    if (hi >= UINT64_MAX / 3) hi = UINT64_MAX / 3;
    while (lo + 1 < hi) {
        uint64_t mid = lo + (hi - lo) / 2;
        if (ring_start(mid) <= number) lo = mid; else hi = mid;
    }
    uint64_t r = lo, start = ring_start(r), p = number - start;
    if (r == 0 || p >= 6 * r) return false;
    uint64_t side = p / r, step = p % r;
    static const int8_t dq[6] = {1, 1, 0, -1, -1, 0};
    static const int8_t dr[6] = {-1, 0, 1, 1, 0, -1};
    unsigned tangent = (unsigned)(side + 2) % 6;
    int64_t h = (int64_t)r * dq[side] + (int64_t)step * dq[tangent];
    int64_t v = (int64_t)r * dr[side] + (int64_t)step * dr[tangent];
    return axial_to_offset64(h, v, out);
}

bool aow_hx_to_hn(aow_hex_t hex, uint64_t *out)
{
    aow_axial_t a;
    int64_t h, v, z, max, r;
    uint64_t start;
    static const int8_t dq[6] = {1, 1, 0, -1, -1, 0};
    static const int8_t dr[6] = {-1, 0, 1, 1, 0, -1};
    if (!out) return false;
    a = aow_hex_to_axial(hex); h = a.h; v = a.v; z = -h - v;
    max = llabs(h); if (llabs(v) > max) max = llabs(v); if (llabs(z) > max) max = llabs(z);
    r = max;
    if (!r) { *out = 0; return true; }
    if ((uint64_t)r > UINT64_MAX / 3 || (uint64_t)r > (UINT64_MAX - 1) / (3 * (uint64_t)r)) return false;
    start = ring_start((uint64_t)r);
    for (uint64_t side = 0; side < 6; ++side) {
        unsigned tangent = (unsigned)(side + 2) % 6;
        int64_t bh = r * dq[side], bv = r * dr[side];
        int64_t th = dq[tangent], tv = dr[tangent];
        int64_t dh = h - bh, dv = v - bv;
        if ((!th && dh) || (!tv && dv)) continue;
        int64_t step = th ? dh / th : dv / tv;
        if (step < 0 || step >= r || bh + step * th != h || bv + step * tv != v) continue;
        uint64_t pos = side * (uint64_t)r + (uint64_t)step;
        if (start > UINT64_MAX - pos) return false;
        *out = start + pos;
        return true;
    }
    return false;
}

aow_hex_t aow_hex_neighbor(aow_hex_t hex, aow_hex_direction_t direction)
{
    static const int8_t dx[2][6] = {{0,1,1,0,-1,-1},{0,1,1,0,-1,-1}};
    static const int8_t dy[2][6] = {{-1,-1,0,1,0,-1},{-1,0,1,1,1,0}};
    if ((unsigned)direction >= 6) return hex;
    unsigned b = (unsigned)hex.x & 1u;
    return (aow_hex_t){(int32_t)((uint32_t)hex.x + dx[b][direction]),
                       (int32_t)((uint32_t)hex.y + dy[b][direction])};
}

uint64_t aow_hex_distance(aow_hex_t from, aow_hex_t to)
{
    aow_axial_t a = aow_hex_to_axial(from), b = aow_hex_to_axial(to);
    int64_t h = (int64_t)a.h - b.h, v = (int64_t)a.v - b.v, z = -h - v;
    uint64_t ah = (uint64_t)llabs(h), av = (uint64_t)llabs(v), az = (uint64_t)llabs(z);
    return ah > av ? (ah > az ? ah : az) : (av > az ? av : az);
}

bool aow_hex_line_of_sight(aow_hex_t from, aow_hex_t to,
                            aow_los_blocked_fn blocked, void *userdata)
{
    uint64_t n = aow_hex_distance(from, to);
    if (!blocked || n < 2) return true;
    aow_axial_t a = aow_hex_to_axial(from), b = aow_hex_to_axial(to);
    for (uint64_t i = 1; i < n; ++i) {
        long double t = (long double)i / (long double)n;
        long double h = a.h + ((long double)b.h - a.h) * t;
        long double v = a.v + ((long double)b.v - a.v) * t;
        long double z = -h - v, rh = roundl(h), rv = roundl(v), rz = roundl(z);
        long double eh = fabsl(rh-h), ev = fabsl(rv-v), ez = fabsl(rz-z);
        if (eh >= ev && eh >= ez) rh = -rv-rz;
        else if (ev >= ez) rv = -rh-rz;
        else rz = -rh-rv;
        (void)rz;
        aow_hex_t tile;
        if (axial_to_offset64((int64_t)rh, (int64_t)rv, &tile) && blocked(tile, userdata)) return false;
    }
    return true;
}

static uint8_t terrain_cost(unsigned capability, uint8_t terrain, uint8_t overlay)
{
    bool forest = overlay == 1, hill = overlay == 2, mountain = overlay == 3;
    bool rough = overlay == 4 || overlay == 6 || overlay == 7 || overlay == 8;
    switch (capability) {
    case AOW_MOVE_WALK:
        if (terrain == 0 || terrain == 6 || terrain == 9) return AOW_MOVE_IMPASSABLE;
        if (terrain == 7 || terrain == 8 || terrain == 11) return AOW_MOVE_IMPASSABLE;
        if (terrain == 10 || terrain == 13) return AOW_MOVE_IMPASSABLE;
        if (forest) return 6;
        if (hill) return 6;
        if (mountain) return AOW_MOVE_IMPASSABLE;
        return rough ? 8 : 4;
    case AOW_MOVE_FLY:
        if (terrain == 7 || terrain == 8 || terrain == 11) return AOW_MOVE_IMPASSABLE;
        if (mountain) return 8;
        return 4;
    case AOW_MOVE_SWIM:
        if (terrain == 0 || terrain == 10 || terrain == 14) return rough ? 8 : 4;
        return AOW_MOVE_IMPASSABLE;
    case AOW_MOVE_FORESTRY: return forest ? 4 : AOW_MOVE_IMPASSABLE;
    case AOW_MOVE_CAVE:
        if (terrain == 12) return rough ? 4 : 3;
        return AOW_MOVE_IMPASSABLE;
    case AOW_MOVE_MOUNTAIN:
        if (mountain) return 8;
        if (hill) return 4;
        return AOW_MOVE_IMPASSABLE;
    case AOW_MOVE_LAVA: return terrain == 9 ? 4 : AOW_MOVE_IMPASSABLE;
    case AOW_MOVE_TUNNEL: return terrain == 7 ? 10 : AOW_MOVE_IMPASSABLE;
    default: return AOW_MOVE_IMPASSABLE;
    }
}

uint8_t aow_movement_cost(uint8_t capabilities, aow_movement_tile_t from,
                           aow_movement_tile_t to, aow_movement_modifiers_t mods)
{
    uint8_t cost = AOW_MOVE_IMPASSABLE;
    static const uint8_t bits[8] = {AOW_MOVE_WALK,AOW_MOVE_FLY,AOW_MOVE_SWIM,AOW_MOVE_FORESTRY,
        AOW_MOVE_CAVE,AOW_MOVE_MOUNTAIN,AOW_MOVE_LAVA,AOW_MOVE_TUNNEL};
    (void)from;
    if (to.terrain == 15 || to.overlay >= 13) return AOW_MOVE_IMPASSABLE;
    bool road = to.road || to.overlay == 5;
    for (unsigned i=0;i<8;i++) if (capabilities & bits[i]) {
        uint8_t c=terrain_cost(bits[i],to.terrain,to.overlay);
        if (bits[i] == AOW_MOVE_WALK && (to.bridge || road) &&
            (c != AOW_MOVE_IMPASSABLE || to.terrain == 0 || to.terrain == 9))
            c = 3;
        if (c<cost) cost=c;
    }
    if (cost==AOW_MOVE_IMPASSABLE) return cost;
    if (mods.enchanted_roads && road) cost=2;
    if ((capabilities & AOW_MOVE_FLY || mods.wind_walking) && mods.air_mastery && !mods.enemy_air_mastery && cost>2)
        cost=(uint8_t)((cost+1)/2);
    else if ((capabilities & AOW_MOVE_FLY || mods.wind_walking) && mods.enemy_air_mastery && !mods.air_mastery && cost>0)
        cost=(uint8_t)(cost>126?254:cost*2);
    if (mods.pathfinding && cost>2) cost=(uint8_t)(cost-1);
    if (mods.slow && cost>0) cost=(uint8_t)(cost>252?254:cost+2);
    return cost;
}

aow_vision_radius_t aow_unit_vision(int32_t ability_level, bool underground,
                                    bool dark_vision, bool darkness, bool true_sight)
{
    if (ability_level < 0) ability_level=0;
    int32_t main=4+2*ability_level;
    if ((underground && !dark_vision) || darkness) main=(main+1)/2;
    return (aow_vision_radius_t){main,(dark_vision || true_sight)?main:1};
}

int32_t aow_city_vision(bool underground, bool darkness)
{
    return (underground || darkness)?3:6;
}

bool aow_unit_concealed(aow_concealment_t traits, uint8_t terrain,
                         uint8_t overlay, int32_t level, bool true_sight)
{
    if (true_sight) return false;
    return traits.invisible || traits.smoke || (traits.underground && level!=0) ||
        (terrain<16 && (traits.terrain_mask & (uint16_t)(1u<<terrain))) ||
        (overlay<16 && (traits.overlay_mask & (uint16_t)(1u<<overlay)));
}
