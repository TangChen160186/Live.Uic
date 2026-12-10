/*
 * Live.UI - Win32 + WGL OpenGL 示例后端
 *
 * 这个示例把 ctx->draw_list 翻译成 OpenGL 绘制：
 *   - 矩形命令 -> 两个三角形（边框画成外矩形 + 内矩形；本示例忽略圆角）；
 *   - 文本命令 -> 每个字形一个带图集 UV 的四边形；
 *   - 每条命令的 clip -> glScissor，clip 变化时 flush 当前批次；
 *   - 所有矩形和字形合并进一个顶点数组，减少 draw call。
 *
 * 字体图集用 GDI 在启动时生成：128x128、16 列 x 8 行、每格 8x16。
 * 示例只覆盖 ASCII；非 ASCII 码点回退到 '?' 的格子。
 *
 * 只用 Windows 自带的 opengl32/gdi32/user32，不依赖 GLFW/SDL。
 * 本章的重点是"draw list -> 后端"的翻译，而不是完整渲染器。
 */
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <GL/gl.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "lui/lui_context.h"
#include "lui/lui_font.h"
#include "lui/lui_math.h"
#include "lui/lui_utf8.h"
#include "lui/lui_widgets.h"

#define APP_CLASS "LiveUIGLExample"
#define APP_TITLE "Live.UI - OpenGL example"
#define ATLAS_SIZE 128
#define GLYPH_W 8
#define GLYPH_H 16
#define MAX_VERTS 65536

typedef struct vertex {
    float x, y;
    float u, v;
    float r, g, b, a;
} vertex;

typedef struct app {
    HWND hwnd;
    HDC dc;
    HGLRC gl;

    int width;
    int height;
    bool running;

    bool mouse_down[5];
    bool mouse_pressed[5];
    bool mouse_released[5];
    int mouse_x;
    int mouse_y;
    float wheel;

    uint32_t keys_down[LUI_KEY_WORD_COUNT];
    uint32_t keys_pressed[LUI_KEY_WORD_COUNT];

    char text[64];
    size_t text_len;
    uint32_t pending_high;

    GLuint atlas;

    vertex verts[MAX_VERTS];
    uint32_t vert_count;
    RECT clip;
    bool clip_valid;

    lui_context* ctx;
    lui_stack_params panel_params;

    int counter;
    bool checkbox_value;
    float slider_value;
    char input_buffer[128];
    char status_text[160];
    char item_text[8][32];
} app;

static app g_app;

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

/* -------------------------------------------------------------------------
 * 字体图集（GDI 生成，示例专用）
 * ---------------------------------------------------------------------- */

static GLuint create_atlas(void) {
    BITMAPINFO bmi;
    void* bits = NULL;
    HDC mem = CreateCompatibleDC(NULL);
    HBITMAP bmp;
    HGDIOBJ old_bmp;
    HFONT font;
    HGDIOBJ old_font;
    unsigned char* src;
    unsigned char rgba[ATLAS_SIZE * ATLAS_SIZE * 4];
    GLuint tex = 0;
    int c;
    int x;
    int y;

    if (mem == NULL) {
        return 0;
    }

    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = ATLAS_SIZE;
    bmi.bmiHeader.biHeight = -ATLAS_SIZE; /* 顶向下 */
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    bmp = CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (bmp == NULL || bits == NULL) {
        DeleteDC(mem);
        return 0;
    }

    old_bmp = SelectObject(mem, bmp);
    font = CreateFontA(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                       ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                       ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                       "Consolas");
    old_font = SelectObject(mem, font);
    SetBkMode(mem, TRANSPARENT);
    SetTextColor(mem, RGB(255, 255, 255));

    memset(bits, 0, ATLAS_SIZE * ATLAS_SIZE * 4);
    for (c = 32; c < 127; c++) {
        char s[2];
        RECT r;
        s[0] = (char)c;
        s[1] = '\0';
        r.left = (c % 16) * GLYPH_W;
        r.top = (c / 16) * GLYPH_H;
        r.right = r.left + GLYPH_W;
        r.bottom = r.top + GLYPH_H;
        DrawTextA(mem, s, 1, &r, DT_LEFT | DT_TOP | DT_NOPREFIX | DT_SINGLELINE);
    }
    /* 供矩形命令采样的纯白像素。 */
    src = (unsigned char*)bits;
    src[0] = 255;
    src[1] = 255;
    src[2] = 255;
    src[3] = 255;

    src = (unsigned char*)bits;
    for (y = 0; y < ATLAS_SIZE; y++) {
        for (x = 0; x < ATLAS_SIZE; x++) {
            const unsigned char* p = src + (y * ATLAS_SIZE + x) * 4;
            unsigned char* q = rgba + (y * ATLAS_SIZE + x) * 4;
            unsigned char a = p[0] > p[1] ? p[0] : p[1];
            if (p[2] > a) {
                a = p[2];
            }
            q[0] = 255;
            q[1] = 255;
            q[2] = 255;
            q[3] = a;
        }
    }

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, ATLAS_SIZE, ATLAS_SIZE, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, rgba);

    SelectObject(mem, old_font);
    DeleteObject(font);
    SelectObject(mem, old_bmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    return tex;
}

/* -------------------------------------------------------------------------
 * 示例字体接口：8x16 ASCII 格子，UV 指向 GDI 图集
 * ---------------------------------------------------------------------- */

static float example_line_height(lui_font_id font) {
    (void)font;
    return (float)GLYPH_H;
}

static lui_vec2 example_measure(lui_font_id font, const char* text,
                                size_t bytes) {
    const char* p = text;
    const char* end = text + bytes;
    float width = 0.0f;
    (void)font;
    while (p < end && *p != '\0') {
        uint32_t cp = 0;
        if (lui_utf8_next(&p, &cp) == 0) {
            continue;
        }
        width += (cp < 0x80u) ? (float)GLYPH_W : (float)(GLYPH_W * 2);
    }
    return lui_v2(width, (float)GLYPH_H);
}

static uint32_t example_glyphs(lui_font_id font, const char* text,
                               size_t bytes, lui_vec2 origin, lui_glyph* out,
                               uint32_t capacity) {
    const char* p = text;
    const char* end = text + bytes;
    uint32_t count = 0;
    uint32_t written = 0;
    float pen = 0.0f;
    (void)font;

    while (p < end && *p != '\0') {
        uint32_t cp = 0;
        if (lui_utf8_next(&p, &cp) != 0) {
            count++;
        }
    }
    if (capacity < count) {
        return 0;
    }

    p = text;
    while (p < end && *p != '\0') {
        uint32_t cp = 0;
        float gw;
        int cell;
        float u0;
        float v0;
        if (lui_utf8_next(&p, &cp) == 0) {
            continue;
        }
        gw = (cp < 0x80u) ? (float)GLYPH_W : (float)(GLYPH_W * 2);
        cell = (cp >= 32u && cp < 127u) ? (int)cp : (int)'?';
        u0 = (float)((cell % 16) * GLYPH_W) / (float)ATLAS_SIZE;
        v0 = (float)((cell / 16) * GLYPH_H) / (float)ATLAS_SIZE;
        out[written].rect = lui_rect_make(origin.x + pen, origin.y, gw,
                                          (float)GLYPH_H);
        out[written].uv = lui_rect_make(u0, v0,
                                        (float)GLYPH_W / (float)ATLAS_SIZE,
                                        (float)GLYPH_H / (float)ATLAS_SIZE);
        pen += gw;
        written++;
    }
    return written;
}

static lui_texture_id example_texture(lui_font_id font) {
    (void)font;
    return 1; /* 示例图集；非 0 即可 */
}

static const lui_font_iface g_font = {
    "example-gdi-8x16",
    example_line_height,
    example_measure,
    example_glyphs,
    example_texture,
};

/* -------------------------------------------------------------------------
 * 批次
 * ---------------------------------------------------------------------- */

static void batch_flush(app* a) {
    if (a->vert_count == 0) {
        return;
    }
    glEnableClientState(GL_VERTEX_ARRAY);
    glVertexPointer(2, GL_FLOAT, (GLsizei)sizeof(vertex), &a->verts[0].x);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glTexCoordPointer(2, GL_FLOAT, (GLsizei)sizeof(vertex), &a->verts[0].u);
    glEnableClientState(GL_COLOR_ARRAY);
    glColorPointer(4, GL_FLOAT, (GLsizei)sizeof(vertex), &a->verts[0].r);
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)a->vert_count);
    a->vert_count = 0;
}

static void push_vertex(app* a, float x, float y, float u, float v,
                        lui_color color) {
    vertex* out = &a->verts[a->vert_count++];
    out->x = x;
    out->y = y;
    out->u = u;
    out->v = v;
    out->r = color.r;
    out->g = color.g;
    out->b = color.b;
    out->a = color.a;
}

static void push_quad(app* a, lui_rect rect, float u0, float v0, float u1,
                      float v1, lui_color color) {
    if (a->vert_count + 6 > MAX_VERTS) {
        batch_flush(a);
    }
    push_vertex(a, rect.x, rect.y, u0, v0, color);
    push_vertex(a, rect.x + rect.w, rect.y, u1, v0, color);
    push_vertex(a, rect.x + rect.w, rect.y + rect.h, u1, v1, color);
    push_vertex(a, rect.x, rect.y, u0, v0, color);
    push_vertex(a, rect.x + rect.w, rect.y + rect.h, u1, v1, color);
    push_vertex(a, rect.x, rect.y + rect.h, u0, v1, color);
}

static bool set_clip(app* a, lui_rect clip) {
    int x;
    int y;
    int w;
    int h;
    RECT r;

    if (clip.w <= 0.0f || clip.h <= 0.0f) {
        return false;
    }
    x = (int)clip.x;
    y = (int)clip.y;
    w = (int)clip.w;
    h = (int)clip.h;
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    if (x + w > a->width) {
        w = a->width - x;
    }
    if (y + h > a->height) {
        h = a->height - y;
    }
    if (w <= 0 || h <= 0) {
        return false;
    }

    r.left = x;
    r.top = a->height - (y + h);
    r.right = x + w;
    r.bottom = r.top + h;
    if (a->clip_valid && r.left == a->clip.left && r.top == a->clip.top &&
        r.right == a->clip.right && r.bottom == a->clip.bottom) {
        return true;
    }
    batch_flush(a);
    glScissor(r.left, r.top, w, h);
    a->clip = r;
    a->clip_valid = true;
    return true;
}

/* -------------------------------------------------------------------------
 * draw list -> OpenGL
 * ---------------------------------------------------------------------- */

static void render_draw_list(app* a, const lui_draw_list* list) {
    uint32_t i;

    glViewport(0, 0, a->width, a->height);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0.0, (double)a->width, (double)a->height, 0.0, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, a->atlas);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glEnable(GL_SCISSOR_TEST);

    glClearColor(0.055f, 0.065f, 0.085f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    a->vert_count = 0;
    a->clip_valid = false;

    for (i = 0; i < list->count; i++) {
        const lui_draw_cmd* cmd = &list->cmds[i];
        if (!set_clip(a, cmd->clip)) {
            continue;
        }

        if (cmd->kind == LUI_DRAW_RECT) {
            if (cmd->border_width > 0.0f &&
                cmd->border_color.a > 0.0f) {
                push_quad(a, cmd->rect, 0.5f / (float)ATLAS_SIZE,
                          0.5f / (float)ATLAS_SIZE, 0.5f / (float)ATLAS_SIZE,
                          0.5f / (float)ATLAS_SIZE, cmd->border_color);
            }
            if (cmd->color.a > 0.0f) {
                lui_rect inner = lui_rect_make(
                    cmd->rect.x + cmd->border_width,
                    cmd->rect.y + cmd->border_width,
                    cmd->rect.w - cmd->border_width * 2.0f,
                    cmd->rect.h - cmd->border_width * 2.0f);
                if (inner.w > 0.0f && inner.h > 0.0f) {
                    push_quad(a, inner, 0.5f / (float)ATLAS_SIZE,
                              0.5f / (float)ATLAS_SIZE,
                              0.5f / (float)ATLAS_SIZE,
                              0.5f / (float)ATLAS_SIZE, cmd->color);
                }
            }
        } else if (cmd->kind == LUI_DRAW_TEXT) {
            const lui_glyph* glyphs = (const lui_glyph*)cmd->data;
            uint32_t g;
            for (g = 0; g < cmd->count; g++) {
                lui_rect uv = glyphs[g].uv;
                push_quad(a, glyphs[g].rect, uv.x, uv.y, uv.x + uv.w,
                          uv.y + uv.h, cmd->color);
            }
        } else if (cmd->kind == LUI_DRAW_IMAGE ||
                   cmd->kind == LUI_DRAW_CUSTOM) {
            /* 示例没有外部图像纹理，按 tint 画一个矩形占位。 */
            push_quad(a, cmd->rect, 0.5f / (float)ATLAS_SIZE,
                      0.5f / (float)ATLAS_SIZE, 0.5f / (float)ATLAS_SIZE,
                      0.5f / (float)ATLAS_SIZE, cmd->color);
        }
    }

    batch_flush(a);
    glDisable(GL_SCISSOR_TEST);
}

/* -------------------------------------------------------------------------
 * 输入
 * ---------------------------------------------------------------------- */

static void set_key(app* a, uint32_t vk, bool down) {
    uint32_t word;
    uint32_t bit;
    if (vk >= LUI_KEY_COUNT) {
        return;
    }
    word = vk >> 5;
    bit = 1u << (vk & 31u);
    if (down) {
        a->keys_down[word] |= bit;
    } else {
        a->keys_down[word] &= ~bit;
    }
}

static void set_key_pressed(app* a, uint32_t vk) {
    uint32_t word;
    uint32_t bit;
    if (vk >= LUI_KEY_COUNT) {
        return;
    }
    word = vk >> 5;
    bit = 1u << (vk & 31u);
    a->keys_pressed[word] |= bit;
}

static void append_char(app* a, uint32_t cp) {
    char tmp[4];
    uint32_t n;
    if (cp >= 0xD800u && cp <= 0xDBFFu) {
        a->pending_high = cp;
        return;
    }
    if (cp >= 0xDC00u && cp <= 0xDFFFu) {
        if (a->pending_high == 0) {
            return;
        }
        cp = 0x10000u + ((a->pending_high - 0xD800u) << 10) +
             (cp - 0xDC00u);
        a->pending_high = 0;
    } else {
        a->pending_high = 0;
    }
    if (cp < 0x20u || cp == 0x7Fu) {
        return;
    }
    n = lui_utf8_encode(cp, tmp);
    if (n == 0 || a->text_len + n >= sizeof(a->text)) {
        return;
    }
    memcpy(a->text + a->text_len, tmp, n);
    a->text_len += n;
    a->text[a->text_len] = '\0';
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    app* a = &g_app;

    switch (msg) {
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        a->running = false;
        PostQuitMessage(0);
        return 0;
    case WM_SIZE:
        a->width = (int)LOWORD(lp);
        a->height = (int)HIWORD(lp);
        if (a->ctx != NULL && a->width > 0 && a->height > 0) {
            lui_draw_list_set_base_clip(
                &a->ctx->draw_list,
                lui_rect_make(0.0f, 0.0f, (float)a->width, (float)a->height));
        }
        return 0;
    case WM_MOUSEMOVE:
        a->mouse_x = (int)(short)LOWORD(lp);
        a->mouse_y = (int)(short)HIWORD(lp);
        return 0;
    case WM_LBUTTONDOWN:
        SetCapture(hwnd);
        a->mouse_down[0] = true;
        a->mouse_pressed[0] = true;
        return 0;
    case WM_LBUTTONUP:
        ReleaseCapture();
        a->mouse_down[0] = false;
        a->mouse_released[0] = true;
        return 0;
    case WM_RBUTTONDOWN:
        a->mouse_down[1] = true;
        a->mouse_pressed[1] = true;
        return 0;
    case WM_RBUTTONUP:
        a->mouse_down[1] = false;
        a->mouse_released[1] = true;
        return 0;
    case WM_MBUTTONDOWN:
        a->mouse_down[2] = true;
        a->mouse_pressed[2] = true;
        return 0;
    case WM_MBUTTONUP:
        a->mouse_down[2] = false;
        a->mouse_released[2] = true;
        return 0;
    case WM_MOUSEWHEEL:
        a->wheel += (float)GET_WHEEL_DELTA_WPARAM(wp) / (float)WHEEL_DELTA;
        return 0;
    case WM_KEYDOWN:
        if (!(lp & 0x40000000)) {
            set_key_pressed(a, (uint32_t)wp);
        }
        set_key(a, (uint32_t)wp, true);
        return 0;
    case WM_KEYUP:
        set_key(a, (uint32_t)wp, false);
        return 0;
    case WM_CHAR:
        append_char(a, (uint32_t)wp);
        return 0;
    default:
        break;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

/* -------------------------------------------------------------------------
 * 帧
 * ---------------------------------------------------------------------- */

static lui_input make_input(app* a) {
    lui_input in;
    uint32_t mods = 0;

    memset(&in, 0, sizeof(in));
    in.mouse_pos = lui_v2((float)a->mouse_x, (float)a->mouse_y);
    in.wheel = a->wheel;
    in.mouse_down = 0;
    in.mouse_pressed = 0;
    in.mouse_released = 0;
    if (a->mouse_down[0]) in.mouse_down |= LUI_MOUSE_LEFT;
    if (a->mouse_down[1]) in.mouse_down |= LUI_MOUSE_RIGHT;
    if (a->mouse_down[2]) in.mouse_down |= LUI_MOUSE_MIDDLE;
    if (a->mouse_pressed[0]) in.mouse_pressed |= LUI_MOUSE_LEFT;
    if (a->mouse_pressed[1]) in.mouse_pressed |= LUI_MOUSE_RIGHT;
    if (a->mouse_pressed[2]) in.mouse_pressed |= LUI_MOUSE_MIDDLE;
    if (a->mouse_released[0]) in.mouse_released |= LUI_MOUSE_LEFT;
    if (a->mouse_released[1]) in.mouse_released |= LUI_MOUSE_RIGHT;
    if (a->mouse_released[2]) in.mouse_released |= LUI_MOUSE_MIDDLE;

    memcpy(in.keys_down, a->keys_down, sizeof(in.keys_down));
    memcpy(in.keys_pressed, a->keys_pressed, sizeof(in.keys_pressed));

    if (GetKeyState(VK_SHIFT) & 0x8000) mods |= LUI_MOD_SHIFT;
    if (GetKeyState(VK_CONTROL) & 0x8000) mods |= LUI_MOD_CTRL;
    if (GetKeyState(VK_MENU) & 0x8000) mods |= LUI_MOD_ALT;
    in.modifiers = mods;
    in.text_utf8 = (a->text_len > 0) ? a->text : NULL;
    return in;
}

static void build_ui(app* a) {
    lui_context* ctx = a->ctx;
    lui_node* panel;
    lui_node* scroll;
    int i;

    panel = lui_panel_begin(ctx, "root");
    a->panel_params.direction = LUI_STACK_VERTICAL;
    a->panel_params.gap = 10.0f;
    a->panel_params.padding = lui_inset_all(24.0f);
    a->panel_params.main_align = LUI_ALIGN_START;
    a->panel_params.cross_align = LUI_ALIGN_START;
    a->panel_params.allow_overflow = false;
    lui_node_set_layout(panel, &lui_layout_stack_iface, &a->panel_params);

    lui_label(ctx, "title", "Live.UI - OpenGL example");
    lui_label(ctx, "subtitle",
              "draw list -> batched quads, scissored clips, GDI atlas");

    if (lui_button(ctx, "button", "Click me")) {
        a->counter++;
    }
    (void)lui_checkbox(ctx, "check", "Enable option", &a->checkbox_value);
    (void)lui_slider(ctx, "slider", &a->slider_value, 0.0f, 1.0f);
    (void)lui_text_input(ctx, "input", a->input_buffer,
                         sizeof(a->input_buffer));

    scroll = lui_scroll_view_begin(ctx, "scroll", 140.0f);
    for (i = 0; i < 8; i++) {
        snprintf(a->item_text[i], sizeof(a->item_text[i]), "Scroll item %d",
                 i + 1);
        (void)lui_button(ctx, a->item_text[i], a->item_text[i]);
    }
    lui_scroll_view_end(ctx);
    (void)scroll;

    snprintf(a->status_text, sizeof(a->status_text),
             "counter=%d  checkbox=%s  slider=%.2f", a->counter,
             a->checkbox_value ? "on" : "off", (double)a->slider_value);
    lui_label(ctx, "status", a->status_text);
    lui_panel_end(ctx);
}

static void run_frame(app* a, float dt) {
    lui_input in;

    in = make_input(a);
    lui_begin_frame(a->ctx, &in, dt);
    build_ui(a);
    lui_end_frame(a->ctx);
    render_draw_list(a, &a->ctx->draw_list);
    SwapBuffers(a->dc);

    memset(a->mouse_pressed, 0, sizeof(a->mouse_pressed));
    memset(a->mouse_released, 0, sizeof(a->mouse_released));
    memset(a->keys_pressed, 0, sizeof(a->keys_pressed));
    a->wheel = 0.0f;
    a->text_len = 0;
    a->text[0] = '\0';
}

/* -------------------------------------------------------------------------
 * 窗口与 GL
 * ---------------------------------------------------------------------- */

static bool create_gl(app* a) {
    PIXELFORMATDESCRIPTOR pfd;
    int format;
    HGLRC rc;

    a->dc = GetDC(a->hwnd);
    if (a->dc == NULL) {
        return false;
    }
    memset(&pfd, 0, sizeof(pfd));
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags =
        PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cAlphaBits = 8;
    pfd.iLayerType = PFD_MAIN_PLANE;

    format = ChoosePixelFormat(a->dc, &pfd);
    if (format == 0 || !SetPixelFormat(a->dc, format, &pfd)) {
        return false;
    }
    rc = wglCreateContext(a->dc);
    if (rc == NULL) {
        return false;
    }
    if (!wglMakeCurrent(a->dc, rc)) {
        wglDeleteContext(rc);
        return false;
    }
    a->gl = rc;
    return true;
}

int main(void) {
    WNDCLASSA wc;
    RECT rc;
    DWORD style;
    HINSTANCE instance;
    LARGE_INTEGER freq;
    LARGE_INTEGER prev;
    lui_context_desc desc;
    app* a = &g_app;

    memset(a, 0, sizeof(*a));
    (void)SetProcessDPIAware();

    a->width = 640;
    a->height = 480;
    a->running = true;
    a->slider_value = 0.4f;
    snprintf(a->input_buffer, sizeof(a->input_buffer), "%s", "hello");

    instance = GetModuleHandleA(NULL);
    memset(&wc, 0, sizeof(wc));
    wc.style = CS_OWNDC | CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorA(NULL, MAKEINTRESOURCEA(32512));
    wc.lpszClassName = APP_CLASS;
    if (!RegisterClassA(&wc)) {
        fprintf(stderr, "RegisterClassA failed: %lu\n", GetLastError());
        return 1;
    }

    style = WS_OVERLAPPEDWINDOW;
    rc.left = 0;
    rc.top = 0;
    rc.right = a->width;
    rc.bottom = a->height;
    AdjustWindowRect(&rc, style, FALSE);

    a->hwnd = CreateWindowExA(0, APP_CLASS, APP_TITLE, style, CW_USEDEFAULT,
                              CW_USEDEFAULT, rc.right - rc.left,
                              rc.bottom - rc.top, NULL, NULL, instance, NULL);
    if (a->hwnd == NULL) {
        fprintf(stderr, "CreateWindowExA failed: %lu\n", GetLastError());
        return 1;
    }
    ShowWindow(a->hwnd, SW_SHOW);
    UpdateWindow(a->hwnd);

    if (!create_gl(a)) {
        fprintf(stderr, "OpenGL context creation failed\n");
        MessageBoxA(a->hwnd, "OpenGL context creation failed", "Live.UI",
                    MB_OK | MB_ICONERROR);
        return 1;
    }

    a->atlas = create_atlas();
    if (a->atlas == 0) {
        fprintf(stderr, "font atlas creation failed\n");
        return 1;
    }

    memset(&desc, 0, sizeof(desc));
    desc.font = &g_font;
    desc.base_clip =
        lui_rect_make(0.0f, 0.0f, (float)a->width, (float)a->height);
    desc.frame_arena_size = 32768;
    a->ctx = lui_context_create(&desc);
    if (a->ctx == NULL) {
        fprintf(stderr, "lui_context_create failed\n");
        return 1;
    }

    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&prev);
    while (a->running) {
        MSG msg;
        LARGE_INTEGER now;
        float dt;

        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                a->running = false;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        if (!a->running) {
            break;
        }

        QueryPerformanceCounter(&now);
        dt = (float)((double)(now.QuadPart - prev.QuadPart) /
                     (double)freq.QuadPart);
        prev = now;
        if (dt < 0.0f) {
            dt = 0.0f;
        }
        if (dt > 0.1f) {
            dt = 0.1f;
        }
        run_frame(a, dt);
        Sleep(1);
    }

    lui_context_destroy(a->ctx);
    glDeleteTextures(1, &a->atlas);
    wglMakeCurrent(NULL, NULL);
    if (a->gl != NULL) {
        wglDeleteContext(a->gl);
    }
    if (a->dc != NULL) {
        ReleaseDC(a->hwnd, a->dc);
    }
    return 0;
}
