#include "lui/lui_debug.h"

#include "lui/lui_arena.h"
#include "lui/lui_context.h"
#include "lui/lui_draw_list.h"
#include "lui/lui_node.h"

#include <string.h>

static void count_rec(const lui_node* node, bool visible_parent,
                      uint32_t* total, uint32_t* visible_out) {
    for (const lui_node* child = node->first_child; child;
         child = child->next_sibling) {
        ++*total;
        bool is_visible = visible_parent &&
                          (child->flags & LUI_NODE_FLAG_HIDDEN) == 0u;
        if (is_visible) {
            ++*visible_out;
        }
        count_rec(child, is_visible, total, visible_out);
    }
}

void lui_debug_collect(const lui_context* ctx, lui_debug_stats* out) {
    if (!out) {
        return;
    }
    memset(out, 0, sizeof(*out));
    if (!ctx) {
        return;
    }

    out->frame_index = ctx->frame_index;
    out->draw_commands = ctx->draw_list.count;
    out->frame_arena_used = lui_arena_used(&ctx->frame_arena);
    out->frame_arena_reserved = lui_arena_reserved(&ctx->frame_arena);

    count_rec(&ctx->root, true, &out->node_count, &out->visible_nodes);
}

static void draw_rects_rec(lui_context* ctx, const lui_node* node,
                           lui_color color) {
    for (const lui_node* child = node->first_child; child;
         child = child->next_sibling) {
        if (child->flags & LUI_NODE_FLAG_HIDDEN) {
            continue;
        }

        if (child->world_rect.w > 0.0f && child->world_rect.h > 0.0f) {
            (void)lui_draw_rect_ex(&ctx->draw_list, child->world_rect,
                                   lui_color_transparent(), 0.0f, 1.0f,
                                   color);
        }
        draw_rects_rec(ctx, child, color);
    }
}

void lui_debug_draw_rects(lui_context* ctx, lui_color color) {
    if (!ctx || ctx->in_frame) {
        return;
    }
    draw_rects_rec(ctx, &ctx->root, color);
}
