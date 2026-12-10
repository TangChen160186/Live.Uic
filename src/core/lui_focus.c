#include "lui/lui_focus.h"

#include <string.h>

static bool key_bit(const uint32_t* words, uint32_t key) {
    if (key >= LUI_KEY_COUNT) {
        return false;
    }
    return (words[key / 32u] & (1u << (key % 32u))) != 0u;
}

bool lui_key_pressed(const lui_context* ctx, uint32_t key) {
    if (!ctx) {
        return false;
    }
    return key_bit(ctx->input.keys_pressed, key);
}

bool lui_key_down(const lui_context* ctx, uint32_t key) {
    if (!ctx) {
        return false;
    }
    return key_bit(ctx->input.keys_down, key);
}

lui_id lui_focus_get(const lui_context* ctx) {
    return ctx ? ctx->focus_id : LUI_ID_NONE;
}

static lui_node* find_node(lui_node* node, lui_id id) {
    if (!node) {
        return NULL;
    }
    if (node->id == id) {
        return node;
    }
    for (lui_node* child = node->first_child; child;
         child = child->next_sibling) {
        lui_node* found = find_node(child, id);
        if (found) {
            return found;
        }
    }
    return NULL;
}

lui_node* lui_focus_node(lui_context* ctx) {
    if (!ctx || ctx->focus_id == LUI_ID_NONE) {
        return NULL;
    }
    return find_node(&ctx->root, ctx->focus_id);
}

static bool focusable(const lui_node* node) {
    return node && (node->flags & LUI_NODE_FLAG_FOCUSABLE) &&
           !(node->flags & (LUI_NODE_FLAG_HIDDEN | LUI_NODE_FLAG_DISABLED));
}

bool lui_focus_set(lui_context* ctx, lui_id id) {
    if (!ctx) {
        return false;
    }
    if (id == LUI_ID_NONE) {
        ctx->focus_id = LUI_ID_NONE;
        ctx->text_cursor = LUI_TEXT_CURSOR_NONE;
        return true;
    }

    lui_node* node = find_node(&ctx->root, id);
    if (!focusable(node)) {
        return false;
    }

    if (ctx->focus_id != id) {
        ctx->focus_id = id;
        ctx->text_cursor = LUI_TEXT_CURSOR_NONE;
    }
    return true;
}

typedef struct focus_walk {
    lui_id current;
    lui_id first;
    lui_id last;
    lui_id prev;
    lui_id next;
    bool found;
} focus_walk;

static void collect_focusable(const lui_node* node, focus_walk* walk) {
    if (!node || (node->flags & (LUI_NODE_FLAG_HIDDEN | LUI_NODE_FLAG_DISABLED))) {
        return;
    }

    if (node->flags & LUI_NODE_FLAG_FOCUSABLE) {
        if (walk->first == LUI_ID_NONE) {
            walk->first = node->id;
        }
        if (walk->found && walk->next == LUI_ID_NONE) {
            walk->next = node->id;
        }
        if (node->id == walk->current) {
            walk->found = true;
            walk->prev = walk->last;
        }
        walk->last = node->id;
    }

    for (const lui_node* child = node->first_child; child;
         child = child->next_sibling) {
        collect_focusable(child, walk);
    }
}

bool lui_focus_next(lui_context* ctx, bool backward) {
    if (!ctx) {
        return false;
    }

    focus_walk walk;
    memset(&walk, 0, sizeof(walk));
    walk.current = ctx->focus_id;
    collect_focusable(&ctx->root, &walk);

    if (walk.first == LUI_ID_NONE) {
        if (ctx->focus_id != LUI_ID_NONE) {
            ctx->focus_id = LUI_ID_NONE;
            ctx->text_cursor = LUI_TEXT_CURSOR_NONE;
            return true;
        }
        return false;
    }

    lui_id target;
    if (!walk.found) {
        target = backward ? walk.last : walk.first;
    } else if (backward) {
        target = walk.prev != LUI_ID_NONE ? walk.prev : walk.last;
    } else {
        target = walk.next != LUI_ID_NONE ? walk.next : walk.first;
    }

    if (target == ctx->focus_id) {
        return false;
    }
    ctx->focus_id = target;
    ctx->text_cursor = LUI_TEXT_CURSOR_NONE;
    return true;
}

void lui_focus_resolve(lui_context* ctx) {
    if (!ctx || ctx->focus_id == LUI_ID_NONE) {
        return;
    }

    lui_node* node = find_node(&ctx->root, ctx->focus_id);
    while (node && !focusable(node)) {
        node = node->parent;
    }

    lui_id resolved = node ? node->id : LUI_ID_NONE;
    if (resolved != ctx->focus_id) {
        ctx->focus_id = resolved;
        ctx->text_cursor = LUI_TEXT_CURSOR_NONE;
    }
}
