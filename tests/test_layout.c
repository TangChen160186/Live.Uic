#include "lui_test.h"

#include "lui/lui_context.h"
#include "lui/lui_layout.h"
#include "lui/lui_node.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* 统计分配器：确认布局不引入额外泄漏。 */
typedef struct test_allocator {
    int alloc_calls;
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
    void* next = realloc(ptr, new_size);
    if (!next) {
        return NULL;
    }
    t->live_bytes = t->live_bytes - old_size + new_size;
    return next;
}

static lui_context* make_context_with_clip(test_allocator* t, lui_rect clip) {
    lui_allocator allocator;
    allocator.user = t;
    allocator.alloc = test_allocator_alloc;
    allocator.resize = test_allocator_resize;
    allocator.free = test_allocator_free;

    lui_context_desc desc;
    memset(&desc, 0, sizeof(desc));
    desc.allocator = &allocator;
    desc.base_clip = clip;
    return lui_context_create(&desc);
}

static lui_context* make_context(test_allocator* t) {
    return make_context_with_clip(t, lui_rect_make(0.0f, 0.0f, 800.0f, 600.0f));
}

static void check_rect(lui_rect r, float x, float y, float w, float h) {
    LUI_TEST_CHECK(fabsf(r.x - x) < 0.001f);
    LUI_TEST_CHECK(fabsf(r.y - y) < 0.001f);
    LUI_TEST_CHECK(fabsf(r.w - w) < 0.001f);
    LUI_TEST_CHECK(fabsf(r.h - h) < 0.001f);
}

static void check_vec(lui_vec2 v, float x, float y) {
    LUI_TEST_CHECK(fabsf(v.x - x) < 0.001f);
    LUI_TEST_CHECK(fabsf(v.y - y) < 0.001f);
}

/* -------------------------------------------------------------------------
 * none：父节点决定最终矩形，preferred_size 只影响 measure
 * ---------------------------------------------------------------------- */

static void test_layout_none(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context(&t);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    lui_node* box = lui_node_begin_str(ctx, "box");
    LUI_TEST_CHECK(box != NULL);
    lui_node_set_preferred_size(box, 120.0f, 40.0f);
    lui_node_end(ctx);
    lui_end_frame(ctx);

    /* 根是 overlay：顶层子节点拿到整个视口，none 只接受最终矩形。 */
    check_rect(box->rect, 0.0f, 0.0f, 800.0f, 600.0f);
    check_rect(box->world_rect, 0.0f, 0.0f, 800.0f, 600.0f);

    /* measure 不受 rect 影响，仍然返回期望尺寸。 */
    check_vec(lui_layout_measure(box, lui_v2(-1.0f, -1.0f)), 120.0f, 40.0f);
    /* 有约束时收缩到可用空间。 */
    check_vec(lui_layout_measure(box, lui_v2(50.0f, 30.0f)), 50.0f, 30.0f);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
}

/* -------------------------------------------------------------------------
 * 纵向 stack：padding + gap
 * ---------------------------------------------------------------------- */

static void test_layout_stack_vertical(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context(&t);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    lui_stack_params params = lui_stack_params_default();
    params.direction = LUI_STACK_VERTICAL;
    params.gap = 8.0f;
    params.padding = lui_inset_all(10.0f);

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    lui_node* col = lui_node_begin_str(ctx, "col");
    LUI_TEST_CHECK(col != NULL);
    lui_node_set_layout(col, &lui_layout_stack_iface, &params);

    lui_node* a = lui_node_begin_str(ctx, "a");
    LUI_TEST_CHECK(a != NULL);
    lui_node_set_preferred_size(a, 100.0f, 20.0f);
    lui_node_end(ctx);

    lui_node* b = lui_node_begin_str(ctx, "b");
    LUI_TEST_CHECK(b != NULL);
    lui_node_set_preferred_size(b, 50.0f, 30.0f);
    lui_node_end(ctx);

    lui_node_end(ctx);
    lui_end_frame(ctx);

    check_rect(col->rect, 0.0f, 0.0f, 800.0f, 600.0f);
    check_rect(a->rect, 10.0f, 10.0f, 100.0f, 20.0f);
    check_rect(b->rect, 10.0f, 38.0f, 50.0f, 30.0f);
    check_rect(a->world_rect, 10.0f, 10.0f, 100.0f, 20.0f);
    check_rect(b->world_rect, 10.0f, 38.0f, 50.0f, 30.0f);

    /* 无约束 measure：内容尺寸 + padding。 */
    check_vec(lui_layout_measure(col, lui_v2(-1.0f, -1.0f)), 120.0f, 78.0f);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
}

/* -------------------------------------------------------------------------
 * 横向 stack：主轴 center
 * ---------------------------------------------------------------------- */

static void test_layout_main_align(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context(&t);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    lui_stack_params params = lui_stack_params_default();
    params.direction = LUI_STACK_HORIZONTAL;
    params.gap = 5.0f;
    params.main_align = LUI_ALIGN_CENTER;

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    lui_node* row = lui_node_begin_str(ctx, "row");
    LUI_TEST_CHECK(row != NULL);
    lui_node_set_layout(row, &lui_layout_stack_iface, &params);

    lui_node* a = lui_node_begin_str(ctx, "a");
    lui_node_set_preferred_size(a, 20.0f, 10.0f);
    lui_node_end(ctx);

    lui_node* b = lui_node_begin_str(ctx, "b");
    lui_node_set_preferred_size(b, 30.0f, 10.0f);
    lui_node_end(ctx);

    lui_node_end(ctx);
    lui_end_frame(ctx);

    /* 内容宽 800，子节点总宽 55，剩余 745，居中偏移 372.5。 */
    check_rect(a->rect, 372.5f, 0.0f, 20.0f, 10.0f);
    check_rect(b->rect, 397.5f, 0.0f, 30.0f, 10.0f);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
}

/* -------------------------------------------------------------------------
 * 交叉轴 align / stretch
 * ---------------------------------------------------------------------- */

static void test_layout_cross_align(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context(&t);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    lui_stack_params stretch = lui_stack_params_default();
    stretch.cross_align = LUI_ALIGN_STRETCH;

    lui_stack_params center = lui_stack_params_default();
    center.direction = LUI_STACK_HORIZONTAL;
    center.cross_align = LUI_ALIGN_CENTER;

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);

    lui_node* col = lui_node_begin_str(ctx, "col");
    lui_node_set_layout(col, &lui_layout_stack_iface, &stretch);
    lui_node* wide = lui_node_begin_str(ctx, "wide");
    lui_node_set_preferred_size(wide, 20.0f, 10.0f);
    lui_node_end(ctx);
    lui_node_end(ctx);

    lui_node* row = lui_node_begin_str(ctx, "row");
    lui_node_set_layout(row, &lui_layout_stack_iface, &center);
    lui_node* tall = lui_node_begin_str(ctx, "tall");
    lui_node_set_preferred_size(tall, 20.0f, 10.0f);
    lui_node_end(ctx);
    lui_node_end(ctx);

    lui_end_frame(ctx);

    /* 纵向 stretch：交叉轴是宽度，子节点被拉满 800。 */
    check_rect(wide->rect, 0.0f, 0.0f, 800.0f, 10.0f);
    /* 横向 center：交叉轴是高度，子节点在 600 高里居中。 */
    check_rect(tall->rect, 0.0f, 295.0f, 20.0f, 10.0f);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
}

/* -------------------------------------------------------------------------
 * 嵌套 stack + world_rect 累加
 * ---------------------------------------------------------------------- */

static void test_layout_nested(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context(&t);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    lui_stack_params outer_params = lui_stack_params_default();
    outer_params.gap = 5.0f;
    outer_params.padding = lui_inset_all(10.0f);

    lui_stack_params inner_params = lui_stack_params_default();
    inner_params.direction = LUI_STACK_HORIZONTAL;
    inner_params.gap = 2.0f;
    inner_params.padding = lui_inset_all(5.0f);

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);

    lui_node* outer = lui_node_begin_str(ctx, "outer");
    lui_node_set_layout(outer, &lui_layout_stack_iface, &outer_params);

    lui_node* inner = lui_node_begin_str(ctx, "inner");
    lui_node_set_layout(inner, &lui_layout_stack_iface, &inner_params);

    lui_node* one = lui_node_begin_str(ctx, "one");
    lui_node_set_preferred_size(one, 20.0f, 10.0f);
    lui_node_end(ctx);

    lui_node* two = lui_node_begin_str(ctx, "two");
    lui_node_set_preferred_size(two, 30.0f, 10.0f);
    lui_node_end(ctx);

    lui_node_end(ctx);
    lui_node_end(ctx);
    lui_end_frame(ctx);

    /* inner 的 measure：20 + 2 + 30 = 52，加左右 padding 10 = 62；高 20。 */
    check_rect(inner->rect, 10.0f, 10.0f, 62.0f, 20.0f);
    check_rect(one->rect, 5.0f, 5.0f, 20.0f, 10.0f);
    check_rect(two->rect, 27.0f, 5.0f, 30.0f, 10.0f);

    /* world = 父 world + 自己的 rect。 */
    check_rect(inner->world_rect, 10.0f, 10.0f, 62.0f, 20.0f);
    check_rect(one->world_rect, 15.0f, 15.0f, 20.0f, 10.0f);
    check_rect(two->world_rect, 37.0f, 15.0f, 30.0f, 10.0f);

    /* 无约束 measure：inner 62x20；outer 加 padding 后 82x40。 */
    check_vec(lui_layout_measure(inner, lui_v2(-1.0f, -1.0f)), 62.0f, 20.0f);
    check_vec(lui_layout_measure(outer, lui_v2(-1.0f, -1.0f)), 82.0f, 40.0f);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
}

/* -------------------------------------------------------------------------
 * base_clip 的原点进入 world_rect
 * ---------------------------------------------------------------------- */

static void test_layout_viewport_offset(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx =
        make_context_with_clip(&t, lui_rect_make(100.0f, 50.0f, 800.0f, 600.0f));
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    lui_node* box = lui_node_begin_str(ctx, "box");
    lui_node_set_preferred_size(box, 120.0f, 40.0f);
    lui_node_end(ctx);
    lui_end_frame(ctx);

    check_rect(ctx->root.rect, 0.0f, 0.0f, 800.0f, 600.0f);
    check_rect(ctx->root.world_rect, 100.0f, 50.0f, 800.0f, 600.0f);
    check_rect(box->rect, 0.0f, 0.0f, 800.0f, 600.0f);
    check_rect(box->world_rect, 100.0f, 50.0f, 800.0f, 600.0f);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
}

/* -------------------------------------------------------------------------
 * 给根设置 stack：顶层子节点按行/列排列
 * ---------------------------------------------------------------------- */

static void test_root_stack(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context(&t);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    lui_stack_params params = lui_stack_params_default();
    params.gap = 4.0f;
    lui_node_set_layout(&ctx->root, &lui_layout_stack_iface, &params);

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    lui_node* a = lui_node_begin_str(ctx, "a");
    lui_node_set_preferred_size(a, 10.0f, 10.0f);
    lui_node_end(ctx);

    lui_node* b = lui_node_begin_str(ctx, "b");
    lui_node_set_preferred_size(b, 10.0f, 10.0f);
    lui_node_end(ctx);
    lui_end_frame(ctx);

    check_rect(a->rect, 0.0f, 0.0f, 10.0f, 10.0f);
    check_rect(b->rect, 0.0f, 14.0f, 10.0f, 10.0f);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
}

void lui_test_layout(void) {
    test_layout_none();
    test_layout_stack_vertical();
    test_layout_main_align();
    test_layout_cross_align();
    test_layout_nested();
    test_layout_viewport_offset();
    test_root_stack();
}
