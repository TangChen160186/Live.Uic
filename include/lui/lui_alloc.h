/*
 * Live.UI - 分配器接口
 *
 * 框架不直接调用 malloc：所有内存都从一个 lui_allocator 走。
 * 这样使用者的引擎可以接入自己的内存系统（追踪、池化、显存等），
 * 而框架本身不持有任何隐藏的全局状态。
 */
#ifndef LUI_ALLOC_H
#define LUI_ALLOC_H

#include "lui_types.h"

typedef struct lui_allocator {
    /* 传给下面所有回调的上下文，框架不关心它的内容。 */
    void* user;

    /* 分配 size 字节，返回地址至少按 align 对齐（align 为 2 的幂）。 */
    void* (*alloc)(void* user, size_t size, size_t align);

    /* 把 ptr 指向的 old_size 字节调整为 new_size 字节。
     * ptr 可以为 NULL（等价于 alloc）；new_size 可以为 0（等价于 free）。 */
    void* (*resize)(void* user, void* ptr, size_t old_size, size_t new_size,
                    size_t align);

    /* 释放 ptr。ptr 可以为 NULL。size/align 必须与分配时一致。 */
    void (*free)(void* user, void* ptr, size_t size, size_t align);
} lui_allocator;

/* 基于 libc malloc 的默认分配器，进程生命周期内始终有效。 */
const lui_allocator* lui_allocator_default(void);

/*
 * 便捷包装：allocator 传 NULL 时自动使用默认分配器。
 * size 为 0 时返回 NULL；分配失败返回 NULL。
 */
void* lui_alloc(const lui_allocator* allocator, size_t size, size_t align);
void* lui_resize(const lui_allocator* allocator, void* ptr, size_t old_size,
                 size_t new_size, size_t align);
void lui_free(const lui_allocator* allocator, void* ptr, size_t size,
              size_t align);

#define LUI_ALLOC_NEW(allocator, type) \
    ((type*)lui_alloc((allocator), sizeof(type), LUI_ALIGNOF(type)))

#endif /* LUI_ALLOC_H */
