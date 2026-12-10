/*
 * Live.UI - Paint（绘制）
 *
 * end_frame 在布局之后做一次先序遍历：
 *   - 对每个节点调用它的 paint 回调；
 *   - 回调只把命令追加到 draw list，不能增删节点；
 *   - 绘制顺序 = 命令顺序 = 屏幕叠放顺序。
 *
 * 裁剪：draw list 自己维护裁剪栈，paint 回调可以通过 lui_paint_push_clip /
 * lui_paint_pop_clip 成对使用。每条命令入队时会拷贝当前裁剪，后端不需要
 * 维护 scissor 栈。
 */
#ifndef LUI_PAINT_H
#define LUI_PAINT_H

#include "lui_color.h"
#include "lui_draw_list.h"
#include "lui_math.h"
#include "lui_text.h"

struct lui_node;
struct lui_context;

typedef struct lui_paint_ctx {
    struct lui_context* context; /* 只读；后续章节的样式/字体解析会用到 */
    lui_draw_list* draw_list;
} lui_paint_ctx;

/* 控件绘制回调。node 只读；回调里不允许增删节点。 */
typedef void (*lui_paint_fn)(struct lui_node* node, lui_paint_ctx* ctx);

/* 先序遍历整棵树并生成绘制命令；通常由 lui_end_frame 调用。 */
void lui_paint_run(struct lui_context* ctx);

/* -------------------------------------------------------------------------
 * 给 paint 回调用的辅助函数
 *
 * 注意：draw list 自己已经有 lui_draw_rect(list, ...)；这里的名字带 paint
 * 前缀，避免和命令入队函数重名。
 * ---------------------------------------------------------------------- */

/* 实心圆角矩形。被裁剪掉或参数非法时返回 false。 */
bool lui_paint_rect(lui_paint_ctx* ctx, lui_rect rect, lui_color color,
                    float radius);

/* 带边框的矩形：fill 可以是透明色，只画边框。 */
bool lui_paint_rect_border(lui_paint_ctx* ctx, lui_rect rect, lui_color fill,
                           float radius, float border_width,
                           lui_color border_color);

/*
 * 压入/弹出裁剪。push 返回 false 表示裁剪栈已满（此时没有压栈，不要 pop）。
 * 回调必须保证 push/pop 成对；lui_paint_run 结束时会断言栈为空。
 */
bool lui_paint_push_clip(lui_paint_ctx* ctx, lui_rect clip);
void lui_paint_pop_clip(lui_paint_ctx* ctx);

/*
 * 文本命令：把 text 按 align 排进 rect，字形数组从当前帧的 frame arena
 * 分配，因此只在当前帧内有效。返回 false 表示空文本、参数非法或分配失败。
 */
bool lui_paint_text(lui_paint_ctx* ctx, lui_rect rect, lui_color color,
                    lui_font_id font, const char* text, lui_text_align align);

#endif /* LUI_PAINT_H */
