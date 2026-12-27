/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aow_core.h"

#include <string.h>

struct aow_hashmap_entry {
    char *key;
    void *value;
    uint64_t hash;
    bool tombstone;
};

static unsigned char fold(unsigned char c)
{
    return c >= 'A' && c <= 'Z' ? (unsigned char)(c + ('a' - 'A')) : c;
}

static uint64_t hash_key(const char *key)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    const unsigned char *p = (const unsigned char *)key;
    while (*p != 0) {
        hash ^= fold(*p++);
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}

static bool keys_equal(const char *a, const char *b)
{
    const unsigned char *x = (const unsigned char *)a;
    const unsigned char *y = (const unsigned char *)b;
    while (*x != 0 && fold(*x) == fold(*y)) { ++x; ++y; }
    return *x == 0 && *y == 0;
}

static size_t find_slot(const aow_hashmap_t *map, const char *key, uint64_t hash, bool *found)
{
    size_t mask = map->capacity - 1;
    size_t index = (size_t)hash & mask;
    size_t first_tombstone = map->capacity, i;
    for (i = 0; i < map->capacity; ++i) {
        const struct aow_hashmap_entry *entry = &map->entries[index];
        if (entry->key != NULL) {
            if (entry->hash == hash && keys_equal(entry->key, key)) { *found = true; return index; }
        } else if (entry->tombstone) {
            if (first_tombstone == map->capacity) first_tombstone = index;
        } else {
            *found = false;
            return first_tombstone == map->capacity ? index : first_tombstone;
        }
        index = (index + 1) & mask;
    }
    *found = false;
    return first_tombstone;
}

static bool rehash(aow_hashmap_t *map, size_t capacity)
{
    struct aow_hashmap_entry *old = map->entries;
    size_t old_capacity = map->capacity, i;
    struct aow_hashmap_entry *entries;
    if (capacity == 0 || (capacity & (capacity - 1)) != 0) return false;
    entries = aow_calloc(capacity, sizeof *entries);
    if (entries == NULL) return false;
    map->entries = entries;
    map->capacity = capacity;
    map->tombstones = 0;
    for (i = 0; i < old_capacity; ++i) {
        if (old[i].key != NULL) {
            bool found;
            size_t slot = find_slot(map, old[i].key, old[i].hash, &found);
            map->entries[slot] = old[i];
        }
    }
    aow_free(old);
    return true;
}

void aow_hashmap_init(aow_hashmap_t *map, aow_hashmap_destroy_fn destroy_value)
{
    map->entries = NULL;
    map->capacity = 0;
    map->count = 0;
    map->tombstones = 0;
    map->destroy_value = destroy_value;
}

void aow_hashmap_destroy(aow_hashmap_t *map)
{
    size_t i;
    for (i = 0; i < map->capacity; ++i) {
        struct aow_hashmap_entry *entry = &map->entries[i];
        if (entry->key != NULL) {
            aow_free(entry->key);
            if (entry->value != NULL && map->destroy_value != NULL)
                map->destroy_value(entry->value);
        }
    }
    aow_free(map->entries);
    aow_hashmap_init(map, map->destroy_value);
}

bool aow_hashmap_set(aow_hashmap_t *map, const char *key, void *value)
{
    bool found;
    size_t slot;
    char *copy;
    uint64_t hash;
    if (key == NULL) return false;
    hash = hash_key(key);
    if (map->capacity != 0) {
        slot = find_slot(map, key, hash, &found);
        if (found) {
            void *old = map->entries[slot].value;
            map->entries[slot].value = value;
            if (old != NULL && old != value && map->destroy_value != NULL) map->destroy_value(old);
            return true;
        }
    }
    copy = aow_strdup(key);
    if (copy == NULL) return false;
    /* ceil(70% of capacity), without overflowing size_t. */
    if (map->capacity == 0 || map->count + map->tombstones + 1 >=
        (map->capacity / 10) * 7 + ((map->capacity % 10) * 7 + 9) / 10) {
        size_t capacity = map->capacity == 0 ? 16 : map->capacity;
        if (map->capacity != 0 && map->count >= map->capacity / 2) {
            if (capacity > SIZE_MAX / 2) { aow_free(copy); return false; }
            capacity *= 2;
        }
        if (!rehash(map, capacity)) { aow_free(copy); return false; }
    }
    slot = find_slot(map, key, hash, &found);
    if (slot == map->capacity) { aow_free(copy); return false; }
    if (map->entries[slot].tombstone) --map->tombstones;
    map->entries[slot].key = copy;
    map->entries[slot].value = value;
    map->entries[slot].hash = hash;
    map->entries[slot].tombstone = false;
    ++map->count;
    return true;
}

void *aow_hashmap_get(const aow_hashmap_t *map, const char *key)
{
    bool found;
    size_t slot;
    if (map->capacity == 0 || key == NULL) return NULL;
    slot = find_slot(map, key, hash_key(key), &found);
    return found ? map->entries[slot].value : NULL;
}

bool aow_hashmap_contains(const aow_hashmap_t *map, const char *key)
{
    bool found;
    if (map->capacity == 0 || key == NULL) return false;
    (void)find_slot(map, key, hash_key(key), &found);
    return found;
}

bool aow_hashmap_remove(aow_hashmap_t *map, const char *key)
{
    bool found;
    size_t slot;
    struct aow_hashmap_entry *entry;
    if (map->capacity == 0 || key == NULL) return false;
    slot = find_slot(map, key, hash_key(key), &found);
    if (!found) return false;
    entry = &map->entries[slot];
    aow_free(entry->key);
    entry->key = NULL;
    if (entry->value != NULL && map->destroy_value != NULL) map->destroy_value(entry->value);
    entry->value = NULL;
    entry->tombstone = true;
    --map->count;
    ++map->tombstones;
    return true;
}

size_t aow_hashmap_count(const aow_hashmap_t *map)
{
    return map->count;
}

aow_hashmap_iter_t aow_hashmap_iter_init(void)
{
    aow_hashmap_iter_t iter = {0};
    return iter;
}

bool aow_hashmap_iter_next(const aow_hashmap_t *map, aow_hashmap_iter_t *iter,
                          const char **key, void **value)
{
    while (iter->index < map->capacity) {
        const struct aow_hashmap_entry *entry = &map->entries[iter->index++];
        if (entry->key != NULL) {
            if (key != NULL) *key = entry->key;
            if (value != NULL) *value = entry->value;
            return true;
        }
    }
    return false;
}
