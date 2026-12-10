# Live.UI 教程路线图

每个章节都是一个可独立验证的小步骤。每章结束时应该能：

1. 用一句话说清这一层解决什么问题；
2. 跑通这一章的测试/示例；
3. 指出这一层对外暴露的契约，以及它**不**负责什么。

> 状态：第 0–15 章完成。

## 第 0 章：架构与约定

- **目标**：在写代码之前，把分层、帧流水线、内存所有权、扩展点定下来。
- **产出**：[docs/00-architecture.md](00-architecture.md)。
- **检查点**：能解释 Declare → Solve → Paint → Submit 四步，以及为什么后端只是 draw list 的消费者。

## 第 1 章：地基（已完成）

- **目标**：不依赖窗口/GPU 的核心设施。
- **产出**：
  - `lui_allocator`：所有内存的唯一入口；
  - `lui_arena`：帧内临时内存、mark/rewind；
  - `lui_vec2` / `lui_rect`：半开区间几何；
  - `lui_color`：float sRGB + 8 位转换；
  - 单元测试与 Premake/MSVC 构建。
- **检查点**：`build\bin\Debug\liveui_tests.exe` 中 `arena`、`math`、`color` 三组全部通过；能解释为什么 arena 不能单独 free、为什么命中测试用半开区间。

## [第 2 章：DrawList 与空后端](chapters/02-drawlist.md)（已完成）

- **目标**：把"UI 输出什么"固定成一条稳定的命令流。
- **内容**：
  - `lui_draw_list`：命令数组、64 条初始容量、2 倍增长、`reset` 保留容量；
  - 命令数组由 draw list 自己的 allocator 持有，负载指针由调用者/frame arena 负责；
  - 命令类型：rect / text / image / custom；
  - clip 栈（最大 32 层）、圆角、边框、纹理 ID；
  - 一个 `null_backend`：把命令格式化打印；
  - 测试：命令顺序、裁剪相交、空裁剪、栈溢出、容量增长后旧数据仍有效。
- **检查点**：能写一个只依赖 `lui_draw_list` 的"后端"，把一帧 UI 画成终端日志。
- **不做什么**：不引入任何 GL 头文件；不实现真实字体。

## [第 3 章：Context 与帧循环](chapters/03-context.md)（已完成）

- **目标**：让框架有明确的生命周期。
- **产出**：
  - `lui_context`：allocator、帧 arena、draw list、输入快照、帧计数；
  - `lui_context_desc`：allocator、base_clip、frame_arena_size，以及后续章节的 layout/style/font 默认策略；
  - `lui_context_create/destroy`，所有内存走同一个 allocator，失败路径不泄漏；
  - `lui_begin_frame(ctx, input, dt)` / `lui_end_frame(ctx)`：每次 begin 重置帧 arena 和 draw list，end 后命令仍可提交；
  - 测试：3 帧生命周期、arena 扩容/回收、分配失败注入、零泄漏。
- **检查点**：连续调用帧函数不泄漏、不崩溃；draw list 在 `end_frame` 后可用。

## [第 4 章：节点树与 ID](chapters/04-node-tree.md)（已完成）

- **目标**：保留树的骨架。
- **产出**：
  - `lui_node`：父/子/兄弟双向链表、`flags`、`rect`/`world_rect` 占位、`user`；
  - `lui_id`：32 位 FNV-1a，父 ID 参与哈希，0 无效；`lui_id_from_string` / `lui_id_child`；
  - `lui_node_begin/begin_str/end`：按直接子 ID 复用或创建，`current` 维护声明位置；复用节点移动到父末尾，声明顺序 = 兄弟顺序；
  - 重复 key 自动派生 `##2`/`##3`；显式 ID 重复断言；
  - `VISITED` 标记 + `end_frame` 延迟剪枝，未声明的子树整棵释放；
  - 测试：ID 稳定性、两帧复用、剪枝、多根、重复 key、兄弟顺序、OOM。
- **检查点**：同一 ID 跨帧复用同一节点；删掉声明后下一帧连同子树被剪掉；改变声明顺序时兄弟顺序跟着变。
- **不做什么**：不做布局/绘制/命中测试；节点池作为第 15 章的可选能力另做。

## [第 5 章：布局系统](chapters/05-layout.md)（已完成）

- **目标**：让节点有位置和尺寸。
- **产出**：
  - `lui_layout_iface`：measure（自底向上）/ arrange（自顶向下）；`available < 0` 表示无约束；
  - `lui_layout_none`：接受父节点给的最终矩形，`preferred_size` 只参与 measure；
  - `lui_layout_stack`：方向、gap、padding、主轴 START/CENTER/END、交叉轴 START/CENTER/END/STRETCH；
  - 根默认 overlay：顶层子节点都拿到整个视口；给根设置 stack 后按行/列排列顶层子节点；
  - `world_rect` 沿父链累加，`base_clip` 的原点平移整个 UI；
  - 测试：none、纵向 stack、主轴居中、交叉轴 stretch/center、嵌套、viewport 偏移、根 stack（7 组）。
- **检查点**：用纯数据构造一棵树，断言每个节点的 `rect` 与 `world_rect`；嵌套时子节点矩形相对父节点。
- **不做什么**：不做 flex-grow/shrink 全集；不做文本换行、grid、滚动与布局缓存。

## [第 6 章：Paint 与第一批可见控件](chapters/06-paint.md)（已完成）

- **目标**：第一次把 UI 画出来（哪怕是终端/空后端）。
- **产出**：
  - 先序 paint 遍历：父节点先于子节点、兄弟按声明顺序；paint 阶段只读树；
  - `lui_paint_ctx`、`lui_paint_fn`；`lui_paint_run` 由 `end_frame` 调用，两端断言裁剪栈干净；
  - 辅助函数 `lui_paint_rect` / `lui_paint_rect_border` / `lui_paint_push_clip` / `lui_paint_pop_clip`（带 paint 前缀，避免和 draw list 的 `lui_draw_rect` 重名）；
  - `LUI_NODE_FLAG_HIDDEN`：隐藏节点和整棵子树都不产生命令，但仍参与声明/布局/剪枝；
  - `panel`：默认纵向 stack，背景 + 1px 边框 + 4px 圆角，颜色先写死；
  - `label`：按字节数 × 8 估宽、高 16 的占位矩形，不保存文本指针；
  - 空后端示例改为 context → 声明 panel/label → `end_frame` → 打印命令；
  - 测试：panel+label 几何/顺序、先序 custom 命令、裁剪交集、隐藏子树（4 组）。
- **检查点**：一棵 panel + label 的树能生成有顺序的 rect 命令；命令的 `clip` 是完整裁剪矩形，后端直接设 scissor。
- **不做什么**：不做样式系统、真实文本、节点级裁剪、命中测试与批处理；分别留给第 7、8、10、9、13 章。

## [第 7 章：样式系统](chapters/07-style.md)（已完成）

- **目标**：颜色、间距、字体大小不再硬编码。
- **产出**：
  - `lui_style`：`set_mask` 位掩码 + background/color/border_color/border_width/radius/padding/font/font_size；
  - `lui_style_iface`：默认策略为"继承父样式 → 应用 `style_override` → 按状态派生"；
  - `lui_state`：HOVERED/PRESSED/FOCUSED/DISABLED 位掩码，可组合；默认解析器给出确定的颜色变化（hover 提亮、pressed 压暗、focused 边框、disabled 降 alpha）；
  - `lui_style_run` 在 `end_frame` 中布局之前先序遍历；根从默认主题开始；
  - 样式 padding 与 `layout.data` 的 padding 相加后参与 stack 的 measure/arrange；
  - `panel`/`label` 的外观改为 `style_override`，paint 只读 `node->style`；
  - 测试：默认主题、实例覆盖、继承、状态派生、padding 进入布局、帧内零分配（6 组）。
- **检查点**：同一个节点在 normal/hover/pressed 下解析出不同颜色；设置样式 padding 后子节点矩形偏移，而改变颜色/圆角/边框不改变布局。
- **不做什么**：不做过渡动画、CSS 式选择器/层叠、文本排版与命中测试；分别留给第 11、8、9 章。

## [第 8 章：文本与字体](chapters/08-text.md)（已完成）

- **目标**：真正显示文字。
- **产出**：
  - `lui_utf8_decode/decode_n/next/encode/count`：拒绝 overlong、surrogate、超过 `U+10FFFF`、截断与孤立续字节；
  - `lui_font_iface`：行高、按 `(text, bytes)` 测量、字形生成、纹理 ID；`LUI_FONT_DEBUG` 用 8×16/16×16 矩形代替字形；
  - 文本布局：显式 `\n` 换行（兼容 CRLF）、左/中/右对齐、容量不足全有或全无；
  - `lui_paint_text`：`strlen` 上界 → frame arena 字形数组 → `lui_draw_text`；
  - `label` 保存借用文本指针，声明时测量、paint 时生成 TEXT 命令；
  - 测试：UTF-8 合法/非法/有界/往返，文本测量/换行/对齐/容量/非法字节，label 集成（2 组新增）。
- **检查点**：`"Hello"` 生成一条带 5 个字形的 TEXT 命令；`"Hi\nOK"` 测量为 16×32，第二行 y 偏移 16；非法 UTF-8 不死循环。
- **不做什么**：不做 bidi、复杂脚本、字体文件解析、图集上传、自动折行；分别交给宿主或后续章节。

## [第 9 章：基础控件](chapters/09-widgets.md)（已完成）

- **目标**：验证核心 API 足以支撑真实控件。
- **产出**：
  - `lui_node_hit_test`：上一帧几何、逆序子节点、裁剪交集、HIDDEN/DISABLED 跳过；
  - 交互状态：`hot_id`/`active_id`/`focus_id`，按下捕获、松开判定、点空白清焦点；
  - `LUI_NODE_FLAG_INTERACTIVE/CLIP/DISABLED` 与 `clip_rect`/`scroll`/`content_size`；
  - `button`（hover/pressed/click/焦点）、`checkbox`、`slider`（拖动 + 键盘）、`text_input`（UTF-8 插入/删除/光标）、`scroll_view`（裁剪 + 滚轮）；
  - `lui_stack_params.allow_overflow`：滚动容器按自然尺寸排内容；
  - 测试：按钮/复选框/滑块/文本输入/滚动的合成输入（1 组，共 12 组）。
- **检查点**：一个 panel 里组合这些控件，鼠标和键盘都能操作；滚动容器生成带 clip 的子命令。
- **不做什么**：不做滚动条、嵌套裁剪细节、焦点环动画、输入法；分别留给第 10、11、12 章或宿主。

## [第 10 章：裁剪与滚动](chapters/10-clip-scroll.md)（已完成）

- **目标**：把"裁剪"从一条命令字段变成可组合的树行为。
- **产出**：
  - `update_world` 携带父裁剪递归：`CLIP` 节点的 `clip_rect = 自身 world_rect ∩ 父裁剪`，无交集时为零矩形；
  - paint 先画自身背景（父裁剪），再压入有效裁剪绘制子树；空裁剪/栈溢出跳过子树；
  - `lui_clip_begin/end`：无背景的通用裁剪容器，默认纵向 stack；
  - `lui_scroll_view_offset` / `lui_scroll_view_set_offset`：读取/程序化设置偏移，按 `content_size` 与视口夹取；
  - 命中测试沿树携带裁剪，完全在裁剪外的节点即使 `world_rect` 包含点也不命中；
  - 测试：嵌套裁剪、滚动偏移 clamp（含一帧延迟）、嵌套滚动（3 组，共 13 组）。
- **检查点**：视口外的子节点不产生命令、不接收点击；嵌套裁剪的 `clip_rect` 是逐层收窄的交集。
- **不做什么**：不做滚动条绘制、滚动惯性、横向滚动（第 11 章之后或宿主）；不做布局缓存。

## [第 11 章：动画](chapters/11-animation.md)（已完成）

- **目标**：状态变化不再是瞬间跳变。
- **产出**：
  - `lui_channel` 六通道：`X/Y/W/H/OPACITY/COLOR`，每节点每通道一个 `lui_anim_slot`；
  - `lui_motion_iface`：线性、cubic ease、半隐式弹簧，`step` 最后一步返回 false 但仍输出终点；
  - `lui_animate` / `lui_animate_color`：从当前值重定向、完成回调、`duration=0` 立即完成；
  - `begin_frame` 在命中测试后、布局前推进动画；`w/h` 通过 `anim_size_mask` 驱动 measure，`x/y` 平移 `world_rect`，颜色/透明度在 style 解析后生效；
  - 测试：线性/缓动/弹簧数值、高度驱动布局、重定向、颜色、透明度与偏移（2 组，共 15 组）。
- **检查点**：面板高度动画改变本帧 `rect.h`；颜色动画逐帧插值；弹簧固定 dt 收敛。
- **不做什么**：不做动画队列、延迟、时间轴或控件内建的 hover 过渡（留给第 12 章之后或宿主）。

## [第 12 章：焦点与键盘导航](chapters/12-focus.md)（已完成）

- **目标**：不用鼠标也能操作。
- **产出**：
  - `LUI_NODE_FLAG_FOCUSABLE` 与 `INTERACTIVE` 分离；button/checkbox/slider/text_input 可聚焦；
  - `lui_focus.h`：`lui_focus_get/set/next/node/resolve` 与 `lui_key_pressed/down`；
  - Tab / Shift+Tab 前序环绕，跳过隐藏/禁用子树；焦点按 ID 保存，删除后回退到最近可聚焦祖先；
  - Enter/Space 激活 button/checkbox，方向键 + Home/End 操作 slider，text_input 焦点进入时光标落到末尾；
  - 测试：8 组焦点/键盘用例，共 16 组。
- **检查点**：Tab 顺序稳定、删除焦点节点不悬空、键盘激活与鼠标点击返回同一结果。
- **不做什么**：不做焦点作用域/对话框栈、方向键空间导航、输入法（IME）；留给宿主或后续章节。

## [第 13 章：OpenGL 示例后端](chapters/13-gl-example.md)（已完成）

- **目标**：证明框架与真实 GPU 解耦。
- **产出**：
  - `examples/gl_win32/main.c`：Win32 + WGL + OpenGL 1.1 固定管线，零第三方依赖；`liveui` 不链接 GL；
  - draw list → 顶点批次：RECT 外框/内填充、TEXT 字形四边形、IMAGE/CUSTOM tint 占位；
  - GDI 生成 128x128 字体图集 + `lui_font_iface`（ASCII 8x16，非 ASCII 回退 `'?'`）；
  - 每条命令的 `clip` → `glScissor`，clip 变化时 flush；DPI aware 640x480 窗口；
  - Win32 消息 → `lui_input`（鼠标/滚轮/键位/UTF-16 代理对 → UTF-8），示例 UI 覆盖 panel/label/button/checkbox/slider/text_input/scroll_view。
- **检查点**：`examples/gl_win32` 可独立构建运行；`liveui` 的链接依赖里没有 `opengl32`/`gdi32`/`user32`。
- **注意**：GLFW/GL3.3、圆角、TTF 图集、sRGB framebuffer 留作练习；这一章的代码**不属于** `liveui` 库目标。

## [第 14 章：自定义扩展](chapters/14-extensions.md)（已完成）

- **目标**：验证"可抽离"不是口号。
- **产出**：
  - `tests/test_extensions.c`：环形布局、按 ID 奇偶的斑马样式解析器、step 运动曲线；
  - 自定义 `gauge` 控件：只用 `node->paint` + `lui_draw_custom`，负载从 frame arena 分配；
  - 不修改 `src/`，不新增框架 API。
- **检查点**：只通过公共头文件和回调，实现一个框架里不存在的控件；Debug/Release 17 组测试通过。
- **不做什么**：不把扩展收进库；不做扩展注册表/插件系统。

## [第 15 章：性能与调试](chapters/15-performance.md)（已完成）

- **目标**：让框架可用于真实项目。
- **产出**：
  - 可选节点池：`lui_context_desc.node_pool_block_size`；关闭时保持逐节点分配，开启后释放的节点回收到 free_list；
  - 布局测量缓存：`lui_layout_run` 每帧递增 `layout_epoch`，同一帧内相同 `available` 的 measure 直接命中缓存；
  - draw list 预留：`lui_context_desc.draw_capacity` / `lui_context_reserve_draw_list`，避免每帧第一次入队扩容；
  - `lui_debug.h`：`lui_debug_collect`（节点数、可见节点、命令数、帧号、arena 用量）与 `lui_debug_draw_rects`（end_frame 后追加节点边框）；
  - 压力测试：10100 节点（100×100 树）× 3 帧、200 层嵌套、500 节点频繁交替重建。
- **检查点**：Debug 下 1000 节点从 1000 次分配降到 9 次；10100 节点 3 帧 Debug 17 ms / Release 8 ms（本机数据，仅作基线）。
- **不做什么**：不做命中测试空间索引、draw call 批处理提示、跨帧布局缓存（跨帧缓存需要明确 dirty 规则，留作扩展）。

## 章节之外的持续工作

- 每个公共头文件都要能单独 include（自包含）。
- 每个新模块都先写测试，再接进示例。
- 任何"为了快"绕过 `lui_allocator` 的代码都要在评审时拒绝。
- 后端相关代码只能出现在 `examples/`。
