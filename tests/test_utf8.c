#include "lui_test.h"

#include "lui/lui_utf8.h"

#include <string.h>

static void check_decode(const char* text, uint32_t expected_cp,
                         uint32_t expected_bytes) {
    uint32_t codepoint = 0;
    uint32_t bytes = lui_utf8_decode(text, &codepoint);
    LUI_TEST_CHECK(bytes == expected_bytes);
    if (expected_bytes != 0) {
        LUI_TEST_CHECK(codepoint == expected_cp);
    }
}

static void test_decode_valid(void) {
    check_decode("A", 0x41, 1);
    check_decode("\xC3\xA9", 0xE9, 2);          /* é */
    check_decode("\xE4\xB8\xAD", 0x4E2D, 3);    /* 中 */
    check_decode("\xF0\x9F\x98\x80", 0x1F600, 4); /* 😀 */
    check_decode("", 0, 0);
}

static void test_decode_invalid(void) {
    check_decode("\xC0\x80", 0, 0);             /* overlong 2 字节 */
    check_decode("\xE0\x80\x80", 0, 0);         /* overlong 3 字节 */
    check_decode("\xF0\x80\x80\x80", 0, 0);     /* overlong 4 字节 */
    check_decode("\xED\xA0\x80", 0, 0);         /* surrogate */
    check_decode("\xF4\x90\x80\x80", 0, 0);     /* > U+10FFFF */
    check_decode("\xE4\xB8", 0, 0);             /* 截断 */
    check_decode("\x80", 0, 0);                 /* 孤立续字节 */
    check_decode("\xFF", 0, 0);                 /* 非法首字节 */
}

static void test_decode_bounded(void) {
    const char* text = "\xE4\xB8\xAD";
    uint32_t codepoint = 0;
    LUI_TEST_CHECK(lui_utf8_decode_n(text, 3, &codepoint) == 3);
    LUI_TEST_CHECK(codepoint == 0x4E2D);
    LUI_TEST_CHECK(lui_utf8_decode_n(text, 2, &codepoint) == 0);
}

static void test_encode(void) {
    char out[4];

    LUI_TEST_CHECK(lui_utf8_encode(0x24, out) == 1);
    LUI_TEST_CHECK(out[0] == '$');
    LUI_TEST_CHECK(lui_utf8_encode(0xA2, out) == 2);
    LUI_TEST_CHECK((unsigned char)out[0] == 0xC2);
    LUI_TEST_CHECK((unsigned char)out[1] == 0xA2);
    LUI_TEST_CHECK(lui_utf8_encode(0x20AC, out) == 3);
    LUI_TEST_CHECK((unsigned char)out[0] == 0xE2);
    LUI_TEST_CHECK(lui_utf8_encode(0x1F600, out) == 4);
    LUI_TEST_CHECK((unsigned char)out[0] == 0xF0);

    LUI_TEST_CHECK(lui_utf8_encode(0xD800, out) == 0);
    LUI_TEST_CHECK(lui_utf8_encode(0x110000, out) == 0);
}

static void test_encode_roundtrip(void) {
    const uint32_t points[] = {0x24, 0xA2, 0x20AC, 0x4E2D, 0x1F600};
    for (size_t i = 0; i < LUI_ARRAY_COUNT(points); ++i) {
        char bytes[4];
        uint32_t encoded = lui_utf8_encode(points[i], bytes);
        LUI_TEST_CHECK(encoded >= 1 && encoded <= 4);

        uint32_t decoded = 0;
        LUI_TEST_CHECK(lui_utf8_decode_n(bytes, encoded, &decoded) == encoded);
        LUI_TEST_CHECK(decoded == points[i]);
    }
}

static void test_next_and_count(void) {
    const char* text = "A\xC3\xA9\xE4\xB8\xAD";
    const char* cursor = text;
    uint32_t expected[] = {0x41, 0xE9, 0x4E2D};
    uint32_t index = 0;
    while (*cursor) {
        uint32_t codepoint = 0;
        uint32_t consumed = lui_utf8_next(&cursor, &codepoint);
        LUI_TEST_CHECK(consumed > 0);
        LUI_TEST_CHECK(codepoint == expected[index]);
        index += 1;
    }
    LUI_TEST_CHECK(index == 3);
    LUI_TEST_CHECK(lui_utf8_count(text) == 3);
    LUI_TEST_CHECK(lui_utf8_count("\xFF" "A") == 1);

    const char* invalid = "\xFF" "A";
    uint32_t skipped = 0;
    LUI_TEST_CHECK(lui_utf8_next(&invalid, &skipped) == 0);
    LUI_TEST_CHECK(*invalid == 'A');
}

void lui_test_utf8(void) {
    test_decode_valid();
    test_decode_invalid();
    test_decode_bounded();
    test_encode();
    test_encode_roundtrip();
    test_next_and_count();
}
