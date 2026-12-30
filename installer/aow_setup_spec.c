/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "gogsetup_wizard.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CONFIG_LIMIT (1024u * 1024u)
static const char *const ids[] = { "1207658883", NULL };
static const char *const hints[] = { "Age of Wonders", "AoW", "GOG Games/Age of Wonders", NULL };
static const char *const prefixes[] = { "setup_age_of_wonders", NULL };
static const GogOptionSpec options[] = {
    { "renderer", "Renderer", GOG_OPT_CHOICE, "auto", { "Auto", "GLES2", "Software" }, { "auto", "gles2", "software" }, 3 },
    { "aspect_mode", "Aspect Mode", GOG_OPT_CHOICE, "widescreen_expand", { "Widescreen", "Classic 4:3", "Stretch" }, { "widescreen_expand", "classic_4_3", "stretch" }, 3 },
    { "crt_mode", "CRT Filter", GOG_OPT_CHOICE, "none", { "None", "Scanlines", "Curved" }, { "none", "scanlines", "curved" }, 3 },
    { "fullscreen", "Launch Fullscreen", GOG_OPT_BOOL, "true", { NULL }, { NULL }, 0 },
    { "vsync", "Enable VSync", GOG_OPT_BOOL, "true", { NULL }, { NULL }, 0 },
    { "smart_ai", "Enable Smart AI", GOG_OPT_BOOL, "true", { NULL }, { NULL }, 0 },
    { "vanilla_rules", "Use Vanilla Rules", GOG_OPT_BOOL, "false", { NULL }, { NULL }, 0 }
};

static bool resolve(const char *cand, char *out, size_t cap)
{
    char dir[GOG_MAX_PATH], found[GOG_MAX_PATH];
    for (int i = 0; i < 2; ++i) {
        if (i ? !gog_path_join(dir, sizeof(dir), cand, "app") :
                snprintf(dir, sizeof(dir), "%s", cand) >= (int)sizeof(dir)) continue;
        if (gog_ci_find(dir, "AoW.exe", found, sizeof(found)) ||
            (gog_ci_find(dir, "AoWInterface.dpl", found, sizeof(found)) &&
             gog_ci_find(dir, "AOWTools.dpl", found, sizeof(found)))) {
            size_t n = strlen(dir) + 1;
            if (n > cap) return false;
            memcpy(out, dir, n);
            return true;
        }
    }
    return false;
}

static const char *value(const GogLauncherConfig *cfg, const char *key, const char *fallback)
{
    const char *v = gog_cfg_get(cfg, key);
    return v ? v : fallback;
}

static bool append(char *out, size_t cap, size_t *used, const char *s, size_t n)
{
    if (n > cap - *used - 1) return false;
    memcpy(out + *used, s, n); *used += n; out[*used] = 0; return true;
}

static bool config(const char *prefix, const char *data, const char *secondary,
                   const GogLauncherConfig *cfg, char *err, size_t err_cap)
{
    char user[GOG_MAX_PATH], path[GOG_MAX_PATH], generated[1024];
    char *in = NULL, *out = NULL;
    size_t len = 0, used = 0; bool missing = false, ok = false;
    const char *renderer = value(cfg, "renderer", "auto");
    const char *aspect = value(cfg, "aspect_mode", "widescreen_expand");
    const char *crt = value(cfg, "crt_mode", "none");
    const char *keys[] = { "renderer", "aspect_mode", "crt_mode", "crt_shader", "fullscreen", "vsync", "smart_ai", "vanilla_rules" };
    unsigned seen = 0; int section = 0;
    (void)data; (void)secondary;
    if ((strcmp(renderer,"auto") && strcmp(renderer,"gles2") && strcmp(renderer,"software")) ||
        (strcmp(aspect,"widescreen_expand") && strcmp(aspect,"classic_4_3") && strcmp(aspect,"stretch")) ||
        (strcmp(crt,"none") && strcmp(crt,"scanlines") && strcmp(crt,"curved"))) goto done;
    if (!gog_path_join(user, sizeof(user), prefix, "user") || !gog_mkdir_p(user) ||
        !gog_path_join(path, sizeof(path), user, "options.toml")) goto done;
    in = malloc(CONFIG_LIMIT + 1); out = malloc(CONFIG_LIMIT + 4096);
    if (!in || !out) goto done;
    if (!gog_read_file_bounded(path, in, CONFIG_LIMIT, &len, &missing) && !missing) goto done;
    in[len] = 0; out[0] = 0;
    for (size_t pos = 0; pos < len;) {
        size_t end = pos; while (end < len && in[end] != '\n') ++end;
        size_t next = end < len ? end + 1 : end;
        const char *p = in + pos, *limit = in + end;
        while (p < limit && (*p == ' ' || *p == '\t')) ++p;
        if (p < limit && *p == '[') {
            const char *q = p + 1; while (q < limit && (*q == ' ' || *q == '\t')) ++q;
            const char *start = q; while (q < limit && ((*q >= 'a' && *q <= 'z') || *q == '_')) ++q;
            const char *tail = q; while (tail < limit && (*tail == ' ' || *tail == '\t')) ++tail;
            section = tail < limit && *tail == ']' && (size_t)(q-start) == 7 && !memcmp(start,"display",7) ? 1 :
                      tail < limit && *tail == ']' && (size_t)(q-start) == 8 && !memcmp(start,"gameplay",8) ? 2 : 0;
            if (section) seen |= 1u << (section - 1);
        } else if (section) {
            const char *q = p; while (q < limit && ((*q >= 'a' && *q <= 'z') || *q == '_')) ++q;
            const char *tail = q; while (tail < limit && (*tail == ' ' || *tail == '\t')) ++tail;
            if (tail < limit && *tail == '=') {
                bool managed = false;
                for (int i = section == 1 ? 0 : 6; i < (section == 1 ? 6 : 8); ++i)
                    if (strlen(keys[i]) == (size_t)(q-p) && !memcmp(p, keys[i], (size_t)(q-p))) managed = true;
                if (managed) {
                    char quote = 0; bool escape = false;
                    for (const char *c = tail + 1; c < limit; ++c) {
                        if (escape) { escape = false; continue; }
                        if (quote == '"' && *c == '\\') { escape = true; continue; }
                        if (quote && *c == quote) quote = 0;
                        else if (!quote && (*c == '"' || *c == '\'')) quote = *c;
                        else if (!quote && *c == '#') {
                            if (!append(out, CONFIG_LIMIT + 4096, &used, c, (size_t)(in + next - c))) goto done;
                            break;
                        }
                    }
                    pos = next; continue;
                }
            }
        }
        if (!append(out, CONFIG_LIMIT + 4096, &used, in + pos, next - pos)) goto done;
        /* Insert values immediately after each managed section header. */
        if (p < limit && *p == '[' && section) {
            int n;
            if (next == end && !append(out, CONFIG_LIMIT + 4096, &used, "\n", 1)) goto done;
            if (section == 1) n = snprintf(generated, sizeof(generated),
                "renderer = \"%s\"\naspect_mode = \"%s\"\ncrt_mode = \"%s\"\ncrt_shader = %s\nfullscreen = %s\nvsync = %s\n",
                renderer, aspect, crt, strcmp(crt,"none") ? "true" : "false",
                gog_cfg_get_bool(cfg,"fullscreen",true) ? "true" : "false", gog_cfg_get_bool(cfg,"vsync",true) ? "true" : "false");
            else n = snprintf(generated, sizeof(generated), "smart_ai = %s\nvanilla_rules = %s\n",
                gog_cfg_get_bool(cfg,"smart_ai",true) ? "true" : "false", gog_cfg_get_bool(cfg,"vanilla_rules",false) ? "true" : "false");
            if (n < 0 || (size_t)n >= sizeof(generated) || !append(out, CONFIG_LIMIT + 4096, &used, generated, (size_t)n)) goto done;
        }
        pos = next;
    }
    if (used && out[used-1] != '\n' && !append(out, CONFIG_LIMIT + 4096, &used, "\n", 1)) goto done;
    if (!(seen & 1)) {
        int n = snprintf(generated, sizeof(generated), "\n[display]\nrenderer = \"%s\"\naspect_mode = \"%s\"\ncrt_mode = \"%s\"\ncrt_shader = %s\nfullscreen = %s\nvsync = %s\n", renderer, aspect, crt, strcmp(crt,"none") ? "true" : "false", gog_cfg_get_bool(cfg,"fullscreen",true) ? "true" : "false", gog_cfg_get_bool(cfg,"vsync",true) ? "true" : "false");
        if (n < 0 || (size_t)n >= sizeof(generated) || !append(out, CONFIG_LIMIT + 4096, &used, generated, (size_t)n)) goto done;
    }
    if (!(seen & 2)) {
        int n = snprintf(generated, sizeof(generated), "\n[gameplay]\nsmart_ai = %s\nvanilla_rules = %s\n", gog_cfg_get_bool(cfg,"smart_ai",true) ? "true" : "false", gog_cfg_get_bool(cfg,"vanilla_rules",false) ? "true" : "false");
        if (n < 0 || (size_t)n >= sizeof(generated) || !append(out, CONFIG_LIMIT + 4096, &used, generated, (size_t)n)) goto done;
    }
    ok = gog_write_file_atomic(path, out, used);
done:
    free(in); free(out);
    if (!ok && err && err_cap) snprintf(err, err_cap, "Could not update options.toml");
    return ok;
}

static size_t launch_args(const char *prefix, const char *exe, const char *data, const char *secondary,
                          const GogLauncherConfig *cfg, char *buf, size_t cap, const char **out, size_t max)
{
    char user[GOG_MAX_PATH]; size_t used = 0, count = 0;
    const char *args[7]; size_t n = 0; (void)secondary;
    if (!gog_path_join(user, sizeof(user), prefix, "user")) return 0;
    args[n++] = exe; args[n++] = "--data-dir"; args[n++] = data; args[n++] = "--user-dir"; args[n++] = user;
    if (gog_cfg_get_bool(cfg, "smart_ai", true)) args[n++] = "--smart-ai";
    if (gog_cfg_get_bool(cfg, "vanilla_rules", false)) args[n++] = "--vanilla-rules";
    if (max <= n) return 0;
    for (size_t i = 0; i < n; ++i) {
        size_t len = strlen(args[i]) + 1;
        if (len > cap - used) return 0;
        out[count++] = buf + used; memcpy(buf + used, args[i], len); used += len;
    }
    out[count] = NULL; return count;
}

static const GogPortSpec spec = {
    .port_id = "aow-port", .display_name = "Age of Wonders Native Port", .version = "1.0.1",
    .engine_exe_name = "aow-port", .setup_exe_name = "aow-setup-wizard",
    .website_url = "https://goodoldgames.dev/en/page/age-of-wonders", .repo_url = "https://github.com/kolim4801/aow-port",
    .disclaimer = "Clean-room GPL-3.0-or-later implementation; no copyrighted game assets are included. Requires your own GOG copy of Age of Wonders (1999) v1.36.0053. Not affiliated with Triumph Studios or GOG.",
    .default_win_dir = "AoWPort", .default_unix_dir = "aow-port", .source_label = "Age of Wonders data",
    .source_hint = "Select your GOG Age of Wonders installation.", .gog_ids = ids, .folder_hints = hints,
    .gog_exe_prefixes = prefixes, .options = options, .option_count = sizeof(options)/sizeof(options[0]),
    .resolve_data_dir = resolve, .write_native_config = config, .build_launch_argv = launch_args
};
int main(int argc, char **argv) { return gogsetup_run_main(&spec, argc, argv); }
