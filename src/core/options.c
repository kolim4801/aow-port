/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aow_core.h"

#include <errno.h>
#include <float.h>
#include <inttypes.h>
#include <limits.h>
#include <locale.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

void aow_options_defaults(aow_options_t *options)
{
    *options = (aow_options_t){
        .display = { .width = 1280, .height = 720, .vsync = true,
                     .aspect_mode = "widescreen_expand", .ui_scale = 100, .zoom = 1.0,
                     .crt_mode = "none", .renderer = "auto" },
        .audio = { .master_volume = 80, .music_volume = 70, .sfx_volume = 85,
                   .music_source = "auto", .sample_rate = 44100 },
        .input = { .edge_scroll = true, .scroll_speed = 100,
                   .controller_enabled = true, .touch_enabled = true, .radial_menu = true },
        .gameplay = { .autosave_slots = 5, .sim_hz = 20 }
    };
}

void aow_options_free(aow_options_t *options)
{
    for (size_t i = 0; i < options->mods.count; ++i)
        aow_free(options->mods.enabled[i]);
    options->mods.count = 0;
    for (size_t i = 0; i < AOW_OPTIONS_MAX_MODS; ++i)
        options->mods.enabled[i] = NULL;
}

enum kind { FLAG, STRING, POSITIVE, SPEED, SCALE, ZOOM, VOLUME, SLOTS, HZ, MODS };
struct field {
    const char *section, *key;
    enum kind kind;
    size_t offset;
};

#define FIELD(s, k, t) { #s, #k, t, offsetof(aow_options_t, s.k) }
static const struct field fields[] = {
    FIELD(display, width, POSITIVE), FIELD(display, height, POSITIVE),
    FIELD(display, fullscreen, FLAG), FIELD(display, vsync, FLAG),
    FIELD(display, aspect_mode, STRING), FIELD(display, ui_scale, SCALE),
    FIELD(display, zoom, ZOOM), FIELD(display, crt_shader, FLAG),
    FIELD(display, crt_mode, STRING), FIELD(display, renderer, STRING),
    FIELD(audio, master_volume, VOLUME), FIELD(audio, music_volume, VOLUME),
    FIELD(audio, sfx_volume, VOLUME), FIELD(audio, muted, FLAG),
    FIELD(audio, music_source, STRING), FIELD(audio, sample_rate, POSITIVE),
    FIELD(input, edge_scroll, FLAG), FIELD(input, scroll_speed, SPEED),
    FIELD(input, controller_enabled, FLAG), FIELD(input, touch_enabled, FLAG),
    FIELD(input, radial_menu, FLAG), FIELD(gameplay, vanilla_rules, FLAG),
    FIELD(gameplay, smart_ai, FLAG), FIELD(gameplay, simultaneous_turns, FLAG),
    FIELD(gameplay, autosave_slots, SLOTS), FIELD(gameplay, sim_hz, HZ),
    FIELD(mods, enabled, MODS)
};
#undef FIELD
#define FIELD_COUNT (sizeof fields / sizeof fields[0])

static const char *space(const char *p)
{
    return p + strspn(p, " \t");
}

static const char *layout(const char *p)
{
    for (;;) {
        p += strspn(p, " \t\r\n");
        if (*p != '#') return p;
        p += strcspn(p, "\r\n");
    }
}

static const char *bare(const char *p)
{
    return p + strspn(p, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-");
}

static bool matches(const char *start, const char *end, const char *name)
{
    size_t n = (size_t)(end - start);
    return strlen(name) == n && memcmp(start, name, n) == 0;
}

static const char *quoted(const char *p, char *out, size_t capacity)
{
    char delimiter = *p++;
    if (delimiter != '"' && delimiter != '\'') return NULL;
    while (*p != delimiter) {
        unsigned char c = (unsigned char)*p++;
        if ((c < 32 && c != '\t') || c == 127) return NULL;
        if (c == '\\' && delimiter == '"') {
            switch (*p++) {
            case '\\': c = '\\'; break;
            case '"': c = '"'; break;
            case 'n': c = '\n'; break;
            case 't': c = '\t'; break;
            case 'r': c = '\r'; break;
            default: return NULL;
            }
        }
        if (capacity <= 1) return NULL;
        *out++ = (char)c;
        --capacity;
    }
    *out = '\0';
    return p + 1;
}

static const char *mod_list(const char *p, aow_options_t *options)
{
    if (*p != '[') return NULL;
    p = layout(p + 1);
    while (*p != ']') {
        if ((*p != '"' && *p != '\'') || options->mods.count == AOW_OPTIONS_MAX_MODS) return NULL;
        char delimiter = *p;
        const char *end = p + 1;
        while (*end && *end != delimiter) {
            if (*end == '\\' && delimiter == '"' && end[1]) ++end;
            ++end;
        }
        if (!*end) return NULL;
        size_t capacity = (size_t)(end - p);
        char *name = aow_malloc(capacity);
        if (!name) return NULL;
        options->mods.enabled[options->mods.count++] = name;
        p = quoted(p, name, capacity);
        if (!p) return NULL;
        p = layout(p);
        if (*p == ']') break;
        if (*p != ',') return NULL;
        p = layout(p + 1);
    }
    return p + 1;
}

/* Skip an unfamiliar value without interpreting keys inside nested arrays. */
static const char *skip_value(const char *p)
{
    size_t depth = 0;
    const char *start = p;
    while (*p) {
        if (*p == '#' || *p == '\n' || *p == '\r') {
            if (!depth) break;
            p = layout(p);
        } else if (*p == '"' || *p == '\'') {
            char delimiter = *p++;
            while (*p != delimiter) {
                if (!*p || *p == '\n' || *p == '\r') return NULL;
                if (*p == '\\' && delimiter == '"' && p[1]) ++p;
                ++p;
            }
            ++p;
        } else {
            if (*p == '[' || *p == '{') ++depth;
            if (*p == ']' || *p == '}') {
                if (!depth) return NULL;
                --depth;
            }
            ++p;
        }
    }
    return depth || p == start ? NULL : p;
}

static bool digit(char c)
{
    return c >= '0' && c <= '9';
}

static const char *digits(const char *p)
{
    while (digit(*p) || (*p == '_' && digit(p[1]))) {
        if (*p == '_') ++p;
        ++p;
    }
    return p;
}

static const char *number(const char *p, enum kind kind, void *target)
{
    const char *start = p;
    if (*p == '+' || *p == '-') ++p;
    if (!digit(*p) || (*p == '0' && (digit(p[1]) || p[1] == '_'))) return NULL;
    p = digits(p);
    if (kind == ZOOM) {
        const char *point = p;
        if (*p == '.') {
            if (!digit(*++p)) return NULL;
            p = digits(p);
        }
        if (*p == 'e' || *p == 'E') {
            ++p;
            if (*p == '+' || *p == '-') ++p;
            if (!digit(*p)) return NULL;
            p = digits(p);
        }
        /* Convert TOML's decimal point without changing the process locale. */
        const char *decimal = localeconv()->decimal_point;
        size_t n = (size_t)(p - start), d = strlen(decimal);
        char *buf = aow_malloc(n + d + 1);
        if (!buf) return NULL;
        size_t used = 0;
        for (const char *q = start; q < p; ++q) {
            if (*q == '_') continue;
            if (q == point && *q == '.') {
                memcpy(buf + used, decimal, d);
                used += d;
            } else buf[used++] = *q;
        }
        n = used;
        buf[n] = '\0';
        char *end;
        double zoom = strtod(buf, &end);
        bool valid = end == buf + n && isfinite(zoom);
        aow_free(buf);
        if (!valid) return NULL;
        *(double *)target = zoom < 0.5 ? 0.5 : zoom > 4.0 ? 4.0 : zoom;
        return p;
    }
    errno = 0;
    char *end;
    size_t n = (size_t)(p - start), used = 0;
    char *buf = aow_malloc(n + 1);
    if (!buf) return NULL;
    for (const char *q = start; q < p; ++q) if (*q != '_') buf[used++] = *q;
    buf[used] = '\0';
    intmax_t value = strtoimax(buf, &end, 10);
    bool valid = errno != ERANGE && end == buf + used;
    aow_free(buf);
    if (!valid) return NULL;
    switch (kind) {
    case SCALE: value = value < 100 ? 100 : value > 150 ? 150 : value; break;
    case VOLUME: value = value < 0 ? 0 : value > 100 ? 100 : value; break;
    case HZ: if (value != 20 && value != 60) return NULL; break;
    case SLOTS: if (value < 1 || value > 16) return NULL; break;
    case POSITIVE: if (value <= 0) return NULL; break;
    default: break;
    }
    if (value < 0 || (uintmax_t)value > UINT_MAX) return NULL;
    *(unsigned *)target = (unsigned)value;
    return p;
}

static const char *read_field(const char *p, const struct field *field,
                              aow_options_t *options)
{
    void *target = (unsigned char *)options + field->offset;
    switch (field->kind) {
    case FLAG:
        if (strncmp(p, "true", 4) == 0) {
            *(bool *)target = true;
            return p + 4;
        }
        if (strncmp(p, "false", 5) != 0) return NULL;
        *(bool *)target = false;
        return p + 5;
    case STRING: return quoted(p, target, AOW_OPTIONS_MODE_SIZE);
    case MODS: return mod_list(p, options);
    default: return number(p, field->kind, target);
    }
}

bool aow_options_parse(aow_options_t *options, const char *text)
{
    if (!options || !text) return false;
    aow_options_t temp;
    aow_options_defaults(&temp);
    bool seen[FIELD_COUNT] = {false};
    const char *section = text, *section_end = text;
    const char *p = layout(text);
    while (*p) {
        if (*p == '[') {
            section = space(p + 1);
            section_end = bare(section);
            if (section == section_end) goto fail;
            p = space(section_end);
            while (*p == '.') {
                const char *part = space(p + 1);
                section_end = bare(part);
                if (part == section_end) goto fail;
                p = space(section_end);
            }
            if (*p != ']') goto fail;
            ++p;
        } else {
            const char *key = p, *end = bare(p);
            if (end == key) goto fail;
            p = space(end);
            if (*p != '=') goto fail;
            p = space(p + 1);
            size_t i;
            for (i = 0; i < FIELD_COUNT; ++i) {
                if (matches(section, section_end, fields[i].section) &&
                    matches(key, end, fields[i].key)) break;
            }
            if (i == FIELD_COUNT) {
                p = skip_value(p);
            } else {
                if (seen[i]) goto fail;
                seen[i] = true;
                p = read_field(p, &fields[i], &temp);
            }
            if (!p) goto fail;
        }
        p = space(p);
        if (*p && *p != '#' && *p != '\r' && *p != '\n') goto fail;
        p = layout(p);
    }
    aow_options_free(options);
    *options = temp;
    return true;
fail:
    aow_options_free(&temp);
    return false;
}

bool aow_options_load(aow_options_t *options, const char *path)
{
    const size_t limit = 1024U * 1024U;
    if (!options || !path) return false;
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    char *buf = aow_malloc(limit + 1);
    size_t n = buf ? fread(buf, 1, limit + 1, file) : 0;
    bool ok = buf && n <= limit && !ferror(file) && !memchr(buf, 0, n);
    if (fclose(file) != 0) ok = false;
    if (ok) {
        buf[n] = '\0';
        ok = aow_options_parse(options, buf);
    }
    aow_free(buf);
    return ok;
}

static void append(aow_writer_t *writer, const char *text)
{
    aow_writer_write_bytes(writer, text, strlen(text));
}

static bool write_string(aow_writer_t *writer, const char *s)
{
    if (!s) return false;
    append(writer, "\"");
    for (; *s; ++s) {
        switch (*s) {
        case '\\': append(writer, "\\\\"); break;
        case '"': append(writer, "\\\""); break;
        case '\n': append(writer, "\\n"); break;
        case '\t': append(writer, "\\t"); break;
        case '\r': append(writer, "\\r"); break;
        default:
            if ((unsigned char)*s < 32 || *s == 127) return false;
            aow_writer_write_u8(writer, (uint8_t)*s);
        }
    }
    append(writer, "\"");
    return !aow_writer_error(writer);
}

static bool write_field(aow_writer_t *writer, const struct field *field,
                        const aow_options_t *options)
{
    const void *value = (const unsigned char *)options + field->offset;
    char buf[DBL_DECIMAL_DIG + 48];
    int n;
    switch (field->kind) {
    case FLAG:
        append(writer, *(const bool *)value ? "true" : "false");
        break;
    case STRING:
        return memchr(value, 0, AOW_OPTIONS_MODE_SIZE) && write_string(writer, value);
    case MODS:
        append(writer, "[");
        for (size_t i = 0; i < options->mods.count; ++i) {
            if (i) append(writer, ", ");
            if (!write_string(writer, options->mods.enabled[i])) return false;
        }
        append(writer, "]");
        break;
    case ZOOM: {
        if (!isfinite(options->display.zoom)) return false;
        n = snprintf(buf, sizeof buf, "%.*g", DBL_DECIMAL_DIG, options->display.zoom);
        if (n < 0 || (size_t)n >= sizeof buf) return false;
        const char *decimal = localeconv()->decimal_point;
        char *point = strstr(buf, decimal);
        if (point) {
            aow_writer_write_bytes(writer, buf, (size_t)(point - buf));
            append(writer, ".");
            append(writer, point + strlen(decimal));
        } else {
            append(writer, buf);
            if (!strpbrk(buf, "eE")) append(writer, ".0");
        }
        break;
    }
    default:
        n = snprintf(buf, sizeof buf, "%u", *(const unsigned *)value);
        if (n < 0 || (size_t)n >= sizeof buf) return false;
        append(writer, buf);
    }
    return !aow_writer_error(writer);
}

char *aow_options_serialize(const aow_options_t *options)
{
    if (!options || options->mods.count > AOW_OPTIONS_MAX_MODS) return NULL;
    aow_writer_t writer;
    aow_writer_init(&writer);
    for (size_t i = 0; i < FIELD_COUNT; ++i) {
        if (!i || strcmp(fields[i - 1].section, fields[i].section) != 0) {
            append(&writer, i ? "\n[" : "[");
            append(&writer, fields[i].section);
            append(&writer, "]\n");
        }
        append(&writer, fields[i].key);
        append(&writer, " = ");
        if (!write_field(&writer, &fields[i], options)) goto fail;
        append(&writer, "\n");
    }
    if (!aow_writer_write_u8(&writer, 0)) goto fail;
    return (char *)aow_writer_detach(&writer, NULL);
fail:
    aow_writer_destroy(&writer);
    return NULL;
}

bool aow_options_save(const aow_options_t *options, const char *path)
{
    if (!path) return false;
    char *text = aow_options_serialize(options);
    if (!text) return false;
    FILE *file = fopen(path, "wb");
    size_t n = strlen(text);
    bool ok = file && fwrite(text, 1, n, file) == n;
    if (file && fflush(file) != 0) ok = false;
    if (file && fclose(file) != 0) ok = false;
    aow_free(text);
    return ok;
}
