/*
 * Live.UI - 调试统计与节点矩形覆盖层
 *
 * 这一层不参与布局/绘制主流程，只读取已经结束的一帧：
 *   - lui_debug_collect：节点数、可见节点数、draw list 命令数、arena 用量；
 *   - lui_debug_draw_rects：在 end_frame 之后把节点边框追加到 draw list，
 *     宿主照常提交即可看到布局结果。
 *
 * 覆盖层命令是普通 RECT 命令，不修改节点状态；下一帧 begin_frame 会把它
 * 和上一帧的所有命令一起清掉。
 */
#ifndef LUI_DEBUG_H
#define LUI_DEBUG_H

#include "lui_color.h"
#include "lui_types.h"

#include <stddef.h>

struct lui_context;

typedef struct lui_debug_stats {
    uint32_t node_count;     /* 根的子节点总数（不含根） */
    uint32_t visible_nodes;  /* 未被 HIDDEN 及其祖先隐藏的节点数 */
    uint32_t draw_commands;  /* 当前 draw list 中的命令数 */
    uint64_t frame_index;    /* 已开始的帧数 */
    size_t frame_arena_used;     /* 帧 arena 已用字节 */
    size_t frame_arena_reserved; /* 帧 arena 向 allocator 申请的总字节 */
} lui_debug_stats;

/* 读取统计；ctx/out 为 NULL 时安全。可在帧内或帧外调用。 */
void lui_debug_collect(const struct lui_context* ctx, lui_debug_stats* out);

/*
 * 在 draw list 末尾追加每个可见节点的 1px 边框，用 color 作为边框色。
 * 应在 lui_end_frame 之后、宿主提交之前调用；帧内调用没有意义（布局尚未运行）。
 */
void lui_debug_draw_rects(struct lui_context* ctx, lui_color color);

#endif /* LUI_DEBUG_H */
