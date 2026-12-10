#include "lui/lui_context.h"

#include "lui/lui_anim.h"
#include "lui/lui_focus.h"
#include "lui/lui_style.h"

#include <string.h>

/*
 * 创建上下文时，ctx 本身和帧 arena 的 chunk 都从同一个 allocator 出。
 * 分配器结构体被拷贝进 ctx；arena 持有 &ctx->allocator，所以 ctx 的地址
 * 在生命周期内必须稳定（不能 memcpy 搬家）。
 */

lui_context* lui_context_create(const lui_context_desc* desc) {
    const lui_allocator* source =
        (desc && desc->allocator) ? desc->allocator : lui_allocator_default();

    lui_context* ctx = (lui_context*)lui_alloc(
        source, sizeof(*ctx), LUI_ALIGNOF(lui_context));
    if (!ctx) {
        return NULL;
    }

    memset(ctx, 0, sizeof(*ctx));
    ctx->allocator = *source;

    ctx->layout = desc ? desc->layout : NULL;
    ctx->style = desc ? desc->style : NULL;
    ctx->font = desc ? desc->font : NULL;
    ctx->motion = desc ? desc->motion : NULL;

    /* 节点池默认关闭：0 表示节点逐个从 allocator 分配。 */
    ctx->node_pool_block_size = desc ? desc->node_pool_block_size : 0u;
    ctx->node_pool = NULL;

    if (!lui_arena_init(&ctx->frame_arena, &ctx->allocator,
                        desc ? desc->frame_arena_size : 0)) {
        /* arena 初始化失败时没有 chunk 需要释放；ctx 本身必须还回去。 */
        lui_allocator allocator = ctx->allocator;
        lui_free(&allocator, ctx, sizeof(*ctx), LUI_ALIGNOF(lui_context));
        return NULL;
    }

    lui_draw_list_init(&ctx->draw_list, &ctx->allocator,
                       desc ? desc->base_clip
                            : lui_rect_make(0.0f, 0.0f, 0.0f, 0.0f));

    /* 预留命令容量；失败不致命，后续 push 仍会自动扩容。 */
    if (desc && desc->draw_capacity > 0) {
        (void)lui_draw_list_reserve(&ctx->draw_list, desc->draw_capacity);
    }

    /* 内嵌根不是堆上的普通节点，不占一次分配。 */
    memset(&ctx->root, 0, sizeof(ctx->root));
    ctx->root.context = ctx;
    ctx->root.flags = LUI_NODE_FLAG_ROOT;
    ctx->root.opacity = 1.0f;
    ctx->current = &ctx->root;

    return ctx;
}

bool lui_context_reserve_draw_list(lui_context* ctx, uint32_t capacity) {
    if (!ctx || ctx->in_frame) {
        return false;
    }
    return lui_draw_list_reserve(&ctx->draw_list, capacity);
}

void lui_context_destroy(lui_context* ctx) {
    if (!ctx) {
        return;
    }

    LUI_ASSERT(!ctx->in_frame);

    /* 先把分配器拷出来：free 会释放 ctx 自身，之后不能再从 ctx 读任何字段。 */
    lui_allocator allocator = ctx->allocator;
    lui_node_destroy_all(ctx);
    lui_node_pool_destroy(ctx);
    lui_draw_list_destroy(&ctx->draw_list);
    lui_arena_destroy(&ctx->frame_arena);
    lui_free(&allocator, ctx, sizeof(*ctx), LUI_ALIGNOF(lui_context));
}

void lui_begin_frame(lui_context* ctx, const lui_input* input, float dt) {
    LUI_ASSERT(ctx != NULL);
    if (!ctx) {
        return;
    }
    LUI_ASSERT(!ctx->in_frame);
    if (ctx->in_frame) {
        return;
    }

    /* 负值和 NaN 都夹到 0；上限由宿主控制（建议 dt <= 0.1s）。 */
    ctx->dt = (dt >= 0.0f) ? dt : 0.0f;

    if (input) {
        ctx->input = *input;
    } else {
        memset(&ctx->input, 0, sizeof(ctx->input));
    }

    /*
     * 命中测试只用上一帧的 world_rect：新节点第一帧不参与悬停/点击，
     * 这样输入处理不会依赖本帧尚未运行的布局。hot_id 是后续控件声明
     * 阶段判断 hover/pressed 的唯一依据。
     */
    ctx->hot_id = LUI_ID_NONE;
    lui_node* hot = lui_node_hit_test(ctx, ctx->input.mouse_pos);
    if (hot) {
        ctx->hot_id = hot->id;
    }

    /* 在别处松开鼠标：放弃捕获；按在空白处：清掉焦点。 */
    if ((ctx->input.mouse_released & LUI_MOUSE_LEFT) &&
        ctx->active_id != LUI_ID_NONE && ctx->active_id != ctx->hot_id) {
        ctx->active_id = LUI_ID_NONE;
    }
    if ((ctx->input.mouse_pressed & LUI_MOUSE_LEFT) &&
        ctx->hot_id == LUI_ID_NONE) {
        ctx->active_id = LUI_ID_NONE;
        ctx->focus_id = LUI_ID_NONE;
        ctx->text_cursor = LUI_TEXT_CURSOR_NONE;
    }

    /* Tab / Shift+Tab 按上一帧的树移动焦点；方向键留给控件自己。 */
    if (lui_key_pressed(ctx, LUI_KEY_TAB)) {
        lui_focus_next(ctx, (ctx->input.modifiers & LUI_MOD_SHIFT) != 0u);
    }

    ++ctx->frame_index;

    /* 上一帧的临时内存和命令从这一刻起失效；宿主应已提交完上一帧。 */
    lui_arena_reset(&ctx->frame_arena);
    lui_draw_list_reset(&ctx->draw_list);

    /*
     * 动画在命中测试之后、布局之前推进：本帧的输入仍然命中上一帧看到的
     * 几何，而布局会看到动画后的宽高。完成回调可以在这里启动新动画，
     * 新动画从下一帧开始推进。
     */
    lui_anim_run(ctx);

    /* 新的一帧从根开始声明；上一帧的访问标记已被剪枝清除。 */
    ctx->current = &ctx->root;
    ctx->in_frame = true;
}

void lui_end_frame(lui_context* ctx) {
    LUI_ASSERT(ctx != NULL);
    if (!ctx) {
        return;
    }
    LUI_ASSERT(ctx->in_frame);
    if (!ctx->in_frame) {
        return;
    }

    /*
     * 顺序固定：剪枝 → 样式 → 布局 → paint。样式必须早于布局，因为
     * padding / font_size 会影响 measure；paint 只读树，命令写进 draw list。
     * 返回后 draw list 仍然可读，宿主可以继续提交或检查命令。
     */
    LUI_ASSERT(ctx->current == &ctx->root);
    ctx->current = &ctx->root;
    lui_node_prune(ctx);
    lui_focus_resolve(ctx);
    lui_style_run(ctx);
    lui_layout_run(ctx);
    lui_paint_run(ctx);

    ctx->in_frame = false;
}
