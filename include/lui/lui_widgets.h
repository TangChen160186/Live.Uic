/*
 * Live.UI - 第一批内置控件
 *
 * 控件负责设置布局/尺寸、安装 paint 回调，并把默认外观写进
 * node->style_override；调用者可以在 *_begin 之后覆盖单个样式字段。
 */
#ifndef LUI_WIDGETS_H
#define LUI_WIDGETS_H

#include "lui_context.h"
#include "lui_node.h"

/*
 * panel：容器。默认纵向 stack（gap=0、无 padding），可以继续设置自己的
 * 布局；paint 画背景 + 1px 边框 + 4px 圆角。
 */
lui_node* lui_panel_begin(lui_context* ctx, const char* key);
void lui_panel_end(lui_context* ctx);

/*
 * label：叶节点。文字先用一个占位矩形表示：宽度按 UTF-8 字节数 * 8 估算，
 * 高度 16。真正的文本排版在第 8 章。
 */
lui_node* lui_label(lui_context* ctx, const char* key, const char* text);

#endif /* LUI_WIDGETS_H */
