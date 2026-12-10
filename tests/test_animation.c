#include "lui_test.h"

#include "lui/lui_anim.h"
#include "lui/lui_context.h"
#include "lui/lui_layout.h"
#include "lui/lui_node.h"
#include "lui/lui_paint.h"
#include "lui/lui_style.h"

#include <string.h>

static lui_context* make_context(void) {
    lui_context_desc desc;
    memset(&desc, 0, sizeof(desc));
    desc.base_clip = lui_rect_make(0.0f, 0.0f, 320.0f, 200.0f);
    return lui_context_create(&desc);
}

static void configure_root(lui_context* ctx, lui_stack_params* params) {
    *params = lui_stack_params_default();
    ctx->root.layout.iface = &lui_layout_stack_iface;
    ctx->root.layout.data = params;
}

static void begin_empty(lui_context* ctx, float dt) {
    lui_input input;
    memset(&input, 0, sizeof(input));
    lui_begin_frame(ctx, &input, dt);
}

static void animation_paint(lui_node* node, lui_paint_ctx* ctx) {
    lui_paint_rect(ctx, node->world_rect, node->style.background,
                   node->style.radius);
}

static lui_node* begin_panel(lui_context* ctx, lui_id id, float width,
                             float height) {
    lui_node* panel = lui_node_begin(ctx, id);
    lui_node_set_layout(panel, &lui_layout_none_iface, NULL);
    lui_node_set_preferred_size(panel, width, height);
    panel->paint = animation_paint;
    return panel;
}

static int done_calls;

static void on_done(lui_context* ctx, lui_node* node, uint32_t channel,
                    void* user) {
    LUI_UNUSED(ctx);
    LUI_UNUSED(node);
    LUI_UNUSED(channel);
    ++(*(int*)user);
}

static void test_height_drives_layout(void) {
    lui_context* ctx = make_context();
    lui_stack_params root;
    configure_root(ctx, &root);

    done_calls = 0;
    lui_animate_params params = {&lui_motion_linear_iface, 0.2f, on_done,
                                 &done_calls};

    begin_empty(ctx, 0.1f);
    lui_node* panel = begin_panel(ctx, 1, 200.0f, 50.0f);
    LUI_TEST_CHECK(lui_animate(ctx, panel, LUI_CHANNEL_H, 150.0f, &params));
    lui_node_end(ctx);
    lui_end_frame(ctx);
    LUI_TEST_CHECK_FLOAT(panel->rect.h, 50.0f, 0.01f);

    begin_empty(ctx, 0.1f);
    lui_node_begin(ctx, 1);
    lui_node_end(ctx);
    lui_end_frame(ctx);
    LUI_TEST_CHECK_FLOAT(panel->rect.h, 100.0f, 0.01f);
    LUI_TEST_CHECK(done_calls == 0);

    begin_empty(ctx, 0.1f);
    lui_node_begin(ctx, 1);
    lui_node_end(ctx);
    lui_end_frame(ctx);
    LUI_TEST_CHECK_FLOAT(panel->rect.h, 150.0f, 0.01f);
    LUI_TEST_CHECK(done_calls == 1);

    lui_context_destroy(ctx);
}

static void test_redirect_from_current(void) {
    lui_context* ctx = make_context();
    lui_stack_params root;
    configure_root(ctx, &root);

    lui_animate_params to_hundred = {&lui_motion_linear_iface, 0.2f, NULL,
                                     NULL};
    lui_animate_params to_zero = {&lui_motion_linear_iface, 0.1f, NULL, NULL};

    begin_empty(ctx, 0.1f);
    lui_node* panel = begin_panel(ctx, 2, 200.0f, 50.0f);
    LUI_TEST_CHECK(lui_animate(ctx, panel, LUI_CHANNEL_H, 100.0f,
                               &to_hundred));
    lui_node_end(ctx);
    lui_end_frame(ctx);

    begin_empty(ctx, 0.1f);
    lui_node_begin(ctx, 2);
    LUI_TEST_CHECK(lui_animate(ctx, panel, LUI_CHANNEL_H, 0.0f, &to_zero));
    lui_node_end(ctx);
    lui_end_frame(ctx);
    LUI_TEST_CHECK_FLOAT(panel->rect.h, 75.0f, 0.01f);

    begin_empty(ctx, 0.1f);
    lui_node_begin(ctx, 2);
    lui_node_end(ctx);
    lui_end_frame(ctx);
    LUI_TEST_CHECK_FLOAT(panel->rect.h, 0.0f, 0.01f);

    lui_context_destroy(ctx);
}

static void test_color_animation(void) {
    lui_context* ctx = make_context();
    lui_stack_params root;
    configure_root(ctx, &root);

    const lui_color red = {1.0f, 0.0f, 0.0f, 1.0f};
    const lui_color blue = {0.0f, 0.0f, 1.0f, 1.0f};

    begin_empty(ctx, 0.1f);
    lui_node* panel = begin_panel(ctx, 3, 200.0f, 50.0f);
    lui_style_set_background(&panel->style_override, red);
    lui_node_end(ctx);
    lui_end_frame(ctx);
    LUI_TEST_CHECK(ctx->draw_list.count == 1u);
    LUI_TEST_CHECK_FLOAT(ctx->draw_list.cmds[0].color.r, 1.0f, 0.001f);

    lui_animate_params params = {&lui_motion_linear_iface, 0.2f, NULL, NULL};

    begin_empty(ctx, 0.1f);
    lui_node_begin(ctx, 3);
    LUI_TEST_CHECK(lui_animate_color(ctx, panel, blue, &params));
    LUI_TEST_CHECK(!lui_animate(ctx, panel, LUI_CHANNEL_COLOR, 0.0f, NULL));
    lui_node_end(ctx);
    lui_end_frame(ctx);
    LUI_TEST_CHECK_FLOAT(ctx->draw_list.cmds[0].color.r, 1.0f, 0.001f);

    begin_empty(ctx, 0.1f);
    lui_node_begin(ctx, 3);
    lui_node_end(ctx);
    lui_end_frame(ctx);
    LUI_TEST_CHECK_FLOAT(ctx->draw_list.cmds[0].color.r, 0.5f, 0.001f);
    LUI_TEST_CHECK_FLOAT(ctx->draw_list.cmds[0].color.b, 0.5f, 0.001f);

    begin_empty(ctx, 0.1f);
    lui_node_begin(ctx, 3);
    lui_node_end(ctx);
    lui_end_frame(ctx);
    LUI_TEST_CHECK_FLOAT(ctx->draw_list.cmds[0].color.r, 0.0f, 0.001f);
    LUI_TEST_CHECK_FLOAT(ctx->draw_list.cmds[0].color.b, 1.0f, 0.001f);

    lui_context_destroy(ctx);
}

static void test_opacity_and_offset(void) {
    lui_context* ctx = make_context();
    lui_stack_params root;
    configure_root(ctx, &root);

    lui_animate_params opacity = {&lui_motion_linear_iface, 0.2f, NULL, NULL};
    lui_animate_params offset = {&lui_motion_linear_iface, 0.2f, NULL, NULL};

    begin_empty(ctx, 0.1f);
    lui_node* panel = begin_panel(ctx, 4, 200.0f, 50.0f);
    lui_style_set_background(&panel->style_override,
                             lui_color_rgba_f(0.1f, 0.2f, 0.3f, 1.0f));
    lui_node_end(ctx);
    lui_end_frame(ctx);

    begin_empty(ctx, 0.1f);
    lui_node_begin(ctx, 4);
    LUI_TEST_CHECK(lui_animate(ctx, panel, LUI_CHANNEL_OPACITY, 0.5f,
                               &opacity));
    LUI_TEST_CHECK(lui_animate(ctx, panel, LUI_CHANNEL_X, 20.0f, &offset));
    lui_node_end(ctx);
    lui_end_frame(ctx);
    LUI_TEST_CHECK_FLOAT(ctx->draw_list.cmds[0].color.a, 1.0f, 0.001f);
    LUI_TEST_CHECK_FLOAT(ctx->draw_list.cmds[0].rect.x, 0.0f, 0.001f);

    begin_empty(ctx, 0.1f);
    lui_node_begin(ctx, 4);
    lui_node_end(ctx);
    lui_end_frame(ctx);
    LUI_TEST_CHECK_FLOAT(ctx->draw_list.cmds[0].color.a, 0.75f, 0.001f);
    LUI_TEST_CHECK_FLOAT(ctx->draw_list.cmds[0].rect.x, 10.0f, 0.001f);

    begin_empty(ctx, 0.1f);
    lui_node_begin(ctx, 4);
    lui_node_end(ctx);
    lui_end_frame(ctx);
    LUI_TEST_CHECK_FLOAT(ctx->draw_list.cmds[0].color.a, 0.5f, 0.001f);
    LUI_TEST_CHECK_FLOAT(ctx->draw_list.cmds[0].rect.x, 20.0f, 0.001f);

    lui_context_destroy(ctx);
}

void lui_test_animation(void) {
    test_height_drives_layout();
    test_redirect_from_current();
    test_color_animation();
    test_opacity_and_offset();
}
