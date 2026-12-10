#include "lui_test.h"

#include "lui/lui_context.h"
#include "lui/lui_draw_list.h"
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

static void press_at(lui_input* input, float x, float y) {
    reset_input(input);
    input->mouse_pos = lui_v2(x, y);
    input->mouse_pressed = LUI_MOUSE_LEFT;
    input->mouse_down = LUI_MOUSE_LEFT;
}

static void release_at(lui_input* input, float x, float y) {
    reset_input(input);
    input->mouse_pos = lui_v2(x, y);
    input->mouse_released = LUI_MOUSE_LEFT;
}

static void key_press(lui_input* input, uint32_t key) {
    reset_input(input);
    input->keys_pressed[key >> 5] |= 1u << (key & 31u);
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
    params.gap = 8.0f;
    return params;
}

static lui_node* begin_panel(lui_context* ctx, const char* key,
                             lui_stack_params* params) {
    lui_node* panel = lui_panel_begin(ctx, key);
    if (panel && params) {
        panel->layout.data = params;
    }
    return panel;
}

/* -------------------------------------------------------------------------
 * button：悬停、按下、松开、外部松开、焦点
 * ---------------------------------------------------------------------- */

static void test_button_click(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context(&t, 320.0f, 200.0f);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    lui_stack_params params = panel_params();
    lui_input input;

    reset_input(&input);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    lui_node* panel = lui_panel_begin(ctx, "panel");
    panel->layout.data = &params;
    lui_button(ctx, "ok", "OK");
    lui_panel_end(ctx);
    lui_end_frame(ctx);

    lui_node* button = panel ? panel->first_child : NULL;
    LUI_TEST_CHECK(button != NULL);
    if (!button) {
        lui_context_destroy(ctx);
        return;
    }
    check_rect(button->world_rect, 10.0f, 10.0f, 64.0f, 28.0f);

    /* 悬停。 */
    reset_input(&input);
    input.mouse_pos = lui_v2(20.0f, 20.0f);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    begin_panel(ctx, "panel", &params);
    lui_button(ctx, "ok", "OK");
    lui_panel_end(ctx);
    LUI_TEST_CHECK(ctx->hot_id == button->id);
    LUI_TEST_CHECK((button->state & LUI_STATE_HOVERED) != 0u);
    lui_end_frame(ctx);

    /* 按下：捕获鼠标并取得焦点。 */
    press_at(&input, 20.0f, 20.0f);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    begin_panel(ctx, "panel", &params);
    bool clicked = lui_button(ctx, "ok", "OK");
    lui_panel_end(ctx);
    LUI_TEST_CHECK(!clicked);
    LUI_TEST_CHECK(ctx->active_id == button->id);
    LUI_TEST_CHECK(ctx->focus_id == button->id);
    LUI_TEST_CHECK((button->state & LUI_STATE_PRESSED) != 0u);
    lui_end_frame(ctx);

    /* 松开：点击成立，active 被清掉，焦点保留。 */
    release_at(&input, 20.0f, 20.0f);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    begin_panel(ctx, "panel", &params);
    clicked = lui_button(ctx, "ok", "OK");
    lui_panel_end(ctx);
    LUI_TEST_CHECK(clicked);
    LUI_TEST_CHECK(ctx->active_id == LUI_ID_NONE);
    LUI_TEST_CHECK(ctx->focus_id == button->id);
    LUI_TEST_CHECK((button->state & LUI_STATE_FOCUSED) != 0u);
    lui_end_frame(ctx);

    /* 在控件外松开：不产生点击。 */
    press_at(&input, 20.0f, 20.0f);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    begin_panel(ctx, "panel", &params);
    lui_button(ctx, "ok", "OK");
    lui_panel_end(ctx);
    lui_end_frame(ctx);

    release_at(&input, 1.0f, 1.0f);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    begin_panel(ctx, "panel", &params);
    clicked = lui_button(ctx, "ok", "OK");
    lui_panel_end(ctx);
    LUI_TEST_CHECK(!clicked);
    LUI_TEST_CHECK(ctx->active_id == LUI_ID_NONE);
    lui_end_frame(ctx);

    /* 点空白处：焦点也被清掉。 */
    press_at(&input, 1.0f, 1.0f);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    begin_panel(ctx, "panel", &params);
    lui_button(ctx, "ok", "OK");
    lui_panel_end(ctx);
    LUI_TEST_CHECK(ctx->focus_id == LUI_ID_NONE);
    lui_end_frame(ctx);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
}

/* -------------------------------------------------------------------------
 * checkbox：点击切换
 * ---------------------------------------------------------------------- */

static void test_checkbox_toggle(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context(&t, 320.0f, 200.0f);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    lui_stack_params params = panel_params();
    lui_input input;
    bool checked = false;

    reset_input(&input);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    lui_node* panel = lui_panel_begin(ctx, "panel");
    panel->layout.data = &params;
    lui_checkbox(ctx, "check", "Check", &checked);
    lui_panel_end(ctx);
    lui_end_frame(ctx);

    lui_node* box = panel ? panel->first_child : NULL;
    LUI_TEST_CHECK(box != NULL);
    if (!box) {
        lui_context_destroy(ctx);
        return;
    }
    check_rect(box->world_rect, 10.0f, 10.0f, 64.0f, 20.0f);

    press_at(&input, 20.0f, 20.0f);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    begin_panel(ctx, "panel", &params);
    lui_checkbox(ctx, "check", "Check", &checked);
    lui_panel_end(ctx);
    LUI_TEST_CHECK(!checked);
    lui_end_frame(ctx);

    release_at(&input, 20.0f, 20.0f);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    begin_panel(ctx, "panel", &params);
    bool clicked = lui_checkbox(ctx, "check", "Check", &checked);
    lui_panel_end(ctx);
    LUI_TEST_CHECK(clicked);
    LUI_TEST_CHECK(checked);
    lui_end_frame(ctx);

    press_at(&input, 20.0f, 20.0f);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    begin_panel(ctx, "panel", &params);
    lui_checkbox(ctx, "check", "Check", &checked);
    lui_panel_end(ctx);
    lui_end_frame(ctx);

    release_at(&input, 20.0f, 20.0f);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    begin_panel(ctx, "panel", &params);
    lui_checkbox(ctx, "check", "Check", &checked);
    lui_panel_end(ctx);
    LUI_TEST_CHECK(!checked);
    lui_end_frame(ctx);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
}

/* -------------------------------------------------------------------------
 * slider：拖动与键盘
 * ---------------------------------------------------------------------- */

static void test_slider_drag_keyboard(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context(&t, 320.0f, 200.0f);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    lui_stack_params params = panel_params();
    lui_input input;
    float value = 0.5f;

    reset_input(&input);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    lui_node* panel = lui_panel_begin(ctx, "panel");
    panel->layout.data = &params;
    lui_slider(ctx, "slider", &value, 0.0f, 1.0f);
    lui_panel_end(ctx);
    lui_end_frame(ctx);

    lui_node* slider = panel ? panel->first_child : NULL;
    LUI_TEST_CHECK(slider != NULL);
    if (!slider) {
        lui_context_destroy(ctx);
        return;
    }
    check_rect(slider->world_rect, 10.0f, 10.0f, 180.0f, 24.0f);

    /* 按在轨道 75% 处：同一帧内更新。 */
    float track_x = slider->world_rect.x + 8.0f;
    float track_w = slider->world_rect.w - 16.0f;
    press_at(&input, track_x + track_w * 0.75f,
             slider->world_rect.y + 12.0f);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    begin_panel(ctx, "panel", &params);
    bool changed = lui_slider(ctx, "slider", &value, 0.0f, 1.0f);
    lui_panel_end(ctx);
    LUI_TEST_CHECK(changed);
    LUI_TEST_CHECK(fabsf(value - 0.75f) < 0.001f);
    LUI_TEST_CHECK(ctx->active_id == slider->id);
    lui_end_frame(ctx);

    release_at(&input, track_x + track_w * 0.75f,
               slider->world_rect.y + 12.0f);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    begin_panel(ctx, "panel", &params);
    changed = lui_slider(ctx, "slider", &value, 0.0f, 1.0f);
    lui_panel_end(ctx);
    LUI_TEST_CHECK(!changed);
    LUI_TEST_CHECK(ctx->active_id == LUI_ID_NONE);
    lui_end_frame(ctx);

    /* 焦点仍在 slider，方向键步进 1/100。 */
    key_press(&input, LUI_KEY_RIGHT);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    begin_panel(ctx, "panel", &params);
    changed = lui_slider(ctx, "slider", &value, 0.0f, 1.0f);
    lui_panel_end(ctx);
    LUI_TEST_CHECK(changed);
    LUI_TEST_CHECK(fabsf(value - 0.76f) < 0.001f);
    lui_end_frame(ctx);

    key_press(&input, LUI_KEY_LEFT);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    begin_panel(ctx, "panel", &params);
    lui_slider(ctx, "slider", &value, 0.0f, 1.0f);
    lui_panel_end(ctx);
    LUI_TEST_CHECK(fabsf(value - 0.75f) < 0.001f);
    lui_end_frame(ctx);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
}

/* -------------------------------------------------------------------------
 * text_input：焦点、插入、删除、UTF-8 光标
 * ---------------------------------------------------------------------- */

static void test_text_input_edit(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context(&t, 320.0f, 200.0f);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    lui_stack_params params = panel_params();
    lui_input input;
    char buffer[16] = "ab";

    reset_input(&input);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    lui_node* panel = lui_panel_begin(ctx, "panel");
    panel->layout.data = &params;
    lui_text_input(ctx, "input", buffer, sizeof(buffer));
    lui_panel_end(ctx);
    lui_end_frame(ctx);

    lui_node* field = panel ? panel->first_child : NULL;
    LUI_TEST_CHECK(field != NULL);
    if (!field) {
        lui_context_destroy(ctx);
        return;
    }
    check_rect(field->world_rect, 10.0f, 10.0f, 200.0f, 28.0f);
    /* 第一帧不能把调用者的缓冲区清空。 */
    LUI_TEST_CHECK(strcmp(buffer, "ab") == 0);

    press_at(&input, field->world_rect.x + 20.0f,
             field->world_rect.y + 14.0f);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    begin_panel(ctx, "panel", &params);
    lui_text_input(ctx, "input", buffer, sizeof(buffer));
    lui_panel_end(ctx);
    LUI_TEST_CHECK(ctx->focus_id == field->id);
    LUI_TEST_CHECK(ctx->text_cursor == 2u);
    LUI_TEST_CHECK(strcmp(buffer, "ab") == 0);
    lui_end_frame(ctx);

    release_at(&input, field->world_rect.x + 20.0f,
               field->world_rect.y + 14.0f);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    begin_panel(ctx, "panel", &params);
    lui_text_input(ctx, "input", buffer, sizeof(buffer));
    lui_panel_end(ctx);
    lui_end_frame(ctx);

    /* 插入 ASCII。 */
    reset_input(&input);
    input.text_utf8 = "c";
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    begin_panel(ctx, "panel", &params);
    bool changed = lui_text_input(ctx, "input", buffer, sizeof(buffer));
    lui_panel_end(ctx);
    LUI_TEST_CHECK(changed);
    LUI_TEST_CHECK(strcmp(buffer, "abc") == 0);
    LUI_TEST_CHECK(ctx->text_cursor == 3u);
    lui_end_frame(ctx);

    /* Backspace。 */
    key_press(&input, LUI_KEY_BACKSPACE);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    begin_panel(ctx, "panel", &params);
    changed = lui_text_input(ctx, "input", buffer, sizeof(buffer));
    lui_panel_end(ctx);
    LUI_TEST_CHECK(changed);
    LUI_TEST_CHECK(strcmp(buffer, "ab") == 0);
    lui_end_frame(ctx);

    /* 左移 + Delete。 */
    key_press(&input, LUI_KEY_LEFT);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    begin_panel(ctx, "panel", &params);
    lui_text_input(ctx, "input", buffer, sizeof(buffer));
    lui_panel_end(ctx);
    LUI_TEST_CHECK(ctx->text_cursor == 1u);
    lui_end_frame(ctx);

    key_press(&input, LUI_KEY_DELETE);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    begin_panel(ctx, "panel", &params);
    changed = lui_text_input(ctx, "input", buffer, sizeof(buffer));
    lui_panel_end(ctx);
    LUI_TEST_CHECK(changed);
    LUI_TEST_CHECK(strcmp(buffer, "a") == 0);
    lui_end_frame(ctx);

    /* 插入 UTF-8：光标按字节前进，不落在续字节上。 */
    reset_input(&input);
    input.text_utf8 = "\xE4\xB8\xAD"; /* 中 */
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    begin_panel(ctx, "panel", &params);
    changed = lui_text_input(ctx, "input", buffer, sizeof(buffer));
    lui_panel_end(ctx);
    LUI_TEST_CHECK(changed);
    LUI_TEST_CHECK(strcmp(buffer, "a\xE4\xB8\xAD") == 0);
    LUI_TEST_CHECK(ctx->text_cursor == 4u);
    lui_end_frame(ctx);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
}

static void test_text_input_capacity(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context(&t, 200.0f, 120.0f);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    lui_input input;
    char buffer[4] = "abc";

    reset_input(&input);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    lui_text_input(ctx, "input", buffer, sizeof(buffer));
    lui_end_frame(ctx);

    press_at(&input, 20.0f, 20.0f);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    lui_text_input(ctx, "input", buffer, sizeof(buffer));
    lui_end_frame(ctx);

    reset_input(&input);
    input.text_utf8 = "d";
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    bool changed = lui_text_input(ctx, "input", buffer, sizeof(buffer));
    lui_end_frame(ctx);

    LUI_TEST_CHECK(!changed);
    LUI_TEST_CHECK(strcmp(buffer, "abc") == 0);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
}

/* -------------------------------------------------------------------------
 * scroll_view：内容尺寸、滚轮、裁剪、命中
 * ---------------------------------------------------------------------- */

static void test_scroll_view(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context(&t, 200.0f, 200.0f);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    lui_stack_params params = panel_params();
    params.padding = lui_inset_all(10.0f);
    params.gap = 0.0f;
    params.cross_align = LUI_ALIGN_STRETCH;

    lui_input input;
    reset_input(&input);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    lui_node* root_panel = begin_panel(ctx, "panel", &params);
    lui_node* scroll = lui_scroll_view_begin(ctx, "scroll", 40.0f);
    lui_button(ctx, "a", "A");
    lui_button(ctx, "b", "B");
    lui_button(ctx, "c", "C");
    lui_scroll_view_end(ctx);
    lui_panel_end(ctx);
    lui_end_frame(ctx);

    LUI_TEST_CHECK(scroll != NULL);
    if (!scroll) {
        lui_context_destroy(ctx);
        return;
    }
    check_rect(scroll->world_rect, 10.0f, 10.0f, 180.0f, 40.0f);
    check_rect(scroll->clip_rect, 10.0f, 10.0f, 180.0f, 40.0f);
    LUI_TEST_CHECK(fabsf(scroll->content_size.y - 84.0f) < 0.001f);

    lui_node* a = scroll->first_child;
    lui_node* b = a ? a->next_sibling : NULL;
    lui_node* c = b ? b->next_sibling : NULL;
    LUI_TEST_CHECK(a && b && c);
    if (!a || !b || !c) {
        lui_context_destroy(ctx);
        return;
    }
    check_rect(a->world_rect, 10.0f, 10.0f, 64.0f, 28.0f);
    check_rect(b->world_rect, 10.0f, 38.0f, 64.0f, 28.0f);
    check_rect(c->world_rect, 10.0f, 66.0f, 64.0f, 28.0f);

    /* 子命令裁剪到滚动视口：panel/scroll 的 RECT，a 与 b 各一条 RECT+TEXT，
       c 完全在 clip 外被丢弃。 */
    LUI_TEST_CHECK(ctx->draw_list.count == 6);
    check_rect(ctx->draw_list.cmds[2].clip, 10.0f, 10.0f, 180.0f, 40.0f);

    /* 滚轮向下：offset 40，子节点整体上移。 */
    reset_input(&input);
    input.mouse_pos = lui_v2(50.0f, 20.0f);
    input.wheel = -1.0f;
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    begin_panel(ctx, "panel", &params);
    lui_scroll_view_begin(ctx, "scroll", 40.0f);
    lui_button(ctx, "a", "A");
    lui_button(ctx, "b", "B");
    lui_button(ctx, "c", "C");
    lui_scroll_view_end(ctx);
    lui_panel_end(ctx);
    lui_end_frame(ctx);
    LUI_TEST_CHECK(fabsf(scroll->scroll.y - 40.0f) < 0.001f);
    LUI_TEST_CHECK(fabsf(scroll->content_size.y - 84.0f) < 0.001f);
    check_rect(a->world_rect, 10.0f, -30.0f, 64.0f, 28.0f);
    check_rect(b->world_rect, 10.0f, -2.0f, 64.0f, 28.0f);
    check_rect(c->world_rect, 10.0f, 26.0f, 64.0f, 28.0f);

    /* 命中测试使用上一帧几何，并且必须落在裁剪区内。 */
    reset_input(&input);
    input.mouse_pos = lui_v2(50.0f, 48.0f);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    LUI_TEST_CHECK(ctx->hot_id == c->id);
    begin_panel(ctx, "panel", &params);
    lui_scroll_view_begin(ctx, "scroll", 40.0f);
    lui_button(ctx, "a", "A");
    lui_button(ctx, "b", "B");
    lui_button(ctx, "c", "C");
    lui_scroll_view_end(ctx);
    lui_panel_end(ctx);
    lui_end_frame(ctx);

    reset_input(&input);
    input.mouse_pos = lui_v2(50.0f, 52.0f);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    LUI_TEST_CHECK(ctx->hot_id == LUI_ID_NONE);
    begin_panel(ctx, "panel", &params);
    lui_scroll_view_begin(ctx, "scroll", 40.0f);
    lui_button(ctx, "a", "A");
    lui_button(ctx, "b", "B");
    lui_button(ctx, "c", "C");
    lui_scroll_view_end(ctx);
    lui_panel_end(ctx);
    lui_end_frame(ctx);

    /* 滚轮回到顶部。 */
    reset_input(&input);
    input.mouse_pos = lui_v2(50.0f, 20.0f);
    input.wheel = 1.0f;
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    begin_panel(ctx, "panel", &params);
    lui_scroll_view_begin(ctx, "scroll", 40.0f);
    lui_button(ctx, "a", "A");
    lui_button(ctx, "b", "B");
    lui_button(ctx, "c", "C");
    lui_scroll_view_end(ctx);
    lui_panel_end(ctx);
    LUI_TEST_CHECK(fabsf(scroll->scroll.y) < 0.001f);
    lui_end_frame(ctx);

    /* hidden 节点不参与命中。 */
    a->flags |= LUI_NODE_FLAG_HIDDEN;
    reset_input(&input);
    input.mouse_pos = lui_v2(50.0f, 20.0f);
    lui_begin_frame(ctx, &input, 1.0f / 60.0f);
    LUI_TEST_CHECK(ctx->hot_id == scroll->id);
    begin_panel(ctx, "panel", &params);
    lui_scroll_view_begin(ctx, "scroll", 40.0f);
    lui_button(ctx, "a", "A");
    lui_button(ctx, "b", "B");
    lui_button(ctx, "c", "C");
    lui_scroll_view_end(ctx);
    lui_panel_end(ctx);
    lui_end_frame(ctx);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
}

void lui_test_widgets(void) {
    test_button_click();
    test_checkbox_toggle();
    test_slider_drag_keyboard();
    test_text_input_edit();
    test_text_input_capacity();
    test_scroll_view();
}
