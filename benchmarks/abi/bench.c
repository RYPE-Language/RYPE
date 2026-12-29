#define RYPE_DYNAMIC
#include "../../integrations/c/rype.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

enum { INPUTS = 256, CALLS = 1000000, TRIALS = 9 };
typedef int32_t (*add_fn)(int64_t, int64_t, int64_t *);
typedef struct {
    int64_t a, b, sum;
    char left[24], right[24], expected[24];
    const char *args[2];
} Input;
static Input inputs[INPUTS];
static rype_library library;

static void prepare(void) {
    for (int i = 0; i < INPUTS; ++i) {
        Input *p = &inputs[i];
        p->a = 173 * i - 12345;
        p->b = 6789 - 71 * i;
        p->sum = p->a + p->b;
        snprintf(p->left, sizeof p->left, "%" PRId64, p->a);
        snprintf(p->right, sizeof p->right, "%" PRId64, p->b);
        snprintf(p->expected, sizeof p->expected, "%" PRId64, p->sum);
        p->args[0] = p->left;
        p->args[1] = p->right;
    }
}

static int run(add_fn add, int calls) {
    for (int i = 0; i < calls; ++i) {
        const Input *p = &inputs[i % INPUTS];
        if (add) {
            int64_t value = 0;
            if (add(p->a, p->b, &value) || value != p->sum) return 0;
        } else {
            char *text = NULL;
            int32_t kind = library.call("Add", 2, p->args, &text);
            int ok = kind == RYPE_INT && text && !strcmp(text, p->expected);
            if (text) library.release(text);
            if (!ok) return 0;
        }
    }
    return 1;
}

static int compare(const void *lhs, const void *rhs) {
    double a = *(const double *)lhs, b = *(const double *)rhs;
    return (a > b) - (a < b);
}

static int measure(add_fn native, add_fn typed) {
    const char *names[] = {"C DLL", "RYPE typed", "RYPE text"};
    add_fn methods[] = {native, typed, NULL};
    double times[3][TRIALS];
    LARGE_INTEGER frequency, start, end;
    QueryPerformanceFrequency(&frequency);
    prepare();
    // Trial -1 warms each path. Rotate the first method every trial.
    for (int t = -1; t < TRIALS; ++t) {
        for (int i = 0; i < 3; ++i) {
            int m = (t + i + 3) % 3;
            QueryPerformanceCounter(&start);
            if (!run(methods[m], t < 0 ? 10000 : CALLS)) {
                fprintf(stderr, "%s returned an incorrect result\n", names[m]);
                return 1;
            }
            QueryPerformanceCounter(&end);
            if (t >= 0)
                times[m][t] = (end.QuadPart - start.QuadPart) * 1e9 / frequency.QuadPart / CALLS;
        }
    }
    printf("Median of %d trials, %d checked calls per trial\n", TRIALS, CALLS);
    for (int m = 0; m < 3; ++m) {
        qsort(times[m], TRIALS, sizeof(double), compare);
        printf("%-12s %8.2f ns/call\n", names[m], times[m][TRIALS / 2]);
    }
    return 0;
}

int wmain(int argc, wchar_t **argv) {
    if (argc != 3 || !rype_open(&library, argv[1])) {
        fputs("Pass the RYPE and C DLL paths to bench.exe\n", stderr);
        return 1;
    }
    HMODULE dll = LoadLibraryExW(argv[2], NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    add_fn native = dll ? (add_fn)(void *)GetProcAddress(dll, "c_Add") : NULL;
    add_fn typed = (add_fn)(void *)GetProcAddress(library.handle, "rype_native_Add");
    int status = 1;
    if (native && typed) status = measure(native, typed);
    else fprintf(stderr, "Missing %s export\n", native ? "rype_native_Add" : "c_Add");
    if (dll) FreeLibrary(dll);
    rype_close(&library);
    return status;
}
