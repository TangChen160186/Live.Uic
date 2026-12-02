/*
 * 空后端示例：不创建窗口、不接触任何图形 API，只把 draw list 打印出来。
 *
 * 这是"后端只是 draw list 的消费者"的最小证明。真正的 OpenGL 后端
 * 会在第 13 章实现；它和这个文件读取的是同一份命令流。
 *
 * 运行：
 *     build\bin\Debug\null_backend.exe
 */
#include "lui/lui_draw_list.h"

#include <stdio.h>

static const char* kind_name(uint32_t kind) {
    switch (kind) {
    case LUI_DRAW_RECT:
        return "RECT";
    case LUI_DRAW_TEXT:
        return "TEXT";
    case LUI_DRAW_IMAGE:
        return "IMAGE";
    case LUI_DRAW_CUSTOM:
        return "CUSTOM";
    default:
        return "?";
    }
}

static void print_rect(const char* label, lui_rect r) {
    printf("%s=(%g,%g %gx%g)", label, (double)r.x, (double)r.y,
           (double)r.w, (double)r.h);
}

static void print_command(const lui_draw_cmd* cmd, uint32_t index) {
    printf("#%u %-6s ", index, kind_name(cmd->kind));
    print_rect("rect", cmd->rect);
    printf(" ");
    print_rect("clip", cmd->clip);
    printf(" color=(%.2f,%.2f,%.2f,%.2f)", (double)cmd->color.r,
           (double)cmd->color.g, (double)cmd->color.b, (double)cmd->color.a);

    switch (cmd->kind) {
    case LUI_DRAW_RECT:
        printf(" radius=%.1f border=%.1f", (double)cmd->radius,
               (double)cmd->border_width);
        break;
    case LUI_DRAW_TEXT:
        printf(" texture=%llu glyphs=%u",
               (unsigned long long)cmd->texture, cmd->count);
        break;
    case LUI_DRAW_IMAGE:
        printf(" texture=%llu ", (unsigned long long)cmd->texture);
        print_rect("uv", cmd->uv);
        break;
    case LUI_DRAW_CUSTOM:
        printf(" id=%u bytes=%u", cmd->custom_id, cmd->count);
        break;
    default:
        break;
    }
    printf("\n");
}

int main(void) {
    lui_draw_list list;
    lui_draw_list_init(&list, NULL, lui_rect_make(0.0f, 0.0f, 320.0f, 200.0f));

    /* 背景和面板：没有裁剪。 */
    lui_draw_rect(&list, lui_rect_make(0.0f, 0.0f, 320.0f, 200.0f),
                  lui_color_rgb(0x151A22));
    lui_draw_rect_ex(&list, lui_rect_make(16.0f, 16.0f, 288.0f, 80.0f),
                     lui_color_rgb(0x232B3A), 8.0f, 1.0f,
                     lui_color_rgb(0x3A4A63));

    /* 面板内部的裁剪：超出面板的矩形不会进入命令流。 */
    if (!lui_draw_list_push_clip(&list,
                                 lui_rect_make(16.0f, 16.0f, 288.0f, 80.0f))) {
        fprintf(stderr, "clip stack overflow\n");
        lui_draw_list_destroy(&list);
        return 1;
    }
    lui_draw_rect(&list, lui_rect_make(24.0f, 24.0f, 120.0f, 32.0f),
                  lui_color_rgb(0x4F8CFF));
    lui_draw_rect(&list, lui_rect_make(400.0f, 24.0f, 80.0f, 32.0f),
                  lui_color_rgb(0xFF0000)); /* 被裁剪，不会打印 */
    lui_draw_list_pop_clip(&list);

    /* 文字：本章只造两个假字形，证明 TEXT 命令的负载指针和数量。 */
    lui_glyph glyphs[2];
    glyphs[0].rect = lui_rect_make(24.0f, 64.0f, 8.0f, 8.0f);
    glyphs[0].uv = lui_rect_make(0.0f, 0.0f, 0.25f, 0.25f);
    glyphs[1].rect = lui_rect_make(32.0f, 64.0f, 8.0f, 8.0f);
    glyphs[1].uv = lui_rect_make(0.25f, 0.0f, 0.25f, 0.25f);
    lui_draw_text(&list, lui_rect_make(24.0f, 64.0f, 16.0f, 8.0f),
                  lui_color_rgb(0xE8EEF8), 3u, glyphs, 2u);

    /* 图像：纹理句柄和 UV 都只是数据，后端才知道 7 代表什么。 */
    lui_draw_image(&list, lui_rect_make(280.0f, 24.0f, 16.0f, 16.0f), 7u,
                   lui_rect_make(0.5f, 0.5f, 0.25f, 0.25f),
                   lui_color_white());

    /* 自定义命令：给后端留的扩展口。 */
    int payload = 42;
    lui_draw_custom(&list, lui_rect_make(24.0f, 120.0f, 120.0f, 24.0f), 100u,
                    &payload, (uint32_t)sizeof(payload), lui_color_white());

    printf("[null_backend] %u command(s), clip depth=%u\n", list.count,
           list.clip_depth);
    for (uint32_t i = 0; i < list.count; ++i) {
        print_command(&list.cmds[i], i);
    }

    lui_draw_list_destroy(&list);
    return 0;
}
