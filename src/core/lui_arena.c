#include "lui/lui_arena.h"

#include <string.h>

/*
 * chunk 的数据区必须是 16 字节对齐的，因为节点、绘制命令等结构体里可能有
 * float4 / 指针组合。_Alignas 会把整个结构体的对齐提升到 16，
 * 因此 sizeof(lui_arena_chunk) 也是 16 的倍数，data 紧随其后仍然对齐。
 */
struct lui_arena_chunk {
    struct lui_arena_chunk* next;
    size_t capacity;
    size_t used;
    /* 让 data 的偏移保持 16 的倍数；chunk 本身也按 16 字节对齐分配。 */
    size_t align_pad;
    unsigned char data[];
};

_Static_assert(sizeof(lui_arena_chunk) % LUI_MAX_ALIGN == 0,
               "arena chunk header must preserve data alignment");
_Static_assert(offsetof(lui_arena_chunk, data) % LUI_MAX_ALIGN == 0,
               "arena chunk data must be 16-byte aligned");

static bool arena_add_chunk(lui_arena* arena, size_t min_capacity) {
    size_t capacity = arena->chunk_size;
    if (capacity < min_capacity) {
        capacity = min_capacity;
    }
    /* 防御性溢出检查。 */
    if (capacity > SIZE_MAX - sizeof(lui_arena_chunk)) {
        return false;
    }

    size_t total = sizeof(lui_arena_chunk) + capacity;
    lui_arena_chunk* chunk =
        (lui_arena_chunk*)lui_alloc(arena->allocator, total, LUI_MAX_ALIGN);
    if (!chunk) {
        return false;
    }

    chunk->next = NULL;
    chunk->capacity = capacity;
    chunk->used = 0;

    if (arena->current) {
        arena->current->next = chunk;
    } else {
        arena->first = chunk;
    }
    arena->current = chunk;
    arena->reserved += total;
    return true;
}

static void arena_free_chunk(lui_arena* arena, lui_arena_chunk* chunk) {
    size_t total = sizeof(lui_arena_chunk) + chunk->capacity;
    LUI_ASSERT(arena->reserved >= total);
    arena->reserved -= total;
    lui_free(arena->allocator, chunk, total, LUI_MAX_ALIGN);
}

bool lui_arena_init(lui_arena* arena, const lui_allocator* allocator,
                    size_t initial_size) {
    LUI_ASSERT(arena != NULL);

    memset(arena, 0, sizeof(*arena));
    arena->allocator = allocator ? allocator : lui_allocator_default();
    arena->chunk_size = initial_size ? initial_size : 4096;

    if (!arena_add_chunk(arena, arena->chunk_size)) {
        /* 保持可安全 destroy 的状态。 */
        arena->allocator = NULL;
        return false;
    }
    return true;
}

void lui_arena_destroy(lui_arena* arena) {
    if (!arena) {
        return;
    }

    lui_arena_chunk* chunk = arena->first;
    while (chunk) {
        lui_arena_chunk* next = chunk->next;
        arena_free_chunk(arena, chunk);
        chunk = next;
    }
    memset(arena, 0, sizeof(*arena));
}

void* lui_arena_alloc(lui_arena* arena, size_t size, size_t align) {
    LUI_ASSERT(arena != NULL);
    LUI_ASSERT(size > 0);
    LUI_ASSERT(align > 0 && LUI_IS_POW2(align));
    LUI_ASSERT(align <= LUI_MAX_ALIGN);

    if (size > SIZE_MAX - align) {
        return NULL;
    }

    for (;;) {
        lui_arena_chunk* chunk = arena->current;
        if (chunk) {
            uintptr_t base = (uintptr_t)chunk->data;
            uintptr_t address = LUI_ALIGN_UP(base + chunk->used, align);
            size_t offset = (size_t)(address - base);

            /* 用减法而不是加法，避免 offset + size 溢出。 */
            if (offset <= chunk->capacity &&
                size <= chunk->capacity - offset) {
                chunk->used = offset + size;
                return (void*)address;
            }
        }

        /* 当前 chunk 放不下：申请一块至少能容纳本次分配的新 chunk。 */
        if (!arena_add_chunk(arena, size + align)) {
            return NULL;
        }
    }
}

void* lui_arena_alloc_zero(lui_arena* arena, size_t size, size_t align) {
    void* ptr = lui_arena_alloc(arena, size, align);
    if (ptr) {
        memset(ptr, 0, size);
    }
    return ptr;
}

void lui_arena_reset(lui_arena* arena) {
    LUI_ASSERT(arena != NULL);
    if (!arena->first) {
        return;
    }

    lui_arena_chunk* chunk = arena->first->next;
    while (chunk) {
        lui_arena_chunk* next = chunk->next;
        arena_free_chunk(arena, chunk);
        chunk = next;
    }

    arena->first->next = NULL;
    arena->first->used = 0;
    arena->current = arena->first;
    arena->reserved = sizeof(lui_arena_chunk) + arena->first->capacity;
}

lui_arena_mark lui_arena_get_mark(const lui_arena* arena) {
    LUI_ASSERT(arena != NULL);
    lui_arena_mark mark;
    mark.chunk = arena->current;
    mark.used = arena->current ? arena->current->used : 0;
    return mark;
}

void lui_arena_rewind(lui_arena* arena, lui_arena_mark mark) {
    LUI_ASSERT(arena != NULL);
    LUI_ASSERT(mark.chunk != NULL);

    lui_arena_chunk* chunk = mark.chunk->next;
    while (chunk) {
        lui_arena_chunk* next = chunk->next;
        arena_free_chunk(arena, chunk);
        chunk = next;
    }

    mark.chunk->next = NULL;
    mark.chunk->used = mark.used;
    arena->current = mark.chunk;
}

size_t lui_arena_used(const lui_arena* arena) {
    LUI_ASSERT(arena != NULL);
    size_t total = 0;
    for (const lui_arena_chunk* chunk = arena->first; chunk;
         chunk = chunk->next) {
        total += chunk->used;
    }
    return total;
}

size_t lui_arena_reserved(const lui_arena* arena) {
    LUI_ASSERT(arena != NULL);
    return arena->reserved;
}
