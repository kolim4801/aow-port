/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "gogsetup_core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <process.h>
#define EXE_SUFFIX ".exe"
#else
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#define EXE_SUFFIX ""
#endif

static int run(const char *exe, const char *const *args)
{
#ifdef _WIN32
    return (int)_spawnv(_P_WAIT, exe, args);
#else
    pid_t pid = fork(); int status;
    if (pid < 0) return -1;
    if (!pid) { execv(exe, (char *const *)args); _exit(127); }
    if (waitpid(pid, &status, 0) != pid || !WIFEXITED(status)) return -1;
    return WEXITSTATUS(status);
#endif
}

static bool write_text(const char *path, const char *text)
{
    return gog_write_file_atomic(path, text, strlen(text));
}

int main(int argc, char **argv)
{
    char root[GOG_MAX_PATH], pkg[GOG_MAX_PATH], bin[GOG_MAX_PATH], wizard[GOG_MAX_PATH];
    char engine[GOG_MAX_PATH], source[GOG_MAX_PATH], prefix[GOG_MAX_PATH], user[GOG_MAX_PATH];
    char path[GOG_MAX_PATH], bmp[GOG_MAX_PATH], step[2], *contents = NULL;
    const char *tmp = getenv("TMPDIR"); bool ok = false; size_t len;
    if (argc != 2) { fprintf(stderr, "Expected wizard executable path\n"); return 1; }
    if (!tmp || !*tmp || !strcmp(tmp, "/tmp") || !strncmp(tmp, "/tmp/", 5)) tmp = "/srv/storage/tmp";
    if (!gog_is_dir(tmp)) tmp = ".";
    for (unsigned i = 0;; ++i) {
        char name[80];
        if (i == 1000) return 1;
        snprintf(name, sizeof(name), "aow-wizard-test-%lu-%u", (unsigned long)time(NULL), i);
        if (!gog_path_join(root, sizeof(root), tmp, name)) return 1;
        if (!gog_is_dir(root) && !gog_is_file(root)) break;
    }
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "Failed: %s (line %d)\n", #x, __LINE__); goto done; } } while (0)
    CHECK(gog_mkdir_p(root));
    CHECK(gog_path_join(pkg, sizeof(pkg), root, "package") && gog_path_join(bin, sizeof(bin), pkg, "bin") && gog_mkdir_p(bin));
    CHECK(gog_path_join(wizard, sizeof(wizard), bin, "aow-setup-wizard" EXE_SUFFIX));
    CHECK(gog_path_join(engine, sizeof(engine), bin, "aow-port" EXE_SUFFIX));
    CHECK(gog_copy_file_atomic(argv[1], wizard) && gog_chmod_exec(wizard));
    CHECK(write_text(engine, "synthetic engine\n") && gog_chmod_exec(engine));
    CHECK(gog_path_join(source, sizeof(source), root, "gog") && gog_mkdir_p(source));
    CHECK(gog_path_join(path, sizeof(path), source, "AoW.exe") && write_text(path, "fixture"));
    CHECK(gog_path_join(path, sizeof(path), source, "AoWInterface.dpl") && write_text(path, "fixture"));
    CHECK(gog_path_join(path, sizeof(path), source, "AOWTools.dpl") && write_text(path, "fixture"));
    CHECK(gog_path_join(prefix, sizeof(prefix), root, "install"));
    CHECK(gog_path_join(user, sizeof(user), prefix, "user") && gog_mkdir_p(user));
    CHECK(gog_path_join(path, sizeof(path), user, "options.toml"));
    CHECK(write_text(path, "[audio]\nmaster_volume = 55\n\n[mods]\nenabled = [\"testmod\"]\n"));
    for (int i = 0; i < 3; ++i) {
        char name[16]; snprintf(name, sizeof(name), "step%d.bmp", i);
        CHECK(gog_path_join(bmp, sizeof(bmp), root, name));
        step[0] = (char)('0' + i); step[1] = 0;
        const char *args[] = { wizard, "--prefix", prefix, "--step", step, "--screenshot", bmp, "--exit-after-ms", "150", NULL };
        CHECK(run(wizard, args) == 0);
        contents = gog_read_file_text(bmp, 8u * 1024u * 1024u, &len);
        CHECK(contents && len > 2 && contents[0] == 'B' && contents[1] == 'M');
        free(contents); contents = NULL;
    }
    {
        const char *args[] = { wizard, "--auto-install", "--no-shortcuts", "--source", source, "--prefix", prefix,
            "--opt", "renderer=software", "--opt", "crt_mode=scanlines", "--opt", "vanilla_rules=true", NULL };
        CHECK(run(wizard, args) == 0);
    }
    CHECK(gog_path_join(path, sizeof(path), user, "options.toml"));
    contents = gog_read_file_text(path, 1024u * 1024u, &len);
    CHECK(contents && strstr(contents, "master_volume = 55") && strstr(contents, "enabled = [\"testmod\"]") &&
          strstr(contents, "renderer = \"software\"") && strstr(contents, "crt_mode = \"scanlines\"") &&
          strstr(contents, "crt_shader = true") && strstr(contents, "vanilla_rules = true"));
    CHECK(gog_path_join(path, sizeof(path), prefix, ".gogsetup-launcher.ini") && gog_is_file(path));
    ok = true;
done:
    free(contents);
    if (!gog_remove_tree(root)) { fprintf(stderr, "Could not remove test directory %s\n", root); ok = false; }
    return ok ? 0 : 1;
}
