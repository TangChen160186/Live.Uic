# 第 4 章：节点树与 ID

## 本章目标

前三章解决的是"一次输出"：分配器、Arena、几何、颜色、命令流，以及一个把
它们串起来的帧循环。本章开始解决"跨帧保留"的问题：

> 界面是一棵**由 ID 标识的树**。每帧声明时按 ID 复用节点、写属性；帧末没有被
> 声明的节点连同子树被剪掉。

学完本章，你应该能解释：

1. 为什么绘制命令流之外还需要一棵树；
2. 为什么节点用 32 位 ID 标识，而不是指针或数组下标；
3. `lui_node_begin` / `lui_node_end` 如何声明一棵树；
4. `LUI_NODE_FLAG_VISITED` 和"帧末剪枝"如何配合；
5. 为什么声明顺序就是兄弟顺序、也就是绘制顺序；
6. 节点的所有权、指针稳定性和释放时机。

这一章只做**树的骨架**：布局、样式、绘制、命中测试都还没有接上。节点上的
`rect` / `world_rect` 先留着，到第 5 章才由布局写入。

## 0. 先跑起来

```bat
build.bat
build\bin\Debug\liveui_tests.exe
```

应该看到 `arena`、`math`、`color`、`drawlist`、`context`、`node` 六组测试全部
通过，最后一行是：

```
6 test function(s), 0 failed, 0 check failure(s)
```

`test_node.c` 里的测试会覆盖本章所有契约。看完这一章，再回头读测试，应该能
逐行对上。

## 4.1 为什么在命令流之上还要一棵树

第 2 章的 draw list 是**每帧重新生成的输出**：

- 它不记得上一帧画了什么；
- 它不知道两个矩形是不是同一个按钮；
- 它没有"父节点""子节点"的概念。

但一个 UI 框架需要跨帧记住这些：

- 同一个按钮的 ID 不能变，否则焦点、动画、命中测试都会丢；
- 父面板移动时，子节点要跟着走；
- 节点要有层级，裁剪和绘制顺序才能沿树传播；
- 布局只应该测量一次树，而不是每画一个矩形就重新算一次。

于是分工是：

```
保留的树（本章）  +  每帧重新声明的代码（控件）
        │                        │
        └──── 布局 / 样式 / 绘制 ──┘
```

树是"骨架"，代码是"每帧重新描述一遍这个骨架长什么样"。这就是所谓的
**retained layout + immediate paint**。

## 4.2 `lui_node` 的结构

公共头文件是 [include/lui/lui_node.h](../../include/lui/lui_node.h)：

```c
typedef struct lui_node {
    lui_id id; /* 同一父节点下唯一；0 无效 */

    struct lui_node* parent;
    struct lui_node* first_child;
    struct lui_node* last_child;
    struct lui_node* next_sibling;
    struct lui_node* prev_sibling;

    uint32_t flags; /* LUI_NODE_FLAG_* 位掩码 */

    lui_rect rect;       /* 父坐标；第 5 章布局写入 */
    lui_rect world_rect; /* 屏幕坐标；第 5 章布局写入 */

    void* user; /* 控件自己的数据，框架不解释 */
} lui_node;
```

几个刻意的选择：

- **父子/兄弟用双向链表**。追加、摘除都是 O(1)；遍历用 `first_child` +
  `next_sibling`。不需要"按索引访问第 n 个子节点"——控件不靠下标定位。
- **节点结构保持很小**。`layout` / `style` / `paint` 等扩展数据到对应章节再
  加，避免现在就发明一堆空指针。
- **`user` 是给控件用的**。例如按钮可以把它的状态放在 `node->user` 指向的
  结构里；框架只负责保存这个指针，不负责释放。
- **控件结构体把 `lui_node` 放在第一个成员**，这样 `lui_node*` 和控件指针
  可以互相转换。这个约定从第 3 章就写在架构文档里，本章开始真正用到。

### 根节点是内嵌的，ID 为 0

`lui_context` 里有一个 `lui_node root;`，它不是普通节点：

- `root.id == LUI_ID_NONE`（0）；
- `root.parent == NULL`；
- 它带 `LUI_NODE_FLAG_ROOT` 标志；
- `lui_node_begin` 永远不会返回根节点，`lui_node_end` 也不会越过根节点。

把根内嵌在 context 里，省掉一次分配，也让"当前父节点"一定有一个合法的
落点。根节点不参与剪枝——剪枝从它的子节点开始。

## 4.3 ID：稳定句柄

### 为什么不用指针

指针看起来更直接，但它不适合作为 UI 的长期身份：

- 节点被剪枝、重建后地址会变；
- 指针不能持久化，也不能跨帧比较"这是不是上一帧那个按钮"；
- 命中测试、焦点、动画都需要一个和内存地址无关的键。

所以用 32 位整数 `lui_id`。同一父节点下，ID 唯一；0 永远表示"无效"。

### FNV-1a 与父 ID 混合

字符串转 ID 用 FNV-1a：

```c
static uint32_t make_id(lui_id parent, const char* key, unsigned occurrence) {
    uint32_t h = 2166136261u;

    /* 固定小端顺序混入父 ID，避免依赖平台字节序。 */
    h = hash_byte(h, parent & 0xffu);
    h = hash_byte(h, (parent >> 8) & 0xffu);
    h = hash_byte(h, (parent >> 16) & 0xffu);
    h = hash_byte(h, (parent >> 24) & 0xffu);

    h = hash_bytes(h, key, strlen(key));
    /* occurrence > 1 时追加 "##N" */
    ...
    return h ? h : 1u;
}
```

三个细节：

1. **父 ID 参与哈希。** 根节点下的 `"button"` 和某个面板下的 `"button"` 会得到
   不同 ID，天然形成命名空间。
2. **固定小端混入。** 不直接 `memcpy` 一个 `uint32_t`，否则大端小端会得到不同
   结果，存档/网络同步时会对不上。
3. **0 映射到 1。** 哈希结果恰好为 0 时改成 1，保证 0 只表示无效。

对外只有两个入口：

```c
lui_id lui_id_from_string(const char* s);              /* 根命名空间 */
lui_id lui_id_child(lui_id parent, const char* key);   /* 子命名空间 */
```

`lui_id_child(0, "ok")` 和 `lui_id_from_string("ok")` 相等——它们本来就是同一个
哈希过程，只是前者显式写了父 ID 0。

### 重复 key 会自动加序号

同一个父节点下，如果本帧用 `lui_node_begin_str` 声明了两个 `"item"`，第二个
会得到 `"item##2"` 的派生 ID，第三个是 `"item##3"`：

```c
lui_node* item1 = lui_node_begin_str(ctx, "item"); /* id = hash("item")       */
lui_node_end(ctx);
lui_node* item2 = lui_node_begin_str(ctx, "item"); /* id = hash("item##2")   */
lui_node_end(ctx);
```

这是给"同一帧里确实需要多个同名控件"准备的逃生通道，不鼓励滥用。派生序号
最多到 1000；超过就返回 `NULL`。

### 显式 ID 重复是编程错误

`lui_node_begin(ctx, id)` 不做序号消歧：同一个显式 ID 在本帧的同一个父节点下
出现第二次，会触发断言并返回 `NULL`。因为框架无法猜测"你是想复用，还是想
再要一个"。

约定：

- 静态控件用固定 key，例如 `"header"`、`"ok_button"`；
- 列表项用稳定的业务 key，例如 `"item/42"`，**不要用数组下标**——插入/删除
  会让下标含义改变，焦点和动画会跳到别的项上。

哈希碰撞是可能的（概率极低），框架不做碰撞检测。如果两个不同的 key 得到
相同 ID，它们会被当成同一个节点。需要绝对隔离时，用 `lui_id_child` 再套一层
命名空间。

## 4.4 声明：`begin` / `end`

一帧的声明代码长这样：

```c
lui_begin_frame(ctx, &input, 1.0f / 60.0f);

lui_node* root = lui_node_begin_str(ctx, "root");
    lui_node* header = lui_node_begin_str(ctx, "header");
    lui_node_end(ctx);

    lui_node* body = lui_node_begin_str(ctx, "body");
        lui_node* list = lui_node_begin_str(ctx, "list");
        lui_node_end(ctx);
    lui_node_end(ctx);
lui_node_end(ctx);

lui_end_frame(ctx);
```

### `current` 指针

`lui_context` 里有一个 `lui_node* current;`：

- `begin_frame` 把它设为 `&ctx->root`；
- `lui_node_begin` 把新节点挂到 `current` 下面，然后让 `current` 指向新节点；
- `lui_node_end` 把 `current` 移回父节点。

所以"当前在谁的下面"完全由调用顺序决定，不需要显式传 parent。代价是
`begin` / `end` 必须严格配对。

### 找到就复用，找不到就创建

`lui_node_begin(ctx, id)` 只查**直接子节点**：

1. 在 `current` 的子节点里找 `id`；
2. 找到：复用，更新属性（本章只有 `user` 和几何字段可写），标记访问；
3. 找不到：用 `ctx->allocator` 分配一个节点，追加到子链表末尾；
4. 把 `current` 指向这个节点。

`lui_node_begin_str` 只是先由 `current->id + key` 生成 ID，再走同样的流程。

### 复用节点也会移动到末尾

这是一个容易忽略、但对"声明顺序 = 绘制顺序"很关键的决定：

```c
static lui_node* node_activate(lui_context* ctx, lui_node* parent,
                               lui_node* node) {
    node_unlink(node);
    node_append(parent, node);

    node->flags |= LUI_NODE_FLAG_VISITED;
    ctx->current = node;
    return node;
}
```

无论节点是新建的还是复用的，都会先摘下来、再追加到父节点末尾。于是：

- 本帧代码里先声明的兄弟，在链表里也靠前；
- 后声明的兄弟排在后面，绘制时叠在上面；
- 节点的**地址**不变（复用的是同一个 `lui_node`），只是兄弟顺序变了。

如果声明顺序和上一帧不同，兄弟顺序会跟着变。这是有意的：UI 的叠放顺序应该
由本帧的声明代码决定，而不是由"节点是哪一年创建的"决定。

### 指针稳定，但只在剪枝之前

节点是单独 `malloc`/allocator 分配的，不会像 `std::vector` 那样整体搬家。
在 `begin_frame` 到 `end_frame` 之间，只要节点没有被剪掉，它的地址就稳定。

但帧末剪枝会真正释放未访问的节点。因此：

- 帧内可以放心把 `lui_node*` 存进临时结构（例如命中测试结果）；
- 不要把节点指针存到下一帧；跨帧应该存 `lui_id`，下一帧重新 `find`。

### `begin` 失败时不要调用 `end`

`lui_node_begin` / `lui_node_begin_str` 在以下情况返回 `NULL`：

- 不在帧内；
- `id == 0` 或 `key == NULL`；
- 分配失败；
- 显式 ID 在本帧重复（断言后返回 `NULL`）；
- 字符串 key 的派生序号超过 1000。

返回 `NULL` 时，`current` **没有**改变。所以正确的写法是：

```c
lui_node* node = lui_node_begin_str(ctx, "panel");
if (!node) {
    return; /* 跳过整棵子树，也不要调用 lui_node_end */
}
...
lui_node_end(ctx);
```

如果 `begin` 失败后仍然调用 `end`，被结束的是**父节点**，树会错位。这是 C
接口里常见的坑，测试 `test_node_oom` 专门覆盖了失败路径。

### `end` 不释放节点

`lui_node_end` 只做一件事：`current = current->parent`。它不释放、不清空、
不提交。节点是否保留，要到帧末由访问标记决定。

## 4.5 帧访问标记与剪枝

### `LUI_NODE_FLAG_VISITED`

每个节点有一个 `flags` 字段。`begin` 成功时置上：

```c
node->flags |= LUI_NODE_FLAG_VISITED;
```

它的含义是："本帧的声明阶段访问过这个节点"。

### `end_frame` 先剪枝

`lui_end_frame` 在检查完 `current == &root` 之后调用 `lui_node_prune`：

```c
void lui_end_frame(lui_context* ctx) {
    ...
    LUI_ASSERT(ctx->current == &ctx->root);
    ctx->current = &ctx->root; /* Release 下也恢复到安全状态 */
    lui_node_prune(ctx);
    ctx->in_frame = 0;
}
```

`prune` 从根的子节点开始递归：

```c
static void prune_children(lui_context* ctx, lui_node* parent) {
    for (lui_node* child = parent->first_child; child; ) {
        lui_node* next = child->next_sibling;

        if (!(child->flags & LUI_NODE_FLAG_VISITED)) {
            node_unlink(child);
            destroy_subtree(ctx, child); /* 连同整棵子树释放 */
        } else {
            prune_children(ctx, child);
            child->flags &= ~LUI_NODE_FLAG_VISITED; /* 为下一帧清位 */
        }
        child = next;
    }
}
```

一个例子。第一帧声明 `a -> { b, c }`：

```
root
└── a
    ├── b
    └── c
```

第二帧只声明 `a` 和 `c`：

```
声明阶段结束：
root
└── a          (visited)
    ├── b      (未访问)
    └── c      (visited)

剪枝后：
root
└── a
    └── c
```

`b` 被摘除并释放；`c` 保留，`VISITED` 清掉，等待下一帧。

### 为什么延迟到帧末删除

声明阶段中，代码可能持有指向某个节点的指针（例如刚刚 `begin` 的父节点）。
如果"这一帧没声明"就立刻释放，父节点指针可能在中途变成悬空指针。

延迟删除把"决定谁留下"和"真正释放"分开：

- 声明阶段只标记、只追加，不释放；
- 帧末统一剪枝，此时不会再有代码访问旧节点；
- 子树一起释放，避免逐个节点遍历两次。

代价是每帧 O(n) 遍历整棵树。第 15 章会讨论性能优化，但第一版正确性优先。

### 单独调用 `prune`

`lui_node_prune` 是公开的，但正常流程由 `lui_end_frame` 调用。如果单独调用，
必须保证 `current == &root`（不在声明中途），否则断言。它也会清掉保留节点的
`VISITED` 标志，所以不要在一帧中间随便调用。

## 4.6 所有权与释放

节点的生命周期只有三个出口：

1. **帧末剪枝**：本帧没有声明 → 连同子树释放；
2. **`lui_node_destroy_all`**：释放整棵树，保留内嵌根；由 `lui_context_destroy`
   调用；
3. **context 销毁**：先 `destroy_all`，再销毁 draw list、帧 arena、context 本身。

所有节点都通过 `ctx->allocator` 分配和释放，和 context 的其他内存走同一条
路径。测试里的统计分配器会检查：

- 创建 context 后，live 分配数 = context + 帧 arena 的 chunk；
- 每创建一个节点，live 分配数 +1；
- 剪枝、`destroy_all`、`destroy` 之后 live 分配数回到 0。

`lui_node_destroy_all` 要求 `!ctx->in_frame`；在帧中间销毁整棵树是编程错误。
`lui_context_destroy` 同样要求不在帧内。

## 4.7 测试覆盖了什么

`tests/test_node.c` 有 8 个测试：

1. **`test_node_id`**：FNV-1a 稳定；`NULL` 返回 0；空字符串返回非零；父 ID
   参与哈希；同一 key 在不同父节点下 ID 不同。
2. **`test_tree_basic`**：`a -> b -> c` 再加 `a -> d`，检查父子/兄弟/首尾指针；
   检查 `lui_node_find` 能深搜到；检查 `end_frame` 后 `VISITED` 被清除。
3. **`test_node_reuse`**：两帧声明同一个 ID，返回同一个指针，且不产生新分配。
4. **`test_node_prune`**：第一帧 `a -> { b, c }`，第二帧只声明 `a` 和 `c`；
   `b` 被剪掉，`c` 保留，live 分配数从 5 降到 4。
5. **`test_multiple_roots`**：根下多个兄弟的顺序和首尾指针。
6. **`test_duplicate_keys`**：同一个父下两个 `"item"` 得到不同 ID；第二帧同样
   的声明顺序复用同样的两个节点，不新增分配。
7. **`test_sibling_order`**：第一帧声明 `a, b, c`；第二帧按 `c, a, b` 声明。
   三个指针都被复用，但根的子链表顺序变成 `c -> a -> b`。这验证了"声明顺序
   就是兄弟顺序"。
8. **`test_node_oom`**：让下一次分配失败，`lui_node_begin` 返回 `NULL`，根没有
   子节点，`current` 仍是根；`end_frame` 和 `destroy` 都不泄漏。

这些测试都是纯 C，不依赖窗口、GPU 或字体。

## 4.8 检查点

合上教程，试着回答：

1. 为什么节点 ID 不用指针？跨帧保存节点时应该保存什么？
2. `lui_node_begin` 找到已存在的节点时，做了哪几件事？
3. 如果某一帧忘记声明一个节点，它什么时候被释放？它的子树呢？
4. 为什么复用节点要移动到父节点末尾？如果不移动，会出什么问题？
5. `lui_node_begin` 返回 `NULL` 时，为什么不能调用 `lui_node_end`？
6. 节点的 `rect` 和 `world_rect` 现在是谁写的？为什么本章不写？

### 练习

1. 给节点树加一个 `lui_node_count(ctx)`，返回当前节点总数；用测试验证剪枝后
   数量减少。
2. 实现 `lui_node_depth(node)`，返回从根到该节点的边数。
3. 写一个递归函数，把整棵树按缩进打印出来；观察两帧之间剪枝前后的差异。
4. 用 `"item/%d"` 作为 key 生成 10 个列表项，第二帧删掉中间三个，验证剩下的
   节点指针不变、被删的节点被释放。
5. 故意在同一帧用同一个显式 ID 调用两次 `lui_node_begin`，在 Debug 下观察
   断言；然后在 Release 下确认它返回 `NULL` 而不是破坏树。
6. 把 `lui_node_begin_str` 的序号上限改小（例如 3），写测试验证第 4 个同名
   节点返回 `NULL`，再改回来。

## 本章不做什么

- **不做布局**：`rect` / `world_rect` 还是零，第 5 章才写入。
- **不做绘制**：节点树和 draw list 还没有连接，第 6 章才做 paint 遍历。
- **不做命中测试/事件**：需要 `world_rect` 和裁剪，第 10、12 章再处理。
- **不做节点池**：现在就是逐个分配；如果碎片成为问题，第 15 章再加。
- **不做动态排序 API**：兄弟顺序由声明顺序决定；如果以后需要"置顶/置底"，
  再单独设计，而不是让调用者直接改链表。
- **不做线程安全**：一个 context 只在一个线程上使用。

下一章会把布局接口接上：`measure` 自底向上、`arrange` 自顶向下，让这棵树
第一次拥有真正的位置和尺寸。
