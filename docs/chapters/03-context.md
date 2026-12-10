# 第 3 章：Context 与帧循环

> 本章代码：[lui_context.h](../../include/lui/lui_context.h)、
> [lui_context.c](../../src/core/lui_context.c)、
> [test_context.c](../../tests/test_context.c)
>
> 上一章固定了"UI 输出什么"：一条扁平的 draw list。这一章给框架装上"心跳"：
> 谁持有 draw list、谁在什么时候清空它、输入怎么进来、临时内存什么时候失效。
> 仍然没有窗口、没有 OpenGL、没有节点树。

## 本章目标

完成本章后，你应该能：

1. 解释为什么需要 `lui_context`，而不是让宿主自己拼 draw list、arena 和输入。
2. 说清 `lui_context_desc` 每个字段的默认值和所有权。
3. 画出 `create → begin_frame → end_frame → destroy` 的生命周期，并指出 reset 发生在哪一步。
4. 解释输入快照为什么按值拷贝，而 `text_utf8` 仍然只是一个借用指针。
5. 解释帧 arena 和 draw list 为什么在 `begin_frame` 重置，而不是 `end_frame`。
6. 说清 `create` 的失败路径、`destroy` 的释放顺序，以及为什么 context 的地址必须稳定。
7. 跑通 5 组测试，并能用统计 allocator 证明"创建/多帧运行/销毁"之后零泄漏。

---

## 0. 先跑起来

在仓库根目录：

```bat
build.bat
build\bin\Debug\liveui_tests.exe
```

测试输出（最后多了一个 `context`）：

```text
[ RUN ] arena
[ OK  ] arena
[ RUN ] math
[ OK  ] math
[ RUN ] color
[ OK  ] color
[ RUN ] drawlist
[ OK  ] drawlist
[ RUN ] context
[ OK  ] context

5 test function(s), 0 failed, 0 check failure(s)
```

`null_backend` 没有变化——它仍然直接构造 draw list，不经过 context：

```text
[null_backend] 6 command(s), clip depth=0
...
```

这很重要：context 不是一个"必须使用"的入口，而是一层可选的运行时封装。
第 6 章之后，paint 会把命令写进 `ctx->draw_list`，示例后端才会改成从 context 取命令。

Release 也应该是 0 警告、0 失败：

```bat
build.bat Release
build\bin\Release\liveui_tests.exe
```

---

## 3.1 为什么需要一个 context

在没有 context 的版本里，宿主可以自己拼：

```c
lui_arena frame_arena;
lui_draw_list draw_list;
lui_input input;

lui_arena_init(&frame_arena, NULL, 4096);
lui_draw_list_init(&draw_list, NULL, viewport);

for (;;) {
    /* 1. 读输入 */
    /* 2. 清空上一帧 */
    lui_arena_reset(&frame_arena);
    lui_draw_list_reset(&draw_list);

    /* 3. 声明 UI、生成命令 */
    /* 4. 提交 draw_list */

    /* 5. 等待下一帧 */
}
```

这看起来也能跑，但有四个问题：

1. **顺序靠约定，而不是靠接口。** 每个宿主都要记得先 reset arena、再 reset
   draw list；漏掉一个就会出现"上一帧的命令还在"或"临时内存越用越多"。
2. **输入的生命周期没有地方表达。** `lui_input` 里以后会放文本指针、指针事件、
   焦点事件；它们必须在某一帧内有效。需要一个明确的"这一帧的输入"对象。
3. **后续状态没有地方挂。** 第 4 章要放节点树，第 5 章要放布局结果，第 11 章
   要放动画状态。如果现在不定义一个句柄，后面只能往全局变量里塞。
4. **失败处理会散落。** context 创建、帧 arena 扩容、draw list 扩容都可能失败；
   统一在一个 allocator 下，才能保证"失败也不泄漏"。

所以 context 的职责很小但很关键：

```text
lui_context
  ├─ allocator      所有长期内存的唯一来源
  ├─ frame_arena    本帧临时内存，begin_frame 整块回收
  ├─ draw_list      本帧命令流，begin_frame 重置，end_frame 后可提交
  ├─ input          本帧输入快照
  ├─ dt             本帧时长（秒）
  ├─ frame_index    已经开始的帧数
  └─ in_frame       当前是否处在 begin/end 之间
```

它**不**负责：窗口创建、鼠标键盘原始事件、GPU 提交、节点树、布局、样式。
这些要么是宿主的职责，要么属于后续章节。

---

## 3.2 生命周期

一帧的完整顺序是固定的：

```text
lui_context_create(&desc)
        │
        ▼
┌────────────────────────────────────────────────────┐
│  lui_begin_frame(ctx, &input, dt)                  │
│    1. 保存 dt 和输入快照                            │
│    2. frame_index += 1                             │
│    3. reset 帧 arena（上一帧临时内存全部失效）      │
│    4. reset draw list（上一帧命令清空）             │
│                                                    │
│  声明 UI（第 4 章起）                               │
│  写命令到 ctx->draw_list                            │
│                                                    │
│  lui_end_frame(ctx)                                │
│    当前只把 in_frame 置 false；后续章节会在这里     │
│    依次做剪枝、布局、paint                          │
└────────────────────────────────────────────────────┘
        │
        ▼
  宿主提交 ctx->draw_list（后端消费）
        │
        ▼
  下一帧再 begin_frame，重复
        │
        ▼
lui_context_destroy(ctx)
```

关键点：

- **第一帧的 `frame_index` 是 1，不是 0。** 创建后是 0，表示"还没有开始任何一帧"。
- **`begin_frame` 是重置点。** 上一帧的 arena 临时内存和 draw list 命令，从这一刻起
  不再有效。宿主必须在这之前提交完上一帧。
- **`end_frame` 不是重置点。** 它结束后，draw list 仍然保留本帧生成的全部命令，
  宿主可以遍历、打印、上传。下一帧的 `begin_frame` 才会清空。
- **`begin` / `end` 必须成对。** 重复 `begin`、或者没 `begin` 就 `end`，Debug 下会
  断言；Release 下直接忽略这次调用，避免把状态弄得更乱。

---

## 3.3 `lui_context_desc` 与创建

创建参数定义在 [lui_context.h](../../include/lui/lui_context.h)：

```c
typedef struct lui_context_desc {
    const lui_allocator* allocator;
    const struct lui_layout_iface* layout;
    const struct lui_style_iface* style;
    const struct lui_font_iface* font;
    lui_rect base_clip;
    size_t frame_arena_size;
} lui_context_desc;
```

| 字段 | 默认值 | 说明 |
| --- | --- | --- |
| `allocator` | `NULL` → 默认分配器 | 上下文、arena chunk、draw list 命令数组都从这里出 |
| `layout` | `NULL` | 第 5 章的默认布局策略；本章只保存指针 |
| `style` | `NULL` | 第 7 章的默认样式解析器；本章只保存指针 |
| `font` | `NULL` | 第 8 章的默认字体接口；本章只保存指针 |
| `base_clip` | `{0,0,0,0}` | 画布/视口矩形；零矩形表示"什么都画不出来" |
| `frame_arena_size` | `0` → 4096 字节 | 帧 arena 第一块 chunk 的容量 |

一个典型用法：

```c
lui_context_desc desc = {0};
desc.allocator = &my_allocator;          /* 可选 */
desc.base_clip = lui_rect_make(0, 0, 1280, 720);
desc.frame_arena_size = 64 * 1024;       /* 可选 */

lui_context* ctx = lui_context_create(&desc);
if (!ctx) {
    /* 上下文或帧 arena 分配失败 */
}
```

`desc` 传 `NULL` 等价于全默认。注意默认的 `base_clip` 是零矩形：
如果你创建后直接画，所有命令都会被裁掉。这不是 bug，而是逼你显式告诉框架
"画布多大"。

### 分配器为什么要拷贝

`lui_context_create` 会把 `desc->allocator` 的值**拷贝**进 context：

```c
const lui_allocator* source =
    (desc && desc->allocator) ? desc->allocator : lui_allocator_default();

lui_context* ctx = lui_alloc(source, sizeof(*ctx), LUI_ALIGNOF(lui_context));
...
ctx->allocator = *source;
```

这样调用者可以传一个栈上的临时 allocator 结构体，context 内有一份副本。
但副本里的 `user` 指针仍然指向调用者的状态，所以那个状态必须活得比 context 久。
这和上一章 draw list 的约定完全一致。

### 为什么 context 的地址必须稳定

创建时，帧 arena 拿的是 `&ctx->allocator`：

```c
if (!lui_arena_init(&ctx->frame_arena, &ctx->allocator,
                    desc ? desc->frame_arena_size : 0)) {
    ...
}
lui_draw_list_init(&ctx->draw_list, &ctx->allocator, ...);
```

`lui_arena` 保存的是分配器指针，不是值拷贝。因此：

- `ctx` 只能堆分配一次，不能 `memcpy` 搬家；
- 不要写 `lui_context ctx2 = *ctx;` 然后继续用 `ctx2`；
- 需要"多个 UI"时，创建多个独立的 context，而不是复制结构体。

draw list 则按上一章的设计保存 allocator 的值拷贝。两者行为不同，但都指向
同一个分配器状态。

### 失败路径

`lui_context_create` 有两个失败点：

1. context 本身分配失败：直接返回 `NULL`，没有东西需要释放。
2. 帧 arena 的第一块 chunk 分配失败：context 已经分配成功，必须还回去：

```c
if (!lui_arena_init(&ctx->frame_arena, &ctx->allocator,
                    desc ? desc->frame_arena_size : 0)) {
    lui_allocator allocator = ctx->allocator;
    lui_free(&allocator, ctx, sizeof(*ctx), LUI_ALIGNOF(lui_context));
    return NULL;
}
```

注意这里先把 allocator 拷到局部变量，再释放 `ctx`。因为 `free` 之后 `ctx` 指向的
内存已经无效，不能再用 `ctx->allocator`。

---

## 3.4 输入快照 `lui_input`

输入结构体是一帧的只读快照：

```c
typedef struct lui_input {
    lui_vec2 mouse_pos;
    lui_vec2 mouse_delta;
    float wheel;

    uint32_t mouse_down;
    uint32_t mouse_pressed;
    uint32_t mouse_released;

    uint32_t keys_down[LUI_KEY_WORD_COUNT];
    uint32_t keys_pressed[LUI_KEY_WORD_COUNT];

    uint32_t modifiers;
    const char* text_utf8;
} lui_input;
```

### 鼠标

`mouse_down` / `mouse_pressed` / `mouse_released` 都是位掩码：

```c
#define LUI_MOUSE_LEFT (1u << 0)
#define LUI_MOUSE_RIGHT (1u << 1)
#define LUI_MOUSE_MIDDLE (1u << 2)
#define LUI_MOUSE_X1 (1u << 3)
#define LUI_MOUSE_X2 (1u << 4)
```

语义：

- `mouse_down`：本帧结束时仍然按住的键；
- `mouse_pressed`：本帧刚按下的键（边沿）；
- `mouse_released`：本帧刚抬起的键（边沿）。

按住和边沿必须分开，否则第 9 章的按钮无法区分"按住"和"这一帧刚点击"。
宿主负责把平台事件整理成这三组位掩码。

### 键盘

键盘用 256 位的位图保存，分成 8 个 `uint32_t`：

```c
input.keys_down[0] = 1u << 3;   /* 键码 3 按住 */
input.keys_pressed[0] = 1u << 5; /* 键码 5 本帧刚按下 */
```

`LUI_KEY_COUNT` 是 256，`LUI_KEY_WORD_COUNT` 是 8。键码的命名空间由宿主决定，
通常直接映射平台虚拟键。框架不解释键码含义，只按位查询。

### 修饰键

```c
#define LUI_MOD_SHIFT (1u << 0)
#define LUI_MOD_CTRL (1u << 1)
#define LUI_MOD_ALT (1u << 2)
#define LUI_MOD_SUPER (1u << 3)
```

`modifiers` 是这些位的组合。第 12 章做 Tab 导航和文本输入时会用到。

### 文本指针是借用的

`text_utf8` 只是 `const char*`。`lui_begin_frame` 拷贝的是**指针**，不是字符串。
所以：

```c
/* 正确：字符串在本帧结束前一直有效 */
static const char* text = "hello";
input.text_utf8 = text;
lui_begin_frame(ctx, &input, dt);

/* 错误：字符串在本帧结束前被释放/覆盖 */
char buffer[32];
read_text(buffer, sizeof(buffer));
input.text_utf8 = buffer;
lui_begin_frame(ctx, &input, dt);
/* ... buffer 离开作用域，但 context 还握着指针 ... */
```

第 8 章做文本输入时，框架会在本帧内消费这个字符串；异步后端如果需要在帧后
继续使用，必须自己复制。现在只要记住：**框架不拥有字符串**。

### 输入为 NULL

`lui_begin_frame(ctx, NULL, dt)` 合法，表示"这一帧没有任何输入"。
context 会把 `input` 整体清零，而不是保留上一帧的输入。测试里用它验证了
"上一帧的鼠标位置不会泄漏到下一帧"。

### dt

`dt` 是秒，不是毫秒。`lui_begin_frame` 会把负值和 NaN 夹到 0：

```c
ctx->dt = (dt >= 0.0f) ? dt : 0.0f;
```

上限不由框架强加，但宿主应该自己 clamp。常见做法是：

```c
if (dt > 0.1f) dt = 0.1f; /* 防止断点/拖窗口后动画跳变 */
```

框架只保证"不因为一个负 dt 把状态算坏"，不替宿主决定最大步长。

---

## 3.5 `begin_frame` 做的四件事

实现很短，但顺序是有意的：

```c
void lui_begin_frame(lui_context* ctx, const lui_input* input, float dt) {
    LUI_ASSERT(ctx != NULL);
    if (!ctx) return;
    LUI_ASSERT(!ctx->in_frame);
    if (ctx->in_frame) return;

    ctx->dt = (dt >= 0.0f) ? dt : 0.0f;

    if (input) {
        ctx->input = *input;
    } else {
        memset(&ctx->input, 0, sizeof(ctx->input));
    }

    ++ctx->frame_index;

    lui_arena_reset(&ctx->frame_arena);
    lui_draw_list_reset(&ctx->draw_list);

    ctx->in_frame = true;
}
```

### 为什么 reset 在 begin，而不是 end

这是本章最重要的设计决定。

如果 `end_frame` 清空 draw list，那么宿主在 `end_frame` 返回后拿到的是一个空列表，
没法提交。命令必须活到"下一帧开始"之前，所以清空只能发生在下一次
`begin_frame`。

同理，帧 arena 里可能有本帧布局产生的临时数组、字形数组。`end_frame` 之后
宿主或调试代码可能还想读它们；等到下一帧开始再整块回收，语义更简单：

```text
begin_frame ──► 本帧有效 ──► end_frame ──► 宿主提交 ──► begin_frame（清空）
```

这也意味着一个硬性契约：**如果你在提交之前又调用了一次 `begin_frame`，
上一帧的命令就丢了。** 框架不会替你检测"还没提交"，因为"提交"是宿主的
概念，框架看不见。

### 为什么先更新 frame_index，再 reset

`frame_index` 表示"已经开始的帧数"。第 1 帧开始后是 1，测试和调试覆盖层
都按这个语义使用。先加一再 reset，不会影响正确性，但读代码时顺序更直观：
"这一帧已经开始，然后准备这一帧的干净状态"。

### `in_frame` 的作用

`in_frame` 是一个很便宜的防呆标志：

- 重复 `begin`：Debug 断言，Release 直接返回；
- 未 `begin` 就 `end`：Debug 断言，Release 直接返回；
- `destroy` 时如果还在帧内：Debug 断言。

它不替代宿主的状态机，但能在开发期尽早暴露"帧函数配对错了"。

### resize 时怎么改 base_clip

第 2 章的 draw list 提供了：

```c
lui_draw_list_set_base_clip(&ctx->draw_list, new_viewport);
```

它要求当前 `clip_depth == 0`。所以在 context 下，推荐在两个时机调用：

- 上一帧 `end_frame` 之后、下一次 `begin_frame` 之前；
- 或者 `begin_frame` 之后、还没有 push 任何 clip 的时候。

不要在 paint 中途改 base clip——那会让已经入队的命令和新的裁剪基准不一致。

---

## 3.6 `end_frame` 现在做什么

当前实现只有一句：

```c
void lui_end_frame(lui_context* ctx) {
    ...
    ctx->in_frame = false;
}
```

这不是偷懒，而是给后续章节留固定插槽。第 4–6 章会把它扩展成：

```text
lui_end_frame(ctx)
  1. 剪枝：移除本帧没有访问的节点（第 4 章）
  2. 布局：measure / arrange（第 5 章）
  3. paint：按绘制顺序生成 draw list 命令（第 6 章）
  4. 收尾：in_frame = false
```

宿主拿到的仍然是同一个 `ctx->draw_list`：

```c
lui_begin_frame(ctx, &input, dt);
/* 声明 UI、paint ... */
lui_end_frame(ctx);

host_submit(&ctx->draw_list); /* 后端遍历命令 */
```

框架不调用 `host_submit`，也不知道后端长什么样。这就是第 2 章"命令流是唯一契约"
在帧循环里的延续。

---

## 3.7 所有权与释放顺序

把本章涉及的内存画出来：

```text
lui_context* ctx
  │
  ├─ ctx->allocator        分配器的值拷贝
  │
  ├─ ctx->frame_arena
  │    └─ chunk ...        每块都通过 ctx->allocator 申请
  │
  └─ ctx->draw_list
       └─ cmds ...         命令数组，通过 draw_list 自己那份 allocator 拷贝申请
```

`lui_context_destroy` 的顺序是：

```c
lui_allocator allocator = ctx->allocator;

lui_draw_list_destroy(&ctx->draw_list);
lui_arena_destroy(&ctx->frame_arena);
lui_free(&allocator, ctx, sizeof(*ctx), LUI_ALIGNOF(lui_context));
```

为什么是这个顺序：

1. **先把 allocator 拷出来。** 最后一步会释放 `ctx` 本身，之后不能再读 `ctx->allocator`。
2. **先销毁 draw list。** 它要释放命令数组，需要 allocator 还活着。
3. **再销毁 arena。** 它要逐块释放 chunk，也需要 allocator。
4. **最后释放 context。** 到这一步，context 内部已经没有任何需要清理的资源。

`lui_context_destroy(NULL)` 是安全的，直接返回。

---

## 3.8 测试覆盖了什么

[test_context.c](../../tests/test_context.c) 里有一个统计分配器：

```c
typedef struct test_allocator {
    int alloc_calls;
    int fail_on_alloc; /* 0 表示不失败；N 表示第 N 次分配时返回 NULL */
    int live_allocs;
    size_t live_bytes;
} test_allocator;
```

它没有替换全局 `malloc`，只是实现了 `lui_allocator` 的三个回调。这样 context
的每一块内存都会经过它，测试可以断言"还剩几次分配、多少字节"。

### 1. `test_create_defaults`

- `lui_context_create(NULL)` 成功；
- `frame_index == 0`、`in_frame == false`；
- `layout/style/font` 都是 `NULL`；
- draw list 为空，`base_clip` 是零矩形；
- 帧 arena 至少有一块 chunk；
- `lui_context_destroy(NULL)` 不崩溃。

### 2. `test_create_custom`

- 传入自定义 allocator、`base_clip`、`frame_arena_size`；
- 创建后恰好有 2 次存活分配：context 本身 + 第一块 arena chunk；
- destroy 后 `live_allocs == 0`、`live_bytes == 0`。

### 3. `test_create_failure`

用 `fail_on_alloc` 注入两种失败：

| 失败点 | 预期 |
| --- | --- |
| 第 1 次分配（context） | 返回 `NULL`，没有任何存活分配 |
| 第 2 次分配（arena chunk） | 返回 `NULL`，context 被回收，没有泄漏 |

这个测试专门覆盖"创建到一半失败"的清理路径。很多 C 库的泄漏都出在这里。

### 4. `test_frame_lifecycle`

连续跑多帧：

- **第 1 帧**：完整输入（鼠标、滚轮、按键、修饰键、文本指针）被逐字段拷贝；
  draw list 从空开始，命令入队后计数为 1；申请 1024 字节临时内存，迫使
  `frame_arena_size = 256` 的 arena 扩容。
- **`end_frame` 后**：`in_frame == false`，但 draw list 仍然有 1 条命令。
- **第 2 帧**：输入传 `NULL`，上一帧的鼠标位置/文本指针被清零；draw list 计数
  回到 0，裁剪恢复为 `base_clip`；帧 arena 的 `used` 回到 0，`reserved` 回到
  初始值（扩容出来的额外 chunk 在 reset 时被释放）。
- **第 3 帧**：再次从空状态开始。
- **负 dt**：第 4 次 begin 传 `-1.0f`，`ctx->dt` 被夹到 0。
- **destroy 后**：统计分配器的 `live_allocs` / `live_bytes` 都归零。

测试输出就是本章开头看到的 5 组测试，`context` 一组包含上述 4 个子测试。

---

## 3.9 检查点

先别急着进入第 4 章。确认你能回答：

1. 为什么 context 不把 allocator 存成指针，而是存值拷贝？
2. 为什么帧 arena 存的是 `&ctx->allocator`，这导致 context 不能怎么用？
3. 如果 `end_frame` 里清空 draw list，宿主会遇到什么问题？
4. 重复调用 `begin_frame` 会发生什么？Debug 和 Release 行为分别是什么？
5. `text_utf8` 的所有权属于谁？如果后端要异步渲染，需要做什么？
6. `base_clip` 默认是零矩形，创建后直接画会发生什么？应该怎么设置？
7. `lui_context_destroy` 为什么要先拷贝 allocator，再依次销毁 draw list、arena、context？

### 练习

1. **帧统计**：写一个循环跑 10 帧，每帧打印 `frame_index`、draw list 命令数、
   `lui_arena_used`、`lui_arena_reserved`。观察第 2 帧开始哪些值归零、哪些保留。
2. **两个 context**：创建两个 context，用不同的 allocator 和不同的 `base_clip`，
   交替 `begin/end`，确认它们互不影响。
3. **resize**：在两次 `begin_frame` 之间调用
   `lui_draw_list_set_base_clip(&ctx->draw_list, new_rect)`，验证新视口外的命令
   被剔除，且 `clip` 恢复成新的 `base_clip`。
4. **失败注入**：让统计分配器在第 4 次分配（draw list 第一次扩容）时返回 `NULL`，
   验证 `lui_draw_rect` 返回 `false`，并且 context 仍然可以正常 `destroy`。
5. **封装一个 helper**：给 context 加一个
   `void lui_context_set_base_clip(lui_context* ctx, lui_rect clip)`，
   内部检查 `in_frame` 和 `clip_depth`，把错误用法挡在 Debug 断言里。

做到这里，"框架有生命周期"就完成了。下一章我们做 **节点树与 ID**：
让 UI 不再是一次性的命令，而是一棵跨帧保留、按 ID 复用的树。
