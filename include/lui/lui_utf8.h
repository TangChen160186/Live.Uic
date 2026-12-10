/*
 * Live.UI - UTF-8（第 8 章）
 *
 * 只做一件事：把 UTF-8 字节序列解码成 Unicode 码点，并拒绝非法序列。
 * 不做归一化、大小写转换或复杂脚本处理。
 *
 * 合法性规则：
 *   - 1 字节：0x00..0x7F；
 *   - 2 字节：0xC2..0xDF 开头；
 *   - 3 字节：0xE0..0xEF 开头，且不能是 surrogate（U+D800..U+DFFF）；
 *   - 4 字节：0xF0..0xF4 开头，且不能超过 U+10FFFF；
 *   - 拒绝 overlong 编码、孤立的续字节和截断序列。
 */
#ifndef LUI_UTF8_H
#define LUI_UTF8_H

#include "lui_types.h"

/*
 * 解码 s 开头的一个码点。
 * 成功返回消耗的字节数（1..4），并把码点写入 *codepoint（可为 NULL）；
 * s 为 NULL、遇到 '\0' 或序列非法时返回 0，且不修改 *codepoint。
 */
uint32_t lui_utf8_decode(const char* s, uint32_t* codepoint);

/*
 * 有界解码：最多读取 bytes 个字节，语义同 lui_utf8_decode。
 * 文本布局需要处理不以 '\0' 结尾的行片段。
 */
uint32_t lui_utf8_decode_n(const char* s, size_t bytes, uint32_t* codepoint);

/*
 * 遍历用：从 *cursor 解码一个码点并前进。
 * 成功返回消耗字节数；到达结尾返回 0 且不前进；
 * 遇到非法字节时前进 1 字节并返回 0（保证调用者不会死循环）。
 */
uint32_t lui_utf8_next(const char** cursor, uint32_t* codepoint);

/*
 * 把码点编码成 UTF-8，写入 out（至少 4 字节）。返回字节数；
 * surrogate、超过 U+10FFFF 或其他非法码点返回 0，out 不变。
 */
uint32_t lui_utf8_encode(uint32_t codepoint, char out[4]);

/* 统计有效码点数；非法字节被跳过，不计数。 */
size_t lui_utf8_count(const char* s);

#endif /* LUI_UTF8_H */
