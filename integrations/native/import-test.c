// Windows test fixture for RYPE's direct C imports.
#include <stdint.h>
#include <string.h>
#define EXPORT __declspec(dllexport)

static uint64_t state;
EXPORT void *State(void) { return &state; }
EXPORT void Set(void *p, uint64_t value) { *(uint64_t *)p = value; }
EXPORT uint64_t Read(void *p) { return *(uint64_t *)p; }
EXPORT uint8_t InvalidBool(void) { return 2; }
EXPORT int32_t CopyText(const char *s, size_t n, uint8_t *out, size_t capacity) {
    if (n > capacity || n > INT32_MAX) return -1;
    memcpy(out, s, n);
    return (int32_t)n;
}
