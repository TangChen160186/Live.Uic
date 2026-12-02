#include "lui/lui_alloc.h"

#include <stdlib.h>

/* -------------------------------------------------------------------------
 * 默认分配器：直接包一层 libc。
 * 注意：这里显式限制对齐不超过 LUI_MAX_ALIGN(16)。x64 的 malloc 保证 16 字节
 * 对齐，足够覆盖框架内部的全部需求；如果以后需要更严格的对齐（例如 SIMD
 * 顶点缓冲），应该由使用者注入自己的分配器，而不是把平台细节塞进核心。
 * ---------------------------------------------------------------------- */

static void* default_alloc(void* user, size_t size, size_t align) {
    LUI_UNUSED(user);
    LUI_UNUSED(align);
    LUI_ASSERT(size > 0);
    LUI_ASSERT(LUI_IS_POW2(align));
    LUI_ASSERT(align <= LUI_MAX_ALIGN);
    return malloc(size);
}

static void* default_resize(void* user, void* ptr, size_t old_size,
                            size_t new_size, size_t align) {
    LUI_UNUSED(user);
    LUI_UNUSED(old_size);
    LUI_UNUSED(align);
    LUI_ASSERT(LUI_IS_POW2(align));
    LUI_ASSERT(align <= LUI_MAX_ALIGN);

    if (!ptr) {
        return new_size ? malloc(new_size) : NULL;
    }
    if (new_size == 0) {
        free(ptr);
        return NULL;
    }
    return realloc(ptr, new_size);
}

static void default_free(void* user, void* ptr, size_t size, size_t align) {
    LUI_UNUSED(user);
    LUI_UNUSED(size);
    LUI_UNUSED(align);
    free(ptr);
}

static const lui_allocator g_default_allocator = {
    NULL,
    default_alloc,
    default_resize,
    default_free,
};

const lui_allocator* lui_allocator_default(void) { return &g_default_allocator; }

/* -------------------------------------------------------------------------
 * 便捷包装
 * ---------------------------------------------------------------------- */

void* lui_alloc(const lui_allocator* allocator, size_t size, size_t align) {
    if (!allocator) {
        allocator = lui_allocator_default();
    }
    LUI_ASSERT(allocator->alloc != NULL);
    if (size == 0) {
        return NULL;
    }
    return allocator->alloc(allocator->user, size, align);
}

void* lui_resize(const lui_allocator* allocator, void* ptr, size_t old_size,
                 size_t new_size, size_t align) {
    if (!allocator) {
        allocator = lui_allocator_default();
    }
    LUI_ASSERT(allocator->resize != NULL);

    if (!ptr) {
        return new_size
                   ? allocator->alloc(allocator->user, new_size, align)
                   : NULL;
    }
    if (new_size == 0) {
        allocator->free(allocator->user, ptr, old_size, align);
        return NULL;
    }
    return allocator->resize(allocator->user, ptr, old_size, new_size, align);
}

void lui_free(const lui_allocator* allocator, void* ptr, size_t size,
              size_t align) {
    if (!ptr) {
        return;
    }
    if (!allocator) {
        allocator = lui_allocator_default();
    }
    LUI_ASSERT(allocator->free != NULL);
    allocator->free(allocator->user, ptr, size, align);
}
