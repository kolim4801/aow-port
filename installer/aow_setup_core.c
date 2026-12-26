/* SPDX-License-Identifier: GPL-3.0-or-later */
#if defined(__linux__) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "aow_setup.h"
#include "platform/aow_platform.h"

#if defined(__linux__)
#include <unistd.h>
#endif
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif
#if defined(_WIN32)
#include <windows.h>
#endif

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

const char *aow_setup_status_name(aow_setup_status_t st)
{
    static const char *const names[] = {"ok", "invalid argument", "I/O error", "manifest error",
        "installer hash mismatch", "soundtrack hash mismatch", "verification failed",
        "unsafe path", "extraction failed", "overlapping paths"};
    return (unsigned)st < sizeof names / sizeof *names ? names[st] : "unknown";
}

char *aow_setup_default_data_dir(const char *user_dir) { return user_dir ? aow_path_join(user_dir, "data") : NULL; }
const char *aow_setup_default_manifest_path(const char *argv0)
{
    if (aow_path_exists("manifests/aow_v1.36.sha256.txt")) return "manifests/aow_v1.36.sha256.txt";
    char exe[1024] = {0};
    bool have_exe = false;
#if defined(__linux__)
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n > 0 && (size_t)n < sizeof exe) { exe[n] = '\0'; have_exe = true; }
#elif defined(__APPLE__)
    uint32_t sz = (uint32_t)sizeof exe;
    if (_NSGetExecutablePath(exe, &sz) == 0) have_exe = true;
#elif defined(_WIN32)
    DWORD n = GetModuleFileNameA(NULL, exe, (DWORD)sizeof exe);
    if (n > 0 && n < sizeof exe) { exe[n] = '\0'; have_exe = true; }
#endif
    if (!have_exe && argv0 && strpbrk(argv0, "/\\") && strlen(argv0) < sizeof exe) {
        strcpy(exe, argv0);
        have_exe = true;
    }
    if (have_exe) {
        char *slash = strrchr(exe, '/');
        char *backslash = strrchr(exe, '\\');
        if (backslash && (!slash || backslash > slash)) slash = backslash;
        if (slash) {
            *slash = '\0';
            static char resolved[1024];
            int len = snprintf(resolved, sizeof resolved,
                "%s/../share/aow-port/manifests/aow_v1.36.sha256.txt", exe);
            if (len > 0 && (size_t)len < sizeof resolved && aow_path_exists(resolved)) return resolved;
            len = snprintf(resolved, sizeof resolved,
                "%s/manifests/aow_v1.36.sha256.txt", exe);
            if (len > 0 && (size_t)len < sizeof resolved && aow_path_exists(resolved)) return resolved;
        }
    }
    return "manifests/aow_v1.36.sha256.txt";
}
char *aow_setup_receipt_path(const char *user_dir) { return user_dir ? aow_path_join(user_dir, "install_receipt.toml") : NULL; }

static void add_source(char (*out)[1024], size_t max, size_t *count, const char *path)
{
    if (!path || !*path || !aow_path_exists(path) || strlen(path) >= 1024) return;
    for (size_t i = 0; i < *count; ++i) if (!strcmp(out[i], path)) return;
    if (*count < max) { strcpy(out[*count], path); ++*count; }
}

size_t aow_setup_detect_sources(char (*out_paths)[1024], size_t max_paths)
{
    size_t count = 0;
    const char *home = getenv("HOME");
    static const char *const candidates[] = {".local/share/aow-port/data", "GOG Games/Age of Wonders",
        ".wine/drive_c/GOG Games/Age of Wonders", ".wine/drive_c/Program Files (x86)/GOG Galaxy/Games/Age of Wonders"};
    if (!out_paths) return 0;
    add_source(out_paths, max_paths, &count, getenv("AOW_DATA_DIR"));
    if (home) for (size_t i = 0; i < sizeof candidates / sizeof *candidates; ++i) {
        char *p = aow_path_join(home, candidates[i]);
        add_source(out_paths, max_paths, &count, p); aow_free(p);
    }
    add_source(out_paths, max_paths, &count, "./setup_age_of_wonders_1.36.0053_(22161).exe");
    add_source(out_paths, max_paths, &count, "./Age of Wonders");
    return count;
}

void aow_setup_receipt_free(aow_setup_receipt_t *r)
{
    if (!r) return;
    aow_free(r->data_dir); aow_free(r->manifest_path); aow_free(r->manifest_header);
    aow_free(r->soundtrack_path); aow_free(r->installed_utc); *r = (aow_setup_receipt_t){0};
}

static bool toml_string(FILE *f, const char *key, const char *s)
{
    if (fprintf(f, "%s = \"", key) < 0) return false;
    for (const unsigned char *p = (const unsigned char *)(s ? s : ""); *p; ++p) {
        if (*p == '"' || *p == '\\') { if (fputc('\\', f) == EOF) return false; }
        if (*p < 32 || *p == 127) { if (fprintf(f, "\\u%04x", *p) < 0) return false; }
        else if (fputc(*p, f) == EOF) return false;
    }
    return fputs("\"\n", f) >= 0;
}

static bool write_receipt(FILE *f, void *data)
{
    const aow_setup_receipt_t *r = data;
    return fprintf(f, "schema_version = %u\n", r->schema_version) >= 0 &&
        toml_string(f, "data_dir", r->data_dir) && toml_string(f, "manifest_path", r->manifest_path) &&
        toml_string(f, "manifest_header", r->manifest_header) &&
        fprintf(f, "source_kind = %u\nverified_files = %zu\ntotal_files = %zu\nsoundtrack_installed = %s\n",
                (unsigned)r->source_kind, r->verified_files, r->total_files, r->soundtrack_installed ? "true" : "false") >= 0 &&
        toml_string(f, "soundtrack_path", r->soundtrack_path) && toml_string(f, "installed_utc", r->installed_utc);
}

bool aow_setup_receipt_save(const char *path, const aow_setup_receipt_t *r)
{
    if (!path || !*path || !r) return false;
    char *parent = aow_strdup(path); if (!parent) return false;
    char *slash = strrchr(parent, '/');
    if (slash) { if (slash == parent) slash[1] = 0; else *slash = 0; }
    else strcpy(parent, ".");
    bool ok = aow_mkdir_p(parent) && aow_setup_atomic_write(path, write_receipt, (void *)r);
    aow_free(parent); return ok;
}

static char *trim(char *s)
{
    while (isspace((unsigned char)*s)) ++s;
    size_t n = strlen(s); while (n && isspace((unsigned char)s[n - 1])) s[--n] = 0;
    return s;
}

static char *parse_string(const char *s)
{
    char quote = *s++; if (quote != '"' && quote != '\'') return NULL;
    char *out = aow_malloc(strlen(s) + 1), *p = out; if (!out) return NULL;
    while (*s && *s != quote) {
        unsigned char c = (unsigned char)*s++;
        if (quote == '"' && c == '\\') {
            c = (unsigned char)*s++;
            if (c == 'n') c = '\n'; else if (c == 'r') c = '\r'; else if (c == 't') c = '\t';
            else if (c == 'u') {
                unsigned v = 0; for (int i = 0; i < 4; ++i) {
                    unsigned char h = (unsigned char)*s++; if (!isxdigit(h)) { aow_free(out); return NULL; }
                    v = v * 16 + (unsigned)(isdigit(h) ? h - '0' : tolower(h) - 'a' + 10);
                }
                if (!v || v > 127) { aow_free(out); return NULL; } c = (unsigned char)v;
            } else if (c != '"' && c != '\\') { aow_free(out); return NULL; }
        }
        if (!c) { aow_free(out); return NULL; } *p++ = (char)c;
    }
    if (*s++ != quote || (*trim((char *)s) && *trim((char *)s) != '#')) { aow_free(out); return NULL; }
    *p = 0; return out;
}

static bool number_value(const char *s, size_t *out)
{
    if (!isdigit((unsigned char)*s)) return false;
    errno = 0; char *end; unsigned long long v = strtoull(s, &end, 10);
    end = trim(end); if (errno || (*end && *end != '#') || v > SIZE_MAX) return false;
    *out = (size_t)v; return true;
}

bool aow_setup_receipt_load(const char *path, aow_setup_receipt_t *out)
{
    uint8_t *bytes; size_t len; bool ok = true;
    if (!out) return false;
    *out = (aow_setup_receipt_t){0};
    if (!path || !aow_file_read_all(path, 1024 * 1024, &bytes, &len)) return false;
    if (memchr(bytes, 0, len)) { aow_free(bytes); return false; }
    char *line = (char *)bytes;
    while (line && *line && ok) {
        char *next = strchr(line, '\n'); if (next) *next++ = 0;
        char *s = trim(line), *eq = strchr(s, '=');
        if (*s && *s != '#' && *s != '[') {
            if (!eq) { ok = false; break; } *eq++ = 0; char *key = trim(s), *value = trim(eq);
            char **field = NULL; size_t n = 0;
            if (!strcmp(key, "data_dir")) field = &out->data_dir;
            else if (!strcmp(key, "manifest_path")) field = &out->manifest_path;
            else if (!strcmp(key, "manifest_header")) field = &out->manifest_header;
            else if (!strcmp(key, "soundtrack_path")) field = &out->soundtrack_path;
            else if (!strcmp(key, "installed_utc")) field = &out->installed_utc;
            if (field) { char *v = parse_string(value); if (!v) ok = false; else { aow_free(*field); *field = v; } }
            else if (!strcmp(key, "soundtrack_installed")) {
                if (!strcmp(value, "true")) out->soundtrack_installed = true;
                else if (!strcmp(value, "false")) out->soundtrack_installed = false; else ok = false;
            } else if (!strcmp(key, "schema_version") || !strcmp(key, "source_kind") ||
                       !strcmp(key, "verified_files") || !strcmp(key, "total_files")) {
                if (!number_value(value, &n)) ok = false;
                else if (!strcmp(key, "schema_version")) { if (n > UINT_MAX) ok = false; else out->schema_version = (unsigned)n; }
                else if (!strcmp(key, "source_kind")) { if (n > AOW_SETUP_SOURCE_EXISTING_DIR) ok = false; else out->source_kind = (aow_setup_source_kind_t)n; }
                else if (!strcmp(key, "verified_files")) out->verified_files = n; else out->total_files = n;
            }
        }
        line = next;
    }
    aow_free(bytes); if (!ok) aow_setup_receipt_free(out); return ok;
}

static bool verify_tree(const aow_manifest_t *m, const char *path, aow_setup_result_t *r)
{
    if (!aow_setup_validate_tree(path, r->error_msg, sizeof r->error_msg)) { r->status = AOW_SETUP_ERR_UNSAFE_PATH; return false; }
    if (!aow_manifest_verify_dir(m, path, NULL, NULL, &r->manifest_report)) { r->status = AOW_SETUP_ERR_VERIFY_FAILED; return false; }
    return true;
}

static bool hash_matches(const char *path, const aow_sha256_digest_t *expected)
{
    aow_sha256_digest_t actual;
    return aow_sha256_file(path, &actual) && aow_sha256_equal(&actual, expected);
}

aow_setup_status_t aow_setup_run(const aow_setup_request_t *req, aow_setup_progress_fn cb,
                                 void *userdata, aow_setup_result_t *out_res)
{
    aow_manifest_t m = {0}; char *app = NULL, *sound = NULL, *receipt = NULL;
    const char *final = NULL; aow_setup_result_t local = {0};
    aow_setup_result_t *r = out_res ? out_res : &local; *r = (aow_setup_result_t){0};
    if (!req || !out_res || !req->source_path || !*req->source_path || !req->manifest_path ||
        !*req->manifest_path || (!req->verify_only && (!req->user_dir || !*req->user_dir))) {
        r->status = AOW_SETUP_ERR_INVALID_ARG; goto done;
    }
    if (!aow_manifest_load(req->manifest_path, &m) || !m.entry_count) { r->status = AOW_SETUP_ERR_MANIFEST; goto done; }
    enum aow_setup_path_kind kind = aow_setup_inspect_path(req->source_path);
    if (kind == SETUP_PATH_LINK) { r->status = AOW_SETUP_ERR_UNSAFE_PATH; goto done; }
    r->used_source_kind = req->source_kind;
    if (r->used_source_kind == AOW_SETUP_SOURCE_AUTO)
        r->used_source_kind = kind == SETUP_PATH_FILE ? AOW_SETUP_SOURCE_GOG_EXE : AOW_SETUP_SOURCE_EXISTING_DIR;
    if ((r->used_source_kind == AOW_SETUP_SOURCE_GOG_EXE && kind != SETUP_PATH_FILE) ||
        (r->used_source_kind == AOW_SETUP_SOURCE_EXISTING_DIR && kind != SETUP_PATH_DIR) ||
        (r->used_source_kind != AOW_SETUP_SOURCE_GOG_EXE && r->used_source_kind != AOW_SETUP_SOURCE_EXISTING_DIR)) {
        r->status = AOW_SETUP_ERR_INVALID_ARG; goto done;
    }
    final = req->source_path;
    if (r->used_source_kind == AOW_SETUP_SOURCE_GOG_EXE) {
        aow_file_info_t info;
        if (!aow_file_stat(req->source_path, &info) || (m.installer_size && info.size != m.installer_size) ||
            (m.has_installer_sha256 && !hash_matches(req->source_path, &m.installer_sha256))) {
            r->status = AOW_SETUP_ERR_INSTALLER_HASH; goto done;
        }
        if (!aow_setup_make_staging_dir(req->staging_parent, req->dest_dir, r->staging_path, sizeof r->staging_path)) { r->status = AOW_SETUP_ERR_IO; goto done; }
        const char *args[] = {req->innoextract_bin && *req->innoextract_bin ? req->innoextract_bin : "innoextract",
                              "--silent", "--output-dir", r->staging_path, req->source_path, NULL};
        int code = -1; if (cb) cb("extract", req->source_path, 0, userdata);
        if (aow_setup_spawn_process(args, true, &code, r->error_msg, sizeof r->error_msg) != 0 || code != 0) { r->status = AOW_SETUP_ERR_EXTRACT_FAILED; goto done; }
        app = aow_path_join(r->staging_path, "app"); if (!app) { r->status = AOW_SETUP_ERR_IO; goto done; }
        final = aow_setup_inspect_path(app) == SETUP_PATH_DIR ? app : r->staging_path;
        if (!verify_tree(&m, final, r)) goto done;
        if (!req->verify_only) {
            if (!req->dest_dir || !*req->dest_dir) { r->status = AOW_SETUP_ERR_INVALID_ARG; goto done; }
            if (!aow_setup_copy_tree_safe(final, req->dest_dir, cb, userdata, r->error_msg, sizeof r->error_msg)) { r->status = AOW_SETUP_ERR_IO; goto done; }
            final = req->dest_dir; if (!verify_tree(&m, final, r)) goto done;
        }
    } else {
        if (!verify_tree(&m, final, r)) goto done;
        if (!req->verify_only && !req->register_only && req->dest_dir && *req->dest_dir && !aow_setup_same_file(final, req->dest_dir)) {
            if (aow_setup_paths_overlap(final, req->dest_dir)) { r->status = AOW_SETUP_ERR_OVERLAP; goto done; }
            if (!aow_setup_copy_tree_safe(final, req->dest_dir, cb, userdata, r->error_msg, sizeof r->error_msg)) { r->status = AOW_SETUP_ERR_IO; goto done; }
            final = req->dest_dir; if (!verify_tree(&m, final, r)) goto done;
        }
    }
    if (req->soundtrack_path && *req->soundtrack_path) {
        if (aow_setup_inspect_path(req->soundtrack_path) == SETUP_PATH_LINK) { r->status = AOW_SETUP_ERR_UNSAFE_PATH; goto done; }
        const aow_manifest_extra_t *extra = NULL;
        for (size_t i = 0; i < m.extra_count; ++i)
            if (!strcmp(m.extras[i].key, "Extras-Soundtrack-SHA256") || !strcmp(m.extras[i].name, "AoW_Soundtrack.zip")) { extra = &m.extras[i]; break; }
        if (!extra || !hash_matches(req->soundtrack_path, &extra->sha256)) { r->status = AOW_SETUP_ERR_SOUNDTRACK_HASH; goto done; }
        if (!req->verify_only) {
            char *dir = aow_path_join(final, "Extras"); sound = dir ? aow_path_join(dir, "AoW_Soundtrack.zip") : NULL;
            if (!dir || !sound || !aow_mkdir_p(dir) || (!aow_setup_same_file(req->soundtrack_path, sound) &&
                !aow_setup_copy_file_safe(req->soundtrack_path, sound, r->error_msg, sizeof r->error_msg))) { aow_free(dir); r->status = AOW_SETUP_ERR_IO; goto done; }
            aow_free(dir); r->soundtrack_installed = true;
        }
    }
    if (!req->verify_only) {
        time_t now = time(NULL); struct tm *utc = gmtime(&now); char timestamp[32];
        receipt = aow_setup_receipt_path(req->user_dir);
        if (!receipt || !utc || !strftime(timestamp, sizeof timestamp, "%Y-%m-%dT%H:%M:%SZ", utc) || strlen(receipt) >= sizeof r->receipt_path) { r->status = AOW_SETUP_ERR_IO; goto done; }
        aow_setup_receipt_t data = {1, (char *)final, (char *)req->manifest_path, m.header_line, r->used_source_kind,
            r->manifest_report.matched, r->manifest_report.total, r->soundtrack_installed, sound, timestamp};
        if (!aow_setup_receipt_save(receipt, &data)) { r->status = AOW_SETUP_ERR_IO; goto done; }
        strcpy(r->receipt_path, receipt);
    }
done:
    if (*r->staging_path) { (void)aow_setup_remove_tree_safe(r->staging_path); r->staging_cleaned = !aow_path_exists(r->staging_path); }
    aow_free(app); aow_free(sound); aow_free(receipt); aow_manifest_free(&m); return r->status;
}

static void free_mod(aow_setup_mod_entry_t *m)
{
    aow_free(m->dir_name); aow_free(m->id); aow_free(m->title); aow_free(m->version);
    aow_free(m->author); aow_free(m->description);
}
void aow_setup_mod_list_free(aow_setup_mod_list_t *list)
{
    if (!list) return;
    for (size_t i = 0; i < list->count; ++i) free_mod(&list->items[i]);
    aow_free(list->items); *list = (aow_setup_mod_list_t){0};
}

static void mod_metadata(aow_setup_mod_entry_t *m, char *text)
{
    char *line = text;
    while (line && *line) {
        char *next = strchr(line, '\n'); if (next) *next++ = 0;
        char *s = trim(line), *eq = strchr(s, '=');
        if (*s != '#' && *s != '[' && eq) {
            *eq++ = 0; char *key = trim(s), *value = trim(eq); char **field = NULL;
            if (!strcmp(key, "id")) field = &m->id;
            else if (!strcmp(key, "name") || !strcmp(key, "title")) field = &m->title;
            else if (!strcmp(key, "version")) field = &m->version;
            else if (!strcmp(key, "author")) field = &m->author;
            else if (!strcmp(key, "description")) field = &m->description;
            if (field) { char *v = parse_string(value); if (v) { aow_free(*field); *field = v; } }
            else if (!strcmp(key, "layer")) { size_t n; if (number_value(value, &n) && n <= 99) m->layer_hint = (int)n; }
        }
        line = next;
    }
}

static int mod_compare(const void *a, const void *b)
{
    const aow_setup_mod_entry_t *x = a, *y = b;
    if (x->enabled != y->enabled) return x->enabled ? -1 : 1;
    if (x->enabled && x->enabled_order != y->enabled_order) return x->enabled_order < y->enabled_order ? -1 : 1;
    if (x->layer_hint != y->layer_hint) return x->layer_hint < y->layer_hint ? -1 : 1;
    return strcmp(x->dir_name, y->dir_name);
}

bool aow_setup_discover_mods(const char *mods_dir, const aow_options_t *opts, aow_setup_mod_list_t *out)
{
    aow_dir_list_t dirs = {0};
    if (!out) return false;
    *out = (aow_setup_mod_list_t){0};
    if (!mods_dir || !aow_dir_list(mods_dir, &dirs)) return false;
    for (size_t i = 0; i < dirs.count; ++i) {
        const char *name = dirs.items[i].name; size_t n = strlen(name);
        if (*name == '.') continue;
        char *path = aow_path_join(mods_dir, name); if (!path) goto fail;
        enum aow_setup_path_kind kind = aow_setup_inspect_path(path);
        bool zip = kind == SETUP_PATH_FILE && ((n >= 4 && !strcmp(name + n - 4, ".zip")) || (n >= 7 && !strcmp(name + n - 7, ".aowmod")));
        if (kind != SETUP_PATH_DIR && !zip) { aow_free(path); continue; }
        if (out->count == SIZE_MAX / sizeof *out->items) { aow_free(path); goto fail; }
        aow_setup_mod_entry_t *items = aow_realloc(out->items, (out->count + 1) * sizeof *items);
        if (!items) { aow_free(path); goto fail; }
        out->items = items; aow_setup_mod_entry_t *m = &items[out->count++]; *m = (aow_setup_mod_entry_t){0};
        m->dir_name = aow_strdup(name); m->is_zip = zip; m->layer_hint = 50;
        if (!m->dir_name) { aow_free(path); goto fail; }
        if (n >= 3 && isdigit((unsigned char)name[0]) && isdigit((unsigned char)name[1]) && name[2] == '_') m->layer_hint = (name[0] - '0') * 10 + name[1] - '0';
        uint8_t *data = NULL; size_t size = 0;
        if (zip) { aow_zip_t *z = aow_zip_open_file(path); if (z) { (void)aow_zip_read_entry(z, "mod.toml", 1024 * 1024, &data, &size); aow_zip_close(z); } }
        else { char *meta = aow_path_join(path, "mod.toml"); if (meta && aow_setup_inspect_path(meta) == SETUP_PATH_FILE) (void)aow_file_read_all(meta, 1024 * 1024, &data, &size); aow_free(meta); }
        if (data && !memchr(data, 0, size)) mod_metadata(m, (char *)data);
        aow_free(data); aow_free(path);
        if (opts) for (size_t j = 0; j < opts->mods.count && j < AOW_OPTIONS_MAX_MODS; ++j)
            if (opts->mods.enabled[j] && !strcmp(opts->mods.enabled[j], name)) { m->enabled = true; m->enabled_order = j; break; }
    }
    aow_dir_list_free(&dirs); qsort(out->items, out->count, sizeof *out->items, mod_compare); return true;
fail:
    aow_dir_list_free(&dirs); aow_setup_mod_list_free(out); return false;
}

bool aow_setup_mod_move(aow_setup_mod_list_t *list, size_t index, int delta)
{
    if (!list || index >= list->count || !delta) return false;
    size_t target;
    if (delta < 0) { size_t d = (size_t)(-(delta + 1)) + 1; if (d > index) return false; target = index - d; }
    else { if ((size_t)delta >= list->count - index) return false; target = index + (size_t)delta; }
    if (list->items[index].enabled != list->items[target].enabled) return false;
    aow_setup_mod_entry_t item = list->items[index];
    if (target < index) memmove(&list->items[target + 1], &list->items[target], (index - target) * sizeof item);
    else memmove(&list->items[index], &list->items[index + 1], (target - index) * sizeof item);
    list->items[target] = item;
    for (size_t i = 0; i < list->count; ++i) if (list->items[i].enabled) list->items[i].enabled_order = i;
    return true;
}

bool aow_setup_apply_mods_to_options(const aow_setup_mod_list_t *list, aow_options_t *opts)
{
    char *names[AOW_OPTIONS_MAX_MODS] = {0}; size_t count = 0;
    if (!list || !opts) return false;
    for (size_t i = 0; i < list->count; ++i) if (list->items[i].enabled) {
        if (count == AOW_OPTIONS_MAX_MODS || !list->items[i].dir_name || !(names[count] = aow_strdup(list->items[i].dir_name))) {
            for (size_t j = 0; j < count; ++j) aow_free(names[j]);
            return false;
        }
        ++count;
    }
    for (size_t i = 0; i < opts->mods.count && i < AOW_OPTIONS_MAX_MODS; ++i) aow_free(opts->mods.enabled[i]);
    memset(opts->mods.enabled, 0, sizeof opts->mods.enabled); memcpy(opts->mods.enabled, names, count * sizeof *names); opts->mods.count = count; return true;
}

bool aow_setup_compute_mod_save_path(const char *user_dir, const aow_options_t *opts, char *out_rel, size_t out_cap)
{
    if (!user_dir || !opts || !out_rel || !out_cap || opts->mods.count > AOW_OPTIONS_MAX_MODS) return false;
    char *dir = aow_mods_dir(user_dir); aow_vfs_t *vfs = aow_vfs_create(); bool ok = dir && vfs;
    for (size_t i = 0; ok && i < opts->mods.count; ++i) {
        const char *name = opts->mods.enabled[i];
        if (!name || !aow_setup_validate_relpath(name) || strchr(name, '/') || strchr(name, '\\')) { ok = false; break; }
        char *path = aow_path_join(dir, name);
        ok = path && aow_setup_inspect_path(path) != SETUP_PATH_LINK && aow_vfs_mount_auto(vfs, (unsigned)i + 1, name, path);
        aow_free(path);
    }
    char *rel = ok ? aow_vfs_mod_save_relpath(vfs) : NULL;
    ok = rel && strlen(rel) < out_cap; if (ok) strcpy(out_rel, rel);
    aow_free(rel); aow_free(dir); aow_vfs_destroy(vfs); return ok;
}

void aow_setup_free_argv(char **argv, size_t count)
{
    if (!argv) return;
    for (size_t i = 0; i < count; ++i) { aow_free(argv[i]); argv[i] = NULL; }
}
size_t aow_setup_build_launch_argv(const aow_launch_config_t *cfg, char **argv_out, size_t max_argv)
{
    if (!cfg || !argv_out || !cfg->game_bin || !*cfg->game_bin || !max_argv) return 0;
    const char *args[10]; size_t n = 0, made = 0; args[n++] = cfg->game_bin;
    if (cfg->data_dir && *cfg->data_dir) { args[n++] = "--data-dir"; args[n++] = cfg->data_dir; }
    if (cfg->user_dir && *cfg->user_dir) { args[n++] = "--user-dir"; args[n++] = cfg->user_dir; }
    if (cfg->editor) args[n++] = "--editor";
    if (cfg->options && cfg->options->gameplay.vanilla_rules) args[n++] = "--vanilla-rules";
    if (cfg->options && cfg->options->gameplay.smart_ai) args[n++] = "--smart-ai";
    if (n >= max_argv) { argv_out[0] = NULL; return 0; }
    for (; made < n; ++made) if (!(argv_out[made] = aow_strdup(args[made]))) { aow_setup_free_argv(argv_out, made); argv_out[0] = NULL; return 0; }
    argv_out[n] = NULL; return n;
}
char *aow_setup_format_command(const char *const *argv)
{
    if (!argv) return NULL;
    size_t len = 1;
    for (size_t i = 0; argv[i]; ++i) {
        if (len > SIZE_MAX - 4) return NULL;
        len += 3;
        for (const char *p = argv[i]; *p; ++p) { size_t add = *p == '\'' ? 4 : 1; if (len > SIZE_MAX - add) return NULL; len += add; }
    }
    char *out = aow_malloc(len), *q = out; if (!out) return NULL;
    for (size_t i = 0; argv[i]; ++i) {
        if (i) *q++ = ' ';
        *q++ = '\'';
        for (const char *p = argv[i]; *p; ++p) { if (*p == '\'') { memcpy(q, "'\\''", 4); q += 4; } else *q++ = *p; }
        *q++ = '\'';
    }
    *q = 0; return out;
}

/* Original, hand-drawn 5-by-7 glyphs in an 8-by-8 cell; high bit is left. */
const uint8_t *aow_setup_font8x8_glyph(unsigned char ch)
{
    static const uint8_t glyphs[95][8] = {
        {0,0,0,0,0,0,0,0}, {0x20,0x20,0x20,0x20,0x20,0,0x20,0},
        {0x50,0x50,0x50,0,0,0,0,0}, {0x50,0x50,0xf8,0x50,0xf8,0x50,0x50,0},
        {0x20,0x78,0xa0,0x70,0x28,0xf0,0x20,0}, {0xc0,0xc8,0x10,0x20,0x40,0x98,0x18,0},
        {0x40,0xa0,0xa0,0x40,0xa8,0x90,0x68,0}, {0x20,0x20,0x40,0,0,0,0,0},
        {0x10,0x20,0x40,0x40,0x40,0x20,0x10,0}, {0x40,0x20,0x10,0x10,0x10,0x20,0x40,0},
        {0,0x20,0xa8,0x70,0xa8,0x20,0,0}, {0,0x20,0x20,0xf8,0x20,0x20,0,0},
        {0,0,0,0,0,0x20,0x20,0x40}, {0,0,0,0xf8,0,0,0,0},
        {0,0,0,0,0,0,0x20,0}, {0x08,0x10,0x10,0x20,0x40,0x40,0x80,0},
        {0x70,0x88,0x98,0xa8,0xc8,0x88,0x70,0}, {0x20,0x60,0x20,0x20,0x20,0x20,0x70,0},
        {0x70,0x88,0x08,0x10,0x20,0x40,0xf8,0}, {0xf0,0x08,0x08,0x70,0x08,0x08,0xf0,0},
        {0x10,0x30,0x50,0x90,0xf8,0x10,0x10,0}, {0xf8,0x80,0xf0,0x08,0x08,0x88,0x70,0},
        {0x30,0x40,0x80,0xf0,0x88,0x88,0x70,0}, {0xf8,0x08,0x10,0x20,0x40,0x40,0x40,0},
        {0x70,0x88,0x88,0x70,0x88,0x88,0x70,0}, {0x70,0x88,0x88,0x78,0x08,0x10,0x60,0},
        {0,0,0x20,0,0,0x20,0,0}, {0,0,0x20,0,0,0x20,0x20,0x40},
        {0x10,0x20,0x40,0x80,0x40,0x20,0x10,0}, {0,0,0xf8,0,0xf8,0,0,0},
        {0x40,0x20,0x10,0x08,0x10,0x20,0x40,0}, {0x70,0x88,0x08,0x10,0x20,0,0x20,0},
        {0x70,0x88,0xb8,0xa8,0xb8,0x80,0x78,0},
        {0x70,0x88,0x88,0xf8,0x88,0x88,0x88,0}, {0xf0,0x88,0x88,0xf0,0x88,0x88,0xf0,0},
        {0x70,0x88,0x80,0x80,0x80,0x88,0x70,0}, {0xf0,0x88,0x88,0x88,0x88,0x88,0xf0,0},
        {0xf8,0x80,0x80,0xf0,0x80,0x80,0xf8,0}, {0xf8,0x80,0x80,0xf0,0x80,0x80,0x80,0},
        {0x78,0x80,0x80,0xb8,0x88,0x88,0x78,0}, {0x88,0x88,0x88,0xf8,0x88,0x88,0x88,0},
        {0x70,0x20,0x20,0x20,0x20,0x20,0x70,0}, {0x38,0x10,0x10,0x10,0x10,0x90,0x60,0},
        {0x88,0x90,0xa0,0xc0,0xa0,0x90,0x88,0}, {0x80,0x80,0x80,0x80,0x80,0x80,0xf8,0},
        {0x88,0xd8,0xa8,0xa8,0x88,0x88,0x88,0}, {0x88,0xc8,0xa8,0x98,0x88,0x88,0x88,0},
        {0x70,0x88,0x88,0x88,0x88,0x88,0x70,0}, {0xf0,0x88,0x88,0xf0,0x80,0x80,0x80,0},
        {0x70,0x88,0x88,0x88,0xa8,0x90,0x68,0}, {0xf0,0x88,0x88,0xf0,0xa0,0x90,0x88,0},
        {0x78,0x80,0x80,0x70,0x08,0x08,0xf0,0}, {0xf8,0x20,0x20,0x20,0x20,0x20,0x20,0},
        {0x88,0x88,0x88,0x88,0x88,0x88,0x70,0}, {0x88,0x88,0x88,0x88,0x88,0x50,0x20,0},
        {0x88,0x88,0x88,0xa8,0xa8,0xd8,0x88,0}, {0x88,0x88,0x50,0x20,0x50,0x88,0x88,0},
        {0x88,0x88,0x50,0x20,0x20,0x20,0x20,0}, {0xf8,0x08,0x10,0x20,0x40,0x80,0xf8,0},
        {0x70,0x40,0x40,0x40,0x40,0x40,0x70,0}, {0x80,0x40,0x40,0x20,0x10,0x10,0x08,0},
        {0x70,0x10,0x10,0x10,0x10,0x10,0x70,0}, {0x20,0x50,0x88,0,0,0,0,0},
        {0,0,0,0,0,0,0,0xf8}, {0x40,0x20,0x10,0,0,0,0,0},
        {0,0,0x70,0x08,0x78,0x88,0x78,0}, {0x80,0x80,0xb0,0xc8,0x88,0x88,0xf0,0},
        {0,0,0x70,0x88,0x80,0x88,0x70,0}, {0x08,0x08,0x68,0x98,0x88,0x88,0x78,0},
        {0,0,0x70,0x88,0xf8,0x80,0x70,0}, {0x30,0x48,0x40,0xe0,0x40,0x40,0x40,0},
        {0,0x78,0x88,0x88,0x78,0x08,0x70,0}, {0x80,0x80,0xb0,0xc8,0x88,0x88,0x88,0},
        {0x20,0,0x60,0x20,0x20,0x20,0x70,0}, {0x10,0,0x30,0x10,0x10,0x90,0x60,0},
        {0x80,0x80,0x90,0xa0,0xc0,0xa0,0x90,0}, {0x60,0x20,0x20,0x20,0x20,0x20,0x70,0},
        {0,0,0xd0,0xa8,0xa8,0xa8,0xa8,0}, {0,0,0xb0,0xc8,0x88,0x88,0x88,0},
        {0,0,0x70,0x88,0x88,0x88,0x70,0}, {0,0,0xf0,0x88,0xf0,0x80,0x80,0},
        {0,0,0x78,0x88,0x78,0x08,0x08,0}, {0,0,0xb0,0xc8,0x80,0x80,0x80,0},
        {0,0,0x78,0x80,0x70,0x08,0xf0,0}, {0x40,0x40,0xe0,0x40,0x40,0x48,0x30,0},
        {0,0,0x88,0x88,0x88,0x98,0x68,0}, {0,0,0x88,0x88,0x88,0x50,0x20,0},
        {0,0,0x88,0x88,0xa8,0xa8,0x50,0}, {0,0,0x88,0x50,0x20,0x50,0x88,0},
        {0,0,0x88,0x88,0x78,0x08,0x70,0}, {0,0,0xf8,0x10,0x20,0x40,0xf8,0},
        {0x18,0x20,0x20,0x40,0x20,0x20,0x18,0}, {0x20,0x20,0x20,0,0x20,0x20,0x20,0},
        {0xc0,0x20,0x20,0x10,0x20,0x20,0xc0,0}, {0,0,0x48,0xa8,0x90,0,0,0}
    };
    static const uint8_t fallback[8] = {0xff,0x81,0x81,0x81,0x81,0x81,0x81,0xff};
    return ch >= 0x20 && ch <= 0x7e ? glyphs[ch - 0x20] : fallback;
}
