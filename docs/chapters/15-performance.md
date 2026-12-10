# 第 15 章：性能与调试——把框架用到真实项目

## 本章目标

前 14 章把功能做完了：树、布局、样式、文本、控件、动画、焦点、后端和扩展。
但"能跑"不等于"能用在真实项目里"。本章补三件事：

1. 减少每帧的分配与重复测量；
2. 给 draw list 预留容量，避免第一帧扩容；
3. 提供能解释"这一帧到底发生了什么"的统计和覆盖层。

学完本章，你应该能解释：

1. 节点池为什么做成**可选**，以及 `node_pool_block_size` 的所有权边界；
2. 布局测量缓存为什么只在**一帧内**有效，跨帧缓存为什么需要额外的脏标记；
3. `draw_capacity` / `lui_context_reserve_draw_list` 解决的是什么问题；
4. `lui_debug_collect` 的字段含义，以及覆盖层为什么必须在 `end_frame` 之后追加；
5. 1 万节点基准为什么用 100×100 的树，而不是 1 万个兄弟节点。

## 0. 先跑起来

```bat
build.bat
build\bin\Debug\liveui_tests.exe
```

现在有十八组测试，新增 `perf`：

```
[ RUN ] extensions
[ OK  ] extensions
[ RUN ] perf
[ OK  ] perf

18 test function(s), 0 failed, 0 check failure(s)
```

`perf` 会打印一组基准数据（下一节解释）：

```
[perf] 1000 nodes, no pool: 1000 alloc calls
[perf] 1000 nodes, pool block 128: 9 alloc calls
[perf] 10000 nodes x 3 frames: 17.00 ms total, 5.67 ms/frame   (Debug)
[perf] churn 500 nodes: alloc calls stable at 11
```

Release 下同样的 10100 节点是 8.00 ms / 3 帧（约 2.67 ms/帧）。

> 数字只用于同一台机器上的前后对比，不是跨机器承诺。Debug 构建包含断言，
> 比 Release 慢是正常的。

## 15.1 优化的顺序

性能问题通常按这个顺序出现：

1. **分配次数**：每帧创建/销毁几千个节点，逐节点 `malloc/free` 很贵；
2. **重复计算**：同一个子节点在布局里被 measure 两次、三次；
3. **扩容抖动**：draw list 从 64 条开始增长，前几帧反复 realloc；
4. **看不见的问题**：没有统计，只能猜。

本章对应给出四个工具：节点池、帧内测量缓存、容量预留、调试统计。
它们都不改变 UI 的语义，只是把重复工作去掉。

## 15.2 可选节点池

### 15.2.1 为什么是"可选"

节点默认仍然逐个从 `lui_allocator` 分配。打开节点池只需要一个字段：

```c
lui_context_desc desc;
memset(&desc, 0, sizeof(desc));
desc.allocator = &allocator;
desc.base_clip = lui_rect_make(0.0f, 0.0f, 960.0f, 600.0f);
desc.node_pool_block_size = 128; /* 0 = 关闭；128 = 每块 128 个节点 */
lui_context* ctx = lui_context_create(&desc);
```

保持默认关闭有两个原因：

- 不是所有项目都需要池；小 UI 逐节点分配更简单，也更容易定位泄漏；
- 现有测试里有对"精确分配次数"的断言，池会改变这些数字。新能力不应该
  悄悄改变旧契约。

### 15.2.2 结构

池的内部结构在 `src/core/lui_node.c` 里：

```c
typedef struct node_block {
    struct node_block* next;
    uint32_t used;
    uint32_t capacity;
    lui_node nodes[]; /* flexible array */
} node_block;

typedef struct node_pool {
    node_block* blocks;
    lui_node* free_list;
    uint32_t block_size;
} node_pool;
```

- 第一次需要节点时分配一个 `node_pool`；
- 块用 flexible array 一次分配 `block_size` 个 `lui_node`，节点地址在块内连续；
- `node_create` 先从 `free_list` 取；没有空闲节点才在最后一个块里 `used++`，
  块满了再申请新块；
- `destroy_subtree` 不再 `free`，而是把节点挂回 `free_list`（复用
  `next_sibling` 作为链指针）；
- `lui_context_destroy` 先 `lui_node_destroy_all` 把节点收回 free_list，
  再 `lui_node_pool_destroy` 释放所有 block。

节点指针在 block 生命周期内稳定，因此"帧内指针稳定"的约定没有被破坏。

### 15.2.3 数字

同样声明 1000 个节点：

| 配置 | allocator 调用次数 |
| --- | ---: |
| 逐节点分配 | 1000 |
| 节点池 block=128 | 9（1 个 pool + 8 个 block） |

频繁增删时，free_list 让第二、第三帧不再申请新 block。`test_perf_churn`
里 500 个节点两帧交替重建，分配次数稳定在 11。

## 15.3 帧内布局测量缓存

### 15.3.1 为什么可以缓存

`measure(node, available)` 的契约是纯函数：给定节点子树和可用空间，返回
期望尺寸，不修改节点位置。布局期间树、样式、文本都不会变，所以同一帧里
同一个 `(node, available)` 的第二次调用可以直接返回第一次的结果。

### 15.3.2 实现

`lui_node` 增加三个字段：

```c
lui_vec2 measure_cache_available;
lui_vec2 measure_cache_size;
uint64_t measure_cache_epoch;
```

`lui_context` 增加：

```c
uint64_t layout_epoch; /* 每帧布局 +1 */
bool in_layout;        /* 只在 lui_layout_run 内部为 true */
```

`lui_layout_run` 开始时：

```c
ctx->layout_epoch++;
ctx->in_layout = true;
/* ... measure / arrange / update_world ... */
ctx->in_layout = false;
```

`lui_layout_measure` 只在下面四个条件同时满足时命中：

```c
ctx && ctx->in_layout &&
node->measure_cache_epoch == ctx->layout_epoch &&
node->measure_cache_available == available;
```

帧外调用不读也不写缓存，所以用户手工调用 `lui_layout_measure` 总是拿到
最新结果。缓存也不会跨帧保留——`layout_epoch` 每帧都变。

### 15.3.3 限制

缓存只对"纯 measure"成立。自定义布局如果在 measure 里改全局状态、写日志、
或者依赖调用次数，就不能指望它只被调用一次。这是契约的一部分，不是实现
细节。

跨帧缓存（例如"节点没变就不重新测量"）需要明确的 dirty 规则：改文本、
改样式、改 preferred_size、改布局参数都要标脏。第 15 章没有默认启用它，
原因是一旦漏标就会显示旧布局；宁可不缓存，也不要静默错误。

## 15.4 draw list 预留

draw list 默认从 64 条命令开始，满了按 2 倍增长。第一帧如果有几百条命令，
就会经历多次 realloc。两个入口可以避免：

```c
lui_context_desc desc;
memset(&desc, 0, sizeof(desc));
desc.draw_capacity = 4096;
lui_context* ctx = lui_context_create(&desc);

/* 运行时也可以在帧外扩容 */
lui_context_reserve_draw_list(ctx, 8192);
```

`lui_context_reserve_draw_list` 在帧内返回 false：命令数组正在被使用，
不能搬家。`test_perf_draw_reserve` 验证了预留 4096 后连续入队 1000 条命令
没有发生新的 allocator 调用。

## 15.5 调试统计与覆盖层

### 15.5.1 统计

```c
#include "lui/lui_debug.h"

lui_debug_stats stats;
lui_debug_collect(ctx, &stats);
```

| 字段 | 含义 |
| --- | --- |
| `node_count` | 根的子节点总数（不含根） |
| `visible_nodes` | 未被 HIDDEN 及其祖先隐藏的节点数 |
| `draw_commands` | 当前 draw list 命令数 |
| `frame_index` | 已开始的帧数 |
| `frame_arena_used` | 帧 arena 已用字节 |
| `frame_arena_reserved` | 帧 arena 向 allocator 申请的总字节 |

它只读，不改变任何状态。帧内、帧外都可以调用。

### 15.5.2 矩形覆盖层

```c
lui_end_frame(ctx);

lui_debug_stats stats;
lui_debug_collect(ctx, &stats);

/* 在宿主提交之前追加节点边框 */
lui_debug_draw_rects(ctx, lui_color_rgba_f(0.2f, 0.8f, 0.4f, 0.8f));

host_submit(&ctx->draw_list);
```

覆盖层是普通 `LUI_DRAW_RECT` 命令（透明填充 + 1px 边框），所以后端不需要
任何特殊支持。它必须在 `end_frame` 之后调用：布局这时才完成，`world_rect`
才是最终值。下一帧 `begin_frame` 会和上一帧所有命令一起清掉它。

`lui_debug_draw_rects` 会跳过 HIDDEN 子树，但不会跳过 CLIP 区域外的节点；
需要"只画可见部分"时，后端仍按命令的 clip 处理。

## 15.6 压力测试与基准

`tests/test_perf.c` 有七组：

1. 节点池 vs 逐节点分配（各 1000 节点）；
2. 布局测量缓存（同一 child 连续 measure 两次，计数应为 1）；
3. draw list 预留（capacity 与 allocator 调用）；
4. 调试统计/覆盖层（节点数、可见数、命令数）；
5. 10100 节点 × 3 帧（100 个组 × 每组 100 个节点，交替 ID 强制重建/剪枝）；
6. 200 层嵌套 + 下一帧剪掉 198 层；
7. 500 节点频繁交替重建（free_list 复用）。

本机 Debug 结果：

```
[perf] 1000 nodes, no pool: 1000 alloc calls
[perf] 1000 nodes, pool block 128: 9 alloc calls
[perf] 10000 nodes x 3 frames: 17.00 ms total, 5.67 ms/frame
[perf] churn 500 nodes: alloc calls stable at 11
```

Release 下 10100 节点 × 3 帧是 8.00 ms（约 2.67 ms/帧）。

为什么是 100×100 的树，而不是 10000 个兄弟节点？因为 `lui_node_find_child`
是按兄弟链表线性查找的。10000 个兄弟时，每次 `lui_node_begin` 平均要比较
5000 次，整帧是 O(n²)。真实 UI 的分支因子通常在几十以内；本章的压力测试
用 100×100 来测"节点总数"，不是来掩盖线性查找的。这个限制在 15.7 明确写出。

## 15.7 已知限制

- **兄弟查找是线性的**：同一父节点下节点很多时，声明阶段会变慢。需要时
  可以加每父节点的哈希索引，但会引入额外的内存和失效规则。
- **没有命中测试空间索引**：`lui_node_hit_test` 仍然逆序遍历树。1 万节点
  的树在鼠标移动时可能成为瓶颈；真实项目通常只需要对可交互子树做索引。
- **没有 draw call 批处理提示**：命令里有类型、clip、纹理，后端可以按连续
  段合并；库不替后端决定批大小。
- **没有跨帧布局缓存**：见 15.3.3。
- **覆盖层不是免费的**：每个可见节点一条 RECT 命令；长期开启会改变
  `draw_commands` 统计，也会增加后端负担。

## 15.8 练习

1. 给 `lui_node_find_child` 加一个可选的每父节点哈希索引，保持默认关闭；
2. 写一个后端侧批处理：把连续、同 clip、同纹理的 RECT/TEXT 合成一个批次，
   统计 batch 数；
3. 给 `lui_debug.h` 增加一个"帧耗时"字段，用 `QueryPerformanceCounter` 或
   `clock_gettime` 在示例里填；
4. 设计跨帧布局缓存的 dirty 规则，并用测试证明"漏标"不会发生；
5. 在 1 万节点树上做命中测试基准，比较"全树遍历"和"只遍历可交互子树"。

## 检查点

- `build\bin\Debug\liveui_tests.exe`：18 组全部通过；
- 能解释 1000 节点从 1000 次分配到 9 次分配的原因；
- 能解释 `layout_epoch` 为什么每帧都要递增；
- 能说出覆盖层为什么必须在 `end_frame` 之后追加；
- 能说出至少两个本章没有做的优化，以及为什么不做。
