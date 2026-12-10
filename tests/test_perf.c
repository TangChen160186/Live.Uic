#include "lui_test.h"

#include "lui/lui_context.h"
#include "lui/lui_debug.h"
#include "lui/lui_draw_list.h"
#include "lui/lui_layout.h"
#include "lui/lui_node.h"
#include "lui/lui_widgets.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct test_allocator {
    int alloc_calls;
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
    void* next = realloc(ptr, new_size);
    if (!next) {
        return NULL;
    }
    t->live_bytes = t->live_bytes - old_size + new_size;
    return next;
}

static lui_context* make_context_ex(test_allocator* t, uint32_t draw_capacity,
                                    uint32_t pool_block_size) {
    lui_allocator allocator;
    allocator.user = t;
    allocator.alloc = test_allocator_alloc;
    allocator.resize = test_allocator_resize;
    allocator.free = test_allocator_free;

    lui_context_desc desc;
    memset(&desc, 0, sizeof(desc));
    desc.allocator = &allocator;
    desc.base_clip = lui_rect_make(0.0f, 0.0f, 800.0f, 600.0f);
    desc.draw_capacity = draw_capacity;
    desc.node_pool_block_size = pool_block_size;
    return lui_context_create(&desc);
}

static void make_flat(lui_context* ctx, int count, uint32_t base) {
    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    for (int i = 0; i < count; ++i) {
        lui_node* node = lui_node_begin(ctx, base + (uint32_t)i);
        if (!node) {
            return;
        }
        lui_node_end(ctx);
    }
    lui_end_frame(ctx);
}

/* -------------------------------------------------------------------------
 * 节点池：同样 1000 个节点，池化后分配次数应远小于逐节点分配
 * ---------------------------------------------------------------------- */

static void test_perf_node_pool(void) {
    {
        test_allocator t;
        memset(&t, 0, sizeof(t));
        lui_context* ctx = make_context_ex(&t, 0, 0);
        LUI_TEST_CHECK(ctx != NULL);
        if (!ctx) {
            return;
        }

        int before = t.alloc_calls;
        make_flat(ctx, 1000, 0x100000u);
        int delta = t.alloc_calls - before;
        LUI_TEST_CHECK(delta > 900);
        printf("[perf] 1000 nodes, no pool: %d alloc calls\n", delta);

        lui_debug_stats stats;
        lui_debug_collect(ctx, &stats);
        LUI_TEST_CHECK(stats.node_count == 1000u);

        lui_context_destroy(ctx);
        LUI_TEST_CHECK(t.live_allocs == 0);
        LUI_TEST_CHECK(t.live_bytes == 0);
    }

    {
        test_allocator t;
        memset(&t, 0, sizeof(t));
        lui_context* ctx = make_context_ex(&t, 0, 128);
        LUI_TEST_CHECK(ctx != NULL);
        if (!ctx) {
            return;
        }

        int before = t.alloc_calls;
        make_flat(ctx, 1000, 0x200000u);
        int delta = t.alloc_calls - before;
        LUI_TEST_CHECK(delta > 0);
        LUI_TEST_CHECK(delta < 30);
        printf("[perf] 1000 nodes, pool block 128: %d alloc calls\n", delta);

        lui_context_destroy(ctx);
        LUI_TEST_CHECK(t.live_allocs == 0);
        LUI_TEST_CHECK(t.live_bytes == 0);
    }
}

/* -------------------------------------------------------------------------
 * 布局测量缓存：同一帧里同 available 的第二次 measure 不再调用 iface
 * ---------------------------------------------------------------------- */

typedef struct measure_counter {
    int measures;
} measure_counter;

static lui_vec2 count_measure(lui_node* node, lui_vec2 available) {
    LUI_UNUSED(available);
    measure_counter* counter = (measure_counter*)node->layout.data;
    counter->measures += 1;
    return lui_v2(10.0f, 10.0f);
}

static void count_arrange(lui_node* node, lui_rect final_rect) {
    node->rect = final_rect;
}

static const lui_layout_iface count_iface = {"count-measure", count_measure,
                                             count_arrange};

static void probe_arrange(lui_node* node, lui_rect final_rect) {
    node->rect = final_rect;
    for (lui_node* child = node->first_child; child;
         child = child->next_sibling) {
        /* 连续两次同样 available：第二次应该命中缓存。 */
        (void)lui_layout_measure(child, lui_v2(20.0f, 20.0f));
        (void)lui_layout_measure(child, lui_v2(20.0f, 20.0f));
        lui_layout_arrange(child, lui_rect_make(0.0f, 0.0f, 10.0f, 10.0f));
    }
}

static lui_vec2 probe_measure(lui_node* node, lui_vec2 available) {
    LUI_UNUSED(node);
    LUI_UNUSED(available);
    return lui_v2(10.0f, 10.0f);
}

static const lui_layout_iface probe_iface = {"probe", probe_measure,
                                             probe_arrange};

static void test_perf_measure_cache(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context_ex(&t, 0, 0);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    measure_counter counter;
    counter.measures = 0;

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    lui_node* parent = lui_node_begin(ctx, 0x300001u);
    LUI_TEST_CHECK(parent != NULL);
    lui_node_set_layout(parent, &probe_iface, NULL);

    lui_node* child = lui_node_begin(ctx, 0x300002u);
    LUI_TEST_CHECK(child != NULL);
    lui_node_set_layout(child, &count_iface, &counter);
    LUI_TEST_CHECK(counter.measures == 0);
    lui_node_end(ctx);
    lui_node_end(ctx);
    lui_end_frame(ctx);

    /* 第一次真正计算，第二次命中缓存。 */
    LUI_TEST_CHECK(counter.measures == 1);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
}

/* -------------------------------------------------------------------------
 * draw list 预留与调试统计/覆盖层
 * ---------------------------------------------------------------------- */

static void test_perf_draw_reserve(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context_ex(&t, 1024, 0);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    LUI_TEST_CHECK(ctx->draw_list.capacity >= 1024u);
    LUI_TEST_CHECK(lui_context_reserve_draw_list(ctx, 4096));
    LUI_TEST_CHECK(ctx->draw_list.capacity >= 4096u);

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    int before = t.alloc_calls;
    for (int i = 0; i < 1000; ++i) {
        LUI_TEST_CHECK(lui_draw_rect(
            &ctx->draw_list,
            lui_rect_make((float)(i % 100) * 5.0f, (float)(i / 100) * 5.0f,
                          4.0f, 4.0f),
            lui_color_white()));
    }
    lui_end_frame(ctx);

    LUI_TEST_CHECK(ctx->draw_list.count == 1000u);
    LUI_TEST_CHECK(t.alloc_calls == before);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
}

static void test_perf_debug(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context_ex(&t, 0, 0);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    lui_node* panel = lui_panel_begin(ctx, "panel");
    LUI_TEST_CHECK(panel != NULL);
    lui_label(ctx, "one", "one");
    lui_node* hidden = lui_node_begin(ctx, 0x400003u);
    LUI_TEST_CHECK(hidden != NULL);
    lui_node_set_preferred_size(hidden, 10.0f, 10.0f);
    hidden->flags |= LUI_NODE_FLAG_HIDDEN;
    lui_node_end(ctx);
    lui_node_end(ctx);
    lui_end_frame(ctx);

    lui_debug_stats stats;
    lui_debug_collect(ctx, &stats);
    LUI_TEST_CHECK(stats.node_count == 3u);
    LUI_TEST_CHECK(stats.visible_nodes == 2u);
    LUI_TEST_CHECK(stats.draw_commands == 2u); /* panel RECT + label TEXT */
    LUI_TEST_CHECK(stats.frame_index == 1u);
    LUI_TEST_CHECK(stats.frame_arena_used > 0u);

    lui_debug_draw_rects(ctx, lui_color_white());
    lui_debug_collect(ctx, &stats);
    LUI_TEST_CHECK(stats.draw_commands == 4u);
    LUI_TEST_CHECK(ctx->draw_list.cmds[3].border_width > 0.0f);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
}

/* -------------------------------------------------------------------------
 * 1 万节点压力：3 帧交替 ID，强制每帧重建/剪枝 1 万个节点
 * ---------------------------------------------------------------------- */

static void test_perf_10000_nodes(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context_ex(&t, 0, 256);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    clock_t begin = clock();
    for (int frame = 0; frame < 3; ++frame) {
        uint32_t base = (frame & 1) ? 0x620000u : 0x600000u;
        lui_stack_params params[100];
        for (int g = 0; g < 100; ++g) {
            params[g] = lui_stack_params_default();
            params[g].gap = 2.0f;
        }

        lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
        for (int g = 0; g < 100; ++g) {
            lui_node* group = lui_node_begin(ctx, base + (uint32_t)g);
            LUI_TEST_CHECK(group != NULL);
            if (!group) {
                return;
            }
            lui_node_set_layout(group, &lui_layout_stack_iface, &params[g]);

            for (int i = 0; i < 100; ++i) {
                lui_node* node = lui_node_begin(
                    ctx, base + 0x10000u + (uint32_t)(g * 100 + i));
                LUI_TEST_CHECK(node != NULL);
                if (!node) {
                    return;
                }
                lui_node_set_preferred_size(node, 4.0f, 4.0f);
                lui_node_end(ctx);
            }
            lui_node_end(ctx);
        }
        lui_end_frame(ctx);
    }
    double elapsed = (double)(clock() - begin) / (double)CLOCKS_PER_SEC;

    lui_debug_stats stats;
    lui_debug_collect(ctx, &stats);
    LUI_TEST_CHECK(stats.node_count == 10100u);
    LUI_TEST_CHECK(stats.frame_index == 3u);
    LUI_TEST_CHECK(elapsed < 5.0);
    printf("[perf] 10000 nodes x 3 frames: %.2f ms total, %.2f ms/frame\n",
           elapsed * 1000.0, elapsed * 1000.0 / 3.0);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
    LUI_TEST_CHECK(t.live_bytes == 0);
}

/* -------------------------------------------------------------------------
 * 深层嵌套与频繁增删
 * ---------------------------------------------------------------------- */

static void test_perf_deep_nesting(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context_ex(&t, 0, 64);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    for (int i = 0; i < 200; ++i) {
        lui_node* node = lui_node_begin(ctx, 0x700000u + (uint32_t)i);
        LUI_TEST_CHECK(node != NULL);
        if (!node) {
            return;
        }
    }
    for (int i = 0; i < 200; ++i) {
        lui_node_end(ctx);
    }
    lui_end_frame(ctx);

    lui_debug_stats stats;
    lui_debug_collect(ctx, &stats);
    LUI_TEST_CHECK(stats.node_count == 200u);

    /* 下一帧只声明最外层两层，其余 198 个节点应被剪枝。 */
    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);
    LUI_TEST_CHECK(lui_node_begin(ctx, 0x700000u) != NULL);
    LUI_TEST_CHECK(lui_node_begin(ctx, 0x700001u) != NULL);
    lui_node_end(ctx);
    lui_node_end(ctx);
    lui_end_frame(ctx);

    lui_debug_collect(ctx, &stats);
    LUI_TEST_CHECK(stats.node_count == 2u);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
}

static void test_perf_churn(void) {
    test_allocator t;
    memset(&t, 0, sizeof(t));
    lui_context* ctx = make_context_ex(&t, 0, 128);
    LUI_TEST_CHECK(ctx != NULL);
    if (!ctx) {
        return;
    }

    make_flat(ctx, 500, 0x800000u);
    make_flat(ctx, 500, 0x810000u);
    int after_second = t.alloc_calls;

    /* 第三帧重建第一组 ID；节点从 free_list 复用，不应再申请 block。 */
    make_flat(ctx, 500, 0x800000u);
    LUI_TEST_CHECK(t.alloc_calls == after_second);
    printf("[perf] churn 500 nodes: alloc calls stable at %d\n", after_second);

    lui_debug_stats stats;
    lui_debug_collect(ctx, &stats);
    LUI_TEST_CHECK(stats.node_count == 500u);

    lui_context_destroy(ctx);
    LUI_TEST_CHECK(t.live_allocs == 0);
}

void lui_test_perf(void) {
    test_perf_node_pool();
    test_perf_measure_cache();
    test_perf_draw_reserve();
    test_perf_debug();
    test_perf_10000_nodes();
    test_perf_deep_nesting();
    test_perf_churn();
}
