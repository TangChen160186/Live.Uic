#include "lui/lui_style.h"

#include "lui/lui_context.h"
#include "lui/lui_node.h"

/* 默认主题：中性深色背景下的浅色文字。 */
static const lui_style DEFAULT_THEME = {
    LUI_STYLE_ALL,
    {0.0f, 0.0f, 0.0f, 0.0f},    /* background：透明 */
    {0.86f, 0.88f, 0.92f, 1.0f}, /* color */
    {0.0f, 0.0f, 0.0f, 0.0f},    /* border_color：透明 */
    0.0f,                        /* border_width */
    0.0f,                        /* radius */
    {0.0f, 0.0f, 0.0f, 0.0f},    /* padding */
    LUI_FONT_NONE,
    14.0f /* font_size */
};

const lui_style* lui_style_default_theme(void) { return &DEFAULT_THEME; }

void lui_style_clear(lui_style* style) {
    if (!style) {
        return;
    }
    *style = (lui_style){0};
}

void lui_style_merge(lui_style* dst, const lui_style* src) {
    if (!dst || !src) {
        return;
    }

    if (src->set_mask & LUI_STYLE_BACKGROUND) {
        dst->background = src->background;
    }
    if (src->set_mask & LUI_STYLE_COLOR) {
        dst->color = src->color;
    }
    if (src->set_mask & LUI_STYLE_BORDER_COLOR) {
        dst->border_color = src->border_color;
    }
    if (src->set_mask & LUI_STYLE_BORDER_WIDTH) {
        dst->border_width = src->border_width;
    }
    if (src->set_mask & LUI_STYLE_RADIUS) {
        dst->radius = src->radius;
    }
    if (src->set_mask & LUI_STYLE_PADDING) {
        dst->padding = src->padding;
    }
    if (src->set_mask & LUI_STYLE_FONT) {
        dst->font = src->font;
    }
    if (src->set_mask & LUI_STYLE_FONT_SIZE) {
        dst->font_size = src->font_size;
    }

    dst->set_mask |= src->set_mask;
}

/* 颜色向另一个颜色插值，但保留原来的 alpha。 */
static lui_color mix_keep_alpha(lui_color from, lui_color to, float t) {
    lui_color mixed = lui_color_lerp(from, to, t);
    mixed.a = from.a;
    return mixed;
}

/*
 * 状态派生。组合状态的优先级：disabled 覆盖一切；否则 focused 先处理
 * 边框，再叠加 hovered / pressed（pressed 最后，视觉上最"重"）。
 */
static void apply_state(lui_style* style, uint32_t state) {
    if (state & LUI_STATE_DISABLED) {
        style->background = lui_color_mul_alpha(style->background, 0.35f);
        style->color = lui_color_mul_alpha(style->color, 0.45f);
        style->border_color = lui_color_mul_alpha(style->border_color, 0.30f);
        return;
    }

    if (state & LUI_STATE_FOCUSED) {
        style->border_color =
            mix_keep_alpha(style->border_color, lui_color_white(), 0.50f);
        if (style->border_width < 1.0f) {
            style->border_width = 1.0f;
        }
    }

    if (state & LUI_STATE_HOVERED) {
        style->background =
            mix_keep_alpha(style->background, lui_color_white(), 0.08f);
        style->color = mix_keep_alpha(style->color, lui_color_white(), 0.05f);
        style->border_color =
            mix_keep_alpha(style->border_color, lui_color_white(), 0.10f);
    }

    if (state & LUI_STATE_PRESSED) {
        style->background =
            mix_keep_alpha(style->background, lui_color_black(), 0.12f);
        style->color = mix_keep_alpha(style->color, lui_color_black(), 0.05f);
    }
}

static void default_resolve(struct lui_context* ctx, struct lui_node* node,
                            uint32_t state, const lui_style* parent,
                            lui_style* out) {
    LUI_UNUSED(ctx);
    if (!out) {
        return;
    }

    *out = parent ? *parent : *lui_style_default_theme();
    if (node) {
        lui_style_merge(out, &node->style_override);
    }
    apply_state(out, state);

    /* 解析结果是完整样式；后续 draw 代码不需要再查 set_mask。 */
    out->set_mask = LUI_STYLE_ALL;
}

const lui_style_iface* lui_style_default_iface(void) {
    static const lui_style_iface iface = {"default", default_resolve};
    return &iface;
}

void lui_style_resolve(struct lui_context* ctx, struct lui_node* node,
                       uint32_t state, const lui_style* parent,
                       lui_style* out) {
    if (!out) {
        return;
    }

    const lui_style_iface* iface =
        (ctx && ctx->style) ? ctx->style : lui_style_default_iface();
    if (!iface->resolve) {
        iface = lui_style_default_iface();
    }
    iface->resolve(ctx, node, state, parent, out);
}

static void apply_animation(lui_node* node) {
    if (!node) {
        return;
    }

    /* COLOR 通道覆盖背景色；OPACITY 通道乘到所有颜色的 alpha 上。 */
    if (node->color_valid) {
        node->style.background = node->color;
    }

    float opacity = node->opacity;
    if (opacity >= 1.0f) {
        return;
    }
    if (opacity < 0.0f) {
        opacity = 0.0f;
    }
    node->style.background.a *= opacity;
    node->style.color.a *= opacity;
    node->style.border_color.a *= opacity;
}

static void resolve_subtree(struct lui_context* ctx,
                            const lui_style_iface* iface, lui_node* node,
                            const lui_style* parent) {
    iface->resolve(ctx, node, node->state, parent, &node->style);
    apply_animation(node);

    for (lui_node* child = node->first_child; child;
         child = child->next_sibling) {
        resolve_subtree(ctx, iface, child, &node->style);
    }
}

void lui_style_run(struct lui_context* ctx) {
    if (!ctx) {
        return;
    }

    const lui_style_iface* iface =
        ctx->style ? ctx->style : lui_style_default_iface();
    if (!iface->resolve) {
        iface = lui_style_default_iface();
    }

    /* 根没有父样式，从默认主题开始。 */
    resolve_subtree(ctx, iface, &ctx->root, NULL);
}
