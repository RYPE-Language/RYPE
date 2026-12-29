/* Embed the staged trial library exactly as the ABI 1 bridge does. */
#include "ZvmTrials.c"
#include "bridge.h"
#include <stdint.h>
#include <string.h>

int zsharp_rype_integer(const char *operation, const char *a, const char *b,
                        char *output, size_t capacity) {
    if (!operation || !a || !b || !output || capacity < 2) return 0;
    int64_t value;
    if (!strcmp(operation, "Remainder")) {
        /* Match RYPE's decimal sign rules. The magnitude fits in 32 bits
           before each multiply, so an overlong divisor cannot overflow. */
        int negative = *b == '-';
        if (negative || *b == '+') ++b;
        int64_t divisor = 0;
        while (*b) {
            unsigned digit = (unsigned)(*b++ - '0');
            if (digit > 9) return 0;
            divisor = divisor * 10 + digit;
            if (divisor > UINT32_MAX) return 0;
        }
        if (!divisor) return 0;
        if (negative) divisor = -divisor;
        if (rype_native_Remainder(a, strlen(a), divisor, &value) != 0) return 0;
    } else if (!strcmp(operation, "UtcSeconds")) {
        if (rype_native_UtcSeconds(a, strlen(a), b, strlen(b), &value) != 0) return 0;
    } else {
        return 0;
    }

    /* Leave the caller's buffer untouched on fallback, including short space. */
    char digits[sizeof("-9223372036854775808")];
    char *p = digits + sizeof digits;
    *--p = '\0';
    uint64_t n = value < 0 ? 0 - (uint64_t)value : (uint64_t)value;
    do {
        *--p = (char)('0' + n % 10);
        n /= 10;
    } while (n);
    if (value < 0) *--p = '-';
    size_t length = (size_t)(digits + sizeof digits - p);
    if (length > capacity) return 0;
    memcpy(output, p, length);
    return 1;
}
