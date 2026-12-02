/*
 * Live.UI - 颜色
 *
 * 颜色用 4 个 float 存 sRGB 分量（名义范围 0..1，alpha 为直通 alpha）。
 * 用 float 是为了方便动画插值、透明度叠乘，以及不丢失中间精度。
 *
 * 注意：UI 的颜色插值发生在 sRGB 空间，这符合美术在取色器里的直觉，
 * 后续做渐变/主题动画时不要偷偷改成线性空间，除非你确实需要。
 */
#ifndef LUI_COLOR_H
#define LUI_COLOR_H

#include "lui_types.h"

typedef struct lui_color {
    float r, g, b, a;
} lui_color;

static inline lui_color lui_color_rgba_f(float r, float g, float b, float a) {
    lui_color c;
    c.r = r;
    c.g = g;
    c.b = b;
    c.a = a;
    return c;
}

/* 0xRRGGBB，alpha = 1。 */
static inline lui_color lui_color_rgb(uint32_t rgb) {
    const float inv = 1.0f / 255.0f;
    return lui_color_rgba_f((float)((rgb >> 16) & 0xFFu) * inv,
                            (float)((rgb >> 8) & 0xFFu) * inv,
                            (float)(rgb & 0xFFu) * inv, 1.0f);
}

/* 0xRRGGBBAA。 */
static inline lui_color lui_color_rgba(uint32_t rgba) {
    const float inv = 1.0f / 255.0f;
    return lui_color_rgba_f((float)((rgba >> 24) & 0xFFu) * inv,
                            (float)((rgba >> 16) & 0xFFu) * inv,
                            (float)((rgba >> 8) & 0xFFu) * inv,
                            (float)(rgba & 0xFFu) * inv);
}

static inline lui_color lui_color_white(void) {
    return lui_color_rgba_f(1.0f, 1.0f, 1.0f, 1.0f);
}

static inline lui_color lui_color_black(void) {
    return lui_color_rgba_f(0.0f, 0.0f, 0.0f, 1.0f);
}

static inline lui_color lui_color_transparent(void) {
    return lui_color_rgba_f(0.0f, 0.0f, 0.0f, 0.0f);
}

static inline lui_color lui_color_lerp(lui_color a, lui_color b, float t) {
    return lui_color_rgba_f(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t,
                            a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t);
}

/* 替换 alpha。 */
static inline lui_color lui_color_alpha(lui_color c, float a) {
    c.a = a;
    return c;
}

/* 在现有 alpha 上再乘一个系数（做淡出时很有用）。 */
static inline lui_color lui_color_mul_alpha(lui_color c, float factor) {
    c.a *= factor;
    return c;
}

/* 8 位分量 -> float 颜色。 */
lui_color lui_color_from_rgba8(uint8_t r, uint8_t g, uint8_t b, uint8_t a);

/* float 颜色 -> 0xRRGGBBAA，分量会被 clamp 到 [0,1] 并四舍五入。 */
uint32_t lui_color_to_rgba8(lui_color c);

#endif /* LUI_COLOR_H */
