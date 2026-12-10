/*
 * 空后端示例：不创建窗口、不接触任何图形 API，只把 draw list 打印出来。
 *
 * 第 6 章起，这个示例也走完整的帧流水线：
 *   begin_frame → 声明 panel/控件 → end_frame（剪枝 → 布局 → paint）→ 打印命令。
 *
 * 第 9 章的示例把 button/checkbox/slider/text_input/scroll_view 放进同一个
 * panel，展示它们生成的 RECT/TEXT 命令；真正处理鼠标键盘由宿主的输入快照
 * 驱动，测试里用合成输入覆盖。
 *
 * 真正的 OpenGL 后端会在第 13 章实现；它和这个文件读取的是同一份命令流。
 *
 * 运行：
 *     build\bin\Debug\null_backend.exe
 */
#include "lui/lui_context.h"
#include "lui/lui_draw_list.h"
#include "lui/lui_layout.h"
#include "lui/lui_widgets.h"

#include <stdio.h>
#include <string.h>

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
    lui_context_desc desc;
    memset(&desc, 0, sizeof(desc));
    desc.base_clip = lui_rect_make(0.0f, 0.0f, 480.0f, 320.0f);

    lui_context* ctx = lui_context_create(&desc);
    if (!ctx) {
        fprintf(stderr, "failed to create context\n");
        return 1;
    }

    static bool enabled = false;
    static float volume = 0.5f;
    static char name[32] = "Live.UI";

    lui_stack_params params = lui_stack_params_default();
    params.gap = 8.0f;
    params.padding = lui_inset_all(16.0f);

    lui_begin_frame(ctx, NULL, 1.0f / 60.0f);

    lui_node* panel = lui_panel_begin(ctx, "panel");
    if (!panel) {
        fprintf(stderr, "failed to declare panel\n");
        lui_context_destroy(ctx);
        return 1;
    }
    lui_node_set_layout(panel, &lui_layout_stack_iface, &params);

    lui_label(ctx, "title", "Live.UI widgets");
    lui_label(ctx, "subtitle", "button / checkbox / slider / text_input / scroll");

    (void)lui_button(ctx, "ok", "OK");
    (void)lui_checkbox(ctx, "enable", "Enable", &enabled);
    (void)lui_slider(ctx, "volume", &volume, 0.0f, 1.0f);
    (void)lui_text_input(ctx, "name", name, sizeof(name));

    lui_scroll_view_begin(ctx, "list", 48.0f);
    lui_label(ctx, "item-1", "scroll item 1");
    lui_label(ctx, "item-2", "scroll item 2");
    lui_label(ctx, "item-3", "scroll item 3");
    lui_scroll_view_end(ctx);

    lui_panel_end(ctx);
    lui_end_frame(ctx);

    lui_draw_list* list = &ctx->draw_list;
    printf("[null_backend] %u command(s), clip depth=%u\n", list->count,
           list->clip_depth);
    for (uint32_t i = 0; i < list->count; ++i) {
        print_command(&list->cmds[i], i);
    }

    lui_context_destroy(ctx);
    return 0;
}
