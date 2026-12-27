/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui/aow_ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static volatile unsigned sink;

static double seconds(uint64_t start)
{
    uint64_t end = aow_time_ns();
    return end > start ? (double)(end - start) / 1e9 : 1e-9;
}

int main(int argc, char **argv)
{
    const char *data_dir = getenv("AOW_DATA_DIR");
    const char *user_root = "/srv/storage/tmp/aow-bench-user";
    char user_dir[128];
    aow_surface_t dst = {0}, sprite = {0};
    aow_ui_session_t session;
    aow_ui_config_t config;
    uint64_t start, now;
    double elapsed;
    int result = 1;
    bool initialized = false, scenario;
    bool root_existed = aow_path_exists(user_root);
    const aow_color_t white = {255, 255, 255, 255};
    const aow_rect_t src = {0, 0, 64, 64}, one = {0, 0, 64, 64};
    const aow_rect_t scaled = {0, 0, 84, 64}, full = {0, 0, 1280, 720};

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--data-dir") == 0 && i + 1 < argc)
            data_dir = argv[++i];
        else {
            fprintf(stderr, "usage: %s [--data-dir path]\n", argv[0]);
            return 1;
        }
    }
    if (data_dir && !*data_dir) data_dir = NULL;
    snprintf(user_dir, sizeof user_dir, "%s/%llu", user_root,
             (unsigned long long)aow_time_ns());
    if (aow_path_exists(user_dir)) {
        fprintf(stderr, "benchmark user directory already exists\n");
        return 1;
    }
    if (!aow_soft_create(&dst, 1280, 720) || !aow_soft_create(&sprite, 64, 64)) {
        fprintf(stderr, "cannot allocate benchmark surfaces\n");
        goto done;
    }
    aow_soft_clear(&dst, (aow_color_t){20, 40, 60, 255});
    for (unsigned y = 0; y < 64; ++y) for (unsigned x = 0; x < 64; ++x) {
        uint8_t *p = sprite.rgba + y * sprite.stride + x * 4;
        p[0] = (uint8_t)(x * 4); p[1] = (uint8_t)(y * 4); p[2] = 180;
        p[3] = (uint8_t)((x + y) % 3 == 0 ? 0 : (x + y) % 3 == 1 ? 128 : 255);
    }
    start = aow_time_ns();
    for (int i = 0; i < 20000; ++i) aow_soft_blit(&dst, &sprite, src, one, white, AOW_FILTER_NEAREST);
    elapsed = seconds(start); sink ^= dst.rgba[32 * dst.stride + 32 * 4];
    printf("soft_blit_1to1_mpix_s=%.3f\n", 20000.0 * 64 * 64 / 1e6 / elapsed);
    start = aow_time_ns();
    for (int i = 0; i < 20000; ++i) aow_soft_blit(&dst, &sprite, src, scaled, (aow_color_t){220, 220, 220, 255}, AOW_FILTER_NEAREST);
    elapsed = seconds(start); sink ^= dst.rgba[32 * dst.stride + 42 * 4];
    printf("soft_blit_scaled_mpix_s=%.3f\n", 20000.0 * 84 * 64 / 1e6 / elapsed);
    start = aow_time_ns();
    for (int i = 0; i < 5000; ++i) aow_soft_blit(&dst, &sprite, src, scaled, white, AOW_FILTER_BILINEAR);
    elapsed = seconds(start); sink ^= dst.rgba[32 * dst.stride + 42 * 4];
    printf("soft_blit_bilinear_mpix_s=%.3f\n", 5000.0 * 84 * 64 / 1e6 / elapsed);
    start = aow_time_ns();
    for (int i = 0; i < 500; ++i) aow_soft_fill_rect(&dst, full, (aow_color_t){80, 120, 160, 255});
    elapsed = seconds(start); sink ^= dst.rgba[360 * dst.stride + 640 * 4];
    printf("soft_fill_opaque_mpix_s=%.3f\n", 500.0 * 1280 * 720 / 1e6 / elapsed);
    start = aow_time_ns();
    for (int i = 0; i < 200; ++i) aow_soft_fill_rect(&dst, full, (aow_color_t){160, 100, 40, 128});
    elapsed = seconds(start); sink ^= dst.rgba[360 * dst.stride + 640 * 4];
    printf("soft_fill_alpha_mpix_s=%.3f\n", 200.0 * 1280 * 720 / 1e6 / elapsed);

    aow_ui_config_defaults(&config);
    config.data_dir = data_dir; config.user_dir = user_dir;
    config.width = 1280; config.height = 720; config.headless = true;
    if (!aow_ui_session_init(&session, &config)) {
        fprintf(stderr, "cannot initialize headless session\n");
        goto done;
    }
    initialized = true;
    scenario = data_dir && aow_ui_session_start_scenario_vfs(&session, "Scenario/Custom/Reign of Chaos.hsm");
    if (!scenario && !aow_ui_session_start_rmg(&session)) {
        fprintf(stderr, "cannot start benchmark map\n");
        goto done;
    }
    printf("workload=%s\n", scenario ? "scenario" : "synthetic");
    start = aow_time_ns();
    for (int i = 0; i < 1000; ++i) {
        if (session.assets[AOW_UI_ASSET_FONT_BOLD].loaded)
            aow_soft_draw_text_ilb(&dst, &session.assets[AOW_UI_ASSET_FONT_BOLD].library,
                                   "Age of Wonders benchmark", 10, 10, 100, white);
        else
            aow_soft_draw_text_builtin(&dst, "Age of Wonders benchmark", 10, 10, 100, white);
    }
    printf("soft_text_%s_us=%.3f\n", session.assets[AOW_UI_ASSET_FONT_BOLD].loaded ? "ilb" : "builtin",
           seconds(start) * 1e6 / 1000);
    start = aow_time_ns();
    for (int i = 0; i < 60; ++i) (void)aow_ui_strategic_sync_map(&session);
    printf("strategic_sync_us=%.3f\n", seconds(start) * 1e6 / 60);
    now = session.clock.last_time_ns;
    start = aow_time_ns();
    for (int i = 0; i < 60; ++i) {
        now += 16666667;
        if (!aow_ui_session_step_frame(&session, now) || !aow_ui_session_render(&session)) {
            fprintf(stderr, "benchmark frame failed\n");
            goto done;
        }
    }
    printf("strategic_frame_us=%.3f\n", seconds(start) * 1e6 / 60);
    const aow_sim_stack_t *stack = NULL;
    for (size_t i = 0; i < session.sim.stack_count; ++i) {
        const aow_sim_stack_t *candidate = &session.sim.stacks[i];
        if (candidate->owner >= 0 && candidate->unit_count && candidate->level >= 0 &&
            candidate->level < session.sim.map.level_count) { stack = candidate; break; }
    }
    if (!stack || !session.sim.map.levels[stack->level].width || !session.sim.map.levels[stack->level].height) {
        fprintf(stderr, "benchmark map has no usable owned stack\n");
        goto done;
    }
    start = aow_time_ns();
    for (int i = 0; i < 200; ++i) {
        aow_sim_path_t path = {0};
        aow_sim_pos_t goal = {i * 17 % session.sim.map.levels[stack->level].width,
                              i * 31 % session.sim.map.levels[stack->level].height, stack->level};
        (void)aow_sim_find_path(&session.sim, stack, goal, &path);
        sink ^= (unsigned)path.count;
        aow_free(path.steps);
    }
    printf("pathfind_us=%.3f\n", seconds(start) * 1e6 / 200);
    start = aow_time_ns();
    for (int i = 0; i < 100; ++i) aow_sim_update_vision(&session.sim);
    printf("vision_us=%.3f\n", seconds(start) * 1e6 / 100);
    printf("rss_mb=%.3f\n", aow_render_current_rss_bytes() / (1024.0 * 1024.0));
    result = 0;
done:
    if (initialized) aow_ui_session_destroy(&session);
    aow_soft_destroy(&sprite);
    aow_soft_destroy(&dst);
    (void)remove(user_dir);
    if (!root_existed) (void)remove(user_root);
    if (fflush(stdout) != 0) result = 1;
    return result;
}
