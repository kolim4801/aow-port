/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aow_net.h"
#include "../platform/aow_platform.h"
#include <string.h>
#include <zlib.h>

_Static_assert(AOW_PBEM_HEADER_SIZE == 171, "PBEM header size");

bool aow_mp_session_config_init(aow_mp_session_config_t *config, uint8_t player_count)
{
    unsigned i;
    if (config == NULL || player_count == 0 || player_count > AOW_MP_MAX_PLAYERS)
        return false;
    memset(config, 0, sizeof(*config));
    config->player_count = player_count;
    for (i = 0; i < player_count; ++i) {
        config->players[i].team_id = (uint8_t)i;
        config->allied_team_masks[i] = (uint16_t)(1u << i);
    }
    return true;
}

bool aow_mp_session_config_validate(const aow_mp_session_config_t *config)
{
    unsigned i, j;
    uint16_t occupied = 0;
    if (config == NULL || config->player_count == 0 ||
        config->player_count > AOW_MP_MAX_PLAYERS ||
        (config->turn_mode != AOW_TURN_CLASSIC && config->turn_mode != AOW_TURN_SIMULTANEOUS) ||
        config->pbkdf2_iterations > AOW_PBEM_MAX_ITERATIONS ||
        (config->fog_of_war_privacy_mask & ~((1u << config->player_count) - 1u)) != 0)
        return false;
    for (i = 0; i < AOW_MP_MAX_PLAYERS; ++i) {
        const aow_mp_player_t *p = &config->players[i];
        if (i < config->player_count) {
            if (p->team_id >= AOW_MP_MAX_PLAYERS ||
                (p->kind != AOW_MP_HUMAN && p->kind != AOW_MP_AI))
                return false;
            occupied |= (uint16_t)(1u << p->team_id);
        } else if (p->team_id != 0 || p->kind != AOW_MP_HUMAN || p->controller_slot != 0) {
            return false;
        }
        if ((config->allied_team_masks[i] & ~AOW_MP_PLAYER_MASK) != 0)
            return false;
    }
    for (i = 0; i < AOW_MP_MAX_PLAYERS; ++i) {
        if ((occupied & (1u << i)) == 0)
            continue;
        if ((config->allied_team_masks[i] & (1u << i)) == 0)
            return false;
        for (j = 0; j < AOW_MP_MAX_PLAYERS; ++j) {
            if ((occupied & (1u << j)) != 0 &&
                !!(config->allied_team_masks[i] & (1u << j)) !=
                !!(config->allied_team_masks[j] & (1u << i)))
                return false;
        }
    }
    return true;
}

bool aow_mp_players_allied(const aow_mp_session_config_t *config, uint8_t a, uint8_t b)
{
    return aow_mp_session_config_validate(config) && a < config->player_count &&
           b < config->player_count &&
           (config->allied_team_masks[config->players[a].team_id] &
            (1u << config->players[b].team_id)) != 0;
}

bool aow_hotseat_advance(const aow_mp_session_config_t *config, uint32_t turn_number,
                         uint8_t current_player, aow_hotseat_handover_t *handover)
{
    unsigned i, start;
    if (!aow_mp_session_config_validate(config) || handover == NULL || handover->pending ||
        (current_player != AOW_MP_NO_PLAYER && current_player >= config->player_count))
        return false;
    start = current_player == AOW_MP_NO_PLAYER ? 0u : (unsigned)current_player + 1u;
    for (i = 0; i < config->player_count; ++i) {
        unsigned next = (start + i) % config->player_count;
        if (config->players[next].kind == AOW_MP_HUMAN) {
            unsigned mask = 1u << next;
            if (current_player != AOW_MP_NO_PLAYER)
                mask |= 1u << current_player;
            handover->turn_number = turn_number;
            handover->outgoing_player = current_player;
            handover->incoming_player = (uint8_t)next;
            handover->pending = true;
            handover->hide_fog_of_war = config->hotseat_handover &&
                                        (config->fog_of_war_privacy_mask & mask) != 0;
            return true;
        }
    }
    return false;
}

bool aow_hotseat_accept(aow_hotseat_handover_t *handover, uint8_t player)
{
    if (handover == NULL || !handover->pending || player != handover->incoming_player)
        return false;
    handover->pending = false;
    handover->hide_fog_of_war = false;
    return true;
}

static bool write_header(aow_writer_t *w, const aow_pbem_info_t *info, uint32_t iterations,
                         const uint8_t *salt, const uint8_t *nonce, uint32_t plain_len,
                         uint32_t compressed_len, const aow_sha256_digest_t *digest)
{
    unsigned i;
    bool ok = aow_writer_write_bytes(w, "AOWP", 4) &&
              aow_writer_write_u16(w, AOW_PBEM_VERSION) &&
              aow_writer_write_u16(w, info->flags) &&
              aow_writer_write_bytes(w, info->session_id, AOW_MP_SESSION_ID_SIZE) &&
              aow_writer_write_u32(w, info->turn_number) &&
              aow_writer_write_u8(w, info->sender_player) &&
              aow_writer_write_u8(w, info->recipient_player) &&
              aow_writer_write_u8(w, info->config.player_count) &&
              aow_writer_write_u8(w, (uint8_t)info->config.turn_mode);
    for (i = 0; i < AOW_MP_MAX_PLAYERS && ok; ++i)
        ok = aow_writer_write_u8(w, info->config.players[i].team_id) &&
             aow_writer_write_u8(w, (uint8_t)info->config.players[i].kind) &&
             aow_writer_write_u8(w, info->config.players[i].controller_slot);
    for (i = 0; i < AOW_MP_MAX_PLAYERS && ok; ++i)
        ok = aow_writer_write_u16(w, info->config.allied_team_masks[i]);
    return ok && aow_writer_write_u16(w, info->config.fog_of_war_privacy_mask) &&
           aow_writer_write_u8(w, info->config.hotseat_handover ? 1 : 0) &&
           aow_writer_write_u32(w, iterations) &&
           aow_writer_write_bytes(w, salt, AOW_PBEM_SALT_SIZE) &&
           aow_writer_write_bytes(w, nonce, AOW_PBEM_NONCE_SIZE) &&
           aow_writer_write_u32(w, plain_len) && aow_writer_write_u32(w, compressed_len) &&
           aow_writer_write_bytes(w, digest->bytes, AOW_SHA256_SIZE) &&
           aow_writer_size(w) == AOW_PBEM_HEADER_SIZE;
}

static bool read_header(aow_reader_t *r, aow_pbem_info_t *info, uint8_t *salt,
                        uint8_t *nonce, uint32_t *plain_len, uint32_t *compressed_len,
                        aow_sha256_digest_t *digest)
{
    unsigned i;
    uint8_t magic[4], mode, value;
    uint16_t version;
    if (!aow_reader_read_bytes(r, magic, sizeof(magic)) || memcmp(magic, "AOWP", 4) != 0 ||
        !aow_reader_read_u16(r, &version) || version != AOW_PBEM_VERSION ||
        !aow_reader_read_u16(r, &info->flags) || info->flags != 0 ||
        !aow_reader_read_bytes(r, info->session_id, AOW_MP_SESSION_ID_SIZE) ||
        !aow_reader_read_u32(r, &info->turn_number) ||
        !aow_reader_read_u8(r, &info->sender_player) ||
        !aow_reader_read_u8(r, &info->recipient_player) ||
        !aow_reader_read_u8(r, &info->config.player_count) ||
        !aow_reader_read_u8(r, &mode))
        return false;
    info->config.turn_mode = (aow_turn_mode_t)mode;
    for (i = 0; i < AOW_MP_MAX_PLAYERS; ++i) {
        if (!aow_reader_read_u8(r, &info->config.players[i].team_id) ||
            !aow_reader_read_u8(r, &value) ||
            !aow_reader_read_u8(r, &info->config.players[i].controller_slot))
            return false;
        info->config.players[i].kind = (aow_mp_player_kind_t)value;
    }
    for (i = 0; i < AOW_MP_MAX_PLAYERS; ++i)
        if (!aow_reader_read_u16(r, &info->config.allied_team_masks[i]))
            return false;
    if (!aow_reader_read_u16(r, &info->config.fog_of_war_privacy_mask) ||
        !aow_reader_read_u8(r, &value) || value > 1)
        return false;
    info->config.hotseat_handover = value != 0;
    return aow_reader_read_u32(r, &info->config.pbkdf2_iterations) &&
           info->config.pbkdf2_iterations != 0 &&
           aow_reader_read_bytes(r, salt, AOW_PBEM_SALT_SIZE) &&
           aow_reader_read_bytes(r, nonce, AOW_PBEM_NONCE_SIZE) &&
           aow_reader_read_u32(r, plain_len) && aow_reader_read_u32(r, compressed_len) &&
           aow_reader_read_bytes(r, digest->bytes, AOW_SHA256_SIZE) &&
           aow_reader_tell(r) == AOW_PBEM_HEADER_SIZE &&
           aow_mp_session_config_validate(&info->config) &&
           info->sender_player < info->config.player_count &&
           info->recipient_player < info->config.player_count;
}

aow_pbem_status_t aow_pbem_export(const aow_pbem_info_t *info, const void *plaintext,
                                  size_t plaintext_len, const void *password, size_t password_len,
                                  uint8_t **out, size_t *out_len)
{
    uint8_t keys[64] = {0}, salt[AOW_PBEM_SALT_SIZE], nonce[AOW_PBEM_NONCE_SIZE];
    aow_aes256_ctx_t aes = {{0}};
    aow_sha256_digest_t digest, tag;
    aow_writer_t writer;
    uint8_t *compressed = NULL, *result;
    uLongf compressed_len;
    uint32_t iterations;
    aow_pbem_status_t status = AOW_PBEM_ERR_ARGUMENT;
    aow_writer_init(&writer);
    if (info == NULL || password == NULL || password_len == 0 || out == NULL || out_len == NULL ||
        info->flags != 0 || !aow_mp_session_config_validate(&info->config) ||
        info->sender_player >= info->config.player_count ||
        info->recipient_player >= info->config.player_count ||
        plaintext_len > AOW_PBEM_MAX_PLAINTEXT || (plaintext == NULL && plaintext_len != 0))
        goto done;
    iterations = info->config.pbkdf2_iterations ? info->config.pbkdf2_iterations : AOW_PBEM_DEFAULT_ITERATIONS;
    compressed_len = compressBound((uLong)plaintext_len);
    compressed = aow_malloc((size_t)compressed_len);
    if (compressed == NULL) { status = AOW_PBEM_ERR_MEMORY; goto done; }
    if (compress2(compressed, &compressed_len, plaintext_len ? plaintext : "", (uLong)plaintext_len,
                  Z_DEFAULT_COMPRESSION) != Z_OK) { status = AOW_PBEM_ERR_COMPRESSION; goto done; }
    if (!aow_net_random_bytes(salt, sizeof(salt)) || !aow_net_random_bytes(nonce, sizeof(nonce))) {
        status = AOW_PBEM_ERR_RANDOM; goto done;
    }
    if (!aow_pbkdf2_hmac_sha256(password, password_len, salt, sizeof(salt), iterations, keys, sizeof(keys))) {
        status = AOW_PBEM_ERR_ARGUMENT; goto done;
    }
    aow_sha256_bytes(plaintext_len ? plaintext : "", plaintext_len, &digest);
    if (!write_header(&writer, info, iterations, salt, nonce, (uint32_t)plaintext_len,
                      (uint32_t)compressed_len, &digest)) { status = AOW_PBEM_ERR_MEMORY; goto done; }
    aow_aes256_init(&aes, keys);
    aow_aes256_ctr_xor(&aes, nonce, compressed, (size_t)compressed_len);
    if (!aow_writer_write_bytes(&writer, compressed, (size_t)compressed_len)) {
        status = AOW_PBEM_ERR_MEMORY; goto done;
    }
    aow_hmac_sha256(keys + 32, 32, aow_writer_data(&writer), aow_writer_size(&writer), &tag);
    if (!aow_writer_write_bytes(&writer, tag.bytes, sizeof(tag.bytes))) {
        status = AOW_PBEM_ERR_MEMORY; goto done;
    }
    result = aow_writer_detach(&writer, out_len);
    if (result == NULL) { status = AOW_PBEM_ERR_MEMORY; goto done; }
    *out = result;
    status = AOW_PBEM_OK;
done:
    aow_secure_zero(keys, sizeof(keys));
    aow_secure_zero(&aes, sizeof(aes));
    aow_free(compressed);
    aow_writer_destroy(&writer);
    return status;
}

aow_pbem_status_t aow_pbem_import(const void *package, size_t package_len,
                                  const void *password, size_t password_len,
                                  aow_pbem_info_t *info, uint8_t **out, size_t *out_len)
{
    uint8_t keys[64] = {0}, salt[AOW_PBEM_SALT_SIZE], nonce[AOW_PBEM_NONCE_SIZE];
    aow_aes256_ctx_t aes = {{0}};
    aow_pbem_info_t parsed = {0};
    aow_sha256_digest_t expected, actual, tag;
    aow_reader_t reader;
    uint32_t plain_len, compressed_len;
    uint8_t *compressed = NULL, *plain = NULL;
    const uint8_t *bytes = package;
    uLongf actual_len;
    aow_pbem_status_t status = AOW_PBEM_ERR_ARGUMENT;
    if (package == NULL || password == NULL || password_len == 0 || info == NULL || out == NULL || out_len == NULL)
        goto done;
    status = AOW_PBEM_ERR_FORMAT;
    if (package_len < AOW_PBEM_HEADER_SIZE + AOW_PBEM_TAG_SIZE)
        goto done;
    aow_reader_init(&reader, package, AOW_PBEM_HEADER_SIZE);
    if (!read_header(&reader, &parsed, salt, nonce, &plain_len, &compressed_len, &expected) ||
        plain_len > AOW_PBEM_MAX_PLAINTEXT ||
        (size_t)compressed_len != package_len - AOW_PBEM_HEADER_SIZE - AOW_PBEM_TAG_SIZE)
        goto done;
    if (!aow_pbkdf2_hmac_sha256(password, password_len, salt, sizeof(salt),
                                parsed.config.pbkdf2_iterations, keys, sizeof(keys))) {
        status = AOW_PBEM_ERR_ARGUMENT; goto done;
    }
    aow_hmac_sha256(keys + 32, 32, bytes, package_len - AOW_PBEM_TAG_SIZE, &tag);
    if (!aow_ct_memeq(tag.bytes, bytes + package_len - AOW_PBEM_TAG_SIZE, AOW_PBEM_TAG_SIZE)) {
        status = AOW_PBEM_ERR_BAD_PASS_OR_TAMPER; goto done;
    }
    compressed = aow_malloc(compressed_len);
    plain = aow_malloc(plain_len);
    if (compressed == NULL || plain == NULL) { status = AOW_PBEM_ERR_MEMORY; goto done; }
    memcpy(compressed, bytes + AOW_PBEM_HEADER_SIZE, compressed_len);
    aow_aes256_init(&aes, keys);
    aow_aes256_ctr_xor(&aes, nonce, compressed, compressed_len);
    actual_len = plain_len == 0 ? 1 : plain_len;
    if (uncompress(plain, &actual_len, compressed, compressed_len) != Z_OK || actual_len != plain_len) {
        status = AOW_PBEM_ERR_COMPRESSION; goto done;
    }
    aow_sha256_bytes(plain, plain_len, &actual);
    if (!aow_ct_memeq(actual.bytes, expected.bytes, AOW_SHA256_SIZE)) {
        status = AOW_PBEM_ERR_INTEGRITY; goto done;
    }
    *info = parsed;
    *out = plain;
    *out_len = plain_len;
    plain = NULL;
    status = AOW_PBEM_OK;
done:
    aow_secure_zero(keys, sizeof(keys));
    aow_secure_zero(&aes, sizeof(aes));
    aow_free(compressed);
    aow_free(plain);
    return status;
}

aow_pbem_status_t aow_pbem_export_file(const char *path, const aow_pbem_info_t *info,
                                       const void *plaintext, size_t plaintext_len,
                                       const void *password, size_t password_len)
{
    uint8_t *package;
    size_t package_len;
    aow_pbem_status_t status;
    if (path == NULL) return AOW_PBEM_ERR_ARGUMENT;
    status = aow_pbem_export(info, plaintext, plaintext_len, password, password_len, &package, &package_len);
    if (status == AOW_PBEM_OK) {
        if (!aow_file_write_all(path, package, package_len)) status = AOW_PBEM_ERR_IO;
        aow_free(package);
    }
    return status;
}

aow_pbem_status_t aow_pbem_import_file(const char *path, const void *password,
                                       size_t password_len, aow_pbem_info_t *info,
                                       uint8_t **out, size_t *out_len)
{
    uint8_t *package;
    size_t package_len;
    aow_pbem_status_t status;
    if (path == NULL || password == NULL || password_len == 0 || info == NULL || out == NULL || out_len == NULL)
        return AOW_PBEM_ERR_ARGUMENT;
    if (!aow_file_read_all(path, (size_t)compressBound(AOW_PBEM_MAX_PLAINTEXT) +
                          AOW_PBEM_HEADER_SIZE + AOW_PBEM_TAG_SIZE, &package, &package_len))
        return AOW_PBEM_ERR_IO;
    status = aow_pbem_import(package, package_len, password, password_len, info, out, out_len);
    aow_free(package);
    return status;
}
