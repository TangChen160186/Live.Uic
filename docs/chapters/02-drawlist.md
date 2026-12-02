# 第 2 章：DrawList 与空后端

> 本章代码：[lui_draw_list.h](../../include/lui/lui_draw_list.h)、
> [lui_draw_list.c](../../src/core/lui_draw_list.c)、
> [test_drawlist.c](../../tests/test_drawlist.c)、
> [null_backend/main.c](../../examples/null_backend/main.c)
>
> 上一章我们解决了"内存和几何用什么"。这一章解决"UI 到底输出什么"。
> 仍然没有窗口、没有 OpenGL、没有真实字体。我们先把**框架与后端之间唯一的契约**
> 固定下来，再用一个只打印命令的假后端证明它真的够用。

## 本章目标

完成本章后，你应该能：

1. 解释为什么框架不定义一个 `lui_renderer` 接口，而是输出一条命令流。
2. 说清 `lui_draw_cmd` 每个字段属于哪种命令、哪些字段是值、哪些是外部负载。
3. 独立管理一个 `lui_draw_list` 的生命周期：初始化、扩容、重置、销毁。
4. 解释为什么命令数组不属于 frame arena，而字形数组通常属于。
5. 用裁剪栈表达嵌套裁剪，并说明为什么空裁剪也要成功 push。
6. 读懂 `null_backend` 的 6 行输出，并指出哪条命令被裁掉了、为什么。
7. 跑通 4 个测试函数，能自己加一个只依赖 draw list 的后端统计器。

---

## 0. 先跑起来

在仓库根目录：

```bat
premake5 vs2026
build.bat
build\bin\Debug\liveui_tests.exe
build\bin\Debug\null_backend.exe
```

测试输出（注意最后多了一个 `drawlist`）：

```text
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

空后端输出：

```text
[null_backend] 6 command(s), clip depth=0
#0 RECT   rect=(0,0 320x200) clip=(0,0 320x200) color=(0.08,0.10,0.13,1.00) radius=0.0 border=0.0
#1 RECT   rect=(16,16 288x80) clip=(0,0 320x200) color=(0.14,0.17,0.23,1.00) radius=8.0 border=1.0
#2 RECT   rect=(24,24 120x32) clip=(16,16 288x80) color=(0.31,0.55,1.00,1.00) radius=0.0 border=0.0
#3 TEXT   rect=(24,64 16x8) clip=(0,0 320x200) color=(0.91,0.93,0.97,1.00) texture=3 glyphs=2
#4 IMAGE  rect=(280,24 16x16) clip=(0,0 320x200) color=(1.00,1.00,1.00,1.00) texture=7 uv=(0.5,0.5 0.25x0.25)
#5 CUSTOM rect=(24,120 120x24) clip=(0,0 320x200) color=(1.00,1.00,1.00,1.00) id=100 bytes=4
```

这不是"渲染结果"，只是一份命令清单。但它已经包含了后端画出一帧 UI 所需的全部信息。
本章剩下的部分，就是解释这份清单为什么长这样。

---

## 2.1 为什么是命令流，而不是后端接口

一个很自然的做法是让框架定义：

```c
/* 反例：不要这样做 */
typedef struct lui_renderer {
    void (*create_texture)(...);
    void (*bind_pipeline)(...);
    void (*draw_indexed)(...);
} lui_renderer;
```

然后把 OpenGL/D3D/Vulkan 各实现一遍。这个设计看起来"可移植"，实际有三个问题：

1. **框架被迫拥有渲染资源。** 纹理什么时候创建、什么时候销毁、用哪条队列上传，
   这些是引擎 RHI 的职责。UI 框架插一脚，就会和引擎的资源系统打架。
2. **接口会不断膨胀。** 今天画矩形，明天要圆角、边框、阴影、九宫格、自定义网格；
   每加一种效果，后端 vtable 就要加函数，所有后端一起改。
3. **不好测试。** 没有 GPU 的 CI 机器跑不了后端，绘制逻辑就被绑死在窗口环境里。

所以我们选择**命令流**：

```text
UI 代码（paint）
      │  追加命令
      ▼
lui_draw_list  ──────►  宿主后端（OpenGL / D3D12 / Vulkan / 终端 / 测试）
      │                        │
      │                        └─ 自己决定怎么批处理、怎么建纹理
      └─ 只是数据，可以被遍历、统计、序列化、丢弃
```

框架只回答"要画什么"：

- 一个矩形，在哪个位置、多大、什么颜色、圆角多少、边框多宽；
- 一段文字，由哪些字形四边形组成，用哪张图集；
- 一张图片，目标矩形和纹理 UV 是多少；
- 一条自定义命令，ID 和负载是什么。

框架**不回答**"怎么画"：不创建 GL 纹理、不编译 shader、不调用 `glDraw*`。
这正是你在需求里强调的：OpenGL 后端属于示例，不属于 UI 框架。

> 命令流还有一个好处：它是 POD 数据。测试可以直接断言命令数量、顺序和字段，
> 不需要窗口；未来做录制/回放、调试覆盖层、性能统计也都从这份数据开始。

---

## 2.2 一条命令长什么样

打开 [lui_draw_list.h](../../include/lui/lui_draw_list.h)，先看数据类型。
为了本章能独立阅读，下面把关键部分摘出来：

```c
typedef uint64_t lui_texture_id;
#define LUI_TEXTURE_NONE ((lui_texture_id)0)

typedef enum lui_draw_kind {
    LUI_DRAW_RECT = 0,
    LUI_DRAW_TEXT,
    LUI_DRAW_IMAGE,
    LUI_DRAW_CUSTOM
} lui_draw_kind;

typedef struct lui_glyph {
    lui_rect rect;   /* 目标矩形 */
    lui_rect uv;     /* 图集中的 0..1 UV */
} lui_glyph;

typedef struct lui_draw_cmd {
    uint32_t kind;
    uint32_t flags;

    lui_rect rect;
    lui_rect clip;
    lui_rect uv;

    lui_color color;
    float radius;
    float border_width;
    lui_color border_color;

    lui_texture_id texture;
    const void* data;
    uint32_t count;
    uint32_t custom_id;
} lui_draw_cmd;
```

### 纹理只是一个句柄

`lui_texture_id` 是 `uint64_t`，不是 `GLuint`，也不是 `ID3D12Resource*`。
框架不知道它代表什么，只负责原样传递：

- `0`（`LUI_TEXTURE_NONE`）表示"没有纹理"；
- 其他值由后端解释，可以是数组下标、指针值、句柄表索引，随便；
- 创建、上传、销毁纹理的代码全部在宿主/后端，不在 `liveui` 库里。

这就是"后端解耦"最具体的一步：**公共头文件里没有任何图形 API 类型。**

### 一个结构体装下四种命令

`kind` 决定哪些字段有意义，其余字段为零。按 x64 上的布局，一条命令是固定大小
（本章不依赖具体字节数；第 15 章再讨论压缩）。字段分工如下：

| 字段 | RECT | TEXT | IMAGE | CUSTOM |
| --- | --- | --- | --- | --- |
| `rect` / `clip` | 有 | 有 | 有 | 有 |
| `color` | 填充色 | 文字颜色 | tint | tint |
| `radius` / `border_*` | 有 | 0 | 0 | 0 |
| `uv` | 0 | 0 | 有 | 0 |
| `texture` | 0 | 图集 | 图像纹理 | 0 |
| `data` / `count` | 0 | 字形数组 / 数量 | 0 | 负载 / 字节数 |
| `custom_id` | 0 | 0 | 0 | 有 |

为什么不改用 `union`？因为现在最重要的是**后端遍历简单**：一个固定结构体、
一个 `switch`，不用先读 kind 再算偏移。多占一点内存，换来接口清晰和调试方便，
在框架还没成型时是划算的。等第 15 章有真实压力数据，再决定要不要拆。

`flags` 目前恒为 0，保留给未来（例如"这条命令不参与批处理""需要 sRGB 转换"）。
公共结构体里预留字段比以后改 ABI 便宜。

> `lui_draw_kind` 的数值也是后端契约的一部分。新增类型请追加到末尾，
> 不要插在中间改变已有值。

---

## 2.3 命令数组归谁管

`lui_draw_list` 本身就是一个小容器：

```c
typedef struct lui_draw_list {
    lui_allocator allocator;
    lui_draw_cmd* cmds;
    uint32_t count;
    uint32_t capacity;

    lui_rect base_clip;
    lui_rect clip;
    uint32_t clip_depth;
    lui_rect clip_stack[LUI_DRAW_CLIP_STACK_MAX];
} lui_draw_list;
```

### 为什么 allocator 是值，不是指针

`lui_draw_list_init` 会把传入的 allocator **拷贝**进结构体：

```c
list->allocator = allocator ? *allocator : *lui_allocator_default();
```

这样调用者可以传一个栈上的临时 allocator：

```c
lui_allocator counting = make_counting_allocator();
lui_draw_list_init(&list, &counting, viewport);
/* counting 这个结构体本身可以离开作用域，list 里有一份副本 */
```

注意：拷贝的是**函数指针和 `user` 指针**。`user` 指向的上下文仍然必须活得比 list 久，
这是所有 C 回调接口的共同约定。

### 生命周期

```c
lui_draw_list list;
lui_draw_list_init(&list, NULL, lui_rect_make(0, 0, 320, 200));

/* ... 每帧：reset，追加命令，交给后端 ... */

lui_draw_list_destroy(&list);
```

- `init`：清零、复制 allocator、设置 `base_clip` 和当前 `clip`。
  此时 `cmds == NULL`、`capacity == 0`，**第一次真正追加命令时才分配**。
- `reset`：把 `count` 置 0，`clip_depth` 置 0，`clip` 恢复成 `base_clip`；
  **不释放命令数组**。下一帧复用同一块内存。
- `destroy`：按 `capacity * sizeof(lui_draw_cmd)` 和结构体对齐释放数组，然后整体清零。

### 扩容：第一次 64 条，之后翻倍

`lui_draw_list_reserve` 的逻辑可以概括为：

```c
if (capacity <= list->capacity) return true;

uint32_t new_capacity = list->capacity ? list->capacity : 64;
while (new_capacity < capacity) {
    if (new_capacity > UINT32_MAX / 2u) { new_capacity = capacity; break; }
    new_capacity *= 2u;
}

void* cmds = lui_resize(&list->allocator, list->cmds,
                        old_bytes, new_bytes, LUI_ALIGNOF(lui_draw_cmd));
if (!cmds) return false;

list->cmds = cmds;
list->capacity = new_capacity;
return true;
```

这里有几个容易踩的点：

1. **扩容后 `cmds` 可能搬家。** 不要跨 `lui_draw_*` 调用保存 `lui_draw_cmd*`。
   正确做法是先把所有命令追加完，再统一遍历 `list.cmds[i]`。
2. **`lui_resize` 失败时原数组还在。** 实现只在成功后更新 `cmds` 和 `capacity`，
   所以容量保证不会出现"指针换了但旧数据丢了"的半状态。
3. **增长按需翻倍，不按 `count + 1` 精确申请。** 避免每追加一条就 realloc 一次。
4. **初始 64 是经验值。** 一个简单面板通常几十条命令；第 15 章可以按场景预热容量。

### 命令数组为什么不属于 frame arena

上一章说 frame arena 适合"整块申请、整块释放"的帧内数据。命令数组看起来也符合，
但我们仍然让它归 draw list 自己管，原因是：

- 命令数组需要**跨帧保留容量**。每帧重新从 arena 分配，会把"复用"变成"每帧重置"，
  虽然有 arena 很快，但仍然多一次指针运算和潜在的新 chunk。
- draw list 可能在 `reset` 和下一次提交之间被宿主持有；它的数组地址应该稳定，
  而不是依赖 arena 当前 chunk。
- 未来做多帧录制/回放时，命令数组的所有权清晰，不与 frame arena 的生命周期纠缠。

与之相对，**字形数组、自定义负载**通常是 frame arena 的：

```text
draw list：命令数组（长期，按需扩容）
frame arena：glyph[]、临时字符串、布局临时数组（每帧整块回收）
```

所以 `data` 是 `const void*`：draw list 只借用，不拥有。谁申请、谁保证它活到后端消费完。

---

## 2.4 入队：先剔除，再追加

四种 `lui_draw_*` 最终都走同一个内部函数。它的职责很明确：

```c
static lui_draw_cmd* push_cmd(lui_draw_list* list, uint32_t kind,
                              lui_rect rect) {
    if (lui_rect_is_empty(rect) || lui_rect_is_empty(list->clip)) {
        return NULL;
    }
    if (!lui_rect_intersects(rect, list->clip)) {
        return NULL;
    }

    if (list->count == UINT32_MAX) return NULL;
    if (!lui_draw_list_reserve(list, list->count + 1u)) return NULL;

    lui_draw_cmd* cmd = &list->cmds[list->count++];
    memset(cmd, 0, sizeof(*cmd));
    cmd->kind = kind;
    cmd->rect = rect;
    cmd->clip = list->clip;
    return cmd;
}
```

### 三层剔除

1. **空矩形**：`w <= 0` 或 `h <= 0`。半开区间下它不覆盖任何像素，没有绘制的必要。
2. **空裁剪**：当前裁剪已经是空矩形，后面的命令全部不可见。直接拒绝，不用等到后端。
3. **不相交**：`rect` 与 `clip` 没有交集。这里用包围盒做粗剔除；
   圆角、边框、抗锯齿可能让实际可见区域略大，所以第 7 章做样式时还要重新审视
   这个保守程度。

### 为什么命令里的 `clip` 不是 `rect ∩ clip`

假设一个按钮的矩形是 `(10,10 100x30)`，当前裁剪是 `(50,0 200x200)`。
如果命令里存交集 `(50,10 60x30)`，后端会把按钮的左边框和左边圆角一起裁掉，
看起来像被"切了一刀"。

所以命令里存**当前裁剪的完整矩形** `(50,0 200x200)`，由后端设置 scissor，
让 GPU 去做真正的像素级裁剪。这样：

- 边框、圆角、阴影可以画到 `rect` 外面一点，仍然被正确的 scissor 裁掉；
- 后端不需要知道"这个命令的几何边界"，只需要按 `cmd.clip` 设裁剪；
- 粗剔除仍然用 `rect` 与 `clip` 的相交，保证不可见命令不进入数组。

代价是每条命令多存一个矩形。用 16 字节换"边框不被提前切"和"后端逻辑简单"，
在现阶段很划算。

### 返回值怎么理解

所有入队函数返回 `bool`：

- `false`：矩形为空、完全被裁剪、参数非法（如 text 的 `count == 0`）或分配失败；
- `true`：命令已经追加。

"被裁剪"不是错误，所以调用者通常可以忽略返回值。只有需要区分"没画"和"内存不足"时，
才需要更细的错误码——那是第 15 章的事。现在保持接口简单。

---

## 2.5 裁剪栈：嵌套裁剪怎么表达

每个 draw list 有一个 `base_clip`（画布/视口）和当前 `clip`。
嵌套 UI 需要"在面板里再裁剪"：

```c
lui_draw_list_push_clip(&list, panel_rect);   /* clip = base ∩ panel */
lui_draw_rect(...);                            /* 使用 panel 裁剪 */
lui_draw_list_push_clip(&list, row_rect);     /* clip = panel ∩ row */
lui_draw_rect(...);                            /* 使用 panel ∩ row */
lui_draw_list_pop_clip(&list);                 /* 回到 panel */
lui_draw_list_pop_clip(&list);                 /* 回到 base */
```

实现只做两件事：求交、压栈。

```c
bool lui_draw_list_push_clip(lui_draw_list* list, lui_rect clip) {
    if (list->clip_depth >= LUI_DRAW_CLIP_STACK_MAX) {
        return false;
    }

    lui_rect next;
    if (!lui_rect_intersect(list->clip, clip, &next)) {
        next = lui_rect_make(0, 0, 0, 0);
    }

    list->clip_stack[list->clip_depth++] = next;
    list->clip = next;
    return true;
}
```

### 两个反直觉但重要的决定

**1. 空交集也返回 `true`，也压栈。**

如果 `panel ∩ row` 是空，接下来的命令当然都不可见，但调用者仍然可以写：

```c
if (lui_draw_list_push_clip(&list, row)) {
    draw_row_contents();
    lui_draw_list_pop_clip(&list);
}
```

如果空交集返回 `false`，调用者就必须区分"栈满"和"裁剪为空"，否则会少 pop 一次，
把整个裁剪栈弄乱。让"成功 push"只表示"栈操作成功"，空裁剪是合法的裁剪状态，
调用者就能无条件成对调用。

**2. 栈满时返回 `false`，并且不改变任何状态。**

调用者只有在 `push` 返回 `true` 时才应该 `pop`：

```c
if (!lui_draw_list_push_clip(&list, r)) {
    /* 栈满：跳过这段内容，不要 pop */
} else {
    draw_contents();
    lui_draw_list_pop_clip(&list);
}
```

`LUI_DRAW_CLIP_STACK_MAX` 是 32。真实 UI 很少嵌套超过十几层；如果真到了 32 层，
更可能是布局/裁剪逻辑写错了，而不是需要更大的栈。

### 为什么后端不需要裁剪栈

每条命令已经带了自己的 `clip`。后端遍历时：

```c
for (每个 cmd) {
    set_scissor(cmd->clip);
    draw(cmd);
}
```

不需要在遍历时维护 push/pop 状态机。代价是命令里多一个矩形；
好处是后端可以乱序、批处理、把命令分发给多个线程，而不依赖"上一条命令的裁剪"。
这是典型的"用一点带宽换无状态消费"。

### `base_clip` 什么时候改

窗口 resize、画布尺寸变化时，可以在**新一帧开始前**调用：

```c
lui_draw_list_set_base_clip(&list, new_viewport);
```

它只允许在 `clip_depth == 0` 时调用（Debug 断言）。如果当前还有未弹出的裁剪，
说明上一帧的 push/pop 不配对，改 `base_clip` 只会把错误藏得更深。

---

## 2.6 四种命令，四种负载

### RECT：矩形、圆角、边框

```c
bool lui_draw_rect_ex(lui_draw_list* list, lui_rect rect, lui_color color,
                      float radius, float border_width,
                      lui_color border_color);

static inline bool lui_draw_rect(lui_draw_list* list, lui_rect rect,
                                 lui_color color) {
    return lui_draw_rect_ex(list, rect, color, 0.0f, 0.0f,
                            lui_color_transparent());
}
```

- `radius` 和 `border_width` 在实现里用 `LUI_MAX(x, 0.0f)` 夹紧，负数按 0 处理；
- 边框画在矩形内侧还是外侧，由后端决定；框架只给"宽度 + 颜色"；
- 简写 `lui_draw_rect` 就是"直角、无边框"，覆盖大多数背景块。

### TEXT：已经排好版的字形

```c
bool lui_draw_text(lui_draw_list* list, lui_rect rect, lui_color color,
                   lui_texture_id texture, const lui_glyph* glyphs,
                   uint32_t count);
```

这一章**不做排版**，只定义数据：

- `rect` 是整段文字的包围盒，方便后端做整体剔除/调试；
- `glyphs` 是 `count` 个已经定位好的四边形，每个有目标 `rect` 和图集 `uv`；
- `texture` 是字形图集；`0` 表示没有纹理（例如调试用的纯色块字形）；
- `count == 0` 或 `glyphs == NULL` 时直接返回 `false`；
- `glyphs` 指向的内存必须在后端消费完之前有效。示例里它来自 `main` 的栈数组；
  接入 frame arena 后，它会在本帧结束时统一回收。

真正的字体接口、UTF-8 解码、换行和对齐在第 8 章。现在先把"文字最终长什么样"
这件事固定下来：**文字不是字符串，而是一组字形四边形 + 纹理句柄**。

### IMAGE：纹理子矩形

```c
bool lui_draw_image(lui_draw_list* list, lui_rect rect,
                    lui_texture_id texture, lui_rect uv, lui_color tint);
```

- `rect` 是目标位置和尺寸；
- `uv` 是归一化的纹理子矩形，例如图集里的一格 `(0.5, 0.5, 0.25, 0.25)`；
- `tint` 会与纹理颜色相乘；具体是顶点色还是 shader uniform，由后端决定；
- 框架不关心纹理的过滤、wrap、sRGB 格式。

### CUSTOM：留给后端的扩展口

```c
bool lui_draw_custom(lui_draw_list* list, lui_rect rect, uint32_t custom_id,
                     const void* data, uint32_t payload_size,
                     lui_color tint);
```

- `custom_id` 的命名空间由使用者和后端约定，例如 `100 = 画一条折线`；
- `data` 是可选负载，`payload_size` 是字节数；`data` 可以为 `NULL`；
- 后端遇到不认识的 `custom_id` 应该跳过，而不是崩溃；
- 这里刻意用"ID + 字节负载"，而不是函数指针：命令流保持 POD，可复制、可序列化，
  也不会把任意代码执行藏进绘制数据里。

有了它，使用者画自定义网格、调试图形、特殊装饰时，不需要改 `liveui` 的源码。
这也是第 14 章"自定义扩展"的伏笔。

---

## 2.7 写一个只用 draw list 的后端

[examples/null_backend/main.c](../../examples/null_backend/main.c) 只做三件事：

1. 构造一个 320x200 的 draw list；
2. 追加背景、面板、面板内矩形、文字、图片、自定义命令；
3. 遍历命令并打印。

核心循环非常短：

```c
printf("[null_backend] %u command(s), clip depth=%u\n",
       list.count, list.clip_depth);
for (uint32_t i = 0; i < list.count; ++i) {
    print_command(&list.cmds[i], i);
}
```

`print_command` 只读 `lui_draw_cmd`，没有任何 OpenGL 头文件、没有窗口、没有字体文件。
这就是"后端只是消费者"的最小证明。

### 场景里发生了什么

- `#0`：整个视口的背景矩形；
- `#1`：面板，带 8 像素圆角和 1 像素边框；
- 面板裁剪内：
  - `#2`：蓝色矩形，裁剪是面板矩形 `(16,16 288x80)`；
  - 一个位于 `x = 400` 的红色矩形被剔除，**根本没有进入命令数组**；
- `#3`：文字，`clip` 是 base（它在 pop 之后追加），带两个假字形；
- `#4`：图片，`uv = (0.5,0.5 0.25x0.25)`，纹理句柄 `7`；
- `#5`：自定义命令，`id = 100`，负载 4 字节（示例里是一个 `int`）。

最后的 `clip depth=0` 说明 push/pop 成对，没有泄漏裁剪状态。

### 为什么这很重要

在碰 OpenGL 之前，我们已经可以：

- 用纯 C 断言命令顺序和字段；
- 在 CI 上跑"绘制"逻辑，不需要 GPU；
- 用终端日志调试布局和裁剪；
- 换一个后端时，只改"命令 → draw call"的翻译层，不改 UI 代码。

第 13 章的 OpenGL 后端会读取**同一份** `lui_draw_list`。这就是解耦的验收标准。

---

## 2.8 测试覆盖了什么

[test_drawlist.c](../../tests/test_drawlist.c) 有 6 个子测试，统一由 `lui_test_drawlist` 调用：

1. `test_init_and_rect`
   - 初始化后 `count == 0`、`capacity == 0`、`clip == base_clip`；
   - 追加 rect 后字段、颜色、圆角、边框正确；
   - 空矩形被拒绝；
   - 完全在 base clip 外的矩形被拒绝。
2. `test_text_image_custom`
   - TEXT 的 `data`/`count`/`texture`；
   - IMAGE 的 `uv`/`texture`/`tint`；
   - CUSTOM 的 `custom_id`/`count`/负载指针，以及空负载；
   - `count == 0` 或 `glyphs == NULL` 不产生 TEXT 命令。
3. `test_clip_stack`
   - 两层裁剪求交；
   - 命令里的 `clip` 是当前裁剪，而不是 `rect ∩ clip`；
   - pop 后恢复上一层，最后恢复 `base_clip`。
4. `test_empty_clip`
   - 空交集仍然 push 成功；
   - 此时所有命令都被拒绝；
   - pop 后恢复正常。
5. `test_clip_overflow`
   - 压满 32 层；
   - 第 33 次 push 返回 `false`；
   - 之前的裁剪状态没有被破坏。
6. `test_capacity_and_reset`
   - 追加 300 条命令触发多次扩容；
   - 首尾命令内容仍然正确（证明扩容保留了旧数据）；
   - `reset` 后 `count == 0`，但 `capacity` 保留；
   - `set_base_clip` 生效，新的 base clip 外的矩形被拒绝。

测试数量从 3 个变成 4 个：

```text
4 test function(s), 0 failed, 0 check failure(s)
```

构建命令不变：

```bat
build.bat
build\bin\Debug\liveui_tests.exe
build\bin\Debug\null_backend.exe
```

Release 也应该是 0 警告：

```bat
build.bat Release
build\bin\Release\liveui_tests.exe
```

---

## 2.9 检查点

先别急着进入第 3 章。确认你能回答：

1. 为什么框架不提供 `lui_renderer` 的 `create_texture` / `bind_pipeline`？
2. 命令里的 `clip` 为什么不是 `rect ∩ clip`？如果存交集，边框会怎样？
3. 命令数组为什么由 draw list 自己扩容，而不是每帧从 frame arena 分配？
4. `lui_draw_list_reserve` 成功后，之前保存的 `lui_draw_cmd*` 为什么可能失效？
5. 为什么 `push_clip` 在交集为空时仍然返回 `true`？调用者应该怎么写才安全？
6. TEXT 命令的 `glyphs` 内存由谁负责？如果后端异步渲染，需要做什么？
7. `lui_draw_custom` 为什么用 `custom_id + 字节负载`，而不是函数指针？

### 练习

1. **统计后端**：写一个只遍历命令、按 kind 统计数量和总面积的程序，不打印每条命令。
   它应该只 `#include "lui/lui_draw_list.h"`。
2. **失败注入**：实现一个 allocator，在第 N 次 `resize` 时返回 `NULL`；
   验证 `lui_draw_rect` 返回 `false`，且 draw list 仍然可以 `destroy`。
3. **裁剪边界**：构造两个只在边界接触的矩形（例如 `(0,0 10x10)` 和 `(10,0 10x10)`），
   验证它们没有交集（只接触边界不算相交）；再验证 `push_clip` 的空交集行为。
4. **自定义命令**：给 `null_backend` 加一个 `custom_id = 200` 的命令，
   负载是一个 `lui_rect` 数组；只打印"收到 200，包含 N 个矩形"。
5. **容量预热**：在场景开始前调用 `lui_draw_list_reserve(&list, 128)`，
   打印 `capacity`，确认后续 6 条命令没有再触发扩容。

做到这里，"UI 输出什么"就固定了。下一章我们做 **Context 与帧循环**：
把 allocator、frame arena、draw list、输入快照和 `begin_frame` / `end_frame`
组装起来，让这套命令流真正按帧运行——但仍然不创建窗口。
