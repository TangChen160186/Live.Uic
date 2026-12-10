/*
 * Live.UI - 布局
 *
 * 布局分两个阶段：
 *   - measure：自底向上。给定可用空间，返回期望尺寸。
 *   - arrange：自顶向下。给定最终矩形（父坐标），安排自己与子节点。
 *
 * 约定：
 *   - measure 不修改节点位置；available 的分量 < 0 表示该轴无约束。
 *   - arrange 只写 rect / world_rect / 子节点关系，不碰颜色和绘制命令。
 *   - world_rect 由框架在 arrange 之后沿父链累加。
 *   - 布局参数通过 lui_layout.data 传入；框架不拷贝、不释放，调用者负责
 *     保证它在节点使用期间有效。
 */
#ifndef LUI_LAYOUT_H
#define LUI_LAYOUT_H

#include "lui_math.h"

struct lui_node;
struct lui_context;

typedef struct lui_layout_iface {
    const char* name;

    /* 自底向上：给定可用空间，返回期望尺寸。available < 0 表示无约束。 */
    lui_vec2 (*measure)(struct lui_node* node, lui_vec2 available);

    /* 自顶向下：给定最终矩形（父坐标），安排自己与子节点。 */
    void (*arrange)(struct lui_node* node, lui_rect final_rect);
} lui_layout_iface;

typedef struct lui_layout {
    const lui_layout_iface* iface; /* NULL 等价 lui_layout_none_iface */
    void* data;                    /* 布局参数；框架不拥有 */
} lui_layout;

/* -------------------------------------------------------------------------
 * 内置布局
 * ---------------------------------------------------------------------- */

/*
 * none：叶子布局。期望尺寸取 node->preferred_size（受 available 约束）；
 * arrange 只把自己的 rect 设为最终矩形，不安排子节点。
 */
extern const lui_layout_iface lui_layout_none_iface;

/*
 * stack：单行/单列。
 *
 * 参数是 lui_stack_params，通过 node->layout.data 传入。参数为 NULL 时使用
 * 默认值：纵向、gap=0、无 padding、主轴/交叉轴都靠 start。
 */
extern const lui_layout_iface lui_layout_stack_iface;

typedef enum lui_stack_direction {
    LUI_STACK_VERTICAL = 0,
    LUI_STACK_HORIZONTAL = 1
} lui_stack_direction;

typedef enum lui_align {
    LUI_ALIGN_START = 0,
    LUI_ALIGN_CENTER,
    LUI_ALIGN_END,
    LUI_ALIGN_STRETCH /* 仅交叉轴有意义；主轴遇到时按 start 处理 */
} lui_align;

typedef struct lui_stack_params {
    lui_stack_direction direction;
    float gap;            /* 相邻子节点间距 */
    lui_inset padding;    /* 内容区内缩 */
    lui_align main_align; /* 主轴剩余空间的分配 */
    lui_align cross_align;

    /*
     * true 时主轴允许溢出：子节点按自然尺寸排列，不因剩余空间不足而收缩，
     * 由滚动容器负责裁剪/滚动。此时 measure 的尺寸优先取 preferred_size
     * （滚动视口高度），并把自然内容尺寸写入 node->content_size。
     */
    bool allow_overflow;
} lui_stack_params;

static inline lui_stack_params lui_stack_params_default(void) {
    lui_stack_params p;
    p.direction = LUI_STACK_VERTICAL;
    p.gap = 0.0f;
    p.padding = lui_inset_all(0.0f);
    p.main_align = LUI_ALIGN_START;
    p.cross_align = LUI_ALIGN_START;
    p.allow_overflow = false;
    return p;
}

/* -------------------------------------------------------------------------
 * 入口
 *
 * 通常由 lui_end_frame 自动调用 lui_layout_run；下面三个函数用于测试、
 * 工具或自定义流程。
 * ---------------------------------------------------------------------- */

/* 调用节点自己的布局策略做 measure；node 为 NULL 返回零尺寸。 */
lui_vec2 lui_layout_measure(struct lui_node* node, lui_vec2 available);

/* 调用节点自己的布局策略做 arrange（会递归安排子节点）。 */
void lui_layout_arrange(struct lui_node* node, lui_rect final_rect);

/* 沿子树累加 world_rect：world = rect + parent_world_pos。 */
void lui_layout_update_world(struct lui_node* node, lui_vec2 parent_world_pos);

/*
 * 对整棵树跑布局：以 draw list 的 base_clip 为视口。
 *
 * 根节点默认是 overlay：每个顶层子节点都拿到整个视口。给根设置 stack
 * 布局可以改为按行/列排列顶层子节点。布局结果写入 rect / world_rect。
 */
void lui_layout_run(struct lui_context* ctx);

#endif /* LUI_LAYOUT_H */
