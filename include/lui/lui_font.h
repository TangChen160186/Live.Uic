/*
 * Live.UI - 字体（第 8 章）
 *
 * 字体接口只描述“怎么度量、怎么产生字形”，不负责图集创建、纹理上传
 * 或字体文件解析。这些资源由宿主/示例后端持有；框架只保存
 * lui_font_id 和不透明纹理句柄。
 *
 * 坐标系：measure 返回逻辑像素尺寸；glyphs 以 origin 为行首、左上角
 * 为基准生成字形四边形，UV 为 0..1。调试字体用矩形代替字形，UV 全 0。
 */
#ifndef LUI_FONT_H
#define LUI_FONT_H

#include "lui_draw_list.h"
#include "lui_math.h"

struct lui_context;

typedef struct lui_font_iface {
    const char* name;

    /* 一行文本的行高（逻辑像素）。 */
    float (*line_height)(lui_font_id font);

    /* 测量 text 的前 bytes 个字节；不处理 '\n'，由文本布局按行切分。 */
    lui_vec2 (*measure)(lui_font_id font, const char* text, size_t bytes);

    /*
     * 生成字形，origin 是行首基线左上角。返回写入的字形数；
     * 容量不足时返回 0，且不写 out（全有或全无）。
     */
    uint32_t (*glyphs)(lui_font_id font, const char* text, size_t bytes,
                       lui_vec2 origin, lui_glyph* out, uint32_t capacity);

    /* 该字体使用的图集纹理；LUI_TEXTURE_NONE 表示无纹理。 */
    lui_texture_id (*texture)(lui_font_id font);
} lui_font_iface;

/* 内置调试字体：16px 行高，ASCII 8×16，非 ASCII 16×16，无纹理。 */
#define LUI_FONT_DEBUG ((lui_font_id)1)

const lui_font_iface* lui_font_debug_iface(void);

/* 默认字体接口（目前就是调试字体）。 */
const lui_font_iface* lui_font_default_iface(void);

/* 默认字体 id（目前就是 LUI_FONT_DEBUG）。 */
lui_font_id lui_font_default_id(void);

/* context 指定了字体则用它，否则用默认字体。 */
const lui_font_iface* lui_font_iface_for(const struct lui_context* ctx);

#endif /* LUI_FONT_H */
