/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "rmg/aow_rmg.h"

enum { Q16 = 65536, PERIOD = 256 * Q16 };

void aow_rmg_noise_init(aow_rmg_noise_t *noise, uint64_t seed)
{
    aow_rng_t rng;
    aow_rng_seed(&rng, seed);
    noise->seed = seed;
    for (unsigned i = 0; i < 256; ++i)
        noise->perm[i] = (uint8_t)i;
    for (unsigned i = 255; i > 0; --i) {
        unsigned j = aow_rng_next_range_u32(&rng, 0, i + 1);
        uint8_t saved = noise->perm[i];
        noise->perm[i] = noise->perm[j];
        noise->perm[j] = saved;
    }
    for (unsigned i = 0; i < 256; ++i)
        noise->perm[256 + i] = noise->perm[i];
}

static int32_t wrap(int32_t coord)
{
    int32_t remainder = coord % PERIOD;
    return remainder < 0 ? remainder + PERIOD : remainder;
}

static int64_t smooth(int64_t t)
{
    return t * t * (3 * Q16 - 2 * t) / ((int64_t)Q16 * Q16);
}

static int32_t lerp(int32_t a, int32_t b, int64_t t)
{
    return (int32_t)(((Q16 - t) * a + t * b) / Q16);
}

static int32_t lattice(const aow_rmg_noise_t *noise, unsigned x, unsigned y)
{
    unsigned h = noise->perm[noise->perm[x] + y];
    unsigned low = noise->perm[h + noise->perm[y]];
    return (int32_t)(h * 256 + low);
}

int32_t aow_rmg_noise_value2d(const aow_rmg_noise_t *noise, int32_t x_q16, int32_t y_q16)
{
    int32_t x = wrap(x_q16), y = wrap(y_q16);
    unsigned ix = (unsigned)(x / Q16), iy = (unsigned)(y / Q16);
    int64_t tx = smooth(x % Q16), ty = smooth(y % Q16);
    int32_t near = lerp(lattice(noise, ix, iy), lattice(noise, ix + 1, iy), tx);
    int32_t far = lerp(lattice(noise, ix, iy + 1), lattice(noise, ix + 1, iy + 1), tx);
    return lerp(near, far, ty);
}

int32_t aow_rmg_noise_fbm2d(const aow_rmg_noise_t *noise, int32_t x_q16, int32_t y_q16,
                           int32_t octaves)
{
    if (octaves < 1) octaves = 1;
    if (octaves > 16) octaves = 16;
    int32_t x = wrap(x_q16), y = wrap(y_q16);
    int64_t sum = 0, weight = Q16, total = 0;
    for (int32_t i = 0; i < octaves; ++i) {
        sum += weight * aow_rmg_noise_value2d(noise, x, y);
        total += weight;
        weight /= 2;
        x = (2 * x) % PERIOD;
        y = (2 * y) % PERIOD;
    }
    return (int32_t)(sum / total);
}

int32_t aow_rmg_radial_continent_mask(int32_t x, int32_t y, int32_t width, int32_t height)
{
    if (width <= 0 || height <= 0 || x < 0 || x >= width || y < 0 || y >= height)
        return 0;
    int64_t dx = width > 1 ? ((int64_t)2 * x - (width - 1)) * Q16 / (width - 1) : 0;
    int64_t dy = height > 1 ? ((int64_t)2 * y - (height - 1)) * Q16 / (height - 1) : 0;
    int64_t squared = (dx * dx + dy * dy) / Q16;
    return squared >= Q16 ? 0 : (int32_t)(65535 - smooth(squared));
}
