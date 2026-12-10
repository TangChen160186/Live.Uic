# 第 7 章：样式系统

## 本章目标

第 6 章的 `panel` / `label` 把颜色、圆角、边框宽度写死在绘制回调里。
一旦要换主题、做 hover 反馈、或者让同一份控件代码在不同产品里长得不一样，
写死的外观就成了阻碍。

本章引入样式层：

> 样式是"带 `set_mask` 的属性包"。每个节点在布局之前解析出一份完整样式，
> paint 只读这份结果；属性的来源按"继承 → 实例覆盖 → 状态派生"叠加。

学完本章，你应该能解释：

1. 为什么样式要用 `set_mask`，而不是"零值即未设置"；
2. 解析顺序为什么是父 → 子，实例覆盖在继承之后；
3. `lui_state` 为什么是位掩码，组合状态怎么处理；
4. 样式的 `padding` 怎样进入布局，而颜色为什么不能；
5. 默认主题、默认解析器和上下文里的 `style` 策略三者是什么关系；
6. `panel` / `label` 怎样把写死的常量换成 `style_override`。

本章仍然只画矩形：文本、字体、hover 命中测试分别在后面的章节。

## 0. 先跑起来

```bat
build.bat
build\bin\Debug\liveui_tests.exe
build\bin\Debug\null_backend.exe
```

现在有九组测试：

```
[ RUN ] style
[ OK  ] style

9 test function(s), 0 failed, 0 check failure(s)
```

空后端的输出与第 6 章完全一样。这是刻意的：样式系统先做到"行为不变"，
再逐步把外观的所有权从控件搬到样式。

## 7.1 样式为什么是数据

先看 `lui_style` 的字段：

```c
typedef struct lui_style {
    uint64_t set_mask;

    lui_color background;
    lui_color color;
    lui_color border_color;
    float border_width;
    float radius;
    lui_inset padding;
    lui_font_id font;
    float font_size;
} lui_style;
```

它没有函数指针、没有节点指针、没有后端句柄。原因和布局一样：

- **可测试**：解析是纯数据变换，测试不需要创建窗口或 GL 上下文；
- **可组合**：主题、控件默认值、实例覆盖、状态派生都是对同一结构做合并；
- **可替换**：自定义 `lui_style_iface` 可以完全换一套规则，paint 不用改。

`lui_font_id` 目前只是 `uint64_t` 占位，第 8 章才会解释它指向什么。

### set_mask 解决"未设置"和"设为 0"

如果只用零值表示"没设置"，那么"把圆角设为 0"和"不设置圆角"就无法区分，
继承也就无从谈起。每个字段配一个 bit：

```c
enum {
    LUI_STYLE_BACKGROUND = 1u << 0,
    LUI_STYLE_COLOR = 1u << 1,
    // ...
    LUI_STYLE_ALL = (1u << 8) - 1u
};
```

`lui_style_merge(dst, src)` 只覆盖 `src` 置位的字段：

```c
lui_color theme_color = {0.86f, 0.88f, 0.92f, 1.0f};
lui_style base = {0};
lui_style_set_color(&base, theme_color); // base.set_mask |= COLOR
```

解析结束后的样式 `set_mask` 一定是 `LUI_STYLE_ALL`。后续 paint / 布局不再
关心"这个字段有没有值"，可以直接读。

## 7.2 解析顺序：继承 → 覆盖 → 状态

默认解析器只有三步：

```c
*out = parent ? *parent : *lui_style_default_theme();
if (node) {
    lui_style_merge(out, &node->style_override);
}
apply_state(out, state);
out->set_mask = LUI_STYLE_ALL;
```

对应三个来源：

1. **继承**：父节点已经解析完，子节点直接拷贝它，再按需覆盖。颜色、字号
   这类属性天然适合继承。
2. **实例覆盖**：控件在声明阶段把默认外观写进 `node->style_override`。
   调用者可以在 `panel_begin` 之后继续覆盖单个字段。
3. **状态派生**：hover / pressed / focused / disabled 是对已合并样式的
   调整，必须放在最后，否则实例覆盖会把状态颜色盖掉。

节点上有两份样式：

```c
lui_style style;          /* 本帧解析结果，paint 读它 */
lui_style style_override; /* 声明阶段写入的实例覆盖 */
```

`style_override` 在解析后保留，所以下一帧不用重新设置（但控件在
`*_begin` 里会重新安装自己的默认值，见 7.5）。

### 父样式从哪里来

`lui_style_run` 在 `end_frame` 里做一次先序遍历：

```c
static void resolve_subtree(lui_context* ctx, const lui_style_iface* iface,
                            lui_node* node, const lui_style* parent) {
    iface->resolve(ctx, node, LUI_STATE_NORMAL, parent, &node->style);
    for (lui_node* child = node->first_child; child;
         child = child->next_sibling) {
        resolve_subtree(ctx, iface, child, &node->style);
    }
}
```

根节点的 `parent` 是 `NULL`，所以从默认主题开始。遍历必须在布局之前，
原因见 7.4。

## 7.3 状态是位掩码

```c
typedef enum lui_state {
    LUI_STATE_NORMAL = 0,
    LUI_STATE_HOVERED = 1u << 0,
    LUI_STATE_PRESSED = 1u << 1,
    LUI_STATE_FOCUSED = 1u << 2,
    LUI_STATE_DISABLED = 1u << 3
} lui_state;
```

用位而不是枚举值，是因为真实控件会同时处于多个状态：一个获得键盘焦点的
按钮，鼠标悬停时是 `FOCUSED | HOVERED`，按下时是
`FOCUSED | HOVERED | PRESSED`。

默认解析器的优先级：

- `DISABLED` 覆盖一切：背景、文字、边框的 alpha 一起降低；
- 否则先处理 `FOCUSED`：边框提亮，宽度至少 1px；
- 再叠加 `HOVERED`：背景向白色插值 8%，文字 5%；
- 最后 `PRESSED`：背景向黑色插值 12%，视觉上"压下去"。

插值时保留原 alpha，否则透明背景的节点会在 hover 时突然出现一层灰雾。

```c
static lui_color mix_keep_alpha(lui_color from, lui_color to, float t) {
    lui_color mixed = lui_color_lerp(from, to, t);
    mixed.a = from.a;
    return mixed;
}
```

> 本章的 `lui_style_run` 对所有节点固定传 `LUI_STATE_NORMAL`。命中测试和
> 焦点要等第 9、12 章，届时只需要在调用前把节点状态算出来，解析器本身
> 不用改。

## 7.4 样式与布局的边界

样式原则上只描述外观，但有两个例外：`padding` 和 `font_size`。它们会
改变 measure 的结果，所以必须在布局之前解析。

`stack` 的内边距现在由两部分相加：

```c
static lui_inset stack_total_padding(const lui_node* node,
                                     const lui_stack_params* params) {
    lui_inset style_padding = node ? node->style.padding : lui_inset_all(0.0f);
    return lui_inset_make(params->padding.left + style_padding.left,
                          params->padding.top + style_padding.top,
                          params->padding.right + style_padding.right,
                          params->padding.bottom + style_padding.bottom);
}
```

为什么相加而不是覆盖？

- `layout.data` 是调用者提供的布局参数，表达"这个容器内部怎么排"；
- `style.padding` 是外观默认值，表达"这个控件留多少内边距"；
- 两者来源不同，相加让"默认内边距 + 局部调整"可以共存。

第 5 章的布局测试直接调用 `lui_layout_measure`，没有经过样式解析，
节点样式全零，所以行为不变。

颜色、圆角、边框宽度不影响布局：边框画在矩形内侧，不改变 `rect`。
这是本章"改变状态颜色不改变布局"的基础。

## 7.5 默认主题、策略与控件

三个概念不要混：

| 概念 | 位置 | 作用 |
| --- | --- | --- |
| 默认主题 | `lui_style_default_theme()` | 根节点解析的起点 |
| 默认策略 | `lui_style_default_iface()` | "继承 + 覆盖 + 状态"的实现 |
| 上下文策略 | `lui_context_desc.style` | 替换默认策略的入口 |

如果 `desc.style` 为 `NULL`，`lui_end_frame` 使用默认策略。自定义策略
可以完全忽略 `style_override`，例如从主题表里按控件类型查颜色。

控件把写死的常量搬进 `style_override`：

```c
lui_node* lui_panel_begin(lui_context* ctx, const char* key) {
    lui_node* node = lui_node_begin_str(ctx, key);
    // ...
    lui_style* style = &node->style_override;
    lui_style_set_background(style, PANEL_BG);
    lui_style_set_border(style, PANEL_BORDER, 1.0f);
    lui_style_set_radius(style, 4.0f);
    return node;
}
```

paint 只读解析结果：

```c
static void panel_paint(lui_node* node, lui_paint_ctx* ctx) {
    const lui_style* style = &node->style;
    lui_paint_rect_border(ctx, node->world_rect, style->background,
                          style->radius, style->border_width,
                          style->border_color);
}
```

`label` 同理：颜色和圆角来自样式，宽度估算仍然是第 6 章的占位逻辑。

注意：控件每次 `*_begin` 都会重新安装默认值，所以调用者要在
`panel_begin` **之后**覆盖字段。这是"默认值"而不是"一次性初始化"。

## 7.6 测试覆盖了什么

`tests/test_style.c` 有六组检查：

1. **默认主题**：`set_mask == ALL`、默认字号 14、背景透明；
2. **实例覆盖**：`style_override` 写入后，解析结果的对应字段生效，
   其他字段来自主题；
3. **继承与覆盖**：子节点继承父节点颜色；子节点自己的覆盖优先；
4. **状态派生**：hover 背景变亮、pressed 变暗、focused 边框变粗变亮、
   disabled alpha 降低；
5. **样式 padding 进入布局**：panel 设置 12px padding 后，label 的
   `rect` 从 (12,12) 开始；
6. **帧内不分配**：连续三帧复用同样的树，`alloc_calls` 和 `live_bytes`
   保持不变。

第 6 项是保留模式框架的重要约束：样式解析、布局、paint 都不应该每帧
申请内存。节点在第一次声明时分配，之后复用。

## 7.7 检查点

完成以下改动，确认你理解了数据流：

1. 把默认主题的 `font_size` 改成 16，重新编译。测试仍然通过吗？为什么？
2. 在 `tests/test_style.c` 里加一个 `FOCUSED | HOVERED` 的组合状态，
   验证边框和背景**同时**生效。
3. 给 `panel` 在 `lui_panel_begin` 里加默认 `padding = 8`，运行测试。
   哪个测试会失败？它说明了样式和布局的什么关系？
4. 写一个自定义 `lui_style_iface`，按节点 ID 的奇偶给背景两种颜色，
   通过 `lui_context_desc.style` 安装，观察 paint 输出。

### 练习

- 增加一个 `LUI_STYLE_OPACITY` 字段，补上 setter、merge、默认主题和
  状态派生，并让 `label` 的 paint 乘上它；
- 让 `lui_style_merge` 支持"只清除某个 bit"的辅助函数，并想清楚什么
  场景真的需要它；
- 把 `panel` 的默认颜色移到一个可替换的 `lui_theme` 结构里，思考它与
  `lui_style_iface` 的职责边界。

## 本章不做什么

- **不做过渡动画**：hover 颜色是瞬间切换的；插值动画在第 11 章。
- **不做 CSS 选择器/层叠**：没有优先级、没有 `!important`，只有固定的
  继承与覆盖顺序。
- **不做文本/字体**：`font_size` 已进入样式，但还没有消费它的排版代码。
- **不做命中测试**：`LUI_STATE_HOVERED` 现在只能由测试或未来的控件
  显式传入。
- **不做主题文件/热重载**：主题是编译期常量，序列化不在本章范围。
