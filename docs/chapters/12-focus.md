# 第 12 章：焦点与键盘导航

## 本章目标

第 9 章的按钮、复选框、滑块已经能用鼠标操作；第 11 章的文本输入框也能
接收 `input.text_utf8`。但它们都缺一个"当前谁在接收键盘"的概念。本章补上：

> 焦点按 ID 保存在 context 上；可聚焦节点用 `LUI_NODE_FLAG_FOCUSABLE` 标记。
> Tab / Shift+Tab 按树的前序顺序移动焦点，Enter/Space 激活按钮和复选框，
> 方向键/Home/End 调整滑块，焦点样式由 `LUI_STATE_FOCUSED` 驱动。

学完本章，你应该能解释：

1. 为什么焦点按 ID 保存，而不是保存节点指针；
2. Tab 顺序为什么等于树的前序顺序；
3. 为什么焦点遍历读的是"上一帧的树"；
4. 节点被删除后，焦点怎样回退；
5. 键盘事件应该由控件自己处理，还是由框架统一分发；
6. 焦点视觉为什么不需要单独的"焦点环"绘制命令。

## 0. 先跑起来

```bat
build.bat
build\bin\Debug\liveui_tests.exe
```

现在有十六组测试，新增 `focus`：

```
[ RUN ] focus
[ OK  ] focus

16 test function(s), 0 failed, 0 check failure(s)
```

空后端示例仍是 16 条命令；本章不改变绘制，只改变交互状态。

## 12.1 可聚焦标记

`lui_node.h` 为节点增加了一位：

```c
LUI_NODE_FLAG_FOCUSABLE = 1u << 6
```

它和 `INTERACTIVE` 是两件事：

| 标记 | 含义 | 典型节点 |
| --- | --- | --- |
| `INTERACTIVE` | 参与命中测试，能接收鼠标 | button、checkbox、slider、text_input、scroll_view |
| `FOCUSABLE` | 参与 Tab 顺序，能接收键盘 | button、checkbox、slider、text_input |

`scroll_view` 可以滚动但不需要键盘焦点，所以只有 `INTERACTIVE`。自定义控件
如果希望被 Tab 选中，在声明时设置 `FOCUSABLE` 即可。

两个标记都在 `node_activate` 里每帧清零，控件在自己的声明函数里重新设置。
这保证"这个节点本帧是否可聚焦"就是本帧声明的结果，而不是跨帧残留。

## 12.2 Tab 遍历

焦点 API 在 `lui_focus.h`：

```c
lui_id lui_focus_get(const lui_context* ctx);
bool   lui_focus_set(lui_context* ctx, lui_id id);
bool   lui_focus_next(lui_context* ctx, bool backward);
lui_node* lui_focus_node(lui_context* ctx);
void   lui_focus_resolve(lui_context* ctx);
```

`lui_focus_set` 会验证节点存在、可见、未被禁用且有 `FOCUSABLE`；`id=0` 表示
清除焦点。`lui_focus_next` 做一次前序遍历，收集所有可聚焦节点：

```c
a → b → c → d
```

- 正常 Tab：`a→b→c→d→a`；
- Shift+Tab：`a→d→c→b→a`；
- 当前没有焦点时：Tab 选第一个，Shift+Tab 选最后一个；
- 隐藏/禁用的节点连同子树一起跳过；
- 只有一个可聚焦节点时，Tab 保持不动并返回 `false`。

遍历不额外分配内存，只用一个栈上的 `focus_walk` 保存 first/last/prev/next。

## 12.3 在帧循环中的位置

Tab 的处理放在 `begin_frame` 里，紧跟命中测试和捕获清理之后：

```c
/* 1. 命中测试 */
/* 2. 松开/空白点击清理 active / focus */
if (lui_key_pressed(ctx, LUI_KEY_TAB)) {
    lui_focus_next(ctx, (ctx->input.modifiers & LUI_MOD_SHIFT) != 0u);
}
/* 3. 推进动画 */
/* 4. reset arena / draw list */
```

为什么在 begin_frame？

- 此时树还是**上一帧**的完整树，Tab 顺序稳定；
- 与命中测试一样，输入永远基于用户上一帧看到的内容；
- 本帧新声明的控件要下一帧才能进入 Tab 顺序——这和"新节点第一帧不参与
  命中"是同一条规则。

如果 Tab 和文本输入发生在同一帧，焦点先移动，原文本框不再处理本帧的
`text_utf8`。这是有意的：Tab 表示"离开当前控件"。

## 12.4 焦点回退

节点在 `end_frame` 的剪枝阶段被销毁。`prune_children` 在释放子树之前检查：

```c
if (child->id == ctx->active_id) ctx->active_id = LUI_ID_NONE;
if (child->id == ctx->focus_id)  ctx->focus_id = child->parent->id;
```

先记下父 ID，再由 `lui_focus_resolve` 验证：

- 焦点 ID 不存在：清空；
- 节点存在但不可聚焦/隐藏/禁用：沿 `parent` 向上找最近的可聚焦祖先；
- 没有祖先可聚焦：回到根（`focus_id = 0`）。

这样删除一个焦点按钮时，焦点不会悬空，也不会随机跳到别的控件。

## 12.5 键盘分发

框架不维护"键盘事件队列"，而是把当前帧的输入快照放在 `ctx->input`，控件
在声明阶段查询：

```c
bool lui_key_pressed(const lui_context* ctx, uint32_t key); /* 本帧刚按下 */
bool lui_key_down(const lui_context* ctx, uint32_t key);    /* 当前按住 */
```

键码是 0..255 的位图，宿主通常直接用平台虚拟键。内置常量包括
`LUI_KEY_TAB/ENTER/SPACE/LEFT/RIGHT/UP/DOWN/HOME/END/BACKSPACE/DELETE`。

控件只在"焦点在自己身上"时响应键盘：

| 控件 | 键盘行为 |
| --- | --- |
| button | Enter / Space 算一次点击 |
| checkbox | Enter / Space 切换 `*value` |
| slider | 左右/上下方向键步进 1%，Home/End 到端点 |
| text_input | 字符输入、Backspace/Delete、左右/Home/End |

例如按钮：

```c
widget_press(ctx, node);
bool clicked = widget_release(ctx, node);
if (ctx->focus_id == node->id &&
    (key_pressed(ctx, LUI_KEY_ENTER) || key_pressed(ctx, LUI_KEY_SPACE))) {
    clicked = true;
}
```

键盘激活不会改变鼠标捕获（`active_id`），也不要求鼠标在控件上；它只要求
焦点 ID 匹配。

## 12.6 焦点视觉

`widget_state` 把 `ctx->focus_id == node->id` 映射成 `LUI_STATE_FOCUSED`。
第 7 章的 `apply_state` 已经定义了焦点样式：

```c
if (state & LUI_STATE_FOCUSED) {
    style->border_color = mix(style->border_color, white, 0.50f);
    if (style->border_width < 1.0f) style->border_width = 1.0f;
}
```

所以控件不需要额外画"焦点环"：焦点只改变解析后的边框颜色/宽度，paint 照常
画一次。焦点、悬停、按下可以叠加，优先级由 `apply_state` 保证。

## 12.7 文本输入与焦点

`lui_text_input` 只在 `ctx->focus_id == node->id` 时处理按键和 `text_utf8`。
点击文本框会把光标放到末尾；通过 Tab 进入时，`ctx->text_cursor` 是哨兵
`LUI_TEXT_CURSOR_NONE`，控件在第一次处理输入前把光标放到文本末尾：

```c
if (ctx->focus_id == node->id) {
    if (ctx->text_cursor == LUI_TEXT_CURSOR_NONE) {
        ctx->text_cursor = strlen(buffer);
    }
    changed = text_edit(ctx, buffer, capacity);
}
```

这避免了"Tab 进来后第一次输入插到开头"的意外。光标始终停在 UTF-8 边界，
`clamp_cursor` 会处理外部直接改 buffer 的情况。

## 12.8 测试：焦点顺序与激活

`tests/test_focus.c` 覆盖八组场景：

1. **Tab 顺序**：a→b→c→a；Shift+Tab 从 a 回到 c；
2. **跳过隐藏/禁用**：隐藏 b 后 a→c；禁用 b 后 c→a；
3. **Enter 激活按钮**：焦点在按钮上时返回一次 `true`；
4. **Space 切换复选框**：`*value` 从 false 变 true；
5. **滑块键盘**：End→100、Home→0、Right→1%；
6. **文本框焦点**：Tab 进入后输入 `!` 得到 `hi!`；Tab 离开后同一帧的 `?`
   不再进入；
7. **删除回退**：删除焦点按钮后焦点清空（父 panel 不可聚焦）；
8. **焦点 API**：`lui_focus_set` 拒绝不存在的 ID，`lui_focus_next` 正确环绕。

这些测试都用固定输入快照逐帧驱动，不依赖真实窗口。

## 12.9 检查点

```bat
build\bin\Debug\liveui_tests.exe
build\bin\Release\liveui_tests.exe
```

两组构建都应 0 警告，16/16 测试通过。

本章交付的契约：

- `FOCUSABLE` 与 `INTERACTIVE` 分离；
- 焦点按 ID 保存，Tab/Shift+Tab 前序环绕，跳过隐藏/禁用子树；
- 输入基于上一帧树，新节点下一帧才可聚焦；
- 删除焦点节点时回退到最近可聚焦祖先，最终回到根；
- 键盘查询是只读的输入快照，控件自己决定是否响应；
- 焦点视觉复用 `LUI_STATE_FOCUSED`，不新增绘制命令。

## 12.10 练习

1. 给 `lui_focus_next` 加"只在同一个 panel 内循环"的变体。
2. 实现 `lui_focus_first_in(ctx, panel)`，用于对话框打开时定位到第一个控件。
3. 让 Esc 把焦点还给打开对话框前的控件（保存/恢复 focus_id）。
4. 给自定义控件加 `FOCUSABLE`，用 Enter 触发，观察焦点样式。

## 下一章

第 13 章：OpenGL 示例后端。框架本身仍然不链接 GL/GLFW；示例会把 draw list
翻译成批次，处理字体图集、DPI 与 sRGB，让前十二章的界面真正显示在窗口里。
