/*
 * Live.UI - 焦点与键盘导航
 *
 * 焦点按 ID 保存在 context 上；可聚焦节点用 LUI_NODE_FLAG_FOCUSABLE 标记。
 * 默认 focus order 是树的前序顺序，控件在声明阶段设置自己的 FOCUSABLE 位。
 */
#ifndef LUI_FOCUS_H
#define LUI_FOCUS_H

#include "lui_context.h"
#include "lui_node.h"

/* 当前焦点 ID；0 表示无焦点。 */
lui_id lui_focus_get(const lui_context* ctx);

/*
 * 设置焦点。id=0 清除焦点；节点不存在、不可见、被禁用或没有
 * FOCUSABLE 标记时返回 false 且不改变当前焦点。
 */
bool lui_focus_set(lui_context* ctx, lui_id id);

/*
 * 前序顺序移动焦点；backward=true 表示 Shift+Tab。
 * 到末尾/开头时环绕。返回焦点是否发生变化。
 */
bool lui_focus_next(lui_context* ctx, bool backward);

/* 当前焦点节点；没有或已失效时返回 NULL。 */
lui_node* lui_focus_node(lui_context* ctx);

/*
 * 帧末调用：焦点节点被删除或变得不可聚焦时，回退到最近的可聚焦祖先；
 * 没有祖先可聚焦则清空焦点。由 lui_end_frame 调用。
 */
void lui_focus_resolve(lui_context* ctx);

/* 键盘查询：读当前帧输入快照，越界键码返回 false。 */
bool lui_key_pressed(const lui_context* ctx, uint32_t key);
bool lui_key_down(const lui_context* ctx, uint32_t key);

#endif /* LUI_FOCUS_H */
