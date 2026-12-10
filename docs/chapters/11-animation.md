# 第 11 章：通道动画与运动曲线

## 本章目标

前几章的界面是"每帧重新算一遍"的：鼠标移上去，按钮立刻换色；面板展开，高度
立刻跳变。真实界面里，状态变化通常需要一小段过渡。本章给框架加一层**通道动画**：

> 一个节点有若干可动画的标量/颜色通道；动画只负责在固定时长内把通道从起点
> 推到目标，布局、样式、paint 在每帧照常读取通道的当前值。

学完本章，你应该能解释：

1. 为什么动画按"节点 + 通道"组织，而不是给控件加一个 `animate()` 方法；
2. 完成、重定向、完成回调分别发生在什么时刻；
3. 为什么动画必须在布局之前推进；
4. `w/h` 通道怎样真正改变布局，而不只是缩放绘制结果；
5. `color` 与 `opacity` 的区别；
6. 为什么 spring 要用固定 dt 才能稳定复现。

## 0. 先跑起来

```bat
build.bat
build\bin\Debug\liveui_tests.exe
build\bin\Debug\null_backend.exe
```

现在有十五组测试，新增 `motion` 与 `animation`：

```
[ RUN ] motion
[ OK  ] motion
[ RUN ] animation
[ OK  ] animation

15 test function(s), 0 failed, 0 check failure(s)
```

空后端示例仍是 16 条命令：示例没有启动动画，通道都停在自己的基础值上。

## 11.1 通道模型

`lui_channel` 定义在 `lui_anim.h`：

| 通道 | 写入哪里 | 消费方 |
| --- | --- | --- |
| `LUI_CHANNEL_X` / `LUI_CHANNEL_Y` | `node->offset` | `update_world` 平移 `world_rect` |
| `LUI_CHANNEL_W` / `LUI_CHANNEL_H` | `node->anim_size`（带 mask） | `node_preferred` 覆盖 preferred size |
| `LUI_CHANNEL_OPACITY` | `node->opacity` | style 解析后乘到颜色 alpha |
| `LUI_CHANNEL_COLOR` | `node->color`（带 `color_valid`） | style 解析后覆盖背景 |

每个节点有固定数量的动画槽：

```c
typedef struct lui_anim_slot {
    const lui_motion_iface* iface;
    lui_motion motion;
    float target;
    bool active;
    lui_anim_done_fn on_complete;
    void* user;
} lui_anim_slot;
```

一个通道同一时刻最多一个动画。没有动画的通道直接读节点的基础值（`preferred_size`、
`offset`、`opacity`），所以静态界面没有任何额外开销。

`w/h` 用一个 `anim_size_mask` 记录"当前覆盖了哪一维"。布局测量 preferred size 时：

```c
static lui_vec2 node_preferred(const lui_node* node) {
    lui_vec2 size = node->preferred_size;
    if (node->anim_size_mask & (1u << LUI_CHANNEL_W)) {
        size.x = node->anim_size.x;
    }
    if (node->anim_size_mask & (1u << LUI_CHANNEL_H)) {
        size.y = node->anim_size.y;
    }
    return size;
}
```

这就是"高度动画驱动布局"的关键：动画改变的是布局的输入，而不是绘制结果。

## 11.2 运动接口

运动曲线只关心一个标量从 `from` 到 `to`：

```c
typedef struct lui_motion {
    float from;
    float to;
    float duration;
    float elapsed;
    float value;
    float velocity; /* spring 用 */
    bool active;
} lui_motion;

typedef struct lui_motion_iface {
    const char* name;
    void (*start)(lui_motion* motion, float from, float to, float duration);
    bool (*step)(lui_motion* motion, float dt, float* out);
} lui_motion_iface;
```

`step` 的返回值表示"这一步之后是否仍在运动"：

- 还在运动：返回 `true`，`*out` 是当前值；
- **刚好完成**：返回 `false`，但 `*out` 仍然是终点值；
- 已经停止：返回 `false`，不会写 `*out`。

这个"最后一步返回 false 但仍输出终点"的约定很容易写错第一步实现；本章的
`motion` 测试专门覆盖了它。

内置三条曲线：

1. **linear**：`value = from + (to - from) * t`。
2. **ease**：三次缓入缓出：
   ```c
   t < 0.5  ? 4*t*t*t : 1 - powf(-2*t + 2, 3) / 2
   ```
3. **spring**：半隐式临界阻尼弹簧，`omega = 10 / duration`；
   `settle < 0.001` 或 `elapsed > 5 * duration` 时强制结束。

`duration <= 0` 或 `from == to` 时立即完成，`motion.active = false`，`value = to`。
对调用者来说，"立即完成"和"播完"走同一条写回路径，只是发生在同一帧。

## 11.3 启动、重定向与完成

启动接口：

```c
typedef struct lui_animate_params {
    const lui_motion_iface* motion; /* NULL：ctx->motion 或内置 ease */
    float duration;                 /* 默认 0.2s */
    lui_anim_done_fn on_complete;
    void* user;
} lui_animate_params;

bool lui_animate(lui_context* ctx, lui_node* node, uint32_t channel,
                 float target, const lui_animate_params* params);

bool lui_animate_color(lui_context* ctx, lui_node* node, lui_color target,
                       const lui_animate_params* params);
```

用法：

```c
/* 面板展开：高度 50 -> 150，250ms 缓动 */
lui_animate(ctx, panel, LUI_CHANNEL_H, 150.0f,
            &(lui_animate_params){&lui_motion_ease_iface, 0.25f, NULL, NULL});

/* 按钮背景平滑过渡 */
lui_animate_color(ctx, button, hover_bg,
                  &(lui_animate_params){NULL, 0.15f, NULL, NULL});
```

几个语义：

- **重定向**从当前值开始，而不是从旧目标开始。若动画还在 75，改目标到 0，
  新的曲线从 75 出发，不会先跳到 100 再回落。
- **完成回调**在写回基础值之后调用；回调里可以再启动下一段动画。
- `lui_animate` 拒绝 `LUI_CHANNEL_COLOR`，颜色必须用 `lui_animate_color`。
- 动画在**声明阶段**启动时，不会立刻推进；它要等到下一次 `begin_frame`。
  唯一的例外是 `duration <= 0`，它在启动函数里立即写回并触发回调。

颜色动画的起点优先用上一帧 style 解析出的背景；如果上一帧背景还是透明的
（例如动画在第一帧就启动），会退回节点的 `style_override.background`。
进度仍然是 0..1 的标量，目标颜色逐分量插值；`opacity` 则是在 style 解析后
整体乘到 alpha 上，两者可以叠加。

## 11.4 帧循环中的位置

`begin_frame` 的顺序在本章固定为：

```c
/* 1. 命中测试：用上一帧的几何，算出 hot */
/* 2. 松开/空白点击时清理 active / focus */
/* 3. frame_index++、frame arena reset、draw list reset */
/* 4. lui_anim_run(ctx)：推进所有活动通道 */
/* 5. current = &ctx->root，in_frame = true */
```

然后在声明阶段：

```c
lui_node_begin(ctx, id);   /* 读通道值、安装样式/布局/绘制 */
...
lui_node_end(ctx);
```

`end_frame` 里依次：

1. 剪枝未访问节点；
2. `lui_style_run`：解析样式，应用 `color`/`opacity`；
3. `lui_layout_run`：measure/arrange，`w/h` 动画在这里生效；
4. `lui_paint_run`：生成命令。

顺序很重要：

- 动画必须在**布局前**推进，`w/h` 才能改变本帧的 measure；
- 命中测试必须在动画前，因为鼠标是按上一帧看到的位置点的；
- 样式解析在布局后、paint 前，颜色和透明度只影响绘制。

这也解释了"一帧延迟"：在声明阶段调用的 `lui_animate` 只登记动画，本帧的
布局仍然读登记前的通道值。

## 11.5 写回：尺寸、偏移与颜色

| 通道 | 每步写入 | 完成时额外做 |
| --- | --- | --- |
| `X` / `Y` | `node->offset` | 无 |
| `W` / `H` | `node->anim_size`，置 mask | 写 `preferred_size`，清 mask |
| `OPACITY` | `node->opacity`（clamp 0..1） | 无 |
| `COLOR` | `node->color`，`color_valid = true` | 写目标色，`color_valid` 保持 |

`w/h` 完成时把目标写进 `preferred_size`，这样下一帧即使没有动画，布局也能保持
终点。注意：如果控件在每帧声明时都把 `preferred_size` 重设成旧值，就会覆盖这次
写回。内置控件目前都采用"每帧重设 preferred"的写法，所以对它们做尺寸动画时，
要么让动画目标与声明值一致，要么在完成回调里同步自己的基准值。

`opacity` 会影响该节点及其子树的所有颜色（背景、文本、边框）。`color` 只覆盖
当前节点的背景；文本色仍由 `style->color` 决定。

## 11.6 测试：运动与动画

`tests/test_motion.c` 用固定 dt 验证曲线本身：

- linear：1 秒 0→100，dt=0.25 依次得到 25、50，最后一步 0.5 返回 `false`、值 100；
- ease：0.25/0.5/0.75 得到 6.25/50/93.75；
- spring：0→1、duration 0.5、dt=1/60，600 步内收敛且终点为 1；
- immediate：duration=0 与 from==to 都立即完成。

`tests/test_animation.c` 验证动画与帧循环的集成：

1. **高度驱动布局**：面板 50→150，0.2s linear，dt=0.1；第 2 帧 `rect.h=100`，
   第 3 帧 `rect.h=150`，完成回调恰好一次；
2. **重定向**：100 目标在半程（75）改为 0，下一帧从 75 继续，不跳变；
3. **颜色**：红→蓝，逐帧得到红、50% 紫、蓝；
4. **opacity + offset**：透明度 1→0.5、X 0→20，绘制命令的 alpha 与
   `rect.x` 分别按进度变化。

## 11.7 检查点

```bat
build\bin\Debug\liveui_tests.exe
build\bin\Release\liveui_tests.exe
```

两组构建都应 0 警告，15/15 测试通过。

本章交付的契约：

- `lui_motion_iface` 可替换，`ctx->motion` 提供默认曲线；
- 每个节点每个通道一个动画槽，重定向从当前值出发；
- 动画在 `begin_frame` 推进、在布局前生效；
- `w/h` 改变布局输入，`x/y` 只平移 `world_rect`，颜色/透明度只影响样式解析；
- 所有分配仍走 `lui_allocator`，动画本身不分配内存。

检查点里的"按钮 hover 平滑过渡"目前需要控件自己调用 `lui_animate_color`：
内置 `button` 仍使用离散的状态色，避免把动画策略硬编码进控件。你可以在
自定义控件里保存上一帧的 `state`，状态变化时启动一段颜色动画——这正是下一
节练习。

## 11.8 练习

1. 给 `lui_button` 加 hover 颜色动画：用 `node->style.background` 作为起点，
   在 `state` 从普通变悬停时调用 `lui_animate_color`。
2. 用 `spring` 做面板展开，观察不同 duration 下的过冲与收敛。
3. 给 `lui_animate` 加延迟参数：在完成回调/帧计时里延后启动。
4. 做一个"尺寸动画 + 内容滚动"的组合：面板高度动画期间，内部 `scroll_view`
   的 `content_size` 每帧都在变。

## 下一章

第 12 章：焦点与键盘导航。我们会把 `focus_id` 从"点击时顺手设置"升级成
可遍历的焦点顺序，支持 Tab/Shift+Tab、焦点环、Enter/Space 激活和节点删除后的
焦点回退。
