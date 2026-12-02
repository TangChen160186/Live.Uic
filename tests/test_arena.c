#include "lui_test.h"

#include "lui/lui_arena.h"

#include <string.h>

void lui_test_arena(void) {
    lui_arena arena;
    LUI_TEST_CHECK(lui_arena_init(&arena, NULL, 256));
    LUI_TEST_CHECK(lui_arena_used(&arena) == 0);
    LUI_TEST_CHECK(lui_arena_reserved(&arena) >= 256);

    /* 基本分配 + 可写。 */
    unsigned char* first = (unsigned char*)lui_arena_alloc(&arena, 10, 1);
    LUI_TEST_CHECK(first != NULL);
    for (int i = 0; i < 10; ++i) {
        first[i] = (unsigned char)i;
    }
    LUI_TEST_CHECK(lui_arena_used(&arena) >= 10);

    /* 各种对齐。 */
    for (size_t align = 1; align <= LUI_MAX_ALIGN; align *= 2) {
        void* ptr = lui_arena_alloc(&arena, 13, align);
        LUI_TEST_CHECK(ptr != NULL);
        LUI_TEST_CHECK(((uintptr_t)ptr % (uintptr_t)align) == 0);
    }

    /* 大块分配会追加 chunk；旧指针必须保持有效。 */
    lui_arena_chunk* chunk_before = arena.current;
    void* large = lui_arena_alloc(&arena, 4096, 16);
    LUI_TEST_CHECK(large != NULL);
    LUI_TEST_CHECK(arena.current != chunk_before);
    for (int i = 0; i < 10; ++i) {
        LUI_TEST_CHECK(first[i] == (unsigned char)i);
    }

    /* 清零分配。 */
    unsigned char* zero = (unsigned char*)lui_arena_alloc_zero(&arena, 32, 8);
    LUI_TEST_CHECK(zero != NULL);
    for (int i = 0; i < 32; ++i) {
        LUI_TEST_CHECK(zero[i] == 0);
    }

    /* mark / rewind：回退后再次分配应拿到同一地址。 */
    lui_arena_mark mark = lui_arena_get_mark(&arena);
    size_t used_at_mark = lui_arena_used(&arena);
    void* a = lui_arena_alloc(&arena, 64, 16);
    LUI_TEST_CHECK(a != NULL);
    LUI_TEST_CHECK(lui_arena_used(&arena) > used_at_mark);
    lui_arena_rewind(&arena, mark);
    LUI_TEST_CHECK(lui_arena_used(&arena) == used_at_mark);
    void* b = lui_arena_alloc(&arena, 64, 16);
    LUI_TEST_CHECK(a == b);

    /* reset 保留第一块 chunk，并清空使用量。 */
    lui_arena_chunk* first_chunk = arena.first;
    size_t reserved_before_reset = lui_arena_reserved(&arena);
    lui_arena_reset(&arena);
    LUI_TEST_CHECK(arena.first == first_chunk);
    LUI_TEST_CHECK(arena.current == first_chunk);
    LUI_TEST_CHECK(lui_arena_used(&arena) == 0);
    LUI_TEST_CHECK(lui_arena_reserved(&arena) < reserved_before_reset);

    /* reset 后仍然能正常工作。 */
    void* c = lui_arena_alloc(&arena, 128, 16);
    LUI_TEST_CHECK(c != NULL);
    LUI_TEST_CHECK(lui_arena_used(&arena) >= 128);

    lui_arena_destroy(&arena);
    LUI_TEST_CHECK(arena.first == NULL);
    LUI_TEST_CHECK(arena.current == NULL);
    LUI_TEST_CHECK(arena.reserved == 0);
}
