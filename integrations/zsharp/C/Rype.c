/* Z# C interop v1, Windows x64. Link this module with the RYPE import library. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zsharp_c.h"
#include "rype.h"

/* The ZVM copies returned text immediately after zsharp_c_call_v1 returns.
   Keep one reply per calling thread until the next call or thread exit. */
static INIT_ONCE initialized = INIT_ONCE_STATIC_INIT;
static DWORD replies;

static VOID CALLBACK release_reply(void *p) {
    if (p) rype_free(p);
}

static BOOL CALLBACK init_replies(PINIT_ONCE once, PVOID arg, PVOID *ctx) {
    (void)once; (void)arg; (void)ctx;
    replies = FlsAlloc(release_reply);
    return replies != FLS_OUT_OF_INDEXES;
}

static int fail(char *error, size_t size, const char *message) {
    if (error && size) snprintf(error, size, "%s", message);
    return 0;
}

#define MAX_SAFE_INTEGER 9007199254740991LL
typedef char Decimal[24];

ZSHARP_C_EXPORT int zsharp_c_call_v1(
    uint32_t abi, const char *name, const ZSharpCValue *args, size_t count,
    ZSharpCValue *result, char *error, size_t size) {
    if (abi != ZSHARP_C_ABI_VERSION || !name || !result || (count && !args))
        return fail(error, size, "Unsupported Z# C ABI or invalid call");
    if (!InitOnceExecuteOnce(&initialized, init_replies, NULL, NULL))
        return fail(error, size, "Could not allocate RYPE result storage");
    void *previous = FlsGetValue(replies);
    if (previous) {
        if (!FlsSetValue(replies, NULL)) return fail(error, size, "Could not reset RYPE result");
        rype_free(previous);
    }

    /* Invoke also accepts qualified names such as "Counter.Step". */
    if (!strcmp(name, "Invoke")) {
        if (!count || args->type != ZSHARP_C_TEXT || !args->text)
            return fail(error, size, "Invoke expects a function name as its first argument");
        name = args->text;
        ++args;
        --count;
    }
    if (count > INT32_MAX) return fail(error, size, "Too many RYPE arguments");

    const char *local[8], **argv = local;
    Decimal scratch[8], *numbers = scratch;
    if (count > 8) {
        argv = malloc(count * (sizeof(*argv) + sizeof(*numbers)));
        if (!argv) return fail(error, size, "Out of memory");
        numbers = (Decimal *)(argv + count);
    }
    int ok = 0;
    char *out = NULL;
    for (size_t i = 0; i < count; ++i) {
        switch (args[i].type) {
        case ZSHARP_C_NULL:   argv[i] = NULL; break;
        case ZSHARP_C_TEXT:   argv[i] = args[i].text ? args[i].text : ""; break;
        case ZSHARP_C_STATUS: argv[i] = args[i].number ? "1" : "0"; break;
        case ZSHARP_C_NUMBER: {
            double n = args[i].number;
            if (!isfinite(n) || fabs(n) > MAX_SAFE_INTEGER || trunc(n) != n) {
                fail(error, size, "RYPE expects an exact integer. Pass larger values as decimal text.");
                goto done;
            }
            snprintf(numbers[i], sizeof(Decimal), "%lld", (long long)n);
            argv[i] = numbers[i];
            break;
        }
        default:
            fail(error, size, "Unsupported Z# argument type");
            goto done;
        }
    }

    int32_t kind = rype_call(name, (int32_t)count, argv, &out);
    *result = (ZSharpCValue){0};
    if (kind == RYPE_NIL || kind == RYPE_VOID) {
        result->type = ZSHARP_C_NULL;
    } else if (kind == RYPE_INT && out) {
        char *end;
        long long n = strtoll(out, &end, 10);
        if (end == out || *end || n < -MAX_SAFE_INTEGER || n > MAX_SAFE_INTEGER) {
            fail(error, size, "Integer outside the Z# C bridge's exact range. Return decimal text.");
            goto done;
        }
        result->type = ZSHARP_C_NUMBER;
        result->number = (double)n;
    } else if (kind == RYPE_STRING && out) {
        if (!FlsSetValue(replies, out)) {
            fail(error, size, "Could not retain RYPE text");
            goto done;
        }
        result->type = ZSHARP_C_TEXT;
        result->text = out;
        out = NULL;
    } else {
        fail(error, size, out ? out : "RYPE call failed");
        goto done;
    }
    ok = 1;
done:
    if (out) rype_free(out);
    if (argv != local) free(argv);
    return ok;
}
