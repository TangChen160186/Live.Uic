# 第 9 章：控件、交互与滚动

## 本章目标

到第 8 章为止，框架已经能声明树、布局、解析样式、生成矩形和文字命令，
但整棵树还是"只读"的：鼠标和键盘不会改变任何东西。

本章把输入接进流水线，并实现第一批真正的控件：

> 输入快照 → 命中测试（上一帧几何）→ hot/active/focus → 控件状态 →
> 样式 → 绘制命令 → 滚轮/拖动/键盘编辑。

本章新增的公开 API 都在 `include/lui/lui_widgets.h`：

```c
bool lui_button(lui_context* ctx, const char* key, const char* label);
bool lui_checkbox(lui_context* ctx, const char* key, const char* label,
                  bool* value);
bool lui_slider(lui_context* ctx, const char* key, float* value,
                float min_value, float max_value);
bool lui_text_input(lui_context* ctx, const char* key, char* buffer,
                    size_t capacity);

lui_node* lui_scroll_view_begin(lui_context* ctx, const char* key, float height);
void lui_scroll_view_end(lui_context* ctx);
```

关键约束仍然是：**控件不创建窗口、不读全局输入、不分配长期内存**。
所有瞬时数据放在 frame arena 或 `node->user`，控件的长期状态由宿主通过
指针传入（例如 `bool* value`、`char* buffer`）。

学完本章，你应该能解释：

1. 为什么命中测试使用**上一帧**的树和 `world_rect`；
2. `hot_id`、`active_id`、`focus_id` 各自解决什么问题；
3. 为什么 `mouse_released` 时可以"松开位置不在控件上"；
4. `CLIP` 节点如何同时影响绘制和命中测试；
5. `scroll` 为什么只改 `world_rect`，不改 `rect` 和布局结果；
6. 文本输入的光标为什么必须落在 UTF-8 字符边界上；
7. 为什么滚动容器的 `content_size` 要保留一帧。

## 0. 先跑起来

```bat
build.bat
build\bin\Debug\liveui_tests.exe
build\bin\Debug\null_backend.exe
```

现在有十二组测试，新增 `widgets`：

```
[ RUN ] widgets
[ OK  ] widgets

12 test function(s), 0 failed, 0 check failure(s)
```

空后端示例换成了一个真正的控件面板，输出 16 条命令：

```
[null_backend] 16 command(s), clip depth=0
#0 RECT   rect=(0,0 480x320) clip=(0,0 480x320) color=(0.09,0.10,0.13,1.00) radius=4.0 border=1.0
#1 TEXT   rect=(16,16 120x16) clip=(0,0 480x320) color=(0.60,0.64,0.72,0.40) texture=0 glyphs=15
...
#3 RECT   rect=(16,64 64x28) clip=(0,0 480x320) color=(0.14,0.16,0.22,1.00) radius=4.0 border=1.0
#4 TEXT   rect=(16,70 64x16) clip=(0,0 480x320) color=(0.90,0.92,0.96,1.00) texture=0 glyphs=2
...
#7 RECT   rect=(24,138 164x4) clip=(0,0 480x320) color=(0.11,0.13,0.17,1.00) radius=2.0 border=0.0
#8 RECT   rect=(24,138 82x4) clip=(0,0 480x320) color=(0.38,0.60,0.90,1.00) radius=2.0 border=0.0
#9 RECT   rect=(100,134 12x12) clip=(0,0 480x320) color=(0.88,0.90,0.95,1.00) radius=6.0 border=1.0
...
#12 RECT   rect=(16,196 104x48) clip=(0,0 480x320) color=(0.06,0.07,0.09,0.85) radius=4.0 border=1.0
#13 TEXT   rect=(16,196 104x16) clip=(16,196 104x48) color=(0.60,0.64,0.72,0.40) texture=0 glyphs=13
#14 TEXT   rect=(16,212 104x16) clip=(16,196 104x48) color=(0.60,0.64,0.72,0.40) texture=0 glyphs=13
#15 TEXT   rect=(16,228 104x16) clip=(16,196 104x48) color=(0.60,0.64,0.72,0.40) texture=0 glyphs=13
```

注意 `#13`–`#15` 的 `clip` 已经变成滚动容器的矩形，而不是整块视口；
`#0`–`#12` 的 `clip` 仍是 `(0,0 480x320)`。这就是本章新增的裁剪传播。

## 9.1 交互核心：命中测试与三个焦点

`lui_begin_frame` 在拷贝输入之后，立刻用**上一帧**的树做命中测试：

```c
lui_node* hit = lui_node_hit_test(ctx, ctx->input.mouse_pos);
ctx->hot_id = hit ? hit->id : LUI_ID_NONE;
```

为什么是上一帧？因为本帧的树是在 `begin_frame` 之后才声明的，布局和
`world_rect` 要到本帧末尾才知道。用上一帧几何意味着：**新出现的控件
第一帧不响应鼠标**，从第二帧开始正常。这是立即模式 UI 的常见取舍，
也让"声明顺序"和"几何顺序"保持一致。

命中测试的规则：

- 从根开始，**逆序**遍历子节点（后绘制 = 更靠上）；
- `HIDDEN`、`DISABLED` 子树整棵跳过；
- `CLIP` 节点先把当前裁剪矩形与 `clip_rect` 求交；
- 只有 `INTERACTIVE` 节点、且 `world_rect` 包含鼠标点（半开区间）才返回；
- 找到第一个就停止，所以父节点不会挡住更靠上的子控件。

三个 ID 分工：

- `hot_id`：鼠标当前悬停在哪个可交互节点；
- `active_id`：鼠标按下后"捕获"的节点，拖动时一直跟着它，即使指针移出；
- `focus_id`：键盘焦点，文本输入和 Tab 导航使用。

`begin_frame` 里还有两条释放规则：

```c
/* 松开时指针已经不在 active 上：取消这次点击。 */
if (ctx->input.mouse_released && ctx->active_id != ctx->hot_id) {
    ctx->active_id = LUI_ID_NONE;
}
/* 按在空白处：清焦点。 */
if (ctx->input.mouse_pressed && ctx->hot_id == LUI_ID_NONE) {
    ctx->active_id = LUI_ID_NONE;
    ctx->focus_id = LUI_ID_NONE;
}
```

控件内部再调用 `widget_release`：只有 `active_id == 自己` 且本帧松开，
才算一次点击；点击成立时 `hot_id` 还必须是自己。这样"按下按钮、拖到
外面、再松开"不会触发按钮。

## 9.2 裁剪与滚动：CLIP、scroll、content_size

第 2 章的 draw list 已经支持裁剪栈，但还没有节点使用它。本章给节点加：

- `LUI_NODE_FLAG_CLIP`：该节点是一个裁剪容器；
- `clip_rect`：本帧计算出的屏幕裁剪矩形；
- `scroll`：只作用于子节点世界坐标的偏移。

`lui_layout_update_world` 负责把它们算出来：

```c
node->world_rect = lui_rect_make(node->rect.x + parent.x,
                                 node->rect.y + parent.y,
                                 node->rect.w, node->rect.h);
if (node->flags & LUI_NODE_FLAG_CLIP) {
    node->clip_rect = node->world_rect;
}
lui_vec2 child_parent = lui_v2(node->world_rect.x - node->scroll.x,
                               node->world_rect.y - node->scroll.y);
```

注意 `scroll` 只影响**子节点的世界坐标**，`rect` 和布局结果保持不变。
下一帧重新布局时，父布局仍然按未滚动的尺寸计算，不会把偏移"滚进"
布局里。嵌套滚动就是每层各减一次，自然叠加。

绘制时，`paint_node` 对 `CLIP` 节点先画自己，再压入 `clip_rect` 画子树：

```c
if (node->flags & LUI_NODE_FLAG_CLIP) {
    pushed = lui_draw_list_push_clip(ctx->draw_list, node->clip_rect);
}
...
if (pushed) {
    lui_draw_list_pop_clip(ctx->draw_list);
}
```

draw list 会把完全落在裁剪区外的命令直接丢掉，所以空后端输出里看不到
被滚出视口的按钮——它们连命令都没有生成。

滚动容器还需要一个"内容自然尺寸"。普通的 stack 会把子节点压缩到可用
高度里，这样内容永远放得下，滚动就没有意义。本章给 `lui_stack_params`
加了一个开关：

```c
typedef struct lui_stack_params {
    /* ... 第 5 章的字段 ... */
    bool allow_overflow;
} lui_stack_params;
```

当 `allow_overflow` 为真时，stack 在主轴方向给子节点 `-1`（不约束），
让它们保持自然尺寸；容器自己则返回 `preferred_size`（滚动视口高度），
并把内容的自然尺寸写进 `node->content_size`。

`content_size` 是**上一帧**的结果：本帧声明滚动容器时，布局还没跑，
所以滚轮夹取用的是上一帧的内容高度。第一帧因此不能滚动，从第二帧开始
正常。这是有意的顺序，避免"先滚再量"的循环依赖。

## 9.3 button

`button` 是最小的交互控件：

```c
bool lui_button(lui_context* ctx, const char* key, const char* label) {
    lui_node* node = lui_node_begin_str(ctx, key);
    widget_reset_user(node);              /* 释放上一次的用户数据 */
    node->flags |= LUI_NODE_FLAG_INTERACTIVE;
    /* 样式、文本、尺寸、布局、paint ... */
    widget_press(ctx, node);              /* 本帧按下：捕获 + 聚焦 */
    bool clicked = widget_release(ctx, node);
    node->state = widget_state(ctx, node);
    lui_node_end(ctx);
    return clicked;
}
```

尺寸规则：文本宽度 + 24，高度 + 10，最小 `64x28`。绘制是"圆角边框 +
居中文本"两条命令：一条 RECT，一条 TEXT。

状态由 `widget_state` 合成（是可组合的位掩码，不是互斥枚举）：

```c
uint32_t state = LUI_STATE_NORMAL;
if (widget_hot(ctx, node))    state |= LUI_STATE_HOVERED;
if (widget_active(ctx, node)) state |= LUI_STATE_PRESSED;
if (ctx->focus_id == node->id) state |= LUI_STATE_FOCUSED;
node->state = state;
```

第 7 章的 `lui_style_run` 已经会按 `node->state` 派生颜色，所以悬停/按下
效果不需要控件自己再挑颜色。

## 9.4 checkbox

`checkbox` 的长期状态是宿主的 `bool* value`，控件的瞬时状态放在
frame arena：

```c
typedef struct checkbox_view {
    const char* text;
    bool checked;
} checkbox_view;
```

点击时翻转 `*value`，返回"本帧是否切换"。外观是左侧 16×16 方框 +
8px 间距 + 文本；方框颜色来自解析后的样式，勾选态在方框里再画一个小
矩形（调试字体没有勾号）。

`lui_node_clear_user` / `widget_reset_user` 很重要：节点是复用的，
上一次的 `user` 指针可能指向已经失效的 frame arena 数据。控件每次声明
都先清空，再写入本帧的数据。

## 9.5 slider

`slider` 也是"宿主 float 值 + 瞬时视图"：

```c
typedef struct slider_view {
    float value;
    float min_value;
    float max_value;
} slider_view;
```

拖动规则：

- 轨道是 `world_rect` 向内缩 8px、高 4px；
- 按下且 `hot` 是自己时进入拖动；
- `active` 期间用 `(mouse.x - track.x) / track.w` 映射到 0–1，再转换到
  `[min,max]`；
- 方向键每次移动 `(max-min)/100`；
- 返回"值是否变化"。

滑块需要 `INTERACTIVE`，但不需要 `focus` 才能拖动；点击时 `widget_press`
会顺带把焦点给它，方便后续键盘操作。

## 9.6 text_input

`text_input` 是本章代码量最大的控件，因为要处理 UTF-8 光标。

宿主的缓冲区约定：

- `buffer` 以 `'\0'` 结尾，`capacity` 包含结尾的 `'\0'`；
- 框架不复制、不重新分配缓冲区；
- 文本编辑的"光标位置"存在 `ctx->text_cursor`，是字节偏移；
- 光标必须落在 UTF-8 字符边界：`0`、`len`，或 `buffer[i]` 不是
  `10xxxxxx` 的位置。

按键处理：

| 键 | 行为 |
| --- | --- |
| `Backspace` | 删除光标前一个码点 |
| `Delete` | 删除光标后一个码点 |
| `Left` / `Right` | 光标前后移动一个码点 |
| `Home` / `End` | 光标到开头 / 结尾 |
| `input.text_utf8` | 逐码点插入，跳过控制字符和 `0x7F` |

插入时先算编码长度，再 memmove 腾出空间；`len + n >= capacity` 就停止，
保证不截断半个 UTF-8 序列。删除时从光标向前/向后找边界，再 memmove。

绘制时先量"光标之前的文本宽度"，再画一条 1px 竖线作为 caret。这里直接
用字体接口的 `measure`，因为前缀不是以 `'\0'` 结尾的独立字符串：

```c
lui_vec2 prefix = iface->measure(LUI_FONT_DEBUG, buffer, cursor);
```

焦点由点击设置；`begin_frame` 在点空白时清空 `focus_id`。真正的键盘
输入由宿主填写 `input.text_utf8`，框架不读系统键盘。

## 9.7 scroll_view

`scroll_view` 是一个"会裁剪、会滚动的纵向 stack"：

```c
lui_node* lui_scroll_view_begin(lui_context* ctx, const char* key, float height);
void lui_scroll_view_end(lui_context* ctx);
```

它的状态需要跨帧保存，所以用 `lui_alloc` 分配：

```c
typedef struct scroll_state {
    lui_stack_params params;
    float offset;
} scroll_state;
```

`params.allow_overflow = true`，方向固定纵向；`node->user` 指向状态，
`node->user_destroy` 指向释放函数，节点被剪枝或上下文销毁时自动回收。

滚轮处理：

```c
if (lui_rect_contains(node->world_rect, ctx->input.mouse_pos) &&
    ctx->input.wheel != 0.0f) {
    state->offset -= ctx->input.wheel * 40.0f;
}
float max_offset = node->content_size.y - node->world_rect.h;
state->offset = clampf(state->offset, 0.0f, max_offset);
node->scroll = lui_v2(0.0f, state->offset);
```

注意 `content_size` 和 `world_rect` 都来自上一帧，所以第一帧 `max_offset`
是 0；从第二帧开始才能滚动。滚轮方向按"正值向上"约定，`-1` 向下滚。

`scroll_view` 自己也是 `INTERACTIVE`：鼠标落在视口空白处时，命中测试
返回容器而不是 `NONE`，这样滚轮和后续拖动滚动条都有落点。

## 9.8 空后端输出怎么读

示例把五个控件放进同一个 panel：

```c
lui_label(ctx, "title", "Live.UI widgets");
lui_button(ctx, "ok", "OK");
lui_checkbox(ctx, "enable", "Enable", &enabled);
lui_slider(ctx, "volume", &volume, 0.0f, 1.0f);
lui_text_input(ctx, "name", name, sizeof(name));

lui_scroll_view_begin(ctx, "list", 48.0f);
lui_label(ctx, "item-1", "scroll item 1");
lui_label(ctx, "item-2", "scroll item 2");
lui_label(ctx, "item-3", "scroll item 3");
lui_scroll_view_end(ctx);
```

输出里：

- `#3`/`#4` 是按钮的 RECT + TEXT；
- `#5`/`#6` 是复选框方框 + 文本；
- `#7`–`#9` 是滑块轨道、已填充部分、圆点；
- `#10`/`#11` 是文本输入的外框 + 文本（caret 在文本之后，调试后端
  不打印 caret 细节）；
- `#12` 是滚动容器的背景，`#13`–`#15` 是三条带裁剪的文本。

16 条命令里没有"每个控件一个结构体"的痕迹，所有控件最终都归约成
RECT/TEXT 命令，交给同一个 draw list。

## 9.9 测试与检查点

`tests/test_widgets.c` 用合成输入覆盖：

- button：悬停、按下、松开、拖到外面松开、点空白清焦点；
- checkbox：两次点击翻转；
- slider：拖到 75%、方向键 +1%；
- text_input：首帧不清 buffer、点击后光标在末尾、插入、Backspace、
  Delete、左移、UTF-8 `"中"`、容量不足拒绝；
- scroll_view：视口/内容尺寸、滚轮 offset、子节点上移、裁剪剔除、
  命中测试命中/不命中、`HIDDEN` 节点不命中。

检查点：

```bat
build.bat
build\bin\Debug\liveui_tests.exe
build\bin\Release\liveui_tests.exe
```

预期 12/12 通过，Debug/Release 都是 0 警告。

## 9.10 常见坑

1. **只在第一帧设置布局参数**：`lui_node_begin` 会重置 `layout.data`，
   每帧都要重新设，否则第二帧布局退回默认值，控件位置漂移。
2. **用本帧几何做命中测试**：本帧树还没声明完，只能使用上一帧。
3. **在 `mouse_pressed` 时直接返回 clicked**：点击要等 `mouse_released`，
   并且要检查松开位置是否仍在控件上。
4. **滚动偏移写进 `rect`**：这会把偏移带进下一帧布局；只改 `scroll`。
5. **文本光标落在 UTF-8 中间**：删除/插入会破坏编码，必须用边界函数。
6. **把 `bool*`/`char*` 拷进 `node->user` 长期保存**：控件只借用，
   长期状态归宿主；节点复用时先 `lui_node_clear_user`。

## 9.11 练习

1. 给 slider 加"点击轨道直接跳转"，并保持拖动逻辑不变。
2. 给 checkbox 加禁用态：`DISABLED` 时变灰、点击不翻转。
3. 给 text_input 加 `Ctrl+A` 全选（提示：需要新增选区状态，先想清楚
   选择区放 ctx 还是控件视图）。
4. 给 scroll_view 加 `scroll.x` 支持横向滚动，并处理"内容比视口窄"。
5. 实现一个"按 Tab 在可交互节点间移动焦点"的辅助函数，并解释为什么
   它应该放在 `begin_frame` 之后、控件声明之前或之后。

## 9.12 下一章

第 10 章会把本章的裁剪和滚动做成更完整的机制：滚动条、嵌套裁剪、
裁剪下的命中测试细节，以及"内容超出布局"的通用处理。本章只做了
最小可用的 `CLIP` + `allow_overflow`，它们是第 10 章的地基。
