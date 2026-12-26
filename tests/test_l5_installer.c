/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "../installer/aow_setup.h"
#include "core/aow_core.h"
#include "platform/aow_platform.h"
#include "vfs/aow_vfs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

#ifndef AOW_SOURCE_DIR
#define AOW_SOURCE_DIR "."
#endif

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s:%d: %s failed\n", __func__, __LINE__, #expr); \
    goto done; } } while (0)

static char root[384];
static char *paths[64];
static size_t used;
static aow_setup_request_t req;
static aow_setup_result_t res;
static const unsigned char zip[22] = {'P','K',5,6}; /* Empty ZIP end record. */

static const char *path(const char *rel)
{
    for (size_t i = 0; i < used; ++i)
        if (!strcmp(paths[i] + strlen(root) + 1, rel)) return paths[i];
    if (used == sizeof paths / sizeof *paths) return NULL;
    char *p = aow_path_join(root, rel);
    if (p) paths[used++] = p;
    return p;
}

static bool write_text(const char *rel, const char *s)
{
    return aow_file_write_all(path(rel), s, strlen(s));
}

static bool matches(const char *rel, const void *bytes, size_t len)
{
    aow_sha256_digest_t expected, actual;
    aow_sha256_bytes(bytes, len, &expected);
    return aow_sha256_file(path(rel), &actual) && aow_sha256_equal(&actual, &expected);
}

static bool fixture(void)
{
    char hashes[4][65], manifest[640];
    const char *files[] = {"setup.exe", "AoW_Soundtrack.zip", "src/Game.txt", "src/Images/City1.ILB"};
    req = (aow_setup_request_t){.source_path=path("src"), .dest_dir=path("dest"),
        .user_dir=path("user"), .manifest_path=path("manifest.txt"), .staging_parent=root};
    if (!aow_mkdir_p(path("src/Images")) || !write_text(files[0], "stub") ||
        !aow_file_write_all(path(files[1]), zip, sizeof zip) ||
        !write_text(files[2], "alpha") || !write_text(files[3], "city")) return false;
    for (size_t i = 0; i < 4; ++i) {
        aow_sha256_digest_t hash;
        if (!aow_sha256_file(path(files[i]), &hash)) return false;
        aow_sha256_to_hex(&hash, hashes[i]);
    }
    int n = snprintf(manifest, sizeof manifest,
        "# aow-port: synthetic L5\n# Installer: setup.exe (4 bytes)\n"
        "# Installer-SHA256: %s\n# Extras-Soundtrack-SHA256: %s  AoW_Soundtrack.zip\n"
        "%s  Game.txt\n%s  Images/City1.ILB\n", hashes[0], hashes[1], hashes[2], hashes[3]);
    return n > 0 && (size_t)n < sizeof manifest && write_text("manifest.txt", manifest);
}

static aow_setup_status_t run(void)
{
    return aow_setup_run(&req, NULL, NULL, &res);
}

static bool test_manifest_and_existing_dir_intake(void)
{
    bool ok = false;
    aow_setup_receipt_t r = {0};
    CHECK(fixture());
    CHECK(run() == AOW_SETUP_OK);
    CHECK(res.manifest_report.matched == 2 && res.manifest_report.total == 2);
    CHECK(matches("src/Game.txt", "alpha", 5) && matches("src/Images/City1.ILB", "city", 4));
    CHECK(matches("dest/Game.txt", "alpha", 5) && matches("dest/Images/City1.ILB", "city", 4));
    CHECK(aow_setup_same_file(res.receipt_path, path("user/install_receipt.toml")));
    CHECK(aow_setup_receipt_load(res.receipt_path, &r));
    CHECK(r.schema_version == 1 && r.data_dir && !strcmp(r.data_dir, req.dest_dir));
    CHECK(r.manifest_path && !strcmp(r.manifest_path, req.manifest_path));
    CHECK(r.verified_files == 2 && r.total_files == 2 && r.source_kind == AOW_SETUP_SOURCE_EXISTING_DIR);
    CHECK(write_text("dest/Game.txt", "keep") && write_text("user/install_receipt.toml", "keep"));
    req.verify_only = true;
    CHECK(run() == AOW_SETUP_OK && !*res.receipt_path);
    CHECK(matches("dest/Game.txt", "keep", 4) && matches("user/install_receipt.toml", "keep", 4));
    ok = true;
done:
    aow_setup_receipt_free(&r);
    return ok;
}

static bool test_tampered_and_missing_rejection(void)
{
    CHECK(fixture() && write_text("src/Game.txt", "alphX"));
    CHECK(run() == AOW_SETUP_ERR_VERIFY_FAILED && res.manifest_report.mismatched == 1);
    CHECK(!aow_path_exists(path("user/install_receipt.toml")));
    CHECK(remove(path("src/Game.txt")) == 0);
    CHECK(run() == AOW_SETUP_ERR_VERIFY_FAILED && res.manifest_report.missing == 1);
    CHECK(!aow_path_exists(path("user/install_receipt.toml")));
    return true;
done:
    return false;
}

static bool test_soundtrack_intake(void)
{
    CHECK(fixture());
    req.soundtrack_path = path("AoW_Soundtrack.zip");
    CHECK(run() == AOW_SETUP_OK && res.soundtrack_installed);
    CHECK(matches("dest/Extras/AoW_Soundtrack.zip", zip, sizeof zip));
    CHECK(write_text("AoW_Soundtrack.zip", "bad"));
    CHECK(run() == AOW_SETUP_ERR_SOUNDTRACK_HASH);
    CHECK(matches("dest/Extras/AoW_Soundtrack.zip", zip, sizeof zip));
    return true;
done:
    return false;
}

#ifndef _WIN32
static bool extracted(aow_setup_status_t expected)
{
    return run() == expected && *res.staging_path && strncmp(res.staging_path, "/tmp/", 5) &&
           !strncmp(res.staging_path, root, strlen(root)) && res.staging_cleaned &&
           !aow_path_exists(res.staging_path);
}
#endif

static bool test_gog_exe_staging_cleanup(void)
{
    CHECK(fixture() && write_text("setup.exe", "stux"));
    req.source_path = path("setup.exe");
    CHECK(run() == AOW_SETUP_ERR_INSTALLER_HASH && !*res.staging_path);
#ifndef _WIN32
    CHECK(write_text("setup.exe", "stub"));
    CHECK(write_text("fake_inno_ok.sh",
        "#!/bin/sh\nset -eu\nmkdir -p \"$3/app/Images\"\n"
        "printf alpha > \"$3/app/Game.txt\"\nprintf city > \"$3/app/Images/City1.ILB\"\n"));
    CHECK(write_text("fake_inno_bad.sh",
        "#!/bin/sh\nset -eu\nmkdir -p \"$3/app/Images\"\n"
        "printf alphX > \"$3/app/Game.txt\"\nprintf city > \"$3/app/Images/City1.ILB\"\n"
        "if [ -f \"$4.fail\" ]; then exit 7; fi\n"));
    req.innoextract_bin = path("fake_inno_ok.sh");
    CHECK(chmod(req.innoextract_bin, 0700) == 0 && extracted(AOW_SETUP_OK));
    CHECK(matches("dest/Game.txt", "alpha", 5) && matches("dest/Images/City1.ILB", "city", 4));
    CHECK(aow_path_exists(res.receipt_path) && res.manifest_report.matched == 2);
    req.innoextract_bin = path("fake_inno_bad.sh");
    CHECK(chmod(req.innoextract_bin, 0700) == 0 && extracted(AOW_SETUP_ERR_VERIFY_FAILED));
    CHECK(res.manifest_report.mismatched == 1);
    CHECK(write_text("setup.exe.fail", "1") && extracted(AOW_SETUP_ERR_EXTRACT_FAILED));
#endif
    return true;
done:
    return false;
}

static bool test_receipt_roundtrip(void)
{
    bool ok = false;
    aow_setup_receipt_t in = {1, "Game \"One\"\\Data", "My \"list\".txt", "aow-port: test",
        AOW_SETUP_SOURCE_GOG_EXE, 42, 43, true, "Extras/My \"music\".zip", "2026-01-02T03:04:05Z"};
    aow_setup_receipt_t out = {0};
    CHECK(aow_setup_receipt_save(path("receipt.toml"), &in));
    CHECK(aow_setup_receipt_load(path("receipt.toml"), &out));
    CHECK(out.schema_version == in.schema_version && out.source_kind == in.source_kind);
    CHECK(out.verified_files == in.verified_files && out.total_files == in.total_files);
    CHECK(out.soundtrack_installed == in.soundtrack_installed);
    CHECK(out.data_dir && !strcmp(out.data_dir, in.data_dir));
    CHECK(out.manifest_path && !strcmp(out.manifest_path, in.manifest_path));
    CHECK(out.manifest_header && !strcmp(out.manifest_header, in.manifest_header));
    CHECK(out.soundtrack_path && !strcmp(out.soundtrack_path, in.soundtrack_path));
    CHECK(out.installed_utc && !strcmp(out.installed_utc, in.installed_utc));
    ok = true;
done:
    aow_setup_receipt_free(&out);
    return ok;
}

static bool test_symlink_and_traversal_rejection(void)
{
    const char *invalid[] = {"", "../x", "a/../b", "/abs", "C:\\win"};
    for (size_t i = 0; i < sizeof invalid / sizeof *invalid; ++i)
        CHECK(!aow_setup_validate_relpath(invalid[i]));
    CHECK(aow_setup_validate_relpath("Images/City1.ILB"));
    CHECK(fixture());
#ifndef _WIN32
    char err[256];
    CHECK(symlink("/", path("src/link")) == 0);
    CHECK(!aow_setup_validate_tree(req.source_path, err, sizeof err));
    CHECK(run() == AOW_SETUP_ERR_UNSAFE_PATH);
    CHECK(unlink(path("src/link")) == 0);
    CHECK(aow_mkdir_p(path("outside")) && symlink(path("outside"), req.dest_dir) == 0);
    aow_setup_status_t status = run();
    CHECK(status == AOW_SETUP_ERR_IO || status == AOW_SETUP_ERR_UNSAFE_PATH);
    CHECK(!aow_path_exists(path("outside/Game.txt")) && !aow_path_exists(path("user/install_receipt.toml")));
    CHECK(unlink(req.dest_dir) == 0);
#endif
    req.dest_dir = path("src/copy");
    CHECK(run() == AOW_SETUP_ERR_OVERLAP);
    return true;
done:
    return false;
}

static bool test_mods_and_options_persistence(void)
{
    bool ok = false;
    aow_options_t opts, loaded;
    aow_setup_mod_list_t mods = {0}, again = {0};
    aow_options_defaults(&opts);
    aow_options_defaults(&loaded);
    const char *user = path("user"), *dir = path("user/Mods"), *file = path("user/options.toml");
    char saves[128];
    CHECK(aow_mkdir_p(path("user/Mods/00_Base")) && aow_mkdir_p(path("user/Mods/10_Patch")));
    CHECK(aow_mkdir_p(path("user/Mods/90_Custom")));
    CHECK(write_text("user/Mods/00_Base/mod.toml", "id = \"base\"\ntitle = \"Base Pack\"\nversion = \"1.0\"\n"));
    CHECK(write_text("user/Mods/10_Patch/mod.toml", "name = \"Patch\"\nauthor = \"Tester\"\n"));
    CHECK(aow_setup_discover_mods(dir, &opts, &mods) && mods.count == 3);
    aow_setup_mod_entry_t *m = mods.items;
    CHECK(m[0].layer_hint == 0 && m[1].layer_hint == 10 && m[2].layer_hint == 90);
    CHECK(m[0].id && !strcmp(m[0].id, "base") && m[0].title && !strcmp(m[0].title, "Base Pack"));
    CHECK(m[0].version && !strcmp(m[0].version, "1.0"));
    CHECK(m[1].title && !strcmp(m[1].title, "Patch") && m[1].author && !strcmp(m[1].author, "Tester"));
    CHECK(!strcmp(m[2].dir_name, "90_Custom") && !m[2].enabled);
    m[0].enabled = m[1].enabled = true;
    CHECK(aow_setup_mod_move(&mods, 1, -1) && !aow_setup_mod_move(&mods, 1, 1));
    CHECK(aow_setup_apply_mods_to_options(&mods, &opts));
    CHECK(aow_options_save(&opts, file) && aow_options_load(&loaded, file));
    CHECK(loaded.mods.count == 2 && !strcmp(loaded.mods.enabled[0], "10_Patch") &&
          !strcmp(loaded.mods.enabled[1], "00_Base"));
    CHECK(aow_setup_discover_mods(dir, &loaded, &again) && again.count == 3);
    for (size_t i = 0; i < 2; ++i)
        CHECK(again.items[i].enabled && again.items[i].enabled_order == i &&
              !strcmp(again.items[i].dir_name, loaded.mods.enabled[i]));
    CHECK(!again.items[2].enabled);
    CHECK(aow_setup_compute_mod_save_path(user, &loaded, saves, sizeof saves));
    CHECK(strlen(saves) == 28 && !strncmp(saves, "saves/mods/", 11) && saves[27] == '/');
    CHECK(strspn(saves + 11, "0123456789abcdefABCDEF") == 16);
    again.items[0].enabled = again.items[1].enabled = false;
    CHECK(aow_setup_apply_mods_to_options(&again, &loaded));
    CHECK(aow_setup_compute_mod_save_path(user, &loaded, saves, sizeof saves) && !strcmp(saves, "saves/base/"));
    ok = true;
done:
    aow_setup_mod_list_free(&again);
    aow_setup_mod_list_free(&mods);
    aow_options_free(&loaded);
    aow_options_free(&opts);
    return ok;
}

static bool test_launch_argv_and_font(void)
{
    bool ok = false;
    aow_options_t opts;
    aow_options_defaults(&opts);
    opts.gameplay.smart_ai = opts.gameplay.vanilla_rules = true;
    aow_launch_config_t cfg = {"Game Bin/aow-port", "My Data", "O'Brien", true, &opts};
    char *args[10] = {0}, *line = NULL;
    const char *view[10] = {0};
    size_t n = aow_setup_build_launch_argv(&cfg, args, 10);
    CHECK(n == 8 && !args[n]);
    for (size_t i = 0; i < n; ++i) view[i] = args[i];
    line = aow_setup_format_command(view);
    CHECK(line && !strcmp(line, "'Game Bin/aow-port' '--data-dir' 'My Data' '--user-dir' "
                                "'O'\\''Brien' '--editor' '--vanilla-rules' '--smart-ai'"));
    const uint8_t blank[8] = {0}, *box = aow_setup_font8x8_glyph(0);
    CHECK(box && memcmp(box, blank, 8));
    for (unsigned i = 0; i <= 255; ++i) {
        const uint8_t *g = aow_setup_font8x8_glyph((unsigned char)i);
        CHECK(g);
        if (i < 32 || i > 126) CHECK(!memcmp(g, box, 8));
        else CHECK(memcmp(g, box, 8) && (!memcmp(g, blank, 8) == (i == 32)));
    }
    ok = true;
done:
    aow_free(line);
    aow_setup_free_argv(args, n);
    aow_options_free(&opts);
    return ok;
}

static bool test_owner_corpus_opt_in(void)
{
    const char *dir = getenv("AOW_DATA_DIR");
    const char *manifest = AOW_SOURCE_DIR "/manifests/aow_v1.36.sha256.txt";
    if (!dir || !*dir || !aow_path_exists(dir) || !aow_path_exists(manifest)) {
        puts("SKIP owner corpus (data or manifest unavailable)");
        return true;
    }
    req = (aow_setup_request_t){.source_path=dir, .manifest_path=manifest, .verify_only=true,
                                .staging_parent=root};
    CHECK(run() == AOW_SETUP_OK);
    CHECK(res.manifest_report.total && res.manifest_report.matched == res.manifest_report.total);
    return true;
done:
    return false;
}

int main(void)
{
    static bool (*const tests[])(void) = {
        test_manifest_and_existing_dir_intake, test_tampered_and_missing_rejection,
        test_soundtrack_intake, test_gog_exe_staging_cleanup, test_receipt_roundtrip,
        test_symlink_and_traversal_rejection, test_mods_and_options_persistence,
        test_launch_argv_and_font, test_owner_corpus_opt_in
    };
    /* The staging helper creates an exclusive directory and excludes /tmp.
       The final fallback uses the parent of the supplied destination. */
    for (size_t i = 0; i < sizeof tests / sizeof *tests; ++i) {
        if (!aow_setup_make_staging_dir("/srv/storage/tmp", "./l5-scratch", root, sizeof root)) {
            fputs("Cannot create L5 scratch directory\n", stderr);
            return 1;
        }
        bool ok = tests[i]();
        while (used) aow_free(paths[--used]);
        if (!aow_setup_remove_tree_safe(root) || aow_path_exists(root)) {
            fprintf(stderr, "Cleanup failed: %s\n", root);
            return 1;
        }
        if (!ok) return 1;
    }
    puts("L5 installer and launcher tests passed");
    return 0;
}
