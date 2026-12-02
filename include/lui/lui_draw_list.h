/*
 * Live.UI - 绘制命令列表
 *
 * 这是 UI 框架与后端之间唯一的契约：
 *   - 框架把"要画什么"写进一个扁平的命令数组；
 *   - 后端只读这个数组，把它翻译成自己的 draw call。
 *
 * 这里没有任何 OpenGL/D3D/Vulkan 类型，也没有"创建纹理 / 绑定管线"的接口。
 * 纹理只是一个不透明的 64 位句柄，含义由后端解释。
 *
 * 坐标系与 lui_math.h 一致：左上角原点，x 向右，y 向下，逻辑像素。
 */
#ifndef LUI_DRAW_LIST_H
#define LUI_DRAW_LIST_H

#include "lui_alloc.h"
#include "lui_color.h"
#include "lui_math.h"

/* 0 表示"无纹理"；非 0 值的含义完全由后端决定。 */
typedef uint64_t lui_texture_id;
#define LUI_TEXTURE_NONE ((lui_texture_id)0)

typedef enum lui_draw_kind {
    LUI_DRAW_RECT = 0, /* 实心/圆角矩形，可带边框 */
    LUI_DRAW_TEXT,     /* 一组已排好版的字形四边形 */
    LUI_DRAW_IMAGE,    /* 纹理的一个子矩形 */
    LUI_DRAW_CUSTOM    /* 后端自定义命令 */
} lui_draw_kind;

/*
 * 一个字形四边形。
 * rect 是目标矩形（逻辑像素）；uv 是纹理坐标（0..1，左上为 0,0）。
 * 本章不生成字形，只定义数据结构；真正的文本排版在第 8 章。
 */
typedef struct lui_glyph {
    lui_rect rect;
    lui_rect uv;
} lui_glyph;

/*
 * 一条绘制命令。
 *
 * 字段是"超集"：不同 kind 只使用其中一部分，其余为 0。
 * 这样后端可以用一个固定大小的结构体遍历所有命令；代价是每条命令
 * 多占一些内存。第 15 章做性能优化时可以再拆成 union / SoA。
 *
 * 所有权：
 *   - rect / clip / uv / color 等都是值拷贝；
 *   - data 指向的外部内存（字形数组、自定义负载）不属于 draw list，
 *     必须在后端消费完之前保持有效。
 */
typedef struct lui_draw_cmd {
    uint32_t kind;  /* lui_draw_kind */
    uint32_t flags; /* 保留；目前恒为 0 */

    lui_rect rect;  /* 几何范围（逻辑像素，屏幕坐标） */
    lui_rect clip;  /* 当前裁剪矩形；入队时已保证 rect 与它相交 */
    lui_rect uv;    /* 仅 LUI_DRAW_IMAGE 使用；0..1 */

    lui_color color;        /* 主色 / tint */
    float radius;           /* 圆角半径，0 表示直角 */
    float border_width;     /* 边框宽度，0 表示无边框 */
    lui_color border_color; /* 边框颜色 */

    lui_texture_id texture; /* 文字图集或图像纹理；0 表示无 */
    const void* data;       /* 字形数组 / 自定义负载；可为 NULL */
    uint32_t count;         /* 字形数量 / 自定义负载字节数 */
    uint32_t custom_id;     /* 仅 LUI_DRAW_CUSTOM：后端自定义命令 ID */
} lui_draw_cmd;

/* 裁剪栈的最大嵌套深度。超过时 push 返回 false，不会破坏已有状态。 */
#define LUI_DRAW_CLIP_STACK_MAX 32

/*
 * 绘制列表。
 *
 * 命令数组由 list 自己的 allocator 扩容；reset 只清空 count，保留容量。
 * 因此连续帧之间不会反复申请/释放命令数组。
 *
 * clip 是"当前裁剪矩形"，每条命令入队时拷贝一份到 cmd.clip。
 * 后端不需要维护 scissor 栈，遇到命令直接设置裁剪即可。
 */
typedef struct lui_draw_list {
    lui_allocator allocator;
    lui_draw_cmd* cmds;
    uint32_t count;
    uint32_t capacity;

    lui_rect base_clip; /* 视口/画布的逻辑矩形，由调用者提供 */
    lui_rect clip;      /* 当前裁剪矩形 */
    uint32_t clip_depth;
    lui_rect clip_stack[LUI_DRAW_CLIP_STACK_MAX];
} lui_draw_list;

/*
 * 初始化。allocator 为 NULL 时使用默认分配器；base_clip 是画布矩形。
 * 初始化后 count = 0，capacity = 0，第一次 push 时才申请命令数组。
 */
void lui_draw_list_init(lui_draw_list* list, const lui_allocator* allocator,
                        lui_rect base_clip);

/* 释放命令数组。之后必须重新 init 才能继续使用。 */
void lui_draw_list_destroy(lui_draw_list* list);

/* 清空命令，恢复 base_clip；保留已申请的容量。 */
void lui_draw_list_reset(lui_draw_list* list);

/*
 * 保证至少能容纳 capacity 条命令。
 * 返回 false 表示分配失败；原有命令和容量保持不变。
 */
bool lui_draw_list_reserve(lui_draw_list* list, uint32_t capacity);

/*
 * 修改画布矩形。只能在 clip_depth == 0 时调用（例如窗口 resize 后、
 * 开始新一帧之前）。Debug 下会断言。
 */
void lui_draw_list_set_base_clip(lui_draw_list* list, lui_rect clip);

/* 当前裁剪矩形（已与 base_clip 及所有 push 的矩形相交）。 */
lui_rect lui_draw_list_clip(const lui_draw_list* list);

/*
 * 压入一个裁剪矩形，新裁剪 = 当前裁剪 ∩ clip。
 *
 * 返回 false 只表示裁剪栈已满。即使交集为空也返回 true，并压入一个空矩形，
 * 这样调用者可以无条件成对 pop，而不用区分"空裁剪"和"失败"。
 */
bool lui_draw_list_push_clip(lui_draw_list* list, lui_rect clip);

/* 弹出最近一次 push 的裁剪。必须与 push 成对；空栈在 Debug 下断言。 */
void lui_draw_list_pop_clip(lui_draw_list* list);

/*
 * 以下是绘制命令的入队函数。
 *
 * 返回值统一为 bool：
 *   - false：rect 为空、完全被裁剪掉、参数非法或分配失败；
 *   - true：命令已追加到 list。
 *
 * 被裁剪掉的命令不会进入数组，因此后端不需要处理大量不可见命令。
 */

/* 完整矩形命令：可指定圆角、边框宽度和边框颜色。 */
bool lui_draw_rect_ex(lui_draw_list* list, lui_rect rect, lui_color color,
                      float radius, float border_width,
                      lui_color border_color);

/* 常用简写：直角、无边框。 */
static inline bool lui_draw_rect(lui_draw_list* list, lui_rect rect,
                                 lui_color color) {
    return lui_draw_rect_ex(list, rect, color, 0.0f, 0.0f,
                            lui_color_transparent());
}

/*
 * 文字命令。glyphs 指向 count 个已排好版的字形四边形，必须在本帧
 * 后端消费完之前保持有效；texture 通常来自字体图集。
 */
bool lui_draw_text(lui_draw_list* list, lui_rect rect, lui_color color,
                   lui_texture_id texture, const lui_glyph* glyphs,
                   uint32_t count);

/*
 * 图像命令。uv 是纹理内的归一化子矩形（例如图标图集的一格）；
 * tint 会与纹理颜色相乘。
 */
bool lui_draw_image(lui_draw_list* list, lui_rect rect,
                    lui_texture_id texture, lui_rect uv, lui_color tint);

/*
 * 自定义命令。custom_id 由使用者/后端约定；data 可以指向任意负载，
 * payload_size 是负载字节数。data 可为 NULL（payload_size 为 0 时）。
 */
bool lui_draw_custom(lui_draw_list* list, lui_rect rect, uint32_t custom_id,
                     const void* data, uint32_t payload_size,
                     lui_color tint);

#endif /* LUI_DRAW_LIST_H */
