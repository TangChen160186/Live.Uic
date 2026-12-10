#include "lui_test.h"

#include "lui/lui_context.h"
#include "lui/lui_focus.h"
#include "lui/lui_node.h"
#include "lui/lui_widgets.h"

#include <string.h>

static lui_context* make_context(void) {
    lui_context_desc desc;
    memset(&desc, 0, sizeof(desc));
    desc.base_clip = lui_rect_make(0.0f, 0.0f, 320.0f, 200.0f);
    return lui_context_create(&desc);
}

static void reset_input(lui_input* input) {
    memset(input, 0, sizeof(*input));
    input->mouse_pos = lui_v2(-1000.0f, -1000.0f);
}

static void tap_key(lui_input* input, uint32_t key) {
    reset_input(input);
    input->keys_pressed[key >> 5] |= 1u << (key & 31u);
    input->keys_down[key >> 5] |= 1u << (key & 31u);
}

static void frame_buttons(lui_context* ctx, const lui_input* input) {
    lui_begin_frame(ctx, input, 0.016f);
    lui_button(ctx, "a", "A");
    lui_button(ctx, "b", "B");
    lui_button(ctx, "c", "C");
    lui_end_frame(ctx);
}

static void test_tab_order(void) {
    lui_context* ctx = make_context();
    lui_input input;
    reset_input(&input);

    frame_buttons(ctx, &input);
    LUI_TEST_CHECK(lui_focus_get(ctx) == LUI_ID_NONE);

    lui_id a = lui_id_from_string("a");
    lui_id b = lui_id_from_string("b");
    lui_id c = lui_id_from_string("c");

    tap_key(&input, LUI_KEY_TAB);
    frame_buttons(ctx, &input);
    LUI_TEST_CHECK(lui_focus_get(ctx) == a);

    tap_key(&input, LUI_KEY_TAB);
    frame_buttons(ctx, &input);
    LUI_TEST_CHECK(lui_focus_get(ctx) == b);

    tap_key(&input, LUI_KEY_TAB);
    frame_buttons(ctx, &input);
    LUI_TEST_CHECK(lui_focus_get(ctx) == c);

    tap_key(&input, LUI_KEY_TAB);
    frame_buttons(ctx, &input);
    LUI_TEST_CHECK(lui_focus_get(ctx) == a);

    tap_key(&input, LUI_KEY_TAB);
    input.modifiers = LUI_MOD_SHIFT;
    frame_buttons(ctx, &input);
    LUI_TEST_CHECK(lui_focus_get(ctx) == c);

    lui_context_destroy(ctx);
}

static void frame_buttons_with_hidden(lui_context* ctx, const lui_input* input,
                                      bool hide_b, bool disable_b) {
    lui_begin_frame(ctx, input, 0.016f);
    lui_button(ctx, "a", "A");
    lui_button(ctx, "b", "B");
    lui_button(ctx, "c", "C");
    lui_node* b_node = lui_node_find(ctx, lui_id_from_string("b"));
    LUI_TEST_CHECK(b_node != NULL);
    if (hide_b) {
        b_node->flags |= LUI_NODE_FLAG_HIDDEN;
    }
    if (disable_b) {
        b_node->flags |= LUI_NODE_FLAG_DISABLED;
    }
    lui_end_frame(ctx);
}

static void test_focus_skips_hidden_and_disabled(void) {
    lui_context* ctx = make_context();
    lui_input input;
    reset_input(&input);

    frame_buttons_with_hidden(ctx, &input, false, false);

    tap_key(&input, LUI_KEY_TAB);
    frame_buttons_with_hidden(ctx, &input, true, false);
    LUI_TEST_CHECK(lui_focus_get(ctx) == lui_id_from_string("a"));

    /* 在 a 获得焦点的同一帧隐藏 b；下一帧 Tab 应直接跳到 c。 */
    tap_key(&input, LUI_KEY_TAB);
    frame_buttons_with_hidden(ctx, &input, false, true);
    LUI_TEST_CHECK(lui_focus_get(ctx) == lui_id_from_string("c"));

    /* 在 c 获得焦点的同一帧禁用 b；下一帧 Tab 应绕回 a。 */
    tap_key(&input, LUI_KEY_TAB);
    frame_buttons_with_hidden(ctx, &input, false, false);
    LUI_TEST_CHECK(lui_focus_get(ctx) == lui_id_from_string("a"));

    lui_context_destroy(ctx);
}

static void test_enter_activates_button(void) {
    lui_context* ctx = make_context();
    lui_input input;
    reset_input(&input);

    lui_begin_frame(ctx, &input, 0.016f);
    lui_button(ctx, "ok", "OK");
    lui_end_frame(ctx);

    tap_key(&input, LUI_KEY_TAB);
    lui_begin_frame(ctx, &input, 0.016f);
    LUI_TEST_CHECK(lui_button(ctx, "ok", "OK") == false);
    lui_end_frame(ctx);
    LUI_TEST_CHECK(lui_focus_get(ctx) == lui_id_from_string("ok"));

    tap_key(&input, LUI_KEY_ENTER);
    lui_begin_frame(ctx, &input, 0.016f);
    bool clicked = lui_button(ctx, "ok", "OK");
    lui_end_frame(ctx);
    LUI_TEST_CHECK(clicked);

    lui_context_destroy(ctx);
}

static void test_space_toggles_checkbox(void) {
    lui_context* ctx = make_context();
    lui_input input;
    reset_input(&input);
    bool value = false;

    lui_begin_frame(ctx, &input, 0.016f);
    lui_checkbox(ctx, "check", "Check", &value);
    lui_end_frame(ctx);

    tap_key(&input, LUI_KEY_TAB);
    lui_begin_frame(ctx, &input, 0.016f);
    lui_checkbox(ctx, "check", "Check", &value);
    lui_end_frame(ctx);
    LUI_TEST_CHECK(lui_focus_get(ctx) == lui_id_from_string("check"));

    tap_key(&input, LUI_KEY_SPACE);
    lui_begin_frame(ctx, &input, 0.016f);
    bool changed = lui_checkbox(ctx, "check", "Check", &value);
    lui_end_frame(ctx);
    LUI_TEST_CHECK(changed);
    LUI_TEST_CHECK(value);

    lui_context_destroy(ctx);
}

static void test_slider_keys(void) {
    lui_context* ctx = make_context();
    lui_input input;
    reset_input(&input);
    float value = 50.0f;

    lui_begin_frame(ctx, &input, 0.016f);
    lui_slider(ctx, "slider", &value, 0.0f, 100.0f);
    lui_end_frame(ctx);

    tap_key(&input, LUI_KEY_TAB);
    lui_begin_frame(ctx, &input, 0.016f);
    lui_slider(ctx, "slider", &value, 0.0f, 100.0f);
    lui_end_frame(ctx);
    LUI_TEST_CHECK(lui_focus_get(ctx) == lui_id_from_string("slider"));

    tap_key(&input, LUI_KEY_END);
    lui_begin_frame(ctx, &input, 0.016f);
    lui_slider(ctx, "slider", &value, 0.0f, 100.0f);
    lui_end_frame(ctx);
    LUI_TEST_CHECK_FLOAT(value, 100.0f, 0.001f);

    tap_key(&input, LUI_KEY_HOME);
    lui_begin_frame(ctx, &input, 0.016f);
    lui_slider(ctx, "slider", &value, 0.0f, 100.0f);
    lui_end_frame(ctx);
    LUI_TEST_CHECK_FLOAT(value, 0.0f, 0.001f);

    tap_key(&input, LUI_KEY_RIGHT);
    lui_begin_frame(ctx, &input, 0.016f);
    lui_slider(ctx, "slider", &value, 0.0f, 100.0f);
    lui_end_frame(ctx);
    LUI_TEST_CHECK_FLOAT(value, 1.0f, 0.001f);

    lui_context_destroy(ctx);
}

static void test_text_input_focus(void) {
    lui_context* ctx = make_context();
    lui_input input;
    reset_input(&input);
    char buffer[16] = "hi";

    lui_begin_frame(ctx, &input, 0.016f);
    lui_text_input(ctx, "input", buffer, sizeof(buffer));
    lui_button(ctx, "after", "After");
    lui_end_frame(ctx);

    tap_key(&input, LUI_KEY_TAB);
    lui_begin_frame(ctx, &input, 0.016f);
    lui_text_input(ctx, "input", buffer, sizeof(buffer));
    lui_button(ctx, "after", "After");
    lui_end_frame(ctx);
    LUI_TEST_CHECK(lui_focus_get(ctx) == lui_id_from_string("input"));

    reset_input(&input);
    input.text_utf8 = "!";
    lui_begin_frame(ctx, &input, 0.016f);
    lui_text_input(ctx, "input", buffer, sizeof(buffer));
    lui_button(ctx, "after", "After");
    lui_end_frame(ctx);
    LUI_TEST_CHECK(strcmp(buffer, "hi!") == 0);

    /* Tab 移到按钮；同一帧的文本不再进入输入框。 */
    tap_key(&input, LUI_KEY_TAB);
    input.text_utf8 = "?";
    lui_begin_frame(ctx, &input, 0.016f);
    lui_text_input(ctx, "input", buffer, sizeof(buffer));
    lui_button(ctx, "after", "After");
    lui_end_frame(ctx);
    LUI_TEST_CHECK(lui_focus_get(ctx) == lui_id_from_string("after"));
    LUI_TEST_CHECK(strcmp(buffer, "hi!") == 0);

    lui_context_destroy(ctx);
}

static void test_focus_fallback_after_prune(void) {
    lui_context* ctx = make_context();
    lui_input input;
    reset_input(&input);

    lui_begin_frame(ctx, &input, 0.016f);
    lui_panel_begin(ctx, "panel");
    lui_button(ctx, "inside", "Inside");
    lui_panel_end(ctx);
    lui_end_frame(ctx);

    tap_key(&input, LUI_KEY_TAB);
    lui_begin_frame(ctx, &input, 0.016f);
    lui_panel_begin(ctx, "panel");
    lui_button(ctx, "inside", "Inside");
    lui_panel_end(ctx);
    lui_end_frame(ctx);
    LUI_TEST_CHECK(lui_focus_get(ctx) ==
                   lui_id_child(lui_id_from_string("panel"), "inside"));

    /* 下一帧不再声明按钮：焦点应回退；panel 不可聚焦，最终清空。 */
    lui_begin_frame(ctx, &input, 0.016f);
    lui_panel_begin(ctx, "panel");
    lui_panel_end(ctx);
    lui_end_frame(ctx);
    LUI_TEST_CHECK(lui_focus_get(ctx) == LUI_ID_NONE);
    LUI_TEST_CHECK(lui_focus_node(ctx) == NULL);

    lui_context_destroy(ctx);
}

static void test_focus_set_api(void) {
    lui_context* ctx = make_context();
    lui_input input;
    reset_input(&input);

    frame_buttons(ctx, &input);

    lui_id b = lui_id_from_string("b");
    LUI_TEST_CHECK(lui_focus_set(ctx, b));
    LUI_TEST_CHECK(lui_focus_get(ctx) == b);
    LUI_TEST_CHECK(lui_focus_node(ctx) != NULL);
    LUI_TEST_CHECK(lui_focus_set(ctx, 0x12345u) == false);

    LUI_TEST_CHECK(lui_focus_next(ctx, false));
    LUI_TEST_CHECK(lui_focus_get(ctx) == lui_id_from_string("c"));

    LUI_TEST_CHECK(lui_focus_set(ctx, LUI_ID_NONE));
    LUI_TEST_CHECK(lui_focus_get(ctx) == LUI_ID_NONE);

    lui_context_destroy(ctx);
}

void lui_test_focus(void) {
    test_tab_order();
    test_focus_skips_hidden_and_disabled();
    test_enter_activates_button();
    test_space_toggles_checkbox();
    test_slider_keys();
    test_text_input_focus();
    test_focus_fallback_after_prune();
    test_focus_set_api();
}
