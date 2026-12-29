#include <stdint.h>

// Build this as a separate DLL so the host cannot inline the reference.
__declspec(dllexport) int32_t c_Add(int64_t a, int64_t b, int64_t *out) {
    if (!out || (b > 0 && a > INT64_MAX - b) || (b < 0 && a < INT64_MIN - b))
        return 1;
    *out = a + b;
    return 0;
}
