/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ai/aow_ai.h"
#include "platform/aow_platform.h"
#include "ui/aow_ui.h"

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

typedef struct {
    const char *data_dir, *user_dir, *manifest, *replay, *script, *join, *pass_file;
    const char *scenario, *campaign, *screenshot_out;
    uint64_t frame, seed;
    uint16_t port;
    bool verify, headless, vanilla, smart, editor, screenshot, rmg;
} cli_t;

static void usage(void)
{
    puts("Usage: aow-port [options]\n"
         "  --data-dir PATH              Game data directory\n"
         "  --user-dir PATH              User data directory\n"
         "  --verify-manifest [PATH]     Verify game data (default: manifests/aow_v1.36.sha256.txt)\n"
         "  --headless                   Run without a window\n"
         "  --vanilla-rules              Use vanilla rules\n"
         "  --smart-ai                   Enable smart AI\n"
         "  --editor                     Enable editor mode\n"
         "  --scenario PATH              Start a local or mounted scenario\n"
         "  --campaign keepers|storm     Start a campaign\n"
         "  --rmg SEED                   Start a seeded random map\n"
         "  --replay FILE                Replay inputs\n"
         "  --input-script FILE          Load scripted inputs\n"
         "  --screenshot-internal FRAME  Capture an internal frame\n"
         "  --screenshot-out PATH        Write the PNG here (frame 1 by default)\n"
         "  --host PORT                  Host on port 1..65535\n"
         "  --join IP:PORT               Join a host\n"
         "  --pbem-pass-file FILE        Read PBEM passphrase from file\n"
         "  --log-level LEVEL            trace, debug, info, warn, error, or fatal\n"
         "  --version                    Print version and build info\n"
         "  --help, -h                   Show this help");
}

static bool number(const char *s, uint64_t max, uint64_t *out)
{
    uintmax_t n;
    char *end;
    if (!s || !*s) return false;
    for (const char *p = s; *p; ++p) if (*p < '0' || *p > '9') return false;
    errno = 0;
    n = strtoumax(s, &end, 10);
    if (errno == ERANGE || *end || n > max) return false;
    *out = (uint64_t)n;
    return true;
}

static bool join_valid(const char *s)
{
    const char *colon = strrchr(s, ':');
    uint64_t port;
    if (!colon || colon == s || strcspn(s, " /\t\r\n\v\f") < (size_t)(colon - s)) return false;
    return number(colon + 1, 65535, &port) && port != 0;
}

static char *read_passphrase_file(const char *path)
{
    uint8_t *bytes = NULL;
    size_t len = 0;
    if (!aow_file_read_all(path, 4096, &bytes, &len)) {
        fprintf(stderr, "Unable to read PBEM passphrase file: %s\n", path ? path : "(null)");
        return NULL;
    }
    if (memchr(bytes, 0, len)) {
        fprintf(stderr, "PBEM passphrase file contains a NUL byte\n");
        aow_free(bytes);
        return NULL;
    }
    while (len && (bytes[len - 1] == '\r' || bytes[len - 1] == '\n')) --len;
    bytes[len] = '\0';
    return (char *)bytes;
}

static int parse_args(int argc, char **argv, cli_t *cli)
{
    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i], *eq = strchr(arg, '='), *value = NULL;
        size_t len = eq ? (size_t)(eq - arg) : strlen(arg);
#define IS(name) (len == sizeof(name) - 1 && strncmp(arg, name, len) == 0)
        if (!eq && (IS("--help") || IS("-h"))) { usage(); return 1; }
        if (!eq && IS("--version")) { printf("%s (%s)\n", aow_version_string(), aow_build_info()); return 1; }
        if (!eq && IS("--headless")) { cli->headless = true; continue; }
        if (!eq && IS("--vanilla-rules")) { cli->vanilla = true; continue; }
        if (!eq && IS("--smart-ai")) { cli->smart = true; continue; }
        if (!eq && IS("--editor")) { cli->editor = true; continue; }
        if (IS("--verify-manifest")) {
            cli->verify = true;
            cli->manifest = eq ? eq + 1 : (i + 1 < argc && argv[i + 1][0] != '-' ? argv[++i] : "manifests/aow_v1.36.sha256.txt");
            if (!*cli->manifest) goto invalid;
            continue;
        }
        if (!(IS("--data-dir") || IS("--user-dir") || IS("--replay") ||
              IS("--input-script") || IS("--screenshot-internal") || IS("--host") ||
              IS("--join") || IS("--pbem-pass-file") || IS("--log-level") ||
              IS("--scenario") || IS("--campaign") || IS("--rmg") || IS("--screenshot-out"))) {
            fprintf(stderr, "Unknown option: %s\n", arg); return -1;
        }
        value = eq ? eq + 1 : (i + 1 < argc && argv[i + 1][0] != '-' ? argv[++i] : NULL);
        if (!value || !*value) goto invalid;
        if (IS("--data-dir")) cli->data_dir = value;
        else if (IS("--user-dir")) cli->user_dir = value;
        else if (IS("--replay")) cli->replay = value;
        else if (IS("--input-script")) cli->script = value;
        else if (IS("--scenario")) cli->scenario = value;
        else if (IS("--campaign")) {
            size_t vlen = strlen(value);
            if (!strcasecmp(value, "keepers")) cli->campaign = "Scenario/Campaign/Keepers.CAM";
            else if (!strcasecmp(value, "storm")) cli->campaign = "Scenario/Campaign/Storm.CAM";
            else if (vlen >= 4 && !strcasecmp(value + vlen - 4, ".CAM")) cli->campaign = value;
            else goto invalid;
        } else if (IS("--rmg")) {
            if (!number(value, UINT64_MAX, &cli->seed)) goto invalid;
            cli->rmg = true;
        } else if (IS("--screenshot-out")) cli->screenshot_out = value;
        else if (IS("--join")) { if (!join_valid(value)) goto invalid; cli->join = value; }
        else if (IS("--pbem-pass-file")) cli->pass_file = value;
        else if (IS("--screenshot-internal")) {
            if (!number(value, UINT64_MAX, &cli->frame)) goto invalid;
            cli->screenshot = true;
        } else if (IS("--host")) {
            uint64_t port;
            if (!number(value, UINT16_MAX, &port) || !port) goto invalid;
            cli->port = (uint16_t)port;
        } else {
            aow_log_level_t level;
            if (!aow_log_parse_level(value, &level)) goto invalid;
            aow_log_set_level(level);
        }
        continue;
invalid:
        fprintf(stderr, "Missing or invalid value for %.*s\n", (int)len, arg);
        return -1;
#undef IS
    }
    return 0;
}

static void verify_log(const char *path, aow_verify_status_t status, void *userdata)
{
    size_t *logged = userdata;
    if (status == AOW_VERIFY_OK) return;
    if (*logged < 20) {
        const char *reason = status == AOW_VERIFY_MISSING ? "missing" :
                             status == AOW_VERIFY_MISMATCH ? "mismatched" : "I/O error";
        aow_logf(AOW_LOG_ERROR, "manifest", "%s: %s", path, reason);
    } else if (*logged == 20) {
        aow_logf(AOW_LOG_ERROR, "manifest", "Further file errors omitted");
    }
    ++*logged;
}

static int verify_manifest(const cli_t *cli)
{
    aow_manifest_t manifest = {0};
    aow_manifest_report_t report = {0};
    size_t logged = 0;
    if (!cli->data_dir || !*cli->data_dir) {
        fprintf(stderr, "Manifest verification requires --data-dir or AOW_DATA_DIR\n");
        return 2;
    }
    if (!aow_path_is_dir(cli->data_dir)) {
        fprintf(stderr, "Data directory missing or not a directory: %s\n", cli->data_dir);
        return 1;
    }
    if (!aow_manifest_load(cli->manifest, &manifest) || !manifest.entry_count) {
        fprintf(stderr, "Unable to load a non-empty manifest: %s\n", cli->manifest);
        aow_manifest_free(&manifest);
        return 1;
    }
    bool ok = aow_manifest_verify_dir(&manifest, cli->data_dir, verify_log, &logged, &report);
    printf("verified %zu/%zu files, missing=%zu, mismatched=%zu, io_errors=%zu\n",
           report.matched, report.total, report.missing, report.mismatched, report.io_errors);
    aow_manifest_free(&manifest);
    return ok ? 0 : 1;
}

static bool mount_data(aow_vfs_t *vfs, const char *data_dir, const char *mods_dir,
                       const aow_options_t *options)
{
    const char *enabled[AOW_OPTIONS_MAX_MODS];
    for (size_t i = 0; i < options->mods.count; ++i) enabled[i] = options->mods.enabled[i];

    if (data_dir && !aow_vfs_mount_auto(vfs, 0, "data", data_dir)) {
        aow_logf(AOW_LOG_ERROR, "startup", "Unable to mount data: %s", data_dir);
        return false;
    }

    unsigned mounted = aow_vfs_mount_mods_dir(vfs, mods_dir, enabled, options->mods.count);
    if (mounted != options->mods.count)
        aow_logf(AOW_LOG_WARN, "startup", "Mounted %u/%zu enabled mods", mounted, options->mods.count);
    if (!data_dir || !aow_path_is_dir(data_dir)) return true;

    char *zip = aow_path_join(data_dir, "Extras/AoW_Soundtrack.zip");
    if (!zip) return false;
    bool ok = !aow_path_exists(zip) || aow_vfs_mount_zip(vfs, mounted + 1, "soundtrack", zip);
    if (!ok) aow_logf(AOW_LOG_ERROR, "startup", "Unable to mount soundtrack: %s", zip);
    aow_free(zip);
    return ok;
}

static bool strategic_ai(aow_sim_t *sim, int32_t player, bool smart_ai, void *user)
{
    const bool *setting = user;
    const aow_ai_config_t config = aow_ai_config_defaults(setting ? *setting : smart_ai);
    return aow_ai_play_strategic_turn(sim, player, &config, NULL);
}

static bool tactical_ai(aow_sim_t *sim, int32_t side, bool smart_ai, void *user)
{
    const bool *setting = user;
    const aow_ai_config_t config = aow_ai_config_defaults(setting ? *setting : smart_ai);
    return aow_ai_play_tactical_turn(sim, side, &config, NULL);
}

static bool start_lan(aow_ui_session_t *session, const cli_t *cli)
{
    aow_ui_mp_state_t *mp = &session->mp;
    mp->net_initialized = aow_net_global_init();
    if (!mp->net_initialized) return false;
    if (cli->join) {
        char ip[AOW_LAN_IPV4_SIZE];
        uint16_t port;
        if (!aow_lan_parse_endpoint(cli->join, ip, &port)) return false;
        session->lan_client = aow_lan_client_open(ip, port);
        if (!session->lan_client) return false;
    } else {
        aow_lan_announcement_t announcement = {
            .game_name = "Age of Wonders", .map_name = "LAN",
            .player_count = 1, .max_players = session->mp_config.player_count,
            .turn_mode = session->mp_config.turn_mode, .tcp_port = cli->port
        };
        if (!aow_net_random_bytes(announcement.session_id, sizeof announcement.session_id)) return false;
        session->lan_host = aow_lan_host_open(cli->port);
        if (!session->lan_host) return false;
        memcpy(mp->session_id, announcement.session_id, sizeof mp->session_id);
        mp->has_session_id = true;
        const uint16_t udp = AOW_LAN_DEFAULT_UDP_PORT;
        session->lan_disc_host = aow_lan_discovery_host_open(udp, NULL, udp, &announcement);
        if (session->lan_disc_host) aow_lan_discovery_host_announce(session->lan_disc_host);
        else aow_logf(AOW_LOG_WARN, "startup", "LAN discovery unavailable");
    }
    mp->tab = 2;
    aow_ui_session_set_screen(session, AOW_SCREEN_MP_LOBBY);
    /* Let the lobby initialize PBEM and input defaults before prefilling LAN fields. */
    aow_ui_mp_lobby_update(session);
    if (cli->join) snprintf(mp->endpoint, sizeof mp->endpoint, "%s", cli->join);
    if (cli->port) snprintf(mp->port, sizeof mp->port, "%u", (unsigned)cli->port);
    return true;
}

static bool start_game(aow_ui_session_t *session, const cli_t *cli)
{
    if (cli->rmg) session->rmg_config.seed = cli->seed;
    if (cli->scenario) {
        if (aow_path_is_file(cli->scenario))
            return aow_ui_session_start_scenario_file(session, cli->scenario);
        return aow_ui_session_start_scenario_vfs(session, cli->scenario);
    }
    if (cli->campaign) return aow_ui_session_start_campaign(session, cli->campaign);
    if (cli->rmg) return aow_ui_session_start_rmg(session);
    return true;
}

int main(int argc, char **argv)
{
    cli_t cli = {0};
    int parsed = parse_args(argc, argv, &cli), result = 1;
    aow_options_t options;
    aow_vfs_t *vfs = NULL;
    aow_ui_session_t *session = NULL;
    char *user = NULL, *options_path = NULL, *mods = NULL;
    char *screenshots = NULL, *capture = NULL, *passphrase = NULL;
    if (parsed) return parsed > 0 ? 0 : 2;
    if (!cli.data_dir) {
        const char *env = getenv("AOW_DATA_DIR");
        if (cli.verify || (env && *env && aow_path_exists(env))) cli.data_dir = env;
    }
    if (cli.verify) return verify_manifest(&cli);
    if ((cli.port && cli.join) || (cli.scenario && cli.campaign)) {
        fprintf(stderr, "Choose one of --host and --join, and one of --scenario and --campaign\n");
        return 2;
    }

    aow_options_defaults(&options);
    if (cli.pass_file) {
        passphrase = read_passphrase_file(cli.pass_file);
        if (!passphrase) goto cleanup;
    }
    user = aow_user_data_dir(cli.user_dir);
    if (!user || !(options_path = aow_options_path(user))) goto cleanup;
    if (aow_path_is_file(options_path) && !aow_options_load(&options, options_path)) {
        aow_logf(AOW_LOG_ERROR, "startup", "Unable to load options: %s", options_path);
        goto cleanup;
    }
    vfs = aow_vfs_create();
    mods = aow_mods_dir(user);
    screenshots = aow_path_join(user, "screenshots");
    if (!vfs || !mods || !screenshots || !mount_data(vfs, cli.data_dir, mods, &options)) goto cleanup;
    if (cli.screenshot && !cli.screenshot_out) {
        capture = aow_path_join(screenshots, "internal.png");
        if (!capture || !aow_mkdir_p(screenshots)) {
            aow_logf(AOW_LOG_ERROR, "startup", "Unable to prepare screenshot directory: %s", screenshots);
            goto cleanup;
        }
    }
    for (unsigned i = 0; i < AOW_VFS_MAX_LAYERS; ++i)
        if (aow_vfs_layer_active(vfs, i)) aow_logf(AOW_LOG_INFO, "startup", "layer %u: %s", i, aow_vfs_layer_name(vfs, i));

    session = aow_calloc(1, sizeof(*session));
    if (!session) goto cleanup;
    const aow_ui_config_t config = {
        .headless = cli.headless, .start_in_editor = cli.editor,
        .vanilla_rules = cli.vanilla, .smart_ai = cli.smart,
        .data_dir = cli.data_dir, .user_dir = user, .mods_dir = mods, .screenshot_dir = screenshots,
        .input_script_path = cli.script, .replay_path = cli.replay,
        .pbem_passphrase = passphrase ? passphrase : getenv("AOW_PBEM_PASS"),
        .capture_internal_enabled = cli.screenshot || cli.screenshot_out,
        .capture_internal_frame = cli.screenshot ? cli.frame : 1,
        .capture_internal_path = cli.screenshot_out ? cli.screenshot_out : capture,
        .host_port = cli.port ? cli.port : AOW_LAN_DEFAULT_TCP_PORT, .join_endpoint = cli.join,
        .vfs = vfs, .options = &options,
        .ai_hook = {strategic_ai, tactical_ai, &session->options.gameplay.smart_ai}
    };
    if (!aow_ui_session_init(session, &config)) {
        aow_logf(AOW_LOG_ERROR, "startup", "Unable to initialize UI session");
        aow_free(session);
        session = NULL;
        goto cleanup;
    }
    session->config.headless = session->renderer.config.headless;
    if (!start_game(session, &cli)) {
        aow_logf(AOW_LOG_ERROR, "startup", "Unable to start scenario, campaign, or random map");
        goto cleanup;
    }
    if (cli.editor) aow_ui_session_set_screen(session, AOW_SCREEN_EDITOR);
    if ((cli.port || cli.join) && !start_lan(session, &cli)) {
        aow_logf(AOW_LOG_ERROR, "startup", "Unable to start LAN session");
        goto cleanup;
    }
    result = aow_ui_session_run_loop(session);
    if (session->config.headless && session->renderer.telemetry.frame_count)
        aow_logf(AOW_LOG_INFO, "render", "final frame=%" PRIu64 " frame_hash=%016" PRIx64 " rss_bytes=%zu",
                 session->frame_count, aow_renderer_framebuffer_hash(&session->renderer),
                 session->renderer.telemetry.rss_bytes);

cleanup:
    if (passphrase) {
        volatile unsigned char *p = (volatile unsigned char *)passphrase;
        size_t n = strlen(passphrase);
        while (n--) *p++ = 0;
        aow_free(passphrase);
    }
    if (session) aow_ui_session_destroy(session);
    aow_free(session);
    aow_free(capture);
    aow_free(screenshots);
    aow_free(mods);
    aow_vfs_destroy(vfs);
    aow_free(options_path);
    aow_free(user);
    aow_options_free(&options);
    return result;
}
