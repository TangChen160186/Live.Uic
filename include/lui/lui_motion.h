/*
 * Live.UI - 动画曲线
 *
 * 一个 motion 描述"从 from 到 to 的一段值如何随时间变化"。接口只暴露
 * start/step 两个动作，内部状态全部放在 lui_motion 里，因此曲线可以保存
 * 速度（spring）或任何自定义状态。
 *
 * 时间单位是秒，dt 由宿主提供。曲线不分配内存，可以在帧 arena 之外
 * 长期存在；lui_anim 会把 lui_motion 直接嵌在节点上。
 */
#ifndef LUI_MOTION_H
#define LUI_MOTION_H

#include "lui_types.h"

/*
 * 一次运动的状态。字段全部公开：自定义曲线可以在 start/step 里读写，
 * 框架只通过 value 取当前值、通过 active 判断是否结束。
 */
typedef struct lui_motion {
    float from;     /* 起点 */
    float to;       /* 终点 */
    float duration; /* 期望时长；<=0 表示立即完成 */
    float elapsed;  /* 已推进的时间 */
    float value;    /* 当前值 */
    float velocity; /* spring 等有状态曲线使用 */
    bool active;    /* false 表示已经结束，value 为终点值 */
} lui_motion;

typedef struct lui_motion_iface {
    const char* name;

    /*
     * 初始化/重定向。start 必须把 motion 重置到 from，并设置 active；
     * duration<=0 或 from==to 时可以直接完成（active=false、value=to）。
     */
    void (*start)(lui_motion* motion, float from, float to, float duration);

    /*
     * 推进 dt 秒。返回 true 表示仍在进行；无论返回值如何，*out 都是当前
     * 应使用的值。返回 false 时 motion->active 必须为 false、value==to。
     */
    bool (*step)(lui_motion* motion, float dt, float* out);
} lui_motion_iface;

/* 线性：value = from + (to - from) * elapsed / duration。 */
extern const lui_motion_iface lui_motion_linear_iface;

/* 三次缓入缓出（ease-in-out），端点速度为零。 */
extern const lui_motion_iface lui_motion_ease_iface;

/*
 * 临界阻尼弹簧。duration 用作"刚度量"：omega = 10 / duration。
 * 结果为解析可复现的数值序列，固定 dt 下会收敛到目标。
 */
extern const lui_motion_iface lui_motion_spring_iface;

#endif /* LUI_MOTION_H */
