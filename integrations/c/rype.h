#ifndef RYPE_API_H
#define RYPE_API_H
#include <stdint.h>

// ABI 1. UTF-8, null terminated. A null argument is NILE. Free a non-null
// result with the same library's rype_free, even when the call failed.
enum {
    RYPE_NIL = 0, RYPE_INT = 1, RYPE_STRING = 2, RYPE_VOID = 3,
    RYPE_NOT_FOUND = -1, RYPE_ARITY = -2, RYPE_ARGUMENT = -3,
    RYPE_RESULT = -4, RYPE_RUNTIME = -5
};
typedef int32_t (*rype_call_fn)(const char *, int32_t, const char *const *, char **);
typedef void (*rype_free_fn)(char *);
typedef const char *(*rype_exports_fn)(void);

#if !defined(RYPE_DYNAMIC)
#ifdef __cplusplus
extern "C" {
#endif
#if defined(RYPE_STATIC)
#define RYPE_API
#elif defined(_WIN32) && defined(RYPE_LIBRARY)
#define RYPE_API __declspec(dllexport)
#elif defined(_WIN32)
#define RYPE_API __declspec(dllimport)
#elif defined(__GNUC__) || defined(__clang__)
#define RYPE_API __attribute__((visibility("default")))
#else
#define RYPE_API
#endif
RYPE_API int32_t rype_call(const char *name, int32_t count, const char *const *args, char **out);
RYPE_API void rype_free(char *out);
RYPE_API const char *rype_exports(void); // borrowed, newline-delimited Name/arity
#ifdef __cplusplus
}
#endif

#else
// Define RYPE_DYNAMIC before including this header to open by path.
#include <string.h>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif
typedef struct rype_library {
#ifdef _WIN32
    HMODULE handle;
#else
    void *handle;
#endif
    rype_call_fn call;
    rype_free_fn release;
    rype_exports_fn exports;
} rype_library;

static inline void rype_close(rype_library *lib) {
#ifdef _WIN32
    if (lib->handle) FreeLibrary(lib->handle);
#else
    if (lib->handle) dlclose(lib->handle);
#endif
    memset(lib, 0, sizeof *lib);
}
#ifdef _WIN32
static inline int rype_open(rype_library *lib, const wchar_t *filename) {
    if (!filename || !*filename || !lib || lib->handle) return 0;
    DWORD length = GetFullPathNameW(filename, 0, NULL, NULL);
    if (!length) return 0;
    wchar_t *absolute = (wchar_t *)HeapAlloc(GetProcessHeap(), 0, length * sizeof(wchar_t));
    if (!absolute) return 0;
    DWORD n = GetFullPathNameW(filename, length, absolute, NULL);
    if (n && n < length)
        lib->handle = LoadLibraryExW(absolute, NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    HeapFree(GetProcessHeap(), 0, absolute);
    if (!lib->handle) return 0;
    lib->call = (rype_call_fn)(void *)GetProcAddress(lib->handle, "rype_call");
    lib->release = (rype_free_fn)(void *)GetProcAddress(lib->handle, "rype_free");
    lib->exports = (rype_exports_fn)(void *)GetProcAddress(lib->handle, "rype_exports");
#else
static inline int rype_open(rype_library *lib, const char *filename) {
    // Require an explicit path, bypassing the dynamic linker's search list.
    if (!filename || !strchr(filename, '/') || !lib || lib->handle) return 0;
    lib->handle = dlopen(filename, RTLD_NOW | RTLD_LOCAL);
    if (!lib->handle) return 0;
    lib->call = (rype_call_fn)dlsym(lib->handle, "rype_call");
    lib->release = (rype_free_fn)dlsym(lib->handle, "rype_free");
    lib->exports = (rype_exports_fn)dlsym(lib->handle, "rype_exports");
#endif
    if (lib->call && lib->release && lib->exports) return 1;
    rype_close(lib);
    return 0;
}
#endif
#endif
