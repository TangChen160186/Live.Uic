#include "lui/lui_node.h"

#include "lui/lui_context.h"

#include <string.h>

/* -------------------------------------------------------------------------
 * 节点池（第 15 章，可选）
 *
 * block_size=0 时完全走逐节点 lui_alloc；大于 0 时一次分配一个 block，
 * 节点释放后挂到 free_list，等 context_destroy 再统一归还 block。
 * ---------------------------------------------------------------------- */

typedef struct node_block {
    struct node_block* next;
    uint32_t used;
    uint32_t capacity;
    lui_node nodes[]; /* flexible array：capacity 个节点紧随其后 */
} node_block;

typedef struct node_pool {
    node_block* blocks;
    lui_node* free_list;
    uint32_t block_size;
} node_pool;

static lui_node* node_pool_alloc(lui_context* ctx) {
    node_pool* pool = (node_pool*)ctx->node_pool;

    if (!pool) {
        pool = (node_pool*)lui_alloc(&ctx->allocator, sizeof(*pool),
                                     LUI_ALIGNOF(node_pool));
        if (!pool) {
            return NULL;
        }
        memset(pool, 0, sizeof(*pool));
        pool->block_size = ctx->node_pool_block_size;
        ctx->node_pool = pool;
    }

    if (pool->free_list) {
        lui_node* node = pool->free_list;
        pool->free_list = node->next_sibling;
        return node;
    }

    node_block* block = pool->blocks;
    if (!block || block->used == block->capacity) {
        size_t bytes = sizeof(*block) +
                       (size_t)pool->block_size * sizeof(lui_node);
        node_block* fresh = (node_block*)lui_alloc(
            &ctx->allocator, bytes, LUI_ALIGNOF(node_block));
        if (!fresh) {
            return NULL;
        }
        fresh->next = pool->blocks;
        fresh->used = 0;
        fresh->capacity = pool->block_size;
        pool->blocks = fresh;
        block = fresh;
    }

    return &block->nodes[block->used++];
}

static void node_pool_push(lui_context* ctx, lui_node* node) {
    node_pool* pool = (node_pool*)ctx->node_pool;
    if (!pool) {
        return;
    }
    node->next_sibling = pool->free_list;
    node->prev_sibling = NULL;
    pool->free_list = node;
}

void lui_node_pool_destroy(lui_context* ctx) {
    if (!ctx) {
        return;
    }

    node_pool* pool = (node_pool*)ctx->node_pool;
    if (!pool) {
        return;
    }

    node_block* block = pool->blocks;
    while (block) {
        node_block* next = block->next;
        size_t bytes =
            sizeof(*block) + (size_t)block->capacity * sizeof(lui_node);
        lui_free(&ctx->allocator, block, bytes, LUI_ALIGNOF(node_block));
        block = next;
    }

    lui_free(&ctx->allocator, pool, sizeof(*pool), LUI_ALIGNOF(node_pool));
    ctx->node_pool = NULL;
}

/* -------------------------------------------------------------------------
 * ID：FNV-1a 32 位
 *
 * 父 ID 总是参与哈希，所以根节点的子节点（父 ID 为 0）和某个节点的子节点
 * 即使 key 相同也会得到不同 ID。出现 0 时映射到 1，保证 0 永远表示无效。
 * ---------------------------------------------------------------------- */

static uint32_t hash_byte(uint32_t h, uint32_t byte) {
    h ^= byte & 0xffu;
    h *= 16777619u;
    return h;
}

static uint32_t hash_bytes(uint32_t h, const void* data, size_t size) {
    const unsigned char* bytes = (const unsigned char*)data;
    for (size_t i = 0; i < size; ++i) {
        h = hash_byte(h, bytes[i]);
    }
    return h;
}

static uint32_t make_id(lui_id parent, const char* key, unsigned occurrence) {
    uint32_t h = 2166136261u;

    /* 固定小端顺序混入父 ID，避免依赖平台字节序。 */
    h = hash_byte(h, parent & 0xffu);
    h = hash_byte(h, (parent >> 8) & 0xffu);
    h = hash_byte(h, (parent >> 16) & 0xffu);
    h = hash_byte(h, (parent >> 24) & 0xffu);

    h = hash_bytes(h, key, strlen(key));

    if (occurrence > 1) {
        /* 重复 key 追加 "##N"；N 用十进制，逐位哈希。 */
        char digits[10];
        unsigned value = occurrence;
        int length = 0;

        h = hash_byte(h, '#');
        h = hash_byte(h, '#');
        do {
            digits[length++] = (char)('0' + (value % 10u));
            value /= 10u;
        } while (value != 0u);
        while (length > 0) {
            h = hash_byte(h, (uint32_t)(unsigned char)digits[--length]);
        }
    }

    return h ? h : 1u;
}

lui_id lui_id_from_string(const char* s) {
    if (!s) {
        return LUI_ID_NONE;
    }
    return make_id(LUI_ID_NONE, s, 1);
}

lui_id lui_id_child(lui_id parent, const char* key) {
    if (!key) {
        return LUI_ID_NONE;
    }
    return make_id(parent, key, 1);
}

/* -------------------------------------------------------------------------
 * 链表
 * ---------------------------------------------------------------------- */

static void node_append(lui_node* parent, lui_node* node) {
    node->parent = parent;
    node->prev_sibling = parent->last_child;
    node->next_sibling = NULL;

    if (parent->last_child) {
        parent->last_child->next_sibling = node;
    } else {
        parent->first_child = node;
    }
    parent->last_child = node;
}

static void node_unlink(lui_node* node) {
    lui_node* parent = node->parent;
    if (!parent) {
        return;
    }

    if (node->prev_sibling) {
        node->prev_sibling->next_sibling = node->next_sibling;
    } else {
        parent->first_child = node->next_sibling;
    }

    if (node->next_sibling) {
        node->next_sibling->prev_sibling = node->prev_sibling;
    } else {
        parent->last_child = node->prev_sibling;
    }

    node->parent = NULL;
    node->prev_sibling = NULL;
    node->next_sibling = NULL;
}

static lui_node* node_create(lui_context* ctx, lui_id id) {
    lui_node* node = NULL;
    if (ctx->node_pool_block_size > 0) {
        node = node_pool_alloc(ctx);
    } else {
        node = (lui_node*)lui_alloc(&ctx->allocator, sizeof(*node),
                                    LUI_ALIGNOF(lui_node));
    }
    if (!node) {
        return NULL;
    }

    memset(node, 0, sizeof(*node));
    node->id = id;
    node->context = ctx;
    node->opacity = 1.0f;
    return node;
}

/* -------------------------------------------------------------------------
 * 声明
 * ---------------------------------------------------------------------- */

/*
 * 激活一个节点：按本帧声明顺序排到父节点末尾，标记访问，并把它设为
 * 当前父节点。复用节点也移动，保证"声明顺序 = 兄弟顺序 = 绘制顺序"。
 */
static lui_node* node_activate(lui_context* ctx, lui_node* parent,
                               lui_node* node) {
    node_unlink(node);
    node_append(parent, node);

    /* 每帧状态清零；控件在自己的声明阶段重新设置。 */
    node->flags &= ~(uint32_t)(LUI_NODE_FLAG_INTERACTIVE |
                               LUI_NODE_FLAG_CLIP | LUI_NODE_FLAG_DISABLED |
                               LUI_NODE_FLAG_HIDDEN |
                               LUI_NODE_FLAG_FOCUSABLE);
    node->state = LUI_STATE_NORMAL;
    node->scroll = lui_v2(0.0f, 0.0f);
    node->clip_rect = lui_rect_make(0.0f, 0.0f, 0.0f, 0.0f);

    node->flags |= LUI_NODE_FLAG_VISITED;
    ctx->current = node;
    return node;
}

static lui_node* node_attach(lui_context* ctx, lui_node* parent, lui_id id) {
    lui_node* node = lui_node_find_child(parent, id);
    if (node) {
        /* 同一个显式 ID 在一帧内声明两次是编程错误，无法用序号消歧。 */
        LUI_ASSERT((node->flags & LUI_NODE_FLAG_VISITED) == 0u);
        if (node->flags & LUI_NODE_FLAG_VISITED) {
            return NULL;
        }
    } else {
        node = node_create(ctx, id);
        if (!node) {
            return NULL;
        }
        node_append(parent, node);
    }

    return node_activate(ctx, parent, node);
}

lui_node* lui_node_begin(lui_context* ctx, lui_id id) {
    LUI_ASSERT(ctx != NULL);
    if (!ctx) {
        return NULL;
    }
    LUI_ASSERT(ctx->in_frame);
    if (!ctx->in_frame) {
        return NULL;
    }
    LUI_ASSERT(id != LUI_ID_NONE);
    if (id == LUI_ID_NONE) {
        return NULL;
    }

    lui_node* parent = ctx->current ? ctx->current : &ctx->root;
    return node_attach(ctx, parent, id);
}

lui_node* lui_node_begin_str(lui_context* ctx, const char* key) {
    LUI_ASSERT(ctx != NULL);
    if (!ctx) {
        return NULL;
    }
    LUI_ASSERT(ctx->in_frame);
    if (!ctx->in_frame) {
        return NULL;
    }
    LUI_ASSERT(key != NULL);
    if (!key) {
        return NULL;
    }

    lui_node* parent = ctx->current ? ctx->current : &ctx->root;
    lui_id id = make_id(parent->id, key, 1);

    /* 本帧已经用过的基础 ID 依次派生 "##2"、"##3"... */
    unsigned occurrence = 1;
    lui_node* node = lui_node_find_child(parent, id);
    while (node && (node->flags & LUI_NODE_FLAG_VISITED)) {
        ++occurrence;
        if (occurrence > 1000u) {
            return NULL;
        }
        id = make_id(parent->id, key, occurrence);
        node = lui_node_find_child(parent, id);
    }

    if (!node) {
        node = node_create(ctx, id);
        if (!node) {
            return NULL;
        }
        node_append(parent, node);
    }

    return node_activate(ctx, parent, node);
}

void lui_node_end(lui_context* ctx) {
    LUI_ASSERT(ctx != NULL);
    if (!ctx) {
        return;
    }
    LUI_ASSERT(ctx->in_frame);
    LUI_ASSERT(ctx->current != NULL && ctx->current != &ctx->root);
    if (!ctx->current || ctx->current == &ctx->root) {
        return;
    }

    ctx->current = ctx->current->parent;
}

/* -------------------------------------------------------------------------
 * 查询
 * ---------------------------------------------------------------------- */

lui_node* lui_node_find_child(lui_node* parent, lui_id id) {
    if (!parent || id == LUI_ID_NONE) {
        return NULL;
    }

    for (lui_node* child = parent->first_child; child;
         child = child->next_sibling) {
        if (child->id == id) {
            return child;
        }
    }
    return NULL;
}

static lui_node* find_recursive(lui_node* node, lui_id id) {
    for (; node; node = node->next_sibling) {
        if (node->id == id) {
            return node;
        }
        lui_node* found = find_recursive(node->first_child, id);
        if (found) {
            return found;
        }
    }
    return NULL;
}

lui_node* lui_node_find(lui_context* ctx, lui_id id) {
    if (!ctx || id == LUI_ID_NONE) {
        return NULL;
    }
    return find_recursive(ctx->root.first_child, id);
}

void lui_node_clear_user(lui_context* ctx, lui_node* node) {
    if (!node) {
        return;
    }
    if (node->user_destroy) {
        node->user_destroy(ctx, node->user);
    }
    node->user = NULL;
    node->user_destroy = NULL;
}

/* -------------------------------------------------------------------------
 * 命中测试
 * ---------------------------------------------------------------------- */

static lui_node* hit_recursive(lui_node* node, lui_vec2 pos, lui_rect clip) {
    if (node->flags & (LUI_NODE_FLAG_HIDDEN | LUI_NODE_FLAG_DISABLED)) {
        return NULL;
    }

    if (node->flags & LUI_NODE_FLAG_CLIP) {
        lui_rect clipped;
        if (!lui_rect_intersect(clip, node->clip_rect, &clipped)) {
            return NULL;
        }
        clip = clipped;
    }

    if (!lui_rect_contains(clip, pos)) {
        return NULL;
    }

    /* 后声明的兄弟在上层，所以从 last_child 往前找。 */
    for (lui_node* child = node->last_child; child;
         child = child->prev_sibling) {
        lui_node* found = hit_recursive(child, pos, clip);
        if (found) {
            return found;
        }
    }

    if ((node->flags & LUI_NODE_FLAG_INTERACTIVE) &&
        lui_rect_contains(node->world_rect, pos)) {
        return node;
    }
    return NULL;
}

lui_node* lui_node_hit_test(lui_context* ctx, lui_vec2 screen_pos) {
    if (!ctx || !ctx->root.first_child) {
        return NULL;
    }

    return hit_recursive(ctx->root.first_child, screen_pos,
                         ctx->draw_list.base_clip);
}

/* -------------------------------------------------------------------------
 * 剪枝与释放
 * ---------------------------------------------------------------------- */

static void destroy_subtree(lui_context* ctx, lui_node* node) {
    lui_node* child = node->first_child;
    while (child) {
        lui_node* next = child->next_sibling;
        destroy_subtree(ctx, child);
        child = next;
    }

    if (node->user_destroy) {
        node->user_destroy(ctx, node->user);
    }

    if (ctx->node_pool_block_size > 0) {
        node_pool_push(ctx, node);
    } else {
        lui_free(&ctx->allocator, node, sizeof(*node), LUI_ALIGNOF(lui_node));
    }
}

static void prune_children(lui_context* ctx, lui_node* parent) {
    lui_node* child = parent->first_child;
    while (child) {
        lui_node* next = child->next_sibling;

        if (!(child->flags & LUI_NODE_FLAG_VISITED)) {
            /* 延迟删除：整个声明阶段已经结束，现在摘除并释放子树。 */
            if (child->id == ctx->active_id) {
                ctx->active_id = LUI_ID_NONE;
            }
            if (child->id == ctx->focus_id) {
                /* 先记下最近的祖先；end_frame 的 focus_resolve 会再验证。 */
                ctx->focus_id = child->parent ? child->parent->id : LUI_ID_NONE;
            }
            node_unlink(child);
            destroy_subtree(ctx, child);
        } else {
            prune_children(ctx, child);
            child->flags &= ~LUI_NODE_FLAG_VISITED;
        }

        child = next;
    }
}

void lui_node_prune(lui_context* ctx) {
    LUI_ASSERT(ctx != NULL);
    if (!ctx) {
        return;
    }
    LUI_ASSERT(ctx->current == &ctx->root);

    prune_children(ctx, &ctx->root);
    ctx->current = &ctx->root;
}

void lui_node_destroy_all(lui_context* ctx) {
    LUI_ASSERT(ctx != NULL);
    if (!ctx) {
        return;
    }
    LUI_ASSERT(!ctx->in_frame);

    lui_node* child = ctx->root.first_child;
    while (child) {
        lui_node* next = child->next_sibling;
        node_unlink(child);
        destroy_subtree(ctx, child);
        child = next;
    }

    ctx->root.first_child = NULL;
    ctx->root.last_child = NULL;
    ctx->current = &ctx->root;
}
