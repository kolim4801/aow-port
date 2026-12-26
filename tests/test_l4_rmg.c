/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "rmg/aow_rmg.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s:%d: %s failed\n", __func__, __LINE__, #expr); \
    return false; \
} } while (0)

static bool test_noise_determinism(void)
{
    aow_rmg_noise_t a, b;
    const uint64_t seed = UINT64_C(0x123456789abcdef0);
    aow_rmg_noise_init(&a, seed);
    aow_rmg_noise_init(&b, seed);
    CHECK(a.seed == seed && b.seed == seed && !memcmp(a.perm, b.perm, sizeof(a.perm)));
    for (int y = 0; y < 41; ++y) {
        for (int x = 0; x < 41; ++x) {
            int u = (x - 20) * 17389, v = (y - 20) * 31991;
            int value = aow_rmg_noise_value2d(&a, u, v);
            int fbm = aow_rmg_noise_fbm2d(&a, u, v, 5);
            int mask = aow_rmg_radial_continent_mask(x, y, 41, 41);
            CHECK(value >= 0 && value <= 65535 && value == aow_rmg_noise_value2d(&b, u, v));
            CHECK(fbm >= 0 && fbm <= 65535 && fbm == aow_rmg_noise_fbm2d(&b, u, v, 5));
            CHECK(mask >= 0 && mask <= 65535 && mask == aow_rmg_radial_continent_mask(x, y, 41, 41));
        }
    }
    CHECK(aow_rmg_radial_continent_mask(20, 20, 41, 41) >
          aow_rmg_radial_continent_mask(0, 0, 41, 41));
    return true;
}

typedef struct {
    uint64_t hash;
    bool dark;
    int node_mana, guard_attack, guard_defense;
    aow_rmg_stats_t stats;
} sample_t;

/* Keep only comparison data so every case releases its map before returning. */
static bool run_map(const aow_rmg_config_t *cfg, const aow_ruleset_t *rules,
                    bool roundtrip, sample_t *sample)
{
    aow_map_t map = {0};
    aow_rmg_validate_result_t vr = {0};
    bool generated = aow_rmg_generate(cfg, rules, &map, sample ? &sample->stats : NULL);
    bool ok = generated && aow_rmg_validate(&map, cfg, roundtrip, &vr) && vr.ok &&
        vr.symmetric_fairness_valid && vr.connectivity_valid && vr.gateways_valid &&
        vr.hsm_roundtrip_valid && map.level_count == cfg->num_layers &&
        map.map_width == cfg->width && map.map_height == cfg->height &&
        vr.reachable_players == cfg->num_players && vr.reachable_layers == cfg->num_layers &&
        !vr.trapped_players && !vr.unpaired_gateways;
    if (!ok) {
        fprintf(stderr, "seed=%" PRIu64 " %dx%d layers=%d players=%d symmetric=%d "
                "water=%d densities=%d/%d/%d mods=%x tier=%d hsm=%d "
                "reached=%d players/%d layers unpaired=%d: %s\n",
                cfg->seed, cfg->width, cfg->height, cfg->num_layers, cfg->num_players,
                cfg->symmetric_mp, cfg->allow_water_maps, cfg->magic_node_density,
                cfg->neutral_site_density, cfg->hero_item_density, cfg->realm_modifiers,
                cfg->realm_tier, roundtrip, vr.reachable_players, vr.reachable_layers,
                vr.unpaired_gateways, !generated ? "generation failed" :
                vr.error_msg[0] ? vr.error_msg : "unexpected map or validation result");
        if (generated && !vr.symmetric_fairness_valid) {
            aow_rmg_stats_t st;
            aow_rmg_compute_stats(&map, &st);
            fprintf(stderr, "resource delta=%d, nearest enemy distances", st.max_resource_delta);
            for (int p = 0; p < cfg->num_players; ++p)
                fprintf(stderr, " %d", st.player_nearest_enemy_dist[p]);
            fputc('\n', stderr);
        }
    } else if (sample) {
        sample->hash = map.canonical_hash;
        sample->dark = map.levels[0].is_dark;
        sample->node_mana = sample->guard_attack = sample->guard_defense = 0;
        for (size_t i = 0; i < map.structure_count; ++i) {
            const aow_map_structure_t *s = &map.structures[i];
            if (s->kind == AOW_STRUCTURE_PRODUCTION && s->name && !strcmp(s->name, "Magic Node"))
                sample->node_mana += s->mana_bonus;
        }
        for (size_t i = 0; i < map.unit_count; ++i) {
            const aow_map_unit_t *u = &map.units[i];
            if (u->owner_player) continue;
            if (u->attack_bonus > sample->guard_attack) sample->guard_attack = u->attack_bonus;
            if (u->defense_bonus > sample->guard_defense) sample->guard_defense = u->defense_bonus;
        }
    }
    aow_map_free(&map);
    return ok;
}

static bool test_determinism_and_hsm_roundtrip(void)
{
    aow_rmg_config_t cfg;
    aow_rmg_config_defaults(&cfg);
    cfg.num_layers = 3;
    sample_t a, b;
    CHECK(run_map(&cfg, NULL, true, &a));
    CHECK(run_map(&cfg, NULL, false, &b));
    CHECK(a.hash && a.hash == b.hash);
    ++cfg.seed;
    CHECK(run_map(&cfg, NULL, false, &b));
    CHECK(b.hash && a.hash != b.hash);
    for (int z = 1; z <= 2; ++z) {
        cfg.num_layers = z;
        CHECK(run_map(&cfg, NULL, true, NULL));
    }
    return true;
}

static bool test_symmetric_mp_fairness(void)
{
    const int counts[] = {2, 4, 6, 8, 12};
    aow_rmg_config_t cfg;
    aow_rmg_config_defaults(&cfg);
    cfg.num_layers = 3;
    cfg.symmetric_mp = true;
    bool ok = true;
    for (size_t i = 0; i < COUNT(counts); ++i) {
        cfg.num_players = counts[i];
        cfg.width = cfg.height = counts[i] == 12 ? 96 : 64;
        sample_t s;
        if (!run_map(&cfg, NULL, true, &s)) { ok = false; continue; }
        CHECK(s.stats.max_resource_delta <= 1);
        CHECK(s.stats.surface_underground_gateways >= 1 && s.stats.underground_deep_gateways >= 1);
    }
    return ok;
}

static bool test_endless_realm_ngplus_modifiers(void)
{
    aow_rmg_config_t cfg;
    aow_rmg_config_defaults(&cfg);
    cfg.realm_modifiers = 0;
    cfg.realm_tier = 0;
    sample_t base, variant;
    CHECK(run_map(&cfg, NULL, false, &base));
    CHECK(!base.dark && base.stats.magic_nodes > 0 && base.stats.neutral_guard_units > 0);
    cfg.realm_modifiers = AOW_REALM_MOD_ETERNAL_NIGHT;
    CHECK(run_map(&cfg, NULL, false, &variant) && variant.dark);
    cfg.realm_modifiers = AOW_REALM_MOD_ELEMENTAL_SURGE;
    CHECK(run_map(&cfg, NULL, false, &variant));
    CHECK(variant.stats.magic_nodes > base.stats.magic_nodes);
    CHECK(variant.node_mana * base.stats.magic_nodes > base.node_mana * variant.stats.magic_nodes);
    cfg.realm_modifiers = AOW_REALM_MOD_CORRUPTED_DOMAINS | AOW_REALM_MOD_HOSTILE_NODES;
    cfg.realm_tier = 3;
    CHECK(run_map(&cfg, NULL, false, &variant));
    CHECK(variant.guard_attack > base.guard_attack && variant.guard_defense > base.guard_defense);
    return true;
}

static bool test_100_seeded_3layer_stress(void)
{
    const aow_rmg_climate_weights_t climates[] = {
        {.temperate=1}, {.frozen=1}, {.desert=1}, {.tropical=1}, {.wasteland=1},
        {.underground=1}, {40, 15, 15, 10, 10, 10}
    };
    const int sizes[] = {40, 64, 40, 96, 64, 40, 64};
    int failures = 0;
    for (int i = 0; i < 100; ++i) {
        aow_rmg_config_t cfg;
        aow_rmg_config_defaults(&cfg);
        cfg.seed = UINT64_C(0x4c400000) + i;
        cfg.num_layers = 3;
        cfg.width = cfg.height = i % 25 == 24 ? 128 : sizes[i % COUNT(sizes)];
        cfg.num_players = 2 + i % 11;
        cfg.climate = climates[(i / 3) % COUNT(climates)];
        cfg.symmetric_mp = i % 2 != 0;
        cfg.magic_node_density = 25 * (i % 5);
        cfg.neutral_site_density = 25 * ((i / 5) % 5);
        cfg.hero_item_density = 25 * ((i / 7) % 5);
        cfg.allow_water_maps = (i / 2) % 2 != 0;
        cfg.realm_modifiers = (uint32_t)((i * 7) % 16);
        cfg.realm_tier = (i / 4) % 5;
        for (int p = 0; p < cfg.num_players; ++p)
            cfg.player_races[p] = (i + p) % (AOW_RMG_RACE_COUNT + 1) - 1;
        if (!run_map(&cfg, NULL, i % 10 == 0, NULL)) {
            fprintf(stderr, "stress case %d, climate %zu\n", i, (i / 3) % COUNT(climates));
            ++failures;
        }
    }
    printf("L4 RMG stress: %d/100 passed, 10 HSM checks requested\n", 100 - failures);
    return failures == 0;
}

static bool test_ruleset_integration(void)
{
    aow_ruleset_t rules = {0};
    aow_rmg_config_t cfg;
    aow_rmg_config_defaults(&cfg);
    cfg.num_layers = 3;
    bool ok = aow_ruleset_init_synthetic(&rules, false);
    for (int first = 0; ok && first < AOW_RMG_RACE_COUNT; first += 7) {
        cfg.num_players = AOW_RMG_RACE_COUNT - first;
        if (cfg.num_players > 7) cfg.num_players = 7;
        for (int p = 0; p < cfg.num_players; ++p) cfg.player_races[p] = first + p;
        ok = run_map(&cfg, &rules, true, NULL);
    }
    aow_ruleset_free(&rules);
    CHECK(ok);
    const char *dir = getenv("AOW_DATA_DIR");
    if (!dir || !*dir) {
        puts("L4 RMG owner corpus skipped (AOW_DATA_DIR unset or empty)");
        return true;
    }
    aow_vfs_t *vfs = aow_vfs_create();
    ok = vfs && aow_vfs_mount_dir(vfs, 0, "base", dir) && aow_ruleset_load(&rules, vfs, false);
    aow_rmg_config_defaults(&cfg);
    cfg.num_layers = 3;
    bool loaded = ok;
    if (loaded) ok &= run_map(&cfg, &rules, true, NULL);
    cfg.num_players = 6;
    cfg.symmetric_mp = true;
    if (loaded) ok &= run_map(&cfg, &rules, true, NULL);
    cfg.symmetric_mp = false;
    cfg.realm_tier = 2;
    cfg.realm_modifiers = AOW_REALM_MOD_CORRUPTED_DOMAINS | AOW_REALM_MOD_HOSTILE_NODES;
    if (loaded) ok &= run_map(&cfg, &rules, true, NULL);
    aow_ruleset_free(&rules);
    if (vfs) aow_vfs_destroy(vfs);
    CHECK(ok);
    puts("L4 RMG owner corpus passed (standard, symmetric 6p, NG+ tier 2, all HSM round-trips)");
    return true;
}

int main(void)
{
    bool ok = test_noise_determinism();
    ok &= test_determinism_and_hsm_roundtrip();
    ok &= test_symmetric_mp_fairness();
    ok &= test_endless_realm_ngplus_modifiers();
    ok &= test_100_seeded_3layer_stress();
    ok &= test_ruleset_integration();
    if (ok) puts("L4 RMG passed, including 100 three-layer maps and 10 stress HSM round-trips");
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
