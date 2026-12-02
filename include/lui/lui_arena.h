/*
 * Live.UI - 线性分配器（Arena）
 *
 * Arena 的规则很简单：
 *   - 只能分配，不能单独释放；
 *   - 可以整体 reset，或回到之前记录的 mark（rewind）。
 *
 * 它特别适合两类内存：
 *   1. 每帧重置的临时内存（字符串、绘制命令的附属数据、布局中间结果）；
 *   2. 和某个对象同生共死的内存（一个控件节点的子数据）。
 *
 * 内部按 chunk 管理：当前 chunk 不够时再申请一块更大的，已有指针不会失效。
 */
#ifndef LUI_ARENA_H
#define LUI_ARENA_H

#include "lui_alloc.h"

typedef struct lui_arena_chunk lui_arena_chunk;

typedef struct lui_arena {
    const lui_allocator* allocator;
    lui_arena_chunk* first;
    lui_arena_chunk* current;
    size_t chunk_size; /* 后续新 chunk 的默认容量 */
    size_t reserved;   /* 已向 allocator 申请的总字节数（调试用） */
} lui_arena;

/* 记录某一时刻的分配位置；只在该 arena 下一次 reset 之前有效。 */
typedef struct lui_arena_mark {
    lui_arena_chunk* chunk;
    size_t used;
} lui_arena_mark;

/*
 * 初始化 arena 并预申请第一块 chunk。
 * allocator 为 NULL 时使用默认分配器；initial_size 为 0 时使用 4096。
 * 失败返回 false，此时 arena 处于可安全 destroy 的状态。
 */
bool lui_arena_init(lui_arena* arena, const lui_allocator* allocator,
                    size_t initial_size);

/* 释放所有 chunk。之后 arena 归零，可以再次 init。 */
void lui_arena_destroy(lui_arena* arena);

/* 分配 size 字节，按 align 对齐（align 为 2 的幂且 <= LUI_MAX_ALIGN）。 */
void* lui_arena_alloc(lui_arena* arena, size_t size, size_t align);

/* 同上，但内容清零。 */
void* lui_arena_alloc_zero(lui_arena* arena, size_t size, size_t align);

/* 释放除第一块以外的所有 chunk，并把第一块重置为空。 */
void lui_arena_reset(lui_arena* arena);

/* 记录当前位置。空的 arena 会得到 {NULL, 0}，不能 rewind 到它。 */
lui_arena_mark lui_arena_get_mark(const lui_arena* arena);

/* 回到 mark：释放 mark 之后申请的 chunk，并恢复 chunk 内的偏移。 */
void lui_arena_rewind(lui_arena* arena, lui_arena_mark mark);

/* 当前已使用的字节数 / 已从 allocator 申请的字节数。 */
size_t lui_arena_used(const lui_arena* arena);
size_t lui_arena_reserved(const lui_arena* arena);

#define LUI_ARENA_NEW(arena, type) \
    ((type*)lui_arena_alloc((arena), sizeof(type), LUI_ALIGNOF(type)))

#define LUI_ARENA_ARRAY(arena, type, count)                                  \
    ((type*)lui_arena_alloc((arena), sizeof(type) * (size_t)(count),          \
                            LUI_ALIGNOF(type)))

#endif /* LUI_ARENA_H */
