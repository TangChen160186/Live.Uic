# 第 10 章：裁剪、嵌套滚动与命中测试

## 本章目标

第 9 章已经有 `CLIP` 标记和 `scroll` 字段，但裁剪还只是"某个节点自己的
矩形"：滚动容器把 `clip_rect = world_rect`，子节点照常收到命令，命中测试
是否越界全看调用者有没有再检查。

本章把裁剪变成**沿树传播的状态**：

> 每个 `CLIP` 节点计算"自己的矩形 ∩ 父裁剪"，子节点继承这个有效矩形；
> paint 按有效矩形压栈，命令入队时再与它求交；命中测试走同一套矩形。

学完本章，你应该能解释：

1. `rect`、`world_rect`、`clip_rect` 三者的区别；
2. 为什么有效裁剪是"交集"，而不是"最后一个 CLIP 节点的矩形"；
3. 为什么 `CLIP` 节点自己的背景在**压栈之前**画；
4. 为什么滚动只改 `world_rect`，不改 `rect`；
5. 为什么 `scroll_view` 的偏移 API 会有"一帧延迟"；
6. 为什么完全在裁剪外的子节点既没有命令，也不会被命中。

## 0. 先跑起来

```bat
build.bat
build\bin\Debug\liveui_tests.exe
build\bin\Debug\null_backend.exe
```

现在有十三组测试，新增 `clip`：

```
[ RUN ] clip
[ OK  ] clip

13 test function(s), 0 failed, 0 check failure(s)
```

空后端示例仍然是 16 条命令，但滚动容器里的文本命令已经带上了裁剪矩形：

```
[null_backend] 16 command(s), clip depth=0
...
#12 RECT   rect=(16,196 104x48) clip=(0,0 480x320) color=(0.06,0.07,0.09,0.85) radius=4.0 border=1.0
#13 TEXT   rect=(16,196 104x16) clip=(16,196 104x48) color=(0.60,0.64,0.72,0.40) texture=0 glyphs=13
#14 TEXT   rect=(16,212 104x16) clip=(16,196 104x48) color=(0.60,0.64,0.72,0.40) texture=0 glyphs=13
#15 TEXT   rect=(16,228 104x16) clip=(16,196 104x48) color=(0.60,0.64,0.72,0.40) texture=0 glyphs=13
```

## 10.1 三种矩形

| 字段 | 坐标系 | 谁写入 | 用途 |
| --- | --- | --- | --- |
| `node->rect` | 父节点内容坐标 | 布局 arrange | 下一帧的布局输入 |
| `node->world_rect` | 屏幕坐标 | `update_world` | 绘制、命中、裁剪 |
| `node->clip_rect` | 屏幕坐标 | `update_world` | 仅 `CLIP` 节点有意义的**有效裁剪** |

`world_rect` 由父原点和自己的 `rect` 累加，再减去父节点的 `scroll`：

```c
node->world_rect = lui_rect_make(node->rect.x + parent.x,
                                 node->rect.y + parent.y,
                                 node->rect.w, node->rect.h);
```

`clip_rect` 只在节点带 `LUI_NODE_FLAG_CLIP` 时写入；没有 `CLIP` 的节点
不维护裁剪，它只是继承父节点的有效裁剪。

## 10.2 有效裁剪沿树传播

`src/core/lui_layout.c` 把原来的"逐节点更新世界坐标"改成带父裁剪的递归：

```c
static void update_world_rec(lui_node* node, lui_vec2 parent_world_pos,
                             lui_rect parent_clip) {
    node->world_rect = ...;

    lui_rect child_clip = parent_clip;
    if (node->flags & LUI_NODE_FLAG_CLIP) {
        lui_rect clipped;
        if (lui_rect_intersect(parent_clip, node->world_rect, &clipped)) {
            node->clip_rect = clipped;
        } else {
            node->clip_rect = lui_rect_make(0.0f, 0.0f, 0.0f, 0.0f);
        }
        child_clip = node->clip_rect;
    }

    lui_vec2 child_parent = lui_v2(node->world_rect.x - node->scroll.x,
                                   node->world_rect.y - node->scroll.y);
    for (child...) {
        update_world_rec(child, child_parent, child_clip);
    }
}
```

这里有三个关键点：

1. **交集**：内层 `CLIP` 得到的是 `outer.clip_rect ∩ inner.world_rect`。
   如果只把 `clip_rect` 设成自己的 `world_rect`，内层就会"越出"外层。
2. **空集**：没有交集时写零矩形。之后所有子命令都会被剔除，但树结构
   和布局仍然完整，不需要提前 return。
3. **scroll 在交点之后**：先算自己的世界坐标，再决定子节点的父原点。
   滚动只改变子节点的 `world_rect`，不会回写 `rect`，所以下一帧重新
   布局时内容仍按未滚动的位置计算。

公开的 `lui_layout_update_world(node, parent)` 保留原签名，内部用一块
足够大的矩形当"无裁剪"调用；正常帧走 `lui_layout_run`，把 `base_clip`
作为根裁剪传下去。

## 10.3 paint：先画自己，再压栈

`src/core/lui_paint.c` 的 `paint_node` 按这个顺序处理 `CLIP` 节点：

```c
paint_self(node, ctx);          // 自己的背景：用父裁剪
bool pushed = true;
if (node->flags & LUI_NODE_FLAG_CLIP) {
    pushed = lui_paint_push_clip(ctx, node->clip_rect);
}
paint_children(node, ctx);      // 子树：用有效裁剪
if (pushed) {
    lui_paint_pop_clip(ctx);
}
```

为什么自己的背景要用**父裁剪**？因为 `world_rect` 本身一定在
`clip_rect` 之内，背景不需要再被自己裁一次；而子节点可能越界，必须
被裁。这样滚动容器的边框/背景完整，内容被切在视口里。

如果 `push_clip` 失败（空矩形或 32 层栈溢出），直接跳过子树：宁可不画，
也不要画出未裁剪的内容。

命令入队时，`lui_draw_list` 仍会拿 `rect` 与当前裁剪求交，完全在外面的
命令不会进入数组。所以"视口外的子节点不产生命令"是两层保证：
paint 提前跳过 + draw list 入队剔除。

## 10.4 通用裁剪容器

`lui_widgets.h` 新增一个没有背景的容器：

```c
lui_node* lui_clip_begin(lui_context* ctx, const char* key);
void lui_clip_end(lui_context* ctx);
```

它默认是纵向 stack，调用者可以在 `begin` 之后换布局、设尺寸。它和
`scroll_view` 的区别是：不画背景、不处理滚轮、没有 `scroll` 状态，
只提供"把子树裁到一个矩形"的能力。需要嵌套裁剪又不想引入滚动时用它。

## 10.5 滚动偏移 API

第 9 章的 `scroll_view` 只支持鼠标滚轮。本章补上程序化控制和读取：

```c
float lui_scroll_view_offset(const lui_node* node);
bool lui_scroll_view_set_offset(lui_node* node, float offset);
```

`set_offset` 会按当前 `content_size` 和 `world_rect` 夹取：

```c
float max_offset = node->content_size.y - node->world_rect.h;
if (max_offset < 0.0f) max_offset = 0.0f;
offset = clampf(offset, 0.0f, max_offset);
```

注意 **`content_size` 是上一帧 `arrange` 的结果**。如果在同一帧里刚把
子节点减少，`content_size` 还没更新，这次 `set_offset` 用的是旧值；
下一次 `begin` 才会按新内容夹取。这就是测试里"先设 44，下一帧内容变
28，再下一帧才回到 0"的原因。

`scroll_view_begin` 每帧都做同样的夹取，所以在内容变短后不会留下一个
过大的偏移；`set_offset` 只是把这个动作提前到帧外。

## 10.6 嵌套滚动与命中测试

命中测试沿用第 9 章的逆序递归，但每个节点都带父裁剪：

```c
static lui_node* hit_rec(lui_node* node, lui_vec2 pos, lui_rect clip) {
    if (node->flags & HIDDEN) return NULL;
    if (!lui_rect_contains(clip, pos)) return NULL;
    if (node->flags & CLIP) {
        clip = intersect(clip, node->world_rect);   // 子节点用新裁剪
    }
    for (child 逆序) {
        lui_node* hit = hit_rec(child, pos, clip);
        if (hit) return hit;
    }
    if ((node->flags & INTERACTIVE) && !(node->flags & DISABLED) &&
        lui_rect_contains(node->world_rect, pos)) {
        return node;
    }
    return NULL;
}
```

因此"点在控件矩形内、但控件被外层裁掉"不会命中。测试用两层裁剪验证：

```
outer: (10,10 120x70)   -> clip (10,10 120x70)
inner: (10,10 100x100)  -> clip (10,10 100x70)
button: (10,58 64x28)   -> 文本 y=64..80
```

`y=72` 在裁剪内，命中按钮；`y=84` 仍在按钮矩形内，但在外层裁剪外，
`hot_id == LUI_ID_NONE`。

## 10.7 测试：三组新用例

`tests/test_clip.c` 注册为第 13 组：

1. `test_nested_clip`：两层 `lui_clip_begin`，断言有效裁剪、6 条命令的
   `clip` 字段、裁剪内/外两次命中测试。
2. `test_scroll_offset_api`：3 个按钮让内容高 84、视口 40，`set_offset`
   夹到 44；减到 1 个按钮后，下一帧内容 28，再下一帧偏移回到 0；
   非滚动节点返回 `false`。
3. `test_nested_scroll`：外层滚动视口 40、内容 72，内层滚动内容 48；
   内层有效裁剪只有 8 像素高。命令数是 6（两个滚动容器的背景 +
   可见文本），最后的文本命令 `clip` 高 8。

`lui_end_frame` 每次都检查 `ctx->draw_list.clip_depth == 0`：裁剪栈必须
在帧内配平。

## 10.8 检查点

合上教程，试着回答：

1. 为什么内层 `clip_rect` 不能直接等于 `inner->world_rect`？
2. 如果 `CLIP` 节点自己的背景也用有效裁剪，会出现什么现象？
3. 滚动一个已经滚到底的容器，`world_rect` 和 `rect` 分别有没有变化？
4. 为什么 `scroll_view_set_offset` 不能在同一帧立刻反映新的内容尺寸？
5. 一个节点被剪掉后，它的子节点还会执行 paint 回调吗？命中测试呢？

## 10.9 练习

1. 给 `scroll_view` 加一个"滚动条"：在 paint 里根据
   `content_size/world_rect` 画一条轨道和滑块，滑块位置由
   `lui_scroll_view_offset` 计算。
2. 用 `lui_clip_begin` 做一个"横向裁剪"的跑马灯容器：内容布局宽度
   超出视口，但只显示中间一段。提示：需要给 `scroll` 增加 x 分量。
3. 在 `test_nested_scroll` 里把外层 `scroll` 偏移设成 20，重新计算
   内层的 `world_rect` 和有效裁剪，并补一条命中测试。
4. 让 `lui_clip_begin` 支持 `border` 样式，观察"边框在裁剪内、内容在
   裁剪外"时的绘制顺序。

## 下一章

第 11 章：动画。状态变化（hover、展开、滚动惯性）不再瞬间跳变，
`lui_motion_iface` 提供线性、cubic ease、spring，通道覆盖位置/尺寸/
透明度/颜色。
