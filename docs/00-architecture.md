# Live.UI 架构设计

> 这份文档是后续所有章节的"地图"。它描述**稳定的约定**，而不是最终 API。
> 具体函数名会随着章节演进；但分层、数据流、所有权和扩展点应尽量保持不变。

## 1. 目标与非目标

### 目标

1. 用 C11 提供一套可嵌入游戏引擎的 UI 基础设施。
2. 采用"保留布局 + 立即绘制"：
   - 每帧用普通 C 代码声明/更新界面；
   - 节点树、布局结果、动画状态跨帧保留；
   - 绘制命令每帧重新生成。
3. 核心、布局、样式、动画、文本、绘制命令流相互解耦，使用者可以替换任意一层。
4. 不依赖任何图形 API。OpenGL 示例只是 `lui_draw_list` 的一个消费者。
5. 每个模块都能在没有窗口、没有 GPU 的情况下做单元测试。

### 非目标

- 软光栅化、GPU 抽象层、着色器管理。
- 窗口创建、输入设备轮询、剪贴板、IME 的完整实现（由宿主提供原始数据）。
- 完整的 HTML/CSS 语义、复杂文本排版（bidi、复杂字形组合）。
- 多线程 UI。UI 阶段单线程；跨线程提交由使用者负责。
- 开箱即用的完整控件库。控件是核心之上的可替换层。

## 2. 分层

```
┌────────────────────────────────────────────────────────────┐
│ 宿主 / 游戏引擎                                             │
│   窗口、输入、GPU、资源                                      │
└───────────────┬────────────────────────────────────────────┘
                │ 原始输入、dt、纹理句柄
┌───────────────▼────────────────────────────────────────────┐
│ 控件层 widgets                                              │
│   panel / label / button / slider / scroll ...              │
│   只依赖：节点、布局、样式、绘制命令                          │
├────────────────────────────────────────────────────────────┤
│ 表现层 paint                                                │
│   遍历节点树，把节点状态翻译成 lui_draw_list                 │
├────────────────────────────────────────────────────────────┤
│ 求解层 solve                                                │
│   动画推进 → 剪枝 → 布局 measure/arrange                     │
├────────────────────────────────────────────────────────────┤
│ 保留层 tree                                                 │
│   lui_node、父子关系、稳定 ID、每帧访问标记                   │
├────────────────────────────────────────────────────────────┤
│ 核心层 core                                                 │
│   types / alloc / arena / math / color / draw_list           │
└────────────────────────────────────────────────────────────┘

可替换策略（vtable / 函数指针）：
  lui_allocator      内存
  lui_layout_iface   布局算法
  lui_style_iface    样式解析
  lui_motion_iface   动画曲线
  lui_font_iface     字体度量与字形
  paint 回调         每个控件自己的绘制
  custom draw command 使用者自己的绘制命令
```

**依赖方向只能向下。** 核心层不知道节点；布局层不知道颜色；绘制命令不知道 OpenGL。
控件层可以依赖下面所有层，但下层不能反向依赖控件。

## 3. 帧流水线

宿主每帧做四件事：

```c
lui_input input = host_poll_input();

lui_begin_frame(ctx, &input, dt);   // 1. 准备帧：重置帧内存、命中测试、推进动画
app_build_ui(ctx);                  // 2. 声明：普通 C 代码，按 ID 更新/创建节点
lui_end_frame(ctx);                 // 3. 求解 + 绘制：剪枝、布局、生成 draw list
host_submit(&ctx->draw_list);       // 4. 提交：后端消费命令，画到屏幕上
```

### 3.0 输入与命中

- 输入在 `lui_begin_frame` 里处理，此时当前帧还没有声明，因此使用**上一帧**的
  `world_rect` 做命中测试。
- 新节点第一帧没有历史矩形，因此第一帧不参与命中；这是可接受的，因为用户
  至少要先看到它才能点它。
- hover / active / focus 按 ID 保存在节点上，跨帧稳定。
- 动画随后推进；也就是说，本帧输入命中的是用户"上一帧看到的"几何，而不是
  动画刚开始移动后的几何。这避免了"边布局边命中"的循环依赖。

### 3.1 Declare（声明）

- 每个控件调用 `lui_node_begin(...)` 拿到节点，写属性，调用 `lui_node_end(...)`。
- 节点按 `lui_id` 在当前树中查找：
  - 找到：复用，更新属性，标记"本帧已访问"；
  - 没找到：创建并挂到父节点下。
- 帧末仍未被访问的节点被剪枝（连同子树）。
- 这就是"立即绘制"的写法：没有 `button_create` / `button_destroy`，只有每帧的声明。

### 3.2 Solve（求解）

顺序固定：

1. **剪枝**：移除本帧未访问的节点；释放其内存或放回池。
2. **布局**：
   - 后序 `measure`：子节点先算出期望尺寸，父节点再决定自己的期望尺寸；
   - 前序 `arrange`：父节点拿到最终矩形，给每个子节点分配最终矩形；
   - 结果写入 `node->rect`（父坐标）和 `node->world_rect`（屏幕坐标）。
3. **更新绘制状态**：把 `world_rect`、裁剪区域、透明度等准备给 paint。

> 为什么动画在布局之前？因为动画可能改变宽高/边距，布局必须看到动画后的值。
> 动画在 `begin_frame` 中、命中测试之后推进；布局在 `end_frame` 中做。两者之间
> 隔着整个声明阶段，所以声明时写入的尺寸是动画后的值。

### 3.3 Paint（绘制）

- 先序遍历节点树，调用每个节点的 `paint` 回调。
- 回调只调用 `lui_draw_rect` / `lui_draw_text` / `lui_draw_image` 等辅助函数，把命令追加到 `ctx->draw_list`。
- 遍历时维护当前裁剪矩形；每条命令都记录自己的 `clip`，后端不需要维护裁剪栈。
- 绘制顺序 = 命令数组顺序 = 屏幕叠放顺序。

### 3.4 Submit（提交）

- 框架不调用任何图形 API。
- 宿主把 `lui_draw_list` 交给自己的后端；后端遍历命令并翻译成 draw call。
- 命令里的纹理是**不透明句柄**（`lui_texture_id`），由宿主在后端侧映射到真实资源。

## 4. 保留树与 ID

### 4.1 节点

```c
typedef struct lui_node lui_node;

struct lui_node {
    lui_id id;
    lui_node* parent;
    lui_node* first_child;
    lui_node* last_child;
    lui_node* next_sibling;
    lui_node* prev_sibling;

    uint32_t flags;          /* 本帧访问、可见、可交互、可聚焦... */
    lui_rect rect;           /* 父坐标 */
    lui_rect world_rect;     /* 屏幕坐标，上一帧结果 */

    lui_layout layout;       /* 布局策略 + 参数 */
    lui_style style;         /* 本帧解析后的样式 */
    lui_paint_fn paint;      /* 控件绘制回调 */
    void* user;              /* 控件自己的数据 */
};
```

- 控件结构体把 `lui_node base` 放在**第一个成员**，从而可以安全地在 `lui_node*` 和控件指针之间转换。这是 C 里最常用的"继承"手法。
- 节点内存不放在帧 arena：节点有独立生命周期，剪枝时需要单独释放。使用 `lui_allocator` 分配；后续可以加节点池减少碎片。
- 帧内的指针稳定：节点一旦创建，在本帧内不会因为其他节点插入而移动。

### 4.2 ID

`lui_id` 是 32 位整数，`0` 表示无效。

```c
lui_id lui_id_from_string(const char* s);                 /* FNV-1a */
lui_id lui_id_child(lui_id parent, const char* key);      /* 组合哈希 */
```

推荐规则：

- 静态控件用**显式 key**：`"ok_button"`、`"volume_slider"`。
- 列表项用**稳定业务 key**：`"item/42"`，不要用数组下标，否则插入/删除会让动画和焦点错位。
- 同一父节点下重复的 key 由框架追加序号；但重复 key 通常意味着设计问题，应尽量避免。
- ID 只用于匹配，不用于显示；哈希碰撞概率极低，但框架不承诺密码学安全。

### 4.3 剪枝

- 每个节点有一个"本帧已访问"标记。
- `lui_end_frame` 递归遍历：未访问的节点从父链表摘除，释放子树。
- 删除是延迟的：声明阶段拿到的节点指针在本帧内始终有效，即使它马上要被剪掉。
- 不允许在 `paint` 回调里增删节点；paint 阶段只读。

## 5. 布局

### 5.1 两阶段

```c
typedef struct lui_layout_iface {
    const char* name;

    /* 自底向上：给定可用空间，返回期望尺寸。available 的分量 < 0 表示无约束。 */
    lui_vec2 (*measure)(lui_node* node, lui_vec2 available);

    /* 自顶向下：给定最终矩形（父坐标），安排自己与子节点。 */
    void (*arrange)(lui_node* node, lui_rect final_rect);
} lui_layout_iface;
```

节点持有一个布局对象：

```c
typedef struct lui_layout {
    const lui_layout_iface* iface;
    void* data;     /* 布局参数：padding、gap、方向、对齐... */
} lui_layout;
```

### 5.2 约定

- 布局只读写 `rect` / `world_rect` / 子节点关系，不碰颜色、绘制命令。
- `measure` 不修改节点位置；只返回期望尺寸，允许把结果缓存到节点。
- `arrange` 负责给子节点分配矩形，并递归调用子节点的 `arrange`。
- 父坐标 vs 世界坐标：`rect` 相对父节点；`world_rect` 在 arrange 结束后由父链累加得到。
- 边距/内边距属于布局参数，不属于样式绘制；但样式解析出的 padding 会写进布局参数（第 7 章打通）。
- 文本尺寸通过 `lui_font_iface` 获取，布局层不直接依赖字体实现。

### 5.3 内置布局（计划）

| 名称 | 用途 |
| --- | --- |
| `lui_layout_none` | 叶子控件自己决定尺寸，不安排子节点 |
| `lui_layout_stack` | 单行/单列，支持 gap、padding、主轴/交叉轴对齐 |
| `lui_layout_overlay` | 子节点叠放，用于弹窗/徽标 |
| `lui_layout_grid` | 后续，按行列约束 |

第一版只实现 `none` + `stack`；容器控件（panel、scroll view）复用它们。

## 6. 样式

### 6.1 样式是"带来源标记的属性包"

```c
typedef struct lui_style {
    uint64_t set_mask;       /* 每一位表示某属性是否被显式设置 */
    lui_color background;
    lui_color color;
    lui_color border_color;
    float border_width;
    float radius;
    lui_inset padding;
    lui_font_id font;
    float font_size;
    /* ... */
} lui_style;
```

`set_mask` 让样式可以层层合并：主题 → 控件类型默认值 → 实例覆盖。没有设置的属性才继承/回退。

### 6.2 解析接口

```c
typedef enum lui_state {
    LUI_STATE_NORMAL   = 1u << 0,
    LUI_STATE_HOVERED  = 1u << 1,
    LUI_STATE_PRESSED  = 1u << 2,
    LUI_STATE_FOCUSED  = 1u << 3,
    LUI_STATE_DISABLED = 1u << 4,
} lui_state;

typedef struct lui_style_iface {
    void (*resolve)(lui_context* ctx, lui_node* node, uint32_t state,
                    const lui_style* parent, lui_style* out);
} lui_style_iface;
```

- 样式在布局之前解析，因为 padding / font_size 会影响 measure。
- 控件可以在声明阶段覆盖个别属性；解析器负责合并。
- 默认样式提供器读取全局主题；使用者可以整包替换，或只替换某个控件的解析函数。
- 样式只描述"长什么样"，不描述"怎么画"；paint 回调决定如何使用这些值。

## 7. 动画

### 7.1 动画是节点上的通道

```c
typedef enum lui_channel {
    LUI_CHANNEL_X,
    LUI_CHANNEL_Y,
    LUI_CHANNEL_W,
    LUI_CHANNEL_H,
    LUI_CHANNEL_OPACITY,
    LUI_CHANNEL_COLOR,
    LUI_CHANNEL_COUNT
} lui_channel;
```

- 每个节点有一组通道值；未激活的通道直接读基础值。
- `lui_animate(ctx, node, channel, target, params)` 启动/重定向一个动画。
- 每帧 `lui_begin_frame` 推进所有活跃动画；完成后写回基础值并停用通道。
- 动画在布局前完成，所以宽高动画会真实影响布局。

### 7.2 曲线可替换

```c
typedef struct lui_motion_iface {
    const char* name;
    void (*start)(lui_motion* m, float from, float to, float duration);
    /* 返回 true 表示仍在进行；out 为当前值。 */
    bool (*step)(lui_motion* m, float dt, float* out);
} lui_motion_iface;
```

内置：线性、三次缓动、spring。使用者可以注册自己的曲线（例如引擎里的曲线资源）。

颜色动画是逐分量插值，仍在 sRGB 空间（见第 1 章颜色约定）。

## 8. 绘制命令与后端

### 8.1 唯一契约

```c
typedef uint64_t lui_texture_id;   /* 0 = 无纹理；具体含义由后端解释 */

typedef enum lui_draw_kind {
    LUI_DRAW_RECT,
    LUI_DRAW_TEXT,
    LUI_DRAW_IMAGE,
    LUI_DRAW_CUSTOM
} lui_draw_kind;

typedef struct lui_glyph {
    lui_rect rect;          /* 目标矩形 */
    lui_rect uv;            /* 图集中的 0..1 UV */
} lui_glyph;

typedef struct lui_draw_cmd {
    uint32_t kind;
    uint32_t flags;
    lui_rect rect;          /* 逻辑像素，屏幕坐标 */
    lui_rect clip;          /* 当前裁剪矩形；入队时保证与 rect 相交 */
    lui_rect uv;            /* 仅 IMAGE 使用 */
    lui_color color;        /* 主色 / tint */
    float radius;           /* 圆角，0 表示直角 */
    float border_width;
    lui_color border_color;
    lui_texture_id texture;
    const void* data;       /* glyph 数组 / 自定义负载，可为 NULL */
    uint32_t count;         /* 字形数 / 自定义负载字节数 */
    uint32_t custom_id;     /* 仅 CUSTOM：后端自定义命令 ID */
} lui_draw_cmd;

#define LUI_DRAW_CLIP_STACK_MAX 32

typedef struct lui_draw_list {
    lui_allocator allocator;      /* 命令数组的分配器 */
    lui_draw_cmd* cmds;
    uint32_t count;
    uint32_t capacity;
    lui_rect base_clip;           /* 画布/视口 */
    lui_rect clip;                /* 当前裁剪 */
    uint32_t clip_depth;
    lui_rect clip_stack[LUI_DRAW_CLIP_STACK_MAX];
} lui_draw_list;
```

- 命令是 POD，字段是"超集"：不同 `kind` 只使用其中一部分，其余清零。后端可以用固定大小的结构体遍历所有命令；第 15 章再考虑 union / SoA。
- `clip` 存的是**当前裁剪矩形**，不是 `rect ∩ clip`。入队时用两者的交集做剔除，但命令里的裁剪保持完整，避免后端把边框、圆角或抗锯齿裁掉。后端遍历时对每条命令设置一次 scissor 即可，不需要自己维护裁剪栈。
- 命令数组由 draw list 自己的 allocator 持有，初始 64 条、按 2 倍扩容，`reset` 保留容量；它不属于 frame arena。扩容后 `cmds` 地址可能变化，所以**不要跨 push 保存 `lui_draw_cmd*`**。
- `data` 指向的外部内存（字形数组、自定义负载）不属于 draw list，必须在本帧后端消费完之前有效；通常由 frame arena 提供。
- 自定义命令：`LUI_DRAW_CUSTOM` + `custom_id` + 可选负载，后端自行解释。这样使用者可以画自定义网格，而不需要改框架。
- `LUI_TEXTURE_NONE` 为 0；其他纹理 ID 的创建、上传、销毁全部由后端/宿主负责，框架不定义纹理接口。

### 8.2 为什么没有 `lui_renderer` 接口

用户在最初的需求里明确：**OpenGL 后端不属于 UI 框架**。

因此：

- 框架不定义 `create_texture` / `bind_pipeline` / `draw_indexed` 之类的 vtable。
- 框架只保证"命令流是完整、可消费的"。
- `examples/gl_win32` 实现了一个具体后端：Win32 + WGL + OpenGL 1.1，创建 GL 资源、用 GDI 生成字体图集、把命令翻译成批次/裁剪/输入。
- 使用者用 D3D12/Vulkan/Metal/自研渲染器时，只需要写自己的翻译层。

这避免了"UI 框架偷偷拥有一套渲染抽象"，也避免了框架和引擎的 RHI 重复。

### 8.3 文本

文本最终也变成 draw list 里的数据：

- `lui_font_iface` 负责度量、UTF-8 解码、生成字形四边形（位置 + UV + 纹理句柄）。
- 字体图集的创建/上传由宿主或示例后端负责；框架只持有 `lui_font_id` 和不透明纹理句柄。
- 复杂排版（换行、对齐）由文本布局层完成，输出 `lui_glyph` 数组；paint 阶段把数组挂到 `LUI_DRAW_TEXT` 命令上。

## 9. 输入、命中与焦点

### 9.1 输入快照

```c
typedef struct lui_input {
    lui_vec2 mouse_pos;
    lui_vec2 mouse_delta;
    float wheel;
    uint32_t mouse_down;      /* 位掩码 */
    uint32_t mouse_pressed;   /* 本帧按下 */
    uint32_t mouse_released;  /* 本帧抬起 */
    uint32_t keys_down[8];    /* 256 键的位图 */
    uint32_t keys_pressed[8];
    uint32_t modifiers;
    const char* text_utf8;    /* 本帧输入的文本 */
} lui_input;
```

宿主填充这个结构；框架不调用 Win32/X11。

### 9.2 命中测试

- 从根开始，按**绘制顺序的逆序**找最上层的可交互节点。
- 检查 `world_rect` 包含鼠标点，且点不在裁剪区域外。
- 找到后停止（除非控件声明"穿透"）。
- hover / active 状态存到节点上，按 ID 跨帧保持。
- 点击 = 按下和抬起命中同一个节点（允许一定拖动阈值）。

### 9.3 焦点

- 每个可聚焦节点有一个 focus order；默认按树的前序顺序。
- Tab / Shift+Tab 切换；方向键由控件自己处理。
- 焦点按 ID 保持；节点被剪枝后焦点回到最近的祖先或根。

## 10. 内存模型

| 生命周期 | 存放位置 | 用途 |
| --- | --- | --- |
| 上下文 | `lui_allocator` | context、节点、字体缓存、样式表、draw list 的命令数组 |
| 单帧 | `lui_arena`（frame arena） | 字形数组、布局临时数据、字符串等 draw command 的负载 |
| 临时 | 同一 arena + mark/rewind | 某个算法内部的临时数组，用完立即回退 |

规则：

- 节点单独分配/释放（不在 arena），因为节点有独立生命周期。
- draw list 的命令数组在第一次入队时分配，之后按 2 倍扩容；每帧 `reset` 只清空 `count`、保留容量，不重新分配。
- frame arena 在 `lui_begin_frame` 重置；因此 draw list 里的 `data` 负载必须在本帧提交完成前有效。
- 如果宿主需要把 draw list 交给渲染线程异步消费，必须自己拷贝命令数组和 `data` 负载；`reset` 之后命令内容会被覆盖。
- 所有分配都走 `lui_allocator`；框架没有隐藏的 `malloc`。
- 分配失败：创建接口返回 `NULL` 或 `false`；控件应优雅降级（不绘制），不要断言崩溃（断言只用于编程错误）。

## 11. 扩展点

| 想替换什么 | 实现什么 | 在哪里注入 |
| --- | --- | --- |
| 内存策略 | `lui_allocator` | `lui_context_desc.allocator` |
| 布局算法 | `lui_layout_iface` | 节点的 `layout.iface` |
| 样式/主题 | `lui_style_iface` | `lui_context_desc.style` |
| 动画曲线 | `lui_motion_iface` | `lui_animate` 参数或上下文默认值 |
| 字体/排版 | `lui_font_iface` | `lui_context_desc.font` |
| 控件外观 | `paint` 回调 | 自定义控件 |
| 特殊绘制 | `LUI_DRAW_CUSTOM` | paint 回调 |
| 整个控件 | 自己的结构体 + `lui_node` | 应用层 |

设计原则：**每个扩展点只做一件事**。不要做一个"什么都能覆盖"的超级 vtable。

## 12. 目录规划

```
include/lui/
  lui.h              伞形头文件（后续）
  lui_types.h
  lui_alloc.h
  lui_arena.h
  lui_math.h
  lui_color.h
  lui_draw_list.h
  lui_context.h
  lui_node.h
  lui_layout.h
  lui_style.h
  lui_anim.h
  lui_text.h
  lui_widgets.h
src/
  core/              alloc / arena / color / context / node / draw_list / paint
  layout/            none / stack / overlay
  style/             default theme
  anim/              tween / spring
  text/              utf8 / font cache / text layout
  widgets/           panel / label / button / slider / scroll_view
examples/
  gl_win32/          一个具体的后端示例（不属于库）
tests/
  test_*.c
```

## 13. 全局约定

- **坐标**：左上原点，x 向右，y 向下；逻辑像素。DPI 缩放在后端提交时乘，框架内部不感知物理像素。
- **矩形**：`{x, y, w, h}`，半开区间 `[x, x+w) × [y, y+h)`；`w/h <= 0` 视为空。
- **颜色**：4 个 float，sRGB 分量，直通 alpha（非预乘）；混合模式由后端决定。
- **时间**：秒，`float dt`；宿主应把 `dt` 限制在合理范围（例如 0.1s），避免动画跳变。
- **字符串**：公共 API 接受 UTF-8；框架内部不假设 `char` 的符号性。
- **错误**：编程错误用 `LUI_ASSERT`；运行时失败返回 `NULL`/`false`。
- **线程**：UI 阶段单线程；框架内部不加锁。

## 14. 已知的取舍与待定问题

1. **节点分配**：默认逐节点分配/释放；`node_pool_block_size > 0` 时使用节点池（block + free_list），释放的节点在 context 销毁时统一归还 block。
2. **布局缓存**：第 15 章提供帧内测量缓存（`layout_epoch` / `in_layout`，只缓存同一帧同 `available` 的结果）；跨帧缓存需要显式脏标记，暂未默认启用。
3. **文本排版**：只做基础换行/对齐；复杂脚本通过 `lui_font_iface` 交给宿主。
4. **无障碍/IME**：暂不在范围内；接口预留文本输入事件。
5. **多窗口**：一个 `lui_context` 对应一个 UI 表面；多窗口由多个 context 或后续扩展解决。
6. **异步提交**：draw list 默认帧内有效；异步渲染需要拷贝，框架不替使用者做同步。

## 15. 与教程章节的关系

- 第 1 章：核心层（types/alloc/arena/math/color）。
- 第 2 章（已完成）：`lui_draw_list` + 一个"空后端"（把命令打印出来），先把后端契约固定下来。
- 第 3 章（已完成）：`lui_context`、帧生命周期、输入快照。
- 第 4 章（已完成）：节点树、ID、声明/剪枝；声明顺序即兄弟顺序，复用节点移动到父末尾。
- 第 5 章（已完成）：布局接口 measure/arrange、none/stack、`world_rect`；根默认 overlay，给根设 stack 可排列顶层子节点。
- 第 6 章（已完成）：先序 paint 遍历、`lui_paint_ctx`、裁剪栈、panel/label；paint 辅助函数用 `lui_paint_*` 前缀，避免和 draw list 的 `lui_draw_rect` 重名。
- 第 7 章（已完成）：`lui_style` + set_mask、默认主题、继承/实例覆盖/状态派生；样式 padding 在布局前解析并与布局参数相加；panel/label 改用 `style_override`。
- 第 8 章（已完成）：UTF-8 编解码、`lui_font_iface`（行高/测量/字形/纹理）、显式换行与对齐的文本布局、frame arena 字形负载、内置调试字体；label 保存借用文本并生成 TEXT 命令。
- 第 9 章（已完成）：命中测试与 hot/active/focus、button/checkbox/slider/text_input/scroll_view、`CLIP` 裁剪传播、`scroll`/`content_size` 与 `allow_overflow` 滚动容器。
- 第 10 章（已完成）：有效裁剪沿树传播（自身 `world_rect` ∩ 父裁剪）、`lui_clip_begin`、滚动偏移读写与 clamp、paint/命中测试共用裁剪。
- 第 11 章（已完成）：通道动画（x/y/w/h/opacity/color）、`lui_motion_iface` 线性/缓动/弹簧、重定向与完成回调、动画在布局前推进。
- 第 12 章（已完成）：`FOCUSABLE` 标记、Tab/Shift+Tab 前序遍历与环绕、Enter/Space 激活、删除后的焦点回退、焦点样式复用 `LUI_STATE_FOCUSED`。
- 第 13 章（已完成）：Win32 + WGL + OpenGL 1.1 示例后端；draw list → 顶点批次、GDI 字体图集、命令 clip → `glScissor`、Win32 输入映射；`liveui` 不链接 GL。
- 第 14 章（已完成）：只用公共头文件与回调实现环形布局、斑马样式解析器、step 运动曲线和 gauge 控件；自定义负载走 `LUI_DRAW_CUSTOM` + frame arena，未修改库源码。
- 第 15 章（已完成）：可选节点池（block + free_list）、帧内布局测量缓存、draw list 容量预留、`lui_debug` 统计/矩形覆盖层、10100 节点压力测试。
- 全部 15 章已完成；后续扩展按路线图的"章节之外"约定推进。

每一章都遵守同一个节奏：**先定义契约 → 写最小实现 → 用测试/示例验证 → 再扩展**。
