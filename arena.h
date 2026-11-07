#ifndef HELPERS_ARENA_H
#define HELPERS_ARENA_H

#include <stddef.h>
#include <stdint.h>

// copied from https://github.com/tsoding/arena

#ifndef ARENA_REGION_DEFAULT_CAPACITY
#   define ARENA_REGION_DEFAULT_CAPACITY (8*1024) // 8kb
#endif

typedef struct ArenaRegion {
    struct ArenaRegion * next;
    size_t capacity;
    size_t count;
    uintptr_t data[];
} ArenaRegion;

typedef struct {
    ArenaRegion * begin;
    ArenaRegion * end;
} Arena;

static inline Arena arena_new(void)
{
    return (Arena){ .begin = NULL, .end = NULL };
}

void * arena_alloc(Arena * a, size_t bytes);
void arena_reset(Arena *a);
void arena_free(Arena * a);

ArenaRegion * arena_region(size_t capacity);
void arena_region_free(ArenaRegion * r);

#endif // HELPERS_ARENA_H
