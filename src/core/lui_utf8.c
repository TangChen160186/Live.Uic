#include "lui/lui_utf8.h"

#include <string.h>

static bool continuation(unsigned char byte) {
    return (byte & 0xC0u) == 0x80u;
}

uint32_t lui_utf8_decode_n(const char* s, size_t bytes, uint32_t* codepoint) {
    if (!s || bytes == 0) {
        return 0;
    }

    const unsigned char* p = (const unsigned char*)s;
    unsigned char first = p[0];
    if (first < 0x80u) {
        if (codepoint) {
            *codepoint = first;
        }
        return 1;
    }

    uint32_t need;
    uint32_t value;
    uint32_t minimum;
    if ((first & 0xE0u) == 0xC0u) {
        need = 1;
        value = first & 0x1Fu;
        minimum = 0x80u;
    } else if ((first & 0xF0u) == 0xE0u) {
        need = 2;
        value = first & 0x0Fu;
        minimum = 0x800u;
    } else if ((first & 0xF8u) == 0xF0u) {
        need = 3;
        value = first & 0x07u;
        minimum = 0x10000u;
    } else {
        return 0;
    }

    if (bytes <= need) {
        return 0;
    }

    for (uint32_t i = 1; i <= need; ++i) {
        if (!continuation(p[i])) {
            return 0;
        }
        value = (value << 6) | (uint32_t)(p[i] & 0x3Fu);
    }

    if (value < minimum || value > 0x10FFFFu) {
        return 0;
    }
    if (value >= 0xD800u && value <= 0xDFFFu) {
        return 0;
    }

    if (codepoint) {
        *codepoint = value;
    }
    return need + 1;
}

uint32_t lui_utf8_decode(const char* s, uint32_t* codepoint) {
    if (!s) {
        return 0;
    }
    return lui_utf8_decode_n(s, strlen(s), codepoint);
}

uint32_t lui_utf8_next(const char** cursor, uint32_t* codepoint) {
    if (!cursor || !*cursor || !**cursor) {
        return 0;
    }

    uint32_t consumed = lui_utf8_decode(*cursor, codepoint);
    if (consumed) {
        *cursor += consumed;
        return consumed;
    }

    /* 非法字节：跳过 1 字节，保证遍历继续。 */
    (*cursor) += 1;
    return 0;
}

uint32_t lui_utf8_encode(uint32_t codepoint, char out[4]) {
    if (!out) {
        return 0;
    }
    if (codepoint > 0x10FFFFu || (codepoint >= 0xD800u && codepoint <= 0xDFFFu)) {
        return 0;
    }

    if (codepoint < 0x80u) {
        out[0] = (char)codepoint;
        return 1;
    }
    if (codepoint < 0x800u) {
        out[0] = (char)(0xC0u | (codepoint >> 6));
        out[1] = (char)(0x80u | (codepoint & 0x3Fu));
        return 2;
    }
    if (codepoint < 0x10000u) {
        out[0] = (char)(0xE0u | (codepoint >> 12));
        out[1] = (char)(0x80u | ((codepoint >> 6) & 0x3Fu));
        out[2] = (char)(0x80u | (codepoint & 0x3Fu));
        return 3;
    }

    out[0] = (char)(0xF0u | (codepoint >> 18));
    out[1] = (char)(0x80u | ((codepoint >> 12) & 0x3Fu));
    out[2] = (char)(0x80u | ((codepoint >> 6) & 0x3Fu));
    out[3] = (char)(0x80u | (codepoint & 0x3Fu));
    return 4;
}

size_t lui_utf8_count(const char* s) {
    if (!s) {
        return 0;
    }

    size_t count = 0;
    const char* cursor = s;
    while (*cursor) {
        uint32_t ignored = 0;
        if (lui_utf8_next(&cursor, &ignored)) {
            count += 1;
        }
    }
    return count;
}
