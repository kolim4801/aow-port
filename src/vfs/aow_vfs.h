/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOW_VFS_H
#define AOW_VFS_H

#include "core/aow_core.h"

#define AOW_VFS_MAX_LAYERS 16
#define AOW_VFS_MOD_HASH16_SIZE 17

bool aow_vfs_normalize_path(const char *input, char *out, size_t out_cap);

typedef struct aow_zip aow_zip_t;
aow_zip_t *aow_zip_open_file(const char *path);
aow_zip_t *aow_zip_open_memory(const uint8_t *data, size_t size);
void aow_zip_close(aow_zip_t *zip);
size_t aow_zip_entry_count(const aow_zip_t *zip);
const char *aow_zip_entry_name(const aow_zip_t *zip, size_t index);
bool aow_zip_entry_size(const aow_zip_t *zip, const char *path, uint64_t *out_size);
bool aow_zip_contains(const aow_zip_t *zip, const char *path);
/* Returned data is NUL-terminated and owned by the caller (aow_free). */
bool aow_zip_read_entry(const aow_zip_t *zip, const char *path, size_t max_bytes, uint8_t **out_data, size_t *out_size);
bool aow_zip_archive_sha256(const aow_zip_t *zip, aow_sha256_digest_t *out_digest);

typedef struct { char *path; aow_sha256_digest_t sha256; } aow_manifest_entry_t;
typedef struct { char *key; char *name; aow_sha256_digest_t sha256; } aow_manifest_extra_t;
typedef struct {
    char *header_line; char *installer_name; uint64_t installer_size;
    bool has_installer_sha256; aow_sha256_digest_t installer_sha256;
    aow_manifest_extra_t *extras; size_t extra_count;
    aow_manifest_entry_t *entries; size_t entry_count;
} aow_manifest_t;
typedef enum { AOW_VERIFY_OK = 0, AOW_VERIFY_MISSING, AOW_VERIFY_MISMATCH, AOW_VERIFY_IO_ERROR } aow_verify_status_t;
typedef void (*aow_manifest_verify_cb)(const char *path, aow_verify_status_t status, void *userdata);
typedef struct { size_t total, matched, missing, mismatched, io_errors; } aow_manifest_report_t;
struct aow_vfs;
bool aow_manifest_parse(const char *text, aow_manifest_t *out);
bool aow_manifest_load(const char *path, aow_manifest_t *out);
void aow_manifest_free(aow_manifest_t *manifest);
bool aow_manifest_verify_dir(const aow_manifest_t *manifest, const char *root_dir, aow_manifest_verify_cb cb, void *userdata, aow_manifest_report_t *report);
bool aow_manifest_verify_vfs(const aow_manifest_t *manifest, const struct aow_vfs *vfs, aow_manifest_verify_cb cb, void *userdata, aow_manifest_report_t *report);

typedef enum { AOW_VFS_LAYER_NONE = 0, AOW_VFS_LAYER_DIR, AOW_VFS_LAYER_ZIP } aow_vfs_layer_kind_t;
typedef struct aow_vfs aow_vfs_t;
typedef struct { char *path; uint64_t size; unsigned layer_index; } aow_vfs_stat_t;
typedef struct { aow_vfs_stat_t *items; size_t count; } aow_vfs_list_t;
aow_vfs_t *aow_vfs_create(void);
void aow_vfs_destroy(aow_vfs_t *vfs);
bool aow_vfs_mount_dir(aow_vfs_t *vfs, unsigned layer_index, const char *name, const char *dir_path);
bool aow_vfs_mount_zip(aow_vfs_t *vfs, unsigned layer_index, const char *name, const char *zip_path);
bool aow_vfs_mount_zip_memory(aow_vfs_t *vfs, unsigned layer_index, const char *name, const uint8_t *data, size_t size);
bool aow_vfs_mount_auto(aow_vfs_t *vfs, unsigned layer_index, const char *name, const char *path);
bool aow_vfs_unmount(aow_vfs_t *vfs, unsigned layer_index);
bool aow_vfs_layer_active(const aow_vfs_t *vfs, unsigned layer_index);
const char *aow_vfs_layer_name(const aow_vfs_t *vfs, unsigned layer_index);
aow_vfs_layer_kind_t aow_vfs_layer_kind(const aow_vfs_t *vfs, unsigned layer_index);
unsigned aow_vfs_mount_mods_dir(aow_vfs_t *vfs, const char *mods_dir, const char *const *enabled_names, size_t enabled_count);
bool aow_vfs_exists(const aow_vfs_t *vfs, const char *virtual_path);
bool aow_vfs_stat(const aow_vfs_t *vfs, const char *virtual_path, aow_vfs_stat_t *out);
bool aow_vfs_read_file(const aow_vfs_t *vfs, const char *virtual_path, size_t max_bytes, uint8_t **out_data, size_t *out_size, unsigned *out_layer);
bool aow_vfs_list(const aow_vfs_t *vfs, const char *prefix, aow_vfs_list_t *out);
void aow_vfs_list_free(aow_vfs_list_t *list);
size_t aow_vfs_active_mod_count(const aow_vfs_t *vfs);
void aow_vfs_mod_stack_hash(const aow_vfs_t *vfs, aow_sha256_digest_t *out_digest, char out_hash16[AOW_VFS_MOD_HASH16_SIZE]);
char *aow_vfs_mod_save_relpath(const aow_vfs_t *vfs);
char *aow_vfs_mod_save_dir(const aow_vfs_t *vfs, const char *user_dir);

#endif
