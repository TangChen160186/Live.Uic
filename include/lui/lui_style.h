/*
 * Live.UI - 样式与主题
 *
 * 样式是"带 set_mask 的属性包"：它只描述外观，不决定布局算法本身。
 * 唯一的例外是 padding / font_size：它们在布局之前解析，会影响 measure。
 *
 * 解析顺序固定为：继承（父节点已解析样式）→ 实例覆盖 → 状态派生。
 * parent 为 NULL 时从默认主题开始。set_mask 让"未设置"和"设为 0"可以
 * 区分，合并时只覆盖已置位的字段。
 */
#ifndef LUI_STYLE_H
#define LUI_STYLE_H

#include "lui_color.h"
#include "lui_math.h"
#include "lui_types.h"

struct lui_context;
struct lui_node;

/* 样式属性位。每个字段对应一个 bit。 */
enum {
    LUI_STYLE_BACKGROUND = 1u << 0,
    LUI_STYLE_COLOR = 1u << 1,
    LUI_STYLE_BORDER_COLOR = 1u << 2,
    LUI_STYLE_BORDER_WIDTH = 1u << 3,
    LUI_STYLE_RADIUS = 1u << 4,
    LUI_STYLE_PADDING = 1u << 5,
    LUI_STYLE_FONT = 1u << 6,
    LUI_STYLE_FONT_SIZE = 1u << 7,
    LUI_STYLE_ALL = (1u << 8) - 1u
};

/* 控件状态位；可以组合，例如 LUI_STATE_FOCUSED | LUI_STATE_HOVERED。 */
typedef enum lui_state {
    LUI_STATE_NORMAL = 0,
    LUI_STATE_HOVERED = 1u << 0,
    LUI_STATE_PRESSED = 1u << 1,
    LUI_STATE_FOCUSED = 1u << 2,
    LUI_STATE_DISABLED = 1u << 3
} lui_state;

/*
 * 一份样式。set_mask 记录哪些字段有效；解析完成后的样式 set_mask
 * 总是 LUI_STYLE_ALL。
 */
typedef struct lui_style {
    uint64_t set_mask; /* LUI_STYLE_* 位掩码 */

    lui_color background;
    lui_color color;
    lui_color border_color;
    float border_width;
    float radius;
    lui_inset padding;
    lui_font_id font;
    float font_size;
} lui_style;

/*
 * 样式策略。默认实现是"继承 + 覆盖 + 状态派生"；自定义实现可以完全
 * 接管解析，例如从主题表查询。
 */
typedef struct lui_style_iface {
    const char* name;
    void (*resolve)(struct lui_context* ctx, struct lui_node* node,
                    uint32_t state, const lui_style* parent,
                    lui_style* out);
} lui_style_iface;

/* 默认样式策略与默认主题（均为静态常量，不需要释放）。 */
const lui_style_iface* lui_style_default_iface(void);
const lui_style* lui_style_default_theme(void);

/* 清空样式：set_mask = 0，所有字段归零。 */
void lui_style_clear(lui_style* style);

/* 把 src 中已置位的字段覆盖到 dst；dst->set_mask 取并集。 */
void lui_style_merge(lui_style* dst, const lui_style* src);

/*
 * 按策略解析一个节点的样式。parent 是父节点已解析的样式，可为 NULL；
 * out 通常传 &node->style。自定义 iface 通过 ctx->style 安装。
 */
void lui_style_resolve(struct lui_context* ctx, struct lui_node* node,
                       uint32_t state, const lui_style* parent,
                       lui_style* out);

/*
 * 解析整棵树（先序，父先于子）。由 lui_end_frame 在布局之前调用。
 * 每个节点用自己的 node->state（LUI_STATE_*）做状态派生；控件在声明阶段
 * 根据输入写入 state，非交互节点保持 NORMAL。
 */
void lui_style_run(struct lui_context* ctx);

/* -------------------------------------------------------------------------
 * 字段设置器
 *
 * 每个 setter 同时置位 set_mask。需要"清掉"某字段时用 lui_style_clear
 * 或手工改 set_mask；解析结果总是完整的，不存在半份样式。
 * ---------------------------------------------------------------------- */

static inline void lui_style_set_background(lui_style* s, lui_color c) {
    if (!s) {
        return;
    }
    s->background = c;
    s->set_mask |= LUI_STYLE_BACKGROUND;
}

static inline void lui_style_set_color(lui_style* s, lui_color c) {
    if (!s) {
        return;
    }
    s->color = c;
    s->set_mask |= LUI_STYLE_COLOR;
}

static inline void lui_style_set_border_color(lui_style* s, lui_color c) {
    if (!s) {
        return;
    }
    s->border_color = c;
    s->set_mask |= LUI_STYLE_BORDER_COLOR;
}

static inline void lui_style_set_border_width(lui_style* s, float width) {
    if (!s) {
        return;
    }
    s->border_width = width;
    s->set_mask |= LUI_STYLE_BORDER_WIDTH;
}

/* 同时设置边框颜色和宽度，绝大多数调用者需要成对设置。 */
static inline void lui_style_set_border(lui_style* s, lui_color c,
                                        float width) {
    lui_style_set_border_color(s, c);
    lui_style_set_border_width(s, width);
}

static inline void lui_style_set_radius(lui_style* s, float radius) {
    if (!s) {
        return;
    }
    s->radius = radius;
    s->set_mask |= LUI_STYLE_RADIUS;
}

static inline void lui_style_set_padding(lui_style* s, lui_inset padding) {
    if (!s) {
        return;
    }
    s->padding = padding;
    s->set_mask |= LUI_STYLE_PADDING;
}

static inline void lui_style_set_font(lui_style* s, lui_font_id font) {
    if (!s) {
        return;
    }
    s->font = font;
    s->set_mask |= LUI_STYLE_FONT;
}

static inline void lui_style_set_font_size(lui_style* s, float size) {
    if (!s) {
        return;
    }
    s->font_size = size;
    s->set_mask |= LUI_STYLE_FONT_SIZE;
}

#endif /* LUI_STYLE_H */
