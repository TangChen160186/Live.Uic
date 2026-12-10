#include "lui_test.h"

#include "lui/lui_motion.h"

static void test_linear(void) {
    lui_motion m;
    lui_motion_linear_iface.start(&m, 0.0f, 100.0f, 1.0f);

    float v = 0.0f;
    LUI_TEST_CHECK(lui_motion_linear_iface.step(&m, 0.25f, &v));
    LUI_TEST_CHECK_FLOAT(v, 25.0f, 0.001f);
    LUI_TEST_CHECK(lui_motion_linear_iface.step(&m, 0.25f, &v));
    LUI_TEST_CHECK_FLOAT(v, 50.0f, 0.001f);
    LUI_TEST_CHECK(!lui_motion_linear_iface.step(&m, 0.5f, &v));
    LUI_TEST_CHECK_FLOAT(v, 100.0f, 0.001f);
    LUI_TEST_CHECK(!m.active);
}

static void test_ease_endpoints(void) {
    lui_motion m;
    lui_motion_ease_iface.start(&m, 0.0f, 100.0f, 1.0f);

    float v = 0.0f;
    LUI_TEST_CHECK(lui_motion_ease_iface.step(&m, 0.25f, &v));
    LUI_TEST_CHECK_FLOAT(v, 6.25f, 0.001f);
    LUI_TEST_CHECK(lui_motion_ease_iface.step(&m, 0.25f, &v));
    LUI_TEST_CHECK_FLOAT(v, 50.0f, 0.001f);
    LUI_TEST_CHECK(lui_motion_ease_iface.step(&m, 0.25f, &v));
    LUI_TEST_CHECK_FLOAT(v, 93.75f, 0.001f);
    LUI_TEST_CHECK(!lui_motion_ease_iface.step(&m, 0.25f, &v));
    LUI_TEST_CHECK_FLOAT(v, 100.0f, 0.001f);
    LUI_TEST_CHECK(!m.active);
}

static void test_spring_converges(void) {
    lui_motion m;
    lui_motion_spring_iface.start(&m, 0.0f, 1.0f, 0.5f);

    float v = 0.0f;
    int steps = 0;
    bool active = true;
    while (active && steps < 600) {
        active = lui_motion_spring_iface.step(&m, 1.0f / 60.0f, &v);
        ++steps;
    }

    LUI_TEST_CHECK(!active);
    LUI_TEST_CHECK(steps < 600);
    LUI_TEST_CHECK_FLOAT(v, 1.0f, 0.001f);
}

static void test_immediate(void) {
    lui_motion m;
    lui_motion_linear_iface.start(&m, 5.0f, 9.0f, 0.0f);
    LUI_TEST_CHECK(!m.active);
    LUI_TEST_CHECK_FLOAT(m.value, 9.0f, 0.0f);

    lui_motion_linear_iface.start(&m, 5.0f, 5.0f, 1.0f);
    LUI_TEST_CHECK(!m.active);
    LUI_TEST_CHECK_FLOAT(m.value, 5.0f, 0.0f);
}

void lui_test_motion(void) {
    test_linear();
    test_ease_endpoints();
    test_spring_converges();
    test_immediate();
}
