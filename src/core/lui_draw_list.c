#include "lui/lui_draw_list.h"

#include <string.h>

/* 第一次入队时申请的容量；之后按 2 倍增长。 */
#define LUI_DRAW_LIST_INITIAL_CAPACITY 64u

/* -------------------------------------------------------------------------
 * 生命周期
 * ---------------------------------------------------------------------- */

void lui_draw_list_init(lui_draw_list* list, const lui_allocator* allocator,
                        lui_rect base_clip) {
    LUI_ASSERT(list != NULL);

    memset(list, 0, sizeof(*list));
    list->allocator = allocator ? *allocator : *lui_allocator_default();
    list->base_clip = base_clip;
    list->clip = base_clip;
}

void lui_draw_list_destroy(lui_draw_list* list) {
    if (!list) {
        return;
    }

    if (list->cmds) {
        lui_free(&list->allocator, list->cmds,
                 (size_t)list->capacity * sizeof(lui_draw_cmd),
                 LUI_ALIGNOF(lui_draw_cmd));
    }
    memset(list, 0, sizeof(*list));
}

void lui_draw_list_reset(lui_draw_list* list) {
    LUI_ASSERT(list != NULL);

    list->count = 0;
    list->clip_depth = 0;
    list->clip = list->base_clip;
}

void lui_draw_list_set_base_clip(lui_draw_list* list, lui_rect clip) {
    LUI_ASSERT(list != NULL);
    LUI_ASSERT(list->clip_depth == 0);

    if (list->clip_depth != 0) {
        return;
    }
    list->base_clip = clip;
    list->clip = clip;
}

/* -------------------------------------------------------------------------
 * 命令数组扩容
 *
 * 用 realloc 式扩容，旧命令会被原样保留。注意：扩容后 cmds 指针可能变化，
 * 所以不要跨 push 保存 lui_draw_cmd*；后端应该在所有命令入队完成后再遍历。
 * ---------------------------------------------------------------------- */

bool lui_draw_list_reserve(lui_draw_list* list, uint32_t capacity) {
    LUI_ASSERT(list != NULL);

    if (capacity <= list->capacity) {
        return true;
    }

    uint32_t new_capacity =
        list->capacity ? list->capacity : LUI_DRAW_LIST_INITIAL_CAPACITY;
    while (new_capacity < capacity) {
        /* 防止 uint32_t 溢出；真的需要 >2^31 条命令时，按实际值申请。 */
        if (new_capacity > UINT32_MAX / 2u) {
            new_capacity = capacity;
            break;
        }
        new_capacity *= 2u;
    }

    if ((size_t)new_capacity > SIZE_MAX / sizeof(lui_draw_cmd)) {
        return false;
    }

    void* cmds = lui_resize(&list->allocator, list->cmds,
                            (size_t)list->capacity * sizeof(lui_draw_cmd),
                            (size_t)new_capacity * sizeof(lui_draw_cmd),
                            LUI_ALIGNOF(lui_draw_cmd));
    if (!cmds) {
        return false;
    }

    list->cmds = (lui_draw_cmd*)cmds;
    list->capacity = new_capacity;
    return true;
}

/* -------------------------------------------------------------------------
 * 裁剪栈
 * ---------------------------------------------------------------------- */

lui_rect lui_draw_list_clip(const lui_draw_list* list) {
    LUI_ASSERT(list != NULL);
    return list->clip;
}

bool lui_draw_list_push_clip(lui_draw_list* list, lui_rect clip) {
    LUI_ASSERT(list != NULL);

    if (list->clip_depth >= LUI_DRAW_CLIP_STACK_MAX) {
        return false;
    }

    lui_rect next;
    if (!lui_rect_intersect(list->clip, clip, &next)) {
        /* 用明确的空矩形表示"完全裁掉"，而不是保留上一次的裁剪。 */
        next = lui_rect_make(0.0f, 0.0f, 0.0f, 0.0f);
    }

    list->clip_stack[list->clip_depth++] = next;
    list->clip = next;
    return true;
}

void lui_draw_list_pop_clip(lui_draw_list* list) {
    LUI_ASSERT(list != NULL);
    LUI_ASSERT(list->clip_depth > 0);

    if (list->clip_depth == 0) {
        return;
    }

    --list->clip_depth;
    list->clip = list->clip_depth
                     ? list->clip_stack[list->clip_depth - 1]
                     : list->base_clip;
}

/* -------------------------------------------------------------------------
 * 命令入队
 * ---------------------------------------------------------------------- */

/*
 * 所有 push 函数的公共入口：
 *   1. 剔除空几何 / 空裁剪 / 完全在裁剪外的命令；
 *   2. 确保容量；
 *   3. 追加一条清零的命令，并填入公共字段。
 *
 * 返回 NULL 表示调用者应返回 false；否则可以继续填 kind 专属字段。
 */
static lui_draw_cmd* lui_draw_list_push_cmd(lui_draw_list* list, uint32_t kind,
                                            lui_rect rect) {
    LUI_ASSERT(list != NULL);

    if (lui_rect_is_empty(rect) || lui_rect_is_empty(list->clip)) {
        return NULL;
    }
    if (!lui_rect_intersects(rect, list->clip)) {
        return NULL;
    }

    /* count + 1 在 uint32_t 里溢出之前就拒绝，避免无限循环。 */
    if (list->count == UINT32_MAX) {
        return NULL;
    }
    if (!lui_draw_list_reserve(list, list->count + 1u)) {
        return NULL;
    }

    lui_draw_cmd* cmd = &list->cmds[list->count++];
    memset(cmd, 0, sizeof(*cmd));
    cmd->kind = kind;
    cmd->rect = rect;
    cmd->clip = list->clip;
    return cmd;
}

bool lui_draw_rect_ex(lui_draw_list* list, lui_rect rect, lui_color color,
                      float radius, float border_width,
                      lui_color border_color) {
    lui_draw_cmd* cmd =
        lui_draw_list_push_cmd(list, LUI_DRAW_RECT, rect);
    if (!cmd) {
        return false;
    }

    cmd->color = color;
    cmd->radius = LUI_MAX(radius, 0.0f);
    cmd->border_width = LUI_MAX(border_width, 0.0f);
    cmd->border_color = border_color;
    return true;
}

bool lui_draw_text(lui_draw_list* list, lui_rect rect, lui_color color,
                   lui_texture_id texture, const lui_glyph* glyphs,
                   uint32_t count) {
    if (count == 0 || !glyphs) {
        return false;
    }

    lui_draw_cmd* cmd =
        lui_draw_list_push_cmd(list, LUI_DRAW_TEXT, rect);
    if (!cmd) {
        return false;
    }

    cmd->color = color;
    cmd->texture = texture;
    cmd->data = glyphs;
    cmd->count = count;
    return true;
}

bool lui_draw_image(lui_draw_list* list, lui_rect rect,
                    lui_texture_id texture, lui_rect uv, lui_color tint) {
    lui_draw_cmd* cmd =
        lui_draw_list_push_cmd(list, LUI_DRAW_IMAGE, rect);
    if (!cmd) {
        return false;
    }

    cmd->color = tint;
    cmd->texture = texture;
    cmd->uv = uv;
    return true;
}

bool lui_draw_custom(lui_draw_list* list, lui_rect rect, uint32_t custom_id,
                     const void* data, uint32_t payload_size,
                     lui_color tint) {
    lui_draw_cmd* cmd =
        lui_draw_list_push_cmd(list, LUI_DRAW_CUSTOM, rect);
    if (!cmd) {
        return false;
    }

    cmd->color = tint;
    cmd->custom_id = custom_id;
    cmd->data = data;
    cmd->count = payload_size;
    return true;
}
