#include "lui_test.h"

#include "lui/lui_math.h"

void lui_test_math(void) {
    /* vec2 */
    lui_vec2 a = lui_v2(1.0f, 2.0f);
    lui_vec2 b = lui_v2(3.0f, 5.0f);
    lui_vec2 sum = lui_vec2_add(a, b);
    LUI_TEST_CHECK_FLOAT(sum.x, 4.0f, 1e-6f);
    LUI_TEST_CHECK_FLOAT(sum.y, 7.0f, 1e-6f);

    lui_vec2 diff = lui_vec2_sub(b, a);
    LUI_TEST_CHECK_FLOAT(diff.x, 2.0f, 1e-6f);
    LUI_TEST_CHECK_FLOAT(diff.y, 3.0f, 1e-6f);

    lui_vec2 scaled = lui_vec2_scale(a, 2.5f);
    LUI_TEST_CHECK_FLOAT(scaled.x, 2.5f, 1e-6f);
    LUI_TEST_CHECK_FLOAT(scaled.y, 5.0f, 1e-6f);

    lui_vec2 mid = lui_vec2_lerp(a, b, 0.5f);
    LUI_TEST_CHECK_FLOAT(mid.x, 2.0f, 1e-6f);
    LUI_TEST_CHECK_FLOAT(mid.y, 3.5f, 1e-6f);

    /* 半开区间命中测试：右下边界不算在内。 */
    lui_rect r = lui_rect_make(10.0f, 20.0f, 100.0f, 50.0f);
    LUI_TEST_CHECK(lui_rect_contains(r, lui_v2(10.0f, 20.0f)));
    LUI_TEST_CHECK(lui_rect_contains(r, lui_v2(109.9f, 69.9f)));
    LUI_TEST_CHECK(!lui_rect_contains(r, lui_v2(110.0f, 70.0f)));
    LUI_TEST_CHECK(!lui_rect_contains(r, lui_v2(9.9f, 20.0f)));

    /* 基本访问器 */
    LUI_TEST_CHECK_FLOAT(lui_rect_right(r), 110.0f, 1e-6f);
    LUI_TEST_CHECK_FLOAT(lui_rect_bottom(r), 70.0f, 1e-6f);
    lui_vec2 center = lui_rect_center(r);
    LUI_TEST_CHECK_FLOAT(center.x, 60.0f, 1e-6f);
    LUI_TEST_CHECK_FLOAT(center.y, 45.0f, 1e-6f);

    /* 相交 / 不相交 */
    lui_rect hit;
    LUI_TEST_CHECK(lui_rect_intersect(lui_rect_make(0, 0, 10, 10),
                                      lui_rect_make(5, 5, 10, 10), &hit));
    LUI_TEST_CHECK_FLOAT(hit.x, 5.0f, 1e-6f);
    LUI_TEST_CHECK_FLOAT(hit.y, 5.0f, 1e-6f);
    LUI_TEST_CHECK_FLOAT(hit.w, 5.0f, 1e-6f);
    LUI_TEST_CHECK_FLOAT(hit.h, 5.0f, 1e-6f);

    /* 仅边界接触不算相交。 */
    LUI_TEST_CHECK(!lui_rect_intersect(lui_rect_make(0, 0, 10, 10),
                                       lui_rect_make(10, 10, 5, 5), &hit));
    LUI_TEST_CHECK(!lui_rect_intersects(lui_rect_make(0, 0, 10, 10),
                                        lui_rect_make(11, 0, 5, 5)));

    /* 合并 */
    lui_rect u = lui_rect_union(lui_rect_make(0, 0, 10, 10), lui_rect_make(20, 30, 5, 5));
    LUI_TEST_CHECK_FLOAT(u.x, 0.0f, 1e-6f);
    LUI_TEST_CHECK_FLOAT(u.y, 0.0f, 1e-6f);
    LUI_TEST_CHECK_FLOAT(u.w, 25.0f, 1e-6f);
    LUI_TEST_CHECK_FLOAT(u.h, 35.0f, 1e-6f);

    /* 内缩 */
    lui_rect inset = lui_rect_inset(r, 5.0f, 2.0f);
    LUI_TEST_CHECK_FLOAT(inset.x, 15.0f, 1e-6f);
    LUI_TEST_CHECK_FLOAT(inset.y, 22.0f, 1e-6f);
    LUI_TEST_CHECK_FLOAT(inset.w, 90.0f, 1e-6f);
    LUI_TEST_CHECK_FLOAT(inset.h, 46.0f, 1e-6f);

    lui_rect inset2 = lui_rect_inset_ltrb(r, 1.0f, 2.0f, 3.0f, 4.0f);
    LUI_TEST_CHECK_FLOAT(inset2.x, 11.0f, 1e-6f);
    LUI_TEST_CHECK_FLOAT(inset2.y, 22.0f, 1e-6f);
    LUI_TEST_CHECK_FLOAT(inset2.w, 96.0f, 1e-6f);
    LUI_TEST_CHECK_FLOAT(inset2.h, 44.0f, 1e-6f);

    /* ltrb 构造 */
    lui_rect ltrb = lui_rect_ltrb(1.0f, 2.0f, 11.0f, 22.0f);
    LUI_TEST_CHECK_FLOAT(ltrb.w, 10.0f, 1e-6f);
    LUI_TEST_CHECK_FLOAT(ltrb.h, 20.0f, 1e-6f);

    /* 包含关系 */
    LUI_TEST_CHECK(lui_rect_contains_rect(r, lui_rect_make(20, 30, 10, 10)));
    LUI_TEST_CHECK(!lui_rect_contains_rect(r, lui_rect_make(20, 30, 100, 10)));
    LUI_TEST_CHECK(lui_rect_is_empty(lui_rect_make(0, 0, 0, 10)));
}
