#include "lui_test.h"

#include "lui/lui_context.h"

#include <stdlib.h>

/* -------------------------------------------------------------------------
 * 会统计存活分配的测试分配器。
 *
 * 目的不是替换 malloc，而是证明：context 的每一块内存都走同一个 allocator，
 * destroy 之后没有泄漏；帧 arena 的扩容和 reset 也能被观察到。
 * ---------------------------------------------------------------------- */

typedef struct test_allocator {
    int alloc_calls;
    int fail_on_alloc; /* 0 表示不失败；N 表示第 N 次分配时返回 NULL */
    int live_allocs;
    size_t live_bytes;
} test_allocator;

static void test_allocator_free(void* user, void* ptr, size_t size,
                                size_t align) {
    test_allocator* t = (test_allocator*)user;
    LUI_UNUSED(align);
    if (!ptr) {
        return;
    }

    LUI_ASSERT(t->live_allocs > 0);
    LUI_ASSERT(t->live_bytes >= size);
    t->live_allocs -= 1;
    t->live_bytes -= size;
    free(ptr);
}

static void* test_allocator_alloc(void* user, size_t size, size_t align) {
    test_allocator* t = (test_allocator*)user;
    LUI_UNUSED(align);

    t->alloc_calls += 1;
    if (t->fail_on_alloc != 0 && t->alloc_calls == t->fail_on_alloc) {
        return NULL;
    }

    void* ptr = malloc(size);
    if (ptr) {
        t->live_allocs += 1;
        t->live_bytes += size;
    }
    return ptr;
}

static void* test_allocator_resize(void* user, void* ptr, size_t old_size,
                                   size_t new_size, size_t align) {
    test_allocator* t = (test_allocator*)user;

    if (!ptr) {
        return test_allocator_alloc(user, new_size, align);
    }
    if (new_size == 0) {
        test_allocator_free(user, ptr, old_size, align);
        return NULL;
    }

    t->alloc_calls += 1;
    if (t->fail_on_alloc != 0 && t->alloc_calls == t->fail_on_alloc) {
        return NULL;
    }

    void* next = realloc(ptr, new_size);
    if (!next) {
        return NULL;
    }
    t->live_bytes = t->live_bytes - old_size + new_size;
    return next;
}

static lui_allocator make_allocator(test_allocator* t) {
    lui_allocator allocator;
    allocator.user = t;
    allocator.alloc = test_allocator_alloc;
    allocator.resize = test_allocator_resize;
    allocator.free = test_allocator_free;
    return allocator;
}

static bool rect_eq(lui_rect a, lui_rect b) {
    const float eps = 0.0001f;
    return fabsf(a.x - b.x) <= eps && fabsf(a.y - b.y) <= eps &&
           fabsf(a.w - b.w) <= eps && fabsf(a.h - b.h) <= eps;
}

/* -------------------------------------------------------------------------
 * 创建与销毁
 * ---------------------------------------------------------------------- */

static void test_create_defaults(void) {
    lui_context* ctx = lui_context_create(NULL);
    LUI_TEST_CHECK(ctx != NULL);

    LUI_TEST_CHECK(ctx->frame_index == 0u);
    LUI_TEST_CHECK(!ctx->in_frame);
    LUI_TEST_CHECK(ctx->layout == NULL);
    LUI_TEST_CHECK(ctx->style == NULL);
    LUI_TEST_CHECK(ctx->font == NULL);

    LUI_TEST_CHECK(ctx->draw_list.count == 0u);
    LUI_TEST_CHECK(ctx->draw_list.capacity == 0u);
    LUI_TEST_CHECK(ctx->draw_list.clip_depth == 0u);
    LUI_TEST_CHECK(rect_eq(ctx->draw_list.base_clip,
                           lui_rect_make(0.0f, 0.0f, 0.0f, 0.0f)));
    LUI_TEST_CHECK(lui_arena_reserved(&ctx->frame_arena) > 0u);

    lui_context_destroy(ctx);

    /* destroy(NULL) 必须是安全的。 */
    lui_context_destroy(NULL);
}

static void test_create_custom(void) {
    test_allocator t = {0};
    lui_allocator allocator = make_allocator(&t);

    lui_context_desc desc = {0};
    desc.allocator = &allocator;
    desc.base_clip = lui_rect_make(4.0f, 6.0f, 320.0f, 200.0f);
    desc.frame_arena_size = 128u;

    lui_context* ctx = lui_context_create(&desc);
    LUI_TEST_CHECK(ctx != NULL);
    LUI_TEST_CHECK(ctx->allocator.user == &t);
    LUI_TEST_CHECK(ctx->allocator.alloc == test_allocator_alloc);
    LUI_TEST_CHECK(rect_eq(ctx->draw_list.base_clip, desc.base_clip));
    LUI_TEST_CHECK(t.live_allocs == 2); /* context + 第一块 arena chunk */
    LUI_TEST_CHECK(t.live_bytes > 0u);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
    LUI_TEST_CHECK(t.live_bytes == 0u);
}

static void test_create_failure(void) {
    test_allocator t = {0};
    lui_allocator allocator = make_allocator(&t);

    lui_context_desc desc = {0};
    desc.allocator = &allocator;
    desc.base_clip = lui_rect_make(0.0f, 0.0f, 100.0f, 100.0f);

    /* 第 1 次分配（context 本身）失败。 */
    t.fail_on_alloc = 1;
    LUI_TEST_CHECK(lui_context_create(&desc) == NULL);
    LUI_TEST_CHECK(t.live_allocs == 0);
    LUI_TEST_CHECK(t.live_bytes == 0u);

    /* 第 2 次分配（帧 arena 的 chunk）失败：context 必须被回收。 */
    t.alloc_calls = 0;
    t.fail_on_alloc = 2;
    LUI_TEST_CHECK(lui_context_create(&desc) == NULL);
    LUI_TEST_CHECK(t.live_allocs == 0);
    LUI_TEST_CHECK(t.live_bytes == 0u);
}

/* -------------------------------------------------------------------------
 * 帧循环
 * ---------------------------------------------------------------------- */

static void test_frame_lifecycle(void) {
    test_allocator t = {0};
    lui_allocator allocator = make_allocator(&t);

    lui_context_desc desc = {0};
    desc.allocator = &allocator;
    desc.base_clip = lui_rect_make(0.0f, 0.0f, 320.0f, 200.0f);
    desc.frame_arena_size = 256u;

    lui_context* ctx = lui_context_create(&desc);
    LUI_TEST_CHECK(ctx != NULL);

    const size_t reserved_initial = lui_arena_reserved(&ctx->frame_arena);

    /* ---- 第 1 帧：完整输入 + 命令 + 临时内存 ---- */
    lui_input input = {0};
    input.mouse_pos = lui_v2(10.0f, 20.0f);
    input.mouse_delta = lui_v2(1.0f, -1.0f);
    input.wheel = 1.5f;
    input.mouse_down = LUI_MOUSE_LEFT;
    input.mouse_pressed = LUI_MOUSE_LEFT;
    input.mouse_released = LUI_MOUSE_RIGHT;
    input.keys_down[0] = 1u << 3;
    input.keys_pressed[0] = 1u << 5;
    input.modifiers = LUI_MOD_SHIFT;
    input.text_utf8 = "hello";

    lui_begin_frame(ctx, &input, 0.016f);

    LUI_TEST_CHECK(ctx->in_frame);
    LUI_TEST_CHECK(ctx->frame_index == 1u);
    LUI_TEST_CHECK_FLOAT(ctx->dt, 0.016f, 0.000001f);

    LUI_TEST_CHECK_FLOAT(ctx->input.mouse_pos.x, 10.0f, 0.0001f);
    LUI_TEST_CHECK_FLOAT(ctx->input.mouse_pos.y, 20.0f, 0.0001f);
    LUI_TEST_CHECK_FLOAT(ctx->input.mouse_delta.x, 1.0f, 0.0001f);
    LUI_TEST_CHECK_FLOAT(ctx->input.mouse_delta.y, -1.0f, 0.0001f);
    LUI_TEST_CHECK_FLOAT(ctx->input.wheel, 1.5f, 0.0001f);
    LUI_TEST_CHECK(ctx->input.mouse_down == LUI_MOUSE_LEFT);
    LUI_TEST_CHECK(ctx->input.mouse_pressed == LUI_MOUSE_LEFT);
    LUI_TEST_CHECK(ctx->input.mouse_released == LUI_MOUSE_RIGHT);
    LUI_TEST_CHECK(ctx->input.keys_down[0] == (1u << 3));
    LUI_TEST_CHECK(ctx->input.keys_pressed[0] == (1u << 5));
    LUI_TEST_CHECK(ctx->input.modifiers == LUI_MOD_SHIFT);
    LUI_TEST_CHECK(ctx->input.text_utf8 == input.text_utf8);

    LUI_TEST_CHECK(rect_eq(ctx->draw_list.clip, desc.base_clip));
    LUI_TEST_CHECK(ctx->draw_list.count == 0u);
    LUI_TEST_CHECK(lui_arena_used(&ctx->frame_arena) == 0u);

    LUI_TEST_CHECK(lui_draw_rect(
        &ctx->draw_list, lui_rect_make(10.0f, 10.0f, 20.0f, 20.0f),
        lui_color_white()));
    LUI_TEST_CHECK(!lui_draw_rect(
        &ctx->draw_list, lui_rect_make(400.0f, 10.0f, 20.0f, 20.0f),
        lui_color_white()));
    LUI_TEST_CHECK(ctx->draw_list.count == 1u);

    /* 申请一块超过初始 chunk 的临时内存，迫使 arena 扩容。 */
    void* frame_mem = lui_arena_alloc(&ctx->frame_arena, 1024u, 8u);
    LUI_TEST_CHECK(frame_mem != NULL);
    LUI_TEST_CHECK(lui_arena_used(&ctx->frame_arena) > 0u);
    LUI_TEST_CHECK(lui_arena_reserved(&ctx->frame_arena) > reserved_initial);

    lui_end_frame(ctx);
    LUI_TEST_CHECK(!ctx->in_frame);
    LUI_TEST_CHECK(ctx->draw_list.count == 1u);
    LUI_TEST_CHECK(ctx->draw_list.clip_depth == 0u);

    /* ---- 第 2 帧：输入为 NULL，帧内存和命令都被重置 ---- */
    lui_begin_frame(ctx, NULL, 0.0f);

    LUI_TEST_CHECK(ctx->in_frame);
    LUI_TEST_CHECK(ctx->frame_index == 2u);
    LUI_TEST_CHECK(ctx->dt == 0.0f);
    LUI_TEST_CHECK(ctx->draw_list.count == 0u);
    LUI_TEST_CHECK(rect_eq(ctx->draw_list.clip, desc.base_clip));
    LUI_TEST_CHECK(lui_arena_used(&ctx->frame_arena) == 0u);
    LUI_TEST_CHECK(lui_arena_reserved(&ctx->frame_arena) == reserved_initial);
    LUI_TEST_CHECK_FLOAT(ctx->input.mouse_pos.x, 0.0f, 0.0001f);
    LUI_TEST_CHECK_FLOAT(ctx->input.mouse_pos.y, 0.0f, 0.0001f);
    LUI_TEST_CHECK(ctx->input.text_utf8 == NULL);
    LUI_TEST_CHECK(ctx->input.mouse_down == 0u);

    LUI_TEST_CHECK(lui_draw_rect(
        &ctx->draw_list, lui_rect_make(30.0f, 30.0f, 40.0f, 40.0f),
        lui_color_white()));
    LUI_TEST_CHECK(ctx->draw_list.count == 1u);

    lui_end_frame(ctx);

    /* ---- 第 3 帧 ---- */
    lui_begin_frame(ctx, NULL, 0.033f);
    LUI_TEST_CHECK(ctx->frame_index == 3u);
    LUI_TEST_CHECK(ctx->draw_list.count == 0u);
    LUI_TEST_CHECK(lui_arena_used(&ctx->frame_arena) == 0u);
    lui_end_frame(ctx);

    /* ---- 负 dt 被夹到 0 ---- */
    lui_begin_frame(ctx, NULL, -1.0f);
    LUI_TEST_CHECK(ctx->frame_index == 4u);
    LUI_TEST_CHECK(ctx->dt == 0.0f);
    lui_end_frame(ctx);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
    LUI_TEST_CHECK(t.live_bytes == 0u);
}

void lui_test_context(void) {
    test_create_defaults();
    test_create_custom();
    test_create_failure();
    test_frame_lifecycle();
}
