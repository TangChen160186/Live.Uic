/*
 * Live.UI - 第一批内置控件
 *
 * 控件负责设置布局/尺寸、安装 paint 回调、把默认外观写进
 * node->style_override，并在声明阶段根据输入计算 node->state。
 * 调用者可以在 *_begin 之后覆盖单个样式字段。
 *
 * 交互约定（第 9 章）：
 *   - 悬停/按下基于上一帧的 world_rect（begin_frame 已算好 ctx->hot_id）；
 *   - 按下时控件捕获 ctx->active_id 并取得 ctx->focus_id，松开时若仍在
 *     控件上则算一次点击；
 *   - 控件的返回值只表示"本帧发生了一次用户动作"，不是当前值。
 */
#ifndef LUI_WIDGETS_H
#define LUI_WIDGETS_H

#include "lui_context.h"
#include "lui_node.h"

/* -------------------------------------------------------------------------
 * 容器与静态内容
 * ---------------------------------------------------------------------- */

/*
 * panel：容器。默认纵向 stack（gap=0、无 padding），可以继续设置自己的
 * 布局；paint 画背景 + 1px 边框 + 4px 圆角。
 */
lui_node* lui_panel_begin(lui_context* ctx, const char* key);
void lui_panel_end(lui_context* ctx);

/*
 * clip：通用裁剪容器。默认纵向 stack；不画背景，只把子节点裁剪到自己的
 * world_rect。调用者可以在 begin 之后设置 preferred_size / 布局。
 * 嵌套裁剪的有效矩形是"自己的矩形 ∩ 父裁剪"。
 */
lui_node* lui_clip_begin(lui_context* ctx, const char* key);
void lui_clip_end(lui_context* ctx);

/* label：叶节点，文本由调用者借用到本帧 end_frame。 */
lui_node* lui_label(lui_context* ctx, const char* key, const char* text);

/* -------------------------------------------------------------------------
 * 交互控件
 * ---------------------------------------------------------------------- */

/*
 * button：点击或焦点在按钮上时按 Enter/Space 返回 true。获得焦点后边框
 * 变亮；焦点/悬停/按下的颜色由样式状态派生。
 */
bool lui_button(lui_context* ctx, const char* key, const char* label);

/*
 * checkbox：点击或焦点在控件上时按 Enter/Space 切换 *value 并返回 true。
 * value 为 NULL 时只显示、不可改。文本指针由调用者借用到本帧 end_frame。
 */
bool lui_checkbox(lui_context* ctx, const char* key, const char* label,
                  bool* value);

/*
 * slider：在 [min,max] 内拖动/点击改值，获得焦点后方向键微调。
 * 值变化时返回 true。value 为 NULL 时只显示、不可改。
 */
bool lui_slider(lui_context* ctx, const char* key, float* value, float min,
                float max);

/*
 * text_input：点击或 Tab 获得焦点；焦点在本控件上时处理本帧的
 * input.text_utf8 和 Backspace/Delete/Left/Right/Home/End。
 * buffer 由调用者持有，capacity 包含结尾 NUL；内容变化返回 true。
 * 光标是字节偏移，始终停在 UTF-8 边界上（存在 ctx->text_cursor）。
 */
bool lui_text_input(lui_context* ctx, const char* key, char* buffer,
                    size_t capacity);

/* -------------------------------------------------------------------------
 * 滚动容器
 * ---------------------------------------------------------------------- */

/*
 * scroll_view：固定视口高度的裁剪容器，内容按纵向 stack 自然排列。
 * height 是视口高度；内容超出时可用滚轮滚动（每次滚轮单位 40px）。
 * begin/end 之间声明的子节点就是内容。裁剪矩形由布局阶段写入
 * node->clip_rect，paint 会压入裁剪栈，命中测试也会尊重它。
 */
lui_node* lui_scroll_view_begin(lui_context* ctx, const char* key,
                                float height);
void lui_scroll_view_end(lui_context* ctx);

/* 当前滚动偏移（像素，>=0）；node 不是 scroll_view 时返回 0。 */
float lui_scroll_view_offset(const lui_node* node);

/*
 * 直接设置滚动偏移，并按当前 content_size/world_rect 夹取。
 * 用于"滚到顶部/底部"或宿主的程序化滚动；返回 false 表示 node 不是
 * scroll_view。内容尺寸来自上一帧，所以内容刚变化时可能有一帧延迟。
 */
bool lui_scroll_view_set_offset(lui_node* node, float offset);

#endif /* LUI_WIDGETS_H */
