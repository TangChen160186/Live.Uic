#include "lui/lui_widgets.h"

#include "lui/lui_arena.h"
#include "lui/lui_font.h"
#include "lui/lui_paint.h"
#include "lui/lui_style.h"
#include "lui/lui_text.h"
#include "lui/lui_utf8.h"

#include <string.h>

/* 控件的默认外观；实例可以在声明后覆盖个别字段。 */
static const lui_color PANEL_BG = {0.09f, 0.10f, 0.13f, 1.0f};
static const lui_color PANEL_BORDER = {0.21f, 0.23f, 0.29f, 1.0f};
static const lui_color LABEL_COLOR = {0.60f, 0.64f, 0.72f, 0.40f};

static const lui_color BUTTON_BG = {0.14f, 0.16f, 0.22f, 1.0f};
static const lui_color BUTTON_BORDER = {0.28f, 0.32f, 0.42f, 1.0f};
static const lui_color BUTTON_TEXT = {0.90f, 0.92f, 0.96f, 1.0f};

static const lui_color CHECK_BG = {0.08f, 0.09f, 0.12f, 1.0f};
static const lui_color CHECK_BORDER = {0.30f, 0.34f, 0.44f, 1.0f};
static const lui_color CHECK_MARK = {0.48f, 0.78f, 0.58f, 1.0f};

static const lui_color SLIDER_TRACK = {0.11f, 0.13f, 0.17f, 1.0f};
static const lui_color SLIDER_FILL = {0.38f, 0.60f, 0.90f, 1.0f};
static const lui_color SLIDER_KNOB = {0.88f, 0.90f, 0.95f, 1.0f};

static const lui_color INPUT_BG = {0.07f, 0.08f, 0.11f, 1.0f};
static const lui_color INPUT_BORDER = {0.24f, 0.27f, 0.35f, 1.0f};
static const lui_color INPUT_TEXT = {0.90f, 0.92f, 0.96f, 1.0f};

static const lui_color SCROLL_BG = {0.06f, 0.07f, 0.09f, 0.85f};
static const lui_color SCROLL_BORDER = {0.18f, 0.20f, 0.26f, 1.0f};

/* -------------------------------------------------------------------------
 * 交互小工具
 * ---------------------------------------------------------------------- */

static bool widget_hot(const lui_context* ctx, const lui_node* node) {
    return ctx && node && ctx->hot_id == node->id;
}

static bool widget_active(const lui_context* ctx, const lui_node* node) {
    return ctx && node && ctx->active_id == node->id &&
           (ctx->input.mouse_down & LUI_MOUSE_LEFT) != 0u;
}

/* 按下时捕获鼠标并取得焦点；在控件声明阶段调用。 */
static void widget_press(lui_context* ctx, lui_node* node) {
    if (!widget_hot(ctx, node)) {
        return;
    }
    if ((ctx->input.mouse_pressed & LUI_MOUSE_LEFT) == 0u) {
        return;
    }
    ctx->active_id = node->id;
    ctx->focus_id = node->id;
}

/* 松开时结算点击；只有松开点仍在控件上、且捕获的是自己才算。 */
static bool widget_release(lui_context* ctx, lui_node* node) {
    if (!ctx || !node || ctx->active_id != node->id) {
        return false;
    }
    if ((ctx->input.mouse_released & LUI_MOUSE_LEFT) == 0u) {
        return false;
    }

    bool clicked = widget_hot(ctx, node);
    ctx->active_id = LUI_ID_NONE;
    return clicked;
}

static uint32_t widget_state(const lui_context* ctx, const lui_node* node) {
    uint32_t state = LUI_STATE_NORMAL;
    if (widget_hot(ctx, node)) {
        state |= LUI_STATE_HOVERED;
    }
    if (widget_active(ctx, node)) {
        state |= LUI_STATE_PRESSED;
    }
    if (ctx && node && ctx->focus_id == node->id) {
        state |= LUI_STATE_FOCUSED;
    }
    return state;
}

/* 控件开始声明时丢弃上一个控件的跨帧状态，避免复用节点时泄漏。 */
static void widget_reset_user(lui_context* ctx, lui_node* node) {
    if (!node) {
        return;
    }
    if (node->user_destroy) {
        lui_node_clear_user(ctx, node);
    } else {
        node->user = NULL;
    }
}

static bool key_pressed(const lui_context* ctx, uint32_t key) {
    if (!ctx || key >= LUI_KEY_COUNT) {
        return false;
    }
    return (ctx->input.keys_pressed[key >> 5] &
            (1u << (key & 31u))) != 0u;
}

static float clampf(float v, float lo, float hi) {
    if (v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

static const char* text_or_empty(const char* text) {
    return text ? text : "";
}

static lui_font_id style_font(const lui_style* style) {
    return (style && style->font != LUI_FONT_NONE) ? style->font
                                                   : LUI_FONT_DEBUG;
}

/* -------------------------------------------------------------------------
 * panel / label
 * ---------------------------------------------------------------------- */

static void panel_paint(lui_node* node, lui_paint_ctx* ctx) {
    lui_rect rect = node->world_rect;
    if (rect.w <= 0.0f || rect.h <= 0.0f) {
        return;
    }

    const lui_style* style = &node->style;
    lui_paint_rect_border(ctx, rect, style->background, style->radius,
                          style->border_width, style->border_color);
}

static void label_paint(lui_node* node, lui_paint_ctx* ctx) {
    lui_rect rect = node->world_rect;
    if (rect.w <= 0.0f || rect.h <= 0.0f) {
        return;
    }

    const char* text = (const char*)node->user;
    if (!text || !text[0]) {
        return;
    }

    const lui_style* style = &node->style;
    lui_paint_text(ctx, rect, style->color, style_font(style), text,
                   LUI_TEXT_ALIGN_LEFT);
}

lui_node* lui_panel_begin(lui_context* ctx, const char* key) {
    lui_node* node = lui_node_begin_str(ctx, key);
    if (!node) {
        return NULL;
    }

    widget_reset_user(ctx, node);
    node->paint = panel_paint;
    /* 容器默认纵向排列；需要 padding/gap 时调用者覆盖 layout.data。 */
    lui_node_set_layout(node, &lui_layout_stack_iface, NULL);

    /* 每帧重新安装默认外观；调用者可在 panel_begin 之后覆盖单个字段。 */
    lui_style* style = &node->style_override;
    lui_style_set_background(style, PANEL_BG);
    lui_style_set_border(style, PANEL_BORDER, 1.0f);
    lui_style_set_radius(style, 4.0f);
    return node;
}

void lui_panel_end(lui_context* ctx) { lui_node_end(ctx); }

lui_node* lui_clip_begin(lui_context* ctx, const char* key) {
    lui_node* node = lui_node_begin_str(ctx, key);
    if (!node) {
        return NULL;
    }

    widget_reset_user(ctx, node);
    node->paint = NULL;
    node->flags |= LUI_NODE_FLAG_CLIP;
    /* 没有背景的容器；默认纵向 stack，调用者可以换成别的布局。 */
    lui_node_set_layout(node, &lui_layout_stack_iface, NULL);
    return node;
}

void lui_clip_end(lui_context* ctx) { lui_node_end(ctx); }

lui_node* lui_label(lui_context* ctx, const char* key, const char* text) {
    lui_node* node = lui_node_begin_str(ctx, key);
    if (!node) {
        return NULL;
    }

    widget_reset_user(ctx, node);
    text = text_or_empty(text);
    lui_vec2 size = lui_text_measure(ctx, LUI_FONT_DEBUG, text);
    float width = size.x;
    float height = size.y;
    if (width < 8.0f) {
        width = 8.0f;
    }
    if (height <= 0.0f) {
        height = 16.0f;
    }

    lui_node_set_preferred_size(node, width, height);
    node->user = (void*)text;
    node->paint = label_paint;

    lui_style* style = &node->style_override;
    lui_style_set_color(style, LABEL_COLOR);
    lui_style_set_radius(style, 2.0f);

    lui_node_end(ctx);
    return node;
}

/* -------------------------------------------------------------------------
 * button
 * ---------------------------------------------------------------------- */

static void button_paint(lui_node* node, lui_paint_ctx* ctx) {
    lui_rect rect = node->world_rect;
    if (rect.w <= 0.0f || rect.h <= 0.0f) {
        return;
    }

    const lui_style* style = &node->style;
    lui_paint_rect_border(ctx, rect, style->background, style->radius,
                          style->border_width, style->border_color);

    const char* text = (const char*)node->user;
    if (!text || !text[0]) {
        return;
    }

    lui_vec2 size = lui_text_measure(ctx->context, style_font(style), text);
    lui_rect text_rect =
        lui_rect_make(rect.x, rect.y + (rect.h - size.y) * 0.5f, rect.w,
                      size.y);
    lui_paint_text(ctx, text_rect, style->color, style_font(style), text,
                   LUI_TEXT_ALIGN_CENTER);
}

bool lui_button(lui_context* ctx, const char* key, const char* label) {
    lui_node* node = lui_node_begin_str(ctx, key);
    if (!node) {
        return false;
    }

    widget_reset_user(ctx, node);
    node->flags |= LUI_NODE_FLAG_INTERACTIVE | LUI_NODE_FLAG_FOCUSABLE;
    node->paint = button_paint;
    lui_node_set_layout(node, &lui_layout_none_iface, NULL);

    const char* text = text_or_empty(label);
    node->user = (void*)text;

    lui_vec2 size = lui_text_measure(ctx, LUI_FONT_DEBUG, text);
    float width = size.x + 24.0f;
    float height = size.y + 10.0f;
    if (width < 64.0f) {
        width = 64.0f;
    }
    if (height < 28.0f) {
        height = 28.0f;
    }
    lui_node_set_preferred_size(node, width, height);

    lui_style* style = &node->style_override;
    lui_style_set_background(style, BUTTON_BG);
    lui_style_set_color(style, BUTTON_TEXT);
    lui_style_set_border(style, BUTTON_BORDER, 1.0f);
    lui_style_set_radius(style, 4.0f);

    widget_press(ctx, node);
    bool clicked = widget_release(ctx, node);
    if (ctx->focus_id == node->id &&
        (key_pressed(ctx, LUI_KEY_ENTER) || key_pressed(ctx, LUI_KEY_SPACE))) {
        clicked = true;
    }
    node->state = widget_state(ctx, node);

    lui_node_end(ctx);
    return clicked;
}

/* -------------------------------------------------------------------------
 * checkbox
 * ---------------------------------------------------------------------- */

typedef struct checkbox_view {
    const char* text;
    bool checked;
} checkbox_view;

static void checkbox_paint(lui_node* node, lui_paint_ctx* ctx) {
    lui_rect rect = node->world_rect;
    if (rect.w <= 0.0f || rect.h <= 0.0f) {
        return;
    }

    const checkbox_view* view = (const checkbox_view*)node->user;
    if (!view) {
        return;
    }

    const lui_style* style = &node->style;
    const float box_size = 16.0f;
    lui_rect box = lui_rect_make(rect.x, rect.y + (rect.h - box_size) * 0.5f,
                                 box_size, box_size);
    lui_paint_rect_border(ctx, box, style->background, style->radius,
                          style->border_width, style->border_color);

    if (view->checked) {
        lui_rect mark =
            lui_rect_make(box.x + 4.0f, box.y + 4.0f, box_size - 8.0f,
                          box_size - 8.0f);
        lui_paint_rect(ctx, mark, CHECK_MARK, 1.0f);
    }

    if (view->text && view->text[0]) {
        lui_vec2 size =
            lui_text_measure(ctx->context, style_font(style), view->text);
        lui_rect text_rect =
            lui_rect_make(box.x + box_size + 8.0f,
                          rect.y + (rect.h - size.y) * 0.5f, rect.w, size.y);
        lui_paint_text(ctx, text_rect, style->color, style_font(style),
                       view->text, LUI_TEXT_ALIGN_LEFT);
    }
}

bool lui_checkbox(lui_context* ctx, const char* key, const char* label,
                  bool* value) {
    lui_node* node = lui_node_begin_str(ctx, key);
    if (!node) {
        return false;
    }

    widget_reset_user(ctx, node);
    node->flags |= LUI_NODE_FLAG_INTERACTIVE | LUI_NODE_FLAG_FOCUSABLE;
    node->paint = checkbox_paint;
    lui_node_set_layout(node, &lui_layout_none_iface, NULL);

    const char* text = text_or_empty(label);
    lui_vec2 text_size = lui_text_measure(ctx, LUI_FONT_DEBUG, text);
    float width = 24.0f + text_size.x;
    float height = text_size.y > 20.0f ? text_size.y : 20.0f;
    lui_node_set_preferred_size(node, width, height);

    lui_style* style = &node->style_override;
    lui_style_set_background(style, CHECK_BG);
    lui_style_set_color(style, BUTTON_TEXT);
    lui_style_set_border(style, CHECK_BORDER, 1.0f);
    lui_style_set_radius(style, 3.0f);

    widget_press(ctx, node);
    bool clicked = widget_release(ctx, node);
    if (ctx->focus_id == node->id &&
        (key_pressed(ctx, LUI_KEY_ENTER) || key_pressed(ctx, LUI_KEY_SPACE))) {
        clicked = true;
    }
    node->state = widget_state(ctx, node);

    bool checked = value ? *value : false;
    if (clicked && value) {
        *value = !*value;
        checked = *value;
    }

    checkbox_view* view =
        LUI_ARENA_NEW(&ctx->frame_arena, checkbox_view);
    if (view) {
        view->text = text;
        view->checked = checked;
    }
    node->user = view;
    node->user_destroy = NULL;

    lui_node_end(ctx);
    return clicked;
}

/* -------------------------------------------------------------------------
 * slider
 * ---------------------------------------------------------------------- */

typedef struct slider_view {
    float value;
    float min;
    float max;
} slider_view;

static lui_rect slider_track(lui_rect rect) {
    float width = rect.w - 16.0f;
    if (width < 1.0f) {
        width = 1.0f;
    }
    return lui_rect_make(rect.x + 8.0f, rect.y + rect.h * 0.5f - 2.0f,
                         width, 4.0f);
}

static void slider_paint(lui_node* node, lui_paint_ctx* ctx) {
    lui_rect rect = node->world_rect;
    if (rect.w <= 0.0f || rect.h <= 0.0f) {
        return;
    }

    const slider_view* view = (const slider_view*)node->user;
    if (!view) {
        return;
    }

    const lui_style* style = &node->style;
    lui_rect track = slider_track(rect);
    float range = view->max - view->min;
    float t = range > 0.0f ? (view->value - view->min) / range : 0.0f;
    t = clampf(t, 0.0f, 1.0f);

    lui_paint_rect(ctx, track, style->background, 2.0f);

    lui_rect fill = track;
    fill.w = track.w * t;
    if (fill.w > 0.0f) {
        lui_paint_rect(ctx, fill, style->border_color, 2.0f);
    }

    float knob_size = 12.0f;
    float knob_x = track.x + track.w * t - knob_size * 0.5f;
    lui_rect knob = lui_rect_make(knob_x, rect.y + (rect.h - knob_size) * 0.5f,
                                  knob_size, knob_size);
    lui_paint_rect_border(ctx, knob, style->color, knob_size * 0.5f, 1.0f,
                          style->border_color);
}

bool lui_slider(lui_context* ctx, const char* key, float* value, float min,
                float max) {
    lui_node* node = lui_node_begin_str(ctx, key);
    if (!node) {
        return false;
    }

    widget_reset_user(ctx, node);
    node->flags |= LUI_NODE_FLAG_INTERACTIVE | LUI_NODE_FLAG_FOCUSABLE;
    node->paint = slider_paint;
    lui_node_set_layout(node, &lui_layout_none_iface, NULL);
    lui_node_set_preferred_size(node, 180.0f, 24.0f);

    if (min > max) {
        float tmp = min;
        min = max;
        max = tmp;
    }

    lui_style* style = &node->style_override;
    lui_style_set_background(style, SLIDER_TRACK);
    lui_style_set_color(style, SLIDER_KNOB);
    lui_style_set_border_color(style, SLIDER_FILL);
    lui_style_set_radius(style, 2.0f);

    widget_press(ctx, node);
    bool changed = false;

    if (value) {
        float current = clampf(*value, min, max);

        if (widget_active(ctx, node)) {
            lui_rect track = slider_track(node->world_rect);
            float t = clampf((ctx->input.mouse_pos.x - track.x) / track.w,
                             0.0f, 1.0f);
            float next = min + (max - min) * t;
            if (next != current) {
                current = next;
                changed = true;
            }
        }

        if (ctx->focus_id == node->id && max > min) {
            float step = (max - min) / 100.0f;
            if (step <= 0.0f) {
                step = 0.01f;
            }
            if (key_pressed(ctx, LUI_KEY_LEFT) ||
                key_pressed(ctx, LUI_KEY_DOWN)) {
                current = clampf(current - step, min, max);
                changed = true;
            }
            if (key_pressed(ctx, LUI_KEY_RIGHT) ||
                key_pressed(ctx, LUI_KEY_UP)) {
                current = clampf(current + step, min, max);
                changed = true;
            }
            if (key_pressed(ctx, LUI_KEY_HOME)) {
                current = min;
                changed = true;
            }
            if (key_pressed(ctx, LUI_KEY_END)) {
                current = max;
                changed = true;
            }
        }

        if (changed) {
            *value = current;
        }
    }

    if (widget_release(ctx, node)) {
        /* 点击已经体现在上面的值更新里；这里只清理捕获。 */
    }
    node->state = widget_state(ctx, node);

    slider_view* view = LUI_ARENA_NEW(&ctx->frame_arena, slider_view);
    if (view) {
        view->value = value ? clampf(*value, min, max) : min;
        view->min = min;
        view->max = max;
    }
    node->user = view;
    node->user_destroy = NULL;

    lui_node_end(ctx);
    return changed;
}

/* -------------------------------------------------------------------------
 * text_input
 * ---------------------------------------------------------------------- */

static size_t clamp_cursor(const char* text, size_t cursor) {
    size_t length = strlen(text);
    if (cursor > length) {
        cursor = length;
    }
    while (cursor > 0 &&
           ((unsigned char)text[cursor] & 0xC0u) == 0x80u) {
        --cursor;
    }
    return cursor;
}

static size_t cursor_prev(const char* text, size_t cursor) {
    if (cursor == 0) {
        return 0;
    }
    --cursor;
    while (cursor > 0 &&
           ((unsigned char)text[cursor] & 0xC0u) == 0x80u) {
        --cursor;
    }
    return cursor;
}

static size_t cursor_next(const char* text, size_t cursor) {
    size_t length = strlen(text);
    if (cursor >= length) {
        return length;
    }
    ++cursor;
    while (cursor < length &&
           ((unsigned char)text[cursor] & 0xC0u) == 0x80u) {
        ++cursor;
    }
    return cursor;
}

static bool text_insert(lui_context* ctx, char* buffer, size_t capacity,
                        size_t* cursor, const char* text) {
    if (!text || !text[0]) {
        return false;
    }

    bool changed = false;
    const char* p = text;
    while (*p) {
        uint32_t cp = 0;
        uint32_t bytes = lui_utf8_decode(p, &cp);
        if (bytes == 0) {
            ++p;
            continue;
        }
        p += bytes;

        if (cp < 0x20u || cp == 0x7Fu) {
            continue;
        }

        char encoded[4];
        uint32_t encoded_len = lui_utf8_encode(cp, encoded);
        if (encoded_len == 0) {
            continue;
        }

        size_t length = strlen(buffer);
        if (length + encoded_len + 1 > capacity) {
            continue;
        }

        memmove(buffer + *cursor + encoded_len, buffer + *cursor,
                length - *cursor + 1);
        memcpy(buffer + *cursor, encoded, encoded_len);
        *cursor += encoded_len;
        changed = true;
    }
    LUI_UNUSED(ctx);
    return changed;
}

static bool text_edit(lui_context* ctx, char* buffer, size_t capacity) {
    size_t* cursor = &ctx->text_cursor;
    *cursor = clamp_cursor(buffer, *cursor);
    size_t length = strlen(buffer);
    bool changed = false;

    if (key_pressed(ctx, LUI_KEY_BACKSPACE) && *cursor > 0) {
        size_t prev = cursor_prev(buffer, *cursor);
        memmove(buffer + prev, buffer + *cursor, length - *cursor + 1);
        *cursor = prev;
        changed = true;
    }
    if (key_pressed(ctx, LUI_KEY_DELETE) && *cursor < length) {
        size_t next = cursor_next(buffer, *cursor);
        memmove(buffer + *cursor, buffer + next, length - next + 1);
        changed = true;
    }
    if (key_pressed(ctx, LUI_KEY_LEFT)) {
        *cursor = cursor_prev(buffer, *cursor);
    }
    if (key_pressed(ctx, LUI_KEY_RIGHT)) {
        *cursor = cursor_next(buffer, *cursor);
    }
    if (key_pressed(ctx, LUI_KEY_HOME)) {
        *cursor = 0;
    }
    if (key_pressed(ctx, LUI_KEY_END)) {
        *cursor = strlen(buffer);
    }

    if (text_insert(ctx, buffer, capacity, cursor, ctx->input.text_utf8)) {
        changed = true;
    }
    return changed;
}

static void text_input_paint(lui_node* node, lui_paint_ctx* ctx) {
    lui_rect rect = node->world_rect;
    if (rect.w <= 0.0f || rect.h <= 0.0f) {
        return;
    }

    const char* text = (const char*)node->user;
    if (!text) {
        return;
    }

    const lui_style* style = &node->style;
    lui_paint_rect_border(ctx, rect, style->background, style->radius,
                          style->border_width, style->border_color);

    lui_font_id font = style_font(style);
    lui_vec2 size = lui_text_measure(ctx->context, font, text);
    float pad = 8.0f;
    float text_y = rect.y + (rect.h - size.y) * 0.5f;
    lui_rect text_rect = lui_rect_make(rect.x + pad, text_y,
                                       rect.w - pad * 2.0f, size.y);
    lui_paint_text(ctx, text_rect, style->color, font, text,
                   LUI_TEXT_ALIGN_LEFT);

    if (ctx->context->focus_id != node->id) {
        return;
    }

    const lui_font_iface* iface = lui_font_iface_for(ctx->context);
    if (!iface || !iface->measure) {
        return;
    }
    lui_vec2 prefix = iface->measure(font, text,
                                     clamp_cursor(text,
                                                  ctx->context->text_cursor));
    float caret_height = size.y > 0.0f ? size.y : 16.0f;
    lui_rect caret =
        lui_rect_make(rect.x + pad + prefix.x, text_y, 1.0f, caret_height);
    lui_paint_rect(ctx, caret, style->color, 0.0f);
}

bool lui_text_input(lui_context* ctx, const char* key, char* buffer,
                    size_t capacity) {
    if (!buffer || capacity == 0) {
        return false;
    }

    lui_node* node = lui_node_begin_str(ctx, key);
    if (!node) {
        return false;
    }

    widget_reset_user(ctx, node);
    node->flags |= LUI_NODE_FLAG_INTERACTIVE | LUI_NODE_FLAG_FOCUSABLE;
    node->paint = text_input_paint;
    lui_node_set_layout(node, &lui_layout_none_iface, NULL);
    lui_node_set_preferred_size(node, 200.0f, 28.0f);
    node->user = buffer;

    lui_style* style = &node->style_override;
    lui_style_set_background(style, INPUT_BG);
    lui_style_set_color(style, INPUT_TEXT);
    lui_style_set_border(style, INPUT_BORDER, 1.0f);
    lui_style_set_radius(style, 3.0f);

    if (widget_hot(ctx, node) &&
        (ctx->input.mouse_pressed & LUI_MOUSE_LEFT) != 0u) {
        ctx->text_cursor = strlen(buffer);
    }

    widget_press(ctx, node);

    bool changed = false;
    if (ctx->focus_id == node->id) {
        if (ctx->text_cursor == LUI_TEXT_CURSOR_NONE) {
            ctx->text_cursor = strlen(buffer);
        }
        changed = text_edit(ctx, buffer, capacity);
    }
    widget_release(ctx, node);
    node->state = widget_state(ctx, node);

    lui_node_end(ctx);
    return changed;
}

/* -------------------------------------------------------------------------
 * scroll_view
 * ---------------------------------------------------------------------- */

typedef struct scroll_state {
    lui_stack_params params;
    float offset;
} scroll_state;

static void scroll_state_destroy(lui_context* ctx, void* user) {
    if (ctx && user) {
        lui_free(&ctx->allocator, user, sizeof(scroll_state),
                 LUI_ALIGNOF(scroll_state));
    }
}

static scroll_state* scroll_ensure_state(lui_context* ctx, lui_node* node) {
    if (node->user_destroy && node->user_destroy != scroll_state_destroy) {
        lui_node_clear_user(ctx, node);
    } else if (!node->user_destroy) {
        node->user = NULL;
    }

    scroll_state* state = (scroll_state*)node->user;
    if (state) {
        return state;
    }

    state = (scroll_state*)lui_alloc(&ctx->allocator, sizeof(*state),
                                     LUI_ALIGNOF(scroll_state));
    if (!state) {
        return NULL;
    }

    memset(state, 0, sizeof(*state));
    state->params = lui_stack_params_default();
    state->params.direction = LUI_STACK_VERTICAL;
    state->params.allow_overflow = true;

    node->user = state;
    node->user_destroy = scroll_state_destroy;
    return state;
}

static void scroll_view_paint(lui_node* node, lui_paint_ctx* ctx) {
    lui_rect rect = node->world_rect;
    if (rect.w <= 0.0f || rect.h <= 0.0f) {
        return;
    }

    const lui_style* style = &node->style;
    lui_paint_rect_border(ctx, rect, style->background, style->radius,
                          style->border_width, style->border_color);
}

lui_node* lui_scroll_view_begin(lui_context* ctx, const char* key,
                                float height) {
    lui_node* node = lui_node_begin_str(ctx, key);
    if (!node) {
        return NULL;
    }

    scroll_state* state = scroll_ensure_state(ctx, node);
    if (!state) {
        /* 分配失败时退化成普通纵向容器，至少不破坏帧结构。 */
        lui_node_set_layout(node, &lui_layout_stack_iface, NULL);
        node->paint = scroll_view_paint;
        return node;
    }

    if (height < 0.0f) {
        height = 0.0f;
    }
    lui_node_set_preferred_size(node, 0.0f, height);
    lui_node_set_layout(node, &lui_layout_stack_iface, &state->params);
    node->flags |= LUI_NODE_FLAG_CLIP | LUI_NODE_FLAG_INTERACTIVE;
    node->paint = scroll_view_paint;

    lui_style* style = &node->style_override;
    lui_style_set_background(style, SCROLL_BG);
    lui_style_set_border(style, SCROLL_BORDER, 1.0f);
    lui_style_set_radius(style, 4.0f);

    /* 鼠标在视口内时滚轮滚动；content_size 来自上一帧布局。 */
    if (lui_rect_contains(node->world_rect, ctx->input.mouse_pos) &&
        ctx->input.wheel != 0.0f) {
        state->offset -= ctx->input.wheel * 40.0f;
    }

    float max_offset = node->content_size.y - node->world_rect.h;
    if (max_offset < 0.0f) {
        max_offset = 0.0f;
    }
    state->offset = clampf(state->offset, 0.0f, max_offset);
    node->scroll = lui_v2(0.0f, state->offset);
    node->state = widget_state(ctx, node);

    return node;
}

void lui_scroll_view_end(lui_context* ctx) { lui_node_end(ctx); }

static scroll_state* scroll_state_of(lui_node* node) {
    if (!node || !node->user || node->user_destroy != scroll_state_destroy) {
        return NULL;
    }
    return (scroll_state*)node->user;
}

float lui_scroll_view_offset(const lui_node* node) {
    const scroll_state* state = scroll_state_of((lui_node*)node);
    return state ? state->offset : 0.0f;
}

bool lui_scroll_view_set_offset(lui_node* node, float offset) {
    scroll_state* state = scroll_state_of(node);
    if (!state) {
        return false;
    }

    float max_offset = node->content_size.y - node->world_rect.h;
    if (max_offset < 0.0f) {
        max_offset = 0.0f;
    }
    if (offset < 0.0f) {
        offset = 0.0f;
    }
    if (offset > max_offset) {
        offset = max_offset;
    }

    state->offset = offset;
    node->scroll = lui_v2(0.0f, offset);
    return true;
}
