# 第 1 章：地基——分配器、Arena、几何与颜色

> 本章代码：[include/lui](../../include/lui)、[src/core](../../src/core)、[tests](../../tests)
>
> 这一章还没有窗口、没有控件、没有 OpenGL。我们先把后面每一章都会用到的东西做对。
> 这不是"热身"，而是整个框架的地基：如果内存和几何约定在这里含糊，后面的节点树、
> 布局、文本、动画都会反复返工。

## 本章目标

完成本章后，你应该能：

1. 说清楚为什么框架不直接调用 `malloc`，以及 `lui_allocator` 的每个参数为什么存在。
2. 用 Arena 管理"整块申请、整块释放"的内存，并解释 chunk、对齐、mark/rewind。
3. 用半开区间解释命中测试，理解 `lui_rect` 的坐标约定。
4. 解释颜色为什么用 float、为什么在 sRGB 空间插值、直通 alpha 意味着什么。
5. 用 Premake 生成 VS 工程，构建并运行全部测试。

## 0. 先跑起来

在仓库根目录：

```bat
premake5 vs2026
build.bat
build\bin\Debug\liveui_tests.exe
```

预期输出：

```
[ RUN ] arena
[ OK  ] arena
[ RUN ] math
[ OK  ] math
[ RUN ] color
[ OK  ] color
[ RUN ] drawlist
[ OK  ] drawlist

4 test function(s), 0 failed, 0 check failure(s)
```

> `drawlist` 属于第 2 章；如果你现在跑，会看到它已经存在。本章只关心
> `arena`、`math`、`color` 三组，下一章再解释命令流。测试程序始终构建仓库里的全部测试。

`premake5.lua` 是唯一的构建配置；`build/` 里的 `.slnx` / `.vcxproj` 是生成物，不要手改。
`/utf-8` 和 `/std:c11` 已经由脚本加上——前者保证中文注释不会被 MSVC 按本地代码页误解，
后者让我们能使用 `_Static_assert`、`_Alignof`、柔性数组等 C11 特性。

---

## 1.1 分配器：把 `malloc` 从框架里赶出去

### 为什么

游戏引擎通常有自己的内存系统：预算、追踪、池化、平台差异、崩溃时 dump。
如果 UI 框架内部偷偷 `malloc`，引擎就无法回答"这 20 MB 是谁分配的"，也无法在
主机平台上替换分配策略。

所以框架的第一条规则是：

> **所有动态内存都必须经过 `lui_allocator`。**

这带来三个好处：

- 使用者可以把 UI 内存接进引擎的预算/追踪系统；
- 测试可以注入一个"计数分配器"，精确断言分配次数和字节数；
- 框架里没有隐藏的全局状态，多个 `lui_context` 可以各自使用不同分配器。

### 接口

见 [lui_alloc.h](../../include/lui/lui_alloc.h)：

```c
typedef struct lui_allocator {
    void* user;

    void* (*alloc)(void* user, size_t size, size_t align);
    void* (*resize)(void* user, void* ptr, size_t old_size, size_t new_size,
                    size_t align);
    void (*free)(void* user, void* ptr, size_t size, size_t align);
} lui_allocator;
```

逐个看参数：

- `user`：分配器自己的上下文。框架完全不解释它，只原样传回。
  典型用法是传一个指向引擎内存系统单例的指针。
- `align`：返回地址至少按 `align` 对齐，且 `align` 必须是 2 的幂。
  为什么分配器要关心对齐？因为 C 结构体可能有 `_Alignof` 要求；后续的节点、
  绘制命令、SIMD 数据都可能有更严格的对齐。把对齐作为契约的一部分，
  比"假设 malloc 总是 16 对齐"更稳。
- `old_size`：`resize` 和 `free` 都拿到旧大小。这样分配器可以不存 header，
  直接用大小做桶分配/统计；默认实现忽略它。
- `free` 也拿 `align`：有些池分配器需要根据对齐选择不同的 free list。

### 默认分配器

`lui_allocator_default()` 返回一个进程生命周期内有效的只读分配器，内部就是
`malloc` / `realloc` / `free`：

```c
static void* default_alloc(void* user, size_t size, size_t align) {
    LUI_UNUSED(user);
    LUI_UNUSED(align);
    LUI_ASSERT(size > 0);
    LUI_ASSERT(LUI_IS_POW2(align));
    LUI_ASSERT(align <= LUI_MAX_ALIGN);
    return malloc(size);
}
```

注意 `LUI_UNUSED(align)` 这一行。Debug 下 `LUI_ASSERT` 会用到 `align`；
Release 下 `NDEBUG` 把 `assert` 展开成空，`align` 就变成未使用参数，
MSVC `/W4` 会报 C4100。`LUI_UNUSED` 是 `(void)x`，两种配置下都干净。
这种"Debug 能编译、Release 出警告"的问题很常见，先养成习惯。

默认分配器显式限制 `align <= 16`：x64 的 `malloc` 保证 16 字节对齐，足够覆盖
框架内部需求。如果以后要分配 32/64 字节对齐的 SIMD 数据，应该注入自己的分配器，
而不是把平台假设塞进核心。`lui_alloc` 本身不检查上限，检查在具体分配器里做。

### 便捷包装与失败语义

```c
void* lui_alloc(const lui_allocator* allocator, size_t size, size_t align);
void* lui_resize(const lui_allocator* allocator, void* ptr, size_t old_size,
                 size_t new_size, size_t align);
void lui_free(const lui_allocator* allocator, void* ptr, size_t size, size_t align);
```

约定：

- `allocator == NULL` 时自动用默认分配器，方便写小例子/测试。
- `size == 0` 时 `lui_alloc` 返回 `NULL`，不调用分配器。
- 分配失败返回 `NULL`，不抛异常、不终止进程。
- `lui_resize(NULL, ..., new_size)` 等价于 alloc；`new_size == 0` 等价于 free。
- `lui_free(NULL, ...)` 什么也不做。

`LUI_ALLOC_NEW(allocator, type)` 是语法糖：

```c
lui_node* node = LUI_ALLOC_NEW(allocator, lui_node);
```

### 为什么框架不直接 `malloc`

因为"可替换"不是口号。只要有一处直接 `malloc`，使用者的自定义分配器就不再是
唯一入口，预算/追踪就会出现盲区。后续每加一个模块，都要问一遍：
"它的内存从哪来？"答案只能是 `lui_allocator` 或 `lui_arena`（而 arena 也走 allocator）。

---

## 1.2 Arena：一次申请，整块释放

### 为什么需要 Arena

UI 每帧会产生大量短命数据：

- draw list 的命令和负载；
- 文本排版的字形数组；
- 布局计算的临时数组；
- 临时字符串。

如果每个都 `malloc`/`free`，开销和碎片都不值得。Arena 的策略是：

- 只能分配，不能单独释放；
- 可以 `reset` 整体清空；
- 可以 `mark` / `rewind` 回到之前的某个位置。

这正好匹配"每帧重置"和"某个算法内部的临时内存"。

### 数据结构

见 [lui_arena.h](../../include/lui/lui_arena.h) 与 [lui_arena.c](../../src/core/lui_arena.c)：

```c
struct lui_arena_chunk {
    struct lui_arena_chunk* next;
    size_t capacity;
    size_t used;
    size_t align_pad;
    unsigned char data[];
};
```

一块 chunk = 头部 + 数据区。`data` 是柔性数组，紧随头部之后。

为什么需要 `align_pad`？假设 x64 上头部是 `next(8) + capacity(8) + used(8) = 24` 字节，
`data` 的偏移就是 24，不是 16 的倍数。加一个 `size_t align_pad` 后头部变成 32，
`data` 偏移 32，满足 16 字节对齐。这样 chunk 内部的所有分配都能从 16 对齐的基址开始。

我们不用 `_Alignas(16) unsigned char data[]`，因为那会把整个结构体的对齐提升到 16，
MSVC 会报 C4324（结构体因对齐说明符被填充），而且填充量依赖编译器。
显式 `align_pad` + 编译期断言更清楚：

```c
_Static_assert(sizeof(lui_arena_chunk) % LUI_MAX_ALIGN == 0, ...);
_Static_assert(offsetof(lui_arena_chunk, data) % LUI_MAX_ALIGN == 0, ...);
```

这两个断言在任何平台上编译时检查；如果以后有人改字段，会立刻失败，而不是
运行时拿到一个未对齐的指针。

### 分配算法

核心在 `lui_arena_alloc`：

```c
uintptr_t base = (uintptr_t)chunk->data;
uintptr_t address = LUI_ALIGN_UP(base + chunk->used, align);
size_t offset = (size_t)(address - base);

if (offset <= chunk->capacity && size <= chunk->capacity - offset) {
    chunk->used = offset + size;
    return (void*)address;
}
```

逐行解释：

1. `base` 是数据区起始地址。它本身按 16 对齐，但请求的 `align` 可能是 1/2/4/8。
2. 从 `base + used` 开始向上取整到 `align`。注意是对**地址**取整，不是对 `used` 取整：
   如果 `base` 不是 `align` 的倍数，对偏移取整会得到错误地址。
3. `offset` 是相对 `base` 的偏移，用来判断是否越界。
4. 用 `size <= capacity - offset` 而不是 `offset + size <= capacity`，避免加法溢出。
5. 成功时更新 `used`，返回地址。`used` 包含对齐产生的空洞。

如果当前 chunk 放不下：

```c
if (!arena_add_chunk(arena, size + align)) {
    return NULL;
}
```

新 chunk 的容量至少是 `size + align`：最坏情况下需要 `align - 1` 字节的填充，
再加 `size` 本身。然后循环重试。旧 chunk 不会被移动，所以已经返回的指针始终有效。

### chunk 的增长策略

`chunk_size` 是初始化时给的默认容量（0 则 4096）。新 chunk 取
`max(chunk_size, min_capacity)`，**不做指数翻倍**。

为什么？UI 的分配模式通常可预测；固定块大小让内存上限更可控，也避免一次大分配
把后续所有 chunk 都撑大。如果以后发现小分配太频繁，可以再加"增长因子"，
但那是优化，不是第一版必须的。

### mark / rewind

`lui_arena_mark` 记录当前位置：

```c
typedef struct lui_arena_mark {
    lui_arena_chunk* chunk;
    size_t used;
} lui_arena_mark;
```

`lui_arena_rewind(arena, mark)`：

- 释放 `mark.chunk` 之后的所有 chunk；
- 把 `mark.chunk->used` 恢复到记录值；
- 把 `current` 指回 `mark.chunk`。

典型用法：

```c
lui_arena_mark mark = lui_arena_get_mark(&frame_arena);
layout_temp_arrays(...);          // 临时分配
lui_arena_rewind(&frame_arena, mark);
```

注意：

- `mark` 只在下一次 `reset` 之前有效；`reset` 可能释放 mark 所在的 chunk（除了第一块），
  之后再用这个 mark 就是未定义行为。
- 空的 arena 返回 `{NULL, 0}`，不能 rewind 到它；正常 `init` 后至少有一块 chunk。
- rewind 不会清零内存，只是让那段内存"重新可分配"。旧数据仍然在那里，但不应再读。

### reset

`lui_arena_reset`：

- 保留第一块 chunk；
- 释放其余所有 chunk；
- 第一块的 `used` 归零；
- `current` 指回第一块；
- `reserved` 重新计算为第一块的头部 + 容量。

这适合"每帧开始"：帧 arena 只保留一块基础 chunk，避免每帧反复向系统申请。
如果某一帧突然需要很大内存，下一帧 reset 会把它还给分配器；如果每帧都很大，
可以调大 `initial_size`，或者让宿主自己管理 arena 的生命周期。

### Arena 的限制

- 不能单独 `free` 某一块；需要单独生命周期的东西不要放进来。
- 没有 `realloc`；要扩容就分配新块、拷贝、丢弃旧块。
- `reset` / `rewind` 之后，之前拿到的指针都可能失效。
- 不是线程安全的；UI 阶段单线程，所以这不是问题，但不要跨线程共享。
- 对齐上限是 `LUI_MAX_ALIGN`（16）；需要更高对齐时，别用 arena。

---

## 1.3 几何：半开区间

### 坐标约定

见 [lui_math.h](../../include/lui/lui_math.h)：

- 原点在左上角，x 向右，y 向下；
- 单位是逻辑像素（DPI 缩放在后端提交时处理）；
- 矩形是 `{x, y, w, h}`，`w/h` 应为非负；
- 包含测试使用半开区间：`[x, x+w) × [y, y+h)`。

半开区间的好处：相邻的两个矩形不会同时命中同一个点。

```
矩形 A: x ∈ [0, 10)      矩形 B: x ∈ [10, 20)
点 x = 10 只属于 B，不属于 A。
```

如果用闭区间，边界点会同时属于两个矩形，命中测试就需要额外的优先级规则。
半开区间让"谁在上层"完全由遍历顺序决定，边界不再有歧义。

测试里明确验证了：

```c
LUI_TEST_CHECK(lui_rect_contains(r, lui_v2(109.9f, 69.9f)));
LUI_TEST_CHECK(!lui_rect_contains(r, lui_v2(110.0f, 70.0f)));  // 右下边界不算
```

### 为什么构造函数叫 `lui_rect_make`

最初写的是：

```c
typedef struct lui_rect { ... } lui_rect;
lui_rect lui_rect(float x, float y, float w, float h);  // 错误
```

C 的普通标识符只有一个命名空间：`typedef` 名和函数名冲突，编译器报
`'lui_rect' redeclared as different kind of symbol`。C 没有 C++ 的构造函数重载，
所以改成 `lui_rect_make`。这是一个小例子，说明公共 API 的命名要从"C 里能不能用"
出发，而不是从别的语言的习惯出发。

### 提供的操作

- 构造：`lui_rect_make`、`lui_rect_ltrb`（左上/右下）；
- 访问：`right`、`bottom`、`center`、`pos`、`size`；
- 判断：`is_empty`、`contains`、`contains_rect`、`intersects`；
- 集合：`intersect`（返回 bool，不相交不修改 out）、`union`；
- 变换：`inset`（四边同缩）、`inset_ltrb`（分别指定）、`offset`。

`lui_rect_intersect` 在仅边界接触时返回 `false`：

```c
lui_rect_intersect({0,0,10,10}, {10,10,5,5}, &out) == false
```

这与半开区间一致：`[0,10)` 和 `[10,15)` 没有公共点。

---

## 1.4 颜色：float sRGB

### 存储

见 [lui_color.h](../../include/lui/lui_color.h)：

```c
typedef struct lui_color {
    float r, g, b, a;
} lui_color;
```

- 分量名义范围 `[0, 1]`，允许越界，输出到 8 位时 clamp；
- 存 sRGB 分量，不是线性光空间；
- alpha 是**直通 alpha**（straight alpha），不是预乘 alpha。

为什么用 float：

- 动画插值需要中间精度，8 位会在淡入淡出时出现台阶；
- 透明度叠乘（父节点 0.5 × 子节点 0.5）用 float 更自然；
- 颜色主题/渐变计算不需要反复量化。

为什么在 sRGB 空间插值：

- 美术在取色器里选的是 sRGB 值；
- 两个 sRGB 颜色做线性插值，视觉上符合"从 A 渐变到 B"的直觉；
- 如果偷偷转到线性空间插值，中间色会明显偏亮，和设计稿不一致。

这不是说 sRGB 在物理上"正确"，而是说 **UI 的默认行为要和美术工具一致**。
如果某个效果确实需要线性空间，应该在着色器/后端里显式做，而不是改框架的默认约定。

### 十六进制与 8 位转换

```c
lui_color_rgb(0xFF8000u);    // 0xRRGGBB, alpha = 1
lui_color_rgba(0x11223344u); // 0xRRGGBBAA
```

`lui_color_to_rgba8` 的输出：

```c
static uint8_t color_to_u8(float value) {
    if (value <= 0.0f) return 0;
    if (value >= 1.0f) return 255;
    return (uint8_t)(value * 255.0f + 0.5f);
}
```

`+ 0.5f` 是四舍五入，避免 `0.5 * 255 = 127.5` 被截断成 127。
测试验证了 `0xFF8000` → float → `0xFF8000FF` 的无损往返，
以及越界分量（2.0 / -1.0）会被 clamp。

### 直通 alpha 的含义

框架输出的是 `(r, g, b, a)`，其中 rgb 没有乘 alpha。后端在做混合时：

- 如果用标准 `SRC_ALPHA, ONE_MINUS_SRC_ALPHA`，直通 alpha 正好；
- 如果管线要求预乘 alpha，后端在提交前乘，或者在着色器里乘；
- 框架不假设某一种混合模式，因为不同后端的 UI 管线可能不同。

这也是"后端不属于框架"的一部分：颜色语义是数据，混合是渲染策略。

---

## 1.5 测试：怎么证明地基是稳的

测试不依赖任何第三方框架，见 [tests/lui_test.h](../../tests/lui_test.h)。
每个测试是一个 `void(void)` 函数，失败时记录并立即返回：

```c
#define LUI_TEST_CHECK(cond) ...
#define LUI_TEST_CHECK_FLOAT(actual, expected, eps) ...
```

`LUI_TEST_CHECK` 失败会 `return`，所以一个测试函数里后面的检查不会继续跑；
这让失败输出更干净，但也意味着修完第一个错误才能看到下一个。

### arena 测试覆盖了什么

- 初始化后 `used == 0`、`reserved >= 256`；
- 分配 10 字节可写；
- 对 `align = 1,2,4,8,16` 逐一验证返回地址对齐；
- 大块分配触发新 chunk，且旧指针内容仍然正确；
- `alloc_zero` 真的清零；
- `mark` 后分配、`rewind` 后 `used` 恢复，再次分配拿到**同一地址**；
- `reset` 保留第一块 chunk、释放其余 chunk、`reserved` 下降；
- `destroy` 后字段归零。

### math 测试覆盖了什么

- vec2 加减/缩放/插值；
- 半开区间的四个边界；
- 相交/不相交（包括仅边界接触）；
- 交集结果、并集、内缩（四边和分别指定）、`ltrb` 构造、包含关系、空矩形。

### color 测试覆盖了什么

- 十六进制解析；
- float ↔ 8 位往返；
- 越界 clamp；
- 插值；
- `alpha` / `mul_alpha`。

### 构建

```bat
premake5 vs2026
build.bat
build\bin\Debug\liveui_tests.exe
```

`premake5.lua` 定义了三个目标：

- `liveui`：静态库，C11，`/W4`，`/utf-8`；
- `liveui_tests`：控制台测试程序，链接 `liveui`；
- `null_backend`：只打印绘制命令的示例后端（第 2 章）。

生成的是 `.slnx`（VS 2026 的新解决方案格式）；`build.bat` 会自动找 MSBuild。
你也可以直接打开 `build/LiveUI.slnx`。

---

## 1.6 检查点

先别急着写下一章。确认你能回答：

1. 为什么 `lui_free` 需要 `size` 和 `align`？默认分配器明明用不到。
2. 为什么 Arena 不能单独 `free`？如果某个对象需要独立生命周期，应该放哪？
3. `lui_arena_alloc` 为什么对地址取整，而不是对 `used` 取整？
4. 为什么 chunk 头部要加 `align_pad`？去掉它会破坏什么？
5. 半开区间如何避免相邻矩形的命中歧义？
6. 为什么颜色在 sRGB 空间插值？直通 alpha 和后端的预乘 alpha 如何衔接？
7. `LUI_UNUSED` 在 Release 下解决了什么问题？

### 练习

1. **计数分配器**：实现一个 `lui_allocator` 包装默认分配器，记录 `alloc/resize/free`
   的调用次数和字节数；写测试断言 arena 的 `reserved` 与计数一致。
2. **跨 chunk 的 mark/rewind**：构造"分配大块 → mark → 再分配大块 → rewind"，
   断言 `reserved` 下降、`current` 回到 mark 的 chunk、之后还能继续分配。
3. **负内缩**：给 `lui_rect_inset` 传负数，验证矩形向外扩张；补充到 math 测试。
4. **颜色练习**：实现 `lui_color_scale_rgb(color, factor)`（只缩放 rgb，不改 alpha），
   并测试 clamp 行为。

做到这里，地基就够了。下一章我们做 [第 2 章 DrawList 与空后端](02-drawlist.md)：先定义"UI 输出什么"，
再用一个只打印命令的假后端验证它。这样在碰 OpenGL 之前，绘制契约就已经稳定了。
