#include "lui/lui_text.h"

#include "lui/lui_context.h"
#include "lui/lui_utf8.h"

#include <string.h>

static const lui_font_iface* text_iface(struct lui_context* ctx) {
    return lui_font_iface_for(ctx);
}

static size_t line_bytes(const char* start, const char* end) {
    size_t bytes = (size_t)(end - start);
    if (bytes > 0 && start[bytes - 1] == '\r') {
        bytes -= 1;
    }
    return bytes;
}

static uint32_t count_valid_codepoints(const char* text, size_t bytes) {
    uint32_t count = 0;
    size_t offset = 0;
    while (offset < bytes) {
        uint32_t codepoint = 0;
        uint32_t consumed =
            lui_utf8_decode_n(text + offset, bytes - offset, &codepoint);
        if (consumed == 0) {
            offset += 1;
            continue;
        }
        count += 1;
        offset += consumed;
    }
    return count;
}

lui_vec2 lui_text_measure(struct lui_context* ctx, lui_font_id font,
                          const char* text) {
    if (!ctx || !text || !text[0]) {
        return lui_v2(0.0f, 0.0f);
    }

    const lui_font_iface* iface = text_iface(ctx);
    if (!iface || !iface->measure || !iface->line_height) {
        return lui_v2(0.0f, 0.0f);
    }

    float line_height = iface->line_height(font);
    if (line_height <= 0.0f) {
        line_height = 16.0f;
    }

    float width = 0.0f;
    uint32_t lines = 0;
    const char* p = text;
    while (*p) {
        const char* start = p;
        while (*p && *p != '\n') {
            p += 1;
        }
        size_t bytes = line_bytes(start, p);
        lui_vec2 size = iface->measure(font, start, bytes);
        if (size.x > width) {
            width = size.x;
        }
        lines += 1;
        if (*p == '\n') {
            p += 1;
        }
    }

    return lui_v2(width, (float)lines * line_height);
}

uint32_t lui_text_glyph_count(struct lui_context* ctx, lui_font_id font,
                              const char* text) {
    if (!ctx || !text || !text[0]) {
        return 0;
    }

    LUI_UNUSED(font);
    uint32_t count = 0;
    const char* p = text;
    while (*p) {
        const char* start = p;
        while (*p && *p != '\n') {
            p += 1;
        }
        count += count_valid_codepoints(start, line_bytes(start, p));
        if (*p == '\n') {
            p += 1;
        }
    }
    return count;
}

uint32_t lui_text_layout(struct lui_context* ctx, lui_font_id font,
                         const char* text, lui_rect rect, lui_text_align align,
                         lui_glyph* glyphs, uint32_t capacity) {
    if (!ctx || !text || !text[0] || !glyphs || capacity == 0) {
        return 0;
    }

    const lui_font_iface* iface = text_iface(ctx);
    if (!iface || !iface->measure || !iface->glyphs || !iface->line_height) {
        return 0;
    }

    uint32_t needed = lui_text_glyph_count(ctx, font, text);
    if (needed == 0 || needed > capacity) {
        return 0;
    }

    float line_height = iface->line_height(font);
    if (line_height <= 0.0f) {
        line_height = 16.0f;
    }
    float available = rect.w > 0.0f ? rect.w : 0.0f;

    uint32_t written = 0;
    uint32_t line = 0;
    const char* p = text;
    while (*p) {
        const char* start = p;
        while (*p && *p != '\n') {
            p += 1;
        }
        size_t bytes = line_bytes(start, p);

        float width = iface->measure(font, start, bytes).x;
        float offset = 0.0f;
        if (width < available) {
            float free_space = available - width;
            if (align == LUI_TEXT_ALIGN_CENTER) {
                offset = free_space * 0.5f;
            } else if (align == LUI_TEXT_ALIGN_RIGHT) {
                offset = free_space;
            }
        }

        if (bytes > 0) {
            uint32_t produced = iface->glyphs(
                font, start, bytes,
                lui_v2(rect.x + offset, rect.y + (float)line * line_height),
                glyphs + written, capacity - written);
            if (produced == 0) {
                return 0;
            }
            written += produced;
        }

        line += 1;
        if (*p == '\n') {
            p += 1;
        }
    }

    return written == needed ? written : 0;
}
