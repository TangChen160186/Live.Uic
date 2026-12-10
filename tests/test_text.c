#include "lui_test.h"

#include "lui/lui_context.h"
#include "lui/lui_draw_list.h"
#include "lui/lui_node.h"
#include "lui/lui_text.h"
#include "lui/lui_widgets.h"

#include <math.h>
#include <string.h>

static lui_context* make_context(void) {
    lui_context_desc desc;
    memset(&desc, 0, sizeof(desc));
    desc.base_clip = lui_rect_make(0.0f, 0.0f, 320.0f, 200.0f);
    return lui_context_create(&desc);
}

static void check_vec2(lui_vec2 actual, float x, float y) {
    LUI_TEST_CHECK(fabsf(actual.x - x) < 0.001f);
    LUI_TEST_CHECK(fabsf(actual.y - y) < 0.001f);
}

static void check_rect(lui_rect actual, float x, float y, float w, float h) {
    LUI_TEST_CHECK(fabsf(actual.x - x) < 0.001f);
    LUI_TEST_CHECK(fabsf(actual.y - y) < 0.001f);
    LUI_TEST_CHECK(fabsf(actual.w - w) < 0.001f);
    LUI_TEST_CHECK(fabsf(actual.h - h) < 0.001f);
}

static void test_measure(void) {
    lui_context* ctx = make_context();
    LUI_TEST_CHECK(ctx != NULL);

    check_vec2(lui_text_measure(ctx, LUI_FONT_DEBUG, "Hello"), 40.0f, 16.0f);
    check_vec2(lui_text_measure(ctx, LUI_FONT_DEBUG, "\xE4\xB8\xAD\xE6\x96\x87"),
               32.0f, 16.0f);
    check_vec2(lui_text_measure(ctx, LUI_FONT_DEBUG, "Hi\nOK"), 16.0f, 32.0f);
    check_vec2(lui_text_measure(ctx, LUI_FONT_DEBUG, ""), 0.0f, 0.0f);

    lui_context_destroy(ctx);
}

static void test_layout_ascii(void) {
    lui_context* ctx = make_context();
    LUI_TEST_CHECK(ctx != NULL);

    lui_glyph glyphs[8];
    uint32_t count = lui_text_layout(ctx, LUI_FONT_DEBUG, "Hello",
                                     lui_rect_make(10.0f, 20.0f, 100.0f, 40.0f),
                                     LUI_TEXT_ALIGN_LEFT, glyphs, 8);
    LUI_TEST_CHECK(count == 5);
    for (uint32_t i = 0; i < count; ++i) {
        check_rect(glyphs[i].rect, 10.0f + (float)i * 8.0f, 20.0f, 8.0f,
                   16.0f);
        check_rect(glyphs[i].uv, 0.0f, 0.0f, 0.0f, 0.0f);
    }

    lui_context_destroy(ctx);
}

static void test_layout_newline(void) {
    lui_context* ctx = make_context();
    LUI_TEST_CHECK(ctx != NULL);

    lui_glyph glyphs[8];
    uint32_t count = lui_text_layout(ctx, LUI_FONT_DEBUG, "Hi\nOK",
                                     lui_rect_make(10.0f, 20.0f, 100.0f, 60.0f),
                                     LUI_TEXT_ALIGN_LEFT, glyphs, 8);
    LUI_TEST_CHECK(count == 4);
    check_rect(glyphs[0].rect, 10.0f, 20.0f, 8.0f, 16.0f);
    check_rect(glyphs[1].rect, 18.0f, 20.0f, 8.0f, 16.0f);
    check_rect(glyphs[2].rect, 10.0f, 36.0f, 8.0f, 16.0f);
    check_rect(glyphs[3].rect, 18.0f, 36.0f, 8.0f, 16.0f);

    /* CRLF：'\r' 被忽略，字形数与行数保持一致。 */
    LUI_TEST_CHECK(lui_text_glyph_count(ctx, LUI_FONT_DEBUG, "A\r\nB") == 2);
    count = lui_text_layout(ctx, LUI_FONT_DEBUG, "A\r\nB",
                            lui_rect_make(10.0f, 20.0f, 100.0f, 60.0f),
                            LUI_TEXT_ALIGN_LEFT, glyphs, 8);
    LUI_TEST_CHECK(count == 2);
    check_rect(glyphs[0].rect, 10.0f, 20.0f, 8.0f, 16.0f);
    check_rect(glyphs[1].rect, 10.0f, 36.0f, 8.0f, 16.0f);

    lui_context_destroy(ctx);
}

static void test_layout_alignment(void) {
    lui_context* ctx = make_context();
    LUI_TEST_CHECK(ctx != NULL);

    lui_glyph glyphs[4];
    uint32_t count = lui_text_layout(ctx, LUI_FONT_DEBUG, "Hi",
                                     lui_rect_make(10.0f, 20.0f, 100.0f, 16.0f),
                                     LUI_TEXT_ALIGN_CENTER, glyphs, 4);
    LUI_TEST_CHECK(count == 2);
    check_rect(glyphs[0].rect, 52.0f, 20.0f, 8.0f, 16.0f);

    count = lui_text_layout(ctx, LUI_FONT_DEBUG, "Hi",
                            lui_rect_make(10.0f, 20.0f, 100.0f, 16.0f),
                            LUI_TEXT_ALIGN_RIGHT, glyphs, 4);
    LUI_TEST_CHECK(count == 2);
    check_rect(glyphs[0].rect, 94.0f, 20.0f, 8.0f, 16.0f);

    lui_context_destroy(ctx);
}

static void test_layout_capacity(void) {
    lui_context* ctx = make_context();
    LUI_TEST_CHECK(ctx != NULL);

    lui_glyph glyphs[5];
    LUI_TEST_CHECK(lui_text_layout(ctx, LUI_FONT_DEBUG, "Hello",
                                   lui_rect_make(0.0f, 0.0f, 100.0f, 16.0f),
                                   LUI_TEXT_ALIGN_LEFT, glyphs, 4) == 0);
    LUI_TEST_CHECK(lui_text_layout(ctx, LUI_FONT_DEBUG, "Hello",
                                   lui_rect_make(0.0f, 0.0f, 100.0f, 16.0f),
                                   LUI_TEXT_ALIGN_LEFT, glyphs, 5) == 5);

    lui_context_destroy(ctx);
}

static void test_invalid_utf8(void) {
    lui_context* ctx = make_context();
    LUI_TEST_CHECK(ctx != NULL);

    const char* text = "A\xFF" "B";
    check_vec2(lui_text_measure(ctx, LUI_FONT_DEBUG, text), 16.0f, 16.0f);
    LUI_TEST_CHECK(lui_text_glyph_count(ctx, LUI_FONT_DEBUG, text) == 2);

    lui_glyph glyphs[4];
    uint32_t count = lui_text_layout(ctx, LUI_FONT_DEBUG, text,
                                     lui_rect_make(10.0f, 20.0f, 100.0f, 16.0f),
                                     LUI_TEXT_ALIGN_LEFT, glyphs, 4);
    LUI_TEST_CHECK(count == 2);
    check_rect(glyphs[0].rect, 10.0f, 20.0f, 8.0f, 16.0f);
    check_rect(glyphs[1].rect, 18.0f, 20.0f, 8.0f, 16.0f);

    lui_context_destroy(ctx);
}

static void test_label_text_command(void) {
    lui_context* ctx = make_context();
    LUI_TEST_CHECK(ctx != NULL);

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    lui_node* panel = lui_panel_begin(ctx, "panel");
    LUI_TEST_CHECK(panel != NULL);
    lui_label(ctx, "label", "Hi");
    lui_panel_end(ctx);
    lui_end_frame(ctx);

    lui_draw_list* list = &ctx->draw_list;
    LUI_TEST_CHECK(list->count == 2);
    LUI_TEST_CHECK(list->cmds[0].kind == LUI_DRAW_RECT);
    LUI_TEST_CHECK(list->cmds[1].kind == LUI_DRAW_TEXT);
    LUI_TEST_CHECK(list->cmds[1].texture == LUI_TEXTURE_NONE);
    LUI_TEST_CHECK(list->cmds[1].count == 2);
    check_rect(list->cmds[1].rect, 0.0f, 0.0f, 16.0f, 16.0f);

    const lui_glyph* glyphs = (const lui_glyph*)list->cmds[1].data;
    LUI_TEST_CHECK(glyphs != NULL);
    check_rect(glyphs[0].rect, 0.0f, 0.0f, 8.0f, 16.0f);
    check_rect(glyphs[1].rect, 8.0f, 0.0f, 8.0f, 16.0f);

    lui_context_destroy(ctx);
}

static void test_empty_text(void) {
    lui_context* ctx = make_context();
    LUI_TEST_CHECK(ctx != NULL);

    lui_glyph glyphs[2];
    LUI_TEST_CHECK(lui_text_glyph_count(ctx, LUI_FONT_DEBUG, "") == 0);
    LUI_TEST_CHECK(lui_text_layout(ctx, LUI_FONT_DEBUG, "",
                                   lui_rect_make(0.0f, 0.0f, 10.0f, 10.0f),
                                   LUI_TEXT_ALIGN_LEFT, glyphs, 2) == 0);

    lui_context_destroy(ctx);
}

void lui_test_text(void) {
    test_measure();
    test_layout_ascii();
    test_layout_newline();
    test_layout_alignment();
    test_layout_capacity();
    test_invalid_utf8();
    test_label_text_command();
    test_empty_text();
}
