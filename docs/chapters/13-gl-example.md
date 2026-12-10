# 第 13 章：OpenGL 示例后端

> **本章目标**：把 `lui_draw_list` 翻译成真实窗口里的像素。
>
> 关键点不是"写一个渲染器"，而是证明：**库本身不依赖 OpenGL**，后端只是 draw list 的消费者。

## 13.1 示例不属于 `liveui` 库

先看构建配置。`premake5.lua` 里有两个目标：

```lua
project "liveui"        -- 静态库：不链接任何图形 API
project "gl_example"    -- 示例：examples/gl_win32/main.c
```

`gl_example` 链接 `liveui`、`opengl32`、`gdi32`、`user32`；`liveui` 只链接 C 运行库。
所以你可以把 `liveui` 嵌进一个 D3D/Vulkan/软件渲染的宿主里，而不用改库代码。

本章的示例代码在：

```
examples/gl_win32/main.c
```

它只 include `windows.h`、`GL/gl.h` 和 Live.UI 的公共头文件，没有第三方依赖。

## 13.2 为什么是 Win32 + WGL + OpenGL 1.1

Roadmap 最初写的是 GLFW + OpenGL 3.3 core。实际示例选择了更小的路线：

| 方案 | 依赖 | 本章关注点 |
| --- | --- | --- |
| GLFW + GL3.3 | 需要下载/构建 GLFW，写 shader、VAO/VBO | 渲染器工程 |
| Win32 + WGL + GL 1.1 | Windows 自带 | draw list → 顶点/批次/裁剪/输入 |

这一章的重点是**后端契约**：矩形、文本、clip、输入如何映射。
固定管线足够把这件事讲清楚，而且零依赖、任何 Windows 机器都能跑。

> GLFW + GL3.3 的适配是本章练习之一。你需要替换的只有窗口/上下文创建和
> `render_draw_list()` 里的提交方式；`build_ui()` 和库代码完全不用改。

## 13.3 示例的结构

`examples/gl_win32/main.c` 约 800 行，可以分成五块：

```
create_atlas()         GDI 生成 128x128 字体图集
g_font                 把图集包装成 lui_font_iface
render_draw_list()     draw list -> OpenGL 顶点/批次
wnd_proc() / make_input()  Win32 消息 -> lui_input
build_ui() / main()    窗口、帧循环、示例界面
```

先看入口。`main()` 做四件事：

1. `SetProcessDPIAware()`，创建 640x480 客户区的窗口；
2. 创建 WGL 上下文，生成字体图集；
3. 创建 `lui_context`，把 `g_font` 和 `base_clip` 放进 `desc`；
4. 进入消息循环，每帧：

```c
in = make_input(a);
lui_begin_frame(a->ctx, &in, dt);
build_ui(a);
lui_end_frame(a->ctx);
render_draw_list(a, &a->ctx->draw_list);
SwapBuffers(a->dc);
```

`build_ui()` 里没有任何 OpenGL 调用；`render_draw_list()` 里没有任何控件知识。
这就是后端契约的边界。

## 13.4 字体图集：用 GDI 生成一张位图

示例只需要 ASCII。启动时创建一张 128x128 的 32 位 DIB：

- 16 列 × 8 行，每格 8×16；
- 用 `Consolas -13` 把字符 32..126 画进格子；
- 把 DIB 的 BGRA 转成 RGBA，**alpha 取 `max(r,g,b)`**，RGB 置 255；
- 左上角 `(0,0)` 写一个纯白像素，供矩形命令采样；
- `glTexImage2D` 上传，`GL_LINEAR` 过滤。

这里有一个容易踩的坑：**不要垂直翻转图集**。

DIB 用 `biHeight = -ATLAS_SIZE` 已经是顶向下的内存布局；OpenGL 的纹理坐标
`v=0` 对应上传数据的第一行。如果上传时再翻转一次，采样会落到相邻格子，
文字就会变成乱码。示例最初就是这样，去掉翻转后恢复正常。

图集只覆盖 ASCII，非 ASCII 码点回退到 `'?'` 格子。真正的字体解析
（TTF/OTF）是练习，不属于本章。

## 13.5 字体接口：把图集接进框架

第 8 章定义的 `lui_font_iface` 有四个回调。示例的实现：

```c
static float example_line_height(lui_font_id font) { return 16.0f; }

static lui_vec2 example_measure(lui_font_id font, const char* text, size_t bytes) {
    /* ASCII 8px，其他 16px；返回 {width, 16} */
}

static uint32_t example_glyphs(lui_font_id font, const char* text, size_t bytes,
                               lui_vec2 origin, lui_glyph* out,
                               uint32_t capacity) {
    /* 每个码点一个 8x16（或 16x16）的 rect + 图集 uv */
}

static lui_texture_id example_texture(lui_font_id font) { return 1; }
```

`lui_context_desc.font = &g_font` 之后，所有 `lui_label()` / `lui_button()` /
`lui_text_input()` 的文本测量和字形生成都会走这个接口。

`measure` 和 `glyphs` 必须对同一段文本给出一致的宽度和数量；否则文本布局
（居中、对齐、光标位置）会错位。示例用 `lui_utf8_next()` 遍历，保证两者
按同一个码点序列推进。

## 13.6 draw list → 顶点

`render_draw_list()` 只做一件事：遍历命令，把每个命令变成三角形。

### 矩形

一条 `LUI_DRAW_RECT` 可能包含两部分：

- 有边框时：整个 `rect` 用 `border_color` 画一个四边形；
- 有填充时：把 `rect` 向内缩 `border_width`，用 `color` 画内部四边形。

示例忽略 `radius`，所以圆角控件会显示成直角。这是刻意的简化：
圆角需要三角扇/更多顶点，适合放进练习。

矩形采样图集左上角的白色像素，UV 四个角都取 `0.5/128`，这样颜色完全由
顶点色决定。

### 文本

一条 `LUI_DRAW_TEXT` 的 `data` 是 `lui_glyph` 数组，`count` 是字形数。
每个字形有自己的 `rect`（屏幕坐标）和 `uv`（图集坐标），直接生成一个
带纹理坐标的四边形即可。

### 批次

所有矩形和字形都写进同一个顶点数组：

```c
typedef struct vertex { float x, y, u, v, r, g, b, a; } vertex;
```

每 6 个顶点一个四边形，`glDrawArrays(GL_TRIANGLES, ...)`。
顶点数组满（`MAX_VERTS = 65536`）或 clip 变化时 flush 一次。
示例没有按纹理分批——只有一个图集，所有命令共用它。

### 颜色与混合

颜色按 `lui_color` 的 sRGB 浮点值直接写进顶点，混合用：

```c
glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
```

OpenGL 1.1 没有 sRGB framebuffer，所以混合发生在 sRGB 空间。这和框架
"颜色是 sRGB、混合在显示空间"的约定一致；如果要物理正确的线性混合，
需要 GL3.3 + sRGB framebuffer，属于练习。

## 13.7 裁剪：每条命令的 clip 变成 glScissor

draw list 的每条命令都带一个 `clip` 快照（第 10 章）。后端不需要理解
裁剪树，只要：

1. 把逻辑坐标的 `clip` 转成窗口坐标；
2. y 轴翻转：`glScissor(x, height - (y + h), w, h)`；
3. clamp 到窗口；
4. 如果和当前 scissor 不同，先 `batch_flush()`，再 `glScissor()`。

示例的 `set_clip()` 做了这些，并在 clip 为空时返回 `false`，整条命令跳过。
这正是 `scroll_view` 里的按钮滚出视口后不再产生像素的原因。

## 13.8 输入：Win32 消息 → `lui_input`

`wnd_proc()` 只记录状态，不直接操作 UI：

| Win32 消息 | `lui_input` 字段 |
| --- | --- |
| `WM_MOUSEMOVE` | `mouse_pos` |
| `WM_LBUTTONDOWN/UP` | `mouse_down/pressed/released` 的 `LUI_MOUSE_LEFT` 位 |
| `WM_MOUSEWHEEL` | `wheel` |
| `WM_KEYDOWN/UP` | `keys_down` / `keys_pressed` 位图（vk 直接当索引） |
| `WM_CHAR` | `text_utf8` 缓冲（UTF-16 代理对转 UTF-8） |
| `GetKeyState` | `modifiers` 的 Shift/Ctrl/Alt |

`make_input()` 把这些状态组装成 `lui_input`，`lui_begin_frame()` 拷贝一份
快照。帧结束后示例清空 `pressed/released/wheel/text`，保证"按下"只发生一帧。

注意：示例把 Win32 虚拟键码直接当 `lui_input` 的键索引（`LUI_KEY_LEFT`
等宏就是 VK 值）。如果你的宿主用别的键码体系，在 `make_input()` 里映射即可。

## 13.9 示例界面

`build_ui()` 只用了公共控件 API：

```c
panel = lui_panel_begin(ctx, "root");
lui_node_set_layout(panel, &lui_layout_stack_iface, &a->panel_params);

lui_label(ctx, "title", "Live.UI - OpenGL example");
lui_label(ctx, "subtitle", "draw list -> batched quads, scissored clips, GDI atlas");
if (lui_button(ctx, "button", "Click me")) a->counter++;
lui_checkbox(ctx, "check", "Enable option", &a->checkbox_value);
lui_slider(ctx, "slider", &a->slider_value, 0.0f, 1.0f);
lui_text_input(ctx, "input", a->input_buffer, sizeof(a->input_buffer));

scroll = lui_scroll_view_begin(ctx, "scroll", 140.0f);
for (i = 0; i < 8; i++) {
    snprintf(a->item_text[i], ..., "Scroll item %d", i + 1);
    lui_button(ctx, a->item_text[i], a->item_text[i]);
}
lui_scroll_view_end(ctx);
```

运行后：

![Live.UI OpenGL 示例](../images/gl-example.png)

可以验证：

- 点 **Click me**：`counter` 递增，底部状态更新；
- 点 **Enable option**：复选框切换；
- 拖滑块：`slider` 数值变化；Tab 聚焦后用方向键微调；
- 点输入框后打字：文本进入 `input_buffer`，Backspace/Delete 可用；
- 鼠标滚轮在列表上滚动：8 个按钮在 140px 视口里滚动；
- Tab/Shift+Tab：焦点在按钮、复选框、滑块、输入框、滚动项之间移动。

## 13.10 构建与运行

```bat
build.bat
build\bin\Debug\gl_example.exe
```

Release：

```bat
build.bat Release
build\bin\Release\gl_example.exe
```

`build.bat` 会先生成解决方案，再编译 `liveui`、`liveui_tests`、`null_backend`
和 `gl_example`。示例需要 Windows + MSVC；库本身仍然不依赖 GL。

## 13.11 检查点

- [ ] `gl_example.exe` 能打开窗口，显示面板、按钮、复选框、滑块、输入框、滚动列表；
- [ ] 鼠标点击/拖动/滚轮和键盘输入都能改变界面；
- [ ] 关闭窗口后进程正常退出；
- [ ] `liveui` 的 link 依赖里没有 `opengl32`/`gdi32`/`user32`；
- [ ] 能指出 `build_ui()` 与 `render_draw_list()` 的边界：前者只碰节点/控件，后者只碰 draw list。

## 13.12 练习

1. **GLFW + OpenGL 3.3**：新建 `examples/gl_glfw`，用 shader/VAO/VBO 替换固定管线；`build_ui()` 原样复用。
2. **圆角矩形**：给 `LUI_DRAW_RECT` 增加三角扇，按 `radius` 生成圆角；注意内矩形和外边框的接缝。
3. **真正的字体图集**：用 stb_truetype 或 FreeType 生成动态图集，替换 `g_font`；验证中文/非 ASCII。
4. **按纹理分批**：示例只有一个图集；改成"纹理变化时 flush"，并统计 draw call。
5. **DPI 缩放**：把逻辑坐标乘 `dpi/96`，或改用 `WM_DPICHANGED`；对比文字清晰度。
6. **sRGB framebuffer**：GL3.3 下开启 `GL_FRAMEBUFFER_SRGB`，比较混合结果。

## 13.13 小结

这一章没有给库增加一行渲染代码。它只是把 draw list 翻译成顶点：

```
实时声明 UI → 布局/样式/动画 → 扁平命令流 → 后端批次 → GPU
```

库负责前四步，示例负责最后一步。下一章会沿着"可替换"继续：
不修改框架源码，自己实现一个布局、样式、动画曲线和控件。
