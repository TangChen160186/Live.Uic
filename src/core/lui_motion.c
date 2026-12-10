#include "lui/lui_motion.h"

#include <math.h>

#include "lui/lui_math.h"

/* -------------------------------------------------------------------------
 * 公共辅助
 * ---------------------------------------------------------------------- */

static void motion_begin(lui_motion* motion, float from, float to,
                         float duration) {
    motion->from = from;
    motion->to = to;
    motion->duration = (duration > 0.0f) ? duration : 0.0f;
    motion->elapsed = 0.0f;
    motion->value = from;
    motion->velocity = 0.0f;
    motion->active = (motion->duration > 0.0f) && (from != to);
    if (!motion->active) {
        motion->value = to;
    }
}

static bool step_progress(lui_motion* motion, float dt, float* out,
                          float (*shape)(float)) {
    if (!motion->active) {
        if (out) {
            *out = motion->to;
        }
        return false;
    }

    motion->elapsed += (dt > 0.0f) ? dt : 0.0f;
    float t = motion->elapsed / motion->duration;
    if (t >= 1.0f) {
        motion->value = motion->to;
        motion->active = false;
    } else {
        motion->value =
            motion->from + (motion->to - motion->from) * shape(t);
    }

    if (out) {
        *out = motion->value;
    }
    return motion->active;
}

/* -------------------------------------------------------------------------
 * 线性
 * ---------------------------------------------------------------------- */

static float linear_shape(float t) { return t; }

static void linear_start(lui_motion* motion, float from, float to,
                         float duration) {
    motion_begin(motion, from, to, duration);
}

static bool linear_step(lui_motion* motion, float dt, float* out) {
    return step_progress(motion, dt, out, linear_shape);
}

const lui_motion_iface lui_motion_linear_iface = {"linear", linear_start,
                                                  linear_step};

/* -------------------------------------------------------------------------
 * 三次缓动
 *
 * t < 0.5: 4t^3
 * t >= 0.5: 1 - (-2t + 2)^3 / 2
 * ---------------------------------------------------------------------- */

static float ease_shape(float t) {
    if (t < 0.5f) {
        return 4.0f * t * t * t;
    }
    const float u = -2.0f * t + 2.0f;
    return 1.0f - (u * u * u) * 0.5f;
}

static void ease_start(lui_motion* motion, float from, float to,
                       float duration) {
    motion_begin(motion, from, to, duration);
}

static bool ease_step(lui_motion* motion, float dt, float* out) {
    return step_progress(motion, dt, out, ease_shape);
}

const lui_motion_iface lui_motion_ease_iface = {"ease", ease_start, ease_step};

/* -------------------------------------------------------------------------
 * 弹簧
 *
 * 临界阻尼：x'' = -omega^2 (x - to) - 2 omega x'。
 * 半隐式欧拉在 dt <= 2/omega 时稳定；默认 omega=10/duration，60Hz 下安全。
 * duration 只影响刚度，不用作硬截止；超过 5 倍 duration 仍未收敛时强制结束。
 * ---------------------------------------------------------------------- */

static void spring_start(lui_motion* motion, float from, float to,
                         float duration) {
    motion_begin(motion, from, to, duration);
    if (motion->active) {
        motion->value = from;
        motion->velocity = 0.0f;
    }
}

static bool spring_step(lui_motion* motion, float dt, float* out) {
    if (!motion->active) {
        if (out) {
            *out = motion->to;
        }
        return false;
    }

    const float step = (dt > 0.0f) ? dt : 0.0f;
    const float omega = 10.0f / motion->duration;
    motion->velocity +=
        (-omega * omega * (motion->value - motion->to) -
         2.0f * omega * motion->velocity) *
        step;
    motion->value += motion->velocity * step;
    motion->elapsed += step;

    const float remaining = motion->value - motion->to;
    const bool settled = (fabsf(remaining) < 0.001f) &&
                         (fabsf(motion->velocity) < 0.001f);
    const bool timed_out = motion->elapsed > motion->duration * 5.0f;
    if (settled || timed_out) {
        motion->value = motion->to;
        motion->velocity = 0.0f;
        motion->active = false;
    }

    if (out) {
        *out = motion->value;
    }
    return motion->active;
}

const lui_motion_iface lui_motion_spring_iface = {"spring", spring_start,
                                                  spring_step};
