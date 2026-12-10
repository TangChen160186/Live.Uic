#include "lui_test.h"

#include "lui/lui_context.h"
#include "lui/lui_draw_list.h"
#include "lui/lui_layout.h"
#include "lui/lui_node.h"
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

static lui_context* make_context(test_allocator* t, float width, float height) {
    lui_allocator allocator;
    allocator.user = t;
    allocator.alloc = test_allocator_alloc;
    allocator.resize = test_allocator_resize;
    allocator.free = test_allocator_free;

    lui_context_desc desc;
    memset(&desc, 0, sizeof(desc));
    desc.allocator = &allocator;
    desc.base_clip = lui_rect_make(0.0f, 0.0f, width, height);
    return lui_context_create(&desc);
}

static void reset_input(lui_input* input) {
    memset(input, 0, sizeof(*input));
    input->mouse_pos = lui_v2(-1000.0f, -1000.0f);
}

static void check_rect(lui_rect r, float x, float y, float w, float h) {
    LUI_TEST_CHECK(fabsf(r.x - x) < 0.001f);
    LUI_TEST_CHECK(fabsf(r.y - y) < 0.001f);
    LUI_TEST_CHECK(fabsf(r.w - w) < 0.001f);
    LUI_TEST_CHECK(fabsf(r.h - h) < 0.001f);
}

static lui_stack_params panel_params(void) {
    lui_stack_params params = lui_stack_params_default();
    params.padding = lui_inset_all(10.0f);
    params.gap = 0.0f;
    return params;
}

static void begin_panel(lui_context* ctx, lui_stack_params* params) {
    lui_node* panel = lui_panel_begin(ctx, "panel");
    if (panel) {
        panel->layout.data = params;
    }
}

/* -------------------------------------------------------------------------
 * 嵌套裁剪：有效矩形 = 自己的 world_rect 与父裁剪的交集
 * ---------------------------------------------------------------------- */

static void declare_nested(lui_context* ctx, lui_stack_params* panel,
                           lui_stack_params* outer_params, float inner_height,
                           lui_node** out_outer, lui_node** out_inner,
                           lui_node** out_button) {
    begin_panel(ctx, panel);

    lui_node* outer = lui_clip_begin(ctx, "outer");
    if (outer) {
        lui_node_set_preferred_size(outer, 120.0f, 70.0f);
        outer->layout.data = outer_params;
    }

    lui_node* inner = lui_clip_begin(ctx, "inner");
    if (inner) {
        lui_node_set_preferred_size(inner, 100.0f, inner_height);
    }

    lui_label(ctx, "a", "A");
    lui_label(ctx, "b", "B");
    lui_label(ctx, "c", "C");
    lui_button(ctx, "hit", "H");
    lui_node* button = inner ? inner->last_child : NULL;

    lui_clip_end(ctx);
    lui_clip_end(ctx);
    lui_panel_end(ctx);

    if (out_outer) {
        *out_outer = outer;
    }
    if (out_inner) {
        *out_inner = inner;
    }
    if (out_button) {
        *out_button = button;
    }
}

static void test_nested_clip(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context(&t, 200.0f, 120.0f);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    lui_stack_params panel = panel_params();
    lui_stack_params outer_params = lui_stack_params_default();
    outer_params.allow_overflow = true;

    lui_input input;
    reset_input(&input);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);

    lui_node* outer = NULL;
    lui_node* inner = NULL;
    lui_node* button = NULL;
    declare_nested(ctx, &panel, &outer_params, 100.0f, &outer, &inner, &button);
    lui_end_frame(ctx);

    check_rect(outer->world_rect, 10.0f, 10.0f, 120.0f, 70.0f);
    check_rect(inner->world_rect, 10.0f, 10.0f, 100.0f, 100.0f);
    check_rect(inner->clip_rect, 10.0f, 10.0f, 100.0f, 70.0f);

    /* 面板背景 + 3 个文本 + 按钮背景/文本 = 6 条命令。 */
    LUI_TEST_CHECK(ctx->draw_list.count == 6);
    for (size_t i = 1; i < ctx->draw_list.count; ++i) {
        const lui_draw_cmd* cmd = &ctx->draw_list.cmds[i];
        check_rect(cmd->clip, 10.0f, 10.0f, 100.0f, 70.0f);
    }

    /* 按钮在 inner 的 y=48..76（world 58..86），文本 world y=64..80。 */
    check_rect(button->world_rect, 10.0f, 58.0f, 64.0f, 28.0f);

    /* 裁剪内命中按钮。 */
    reset_input(&input);
    input.mouse_pos = lui_v2(20.0f, 72.0f);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    LUI_TEST_CHECK(ctx->hot_id == button->id);
    declare_nested(ctx, &panel, &outer_params, 100.0f, NULL, NULL, NULL);
    lui_end_frame(ctx);

    /* 同一按钮矩形内、但在外层裁剪外：不命中。 */
    reset_input(&input);
    input.mouse_pos = lui_v2(20.0f, 84.0f);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    LUI_TEST_CHECK(ctx->hot_id == LUI_ID_NONE);
    declare_nested(ctx, &panel, &outer_params, 100.0f, NULL, NULL, NULL);
    lui_end_frame(ctx);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
    LUI_TEST_CHECK(t.live_bytes == 0);
}

/* -------------------------------------------------------------------------
 * 滚动偏移 API 与 clamp
 * ---------------------------------------------------------------------- */

static void test_scroll_offset_api(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context(&t, 200.0f, 120.0f);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    lui_stack_params panel = panel_params();
    lui_input input;
    reset_input(&input);

    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    begin_panel(ctx, &panel);
    lui_node* scroll = lui_scroll_view_begin(ctx, "scroll", 40.0f);
    LUI_TEST_CHECK(scroll != NULL);
    lui_button(ctx, "b0", "B0");
    lui_button(ctx, "b1", "B1");
    lui_button(ctx, "b2", "B2");
    lui_scroll_view_end(ctx);
    lui_panel_end(ctx);
    lui_end_frame(ctx);

    LUI_TEST_CHECK(scroll->content_size.y == 84.0f);
    LUI_TEST_CHECK(lui_scroll_view_set_offset(scroll, 1000.0f));
    LUI_TEST_CHECK(fabsf(lui_scroll_view_offset(scroll) - 44.0f) < 0.001f);
    LUI_TEST_CHECK(fabsf(scroll->scroll.y - 44.0f) < 0.001f);
    LUI_TEST_CHECK(lui_scroll_view_set_offset(scroll, -5.0f));
    LUI_TEST_CHECK(lui_scroll_view_offset(scroll) == 0.0f);

    LUI_TEST_CHECK(lui_scroll_view_set_offset(scroll, 44.0f));
    LUI_TEST_CHECK(fabsf(scroll->scroll.y - 44.0f) < 0.001f);

    /* 下一帧内容只剩 28 高：内容尺寸在 end_frame 才更新。 */
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    begin_panel(ctx, &panel);
    scroll = lui_scroll_view_begin(ctx, "scroll", 40.0f);
    lui_button(ctx, "b0", "B0");
    lui_scroll_view_end(ctx);
    lui_panel_end(ctx);
    lui_end_frame(ctx);
    LUI_TEST_CHECK(scroll->content_size.y == 28.0f);

    /* 再下一帧 begin 时用上一帧内容尺寸把 offset 夹回 0。 */
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    begin_panel(ctx, &panel);
    scroll = lui_scroll_view_begin(ctx, "scroll", 40.0f);
    LUI_TEST_CHECK(lui_scroll_view_offset(scroll) == 0.0f);
    LUI_TEST_CHECK(scroll->scroll.y == 0.0f);
    lui_button(ctx, "b0", "B0");
    lui_scroll_view_end(ctx);
    lui_panel_end(ctx);
    lui_end_frame(ctx);

    /* 非滚动节点返回 false。 */
    LUI_TEST_CHECK(!lui_scroll_view_set_offset(&ctx->root, 10.0f));

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
    LUI_TEST_CHECK(t.live_bytes == 0);
}

/* -------------------------------------------------------------------------
 * 嵌套滚动：内层裁剪随外层视口收窄
 * ---------------------------------------------------------------------- */

static void test_nested_scroll(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context(&t, 200.0f, 160.0f);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    lui_stack_params panel = panel_params();
    lui_input input;
    reset_input(&input);

    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    begin_panel(ctx, &panel);
    lui_node* outer = lui_scroll_view_begin(ctx, "outer", 40.0f);
    LUI_TEST_CHECK(outer != NULL);
    if (outer) {
        lui_node_set_preferred_size(outer, 40.0f, 40.0f);
    }
    lui_label(ctx, "a", "A");
    lui_label(ctx, "b", "B");
    lui_node* inner = lui_scroll_view_begin(ctx, "inner", 40.0f);
    LUI_TEST_CHECK(inner != NULL);
    if (inner) {
        lui_node_set_preferred_size(inner, 40.0f, 40.0f);
    }
    lui_label(ctx, "c", "C");
    lui_label(ctx, "d", "D");
    lui_label(ctx, "e", "E");
    lui_scroll_view_end(ctx);
    lui_scroll_view_end(ctx);
    lui_panel_end(ctx);
    lui_end_frame(ctx);

    LUI_TEST_CHECK(outer->content_size.y == 72.0f);
    LUI_TEST_CHECK(inner->content_size.y == 48.0f);

    /* inner 在 outer 内容 y=32..72，外层视口 y=0..40。 */
    check_rect(inner->world_rect, 10.0f, 42.0f, 40.0f, 40.0f);
    check_rect(outer->clip_rect, 10.0f, 10.0f, 40.0f, 40.0f);
    check_rect(inner->clip_rect, 10.0f, 42.0f, 40.0f, 8.0f);

    /*
     * 命令：panel 背景、outer 背景、A、B、inner 背景、C。
     * D/E 完全在 inner 裁剪外；C 的 clip 是 inner 的有效矩形。
     */
    LUI_TEST_CHECK(ctx->draw_list.count == 6);
    const lui_draw_cmd* inner_bg = &ctx->draw_list.cmds[4];
    check_rect(inner_bg->clip, 10.0f, 10.0f, 40.0f, 40.0f);
    const lui_draw_cmd* last = &ctx->draw_list.cmds[5];
    check_rect(last->clip, 10.0f, 42.0f, 40.0f, 8.0f);

    reset_input(&input);
    input.mouse_pos = lui_v2(20.0f, 45.0f);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    LUI_TEST_CHECK(ctx->hot_id == inner->id);
    begin_panel(ctx, &panel);
    outer = lui_scroll_view_begin(ctx, "outer", 40.0f);
    if (outer) {
        lui_node_set_preferred_size(outer, 40.0f, 40.0f);
    }
    lui_label(ctx, "a", "A");
    lui_label(ctx, "b", "B");
    inner = lui_scroll_view_begin(ctx, "inner", 40.0f);
    if (inner) {
        lui_node_set_preferred_size(inner, 40.0f, 40.0f);
    }
    lui_label(ctx, "c", "C");
    lui_label(ctx, "d", "D");
    lui_label(ctx, "e", "E");
    lui_scroll_view_end(ctx);
    lui_scroll_view_end(ctx);
    lui_panel_end(ctx);
    lui_end_frame(ctx);

    reset_input(&input);
    input.mouse_pos = lui_v2(20.0f, 60.0f);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    LUI_TEST_CHECK(ctx->hot_id == LUI_ID_NONE);
    begin_panel(ctx, &panel);
    outer = lui_scroll_view_begin(ctx, "outer", 40.0f);
    if (outer) {
        lui_node_set_preferred_size(outer, 40.0f, 40.0f);
    }
    lui_label(ctx, "a", "A");
    lui_label(ctx, "b", "B");
    inner = lui_scroll_view_begin(ctx, "inner", 40.0f);
    if (inner) {
        lui_node_set_preferred_size(inner, 40.0f, 40.0f);
    }
    lui_label(ctx, "c", "C");
    lui_label(ctx, "d", "D");
    lui_label(ctx, "e", "E");
    lui_scroll_view_end(ctx);
    lui_scroll_view_end(ctx);
    lui_panel_end(ctx);
    lui_end_frame(ctx);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
    LUI_TEST_CHECK(t.live_bytes == 0);
}

void lui_test_clip(void) {
    test_nested_clip();
    test_scroll_offset_api();
    test_nested_scroll();
}
