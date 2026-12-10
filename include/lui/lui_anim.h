/*
 * Live.UI - 节点动画通道
 *
 * 每个节点有 6 个通道：x / y / w / h / opacity / color。lui_animate 启动
 * 或重定向一个通道；lui_anim_run 在每帧 begin_frame 里（命中测试之后、
 * 布局之前）推进，并把当前值写回节点属性：
 *
 *   - X/Y：node->offset，只平移 world_rect，不影响兄弟布局；
 *   - W/H：覆盖 measure 使用的期望尺寸，因此会真实驱动布局；
 *   - OPACITY：乘到节点样式的颜色 alpha 上；
 *   - COLOR：覆盖节点样式的 background（sRGB 逐分量插值）。
 *
 * 完成时通道写回基础值：W/H 写入 preferred_size 并清除覆盖，其余通道把
 * 当前值留在节点上。完成回调在 begin_frame 的推进过程中调用。
 *
 * 动画状态跨帧保存在节点里；节点被剪枝时状态随之释放，不需要额外清理。
 */
#ifndef LUI_ANIM_H
#define LUI_ANIM_H

#include "lui_color.h"
#include "lui_motion.h"
#include "lui_types.h"

struct lui_context;
struct lui_node;

typedef enum lui_channel {
    LUI_CHANNEL_X = 0,
    LUI_CHANNEL_Y,
    LUI_CHANNEL_W,
    LUI_CHANNEL_H,
    LUI_CHANNEL_OPACITY,
    LUI_CHANNEL_COLOR,
    LUI_CHANNEL_COUNT
} lui_channel;

typedef void (*lui_anim_done_fn)(struct lui_context* ctx, struct lui_node* node,
                                 uint32_t channel, void* user);

/* 一个通道的运动状态；内嵌在节点里，不单独分配。 */
typedef struct lui_anim_slot {
    const lui_motion_iface* iface;
    lui_motion motion;
    float target;
    bool active;
    lui_anim_done_fn on_complete;
    void* user;
} lui_anim_slot;

/*
 * lui_animate 的参数。传 NULL 使用默认值：缓动曲线、0.2 秒、无回调。
 * params 按值拷贝；motion 与 user 指向的对象必须活到动画完成。
 */
typedef struct lui_animate_params {
    const lui_motion_iface* motion; /* NULL 使用 context 默认或 ease */
    float duration;                 /* <=0 表示立即完成 */
    lui_anim_done_fn on_complete;
    void* user;
} lui_animate_params;

/*
 * 启动/重定向标量通道。channel 不能是 LUI_CHANNEL_COLOR；node/ctx 为空、
 * 通道非法时返回 false。重定向从通道当前值开始，不跳变。
 */
bool lui_animate(struct lui_context* ctx, struct lui_node* node,
                 uint32_t channel, float target,
                 const lui_animate_params* params);

/*
 * 颜色通道。起点取当前颜色（如果之前没有颜色动画，取节点当前解析出的
 * background）；进度仍然是 0..1 的标量运动，逐分量插值。
 */
bool lui_animate_color(struct lui_context* ctx, struct lui_node* node,
                       lui_color target, const lui_animate_params* params);

/*
 * 推进整棵树的动画。由 lui_begin_frame 调用；单独调用用于测试/工具。
 */
void lui_anim_run(struct lui_context* ctx);

#endif /* LUI_ANIM_H */
