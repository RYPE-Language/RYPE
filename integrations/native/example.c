#include "Native.native.h"
#include "../c/rype.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Keep checks active in release builds.
#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "Line %d failed: %s\n", __LINE__, #expr); exit(1); \
} } while (0)

static void numbers(void) {
    int64_t sum = 0;
    CHECK(rype_native_Sum(INT8_MIN, UINT8_MAX, INT16_MIN, UINT16_MAX,
                          INT32_MIN, UINT32_MAX, &sum) == 0);
    CHECK(sum == (int64_t)INT32_MAX + INT16_MAX + INT8_MAX);
    uint64_t wide = 0;
    CHECK(rype_native_Unsigned(UINT64_MAX, &wide) == 0 && wide == UINT64_MAX);

    double product = 0;
    CHECK(rype_native_Scale(1.5f, 28.0, &product) == 0 && product == 42);
    CHECK(rype_native_Scale(INFINITY, 1, &product) == -3 && product == 42);
    CHECK(rype_native_Scale(1, NAN, &product) == -3 && product == 42);
    uint8_t flag = 0;
    CHECK(rype_native_Flag(1, &flag) == 0 && flag == 1);
    CHECK(rype_native_Flag(2, &flag) == -3 && flag == 1);
    CHECK(rype_native_Flag(0, &flag) == 0 && flag == 0);
}

static void views(void) {
    const char raw[] = {'A', 0, '\xff'};
    uint8_t byte = 42;
    CHECK(rype_native_ByteAt(raw, sizeof raw, 1, &byte) == 0 && byte == 0);
    CHECK(rype_native_ByteAt(raw, sizeof raw, 2, &byte) == 0 && byte == 255);
    CHECK(rype_native_ByteAt(NULL, 0, 0, &byte) == 1 && byte == 255);
    CHECK(rype_native_ByteAt(NULL, 1, 0, &byte) == -3 && byte == 255);
    CHECK(rype_native_ByteAt(raw, SIZE_MAX, 0, &byte) == -3 && byte == 255);

    uint8_t data[] = {10, 20, 30, 40};
    int64_t count = -1;
    CHECK(rype_native_SetFirst(data + 1, 2, 42, &count) == 0 && count == 2);
    CHECK(data[1] == 42 && data[2] == 30);
    CHECK(rype_native_Clear(data + 1, 2) == 0);
    CHECK(data[0] == 10 && data[1] == 0 && data[2] == 0 && data[3] == 40);
    CHECK(rype_native_SetFirst(NULL, 1, 0, &count) == -3 && count == 2);
    CHECK(rype_native_SetFirst(NULL, 0, 0, &count) == 0 && count == 0);
    CHECK(rype_native_Clear(NULL, 0) == 0);

    void *context = NULL;
    CHECK(rype_native_Echo(data, &context) == 0 && context == data);
    CHECK(rype_native_Echo(NULL, &context) == 0 && context == NULL);
}

static void failures(void) {
    int64_t out = 17;
    CHECK(rype_native_Add(20, 22, NULL) == RYPE_NATIVE_ARGUMENT);
    CHECK(rype_native_Add(INT64_MAX, 1, &out) == RYPE_NATIVE_NIL && out == 17);
    CHECK(rype_native_Fail(0, &out) == RYPE_NATIVE_NIL && out == 17);
    CHECK(rype_native_Fail(1, &out) == RYPE_NATIVE_RESULT && out == 17);
    CHECK(rype_native_Fail(2, &out) == RYPE_NATIVE_RUNTIME && out == 17);
    CHECK(rype_native_Next(41, &out) == RYPE_NATIVE_OK && out == 42);
}

static unsigned __stdcall text_calls(void *ready) {
    const char *args[] = {"41"};
    CHECK(WaitForSingleObject(ready, 10000) == WAIT_OBJECT_0);
    for (int i = 0; i < 2000; ++i) {
        char *out = NULL;
        int32_t kind = rype_call("Next", 1, args, &out);
        int ok = kind == RYPE_INT && out && !strcmp(out, "42");
        if (out) rype_free(out);
        CHECK(ok);
    }
    return 0;
}

static void both_interfaces(void) {
    const char *exports = rype_exports();
    CHECK(exports && strstr(exports, "Next/1\n") && strstr(exports, "ByteAt/2\n"));
    CHECK(!strstr(exports, "Echo/") && !strstr(exports, "SetFirst/"));
    HANDLE ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    CHECK(ready);
    HANDLE worker = (HANDLE)_beginthreadex(NULL, 0, text_calls, ready, 0, NULL);
    CHECK(worker && SetEvent(ready));
    for (int i = 0; i < 2000; ++i) {
        int64_t out;
        CHECK(rype_native_Next(i, &out) == 0 && out == i + 1);
    }
    CHECK(WaitForSingleObject(worker, 10000) == WAIT_OBJECT_0);
    CloseHandle(worker);
    CloseHandle(ready);
}

int main(void) {
    int64_t answer;
    CHECK(rype_native_Add(20, 22, &answer) == 0 && answer == 42);
    numbers();
    views();
    failures();
    both_interfaces();
    puts("20 + 22 = 42. Native and text interface checks passed.");
    return 0;
}
