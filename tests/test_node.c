#include "lui_test.h"

#include "lui/lui_context.h"
#include "lui/lui_node.h"

#include <stdlib.h>
#include <string.h>

/* 和 test_context 一样的统计分配器：确认节点树的所有内存都走 allocator，
 * 剪枝和 destroy 之后没有泄漏。 */
typedef struct test_allocator {
    int alloc_calls;
    int fail_on_alloc;
    int live_allocs;
    size_t live_bytes;
} test_allocator;

static void test_allocator_free(void* user, void* ptr, size_t size,
                                size_t align) {
    test_allocator* t = (test_allocator*)user;
    LUI_UNUSED(align);
    if (!ptr) {
        return;
    }

    LUI_ASSERT(t->live_allocs > 0);
    LUI_ASSERT(t->live_bytes >= size);
    t->live_allocs -= 1;
    t->live_bytes -= size;
    free(ptr);
}

static void* test_allocator_alloc(void* user, size_t size, size_t align) {
    test_allocator* t = (test_allocator*)user;
    LUI_UNUSED(align);

    t->alloc_calls += 1;
    if (t->fail_on_alloc != 0 && t->alloc_calls == t->fail_on_alloc) {
        return NULL;
    }

    void* ptr = malloc(size);
    if (ptr) {
        t->live_allocs += 1;
        t->live_bytes += size;
    }
    return ptr;
}

static void* test_allocator_resize(void* user, void* ptr, size_t old_size,
                                   size_t new_size, size_t align) {
    test_allocator* t = (test_allocator*)user;

    if (!ptr) {
        return test_allocator_alloc(user, new_size, align);
    }
    if (new_size == 0) {
        test_allocator_free(user, ptr, old_size, align);
        return NULL;
    }

    t->alloc_calls += 1;
    if (t->fail_on_alloc != 0 && t->alloc_calls == t->fail_on_alloc) {
        return NULL;
    }

    void* next = realloc(ptr, new_size);
    if (!next) {
        return NULL;
    }
    t->live_bytes = t->live_bytes - old_size + new_size;
    return next;
}

static lui_context* make_context(test_allocator* t) {
    lui_allocator allocator;
    allocator.user = t;
    allocator.alloc = test_allocator_alloc;
    allocator.resize = test_allocator_resize;
    allocator.free = test_allocator_free;

    lui_context_desc desc;
    memset(&desc, 0, sizeof(desc));
    desc.allocator = &allocator;
    desc.base_clip = lui_rect_make(0.0f, 0.0f, 800.0f, 600.0f);
    return lui_context_create(&desc);
}

/* -------------------------------------------------------------------------
 * ID
 * ---------------------------------------------------------------------- */

static void test_node_id(void) {
    lui_id a = lui_id_from_string("ok_button");
    LUI_TEST_CHECK(a != LUI_ID_NONE);
    LUI_TEST_CHECK(lui_id_from_string("ok_button") == a);
    LUI_TEST_CHECK(lui_id_from_string(NULL) == LUI_ID_NONE);
    LUI_TEST_CHECK(lui_id_from_string("") != LUI_ID_NONE);

    LUI_TEST_CHECK(lui_id_child(0, "ok_button") == a);

    lui_id b = lui_id_child(a, "icon");
    LUI_TEST_CHECK(b != LUI_ID_NONE);
    LUI_TEST_CHECK(b != a);
    LUI_TEST_CHECK(lui_id_child(a, "icon") == b);
    LUI_TEST_CHECK(lui_id_child(a ^ 0x9e3779b9u, "icon") != b);
    LUI_TEST_CHECK(lui_id_child(a, "other") != b);
    LUI_TEST_CHECK(lui_id_child(a, NULL) == LUI_ID_NONE);
}

/* -------------------------------------------------------------------------
 * 基本树结构
 * ---------------------------------------------------------------------- */

static void test_tree_basic(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context(&t);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);

    lui_node* a = lui_node_begin(ctx, 0x1001);
    LUI_TEST_CHECK(a != NULL);
    lui_node* b = lui_node_begin(ctx, 0x1002);
    LUI_TEST_CHECK(b != NULL);
    LUI_TEST_CHECK(b->parent == a);
    lui_node* c = lui_node_begin(ctx, 0x1003);
    LUI_TEST_CHECK(c != NULL);
    LUI_TEST_CHECK(c->parent == b);
    lui_node_end(ctx);
    lui_node_end(ctx);

    lui_node* d = lui_node_begin(ctx, 0x1004);
    LUI_TEST_CHECK(d != NULL);
    LUI_TEST_CHECK(d->parent == a);
    lui_node_end(ctx);
    lui_node_end(ctx);

    LUI_TEST_CHECK(ctx->current == &ctx->root);
    LUI_TEST_CHECK(ctx->root.first_child == a);
    LUI_TEST_CHECK(ctx->root.last_child == a);
    LUI_TEST_CHECK(a->parent == &ctx->root);
    LUI_TEST_CHECK(a->first_child == b);
    LUI_TEST_CHECK(a->last_child == d);
    LUI_TEST_CHECK(b->next_sibling == d);
    LUI_TEST_CHECK(d->prev_sibling == b);
    LUI_TEST_CHECK(d->next_sibling == NULL);
    LUI_TEST_CHECK(b->first_child == c);
    LUI_TEST_CHECK(c->parent == b);
    LUI_TEST_CHECK(c->first_child == NULL);

    LUI_TEST_CHECK(t.live_allocs == 6); /* context + arena chunk + 4 nodes */

    lui_end_frame(ctx);

    /* 剪枝之后访问标记清除，节点保留。 */
    LUI_TEST_CHECK((a->flags & LUI_NODE_FLAG_VISITED) == 0u);
    LUI_TEST_CHECK((b->flags & LUI_NODE_FLAG_VISITED) == 0u);
    LUI_TEST_CHECK(lui_node_find(ctx, 0x1001) == a);
    LUI_TEST_CHECK(lui_node_find(ctx, 0x1003) == c);
    LUI_TEST_CHECK(lui_node_find(ctx, 0x9999) == NULL);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
    LUI_TEST_CHECK(t.live_bytes == 0);
}

/* -------------------------------------------------------------------------
 * 跨帧复用
 * ---------------------------------------------------------------------- */

static void test_node_reuse(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context(&t);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    lui_node* a = lui_node_begin(ctx, 0x2001);
    lui_node* b = lui_node_begin(ctx, 0x2002);
    lui_node_end(ctx);
    lui_node_end(ctx);
    lui_end_frame(ctx);

    int calls_after_first_frame = t.alloc_calls;

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    lui_node* a2 = lui_node_begin(ctx, 0x2001);
    lui_node* b2 = lui_node_begin(ctx, 0x2002);
    lui_node_end(ctx);
    lui_node_end(ctx);
    lui_end_frame(ctx);

    LUI_TEST_CHECK(a2 == a);
    LUI_TEST_CHECK(b2 == b);
    LUI_TEST_CHECK(t.alloc_calls == calls_after_first_frame);
    LUI_TEST_CHECK(a->first_child == b);
    LUI_TEST_CHECK(a->last_child == b);
    LUI_TEST_CHECK(b->parent == a);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
}

/* -------------------------------------------------------------------------
 * 剪枝
 * ---------------------------------------------------------------------- */

static void test_node_prune(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context(&t);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    lui_node* a = lui_node_begin(ctx, 0x3001);
    lui_node* b = lui_node_begin(ctx, 0x3002);
    lui_node_end(ctx);
    lui_node* c = lui_node_begin(ctx, 0x3003);
    lui_node_end(ctx);
    lui_node_end(ctx);
    lui_end_frame(ctx);

    LUI_TEST_CHECK(a->first_child == b);
    LUI_TEST_CHECK(t.live_allocs == 5); /* context + arena + 3 nodes */

    /* 第二帧只声明 a 和 c；b 没有出现，应该在帧末被剪掉。 */
    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    lui_node* a2 = lui_node_begin(ctx, 0x3001);
    lui_node* c2 = lui_node_begin(ctx, 0x3003);
    LUI_TEST_CHECK(c2->parent == a2);
    lui_node_end(ctx);
    lui_node_end(ctx);
    lui_end_frame(ctx);

    LUI_TEST_CHECK(a2 == a);
    LUI_TEST_CHECK(c2 == c);
    LUI_TEST_CHECK(lui_node_find(ctx, 0x3002) == NULL);
    LUI_TEST_CHECK(lui_node_find(ctx, 0x3003) == c);
    LUI_TEST_CHECK(a->first_child == c);
    LUI_TEST_CHECK(a->last_child == c);
    LUI_TEST_CHECK(c->parent == a);
    LUI_TEST_CHECK(t.live_allocs == 4);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
}

/* -------------------------------------------------------------------------
 * 多个顶层节点
 * ---------------------------------------------------------------------- */

static void test_multiple_roots(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context(&t);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    lui_node* a = lui_node_begin(ctx, 0x4001);
    lui_node_end(ctx);
    lui_node* b = lui_node_begin(ctx, 0x4002);
    lui_node_end(ctx);
    lui_end_frame(ctx);

    LUI_TEST_CHECK(a->parent == &ctx->root);
    LUI_TEST_CHECK(b->parent == &ctx->root);
    LUI_TEST_CHECK(ctx->root.first_child == a);
    LUI_TEST_CHECK(ctx->root.last_child == b);
    LUI_TEST_CHECK(a->next_sibling == b);
    LUI_TEST_CHECK(b->prev_sibling == a);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
}

/* -------------------------------------------------------------------------
 * 重复 key 自动加序号
 * ---------------------------------------------------------------------- */

static void test_duplicate_keys(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context(&t);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    lui_node* panel = lui_node_begin_str(ctx, "panel");
    lui_node* item1 = lui_node_begin_str(ctx, "item");
    lui_node_end(ctx);
    lui_node* item2 = lui_node_begin_str(ctx, "item");
    lui_node_end(ctx);
    lui_node_end(ctx);
    lui_end_frame(ctx);

    LUI_TEST_CHECK(panel != NULL);
    LUI_TEST_CHECK(item1 != NULL);
    LUI_TEST_CHECK(item2 != NULL);
    LUI_TEST_CHECK(item1->id != item2->id);
    LUI_TEST_CHECK(panel->first_child == item1);
    LUI_TEST_CHECK(panel->last_child == item2);
    LUI_TEST_CHECK(item1->parent == panel);
    LUI_TEST_CHECK(item2->parent == panel);

    int calls_after_first_frame = t.alloc_calls;

    /* 同样的声明顺序必须复用同样的节点，包括派生 ID。 */
    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    lui_node* panel2 = lui_node_begin_str(ctx, "panel");
    lui_node* item1b = lui_node_begin_str(ctx, "item");
    lui_node_end(ctx);
    lui_node* item2b = lui_node_begin_str(ctx, "item");
    lui_node_end(ctx);
    lui_node_end(ctx);
    lui_end_frame(ctx);

    LUI_TEST_CHECK(panel2 == panel);
    LUI_TEST_CHECK(item1b == item1);
    LUI_TEST_CHECK(item2b == item2);
    LUI_TEST_CHECK(t.alloc_calls == calls_after_first_frame);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
}

/* -------------------------------------------------------------------------
 * 声明顺序 = 兄弟顺序：复用节点移动到父节点末尾
 * ---------------------------------------------------------------------- */

static void test_sibling_order(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context(&t);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    lui_node* a = lui_node_begin(ctx, 0x6101);
    lui_node_end(ctx);
    lui_node* b = lui_node_begin(ctx, 0x6102);
    lui_node_end(ctx);
    lui_node* c = lui_node_begin(ctx, 0x6103);
    lui_node_end(ctx);
    lui_end_frame(ctx);

    LUI_TEST_CHECK(ctx->root.first_child == a);
    LUI_TEST_CHECK(a->next_sibling == b);
    LUI_TEST_CHECK(b->next_sibling == c);
    LUI_TEST_CHECK(ctx->root.last_child == c);

    /* 第二帧换一个声明顺序：节点复用，但兄弟顺序跟随声明顺序。 */
    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    lui_node* c2 = lui_node_begin(ctx, 0x6103);
    lui_node_end(ctx);
    lui_node* a2 = lui_node_begin(ctx, 0x6101);
    lui_node_end(ctx);
    lui_node* b2 = lui_node_begin(ctx, 0x6102);
    lui_node_end(ctx);
    lui_end_frame(ctx);

    LUI_TEST_CHECK(c2 == c);
    LUI_TEST_CHECK(a2 == a);
    LUI_TEST_CHECK(b2 == b);
    LUI_TEST_CHECK(ctx->root.first_child == c);
    LUI_TEST_CHECK(c->next_sibling == a);
    LUI_TEST_CHECK(a->next_sibling == b);
    LUI_TEST_CHECK(ctx->root.last_child == b);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
}

/* -------------------------------------------------------------------------
 * 节点分配失败
 * ---------------------------------------------------------------------- */

static void test_node_oom(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context(&t);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    /* 让下一次分配失败；begin_frame 不分配，所以这一定是节点分配。 */
    t.fail_on_alloc = t.alloc_calls + 1;

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    lui_node* node = lui_node_begin(ctx, 0x5001);
    LUI_TEST_CHECK(node == NULL);
    LUI_TEST_CHECK(ctx->root.first_child == NULL);
    LUI_TEST_CHECK(ctx->current == &ctx->root);
    lui_end_frame(ctx);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
    LUI_TEST_CHECK(t.live_bytes == 0);
}

void lui_test_node(void) {
    test_node_id();
    test_tree_basic();
    test_node_reuse();
    test_node_prune();
    test_multiple_roots();
    test_duplicate_keys();
    test_sibling_order();
    test_node_oom();
}
