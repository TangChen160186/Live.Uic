/*
 * Live.UI - 节点树与 ID
 *
 * 节点树是"保留模式"的骨架：控件在每帧的声明阶段调用 lui_node_begin，
 * 按 ID 找到或创建节点，写属性，再调用 lui_node_end。帧末没有被访问的
 * 节点（连同子树）被剪掉。
 *
 * 节点内存不在帧 arena 里：它们有独立生命周期，剪枝时要单独释放。
 * 所有节点都通过 context 的 allocator 分配。
 */
#ifndef LUI_NODE_H
#define LUI_NODE_H

#include "lui_anim.h"
#include "lui_layout.h"
#include "lui_math.h"
#include "lui_paint.h"
#include "lui_style.h"
#include "lui_types.h"

struct lui_context;

/*
 * 节点标志。VISITED/ROOT 由框架维护；HIDDEN/DISABLED/CLIP/INTERACTIVE
 * 属于"每帧状态"，节点被重新激活时由框架清掉，控件在声明阶段重新设置。
 */
enum {
    LUI_NODE_FLAG_VISITED = 1u << 0,     /* 本帧被声明过；帧末清除 */
    LUI_NODE_FLAG_ROOT = 1u << 1,        /* context 内嵌的树根 */
    LUI_NODE_FLAG_HIDDEN = 1u << 2,      /* 隐藏：不绘制，子树也不绘制 */
    LUI_NODE_FLAG_INTERACTIVE = 1u << 3, /* 参与命中测试 */
    LUI_NODE_FLAG_CLIP = 1u << 4,        /* 用 clip_rect 裁剪子树 */
    LUI_NODE_FLAG_DISABLED = 1u << 5,    /* 禁用：不参与命中，样式变灰 */
    LUI_NODE_FLAG_FOCUSABLE = 1u << 6    /* 参与 Tab 焦点顺序 */
};

/*
 * 节点。控件结构体把 lui_node 放在第一个成员，从而可以在两者之间转换。
 *
 * 所有权：
 *   - 节点由 context 的 allocator 分配，帧末剪枝或 destroy 时释放；
 *   - user 是控件自己的数据，框架不释放；
 *   - 节点指针在本帧声明阶段稳定，但剪枝之后可能失效。
 */
typedef struct lui_node {
    lui_id id; /* 同一父节点下唯一；0 无效 */

    /* 所属上下文（由框架写入）。布局测量缓存需要它来取当前帧编号。 */
    struct lui_context* context;

    struct lui_node* parent;
    struct lui_node* first_child;
    struct lui_node* last_child;
    struct lui_node* next_sibling;
    struct lui_node* prev_sibling;

    uint32_t flags; /* LUI_NODE_FLAG_* 位掩码 */

    /*
     * 交互状态（LUI_STATE_* 位掩码）。控件在声明阶段根据输入写入，
     * lui_style_run 用它做状态派生；框架在节点重新激活时清零。
     */
    uint32_t state;

    lui_layout layout;       /* 布局策略；iface=NULL 等价 none */
    lui_vec2 preferred_size; /* 期望尺寸：none 使用；stack 作为最小尺寸 */
    lui_paint_fn paint;      /* 控件绘制回调；NULL 表示不绘制 */

    /*
     * 布局测量缓存（第 15 章）。只在 lui_layout_run 期间有效：同一帧里
     * 对同一 available 的 measure 是纯函数，可以复用；帧外调用总是重新算。
     * measure_cache_epoch 与 context 的 layout_epoch 相同才算命中。
     */
    lui_vec2 measure_cache_available;
    lui_vec2 measure_cache_size;
    uint64_t measure_cache_epoch;

    lui_style style;          /* 本帧解析结果；帧末布局前由 lui_style_run 写入 */
    lui_style style_override; /* 声明阶段设置的实例覆盖；解析后仍保留 */

    /*
     * 动画通道（第 11 章）。anim 逐通道保存运动状态；offset/anim_size/
     * opacity/color 是每帧推进后写回的值，布局与样式直接读取。
     * anim_size_mask 的 W/H 位表示 measure 应该用 anim_size 覆盖期望尺寸。
     */
    lui_anim_slot anim[LUI_CHANNEL_COUNT];
    lui_vec2 offset;      /* X/Y 通道：world_rect 的平移，不影响兄弟布局 */
    lui_vec2 anim_size;   /* W/H 通道的活动值 */
    uint32_t anim_size_mask;
    float opacity;        /* OPACITY 通道，默认 1 */
    bool color_valid;     /* COLOR 通道是否有覆盖值 */
    lui_color color;      /* COLOR 通道当前值 */
    lui_color anim_color_from;
    lui_color anim_color_to;

    lui_rect rect;       /* 父坐标；第 5 章布局写入 */
    lui_rect world_rect; /* 屏幕坐标；第 5 章布局写入 */

    /*
     * 滚动偏移：只影响子节点的 world_rect，不改 rect/布局结果。
     * content_size 是 stack(allow_overflow) 算出的内容尺寸，供滚动容器
     * 估算可滚动范围。clip_rect 是 CLIP 节点的裁剪矩形（屏幕坐标）。
     */
    lui_vec2 scroll;
    lui_vec2 content_size;
    lui_rect clip_rect;

    void* user; /* 控件自己的数据，框架不解释 */

    /*
     * user 的析构回调，可为 NULL。剪枝/销毁节点时框架调用它，让控件释放
     * 跨帧状态（例如滚动偏移）；节点被别的控件复用时由控件自己清理。
     */
    void (*user_destroy)(struct lui_context* ctx, void* user);
} lui_node;

static inline void lui_node_set_layout(lui_node* node,
                                       const lui_layout_iface* iface,
                                       void* data) {
    if (!node) {
        return;
    }
    node->layout.iface = iface;
    node->layout.data = data;
}

static inline void lui_node_set_preferred_size(lui_node* node, float width,
                                               float height) {
    if (!node) {
        return;
    }
    node->preferred_size = lui_v2(width, height);
}

/* -------------------------------------------------------------------------
 * ID
 *
 * ID 是 32 位整数，0 表示无效。静态控件用显式 key 生成，列表项用稳定的
 * 业务 key（例如 "item/42"），不要用数组下标。
 * ---------------------------------------------------------------------- */

/* FNV-1a 哈希；s 为 NULL 返回 LUI_ID_NONE。空字符串也会得到非零 ID。 */
lui_id lui_id_from_string(const char* s);

/* 把子 key 与父 ID 组合成稳定 ID；key 为 NULL 返回 LUI_ID_NONE。 */
lui_id lui_id_child(lui_id parent, const char* key);

/* -------------------------------------------------------------------------
 * 声明
 *
 * 必须在 begin_frame / end_frame 之间调用，并且 begin/end 成对。
 * ---------------------------------------------------------------------- */

/*
 * 在当前父节点下按 ID 找节点：找到则复用并标记访问，找不到则创建。
 * 返回 NULL 表示分配失败（此时不要调用 lui_node_end）。
 */
lui_node* lui_node_begin(struct lui_context* ctx, lui_id id);

/*
 * 字符串 key 的便捷入口：ID 由当前父节点 ID + key 生成。
 * 同一父节点下本帧重复的 key 会自动追加序号（"##2"、"##3"...），
 * 返回的节点 id 是追加序号后的派生 ID。
 */
lui_node* lui_node_begin_str(struct lui_context* ctx, const char* key);

/* 结束当前节点的声明，回到父节点。 */
void lui_node_end(struct lui_context* ctx);

/* -------------------------------------------------------------------------
 * 查询与生命周期
 * ---------------------------------------------------------------------- */

/* 深度优先查找 ID 对应的节点；找不到返回 NULL。 */
lui_node* lui_node_find(struct lui_context* ctx, lui_id id);

/* 只查直接子节点；找不到返回 NULL。 */
lui_node* lui_node_find_child(lui_node* parent, lui_id id);

/*
 * 命中测试：返回屏幕坐标 pos 下最上层的可交互节点（INTERACTIVE 且未被
 * DISABLED/HIDDEN 的节点），考虑父链上的 CLIP 矩形与基础裁剪。
 *
 * 按"绘制顺序的逆序"遍历：后声明的兄弟在上层，子节点优先于父节点。
 * 返回 NULL 表示没有命中。world_rect 来自上一帧布局，因此新节点在第一帧
 * 不参与命中（与架构中的"输入用上一帧几何"一致）。
 */
lui_node* lui_node_hit_test(struct lui_context* ctx, lui_vec2 screen_pos);

/*
 * 释放 node->user 上的跨帧状态（如果有 user_destroy），并把 user 置空。
 * 控件开始声明一个节点、或用户想主动丢弃控件状态时调用。
 */
void lui_node_clear_user(struct lui_context* ctx, lui_node* node);

/*
 * 帧末剪枝：递归移除本帧未访问的节点及其子树，并清除保留节点的访问标记。
 * 由 lui_end_frame 调用；单独调用时也必须不在声明中途。
 */
void lui_node_prune(struct lui_context* ctx);

/*
 * 释放整棵树（保留内嵌的根）。由 lui_context_destroy 调用。
 * 调用后 root 没有子节点，current 回到 root。
 */
void lui_node_destroy_all(struct lui_context* ctx);

/*
 * 释放节点池的 block（第 15 章）。由 lui_context_destroy 在 destroy_all
 * 之后调用；节点池关闭时是空操作。不属于公共控件 API。
 */
void lui_node_pool_destroy(struct lui_context* ctx);

#endif /* LUI_NODE_H */
