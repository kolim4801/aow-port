/* SPDX-License-Identifier: GPL-3.0-or-later */
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE 1
#endif
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif

#include "aow_platform.h"
#include "core/aow_core.h"

#include <SDL.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#define SEP "\\"
#else
#include <dirent.h>
#include <fcntl.h>
#include <time.h>
#include <unistd.h>
#define SEP "/"
#endif

#define NS_PER_SEC UINT64_C(1000000000)

bool aow_platform_init(aow_platform_t *plat, const aow_platform_config_t *cfg)
{
    if (!plat || !cfg) return false;
    *plat = (aow_platform_t){0};
    const char *driver = getenv("SDL_VIDEODRIVER");
    const Uint32 common = SDL_INIT_EVENTS | SDL_INIT_TIMER;
    SDL_SetMainReady();
    if (!cfg->headless && !(driver && SDL_strcasecmp(driver, "dummy") == 0)) {
        if (SDL_Init(common | SDL_INIT_VIDEO) == 0) {
            plat->sdl_subsystems = common | SDL_INIT_VIDEO;
            Uint32 flags = cfg->fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0;
            int w = cfg->width && cfg->width <= INT_MAX ? (int)cfg->width : 1280;
            int h = cfg->height && cfg->height <= INT_MAX ? (int)cfg->height : 720;
            plat->window = SDL_CreateWindow(cfg->window_title ? cfg->window_title : "aow-port",
                                            SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                            w, h, flags);
            if (plat->window) {
                Uint32 sync = cfg->vsync ? SDL_RENDERER_PRESENTVSYNC : 0;
                plat->renderer = SDL_CreateRenderer(plat->window, -1, sync);
                if (!plat->renderer && sync)
                    plat->renderer = SDL_CreateRenderer(plat->window, -1, 0);
                if (plat->renderer) {
                    plat->initialized = true;
                    return true;
                }
            }
        }
        aow_logf(AOW_LOG_WARN, "platform", "SDL video unavailable, running headless: %s",
                 SDL_GetError());
        if (plat->window) SDL_DestroyWindow(plat->window);
        plat->window = NULL;
        SDL_QuitSubSystem(plat->sdl_subsystems);
        plat->sdl_subsystems = 0;
    }
    if (SDL_Init(common) != 0) {
        return false;
    }
    plat->sdl_subsystems = common;
    plat->headless = true;
    plat->initialized = true;
    return true;
}

void aow_platform_shutdown(aow_platform_t *plat)
{
    if (!plat || !plat->initialized) return;
    if (plat->renderer) SDL_DestroyRenderer(plat->renderer);
    if (plat->window) SDL_DestroyWindow(plat->window);
    SDL_QuitSubSystem(plat->sdl_subsystems);
    *plat = (aow_platform_t){0};
}

bool aow_platform_is_headless(const aow_platform_t *plat)
{
    return plat && plat->headless;
}

bool aow_tick_clock_set_hz(aow_tick_clock_t *clk, uint32_t tick_hz)
{
    if (!clk || !tick_hz) return false;
    clk->tick_hz = tick_hz;
    clk->step_ns = tick_hz > NS_PER_SEC ? 1 : NS_PER_SEC / tick_hz;
    return true;
}

bool aow_tick_clock_init(aow_tick_clock_t *clk, uint32_t tick_hz, uint64_t now_ns)
{
    if (!clk || !tick_hz) return false;
    *clk = (aow_tick_clock_t){ .max_frame_ns = 250000000ULL,
                               .last_time_ns = now_ns, .has_last_time = true };
    return aow_tick_clock_set_hz(clk, tick_hz);
}

void aow_tick_clock_add_delta_ns(aow_tick_clock_t *clk, uint64_t delta_ns)
{
    if (delta_ns > clk->max_frame_ns) delta_ns = clk->max_frame_ns;
    if (delta_ns > UINT64_MAX - clk->accumulator_ns)
        clk->accumulator_ns = UINT64_MAX;
    else
        clk->accumulator_ns += delta_ns;
}

void aow_tick_clock_advance(aow_tick_clock_t *clk, uint64_t now_ns)
{
    if (clk->has_last_time) {
        if (now_ns < clk->last_time_ns) return;
        aow_tick_clock_add_delta_ns(clk, now_ns - clk->last_time_ns);
    }
    clk->last_time_ns = now_ns;
    clk->has_last_time = true;
}

bool aow_tick_clock_consume(aow_tick_clock_t *clk)
{
    if (!clk->step_ns || clk->accumulator_ns < clk->step_ns) return false;
    clk->accumulator_ns -= clk->step_ns;
    ++clk->tick_count;
    return true;
}

double aow_tick_clock_alpha(const aow_tick_clock_t *clk)
{
    if (!clk->step_ns) return 0.0;
    return (double)(clk->accumulator_ns % clk->step_ns) / (double)clk->step_ns;
}

uint64_t aow_time_ns(void)
{
#ifdef _WIN32
    LARGE_INTEGER ticks, frequency;
    if (!QueryPerformanceFrequency(&frequency) || !QueryPerformanceCounter(&ticks))
        return 0;
    uint64_t t = (uint64_t)ticks.QuadPart, f = (uint64_t)frequency.QuadPart;
    return (t / f) * NS_PER_SEC + (t % f) * NS_PER_SEC / f;
#else
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return (uint64_t)ts.tv_sec * NS_PER_SEC + (uint64_t)ts.tv_nsec;
#endif
}

uint64_t aow_time_ms(void)
{
    return aow_time_ns() / 1000000;
}

double aow_time_sec(void)
{
    return (double)aow_time_ns() / NS_PER_SEC;
}

void aow_sleep_ms(uint32_t ms)
{
#ifdef _WIN32
    if (ms == INFINITE) {
        Sleep(ms - 1);
        ms = 1;
    }
    Sleep(ms);
#else
    struct timespec ts = { ms / 1000, (long)(ms % 1000) * 1000000L };
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR) {}
#endif
}

static bool separator(char c)
{
#ifdef _WIN32
    return c == '/' || c == '\\';
#else
    return c == '/';
#endif
}

char *aow_path_join(const char *base, const char *rel)
{
    if (!base || !rel) return NULL;
    if (!*base) return aow_strdup(rel);
    while (separator(*rel)) ++rel;
    size_t n = strlen(base), m = strlen(rel);
    if (n > SIZE_MAX - 2 || m > SIZE_MAX - n - 2) return NULL;
    char *path = aow_malloc(n + m + 2);
    if (!path) return NULL;
    memcpy(path, base, n);
    if (m && !separator(base[n - 1])
#ifdef _WIN32
        && !(n == 2 && isalpha((unsigned char)base[0]) && base[1] == ':')
#endif
       ) path[n++] = SEP[0];
    memcpy(path + n, rel, m + 1);
    return path;
}

char *aow_user_data_dir(const char *override_dir)
{
    if (override_dir && *override_dir) return aow_strdup(override_dir);
#ifdef _WIN32
    const char *base = getenv("APPDATA");
    if (base && *base) return aow_path_join(base, "aow-port");
#else
    const char *base = getenv("XDG_DATA_HOME");
    if (base && *base) return aow_path_join(base, "aow-port");
    base = getenv("HOME");
    if (base && *base) return aow_path_join(base, ".local/share/aow-port");
#endif
    return aow_strdup(".aow-port");
}

static char *subdir(const char *base, const char *folder, const char *name)
{
    char *parent = aow_path_join(base, folder);
    char *result = aow_path_join(parent, name);
    aow_free(parent);
    return result;
}

char *aow_profile_dir(const char *user_dir, const char *profile_name)
{
    if (!profile_name || !*profile_name || !strcmp(profile_name, ".") ||
        strstr(profile_name, "..") || strpbrk(profile_name, "/\\:*?\"<>|"))
        return NULL;
    size_t n = strlen(profile_name);
    if (profile_name[n - 1] == '.' || profile_name[n - 1] == ' ') return NULL;
    for (size_t i = 0; i < n; ++i)
        if ((unsigned char)profile_name[i] < 32) return NULL;
    return subdir(user_dir, "profiles", profile_name);
}

char *aow_save_dir(const char *user_dir, const char *mod_hash16)
{
    const char *alnum = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
    if (mod_hash16 && *mod_hash16 && !mod_hash16[strspn(mod_hash16, alnum)])
        return subdir(user_dir, "saves" SEP "mods", mod_hash16);
    return aow_path_join(user_dir, "saves" SEP "base");
}

char *aow_options_path(const char *user_dir)
{
    return aow_path_join(user_dir, "options.toml");
}

char *aow_mods_dir(const char *user_dir)
{
    return aow_path_join(user_dir, "Mods");
}

char *aow_screenshots_dir(const char *user_dir)
{
    return aow_path_join(user_dir, "screenshots");
}

bool aow_file_stat(const char *path, aow_file_info_t *out)
{
    if (!out) return false;
    *out = (aow_file_info_t){0};
    if (!path || !*path) return false;
#ifdef _WIN32
    struct _stat64 st;
    if (_stat64(path, &st) != 0) return false;
    out->is_dir = (st.st_mode & _S_IFMT) == _S_IFDIR;
    out->is_file = (st.st_mode & _S_IFMT) == _S_IFREG;
#else
    struct stat st;
    if (stat(path, &st) != 0) return false;
    out->is_dir = S_ISDIR(st.st_mode);
    out->is_file = S_ISREG(st.st_mode);
#endif
    out->exists = true;
    out->size = st.st_size > 0 ? (uint64_t)st.st_size : 0;
    out->mtime_sec = (int64_t)st.st_mtime;
    return true;
}

bool aow_path_exists(const char *path)
{
    aow_file_info_t info;
    return aow_file_stat(path, &info);
}

bool aow_path_is_dir(const char *path)
{
    aow_file_info_t info;
    return aow_file_stat(path, &info) && info.is_dir;
}

bool aow_path_is_file(const char *path)
{
    aow_file_info_t info;
    return aow_file_stat(path, &info) && info.is_file;
}

static bool make_dir(const char *path)
{
#ifdef _WIN32
    if (_mkdir(path) == 0) return true;
#else
    if (mkdir(path, 0755) == 0) return true;
#endif
    return errno == EEXIST && aow_path_is_dir(path);
}

bool aow_mkdir_p(const char *path)
{
    if (!path || !*path) return false;
    if (aow_path_is_dir(path)) return true;
    char *copy = aow_strdup(path);
    if (!copy) return false;
    char *p = copy;
#ifdef _WIN32
    if (p[1] == ':') p += 2;
    else if (separator(p[0]) && separator(p[1])) {
        p += 2;
        p += strcspn(p, "/\\");
        p += strspn(p, "/\\");
        p += strcspn(p, "/\\");
    }
#endif
    bool ok = true;
#ifdef _WIN32
    if (separator(copy[0]) && separator(copy[1]) && !p[strspn(p, "/\\")])
        ok = aow_path_is_dir(copy);
#endif
    while (*p && ok) {
        while (separator(*p)) ++p;
        if (!*p) break;
        while (*p && !separator(*p)) ++p;
        char saved = *p;
        *p = '\0';
        ok = make_dir(copy);
        *p = saved;
    }
    aow_free(copy);
    return ok;
}

static bool dot_entry(const char *name)
{
    return !strcmp(name, ".") || !strcmp(name, "..");
}

static int compare_entries(const void *a, const void *b)
{
    const aow_dir_entry_t *left = a, *right = b;
    return strcmp(left->name, right->name);
}

void aow_dir_list_free(aow_dir_list_t *list)
{
    if (!list) return;
    for (size_t i = 0; i < list->count; ++i) aow_free(list->items[i].name);
    aow_free(list->items);
    *list = (aow_dir_list_t){0};
}

static bool add_entry(aow_dir_list_t *list, size_t *capacity, const char *name,
                      bool is_dir, uint64_t size)
{
    if (list->count == *capacity) {
        if (*capacity > SIZE_MAX / sizeof *list->items / 2) return false;
        size_t next = *capacity ? *capacity * 2 : 16;
        void *items = aow_realloc(list->items, next * sizeof *list->items);
        if (!items) return false;
        list->items = items;
        *capacity = next;
    }
    char *copy = aow_strdup(name);
    if (!copy) return false;
    list->items[list->count++] = (aow_dir_entry_t){copy, is_dir, size};
    return true;
}

bool aow_dir_list(const char *path, aow_dir_list_t *out)
{
    if (!out) return false;
    *out = (aow_dir_list_t){0};
    if (!path || !*path) return false;
    size_t capacity = 0;
    bool ok = true;
#ifdef _WIN32
    char *pattern = aow_path_join(path, "*");
    if (!pattern) return false;
    WIN32_FIND_DATAA data;
    HANDLE handle = FindFirstFileA(pattern, &data);
    DWORD error = GetLastError();
    aow_free(pattern);
    if (handle == INVALID_HANDLE_VALUE)
        return error == ERROR_FILE_NOT_FOUND && aow_path_is_dir(path);
    do {
        if (dot_entry(data.cFileName)) continue;
        bool dir = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        uint64_t size = ((uint64_t)data.nFileSizeHigh << 32) | data.nFileSizeLow;
        ok = add_entry(out, &capacity, data.cFileName, dir, size);
    } while (ok && FindNextFileA(handle, &data));
    if (GetLastError() != ERROR_NO_MORE_FILES) ok = false;
    if (!FindClose(handle)) ok = false;
#else
    DIR *dir = opendir(path);
    if (!dir) return false;
    while (ok) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) {
            ok = errno == 0;
            break;
        }
        if (dot_entry(entry->d_name)) continue;
        struct stat st;
        ok = fstatat(dirfd(dir), entry->d_name, &st, AT_SYMLINK_NOFOLLOW) == 0 &&
             add_entry(out, &capacity, entry->d_name, S_ISDIR(st.st_mode),
                       st.st_size > 0 ? (uint64_t)st.st_size : 0);
    }
    if (closedir(dir) != 0) ok = false;
#endif
    if (!ok) aow_dir_list_free(out);
    else if (out->count > 1)
        qsort(out->items, out->count, sizeof *out->items, compare_entries);
    return ok;
}

bool aow_file_read_all(const char *path, size_t max_bytes, uint8_t **out_data,
                       size_t *out_size)
{
    if (!out_data || !out_size) return false;
    *out_data = NULL;
    *out_size = 0;
    if (!max_bytes) max_bytes = 256U * 1024U * 1024U;
    if (!path) return false;
#ifdef _WIN32
    aow_file_info_t info;
    if (!aow_file_stat(path, &info) || !info.is_file ||
        info.size > max_bytes || info.size >= SIZE_MAX) return false;
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    size_t n = (size_t)info.size;
#else
    int flags = O_RDONLY | O_NONBLOCK;
#ifdef O_CLOEXEC
    flags |= O_CLOEXEC;
#endif
    int fd = open(path, flags);
    if (fd < 0) return false;
    struct stat st;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 ||
        (uintmax_t)st.st_size > max_bytes || (uintmax_t)st.st_size >= SIZE_MAX) {
        close(fd);
        return false;
    }
    FILE *file = fdopen(fd, "rb");
    if (!file) { close(fd); return false; }
    size_t n = (size_t)st.st_size;
#endif
    uint8_t *data = aow_malloc(n + 1);
    /* A size change between stat and read must not silently truncate data. */
    bool ok = data && fread(data, 1, n + 1, file) == n && !ferror(file);
    if (fclose(file) != 0) ok = false;
    if (!ok) {
        aow_free(data);
        return false;
    }
    data[n] = 0;
    *out_data = data;
    *out_size = n;
    return true;
}

bool aow_file_write_all(const char *path, const void *data, size_t size)
{
    if (!path || (!data && size)) return false;
    FILE *file = fopen(path, "wb");
    if (!file) return false;
    bool ok = !size || fwrite(data, 1, size, file) == size;
    return fclose(file) == 0 && ok;
}

bool aow_file_remove(const char *path)
{
    if (!path || !*path) return false;
#ifdef _WIN32
    return DeleteFileA(path) != 0;
#else
    return unlink(path) == 0;
#endif
}

#ifdef _WIN32
static bool remove_tree(const char *path)
{
    DWORD attrs = GetFileAttributesA(path);
    if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_DIRECTORY))
        return false;
    if (attrs & FILE_ATTRIBUTE_REPARSE_POINT) return RemoveDirectoryA(path) != 0;
    aow_dir_list_t list;
    if (!aow_dir_list(path, &list)) return false;
    bool ok = true;
    for (size_t i = 0; ok && i < list.count; ++i) {
        char *child = aow_path_join(path, list.items[i].name);
        ok = child && (list.items[i].is_dir ? remove_tree(child) : aow_file_remove(child));
        aow_free(child);
    }
    aow_dir_list_free(&list);
    return ok && RemoveDirectoryA(path) != 0;
}
#else
/* Open children relative to their parent and never descend through links. */
static bool remove_tree_at(int parent, const char *name)
{
    int fd = openat(parent, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if (fd < 0) return false;
    DIR *dir = fdopendir(fd);
    if (!dir) {
        close(fd);
        return false;
    }
    bool ok = true;
    while (ok) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) {
            ok = errno == 0;
            break;
        }
        const char *child = entry->d_name;
        if (dot_entry(child)) continue;
        struct stat st;
        if (fstatat(fd, child, &st, AT_SYMLINK_NOFOLLOW) != 0) ok = false;
        else if (S_ISDIR(st.st_mode)) ok = remove_tree_at(fd, child);
        else ok = unlinkat(fd, child, 0) == 0;
    }
    if (closedir(dir) != 0) ok = false;
    return ok && unlinkat(parent, name, AT_REMOVEDIR) == 0;
}
#endif

bool aow_rmdir_recursive(const char *path)
{
    if (!path || !*path) return false;
    size_t n = strlen(path);
    while (n && separator(path[n - 1])) --n;
    if (!n) return false;
    char *root = aow_strndup(path, n);
    if (!root) return false;
    size_t start = n;
    while (start && !separator(root[start - 1])) --start;
#ifdef _WIN32
    if (start == 0 && n >= 2 && isalpha((unsigned char)root[0]) && root[1] == ':') start = 2;
#endif
    bool ok = !dot_entry(root + start);
#ifdef _WIN32
    if (n == 2 && root[1] == ':') ok = false;
    if (separator(root[0]) && separator(root[1])) {
        const char *server = root + 2;
        const char *share = server + strcspn(server, "/\\");
        share += strspn(share, "/\\");
        if (!strpbrk(share, "/\\")) ok = false;
    }
    if (ok) ok = remove_tree(root);
#else
    if (ok) ok = remove_tree_at(AT_FDCWD, root);
#endif
    aow_free(root);
    return ok;
}
