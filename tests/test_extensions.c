#include "lui_test.h"

#include "lui/lui_anim.h"
#include "lui/lui_arena.h"
#include "lui/lui_context.h"
#include "lui/lui_draw_list.h"
#include "lui/lui_layout.h"
#include "lui/lui_math.h"
#include "lui/lui_motion.h"
#include "lui/lui_node.h"
#include "lui/lui_paint.h"
#include "lui/lui_style.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* -------------------------------------------------------------------------
 * 自定义布局：环形布局
 *
 * 只实现 lui_layout_iface，不碰框架内部。measure 给出直径；arrange 把子节点
 * 均匀放在圆周上。子节点矩形相对 ring 节点的局部原点，和其它布局一致。
 * ---------------------------------------------------------------------- */

typedef struct ring_params {
    float radius;
    float start_angle;
} ring_params;

static lui_vec2 ring_measure(lui_node* node, lui_vec2 available) {
    ring_params* p = (ring_params*)node->layout.data;
    LUI_UNUSED(available);
    return lui_v2(p->radius * 2.0f, p->radius * 2.0f);
}

static void ring_arrange(lui_node* node, lui_rect final_rect) {
    ring_params* p = (ring_params*)node->layout.data;
    node->rect = final_rect;
    if (!p) {
        return;
    }

    int count = 0;
    for (lui_node* child = node->first_child; child; child = child->next_sibling) {
        count += 1;
    }
    if (count == 0) {
        return;
    }

    const float tau = 6.28318530718f;
    const float cx = final_rect.w * 0.5f;
    const float cy = final_rect.h * 0.5f;

    int index = 0;
    for (lui_node* child = node->first_child; child; child = child->next_sibling) {
        lui_vec2 size = lui_layout_measure(child, lui_v2(-1.0f, -1.0f));
        float angle = p->start_angle + tau * (float)index / (float)count;
        lui_rect r = lui_rect_make(cx + cosf(angle) * p->radius - size.x * 0.5f,
                                   cy + sinf(angle) * p->radius - size.y * 0.5f,
                                   size.x, size.y);
        child->rect = r;
        lui_layout_arrange(child, r);
        index += 1;
    }
}

static const lui_layout_iface ring_layout = {"ring", ring_measure, ring_arrange};

/* -------------------------------------------------------------------------
 * 自定义样式：按节点 ID 奇偶交替背景色
 * ---------------------------------------------------------------------- */

static void zebra_resolve(lui_context* ctx, lui_node* node, uint32_t state,
                          const lui_style* parent, lui_style* out) {
    lui_style_default_iface()->resolve(ctx, node, state, parent, out);
    if ((node->id & 1u) == 0u) {
        lui_style_set_background(out, lui_color_rgba_f(0.10f, 0.12f, 0.16f, 1.0f));
    } else {
        lui_style_set_background(out, lui_color_rgba_f(0.24f, 0.26f, 0.32f, 1.0f));
    }
}

static const lui_style_iface zebra_style = {"zebra", zebra_resolve};

/* -------------------------------------------------------------------------
 * 自定义运动：前半段停在起点，后半段跳到终点
 * ---------------------------------------------------------------------- */

static void step_start(lui_motion* m, float from, float to, float duration) {
    m->from = from;
    m->to = to;
    m->duration = duration;
    m->elapsed = 0.0f;
    m->value = from;
    m->velocity = 0.0f;
    m->active = true;
}

static bool step_step(lui_motion* m, float dt, float* out) {
    m->elapsed += dt;
    if (m->elapsed < m->duration * 0.5f) {
        *out = m->from;
    } else {
        *out = m->to;
    }
    m->value = *out;
    if (m->elapsed >= m->duration) {
        m->active = false;
        return false;
    }
    return true;
}

static const lui_motion_iface step_motion = {"step", step_start, step_step};

/* -------------------------------------------------------------------------
 * 自定义控件：gauge
 *
 * 控件、负载、绘制回调全部在测试文件里；框架只看到普通节点和一个
 * LUI_DRAW_CUSTOM 命令。负载用 frame arena 分配，保证活到 end_frame。
 * ---------------------------------------------------------------------- */

#define GAUGE_CUSTOM_ID 0x47415547u /* "GAUG" */

typedef struct gauge_state {
    float value; /* 0..1 */
} gauge_state;

typedef struct gauge_payload {
    uint32_t count;
    float width;
    lui_vec2 points[2];
} gauge_payload;

static void gauge_paint(lui_node* node, lui_paint_ctx* ctx) {
    gauge_state* g = (gauge_state*)node->user;
    if (!g) {
        return;
    }
    float value = g->value < 0.0f ? 0.0f : (g->value > 1.0f ? 1.0f : g->value);

    lui_paint_rect_border(ctx, node->world_rect,
                          lui_color_rgba_f(0.08f, 0.09f, 0.12f, 1.0f), 4.0f,
                          1.0f, lui_color_rgba_f(0.25f, 0.28f, 0.36f, 1.0f));

    gauge_payload* payload = (gauge_payload*)lui_arena_alloc(
        &ctx->context->frame_arena, sizeof(*payload), LUI_ALIGNOF(gauge_payload));
    if (!payload) {
        return;
    }
    float x = node->world_rect.x + 2.0f;
    float y = node->world_rect.y + node->world_rect.h * 0.5f;
    float width = node->world_rect.w - 4.0f;
    payload->count = 2;
    payload->width = 3.0f;
    payload->points[0] = lui_v2(x, y);
    payload->points[1] = lui_v2(x + width * value, y);

    (void)lui_draw_custom(ctx->draw_list, node->world_rect, GAUGE_CUSTOM_ID,
                          payload, (uint32_t)sizeof(*payload),
                          lui_color_rgba_f(0.76f, 0.80f, 0.90f, 1.0f));
}

/* -------------------------------------------------------------------------
 * 测试辅助
 * ---------------------------------------------------------------------- */

static lui_context* make_context(const lui_style_iface* style,
                                 const lui_motion_iface* motion) {
    lui_context_desc desc;
    memset(&desc, 0, sizeof(desc));
    desc.base_clip = lui_rect_make(0.0f, 0.0f, 200.0f, 200.0f);
    desc.style = style;
    desc.motion = motion;
    return lui_context_create(&desc);
}

static void begin_frame(lui_context* ctx, float dt) {
    lui_input input;
    memset(&input, 0, sizeof(input));
    lui_begin_frame(ctx, &input, dt);
}

/* -------------------------------------------------------------------------
 * 测试
 * ---------------------------------------------------------------------- */

static void test_custom_layout_ring(void) {
    lui_context* ctx = make_context(NULL, NULL);
    LUI_TEST_CHECK(ctx != NULL);

    ring_params params;
    params.radius = 80.0f;
    params.start_angle = 0.0f;

    begin_frame(ctx, 1.0f / 60.0f);

    lui_node* ring = lui_node_begin(ctx, 0x1000u);
    LUI_TEST_CHECK(ring != NULL);
    lui_node_set_layout(ring, &ring_layout, &params);

    for (uint32_t i = 0; i < 4; ++i) {
        lui_node* child = lui_node_begin(ctx, 0x2000u + i);
        LUI_TEST_CHECK(child != NULL);
        lui_node_set_preferred_size(child, 20.0f, 20.0f);
        lui_node_end(ctx);
    }
    lui_node_end(ctx);
    lui_end_frame(ctx);

    /* root 的 overlay 把 ring 撑满 200x200；圆心 (100,100)，半径 80。 */
    LUI_TEST_CHECK(ring != NULL);
    LUI_TEST_CHECK_FLOAT(ring->rect.w, 200.0f, 0.001f);
    LUI_TEST_CHECK_FLOAT(ring->rect.h, 200.0f, 0.001f);

    lui_node* c0 = lui_node_find(ctx, 0x2000u);
    lui_node* c1 = lui_node_find(ctx, 0x2001u);
    lui_node* c2 = lui_node_find(ctx, 0x2002u);
    lui_node* c3 = lui_node_find(ctx, 0x2003u);
    LUI_TEST_CHECK(c0 && c1 && c2 && c3);

    LUI_TEST_CHECK_FLOAT(c0->rect.x, 170.0f, 0.01f);
    LUI_TEST_CHECK_FLOAT(c0->rect.y, 90.0f, 0.01f);
    LUI_TEST_CHECK_FLOAT(c1->rect.x, 90.0f, 0.01f);
    LUI_TEST_CHECK_FLOAT(c1->rect.y, 170.0f, 0.01f);
    LUI_TEST_CHECK_FLOAT(c2->rect.x, 10.0f, 0.01f);
    LUI_TEST_CHECK_FLOAT(c2->rect.y, 90.0f, 0.01f);
    LUI_TEST_CHECK_FLOAT(c3->rect.x, 90.0f, 0.01f);
    LUI_TEST_CHECK_FLOAT(c3->rect.y, 10.0f, 0.01f);

    lui_context_destroy(ctx);
}

static void test_custom_style_zebra(void) {
    lui_context* ctx = make_context(&zebra_style, NULL);
    LUI_TEST_CHECK(ctx != NULL);

    begin_frame(ctx, 1.0f / 60.0f);
    lui_node* even = lui_node_begin(ctx, 2u);
    LUI_TEST_CHECK(even != NULL);
    lui_node_end(ctx);
    lui_node* odd = lui_node_begin(ctx, 3u);
    LUI_TEST_CHECK(odd != NULL);
    lui_node_end(ctx);
    lui_end_frame(ctx);

    LUI_TEST_CHECK_FLOAT(even->style.background.r, 0.10f, 0.001f);
    LUI_TEST_CHECK_FLOAT(odd->style.background.r, 0.24f, 0.001f);
    LUI_TEST_CHECK(even->style.background.r != odd->style.background.r);

    lui_context_destroy(ctx);
}

static void test_custom_motion_step(void) {
    lui_motion m;
    step_motion.start(&m, 0.0f, 100.0f, 1.0f);
    float v = 0.0f;
    LUI_TEST_CHECK(step_motion.step(&m, 0.25f, &v));
    LUI_TEST_CHECK_FLOAT(v, 0.0f, 0.001f);
    LUI_TEST_CHECK(step_motion.step(&m, 0.25f, &v));
    LUI_TEST_CHECK_FLOAT(v, 100.0f, 0.001f);
    LUI_TEST_CHECK(!step_motion.step(&m, 0.5f, &v));
    LUI_TEST_CHECK_FLOAT(v, 100.0f, 0.001f);

    /* 通过 context 默认 motion 安装，再让动画通道驱动 world_rect。 */
    lui_context* ctx = make_context(NULL, &step_motion);
    LUI_TEST_CHECK(ctx != NULL);

    lui_animate_params ap;
    memset(&ap, 0, sizeof(ap));
    ap.duration = 1.0f;

    begin_frame(ctx, 0.25f);
    lui_node* node = lui_node_begin(ctx, 0x4000u);
    LUI_TEST_CHECK(node != NULL);
    LUI_TEST_CHECK(lui_animate(ctx, node, LUI_CHANNEL_X, 100.0f, &ap));
    lui_node_end(ctx);
    lui_end_frame(ctx);
    LUI_TEST_CHECK_FLOAT(node->world_rect.x, 0.0f, 0.01f);

    begin_frame(ctx, 0.25f);
    node = lui_node_begin(ctx, 0x4000u);
    lui_node_end(ctx);
    lui_end_frame(ctx);
    LUI_TEST_CHECK_FLOAT(node->world_rect.x, 0.0f, 0.01f);

    begin_frame(ctx, 0.25f);
    node = lui_node_begin(ctx, 0x4000u);
    lui_node_end(ctx);
    lui_end_frame(ctx);
    LUI_TEST_CHECK_FLOAT(node->world_rect.x, 100.0f, 0.01f);

    lui_context_destroy(ctx);
}

static void test_custom_widget_gauge(void) {
    lui_context* ctx = make_context(NULL, NULL);
    LUI_TEST_CHECK(ctx != NULL);

    gauge_state gauge;
    gauge.value = 0.5f;

    begin_frame(ctx, 1.0f / 60.0f);
    lui_node* node = lui_node_begin(ctx, 0x3000u);
    LUI_TEST_CHECK(node != NULL);
    node->user = &gauge;
    node->paint = gauge_paint;
    lui_node_set_preferred_size(node, 120.0f, 24.0f);
    lui_node_end(ctx);
    lui_end_frame(ctx);

    LUI_TEST_CHECK(ctx->draw_list.count == 2);
    LUI_TEST_CHECK(ctx->draw_list.cmds[0].kind == LUI_DRAW_RECT);

    lui_draw_cmd* cmd = &ctx->draw_list.cmds[1];
    LUI_TEST_CHECK(cmd->kind == LUI_DRAW_CUSTOM);
    LUI_TEST_CHECK(cmd->custom_id == GAUGE_CUSTOM_ID);
    LUI_TEST_CHECK(cmd->data != NULL);
    LUI_TEST_CHECK(cmd->count == sizeof(gauge_payload));

    gauge_payload* payload = (gauge_payload*)cmd->data;
    LUI_TEST_CHECK(payload->count == 2);
    LUI_TEST_CHECK_FLOAT(payload->points[0].x, node->world_rect.x + 2.0f, 0.01f);
    LUI_TEST_CHECK_FLOAT(payload->points[1].x,
                         node->world_rect.x + 2.0f +
                             (node->world_rect.w - 4.0f) * gauge.value,
                         0.01f);
    LUI_TEST_CHECK_FLOAT(payload->points[0].y, node->world_rect.y + 100.0f,
                         0.01f);

    lui_context_destroy(ctx);
}

void lui_test_extensions(void) {
    test_custom_layout_ring();
    test_custom_style_zebra();
    test_custom_motion_step();
    test_custom_widget_gauge();
}
