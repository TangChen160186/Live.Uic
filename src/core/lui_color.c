#include "lui/lui_color.h"

static uint8_t color_to_u8(float value) {
    if (value <= 0.0f) {
        return 0;
    }
    if (value >= 1.0f) {
        return 255;
    }
    return (uint8_t)(value * 255.0f + 0.5f);
}

lui_color lui_color_from_rgba8(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    const float inv = 1.0f / 255.0f;
    return lui_color_rgba_f((float)r * inv, (float)g * inv, (float)b * inv,
                            (float)a * inv);
}

uint32_t lui_color_to_rgba8(lui_color c) {
    uint32_t r = color_to_u8(c.r);
    uint32_t g = color_to_u8(c.g);
    uint32_t b = color_to_u8(c.b);
    uint32_t a = color_to_u8(c.a);
    return (r << 24) | (g << 16) | (b << 8) | a;
}
