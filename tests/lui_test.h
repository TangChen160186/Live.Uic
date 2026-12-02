/*
 * 极简测试框架。
 *
 * 不引入任何第三方依赖：每个测试是一个 void(void) 函数，
 * 失败用 LUI_TEST_CHECK 记录并立即返回该测试函数。
 */
#ifndef LUI_TEST_H
#define LUI_TEST_H

#include <math.h>
#include <stdio.h>

extern int lui_test_failures;

#define LUI_TEST_CHECK(cond)                                                   \
    do {                                                                       \
        if (!(cond)) {                                                         \
            fprintf(stderr, "    FAILED %s:%d: %s\n", __FILE__, __LINE__,      \
                    #cond);                                                    \
            ++lui_test_failures;                                               \
            return;                                                            \
        }                                                                      \
    } while (0)

#define LUI_TEST_CHECK_FLOAT(actual, expected, eps)                            \
    do {                                                                       \
        float a_ = (actual);                                                   \
        float e_ = (expected);                                                 \
        if (!(fabsf(a_ - e_) <= (eps))) {                                      \
            fprintf(stderr, "    FAILED %s:%d: %s == %g, expected %g\n",       \
                    __FILE__, __LINE__, #actual, (double)a_, (double)e_);      \
            ++lui_test_failures;                                               \
            return;                                                            \
        }                                                                      \
    } while (0)

#endif /* LUI_TEST_H */
