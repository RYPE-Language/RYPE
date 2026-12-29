// Link the Example library or define RYPE_DYNAMIC to load by path.
#include "rype.h"
#include <stdio.h>
#include <string.h>

static int verify(rype_call_fn call, rype_free_fn release, rype_exports_fn exports) {
    const char *names = exports(); // borrowed until the library is unloaded
    if (!names || !strstr(names, "Add/2\n")) {
        fputs("Missing Add/2 export\n", stderr);
        return 1;
    }
    static const struct {
        const char *name;
        int32_t count;
        const char *args[2];
        int32_t kind;
        const char *expected;
    } tests[] = {
        {"Add",      2, {"20", "22"},                 RYPE_INT,       "42"},
        {"Greeting", 1, {"RYPE"},                     RYPE_STRING,    "Hello, RYPE!"},
        {"Divide",   2, {"1", "0"},                   RYPE_NIL,       NULL},
        {"Add",      2, {NULL, "2"},                  RYPE_NIL,       NULL},
        {"Greeting", 1, {"🍌"},                       RYPE_STRING,    "Hello, 🍌!"},
        {"Add",      2, {"9223372036854775807", "0"}, RYPE_INT,       "9223372036854775807"},
        {"Missing",  0, {NULL},                       RYPE_NOT_FOUND, NULL},
        {"Add",      1, {"20"},                       RYPE_ARITY,     NULL},
        {"Greeting", 1, {"\xff"},                     RYPE_ARGUMENT,  NULL},
        {"Divide",   2, {"-7", "3"},                  RYPE_INT,       "-2"}
    };
    for (size_t i = 0; i < sizeof tests / sizeof *tests; ++i) {
        char *out = NULL;
        int32_t kind = call(tests[i].name, tests[i].count, tests[i].args, &out);
        int ok = kind == tests[i].kind;
        if (tests[i].expected) ok = ok && out && !strcmp(out, tests[i].expected);
        if (kind < 0) ok = ok && out && *out;
        if (!ok) fprintf(stderr, "%s returned kind %d, text %s\n",
                         tests[i].name, (int)kind, out ? out : "(null)");
        if (out) release(out);
        if (!ok) return 1;
    }
    puts("C checks passed");
    return 0;
}

#ifdef RYPE_DYNAMIC
#ifdef _WIN32
int wmain(int argc, wchar_t **argv) {
#else
int main(int argc, char **argv) {
#endif
    rype_library library = {0};
    if (argc != 2 || !rype_open(&library, argv[1])) {
        fputs("Pass a path to the Example shared library\n", stderr);
        return 1;
    }
    int result = verify(library.call, library.release, library.exports);
    rype_close(&library);
    return result;
}
#else
int main(void) {
    return verify(rype_call, rype_free, rype_exports);
}
#endif
