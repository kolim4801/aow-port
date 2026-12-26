/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aow_fmt.h"
#include "platform/aow_platform.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *native, *form, *component;
    const char **values;
    size_t order, first;
} row_t;

struct aow_mld {
    aow_arena_t strings;
    aow_mld_language_t *languages;
    row_t *rows;
    size_t language_count, entry_count;
    bool form, component;
};

typedef struct {
    const uint8_t *pos;
    size_t left;
    unsigned version;
    bool little, ansi;
    aow_arena_t *arena;
} cursor_t;

static bool skip(cursor_t *c, size_t n)
{
    if (n > c->left) return false;
    c->pos += n;
    c->left -= n;
    return true;
}

static bool byte(cursor_t *c, uint8_t *out)
{
    if (!c->left) return false;
    *out = *c->pos;
    return skip(c, 1);
}

static uint16_t unit(const uint8_t *p, bool little)
{
    return little ? (uint16_t)(p[0] | p[1] << 8) : (uint16_t)(p[1] | p[0] << 8);
}

static bool word(cursor_t *c, uint16_t *out)
{
    if (c->left < 2) return false;
    *out = unit(c->pos, c->little);
    return skip(c, 2);
}

static uint32_t offset32(const uint8_t *p, bool little)
{
    uint32_t a = unit(p, little), b = unit(p + 2, little);
    return little ? a | (b << 16) : (a << 16) | b;
}

static uint32_t cp1252(uint8_t b)
{
    static const uint16_t high[32] = {
        0x20ac,0xfffd,0x201a,0x0192,0x201e,0x2026,0x2020,0x2021,
        0x02c6,0x2030,0x0160,0x2039,0x0152,0xfffd,0x017d,0xfffd,
        0xfffd,0x2018,0x2019,0x201c,0x201d,0x2022,0x2013,0x2014,
        0x02dc,0x2122,0x0161,0x203a,0x0153,0xfffd,0x017e,0x0178
    };
    return b >= 128 && b < 160 ? high[b - 128] : b;
}

static uint8_t *put_utf8(uint8_t *p, uint32_t cp)
{
    if (cp < 0x80) {
        *p++ = (uint8_t)cp;
    } else {
        if (cp < 0x800) {
            *p++ = (uint8_t)(0xc0 | (cp >> 6));
        } else {
            if (cp < 0x10000) {
                *p++ = (uint8_t)(0xe0 | (cp >> 12));
            } else {
                *p++ = (uint8_t)(0xf0 | (cp >> 18));
                *p++ = (uint8_t)(0x80 | ((cp >> 12) & 63));
            }
            *p++ = (uint8_t)(0x80 | ((cp >> 6) & 63));
        }
        *p++ = (uint8_t)(0x80 | (cp & 63));
    }
    return p;
}

/* A NULL destination validates the field without retaining locale or info text. */
static bool units(cursor_t *c, size_t count, const char **out)
{
    size_t width = c->ansi ? 1 : 2;
    if (count > c->left / width || count > (SIZE_MAX - 1) / 3) return false;
    uint8_t *dest = NULL;
    if (out && count) {
        dest = aow_arena_alloc(c->arena, count * 3 + 1, 1);
        if (!dest) return false;
        *out = (const char *)dest;
    } else if (out) {
        *out = "";
    }
    for (size_t i = 0; i < count; ++i) {
        uint32_t cp = c->ansi ? cp1252(c->pos[i]) : unit(c->pos + 2 * i, c->little);
        if (cp >= 0xd800 && cp <= 0xdbff) {
            if (++i == count) return false;
            uint32_t low = unit(c->pos + 2 * i, c->little);
            if (low < 0xdc00 || low > 0xdfff) return false;
            cp = 0x10000 + ((cp - 0xd800) << 10) + low - 0xdc00;
        } else if (cp >= 0xdc00 && cp <= 0xdfff) {
            return false;
        }
        /* ResStr contains embedded NULs. Keep later characters visible to C callers. */
        if (!cp) cp = 0xfffd;
        if (dest) dest = put_utf8(dest, cp);
    }
    if (dest) *dest = 0;
    return skip(c, count * width);
}

static bool string_read(cursor_t *c, const char **out)
{
    uint16_t count;
    return word(c, &count) && units(c, count, out);
}

static bool strings_skip(cursor_t *c, size_t count)
{
    for (size_t i = 0; i < count; ++i)
        if (!string_read(c, NULL)) return false;
    return true;
}

static bool language_id(cursor_t *c, aow_mld_language_t *lang)
{
    lang->iso_language = lang->iso_country = lang->metadata_b = "";
    return word(c, &lang->lang_id) &&
           (c->version == 1 || units(c, 2, &lang->iso_language)) &&
           word(c, &lang->sublang_id) &&
           (c->version == 1 || units(c, 2, &lang->iso_country));
}

static bool language_read(cursor_t *c, aow_mld_language_t *lang)
{
    return language_id(c, lang) && string_read(c, &lang->metadata_a) &&
           (c->version == 1 || string_read(c, &lang->metadata_b)) &&
           (c->version < 3 || word(c, &lang->extension)) &&
           word(c, &lang->code_page) && byte(c, &lang->options) &&
           string_read(c, &lang->name) && string_read(c, &lang->local_name) &&
           string_read(c, &lang->metadata_e) && byte(c, &lang->charset);
}

static bool locale_read(cursor_t *c)
{
    aow_mld_language_t id = {0};
    uint8_t flag;
    if (!language_id(c, &id) || (c->version == 3 && !word(c, &id.extension)) ||
        !word(c, &id.code_page) || !byte(c, &flag) || flag > 1 ||
        !strings_skip(c, 6) || !skip(c, 1) || !string_read(c, NULL) || !skip(c, 3))
        return false;
    for (unsigned i = 0; i < 3; ++i)
        if (!units(c, 1, NULL)) return false;
    return strings_skip(c, 2) && units(c, 1, NULL) && strings_skip(c, 2) &&
           byte(c, &flag) && flag <= 1 && skip(c, 6) && strings_skip(c, 24 + 14);
}

static bool records(cursor_t *section, size_t count, aow_mld_language_t *languages)
{
    for (size_t i = 0; i < count; ++i) {
        cursor_t record = *section;
        if (section->version == 3) {
            uint16_t size;
            if (!word(&record, &size) || size < 2 || !skip(section, size)) return false;
            record.left = size - 2;
        }
        if (languages ? !language_read(&record, &languages[i]) : !locale_read(&record))
            return false;
        if (section->version < 3) *section = record;
    }
    return section->left == 0;
}

static bool info_read(cursor_t *c)
{
    uint16_t users, year;
    uint8_t day, month, hour, minute, second;
    if (!strings_skip(c, 2) || !word(c, &users) || !strings_skip(c, users) ||
        !byte(c, &day) || !byte(c, &month) || !word(c, &year) ||
        !byte(c, &hour) || !byte(c, &minute) || !byte(c, &second) || c->left)
        return false;
    if (hour > 23 || minute > 59 || second > 59) return false;
    if (!day && !month && !year) return true;
    static const unsigned days[] = {0,31,28,31,30,31,30,31,31,30,31,30,31};
    bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    return month && month <= 12 && day && day <= days[month] + (month == 2 && leap);
}

static int key_compare(const row_t *a, const row_t *b)
{
    int result = strcmp(a->native, b->native);
    if (!result) result = strcmp(a->form, b->form);
    if (!result) result = strcmp(a->component, b->component);
    return result;
}

static int row_compare(const void *left, const void *right)
{
    const row_t *a = left, *b = right;
    int result = key_compare(a, b);
    if (result) return result;
    return (a->order > b->order) - (a->order < b->order);
}

static bool translations(cursor_t *c, aow_mld_t *d)
{
    size_t fields = d->language_count + d->form + d->component;
    if (d->entry_count > c->left / 2 / fields) return false;
    if (!d->entry_count) return !c->left;
    d->rows = aow_calloc(d->entry_count, sizeof(row_t));
    if (!d->rows) return false;
    for (size_t i = 0; i < d->entry_count; ++i) {
        row_t *row = &d->rows[i];
        row->order = i;
        row->form = row->component = "";
        if (!string_read(c, &row->native) ||
            (d->form && !string_read(c, &row->form)) ||
            (d->component && !string_read(c, &row->component))) return false;
        row->values = aow_arena_alloc(&d->strings, d->language_count * sizeof(const char *),
                                      _Alignof(const char *));
        if (!row->values) return false;
        row->values[0] = row->native;
        for (size_t j = 1; j < d->language_count; ++j)
            if (!string_read(c, &row->values[j])) return false;
    }
    if (c->left) return false;
    qsort(d->rows, d->entry_count, sizeof(row_t), row_compare);
    /* Keep file-order fallback at the start of each native-key range. */
    for (size_t i = 0; i < d->entry_count;) {
        size_t start = i, first = i;
        while (++i < d->entry_count && !strcmp(d->rows[start].native, d->rows[i].native))
            if (d->rows[i].order < d->rows[first].order) first = i;
        d->rows[start].first = first;
    }
    return true;
}

static bool parse(const uint8_t *data, size_t size, aow_mld_t *d)
{
    if (!data || size < 42 || memcmp(data, "MLD", 3) || data[3] < 1 || data[3] > 3 ||
        data[4] > 1 || data[6] > 3 || (data[3] > 1 && data[7])) return false;
    unsigned encoding = data[data[3] == 1 ? 7 : 5];
    if (encoding > 1) return false;
    bool little = data[4] != 0;
    d->form = data[6] == 1 || data[6] == 3;
    d->component = data[6] == 1 || data[6] == 2;
    uint16_t count[4] = {0};
    size_t start[4] = {0};
    size_t earliest = size;
    for (unsigned i = 0; i < (data[3] == 1 ? 3u : 4u); ++i) {
        count[i] = unit(data + 12 + i * 6, little);
        start[i] = offset32(data + 14 + i * 6, little);
        if (!count[i] && !start[i]) continue;
        if (i == 1 && !count[i] && start[i] == size) {
            start[i] = 0;
            continue;
        }
        if (!count[i] || start[i] < 42 || start[i] >= size) return false;
        if (start[i] < earliest) earliest = start[i];
    }
    if (!count[0] || earliest != 42) return false;
    cursor_t section[4] = {0};
    for (unsigned i = 0; i < 4; ++i) {
        if (!start[i]) continue;
        size_t end = size;
        for (unsigned j = 0; j < 4; ++j) {
            if (i != j && start[j] == start[i]) return false;
            if (start[j] > start[i] && start[j] < end) end = start[j];
        }
        section[i] = (cursor_t){data + start[i], end - start[i], data[3],
                                little, encoding != 0, &d->strings};
    }
    if (section[3].left != count[3] || count[0] > section[0].left / 14) return false;
    d->language_count = count[0];
    d->entry_count = count[1];
    d->languages = aow_calloc(count[0], sizeof(*d->languages));
    return d->languages && records(&section[0], count[0], d->languages) &&
           translations(&section[1], d) && records(&section[2], count[2], NULL) &&
           (!count[3] || info_read(&section[3]));
}

void aow_mld_free(aow_mld_t *d)
{
    if (!d) return;
    aow_arena_destroy(&d->strings);
    aow_free(d->languages);
    aow_free(d->rows);
    aow_free(d);
}

bool aow_mld_load(const void *data, size_t size, aow_mld_t **out)
{
    if (!out) return false;
    *out = NULL;
    aow_mld_t *d = aow_calloc(1, sizeof(*d));
    if (!d) return false;
    aow_arena_init(&d->strings, 16384);
    if (!parse(data, size, d)) {
        aow_mld_free(d);
        return false;
    }
    *out = d;
    return true;
}

bool aow_mld_load_file(const char *path, aow_mld_t **out)
{
    if (!out) return false;
    *out = NULL;
    uint8_t *data;
    size_t size;
    if (!path || !aow_file_read_all(path, 0, &data, &size)) return false;
    bool ok = aow_mld_load(data, size, out);
    aow_free(data);
    return ok;
}

size_t aow_mld_language_count(const aow_mld_t *d)
{
    return d ? d->language_count : 0;
}

size_t aow_mld_entry_count(const aow_mld_t *d)
{
    return d ? d->entry_count : 0;
}

const aow_mld_language_t *aow_mld_language_info(const aow_mld_t *d, size_t language)
{
    return d && language < d->language_count ? &d->languages[language] : NULL;
}

static const char *translate(const aow_mld_t *d, size_t language, const char *native,
                             const char *form, const char *component, bool exact)
{
    if (!d || !native || !language || language >= d->language_count) return native;
    row_t key = {.native = native, .form = d->form && form ? form : "",
                 .component = d->component && component ? component : ""};
    size_t low = 0, high = d->entry_count;
    while (low < high) {
        size_t mid = low + (high - low) / 2;
        if (key_compare(&d->rows[mid], &key) < 0) low = mid + 1;
        else high = mid;
    }
    if (low == d->entry_count) return native;
    const row_t *row = &d->rows[low];
    if (key_compare(row, &key)) {
        if (exact || strcmp(row->native, native)) return native;
        row = &d->rows[row->first];
    }
    const char *value = row->values[language];
    return *value ? value : native;
}

const char *aow_mld_translate(const aow_mld_t *d, size_t language, const char *native)
{
    return translate(d, language, native, NULL, NULL, false);
}

const char *aow_mld_translate_ctx(const aow_mld_t *d, size_t language,
                                  const char *native, const char *form,
                                  const char *component)
{
    return translate(d, language, native, form, component, true);
}
