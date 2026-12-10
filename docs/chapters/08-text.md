# 第 8 章：文本与字体

## 本章目标

第 7 章的 `label` 还只是一个半透明圆角矩形。它知道自己的颜色和圆角，
却不知道要显示什么字。

本章把"文字"接进流水线：

> UTF-8 字节 → 码点 → 字体度量/字形 → `lui_glyph` 数组 → `LUI_DRAW_TEXT` 命令。

关键约束是：**框架不解析字体文件、不创建纹理、不绑定图形 API**。
字体接口只描述"怎么量、怎么产生字形"，调试字体用矩形代替字形，
所以没有字体资源也能跑通全部测试。

学完本章，你应该能解释：

1. 为什么 UTF-8 解码要拒绝 overlong、surrogate 和截断序列；
2. `lui_font_iface` 为什么按"行 + 字节数"测量，而不是接收 `char*` 字符串；
3. 文本布局为什么只做显式换行，自动折行留给谁；
4. `lui_glyph` 数组的所有权为什么必须在 frame arena；
5. `label` 为什么可以只保存文本指针，而不复制字符串；
6. 一条 `LUI_DRAW_TEXT` 命令和"一个字形"是什么关系。

## 0. 先跑起来

```bat
build.bat
build\bin\Debug\liveui_tests.exe
build\bin\Debug\null_backend.exe
```

现在有十一组测试，新增 `utf8` 和 `text`：

```
[ RUN ] utf8
[ OK  ] utf8
[ RUN ] text
[ OK  ] text

11 test function(s), 0 failed, 0 check failure(s)
```

空后端的输出从三条 RECT 变成了"一条 RECT + 两条 TEXT"：

```
[null_backend] 3 command(s), clip depth=0
#0 RECT   rect=(0,0 320x200) ... radius=4.0 border=1.0
#1 TEXT   rect=(16,16 56x16) clip=(0,0 320x200) color=(0.60,0.64,0.72,0.40) texture=0 glyphs=7
#2 TEXT   rect=(16,40 216x16) clip=(0,0 320x200) color=(0.60,0.64,0.72,0.40) texture=0 glyphs=27
```

`glyphs=7` 对应 `"Live.UI"` 的 7 个码点。注意：**一条 TEXT 命令携带整个
字形数组**，不是每个字一条命令。这正是第 2 章把 `count` 和 `data` 放进
`lui_draw_cmd` 的原因。

## 8.1 先解 UTF-8，再谈字体

UI 字符串来自 UTF-8 字节流。如果按 `char` 迭代，一个汉字会被当成 3 个
字符，测量、光标、删除都会出错。所以第一步是把字节流解成码点。

`lui_utf8_decode` 的规则：

```c
uint32_t lui_utf8_decode(const char* s, uint32_t* codepoint);
```

- 成功返回消耗的字节数（1–4），并写入码点；
- `s` 为 `NULL`、遇到 `'\0'` 或序列非法时返回 0；
- 拒绝：
  - overlong 编码（例如 `C0 80` 表示 `U+0000`）；
  - surrogate（`U+D800..U+DFFF`，它们不是合法码点）；
  - 超过 `U+10FFFF`；
  - 截断序列和孤立的续字节。

示例：

```c
uint32_t cp = 0;
uint32_t n = lui_utf8_decode("\xE4\xB8\xAD", &cp); // n == 3, cp == 0x4E2D
```

### 为什么还需要 decode_n

文本布局会把一行切成 `[start, start + bytes)` 的片段。这个片段不以
`'\0'` 结尾，不能直接用 `strlen`。因此提供有界版本：

```c
uint32_t lui_utf8_decode_n(const char* s, size_t bytes, uint32_t* codepoint);
```

它最多读取 `bytes` 个字节，语义与 `lui_utf8_decode` 相同。

### next 的容错

遍历时如果遇到非法字节，`lui_utf8_next` 会**前进 1 字节**并返回 0：

```c
uint32_t lui_utf8_next(const char** cursor, uint32_t* codepoint);
```

这样调用者不会死循环。`lui_text_glyph_count` 和调试字体都用同样的
"非法字节跳过"规则，保证容量检查和实际生成的字形数一致。

## 8.2 字体接口：只描述度量与字形

字体接口刻意保持很小：

```c
typedef struct lui_font_iface {
    const char* name;

    float (*line_height)(lui_font_id font);

    lui_vec2 (*measure)(lui_font_id font, const char* text, size_t bytes);

    uint32_t (*glyphs)(lui_font_id font, const char* text, size_t bytes,
                       lui_vec2 origin, lui_glyph* out, uint32_t capacity);

    lui_texture_id (*texture)(lui_font_id font);
} lui_font_iface;
```

为什么是 `(text, bytes)` 而不是 `(const char* text)`？

- 布局层已经按行切好了片段，接口不应该再要求调用者复制成 C 字符串；
- 有界接口让"这一行"和"下一行"共享同一块原始缓冲区，零拷贝；
- 字体实现可以自己决定遇到非法字节时跳过还是画替换字形。

接口不包含：

- `load_font` / `create_atlas` / `upload_texture`：这些是宿主或示例后端的
  职责，框架只持有 `lui_font_id` 和 `lui_texture_id`；
- 字形缓存、字距调整、连字：它们属于更复杂的文本整形，当前用不到；
- 颜色：颜色是命令级 tint，同一份字形可以被不同颜色复用。

### 内置调试字体

`LUI_FONT_DEBUG` 是一个不依赖任何资源的字体：

| 属性 | 值 |
| --- | --- |
| 行高 | 16px |
| ASCII 字形 | 8×16 |
| 非 ASCII 字形 | 16×16 |
| UV | 全 0（无纹理） |
| texture | `LUI_TEXTURE_NONE` |

它生成的 `lui_glyph.rect` 就是"这个字要占的矩形"。后端即使不会画字，
也可以用它验证布局和命令流；第 13 章的 GL 示例会把它替换成真正的
字体图集。

### 容量不足时全有或全无

`glyphs` 的约定是：

- 先数需要多少字形；
- `capacity` 不足时返回 0，并且不写 `out`；
- 成功时返回写入数量。

这样文本布局不会产生"写了一半"的数组，调用者可以安全地回退。

## 8.3 文本布局：显式换行 + 对齐

本章的文本布局只解决两件事：

1. `'\n'` 换行（紧邻的 `'\r'` 被忽略，兼容 CRLF）；
2. 每一行按 `LEFT` / `CENTER` / `RIGHT` 水平对齐。

```c
typedef enum lui_text_align {
    LUI_TEXT_ALIGN_LEFT = 0,
    LUI_TEXT_ALIGN_CENTER,
    LUI_TEXT_ALIGN_RIGHT
} lui_text_align;
```

测量：

```c
lui_vec2 lui_text_measure(lui_context* ctx, lui_font_id font,
                          const char* text);
```

- 宽度取最长行；
- 高度 = 行数 × `line_height`；
- 空文本返回 `{0, 0}`；
- 不做自动折行，所以不需要 `max_width`。

排版：

```c
uint32_t lui_text_layout(lui_context* ctx, lui_font_id font,
                         const char* text, lui_rect rect, lui_text_align align,
                         lui_glyph* glyphs, uint32_t capacity);
```

- 第 `i` 行的基线 `y = rect.y + i * line_height`；
- 对齐偏移不会小于 `rect.x`：文本比 `rect` 宽时按左对齐处理，避免跑出
  容器左侧；
- `capacity` 不足返回 0；
- 返回值是字形总数。

为什么不做自动折行？因为"在哪断行"是排版策略：

- 英文按空格断，中文按字断，URL 不能随便断；
- 连字符、标点避头尾、双向文本都会改变结果；
- 这些需要字体/语言信息，不应该塞进一个 200 行的核心函数。

当前版本把"显式换行"作为最小契约；自动折行可以在示例层或后续章节
基于 `measure` 逐段实现。

## 8.4 从文本到 TEXT 命令

`lui_paint_text` 把上面三步串起来：

```c
bool lui_paint_text(lui_paint_ctx* ctx, lui_rect rect, lui_color color,
                    lui_font_id font, const char* text, lui_text_align align);
```

步骤：

1. `strlen(text)` 是字形数的安全上界（一个 UTF-8 字节最多对应一个字形）；
2. 从 `ctx->context->frame_arena` 分配 `lui_glyph` 数组；
3. `lui_text_layout` 填充数组；
4. 取字体纹理，调用 `lui_draw_text`。

```c
uint32_t max_glyphs = (uint32_t)strlen(text);
lui_glyph* glyphs =
    LUI_ARENA_ARRAY(&ctx->context->frame_arena, lui_glyph, max_glyphs);

uint32_t count = lui_text_layout(ctx->context, font, text, rect, align,
                                 glyphs, max_glyphs);
const lui_font_iface* iface = lui_font_iface_for(ctx->context);
return lui_draw_text(ctx->draw_list, rect, color,
                     iface->texture(font), glyphs, count);
```

这里有三条所有权规则：

- `glyphs` 在 frame arena 里，下一次 `begin_frame` 会被重置；
- `lui_draw_text` 只保存指针，不复制数组；
- 后端必须在 `end_frame` 之后、下一帧开始之前消费完命令。

所以 `lui_draw_cmd.data` 的注释写着"必须在本帧后端消费完之前有效"，
不是随便说说的。

### label 怎么保存文本

`lui_label` 不复制字符串，只把调用者的指针存进 `node->user`：

```c
lui_vec2 size = lui_text_measure(ctx, LUI_FONT_DEBUG, text);
lui_node_set_preferred_size(node, max(size.x, 8.0f), max(size.y, 16.0f));
node->user = (void*)text;
```

paint 时再读出来：

```c
const char* text = (const char*)node->user;
lui_font_id font = style->font != LUI_FONT_NONE ? style->font : LUI_FONT_DEBUG;
lui_paint_text(ctx, node->world_rect, style->color, font, text,
               LUI_TEXT_ALIGN_LEFT);
```

约束：**字符串必须活到本帧 `end_frame`**。字符串字面量、长期缓冲区都没
问题；如果字符串是循环里的临时 `char buf[64]`，只要在 `end_frame` 之前
不离开作用域即可。下一帧 label 会重新声明并覆盖 `node->user`。

这也是为什么 label 的 `preferred_size` 在声明阶段就算好：布局需要尺寸，
而字体度量是纯函数，不需要等 paint。

### 样式里的字体

第 7 章的 `lui_style` 已有 `font` 和 `font_size`：

- `font` 是 `lui_font_id`，本轮用 `LUI_FONT_DEBUG`；
- `font_size` 暂时不参与调试字体度量。调试字体的行高固定 16px，
  字号应该由宿主选择对应的 `font_id`（例如同一字体 14px/16px 各一个
  图集页），第 13 章接真实字体时再展开。

## 8.5 测试覆盖了什么

`tests/test_utf8.c`：

1. 1–4 字节合法序列；
2. overlong、surrogate、超过 `U+10FFFF`、截断、孤立续字节、`0xFF`；
3. 有界解码：3 字节字符只给 2 字节时必须失败；
4. 编码/解码往返；
5. 遍历与计数：非法字节被跳过且不改变后续解析。

`tests/test_text.c`：

1. 测量：`"Hello"` = 40×16；`"中文"` = 32×16；`"Hi\nOK"` = 16×32；
2. 单行排版：5 个字形，x 依次加 8；
3. 换行：第二行 `y` 增加 16，CRLF 不产生额外字形；
4. 左/中/右对齐；
5. 容量不足返回 0，容量刚好成功；
6. 非法 UTF-8 不崩溃、字形数一致；
7. label 集成：panel 一条 RECT + label 一条 TEXT，`count == 2`。

## 8.6 检查点

完成以下改动，确认你理解了数据流：

1. 把调试字体的 ASCII 步进从 8 改成 10，重新编译。哪些测试会失败？
   为什么 `"Hello"` 的测量值和字形位置会同时变化？
2. 给 `lui_text_layout` 加一个 `max_width` 参数，用贪心策略在空格处
   折行。想想为什么这个实现是 O(n²)，以及怎样用一次 measure 避免它。
3. 写一个自定义 `lui_font_iface`：所有字符都是 4×8，行高 8，texture 为 0。
   通过 `lui_context_desc.font` 安装，观察 null_backend 的输出。
4. 把 `label` 的文本指针改成复制到 frame arena，比较两种做法的生命周期
   和内存开销。

### 练习

- 增加 `lui_text_layout_vertical`，支持 TOP/MIDDLE/BOTTOM；
- 实现 `lui_text_ellipsis`：超宽时截断并追加 `…`；
- 给 `lui_font_iface` 增加 `glyph_advance`，让文本布局不依赖整行测量；
- 为 `LUI_DRAW_TEXT` 写一个只打印每个字形矩形的调试后端；
- 讨论：如果 `glyphs` 在 paint 阶段分配失败，应该静默跳过还是让整帧失败？

## 本章不做什么

- **不做自动折行/断词**：显式 `'\n'` 之外不改变行；
- **不做 bidi、阿拉伯文整形、连字、字距调整**：复杂脚本交给宿主或后续扩展；
- **不解析字体文件**：没有 TTF/OTF 加载，没有字形轮廓；
- **不创建/上传图集**：`texture` 只是不透明 ID，资源管理属于示例后端；
- **不做字体回退/emoji 彩色字形**：一个 `font_id` 对应一套字形；
- **不做文本选择/光标/输入法**：第 9 章的基础控件只做最小文本输入。

下一章开始，`button`、`checkbox`、`slider` 会直接复用本章的
`lui_text_measure` 和 `lui_paint_text`，把"能显示文字"变成"能交互"。
