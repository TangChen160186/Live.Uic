#include "lui/lui_paint.h"

#include "lui/lui_arena.h"
#include "lui/lui_context.h"
#include "lui/lui_node.h"

#include <string.h>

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

    /*
     * CLIP 节点先画自己（背景/边框不受裁剪），再压入子树裁剪矩形。
     * 裁剪入栈失败（嵌套过深）时宁可不画子树，也不要画出界。
     */
    bool clipped = (node->flags & LUI_NODE_FLAG_CLIP) != 0u;
    if (clipped && lui_rect_is_empty(node->clip_rect)) {
        return;
    }

    bool pushed = false;
    if (clipped) {
        pushed = lui_paint_push_clip(ctx, node->clip_rect);
        if (!pushed) {
            return;
        }
    }

    for (lui_node* child = node->first_child; child;
         child = child->next_sibling) {
        paint_node(child, ctx);
    }

    if (pushed) {
        lui_paint_pop_clip(ctx);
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

bool lui_paint_text(lui_paint_ctx* ctx, lui_rect rect, lui_color color,
                    lui_font_id font, const char* text, lui_text_align align) {
    if (!ctx || !ctx->draw_list || !ctx->context || !text || !text[0]) {
        return false;
    }

    /* 一个 UTF-8 字节最多对应一个字形，所以字节数是字形数的安全上界。 */
    size_t bytes = strlen(text);
    uint32_t max_glyphs = (uint32_t)bytes;
    lui_glyph* glyphs =
        LUI_ARENA_ARRAY(&ctx->context->frame_arena, lui_glyph, max_glyphs);
    if (!glyphs) {
        return false;
    }

    uint32_t count = lui_text_layout(ctx->context, font, text, rect, align,
                                     glyphs, max_glyphs);
    if (count == 0) {
        return false;
    }

    const lui_font_iface* iface = lui_font_iface_for(ctx->context);
    lui_texture_id texture =
        (iface && iface->texture) ? iface->texture(font) : LUI_TEXTURE_NONE;
    return lui_draw_text(ctx->draw_list, rect, color, texture, glyphs, count);
}
