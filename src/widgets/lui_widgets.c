#include "lui/lui_widgets.h"

#include "lui/lui_paint.h"
#include "lui/lui_style.h"
#include "lui/lui_text.h"

/* 控件的默认外观；实例可以在声明后覆盖个别字段。 */
static const lui_color PANEL_BG = {0.09f, 0.10f, 0.13f, 1.0f};
static const lui_color PANEL_BORDER = {0.21f, 0.23f, 0.29f, 1.0f};
static const lui_color LABEL_PLACEHOLDER = {0.60f, 0.64f, 0.72f, 0.40f};

static void panel_paint(lui_node* node, lui_paint_ctx* ctx) {
    lui_rect rect = node->world_rect;
    if (rect.w <= 0.0f || rect.h <= 0.0f) {
        return;
    }

    const lui_style* style = &node->style;
    lui_paint_rect_border(ctx, rect, style->background, style->radius,
                          style->border_width, style->border_color);
}

static void label_paint(lui_node* node, lui_paint_ctx* ctx) {
    lui_rect rect = node->world_rect;
    if (rect.w <= 0.0f || rect.h <= 0.0f) {
        return;
    }

    const char* text = (const char*)node->user;
    if (!text || !text[0]) {
        return;
    }

    const lui_style* style = &node->style;
    lui_font_id font =
        style->font != LUI_FONT_NONE ? style->font : LUI_FONT_DEBUG;
    lui_paint_text(ctx, rect, style->color, font, text, LUI_TEXT_ALIGN_LEFT);
}

lui_node* lui_panel_begin(lui_context* ctx, const char* key) {
    lui_node* node = lui_node_begin_str(ctx, key);
    if (!node) {
        return NULL;
    }

    node->paint = panel_paint;
    /* 容器默认纵向排列；需要 padding/gap 时调用者覆盖 layout.data。 */
    lui_node_set_layout(node, &lui_layout_stack_iface, NULL);

    /* 每帧重新安装默认外观；调用者可在 panel_begin 之后覆盖单个字段。 */
    lui_style* style = &node->style_override;
    lui_style_set_background(style, PANEL_BG);
    lui_style_set_border(style, PANEL_BORDER, 1.0f);
    lui_style_set_radius(style, 4.0f);
    return node;
}

void lui_panel_end(lui_context* ctx) { lui_node_end(ctx); }

lui_node* lui_label(lui_context* ctx, const char* key, const char* text) {
    lui_node* node = lui_node_begin_str(ctx, key);
    if (!node) {
        return NULL;
    }

    /* 第 8 章起用真实字体度量；文本指针由调用者借用到本帧 end_frame。 */
    lui_vec2 size = lui_text_measure(ctx, LUI_FONT_DEBUG, text);
    float width = size.x;
    float height = size.y;
    if (width < 8.0f) {
        width = 8.0f;
    }
    if (height <= 0.0f) {
        height = 16.0f;
    }

    lui_node_set_preferred_size(node, width, height);
    node->user = (void*)text;
    node->paint = label_paint;

    /* label 是叶节点；颜色来自样式，字体 id 可在声明后覆盖。 */
    lui_style* style = &node->style_override;
    lui_style_set_color(style, LABEL_PLACEHOLDER);
    lui_style_set_radius(style, 2.0f);

    lui_node_end(ctx);
    return node;
}
