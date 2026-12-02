#include "lui_test.h"

#include "lui/lui_draw_list.h"

static bool rect_eq(lui_rect a, lui_rect b) {
    const float eps = 0.0001f;
    return fabsf(a.x - b.x) <= eps && fabsf(a.y - b.y) <= eps &&
           fabsf(a.w - b.w) <= eps && fabsf(a.h - b.h) <= eps;
}

static void test_init_and_rect(void) {
    lui_draw_list list;
    lui_draw_list_init(&list, NULL, lui_rect_make(0.0f, 0.0f, 200.0f, 100.0f));

    LUI_TEST_CHECK(list.count == 0u);
    LUI_TEST_CHECK(list.capacity == 0u);
    LUI_TEST_CHECK(list.clip_depth == 0u);
    LUI_TEST_CHECK(list.cmds == NULL);
    LUI_TEST_CHECK(rect_eq(list.clip, list.base_clip));

    LUI_TEST_CHECK(lui_draw_rect(&list, lui_rect_make(10.0f, 10.0f, 50.0f, 30.0f),
                                 lui_color_rgb(0x336699)));
    LUI_TEST_CHECK(list.count == 1u);

    const lui_draw_cmd* cmd = &list.cmds[0];
    LUI_TEST_CHECK(cmd->kind == LUI_DRAW_RECT);
    LUI_TEST_CHECK(cmd->flags == 0u);
    LUI_TEST_CHECK(rect_eq(cmd->rect,
                           lui_rect_make(10.0f, 10.0f, 50.0f, 30.0f)));
    LUI_TEST_CHECK(rect_eq(cmd->clip, list.base_clip));
    LUI_TEST_CHECK_FLOAT(cmd->color.r, 0x33 / 255.0f, 0.0001f);
    LUI_TEST_CHECK_FLOAT(cmd->color.g, 0x66 / 255.0f, 0.0001f);
    LUI_TEST_CHECK_FLOAT(cmd->color.b, 0x99 / 255.0f, 0.0001f);
    LUI_TEST_CHECK_FLOAT(cmd->color.a, 1.0f, 0.0001f);
    LUI_TEST_CHECK_FLOAT(cmd->radius, 0.0f, 0.0001f);
    LUI_TEST_CHECK_FLOAT(cmd->border_width, 0.0f, 0.0001f);

    /* 带圆角和边框的命令。 */
    LUI_TEST_CHECK(lui_draw_rect_ex(
        &list, lui_rect_make(80.0f, 20.0f, 40.0f, 40.0f),
        lui_color_rgb(0xFF0000), 6.0f, 2.0f, lui_color_rgb(0xFFFFFF)));
    LUI_TEST_CHECK(list.count == 2u);
    cmd = &list.cmds[1];
    LUI_TEST_CHECK_FLOAT(cmd->radius, 6.0f, 0.0001f);
    LUI_TEST_CHECK_FLOAT(cmd->border_width, 2.0f, 0.0001f);
    LUI_TEST_CHECK_FLOAT(cmd->border_color.g, 1.0f, 0.0001f);

    /* 空矩形：不入队。 */
    LUI_TEST_CHECK(!lui_draw_rect(&list, lui_rect_make(0.0f, 0.0f, 0.0f, 10.0f),
                                  lui_color_white()));
    LUI_TEST_CHECK(list.count == 2u);

    /* 完全在 base clip 外：不入队。 */
    LUI_TEST_CHECK(!lui_draw_rect(
        &list, lui_rect_make(300.0f, 0.0f, 10.0f, 10.0f), lui_color_white()));
    LUI_TEST_CHECK(list.count == 2u);

    lui_draw_list_destroy(&list);
}

static void test_text_image_custom(void) {
    lui_draw_list list;
    lui_draw_list_init(&list, NULL, lui_rect_make(0.0f, 0.0f, 400.0f, 300.0f));

    lui_glyph glyphs[2];
    glyphs[0].rect = lui_rect_make(10.0f, 10.0f, 8.0f, 8.0f);
    glyphs[0].uv = lui_rect_make(0.0f, 0.0f, 0.25f, 0.25f);
    glyphs[1].rect = lui_rect_make(18.0f, 10.0f, 8.0f, 8.0f);
    glyphs[1].uv = lui_rect_make(0.25f, 0.0f, 0.25f, 0.25f);

    LUI_TEST_CHECK(lui_draw_text(&list, lui_rect_make(10.0f, 10.0f, 16.0f, 8.0f),
                                 lui_color_white(), 11u, glyphs, 2u));
    LUI_TEST_CHECK(lui_draw_image(
        &list, lui_rect_make(40.0f, 10.0f, 16.0f, 16.0f), 7u,
        lui_rect_make(0.5f, 0.5f, 0.25f, 0.25f), lui_color_white()));

    int payload = 123;
    LUI_TEST_CHECK(lui_draw_custom(
        &list, lui_rect_make(70.0f, 10.0f, 16.0f, 16.0f), 100u, &payload,
        (uint32_t)sizeof(payload), lui_color_white()));

    /* 空负载也允许：只靠 custom_id 表达语义。 */
    LUI_TEST_CHECK(lui_draw_custom(
        &list, lui_rect_make(100.0f, 10.0f, 16.0f, 16.0f), 101u, NULL, 0u,
        lui_color_white()));

    LUI_TEST_CHECK(list.count == 4u);

    const lui_draw_cmd* cmd = &list.cmds[0];
    LUI_TEST_CHECK(cmd->kind == LUI_DRAW_TEXT);
    LUI_TEST_CHECK(cmd->texture == 11u);
    LUI_TEST_CHECK(cmd->data == (const void*)glyphs);
    LUI_TEST_CHECK(cmd->count == 2u);
    LUI_TEST_CHECK(rect_eq(cmd->uv, lui_rect_make(0.0f, 0.0f, 0.0f, 0.0f)));

    cmd = &list.cmds[1];
    LUI_TEST_CHECK(cmd->kind == LUI_DRAW_IMAGE);
    LUI_TEST_CHECK(cmd->texture == 7u);
    LUI_TEST_CHECK(rect_eq(cmd->uv, lui_rect_make(0.5f, 0.5f, 0.25f, 0.25f)));

    cmd = &list.cmds[2];
    LUI_TEST_CHECK(cmd->kind == LUI_DRAW_CUSTOM);
    LUI_TEST_CHECK(cmd->custom_id == 100u);
    LUI_TEST_CHECK(cmd->data == (const void*)&payload);
    LUI_TEST_CHECK(cmd->count == (uint32_t)sizeof(payload));

    cmd = &list.cmds[3];
    LUI_TEST_CHECK(cmd->custom_id == 101u);
    LUI_TEST_CHECK(cmd->data == NULL);
    LUI_TEST_CHECK(cmd->count == 0u);

    /* 没有字形时不产生命令。 */
    LUI_TEST_CHECK(!lui_draw_text(&list, lui_rect_make(0.0f, 0.0f, 10.0f, 10.0f),
                                  lui_color_white(), 11u, NULL, 0u));
    LUI_TEST_CHECK(list.count == 4u);

    lui_draw_list_destroy(&list);
}

static void test_clip_stack(void) {
    lui_draw_list list;
    lui_draw_list_init(&list, NULL, lui_rect_make(0.0f, 0.0f, 100.0f, 100.0f));

    LUI_TEST_CHECK(lui_draw_list_push_clip(
        &list, lui_rect_make(10.0f, 10.0f, 50.0f, 50.0f)));
    LUI_TEST_CHECK(list.clip_depth == 1u);
    LUI_TEST_CHECK(rect_eq(lui_draw_list_clip(&list),
                           lui_rect_make(10.0f, 10.0f, 50.0f, 50.0f)));

    LUI_TEST_CHECK(lui_draw_list_push_clip(
        &list, lui_rect_make(20.0f, 20.0f, 100.0f, 100.0f)));
    LUI_TEST_CHECK(list.clip_depth == 2u);
    LUI_TEST_CHECK(rect_eq(lui_draw_list_clip(&list),
                           lui_rect_make(20.0f, 20.0f, 40.0f, 40.0f)));

    /* rect 没有覆盖整个 clip：命令里仍保存完整的当前裁剪，而不是交集。
       后端需要完整的 scissor，否则边框/圆角会被提前切掉。 */
    LUI_TEST_CHECK(lui_draw_rect(&list, lui_rect_make(0.0f, 0.0f, 50.0f, 50.0f),
                                 lui_color_white()));
    LUI_TEST_CHECK(list.count == 1u);
    LUI_TEST_CHECK(rect_eq(list.cmds[0].clip,
                           lui_rect_make(20.0f, 20.0f, 40.0f, 40.0f)));

    lui_draw_list_pop_clip(&list);
    LUI_TEST_CHECK(list.clip_depth == 1u);
    LUI_TEST_CHECK(rect_eq(lui_draw_list_clip(&list),
                           lui_rect_make(10.0f, 10.0f, 50.0f, 50.0f)));

    lui_draw_list_pop_clip(&list);
    LUI_TEST_CHECK(list.clip_depth == 0u);
    LUI_TEST_CHECK(rect_eq(lui_draw_list_clip(&list), list.base_clip));

    LUI_TEST_CHECK(lui_draw_rect(&list, lui_rect_make(0.0f, 0.0f, 10.0f, 10.0f),
                                 lui_color_white()));
    LUI_TEST_CHECK(list.count == 2u);
    LUI_TEST_CHECK(rect_eq(list.cmds[1].clip, list.base_clip));

    lui_draw_list_destroy(&list);
}

static void test_empty_clip(void) {
    lui_draw_list list;
    lui_draw_list_init(&list, NULL, lui_rect_make(0.0f, 0.0f, 100.0f, 100.0f));

    /* 与当前裁剪没有交集：push 仍然成功，但当前裁剪变成空。 */
    LUI_TEST_CHECK(lui_draw_list_push_clip(
        &list, lui_rect_make(200.0f, 200.0f, 10.0f, 10.0f)));
    LUI_TEST_CHECK(lui_rect_is_empty(lui_draw_list_clip(&list)));
    LUI_TEST_CHECK(!lui_draw_rect(
        &list, lui_rect_make(0.0f, 0.0f, 100.0f, 100.0f), lui_color_white()));
    LUI_TEST_CHECK(list.count == 0u);

    /* 空裁剪里继续 push 仍是空，但必须能成对 pop。 */
    LUI_TEST_CHECK(lui_draw_list_push_clip(
        &list, lui_rect_make(0.0f, 0.0f, 50.0f, 50.0f)));
    LUI_TEST_CHECK(lui_rect_is_empty(lui_draw_list_clip(&list)));
    LUI_TEST_CHECK(!lui_draw_rect(
        &list, lui_rect_make(0.0f, 0.0f, 100.0f, 100.0f), lui_color_white()));

    lui_draw_list_pop_clip(&list);
    lui_draw_list_pop_clip(&list);
    LUI_TEST_CHECK(list.clip_depth == 0u);
    LUI_TEST_CHECK(rect_eq(lui_draw_list_clip(&list), list.base_clip));
    LUI_TEST_CHECK(lui_draw_rect(&list, lui_rect_make(0.0f, 0.0f, 10.0f, 10.0f),
                                 lui_color_white()));
    LUI_TEST_CHECK(list.count == 1u);

    lui_draw_list_destroy(&list);
}

static void test_clip_overflow(void) {
    lui_draw_list list;
    lui_draw_list_init(&list, NULL, lui_rect_make(0.0f, 0.0f, 10.0f, 10.0f));

    for (uint32_t i = 0; i < (uint32_t)LUI_DRAW_CLIP_STACK_MAX; ++i) {
        LUI_TEST_CHECK(lui_draw_list_push_clip(&list, list.base_clip));
    }
    LUI_TEST_CHECK(list.clip_depth == (uint32_t)LUI_DRAW_CLIP_STACK_MAX);

    /* 第 33 次失败，且不改变当前裁剪。 */
    LUI_TEST_CHECK(!lui_draw_list_push_clip(&list, list.base_clip));
    LUI_TEST_CHECK(list.clip_depth == (uint32_t)LUI_DRAW_CLIP_STACK_MAX);

    for (uint32_t i = 0; i < (uint32_t)LUI_DRAW_CLIP_STACK_MAX; ++i) {
        lui_draw_list_pop_clip(&list);
    }
    LUI_TEST_CHECK(list.clip_depth == 0u);
    LUI_TEST_CHECK(rect_eq(lui_draw_list_clip(&list), list.base_clip));

    lui_draw_list_destroy(&list);
}

static void test_capacity_and_reset(void) {
    lui_draw_list list;
    lui_draw_list_init(&list, NULL,
                       lui_rect_make(0.0f, 0.0f, 1000.0f, 1000.0f));

    LUI_TEST_CHECK(lui_draw_list_reserve(&list, 128u));
    LUI_TEST_CHECK(list.capacity >= 128u);
    LUI_TEST_CHECK(list.count == 0u);

    for (uint32_t i = 0; i < 300u; ++i) {
        LUI_TEST_CHECK(lui_draw_rect(
            &list, lui_rect_make((float)i, 0.0f, 10.0f, 10.0f),
            lui_color_white()));
    }
    LUI_TEST_CHECK(list.count == 300u);
    LUI_TEST_CHECK(list.capacity >= 300u);
    LUI_TEST_CHECK_FLOAT(list.cmds[0].rect.x, 0.0f, 0.0001f);
    LUI_TEST_CHECK_FLOAT(list.cmds[299].rect.x, 299.0f, 0.0001f);

    uint32_t capacity_before = list.capacity;
    lui_draw_list_reset(&list);
    LUI_TEST_CHECK(list.count == 0u);
    LUI_TEST_CHECK(list.capacity == capacity_before);
    LUI_TEST_CHECK(list.clip_depth == 0u);
    LUI_TEST_CHECK(rect_eq(lui_draw_list_clip(&list), list.base_clip));

    lui_draw_list_set_base_clip(&list,
                                lui_rect_make(0.0f, 0.0f, 200.0f, 200.0f));
    LUI_TEST_CHECK(rect_eq(lui_draw_list_clip(&list),
                           lui_rect_make(0.0f, 0.0f, 200.0f, 200.0f)));
    LUI_TEST_CHECK(lui_draw_rect(
        &list, lui_rect_make(150.0f, 150.0f, 10.0f, 10.0f), lui_color_white()));
    LUI_TEST_CHECK(!lui_draw_rect(
        &list, lui_rect_make(250.0f, 250.0f, 10.0f, 10.0f), lui_color_white()));
    LUI_TEST_CHECK(list.count == 1u);

    lui_draw_list_destroy(&list);
}

void lui_test_drawlist(void) {
    test_init_and_rect();
    test_text_image_custom();
    test_clip_stack();
    test_empty_clip();
    test_clip_overflow();
    test_capacity_and_reset();
}
