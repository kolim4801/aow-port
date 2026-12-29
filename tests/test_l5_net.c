/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET test_socket_t;
#define TEST_INVALID_SOCKET INVALID_SOCKET
#define test_close_socket closesocket
#else
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
typedef int test_socket_t;
#define TEST_INVALID_SOCKET (-1)
#define test_close_socket close
#endif
#include "core/aow_core.h"
#include "platform/aow_platform.h"
#include "net/aow_net.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s:%d: %s failed\n", __func__, __LINE__, #expr); goto cleanup; \
} } while (0)
#define RUN(fn) do { bool passed = (fn)(); printf("%s: %s\n", passed ? "PASS" : "FAIL", #fn); if (!passed) ok = false; } while (0)

static bool unhex(const char *s, uint8_t *out, size_t n)
{
    for (size_t i = 0; i < n; ++i) {
        unsigned v;
        if (sscanf(s + 2 * i, "%2x", &v) != 1) return false;
        out[i] = (uint8_t)v;
    }
    return true;
}

static bool test_aes256_hmac_pbkdf2(void)
{
    static const char *const hmac_hex[] = {
        "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7",
        "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843",
        "773ea91e36800e46854db8ebd09181a72959098b3ef8c122d9635514ced565fe",
        "82558a389a443c0ea4cc819899f2083a85f0faa3e578f8077a2e3ff46729665b",
        "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54",
        "9b09ffa71b942fcb27635fbcd5b0e944bfdc63644f0713938a7f51535c3a35e2"
    };
    static const char *const pbkdf_hex[] = {
        "120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b",
        "ae4d0c95af6b46d32d0adff928f06dd02a303f8ef3c251dfd6e2d85a95474c43",
        "c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a"
    };
    const uint32_t iterations[] = {1, 2, 4096};
    const char *long6 = "Test Using Larger Than Block-Size Key - Hash Key First";
    const char *long7 = "This is a test using a larger than block-size key and a larger than block-size data. The key needs to be hashed before being used by the HMAC algorithm.";
    uint8_t key[131], data[152], expected[64], buf[64], counter[16], block[16], zero[32] = {0};
    aow_aes256_ctx_t aes;
    aow_sha256_digest_t digest, stream;
    aow_hmac_sha256_ctx_t hmac;
    CHECK(unhex("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f", key, 32));
    CHECK(unhex("00112233445566778899aabbccddeeff", block, 16));
    CHECK(unhex("8ea2b7ca516745bfeafc49904b496089", expected, 16));
    aow_aes256_init(&aes, key); aow_aes256_encrypt_block(&aes, block, buf);
    CHECK(!memcmp(buf, expected, 16)); aow_aes256_decrypt_block(&aes, buf, buf + 16);
    CHECK(!memcmp(buf + 16, block, 16));
    CHECK(unhex("603deb1015ca71be2b73aef0857d77811f352c073b6108d72d9810a30914dff4", key, 32));
    CHECK(unhex("f0f1f2f3f4f5f6f7f8f9fafbfcfdfeff", counter, 16));
    CHECK(unhex("6bc1bee22e409f96e93d7e117393172aae2d8a571e03ac9c9eb76fac45af8e5130c81c46a35ce411e5fbc1191a0a52eff69f2445df4f9b17ad2b417be66c3710", buf, 64));
    CHECK(unhex("601ec313775789a5b7a7f504bbf3d228f443e3ca4d62b59aca84e990cacaf5c52b0930daa23de94ce87017ba2d84988ddfc9c58db67aada613c2dd08457941a6", expected, 64));
    aow_aes256_init(&aes, key); aow_aes256_ctr_xor(&aes, counter, buf, 64);
    CHECK(!memcmp(buf, expected, 64));
    memcpy(buf, expected, 37); aow_aes256_ctr_xor(&aes, counter, buf, 37);
    aow_aes256_ctr_xor(&aes, counter, buf, 37); CHECK(!memcmp(buf, expected, 37));
    memset(counter, 0, 16); counter[15] = 255; memset(buf, 0, 32);
    aow_aes256_ctr_xor(&aes, counter, buf, 32); counter[14] = 1; counter[15] = 0;
    aow_aes256_encrypt_block(&aes, counter, block); CHECK(!memcmp(buf + 16, block, 16));
    for (unsigned i = 0; i < 6; ++i) {
        size_t kl, dl;
        if (i == 0) { memset(key, 0x0b, 20); kl = 20; memcpy(data, "Hi There", 8); dl = 8; }
        else if (i == 1) { memcpy(key, "Jefe", 4); kl = 4; memcpy(data, "what do ya want for nothing?", 28); dl = 28; }
        else if (i == 2) { memset(key, 0xaa, 20); kl = 20; memset(data, 0xdd, 50); dl = 50; }
        else if (i == 3) { for (unsigned j = 0; j < 25; ++j) key[j] = (uint8_t)(j + 1); kl = 25; memset(data, 0xcd, 50); dl = 50; }
        else { memset(key, 0xaa, 131); kl = 131; dl = strlen(i == 4 ? long6 : long7); memcpy(data, i == 4 ? long6 : long7, dl); }
        CHECK(unhex(hmac_hex[i], expected, 32));
        aow_hmac_sha256(key, kl, data, dl, &digest);
        aow_hmac_sha256_init(&hmac, key, kl); aow_hmac_sha256_update(&hmac, data, dl / 2);
        aow_hmac_sha256_update(&hmac, data + dl / 2, dl - dl / 2); aow_hmac_sha256_final(&hmac, &stream);
        CHECK(!memcmp(digest.bytes, expected, 32) && aow_sha256_equal(&digest, &stream));
    }
    for (unsigned i = 0; i < 3; ++i) {
        CHECK(unhex(pbkdf_hex[i], expected, 32));
        CHECK(aow_pbkdf2_hmac_sha256("password", 8, "salt", 4, iterations[i], buf, 32));
        CHECK(!memcmp(buf, expected, 32));
    }
    CHECK(aow_ct_memeq(zero, zero, 32)); zero[3] = 1; CHECK(!aow_ct_memeq(zero, buf, 32));
    aow_secure_zero(zero, sizeof zero); CHECK(aow_ct_memeq(zero, (uint8_t[32]){0}, 32));
    CHECK(aow_net_random_bytes(buf, 32));
    return true;
cleanup: return false;
}

static bool test_pbem_and_hotseat(void)
{
    bool ok = false; uint8_t *pkg = NULL, *plain = NULL, *large = NULL; size_t pkglen = 0, len = 0;
    char path[512] = {0}; const char *dir = getenv("TMPDIR");
    aow_pbem_info_t info = {0}, got; aow_mp_session_config_t cfg, bad;
    aow_hotseat_handover_t hand = {0}; aow_rng_t rng;
    CHECK(aow_mp_session_config_init(&cfg, 12) && aow_mp_session_config_validate(&cfg));
    for (unsigned i = 0; i < 12; ++i) cfg.allied_team_masks[i] = AOW_MP_PLAYER_MASK;
    CHECK(aow_mp_session_config_validate(&cfg) && aow_mp_players_allied(&cfg, 0, 11));
    CHECK(!aow_mp_session_config_init(&bad, 0) && !aow_mp_session_config_init(&bad, 13));
    CHECK(aow_mp_session_config_init(&cfg, 4)); cfg.allied_team_masks[0] |= 2; cfg.allied_team_masks[1] |= 1;
    CHECK(aow_mp_session_config_validate(&cfg) && aow_mp_players_allied(&cfg, 0, 1) && !aow_mp_players_allied(&cfg, 0, 2));
    bad = cfg; bad.allied_team_masks[1] &= (uint16_t)~1u; CHECK(!aow_mp_session_config_validate(&bad));
    bad = cfg; bad.players[0].team_id = 12; CHECK(!aow_mp_session_config_validate(&bad));
    cfg.hotseat_handover = true; cfg.fog_of_war_privacy_mask = 2; cfg.pbkdf2_iterations = 1000;
    CHECK(aow_hotseat_advance(&cfg, 7, 0, &hand) && hand.pending && hand.hide_fog_of_war && hand.incoming_player == 1);
    CHECK(!aow_hotseat_accept(&hand, 2) && hand.pending); CHECK(aow_hotseat_accept(&hand, 1) && !hand.pending);
    info.config = cfg; info.turn_number = 7; info.sender_player = 0; info.recipient_player = 1;
    for (unsigned i = 0; i < sizeof info.session_id; ++i) info.session_id[i] = (uint8_t)i;
    CHECK(aow_pbem_export(&info, "payload", 7, "secret", 6, &pkg, &pkglen) == AOW_PBEM_OK);
    CHECK(aow_pbem_import(pkg, pkglen, "secret", 6, &got, &plain, &len) == AOW_PBEM_OK);
    CHECK(len == 7 && !memcmp(plain, "payload", 7) && got.turn_number == 7 && got.sender_player == 0 && got.recipient_player == 1 && !memcmp(got.session_id, info.session_id, sizeof info.session_id) && got.config.pbkdf2_iterations == 1000);
    aow_free(plain); plain = NULL;
    CHECK(aow_pbem_import(pkg, pkglen, "wrong", 5, &got, &plain, &len) == AOW_PBEM_ERR_BAD_PASS_OR_TAMPER);
    { const size_t positions[] = {8, AOW_PBEM_HEADER_SIZE, pkglen - 1};
      for (unsigned i = 0; i < 3; ++i) { pkg[positions[i]] ^= 1; CHECK(aow_pbem_import(pkg, pkglen, "secret", 6, &got, &plain, &len) == AOW_PBEM_ERR_BAD_PASS_OR_TAMPER); pkg[positions[i]] ^= 1; } }
    aow_free(pkg); pkg = NULL;
    info.config.pbkdf2_iterations = 0;
    CHECK(aow_pbem_export(&info, NULL, 0, "secret", 6, &pkg, &pkglen) == AOW_PBEM_OK);
    CHECK(aow_pbem_import(pkg, pkglen, "secret", 6, &got, &plain, &len) == AOW_PBEM_OK && len == 0 && got.config.pbkdf2_iterations == AOW_PBEM_DEFAULT_ITERATIONS);
    aow_free(pkg); pkg = NULL; aow_free(plain); plain = NULL;
    large = aow_malloc(256u * 1024u); CHECK(large); aow_rng_seed(&rng, 123);
    for (size_t i = 0; i < 256u * 1024u; ++i) large[i] = i % 4 ? (uint8_t)(i % 7) : (uint8_t)aow_rng_next_u32(&rng);
    info.config.pbkdf2_iterations = 1000;
    CHECK(aow_pbem_export(&info, large, 256u * 1024u, "secret", 6, &pkg, &pkglen) == AOW_PBEM_OK);
    CHECK(aow_pbem_import(pkg, pkglen, "secret", 6, &got, &plain, &len) == AOW_PBEM_OK && len == 256u * 1024u && !memcmp(plain, large, len));
    aow_free(plain); plain = NULL;
    if (!dir || strncmp(dir, "/srv/storage/tmp", 16) != 0 || (dir[16] != '\0' && dir[16] != '/')) dir = "/srv/storage/tmp";
    CHECK(snprintf(path, sizeof path, "%s/aow-l5-%" PRIu64 ".aowpbem", dir, aow_time_ns()) > 0);
    CHECK(aow_pbem_export_file(path, &info, large, 256u * 1024u, "secret", 6) == AOW_PBEM_OK);
    CHECK(aow_pbem_import_file(path, "secret", 6, &got, &plain, &len) == AOW_PBEM_OK && len == 256u * 1024u && !memcmp(plain, large, len));
    ok = true;
cleanup:
    if (path[0])
        (void)remove(path);
    aow_free(pkg);
    aow_free(plain);
    aow_free(large);
    return ok;
}

static void put16(uint8_t *p, uint16_t x) { p[0] = (uint8_t)x; p[1] = (uint8_t)(x >> 8); }
static void put32(uint8_t *p, uint32_t x) { put16(p, (uint16_t)x); put16(p + 2, (uint16_t)(x >> 16)); }

static test_socket_t raw_connect(uint16_t port)
{
    test_socket_t fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    struct sockaddr_in addr;
    if (fd == TEST_INVALID_SOCKET) return fd;
    memset(&addr, 0, sizeof addr); addr.sin_family = AF_INET; addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(fd, (const struct sockaddr *)&addr, sizeof addr) != 0) {
        test_close_socket(fd); return TEST_INVALID_SOCKET;
    }
    return fd;
}

static bool frame_is(const aow_lan_frame_t *frame, uint16_t type, uint32_t seq,
                     uint32_t turn, const void *payload, size_t len)
{
    return frame->type == type && frame->seq == seq && frame->turn == turn &&
           frame->payload_len == len && (!len || !memcmp(frame->payload, payload, len));
}

static bool test_lan_tcp_and_udp(void)
{
    bool ok = false, initialized = false; char ip[AOW_LAN_IPV4_SIZE]; uint16_t port;
    aow_lan_discovery_host_t *dh = NULL; aow_lan_discovery_client_t *dc = NULL;
    aow_lan_host_t *host = NULL; aow_lan_client_t *clients[2] = {NULL, NULL};
    test_socket_t raw = TEST_INVALID_SOCKET; uint8_t *large = NULL;
    aow_lan_frame_t received = {0}, frame = {0}; uint32_t peers[AOW_LAN_MAX_REMOTE_PEERS], from = 0;
    aow_lan_announcement_t announcement = {0}; const aow_lan_discovered_t *found; size_t count = 0;
    CHECK(aow_lan_parse_endpoint("127.0.0.1:2345", ip, &port) && !strcmp(ip, "127.0.0.1") && port == 2345);
    CHECK(!aow_lan_parse_endpoint("invalid:2345", ip, &port));
    CHECK(!aow_lan_parse_endpoint("127.0.0.1:0", ip, &port));
    CHECK(!aow_lan_parse_endpoint("127.0.0.1:65536", ip, &port));
    CHECK(aow_net_global_init()); initialized = true;
    dc = aow_lan_discovery_client_open(0, 1000); CHECK(dc);
    strcpy(announcement.game_name, "Test game"); strcpy(announcement.map_name, "Test map");
    announcement.player_count = 2; announcement.max_players = 4; announcement.turn_mode = AOW_TURN_SIMULTANEOUS; announcement.tcp_port = 2345;
    for (unsigned i = 0; i < sizeof announcement.session_id; ++i) announcement.session_id[i] = (uint8_t)(i + 1);
    dh = aow_lan_discovery_host_open(0, "127.0.0.1", aow_lan_discovery_client_bound_port(dc), &announcement); CHECK(dh);
    CHECK(aow_lan_discovery_host_announce(dh));
    for (unsigned i = 0; i < 1000; ++i) {
        CHECK(aow_lan_discovery_client_poll(dc, 100));
        found = aow_lan_discovery_client_hosts(dc, &count);
        if (count) break;
        if (i >= 10) aow_sleep_ms(1);
    }
    CHECK(count == 1 && found && !strcmp(found[0].announcement.game_name, "Test game") && !strcmp(found[0].announcement.map_name, "Test map"));
    CHECK(found[0].announcement.player_count == 2 && found[0].announcement.max_players == 4 && found[0].announcement.turn_mode == AOW_TURN_SIMULTANEOUS && found[0].announcement.tcp_port == 2345 && !memcmp(found[0].announcement.session_id, announcement.session_id, sizeof announcement.session_id));
    CHECK(aow_lan_discovery_client_probe(dc, "127.0.0.1", aow_lan_discovery_host_bound_port(dh)));
    for (unsigned i = 0; i < 1000; ++i) {
        CHECK(aow_lan_discovery_host_poll(dh));
        CHECK(aow_lan_discovery_client_poll(dc, 500));
        found = aow_lan_discovery_client_hosts(dc, &count);
        if (count && found[0].last_seen_ms == 500) break;
        if (i >= 10) aow_sleep_ms(1);
    }
    CHECK(count == 1 && found[0].last_seen_ms == 500);
    CHECK(aow_lan_discovery_client_poll(dc, 1501)); (void)aow_lan_discovery_client_hosts(dc, &count); CHECK(count == 0);
    host = aow_lan_host_open(0); CHECK(host); port = aow_lan_host_bound_port(host); CHECK(port);
    clients[0] = aow_lan_client_open("127.0.0.1", port); clients[1] = aow_lan_client_open("127.0.0.1", port); CHECK(clients[0] && clients[1]);
    for (unsigned i = 0; i < 1000; ++i) {
        CHECK(aow_lan_host_poll(host, 1) && aow_lan_client_poll(clients[0], 1) && aow_lan_client_poll(clients[1], 1));
        if (aow_lan_host_peers(host, peers) == 2 && aow_lan_client_state(clients[0]) == AOW_LAN_CONNECTED && aow_lan_client_state(clients[1]) == AOW_LAN_CONNECTED) break;
    }
    CHECK(aow_lan_host_peers(host, peers) == 2 && aow_lan_client_state(clients[0]) == AOW_LAN_CONNECTED && aow_lan_client_state(clients[1]) == AOW_LAN_CONNECTED);
    frame = (aow_lan_frame_t){.type = 7, .seq = 12, .turn = 3, .payload = (uint8_t *)"hello", .payload_len = 5};
    CHECK(aow_lan_client_send(clients[0], &frame));
    for (unsigned i = 0; i < 1000; ++i) { CHECK(aow_lan_client_poll(clients[0], 1) && aow_lan_host_poll(host, 1)); if (aow_lan_host_recv(host, &from, &received)) break; }
    CHECK(frame_is(&received, 7, 12, 3, "hello", 5)); aow_lan_frame_free(&received);
    CHECK(aow_lan_host_send(host, from, &frame));
    for (unsigned i = 0; i < 1000; ++i) { CHECK(aow_lan_host_poll(host, 1) && aow_lan_client_poll(clients[0], 1)); if (aow_lan_client_recv(clients[0], &received)) break; }
    CHECK(frame_is(&received, 7, 12, 3, "hello", 5)); aow_lan_frame_free(&received);
    CHECK(aow_lan_host_broadcast(host, &frame));
    for (unsigned j = 0; j < 2; ++j) {
        for (unsigned i = 0; i < 1000; ++i) { CHECK(aow_lan_host_poll(host, 1) && aow_lan_client_poll(clients[j], 1)); if (aow_lan_client_recv(clients[j], &received)) break; }
        CHECK(frame_is(&received, 7, 12, 3, "hello", 5)); aow_lan_frame_free(&received);
    }
    large = aow_malloc(128u * 1024u); CHECK(large); for (size_t i = 0; i < 128u * 1024u; ++i) large[i] = (uint8_t)(i * 37u);
    frame.payload = large; frame.payload_len = 128u * 1024u; frame.seq = 13;
    CHECK(aow_lan_client_send(clients[1], &frame));
    for (unsigned i = 0; i < 5000; ++i) { CHECK(aow_lan_client_poll(clients[1], 1) && aow_lan_host_poll(host, 1)); if (aow_lan_host_recv(host, &from, &received)) break; }
    CHECK(frame_is(&received, 7, 13, 3, large, 128u * 1024u)); aow_lan_frame_free(&received);
    CHECK(aow_lan_host_send(host, from, &frame));
    for (unsigned i = 0; i < 5000; ++i) { CHECK(aow_lan_host_poll(host, 1) && aow_lan_client_poll(clients[1], 1)); if (aow_lan_client_recv(clients[1], &received)) break; }
    CHECK(frame_is(&received, 7, 13, 3, large, 128u * 1024u)); aow_lan_frame_free(&received);
    raw = raw_connect(port); CHECK(raw != TEST_INVALID_SOCKET);
    for (unsigned i = 0; i < 1000 && aow_lan_host_peers(host, peers) != 3; ++i) CHECK(aow_lan_host_poll(host, 1));
    CHECK(aow_lan_host_peers(host, peers) == 3);
    { uint8_t wire[31] = {0}; uint32_t crc;
      memcpy(wire, "AOWM", 4); put16(wire + 4, AOW_LAN_VERSION); put16(wire + 6, 9); put32(wire + 8, 77); put32(wire + 12, 8); put32(wire + 16, 7); memcpy(wire + 24, "partial", 7);
      crc = aow_crc32_update(aow_crc32_init(), wire, 20); crc = aow_crc32_update(crc, wire + 24, 7); put32(wire + 20, aow_crc32_final(crc));
      for (size_t pos = 0; pos < sizeof wire;) { size_t n = pos % 2 ? 3 : 1; if (n > sizeof wire - pos) n = sizeof wire - pos; CHECK(send(raw, (const char *)wire + pos, (int)n, 0) == (int)n); pos += n; CHECK(aow_lan_host_poll(host, 1)); }
      for (unsigned i = 0; i < 1000; ++i) { CHECK(aow_lan_host_poll(host, 1)); if (aow_lan_host_recv(host, &from, &received)) break; }
      CHECK(frame_is(&received, 9, 77, 8, "partial", 7)); aow_lan_frame_free(&received);
      wire[0] = 'X'; CHECK(send(raw, (const char *)wire, 24, 0) == 24);
    }
    for (unsigned i = 0; i < 1000 && aow_lan_host_peers(host, peers) != 2; ++i) CHECK(aow_lan_host_poll(host, 1));
    CHECK(aow_lan_host_peers(host, peers) == 2);
    CHECK(aow_lan_client_state(clients[0]) == AOW_LAN_CONNECTED && aow_lan_client_state(clients[1]) == AOW_LAN_CONNECTED);
    ok = true;
cleanup:
    aow_lan_frame_free(&received); aow_free(large);
    if (raw != TEST_INVALID_SOCKET) test_close_socket(raw);
    if (clients[0]) aow_lan_client_close(clients[0]);
    if (clients[1]) aow_lan_client_close(clients[1]);
    if (host) aow_lan_host_close(host);
    if (dh) aow_lan_discovery_host_close(dh);
    if (dc) aow_lan_discovery_client_close(dc);
    if (initialized) aow_net_global_shutdown();
    return ok;
}

typedef struct {
    uint8_t bytes[8];
    unsigned calls;
} local_state_t;

static bool restore_checkpoint(const void *data, size_t size, void *userdata)
{
    local_state_t *state = userdata;
    ++state->calls;
    if (size != sizeof state->bytes)
        return false;
    memcpy(state->bytes, data, size);
    return true;
}

static bool test_sync_and_recovery(void)
{
    static const uint8_t canonical[] = {2, 0, 7, 9, 0, 4, 8, 1};
    static const uint8_t corrupted[] = {2, 0, 7, 9, 0, 4, 8, 0};
    local_state_t local = {0};
    aow_sync_tracker_t host, peer2;
    aow_sync_recovery_request_t request;
    aow_sync_snapshot_t snapshot = {0};
    aow_sha256_digest_t good, bad;
    aow_mp_session_config_t config;
    aow_turn_coordinator_t turns;
    bool ok = false;

    memcpy(local.bytes, corrupted, sizeof corrupted);
    aow_sha256_bytes(canonical, sizeof canonical, &good);
    aow_sha256_bytes(local.bytes, sizeof local.bytes, &bad);
    CHECK(aow_sync_tracker_init(&host, 0x0f, 0));
    CHECK(aow_sync_tracker_begin(&host, 1, 0));
    for (uint8_t i = 0; i < 4; ++i)
        CHECK(aow_sync_tracker_submit(&host, i, 1, 0, &good));
    CHECK(aow_sync_tracker_agreed(&host));
    CHECK(aow_sync_tracker_diverging_count(&host) == 0);
    CHECK(aow_sync_tracker_diverging_mask(&host) == 0);

    CHECK(aow_sync_tracker_begin(&host, 2, 0));
    CHECK(aow_sync_tracker_submit(&host, 0, 2, 0, &good));
    CHECK(aow_sync_tracker_submit(&host, 1, 2, 0, &good));
    CHECK(aow_sync_tracker_submit(&host, 2, 2, 0, &bad));
    CHECK(aow_sync_tracker_diverging_mask(&host) == (1u << 2));
    CHECK(aow_sync_tracker_submit(&host, 3, 2, 0, &good));
    CHECK(!aow_sync_tracker_agreed(&host));
    CHECK(aow_sync_tracker_diverging_mask(&host) == (1u << 2));
    CHECK(aow_sync_tracker_diverging_count(&host) == 1);
    CHECK(aow_sync_tracker_request(&host, 2, &request));
    CHECK(aow_sync_snapshot_build(&host, &request, canonical, sizeof canonical, &snapshot));
    CHECK(snapshot.data && snapshot.size == sizeof canonical);
    peer2 = host;
    snapshot.data[0] ^= 1;
    CHECK(!aow_sync_snapshot_apply(&peer2, 2, &snapshot, restore_checkpoint, &local));
    CHECK(local.calls == 0 && !memcmp(local.bytes, corrupted, sizeof corrupted));
    CHECK(aow_sync_tracker_diverging_mask(&peer2) == (1u << 2));
    snapshot.data[0] ^= 1;
    CHECK(aow_sync_snapshot_apply(&peer2, 2, &snapshot, restore_checkpoint, &local));
    CHECK(local.calls == 1 && !memcmp(local.bytes, canonical, sizeof canonical));
    CHECK(aow_sync_tracker_agreed(&peer2) && !aow_sync_tracker_agreed(&host));
    CHECK(aow_sync_tracker_confirm_recovery(&host, &request));
    CHECK(aow_sync_tracker_agreed(&host));
    CHECK(aow_sync_tracker_diverging_count(&host) == 0);
    CHECK(aow_sync_tracker_diverging_mask(&host) == 0);

    CHECK(aow_mp_session_config_init(&config, 4));
    config.turn_mode = AOW_TURN_CLASSIC;
    CHECK(aow_turn_coordinator_init(&turns, &config, 0x0a, 7));
    CHECK(turns.active_player == 1 && aow_turn_coordinator_can_act(&turns, 1));
    CHECK(!aow_turn_coordinator_mark_ready(&turns, 3));
    CHECK(!aow_turn_coordinator_advance(&turns));
    CHECK(aow_turn_coordinator_mark_ready(&turns, 1));
    CHECK(aow_turn_coordinator_barrier_met(&turns));
    CHECK(aow_turn_coordinator_advance(&turns));
    CHECK(turns.active_player == 3 && turns.turn_number == 7 && !turns.ready_mask);
    CHECK(aow_turn_coordinator_mark_ready(&turns, 3));
    CHECK(aow_turn_coordinator_advance(&turns));
    CHECK(turns.active_player == 1 && turns.turn_number == 8 && !turns.ready_mask);

    config.turn_mode = AOW_TURN_SIMULTANEOUS;
    config.allied_team_masks[0] |= 1u << 1;
    config.allied_team_masks[1] |= 1u << 0;
    config.players[3].kind = AOW_MP_AI;
    CHECK(aow_turn_coordinator_init(&turns, &config, 0x0f, 8));
    CHECK(aow_turn_coordinator_can_act(&turns, 0));
    CHECK(!aow_turn_coordinator_mark_allied_ready(&turns, 0, 2));
    CHECK(aow_turn_coordinator_mark_allied_ready(&turns, 0, 1));
    CHECK(!aow_turn_coordinator_can_act(&turns, 1));
    CHECK(aow_turn_coordinator_mark_ready(&turns, 0));
    CHECK(aow_turn_coordinator_mark_ready(&turns, 2));
    CHECK(!aow_turn_coordinator_barrier_met(&turns));
    CHECK(!aow_turn_coordinator_advance(&turns));
    CHECK(aow_turn_coordinator_mark_ready(&turns, 3));
    CHECK(aow_turn_coordinator_barrier_met(&turns));
    CHECK(aow_turn_coordinator_advance(&turns));
    CHECK(turns.turn_number == 9 && !turns.ready_mask && aow_turn_coordinator_can_act(&turns, 1));
    ok = true;
cleanup:
    aow_sync_snapshot_free(&snapshot);
    return ok;
}

static bool test_simturn_determinism(void)
{
    /* Expected order: q, r, layer, rank, speed, stack, player. */
    static const aow_simturn_claim_t claims[] = {
        {-2, 0, 0, 1,  1, 12, 3}, {-2, 0, 0, 2, 99,  1, 0}, /* rank */
        {-2, 1, 0, 2, 10, 11, 3}, {-2, 1, 0, 2,  9,  2, 0}, /* speed */
        { 0, 0, 0, 3,  8, 10, 1}, { 0, 0, 0, 3,  8,  3, 2}, /* player */
        { 1, 0, 0, 4,  7,  4, 2}, { 1, 0, 0, 4,  7,  5, 2}, /* stack */
        { 2, 1, 0, 5,  6,  6, 0}, { 2, 1, 0, 6,  6,  7, 1},
        { 2, 1, 1, 1,  5,  8, 1}, { 2, 1, 1, 1,  4,  9, 3}
    };
    enum { N = sizeof claims / sizeof claims[0] };
    aow_simturn_outcome_t baseline[N];
    aow_sha256_digest_t reference = {0};
    aow_simturn_resolver_t resolver;
    aow_rng_t rng;
    bool ok = false;

    aow_rng_seed(&rng, UINT64_C(0x5137a21));
    aow_simturn_resolver_init(&resolver, 17);
    for (unsigned run = 0; run < 32; ++run) {
        unsigned order[N];
        size_t count = 0;
        aow_sha256_digest_t hash;
        aow_simturn_resolver_reset(&resolver, 17);
        for (unsigned i = 0; i < N; ++i)
            order[i] = run == 1 ? N - 1u - i : i;
        if (run >= 2) {
            for (unsigned i = N; i > 1; --i) {
                unsigned j = aow_rng_next_range_u32(&rng, 0, i);
                unsigned tmp = order[i - 1];
                order[i - 1] = order[j];
                order[j] = tmp;
            }
        }
        for (unsigned i = 0; i < N; ++i)
            CHECK(aow_simturn_resolver_add(&resolver, &claims[order[i]]));
        CHECK(aow_simturn_resolver_resolve(&resolver));
        const aow_simturn_outcome_t *items = aow_simturn_resolver_outcomes(&resolver, &count);
        CHECK(items && count == N);
        CHECK(aow_simturn_resolver_hash(&resolver, &hash));
        for (size_t i = 0; i < count; ++i) {
            const aow_simturn_claim_t *winner = &claims[i - i % 2];
            CHECK(items[i].claim.stack_id == claims[i].stack_id);
            CHECK(items[i].granted == (i % 2 == 0));
            CHECK(items[i].winning_player == winner->player_id);
            CHECK(items[i].winning_stack == winner->stack_id);
        }
        if (!run) {
            memcpy(baseline, items, sizeof baseline);
            reference = hash;
        } else {
            CHECK(!memcmp(baseline, items, sizeof baseline));
            CHECK(!memcmp(reference.bytes, hash.bytes, sizeof hash.bytes));
        }
    }

    aow_simturn_resolver_reset(&resolver, 18);
    aow_simturn_claim_t duplicate = claims[0];
    ++duplicate.q;
    CHECK(aow_simturn_resolver_add(&resolver, &claims[0]));
    CHECK(aow_simturn_resolver_add(&resolver, &duplicate));
    CHECK(!aow_simturn_resolver_resolve(&resolver));
    ok = true;
cleanup:
    aow_simturn_resolver_destroy(&resolver);
    return ok;
}

int main(void)
{
    bool ok = true;
    RUN(test_aes256_hmac_pbkdf2);
    RUN(test_pbem_and_hotseat);
    RUN(test_lan_tcp_and_udp);
    RUN(test_sync_and_recovery);
    RUN(test_simturn_determinism);
    return ok ? 0 : 1;
}
