/*
 * Live.UI - 二维几何
 *
 * 约定：
 *   - 坐标系：左上角为原点，x 向右，y 向下；单位是"逻辑像素"。
 *   - 矩形用 {x, y, w, h} 表示，w/h 应为非负。
 *   - 命中测试使用半开区间 [x, x+w) × [y, y+h)，
 *     所以相邻的两个矩形不会同时命中同一个点。
 */
#ifndef LUI_MATH_H
#define LUI_MATH_H

#include "lui_types.h"

typedef struct lui_vec2 {
    float x, y;
} lui_vec2;

typedef struct lui_rect {
    float x, y, w, h;
} lui_rect;

/* 四条边的内缩量，常用于 padding。 */
typedef struct lui_inset {
    float left, top, right, bottom;
} lui_inset;

/* ---- vec2 ---- */

static inline lui_vec2 lui_v2(float x, float y) {
    lui_vec2 v;
    v.x = x;
    v.y = y;
    return v;
}

static inline lui_vec2 lui_vec2_add(lui_vec2 a, lui_vec2 b) {
    return lui_v2(a.x + b.x, a.y + b.y);
}

static inline lui_vec2 lui_vec2_sub(lui_vec2 a, lui_vec2 b) {
    return lui_v2(a.x - b.x, a.y - b.y);
}

static inline lui_vec2 lui_vec2_scale(lui_vec2 v, float s) {
    return lui_v2(v.x * s, v.y * s);
}

static inline lui_vec2 lui_vec2_lerp(lui_vec2 a, lui_vec2 b, float t) {
    return lui_v2(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t);
}

/* ---- rect ---- */

static inline lui_rect lui_rect_make(float x, float y, float w, float h) {
    lui_rect r;
    r.x = x;
    r.y = y;
    r.w = w;
    r.h = h;
    return r;
}

/* 由左上角和右下角构造（右下角是开区间边界）。 */
static inline lui_rect lui_rect_ltrb(float left, float top, float right,
                                     float bottom) {
    return lui_rect_make(left, top, right - left, bottom - top);
}

static inline float lui_rect_right(lui_rect r) { return r.x + r.w; }
static inline float lui_rect_bottom(lui_rect r) { return r.y + r.h; }

static inline lui_vec2 lui_rect_pos(lui_rect r) { return lui_v2(r.x, r.y); }
static inline lui_vec2 lui_rect_size(lui_rect r) { return lui_v2(r.w, r.h); }
static inline lui_vec2 lui_rect_center(lui_rect r) {
    return lui_v2(r.x + r.w * 0.5f, r.y + r.h * 0.5f);
}

static inline bool lui_rect_is_empty(lui_rect r) {
    return r.w <= 0.0f || r.h <= 0.0f;
}

static inline bool lui_rect_contains(lui_rect r, lui_vec2 p) {
    return p.x >= r.x && p.x < r.x + r.w && p.y >= r.y && p.y < r.y + r.h;
}

/* b 是否完全包含在 a 内。 */
static inline bool lui_rect_contains_rect(lui_rect a, lui_rect b) {
    return b.x >= a.x && b.y >= a.y && lui_rect_right(b) <= lui_rect_right(a) &&
           lui_rect_bottom(b) <= lui_rect_bottom(a);
}

static inline bool lui_rect_intersects(lui_rect a, lui_rect b) {
    return a.x < lui_rect_right(b) && b.x < lui_rect_right(a) &&
           a.y < lui_rect_bottom(b) && b.y < lui_rect_bottom(a);
}

/* 计算交集；不相交时返回 false，不修改 out。 */
static inline bool lui_rect_intersect(lui_rect a, lui_rect b, lui_rect* out) {
    float x0 = LUI_MAX(a.x, b.x);
    float y0 = LUI_MAX(a.y, b.y);
    float x1 = LUI_MIN(lui_rect_right(a), lui_rect_right(b));
    float y1 = LUI_MIN(lui_rect_bottom(a), lui_rect_bottom(b));

    if (x1 <= x0 || y1 <= y0) {
        return false;
    }
    if (out) {
        *out = lui_rect_make(x0, y0, x1 - x0, y1 - y0);
    }
    return true;
}

static inline lui_rect lui_rect_union(lui_rect a, lui_rect b) {
    float x0 = LUI_MIN(a.x, b.x);
    float y0 = LUI_MIN(a.y, b.y);
    float x1 = LUI_MAX(lui_rect_right(a), lui_rect_right(b));
    float y1 = LUI_MAX(lui_rect_bottom(a), lui_rect_bottom(b));
    return lui_rect_make(x0, y0, x1 - x0, y1 - y0);
}

/* 四边同时向内收缩 dx/dy；负数表示向外扩张。 */
static inline lui_rect lui_rect_inset(lui_rect r, float dx, float dy) {
    return lui_rect_make(r.x + dx, r.y + dy, r.w - dx * 2.0f, r.h - dy * 2.0f);
}

/* 分别指定四条边的内缩量。 */
static inline lui_rect lui_rect_inset_ltrb(lui_rect r, float left, float top,
                                           float right, float bottom) {
    return lui_rect_make(r.x + left, r.y + top, r.w - left - right,
                    r.h - top - bottom);
}

static inline lui_inset lui_inset_make(float left, float top, float right,
                                       float bottom) {
    lui_inset in;
    in.left = left;
    in.top = top;
    in.right = right;
    in.bottom = bottom;
    return in;
}

static inline lui_inset lui_inset_all(float value) {
    return lui_inset_make(value, value, value, value);
}

/* 按 inset 收缩矩形；结果可能为负，调用者按需 clamp 到 0。 */
static inline lui_rect lui_rect_inset_by(lui_rect r, lui_inset in) {
    return lui_rect_make(r.x + in.left, r.y + in.top, r.w - in.left - in.right,
                         r.h - in.top - in.bottom);
}

static inline lui_rect lui_rect_offset(lui_rect r, float dx, float dy) {
    return lui_rect_make(r.x + dx, r.y + dy, r.w, r.h);
}

#endif /* LUI_MATH_H */
