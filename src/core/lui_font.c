#include "lui/lui_font.h"

#include "lui/lui_context.h"

const lui_font_iface* lui_font_default_iface(void) {
    return lui_font_debug_iface();
}

lui_font_id lui_font_default_id(void) { return LUI_FONT_DEBUG; }

const lui_font_iface* lui_font_iface_for(const struct lui_context* ctx) {
    if (ctx && ctx->font) {
        return ctx->font;
    }
    return lui_font_default_iface();
}
