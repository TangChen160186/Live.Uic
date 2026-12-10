# 第 6 章：Paint 与第一批可见控件

## 本章目标

第 5 章结束时，树上的每个节点都有正确的 `rect` / `world_rect`，但 draw list
还是空的。本章把"布局结果"翻译成"绘制命令"：

> paint 是一次只读的先序遍历：每个节点调用自己的绘制回调，把命令追加到
> draw list；绘制顺序 = 命令顺序 = 屏幕叠放顺序。

学完本章，你应该能解释：

1. 为什么 paint 是独立于布局的第三阶段，而不是在 `arrange` 里顺手画；
2. 先序遍历为什么能得到正确的叠放顺序；
3. `lui_paint_ctx` 里有什么，为什么回调只能读节点；
4. 裁剪栈怎么和 draw list 的 `clip` 配合；
5. `panel` 和 `label` 的最小实现分别做了什么；
6. 隐藏节点为什么连子树一起跳过。

本章的控件只画矩形：`panel` 是背景 + 边框 + 圆角，`label` 是文字占位矩形。
真正的文本排版在第 8 章，样式系统在第 7 章。

## 0. 先跑起来

```bat
build.bat
build\bin\Debug\liveui_tests.exe
build\bin\Debug\null_backend.exe
```

现在应该看到 `arena`、`math`、`color`、`drawlist`、`context`、`node`、`layout`、
`paint` 八组测试全部通过：

```
8 test function(s), 0 failed, 0 check failure(s)
```

空后端会打印一棵 panel + 两个 label 的命令：

```
[null_backend] 3 command(s), clip depth=0
#0 RECT   rect=(0,0 320x200) clip=(0,0 320x200) color=(0.09,0.10,0.13,1.00) radius=4.0 border=1.0
#1 RECT   rect=(16,16 56x16) clip=(0,0 320x200) color=(0.60,0.64,0.72,0.40) radius=2.0 border=0.0
#2 RECT   rect=(16,40 216x16) clip=(0,0 320x200) color=(0.60,0.64,0.72,0.40) radius=2.0 border=0.0
```

三条命令的顺序就是屏幕上的叠放顺序：先 panel 背景，再标题，再副标题。

## 6.1 为什么 paint 是独立阶段

`lui_end_frame` 现在的顺序固定为：

```
剪枝 → 布局 → paint
```

为什么不在 `arrange` 里直接画？

- **布局是纯数据**：同样的树 + 同样的约束应该得到同样的矩形，和"画什么"
  无关；混进绘制会让布局测试依赖 draw list。
- **paint 可能消费布局之外的信息**：样式、字体、动画透明度、裁剪区域，
  这些东西在布局之后才最终确定。
- **后端只消费命令流**：paint 结束后，`ctx->draw_list` 是一份完整快照；
  宿主可以提交、可以丢弃、可以录下来回放。

paint 阶段有一条硬规则：**只读树，不增删节点**。声明阶段已经结束，
此时改链表会破坏正在遍历的兄弟指针，也会让本帧的 ID/剪枝状态不一致。

## 6.2 先序遍历与叠放顺序

遍历从 `ctx->root` 的直接子节点开始：

```c
static void paint_node(lui_node* node, lui_paint_ctx* ctx) {
    if (node->flags & LUI_NODE_FLAG_HIDDEN) {
        return;
    }
    if (node->paint) {
        node->paint(node, ctx);
    }
    for (lui_node* child = node->first_child; child;
         child = child->next_sibling) {
        paint_node(child, ctx);
    }
}
```

父节点先画，子节点后画，所以子节点自然盖在父节点上面；兄弟之间按声明顺序
叠放（第 4 章的 `node_activate` 保证了声明顺序就是兄弟链表顺序）。

这和布局的遍历方向正好相反：

| 阶段 | 方向 | 原因 |
| --- | --- | --- |
| measure | 后序（子 → 父） | 父节点要先知道子节点多大 |
| arrange | 前序（父 → 子） | 父节点先拿到最终矩形 |
| paint | 前序（父 → 子） | 先画背景，再画内容 |

## 6.3 绘制回调

`lui_paint.h` 定义上下文和回调类型：

```c
typedef struct lui_paint_ctx {
    struct lui_context* context; /* 只读；后续样式/字体解析会用到 */
    lui_draw_list* draw_list;
} lui_paint_ctx;

typedef void (*lui_paint_fn)(struct lui_node* node, lui_paint_ctx* ctx);
```

节点上多了一个字段：

```c
struct lui_node {
    /* ... */
    lui_layout layout;
    lui_vec2 preferred_size;
    lui_paint_fn paint; /* NULL 表示这个节点不画东西 */
    /* ... */
};
```

一次 paint 只做三件事：

1. 检查 `HIDDEN`；
2. 调用 `node->paint`；
3. 递归子节点。

`lui_paint_run` 在两端都断言 `draw_list.clip_depth == 0`，保证没有回调留下
未配对的裁剪。

## 6.4 辅助函数与命名冲突

draw list 已经有一个入队函数：

```c
bool lui_draw_rect(lui_draw_list* list, lui_rect rect, lui_color color);
```

如果 paint 层再叫 `lui_draw_rect(ctx, ...)`，C 不允许同名函数，调用点也无法
区分。所以 paint 层统一加 `paint` 前缀：

```c
bool lui_paint_rect(lui_paint_ctx* ctx, lui_rect rect, lui_color color,
                    float radius);
bool lui_paint_rect_border(lui_paint_ctx* ctx, lui_rect rect, lui_color fill,
                           float radius, float border_width,
                           lui_color border_color);
```

两个函数都只是 `lui_draw_rect_ex` 的薄包装：第一个画无边框圆角矩形，第二个
允许 `fill` 透明、只画边框。

> 踩坑记录：第一次实现时把内部调用写成了 `lui_draw_list_rect_ex`，编译能过
> （C 默认假设外部函数），链接才报 `LNK2019`。头文件里的名字其实叫
> `lui_draw_rect_ex`。教训：**看不到声明的函数在 C11 里仍是错误**，MSVC 的
> `C4013` 警告不要放过。

## 6.5 裁剪栈

每条命令都记录自己的 `clip`，后端不需要维护 scissor 栈。paint 回调通过
一对函数操作当前裁剪：

```c
bool lui_paint_push_clip(lui_paint_ctx* ctx, lui_rect clip);
void lui_paint_pop_clip(lui_paint_ctx* ctx);
```

`push` 返回 `false` 只表示裁剪栈已满（默认 32 层），此时**没有压栈**，
调用者不要 `pop`。交集为空也会成功压入一个空矩形，这样调用者可以无条件配对。

示例：

```c
static void clipped_paint(lui_node* node, lui_paint_ctx* ctx) {
    if (lui_paint_push_clip(ctx, lui_rect_make(10, 10, 50, 50))) {
        lui_paint_rect(ctx, node->world_rect, lui_color_white(), 0.0f);
        lui_paint_pop_clip(ctx);
    }
}
```

命令里的 `rect` 仍是完整的 `node->world_rect`，只有 `clip` 变成交集。这是
刻意的：后端设置 scissor 后，圆角、边框、抗锯齿仍能正确落在裁剪边缘，
不需要框架提前把几何裁成碎片。

## 6.6 panel 与 label

本章的两个控件都在 `src/widgets/lui_widgets.c`，颜色先写死：

```c
lui_node* lui_panel_begin(lui_context* ctx, const char* key) {
    lui_node* node = lui_node_begin_str(ctx, key);
    node->paint = panel_paint;
    lui_node_set_layout(node, &lui_layout_stack_iface, NULL);
    return node;
}
```

`panel` 默认纵向 stack（无 padding/gap），也可以继续覆盖布局。它的 paint
只做一件事：

```c
lui_paint_rect_border(ctx, node->world_rect, PANEL_BG, 4.0f, 1.0f,
                      PANEL_BORDER);
```

`label` 是叶节点，构造时设置尺寸并立即 `end`：

```c
lui_node* lui_label(lui_context* ctx, const char* key, const char* text) {
    lui_node* node = lui_node_begin_str(ctx, key);
    float width = text ? (float)strlen(text) * 8.0f : 0.0f;
    if (width < 8.0f) {
        width = 8.0f;
    }
    lui_node_set_preferred_size(node, width, 16.0f);
    node->paint = label_paint;
    lui_node_end(ctx);
    return node;
}
```

这里用**字节数**而不是字形数估宽：第 8 章之前没有字体度量，ASCII 下
"一字节 8px"够用；中文会被高估，这是占位实现的已知限制。`text` 本身
不会被保存，所以不存在剪枝时释放字符串的问题。

## 6.7 隐藏节点

新增标志：

```c
LUI_NODE_FLAG_HIDDEN = 1u << 2
```

paint 遍历遇到隐藏节点直接返回，**子树也不画**。但隐藏节点仍然参与声明、
布局和剪枝：

- 它仍然有 ID，跨帧复用；
- 它仍然占布局空间（如果以后需要"不占位"的隐藏，再加 `COLLAPSED` 之类）；
- 如果下一帧不再声明，它照常被剪掉。

## 6.8 空后端示例

`examples/null_backend/main.c` 现在走完整流水线：

```c
lui_begin_frame(ctx, NULL, 1.0f / 60.0f);

lui_node* panel = lui_panel_begin(ctx, "panel");
lui_node_set_layout(panel, &lui_layout_stack_iface, &params);
lui_label(ctx, "title", "Live.UI");
lui_label(ctx, "subtitle", "panel + label from the tree");
lui_panel_end(ctx);

lui_end_frame(ctx);
```

`params` 是 padding=16、gap=8 的 stack，所以两个 label 的 world 矩形是
`(16,16 56x16)` 和 `(16,40 216x16)`；panel 被根节点的默认 overlay 拉满成
`320x200`。

## 6.9 测试覆盖了什么

`tests/test_paint.c` 有 4 个测试：

1. **`test_paint_panel_label`**：panel + label 的几何、两条命令的顺序、
   panel 的圆角/边框、label 的占位矩形和裁剪。
2. **`test_paint_preorder`**：父节点先于子节点、兄弟按声明顺序，用
   `LUI_DRAW_CUSTOM` 的 `custom_id` 断言。
3. **`test_paint_clip`**：回调里 push 裁剪后，命令 `rect` 完整、`clip` 是
   交集，结束后 `clip_depth == 0`。
4. **`test_paint_hidden`**：隐藏 panel 后，它和 label 都不产生命令。

每个测试最后都检查统计分配器的 `live_allocs == 0`。

## 6.10 检查点

合上教程，试着回答：

1. 为什么 paint 不能在 `arrange` 里做？
2. 先序遍历为什么能让子节点盖住父节点？
3. `lui_paint_ctx` 为什么持有 `draw_list` 指针，而不是命令数组？
4. 为什么命令的 `clip` 保留完整裁剪矩形，而不是 `rect ∩ clip`？
5. `lui_paint_push_clip` 返回 `false` 时，调用者应该做什么？
6. `panel` 的默认布局是什么？怎么改成横向？
7. `label` 为什么不需要保存 `text` 指针？
8. 隐藏节点还参与布局和剪枝吗？

### 练习

1. 给 `panel` 增加一个可选参数：`lui_panel_begin_ex(ctx, key, bg, border, radius)`。
   参数放在调用者栈上还是帧 arena？说明生命周期。
2. 实现一个 `separator` 控件：一条 1px 高的矩形，宽度拉满父容器。
3. 给 paint 增加"半透明叠乘"：节点上存 `opacity`，遍历时把颜色 alpha 乘进去。
   这个状态放在 `lui_paint_ctx` 还是 `lui_node`？
4. 让 `label` 真正画一条基线（例如 height=2 的矩形），而不是整块占位，
   比较两种占位方式对布局测试的影响。
5. 写一个测试：回调里故意少 `pop` 一次，Debug 下的断言应该在哪里触发？
6. 把 `panel` 的默认布局改成 overlay，观察两个 label 的叠放和命令顺序。

## 本章不做什么

- **不做样式系统**：颜色/圆角/边框写死，第 7 章搬到 `lui_style`。
- **不做真实文本**：`label` 只画占位矩形，第 8 章接字体接口。
- **不做节点级裁剪**：本章只有回调主动 push 的裁剪；滚动容器和节点
  `clip_rect` 在第 10 章。
- **不做命中测试/交互**：paint 只读，按钮/焦点/输入在第 9、12 章。
- **不做批处理/排序**：命令按先序生成；合批、状态排序在第 13 章后端示例里。

下一章把硬编码的颜色和尺寸抽成样式系统：`lui_style`、状态解析、
`lui_context_desc.style`，以及一个默认主题。
