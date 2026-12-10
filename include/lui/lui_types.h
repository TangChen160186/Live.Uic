/*
 * Live.UI - 基础类型与通用宏
 *
 * 这是整个框架最底层、最稳定的头文件：只放"所有模块都同意的事情"。
 * 这里不允许出现任何图形 API、窗口系统、操作系统相关的头文件。
 */
#ifndef LUI_TYPES_H
#define LUI_TYPES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LUI_VERSION_MAJOR 0
#define LUI_VERSION_MINOR 1
#define LUI_VERSION_PATCH 0

/* 断言：默认走标准 assert，发布版可以通过编译选项替换成自己的实现。 */
#ifndef LUI_ASSERT
#include <assert.h>
#define LUI_ASSERT(cond) assert(cond)
#endif

#define LUI_UNUSED(x) ((void)(x))
#define LUI_ARRAY_COUNT(arr) (sizeof(arr) / sizeof((arr)[0]))

#define LUI_MIN(a, b) ((a) < (b) ? (a) : (b))
#define LUI_MAX(a, b) ((a) > (b) ? (a) : (b))
#define LUI_CLAMP(v, lo, hi) (LUI_MIN(LUI_MAX((v), (lo)), (hi)))

/* 类型对齐（C11）。 */
#define LUI_ALIGNOF(type) _Alignof(type)

/* 框架内部使用的最大对齐。x64 上 malloc 保证 16 字节对齐。 */
#define LUI_MAX_ALIGN 16u

/* 仅接受 2 的幂；value 会被向上取整到 align 的整数倍。 */
#define LUI_ALIGN_UP(value, align)                                            \
    ((((uintptr_t)(value)) + ((uintptr_t)(align) - 1u)) &                     \
     ~((uintptr_t)(align) - 1u))

#define LUI_IS_POW2(value) (((value) != 0u) && (((value) & ((value) - 1u)) == 0u))

/* 节点 / 动画 / 控件实例的稳定标识。0 表示"无"。 */
typedef uint32_t lui_id;
#define LUI_ID_NONE ((lui_id)0)

/* 字体句柄。0 表示无字体；具体解释由字体后端决定（第 8 章）。 */
typedef uint64_t lui_font_id;
#define LUI_FONT_NONE ((lui_font_id)0)

#endif /* LUI_TYPES_H */
