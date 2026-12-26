/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aow_setup.h"

#include <stdio.h>
#include <string.h>

static void usage(FILE *stream)
{
    fprintf(stream,
        "Usage: aow_install --source <exe|dir> [options]\n"
        "  --dest <dir>          Destination for installed files\n"
        "  --manifest <file>     SHA-256 manifest\n"
        "  --soundtrack <zip>    Optional soundtrack archive\n"
        "  --user-dir <dir>      Directory for the installation receipt\n"
        "  --innoextract <bin>   Extractor executable\n"
        "  --verify-only         Verify without installing or registering\n"
        "  --register-only       Register an existing directory\n"
        "  --help, -h            Show this help\n");
}

static void progress(const char *stage, const char *detail, double fraction,
                     void *userdata)
{
    (void)fraction;
    (void)userdata;
    printf("%s%s%s\n", stage, detail && *detail ? ": " : "",
           detail && *detail ? detail : "");
}

int main(int argc, char **argv)
{
    aow_setup_request_t req = {0};
    aow_setup_result_t result = {0};
    req.manifest_path = aow_setup_default_manifest_path(argc > 0 ? argv[0] : NULL);

    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        const char *eq = strchr(arg, '=');
        size_t len = eq ? (size_t)(eq - arg) : strlen(arg);
        const char **target = NULL;
#define OPTION(name) (len == sizeof(name) - 1 && !strncmp(arg, name, len))
        if (OPTION("--help") || OPTION("-h")) {
            if (eq) { fprintf(stderr, "Invalid option: %s\n", arg); return 2; }
            usage(stdout);
            return 0;
        } else if (OPTION("--verify-only") || OPTION("--register-only")) {
            if (eq) { fprintf(stderr, "Invalid option: %s\n", arg); return 2; }
            if (OPTION("--verify-only")) req.verify_only = true;
            else req.register_only = true;
            continue;
        } else if (OPTION("--source")) target = &req.source_path;
        else if (OPTION("--dest")) target = &req.dest_dir;
        else if (OPTION("--manifest")) target = &req.manifest_path;
        else if (OPTION("--soundtrack")) target = &req.soundtrack_path;
        else if (OPTION("--user-dir")) target = &req.user_dir;
        else if (OPTION("--innoextract")) target = &req.innoextract_bin;
        else { fprintf(stderr, "Unknown option: %s\n", arg); usage(stderr); return 2; }
#undef OPTION
        if (eq) *target = eq + 1;
        else if (i + 1 < argc && strncmp(argv[i + 1], "--", 2)) *target = argv[++i];
        else { fprintf(stderr, "Missing value for %s\n", arg); return 2; }
        if (!**target) { fprintf(stderr, "Empty value for %s\n", arg); return 2; }
    }
    if (!req.source_path || (!req.verify_only && !req.user_dir) ||
        (req.verify_only && req.register_only)) {
        fprintf(stderr, "A source and, unless verifying only, a user directory are required; "
                        "verification and registration modes are exclusive.\n");
        usage(stderr);
        return 2;
    }
    if (req.register_only) {
        if (aow_setup_inspect_path(req.source_path) != SETUP_PATH_DIR) {
            fprintf(stderr, "Registration requires an existing source directory.\n");
            return 1;
        }
        if (req.dest_dir) {
            fprintf(stderr, "--dest cannot be used with --register-only.\n");
            return 2;
        }
    }
    puts(req.verify_only ? "Verifying source..." :
         req.register_only ? "Verifying and registering source..." : "Installing source...");
    fflush(stdout);
    aow_setup_status_t status = aow_setup_run(&req, progress, NULL, &result);
    if (status != AOW_SETUP_OK) {
        fprintf(stderr, "Installation failed: %s%s%s\n", aow_setup_status_name(status),
                *result.error_msg ? ": " : "", result.error_msg);
        return 1;
    }
    printf("verified %zu/%zu files\n", result.manifest_report.matched,
           result.manifest_report.total);
    if (*result.receipt_path) printf("Receipt: %s\n", result.receipt_path);
    else puts("Receipt: none (verify-only)");
    return 0;
}
