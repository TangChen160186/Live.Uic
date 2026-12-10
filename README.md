# Live.UI

一个用 C11 写的、面向游戏引擎的 UI 框架。

它的目标不是再做一个"全能 GUI 库"，而是提供一套**小而清晰、可替换**的 UI 基础设施：

- **保留布局（retained layout）**：界面是一棵树，节点的位置和尺寸由布局系统计算并跨帧保留。
- **立即绘制（immediate paint）**：每帧用普通 C 代码重新声明界面、发出绘制命令，不维护长期存在的"控件对象"。
- **核心可抽离**：分配器、布局、样式、动画、字体、绘制命令流都可以替换。
- **不绑定图形 API**：框架不包含 OpenGL/D3D/Vulkan 后端。后端只是 `examples/` 里的消费者。

> 当前状态：第 15 章"性能与调试"已完成（可选节点池、帧内布局测量缓存、draw list 预留、调试统计/矩形覆盖层、1 万节点压力测试）。
> 第 1–14 章的分配器、Arena、几何、颜色、命令流、帧循环、节点树、布局、paint、样式、文本、基础控件、裁剪滚动、动画、焦点、OpenGL 示例与自定义扩展已稳定。
> 教程：[第 1 章](docs/chapters/01-core.md) · [第 2 章](docs/chapters/02-drawlist.md) · [第 3 章](docs/chapters/03-context.md) · [第 4 章](docs/chapters/04-node-tree.md) · [第 5 章](docs/chapters/05-layout.md) · [第 6 章](docs/chapters/06-paint.md) · [第 7 章](docs/chapters/07-style.md) · [第 8 章](docs/chapters/08-text.md) · [第 9 章](docs/chapters/09-widgets.md) · [第 10 章](docs/chapters/10-clip-scroll.md) · [第 11 章](docs/chapters/11-animation.md) · [第 12 章](docs/chapters/12-focus.md) · [第 13 章](docs/chapters/13-gl-example.md) · [第 14 章](docs/chapters/14-extensions.md) · [第 15 章](docs/chapters/15-performance.md)。
> 完整的架构与后续章节见 [docs/00-architecture.md](docs/00-architecture.md) 与 [docs/roadmap.md](docs/roadmap.md)。

## 设计原则

1. **数据与策略分离。** 节点树、布局结果、绘制命令是数据；布局算法、样式解析、动画曲线是策略。
2. **帧内指针稳定。** 节点和帧内临时数据在一次 `begin_frame` / `end_frame` 之间不会因为扩容而移动。
3. **绘制命令是唯一后端契约。** 后端只需要消费一个扁平的 `lui_draw_list`，不需要知道控件、布局或样式。
4. **没有隐藏的全局状态。** 所有状态都在 `lui_context` 里；默认分配器/vtable 是只读的。
5. **先能测试，再谈效果。** 核心模块不依赖窗口和 GPU，纯 C 单元测试即可验证。

## 不是什么

- 不是软光栅化器：我们只生成绘制命令，不画像素。
- 不是窗口/输入库：窗口创建、鼠标键盘原始事件由宿主提供。
- 不是开箱即用的控件全家桶：控件建立在核心之上，且可以替换。
- 不是 C++ 框架：公共头文件保持 C11 可编译，避免 C++ 特性泄漏到接口。

## 环境要求

第一版只支持 **Windows + MSVC**：

- Windows 10/11 x64
- Visual Studio 2026（MSVC v145），安装"使用 C++ 的桌面开发"
- [Premake 5](https://premake.github.io/)（可选：`gen_vs.bat` 会使用 `tools\premake5` 或 `PATH` 中的 `premake5`，缺失时自动下载 5.0.0 到 `tools\premake5`）

如果使用 Visual Studio 2022，把 [premake5.lua](premake5.lua) 里的 `toolset "v145"` 改成 `"v143"`，再运行 `gen_vs.bat vs2022`。

## 构建与测试

只生成 Visual Studio 解决方案（不编译）：

```bat
gen_vs.bat
```

默认生成 `build\LiveUI.slnx`，用 Visual Studio 2026 打开即可。找不到 `premake5` 时，首次运行会自动下载 5.0.0 到 `tools\premake5`（该目录已在 `.gitignore` 中）。VS 2022 用户先把 [premake5.lua](premake5.lua) 里的 toolset 改成 `v143`，再运行 `gen_vs.bat vs2022` 生成 `build\LiveUI.sln`。

方式一：一键脚本（生成 + 编译）

```bat
build.bat
build\bin\Debug\liveui_tests.exe
build\bin\Debug\null_backend.exe
```

方式二：手动（假设 `premake5` 在 `PATH` 中）

```bat
premake5 vs2026
msbuild build\LiveUI.slnx /p:Configuration=Debug /p:Platform=x64
build\bin\Debug\liveui_tests.exe
build\bin\Debug\null_backend.exe
```

如果 premake5 是 `gen_vs.bat` 下载的，把第一行换成 `tools\premake5\premake5.exe vs2026`。

Release：

```bat
build.bat Release
build\bin\Release\liveui_tests.exe
build\bin\Release\null_backend.exe
```

图形示例（Windows + OpenGL）：

```bat
build.bat
build\bin\Debug\gl_example.exe
```

示例用 Win32 + WGL + OpenGL 1.1，不引入 GLFW/SDL；它只消费 `lui_draw_list`，
`liveui` 库本身仍然不链接 `opengl32`/`gdi32`/`user32`。

生成的项目文件在 `build/`，不要提交；`premake5.lua` 才是构建配置的唯一来源。

## 目录结构

```
include/lui/          公共头文件（使用者只需要 include 这里）
  lui_types.h         基础类型、宏、lui_id
  lui_alloc.h         分配器接口
  lui_arena.h         线性分配器
  lui_math.h          vec2 / rect
  lui_color.h         颜色
  lui_draw_list.h     绘制命令流与裁剪栈
  lui_context.h       上下文、输入快照与帧循环
  lui_node.h          节点树、ID 与帧访问标记
  lui_layout.h        measure/arrange 布局接口、none 与 stack
  lui_paint.h         paint 遍历、绘制回调与裁剪辅助
  lui_style.h         样式属性包、状态位与解析策略
  lui_anim.h          通道动画、动画槽与完成回调
  lui_motion.h        运动曲线接口与线性/缓动/弹簧
  lui_focus.h         焦点查询、Tab 遍历与键盘读取
  lui_debug.h         节点/命令/arena 统计与矩形覆盖层
  lui_utf8.h          UTF-8 编解码与遍历
  lui_font.h          字体接口与内置调试字体
  lui_text.h          文本测量、换行/对齐布局
  lui_widgets.h       panel / label / button / checkbox / slider / text_input / scroll_view
src/core/             核心实现
src/fonts/            调试字体等字体实现
src/widgets/          内置控件实现
tests/                不依赖 GPU 的单元测试
docs/                 架构、路线图、分章教程
build/                Premake/VS 生成物（忽略）
examples/null_backend/  只打印命令的示例后端
examples/gl_win32/      Win32 + OpenGL 1.1 示例后端（不属于 liveui）
tools/premake5/       gen_vs.bat 自动下载的 premake5（忽略）
```

## 路线图

| 章节 | 内容 | 状态 |
| --- | --- | --- |
| 0 | 架构与约定 | 文档完成 |
| 1 | 分配器、Arena、几何、颜色 | **完成** |
| 2 | DrawList 与空后端 | **完成** |
| 3 | Context、帧循环、输入 | **完成** |
| 4 | 节点树与 ID | **完成** |
| 5 | 布局系统 | **完成** |
| 6 | Paint 与控件基类 | **完成** |
| 7 | 样式系统 | **完成** |
| 8 | 文本与字体 | **完成** |
| 9 | 基础控件 | **完成** |
| 10 | 裁剪与滚动 | **完成** |
| 11 | 动画 | **完成** |
| 12 | 焦点与键盘 | **完成** |
| 13 | OpenGL 示例后端 | **完成** |
| 14 | 自定义布局/样式/动画 | **完成** |
| 15 | 性能与调试工具 | **完成** |

## 许可

尚未选择许可证。在正式发布前请不要假定它可以用于商业项目。
