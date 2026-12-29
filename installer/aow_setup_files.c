#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#endif
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#define _XOPEN_SOURCE 700
#endif
/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aow_setup.h"
#include "platform/aow_platform.h"

#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#else
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

static void error_text(char *err, size_t cap, const char *format, ...)
{
    if (!err || !cap) return;
    va_list args;
    va_start(args, format);
    vsnprintf(err, cap, format, args);
    va_end(args);
}

static bool separator(char ch)
{
#ifdef _WIN32
    return ch == '/' || ch == '\\';
#else
    return ch == '/';
#endif
}

static bool dot_name(const char *name)
{
    return !strcmp(name, ".") || !strcmp(name, "..");
}

static enum aow_setup_path_kind disk_kind(const char *path)
{
#ifdef _WIN32
    DWORD attrs = GetFileAttributesA(path);
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        DWORD code = GetLastError();
        return code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND ?
            SETUP_PATH_MISSING : SETUP_PATH_BAD;
    }
    if (attrs & FILE_ATTRIBUTE_REPARSE_POINT) return SETUP_PATH_LINK;
    if (attrs & FILE_ATTRIBUTE_DEVICE) return SETUP_PATH_BAD;
    return attrs & FILE_ATTRIBUTE_DIRECTORY ? SETUP_PATH_DIR : SETUP_PATH_FILE;
#else
    struct stat st;
    if (lstat(path, &st) != 0) return errno == ENOENT ? SETUP_PATH_MISSING : SETUP_PATH_BAD;
    if (S_ISLNK(st.st_mode)) return SETUP_PATH_LINK;
    if (S_ISDIR(st.st_mode)) return SETUP_PATH_DIR;
    return S_ISREG(st.st_mode) ? SETUP_PATH_FILE : SETUP_PATH_BAD;
#endif
}

static char *path_for_walk(const char *path)
{
    if (!path || !*path) return NULL;
#ifdef _WIN32
    /* Device namespaces and alternate data streams are outside the file API. */
    if ((separator(path[0]) && separator(path[1]) &&
         (path[2] == '?' || path[2] == '.')) ||
        strchr(path + (path[1] == ':' ? 2 : 0), ':')) return NULL;
    DWORD cap = GetFullPathNameA(path, 0, NULL, NULL);
    if (!cap) return NULL;
    char *full = aow_malloc(cap);
    if (!full) return NULL;
    DWORD count = GetFullPathNameA(path, cap, full, NULL);
    if (!count || count >= cap) {
        aow_free(full);
        return NULL;
    }
    return full;
#else
    return aow_strdup(path);
#endif
}

/* Number of bytes in the absolute root, including the drive or UNC share. */
static size_t root_length(const char *path)
{
#ifdef _WIN32
    if (separator(path[0]) && separator(path[1])) {
        size_t end = 2;
        while (path[end] && !separator(path[end])) ++end;
        if (path[end]) ++end;
        while (path[end] && !separator(path[end])) ++end;
        return end;
    }
    if (path[0] && path[1] == ':' && separator(path[2])) return 3;
#endif
    return separator(path[0]) ? 1 : 0;
}

static enum aow_setup_path_kind walk_kind(char *path)
{
    size_t root = root_length(path), end = root;
    enum aow_setup_path_kind kind = root ? SETUP_PATH_DIR : disk_kind(".");
    bool missing = false;
    while (path[end]) {
        while (separator(path[end])) ++end;
        if (!path[end]) break;
        if (kind != SETUP_PATH_DIR && kind != SETUP_PATH_MISSING) return SETUP_PATH_BAD;
        size_t start = end;
        while (path[end] && !separator(path[end])) ++end;
        char saved = path[end];
        path[end] = '\0';
        if (missing && !strcmp(path + start, "..")) {
            path[end] = saved;
            return SETUP_PATH_BAD;
        }
        kind = missing ? SETUP_PATH_MISSING : disk_kind(path);
        path[end] = saved;
        missing = kind == SETUP_PATH_MISSING;
        if (kind == SETUP_PATH_LINK || kind == SETUP_PATH_BAD) return kind;
    }
    return end == root ? disk_kind(path) : kind;
}

enum aow_setup_path_kind aow_setup_inspect_path(const char *path)
{
    char *walk = path_for_walk(path);
    if (!walk) return SETUP_PATH_BAD;
    enum aow_setup_path_kind kind = walk_kind(walk);
    aow_free(walk);
    return kind;
}

bool aow_setup_path_is_symlink(const char *path)
{
    return aow_setup_inspect_path(path) == SETUP_PATH_LINK;
}

bool aow_setup_validate_relpath(const char *rel)
{
    if (!rel || !*rel || *rel == '/' || *rel == '\\') return false;
    const char *p = rel;
    while (*p) {
        const char *start = p;
        while (*p && *p != '/' && *p != '\\') {
            unsigned char ch = (unsigned char)*p++;
            if (ch < 32 || ch == 127 || ch == ':') return false;
#ifdef _WIN32
            if (strchr("<>\"|?*", ch)) return false;
#endif
        }
        size_t n = (size_t)(p - start);
        if (!n || (n == 2 && start[0] == '.' && start[1] == '.')) return false;
#ifdef _WIN32
        if ((p[-1] == '.' && n != 1) || p[-1] == ' ') return false;
#endif
        if (*p) ++p;
    }
    return true;
}

static char *parent_path(char *path, const char **name)
{
    size_t root = root_length(path), len = strlen(path);
    while (len > root && separator(path[len - 1])) path[--len] = '\0';
    size_t start = len;
    while (start > root && !separator(path[start - 1])) --start;
    *name = path + start;
    if (!start) return aow_strdup(".");
    while (start > root && separator(path[start - 1])) --start;
    return aow_strndup(path, start);
}

#ifdef _WIN32
typedef struct {
    HANDLE *handles;
    size_t count;
} directory_lock_t;

static void unlock_directories(directory_lock_t *lock)
{
    while (lock->count) CloseHandle(lock->handles[--lock->count]);
    aow_free(lock->handles);
}

/* Keep checked ancestors in place while using a Win32 path. */
static bool lock_directories(char *path, bool create, directory_lock_t *lock)
{
    size_t root = root_length(path), end = root;
    size_t len = strlen(path), count = 1;
    for (size_t i = root; i < len; ++i)
        if (separator(path[i])) ++count;
    lock->handles = aow_malloc(count * sizeof *lock->handles);
    if (!lock->handles) return false;

    while (path[end]) {
        while (separator(path[end])) ++end;
        if (!path[end]) break;
        while (path[end] && !separator(path[end])) ++end;
        char saved = path[end];
        path[end] = '\0';
        if (create && disk_kind(path) == SETUP_PATH_MISSING) CreateDirectoryA(path, NULL);
        HANDLE dir = CreateFileA(path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                 NULL, OPEN_EXISTING,
                                 FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        DWORD failure = dir == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_CANT_ACCESS_FILE;
        path[end] = saved;
        BY_HANDLE_FILE_INFORMATION info;
        if (dir == INVALID_HANDLE_VALUE || !GetFileInformationByHandle(dir, &info) ||
            (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) !=
                FILE_ATTRIBUTE_DIRECTORY) {
            if (dir != INVALID_HANDLE_VALUE) CloseHandle(dir);
            unlock_directories(lock);
            SetLastError(failure);
            return false;
        }
        lock->handles[lock->count++] = dir;
    }
    return true;
}
#else
/* Open each component relative to a checked directory descriptor. */
static int open_directory(const char *path, bool create)
{
    char *buffer = aow_strdup(path);
    if (!buffer) return -1;
    int fd = open(separator(path[0]) ? "/" : ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    char *p = buffer;
    while (fd >= 0 && *p) {
        while (separator(*p)) ++p;
        if (!*p) break;
        char *end = strchr(p, '/');
        if (end) *end = '\0';
        int next = openat(fd, p, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
        if (next < 0 && errno == ENOENT && create && !dot_name(p) &&
            (mkdirat(fd, p, 0755) == 0 || errno == EEXIST))
            next = openat(fd, p, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
        int failure = errno;
        close(fd);
        if (next < 0) errno = failure;
        fd = next;
        if (!end) break;
        p = end + 1;
    }
    aow_free(buffer);
    return fd;
}
#endif

static bool make_directory(const char *path)
{
    enum aow_setup_path_kind kind = aow_setup_inspect_path(path);
    if (kind == SETUP_PATH_DIR) return true;
    if (kind != SETUP_PATH_MISSING) return false;
#ifdef _WIN32
    char *full = path_for_walk(path);
    directory_lock_t lock = {0};
    bool ok = full && lock_directories(full, true, &lock);
    if (ok) unlock_directories(&lock);
    aow_free(full);
    return ok;
#else
    int fd = open_directory(path, true);
    if (fd < 0) return false;
    close(fd);
    return true;
#endif
}

char *aow_setup_canonical_path(const char *path)
{
    if (!path || !*path) return NULL;
#ifdef _WIN32
    HANDLE file = CreateFileA(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (file == INVALID_HANDLE_VALUE) return NULL;
    DWORD cap = GetFinalPathNameByHandleA(file, NULL, 0, FILE_NAME_NORMALIZED);
    char *full = cap ? aow_malloc(cap) : NULL;
    DWORD n = full ? GetFinalPathNameByHandleA(file, full, cap, FILE_NAME_NORMALIZED) : 0;
    CloseHandle(file);
    if (!n || n >= cap) {
        aow_free(full);
        return NULL;
    }
    if (!strncmp(full, "\\\\?\\UNC\\", 8)) {
        memmove(full + 2, full + 8, strlen(full + 8) + 1);
    } else if (!strncmp(full, "\\\\?\\", 4)) {
        memmove(full, full + 4, strlen(full + 4) + 1);
    }
    return full;
#else
    char *full = realpath(path, NULL);
    char *result = full ? aow_strdup(full) : NULL;
    free(full);
    return result;
#endif
}

bool aow_setup_same_file(const char *a, const char *b)
{
    if (!a || !b) return false;
#ifdef _WIN32
    const DWORD share = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    HANDLE left = CreateFileA(a, 0, share, NULL, OPEN_EXISTING,
                              FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, NULL);
    HANDLE right = CreateFileA(b, 0, share, NULL, OPEN_EXISTING,
                               FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, NULL);
    BY_HANDLE_FILE_INFORMATION ai, bi;
    bool equal = left != INVALID_HANDLE_VALUE && right != INVALID_HANDLE_VALUE &&
                 GetFileInformationByHandle(left, &ai) && GetFileInformationByHandle(right, &bi) &&
                 ai.dwVolumeSerialNumber == bi.dwVolumeSerialNumber &&
                 ai.nFileIndexHigh == bi.nFileIndexHigh && ai.nFileIndexLow == bi.nFileIndexLow;
    if (left != INVALID_HANDLE_VALUE) CloseHandle(left);
    if (right != INVALID_HANDLE_VALUE) CloseHandle(right);
    return equal;
#else
    struct stat ai, bi;
    return lstat(a, &ai) == 0 && lstat(b, &bi) == 0 &&
           ai.st_dev == bi.st_dev && ai.st_ino == bi.st_ino;
#endif
}

/* Resolve the longest existing ancestor of a prospective destination. */
static char *prospective_path(const char *path)
{
    enum aow_setup_path_kind kind = aow_setup_inspect_path(path);
    if (kind == SETUP_PATH_DIR || kind == SETUP_PATH_FILE) return aow_setup_canonical_path(path);
    if (kind != SETUP_PATH_MISSING) return NULL;
    char *walk = path_for_walk(path);
    if (!walk) return NULL;
    const char *name;
    char *parent = parent_path(walk, &name);
    char *base = parent && *name && !dot_name(name) ? prospective_path(parent) : NULL;
    char *result = base ? aow_path_join(base, name) : NULL;
    aow_free(base);
    aow_free(parent);
    aow_free(walk);
    return result;
}

static bool contains_path(const char *parent, const char *child)
{
    size_t n = strlen(parent);
    if (strlen(child) < n) return false;
#ifdef _WIN32
    if (_strnicmp(parent, child, n)) return false;
#else
    if (strncmp(parent, child, n)) return false;
#endif
    return !child[n] || separator(child[n]) || (n && separator(parent[n - 1]));
}

bool aow_setup_paths_overlap(const char *src_dir, const char *dst_dir)
{
    char *src = prospective_path(src_dir), *dst = prospective_path(dst_dir);
    bool overlap = src && dst && (contains_path(src, dst) || contains_path(dst, src));
    aow_free(src);
    aow_free(dst);
    return overlap || aow_setup_same_file(src_dir, dst_dir);
}

static void temporary_name(char *name, size_t cap, const char *suffix, unsigned attempt)
{
#ifdef _WIN32
    unsigned long pid = GetCurrentProcessId();
#else
    unsigned long pid = (unsigned long)getpid();
#endif
    snprintf(name, cap, ".aow-%lu-%u%s", pid, attempt, suffix);
}

#ifdef _WIN32
static FILE *stream_from_handle(HANDLE handle, bool writing)
{
    if (handle == INVALID_HANDLE_VALUE) return NULL;
    int mode = writing ? _O_WRONLY : _O_RDONLY;
    int fd = _open_osfhandle((intptr_t)handle, mode | _O_BINARY | _O_NOINHERIT);
    if (fd < 0) {
        CloseHandle(handle);
        return NULL;
    }
    FILE *stream = _fdopen(fd, writing ? "wb" : "rb");
    if (!stream) _close(fd);
    return stream;
}

static bool atomic_write_in_parent(char *path, char *parent, const char *name,
                                   bool (*write_data)(FILE *, void *), void *data)
{
    directory_lock_t lock = {0};
    if (!lock_directories(parent, false, &lock)) return false;
    enum aow_setup_path_kind kind = disk_kind(path);
    bool ok = false;
    for (unsigned attempt = 0; kind == SETUP_PATH_FILE || kind == SETUP_PATH_MISSING; ++attempt) {
        if (attempt == 256) break;
        char leaf[64];
        temporary_name(leaf, sizeof leaf, ".part", attempt);
        if (!_stricmp(name, leaf)) continue;
        char *temp = aow_path_join(parent, leaf);
        if (!temp) break;
        HANDLE file = CreateFileA(temp, GENERIC_WRITE, 0, NULL, CREATE_NEW,
                                  FILE_ATTRIBUTE_NORMAL, NULL);
        if (file == INVALID_HANDLE_VALUE) {
            DWORD code = GetLastError();
            aow_free(temp);
            if (code == ERROR_FILE_EXISTS || code == ERROR_ALREADY_EXISTS) continue;
            break;
        }
        FILE *stream = stream_from_handle(file, true);
        ok = stream && write_data(stream, data);
        if (stream && fclose(stream) != 0) ok = false;
        kind = disk_kind(path);
        ok = ok && (kind == SETUP_PATH_FILE || kind == SETUP_PATH_MISSING) &&
             MoveFileExA(temp, path, MOVEFILE_REPLACE_EXISTING);
        if (!ok) DeleteFileA(temp);
        aow_free(temp);
        break;
    }
    unlock_directories(&lock);
    return ok;
}

static FILE *open_copy_source(char *path, char *parent, const char *name)
{
    (void)name;
    directory_lock_t lock = {0};
    if (!lock_directories(parent, false, &lock)) return NULL;
    HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                              FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    unlock_directories(&lock);
    if (file == INVALID_HANDLE_VALUE) return NULL;
    BY_HANDLE_FILE_INFORMATION info;
    if (GetFileType(file) != FILE_TYPE_DISK || !GetFileInformationByHandle(file, &info) ||
        (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) {
        CloseHandle(file);
        return NULL;
    }
    return stream_from_handle(file, false);
}
#else
static bool writable_entry(int parent, const char *name)
{
    struct stat st;
    if (fstatat(parent, name, &st, AT_SYMLINK_NOFOLLOW) == 0) return S_ISREG(st.st_mode);
    return errno == ENOENT;
}

static bool atomic_write_in_parent(char *path, char *parent, const char *name,
                                   bool (*write_data)(FILE *, void *), void *data)
{
    (void)path;
    int dir = open_directory(parent, false);
    if (dir < 0) return false;
    bool ok = false;
    if (writable_entry(dir, name)) {
        for (unsigned attempt = 0; attempt < 256; ++attempt) {
            char temp[64];
            temporary_name(temp, sizeof temp, ".part", attempt);
            if (!strcmp(name, temp)) continue;
            int fd = openat(dir, temp, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0666);
            if (fd < 0) {
                if (errno == EEXIST) continue;
                break;
            }
            FILE *stream = fdopen(fd, "wb");
            ok = stream && write_data(stream, data);
            if (stream) {
                if (fclose(stream) != 0) ok = false;
            } else {
                close(fd);
            }
            ok = ok && writable_entry(dir, name) && renameat(dir, temp, dir, name) == 0;
            if (!ok) unlinkat(dir, temp, 0);
            break;
        }
    }
    close(dir);
    return ok;
}

static FILE *open_copy_source(char *path, char *parent, const char *name)
{
    (void)path;
    int dir = open_directory(parent, false);
    if (dir < 0) return NULL;
    int fd = openat(dir, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    close(dir);
    if (fd < 0) return NULL;
    struct stat st;
    FILE *stream = fstat(fd, &st) == 0 && S_ISREG(st.st_mode) ? fdopen(fd, "rb") : NULL;
    if (!stream) close(fd);
    return stream;
}
#endif

bool aow_setup_atomic_write(const char *path, bool (*write_data)(FILE *, void *), void *data)
{
    if (!write_data) return false;
    char *full = path_for_walk(path);
    if (!full) return false;
    const char *name;
    char *parent = parent_path(full, &name);
    bool ok = parent && *name && !dot_name(name) &&
              !separator(path[strlen(path) - 1]) &&
              atomic_write_in_parent(full, parent, name, write_data, data);
    aow_free(parent);
    aow_free(full);
    return ok;
}

static bool copy_contents(FILE *dst, void *data)
{
    FILE *src = data;
    unsigned char buffer[32768];
    size_t count;
    while ((count = fread(buffer, 1, sizeof buffer, src)) != 0)
        if (fwrite(buffer, 1, count, dst) != count) return false;
    return !ferror(src);
}

bool aow_setup_copy_file_safe(const char *src, const char *dst, char *err, size_t err_cap)
{
    if (err && err_cap) *err = '\0';
    if (aow_setup_inspect_path(src) != SETUP_PATH_FILE || separator(src[strlen(src) - 1])) {
        error_text(err, err_cap, "Invalid source file: %s", src ? src : "");
        return false;
    }
    enum aow_setup_path_kind kind = aow_setup_inspect_path(dst);
    if ((kind != SETUP_PATH_FILE && kind != SETUP_PATH_MISSING) ||
        aow_setup_same_file(src, dst)) {
        error_text(err, err_cap, "Invalid destination file: %s", dst ? dst : "");
        return false;
    }

    char *full = path_for_walk(src);
    const char *name;
    char *parent = full ? parent_path(full, &name) : NULL;
    FILE *source = parent ? open_copy_source(full, parent, name) : NULL;
    aow_free(parent);
    aow_free(full);
    if (!source) {
        error_text(err, err_cap, "Cannot open source file: %s", src);
        return false;
    }
    bool ok = aow_setup_atomic_write(dst, copy_contents, source);
    fclose(source);
    if (!ok) error_text(err, err_cap, "Cannot copy file to: %s", dst);
    return ok;
}

typedef bool (*entry_visitor_fn)(const char *name, void *data);

static bool visit_directory(const char *path, entry_visitor_fn visit, void *data)
{
#ifdef _WIN32
    char *full = path_for_walk(path);
    directory_lock_t lock = {0};
    bool ok = full && lock_directories(full, false, &lock);
    if (ok) {
        aow_dir_list_t entries;
        ok = aow_dir_list(full, &entries);
        for (size_t i = 0; ok && i < entries.count; ++i)
            ok = visit(entries.items[i].name, data);
        aow_dir_list_free(&entries);
        unlock_directories(&lock);
    }
    aow_free(full);
    return ok;
#else
    int fd = open_directory(path, false);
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
        if (!dot_name(entry->d_name)) ok = visit(entry->d_name, data);
    }
    return closedir(dir) == 0 && ok;
#endif
}

typedef struct {
    const char *src, *dst;
    size_t total, copied;
    aow_setup_progress_fn progress;
    void *userdata;
    char *err;
    size_t err_cap;
} tree_walk_t;

typedef struct {
    tree_walk_t *tree;
    const char *rel;
} tree_directory_t;

static bool visit_tree_entry(const char *name, void *data);

static bool walk_tree(tree_walk_t *tree, const char *rel, const char *src, const char *dst)
{
    if (dst && !make_directory(dst)) {
        error_text(tree->err, tree->err_cap, "Cannot create destination directory: %s", dst);
        return false;
    }
    tree_directory_t dir = {tree, rel};
    if (visit_directory(src, visit_tree_entry, &dir)) return true;
    if (tree->err && tree->err_cap && !*tree->err)
        error_text(tree->err, tree->err_cap, "Cannot read source directory: %s", src);
    return false;
}

static bool visit_tree_entry(const char *name, void *data)
{
    tree_directory_t *dir = data;
    tree_walk_t *tree = dir->tree;
    if (!aow_setup_validate_relpath(name) || strchr(name, '\\')) {
        error_text(tree->err, tree->err_cap, "Unsafe source entry: %s", name);
        return false;
    }
    char *rel = aow_path_join(dir->rel, name);
    char *src = rel ? aow_path_join(tree->src, rel) : NULL;
    char *dst = rel && tree->dst ? aow_path_join(tree->dst, rel) : NULL;
    bool ok = false;
    if (src && (!tree->dst || dst)) {
        switch (aow_setup_inspect_path(src)) {
        case SETUP_PATH_DIR:
            ok = walk_tree(tree, rel, src, dst);
            break;
        case SETUP_PATH_FILE:
            if (dst) {
                ok = aow_setup_copy_file_safe(src, dst, tree->err, tree->err_cap);
                if (ok && tree->progress) {
                    ++tree->copied;
                    double fraction = tree->copied < tree->total ?
                                      (double)tree->copied / (double)tree->total : 1.0;
                    tree->progress("copy", rel, fraction, tree->userdata);
                }
            } else if (tree->total < SIZE_MAX) {
                ++tree->total;
                ok = true;
            }
            break;
        default:
            error_text(tree->err, tree->err_cap, "Unsafe source entry: %s", src);
            break;
        }
    }
    aow_free(dst);
    aow_free(src);
    aow_free(rel);
    return ok;
}

static bool validate_tree(tree_walk_t *tree)
{
    if (aow_setup_inspect_path(tree->src) != SETUP_PATH_DIR) {
        error_text(tree->err, tree->err_cap, "Invalid source directory: %s",
                   tree->src ? tree->src : "");
        return false;
    }
    return walk_tree(tree, "", tree->src, NULL);
}

bool aow_setup_validate_tree(const char *root_dir, char *err, size_t err_cap)
{
    if (err && err_cap) *err = '\0';
    tree_walk_t tree = {.src = root_dir, .err = err, .err_cap = err_cap};
    return validate_tree(&tree);
}

bool aow_setup_copy_tree_safe(const char *src_dir, const char *dst_dir,
                              aow_setup_progress_fn cb, void *userdata,
                              char *err, size_t err_cap)
{
    if (err && err_cap) *err = '\0';
    tree_walk_t tree = {.src = src_dir, .progress = cb, .userdata = userdata,
                        .err = err, .err_cap = err_cap};
    if (!validate_tree(&tree)) return false;

    enum aow_setup_path_kind kind = aow_setup_inspect_path(dst_dir);
    if (kind != SETUP_PATH_DIR && kind != SETUP_PATH_MISSING) {
        error_text(err, err_cap, "Invalid destination directory: %s", dst_dir ? dst_dir : "");
        return false;
    }
    char *src = aow_setup_canonical_path(src_dir), *dst = prospective_path(dst_dir);
    bool ok = false;
    if (!src || !dst) {
        error_text(err, err_cap, "Cannot resolve source or destination directory");
    } else if (contains_path(src, dst) || contains_path(dst, src) || aow_setup_same_file(src, dst)) {
        error_text(err, err_cap, "Source and destination directories overlap");
    } else {
        /* Use the checked paths so a newly introduced symlink is rejected. */
        tree.dst = dst_dir;
        ok = walk_tree(&tree, "", src_dir, dst_dir);
        if (ok && cb && !tree.copied) cb("copy", "", 1.0, userdata);
    }
    aow_free(dst);
    aow_free(src);
    return ok;
}

static bool is_tmp_path(const char *path)
{
#ifdef _WIN32
    if (path[0] && path[1] == ':') path += 2;
    return separator(*path) && !_strnicmp(path + 1, "tmp", 3) &&
           (!path[4] || separator(path[4]));
#else
    return contains_path("/tmp", path);
#endif
}

static bool try_staging_parent(const char *parent, char *out, size_t cap)
{
    if (!parent || is_tmp_path(parent) || aow_setup_inspect_path(parent) != SETUP_PATH_DIR)
        return false;
    char *full = aow_setup_canonical_path(parent);
    if (!full || is_tmp_path(full)) {
        aow_free(full);
        return false;
    }

#ifdef _WIN32
    directory_lock_t lock = {0};
    bool ready = lock_directories(full, false, &lock);
#else
    int dir = open_directory(full, false);
    bool ready = dir >= 0;
#endif
    bool ok = false;
    for (unsigned attempt = 0; ready && attempt < 256; ++attempt) {
        char leaf[64];
        temporary_name(leaf, sizeof leaf, "-stage", attempt);
        char *path = aow_path_join(full, leaf);
        if (!path) break;
        size_t length = strlen(path);
        if (length >= cap) {
            aow_free(path);
            break;
        }
#ifdef _WIN32
        ok = CreateDirectoryA(path, NULL) != 0;
        bool exists = !ok && GetLastError() == ERROR_ALREADY_EXISTS;
#else
        ok = mkdirat(dir, leaf, 0700) == 0;
        bool exists = !ok && errno == EEXIST;
#endif
        if (ok) memcpy(out, path, length + 1);
        aow_free(path);
        if (!exists) break;
    }
#ifdef _WIN32
    if (ready) unlock_directories(&lock);
#else
    if (ready) close(dir);
#endif
    aow_free(full);
    return ok;
}

bool aow_setup_make_staging_dir(const char *preferred_parent, const char *dest_dir,
                                char *out_path, size_t out_cap)
{
    if (!out_path || !out_cap) return false;
    *out_path = '\0';
    if (try_staging_parent(preferred_parent, out_path, out_cap) ||
        try_staging_parent(getenv("AOW_TMPDIR"), out_path, out_cap) ||
        try_staging_parent(getenv("TMPDIR"), out_path, out_cap) ||
        try_staging_parent("/srv/storage/tmp", out_path, out_cap)) return true;

    char *full = path_for_walk(dest_dir);
    const char *name;
    char *parent = full ? parent_path(full, &name) : NULL;
    bool ok = parent && *name && try_staging_parent(parent, out_path, out_cap);
    aow_free(parent);
    aow_free(full);
    return ok;
}

#ifndef _WIN32
static bool remove_entry_at(int parent, const char *name)
{
    struct stat st;
    if (fstatat(parent, name, &st, AT_SYMLINK_NOFOLLOW) != 0)
        return errno == ENOENT;
    if (!S_ISDIR(st.st_mode)) return unlinkat(parent, name, 0) == 0;
    int fd = openat(parent, name, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return false;
    DIR *stream = fdopendir(fd);
    if (!stream) { close(fd); return false; }
    bool ok = true;
    struct dirent *entry;
    for (;;) {
        errno = 0;
        entry = readdir(stream);
        if (!entry) { if (errno) ok = false; break; }
        if (!dot_name(entry->d_name) && !remove_entry_at(fd, entry->d_name)) ok = false;
    }
    if (closedir(stream) != 0) ok = false;
    if (ok && unlinkat(parent, name, AT_REMOVEDIR) != 0) ok = false;
    return ok;
}
#else
static bool remove_windows_entry(const char *path)
{
    DWORD attrs = GetFileAttributesA(path);
    if (attrs == INVALID_FILE_ATTRIBUTES)
        return GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND;
    if (attrs & FILE_ATTRIBUTE_REPARSE_POINT)
        return (attrs & FILE_ATTRIBUTE_DIRECTORY ? RemoveDirectoryA(path) : DeleteFileA(path)) != 0;
    if (!(attrs & FILE_ATTRIBUTE_DIRECTORY)) return DeleteFileA(path) != 0;
    char *locked_path = aow_strdup(path);
    directory_lock_t lock = {0};
    if (!locked_path || !lock_directories(locked_path, false, &lock)) {
        aow_free(locked_path);
        return false;
    }
    char *pattern = aow_path_join(path, "*");
    WIN32_FIND_DATAA data;
    HANDLE find = pattern ? FindFirstFileA(pattern, &data) : INVALID_HANDLE_VALUE;
    bool ok = find != INVALID_HANDLE_VALUE;
    if (ok) {
        do {
            if (!dot_name(data.cFileName)) {
                char *child = aow_path_join(path, data.cFileName);
                if (!child || !remove_windows_entry(child)) ok = false;
                aow_free(child);
            }
        } while (FindNextFileA(find, &data));
        if (GetLastError() != ERROR_NO_MORE_FILES) ok = false;
        FindClose(find);
    }
    aow_free(pattern);
    unlock_directories(&lock);
    aow_free(locked_path);
    return ok && RemoveDirectoryA(path) != 0;
}
#endif

bool aow_setup_remove_tree_safe(const char *dir)
{
    if (!dir || !*dir) return false;
    char *path = path_for_walk(dir);
    if (!path) return false;
    const char *name;
    char *parent = parent_path(path, &name);
    bool ok = false;
    if (parent && *name && !dot_name(name)) {
#ifdef _WIN32
        directory_lock_t lock = {0};
        if (lock_directories(parent, false, &lock)) {
            ok = remove_windows_entry(path);
            unlock_directories(&lock);
        }
#else
        int fd = open_directory(parent, false);
        if (fd >= 0) { ok = remove_entry_at(fd, name); close(fd); }
        else if (errno == ENOENT) ok = true;
#endif
    }
    aow_free(parent);
    aow_free(path);
    return ok;
}

int aow_setup_spawn_process(const char *const *argv, bool wait_for_exit,
                            int *out_exit_code, char *err, size_t err_cap)
{
    if (out_exit_code) *out_exit_code = -1;
    if (!argv || !argv[0] || !*argv[0]) {
        error_text(err, err_cap, "Invalid process arguments");
        return -1;
    }
#ifdef _WIN32
    size_t cap = 1;
    for (size_t i = 0; argv[i]; ++i) {
        size_t len = strlen(argv[i]);
        if (len > (SIZE_MAX - cap - 4) / 2) return -1;
        cap += len * 2 + 4;
    }
    char *command = aow_malloc(cap);
    if (!command) { error_text(err, err_cap, "Out of memory"); return -1; }
    char *p = command;
    for (size_t i = 0; argv[i]; ++i) {
        if (i) *p++ = ' ';
        *p++ = '"';
        const char *s = argv[i];
        while (*s) {
            size_t slashes = 0;
            while (*s == '\\') { ++slashes; ++s; }
            size_t count = (*s == '"' || !*s) ? slashes * 2 : slashes;
            while (count--) *p++ = '\\';
            if (*s == '"') *p++ = '\\';
            if (*s) *p++ = *s++;
        }
        *p++ = '"';
    }
    *p = '\0';
    STARTUPINFOA startup = {0};
    PROCESS_INFORMATION process = {0};
    startup.cb = sizeof startup;
    BOOL started = CreateProcessA(NULL, command, NULL, NULL, FALSE, 0, NULL, NULL,
                                  &startup, &process);
    aow_free(command);
    if (!started) { error_text(err, err_cap, "CreateProcess failed: %lu", (unsigned long)GetLastError()); return -1; }
    CloseHandle(process.hThread);
    int result = 0;
    if (wait_for_exit) {
        DWORD code;
        if (WaitForSingleObject(process.hProcess, INFINITE) != WAIT_OBJECT_0 ||
            !GetExitCodeProcess(process.hProcess, &code)) {
            error_text(err, err_cap, "Process wait failed: %lu", (unsigned long)GetLastError());
            result = -1;
        } else if (out_exit_code) *out_exit_code = (int)code;
    }
    CloseHandle(process.hProcess);
    return result;
#else
    int pipefd[2];
    if (pipe(pipefd) != 0) { error_text(err, err_cap, "pipe: %s", strerror(errno)); return -1; }
    if (fcntl(pipefd[1], F_SETFD, FD_CLOEXEC) < 0) {
        error_text(err, err_cap, "fcntl: %s", strerror(errno));
        close(pipefd[0]); close(pipefd[1]); return -1;
    }
    pid_t pid = fork();
    if (pid < 0) {
        error_text(err, err_cap, "fork: %s", strerror(errno));
        close(pipefd[0]); close(pipefd[1]); return -1;
    }
    if (pid == 0) {
        close(pipefd[0]);
        if (!wait_for_exit) {
            pid_t child = fork();
            if (child > 0) _exit(0);
            if (child < 0) { int e = errno; (void)write(pipefd[1], &e, sizeof e); _exit(127); }
        }
        execvp(argv[0], (char *const *)argv);
        int e = errno;
        (void)write(pipefd[1], &e, sizeof e);
        _exit(127);
    }
    close(pipefd[1]);
    int spawn_error = 0;
    ssize_t n;
    do { n = read(pipefd[0], &spawn_error, sizeof spawn_error); } while (n < 0 && errno == EINTR);
    int read_error = errno;
    close(pipefd[0]);
    int status;
    pid_t waited;
    do { waited = waitpid(pid, &status, 0); } while (waited < 0 && errno == EINTR);
    if (n != 0 || waited < 0) {
        int e = n > 0 ? spawn_error : n < 0 ? read_error : errno;
        error_text(err, err_cap, "Process spawn or wait failed: %s", strerror(e));
        return -1;
    }
    if (wait_for_exit && out_exit_code)
        *out_exit_code = WIFEXITED(status) ? WEXITSTATUS(status) :
                         WIFSIGNALED(status) ? 128 + WTERMSIG(status) : -1;
    return 0;
#endif
}
