/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aow_core.h"

#include <stdlib.h>
#include <string.h>

static aow_oom_fn oom_hook;
static void *oom_userdata;

static void *allocation_failed(size_t size)
{
    if (oom_hook)
        oom_hook(size, oom_userdata);
    return NULL;
}

void aow_set_oom_hook(aow_oom_fn hook, void *userdata)
{
    oom_hook = hook;
    oom_userdata = userdata;
}

bool aow_mul_size_overflow(size_t count, size_t size, size_t *result)
{
    if (size != 0 && count > SIZE_MAX / size)
        return true;
    *result = count * size;
    return false;
}

void *aow_malloc(size_t size)
{
    if (size == 0)
        size = 1;
    void *ptr = malloc(size);
    return ptr ? ptr : allocation_failed(size);
}

void *aow_calloc(size_t count, size_t size)
{
    size_t bytes;
    if (aow_mul_size_overflow(count, size, &bytes))
        return allocation_failed(SIZE_MAX);
    if (bytes == 0)
        bytes = 1;
    void *ptr = calloc(1, bytes);
    return ptr ? ptr : allocation_failed(bytes);
}

void *aow_realloc(void *ptr, size_t size)
{
    if (size == 0)
        size = 1;
    void *resized = realloc(ptr, size);
    return resized ? resized : allocation_failed(size);
}

void aow_free(void *ptr)
{
    free(ptr);
}

char *aow_strdup(const char *str)
{
    size_t size = strlen(str) + 1;
    char *copy = aow_malloc(size);
    if (copy)
        memcpy(copy, str, size);
    return copy;
}

char *aow_strndup(const char *str, size_t limit)
{
    size_t length = 0;
    while (length < limit && str[length] != '\0')
        ++length;
    if (length == SIZE_MAX)
        return allocation_failed(SIZE_MAX);
    char *copy = aow_malloc(length + 1);
    if (copy) {
        if (length != 0)
            memcpy(copy, str, length);
        copy[length] = '\0';
    }
    return copy;
}

struct aow_arena_block {
    struct aow_arena_block *previous;
    size_t start;
    size_t capacity;
    unsigned char data[];
};

void aow_arena_init(aow_arena_t *arena, size_t block_size)
{
    *arena = (aow_arena_t){ .block_size = block_size ? block_size : 4096 };
}

void aow_arena_destroy(aow_arena_t *arena)
{
    aow_arena_reset(arena);
    arena->block_size = 0;
}

static size_t alignment_padding(const void *ptr, size_t alignment)
{
    size_t mask = alignment - 1;
    size_t remainder = (uintptr_t)ptr & mask;
    return (alignment - remainder) & mask;
}

void *aow_arena_alloc(aow_arena_t *arena, size_t size, size_t alignment)
{
    if (alignment == 0 || (alignment & (alignment - 1)) != 0)
        return NULL;
    if (size == 0)
        size = 1;
    if (size > SIZE_MAX - arena->used)
        return allocation_failed(SIZE_MAX);

    struct aow_arena_block *block = arena->block;
    if (block) {
        size_t offset = arena->used - block->start;
        size_t remaining = block->capacity - offset;
        size_t padding = alignment_padding(block->data + offset, alignment);
        if (padding <= remaining && size <= remaining - padding &&
            padding <= SIZE_MAX - arena->used - size) {
            arena->used += padding + size;
            return block->data + offset + padding;
        }
    }

    if (alignment - 1 > SIZE_MAX - size)
        return allocation_failed(SIZE_MAX);
    size_t capacity = size + (alignment - 1);
    if (capacity < arena->block_size)
        capacity = arena->block_size;
    if (capacity > SIZE_MAX - sizeof *block)
        return allocation_failed(SIZE_MAX);

    block = aow_malloc(sizeof *block + capacity);
    if (!block)
        return NULL;
    size_t padding = alignment_padding(block->data, alignment);
    if (padding > SIZE_MAX - arena->used - size) {
        aow_free(block);
        return allocation_failed(SIZE_MAX);
    }
    block->previous = arena->block;
    block->start = arena->used;
    block->capacity = capacity;
    arena->block = block;
    arena->used += padding + size;
    return block->data + padding;
}

void *aow_arena_alloc_zero(aow_arena_t *arena, size_t size, size_t alignment)
{
    void *ptr = aow_arena_alloc(arena, size, alignment);
    if (ptr)
        memset(ptr, 0, size ? size : 1);
    return ptr;
}

char *aow_arena_strdup(aow_arena_t *arena, const char *str)
{
    size_t size = strlen(str) + 1;
    char *copy = aow_arena_alloc(arena, size, 1);
    if (copy)
        memcpy(copy, str, size);
    return copy;
}

aow_arena_mark_t aow_arena_mark(const aow_arena_t *arena)
{
    return arena->used;
}

bool aow_arena_rewind(aow_arena_t *arena, aow_arena_mark_t mark)
{
    if (mark > arena->used)
        return false;
    while (arena->block && mark <= arena->block->start) {
        struct aow_arena_block *block = arena->block;
        arena->block = block->previous;
        aow_free(block);
    }
    arena->used = mark;
    return true;
}

void aow_arena_reset(aow_arena_t *arena)
{
    aow_arena_rewind(arena, 0);
}

size_t aow_arena_bytes_used(const aow_arena_t *arena)
{
    return arena->used;
}
