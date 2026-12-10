#include "lui/lui_widgets.h"

#include "lui/lui_paint.h"

#include <string.h>

/* 第 7 章之前先把外观写死，方便测试断言。 */
static const lui_color PANEL_BG = {0.09f, 0.10f, 0.13f, 1.0f};
static const lui_color PANEL_BORDER = {0.21f, 0.23f, 0.29f, 1.0f};
static const lui_color LABEL_PLACEHOLDER = {0.60f, 0.64f, 0.72f, 0.40f};

static void panel_paint(lui_node* node, lui_paint_ctx* ctx) {
    lui_rect rect = node->world_rect;
    if (rect.w <= 0.0f || rect.h <= 0.0f) {
        return;
    }

    lui_paint_rect_border(ctx, rect, PANEL_BG, 4.0f, 1.0f, PANEL_BORDER);
}

static void label_paint(lui_node* node, lui_paint_ctx* ctx) {
    lui_rect rect = node->world_rect;
    if (rect.w <= 0.0f || rect.h <= 0.0f) {
        return;
    }

    lui_paint_rect(ctx, rect, LABEL_PLACEHOLDER, 2.0f);
}

lui_node* lui_panel_begin(lui_context* ctx, const char* key) {
    lui_node* node = lui_node_begin_str(ctx, key);
    if (!node) {
        return NULL;
    }

    node->paint = panel_paint;
    /* 容器默认纵向排列；需要 padding/gap 时调用者覆盖 layout.data。 */
    lui_node_set_layout(node, &lui_layout_stack_iface, NULL);
    return node;
}

void lui_panel_end(lui_context* ctx) { lui_node_end(ctx); }

lui_node* lui_label(lui_context* ctx, const char* key, const char* text) {
    lui_node* node = lui_node_begin_str(ctx, key);
    if (!node) {
        return NULL;
    }

    /* 第 6 章只画占位矩形，不解析 UTF-8；按字节数估宽是故意的。 */
    float width = text ? (float)strlen(text) * 8.0f : 0.0f;
    if (width < 8.0f) {
        width = 8.0f;
    }

    lui_node_set_preferred_size(node, width, 16.0f);
    node->paint = label_paint;
    lui_node_end(ctx);
    return node;
}
