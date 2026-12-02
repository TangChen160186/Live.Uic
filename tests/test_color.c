#include "lui_test.h"

#include "lui/lui_color.h"

void lui_test_color(void) {
    /* 十六进制 -> float */
    lui_color orange = lui_color_rgb(0xFF8000u);
    LUI_TEST_CHECK_FLOAT(orange.r, 1.0f, 1e-6f);
    LUI_TEST_CHECK_FLOAT(orange.g, 128.0f / 255.0f, 1e-6f);
    LUI_TEST_CHECK_FLOAT(orange.b, 0.0f, 1e-6f);
    LUI_TEST_CHECK_FLOAT(orange.a, 1.0f, 1e-6f);

    /* float -> 十六进制，应能无损往返。 */
    LUI_TEST_CHECK(lui_color_to_rgba8(orange) == 0xFF8000FFu);

    lui_color with_alpha = lui_color_rgba(0x11223344u);
    LUI_TEST_CHECK(lui_color_to_rgba8(with_alpha) == 0x11223344u);

    /* 8 位分量往返 */
    lui_color c8 = lui_color_from_rgba8(1, 2, 3, 4);
    LUI_TEST_CHECK(lui_color_to_rgba8(c8) == 0x01020304u);

    /* clamp：越界分量在输出时被截断。 */
    LUI_TEST_CHECK(lui_color_to_rgba8(lui_color_rgba_f(2.0f, -1.0f, 0.5f, 2.0f)) ==
                   0xFF0080FFu);

    /* 插值 */
    lui_color mid = lui_color_lerp(lui_color_black(), lui_color_white(), 0.5f);
    LUI_TEST_CHECK_FLOAT(mid.r, 0.5f, 1e-6f);
    LUI_TEST_CHECK_FLOAT(mid.g, 0.5f, 1e-6f);
    LUI_TEST_CHECK_FLOAT(mid.b, 0.5f, 1e-6f);
    LUI_TEST_CHECK_FLOAT(mid.a, 1.0f, 1e-6f);

    /* alpha 工具 */
    lui_color dim = lui_color_alpha(lui_color_white(), 0.25f);
    LUI_TEST_CHECK_FLOAT(dim.a, 0.25f, 1e-6f);

    lui_color faded = lui_color_mul_alpha(lui_color_alpha(lui_color_white(), 0.5f), 0.5f);
    LUI_TEST_CHECK_FLOAT(faded.a, 0.25f, 1e-6f);
}
