// Windows x64 Node-API adapter. Resolve the stable ABI once per process so
// building against an installed node.exe needs neither headers nor node.lib.
#define RYPE_DYNAMIC
#include "../c/rype.h"
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef struct napi_env__ *Env;
typedef struct napi_value__ *Value;
typedef struct napi_callback_info__ *Info;
typedef Value (*Callback)(Env, Info);
typedef void (*Finalizer)(Env, void *, void *);

#define API(X) \
    X(get_cb_info, Env, Info, size_t *, Value *, Value *, void **) \
    X(create_function, Env, const char *, size_t, Callback, void *, Value *) \
    X(add_finalizer, Env, Value, void *, Finalizer, void *, void **) \
    X(typeof, Env, Value, int *) \
    X(get_value_string_utf16, Env, Value, wchar_t *, size_t, size_t *) \
    X(get_value_string_utf8, Env, Value, char *, size_t, size_t *) \
    X(create_string_utf8, Env, const char *, size_t, Value *) \
    X(create_int64, Env, int64_t, Value *) \
    X(create_bigint_int64, Env, int64_t, Value *) \
    X(get_null, Env, Value *) \
    X(get_undefined, Env, Value *) \
    X(throw_error, Env, const char *, const char *)

#define DECLARE(name, ...) typedef int (*name##_fn)(__VA_ARGS__); static name##_fn napi_##name;
API(DECLARE)

static BOOL CALLBACK resolve(PINIT_ONCE once, void *parameter, void **context) {
    HMODULE node = GetModuleHandleW(NULL);
    (void)once; (void)parameter; (void)context;
#define LOAD(name, ...) \
    napi_##name = (name##_fn)(void *)GetProcAddress(node, "napi_" #name); \
    if (!napi_##name) return FALSE;
    API(LOAD)
    return TRUE;
}

static Value fail(Env env, const char *message) {
    napi_throw_error(env, NULL, message);
    return NULL;
}

static Value convert(Env env, int32_t kind, const char *out) {
    Value value = NULL;
    int status;
    if (kind < 0) return fail(env, out ? out : "RYPE call failed");
    if (kind == RYPE_NIL) status = napi_get_null(env, &value);
    else if (kind == RYPE_VOID) status = napi_get_undefined(env, &value);
    else if (kind == RYPE_STRING && out) status = napi_create_string_utf8(env, out, SIZE_MAX, &value);
    else if (kind == RYPE_INT && out) {
        char *end;
        errno = 0;
        int64_t n = strtoll(out, &end, 10);
        if (errno || end == out || *end) return fail(env, "Invalid integer from RYPE");
        const int64_t safe = INT64_C(9007199254740991);
        status = n < -safe || n > safe ? napi_create_bigint_int64(env, n, &value)
                                       : napi_create_int64(env, n, &value);
    } else return fail(env, "Invalid RYPE result");
    return status ? fail(env, "Cannot convert RYPE result") : value;
}

// The JS wrapper uses zero arguments for close, null for exports and a
// string function name followed by string or null arguments for calls.
static Value dispatch(Env env, Info info) {
    Value local[16], *values = local, result = NULL;
    size_t count = 16;
    void *data;
    if (napi_get_cb_info(env, info, &count, local, NULL, &data) || count > INT32_MAX)
        return fail(env, "Invalid RYPE arguments");
    rype_library *lib = data;
    if (!count) {
        rype_close(lib);
        napi_get_undefined(env, &result);
        return result;
    }
    if (!lib->handle) return fail(env, "RYPE library is closed");
    if (count > 16) {
        values = malloc(count * sizeof *values);
        if (!values) return fail(env, "Out of memory");
        if (napi_get_cb_info(env, info, &count, values, NULL, NULL)) {
            free(values);
            return fail(env, "Cannot read RYPE arguments");
        }
    }

    // Keep short calls on the stack. Larger inputs share a single UTF-8 buffer.
    const char *local_args[16], **args = local_args;
    char local_bytes[1024], *bytes = local_bytes;
    size_t size = 0, n;
    for (size_t i = 0; i < count; ++i) {
        int type;
        if (napi_typeof(env, values[i], &type)) goto invalid;
        if (type == 1) { // napi_null
            if (i == 0) {
                result = convert(env, RYPE_STRING, lib->exports());
                goto done;
            }
            values[i] = NULL;
        } else {
            if (napi_get_value_string_utf8(env, values[i], NULL, 0, &n) || n >= SIZE_MAX - size)
                goto invalid;
            size += n + 1;
        }
    }
    if (count > 16) args = malloc(count * sizeof *args);
    if (size > sizeof local_bytes) bytes = malloc(size);
    if (!args || !bytes) {
        result = fail(env, "Out of memory");
        goto done;
    }
    char *p = bytes;
    for (size_t i = 0; i < count; ++i) {
        args[i] = values[i] ? p : NULL;
        if (!values[i]) continue;
        if (napi_get_value_string_utf8(env, values[i], p, size, &n) || memchr(p, 0, n)) goto invalid;
        p += n + 1;
        size -= n + 1;
    }
    char *out = NULL;
    int32_t kind = lib->call(args[0], (int32_t)count - 1, args + 1, &out);
    result = convert(env, kind, out);
    if (out) lib->release(out);
    goto done;
invalid:
    result = fail(env, "Expected UTF-8 strings without embedded NUL");
done:
    if (bytes != local_bytes) free(bytes);
    if (args != local_args) free(args);
    if (values != local) free(values);
    return result;
}

static void finalize(Env env, void *data, void *hint) {
    (void)env; (void)hint;
    rype_close(data);
    free(data);
}

static Value open_library(Env env, Info info) {
    Value file, callback;
    size_t count = 1, length;
    if (napi_get_cb_info(env, info, &count, &file, NULL, NULL) || count != 1 ||
        napi_get_value_string_utf16(env, file, NULL, 0, &length) || !length || length >= 32768)
        return fail(env, "Expected a DLL path");
    wchar_t *path = malloc((length + 1) * sizeof *path);
    if (!path) return fail(env, "Out of memory");
    rype_library *lib = calloc(1, sizeof *lib);
    int loaded = lib && !napi_get_value_string_utf16(env, file, path, length + 1, NULL)
                 && !wmemchr(path, 0, length) && rype_open(lib, path);
    free(path);
    if (!loaded) {
        free(lib);
        return fail(env, "Cannot open the requested RYPE DLL");
    }
    if (napi_create_function(env, "dispatch", SIZE_MAX, dispatch, lib, &callback) ||
        napi_add_finalizer(env, callback, lib, finalize, NULL, NULL)) {
        finalize(env, lib, NULL);
        return fail(env, "Cannot initialize RYPE library");
    }
    return callback;
}

__declspec(dllexport) Value napi_register_module_v1(Env env, Value exports) {
    static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
    Value open;
    (void)exports;
    if (!InitOnceExecuteOnce(&once, resolve, NULL, NULL)) return NULL;
    if (napi_create_function(env, "open", SIZE_MAX, open_library, NULL, &open))
        return fail(env, "Cannot initialize Node-API adapter");
    return open;
}
