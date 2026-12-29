#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#endif
/* SPDX-License-Identifier: GPL-3.0-or-later */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "fmt/aow_fmt.h"
#include "platform/aow_platform.h"

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

#define AOW_INSPECT_MAX_FILE_BYTES (64u * 1024u * 1024u)

typedef enum { ILB, MLD, PFS, WAV } kind_t;

typedef struct {
    kind_t kind;
    bool dump;
    size_t files, failed;
    size_t slots, images, rendered, versions[41], classes[AOW_ILB_CLASS_NODE + 1];
    size_t languages, translations, frames;
    size_t framed, raw, stubs, saves, maps, campaigns;
} report_t;

static bool write_exclusive_file(const char *output, const void *data, size_t size)
{
#if defined(_WIN32)
    HANDLE h = CreateFileA(output, GENERIC_WRITE | DELETE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        fprintf(stderr, "%s: refusing to write (%lu)\n", output, (unsigned long)GetLastError());
        return false;
    }
    const unsigned char *bytes = data;
    size_t offset = 0;
    bool ok = true;
    while (offset < size) {
        DWORD chunk = size - offset > MAXDWORD ? MAXDWORD : (DWORD)(size - offset);
        DWORD written = 0;
        if (!WriteFile(h, bytes + offset, chunk, &written, NULL) || written == 0) {
            ok = false;
            break;
        }
        offset += written;
    }
    if (!ok) {
        FILE_DISPOSITION_INFO disp = {TRUE};
        SetFileInformationByHandle(h, FileDispositionInfo, &disp, sizeof disp);
    }
    if (!CloseHandle(h)) ok = false;
    return ok;
#else
    int fd = open(output, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0644);
    if (fd < 0) {
        fprintf(stderr, "%s: refusing to write (%s)\n", output, strerror(errno));
        return false;
    }
    const unsigned char *bytes = data;
    size_t offset = 0;
    bool ok = true;
    while (offset < size) {
        ssize_t written = write(fd, bytes + offset, size - offset);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) {
            ok = false;
            break;
        }
        offset += (size_t)written;
    }
    if (close(fd) != 0) ok = false;
    return ok;
#endif
}

static void usage(FILE *stream)
{
    fputs("Usage: aow_inspect <command> [arguments]\n"
          "  ilb-verify <file-or-dir>\n"
          "  ilb-dump-png <ilb-file> <slot-index> <out.png>\n"
          "  mld-verify <file-or-dir>\n"
          "  pfs-verify [--dump] <file-or-dir>\n"
          "  cfs-decompress <in-file> <out-file>\n"
          "  wav-verify <file-or-dir>\n"
          "  --help\n", stream);
}

static bool extension(const char *path, const char *suffix)
{
    const char *dot = strrchr(path, '.');
    if (!dot) return false;
    ++dot;
    while (*suffix) {
        if (tolower((unsigned char)*dot) != *suffix) return false;
        ++dot;
        ++suffix;
    }
    return !*dot;
}

static bool matches(kind_t kind, const char *path)
{
    switch (kind) {
    case ILB: return extension(path, "ilb");
    case MLD: return extension(path, "mld");
    case WAV: return extension(path, "wav");
    case PFS:
        return extension(path, "pfs") || extension(path, "hss") ||
               extension(path, "hsm") || extension(path, "csm") || extension(path, "cam");
    }
    return false;
}

static void count_image(report_t *report, const aow_ilb_image_t *image)
{
    ++report->images;
    ++report->classes[image->class_id];
    for (size_t i = 0; i < image->child_count; ++i)
        count_image(report, &image->children[i]);
}

static bool verify_ilb(const char *path, report_t *report)
{
    aow_ilb_t lib;
    if (!aow_ilb_load_file(path, &lib)) return false;
    ++report->versions[lib.version];
    report->slots += lib.slot_count;
    bool ok = true;
    for (size_t i = 0; i < lib.slot_count; ++i) {
        const aow_ilb_slot_t *slot = &lib.slots[i];
        if (slot->image.class_id) count_image(report, &slot->image);
        else if (slot->alias_index == AOW_ILB_NO_ALIAS) continue;
        uint8_t *rgba;
        uint32_t width, height;
        if (!aow_ilb_decode_rgba(&lib, slot->index, &rgba, &width, &height)) {
            fprintf(stderr, "%s: cannot render slot %" PRIu32 "\n", path, slot->index);
            ok = false;
            continue;
        }
        ++report->rendered;
        aow_free(rgba);
    }
    aow_ilb_free(&lib);
    return ok;
}

static bool dump_png(const char *path, const char *slot, const char *output)
{
    if (!isdigit((unsigned char)*slot)) return false;
    char *end;
    errno = 0;
    uintmax_t index = strtoumax(slot, &end, 10);
    if (errno || *end || index >= AOW_ILB_NO_ALIAS) return false;
    aow_ilb_t lib;
    if (!aow_ilb_load_file(path, &lib)) return false;
    uint8_t *rgba = NULL;
    uint32_t width, height;
    const aow_png_text_t text = {"Slot", slot};
    uint8_t *png_data = NULL;
    size_t png_size = 0;
    bool ok = aow_ilb_decode_rgba(&lib, (uint32_t)index, &rgba, &width, &height) &&
              aow_png_encode_rgba(rgba, width, height, (size_t)width * 4,
                                  &text, 1, &png_data, &png_size) &&
              write_exclusive_file(output, png_data, png_size);
    aow_free(png_data);
    aow_free(rgba);
    aow_ilb_free(&lib);
    return ok;
}

static bool verify_mld(const char *path, report_t *report)
{
    aow_mld_t *dict;
    if (!aow_mld_load_file(path, &dict)) return false;
    size_t languages = aow_mld_language_count(dict);
    size_t entries = aow_mld_entry_count(dict);
    bool ok = languages > 0 && languages <= UINT16_MAX && entries <= UINT16_MAX;
    for (size_t i = 0; ok && i < languages; ++i)
        ok = aow_mld_language_info(dict, i) != NULL;
    if (ok) {
        printf("%s languages=%zu translations=%zu\n", path, languages, entries);
        report->languages += languages;
        report->translations += entries;
    }
    aow_mld_free(dict);
    return ok;
}

static bool verify_wav(const char *path, report_t *report)
{
    aow_wav_t wav;
    if (!aow_wav_load_file(path, &wav)) return false;
    printf("%s format_tag=%u sample_rate=%" PRIu32 " channels=%u bits_per_sample=%u frames=%zu\n",
           path, (unsigned)wav.format_tag, wav.sample_rate, (unsigned)wav.channels,
           (unsigned)wav.bits_per_sample, wav.frame_count);
    report->frames += wav.frame_count;
    aow_wav_free(&wav);
    return true;
}

static bool root_table(const char *path, aow_fmt_bytes_t view, bool dump)
{
    aow_pfs_reader_t reader;
    if (!aow_pfs_reader_init(&reader, view.data, view.size)) return false;
    bool ok = true;
    if (dump) {
        printf("%s properties=%zu\n", path, aow_pfs_reader_count(&reader));
        ok = aow_pfs_dump_table(&reader, stdout);
    }
    aow_pfs_reader_destroy(&reader);
    return ok;
}

static bool verify_storage(const char *path, const uint8_t *data, size_t size,
                           report_t *report)
{
    aow_fmt_bytes_t view = {data, size};
    size_t *counter = NULL;
    if (extension(path, "pfs")) {
        if (aow_pfs_verify_crc_file(data, size, &view)) {
            counter = &report->framed;
        } else if (size == 5 && !memcmp(data, "\0\0\0\0\0", 5)) {
            counter = &report->stubs;
        } else {
            /* CRC32(payload || little-endian CRC32(payload)) has a fixed residue.
             * A surviving prefix or trailer identifies a damaged frame. */
            if (size >= 4 && !memcmp(data, "\x1c\xdf\x44\x21", 4)) return false;
            if (size > 8) {
                aow_reader_t tail;
                uint32_t crc;
                aow_reader_init(&tail, data + size - 4, 4);
                if (!aow_reader_read_u32(&tail, &crc) || crc == aow_crc32(data + 4, size - 8))
                    return false;
            }
            if (size > 1 && data[0] == 0) return false;
            counter = &report->raw;
        }
    } else if (extension(path, "hss")) {
        if (!aow_pfs_verify_single_crc(data, size, &view)) return false;
        counter = &report->saves;
    } else if (extension(path, "cam")) {
        counter = &report->campaigns;
    } else {
        static const uint8_t header[] = {16, 0, 0, 0, 'H', 'S', 'M', 0};
        if (size < 16 || memcmp(data, header, sizeof(header))) return false;
        view.data += 16;
        view.size -= 16;
        counter = &report->maps;
    }
    if (!root_table(path, view, report->dump)) return false;
    if (counter) ++(*counter);
    return true;
}

static bool verify_pfs(const char *path, report_t *report)
{
    uint8_t *data;
    size_t size;
    if (!aow_file_read_all(path, AOW_INSPECT_MAX_FILE_BYTES, &data, &size)) return false;
    bool map = extension(path, "hsm") || extension(path, "csm");
    bool ok = true;
    if (map || (extension(path, "cam") && aow_cfs_is_compressed(data, size))) {
        uint8_t *unpacked = NULL;
        size_t length = 0;
        ok = aow_cfs_decompress(data, size, AOW_CFS_DEFAULT_MAX_OUTPUT, &unpacked, &length);
        aow_free(data);
        data = unpacked;
        size = length;
    }
    ok = ok && verify_storage(path, data, size, report);
    aow_free(data);
    return ok;
}

static bool decompress(const char *path, const char *output)
{
    uint8_t *input, *data = NULL;
    size_t size, length;
    if (!aow_file_read_all(path, AOW_INSPECT_MAX_FILE_BYTES, &input, &size)) return false;
    bool ok = aow_cfs_decompress(input, size, AOW_CFS_DEFAULT_MAX_OUTPUT, &data, &length) &&
              write_exclusive_file(output, data, length);
    aow_free(data);
    aow_free(input);
    return ok;
}

static bool verify_file(const char *path, report_t *report)
{
    ++report->files;
    bool ok = false;
    switch (report->kind) {
    case ILB: ok = verify_ilb(path, report); break;
    case MLD: ok = verify_mld(path, report); break;
    case PFS: ok = verify_pfs(path, report); break;
    case WAV: ok = verify_wav(path, report); break;
    }
    if (!ok) {
        ++report->failed;
        fprintf(stderr, "%s: verification failed\n", path);
    }
    return ok;
}

static bool walk(const char *path, report_t *report, unsigned depth)
{
    aow_dir_list_t list;
    if (depth >= 128 || !aow_dir_list(path, &list)) {
        fprintf(stderr, "%s: cannot traverse directory\n", path);
        return false;
    }
    bool ok = true;
    for (size_t i = 0; i < list.count; ++i) {
        const aow_dir_entry_t *entry = &list.items[i];
        if (!entry->is_dir && !matches(report->kind, entry->name)) continue;
        char *child = aow_path_join(path, entry->name);
        if (!child) {
            ok = false;
            break;
        }
        bool valid = entry->is_dir ? walk(child, report, depth + 1) : verify_file(child, report);
        if (!valid) ok = false;
        aow_free(child);
    }
    aow_dir_list_free(&list);
    return ok;
}

static bool verify(const char *path, report_t *report)
{
    bool ok;
    if (aow_path_is_dir(path)) ok = walk(path, report, 0);
    else if (aow_path_is_file(path) && matches(report->kind, path))
        ok = verify_file(path, report);
    else ok = false;
    if (!report->files) {
        fprintf(stderr, "%s: no matching files\n", path);
        return false;
    }
    printf("files=%zu failed=%zu", report->files, report->failed);
    switch (report->kind) {
    case ILB:
        printf(" slots=%zu images=%zu rendered=%zu\n", report->slots,
               report->images, report->rendered);
        printf("v1.5=%zu v2.0=%zu v3.0=%zu v4.0=%zu\nclasses",
               report->versions[15], report->versions[20],
               report->versions[30], report->versions[40]);
        for (unsigned i = 1; i <= AOW_ILB_CLASS_NODE; ++i)
            if (report->classes[i]) printf(" 0x%02x=%zu", i, report->classes[i]);
        break;
    case MLD:
        printf(" language_slots=%zu translations=%zu", report->languages, report->translations);
        break;
    case PFS:
        printf(" pfs_crc=%zu pfs_raw=%zu pfs_stub=%zu hss=%zu maps=%zu cam=%zu",
               report->framed, report->raw, report->stubs, report->saves,
               report->maps, report->campaigns);
        break;
    case WAV: printf(" frames=%zu", report->frames); break;
    }
    putchar('\n');
    return ok && fflush(stdout) == 0 && !ferror(stdout);
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--help")) {
        usage(stdout);
        return 0;
    }
    if (argc < 3) {
        usage(stderr);
        return 2;
    }
    const char *command = argv[1];
    report_t report = {0};
    if (!strcmp(command, "ilb-dump-png") && argc == 5) {
        if (dump_png(argv[2], argv[3], argv[4])) return 0;
        fprintf(stderr, "Cannot export %s slot %s to %s\n", argv[2], argv[3], argv[4]);
        return 1;
    }
    if (!strcmp(command, "cfs-decompress") && argc == 4) {
        if (decompress(argv[2], argv[3])) return 0;
        fprintf(stderr, "Cannot decompress %s to %s\n", argv[2], argv[3]);
        return 1;
    }
    if (!strcmp(command, "ilb-verify")) report.kind = ILB;
    else if (!strcmp(command, "mld-verify")) report.kind = MLD;
    else if (!strcmp(command, "wav-verify")) report.kind = WAV;
    else if (!strcmp(command, "pfs-verify")) {
        report.kind = PFS;
        report.dump = !strcmp(argv[2], "--dump");
    } else {
        usage(stderr);
        return 2;
    }
    if (argc != 3 + report.dump) {
        usage(stderr);
        return 2;
    }
    return verify(argv[argc - 1], &report) ? 0 : 1;
}
