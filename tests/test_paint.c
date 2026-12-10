#include "lui_test.h"

#include "lui/lui_context.h"
#include "lui/lui_draw_list.h"
#include "lui/lui_node.h"
#include "lui/lui_paint.h"
#include "lui/lui_widgets.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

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

static lui_context* make_context(test_allocator* t) {
    lui_allocator allocator;
    allocator.user = t;
    allocator.alloc = test_allocator_alloc;
    allocator.resize = test_allocator_resize;
    allocator.free = test_allocator_free;

    lui_context_desc desc;
    memset(&desc, 0, sizeof(desc));
    desc.allocator = &allocator;
    desc.base_clip = lui_rect_make(0.0f, 0.0f, 800.0f, 600.0f);
    return lui_context_create(&desc);
}

static void check_rect(lui_rect r, float x, float y, float w, float h) {
    LUI_TEST_CHECK(fabsf(r.x - x) < 0.001f);
    LUI_TEST_CHECK(fabsf(r.y - y) < 0.001f);
    LUI_TEST_CHECK(fabsf(r.w - w) < 0.001f);
    LUI_TEST_CHECK(fabsf(r.h - h) < 0.001f);
}

static void check_color(lui_color c, float r, float g, float b, float a) {
    LUI_TEST_CHECK(fabsf(c.r - r) < 0.001f);
    LUI_TEST_CHECK(fabsf(c.g - g) < 0.001f);
    LUI_TEST_CHECK(fabsf(c.b - b) < 0.001f);
    LUI_TEST_CHECK(fabsf(c.a - a) < 0.001f);
}

/* -------------------------------------------------------------------------
 * panel + label：命令顺序、几何和裁剪
 * ---------------------------------------------------------------------- */

static void test_paint_panel_label(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context(&t);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    lui_stack_params params = lui_stack_params_default();
    params.gap = 5.0f;
    params.padding = lui_inset_all(10.0f);

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    lui_node* panel = lui_panel_begin(ctx, "panel");
    LUI_TEST_CHECK(panel != NULL);
    if (!panel) {
        lui_end_frame(ctx);
        lui_context_destroy(ctx);
        return;
    }
    lui_node_set_layout(panel, &lui_layout_stack_iface, &params);

    lui_node* title = lui_label(ctx, "title", "hello");
    LUI_TEST_CHECK(title != NULL);

    lui_panel_end(ctx);
    lui_end_frame(ctx);

    check_rect(panel->world_rect, 0.0f, 0.0f, 800.0f, 600.0f);
    check_rect(title->world_rect, 10.0f, 10.0f, 40.0f, 16.0f);

    lui_draw_list* list = &ctx->draw_list;
    LUI_TEST_CHECK(list->count == 2);
    if (list->count == 2) {
        const lui_draw_cmd* bg = &list->cmds[0];
        LUI_TEST_CHECK(bg->kind == LUI_DRAW_RECT);
        check_rect(bg->rect, 0.0f, 0.0f, 800.0f, 600.0f);
        check_rect(bg->clip, 0.0f, 0.0f, 800.0f, 600.0f);
        check_color(bg->color, 0.09f, 0.10f, 0.13f, 1.0f);
        LUI_TEST_CHECK(fabsf(bg->radius - 4.0f) < 0.001f);
        LUI_TEST_CHECK(fabsf(bg->border_width - 1.0f) < 0.001f);
        check_color(bg->border_color, 0.21f, 0.23f, 0.29f, 1.0f);

        const lui_draw_cmd* text = &list->cmds[1];
        LUI_TEST_CHECK(text->kind == LUI_DRAW_TEXT);
        check_rect(text->rect, 10.0f, 10.0f, 40.0f, 16.0f);
        check_rect(text->clip, 0.0f, 0.0f, 800.0f, 600.0f);
        LUI_TEST_CHECK(text->texture == LUI_TEXTURE_NONE);
        LUI_TEST_CHECK(text->count == 5);
        LUI_TEST_CHECK(text->data != NULL);
        check_color(text->color, 0.60f, 0.64f, 0.72f, 0.40f);
    }

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
}

/* -------------------------------------------------------------------------
 * 先序：父节点命令在子节点之前
 * ---------------------------------------------------------------------- */

static void mark_paint(lui_node* node, lui_paint_ctx* ctx) {
    lui_draw_custom(ctx->draw_list, node->world_rect, (uint32_t)node->id, NULL,
                    0, lui_color_white());
}

static void test_paint_preorder(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context(&t);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    lui_node* parent = lui_node_begin_str(ctx, "parent");
    parent->paint = mark_paint;
    lui_node_set_layout(parent, &lui_layout_stack_iface, NULL);

    lui_node* first = lui_node_begin_str(ctx, "first");
    first->paint = mark_paint;
    lui_node_set_preferred_size(first, 10.0f, 10.0f);
    lui_node_end(ctx);

    lui_node* second = lui_node_begin_str(ctx, "second");
    second->paint = mark_paint;
    lui_node_set_preferred_size(second, 10.0f, 10.0f);
    lui_node_end(ctx);

    lui_node_end(ctx);
    lui_end_frame(ctx);

    lui_draw_list* list = &ctx->draw_list;
    LUI_TEST_CHECK(list->count == 3);
    if (list->count == 3) {
        LUI_TEST_CHECK(list->cmds[0].custom_id == (uint32_t)parent->id);
        LUI_TEST_CHECK(list->cmds[1].custom_id == (uint32_t)first->id);
        LUI_TEST_CHECK(list->cmds[2].custom_id == (uint32_t)second->id);
    }

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
}

/* -------------------------------------------------------------------------
 * 裁剪：命令保留完整 rect，clip 是交集
 * ---------------------------------------------------------------------- */

static void clipped_paint(lui_node* node, lui_paint_ctx* ctx) {
    LUI_TEST_CHECK(lui_paint_push_clip(ctx, lui_rect_make(10.0f, 10.0f,
                                                          50.0f, 50.0f)));
    lui_paint_rect(ctx, node->world_rect, lui_color_white(), 0.0f);
    lui_paint_pop_clip(ctx);
}

static void test_paint_clip(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context(&t);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    lui_node* node = lui_node_begin_str(ctx, "clipped");
    node->paint = clipped_paint;
    lui_node_end(ctx);
    lui_end_frame(ctx);

    lui_draw_list* list = &ctx->draw_list;
    LUI_TEST_CHECK(list->count == 1);
    if (list->count == 1) {
        check_rect(list->cmds[0].rect, 0.0f, 0.0f, 800.0f, 600.0f);
        check_rect(list->cmds[0].clip, 10.0f, 10.0f, 50.0f, 50.0f);
    }
    LUI_TEST_CHECK(list->clip_depth == 0);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
}

/* -------------------------------------------------------------------------
 * 隐藏节点：不绘制，子树也不绘制
 * ---------------------------------------------------------------------- */

static void test_paint_hidden(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context(&t);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    lui_node* panel = lui_panel_begin(ctx, "panel");
    LUI_TEST_CHECK(panel != NULL);
    lui_label(ctx, "title", "hidden");
    lui_panel_end(ctx);
    panel->flags |= LUI_NODE_FLAG_HIDDEN;
    lui_end_frame(ctx);

    LUI_TEST_CHECK(ctx->draw_list.count == 0);
    LUI_TEST_CHECK(ctx->draw_list.clip_depth == 0);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
}

void lui_test_paint(void) {
    test_paint_panel_label();
    test_paint_preorder();
    test_paint_clip();
    test_paint_hidden();
}
