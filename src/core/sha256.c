/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aow_core.h"

#include <string.h>

static uint32_t rotr(uint32_t x, unsigned n)
{
    return (x >> n) | (x << (32U - n));
}

static void transform(aow_sha256_ctx_t *ctx, const uint8_t block[64])
{
    static const uint32_t k[64] = {
        0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U,
        0x3956c25bU, 0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U,
        0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U,
        0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U, 0xc19bf174U,
        0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU,
        0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU,
        0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U,
        0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U,
        0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU, 0x53380d13U,
        0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
        0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U,
        0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U,
        0x19a4c116U, 0x1e376c08U, 0x2748774cU, 0x34b0bcb5U,
        0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
        0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U,
        0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U
    };
    uint32_t w[64] = {0}, a, b, c, d, e, f, g, h;
    size_t i;
    for (i = 0; i < 16; ++i) {
        w[i] = ((uint32_t)block[i * 4] << 24) |
               ((uint32_t)block[i * 4 + 1] << 16) |
               ((uint32_t)block[i * 4 + 2] << 8) | block[i * 4 + 3];
    }
    for (; i < 64; ++i) {
        uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = ctx->state[0]; b = ctx->state[1]; c = ctx->state[2]; d = ctx->state[3];
    e = ctx->state[4]; f = ctx->state[5]; g = ctx->state[6]; h = ctx->state[7];
    for (i = 0; i < 64; ++i) {
        uint32_t s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
        uint32_t t1 = h + s1 + ((e & f) ^ (~e & g)) + k[i] + w[i];
        uint32_t s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
        uint32_t t2 = s0 + ((a & b) ^ (a & c) ^ (b & c));
        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    ctx->state[0] += a; ctx->state[1] += b; ctx->state[2] += c; ctx->state[3] += d;
    ctx->state[4] += e; ctx->state[5] += f; ctx->state[6] += g; ctx->state[7] += h;
}

void aow_sha256_init(aow_sha256_ctx_t *ctx)
{
    static const uint32_t initial[8] = {
        0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
        0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U
    };
    memcpy(ctx->state, initial, sizeof initial);
    ctx->length = 0;
}

void aow_sha256_update(aow_sha256_ctx_t *ctx, const void *data, size_t size)
{
    const uint8_t *input = data;
    size_t used = (size_t)(ctx->length % 64U);
    ctx->length += (uint64_t)size;
    while (size != 0) {
        size_t n = 64U - used;
        if (n > size) n = size;
        memcpy(ctx->block + used, input, n);
        used += n; input += n; size -= n;
        if (used == 64U) {
            transform(ctx, ctx->block);
            used = 0;
        }
    }
}

void aow_sha256_final(aow_sha256_ctx_t *ctx, aow_sha256_digest_t *digest)
{
    uint64_t bits = ctx->length * UINT64_C(8);
    size_t used = (size_t)(ctx->length % 64U), i;
    ctx->block[used++] = 0x80;
    if (used > 56U) {
        memset(ctx->block + used, 0, 64U - used);
        transform(ctx, ctx->block);
        used = 0;
    }
    memset(ctx->block + used, 0, 56U - used);
    for (i = 0; i < 8; ++i) ctx->block[63U - i] = (uint8_t)(bits >> (i * 8));
    transform(ctx, ctx->block);
    for (i = 0; i < 32; ++i)
        digest->bytes[i] = (uint8_t)(ctx->state[i / 4] >> (24U - (i % 4) * 8U));
}

void aow_sha256_bytes(const void *data, size_t size, aow_sha256_digest_t *digest)
{
    aow_sha256_ctx_t ctx;
    aow_sha256_init(&ctx);
    aow_sha256_update(&ctx, data, size);
    aow_sha256_final(&ctx, digest);
}

bool aow_sha256_file(const char *path, aow_sha256_digest_t *digest)
{
    uint8_t buffer[16384];
    aow_sha256_ctx_t ctx;
    FILE *file = fopen(path, "rb");
    size_t n;
    bool ok;
    if (file == NULL) return false;
    aow_sha256_init(&ctx);
    while ((n = fread(buffer, 1, sizeof buffer, file)) != 0)
        aow_sha256_update(&ctx, buffer, n);
    ok = !ferror(file);
    if (fclose(file) != 0) ok = false;
    if (ok) aow_sha256_final(&ctx, digest);
    return ok;
}

void aow_sha256_to_hex(const aow_sha256_digest_t *digest, char hex[AOW_SHA256_HEX_SIZE])
{
    static const char digits[] = "0123456789abcdef";
    size_t i;
    for (i = 0; i < AOW_SHA256_SIZE; ++i) {
        hex[i * 2] = digits[digest->bytes[i] >> 4];
        hex[i * 2 + 1] = digits[digest->bytes[i] & 15U];
    }
    hex[64] = '\0';
}

static int hex_value(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool aow_sha256_from_hex(const char *hex, aow_sha256_digest_t *digest)
{
    aow_sha256_digest_t parsed;
    size_t i;
    if (hex == NULL || strlen(hex) != 64) return false;
    for (i = 0; i < AOW_SHA256_SIZE; ++i) {
        int hi = hex_value(hex[i * 2]), lo = hex_value(hex[i * 2 + 1]);
        if (hi < 0 || lo < 0) return false;
        parsed.bytes[i] = (uint8_t)((hi << 4) | lo);
    }
    *digest = parsed;
    return true;
}

bool aow_sha256_equal(const aow_sha256_digest_t *left, const aow_sha256_digest_t *right)
{
    unsigned diff = 0;
    size_t i;
    for (i = 0; i < AOW_SHA256_SIZE; ++i) diff |= left->bytes[i] ^ right->bytes[i];
    return diff == 0;
}
