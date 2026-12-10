#include "lui/lui_paint.h"

#include "lui/lui_context.h"
#include "lui/lui_node.h"

static void paint_node(lui_node* node, lui_paint_ctx* ctx) {
    if (!node) {
        return;
    }

    /* 隐藏节点连同子树都不产生命令；但节点仍然被声明、参与布局。 */
    if (node->flags & LUI_NODE_FLAG_HIDDEN) {
        return;
    }

    if (node->paint) {
        node->paint(node, ctx);
    }

    for (lui_node* child = node->first_child; child;
         child = child->next_sibling) {
        paint_node(child, ctx);
    }
}

void lui_paint_run(lui_context* ctx) {
    if (!ctx) {
        return;
    }

    /* paint 阶段只读树；裁剪栈必须从干净状态开始，并在结束时回到干净状态。 */
    LUI_ASSERT(ctx->draw_list.clip_depth == 0);

    lui_paint_ctx paint_ctx;
    paint_ctx.context = ctx;
    paint_ctx.draw_list = &ctx->draw_list;

    for (lui_node* child = ctx->root.first_child; child;
         child = child->next_sibling) {
        paint_node(child, &paint_ctx);
    }

    LUI_ASSERT(ctx->draw_list.clip_depth == 0);
}

bool lui_paint_rect(lui_paint_ctx* ctx, lui_rect rect, lui_color color,
                    float radius) {
    if (!ctx || !ctx->draw_list) {
        return false;
    }

    return lui_draw_rect_ex(ctx->draw_list, rect, color, radius, 0.0f,
                            lui_color_transparent());
}

bool lui_paint_rect_border(lui_paint_ctx* ctx, lui_rect rect, lui_color fill,
                           float radius, float border_width,
                           lui_color border_color) {
    if (!ctx || !ctx->draw_list) {
        return false;
    }

    return lui_draw_rect_ex(ctx->draw_list, rect, fill, radius, border_width,
                            border_color);
}

bool lui_paint_push_clip(lui_paint_ctx* ctx, lui_rect clip) {
    if (!ctx || !ctx->draw_list) {
        return false;
    }

    return lui_draw_list_push_clip(ctx->draw_list, clip);
}

void lui_paint_pop_clip(lui_paint_ctx* ctx) {
    if (!ctx || !ctx->draw_list) {
        return;
    }

    lui_draw_list_pop_clip(ctx->draw_list);
}
