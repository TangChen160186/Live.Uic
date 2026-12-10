#include "lui_test.h"

#include "lui/lui_types.h"

#include <stdio.h>

int lui_test_failures = 0;

void lui_test_arena(void);
void lui_test_math(void);
void lui_test_color(void);
void lui_test_drawlist(void);
void lui_test_context(void);
void lui_test_node(void);
void lui_test_layout(void);
void lui_test_paint(void);
void lui_test_style(void);
void lui_test_utf8(void);
void lui_test_text(void);
void lui_test_widgets(void);
void lui_test_clip(void);
void lui_test_motion(void);
void lui_test_animation(void);
void lui_test_focus(void);
void lui_test_extensions(void);
void lui_test_perf(void);

typedef struct test_case {
    const char* name;
    void (*fn)(void);
} test_case;

int main(void) {
    const test_case cases[] = {
        {"arena", lui_test_arena},
        {"math", lui_test_math},
        {"color", lui_test_color},
        {"drawlist", lui_test_drawlist},
        {"context", lui_test_context},
        {"node", lui_test_node},
        {"layout", lui_test_layout},
        {"paint", lui_test_paint},
        {"style", lui_test_style},
        {"utf8", lui_test_utf8},
        {"text", lui_test_text},
        {"widgets", lui_test_widgets},
        {"clip", lui_test_clip},
        {"motion", lui_test_motion},
        {"animation", lui_test_animation},
        {"focus", lui_test_focus},
        {"extensions", lui_test_extensions},
        {"perf", lui_test_perf},
    };

    int failed_cases = 0;
    for (size_t i = 0; i < LUI_ARRAY_COUNT(cases); ++i) {
        int before = lui_test_failures;
        printf("[ RUN ] %s\n", cases[i].name);
        cases[i].fn();
        if (lui_test_failures == before) {
            printf("[ OK  ] %s\n", cases[i].name);
        } else {
            printf("[FAIL ] %s\n", cases[i].name);
            ++failed_cases;
        }
    }

    printf("\n%zu test function(s), %d failed, %d check failure(s)\n",
           LUI_ARRAY_COUNT(cases), failed_cases, lui_test_failures);
    return lui_test_failures ? 1 : 0;
}
