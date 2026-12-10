#include "lui/lui_font.h"

#include "lui/lui_utf8.h"

#define DEBUG_LINE_HEIGHT 16.0f

static float debug_advance(uint32_t codepoint) {
    return codepoint < 0x80u ? 8.0f : 16.0f;
}

static float debug_line_height(lui_font_id font) {
    LUI_UNUSED(font);
    return DEBUG_LINE_HEIGHT;
}

static lui_vec2 debug_measure(lui_font_id font, const char* text,
                              size_t bytes) {
    LUI_UNUSED(font);
    if (!text || bytes == 0) {
        return lui_v2(0.0f, 0.0f);
    }

    float width = 0.0f;
    size_t offset = 0;
    while (offset < bytes) {
        uint32_t codepoint = 0;
        uint32_t consumed =
            lui_utf8_decode_n(text + offset, bytes - offset, &codepoint);
        if (consumed == 0) {
            offset += 1;
            continue;
        }
        width += debug_advance(codepoint);
        offset += consumed;
    }
    return lui_v2(width, DEBUG_LINE_HEIGHT);
}

static uint32_t debug_glyph_count(const char* text, size_t bytes) {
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

static uint32_t debug_glyphs(lui_font_id font, const char* text, size_t bytes,
                             lui_vec2 origin, lui_glyph* out,
                             uint32_t capacity) {
    LUI_UNUSED(font);
    if (!text || bytes == 0) {
        return 0;
    }

    uint32_t needed = debug_glyph_count(text, bytes);
    if (needed == 0 || needed > capacity || !out) {
        return 0;
    }

    uint32_t written = 0;
    float x = origin.x;
    size_t offset = 0;
    while (offset < bytes) {
        uint32_t codepoint = 0;
        uint32_t consumed =
            lui_utf8_decode_n(text + offset, bytes - offset, &codepoint);
        if (consumed == 0) {
            offset += 1;
            continue;
        }

        float width = debug_advance(codepoint);
        out[written].rect = lui_rect_make(x, origin.y, width, DEBUG_LINE_HEIGHT);
        out[written].uv = lui_rect_make(0.0f, 0.0f, 0.0f, 0.0f);
        written += 1;
        x += width;
        offset += consumed;
    }
    return written;
}

static lui_texture_id debug_texture(lui_font_id font) {
    LUI_UNUSED(font);
    return LUI_TEXTURE_NONE;
}

static const lui_font_iface DEBUG_IFACE = {
    "debug",
    debug_line_height,
    debug_measure,
    debug_glyphs,
    debug_texture,
};

const lui_font_iface* lui_font_debug_iface(void) { return &DEBUG_IFACE; }
