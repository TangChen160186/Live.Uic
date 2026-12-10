# 第 5 章：布局系统

## 本章目标

第 4 章让节点有了稳定的身份和父子关系，但所有 `rect` 还是零。本章把
"谁在什么位置、多大"这件事接上：

> 布局是两阶段纯函数：`measure` 自底向上算期望尺寸，`arrange` 自顶向下
> 分配最终矩形；结果写入 `rect`（父坐标）和 `world_rect`（屏幕坐标）。

学完本章，你应该能解释：

1. 为什么布局要拆成 measure / arrange 两个阶段；
2. `rect` 和 `world_rect` 分别是什么坐标系；
3. `preferred_size` 和最终矩形的关系；
4. stack 布局如何处理 padding、gap、主轴/交叉轴对齐；
5. `world_rect` 是如何沿父链累加的；
6. `lui_end_frame` 里剪枝、布局、paint 的顺序。

本章只实现 `none` 和 `stack` 两种布局，不做 flex 的全部特性，也不做文本
换行。布局参数通过 `lui_layout.data` 借用，框架不拥有它。

## 0. 先跑起来

```bat
build.bat
build\bin\Debug\liveui_tests.exe
```

现在应该看到 `arena`、`math`、`color`、`drawlist`、`context`、`node`、`layout`
七组测试全部通过：

```
7 test function(s), 0 failed, 0 check failure(s)
```

`tests/test_layout.c` 覆盖了本章所有契约；布局结果都是可以直接断言的数字。

## 5.1 为什么需要两阶段

如果只有一次遍历，会遇到一个循环依赖：

- 父节点想知道自己多大，需要先知道子节点多大；
- 子节点想知道自己多大，又依赖父节点给多少空间。

所以拆成两遍：

```
measure（后序）:
  叶子：根据内容/偏好返回期望尺寸
  容器：先 measure 所有子节点，再汇总成自己的期望尺寸
  方向：子 → 父

arrange（前序）:
  父节点拿到最终矩形，按布局规则给每个子节点分配矩形
  子节点再用自己的最终矩形安排它的子节点
  方向：父 → 子
```

接口只有两个函数指针：

```c
typedef struct lui_layout_iface {
    const char* name;

    /* 自底向上：给定可用空间，返回期望尺寸。available < 0 表示无约束。 */
    lui_vec2 (*measure)(struct lui_node* node, lui_vec2 available);

    /* 自顶向下：给定最终矩形（父坐标），安排自己与子节点。 */
    void (*arrange)(struct lui_node* node, lui_rect final_rect);
} lui_layout_iface;
```

节点持有一个布局对象：

```c
typedef struct lui_layout {
    const lui_layout_iface* iface; /* NULL 等价 none */
    void* data;                    /* 布局参数；框架不拥有 */
} lui_layout;
```

`iface` 决定"怎么排"，`data` 决定"排的参数"。同一个 `stack` 实现可以被无
数个节点复用，每个节点给不同的 `lui_stack_params`。

## 5.2 坐标：rect 与 world_rect

两个矩形都是 `{x, y, w, h}`，但坐标系不同：

- `node->rect`：**父坐标**。`x/y` 是相对于父节点内容原点的位置。
- `node->world_rect`：**屏幕坐标**。由父链累加得到：

```c
world.x = rect.x + parent.world.x;
world.y = rect.y + parent.world.y;
```

为什么不在 arrange 时直接算世界坐标？因为 arrange 的签名只接收一个
`final_rect`，它不知道父节点在屏幕上的位置。把"分配相对矩形"和"累加世界
坐标"分开，布局策略就不需要关心根节点在屏幕的哪个角落。

`lui_layout_run` 在 arrange 之后统一做一次前序累加：

```c
void lui_layout_update_world(lui_node* node, lui_vec2 parent_world_pos) {
    node->world_rect = lui_rect_make(node->rect.x + parent_world_pos.x,
                                     node->rect.y + parent_world_pos.y,
                                     node->rect.w, node->rect.h);

    for (每个子节点) {
        lui_layout_update_world(child, node->world_rect 的左上角);
    }
}
```

这样即使 `base_clip` 的原点不在 `(0,0)`，整个 UI 也会平移过去。测试
`test_layout_viewport_offset` 专门验证了这一点。

## 5.3 measure 的约定

- `available` 的每个分量 `< 0` 表示该轴**无约束**。
- measure 是纯函数：不修改 `rect`、`world_rect`、子节点关系。
- 叶子布局返回自己的期望尺寸；容器布局汇总子节点。
- 有约束时，返回的尺寸不应该超过 `available`（第一版实现遵守这一点）。

"无约束"不是理论概念。父节点在主轴方向把剩余空间传给下一个子节点时，如果
父节点自己也是无约束的，就会继续传 `-1`。测试里直接调用：

```c
lui_vec2 size = lui_layout_measure(node, lui_v2(-1.0f, -1.0f));
```

来断言"内容本来应该多大"。

## 5.4 `preferred_size` 与 none 布局

`lui_node` 新增了两个字段：

```c
lui_layout layout;       /* 布局策略；iface=NULL 等价 none */
lui_vec2 preferred_size; /* 期望尺寸 */
```

`preferred_size` 是**输入**，`rect` 是**输出**。不要把两者混用：

- 第 4 章的 `rect` 只是占位，布局后才有意义；
- 如果拿 `rect` 当"期望尺寸"，第二帧就会把上一帧的最终结果当成输入，
  窗口 resize 后永远缩不回去。

`lui_layout_none` 的行为：

```c
static lui_vec2 none_measure(lui_node* node, lui_vec2 available) {
    float w = node->preferred_size.x;
    float h = node->preferred_size.y;

    if (available.x >= 0.0f) w = LUI_MIN(w, available.x);
    if (available.y >= 0.0f) h = LUI_MIN(h, available.y);

    return lui_v2(max(w, 0), max(h, 0));
}

static void none_arrange(lui_node* node, lui_rect final_rect) {
    node->rect = final_rect; /* 父节点已经决定，接受即可 */
}
```

注意 arrange 不一定使用 `preferred_size`：父节点给多大就是多大。例如根节点
默认是 overlay，会给每个顶层子节点整个视口；一个 `none` 叶子在顶层就会被
拉满，而不是保持 120×40。测试 `test_layout_none` 同时验证了：

- `rect` 被父节点拉满到 800×600；
- `measure(-1,-1)` 仍然返回 120×40；
- `measure(50,30)` 收缩到 50×30。

这就是"父节点决定最终矩形，子节点只提供期望"。

## 5.5 `lui_layout_stack`

`stack` 是单行或单列。参数：

```c
typedef struct lui_stack_params {
    lui_stack_direction direction; /* VERTICAL / HORIZONTAL */
    float gap;                     /* 相邻子节点间距 */
    lui_inset padding;             /* 内容区内缩 */
    lui_align main_align;          /* 主轴剩余空间：START/CENTER/END */
    lui_align cross_align;         /* 交叉轴：START/CENTER/END/STRETCH */
} lui_stack_params;
```

默认值由 `lui_stack_params_default()` 给出：纵向、无间距、无 padding、都靠
start。

### measure

以纵向为例：

1. 内容区 = `available - padding`（无约束的轴保持 `-1`）。
2. 依次 measure 子节点。每个子节点看到的主轴可用空间是
   `内容高度 - 已经用掉的高度 - 下一个 gap`，这样后面的子节点不会重复占用
   前面已经吃掉的空间。
3. 自己的期望尺寸 = `padding + 所有子节点高度 + gap 总和`；
   宽度 = `padding + 最宽的子节点`。
4. 最后和 `preferred_size` 取较大值，再受 `available` 约束。

例如纵向、padding=10、gap=8、子节点 100×20 和 50×30：

```
内容宽 = max(100, 50) = 100
内容高 = 20 + 8 + 30 = 58

期望尺寸 = (100 + 20, 58 + 20) = (120, 78)
```

测试 `test_layout_stack_vertical` 直接断言了这个数字。

### arrange

arrange 收到最终矩形后：

1. 把 `node->rect` 设为最终矩形；
2. 用 padding 算出内容区；
3. 第一遍 measure 所有子节点，得到主轴总尺寸，算出剩余空间；
4. 根据 `main_align` 决定起始游标：
   - START：不偏移；
   - CENTER：剩余空间的一半；
   - END：全部剩余空间；
   - 剩余空间为负（溢出）时按 START，从内容区起点开始。
5. 第二遍重新 measure 每个子节点，按游标分配矩形并递归 arrange。

为什么要 measure 两遍？第一遍只为了知道总尺寸和剩余空间，第二遍才真正
分配。布局是纯函数，两遍结果一致；代价是 2 倍 measure，第一版用简单换正确，
第 15 章再做布局缓存。

### 主轴与交叉轴

- 纵向：主轴 = 高度，交叉轴 = 宽度；
- 横向：主轴 = 宽度，交叉轴 = 高度。

`main_align` 只分配剩余的正空间，不改变子节点尺寸。第一版没有 flex-grow /
flex-shrink，也没有"主轴 stretch"。

`cross_align`：

- START：贴内容区左边/上边；
- CENTER：在内容区交叉轴居中；
- END：贴右边/下边；
- STRETCH：子节点交叉轴尺寸 = 内容区交叉轴尺寸。

测试 `test_layout_main_align` 验证了横向居中：

```
内容宽 800，两个子节点 20 + gap 5 + 30 = 55
剩余 745，居中偏移 372.5
→ a.x = 372.5，b.x = 397.5
```

测试 `test_layout_cross_align` 验证了纵向 stretch（子节点宽度拉满 800）和
横向 center（子节点在 600 高里 y=295）。

### 嵌套与相对坐标

一个容易写错的地方：`arrange` 的 `final_rect` 是**父坐标**，而它给子节点的
矩形必须是**相对自己的坐标**。所以内容区的起点要减去自己的 `rect.x/y`：

```c
float main_start = horizontal ? content.x - node->rect.x
                              : content.y - node->rect.y;
```

否则子节点的 `rect` 会带上父节点的偏移，`world_rect` 再累加一次，位置就
翻倍了。测试 `test_layout_nested` 专门覆盖这个坑：

```
outer (根)  → rect (0,0,800,600)
  inner     → rect (10,10,62,20)      // outer 的 padding
    one     → rect (5,5,20,10)        // inner 的 padding，相对于 inner
    two     → rect (27,5,30,10)
```

`one` 的 world 是 `(10,10) + (5,5) = (15,15)`。

## 5.6 根节点与 `lui_end_frame`

`lui_layout_run(ctx)` 以 draw list 的 `base_clip` 作为视口：

```c
lui_rect viewport = ctx->draw_list.base_clip;

ctx->root.rect = lui_rect_make(0, 0, viewport.w, viewport.h);
ctx->root.world_rect = viewport;

if (根有 stack 布局) {
    用 stack 排列顶层子节点;
} else {
    每个顶层子节点都拿到整个视口; /* overlay */
}
```

- 根节点的坐标系原点固定为 `(0,0)`；视口在屏幕上的位置记在
  `root.world_rect`。
- 默认根是 **overlay**：顶层子节点重叠，每个都拿到整个视口。这适合
  "一个全屏 panel"或"多个全屏页面"。
- 给根设置 `lui_stack_params` 后，顶层子节点按行/列排列。测试
  `test_root_stack` 验证了两行：`a` 在 `(0,0)`，`b` 在 `(0,14)`。

帧循环的顺序现在是：

```
lui_end_frame:
  1. 断言 current == root
  2. lui_node_prune      // 剪掉本帧没声明的节点
  3. lui_layout_run      // measure + arrange + world
  4. in_frame = false
```

剪枝必须在布局之前：如果先布局再剪枝，会白算一遍即将被释放的子树。
paint 在第 6 章接上，届时顺序是剪枝 → 布局 → paint。

`lui_layout_run` 是公开的，测试或工具可以手动调用；正常使用不需要，因为
`lui_end_frame` 会自动调用。重复调用是安全的（布局是纯写入，不会累积）。

## 5.7 参数所有权

`lui_layout.data` 是一个 `void*`，框架**不拷贝、不释放**：

```c
lui_stack_params params = lui_stack_params_default();
params.gap = 8.0f;

lui_node_set_layout(node, &lui_layout_stack_iface, &params);
```

`params` 必须在节点使用期间保持有效。本章的测试把 `params` 放在测试函数
的栈上，生命周期覆盖整帧。以后控件（button/panel）会把自己的布局参数放在
控件结构体里，而控件结构体跟着节点走，生命周期自然一致。

如果参数是动态分配的，释放责任在调用者。框架不会在剪枝时调用 free，因为
它不知道 `data` 指向什么类型。

## 5.8 测试覆盖了什么

`tests/test_layout.c` 有 7 个测试：

1. **`test_layout_none`**：none 叶子的 `rect` 被 overlay 拉满；`measure` 在
   无约束时返回 `preferred_size`，有约束时收缩。
2. **`test_layout_stack_vertical`**：padding=10、gap=8 的两个子节点位置正确；
   无约束 measure 返回 120×78。
3. **`test_layout_main_align`**：横向居中，剩余空间 745，偏移 372.5。
4. **`test_layout_cross_align`**：纵向 stretch 拉满宽度；横向 center 在 600
   高里居中。
5. **`test_layout_nested`**：嵌套 stack 的相对坐标与 `world_rect` 累加；
   outer/inner 的无约束 measure 分别是 82×40 和 62×20。
6. **`test_layout_viewport_offset`**：`base_clip` 原点为 `(100,50)` 时，
   `root.world_rect` 和顶层子节点的 world 都平移。
7. **`test_root_stack`**：根设置 stack 后，顶层子节点按纵向排列。

每个测试最后都检查统计分配器的 `live_allocs == 0`，确认布局本身不引入泄漏
（布局只写字段，不分配内存）。

## 5.9 检查点

合上教程，试着回答：

1. 为什么 measure 要自底向上，arrange 要自顶向下？
2. `rect` 和 `world_rect` 分别相对谁？为什么不在 arrange 里直接算 world？
3. `preferred_size` 为什么不能复用 `rect` 来存？
4. 纵向 stack 的交叉轴是哪一根？`cross_align = STRETCH` 改的是哪个字段？
5. 为什么给子节点分配矩形时要减去自己的 `rect.x/y`？
6. 如果 `lui_end_frame` 先布局再剪枝，会发生什么？
7. 根节点的默认 overlay 语义是什么？怎么改成纵向排列？

### 练习

1. 给 stack 增加 `main_align = STRETCH` 的语义：把剩余空间平均分给子节点
   （相当于简单的 flex-grow）；写测试验证。
2. 实现 `lui_layout_overlay`：所有子节点叠在同一个矩形里，支持
   start/center/end 对齐。用它替换根节点的默认 overlay 逻辑。
3. 实现 `lui_layout_grid` 的雏形：固定列数，按行排列。
4. 给 stack 增加 `cross_align = BASELINE` 的占位枚举，但先不实现；讨论为什么
   文本基线需要字体信息。
5. 写一个两帧测试：第一帧子节点 `preferred_size = 100×20`，第二帧改成
   200×40，断言 `rect` 跟着变，而不是停留在第一帧。
6. 把 `stack_arrange` 的两次 measure 改成一次（在帧 arena 里缓存子节点尺寸），
   比较代码复杂度和可读性。

## 本章不做什么

- **不做 flex 的全部特性**：没有 flex-grow / flex-shrink / basis，也没有
  主轴 stretch。
- **不做文本换行**：文本尺寸要等第 8 章的 `lui_font_iface`。
- **不做 grid / overlay 内置布局**：本章只有 none + stack；overlay 目前是
  根节点的特殊默认行为。
- **不做布局缓存**：每帧全量 measure / arrange；第 15 章再按脏标记优化。
- **不做滚动**：`scroll_view` 的偏移和裁剪在第 9、10 章。
- **不做样式驱动的 padding**：第 7 章会把样式解析出的 padding 写进布局参数。

下一章把布局结果翻译成绘制命令：先序 paint 遍历、裁剪栈、`panel` 和
`label`，第一次让一棵树在空后端上"画"出来。
