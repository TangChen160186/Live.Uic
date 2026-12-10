#include "lui/lui_layout.h"

#include "lui/lui_context.h"
#include "lui/lui_node.h"

/* -------------------------------------------------------------------------
 * 小工具
 * ---------------------------------------------------------------------- */

static lui_rect sanitize_rect(lui_rect r) {
    if (r.w < 0.0f) {
        r.w = 0.0f;
    }
    if (r.h < 0.0f) {
        r.h = 0.0f;
    }
    return r;
}

static float sanitize_size(float v) { return v > 0.0f ? v : 0.0f; }

/*
 * measure 使用的期望尺寸：动画 W/H 通道活动时覆盖 preferred_size。
 * 完成时 lui_anim 会把目标写回 preferred_size 并清掉覆盖。
 */
static lui_vec2 node_preferred(const lui_node* node) {
    lui_vec2 preferred = node->preferred_size;
    if (node->anim_size_mask & (1u << LUI_CHANNEL_W)) {
        preferred.x = node->anim_size.x;
    }
    if (node->anim_size_mask & (1u << LUI_CHANNEL_H)) {
        preferred.y = node->anim_size.y;
    }
    return preferred;
}

static lui_stack_params stack_fallback(void) {
    return lui_stack_params_default();
}

static const lui_stack_params* stack_params(const lui_node* node,
                                            lui_stack_params* fallback) {
    if (node->layout.data) {
        return (const lui_stack_params*)node->layout.data;
    }
    *fallback = stack_fallback();
    return fallback;
}

/* -------------------------------------------------------------------------
 * none：叶子布局
 * ---------------------------------------------------------------------- */

static lui_vec2 none_measure(lui_node* node, lui_vec2 available) {
    const lui_vec2 preferred = node_preferred(node);
    float w = preferred.x;
    float h = preferred.y;

    if (available.x >= 0.0f) {
        w = LUI_MIN(w, available.x);
    }
    if (available.y >= 0.0f) {
        h = LUI_MIN(h, available.y);
    }
    return lui_v2(sanitize_size(w), sanitize_size(h));
}

static void none_arrange(lui_node* node, lui_rect final_rect) {
    node->rect = sanitize_rect(final_rect);
}

const lui_layout_iface lui_layout_none_iface = {"none", none_measure,
                                                none_arrange};

/* -------------------------------------------------------------------------
 * stack：单行/单列
 * ---------------------------------------------------------------------- */

/*
 * stack 的内边距 = 布局参数自身的 padding + 解析后的样式 padding。
 * 样式 padding 让主题/控件外观可以参与布局，而不必改布局数据。
 */
static lui_inset stack_total_padding(const lui_node* node,
                                     const lui_stack_params* params) {
    lui_inset style_padding = node ? node->style.padding : lui_inset_all(0.0f);
    return lui_inset_make(params->padding.left + style_padding.left,
                          params->padding.top + style_padding.top,
                          params->padding.right + style_padding.right,
                          params->padding.bottom + style_padding.bottom);
}

static lui_vec2 stack_measure(lui_node* node, lui_vec2 available) {
    lui_stack_params fallback;
    const lui_stack_params* params = stack_params(node, &fallback);
    const lui_inset padding = stack_total_padding(node, params);
    const lui_vec2 preferred = node_preferred(node);

    bool horizontal = params->direction == LUI_STACK_HORIZONTAL;
    bool overflow = params->allow_overflow;
    lui_vec2 content = available;
    if (content.x >= 0.0f) {
        content.x =
            sanitize_size(content.x - padding.left - padding.right);
    }
    if (content.y >= 0.0f) {
        content.y =
            sanitize_size(content.y - padding.top - padding.bottom);
    }

    float main_total = 0.0f;
    float cross_max = 0.0f;
    uint32_t count = 0;

    for (lui_node* child = node->first_child; child;
         child = child->next_sibling) {
        float before = count > 0 ? params->gap : 0.0f;
        lui_vec2 child_available = content;

        /*
         * 溢出模式：主轴不约束子节点，让它按自然尺寸参与内容高度计算。
         * 非溢出模式：沿主轴逐步扣除前面子节点占用的空间。
         */
        if (horizontal) {
            if (overflow) {
                child_available.x = -1.0f;
            } else if (child_available.x >= 0.0f) {
                child_available.x = sanitize_size(child_available.x -
                                                  main_total - before);
            }
        } else {
            if (overflow) {
                child_available.y = -1.0f;
            } else if (child_available.y >= 0.0f) {
                child_available.y = sanitize_size(child_available.y -
                                                  main_total - before);
            }
        }

        lui_vec2 child_size = lui_layout_measure(child, child_available);
        float child_main = horizontal ? child_size.x : child_size.y;
        float child_cross = horizontal ? child_size.y : child_size.x;

        main_total += before + child_main;
        cross_max = LUI_MAX(cross_max, child_cross);
        ++count;
    }

    float width = horizontal ? main_total : cross_max;
    float height = horizontal ? cross_max : main_total;

    width += padding.left + padding.right;
    height += padding.top + padding.bottom;

    /* 自然内容尺寸；滚动容器用它计算可滚动范围。 */
    node->content_size = lui_v2(sanitize_size(width), sanitize_size(height));

    if (overflow) {
        /* 滚动视口：尺寸优先取调用者设置的 preferred_size。 */
        width = LUI_MAX(width, preferred.x);
        if (preferred.y > 0.0f) {
            height = preferred.y;
        }
    } else {
        /* preferred_size 作为容器的最小尺寸。 */
        width = LUI_MAX(width, preferred.x);
        height = LUI_MAX(height, preferred.y);
    }

    if (available.x >= 0.0f) {
        width = LUI_MIN(width, available.x);
    }
    if (available.y >= 0.0f) {
        height = LUI_MIN(height, available.y);
    }

    return lui_v2(sanitize_size(width), sanitize_size(height));
}

static void stack_arrange(lui_node* node, lui_rect final_rect) {
    node->rect = sanitize_rect(final_rect);

    lui_stack_params fallback;
    const lui_stack_params* params = stack_params(node, &fallback);

    bool horizontal = params->direction == LUI_STACK_HORIZONTAL;
    bool overflow = params->allow_overflow;
    lui_inset padding = stack_total_padding(node, params);
    lui_rect content =
        sanitize_rect(lui_rect_inset_by(node->rect, padding));

    float main_start = horizontal ? content.x - node->rect.x
                                  : content.y - node->rect.y;
    float cross_start = horizontal ? content.y - node->rect.y
                                   : content.x - node->rect.x;
    float content_main = horizontal ? content.w : content.h;
    float content_cross = horizontal ? content.h : content.w;

    /*
     * 第一遍：只 measure，算出子节点总主轴尺寸和剩余空间。
     * 子节点沿主轴依次获得"剩余可用空间"，避免后面的子节点看到已经
     * 被前面占掉的空间。
     */
    float main_total = 0.0f;
    float cross_max = 0.0f;
    uint32_t count = 0;

    for (lui_node* child = node->first_child; child;
         child = child->next_sibling) {
        float before = count > 0 ? params->gap : 0.0f;
        lui_vec2 child_available =
            horizontal ? lui_v2(-1.0f, content_cross)
                       : lui_v2(content_cross, -1.0f);

        if (horizontal) {
            if (overflow) {
                child_available.x = -1.0f;
            } else if (content_main >= 0.0f) {
                child_available.x =
                    sanitize_size(content_main - main_total - before);
            }
        } else {
            if (overflow) {
                child_available.y = -1.0f;
            } else if (content_main >= 0.0f) {
                child_available.y =
                    sanitize_size(content_main - main_total - before);
            }
        }

        lui_vec2 child_size = lui_layout_measure(child, child_available);
        float child_main = horizontal ? child_size.x : child_size.y;
        float child_cross = horizontal ? child_size.y : child_size.x;
        main_total += before + child_main;
        if (child_cross > cross_max) {
            cross_max = child_cross;
        }
        ++count;
    }

    /* 自然内容尺寸：滚动容器据此 clamp offset。 */
    float natural_width = horizontal ? main_total : cross_max;
    float natural_height = horizontal ? cross_max : main_total;
    node->content_size =
        lui_v2(sanitize_size(natural_width + padding.left + padding.right),
               sanitize_size(natural_height + padding.top + padding.bottom));

    /* 主轴对齐：只分配剩余的正空间；溢出时从 start 开始。 */
    float free_space = content_main - main_total;
    float cursor = main_start;
    if (free_space > 0.0f) {
        if (params->main_align == LUI_ALIGN_CENTER) {
            cursor += free_space * 0.5f;
        } else if (params->main_align == LUI_ALIGN_END) {
            cursor += free_space;
        }
    }

    /*
     * 第二遍：重新 measure（布局是纯函数，结果与第一遍一致），然后 arrange。
     * 不缓存子节点尺寸，换取实现简单；第 15 章再做布局缓存。
     */
    count = 0;
    float used_main = 0.0f;

    for (lui_node* child = node->first_child; child;
         child = child->next_sibling) {
        if (count > 0) {
            cursor += params->gap;
            used_main += params->gap;
        }

        lui_vec2 child_available =
            horizontal ? lui_v2(-1.0f, content_cross)
                       : lui_v2(content_cross, -1.0f);
        if (horizontal) {
            if (overflow) {
                child_available.x = -1.0f;
            } else if (content_main >= 0.0f) {
                child_available.x = sanitize_size(content_main - used_main);
            }
        } else {
            if (overflow) {
                child_available.y = -1.0f;
            } else if (content_main >= 0.0f) {
                child_available.y = sanitize_size(content_main - used_main);
            }
        }

        lui_vec2 child_size = lui_layout_measure(child, child_available);
        float child_main = horizontal ? child_size.x : child_size.y;
        float child_cross = horizontal ? child_size.y : child_size.x;
        float cross_pos = cross_start;

        if (content_cross >= 0.0f) {
            if (params->cross_align == LUI_ALIGN_STRETCH) {
                child_cross = content_cross;
            } else if (params->cross_align == LUI_ALIGN_CENTER) {
                cross_pos += (content_cross - child_cross) * 0.5f;
            } else if (params->cross_align == LUI_ALIGN_END) {
                cross_pos += content_cross - child_cross;
            }
        }

        lui_rect child_rect =
            horizontal
                ? lui_rect_make(cursor, cross_pos, child_main, child_cross)
                : lui_rect_make(cross_pos, cursor, child_cross, child_main);

        lui_layout_arrange(child, child_rect);

        cursor += child_main;
        used_main += child_main;
        ++count;
    }
}

const lui_layout_iface lui_layout_stack_iface = {"stack", stack_measure,
                                                 stack_arrange};

/* -------------------------------------------------------------------------
 * 入口
 * ---------------------------------------------------------------------- */

lui_vec2 lui_layout_measure(lui_node* node, lui_vec2 available) {
    if (!node) {
        return lui_v2(0.0f, 0.0f);
    }

    /*
     * 帧内测量缓存：布局期间树、样式、文本都固定，same available 的
     * measure 是纯函数。epoch 相同才命中；帧外调用不读也不写缓存。
     */
    lui_context* ctx = node->context;
    if (ctx && ctx->in_layout &&
        node->measure_cache_epoch == ctx->layout_epoch &&
        node->measure_cache_available.x == available.x &&
        node->measure_cache_available.y == available.y) {
        return node->measure_cache_size;
    }

    const lui_layout_iface* iface =
        node->layout.iface ? node->layout.iface : &lui_layout_none_iface;
    lui_vec2 size = iface->measure(node, available);

    if (ctx && ctx->in_layout) {
        node->measure_cache_available = available;
        node->measure_cache_size = size;
        node->measure_cache_epoch = ctx->layout_epoch;
    }
    return size;
}

void lui_layout_arrange(lui_node* node, lui_rect final_rect) {
    if (!node) {
        return;
    }

    const lui_layout_iface* iface =
        node->layout.iface ? node->layout.iface : &lui_layout_none_iface;
    iface->arrange(node, final_rect);
}

static void update_world_rec(lui_node* node, lui_vec2 parent_world_pos,
                             lui_rect parent_clip) {
    if (!node) {
        return;
    }

    node->world_rect =
        lui_rect_make(node->rect.x + parent_world_pos.x + node->offset.x,
                      node->rect.y + parent_world_pos.y + node->offset.y,
                      node->rect.w, node->rect.h);

    /*
     * CLIP 节点存的是"有效裁剪矩形"：自己的 world_rect 与父裁剪的交集。
     * 嵌套裁剪因此逐层收窄，paint 和命中测试都直接使用这个结果。
     */
    lui_rect child_clip = parent_clip;
    if (node->flags & LUI_NODE_FLAG_CLIP) {
        lui_rect clipped;
        if (lui_rect_intersect(parent_clip, node->world_rect, &clipped)) {
            node->clip_rect = clipped;
        } else {
            node->clip_rect = lui_rect_make(0.0f, 0.0f, 0.0f, 0.0f);
        }
        child_clip = node->clip_rect;
    }

    /*
     * scroll 只移动子节点的世界坐标：内容仍然按原布局结果保存在 rect 里，
     * 下一帧重新布局时不会被偏移污染。嵌套滚动会逐层叠加。
     */
    lui_vec2 child_parent = lui_v2(node->world_rect.x - node->scroll.x,
                                   node->world_rect.y - node->scroll.y);
    for (lui_node* child = node->first_child; child;
         child = child->next_sibling) {
        update_world_rec(child, child_parent, child_clip);
    }
}

void lui_layout_update_world(lui_node* node, lui_vec2 parent_world_pos) {
    /* 手工调用时没有父裁剪：使用足够大的矩形，等价于不裁剪。 */
    update_world_rec(node, parent_world_pos,
                     lui_rect_make(-1.0e9f, -1.0e9f, 2.0e9f, 2.0e9f));
}

void lui_layout_run(lui_context* ctx) {
    if (!ctx) {
        return;
    }

    /* 新的一帧布局：递增 epoch 使上一帧的测量缓存全部失效。 */
    ctx->layout_epoch++;
    ctx->in_layout = true;

    /* 根节点坐标系的原点固定在 (0,0)，视口的屏幕位置由 world_rect 记录。 */
    lui_rect viewport = sanitize_rect(ctx->draw_list.base_clip);
    ctx->root.rect = lui_rect_make(0.0f, 0.0f, viewport.w, viewport.h);
    ctx->root.world_rect = viewport;

    if (!ctx->root.first_child) {
        ctx->in_layout = false;
        return;
    }

    /*
     * 根默认是 overlay：每个顶层子节点都拿到整个视口。
     * 给根设置 stack 布局后，顶层子节点按行/列排列。
     */
    if (ctx->root.layout.iface &&
        ctx->root.layout.iface != &lui_layout_none_iface) {
        ctx->root.layout.iface->arrange(&ctx->root, ctx->root.rect);
    } else {
        for (lui_node* child = ctx->root.first_child; child;
             child = child->next_sibling) {
            lui_layout_arrange(child, ctx->root.rect);
        }
    }

    lui_vec2 viewport_pos = lui_v2(viewport.x, viewport.y);
    for (lui_node* child = ctx->root.first_child; child;
         child = child->next_sibling) {
        update_world_rec(child, viewport_pos, viewport);
    }

    ctx->in_layout = false;
}
