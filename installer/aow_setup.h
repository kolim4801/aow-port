/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOW_SETUP_H
#define AOW_SETUP_H

#include "vfs/aow_vfs.h"

typedef enum {
    AOW_SETUP_OK = 0,
    AOW_SETUP_ERR_INVALID_ARG,
    AOW_SETUP_ERR_IO,
    AOW_SETUP_ERR_MANIFEST,
    AOW_SETUP_ERR_INSTALLER_HASH,
    AOW_SETUP_ERR_SOUNDTRACK_HASH,
    AOW_SETUP_ERR_VERIFY_FAILED,
    AOW_SETUP_ERR_UNSAFE_PATH,
    AOW_SETUP_ERR_EXTRACT_FAILED,
    AOW_SETUP_ERR_OVERLAP
} aow_setup_status_t;

const char *aow_setup_status_name(aow_setup_status_t st);
typedef void (*aow_setup_progress_fn)(const char *stage, const char *detail,
                                     double fraction, void *userdata);

typedef enum {
    AOW_SETUP_SOURCE_AUTO,
    AOW_SETUP_SOURCE_GOG_EXE,
    AOW_SETUP_SOURCE_EXISTING_DIR
} aow_setup_source_kind_t;

typedef struct {
    const char *source_path, *dest_dir, *manifest_path, *soundtrack_path;
    const char *user_dir, *staging_parent, *innoextract_bin;
    bool verify_only, register_only;
    aow_setup_source_kind_t source_kind;
} aow_setup_request_t;

typedef struct {
    aow_setup_status_t status;
    aow_manifest_report_t manifest_report;
    bool soundtrack_installed;
    aow_setup_source_kind_t used_source_kind;
    bool staging_cleaned;
    char staging_path[512], receipt_path[1024], error_msg[512];
} aow_setup_result_t;

/* Verify-only leaves the destination and receipt untouched, even with user_dir set. */
aow_setup_status_t aow_setup_run(const aow_setup_request_t *req, aow_setup_progress_fn cb,
                                 void *userdata, aow_setup_result_t *out_res);
size_t aow_setup_detect_sources(char (*out_paths)[1024], size_t max_paths);
char *aow_setup_default_data_dir(const char *user_dir);
const char *aow_setup_default_manifest_path(const char *argv0);
char *aow_setup_receipt_path(const char *user_dir);

typedef struct {
    unsigned schema_version;
    char *data_dir, *manifest_path, *manifest_header;
    aow_setup_source_kind_t source_kind;
    size_t verified_files, total_files;
    bool soundtrack_installed;
    char *soundtrack_path, *installed_utc;
} aow_setup_receipt_t;

/* Load initializes fresh storage. Free releases strings owned by a loaded receipt. */
void aow_setup_receipt_free(aow_setup_receipt_t *r);
bool aow_setup_receipt_save(const char *path, const aow_setup_receipt_t *r);
bool aow_setup_receipt_load(const char *path, aow_setup_receipt_t *out);

bool aow_setup_path_is_symlink(const char *path);
/* Internal file helpers shared by the installer implementation. */
enum aow_setup_path_kind {
    SETUP_PATH_BAD, SETUP_PATH_MISSING, SETUP_PATH_LINK, SETUP_PATH_FILE, SETUP_PATH_DIR
};
enum aow_setup_path_kind aow_setup_inspect_path(const char *path);
char *aow_setup_canonical_path(const char *path);
bool aow_setup_same_file(const char *a, const char *b);
bool aow_setup_atomic_write(const char *path, bool (*write_data)(FILE *, void *), void *data);

bool aow_setup_validate_relpath(const char *rel);
bool aow_setup_validate_tree(const char *root_dir, char *err, size_t err_cap);
bool aow_setup_paths_overlap(const char *src_dir, const char *dst_dir);
bool aow_setup_copy_file_safe(const char *src, const char *dst, char *err, size_t err_cap);
bool aow_setup_copy_tree_safe(const char *src_dir, const char *dst_dir,
                              aow_setup_progress_fn cb, void *userdata,
                              char *err, size_t err_cap);
bool aow_setup_make_staging_dir(const char *preferred_parent, const char *dest_dir,
                                char *out_path, size_t out_cap);
bool aow_setup_remove_tree_safe(const char *dir);
int aow_setup_spawn_process(const char *const *argv, bool wait_for_exit,
                             int *out_exit_code, char *err, size_t err_cap);

typedef struct {
    char *dir_name, *id, *title, *version, *author, *description;
    int layer_hint;
    bool is_zip, enabled;
    size_t enabled_order;
} aow_setup_mod_entry_t;

typedef struct {
    aow_setup_mod_entry_t *items;
    size_t count;
} aow_setup_mod_list_t;

/* Enabled mods appear in mounting order, followed by disabled mods. */
bool aow_setup_discover_mods(const char *mods_dir, const aow_options_t *opts,
                             aow_setup_mod_list_t *out);
void aow_setup_mod_list_free(aow_setup_mod_list_t *list);
bool aow_setup_mod_move(aow_setup_mod_list_t *list, size_t index, int delta);
bool aow_setup_apply_mods_to_options(const aow_setup_mod_list_t *list, aow_options_t *opts);
bool aow_setup_compute_mod_save_path(const char *user_dir, const aow_options_t *opts,
                                     char *out_rel, size_t out_cap);

typedef struct {
    const char *game_bin, *data_dir, *user_dir;
    bool editor;
    const aow_options_t *options;
} aow_launch_config_t;

/* Returns the number of owned arguments before the NULL terminator, or zero. */
size_t aow_setup_build_launch_argv(const aow_launch_config_t *cfg, char **argv_out,
                                   size_t max_argv);
void aow_setup_free_argv(char **argv, size_t count);
char *aow_setup_format_command(const char *const *argv);

const uint8_t *aow_setup_font8x8_glyph(unsigned char ch);

#endif
