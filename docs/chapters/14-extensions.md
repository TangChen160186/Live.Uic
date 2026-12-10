# 第 14 章：可扩展性——不修改框架的四种扩展

## 本章目标

前 13 章把"框架"和"示例"分开：`liveui` 只提供树、布局、样式、文本、动画、
绘制命令和基础控件；OpenGL 后端只是 `examples/` 里的消费者。本章要验证
一个更强的承诺：

> 只使用公共头文件和回调，就能实现框架里不存在的布局、样式、运动曲线和
> 控件——不需要改 `src/` 里的任何一行代码。

本章的四种扩展都写在 `tests/test_extensions.c` 里：

1. 环形布局 `ring`；
2. 按 ID 奇偶交替背景色的样式解析器 `zebra`；
3. 先停半程、后跳终点的运动曲线 `step`；
4. 一个自定义 `gauge` 控件，发出 `LUI_DRAW_CUSTOM` 命令。

学完本章，你应该能解释：

1. `lui_layout_iface` 的 `measure` / `arrange` 各自负责什么；
2. 自定义布局为什么必须自己写 `node->rect`，子节点矩形为什么相对父节点；
3. 自定义样式解析器如何复用默认主题，再覆盖少量字段；
4. `lui_motion_iface` 的 `start` / `step` 契约，以及"最后一步返回 false"的含义；
5. 自定义负载为什么必须从 frame arena 分配；
6. 自定义控件怎样只靠 `node->paint` 和 `lui_draw_custom` 存在。

## 0. 先跑起来

```bat
build.bat
build\bin\Debug\liveui_tests.exe
```

现在有十七组测试，新增 `extensions`：

```
[ RUN ] focus
[ OK  ] focus
[ RUN ] extensions
[ OK  ] extensions

17 test function(s), 0 failed, 0 check failure(s)
```

本章不改变库的绘制结果，空后端示例仍是 16 条命令。

## 14.1 扩展点总览

| 扩展点 | 公共接口 | 注册位置 |
| --- | --- | --- |
| 布局 | `lui_layout_iface { measure, arrange }` | `node->layout` |
| 样式 | `lui_style_iface { resolve }` | `context_desc.style` / `ctx->style` |
| 运动 | `lui_motion_iface { start, step }` | `lui_animate_params.motion` / `context_desc.motion` |
| 绘制命令 | `lui_draw_custom` | paint 回调里直接入队 |
| 控件 | `lui_node_begin/end` + `node->paint` + `node->user` | 任意声明位置 |

这五个接口都不暴露内部结构体，也不要求控件继承什么东西。

## 14.2 自定义布局：环形

`lui_layout.h` 只要求两个函数：

```c
typedef struct lui_layout_iface {
    const char* name;
    lui_vec2 (*measure)(lui_node* node, lui_vec2 available);
    void (*arrange)(lui_node* node, lui_rect final_rect);
} lui_layout_iface;
```

环形布局的参数放在节点自己的 `layout.data` 里：

```c
typedef struct ring_params {
    float radius;
    float start_angle;
} ring_params;

static lui_vec2 ring_measure(lui_node* node, lui_vec2 available) {
    ring_params* p = (ring_params*)node->layout.data;
    LUI_UNUSED(available);
    return lui_v2(p->radius * 2.0f, p->radius * 2.0f);
}

static void ring_arrange(lui_node* node, lui_rect final_rect) {
    ring_params* p = (ring_params*)node->layout.data;
    node->rect = final_rect;              /* 自己的矩形必须自己写 */
    if (!p) {
        return;
    }

    int count = 0;
    for (lui_node* child = node->first_child; child; child = child->next_sibling) {
        count += 1;
    }
    if (count == 0) {
        return;
    }

    const float tau = 6.28318530718f;
    const float cx = final_rect.w * 0.5f; /* 子节点坐标相对父节点局部原点 */
    const float cy = final_rect.h * 0.5f;

    int index = 0;
    for (lui_node* child = node->first_child; child; child = child->next_sibling) {
        lui_vec2 size = lui_layout_measure(child, lui_v2(-1.0f, -1.0f));
        float angle = p->start_angle + tau * (float)index / (float)count;
        lui_rect r = lui_rect_make(cx + cosf(angle) * p->radius - size.x * 0.5f,
                                   cy + sinf(angle) * p->radius - size.y * 0.5f,
                                   size.x, size.y);
        child->rect = r;
        lui_layout_arrange(child, r);
        index += 1;
    }
}

static const lui_layout_iface ring_layout = {"ring", ring_measure, ring_arrange};
```

有两个容易踩的坑：

- `arrange` 必须设置 `node->rect = final_rect`。框架不会替自定义布局写自己的
  矩形；漏掉它，节点尺寸会一直是 0。
- 子节点矩形是**父节点局部坐标**，不是屏幕坐标。所以圆心用
  `final_rect.w * 0.5f`，而不是 `final_rect.x + final_rect.w * 0.5f`；
  `final_rect.x/y` 只在父节点自己的坐标系里有意义。

测试里 root 的 overlay 把 ring 撑满 200×200，四个 20×20 子节点放在半径 80
的圆周上，因此矩形依次是 `(170,90)`、`(90,170)`、`(10,90)`、`(90,10)`。

## 14.3 自定义样式：斑马

`lui_style_iface.resolve` 的职责是"从父样式、实例覆盖和状态，算出一份完整
样式"。自定义实现可以先调默认实现，再改少量字段：

```c
static void zebra_resolve(lui_context* ctx, lui_node* node, uint32_t state,
                          const lui_style* parent, lui_style* out) {
    lui_style_default_iface()->resolve(ctx, node, state, parent, out);
    if ((node->id & 1u) == 0u) {
        lui_style_set_background(out, lui_color_rgba_f(0.10f, 0.12f, 0.16f, 1.0f));
    } else {
        lui_style_set_background(out, lui_color_rgba_f(0.24f, 0.26f, 0.32f, 1.0f));
    }
}

static const lui_style_iface zebra_style = {"zebra", zebra_resolve};
```

安装方式：

```c
lui_context_desc desc;
memset(&desc, 0, sizeof(desc));
desc.base_clip = lui_rect_make(0.0f, 0.0f, 200.0f, 200.0f);
desc.style = &zebra_style;
lui_context* ctx = lui_context_create(&desc);
```

`resolve` 返回的样式必须把 `set_mask` 补全；调用默认实现后已经满足。测试用
显式 ID 2 和 3 声明两个节点，断言背景分别落在两个色值上。

## 14.4 自定义运动：step

`lui_motion_iface` 只有两个回调：

```c
typedef struct lui_motion_iface {
    const char* name;
    void (*start)(lui_motion* m, float from, float to, float duration);
    bool (*step)(lui_motion* m, float dt, float* out);
} lui_motion_iface;
```

`step` 返回 `true` 表示动画仍在进行；返回 `false` 时 `*out` 仍然必须是最终值。
`step` 的职责是推进内部状态并写 `out`，不是写节点：

```c
static void step_start(lui_motion* m, float from, float to, float duration) {
    m->from = from;
    m->to = to;
    m->duration = duration;
    m->elapsed = 0.0f;
    m->value = from;
    m->velocity = 0.0f;
    m->active = true;
}

static bool step_step(lui_motion* m, float dt, float* out) {
    m->elapsed += dt;
    if (m->elapsed < m->duration * 0.5f) {
        *out = m->from;
    } else {
        *out = m->to;
    }
    m->value = *out;
    if (m->elapsed >= m->duration) {
        m->active = false;
        return false;
    }
    return true;
}

static const lui_motion_iface step_motion = {"step", step_start, step_step};
```

把曲线装到 context 默认值，或每次动画单独指定：

```c
lui_context_desc desc;
/* ... */
desc.motion = &step_motion;              /* 默认曲线 */
lui_context* ctx = lui_context_create(&desc);

lui_animate_params ap;
memset(&ap, 0, sizeof(ap));
ap.duration = 1.0f;                      /* 默认是 0.2 秒，别忘了改 */
lui_animate(ctx, node, LUI_CHANNEL_X, 100.0f, &ap);
```

测试验证两件事：直接调用 `step` 在 0.25s/0.25s 后分别得到 0 和 100；通过
`LUI_CHANNEL_X` 驱动节点，在第三帧 `world_rect.x == 100`。

## 14.5 自定义控件：gauge 与自定义命令

一个控件不需要注册表，也不需要基类。它只需要：

1. `lui_node_begin` 声明节点；
2. 设置 `node->preferred_size`、`node->user`、`node->paint`；
3. `lui_node_end` 结束声明。

gauge 的 paint 回调先画背景，再发一条自定义命令：

```c
typedef struct gauge_payload {
    uint32_t count;
    float width;
    lui_vec2 points[2];
} gauge_payload;

static void gauge_paint(lui_node* node, lui_paint_ctx* ctx) {
    gauge_state* g = (gauge_state*)node->user;
    if (!g) {
        return;
    }
    float value = g->value < 0.0f ? 0.0f : (g->value > 1.0f ? 1.0f : g->value);

    lui_paint_rect_border(ctx, node->world_rect,
                          lui_color_rgba_f(0.08f, 0.09f, 0.12f, 1.0f), 4.0f,
                          1.0f, lui_color_rgba_f(0.25f, 0.28f, 0.36f, 1.0f));

    gauge_payload* payload = (gauge_payload*)lui_arena_alloc(
        &ctx->context->frame_arena, sizeof(*payload), LUI_ALIGNOF(gauge_payload));
    if (!payload) {
        return;
    }
    float x = node->world_rect.x + 2.0f;
    float y = node->world_rect.y + node->world_rect.h * 0.5f;
    float width = node->world_rect.w - 4.0f;
    payload->count = 2;
    payload->width = 3.0f;
    payload->points[0] = lui_v2(x, y);
    payload->points[1] = lui_v2(x + width * value, y);

    (void)lui_draw_custom(ctx->draw_list, node->world_rect, GAUGE_CUSTOM_ID,
                          payload, (uint32_t)sizeof(*payload),
                          lui_color_rgba_f(0.76f, 0.80f, 0.90f, 1.0f));
}
```

命令结构里，`data` 是裸指针，`count` 在 `LUI_DRAW_CUSTOM` 下表示负载字节数：

```c
lui_draw_cmd* cmd = &ctx->draw_list.cmds[1];
cmd->kind == LUI_DRAW_CUSTOM;
cmd->custom_id == GAUGE_CUSTOM_ID;
cmd->count == sizeof(gauge_payload);
cmd->data == payload;
```

负载必须活到 `end_frame` 之后、后端消费完之前。因为 draw list 只保存指针，
最方便的做法是从当前帧的 `frame_arena` 分配；`begin_frame` 会统一回收。
不要用局部变量或每帧 malloc。

## 14.6 框架没有为扩展增加任何东西

本章没有修改 `src/`。四个扩展只依赖：

- `lui_layout_iface` / `lui_style_iface` / `lui_motion_iface` 的函数指针；
- `lui_node` 的公开字段 `layout`、`preferred_size`、`user`、`paint`；
- `lui_draw_custom` 与 frame arena；
- context 的公开字段 `style`/`motion`/`draw_list`。

这正是"核心可抽离"的含义：框架提供的是**数据流和调用时机**，具体策略由
使用者决定。

## 14.7 检查点

- ring 的四个子节点矩形分别落在圆周的四个方向上；
- zebra 让相邻 ID 的背景色不同；
- step 运动在前半程不动、后半程到终点，最后一步返回 `false`；
- gauge 产生一条背景 `RECT` 和一条 `LUI_DRAW_CUSTOM`，负载里 `points[1].x`
  等于 `rect.x + 2 + (rect.w - 4) * value`；
- Debug / Release 都是 17 组测试全通过，0 警告。

## 练习

1. 把 ring 改成"螺旋布局"：半径随索引线性增加，角度递增。measure 应该返回
   多大？子节点重叠时怎么处理？
2. 给 gauge 增加一个 `lui_motion` 驱动的 `value` 动画：值变化时从旧值平滑到
   新值，而不是直接跳变。
3. 自定义一个 `LUI_DRAW_POLYLINE` 的约定，并让 gauge 发 polyline 而不是
   两个点。后端需要怎样消费 `data` 和 `count`？
4. 写一个自定义样式解析器，从外部主题表（数组/哈希表）按节点 ID 查颜色，
   并处理 hover/pressed 状态。
5. 思考：如果自定义布局在 `measure` 里递归测量子节点，会不会导致复杂度
   指数增长？框架的双重测量有什么取舍？
