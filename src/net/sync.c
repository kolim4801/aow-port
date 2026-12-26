/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aow_net.h"
#include <stdlib.h>
#include <string.h>

static uint16_t player_bit(uint8_t player)
{
    return player < AOW_MP_MAX_PLAYERS ? (uint16_t)(1u << player) : 0;
}

bool aow_sync_tracker_init(aow_sync_tracker_t *tracker, uint16_t active_mask, uint8_t host_peer)
{
    if (!tracker || (active_mask & ~AOW_MP_PLAYER_MASK) ||
        !(active_mask & player_bit(host_peer)))
        return false;
    *tracker = (aow_sync_tracker_t){ .active_mask = active_mask, .host_peer = host_peer };
    return true;
}

bool aow_sync_tracker_begin(aow_sync_tracker_t *tracker, uint32_t turn, uint32_t frame)
{
    if (!tracker || !(tracker->active_mask & player_bit(tracker->host_peer)) ||
        (tracker->started && (turn < tracker->turn ||
         (turn == tracker->turn && frame <= tracker->frame))))
        return false;
    tracker->turn = turn;
    tracker->frame = frame;
    tracker->started = true;
    tracker->reported_mask = 0;
    tracker->diverging_mask = 0;
    tracker->recovery_mask = 0;
    return true;
}

static bool host_reported(const aow_sync_tracker_t *tracker)
{
    return (tracker->reported_mask & player_bit(tracker->host_peer)) != 0;
}

bool aow_sync_tracker_submit(aow_sync_tracker_t *tracker, uint8_t peer, uint32_t turn,
                             uint32_t frame, const aow_sha256_digest_t *hash)
{
    uint16_t bit = player_bit(peer);
    if (!tracker || !tracker->started || !hash || !(tracker->active_mask & bit) ||
        tracker->turn != turn || tracker->frame != frame)
        return false;
    tracker->hashes[peer] = *hash;
    tracker->reported_mask |= bit;
    tracker->diverging_mask = 0;
    if (host_reported(tracker)) {
        const aow_sha256_digest_t *host = &tracker->hashes[tracker->host_peer];
        for (uint8_t i = 0; i < AOW_MP_MAX_PLAYERS; ++i) {
            if ((tracker->reported_mask & player_bit(i)) &&
                !aow_sha256_equal(host, &tracker->hashes[i]))
                tracker->diverging_mask |= player_bit(i);
        }
    }
    return true;
}

uint16_t aow_sync_tracker_diverging_mask(const aow_sync_tracker_t *tracker)
{
    return tracker ? tracker->diverging_mask : 0;
}

unsigned aow_sync_tracker_diverging_count(const aow_sync_tracker_t *tracker)
{
    unsigned count = 0;
    for (unsigned mask = aow_sync_tracker_diverging_mask(tracker); mask; mask &= mask - 1u)
        ++count;
    return count;
}

bool aow_sync_tracker_agreed(const aow_sync_tracker_t *tracker)
{
    return tracker && tracker->started && tracker->reported_mask == tracker->active_mask &&
           !tracker->diverging_mask && !tracker->recovery_mask;
}

bool aow_sync_tracker_request(aow_sync_tracker_t *tracker, uint8_t peer,
                              aow_sync_recovery_request_t *request)
{
    uint16_t bit = player_bit(peer);
    if (!tracker || !tracker->started || !request || !host_reported(tracker) ||
        !(tracker->diverging_mask & bit))
        return false;
    *request = (aow_sync_recovery_request_t){
        tracker->turn, tracker->frame, peer, tracker->hashes[tracker->host_peer]
    };
    tracker->recovery_mask |= bit;
    return true;
}

static bool recovery_matches(const aow_sync_tracker_t *tracker,
                             const aow_sync_recovery_request_t *request)
{
    return tracker && tracker->started && request && host_reported(tracker) &&
           tracker->turn == request->turn && tracker->frame == request->frame &&
           (tracker->recovery_mask & player_bit(request->peer)) &&
           aow_sha256_equal(&request->expected_hash, &tracker->hashes[tracker->host_peer]);
}

bool aow_sync_snapshot_build(const aow_sync_tracker_t *tracker,
                              const aow_sync_recovery_request_t *request,
                              const void *data, size_t size, aow_sync_snapshot_t *snapshot)
{
    aow_sha256_digest_t hash;
    uint8_t *copy = NULL;
    if (!snapshot || size > AOW_SYNC_MAX_SNAPSHOT || (!data && size) ||
        !recovery_matches(tracker, request))
        return false;
    aow_sha256_bytes(data, size, &hash);
    if (!aow_sha256_equal(&hash, &request->expected_hash))
        return false;
    if (size) {
        copy = aow_malloc(size);
        if (!copy)
            return false;
        memcpy(copy, data, size);
    }
    *snapshot = (aow_sync_snapshot_t){
        request->turn, request->frame, request->peer, hash, copy, size
    };
    return true;
}

void aow_sync_snapshot_free(aow_sync_snapshot_t *snapshot)
{
    if (snapshot) {
        aow_free(snapshot->data);
        *snapshot = (aow_sync_snapshot_t){0};
    }
}

static bool record_recovery(aow_sync_tracker_t *tracker, uint8_t peer,
                            const aow_sha256_digest_t *hash)
{
    if (!aow_sync_tracker_submit(tracker, peer, tracker->turn, tracker->frame, hash))
        return false;
    tracker->recovery_mask &= (uint16_t)~player_bit(peer);
    return true;
}

bool aow_sync_snapshot_apply(aow_sync_tracker_t *tracker, uint8_t local_peer,
                              const aow_sync_snapshot_t *snapshot,
                              aow_sync_restore_fn restore, void *userdata)
{
    aow_sha256_digest_t hash;
    if (!tracker || !tracker->started || !snapshot || !restore ||
        !(tracker->active_mask & player_bit(local_peer)) || snapshot->target_peer != local_peer ||
        snapshot->turn != tracker->turn || snapshot->frame != tracker->frame ||
        snapshot->size > AOW_SYNC_MAX_SNAPSHOT || (!snapshot->data && snapshot->size))
        return false;
    aow_sha256_bytes(snapshot->data, snapshot->size, &hash);
    if (!aow_sha256_equal(&hash, &snapshot->hash) ||
        (host_reported(tracker) && !aow_sha256_equal(&hash, &tracker->hashes[tracker->host_peer])))
        return false;
    return restore(snapshot->data, snapshot->size, userdata) &&
           record_recovery(tracker, local_peer, &hash);
}

bool aow_sync_tracker_confirm_recovery(aow_sync_tracker_t *tracker,
                                       const aow_sync_recovery_request_t *confirmation)
{
    return recovery_matches(tracker, confirmation) &&
           record_recovery(tracker, confirmation->peer, &confirmation->expected_hash);
}

static uint8_t next_active(uint16_t mask, unsigned start)
{
    for (unsigned i = start; i < AOW_MP_MAX_PLAYERS; ++i)
        if (mask & (1u << i))
            return (uint8_t)i;
    return AOW_MP_NO_PLAYER;
}

bool aow_turn_coordinator_init(aow_turn_coordinator_t *coordinator,
                                const aow_mp_session_config_t *config,
                                uint16_t active_mask, uint32_t turn_number)
{
    if (!coordinator || !aow_mp_session_config_validate(config) || !active_mask ||
        (active_mask & ~((1u << config->player_count) - 1u)))
        return false;
    *coordinator = (aow_turn_coordinator_t){
        .config = *config, .turn_number = turn_number, .active_mask = active_mask,
        .active_player = next_active(active_mask, 0)
    };
    return true;
}

bool aow_turn_coordinator_can_act(const aow_turn_coordinator_t *coordinator, uint8_t player)
{
    uint16_t bit = player_bit(player);
    if (!coordinator || !(coordinator->active_mask & bit))
        return false;
    return coordinator->config.turn_mode == AOW_TURN_CLASSIC ?
           player == coordinator->active_player : !(coordinator->ready_mask & bit);
}

bool aow_turn_coordinator_mark_ready(aow_turn_coordinator_t *coordinator, uint8_t player)
{
    uint16_t bit = player_bit(player);
    if (!coordinator || !(coordinator->active_mask & bit) ||
        (coordinator->config.turn_mode == AOW_TURN_CLASSIC && player != coordinator->active_player))
        return false;
    coordinator->ready_mask |= bit;
    return true;
}

bool aow_turn_coordinator_mark_allied_ready(aow_turn_coordinator_t *coordinator,
                                            uint8_t controller_player, uint8_t player)
{
    return coordinator && (coordinator->active_mask & player_bit(controller_player)) &&
           (coordinator->active_mask & player_bit(player)) &&
           coordinator->config.players[controller_player].kind == AOW_MP_HUMAN &&
           coordinator->config.players[player].kind == AOW_MP_HUMAN &&
           aow_mp_players_allied(&coordinator->config, controller_player, player) &&
           aow_turn_coordinator_mark_ready(coordinator, player);
}

bool aow_turn_coordinator_barrier_met(const aow_turn_coordinator_t *coordinator)
{
    if (!coordinator || !coordinator->active_mask)
        return false;
    if (coordinator->config.turn_mode == AOW_TURN_CLASSIC)
        return (coordinator->ready_mask & player_bit(coordinator->active_player)) != 0;
    return coordinator->ready_mask == coordinator->active_mask;
}

bool aow_turn_coordinator_advance(aow_turn_coordinator_t *coordinator)
{
    if (!aow_turn_coordinator_barrier_met(coordinator))
        return false;
    coordinator->ready_mask = 0;
    if (coordinator->config.turn_mode == AOW_TURN_CLASSIC) {
        uint8_t next = next_active(coordinator->active_mask, coordinator->active_player + 1u);
        if (next != AOW_MP_NO_PLAYER) {
            coordinator->active_player = next;
            return true;
        }
        coordinator->active_player = next_active(coordinator->active_mask, 0);
    }
    ++coordinator->turn_number;
    return true;
}

void aow_simturn_resolver_init(aow_simturn_resolver_t *resolver, uint32_t turn_number)
{
    if (resolver)
        *resolver = (aow_simturn_resolver_t){ .turn_number = turn_number };
}

void aow_simturn_resolver_reset(aow_simturn_resolver_t *resolver, uint32_t turn_number)
{
    if (resolver) {
        resolver->turn_number = turn_number;
        resolver->count = 0;
        resolver->resolved = false;
        resolver->schedule_hash = (aow_sha256_digest_t){0};
    }
}

void aow_simturn_resolver_destroy(aow_simturn_resolver_t *resolver)
{
    if (resolver) {
        aow_free(resolver->outcomes);
        aow_simturn_resolver_init(resolver, 0);
    }
}

bool aow_simturn_resolver_add(aow_simturn_resolver_t *resolver, const aow_simturn_claim_t *claim)
{
    if (!resolver || resolver->resolved || !claim || claim->player_id >= AOW_MP_MAX_PLAYERS)
        return false;
    if (resolver->count == resolver->capacity) {
        if (resolver->capacity > SIZE_MAX / sizeof(*resolver->outcomes) / 2)
            return false;
        size_t capacity = resolver->capacity ? resolver->capacity * 2 : 16;
        aow_simturn_outcome_t *items = aow_realloc(resolver->outcomes, capacity * sizeof(*items));
        if (!items)
            return false;
        resolver->outcomes = items;
        resolver->capacity = capacity;
    }
    aow_simturn_outcome_t *slot = &resolver->outcomes[resolver->count++];
    memset(slot, 0, sizeof(*slot));
    slot->claim.q = claim->q;
    slot->claim.r = claim->r;
    slot->claim.layer = claim->layer;
    slot->claim.turn_order_rank = claim->turn_order_rank;
    slot->claim.stack_speed = claim->stack_speed;
    slot->claim.stack_id = claim->stack_id;
    slot->claim.player_id = claim->player_id;
    return true;
}

static int compare_stack(const void *left, const void *right)
{
    const aow_simturn_outcome_t *a = left, *b = right;
    if (a->claim.player_id != b->claim.player_id)
        return a->claim.player_id < b->claim.player_id ? -1 : 1;
    return (a->claim.stack_id > b->claim.stack_id) - (a->claim.stack_id < b->claim.stack_id);
}

static int compare_hex(const aow_simturn_claim_t *a, const aow_simturn_claim_t *b)
{
    if (a->layer != b->layer)
        return a->layer < b->layer ? -1 : 1;
    if (a->q != b->q)
        return a->q < b->q ? -1 : 1;
    return (a->r > b->r) - (a->r < b->r);
}

static int compare_priority(const void *left, const void *right)
{
    const aow_simturn_outcome_t *a = left, *b = right;
    int hex = compare_hex(&a->claim, &b->claim);
    if (hex)
        return hex;
    if (a->claim.turn_order_rank != b->claim.turn_order_rank)
        return a->claim.turn_order_rank < b->claim.turn_order_rank ? -1 : 1;
    if (a->claim.stack_speed != b->claim.stack_speed)
        return a->claim.stack_speed > b->claim.stack_speed ? -1 : 1;
    return compare_stack(left, right);
}

static void hash_u32(aow_sha256_ctx_t *ctx, uint32_t value)
{
    uint8_t bytes[4] = {
        (uint8_t)value, (uint8_t)(value >> 8), (uint8_t)(value >> 16), (uint8_t)(value >> 24)
    };
    aow_sha256_update(ctx, bytes, sizeof(bytes));
}

static void hash_schedule(aow_simturn_resolver_t *resolver)
{
    aow_sha256_ctx_t ctx;
    aow_sha256_init(&ctx);
    hash_u32(&ctx, resolver->turn_number);
    /* Encode count as LE64 on both 32-bit and 64-bit hosts. */
    hash_u32(&ctx, (uint32_t)resolver->count);
    hash_u32(&ctx, (uint32_t)((uint64_t)resolver->count >> 32));
    for (size_t i = 0; i < resolver->count; ++i) {
        const aow_simturn_outcome_t *item = &resolver->outcomes[i];
        const aow_simturn_claim_t *claim = &item->claim;
        uint8_t fields[] = { claim->player_id, item->granted ? 1 : 0, item->winning_player };
        hash_u32(&ctx, (uint32_t)claim->q);
        hash_u32(&ctx, (uint32_t)claim->r);
        hash_u32(&ctx, (uint32_t)claim->layer);
        hash_u32(&ctx, claim->turn_order_rank);
        hash_u32(&ctx, claim->stack_speed);
        hash_u32(&ctx, claim->stack_id);
        aow_sha256_update(&ctx, fields, sizeof(fields));
        hash_u32(&ctx, item->winning_stack);
    }
    aow_sha256_final(&ctx, &resolver->schedule_hash);
}

bool aow_simturn_resolver_resolve(aow_simturn_resolver_t *resolver)
{
    if (!resolver || resolver->resolved)
        return false;
    aow_simturn_outcome_t *items = resolver->outcomes;
    if (resolver->count > 1) {
        /* Claims by the same stack may target different hexes. */
        qsort(items, resolver->count, sizeof(*items), compare_stack);
        for (size_t i = 1; i < resolver->count; ++i)
            if (compare_stack(&items[i - 1], &items[i]) == 0)
                return false;
        qsort(items, resolver->count, sizeof(*items), compare_priority);
    }
    size_t winner = 0;
    for (size_t i = 0; i < resolver->count; ++i) {
        if (compare_hex(&items[winner].claim, &items[i].claim) != 0)
            winner = i;
        items[i].granted = i == winner;
        items[i].winning_player = items[winner].claim.player_id;
        items[i].winning_stack = items[winner].claim.stack_id;
    }
    hash_schedule(resolver);
    resolver->resolved = true;
    return true;
}

const aow_simturn_outcome_t *aow_simturn_resolver_outcomes(
    const aow_simturn_resolver_t *resolver, size_t *count)
{
    if (!resolver || !resolver->resolved)
        return NULL;
    if (count)
        *count = resolver->count;
    return resolver->outcomes;
}

bool aow_simturn_resolver_hash(const aow_simturn_resolver_t *resolver, aow_sha256_digest_t *hash)
{
    if (!resolver || !resolver->resolved || !hash)
        return false;
    *hash = resolver->schedule_hash;
    return true;
}
