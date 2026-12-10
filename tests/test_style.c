#include "lui_test.h"

#include "lui/lui_context.h"
#include "lui/lui_node.h"
#include "lui/lui_style.h"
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

static void check_color(lui_color c, float r, float g, float b, float a) {
    LUI_TEST_CHECK(fabsf(c.r - r) < 0.001f);
    LUI_TEST_CHECK(fabsf(c.g - g) < 0.001f);
    LUI_TEST_CHECK(fabsf(c.b - b) < 0.001f);
    LUI_TEST_CHECK(fabsf(c.a - a) < 0.001f);
}

static int iface_name_valid(const lui_style_iface* iface) {
    return iface && iface->name && strcmp(iface->name, "default") == 0;
}

static void test_default_theme(void) {
    const lui_style* theme = lui_style_default_theme();
    const lui_style_iface* iface = lui_style_default_iface();

    LUI_TEST_CHECK(theme != NULL);
    LUI_TEST_CHECK(iface_name_valid(iface));
    LUI_TEST_CHECK(theme->set_mask == LUI_STYLE_ALL);
    LUI_TEST_CHECK(fabsf(theme->font_size - 14.0f) < 0.001f);
    LUI_TEST_CHECK(theme->background.a == 0.0f);
    LUI_TEST_CHECK(fabsf(theme->border_width) < 0.001f);
    LUI_TEST_CHECK(theme->font == LUI_FONT_NONE);
}

static void test_resolve_override(void) {
    test_allocator tracker = {0};
    lui_context* ctx = make_context(&tracker);
    LUI_TEST_CHECK(ctx != NULL);

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    lui_node* node = lui_node_begin(ctx, 0x7101u);
    LUI_TEST_CHECK(node != NULL);

    lui_style* overrides = &node->style_override;
    lui_color red = {0.8f, 0.1f, 0.1f, 1.0f};
    lui_style_set_background(overrides, red);
    lui_style_set_radius(overrides, 6.0f);
    lui_style_set_padding(overrides, lui_inset_all(5.0f));
    lui_node_end(ctx);
    lui_end_frame(ctx);

    check_color(node->style.background, 0.8f, 0.1f, 0.1f, 1.0f);
    LUI_TEST_CHECK(fabsf(node->style.radius - 6.0f) < 0.001f);
    LUI_TEST_CHECK(fabsf(node->style.padding.left - 5.0f) < 0.001f);
    LUI_TEST_CHECK(node->style.set_mask == LUI_STYLE_ALL);
    LUI_TEST_CHECK(node->style_override.set_mask != 0);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(tracker.live_allocs == 0);
    LUI_TEST_CHECK(tracker.live_bytes == 0);
}

static void test_inheritance(void) {
    test_allocator tracker = {0};
    lui_context* ctx = make_context(&tracker);

    lui_color parent_color = {0.9f, 0.8f, 0.2f, 1.0f};
    lui_color parent_bg = {0.1f, 0.2f, 0.3f, 1.0f};

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    lui_node* parent = lui_node_begin(ctx, 0x7102u);
    lui_style_set_color(&parent->style_override, parent_color);
    lui_style_set_background(&parent->style_override, parent_bg);
    lui_node* child = lui_node_begin(ctx, 0x7103u);
    lui_node_end(ctx);
    lui_node_end(ctx);
    lui_end_frame(ctx);

    check_color(child->style.color, 0.9f, 0.8f, 0.2f, 1.0f);
    check_color(child->style.background, 0.1f, 0.2f, 0.3f, 1.0f);

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    parent = lui_node_begin(ctx, 0x7102u);
    child = lui_node_begin(ctx, 0x7103u);
    lui_color green = {0.1f, 0.9f, 0.2f, 1.0f};
    lui_style_set_color(&child->style_override, green);
    lui_node_end(ctx);
    lui_node_end(ctx);
    lui_end_frame(ctx);

    check_color(child->style.color, 0.1f, 0.9f, 0.2f, 1.0f);
    check_color(child->style.background, 0.1f, 0.2f, 0.3f, 1.0f);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(tracker.live_bytes == 0);
}

static void test_states(void) {
    test_allocator tracker = {0};
    lui_context* ctx = make_context(&tracker);

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    lui_node* node = lui_node_begin(ctx, 0x7104u);
    lui_color base = {0.2f, 0.3f, 0.4f, 1.0f};
    lui_color border = {0.1f, 0.2f, 0.3f, 1.0f};
    lui_style_set_background(&node->style_override, base);
    lui_style_set_border(&node->style_override, border, 2.0f);
    lui_node_end(ctx);
    lui_end_frame(ctx);

    lui_style normal;
    lui_style hovered;
    lui_style pressed;
    lui_style focused;
    lui_style disabled;

    lui_style_resolve(ctx, node, LUI_STATE_NORMAL, NULL, &normal);
    lui_style_resolve(ctx, node, LUI_STATE_HOVERED, NULL, &hovered);
    lui_style_resolve(ctx, node, LUI_STATE_PRESSED, NULL, &pressed);
    lui_style_resolve(ctx, node, LUI_STATE_FOCUSED, NULL, &focused);
    lui_style_resolve(ctx, node, LUI_STATE_DISABLED, NULL, &disabled);

    LUI_TEST_CHECK(hovered.background.r > normal.background.r);
    LUI_TEST_CHECK(pressed.background.r < normal.background.r);
    LUI_TEST_CHECK(focused.border_width >= 1.0f);
    LUI_TEST_CHECK(focused.border_color.r > normal.border_color.r);
    LUI_TEST_CHECK(disabled.background.a < normal.background.a);
    LUI_TEST_CHECK(disabled.color.a < normal.color.a);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(tracker.live_bytes == 0);
}

static void test_padding_layout(void) {
    test_allocator tracker = {0};
    lui_context* ctx = make_context(&tracker);

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    lui_node* panel = lui_panel_begin(ctx, "panel");
    LUI_TEST_CHECK(panel != NULL);
    if (panel) {
        lui_style_set_padding(&panel->style_override, lui_inset_all(12.0f));
    }
    lui_node* label = lui_label(ctx, "label", "Hi");
    LUI_TEST_CHECK(label != NULL);
    lui_panel_end(ctx);
    lui_end_frame(ctx);

    LUI_TEST_CHECK(fabsf(panel->style.padding.left - 12.0f) < 0.001f);
    LUI_TEST_CHECK(fabsf(label->rect.x - 12.0f) < 0.001f);
    LUI_TEST_CHECK(fabsf(label->rect.y - 12.0f) < 0.001f);
    LUI_TEST_CHECK(fabsf(label->world_rect.x - 12.0f) < 0.001f);
    check_color(panel->style.background, 0.09f, 0.10f, 0.13f, 1.0f);
    check_color(label->style.color, 0.60f, 0.64f, 0.72f, 0.40f);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(tracker.live_bytes == 0);
}

static void test_frame_allocations(void) {
    test_allocator tracker = {0};
    lui_context* ctx = make_context(&tracker);

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    lui_panel_begin(ctx, "panel");
    lui_label(ctx, "label", "Hello");
    lui_panel_end(ctx);
    lui_end_frame(ctx);

    size_t stable_bytes = tracker.live_bytes;
    int stable_calls = tracker.alloc_calls;

    for (int i = 0; i < 3; ++i) {
        lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
        lui_panel_begin(ctx, "panel");
        lui_label(ctx, "label", "Hello");
        lui_panel_end(ctx);
        lui_end_frame(ctx);
    }

    LUI_TEST_CHECK(tracker.live_bytes == stable_bytes);
    LUI_TEST_CHECK(tracker.alloc_calls == stable_calls);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(tracker.live_allocs == 0);
    LUI_TEST_CHECK(tracker.live_bytes == 0);
}

void lui_test_style(void) {
    test_default_theme();
    test_resolve_override();
    test_inheritance();
    test_states();
    test_padding_layout();
    test_frame_allocations();
}
