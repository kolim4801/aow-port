/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aow_net.h"

#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#endif

static const uint8_t sbox[256] = {
    0x63, 0x7c, 0x77, 0x7b, 0xf2, 0x6b, 0x6f, 0xc5, 0x30, 0x01, 0x67, 0x2b, 0xfe, 0xd7, 0xab, 0x76,
    0xca, 0x82, 0xc9, 0x7d, 0xfa, 0x59, 0x47, 0xf0, 0xad, 0xd4, 0xa2, 0xaf, 0x9c, 0xa4, 0x72, 0xc0,
    0xb7, 0xfd, 0x93, 0x26, 0x36, 0x3f, 0xf7, 0xcc, 0x34, 0xa5, 0xe5, 0xf1, 0x71, 0xd8, 0x31, 0x15,
    0x04, 0xc7, 0x23, 0xc3, 0x18, 0x96, 0x05, 0x9a, 0x07, 0x12, 0x80, 0xe2, 0xeb, 0x27, 0xb2, 0x75,
    0x09, 0x83, 0x2c, 0x1a, 0x1b, 0x6e, 0x5a, 0xa0, 0x52, 0x3b, 0xd6, 0xb3, 0x29, 0xe3, 0x2f, 0x84,
    0x53, 0xd1, 0x00, 0xed, 0x20, 0xfc, 0xb1, 0x5b, 0x6a, 0xcb, 0xbe, 0x39, 0x4a, 0x4c, 0x58, 0xcf,
    0xd0, 0xef, 0xaa, 0xfb, 0x43, 0x4d, 0x33, 0x85, 0x45, 0xf9, 0x02, 0x7f, 0x50, 0x3c, 0x9f, 0xa8,
    0x51, 0xa3, 0x40, 0x8f, 0x92, 0x9d, 0x38, 0xf5, 0xbc, 0xb6, 0xda, 0x21, 0x10, 0xff, 0xf3, 0xd2,
    0xcd, 0x0c, 0x13, 0xec, 0x5f, 0x97, 0x44, 0x17, 0xc4, 0xa7, 0x7e, 0x3d, 0x64, 0x5d, 0x19, 0x73,
    0x60, 0x81, 0x4f, 0xdc, 0x22, 0x2a, 0x90, 0x88, 0x46, 0xee, 0xb8, 0x14, 0xde, 0x5e, 0x0b, 0xdb,
    0xe0, 0x32, 0x3a, 0x0a, 0x49, 0x06, 0x24, 0x5c, 0xc2, 0xd3, 0xac, 0x62, 0x91, 0x95, 0xe4, 0x79,
    0xe7, 0xc8, 0x37, 0x6d, 0x8d, 0xd5, 0x4e, 0xa9, 0x6c, 0x56, 0xf4, 0xea, 0x65, 0x7a, 0xae, 0x08,
    0xba, 0x78, 0x25, 0x2e, 0x1c, 0xa6, 0xb4, 0xc6, 0xe8, 0xdd, 0x74, 0x1f, 0x4b, 0xbd, 0x8b, 0x8a,
    0x70, 0x3e, 0xb5, 0x66, 0x48, 0x03, 0xf6, 0x0e, 0x61, 0x35, 0x57, 0xb9, 0x86, 0xc1, 0x1d, 0x9e,
    0xe1, 0xf8, 0x98, 0x11, 0x69, 0xd9, 0x8e, 0x94, 0x9b, 0x1e, 0x87, 0xe9, 0xce, 0x55, 0x28, 0xdf,
    0x8c, 0xa1, 0x89, 0x0d, 0xbf, 0xe6, 0x42, 0x68, 0x41, 0x99, 0x2d, 0x0f, 0xb0, 0x54, 0xbb, 0x16
};

static const uint8_t inv_sbox[256] = {
    0x52, 0x09, 0x6a, 0xd5, 0x30, 0x36, 0xa5, 0x38, 0xbf, 0x40, 0xa3, 0x9e, 0x81, 0xf3, 0xd7, 0xfb,
    0x7c, 0xe3, 0x39, 0x82, 0x9b, 0x2f, 0xff, 0x87, 0x34, 0x8e, 0x43, 0x44, 0xc4, 0xde, 0xe9, 0xcb,
    0x54, 0x7b, 0x94, 0x32, 0xa6, 0xc2, 0x23, 0x3d, 0xee, 0x4c, 0x95, 0x0b, 0x42, 0xfa, 0xc3, 0x4e,
    0x08, 0x2e, 0xa1, 0x66, 0x28, 0xd9, 0x24, 0xb2, 0x76, 0x5b, 0xa2, 0x49, 0x6d, 0x8b, 0xd1, 0x25,
    0x72, 0xf8, 0xf6, 0x64, 0x86, 0x68, 0x98, 0x16, 0xd4, 0xa4, 0x5c, 0xcc, 0x5d, 0x65, 0xb6, 0x92,
    0x6c, 0x70, 0x48, 0x50, 0xfd, 0xed, 0xb9, 0xda, 0x5e, 0x15, 0x46, 0x57, 0xa7, 0x8d, 0x9d, 0x84,
    0x90, 0xd8, 0xab, 0x00, 0x8c, 0xbc, 0xd3, 0x0a, 0xf7, 0xe4, 0x58, 0x05, 0xb8, 0xb3, 0x45, 0x06,
    0xd0, 0x2c, 0x1e, 0x8f, 0xca, 0x3f, 0x0f, 0x02, 0xc1, 0xaf, 0xbd, 0x03, 0x01, 0x13, 0x8a, 0x6b,
    0x3a, 0x91, 0x11, 0x41, 0x4f, 0x67, 0xdc, 0xea, 0x97, 0xf2, 0xcf, 0xce, 0xf0, 0xb4, 0xe6, 0x73,
    0x96, 0xac, 0x74, 0x22, 0xe7, 0xad, 0x35, 0x85, 0xe2, 0xf9, 0x37, 0xe8, 0x1c, 0x75, 0xdf, 0x6e,
    0x47, 0xf1, 0x1a, 0x71, 0x1d, 0x29, 0xc5, 0x89, 0x6f, 0xb7, 0x62, 0x0e, 0xaa, 0x18, 0xbe, 0x1b,
    0xfc, 0x56, 0x3e, 0x4b, 0xc6, 0xd2, 0x79, 0x20, 0x9a, 0xdb, 0xc0, 0xfe, 0x78, 0xcd, 0x5a, 0xf4,
    0x1f, 0xdd, 0xa8, 0x33, 0x88, 0x07, 0xc7, 0x31, 0xb1, 0x12, 0x10, 0x59, 0x27, 0x80, 0xec, 0x5f,
    0x60, 0x51, 0x7f, 0xa9, 0x19, 0xb5, 0x4a, 0x0d, 0x2d, 0xe5, 0x7a, 0x9f, 0x93, 0xc9, 0x9c, 0xef,
    0xa0, 0xe0, 0x3b, 0x4d, 0xae, 0x2a, 0xf5, 0xb0, 0xc8, 0xeb, 0xbb, 0x3c, 0x83, 0x53, 0x99, 0x61,
    0x17, 0x2b, 0x04, 0x7e, 0xba, 0x77, 0xd6, 0x26, 0xe1, 0x69, 0x14, 0x63, 0x55, 0x21, 0x0c, 0x7d
};

static uint8_t substitute(const volatile uint8_t table[256], uint8_t value)
{
    unsigned result = 0;
    /* Volatile reads preserve the full scan under optimization. */
    for (unsigned i = 0; i < 256; ++i) {
        unsigned mask = 0u - (((i ^ value) - 1u) >> 8 & 1u);
        result |= table[i] & mask;
    }
    return (uint8_t)result;
}

static uint8_t xtime(uint8_t value)
{
    unsigned mask = 0u - (unsigned)(value >> 7);
    return (uint8_t)(((unsigned)value << 1) ^ (0x1bu & mask));
}

static uint8_t gf_mul(uint8_t a, uint8_t b)
{
    uint8_t result = 0;
    for (unsigned i = 0; i < 8; ++i) {
        unsigned mask = 0u - (b & 1u);
        result ^= (uint8_t)(a & mask);
        a = xtime(a);
        b >>= 1;
    }
    return result;
}

void aow_aes256_init(aow_aes256_ctx_t *ctx, const uint8_t key[AOW_AES256_KEY_SIZE])
{
    uint8_t *keys = ctx->round_keys;
    uint8_t word[4], rcon = 1;

    memmove(keys, key, AOW_AES256_KEY_SIZE);
    for (size_t offset = AOW_AES256_KEY_SIZE; offset < sizeof ctx->round_keys; offset += 4) {
        memcpy(word, keys + offset - sizeof word, sizeof word);
        if (offset % AOW_AES256_KEY_SIZE == 0) {
            uint8_t first = word[0];
            word[0] = substitute(sbox, word[1]) ^ rcon;
            word[1] = substitute(sbox, word[2]);
            word[2] = substitute(sbox, word[3]);
            word[3] = substitute(sbox, first);
            rcon = xtime(rcon);
        } else if (offset % AOW_AES256_KEY_SIZE == 16) {
            for (size_t i = 0; i < sizeof word; ++i)
                word[i] = substitute(sbox, word[i]);
        }
        for (size_t i = 0; i < sizeof word; ++i)
            keys[offset + i] = keys[offset + i - AOW_AES256_KEY_SIZE] ^ word[i];
    }
    aow_secure_zero(word, sizeof word);
}

static void add_round_key(uint8_t state[AOW_AES_BLOCK_SIZE], const aow_aes256_ctx_t *ctx,
                          unsigned round)
{
    const uint8_t *key = ctx->round_keys + round * AOW_AES_BLOCK_SIZE;
    for (size_t i = 0; i < AOW_AES_BLOCK_SIZE; ++i)
        state[i] ^= key[i];
}

/* State bytes are stored in column order. SubBytes commutes with ShiftRows. */
static void substitute_shift(uint8_t state[AOW_AES_BLOCK_SIZE], bool inverse)
{
    const uint8_t *table = inverse ? inv_sbox : sbox;
    uint8_t shifted[AOW_AES_BLOCK_SIZE];

    for (unsigned row = 0; row < 4; ++row) {
        unsigned shift = inverse ? 4 - row : row;
        for (unsigned col = 0; col < 4; ++col)
            shifted[4 * col + row] = substitute(table, state[4 * ((col + shift) % 4) + row]);
    }
    memcpy(state, shifted, sizeof shifted);
    aow_secure_zero(shifted, sizeof shifted);
}

static void mix_columns(uint8_t state[AOW_AES_BLOCK_SIZE])
{
    for (unsigned col = 0; col < 4; ++col) {
        uint8_t *p = state + col * 4;
        uint8_t first = p[0];
        uint8_t sum = p[0] ^ p[1] ^ p[2] ^ p[3];
        p[0] ^= sum ^ xtime(p[0] ^ p[1]);
        p[1] ^= sum ^ xtime(p[1] ^ p[2]);
        p[2] ^= sum ^ xtime(p[2] ^ p[3]);
        p[3] ^= sum ^ xtime(p[3] ^ first);
    }
}

static void inverse_mix_columns(uint8_t state[AOW_AES_BLOCK_SIZE])
{
    /* The inverse matrix is the forward matrix applied after this correction. */
    for (unsigned col = 0; col < 4; ++col) {
        uint8_t *p = state + col * 4;
        uint8_t even = gf_mul(p[0] ^ p[2], 4);
        uint8_t odd = gf_mul(p[1] ^ p[3], 4);
        p[0] ^= even;
        p[2] ^= even;
        p[1] ^= odd;
        p[3] ^= odd;
    }
    mix_columns(state);
}

void aow_aes256_encrypt_block(const aow_aes256_ctx_t *ctx,
                              const uint8_t in[AOW_AES_BLOCK_SIZE],
                              uint8_t out[AOW_AES_BLOCK_SIZE])
{
    uint8_t state[AOW_AES_BLOCK_SIZE];
    memcpy(state, in, sizeof state);
    add_round_key(state, ctx, 0);
    for (unsigned round = 1; round < AOW_AES256_ROUNDS; ++round) {
        substitute_shift(state, false);
        mix_columns(state);
        add_round_key(state, ctx, round);
    }
    substitute_shift(state, false);
    add_round_key(state, ctx, AOW_AES256_ROUNDS);
    memcpy(out, state, sizeof state);
    aow_secure_zero(state, sizeof state);
}

void aow_aes256_decrypt_block(const aow_aes256_ctx_t *ctx,
                              const uint8_t in[AOW_AES_BLOCK_SIZE],
                              uint8_t out[AOW_AES_BLOCK_SIZE])
{
    uint8_t state[AOW_AES_BLOCK_SIZE];
    memcpy(state, in, sizeof state);
    add_round_key(state, ctx, AOW_AES256_ROUNDS);
    for (unsigned round = AOW_AES256_ROUNDS - 1; round != 0; --round) {
        substitute_shift(state, true);
        add_round_key(state, ctx, round);
        inverse_mix_columns(state);
    }
    substitute_shift(state, true);
    add_round_key(state, ctx, 0);
    memcpy(out, state, sizeof state);
    aow_secure_zero(state, sizeof state);
}

void aow_aes256_ctr_xor(const aow_aes256_ctx_t *ctx,
                        const uint8_t counter[AOW_AES_BLOCK_SIZE], void *data, size_t size)
{
    uint8_t block[AOW_AES_BLOCK_SIZE], stream[AOW_AES_BLOCK_SIZE];
    uint8_t *bytes = data;

    if (!size) return;
    memcpy(block, counter, sizeof block);
    while (size != 0) {
        size_t count = size < sizeof stream ? size : sizeof stream;
        aow_aes256_encrypt_block(ctx, block, stream);
        for (size_t i = 0; i < count; ++i)
            bytes[i] ^= stream[i];

        unsigned carry = 1;
        for (size_t i = sizeof block; i != 0; --i) {
            carry += block[i - 1];
            block[i - 1] = (uint8_t)carry;
            carry >>= 8;
        }
        bytes += count;
        size -= count;
    }
    aow_secure_zero(block, sizeof block);
    aow_secure_zero(stream, sizeof stream);
}

void aow_hmac_sha256_init(aow_hmac_sha256_ctx_t *ctx, const void *key, size_t key_len)
{
    uint8_t pad[sizeof ctx->inner.block] = {0};

    if (key_len > sizeof pad) {
        aow_sha256_ctx_t hash;
        aow_sha256_digest_t digest;
        aow_sha256_init(&hash);
        aow_sha256_update(&hash, key, key_len);
        aow_sha256_final(&hash, &digest);
        memcpy(pad, digest.bytes, sizeof digest.bytes);
        aow_secure_zero(&hash, sizeof hash);
        aow_secure_zero(&digest, sizeof digest);
    } else if (key_len != 0) {
        memcpy(pad, key, key_len);
    }

    for (size_t i = 0; i < sizeof pad; ++i)
        pad[i] ^= 0x36;
    aow_sha256_init(&ctx->inner);
    aow_sha256_update(&ctx->inner, pad, sizeof pad);

    for (size_t i = 0; i < sizeof pad; ++i)
        pad[i] ^= 0x36 ^ 0x5c;
    aow_sha256_init(&ctx->outer);
    aow_sha256_update(&ctx->outer, pad, sizeof pad);

    aow_secure_zero(pad, sizeof pad);
    /* Both pad blocks have been consumed by SHA-256. */
    aow_secure_zero(ctx->inner.block, sizeof ctx->inner.block);
    aow_secure_zero(ctx->outer.block, sizeof ctx->outer.block);
}

void aow_hmac_sha256_update(aow_hmac_sha256_ctx_t *ctx, const void *data, size_t size)
{
    aow_sha256_update(&ctx->inner, data, size);
}

void aow_hmac_sha256_final(aow_hmac_sha256_ctx_t *ctx, aow_sha256_digest_t *digest)
{
    aow_sha256_digest_t inner;
    aow_sha256_final(&ctx->inner, &inner);
    aow_sha256_update(&ctx->outer, inner.bytes, sizeof inner.bytes);
    aow_sha256_final(&ctx->outer, digest);
    aow_secure_zero(&inner, sizeof inner);
    aow_secure_zero(ctx, sizeof *ctx);
}

void aow_hmac_sha256(const void *key, size_t key_len, const void *data, size_t size,
                     aow_sha256_digest_t *digest)
{
    aow_hmac_sha256_ctx_t ctx;
    aow_hmac_sha256_init(&ctx, key, key_len);
    aow_hmac_sha256_update(&ctx, data, size);
    aow_hmac_sha256_final(&ctx, digest);
}

bool aow_pbkdf2_hmac_sha256(const void *password, size_t password_len,
                            const void *salt, size_t salt_len, uint32_t iterations,
                            void *out, size_t out_len)
{
    if ((!password && password_len) || (!salt && salt_len) || !iterations ||
        !out || !out_len || (out_len - 1) / AOW_SHA256_SIZE >= UINT32_MAX)
        return false;

    aow_hmac_sha256_ctx_t base, salted;
    uint8_t *bytes = out;
    uint32_t block = 1;

    aow_hmac_sha256_init(&base, password, password_len);
    salted = base;
    aow_hmac_sha256_update(&salted, salt, salt_len);
    for (;;) {
        const uint8_t counter[4] = {
            (uint8_t)(block >> 24), (uint8_t)(block >> 16),
            (uint8_t)(block >> 8), (uint8_t)block
        };
        aow_hmac_sha256_ctx_t ctx = salted;
        aow_sha256_digest_t u, sum;
        aow_hmac_sha256_update(&ctx, counter, sizeof counter);
        aow_hmac_sha256_final(&ctx, &u);
        sum = u;
        for (uint32_t i = 1; i < iterations; ++i) {
            ctx = base;
            aow_hmac_sha256_update(&ctx, u.bytes, sizeof u.bytes);
            aow_hmac_sha256_final(&ctx, &u);
            for (size_t j = 0; j < sizeof sum.bytes; ++j)
                sum.bytes[j] ^= u.bytes[j];
        }

        size_t count = out_len < sizeof sum.bytes ? out_len : sizeof sum.bytes;
        memcpy(bytes, sum.bytes, count);
        aow_secure_zero(&u, sizeof u);
        aow_secure_zero(&sum, sizeof sum);
        out_len -= count;
        if (!out_len) break;
        bytes += count;
        ++block;
    }
    aow_secure_zero(&salted, sizeof salted);
    aow_secure_zero(&base, sizeof base);
    return true;
}

bool aow_ct_memeq(const void *a, const void *b, size_t len)
{
    const volatile uint8_t *left = a, *right = b;
    unsigned diff = 0;
    for (size_t i = 0; i < len; ++i)
        diff |= left[i] ^ right[i];
    return diff == 0;
}

void aow_secure_zero(void *ptr, size_t len)
{
    volatile uint8_t *bytes = ptr;
    for (size_t i = 0; i < len; ++i)
        bytes[i] = 0;
}

bool aow_net_random_bytes(void *out, size_t len)
{
    if (!len) return true;
    if (!out) return false;

    uint8_t *bytes = out;
    size_t remaining = len;
#ifdef _WIN32
    typedef NTSTATUS (WINAPI *gen_random_fn)(BCRYPT_ALG_HANDLE, PUCHAR, ULONG, ULONG);
    HMODULE bcrypt = LoadLibraryExW(L"bcrypt.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!bcrypt) return false;
    gen_random_fn generate = (gen_random_fn)(void (*)(void))GetProcAddress(bcrypt, "BCryptGenRandom");
    if (generate) {
        while (remaining != 0) {
            ULONG chunk = remaining > 0xFFFFFFFFUL ? 0xFFFFFFFFUL : (ULONG)remaining;
            if (generate(NULL, bytes, chunk, BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0)
                break;
            bytes += chunk;
            remaining -= chunk;
        }
    }
    FreeLibrary(bcrypt);
#else
    FILE *random = fopen("/dev/urandom", "rb");
    if (!random) return false;
    while (remaining != 0) {
        size_t count = fread(bytes, 1, remaining, random);
        if (!count) break;
        bytes += count;
        remaining -= count;
    }
    if (fclose(random) != 0) {
        aow_secure_zero(out, len);
        return false;
    }
#endif
    if (remaining != 0) aow_secure_zero(out, len);
    return remaining == 0;
}
