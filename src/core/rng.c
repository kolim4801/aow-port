/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aow_core.h"

#include <string.h>

void aow_rng_seed(aow_rng_t *rng, uint64_t seed)
{
    rng->state = seed;
}

uint64_t aow_rng_next_u64(aow_rng_t *rng)
{
    rng->state += UINT64_C(0x9e3779b97f4a7c15);
    uint64_t z = rng->state;
    z = (z ^ (z >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
    z = (z ^ (z >> 27)) * UINT64_C(0x94d049bb133111eb);
    return z ^ (z >> 31);
}

uint32_t aow_rng_next_u32(aow_rng_t *rng)
{
    return (uint32_t)(aow_rng_next_u64(rng) >> 32);
}

uint32_t aow_rng_next_range_u32(aow_rng_t *rng, uint32_t min, uint32_t max)
{
    if (max <= min)
        return min;

    uint32_t range = max - min;
    uint64_t product = (uint64_t)aow_rng_next_u32(rng) * range;
    if ((uint32_t)product < range) {
        uint32_t threshold = (uint32_t)(0U - range) % range;
        while ((uint32_t)product < threshold)
            product = (uint64_t)aow_rng_next_u32(rng) * range;
    }
    return min + (uint32_t)(product >> 32);
}

double aow_rng_next_f64(aow_rng_t *rng)
{
    return (aow_rng_next_u64(rng) >> 11) * (1.0 / 9007199254740992.0);
}

uint64_t aow_rng_get_state(const aow_rng_t *rng)
{
    return rng->state;
}

void aow_rng_set_state(aow_rng_t *rng, uint64_t state)
{
    rng->state = state;
}

uint64_t aow_fnv1a64_init(void)
{
    return UINT64_C(0xcbf29ce484222325);
}

uint64_t aow_fnv1a64_update(uint64_t state, const void *data, size_t size)
{
    const unsigned char *bytes = data;
    for (size_t i = 0; i < size; ++i)
        state = (state ^ bytes[i]) * UINT64_C(0x100000001b3);
    return state;
}

uint64_t aow_fnv1a64_update_u32_le(uint64_t state, uint32_t value)
{
    uint8_t bytes[4];
    for (size_t i = 0; i < sizeof bytes; ++i) {
        bytes[i] = (uint8_t)value;
        value >>= 8;
    }
    return aow_fnv1a64_update(state, bytes, sizeof bytes);
}

uint64_t aow_fnv1a64_update_u64_le(uint64_t state, uint64_t value)
{
    state = aow_fnv1a64_update_u32_le(state, (uint32_t)value);
    return aow_fnv1a64_update_u32_le(state, (uint32_t)(value >> 32));
}

uint64_t aow_fnv1a64_update_str(uint64_t state, const char *str)
{
    return aow_fnv1a64_update(state, str, strlen(str) + 1);
}

uint64_t aow_fnv1a64(const void *data, size_t size)
{
    return aow_fnv1a64_update(aow_fnv1a64_init(), data, size);
}
