/* GPL-2.0-or-later. Block-owned, stable UTF-8 name index. */
#pragma once
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct emu_rom_name_block {
    struct emu_rom_name_block *previous;
    size_t used, capacity;
    char bytes[];
} emu_rom_name_block_t;

typedef struct {
    char **items;
    emu_rom_name_block_t *block;
    unsigned count, capacity;
    int needs_sort;
} emu_rom_names_t;

static inline void emu_rom_names_clear(emu_rom_names_t *names) {
    emu_rom_name_block_t *block = names->block;
    while (block) {
        emu_rom_name_block_t *previous = block->previous;
        free(block);
        block = previous;
    }
    free(names->items);
    *names = (emu_rom_names_t){0};
}

/* Pack names into blocks while retaining stable addresses for the index. */
static inline int emu_rom_names_append(emu_rom_names_t *names, const void *name, size_t bytes) {
    if (!name || !bytes || bytes > SIZE_MAX - sizeof(emu_rom_name_block_t) - 1 ||
        names->count == UINT_MAX) return 0;

    emu_rom_name_block_t *block = names->block;
    if (!block || block->capacity - block->used <= bytes) {
        size_t capacity = !block ? 128 : block->capacity < 1024 ? block->capacity * 2 : 2048;
        if (capacity <= bytes) capacity = bytes + 1;
        block = malloc(sizeof(*block) + capacity);
        if (!block) return 0;
        *block = (emu_rom_name_block_t){.previous = names->block, .capacity = capacity};
        names->block = block;
    }

    if (names->count == names->capacity) {
        unsigned next = names->capacity ? names->capacity + names->capacity / 2 + 1 : 16;
        if (next <= names->capacity || next > SIZE_MAX / sizeof(*names->items)) return 0;
        char **grown = realloc(names->items, (size_t)next * sizeof(*grown));
        if (!grown) return 0;
        names->items = grown;
        names->capacity = next;
    }

    char *copy = block->bytes + block->used;
    memcpy(copy, name, bytes);
    copy[bytes] = 0;
    block->used += bytes + 1;
    if (!names->needs_sort && names->count && strcmp(names->items[names->count - 1], copy) > 0)
        names->needs_sort = 1;
    names->items[names->count++] = copy;
    return 1;
}

static inline int emu_rom_name_compare(const void *a, const void *b) {
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

static inline void emu_rom_names_sort(emu_rom_names_t *names) {
    if (!names->needs_sort) return;
    qsort(names->items, names->count, sizeof(*names->items), emu_rom_name_compare);
    names->needs_sort = 0;
}
