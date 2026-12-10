/*
 * Live.UI - 上下文与帧循环
 *
 * lui_context 是框架的运行时句柄：分配器、帧 arena、draw list、输入快照、
 * 帧计数都挂在它上面。宿主每帧的驱动顺序固定：
 *
 *     lui_context* ctx = lui_context_create(&desc);
 *     for (;;) {
 *         lui_begin_frame(ctx, &input, dt);
 *         // 声明 UI（第 4 章起）、向 ctx->draw_list 入队（第 6 章起）
 *         lui_end_frame(ctx);
 *         host_submit(&ctx->draw_list);
 *     }
 *     lui_context_destroy(ctx);
 *
 * 本章只建立生命周期和所有权；节点树、布局、paint 会在后续章节接到
 * begin_frame / end_frame 内部固定的位置上。
 */
#ifndef LUI_CONTEXT_H
#define LUI_CONTEXT_H

#include "lui_alloc.h"
#include "lui_arena.h"
#include "lui_draw_list.h"
#include "lui_node.h"

/*
 * 后续章节定义的策略接口。这里只前置声明 struct tag，不引入布局/样式/
 * 字体头文件；具体定义出现在第 5、7、8 章。
 */
struct lui_layout_iface;
struct lui_style_iface;
struct lui_font_iface;
struct lui_motion_iface;

/* 鼠标按键位掩码；用于 lui_input.mouse_down / pressed / released。 */
#define LUI_MOUSE_LEFT (1u << 0)
#define LUI_MOUSE_RIGHT (1u << 1)
#define LUI_MOUSE_MIDDLE (1u << 2)
#define LUI_MOUSE_X1 (1u << 3)
#define LUI_MOUSE_X2 (1u << 4)

/* 修饰键位掩码；用于 lui_input.modifiers。 */
#define LUI_MOD_SHIFT (1u << 0)
#define LUI_MOD_CTRL (1u << 1)
#define LUI_MOD_ALT (1u << 2)
#define LUI_MOD_SUPER (1u << 3)

/* 键盘位图：256 个键，宿主自己定义键码（通常直接用平台虚拟键）。 */
#define LUI_KEY_COUNT 256u
#define LUI_KEY_WORD_COUNT 8u

/*
 * 内置控件认识的常用键码。它们与 Windows 虚拟键值一致；宿主可以继续
 * 使用自己的键码，自定义控件只需按同样的位图读取输入。
 */
#define LUI_KEY_BACKSPACE 0x08u
#define LUI_KEY_TAB 0x09u
#define LUI_KEY_ENTER 0x0Du
#define LUI_KEY_ESCAPE 0x1Bu
#define LUI_KEY_SPACE 0x20u
#define LUI_KEY_END 0x23u
#define LUI_KEY_HOME 0x24u
#define LUI_KEY_LEFT 0x25u
#define LUI_KEY_UP 0x26u
#define LUI_KEY_RIGHT 0x27u
#define LUI_KEY_DOWN 0x28u
#define LUI_KEY_DELETE 0x2Eu

/* 文本光标哨兵：焦点刚落到文本控件上时，光标放到文本末尾。 */
#define LUI_TEXT_CURSOR_NONE ((size_t)-1)

_Static_assert(LUI_KEY_WORD_COUNT * 32u == LUI_KEY_COUNT,
               "key bitmap word count does not match LUI_KEY_COUNT");

/*
 * 一帧的输入快照。宿主填好后传给 lui_begin_frame，框架只读。
 *
 * 所有权：
 *   - 结构体按值拷贝进 context；
 *   - text_utf8 只是指针，字符串本身由宿主持有，必须在本帧 end_frame 之前
 *     保持有效；框架不会复制它。
 */
typedef struct lui_input {
    lui_vec2 mouse_pos;
    lui_vec2 mouse_delta;
    float wheel;

    uint32_t mouse_down;     /* 当前按住的键位掩码 */
    uint32_t mouse_pressed;  /* 本帧刚按下的键位掩码 */
    uint32_t mouse_released; /* 本帧刚抬起的键位掩码 */

    uint32_t keys_down[LUI_KEY_WORD_COUNT];
    uint32_t keys_pressed[LUI_KEY_WORD_COUNT];

    uint32_t modifiers;    /* LUI_MOD_* 位掩码 */
    const char* text_utf8; /* 本帧输入的 UTF-8 文本，可为 NULL */
} lui_input;

/*
 * 创建参数。所有字段都有默认值；desc 传 NULL 等价于全默认。
 *
 * allocator 为 NULL 时使用默认分配器。allocator 结构体会被拷贝进 context，
 * 但 user 指向的状态仍由使用者负责，必须活到 destroy。
 *
 * base_clip 是画布/视口矩形。默认 {0,0,0,0} 表示"什么都画不出来"，
 * 真正使用时应该设置成窗口客户区大小。
 *
 * frame_arena_size 是帧 arena 第一块 chunk 的容量；0 表示 4096 字节。
 *
 * layout/style/font/motion 是默认策略；为 NULL 时布局用 none/overlay、
 * 样式用默认主题、字体留空（第 8 章接入）、动画用 ease。
 */
typedef struct lui_context_desc {
    const lui_allocator* allocator;
    const struct lui_layout_iface* layout;
    const struct lui_style_iface* style;
    const struct lui_font_iface* font;
    const struct lui_motion_iface* motion;
    lui_rect base_clip;
    size_t frame_arena_size;
    uint32_t draw_capacity;       /* draw list 初始容量；0 表示默认 64 条 */
    uint32_t node_pool_block_size; /* 节点池每块节点数；0 表示逐节点分配 */
} lui_context_desc;

/*
 * 上下文。字段公开，方便宿主在自己的帧循环里直接访问 draw list 和输入；
 * 框架内部不假设它被藏在某个不透明指针后面。
 */
typedef struct lui_context {
    lui_allocator allocator; /* 分配器的值拷贝；arena 持有它的地址 */
    lui_arena frame_arena;   /* 每帧 begin_frame 时 reset */
    lui_draw_list draw_list; /* 每帧 begin_frame 时 reset，end_frame 后可提交 */

    lui_node root;     /* 内嵌树根；id=0，flags=LUI_NODE_FLAG_ROOT */
    lui_node* current; /* 当前父节点：begin_frame 指向 root，begin/end 时移动 */

    const struct lui_layout_iface* layout;
    const struct lui_style_iface* style;
    const struct lui_font_iface* font;
    const struct lui_motion_iface* motion;

    lui_input input;      /* 当前帧的输入快照 */
    float dt;             /* 当前帧秒数；负值/NaN 会被夹到 0 */
    uint64_t frame_index; /* 已开始的帧数，第一帧为 1 */
    bool in_frame;        /* begin_frame 与 end_frame 之间为 true */

    /*
     * 交互状态。hot_id 是 begin_frame 用上一帧几何算出的悬停节点；
     * active_id 是鼠标按下时捕获的节点（拖动期间保持）；focus_id 是键盘
     * 焦点。text_cursor 是当前焦点文本控件的字节光标（第 9 章）。
     */
    lui_id hot_id;
    lui_id active_id;
    lui_id focus_id;
    size_t text_cursor;

    /*
     * 布局测量缓存（第 15 章）：layout_epoch 每帧 +1，in_layout 只在
     * lui_layout_run 内部为 true。节点缓存命中要求 epoch 相同且 available
     * 相同，因此缓存不会跨帧保留。
     */
    uint64_t layout_epoch;
    bool in_layout;

    /* 节点池（第 15 章）：block_size=0 时 node_pool 始终为 NULL。 */
    void* node_pool;
    uint32_t node_pool_block_size;
} lui_context;

/*
 * 创建上下文。失败返回 NULL（上下文本身或帧 arena 分配失败）。
 * 成功后 frame_index = 0、in_frame = false、draw_list 为空。
 */
lui_context* lui_context_create(const lui_context_desc* desc);

/* 销毁上下文。必须不在帧内；ctx 为 NULL 时安全。 */
void lui_context_destroy(lui_context* ctx);

/*
 * 预留 draw list 容量。只能在帧外调用；成功返回 true。
 * desc.draw_capacity 在创建时完成同样的预留。
 */
bool lui_context_reserve_draw_list(lui_context* ctx, uint32_t capacity);

/*
 * 开始一帧：
 *   1. 保存 dt 和输入快照（input 可为 NULL，表示全零输入）；
 *   2. 用上一帧的几何做命中测试，写入 hot_id，并处理释放捕获/点空白清焦点；
 *   3. 推进所有活跃动画（第 11 章），把当前值写回节点属性；
 *   4. frame_index += 1；
 *   5. reset 帧 arena（上一帧的临时内存全部失效）；
 *   6. reset draw list（上一帧的命令不应该再被提交）。
 *
 * 必须在上一帧 end_frame 之后调用；重复 begin 在 Debug 下断言。
 */
void lui_begin_frame(lui_context* ctx, const lui_input* input, float dt);

/*
 * 结束一帧。当前实现先剪枝节点树，再清除 in_frame；后续章节会在这里
 * 依次接上布局和 paint。draw list 在返回后仍然有效，宿主可以提交。
 *
 * 必须与 begin_frame 成对，且所有 lui_node_begin 都已 lui_node_end。
 * Debug 下未 begin 就 end、或仍有未闭合节点会断言。
 */
void lui_end_frame(lui_context* ctx);

#endif /* LUI_CONTEXT_H */
