/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOW_NET_H
#define AOW_NET_H

#include "../core/aow_core.h"

#define AOW_AES256_KEY_SIZE 32
#define AOW_AES_BLOCK_SIZE 16
#define AOW_AES256_ROUNDS 14

typedef struct {
    uint8_t round_keys[(AOW_AES256_ROUNDS + 1) * AOW_AES_BLOCK_SIZE];
} aow_aes256_ctx_t;

void aow_aes256_init(aow_aes256_ctx_t *ctx, const uint8_t key[AOW_AES256_KEY_SIZE]);
void aow_aes256_encrypt_block(const aow_aes256_ctx_t *ctx,
                              const uint8_t in[AOW_AES_BLOCK_SIZE],
                              uint8_t out[AOW_AES_BLOCK_SIZE]);
void aow_aes256_decrypt_block(const aow_aes256_ctx_t *ctx,
                              const uint8_t in[AOW_AES_BLOCK_SIZE],
                              uint8_t out[AOW_AES_BLOCK_SIZE]);
/* XOR in place. Each call starts at the supplied counter and increments the
 * entire counter in big-endian order. Never reuse counter blocks with a key. */
void aow_aes256_ctr_xor(const aow_aes256_ctx_t *ctx,
                        const uint8_t counter[AOW_AES_BLOCK_SIZE], void *data, size_t size);

typedef struct {
    aow_sha256_ctx_t inner, outer;
} aow_hmac_sha256_ctx_t;

void aow_hmac_sha256_init(aow_hmac_sha256_ctx_t *ctx, const void *key, size_t key_len);
void aow_hmac_sha256_update(aow_hmac_sha256_ctx_t *ctx, const void *data, size_t size);
void aow_hmac_sha256_final(aow_hmac_sha256_ctx_t *ctx, aow_sha256_digest_t *digest);
void aow_hmac_sha256(const void *key, size_t key_len, const void *data, size_t size,
                     aow_sha256_digest_t *digest);
/* Output must not overlap the password or salt. */
bool aow_pbkdf2_hmac_sha256(const void *password, size_t password_len,
                            const void *salt, size_t salt_len, uint32_t iterations,
                            void *out, size_t out_len);
bool aow_ct_memeq(const void *a, const void *b, size_t len);
void aow_secure_zero(void *ptr, size_t len);
bool aow_net_random_bytes(void *out, size_t len);

#define AOW_MP_MAX_PLAYERS 12
#define AOW_MP_SESSION_ID_SIZE 16
#define AOW_MP_NO_PLAYER UINT8_MAX
#define AOW_MP_NO_CONTROLLER UINT8_MAX
#define AOW_MP_PLAYER_MASK ((UINT16_C(1) << AOW_MP_MAX_PLAYERS) - 1)

typedef enum {
    AOW_TURN_CLASSIC = 0,
    AOW_TURN_SIMULTANEOUS = 1
} aow_turn_mode_t;

typedef enum {
    AOW_MP_HUMAN = 0,
    AOW_MP_AI = 1
} aow_mp_player_kind_t;

typedef struct {
    uint8_t team_id;
    aow_mp_player_kind_t kind;
    uint8_t controller_slot;
} aow_mp_player_t;

typedef struct {
    uint8_t player_count;
    aow_turn_mode_t turn_mode;
    aow_mp_player_t players[AOW_MP_MAX_PLAYERS];
    /* Indexed by team ID. Alliances between occupied teams are reciprocal. */
    uint16_t allied_team_masks[AOW_MP_MAX_PLAYERS];
    uint16_t fog_of_war_privacy_mask;
    bool hotseat_handover;
    uint32_t pbkdf2_iterations; /* Zero selects AOW_PBEM_DEFAULT_ITERATIONS. */
} aow_mp_session_config_t;

bool aow_mp_session_config_init(aow_mp_session_config_t *config, uint8_t player_count);
bool aow_mp_session_config_validate(const aow_mp_session_config_t *config);
bool aow_mp_players_allied(const aow_mp_session_config_t *config, uint8_t a, uint8_t b);

typedef struct {
    uint32_t turn_number;
    uint8_t outgoing_player, incoming_player;
    bool pending, hide_fog_of_war;
} aow_hotseat_handover_t;

/* Advance to the next human in player order. Pass AOW_MP_NO_PLAYER to start.
 * Start with a zero-initialized envelope. Accept a pending handover first. */
bool aow_hotseat_advance(const aow_mp_session_config_t *config,
                          uint32_t turn_number, uint8_t current_player,
                          aow_hotseat_handover_t *handover);
bool aow_hotseat_accept(aow_hotseat_handover_t *handover, uint8_t player);

#define AOW_PBEM_VERSION 1
#define AOW_PBEM_HEADER_SIZE 171
#define AOW_PBEM_SALT_SIZE 16
#define AOW_PBEM_NONCE_SIZE AOW_AES_BLOCK_SIZE
#define AOW_PBEM_TAG_SIZE AOW_SHA256_SIZE
#define AOW_PBEM_MAX_PLAINTEXT (16u * 1024u * 1024u)
#define AOW_PBEM_DEFAULT_ITERATIONS UINT32_C(100000)
#define AOW_PBEM_MAX_ITERATIONS UINT32_C(1000000)

typedef enum {
    AOW_PBEM_OK = 0,
    AOW_PBEM_ERR_ARGUMENT,
    AOW_PBEM_ERR_FORMAT,
    AOW_PBEM_ERR_BAD_PASS_OR_TAMPER,
    AOW_PBEM_ERR_MEMORY,
    AOW_PBEM_ERR_RANDOM,
    AOW_PBEM_ERR_COMPRESSION,
    AOW_PBEM_ERR_INTEGRITY,
    AOW_PBEM_ERR_IO
} aow_pbem_status_t;

typedef struct {
    uint8_t session_id[AOW_MP_SESSION_ID_SIZE];
    uint32_t turn_number;
    uint8_t sender_player, recipient_player;
    uint16_t flags; /* Reserved in version 1. Set to zero. */
    aow_mp_session_config_t config;
} aow_pbem_info_t;

/* Wire integers are little-endian. Output buffers belong to the caller
 * (aow_free). Output arguments are updated only on success. */
aow_pbem_status_t aow_pbem_export(const aow_pbem_info_t *info,
                                  const void *plaintext, size_t plaintext_len,
                                  const void *password, size_t password_len,
                                  uint8_t **out, size_t *out_len);
aow_pbem_status_t aow_pbem_import(const void *package, size_t package_len,
                                  const void *password, size_t password_len,
                                  aow_pbem_info_t *info, uint8_t **out, size_t *out_len);
aow_pbem_status_t aow_pbem_export_file(const char *path, const aow_pbem_info_t *info,
                                       const void *plaintext, size_t plaintext_len,
                                       const void *password, size_t password_len);
aow_pbem_status_t aow_pbem_import_file(const char *path, const void *password,
                                       size_t password_len, aow_pbem_info_t *info,
                                       uint8_t **out, size_t *out_len);

#define AOW_LAN_PORT_MIN 2300
#define AOW_LAN_PORT_MAX 2400
#define AOW_LAN_DEFAULT_TCP_PORT 2300
#define AOW_LAN_DEFAULT_UDP_PORT 2301
#define AOW_LAN_MAX_REMOTE_PEERS (AOW_MP_MAX_PLAYERS - 1)
#define AOW_LAN_VERSION 1
#define AOW_LAN_FRAME_HEADER_SIZE 24
#define AOW_LAN_MAX_FRAME_SIZE (4u * 1024u * 1024u)
#define AOW_LAN_IPV4_SIZE 16
#define AOW_LAN_NAME_SIZE 64
#define AOW_LAN_MAX_DISCOVERED 64

/* Call once before opening sockets and balance after closing all sockets. */
bool aow_net_global_init(void);
void aow_net_global_shutdown(void);
bool aow_lan_parse_endpoint(const char *endpoint, char ip[AOW_LAN_IPV4_SIZE], uint16_t *port);

typedef struct {
    uint8_t session_id[AOW_MP_SESSION_ID_SIZE];
    char game_name[AOW_LAN_NAME_SIZE], map_name[AOW_LAN_NAME_SIZE];
    uint8_t player_count, max_players;
    aow_turn_mode_t turn_mode;
    uint16_t tcp_port;
} aow_lan_announcement_t;

typedef struct {
    aow_lan_announcement_t announcement;
    char ip[AOW_LAN_IPV4_SIZE];
    uint64_t last_seen_ms;
} aow_lan_discovered_t;

typedef struct aow_lan_discovery_host aow_lan_discovery_host_t;
typedef struct aow_lan_discovery_client aow_lan_discovery_client_t;

/* NULL target_ip selects the subnet broadcast address. Open with bind_port
 * zero for an ephemeral port. Poll answers probes, announce sends a broadcast
 * on demand. AOWD and AOWQ are CRC-framed, suitable for a trusted local LAN. */
aow_lan_discovery_host_t *aow_lan_discovery_host_open(
    uint16_t bind_port, const char *target_ip, uint16_t target_port,
    const aow_lan_announcement_t *announcement);
void aow_lan_discovery_host_close(aow_lan_discovery_host_t *host);
uint16_t aow_lan_discovery_host_bound_port(const aow_lan_discovery_host_t *host);
bool aow_lan_discovery_host_set_announcement(aow_lan_discovery_host_t *host,
                                               const aow_lan_announcement_t *announcement);
bool aow_lan_discovery_host_announce(aow_lan_discovery_host_t *host);
bool aow_lan_discovery_host_poll(aow_lan_discovery_host_t *host);

aow_lan_discovery_client_t *aow_lan_discovery_client_open(uint16_t bind_port, uint64_t ttl_ms);
void aow_lan_discovery_client_close(aow_lan_discovery_client_t *client);
uint16_t aow_lan_discovery_client_bound_port(const aow_lan_discovery_client_t *client);
bool aow_lan_discovery_client_probe(aow_lan_discovery_client_t *client,
                                    const char *target_ip, uint16_t target_port);
bool aow_lan_discovery_client_poll(aow_lan_discovery_client_t *client, uint64_t now_ms);
/* Borrowed list invalidated by poll or close. Use monotonic time for polling. */
const aow_lan_discovered_t *aow_lan_discovery_client_hosts(
    const aow_lan_discovery_client_t *client, size_t *count);

typedef struct aow_lan_host aow_lan_host_t;
typedef struct aow_lan_client aow_lan_client_t;

typedef struct {
    uint16_t type;
    uint32_t seq, turn;
    uint8_t *payload;
    size_t payload_len;
} aow_lan_frame_t;

typedef enum {
    AOW_LAN_CONNECTING,
    AOW_LAN_CONNECTED,
    AOW_LAN_DISCONNECTED
} aow_lan_connection_state_t;

/* Frame CRC covers the first 20 header bytes and the payload. Send copies a
 * frame into a bounded queue. Successful recv transfers payload ownership to
 * the caller (aow_lan_frame_free). Poll drives network I/O on one thread. */
void aow_lan_frame_free(aow_lan_frame_t *frame);
aow_lan_host_t *aow_lan_host_open(uint16_t port);
void aow_lan_host_close(aow_lan_host_t *host);
uint16_t aow_lan_host_bound_port(const aow_lan_host_t *host);
/* Peer IDs are connection handles, distinct from player IDs. */
size_t aow_lan_host_peers(const aow_lan_host_t *host, uint32_t peers[AOW_LAN_MAX_REMOTE_PEERS]);
bool aow_lan_host_poll(aow_lan_host_t *host, uint32_t timeout_ms);
bool aow_lan_host_send(aow_lan_host_t *host, uint32_t peer, const aow_lan_frame_t *frame);
/* Broadcast queues for every current peer on success. */
bool aow_lan_host_broadcast(aow_lan_host_t *host, const aow_lan_frame_t *frame);
bool aow_lan_host_recv(aow_lan_host_t *host, uint32_t *peer, aow_lan_frame_t *frame);
bool aow_lan_host_disconnect(aow_lan_host_t *host, uint32_t peer);

aow_lan_client_t *aow_lan_client_open(const char *ip, uint16_t port);
void aow_lan_client_close(aow_lan_client_t *client);
aow_lan_connection_state_t aow_lan_client_state(const aow_lan_client_t *client);
bool aow_lan_client_poll(aow_lan_client_t *client, uint32_t timeout_ms);
bool aow_lan_client_send(aow_lan_client_t *client, const aow_lan_frame_t *frame);
bool aow_lan_client_recv(aow_lan_client_t *client, aow_lan_frame_t *frame);

#define AOW_SYNC_MAX_SNAPSHOT (16u * 1024u * 1024u)

typedef struct {
    uint32_t turn, frame;
    uint8_t peer;
    aow_sha256_digest_t expected_hash;
} aow_sync_recovery_request_t;

typedef struct {
    uint32_t turn, frame;
    uint8_t target_peer;
    aow_sha256_digest_t hash;
    uint8_t *data;
    size_t size;
} aow_sync_snapshot_t;

typedef struct {
    uint32_t turn, frame;
    uint16_t active_mask, reported_mask, diverging_mask, recovery_mask;
    uint8_t host_peer;
    bool started;
    aow_sha256_digest_t hashes[AOW_MP_MAX_PLAYERS];
} aow_sync_tracker_t;

bool aow_sync_tracker_init(aow_sync_tracker_t *tracker, uint16_t active_mask, uint8_t host_peer);
/* One current checkpoint. Advance in increasing (turn, frame) order. */
bool aow_sync_tracker_begin(aow_sync_tracker_t *tracker, uint32_t turn, uint32_t frame);
bool aow_sync_tracker_submit(aow_sync_tracker_t *tracker, uint8_t peer, uint32_t turn,
                             uint32_t frame, const aow_sha256_digest_t *hash);
uint16_t aow_sync_tracker_diverging_mask(const aow_sync_tracker_t *tracker);
unsigned aow_sync_tracker_diverging_count(const aow_sync_tracker_t *tracker);
bool aow_sync_tracker_agreed(const aow_sync_tracker_t *tracker);
bool aow_sync_tracker_request(aow_sync_tracker_t *tracker, uint8_t peer,
                              aow_sync_recovery_request_t *request);
/* Build from the host's canonical checkpoint bytes. Free successful output
 * with aow_sync_snapshot_free. Apply only snapshots from the session host. */
bool aow_sync_snapshot_build(const aow_sync_tracker_t *tracker,
                              const aow_sync_recovery_request_t *request,
                              const void *data, size_t size, aow_sync_snapshot_t *snapshot);
void aow_sync_snapshot_free(aow_sync_snapshot_t *snapshot);
/* Restore must commit the exact checkpoint on success and preserve state on
 * failure. The byte span is borrowed only for the duration of the callback. */
typedef bool (*aow_sync_restore_fn)(const void *data, size_t size, void *userdata);
bool aow_sync_snapshot_apply(aow_sync_tracker_t *tracker, uint8_t local_peer,
                              const aow_sync_snapshot_t *snapshot,
                              aow_sync_restore_fn restore, void *userdata);
/* Host records the peer's confirmation only after that peer restores state. */
bool aow_sync_tracker_confirm_recovery(aow_sync_tracker_t *tracker,
                                       const aow_sync_recovery_request_t *confirmation);

typedef struct {
    aow_mp_session_config_t config;
    uint32_t turn_number;
    uint16_t active_mask, ready_mask;
    uint8_t active_player;
} aow_turn_coordinator_t;

/* Initial mask is nonzero and includes only configured players. AI slots
 * participate in the barrier and can be marked ready by the simulation. */
bool aow_turn_coordinator_init(aow_turn_coordinator_t *coordinator,
                                const aow_mp_session_config_t *config,
                                uint16_t active_mask, uint32_t turn_number);
bool aow_turn_coordinator_can_act(const aow_turn_coordinator_t *coordinator, uint8_t player);
bool aow_turn_coordinator_mark_ready(aow_turn_coordinator_t *coordinator, uint8_t player);
/* An allied human controller may ready another human on the same side. */
bool aow_turn_coordinator_mark_allied_ready(aow_turn_coordinator_t *coordinator,
                                            uint8_t controller_player, uint8_t player);
bool aow_turn_coordinator_barrier_met(const aow_turn_coordinator_t *coordinator);
/* Classic advances to the next slot or starts a round. Simultaneous advances
 * only when every active slot is ready and the caller has resolved orders. */
bool aow_turn_coordinator_advance(aow_turn_coordinator_t *coordinator);

typedef struct {
    int32_t q, r, layer;
    uint32_t turn_order_rank, stack_speed, stack_id;
    uint8_t player_id;
} aow_simturn_claim_t;

typedef struct {
    aow_simturn_claim_t claim;
    bool granted;
    uint8_t winning_player;
    uint32_t winning_stack;
} aow_simturn_outcome_t;

typedef struct {
    aow_simturn_outcome_t *outcomes;
    size_t count, capacity;
    uint32_t turn_number;
    bool resolved;
    aow_sha256_digest_t schedule_hash;
} aow_simturn_resolver_t;

void aow_simturn_resolver_init(aow_simturn_resolver_t *resolver, uint32_t turn_number);
void aow_simturn_resolver_reset(aow_simturn_resolver_t *resolver, uint32_t turn_number);
void aow_simturn_resolver_destroy(aow_simturn_resolver_t *resolver);
bool aow_simturn_resolver_add(aow_simturn_resolver_t *resolver, const aow_simturn_claim_t *claim);
/* A stack may claim one destination per resolver round. Duplicate claims
 * cause resolve to fail. Results are ordered by hex, then claim priority. */
bool aow_simturn_resolver_resolve(aow_simturn_resolver_t *resolver);
const aow_simturn_outcome_t *aow_simturn_resolver_outcomes(
    const aow_simturn_resolver_t *resolver, size_t *count);
bool aow_simturn_resolver_hash(const aow_simturn_resolver_t *resolver, aow_sha256_digest_t *hash);

#endif
