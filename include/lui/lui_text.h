/*
 * Live.UI - 文本布局（第 8 章）
 *
 * 只做“单行 / 显式换行 + 水平对齐”的简单排版：不做自动折行、bidi、
 * 复杂脚本整形或字距调整。真正的字体图集与整形留给宿主或后续章节。
 *
 * 约定：
 *   - '\n' 换行；紧邻 '\n' 的 '\r' 被忽略；
 *   - 每行从 rect.y + 行号 × 行高开始，字形高度由字体决定；
 *   - 对齐偏移不会小于 rect.x（文本比 rect 宽时按左对齐处理）。
 */
#ifndef LUI_TEXT_H
#define LUI_TEXT_H

#include "lui_font.h"

struct lui_context;

typedef enum lui_text_align {
    LUI_TEXT_ALIGN_LEFT = 0,
    LUI_TEXT_ALIGN_CENTER,
    LUI_TEXT_ALIGN_RIGHT
} lui_text_align;

/* 多行文本的期望尺寸：宽度取最长行，高度 = 行数 × 行高。 */
lui_vec2 lui_text_measure(struct lui_context* ctx, lui_font_id font,
                          const char* text);

/* 有效码点数（排除换行与非法字节），用于容量检查。 */
uint32_t lui_text_glyph_count(struct lui_context* ctx, lui_font_id font,
                              const char* text);

/*
 * 把 text 排进 rect。返回生成的字形总数；capacity 不足时返回 0，
 * 并且不写 glyphs（全有或全无）。空文本返回 0。
 */
uint32_t lui_text_layout(struct lui_context* ctx, lui_font_id font,
                         const char* text, lui_rect rect, lui_text_align align,
                         lui_glyph* glyphs, uint32_t capacity);

#endif /* LUI_TEXT_H */
