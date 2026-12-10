#include "lui/lui_anim.h"

#include "lui/lui_context.h"
#include "lui/lui_node.h"

static const lui_animate_params DEFAULT_PARAMS = {NULL, 0.2f, NULL, NULL};

static float clamp01(float value) {
    if (value < 0.0f) {
        return 0.0f;
    }
    if (value > 1.0f) {
        return 1.0f;
    }
    return value;
}

static const lui_motion_iface* select_motion(const lui_context* ctx,
                                             const lui_animate_params* params) {
    if (params && params->motion) {
        return params->motion;
    }
    if (ctx && ctx->motion) {
        return ctx->motion;
    }
    return &lui_motion_ease_iface;
}

static float channel_current(const lui_node* node, uint32_t channel) {
    switch ((lui_channel)channel) {
        case LUI_CHANNEL_X:
            return node->offset.x;
        case LUI_CHANNEL_Y:
            return node->offset.y;
        case LUI_CHANNEL_W:
            return (node->anim_size_mask & (1u << LUI_CHANNEL_W))
                       ? node->anim_size.x
                       : node->preferred_size.x;
        case LUI_CHANNEL_H:
            return (node->anim_size_mask & (1u << LUI_CHANNEL_H))
                       ? node->anim_size.y
                       : node->preferred_size.y;
        case LUI_CHANNEL_OPACITY:
            return node->opacity;
        case LUI_CHANNEL_COLOR:
            return node->color_valid ? node->color.a : 0.0f;
        default:
            return 0.0f;
    }
}

/*
 * 写回标量通道。finished 为 true 时是"动画完成"的写回：
 *   - W/H 写入 preferred_size 并清除覆盖，避免以后永久盖住调用者的值；
 *   - 其余通道本来就把值存在节点属性上，直接保留。
 */
static void apply_scalar(lui_node* node, uint32_t channel, float value,
                         bool finished) {
    switch ((lui_channel)channel) {
        case LUI_CHANNEL_X:
            node->offset.x = value;
            break;
        case LUI_CHANNEL_Y:
            node->offset.y = value;
            break;
        case LUI_CHANNEL_W:
            node->anim_size.x = value;
            if (finished) {
                node->preferred_size.x = value;
                node->anim_size_mask &= ~(1u << LUI_CHANNEL_W);
            } else {
                node->anim_size_mask |= (1u << LUI_CHANNEL_W);
            }
            break;
        case LUI_CHANNEL_H:
            node->anim_size.y = value;
            if (finished) {
                node->preferred_size.y = value;
                node->anim_size_mask &= ~(1u << LUI_CHANNEL_H);
            } else {
                node->anim_size_mask |= (1u << LUI_CHANNEL_H);
            }
            break;
        case LUI_CHANNEL_OPACITY:
            node->opacity = clamp01(value);
            break;
        default:
            break;
    }
}

static void apply_color(lui_node* node, float progress) {
    node->color = lui_color_lerp(node->anim_color_from, node->anim_color_to,
                                 clamp01(progress));
    node->color_valid = true;
}

static void finish_slot(lui_context* ctx, lui_node* node, uint32_t channel,
                        lui_anim_slot* slot) {
    slot->active = false;

    if ((lui_channel)channel == LUI_CHANNEL_COLOR) {
        node->color = node->anim_color_to;
        node->color_valid = true;
    } else {
        apply_scalar(node, channel, slot->target, true);
    }

    if (slot->on_complete) {
        slot->on_complete(ctx, node, channel, slot->user);
    }
}

static void anim_node(lui_context* ctx, lui_node* node) {
    for (uint32_t channel = 0; channel < LUI_CHANNEL_COUNT; ++channel) {
        lui_anim_slot* slot = &node->anim[channel];
        if (!slot->active) {
            continue;
        }

        float value = slot->motion.value;
        const bool still_active =
            slot->iface && slot->iface->step
                ? slot->iface->step(&slot->motion, ctx->dt, &value)
                : false;

        if ((lui_channel)channel == LUI_CHANNEL_COLOR) {
            apply_color(node, value);
        } else {
            apply_scalar(node, channel, value, !still_active);
        }

        if (!still_active) {
            finish_slot(ctx, node, channel, slot);
        }
    }

    for (lui_node* child = node->first_child; child;
         child = child->next_sibling) {
        anim_node(ctx, child);
    }
}

void lui_anim_run(struct lui_context* ctx) {
    if (!ctx) {
        return;
    }
    for (lui_node* child = ctx->root.first_child; child;
         child = child->next_sibling) {
        anim_node(ctx, child);
    }
}

bool lui_animate(struct lui_context* ctx, struct lui_node* node,
                 uint32_t channel, float target,
                 const lui_animate_params* params) {
    if (!ctx || !node || channel >= LUI_CHANNEL_COUNT ||
        channel == LUI_CHANNEL_COLOR) {
        return false;
    }

    const lui_animate_params* p = params ? params : &DEFAULT_PARAMS;
    lui_anim_slot* slot = &node->anim[channel];

    /* 重定向从当前动画值开始；新动画从基础值开始。 */
    float from = slot->active ? slot->motion.value
                              : channel_current(node, channel);

    slot->iface = select_motion(ctx, p);
    slot->target = target;
    slot->on_complete = p->on_complete;
    slot->user = p->user;
    slot->active = true;

    slot->iface->start(&slot->motion, from, target, p->duration);

    if (!slot->motion.active) {
        apply_scalar(node, channel, target, true);
        slot->active = false;
        if (slot->on_complete) {
            slot->on_complete(ctx, node, channel, slot->user);
        }
    }
    return true;
}

bool lui_animate_color(struct lui_context* ctx, struct lui_node* node,
                       lui_color target, const lui_animate_params* params) {
    if (!ctx || !node) {
        return false;
    }

    const lui_animate_params* p = params ? params : &DEFAULT_PARAMS;
    lui_anim_slot* slot = &node->anim[LUI_CHANNEL_COLOR];

    /*
     * 起点优先用上一帧的解析结果；第一帧 style_run 还没跑过时，退回到
     * 节点自己的 background 覆盖，否则会从透明黑开始。
     */
    lui_color from = node->color_valid ? node->color : node->style.background;
    if (!node->color_valid && from.a <= 0.0f &&
        (node->style_override.set_mask & LUI_STYLE_BACKGROUND)) {
        from = node->style_override.background;
    }
    node->anim_color_from = from;
    node->anim_color_to = target;
    node->color = from;
    node->color_valid = true;

    slot->iface = select_motion(ctx, p);
    slot->target = 1.0f;
    slot->on_complete = p->on_complete;
    slot->user = p->user;
    slot->active = true;

    slot->iface->start(&slot->motion, 0.0f, 1.0f, p->duration);

    if (!slot->motion.active) {
        node->color = target;
        slot->active = false;
        if (slot->on_complete) {
            slot->on_complete(ctx, node, LUI_CHANNEL_COLOR, slot->user);
        }
    }
    return true;
}
