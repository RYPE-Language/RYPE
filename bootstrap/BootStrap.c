/* RYPE for Windows x64 -- single-file C17 bootstrap and runtime
 *
 * Compile this file normally to seed the compiler from src/. Other modes
 * are selected by the build itself: RYPE_RUNTIME_IMPL precompiles the
 * application runtime, RYPE_EMBEDDED provides the generated C prelude.
 *
 * The C snapshot at the end is generated from the compiler's RYPE sources.
 * Regenerate only that marked block when the seed language needs updating.
 */
#if !defined(RYPE_EMBEDDED) && !defined(RYPE_RUNTIME_IMPL)
#define RYPE_BOOTSTRAP
#define RYPE_COMPILER
#endif

/* ---- Shared values and inline operations ---- */
// RYPE's C ABI. Values are two words on x64. Strings are immutable UTF-8
// views. A substring keeps the original storage and never copies its bytes.
#define _CRT_SECURE_NO_WARNINGS
#include <stdint.h>
#include <string.h>
#include <limits.h>
#include <float.h>
#include <math.h>

// Shared libraries isolate invocation state across host threads. Applications
// and the compiler do not pay for thread-local access.
#if defined(RYPE_LIBRARY) && defined(_MSC_VER)
#define R_TLS __declspec(thread)
#elif defined(RYPE_LIBRARY)
#define R_TLS _Thread_local
#else
#define R_TLS
#endif

#if defined(_MSC_VER)
#define R_INLINE static __forceinline
#elif defined(__GNUC__) || defined(__clang__)
#define R_INLINE static inline __attribute__((always_inline))
#else
#define R_INLINE static inline
#endif

// Small Result helpers benefit from keeping construction next to match.
// GCC and Clang must be free to decline inlining recursive RYPE functions.
#if defined(_MSC_VER) && !defined(__clang__)
#define R_RESULT_FN static __forceinline
#else
#define R_RESULT_FN static inline
#endif

typedef struct RTable RTable;
typedef struct {
    union { int64_t n; uint64_t w; double d; const char *s; RTable *table; void *ptr; };
    int64_t tag;  // length + 1 for strings. Static zero initialization is NILE.
} V;
enum { R_NIL = 0, R_NUM = -1, R_TABLE = -2, R_VOID = -3, R_UINT = -4,
       R_F32 = -5, R_F64 = -6, R_BOOL = -7, R_ARRAY = -8, R_STRUCT = -9, R_REF = -10,
       R_BORROW = -11 };
// Inline variants use otherwise unused negative tags. The data word is
// unchanged, including all 64 bits of a signed, unsigned or float payload.
// One layer packs [payload tag | 16-bit type ID | 13-bit arm]. IDs start
// at 1, leaving the existing scalar tags and string lengths disjoint.
enum { R_ARM_BITS = 13, R_LAYER_BITS = 29, R_ARM_LIMIT = 1 << R_ARM_BITS };
R_INLINE int r_inline_variant(V v) { return v.tag <= -R_ARM_LIMIT; }
R_INLINE uint64_t r_variant_code(V v) { return 0 - (uint64_t)v.tag; }
R_INLINE size_t r_variant_type(V v) {
    return (size_t)((r_variant_code(v) >> R_ARM_BITS) & UINT16_MAX);
}
static V r_nil(void) { V v = {0}; return v; }
static V r_void(void) { V v = {0}; v.tag = R_VOID; return v; }
static V r_i(int64_t n) { V v; v.n = n; v.tag = R_NUM; return v; }
static V r_u(uint64_t n) { V v; v.w = n; v.tag = R_UINT; return v; }
static V r_boolean(int b) { V v; v.n = !!b; v.tag = R_BOOL; return v; }
static V r_pointer(void *p) { V v; v.ptr = p; v.tag = R_REF; return v; }
static V r_ptr(V v) { return v.tag == R_REF ? v : r_nil(); }
static V r_float(double n) {
    if (!isfinite(n)) return r_nil();
    V v; v.d = n; v.tag = R_F64; return v;
}
static V r_float32(double n) {
    if (!(n >= -FLT_MAX && n <= FLT_MAX)) return r_nil();
    V v; v.d = (float)n; v.tag = R_F32; return v;
}
static int r_integral(V v) { return v.tag == R_NUM || v.tag == R_UINT; }
static int r_floating(V v) { return v.tag == R_F32 || v.tag == R_F64; }
static uint64_t r_bits(V v) { return v.tag == R_UINT ? v.w : (uint64_t)v.n; }
static V r_view(const char *s, size_t n) { V v; v.s = s; v.tag = (int64_t)n + 1; return v; }
#define r_lit(s) r_view((s), sizeof(s) - 1)
static V r_s(const char *s) { return r_view(s, strlen(s)); }
static size_t r_len(V v) { return (size_t)(v.tag - 1); }
static int r_truth(V v) {
    if (v.tag == R_NUM || v.tag == R_BOOL) return v.n != 0;
    if (v.tag == R_UINT) return v.w != 0;
    if (r_floating(v)) return v.d != 0;
    return v.tag == R_TABLE || v.tag == R_ARRAY || v.tag == R_BORROW || v.tag == R_STRUCT ||
           (v.tag == R_REF && v.ptr) || v.tag > 1 || r_inline_variant(v);
}
static V r_not(V v) { return r_i(!r_truth(v)); }
static V r_isnil(V v) { return r_i(v.tag == R_NIL); }
static V r_isstring(V v) { return r_i(v.tag > 0); }
static V r_string(V v) { return v.tag > 0 ? v : r_nil(); }
static V r_str32(V v) { return v.tag > 0 && r_len(v) <= UINT32_MAX ? v : r_nil(); }
static V r_any(V v) { return v; }

void r_panic(const char *message);
static R_TLS unsigned r_depth;
static void r_enter(void) {
    if (++r_depth > 512) r_panic("call depth exceeded");
}
static V r_leave(V v) { --r_depth; return v; }

V r_parse_int(V v);
V r_u64(V v);
V r_f32(V v);
V r_f64(V v);
V r_bool(V v);
V r_mixed_math(V a, V b, char op);
int r_mixed_compare(V a, V b);
// Keep the tag check visible to callers with an already typed integer.
// The general conversion can stay out of line on the uncommon path.
R_INLINE V r_int(V v) { return v.tag == R_NUM || v.tag == R_NIL ? v : r_parse_int(v); }
R_INLINE V r_i64(V v) { return r_int(v); }
#define R_NARROW(name, low, high) static V r_##name(V v) { \
    V n = r_int(v); \
    return n.tag == R_NUM && n.n >= (low) && n.n <= (high) ? n : r_nil(); }
R_NARROW(i8, INT8_MIN, INT8_MAX)
R_NARROW(i16, INT16_MIN, INT16_MAX)
R_NARROW(i32, INT32_MIN, INT32_MAX)
R_NARROW(u8, 0, UINT8_MAX)
R_NARROW(u16, 0, UINT16_MAX)
R_NARROW(u32, 0, UINT32_MAX)
#undef R_NARROW
static V r_uint32(V v) { return r_u32(v); }
#define R_TEST(name) static V r_is##name(V v) { return r_i(r_##name(v).tag != R_NIL); }
R_TEST(int) R_TEST(i8) R_TEST(i16) R_TEST(i32) R_TEST(i64)
R_TEST(u8) R_TEST(u16) R_TEST(u32) R_TEST(u64) R_TEST(uint32)
R_TEST(f32) R_TEST(f64) R_TEST(bool) R_TEST(str32)
#undef R_TEST

R_INLINE V r_eq(V a, V b) {
    if (a.tag != b.tag)
        return r_i(a.tag < 0 && b.tag < 0 && r_mixed_compare(a, b) == 0);
    if (a.tag > 0) return r_i(a.s == b.s || memcmp(a.s, b.s, r_len(a)) == 0);
    if (a.tag == R_TABLE) return r_i(a.table == b.table);
    if (a.tag == R_STRUCT || a.tag == R_REF || a.tag == R_BORROW) return r_i(a.ptr == b.ptr);
    if (a.tag == R_UINT || a.tag == R_ARRAY) return r_i(a.w == b.w);
    if (r_floating(a)) return r_i(a.d == b.d);
    return r_i(a.tag == R_NIL || a.tag == R_VOID || a.n == b.n);
}
static V r_ne(V a, V b) { return r_not(r_eq(a, b)); }
#define R_CMP(name, op) \
static V r_si_##name(V a, V b) { return r_i(a.tag == R_NUM && b.tag == R_NUM && a.n op b.n); } \
static V r_##name(V a, V b) { \
    if (a.tag == R_NUM && b.tag == R_NUM) return r_i(a.n op b.n); \
    if (!a.tag || !b.tag) return r_i(0); \
    int cmp = r_mixed_compare(a, b); return r_i(cmp != 2 && cmp op 0); }
R_CMP(lt, <)
R_CMP(gt, >)
R_CMP(le, <=)
R_CMP(ge, >=)
#undef R_CMP
static V r_neg(V x) {
    if (x.tag == R_NUM && x.n != INT64_MIN) return r_i(-x.n);
    if (r_floating(x)) { x.d = -x.d; return x; }
    return x.tag == R_UINT && !x.w ? x : r_nil();
}
// A statically integral expression can only produce a signed word or NILE.
// Keep the full numeric dispatcher out of those loops.
static int r_si_truth(V v) { return v.tag == R_NUM && v.n != 0; }
static V r_si_eq(V a, V b) {
    return r_i(a.tag == b.tag && (a.tag == R_NIL || a.n == b.n));
}
static V r_si_ne(V a, V b) { return r_i(!r_si_eq(a, b).n); }
static V r_si_add(V a, V b) {
    if (a.tag != R_NUM || b.tag != R_NUM) return r_nil();
#if defined(__GNUC__) || defined(__clang__)
    int64_t c;
    return __builtin_add_overflow(a.n, b.n, &c) ? r_nil() : r_i(c);
#else
    int64_t c = (int64_t)((uint64_t)a.n + (uint64_t)b.n);
    V result = r_i(c);
    if (((a.n ^ c) & (b.n ^ c)) < 0) result.tag = R_NIL;
    return result;
#endif
}
static V r_si_sub(V a, V b) {
    if (a.tag != R_NUM || b.tag != R_NUM) return r_nil();
#if defined(__GNUC__) || defined(__clang__)
    int64_t c;
    return __builtin_sub_overflow(a.n, b.n, &c) ? r_nil() : r_i(c);
#else
    int64_t c = (int64_t)((uint64_t)a.n - (uint64_t)b.n);
    V result = r_i(c);
    if (((a.n ^ b.n) & (a.n ^ c)) < 0) result.tag = R_NIL;
    return result;
#endif
}
#if defined(_MSC_VER) && defined(_M_X64)
__int64 _mul128(__int64, __int64, __int64 *);
unsigned __int64 __umulh(unsigned __int64, unsigned __int64);
#pragma intrinsic(_mul128)
#pragma intrinsic(__umulh)
#endif
static V r_si_mul(V a, V b) {
    if (a.tag != R_NUM || b.tag != R_NUM) return r_nil();
#if defined(_MSC_VER) && defined(_M_X64)
    int64_t high, low = _mul128(a.n, b.n, &high);
    V result = r_i(low);
    if (high != (low >> 63)) result.tag = R_NIL;
    return result;
#elif defined(__GNUC__) || defined(__clang__)
    int64_t product;
    return __builtin_mul_overflow(a.n, b.n, &product) ? r_nil() : r_i(product);
#else
    if (a.n == 0 || b.n == 0) return r_i(0);
    if (a.n == -1) return r_neg(b);
    if (b.n == -1) return r_neg(a);
    if (a.n > 0 ? b.n > INT64_MAX / a.n || b.n < INT64_MIN / a.n
                : b.n < INT64_MAX / a.n || b.n > INT64_MIN / a.n) return r_nil();
    return r_i(a.n * b.n);
#endif
}
static int r_div_ok(V a, V b) {
    return a.tag == R_NUM && b.tag == R_NUM && b.n && !(a.n == INT64_MIN && b.n == -1);
}
static V r_si_div(V a, V b) { return r_div_ok(a,b) ? r_i(a.n / b.n) : r_nil(); }
static V r_si_mod(V a, V b) { return r_div_ok(a,b) ? r_i(a.n % b.n) : r_nil(); }

// Used only for a literal divisor, so MSVC computes the reciprocal at build
// time. For 0 <= n < 2^32 and 0 < d < 2^32, let m = ceil(2^64 / d).
// Then n*(m*d - 2^64) < 2^64. The high word of (n*m mod 2^64)*d
// is therefore exactly n mod d, including d == 1 (m wraps to zero).
static V r_si_mod_const(V a, V b) {
#if defined(_MSC_VER) && defined(_M_X64)
    if (!r_div_ok(a, b)) return r_nil();
    if ((uint64_t)a.n <= UINT32_MAX && (uint64_t)b.n <= UINT32_MAX) {
        uint64_t scale = UINT64_MAX / (uint64_t)b.n + 1;
        return r_i(__umulh(scale * (uint64_t)a.n, (uint64_t)b.n));
    }
    return r_i(a.n % b.n);
#else
    return r_si_mod(a, b);
#endif
}
#define R_NUMERIC(name, op) static V r_##name(V a, V b) { \
    if (a.tag == R_NUM && b.tag == R_NUM) return r_si_##name(a, b); \
    return !a.tag || !b.tag ? r_nil() : r_mixed_math(a, b, op); }
R_NUMERIC(add, '+')
R_NUMERIC(sub, '-')
R_NUMERIC(mul, '*')
R_NUMERIC(div, '/')
R_NUMERIC(mod, '%')
R_NUMERIC(mod_const, '%')
#undef R_NUMERIC

// A signed result interprets the low 64 bits as two's complement. All shifts
// operate on unsigned words so negative operands and count 63 are defined.
static V r_word(uint64_t bits, int unsign) {
    if (unsign) return r_u(bits);
    return r_i(bits <= INT64_MAX ? (int64_t)bits : -1 - (int64_t)~bits);
}
#define R_BITWISE(name, op) static V r_##name(V a, V b) { \
    if (!r_integral(a) || !r_integral(b)) return r_nil(); \
    return r_word(r_bits(a) op r_bits(b), a.tag == R_UINT || b.tag == R_UINT); }
R_BITWISE(band, &)
R_BITWISE(bor, |)
R_BITWISE(bxor, ^)
#undef R_BITWISE
static V r_bnot(V a) { return r_integral(a) ? r_word(~r_bits(a), a.tag == R_UINT) : r_nil(); }
static V r_shl(V a, V b) {
    if (!r_integral(a) || !r_integral(b) || r_bits(b) >= 64) return r_nil();
    return r_word(r_bits(a) << r_bits(b), a.tag == R_UINT);
}
static V r_shr(V a, V b) {
    if (!r_integral(a) || !r_integral(b) || r_bits(b) >= 64) return r_nil();
    uint64_t bits = r_bits(a), shift = r_bits(b);
    return r_word(a.tag == R_NUM && a.n < 0 ? ~(~bits >> shift) : bits >> shift, a.tag == R_UINT);
}

// One list keeps array widths, loads and checked stores consistent.
// Strings, dynamic values and records use tagged slots. A tag above RA_any
// carries the record ID, so even an untyped alias preserves element checks.
#define R_ARRAY_SCALARS(X) \
    X(int,  int64_t,  r_i,       n) \
    X(i8,   int8_t,   r_i,       n) \
    X(i16,  int16_t,  r_i,       n) \
    X(i32,  int32_t,  r_i,       n) \
    X(i64,  int64_t,  r_i,       n) \
    X(u8,   uint8_t,  r_i,       n) \
    X(u16,  uint16_t, r_i,       n) \
    X(u32,  uint32_t, r_i,       n) \
    X(u64,  uint64_t, r_u,       w) \
    X(f32,  float,    r_float32, d) \
    X(f64,  double,   r_float,   d) \
    X(bool, uint8_t,  r_boolean, n)
#define R_ARRAY_TAG(name, type, load, field) RA_##name,
enum { R_ARRAY_SCALARS(R_ARRAY_TAG) RA_string, RA_any };
#undef R_ARRAY_TAG

// The invocation owns all values unless a temporary scope is active. Writes
// across scope boundaries retain only values reachable from the destination.
// These frames must survive a longjmp out of a library call. Keep common
// depths in static per-thread storage, even on the first call from a host.
typedef struct RScope {
    struct RScope *parent;
    struct RBlock *blocks;
    struct RObject *objects;
    uint32_t arrays;
    unsigned depth;
} RScope;
enum { R_SCOPE_FRAMES = 8 };
extern R_TLS RScope *r_scope;
extern R_TLS RScope r_scope_frames[R_SCOPE_FRAMES];
void r_scope_overflow(void);
void r_scope_drain(RScope *frame);
V r_scope_unwind(V result, unsigned count);
V r_scope_keep_n(V value, unsigned count);
V r_promote(V value, RScope *owner);
R_INLINE V r_scope_store(V value, RScope *owner) {
    if (r_scope && owner != r_scope &&
        (value.tag > 0 || value.tag == R_STRUCT || value.tag == R_ARRAY || value.tag == R_TABLE))
        return r_promote(value, owner);
    return value;
}
R_INLINE V r_scope_keep(V value) { return r_scope_store(value, NULL); }
R_INLINE void r_scope_begin(void) {
    unsigned index = r_scope ? r_scope->depth : 0;
    if (index >= R_SCOPE_FRAMES) { r_scope_overflow(); return; }
    RScope *frame = &r_scope_frames[index];
    frame->parent = r_scope;
    frame->depth = index + 1;
    frame->arrays = UINT32_MAX;
    r_scope = frame;
}
R_INLINE void r_scope_end(void) {
    RScope *frame = r_scope;
    if (frame->blocks || frame->objects || frame->arrays != UINT32_MAX ||
        frame->depth > R_SCOPE_FRAMES) r_scope_drain(frame);
    else r_scope = frame->parent;
}
R_INLINE V r_scope_return(V result, unsigned count) {
    if (count != 1) return r_scope_unwind(result, count);
    V value = r_scope_store(result, r_scope->parent);
    r_scope_end();
    return value;
}

typedef struct RArray {
    void *data;
    union { size_t count; uint32_t next; };
    uint32_t generation;
    RScope *scope;
    uint32_t prevScoped, nextScoped;
    int type;
    unsigned char width, dynamic;
} RArray;

// The low word selects a slot. The high word distinguishes its successive
// occupants. Only the page table moves on growth, never a live descriptor.
enum { R_ARRAY_PAGE = 32 };
extern R_TLS RArray **r_arrays;
extern R_TLS uint32_t r_array_used;
static inline RArray *r_array_slot(uint32_t index) {
    return &r_arrays[index / R_ARRAY_PAGE][index % R_ARRAY_PAGE];
}
static inline RArray *r_live_array(V value) {
    if (value.tag == R_BORROW) return value.ptr;
    if (value.tag != R_ARRAY || (uint32_t)value.w >= r_array_used) return NULL;
    RArray *a = r_array_slot((uint32_t)value.w);
    return a->generation == (uint32_t)(value.w >> 32) && a->data ? a : NULL;
}
static inline size_t r_offset(V index) {
    uint64_t i = index.tag == R_NUM ? (uint64_t)index.n :
                 index.tag == R_UINT ? index.w : UINT64_MAX;
    return i <= INT64_MAX && i < SIZE_MAX ? (size_t)i : SIZE_MAX;
}
static inline V r_array_check(V value, int type, size_t count) {
    RArray *a = r_live_array(value);
    return a && a->type == type && (count == SIZE_MAX || count == a->count) ? value : r_nil();
}
R_INLINE V r_buffer(V v) {
    return v.tag == R_BORROW ? v : r_array_check(v, RA_u8, SIZE_MAX);
}
// Stack descriptors are never entered into the owning slot table. Empty views
// use a non-null base even when a caller passes (NULL, 0).
static V r_borrow(RArray *a, uint8_t *data, size_t count) {
    a->data = data ? (void *)data : (void *)a;
    a->count = count;
    a->scope = NULL;
    a->type = RA_u8;
    a->width = 1;
    a->dynamic = 0;
    V v; v.tag = R_BORROW; v.ptr = a; return v;
}
static V r_array_index(V array, V index) {
    RArray *a = r_live_array(array);
    size_t i = r_offset(index);
    if (!a || i >= a->count) return r_nil();
    switch (a->type) {
#define R_LOAD(name, type, load, field) case RA_##name: return load(((type *)a->data)[i]);
        R_ARRAY_SCALARS(R_LOAD)
#undef R_LOAD
        default: return ((V *)a->data)[i];
    }
}
// Only native byte views carry R_BORROW. Their lengths are below INT64_MAX,
// so a single unsigned bounds test also rejects negative signed indices.
// Keep the owning array's generation check and type switch out of this path.
R_INLINE V r_index(V array, V index) {
    if (array.tag != R_BORROW || index.tag != R_NUM) return r_array_index(array, index);
    const RArray *a = array.ptr;
    uint64_t i = (uint64_t)index.n;
    return i < a->count ? r_i(((const uint8_t *)a->data)[i]) : r_nil();
}
V r_record_copy(V src, size_t type);
static inline int r_store(RArray *a, size_t i, V *value) {
    switch (a->type) {
#define R_STORE(name, type, load, field) case RA_##name: \
        *value = r_##name(*value); \
        if (value->tag == R_NIL) return 0; \
        ((type *)a->data)[i] = (type)value->field; \
        return 1;
        R_ARRAY_SCALARS(R_STORE)
#undef R_STORE
        default:
            if (value->tag == R_VOID || (a->type == RA_string && value->tag <= 0)) return 0;
            if (a->type > RA_any) {
                *value = r_record_copy(*value, a->type - RA_any);
                if (value->tag == R_NIL) return 0;
            }
            *value = r_scope_store(*value, a->scope);
            ((V *)a->data)[i] = *value;
            return 1;
    }
}
static inline V r_set(V array, V index, V value) {
    RArray *a = r_live_array(array);
    size_t i = r_offset(index);
    return a && i < a->count && r_store(a, i, &value) ? value : r_nil();
}
V r_array(int type, size_t count);
V r_array_init(int type, size_t count, ...);
V bi_alloc(V length);
V bi_free(V buffer);
V bi_resize(V buffer, V length);
V bi_readBytes(V path);
V bi_writeBytes(V path, V buffer);
V bi_copy(V dest, V destIndex, V src, V srcIndex, V count);
V bi_fill(V buffer, V value);
static inline V bi_sizeof(V s) {
    if (s.tag > 0) return r_i(s.tag - 1);
    RArray *a = r_live_array(s);
    return a ? r_i((int64_t)(a->count * a->width)) : r_nil();
}
R_INLINE V bi_len(V s) {
    if (s.tag == R_BORROW) return r_i((int64_t)((const RArray *)s.ptr)->count);
    if (s.tag > 0) return r_i(s.tag - 1);
    RArray *a = r_live_array(s);
    return a ? r_i((int64_t)a->count) : r_nil();
}
R_INLINE V bi_byte(V s, V at) {
    size_t i = r_offset(at);
    if (s.tag > 0) return i < r_len(s) ? r_i((unsigned char)s.s[i]) : r_nil();
    RArray *a = r_live_array(s);
    if (!a || a->type >= RA_string || i >= a->count * a->width) return r_nil();
    return r_i(((const unsigned char *)a->data)[i]);
}

#if defined(__SSE2__) || (defined(_M_X64) && !defined(_M_ARM64EC))
#include <emmintrin.h>
#if defined(__SSSE3__) || defined(__AVX2__)
#include <tmmintrin.h>
#endif
// SSE2 is part of the x86-64 baseline. Read exactly one unaligned block.
R_INLINE int r_digits16(const char *p, uint64_t *out) {
    __m128i bytes = _mm_loadu_si128((const __m128i *)p);
    __m128i digits = _mm_sub_epi8(bytes, _mm_set1_epi8('0'));
    // Saturating addition sets the top bit of every lane outside 0..9.
    if (_mm_movemask_epi8(_mm_adds_epu8(digits, _mm_set1_epi8(118)))) return 0;
#if defined(__SSSE3__) || defined(__AVX2__)
    // Multiply adjacent digits by 10 and 1 and sum each pair.
    __m128i pairs = _mm_maddubs_epi16(digits, _mm_set1_epi16((1 << 8) | 10));
#else
    __m128i tens = _mm_and_si128(digits, _mm_set1_epi16(255));
    __m128i pairs = _mm_add_epi16(_mm_mullo_epi16(tens, _mm_set1_epi16(10)), _mm_srli_epi16(digits, 8));
#endif
    __m128i quads = _mm_madd_epi16(pairs, _mm_set1_epi32((1 << 16) | 100));
    __m128i halves = _mm_madd_epi16(_mm_packs_epi32(quads, quads), _mm_set1_epi32((1 << 16) | 10000));
    *out = (uint32_t)_mm_cvtsi128_si32(halves) * UINT64_C(100000000)
         + (uint32_t)_mm_cvtsi128_si32(_mm_srli_si128(halves, 4));
    return 1;
}
#endif

// Specialize constant field widths at the call site. At most 18 decimal
// digits always fit under either signed or unsigned 64-bit parsing limits.
R_INLINE int r_digits(const char *p, size_t count, uint64_t limit, uint64_t *out) {
#if defined(__SSE2__) || (defined(_M_X64) && !defined(_M_ARM64EC))
    if (count == 16) return r_digits16(p, out);
#endif
    const int check = count > 18;
    uint64_t n = 0;
#if defined(_WIN32) || (defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__)
    // Validate the whole field in one test, then combine adjacent digits.
    // (v * 2561) >> 8 gives 10 * low + high in each selected byte.
    if (count == 2) {
        uint16_t bytes;
        memcpy(&bytes, p, sizeof bytes);
        uint32_t v = (uint32_t)bytes - 0x3030u;
        if ((v | (bytes + 0x4646u)) & 0x8080u) return 0;
        *out = ((v * 2561u) >> 8) & 255u;
        return 1;
    }
    if (count == 4) {
        uint32_t bytes;
        memcpy(&bytes, p, sizeof bytes);
        uint32_t v = bytes - 0x30303030u;
        if ((v | (bytes + 0x46464646u)) & 0x80808080u) return 0;
        uint32_t pairs = ((v * 2561u) >> 8) & 0x00ff00ffu;
        *out = (pairs & 255u) * 100 + (pairs >> 16);
        return 1;
    }
    while (count >= 8) {
        uint64_t bytes;
        memcpy(&bytes, p, sizeof bytes);
        // The first byte outside '0'..'9' sets a high bit in at least one
        // word. Valid lower bytes never carry or borrow across a lane.
        uint64_t v = bytes - UINT64_C(0x3030303030303030);
        if ((v | (bytes + UINT64_C(0x4646464646464646))) & UINT64_C(0x8080808080808080)) return 0;
        // Combine adjacent digits into pairs, then groups of four and eight.
        v = (v * 10 + (v >> 8)) & UINT64_C(0x00ff00ff00ff00ff);
        v = (v * 100 + (v >> 16)) & UINT64_C(0x0000ffff0000ffff);
        uint32_t block = (uint32_t)v * 10000 + (uint32_t)(v >> 32);
        if (check && n > (limit - block) / 100000000) return 0;
        n = n * 100000000 + block;
        p += 8;
        count -= 8;
    }
#endif
    while (count) {
        unsigned digit = (unsigned)(*p++ - '0');
        if (digit > 9 || (check && n > (limit - digit) / 10)) return 0;
        n = n * 10 + digit;
        --count;
    }
    *out = n;
    return 1;
}
R_INLINE V bi_parseDigits(V s, V start, V width) {
    size_t first = r_offset(start), count = r_offset(width);
    if (s.tag <= 0 || !count || first > r_len(s) || count > r_len(s) - first) return r_nil();
    uint64_t n;
    return r_digits(s.s + first, count, INT64_MAX, &n) ? r_i((int64_t)n) : r_nil();
}
static V bi_slice(V s, V start, V end) {
    size_t first = r_offset(start), last = r_offset(end);
    if (s.tag <= 0 || first > last || last > r_len(s)) return r_nil();
    return r_view(s.s + first, last - first);
}
// char1 refers to one UTF-8 code point, even when it occupies multiple bytes.
static size_t r_width(V s) {
    unsigned char first = (unsigned char)s.s[0];
    size_t n = first < 192 ? 1 : first < 224 ? 2 : first < 240 ? 3 : 4;
    if (n > r_len(s)) return 1;
    for (size_t i = 1; i < n; ++i)
        if ((s.s[i] & 192) != 128) return 1;
    return n;
}
static V r_first(V s) {
    return s.tag <= 1 ? r_nil() : r_view(s.s, r_width(s));
}
static V r_rest(V s) {
    if (s.tag <= 1) return s.tag == 1 ? s : r_nil();
    size_t width = r_width(s);
    return r_view(s.s + width, r_len(s) - width);
}

static V bi_int(V v) { return r_int(v); }
// Records follow the allocation scope of their longest-lived binding.
// The compiler resolves names to fixed offsets and assigns each shape an ID.
typedef struct {
    RScope *scope;
    uint32_t type, count;
    const char *nested;
    V fields[];
} RRecord;
V r_record(size_t type, size_t count);
V r_record_shape(size_t type, size_t count, const char *nested);
// A variant's private tag and payload cannot be assigned through a field.
// Copy mutable struct payloads when they are bound, not on every handoff.
R_INLINE V r_variant_check(V v, size_t type) {
    if (r_inline_variant(v)) return r_variant_type(v) == type ? v : r_nil();
    return v.tag == R_STRUCT && ((RRecord *)v.ptr)->type == type ? v : r_nil();
}
static V r_field(V v, size_t index) {
    RRecord *record = v.tag == R_STRUCT ? v.ptr : NULL;
    return record && index < record->count ? record->fields[index] : r_nil();
}
static void r_setfield(V v, size_t index, V value) {
    RRecord *record = v.tag == R_STRUCT ? v.ptr : NULL;
    if (record && index < record->count)
        record->fields[index] = r_scope_store(value, record->scope);
}
static V r_box_variant(size_t type, size_t arm, V payload) {
    V boxed = r_record(type, 2);
    r_setfield(boxed, 0, r_i((int64_t)arm));
    r_setfield(boxed, 1, payload);
    return boxed;
}
R_INLINE V r_pack_variant(size_t type, size_t arm, V payload) {
    // Only pack values without references. A deeper chain, oversized ID
    // or storage needing scope promotion uses the existing record path.
    uint64_t inner = r_variant_code(payload);
    if (type <= UINT16_MAX && arm < R_ARM_LIMIT && inner <= (INT64_MAX >> R_LAYER_BITS) &&
        (r_inline_variant(payload) || payload.tag == R_NIL || r_integral(payload) ||
         r_floating(payload) || payload.tag == R_BOOL)) {
        payload.tag = -(int64_t)((inner << R_LAYER_BITS) | ((uint64_t)type << R_ARM_BITS) | arm);
        return payload;
    }
    return r_box_variant(type, arm, payload);
}
R_INLINE V r_variant_tag(V v) {
    if (r_inline_variant(v)) return r_i(r_variant_code(v) & (R_ARM_LIMIT - 1));
    return r_field(v, 0);
}
R_INLINE V r_variant_payload(V v) {
    if (!r_inline_variant(v)) return r_field(v, 1);
    v.tag = -(int64_t)(r_variant_code(v) >> R_LAYER_BITS);
    return v;
}
V bi_table(void);
V bi_lookup(V map, V key);
V bi_put(V map, V key, V value);
V bi_cat(int count, ...);
V bi_str(V v);
V bi_arg(V i);
V bi_print(V v);

// A resolved address is kept for the lifetime of the generated module.
// The slot lives outside the invocation arena and can be shared by threads.
#ifdef _WIN32
typedef struct { void *volatile address; } RImport;
void *r_import(RImport *slot, const char *library, const char *symbol);
#else
#include <stdatomic.h>
typedef struct { _Atomic(void *) address; } RImport;
#endif


#if !defined(RYPE_PROGRAM)
/* ---- Native runtime ---- */
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <errno.h>

#ifdef RYPE_LIBRARY
#include <setjmp.h>
static R_TLS jmp_buf r_trap;
static R_TLS const char *r_fault;
void r_panic(const char *message) {
    r_fault = message;
    longjmp(r_trap, 1);
}
#else
void r_panic(const char *message) {
    fprintf(stderr, "RYPE: %s\n", message);
    exit(1);
}
#endif

// Compare integer and floating values without rounding a 64-bit integer to
// double. First compare with the truncated value, then any fractional part.
static int r_integer_cmp_float(V a, double d) {
    if (a.tag == R_UINT) {
        if (d < 0) return 1;
        if (d >= 18446744073709551616.0) return -1;
        uint64_t u = (uint64_t)d;
        if (a.w != u) return a.w < u ? -1 : 1;
    } else {
        if (d < -9223372036854775808.0) return 1;
        if (d >= 9223372036854775808.0) return -1;
        int64_t i = (int64_t)d;
        if (a.n != i) return a.n < i ? -1 : 1;
    }
    double rounded = a.tag == R_UINT ? (double)a.w : (double)a.n;
    return (rounded > d) - (rounded < d);
}

// -1, 0 and 1 indicate ordering. The sentinel 2 means incomparable.
int r_mixed_compare(V a, V b) {
    if (a.tag == R_BOOL) a.tag = R_NUM;
    if (b.tag == R_BOOL) b.tag = R_NUM;
    if ((!r_integral(a) && !r_floating(a)) || (!r_integral(b) && !r_floating(b))) return 2;
    if (r_floating(a)) {
        if (r_floating(b)) return (a.d > b.d) - (a.d < b.d);
        return -r_integer_cmp_float(b, a.d);
    }
    if (r_floating(b)) return r_integer_cmp_float(a, b.d);
    if (a.tag == R_NUM && b.tag == R_NUM) return (a.n > b.n) - (a.n < b.n);
    if (a.tag == R_NUM && a.n < 0) return -1;
    if (b.tag == R_NUM && b.n < 0) return 1;
    return (r_bits(a) > r_bits(b)) - (r_bits(a) < r_bits(b));
}

static double r_as_double(V v) {
    if (r_floating(v)) return v.d;
    return v.tag == R_UINT ? (double)v.w : (double)v.n;
}

V r_mixed_math(V a, V b, char op) {
    if (r_floating(a) || r_floating(b)) {
        if ((!r_integral(a) && !r_floating(a)) || (!r_integral(b) && !r_floating(b))) return r_nil();
        double x = r_as_double(a), y = r_as_double(b), z;
        switch (op) {
            case '+': z = x + y; break;
            case '-': z = x - y; break;
            case '*': z = x * y; break;
            case '/': if (y == 0) return r_nil(); z = x / y; break;
            default: return r_nil();
        }
        return a.tag == R_F64 || b.tag == R_F64 ? r_float(z) : r_float32(z);
    }
    if (!r_integral(a) || !r_integral(b) ||
        (a.tag == R_NUM && a.n < 0) || (b.tag == R_NUM && b.n < 0)) return r_nil();
    uint64_t x = r_bits(a), y = r_bits(b);
    switch (op) {
        case '+': return x > UINT64_MAX - y ? r_nil() : r_u(x + y);
        case '-': return x < y ? r_nil() : r_u(x - y);
        case '*': return y && x > UINT64_MAX / y ? r_nil() : r_u(x * y);
        case '/': return y ? r_u(x / y) : r_nil();
        case '%': return y ? r_u(x % y) : r_nil();
        default: return r_nil();
    }
}

// Parse the unsigned magnitude so both INT64_MIN and UINT64_MAX are valid.
static V r_decimal(V v, int unsign) {
    if (v.tag <= 1) return r_nil();
    int negative = v.s[0] == '-';
    if (negative && unsign) return r_nil();
    size_t i = negative || v.s[0] == '+';
    if (i == r_len(v)) return r_nil();
    uint64_t n, limit = unsign ? UINT64_MAX : (uint64_t)INT64_MAX + negative;
    if (!r_digits(v.s + i, r_len(v) - i, limit, &n)) return r_nil();
    if (unsign) return r_u(n);
    if (n > INT64_MAX) return r_i(INT64_MIN);
    return r_i(negative ? -(int64_t)n : (int64_t)n);
}
V r_parse_int(V v) {
    if (v.tag == R_UINT) return v.w <= INT64_MAX ? r_i((int64_t)v.w) : r_nil();
    if (v.tag == R_BOOL) return r_i(v.n);
    if (r_floating(v)) {
        if (v.d < -9223372036854775808.0 || v.d >= 9223372036854775808.0) return r_nil();
        int64_t n = (int64_t)v.d;
        return (double)n == v.d ? r_i(n) : r_nil();
    }
    return r_decimal(v, 0);
}
V r_u64(V v) {
    if (v.tag == R_UINT) return v;
    if (v.tag == R_NUM || v.tag == R_BOOL) return v.n < 0 ? r_nil() : r_u((uint64_t)v.n);
    if (r_floating(v)) {
        if (v.d < 0 || v.d >= 18446744073709551616.0) return r_nil();
        uint64_t n = (uint64_t)v.d;
        return (double)n == v.d ? r_u(n) : r_nil();
    }
    return r_decimal(v, 1);
}
V r_bool(V v) {
    if (v.tag == R_BOOL) return v;
    if (r_integral(v) && r_bits(v) <= 1) return r_boolean((int)r_bits(v));
    if (v.tag == 2 && (v.s[0] == '0' || v.s[0] == '1')) return r_boolean(v.s[0] == '1');
    if (v.tag == 5 && !memcmp(v.s, "true", 4)) return r_boolean(1);
    if (v.tag == 6 && !memcmp(v.s, "false", 5)) return r_boolean(0);
    return r_nil();
}
V r_f64(V v) {
    if (r_floating(v) || r_integral(v)) return r_float(r_as_double(v));
    if (v.tag <= 1) return r_nil();
    // strtod needs a terminator, while RYPE slices can end within a string.
    size_t n = r_len(v);
    for (size_t i = 0; i < n; ++i) {
        char c = v.s[i];
        if ((c < '0' || c > '9') && c != '-' && c != '+' && c != '.' && c != 'E' && c != 'e')
            return r_nil();
    }
    char local[96], *buf = n < sizeof local ? local : malloc(n + 1), *end;
    if (!buf) r_panic("out of memory");
    memcpy(buf, v.s, n);
    buf[n] = 0;
    errno = 0;
    double d = strtod(buf, &end);
    int valid = end == buf + n && !(errno == ERANGE && d == 0);
    if (buf != local) free(buf);
    return valid ? r_float(d) : r_nil();
}
V r_f32(V v) {
    V d = r_f64(v);
    return d.tag == R_F64 ? r_float32(d.d) : r_nil();
}

// Constructed strings, UTF-8 arguments and maps share an arena. Arithmetic
// and input slices make no additional heap allocations.
typedef struct RBlock {
    struct RBlock *prev;
    size_t used, capacity;
    unsigned char data[];
} RBlock;
// A scope owns its arena, mutable objects and array slots independently.
// Its bookkeeping lives off the C stack so a trapped call can still unwind.
typedef struct RObject { struct RObject *next; } RObject;
R_TLS RScope *r_scope;
R_TLS RScope r_scope_frames[R_SCOPE_FRAMES];
static R_TLS RBlock *r_blocks;
static R_TLS RObject *r_objects;
static void *r_alloc_at(RScope *owner, size_t size) {
    RBlock **head = owner ? &owner->blocks : &r_blocks;
    if (size > SIZE_MAX - 64) r_panic("allocation too large");
    size = (size + 7) & ~(size_t)7;
    if (!*head || size > (*head)->capacity - (*head)->used) {
        size_t cap = size > 16384 ? size : 16384;
        RBlock *p = (RBlock *)malloc(sizeof(RBlock) + cap);
        if (!p) r_panic("out of memory");
        p->prev = *head;
        p->used = 0;
        p->capacity = cap;
        *head = p;
    }
    void *result = (*head)->data + (*head)->used;
    (*head)->used += size;
    return result;
}
static void *r_alloc(size_t size) { return r_alloc_at(r_scope, size); }
static void r_drop_blocks(RBlock *head) {
    while (head) {
        RBlock *prev = head->prev;
        free(head);
        head = prev;
    }
}
// An escaping table or record must retain its address for existing aliases.
// Only these mutable scoped objects use individual allocations. The first
// member of both objects is their owner, updated before tracing children.
static void *r_object(size_t bytes) {
    if (!r_scope) return memset(r_alloc(bytes), 0, bytes);
    if (bytes > SIZE_MAX - sizeof(RObject)) r_panic("object too large");
    RObject *entry = calloc(1, sizeof(RObject) + bytes);
    if (!entry) r_panic("out of memory");
    entry->next = r_scope->objects;
    r_scope->objects = entry;
    void *value = entry + 1;
    *(RScope **)value = r_scope;
    return value;
}
void r_scope_overflow(void) {
    if (r_scope->depth == UINT_MAX) r_panic("scope depth exceeded");
    RScope *frame = calloc(1, sizeof *frame);
    if (!frame) r_panic("out of memory");
    frame->parent = r_scope;
    frame->depth = r_scope->depth + 1;
    frame->arrays = UINT32_MAX;
    r_scope = frame;
}

R_TLS RArray **r_arrays;
R_TLS uint32_t r_array_used;
static R_TLS uint32_t r_array_free = UINT32_MAX;
static R_TLS size_t r_array_capacity;
// Slots are stable but reusable. Remove a slot before it can be reused so
// explicit free() neither leaves cleanup work nor releases a new occupant.
static void r_array_move(uint32_t index, RScope *owner) {
    RArray *a = r_array_slot(index);
    if (a->scope) {
        if (a->prevScoped == UINT32_MAX) a->scope->arrays = a->nextScoped;
        else r_array_slot(a->prevScoped)->nextScoped = a->nextScoped;
        if (a->nextScoped != UINT32_MAX) r_array_slot(a->nextScoped)->prevScoped = a->prevScoped;
    }
    a->scope = owner;
    if (owner) {
        a->prevScoped = UINT32_MAX;
        a->nextScoped = owner->arrays;
        if (a->nextScoped != UINT32_MAX) r_array_slot(a->nextScoped)->prevScoped = index;
        owner->arrays = index;
    }
}
static uint32_t r_take_slot(void) {
    if (r_array_free != UINT32_MAX) {
        uint32_t index = r_array_free;
        RArray *a = r_array_slot(index);
        r_array_free = a->next;
        ++a->generation;
        return index;
    }
    if (r_array_used == UINT32_MAX) return UINT32_MAX;
    if (r_array_used % R_ARRAY_PAGE == 0) {
        size_t page = r_array_used / R_ARRAY_PAGE;
        if (page == r_array_capacity) {
            size_t capacity = page ? page * 2 : 4;
            RArray **pages = realloc(r_arrays, capacity * sizeof *pages);
            if (!pages) return UINT32_MAX;
            r_arrays = pages;
            r_array_capacity = capacity;
        }
        r_arrays[page] = malloc(R_ARRAY_PAGE * sizeof(RArray));
        if (!r_arrays[page]) return UINT32_MAX;
    }
    r_array_slot(r_array_used)->generation = 1;
    return r_array_used++;
}
static V r_new_array(int type, size_t count, int dynamic) {
#define R_WIDTH(name, native, load, field) sizeof(native),
    static const unsigned char widths[] = {R_ARRAY_SCALARS(R_WIDTH) sizeof(V), sizeof(V)};
#undef R_WIDTH
    if (type < 0) return r_nil();
    unsigned char width = type > RA_any ? sizeof(V) : widths[type];
    if (count > (uint64_t)INT64_MAX / width || count > SIZE_MAX / width) return r_nil();
    // Keep even a zero-length buffer distinguishable from a freed handle.
    void *data = calloc(count ? count : 1, width);
    if (!data) return r_nil();
    uint32_t index = r_take_slot();
    if (index == UINT32_MAX) { free(data); return r_nil(); }
    RArray *a = r_array_slot(index);
    a->data = data;
    a->count = count;
    a->scope = NULL;
    if (r_scope) r_array_move(index, r_scope);
    a->type = type;
    a->width = width;
    a->dynamic = (unsigned char)dynamic;
    V result;
    result.tag = R_ARRAY;
    result.w = ((uint64_t)a->generation << 32) | index;
    return result;
}
V r_array(int type, size_t count) {
    return r_new_array(type, count, 0);
}
V r_array_init(int type, size_t count, ...) {
    V array = r_array(type, count);
    RArray *a = r_live_array(array);
    if (!a) return r_nil();
    va_list ap;
    va_start(ap, count);
    for (size_t i = 0; i < count; ++i) {
        V value = va_arg(ap, V);
        if (!r_store(a, i, &value)) {
            va_end(ap);
            bi_free(array);
            return r_nil();
        }
    }
    va_end(ap);
    return array;
}
V bi_alloc(V length) {
    return r_new_array(RA_u8, r_offset(length), 1);
}
V bi_free(V buffer) {
    if (buffer.tag == R_BORROW) return r_nil();
    RArray *a = r_live_array(buffer);
    if (!a) return r_nil();
    if (a->scope) r_array_move((uint32_t)buffer.w, NULL);
    free(a->data);
    a->data = NULL;
    // Retire a slot before its generation can wrap back to an old handle.
    if (a->generation != UINT32_MAX) {
        a->next = r_array_free;
        r_array_free = (uint32_t)buffer.w;
    }
    return r_boolean(1);
}
V bi_resize(V buffer, V length) {
    RArray *a = r_live_array(buffer);
    size_t n = r_offset(length);
    if (!a || !a->dynamic || n == SIZE_MAX) return r_nil();
    if (n == a->count) return buffer;
    unsigned char *data = realloc(a->data, n ? n : 1);
    if (!data) return r_nil(); // original buffer is still usable
    if (n > a->count) memset(data + a->count, 0, n - a->count);
    a->data = data;
    a->count = n;
    return buffer;
}
V bi_copy(V dest, V destIndex, V src, V srcIndex, V count) {
    RArray *a = r_live_array(dest), *b = r_live_array(src);
    size_t i = r_offset(destIndex), j = r_offset(srcIndex), n = r_offset(count);
    if (!a || !b || a->type != b->type || i > a->count || j > b->count ||
        n > a->count - i || n > b->count - j) return r_nil();
    if (a == b && i == j) return dest;
    memmove((unsigned char *)a->data + i * a->width,
            (unsigned char *)b->data + j * b->width, n * a->width);
    if (a->type > RA_any) {
        // Move the handles first so overlapping copies see the original range.
        V *items = (V *)a->data + i;
        for (size_t k = 0; k < n; ++k)
            items[k] = r_record_copy(items[k], a->type - RA_any);
    }
    if (r_scope && a->scope != r_scope && a->type >= RA_string) {
        V *items = (V *)a->data + i;
        for (size_t k = 0; k < n; ++k) items[k] = r_scope_store(items[k], a->scope);
    }
    return dest;
}
V bi_fill(V buffer, V value) {
    RArray *a = r_live_array(buffer);
    if (!a) return r_nil();
    if (!a->count) return buffer;
    if (a->type > RA_any) {
        for (size_t k = 0; k < a->count; ++k) {
            V item = value;
            if (!r_store(a, k, &item)) return r_nil();
        }
        return buffer;
    }
    if (!r_store(a, 0, &value)) return r_nil();
    unsigned char *data = a->data;
    if (a->width == 1) memset(data, data[0], a->count);
    else {
        size_t size = a->count * a->width;
        for (size_t filled = a->width; filled < size; filled *= 2)
            memcpy(data + filled, data, filled < size - filled ? filled : size - filled);
    }
    return buffer;
}

// String slices are length-delimited and may not end in a NUL. Windows
// needs a UTF-16 path. POSIX accepts the original UTF-8 bytes.
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
static FILE *r_open_binary(V path, int writing) {
    if (path.tag <= 1 || memchr(path.s, 0, r_len(path))) return NULL;
    size_t n = r_len(path);
#ifdef _WIN32
    if (n > INT_MAX) return NULL;
    wchar_t *name = malloc((n + 1) * sizeof *name);
    if (!name) return NULL;
    int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.s, (int)n, name, (int)n);
    name[length] = 0;
    FILE *file = length ? _wfopen(name, writing ? L"wb" : L"rb") : NULL;
#else
    char *name = malloc(n + 1);
    if (!name) return NULL;
    memcpy(name, path.s, n);
    name[n] = 0;
    FILE *file = fopen(name, writing ? "wb" : "rb");
#endif
    free(name);
    return file;
}
V bi_readBytes(V path) {
    FILE *file = r_open_binary(path, 0);
    if (!file) return r_nil();
#ifdef _WIN32
    int64_t n = _fseeki64(file, 0, SEEK_END) ? -1 : _ftelli64(file);
#else
    int64_t n = fseek(file, 0, SEEK_END) ? -1 : ftell(file);
#endif
    if (n < 0 || fseek(file, 0, SEEK_SET)) { fclose(file); return r_nil(); }
    V buffer = bi_alloc(r_i(n));
    RArray *a = r_live_array(buffer);
    int ok = a && fread(a->data, 1, a->count, file) == a->count &&
             fgetc(file) == EOF && !ferror(file);
    if (fclose(file) || !ok) { bi_free(buffer); return r_nil(); }
    return buffer;
}
V bi_writeBytes(V path, V buffer) {
    RArray *a = r_live_array(buffer);
    // Never write the process addresses in string or any slots.
    if (!a || a->type >= RA_string) return r_nil();
    FILE *file = r_open_binary(path, 1);
    if (!file) return r_nil();
    size_t n = a->count * a->width;
    int ok = fwrite(a->data, 1, n, file) == n;
    return fclose(file) == 0 && ok ? r_boolean(1) : r_nil();
}
void r_scope_drain(RScope *frame) {
    while (frame->arrays != UINT32_MAX) {
        uint32_t index = frame->arrays;
        V buffer;
        buffer.tag = R_ARRAY;
        buffer.w = ((uint64_t)r_array_slot(index)->generation << 32) | index;
        bi_free(buffer);
    }
    while (frame->objects) {
        RObject *entry = frame->objects;
        frame->objects = entry->next;
        RScope *owner = *(RScope **)(entry + 1);
        if (owner == frame) free(entry);
        else {
            RObject **head = owner ? &owner->objects : &r_objects;
            entry->next = *head;
            *head = entry;
        }
    }
    r_drop_blocks(frame->blocks);
    r_scope = frame->parent;
    if (frame->depth > R_SCOPE_FRAMES) free(frame);
    else frame->blocks = NULL; // The array and object lists are already empty.
}
V r_scope_keep_n(V value, unsigned count) {
    RScope *target = r_scope;
    while (count--) target = target->parent;
    return r_scope_store(value, target);
}
V r_scope_unwind(V result, unsigned count) {
    V value = r_scope_keep_n(result, count);
    while (count--) r_scope_end();
    return value;
}
static void r_cleanup(void) {
    while (r_scope) r_scope_end();
    for (uint32_t i = 0; i < r_array_used; ++i) free(r_array_slot(i)->data);
    for (size_t i = 0; i * R_ARRAY_PAGE < r_array_used; ++i) free(r_arrays[i]);
    free(r_arrays);
    r_arrays = NULL;
    r_array_capacity = r_array_used = 0;
    r_array_free = UINT32_MAX;
    while (r_objects) {
        RObject *next = r_objects->next;
        free(r_objects);
        r_objects = next;
    }
    r_drop_blocks(r_blocks);
    r_blocks = NULL;
}
// Enough significant digits for each floating type to round-trip.
static int r_number_text(V v, char buf[64]) {
    int n;
    if (v.tag == R_UINT) n = snprintf(buf, 64, "%" PRIu64, v.w);
    else if (r_floating(v)) n = snprintf(buf, 64, v.tag == R_F32 ? "%.9g" : "%.17g", v.d);
    else n = snprintf(buf, 64, "%" PRId64, v.n);
    if (n < 0 || n >= 64) r_panic("invalid number format");
    return n;
}
V bi_str(V v) {
    if (v.tag > 0) return v;
    if (r_integral(v) || r_floating(v)) {
        char buf[64];
        int n = r_number_text(v, buf);
        return r_view((char *)memcpy(r_alloc(n), buf, n), n);
    }
    if (v.tag == R_BOOL) return v.n ? r_lit("true") : r_lit("false");
    if (v.tag == R_TABLE) return r_lit("<table>");
    if (v.tag == R_ARRAY || v.tag == R_BORROW) return r_lit("<array>");
    if (v.tag == R_STRUCT || r_inline_variant(v)) return r_lit("<struct>");
    if (v.tag == R_REF) return r_lit("<ref>");
    if (v.tag == R_VOID) return r_lit("");
    return r_lit("NILE");
}
V bi_cat(int count, ...) {
    va_list ap;
    size_t n = 0;
    va_start(ap, count);
    for (int i = 0; i < count; ++i) {
        V s = va_arg(ap, V);
        if (s.tag <= 0 || r_len(s) > INT64_MAX - 1 - n) r_panic("invalid string size");
        n += r_len(s);
    }
    va_end(ap);
    if (!n) return r_lit("");
    char *dst = (char *)r_alloc(n), *p = dst;
    va_start(ap, count);
    for (int i = 0; i < count; ++i) {
        V s = va_arg(ap, V);
        memcpy(p, s.s, r_len(s));
        p += r_len(s);
    }
    va_end(ap);
    return r_view(dst, n);
}

V r_record_shape(size_t type, size_t count, const char *nested) {
    if (type > UINT32_MAX || count > UINT32_MAX ||
        count > (SIZE_MAX - sizeof(RRecord)) / sizeof(V)) r_panic("record too large");
    size_t bytes = sizeof(RRecord) + count * sizeof(V);
    RRecord *record = r_object(bytes);
    record->type = (uint32_t)type;
    record->count = (uint32_t)count;
    record->nested = nested;
    V v;
    v.tag = R_STRUCT;
    v.ptr = record;
    return v;
}
V r_record(size_t type, size_t count) { return r_record_shape(type, count, NULL); }
V r_record_copy(V src, size_t type) {
    if (r_inline_variant(src)) return r_variant_check(src, type);
    if (src.tag != R_STRUCT) return r_nil();
    RRecord *record = src.ptr;
    if (record->type != type) return r_nil();
    V copy = r_record_shape(type, record->count, record->nested);
    V *fields = ((RRecord *)copy.ptr)->fields;
    memcpy(fields, record->fields, record->count * sizeof(V));
    // Only statically nested fields have value semantics. In particular, an
    // 'any' field can point back to its owner and must not be followed here.
    if (record->nested) {
        r_enter();
        for (size_t i = 0; i < record->count; ++i) {
            if (record->nested[i] == '1' && fields[i].tag == R_STRUCT)
                fields[i] = r_record_copy(fields[i], ((RRecord *)fields[i].ptr)->type);
        }
        return r_leave(copy);
    }
    return copy;
}
typedef struct { V key, value; } RSlot;
struct RTable { RScope *scope; size_t used, capacity; RSlot *slots; };
// Follow only edges into shorter-lived storage. An object's new owner doubles
// as its visited mark, so cycles and shared subgraphs require no recursion.
typedef struct RVisit { V value; struct RVisit *next; } RVisit;
static int r_younger(RScope *source, RScope *target) {
    return source && (!target || source->depth > target->depth);
}
static V r_retain(V value, RScope *owner, RVisit **work) {
    if (value.tag > 0) {
        size_t n = r_len(value);
        if (!n) return r_lit("");
        // Strings may be views into an arena, a literal or host memory.
        // A slice only needs its own bytes to outlive a younger arena.
        for (RScope *s = r_scope; s != owner; s = s->parent) {
            for (RBlock *b = s->blocks; b; b = b->prev) {
                if ((uintptr_t)value.s - (uintptr_t)b->data < b->used)
                    return r_view(memcpy(r_alloc_at(owner, n), value.s, n), n);
            }
        }
        return value;
    }
    if (value.tag == R_ARRAY) {
        RArray *a = r_live_array(value);
        if (!a || !r_younger(a->scope, owner)) return value;
        r_array_move((uint32_t)value.w, owner);
        if (a->type < RA_string || !a->count) return value;
    } else if (value.tag == R_STRUCT) {
        RRecord *record = value.ptr;
        if (!r_younger(record->scope, owner)) return value;
        record->scope = owner;
    } else if (value.tag == R_TABLE) {
        RTable *t = value.table;
        if (!r_younger(t->scope, owner)) return value;
        t->scope = owner;
        if (!t->capacity) return value;
        size_t bytes = t->capacity * sizeof(RSlot);
        t->slots = memcpy(r_alloc_at(owner, bytes), t->slots, bytes);
    } else return value;
    RVisit *node = r_alloc(sizeof *node);
    node->value = value;
    node->next = *work;
    *work = node;
    return value;
}
V r_promote(V value, RScope *owner) {
    RVisit *work = NULL;
    V result = r_retain(value, owner, &work);
    while (work) {
        V v = work->value;
        work = work->next;
        if (v.tag == R_TABLE) {
            RTable *t = v.table;
            for (size_t i = 0; i < t->capacity; ++i) {
                RSlot *slot = &t->slots[i];
                if (!slot->key.tag) continue;
                slot->key = r_retain(slot->key, owner, &work);
                slot->value = r_retain(slot->value, owner, &work);
            }
        } else {
            V *items;
            size_t count;
            if (v.tag == R_STRUCT) {
                RRecord *record = v.ptr;
                items = record->fields;
                count = record->count;
            } else {
                RArray *a = r_live_array(v);
                items = a->data;
                count = a->count;
            }
            for (size_t i = 0; i < count; ++i)
                items[i] = r_retain(items[i], owner, &work);
        }
    }
    return result;
}
V bi_table(void) {
    V v;
    v.tag = R_TABLE;
    v.table = r_object(sizeof(RTable));
    return v;
}
static RSlot *r_find(RTable *t, V key) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < r_len(key); ++i)
        h = (h ^ (unsigned char)key.s[i]) * 16777619u;
    size_t k = h & (t->capacity - 1);
    while (t->slots[k].key.tag && !r_eq(t->slots[k].key, key).n)
        k = (k + 1) & (t->capacity - 1);
    return &t->slots[k];
}
V bi_lookup(V map, V key) {
    if (map.tag != R_TABLE || key.tag <= 0 || !map.table->capacity) return r_nil();
    return r_find(map.table, key)->value;
}
V bi_put(V map, V key, V value) {
    if (map.tag != R_TABLE || key.tag <= 0) return r_nil();
    RTable *t = map.table;
    if (t->used * 4 >= t->capacity * 3) {
        size_t old = t->capacity;
        RSlot *prev = t->slots;
        t->capacity = old ? old * 2 : 4;
        if (t->capacity > SIZE_MAX / sizeof(RSlot)) r_panic("table too large");
        size_t bytes = t->capacity * sizeof(RSlot);
        t->slots = (RSlot *)memset(r_alloc_at(t->scope, bytes), 0, bytes);
        for (size_t k = 0; k < old; ++k)
            if (prev[k].key.tag) *r_find(t, prev[k].key) = prev[k];
    }
    RSlot *slot = r_find(t, key);
    if (!slot->key.tag) {
        ++t->used;
        slot->key = r_scope_store(key, t->scope);
    }
    slot->value = r_scope_store(value, t->scope);
    return value;
}
static R_TLS int r_argc;
static R_TLS const char *const *r_argv;
V bi_arg(V i) {
    size_t index = r_offset(i);
    if (index >= (size_t)r_argc) return r_nil();
    return r_argv[index] ? r_s(r_argv[index]) : r_nil();
}
V bi_print(V v) {
    if (r_integral(v) || r_floating(v)) {
        char buf[64];
        r_number_text(v, buf);
        puts(buf);
    } else {
        V s = bi_str(v);
        fwrite(s.s, 1, r_len(s), stdout);
        putchar('\n');
    }
    return r_void();
}

#ifndef RYPE_COMPILER
// Resolve on first use only. Keep one loader reference for each cached
// function, closing failed lookups and duplicate handles from racing callers.
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
void *r_import(RImport *slot, const char *library, const char *symbol) {
    void *ready = InterlockedCompareExchangePointer(&slot->address, NULL, NULL);
    if (ready) return ready;
    int system = !strcmp(library, "c") || !strcmp(library, "m");
    if (!strcmp(library, "SDL3")) library = "SDL3.dll";
    HMODULE module = LoadLibraryExA(system ? "ucrtbase.dll" : library, NULL,
        LOAD_LIBRARY_SEARCH_SYSTEM32 | (system ? 0 : LOAD_LIBRARY_SEARCH_APPLICATION_DIR));
    if (!module) return NULL;
    void *fn = (void *)GetProcAddress(module, symbol);
    if (fn) ready = InterlockedCompareExchangePointer(&slot->address, fn, NULL);
    if (!fn || ready) FreeLibrary(module);
    return ready ? ready : fn;
}
#else
#include <dlfcn.h>
static inline void *r_import(RImport *slot, const char *library, const char *symbol) {
    void *ready = atomic_load(&slot->address);
    if (ready) return ready;
#ifdef __APPLE__
    if (!strcmp(library, "c") || !strcmp(library, "m")) library = "/usr/lib/libSystem.B.dylib";
    if (!strcmp(library, "SDL3")) library = "libSDL3.dylib";
#elif defined(__ANDROID__)
    if (!strcmp(library, "c")) library = "libc.so";
    if (!strcmp(library, "m")) library = "libm.so";
    if (!strcmp(library, "SDL3")) library = "libSDL3.so";
#else
    if (!strcmp(library, "c")) library = "libc.so.6";
    if (!strcmp(library, "m")) library = "libm.so.6";
    if (!strcmp(library, "SDL3")) library = "libSDL3.so.0";
#endif
    void *module = dlopen(library, RTLD_NOW | RTLD_LOCAL);
    if (!module) return NULL;
    void *fn = dlsym(module, symbol);
    if (!fn || !atomic_compare_exchange_strong(&slot->address, &ready, fn))
        dlclose(module);
    return ready ? ready : fn;
}
#endif
#endif

#ifdef RYPE_COMPILER
static const char **r_paths, **r_sources;
static size_t r_filecount;
static FILE *r_output;
static int r_compiler;
#define RYPE_PACKAGE_CHECK 2
static int r_library;
static size_t r_local_files;
static const char **r_modules;
static V bi_module(V i) {
    return i.tag == R_NUM && (uint64_t)i.n < r_filecount ? r_s(r_modules[i.n]) : r_nil();
}
static V bi_library(void) { return r_i(r_library); }
static V bi_local(V i) { return r_i(i.tag == R_NUM && (uint64_t)i.n < r_local_files); }
static V bi_compiler(void) { return r_i(r_compiler); }
static V bi_files(void) { return r_i((int64_t)r_filecount); }
static V bi_input(V i) {
    if (i.tag != R_NUM || (uint64_t)i.n >= r_filecount) return r_nil();
    return r_s(r_sources[i.n]);
}
// Only --exclude Unused retains output until all direct edges are known.
// Keep the original order of declarations, wrappers and definitions.
typedef struct RSection RSection;
typedef struct REdge { RSection *to; struct REdge *next; } REdge;
struct RSection { REdge *deps; RSection *pending; int used; };
typedef struct RPiece { V text; RSection *owner; struct RPiece *next; } RPiece;
static int r_prune;
static int r_needs_loader;
static int r_needs_gamepad;
static V r_sections;
static RSection *r_current;
static RPiece *r_pieces, **r_tail = &r_pieces;
static RPiece *r_prototypes, **r_proto_tail = &r_prototypes;

static V bi_nativeHeader(V prototype) {
    if (r_output && r_library) {
        RPiece *piece = r_alloc_at(NULL, sizeof *piece);
        *piece = (RPiece){r_scope_keep(prototype), NULL, NULL};
        *r_proto_tail = piece;
        r_proto_tail = &piece->next;
    }
    return r_void();
}

static RSection *r_section(V name) {
    if (r_sections.tag == R_NIL) r_sections = r_scope_keep(bi_table());
    V id = bi_lookup(r_sections, name);
    if (id.tag == R_NUM) return (RSection *)(intptr_t)id.n;
    RSection *node = r_alloc_at(NULL, sizeof *node);
    *node = (RSection){0};
    bi_put(r_sections, name, r_i((intptr_t)node));
    return node;
}
static V bi_section(V name) {
    if (r_prune) r_current = r_section(name);
    return r_void();
}
static V bi_depend(V name) {
    if (!r_prune && r_truth(r_eq(name, r_lit("r_import")))) r_needs_loader = 1;
    if (!r_prune && r_truth(r_eq(name, r_lit("r_gamepad")))) r_needs_gamepad = 1;
    if (r_prune && r_current) {
        REdge *edge = r_alloc_at(NULL, sizeof *edge);
        *edge = (REdge){r_section(name), r_current->deps};
        r_current->deps = edge;
    }
    return r_void();
}
static void r_write(V s) {
    if (r_output && s.tag > 0 && fwrite(s.s, 1, r_len(s), r_output) != r_len(s))
        r_panic("could not write generated code");
}
static V bi_emit(V s) {
    if (!r_prune) r_write(s);
    else {
        RPiece *piece = r_alloc_at(NULL, sizeof *piece);
        *piece = (RPiece){r_scope_keep(s), r_current, NULL};
        *r_tail = piece;
        r_tail = &piece->next;
    }
    return r_void();
}
static void r_finish(void) {
    if (!r_prune) return;
    RSection *stack = r_section(r_library ? r_lit("r_api") : r_lit("rf_main"));
    stack->used = 1;
    while (stack) {
        RSection *node = stack;
        stack = node->pending;
        for (REdge *edge = node->deps; edge; edge = edge->next) {
            RSection *next = edge->to;
            if (next->used) continue;
            next->used = 1;
            next->pending = stack;
            stack = next;
        }
    }
    r_needs_loader = r_section(r_lit("r_import"))->used;
    r_needs_gamepad = r_section(r_lit("r_gamepad"))->used;
    for (RPiece *p = r_pieces; p; p = p->next)
        if (!p->owner || p->owner->used) r_write(p->text);
}
static V bi_fail(V index, V offset, V msg) {
    size_t i = (size_t)index.n, line = 1, col = 1;
    if (i >= r_filecount) i = 0;
    const char *s = r_sources[i];
    for (size_t p = 0; s[p] && p < (size_t)offset.n; ++p) {
        if (s[p] == '\n') { ++line; col = 1; }
        else if ((s[p] & 192) != 128) ++col;
    }
    fprintf(stderr, "%s:%zu:%zu: error: %.*s\n", r_paths[i], line, col,
            (int)r_len(msg), msg.s);
    exit(1);
}
#endif
#if !defined(RYPE_COMPILER) && !defined(RYPE_LIBRARY)
V r_program(void);
static int r_run(void) {
    V result = r_program();
    if (result.tag != R_VOID) bi_print(result);
    r_cleanup();
    return 0;
}
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
int wmain(int argc, wchar_t **argv) {
    r_argc = argc - 1;
    const char **arguments = r_argc ? r_alloc(sizeof(char *) * r_argc) : NULL;
    r_argv = arguments;
    for (int i = 0; i < r_argc; ++i) {
        int n = WideCharToMultiByte(CP_UTF8, 0, argv[i+1], -1, NULL, 0, NULL, NULL);
        if (!n) r_panic("invalid command line argument");
        char *text = r_alloc(n);
        WideCharToMultiByte(CP_UTF8, 0, argv[i+1], -1, text, n, NULL, NULL);
        arguments[i] = text;
    }
    return r_run();
}
#else
int main(int argc, char **argv) {
    r_argc = argc - 1;
    r_argv = (const char *const *)(argv + 1);
    return r_run();
}
#endif
#endif

#endif

#if defined(RYPE_COMPILER) || defined(RYPE_LIBRARY)
#if defined(RYPE_COMPILER)
#define RYPE_DYNAMIC
#endif
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
/* ---- Public ABI (standalone copy for hosts in integrations/c/rype.h) ---- */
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

#endif

#if defined(RYPE_LIBRARY)
static void r_reset(void);
static const char *r_export_list(void);
static int r_dispatch(const char *name, int argc, V *out);

/* ---- Library entry points ---- */
static int32_t r_native_finish(int32_t status) {
    r_reset();
    r_depth = 0;
    if (r_blocks || r_arrays || r_scope || r_objects) r_cleanup();
    return status;
}

RYPE_API void rype_free(char *out) { free(out); }
RYPE_API const char *rype_exports(void) { return r_export_list(); }

static int r_copy_out(int kind, const char *text, size_t size, char **out) {
    char *copy = malloc(size + 1);
    if (!copy) return RYPE_RUNTIME;
    memcpy(copy, text, size);
    copy[size] = 0;
    *out = copy;
    return kind;
}

static int r_error(int kind, const char *message, char **out) {
    return r_copy_out(kind, message, strlen(message), out);
}

static int r_utf8(const char *text, size_t size) {
    const unsigned char *s = (const unsigned char *)text;
    for (size_t i = 0; i < size;) {
        unsigned first = s[i++];
        if (!first) return 0; // Embedded NUL cannot cross a C string interface.
        if (first < 0x80) continue;
        if (first < 0xc2 || first > 0xf4) return 0;
        unsigned tails = first < 0xe0 ? 1 : first < 0xf0 ? 2 : 3;
        if (size - i < tails) return 0;
        // Reject overlong encodings, surrogates and values above U+10FFFF.
        if ((first == 0xe0 && s[i] < 0xa0) || (first == 0xed && s[i] >= 0xa0) ||
            (first == 0xf0 && s[i] < 0x90) || (first == 0xf4 && s[i] >= 0x90)) return 0;
        while (tails--) if ((s[i++] & 0xc0) != 0x80) return 0;
    }
    return 1;
}

static int r_invoke(const char *name, int count, const char *const *args, char **out) {
    // A panic unwinds this call only. A host application must never be exited.
    if (setjmp(r_trap)) return r_error(RYPE_RUNTIME, r_fault, out);
    r_argc = count;
    r_argv = args;
    V result = r_nil();
    int status = r_dispatch(name, count, &result);
    if (status == RYPE_NOT_FOUND) return r_error(status, "unknown public RYPE function", out);
    if (status == RYPE_ARITY) return r_error(status, "incorrect RYPE argument count", out);
    if (result.tag == R_NIL) return RYPE_NIL;
    if (result.tag == R_VOID) return RYPE_VOID;
    if (r_integral(result) || r_floating(result) || result.tag == R_BOOL) {
        // ABI 1 hosts expect signed 64-bit integers. Preserve other numbers
        // losslessly as decimal strings instead of truncating their values.
        int kind = r_floating(result) || (result.tag == R_UINT && result.w > INT64_MAX)
                 ? RYPE_STRING : RYPE_INT;
        char digits[64];
        int length = r_number_text(result, digits);
        return r_copy_out(kind, digits, length, out);
    }
    if (result.tag < 0)
        return r_error(RYPE_RESULT, "only scalar values can cross the RYPE interface", out);
    if (!r_utf8(result.s, r_len(result)))
        return r_error(RYPE_RESULT, "the returned slice must be UTF-8 without NUL", out);
    return r_copy_out(RYPE_STRING, result.s, r_len(result), out);
}

RYPE_API int32_t rype_call(const char *name, int32_t count, const char *const *args, char **out) {
    if (!out) return RYPE_ARGUMENT;
    *out = NULL;
    if (!name || !*name || !r_utf8(name, strlen(name)) || count < 0 || (count && !args))
        return r_error(RYPE_ARGUMENT, "invalid RYPE call arguments", out);
    for (int i = 0; i < count; ++i)
        if (args[i] && !r_utf8(args[i], strlen(args[i])))
            return r_error(RYPE_ARGUMENT, "argument is not valid UTF-8", out);
    int result = r_invoke(name, count, args, out);
    r_argc = 0;
    r_argv = NULL;
    return r_native_finish(result);
}

#elif defined(RYPE_COMPILER)
static V rf_main(void);
static int rype_compile(const char **paths, const char **sources, size_t count,
                        FILE *out, int compiler) {
    r_paths = paths;
    r_sources = sources;
    r_filecount = count;
    r_output = out;
    r_compiler = compiler;
    rf_main();
    r_finish();
    // The driver still needs the native prototype list in the arena.
    return out && ferror(out) ? 1 : 0;
}

#if defined(RYPE_POSIX_DRIVER)
#include "posix-driver.h"
#else
/* ---- Project discovery, dependency traversal, linking and CLI ---- */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static void *drv_alloc(size_t bytes) {
    void *p = malloc(bytes);
    if (!p) {
        fputs("rype: error: out of memory\n", stderr);
        exit(1);
    }
    return p;
}

static char *drv_utf8(const wchar_t *s) {
    int n = WideCharToMultiByte(CP_UTF8, 0, s, -1, NULL, 0, NULL, NULL);
    char *buf = drv_alloc(n);
    WideCharToMultiByte(CP_UTF8, 0, s, -1, buf, n, NULL, NULL);
    return buf;
}

static wchar_t *drv_wide(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *buf = drv_alloc(n * sizeof(wchar_t));
    MultiByteToWideChar(CP_UTF8, 0, s, -1, buf, n);
    return buf;
}

static _Noreturn void drv_error(const wchar_t *file, int line, int col, const char *msg) {
    fprintf(stderr, "%s:%d:%d: error: %s\n", drv_utf8(file), line, col, msg);
    exit(1);
}

static _Noreturn void drv_fail(const wchar_t *file, const char *msg) {
    drv_error(file, 1, 1, msg);
}

static wchar_t *drv_cat(const wchar_t *a, const wchar_t *b) {
    size_t na = wcslen(a), nb = wcslen(b);
    wchar_t *s = drv_alloc((na + nb + 1) * sizeof(wchar_t));
    wmemcpy(s, a, na);
    wmemcpy(s + na, b, nb + 1);
    return s;
}

static wchar_t *drv_join(const wchar_t *dir, const wchar_t *name) {
    size_t n = wcslen(dir);
    wchar_t *s = drv_alloc((n + wcslen(name) + 2) * sizeof(wchar_t));
    wmemcpy(s, dir, n);
    if (n && dir[n - 1] != L'\\') s[n++] = L'\\';
    wmemcpy(s + n, name, wcslen(name) + 1);
    return s;
}

static int drv_file(const wchar_t *path) {
    DWORD attr = GetFileAttributesW(path);
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

static wchar_t *drv_absolute(const wchar_t *dir) {
    DWORD n = GetFullPathNameW(dir, 0, NULL, NULL);
    if (!n) drv_fail(dir, "cannot resolve path");
    wchar_t *out = drv_alloc(n * sizeof(wchar_t));
    if (!GetFullPathNameW(dir, n, out, NULL)) drv_fail(dir, "cannot resolve path");
    size_t len = wcslen(out);
    while (len > 3 && out[len - 1] == L'\\') out[--len] = 0;
    return out;
}

static int drv_parent(wchar_t *dir) {
    wchar_t *slash = wcsrchr(dir, L'\\');
    if (!slash || !slash[1]) return 0;
    if (slash == dir + 2 && dir[1] == L':') ++slash;
    *slash = 0;
    return 1;
}

static wchar_t *drv_project(const wchar_t *arg) {
    wchar_t *dir = drv_absolute(arg ? arg : L".");
    do {
        wchar_t *manifest = drv_join(dir, L"RYPE.toml");
        if (drv_file(manifest)) {
            free(manifest);
            return dir;
        }
        if (arg) drv_fail(manifest, "missing RYPE.toml at project root");
        free(manifest);
    } while (drv_parent(dir));
    drv_fail(L"RYPE.toml", "no RYPE.toml in this directory or its parents");
}

/* Find the bootstrap headers relative to rype, independent of the project,
   the shell's working directory, and the current Visual Studio installation. */
static wchar_t *drv_root_for(const wchar_t *marker) {
    wchar_t *path = drv_alloc(32768 * sizeof(wchar_t));
    DWORD n = GetModuleFileNameW(NULL, path, 32768);
    if (!n || n == 32768) drv_fail(L"rype", "cannot locate compiler");
    while (drv_parent(path)) {
        wchar_t *header = drv_join(path, marker);
        int found = drv_file(header);
        free(header);
        if (found) return path;
    }
    drv_fail(marker, "cannot locate this RYPE file above the compiler");
}

static wchar_t *drv_home(void) {
    return drv_root_for(L"bootstrap\\BootStrap.c");
}

static char *drv_text(const wchar_t *file, char *s, size_t len) {
    s[len] = 0;
    if (memchr(s, 0, len)) drv_fail(file, "unexpected NUL byte");
    if (len && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, (int)len, NULL, 0))
        drv_fail(file, "expected UTF-8 text");
    if (len >= 3 && !memcmp(s, "\xef\xbb\xbf", 3)) memmove(s, s + 3, len - 2);
    return s;
}

// Only check --stdin populates this list. Project discovery still happens on
// disk, so the stream cannot create new sources, manifests or projects.
typedef struct drv_edit {
    wchar_t *path;
    char *text;
    struct drv_edit *next;
} drv_edit;
static drv_edit *drv_edits;

static char *drv_payload(const wchar_t *file, size_t len) {
    // Grow large buffers only as their bytes arrive, even for a bad header.
    size_t capacity = len > 65536 ? 65536 : len;
    char *data = drv_alloc(capacity + 1);
    for (size_t used = 0; used < len; ) {
        size_t n = capacity - used;
        if (fread(data + used, 1, n, stdin) != n) drv_fail(file, "truncated --stdin record");
        used += n;
        if (used == len) break;
        capacity = used * 2 > len ? len : used * 2;
        data = realloc(data, capacity + 1);
        if (!data) drv_fail(file, "out of memory");
    }
    return drv_text(file, data, len);
}

static void drv_read_edits(void) {
    int fd = _fileno(stdin);
    if (fd < 0 || _setmode(fd, _O_BINARY) < 0) drv_fail(L"<stdin>", "cannot read binary input");
    for (;;) {
        // Windows x64 is little-endian. Both lengths count UTF-8 bytes.
        uint32_t lengths[2];
        size_t n = fread(lengths, 1, sizeof lengths, stdin);
        if (!n && feof(stdin) && !ferror(stdin)) return;
        if (n != sizeof lengths) drv_fail(L"<stdin>", "truncated --stdin header");
        if (!lengths[0] || lengths[0] > 32767 * 3 || lengths[1] >= INT_MAX)
            drv_fail(L"<stdin>", "--stdin record size out of range");
        char *raw = drv_payload(L"<stdin>", lengths[0]);
        wchar_t *path = drv_wide(raw);
        free(raw);
        for (wchar_t *p = path; *p; ++p) if (*p == L'/') *p = L'\\';
        int drive = (path[0] >= L'A' && path[0] <= L'Z') || (path[0] >= L'a' && path[0] <= L'z');
        if (wcslen(path) >= 32768 || !((drive && path[1] == L':' && path[2] == L'\\') ||
            (path[0] == L'\\' && path[1] == L'\\' && path[2])))
            drv_fail(L"<stdin>", "expected an absolute Windows path");
        wchar_t *full = drv_absolute(path);
        free(path);
        drv_edit *entry = drv_alloc(sizeof *entry);
        *entry = (drv_edit){full, drv_payload(full, lengths[1]), drv_edits};
        drv_edits = entry;
    }
}

static char *drv_read(const wchar_t *file) {
    // The driver already resolves project roots and dependencies to absolute
    // paths. Each manifest and source is read once, so transfer its buffer.
    for (drv_edit *entry = drv_edits; entry; entry = entry->next) {
        if (entry->text && CompareStringOrdinal(entry->path, -1, file, -1, TRUE) == CSTR_EQUAL) {
            char *s = entry->text;
            entry->text = NULL;
            return s;
        }
    }
    FILE *f = _wfopen(file, L"rb");
    if (!f || _fseeki64(f, 0, SEEK_END)) drv_fail(file, "cannot open file");
    int64_t len = _ftelli64(f);
    if (len < 0 || len >= INT_MAX) drv_fail(file, "file size out of range");
    rewind(f);
    char *s = drv_alloc((size_t)len + 1);
    if (fread(s, 1, (size_t)len, f) != (size_t)len || fclose(f)) drv_fail(file, "cannot read file");
    return drv_text(file, s, (size_t)len);
}

static char *drv_trim(char *s) {
    s += strspn(s, " \t\r");
    size_t n = strlen(s);
    while (n && strchr(" \t\r", s[n - 1])) s[--n] = 0;
    return s;
}

static int drv_name(const char *name) {
    size_t n = strlen(name);
    if (!n || strspn(name, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.- ") != n ||
        strchr(". ", *name) || strchr(". ", name[n - 1])) return 0;
    /* Windows reserves device names even with extensions. */
    size_t stem = strcspn(name, ".");
    while (stem && name[stem - 1] == ' ') --stem;
    if (stem == 3 && (!_strnicmp(name, "CON", 3) || !_strnicmp(name, "PRN", 3) ||
                     !_strnicmp(name, "AUX", 3) || !_strnicmp(name, "NUL", 3))) return 0;
    return !(stem == 4 && name[3] >= '1' && name[3] <= '9' &&
             (!_strnicmp(name, "COM", 3) || !_strnicmp(name, "LPT", 3)));
}

static void drv_create_file(const wchar_t *path, const char *text) {
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) drv_fail(path, "cannot create new file");
    DWORD length = (DWORD)strlen(text), written;
    BOOL ok = WriteFile(file, text, length, &written, NULL);
    if (!CloseHandle(file) || !ok || written != length) drv_fail(path, "cannot write new file");
}

static int drv_new(const wchar_t *arg, int library) {
    /* Windows may silently remove trailing periods or spaces during resolution. */
    size_t end = wcslen(arg);
    while (end && (arg[end - 1] == L'\\' || arg[end - 1] == L'/')) --end;
    if (!end || arg[end - 1] == L'.' || arg[end - 1] == L' ')
        drv_fail(arg, "invalid Project name for an executable");
    const wchar_t *dir = drv_absolute(arg);
    const wchar_t *slash = wcsrchr(dir, L'\\');
    const char *name = drv_utf8(slash ? slash + 1 : dir);
    if (!drv_name(name)) drv_fail(dir, "invalid Project name for an executable");
    if (!_stricmp(name, "RYPE")) drv_fail(dir, "RYPE is reserved for the compiler project");
    if (!CreateDirectoryW(dir, NULL)) {
        if (GetLastError() == ERROR_ALREADY_EXISTS) drv_fail(dir, "project path already exists");
        drv_fail(dir, "cannot create project directory; check that its parent exists");
    }
    const wchar_t *src = drv_join(dir, L"src");
    if (!CreateDirectoryW(src, NULL)) drv_fail(src, "cannot create source directory");
    const char manifest[] = "[RYPE]\nProject = \"%s\"\nVersion = \"0.0.0.0\"\nRYPE = \"0.0.0.0\"\n%s";
    const char *kind = library ? "Kind = \"library\"\n" : "";
    size_t size = sizeof(manifest) + strlen(name) + strlen(kind);
    char *text = drv_alloc(size);
    snprintf(text, size, manifest, name, kind);
    drv_create_file(drv_join(dir, L"RYPE.toml"), text);
    if (library) drv_create_file(drv_join(src, L"lib.ryp"), "publ func Add(var int a, b {\n    return a + b;\n})\n");
    else drv_create_file(drv_join(src, L"main.ryp"), "publ func main( {\n    return \"Hello, RYPE!\";\n})\n");
    puts(drv_utf8(dir));
    return 0;
}

typedef struct drv_dependency {
    const wchar_t *key, *path, *package_root;
    struct drv_dependency *next;
} drv_dependency;

// Fixed local modules ship alongside the compiler. No dependency value is
// interpreted as an arbitrary path relative to the toolchain.
static const struct {
    const char *id, *module;
    const wchar_t *folder, *source;
} drv_packages[] = {
    {"rype:gamepad", "RYPE.gamepad.controller", L"gamepad", L"src\\gamepad\\controller.ryp"},
    {"rype:vr", "RYPE.vr.openxr", L"vr", L"src\\vr\\openxr.ryp"}
};
#define DRV_PACKAGE_COUNT (sizeof drv_packages / sizeof *drv_packages)

typedef struct {
    const wchar_t *project, *exclude;
    const char *space;
    drv_dependency *deps;
    int library;
    unsigned packages;
} drv_config;

static int drv_spawn(const wchar_t **args, int building);
static int drv_restore;

static int drv_package_tool(const wchar_t *command, const wchar_t *dir, const wchar_t *source) {
    const wchar_t *home = drv_home();
    const wchar_t *tool = drv_join(home, L"bin\\rype-package.exe");
    if (!drv_file(tool)) tool = drv_join(home, L"target\\release\\rype-package.exe");
    if (!drv_file(tool)) drv_fail(home, "missing rype-package.exe. Repair RYPE or run installer/build-packages.ps1");
    const wchar_t *args[] = {tool, command, dir, source, NULL};
    return drv_spawn(args, 0);
}

// A single restore resolves the entire package graph for this local project.
// Editor checks only consult existing files, including for unsaved manifests.
static drv_config drv_manifest_at(const wchar_t *dir, const wchar_t *package_root) {
    drv_config config = {0};
    int restored = 0;
    const wchar_t *path = drv_join(dir, L"RYPE.toml");
    if (!drv_file(path)) drv_fail(path, "missing RYPE.toml at project root");
    char *data = drv_read(path), *line = data, *project = NULL;
    int section = 0, seen = 0, seen_deps = 0, version = 0;
    for (int n = 1; line; n++) {
        char *next = strchr(line, '\n');
        if (next) *next++ = 0;
        char quote = 0;
        for (char *p = line; *p; ++p) {
            if (quote == '"' && *p == '\\' && p[1]) { ++p; continue; }
            if (quote && *p == quote) quote = 0;
            else if (!quote && (*p == '"' || *p == '\'')) quote = *p;
            else if (!quote && *p == '#') { *p = 0; break; }
        }
        char *s = drv_trim(line);
        line = next;
        if (!*s) continue;
        if (*s == '[') {
            if (s[strlen(s) - 1] != ']') drv_error(path, n, 1, "unterminated table");
            s[strlen(s) - 1] = 0;
            char *table = drv_trim(s + 1);
            section = !strcmp(table, "RYPE") ? 1 : !_stricmp(table, "dependencies") ? 2 : 0;
            if (section == 1 && seen++) drv_error(path, n, 1, "duplicate [RYPE] table");
            if (section == 2 && seen_deps++) drv_error(path, n, 1, "duplicate [dependencies] table");
            continue;
        }
        if (!section) continue;
        char *eq = strchr(s, '=');
        if (!eq) drv_error(path, n, 1, "expected key = value");
        *eq = 0;
        int is_name = !strcmp(drv_trim(s), "Project");
        int is_exclude = !strcmp(s, "Exclude");
        int is_kind = !strcmp(s, "Kind");
        int is_space = !strcmp(s, "Namespace");
        if (section == 1 && !is_space && !is_kind && !is_name && !is_exclude && strcmp(s, "Version")) continue;
        char *v = drv_trim(eq + 1);
        size_t len = strlen(v);
        if (len < 3 || (*v != '"' && *v != '\'') || v[len - 1] != *v || memchr(v + 1, *v, len - 2))
            drv_error(path, n, (int)(v - s) + 1, "expected a nonempty quoted string");
        v[len - 1] = 0;
        ++v;
        len -= 2; // exclude both quotes
        if (section == 2) {
            if (!*s || strspn(s, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != strlen(s))
                drv_error(path, n, 1, "invalid dependency key");
            const wchar_t *key = drv_wide(s);
            for (drv_dependency *d = config.deps; d; d = d->next)
                if (!wcscmp(key, d->key)) drv_error(path, n, 1, "duplicate dependency key");
            const wchar_t *local = NULL, *base = NULL;
            if (!strncmp(v, "rype:", 5)) {
                size_t i = 0;
                while (i < DRV_PACKAGE_COUNT && strcmp(v, drv_packages[i].id)) ++i;
                if (i == DRV_PACKAGE_COUNT) drv_error(path, n, 1, "unknown bundled RYPE module");
                config.packages |= 1u << i;
            } else if (!strncmp(v, "ghcr:", 5) || (len >= 5 && !_stricmp(v + len - 5, ".rypp"))) {
                if (package_root && strncmp(v, "ghcr:", 5))
                    drv_error(path, n, 1, "a package cannot load a local archive");
                if (!drv_name(s)) drv_error(path, n, 1, "invalid package key");
                if (drv_restore && !package_root && !restored) {
                    if (drv_package_tool(L"restore", dir, NULL)) exit(1);
                    restored = 1;
                }
                base = package_root ? package_root : dir;
                local = drv_join(drv_join(base, L"target\\packages"), key);
                const wchar_t *marker = drv_join(local, L".rype-source");
                if (!drv_file(drv_join(base, L"RYPE.lock")) || !drv_file(marker) || strcmp(drv_read(marker), v))
                    drv_error(path, n, 1, "package missing or version changed. Run rype use with the quoted dependency value or rype fetch for all");
            } else {
                if (package_root) drv_error(path, n, 1, "a package cannot load a local directory");
                if (v[0] == '/' || strpbrk(v, ":\\*?\"<>|"))
                    drv_error(path, n, 1, "expected a relative dependency directory using '/'");
                local = drv_absolute(drv_join(dir, drv_wide(v)));
            }
            drv_dependency *dep = drv_alloc(sizeof *dep);
            *dep = (drv_dependency){key, local, base, config.deps};
            config.deps = dep;
        } else if (is_space) {
            if (config.space || (*v >= '0' && *v <= '9') ||
                strspn(v, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != strlen(v))
                drv_error(path, n, 1, "expected one Namespace identifier");
            config.space = _strdup(v);
        } else if (is_kind) {
            if (config.library || strcmp(v, "library"))
                drv_error(path, n, 1, "expected a single Kind = \"library\"");
            config.library = 1;
        } else if (is_exclude) {
            if (config.exclude) drv_error(path, n, 1, "duplicate Exclude field");
            if (!drv_name(v)) drv_error(path, n, 1, "Exclude must name one direct subdirectory of src");
            config.exclude = drv_wide(v);
        } else if (is_name) {
            if (project) drv_error(path, n, 1, "duplicate Project field");
            if (!drv_name(v)) drv_error(path, n, 1, "invalid Project name for an executable");
            project = v;
        } else if (version++) drv_error(path, n, 1, "duplicate Version field");
    }
    if (!seen) drv_fail(path, "missing [RYPE] table");
    if (!project) drv_fail(path, "missing [RYPE] Project string");
    if (!version) drv_fail(path, "missing [RYPE] Version string");
    config.project = drv_wide(project);
    if (!config.space) {
        char *ns = drv_alloc(strlen(project) + 2), *p = ns;
        for (char *s = project; *s; ++s) {
            if (strchr(" .-", *s)) continue;
            if (p == ns && *s >= '0' && *s <= '9') *p++ = '_';
            *p++ = *s;
        }
        *p = 0;
        config.space = *ns ? ns : "_";
    }
    free(data);
    return config;
}

static drv_config drv_manifest(const wchar_t *dir) {
    return drv_manifest_at(dir, NULL);
}

typedef struct drv_seen {
    const wchar_t *dir;
    int complete;
    struct drv_seen *next;
} drv_seen;

typedef struct {
    size_t count, capacity;
    const char **paths;
    const wchar_t *exclude;
    drv_seen *seen;
    int compiler;
    unsigned packages;
} drv_files;

static int drv_order(const void *a, const void *b) {
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

static void drv_source(drv_files *files, const wchar_t *path) {
    if (files->count == files->capacity) {
        files->capacity = files->capacity ? 2 * files->capacity : 8;
        files->paths = realloc(files->paths, files->capacity * sizeof(*files->paths));
        if (!files->paths) drv_fail(path, "out of memory");
    }
    files->paths[files->count++] = drv_utf8(path);
}

static void drv_scan(drv_files *files, const wchar_t *dir, int depth, int inside_src) {
    if (depth > 128) drv_fail(dir, "source directory nesting is too deep");
    if (depth) {
        wchar_t *manifest = drv_join(dir, L"RYPE.toml");
        int nested = drv_file(manifest);
        free(manifest);
        if (nested) return;
    }
    WIN32_FIND_DATAW item;
    wchar_t *pattern = drv_join(dir, L"*");
    HANDLE scan = FindFirstFileW(pattern, &item);
    free(pattern);
    if (scan == INVALID_HANDLE_VALUE) drv_fail(dir, "cannot read directory");
    do {
        wchar_t *name = item.cFileName;
        if (!wcscmp(name, L".") || !wcscmp(name, L"..")) continue;
        int link = (item.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
                   && IsReparseTagNameSurrogate(item.dwReserved0);
        if (item.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!_wcsicmp(name, L".git") || (!inside_src && !_wcsicmp(name, L"target"))) continue;
            if (depth == 1 && inside_src && files->exclude && !_wcsicmp(name, files->exclude)) continue;
            if (depth == 1 && inside_src && files->compiler) {
                size_t i = 0;
                while (i < DRV_PACKAGE_COUNT && _wcsicmp(name, drv_packages[i].folder)) ++i;
                if (i < DRV_PACKAGE_COUNT) continue;
            }
            int source = !depth && !_wcsicmp(name, L"src");
            if (link && (source || inside_src)) drv_fail(dir, "links inside src are unsupported");
            if (link) continue;
            wchar_t *path = drv_join(dir, name);
            drv_scan(files, path, depth + 1, inside_src || source);
            free(path);
        } else {
            const wchar_t *ext = wcsrchr(name, L'.');
            if (!ext || _wcsicmp(ext, L".ryp")) continue;
            wchar_t *path = drv_join(dir, name);
            if (!inside_src) drv_fail(path, "all .ryp files must be under the project's src directory");
            if (link) drv_fail(path, "source file links are unsupported");
            drv_source(files, path);
            free(path);
        }
    } while (FindNextFileW(scan, &item));
    if (GetLastError() != ERROR_NO_MORE_FILES) drv_fail(dir, "cannot enumerate directory");
    FindClose(scan);
}

static void drv_collect(drv_files *files, const wchar_t *dir, drv_config config, int depth) {
    if (depth > 128) drv_fail(dir, "dependency nesting is too deep");
    drv_seen *here = drv_alloc(sizeof *here);
    *here = (drv_seen){dir, 0, files->seen};
    files->seen = here;
    size_t before = files->count;
    files->exclude = config.exclude;
    files->compiler = !wcscmp(config.project, L"RYPE");
    files->packages |= config.packages;
    drv_scan(files, dir, 0, 0);
    if (!depth) r_local_files = files->count;
    if (files->count == before)
        drv_fail(drv_join(dir, L"src"), "expected one or more .ryp files under src");
    // Preserve a contiguous root range so only root definitions are exported.
    qsort(files->paths + before, files->count - before, sizeof(*files->paths), drv_order);
    r_modules = realloc(r_modules, files->count * sizeof *r_modules);
    if (!r_modules) drv_fail(dir, "out of memory");
    size_t prefix = strlen(drv_utf8(drv_join(dir, L"src\\")));
    size_t ns = strlen(config.space);
    for (size_t i = before; i < files->count; ++i) {
        const char *rel = files->paths[i] + prefix;
        size_t stem = strlen(rel) - 4;
        char *key = drv_alloc(ns + stem + 2);
        memcpy(key, config.space, ns);
        key[ns] = '.';
        for (size_t k = 0; k < stem; ++k)
            key[ns + 1 + k] = rel[k] == '\\' ? '.' : rel[k];
        key[ns + stem + 1] = 0;
        r_modules[i] = key;
    }
    for (drv_dependency *d = config.deps; d; d = d->next) {
        if (!d->path) continue;
        drv_seen *prior = files->seen;
        while (prior && _wcsicmp(d->path, prior->dir)) prior = prior->next;
        if (prior && !prior->complete) drv_fail(d->path, "circular project dependency");
        if (!prior) drv_collect(files, d->path, drv_manifest_at(d->path, d->package_root), depth + 1);
    }
    here->complete = 1;
}

static const wchar_t *drv_gamepad_header;

static int drv_translate(const wchar_t *dir, FILE *output, int compiler, drv_config config) {
    drv_files files = {0};
    drv_collect(&files, dir, config, 0);
    // Append after local projects so a shared dependency is never exported
    // as part of the consuming library's native or text interface.
    if (files.packages) {
        r_modules = realloc(r_modules, (files.count + DRV_PACKAGE_COUNT) * sizeof *r_modules);
        if (!r_modules) drv_fail(dir, "out of memory");
        for (size_t i = 0; i < DRV_PACKAGE_COUNT; ++i) {
            if (!(files.packages & (1u << i))) continue;
            const wchar_t *source = drv_packages[i].source;
            wchar_t *home = drv_root_for(source);
            wchar_t *path = drv_join(home, source);
            if (!strcmp(drv_packages[i].id, "rype:gamepad"))
                drv_gamepad_header = drv_join(home, L"src\\gamepad\\discover.h");
            r_modules[files.count] = drv_packages[i].module;
            drv_source(&files, path);
            free(path);
            free(home);
        }
    }
    const char **sources = drv_alloc(files.count * sizeof(*sources));
    for (size_t i = 0; i < files.count; ++i) {
        wchar_t *path = drv_wide(files.paths[i]);
        sources[i] = drv_read(path);
        free(path);
    }
    int result = rype_compile(files.paths, sources, files.count, output, compiler);
    for (size_t i = 0; i < files.count; ++i) {
        free((void *)sources[i]);
        free((void *)files.paths[i]);
    }
    free(sources);
    free(files.paths);
    return result;
}

/* Quote every argument using the Windows CRT escaping rules. Neither the
   project name nor a run argument is ever evaluated as a shell command. */
static int drv_spawn(const wchar_t **args, int building) {
    size_t capacity = 1;
    for (size_t i = 0; args[i]; ++i) capacity += 2 * wcslen(args[i]) + 3;
    wchar_t *command = drv_alloc(capacity * sizeof(wchar_t)), *out = command;
    for (size_t i = 0; args[i]; ++i) {
        if (i) *out++ = L' ';
        *out++ = L'"';
        const wchar_t *p = args[i];
        while (*p) {
            size_t n = wcsspn(p, L"\\");
            p += n;
            if (!*p || *p == L'"') n = n * 2 + (*p == L'"');
            while (n--) *out++ = L'\\';
            if (*p) *out++ = *p++;
        }
        *out++ = L'"';
    }
    *out = 0;
    STARTUPINFOW si = {0};
    PROCESS_INFORMATION pi;
    si.cb = sizeof(si);
    if (building) {
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
        si.hStdOutput = si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    }
    if (!CreateProcessW(args[0], command, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi))
        drv_fail(args[0], "could not start process");
    free(command);
    CloseHandle(pi.hThread);
    DWORD code;
    if (WaitForSingleObject(pi.hProcess, INFINITE) != WAIT_OBJECT_0 ||
        !GetExitCodeProcess(pi.hProcess, &code)) drv_fail(args[0], "could not wait for process");
    CloseHandle(pi.hProcess);
    return (int)code;
}

static void drv_mkdir(const wchar_t *path) {
    if (!CreateDirectoryW(path, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
        drv_fail(path, "cannot create build directory");
    DWORD attr = GetFileAttributesW(path);
    if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY))
        drv_fail(path, "expected a directory for build outputs");
}

/* Preserve the previous successful .c when translation fails, and its
   timestamp when the compiler produced exactly the same bytes. */
static const wchar_t *drv_temporary;
static const wchar_t *drv_pending_header;
static void drv_discard_header(void) {
    if (drv_pending_header) DeleteFileW(drv_pending_header);
}
static FILE *drv_open_output;
static void drv_cleanup(void) {
    if (drv_open_output) fclose(drv_open_output);
    if (drv_temporary) DeleteFileW(drv_temporary);
}

static int drv_same(const wchar_t *a, const wchar_t *b) {
    FILE *old = _wfopen(a, L"rb");
    if (!old) return 0;
    FILE *fresh = _wfopen(b, L"rb");
    if (!fresh) drv_fail(b, "cannot read compiler output");
    char x[16384], y[16384];
    int same;
    do {
        size_t n = fread(x, 1, sizeof x, old);
        same = fread(y, 1, sizeof y, fresh) == n && memcmp(x, y, n) == 0;
        if (n < sizeof x) break;
    } while (same);
    same = same && !ferror(old) && !ferror(fresh);
    fclose(old);
    fclose(fresh);
    return same;
}

// Both compile and emit-c publish matching declarations for linked hosts.
static const wchar_t *drv_stage_header(const wchar_t *path, const wchar_t *suffix) {
    if (!r_prototypes && !drv_file(path)) return NULL;
    const wchar_t *tmp = drv_cat(path, suffix);
    FILE *out = _wfopen(tmp, L"wb");
    if (!out) drv_fail(tmp, "cannot create native header");
    drv_temporary = tmp;
    fputs("/* Generated by RYPE. Read the output only on RYPE_NATIVE_OK. */\n"
          "#pragma once\n#include <stdint.h>\n#include <stddef.h>\n"
          "#ifndef RYPE_NATIVE_STATUS_H\n#define RYPE_NATIVE_STATUS_H\n"
          "enum { RYPE_NATIVE_OK = 0, RYPE_NATIVE_NIL = 1, RYPE_NATIVE_ARGUMENT = -3,\n"
          "       RYPE_NATIVE_RESULT = -4, RYPE_NATIVE_RUNTIME = -5 };\n#endif\n"
          "#ifdef __cplusplus\nextern \"C\" {\n#endif\n", out);
    for (RPiece *p = r_prototypes; p; p = p->next) {
        fwrite(p->text.s, 1, r_len(p->text), out);
        fputs(";\n", out);
    }
    fputs("#ifdef __cplusplus\n}\n#endif\n", out);
    int failed = ferror(out);
    if (fclose(out) || failed) drv_fail(tmp, "cannot write native header");
    if (drv_same(path, tmp)) {
        drv_cleanup();
        tmp = NULL;
    }
    drv_temporary = NULL;
    return tmp;
}

typedef struct {
    FILETIME modified;
    DWORD high, low;
} drv_stamp;

static int drv_identity(const wchar_t *name, drv_stamp *entry) {
    WIN32_FILE_ATTRIBUTE_DATA attr;
    if (!GetFileAttributesExW(name, GetFileExInfoStandard, &attr)) return 0;
    entry->modified = attr.ftLastWriteTime;
    entry->low = attr.nFileSizeLow;
    entry->high = attr.nFileSizeHigh;
    return 1;
}

enum { DRV_DEPENDENCIES = 9 };
static int drv_cache(const wchar_t *stamp, const wchar_t **inputs, int save) {
    drv_stamp current[DRV_DEPENDENCIES], prior[DRV_DEPENDENCIES];
    for (int i = 0; i < DRV_DEPENDENCIES; i++)
        if (!drv_identity(inputs[i], &current[i])) return 0;
    FILE *f = _wfopen(stamp, save ? L"wb" : L"rb");
    if (!f) return 0;
    int result;
    if (save)
        result = fwrite(current, sizeof current, 1, f) == 1 && fputc(r_prune, f) != EOF;
    else
        result = fread(prior, sizeof prior, 1, f) == 1 &&
                 !memcmp(current, prior, sizeof prior) && fgetc(f) == r_prune;
    fclose(f);
    return result;
}

/* Use the environment captured by the bootstrap script for cl only. */
static int drv_native(const wchar_t *stem, const wchar_t *source, const wchar_t *exe,
                      const wchar_t *suffix, int release, int compiler, int same) {
    const wchar_t *home = drv_home();
    const wchar_t *headers = drv_join(home, L"bootstrap");
    const wchar_t *env = drv_join(home, L"target\\msvc.env");
    const wchar_t *keys[] = { L"PATH", L"INCLUDE", L"LIB" };
    const wchar_t *old[3], *values[3] = {0};
    int captured = drv_file(env);
    if (captured) {
        char *data = drv_read(env), *line = data;
        while (line) {
            char *next = strchr(line, '\n');
            if (next) *next++ = 0;
            line = drv_trim(line);
            char *eq = strchr(line, '=');
            if (eq) {
                *eq = 0;
                wchar_t *key = drv_wide(line);
                for (int i = 0; i < 3; ++i)
                    if (!_wcsicmp(key, keys[i])) values[i] = drv_wide(eq + 1);
                free(key);
            }
            line = next;
        }
        free(data);
        for (int i = 0; i < 3; ++i) {
            old[i] = _wgetenv(keys[i]);
            if (!values[i] || !SetEnvironmentVariableW(keys[i], values[i]))
                drv_fail(env, "invalid toolchain environment; rerun bootstrap");
        }
    }
    wchar_t cl[32768];
    const wchar_t *path = captured ? values[0] : _wgetenv(L"PATH");
    DWORD len = path ? SearchPathW(path, L"cl.exe", NULL, 32768, cl, NULL) : 0;
    if (!len || len >= 32768) drv_fail(env, "MSVC cl.exe not found; rerun bootstrap from a Visual Studio developer shell");
    const wchar_t *stamp = drv_cat(stem, compiler ? L".compiler.stamp" : L".stamp");
    const wchar_t *pdb = drv_cat(stem, L".pdb");
    const wchar_t *runtime = drv_join(home, L"target\\runtime.obj");
    const wchar_t *abi = drv_join(headers, L"BootStrap.c");
    drv_stamp obj_stamp, abi_stamp;
    /* A missing or outdated object falls back to compiling the C runtime in
       the application translation unit. Never link an obsolete ABI. */
    int link_object = !compiler && !r_library && drv_identity(runtime, &obj_stamp)
                   && drv_identity(abi, &abi_stamp)
                   && CompareFileTime(&obj_stamp.modified, &abi_stamp.modified) >= 0;
    const wchar_t *implib = drv_cat(stem, L".lib");
    const wchar_t *inputs[] = {
        source, exe, abi, env, cl, link_object ? runtime : source,
        release ? exe : pdb, r_library ? implib : exe,
        drv_gamepad_header ? drv_gamepad_header : source
    };
    _Static_assert(sizeof(inputs) / sizeof(inputs[0]) == DRV_DEPENDENCIES, "cache dependencies");
    int result = 0;
    if (!same || !captured || !drv_cache(stamp, inputs, 0)) {
        // Preserve the final DLL basename in its import library.
        const wchar_t *staging = drv_cat(stem, suffix);
        if (r_library && !CreateDirectoryW(staging, NULL)) drv_fail(staging, "cannot stage library");
        const wchar_t *tmp = r_library ? drv_join(staging, wcsrchr(exe, L'\\') + 1) : drv_cat(staging, L".exe");
        const wchar_t *args[] = {
            cl, L"/nologo", L"/utf-8", L"/std:c17", L"/W3",
            release ? L"/O2" : L"/Od", release ? L"/DNDEBUG" : L"/D_DEBUG",
            release ? L"/Ob3" : L"/Z7", L"/Gy",
            compiler ? L"/DRYPE_COMPILER" : link_object ? L"/DRYPE_PROGRAM" : L"/DRYPE_INLINE",
            r_library ? L"/LD" : L"/MT", L"/I", headers,
            drv_cat(L"/Fo", drv_cat(stem, L".obj")), drv_cat(L"/Fe", tmp), source,
            L"/link", L"/STACK:8388608", L"/INCREMENTAL:NO",
            release ? L"/DEBUG:NONE" : L"/DEBUG:FULL",
            release ? L"/OPT:ICF" : drv_cat(L"/PDB:", pdb),
            release || r_prune ? L"/OPT:REF" : L"/OPT:NOREF",
            r_library ? drv_cat(L"/IMPLIB:", implib) : link_object ? runtime : NULL, NULL
        };
        drv_temporary = tmp;
        result = drv_spawn(args, 1);
        if (!result) {
            if (!MoveFileExW(tmp, exe, MOVEFILE_REPLACE_EXISTING))
                drv_fail(exe, "cannot replace executable; close it or build with another compiler stage");
            drv_temporary = NULL;
            if (captured) drv_cache(stamp, inputs, 1);
        }
        if (r_library) {
            if (result) drv_cleanup();
            RemoveDirectoryW(staging);
        }
    }
    if (captured) {
        for (int i = 0; i < 3; ++i) SetEnvironmentVariableW(keys[i], old[i]);
    }
    return result;
}

typedef struct {
    const wchar_t *name, *triple;
    enum { DRV_WINDOWS, DRV_LINUX, DRV_MACOS, DRV_ANDROID } os;
    const wchar_t *aliases[4];
} drv_target;

static const drv_target *drv_find_target(const wchar_t *name) {
    static const drv_target platforms[] = {
        {L"windows-x86_64", L"x86_64-windows-gnu", DRV_WINDOWS, {L"x86_64-windows"}},
        {L"windows-arm64", L"aarch64-windows-gnu", DRV_WINDOWS, {L"arm64-windows", L"aarch64-windows", L"windows-aarch64"}},
        {L"linux-x86_64", L"x86_64-linux-musl", DRV_LINUX, {L"x86_64-linux"}},
        {L"linux-arm64", L"aarch64-linux-musl", DRV_LINUX, {L"arm64-linux", L"aarch64-linux", L"linux-aarch64"}},
        {L"macos-x86_64", L"x86_64-macos", DRV_MACOS, {0}},
        {L"macos-arm64", L"aarch64-macos", DRV_MACOS, {L"arm64-macos", L"macos-aarch64"}},
        {L"android-arm64", L"aarch64-linux-android26", DRV_ANDROID, {L"arm64-android", L"aarch64-android", L"android-aarch64"}}
    };
    for (size_t i = 0; i < sizeof platforms / sizeof *platforms; ++i) {
        const drv_target *p = &platforms[i];
        if (!_wcsicmp(name, p->name) || !_wcsicmp(name, p->triple)) return p;
        for (size_t k = 0; p->aliases[k]; ++k)
            if (!_wcsicmp(name, p->aliases[k])) return p;
    }
    drv_fail(name, "unknown --target; use windows, linux or macos with -x86_64 or -arm64, or android-arm64");
}

static const wchar_t *drv_zig(void) {
    const wchar_t *zig = _wgetenv(L"RYPE_ZIG");
    if (zig && *zig) {
        int drive = (zig[0] >= L'A' && zig[0] <= L'Z') || (zig[0] >= L'a' && zig[0] <= L'z');
        if (!((drive && zig[1] == L':' && (zig[2] == L'\\' || zig[2] == L'/')) ||
              (zig[0] == L'\\' && zig[1] == L'\\' && zig[2])) || !drv_file(zig))
            drv_fail(zig, "RYPE_ZIG must be the absolute path to zig.exe");
        return zig;
    }
    const wchar_t *local = _wgetenv(L"LOCALAPPDATA");
    if (local && *local) {
        zig = drv_join(local, L"RYPE\\toolchains\\zig-x86_64-windows-0.14.1\\zig.exe");
        if (drv_file(zig)) return zig;
    }
    const wchar_t *path = _wgetenv(L"PATH");
    wchar_t *found = drv_alloc(32768 * sizeof(wchar_t));
    DWORD len = path && *path ? SearchPathW(path, L"zig.exe", NULL, 32768, found, NULL) : 0;
    if (!len || len >= 32768) drv_fail(L"rype", "--target requires Zig; set RYPE_ZIG to the absolute path to zig.exe");
    return found;
}

// Android applications load RYPE through the native ABI. The NDK supplies
// Bionic and the API-level sysroot needed on standalone headsets.
static int drv_android(const drv_target *platform, const wchar_t *source, const wchar_t *output, int release) {
    const wchar_t *root = _wgetenv(L"ANDROID_NDK_HOME");
    if (!root || !*root) root = _wgetenv(L"ANDROID_NDK_ROOT");
    if (!root || !*root || !(((root[0] >= L'A' && root[0] <= L'Z') ||
        (root[0] >= L'a' && root[0] <= L'z')) && root[1] == L':' &&
        (root[2] == L'\\' || root[2] == L'/')))
        drv_fail(L"android-arm64", "set ANDROID_NDK_HOME to the absolute path of the Android NDK");
    const wchar_t *clang = drv_join(root, L"toolchains\\llvm\\prebuilt\\windows-x86_64\\bin\\clang.exe");
    if (!drv_file(clang)) drv_fail(clang, "cannot find the Android NDK compiler");
    const wchar_t *args[] = {
        clang, L"-target", platform->triple, L"-std=c17", L"-shared", L"-fPIC",
        L"-fvisibility=hidden", L"-Wl,-z,max-page-size=16384", L"-Wl,--no-undefined",
        L"-Xlinker", L"-soname", L"-Xlinker", wcsrchr(output, L'\\') + 1,
        L"-I", drv_join(drv_home(), L"bootstrap"),
        release ? L"-O2" : L"-O0", release ? L"-DNDEBUG" : L"-g",
        release ? L"-s" : L"-fno-omit-frame-pointer",
        L"-o", output, source, L"-lm", L"-ldl", NULL
    };
    return drv_spawn(args, 1);
}

static int drv_cross(const drv_target *platform, const wchar_t *source, const wchar_t *output, int release) {
    if (platform->os == DRV_ANDROID) return drv_android(platform, source, output, release);
    // Static musl cannot dlopen. Only retained native imports require a
    // dynamic executable. Shared libraries already use the host's glibc.
    const wchar_t *triple = platform->triple;
    if ((r_library || r_needs_loader) && platform->os == DRV_LINUX)
        triple = triple[0] == L'x' ? L"x86_64-linux-gnu" : L"aarch64-linux-gnu";
    const wchar_t *args[] = {
        drv_zig(), L"cc", L"-target", triple, L"-std=c17",
        L"-I", drv_join(drv_home(), L"bootstrap"),
        release ? L"-O2" : L"-O0", release ? L"-DNDEBUG" : L"-g",
        release ? L"-s" : L"-fno-omit-frame-pointer",
        L"-o", output, source,
        r_library ? L"-shared" : platform->os == DRV_WINDOWS ? L"-municode" :
            platform->os == DRV_LINUX && r_needs_loader ? L"-ldl" : NULL,
        r_library ? L"-fPIC" : NULL,
        r_library && platform->os != DRV_WINDOWS ? L"-fvisibility=hidden" : NULL,
        r_library && platform->os == DRV_LINUX && r_needs_loader ? L"-ldl" : NULL, NULL
    };
    int code = drv_spawn(args, 1);
    if (!code && !drv_file(output)) drv_fail(output, "Zig did not write the requested output");
    return code;
}

// Installed toolchains ship the matching SDL runtime. Leave a project's
// own DLL in place, and never copy a host DLL into a different target.
static void drv_gamepad_runtime(const wchar_t *profile, const drv_target *platform) {
    if (!r_needs_gamepad || (platform && platform->os != DRV_WINDOWS)) return;
#if defined(_M_ARM64) || defined(__aarch64__)
    const wchar_t *host = L"windows-arm64";
#else
    const wchar_t *host = L"windows-x86_64";
#endif
    if (platform && wcscmp(platform->name, host)) return;
    const wchar_t *runtime = drv_join(drv_home(), L"runtime");
    const wchar_t *sdl = drv_join(runtime, L"SDL3.dll");
    if (!drv_file(sdl)) return;
    const wchar_t *file = drv_join(profile, L"SDL3.dll");
    if (!CopyFileW(sdl, file, TRUE) && GetLastError() != ERROR_FILE_EXISTS)
        drv_fail(file, "could not copy SDL3.dll to gamepad output");
    const wchar_t *license = drv_join(profile, L"SDL3-LICENSE.txt");
    if (!CopyFileW(drv_join(runtime, L"SDL3-LICENSE.txt"), license, TRUE) && GetLastError() != ERROR_FILE_EXISTS)
        drv_fail(license, "could not copy SDL3 license");
}

static int drv_help(FILE *out) {
    fputs("Usage: rype new <directory> [--lib]\n"
          "       rype check [project-dir] [--lib] [--stdin]\n"
          "       rype package|fetch [project-dir]\n"
          "       rype use \"dependency-source\" [project-dir]\n"
          "       rype compile|emit-c|run [project-dir] [options] [-- args...]\n"
          "       rype exports <library.dll>\n"
          "       rype call <library.dll> <function> [arguments...]\n"
          "  --version  Print compiler version and host architecture\n"
          "  new      Create a new directory with RYPE.toml and src/main.ryp\n"
          "  check    Validate the manifest and all .ryp sources without writing output\n"
          "  compile  Build target/release/RYPE-Output.exe by default\n"
          "  package  Check and bundle library sources as target/package/Project-Version.rypp\n"
          "  fetch    Restore .rypp dependencies and pin their contents in RYPE.lock\n"
          "  use      Restore one exact [dependencies] value for offline editing\n"
          "  emit-c   Write C and any .native.h declarations without linking\n"
          "  run      Build and run, forwarding arguments after --\n"
          "Options:\n"
          "  --package         Same as rype package (compile only)\n"
          "  --lib             Export public functions and methods in a shared library\n"
          "  --target OS-ARCH  Cross-compile, or select an emit-c output directory\n"
          "                    windows-x86_64, windows-arm64, linux-x86_64, linux-arm64,\n"
          "                    macos-x86_64, macos-arm64, android-arm64 (NDK, --lib)\n"
          "  --stdin           Check editor buffers (uint32 LE path and text lengths, then UTF-8 absolute path and text)\n"
          "  --debug           Disable optimization and write symbols under target/debug\n"
          "  --name FILENAME   Set the output basename without a path\n"
          "  --exclude Unused  Keep enabled imports and code used by main or DLL exports\n"
          "Without project-dir, the nearest RYPE.toml in this directory or its parents is used.\n", out);
    return out == stdout ? 0 : 2;
}

static const wchar_t *drv_output_name(const wchar_t *arg) {
    char *name = drv_utf8(arg);
    size_t n = strlen(name);
    if (n >= 4 && (!_stricmp(name + n - 4, ".exe") || !_stricmp(name + n - 4, ".dll"))) name[n - 4] = 0;
    if (!drv_name(name) || *name == '-')
        drv_fail(arg, "expected a valid filename without a path after --name");
    return drv_wide(name);
}

static int drv_cli(int argc, wchar_t **argv) {
    if (argc == 2 && (!wcscmp(argv[1], L"--version") || !wcscmp(argv[1], L"-V"))) {
#ifndef RYPE_VERSION
#define RYPE_VERSION "0.0.0.0"
#endif
#if defined(_M_ARM64) || defined(__aarch64__)
        puts("RYPE " RYPE_VERSION " (windows-arm64)");
#else
        puts("RYPE " RYPE_VERSION " (windows-x86_64)");
#endif
        return 0;
    }
    if (argc < 2 || !wcscmp(argv[1], L"--help") || !wcscmp(argv[1], L"-h"))
        return drv_help(stdout);
    int listing = !wcscmp(argv[1], L"exports");
    if (listing || !wcscmp(argv[1], L"call")) {
        if (listing ? argc != 3 : argc < 4) return drv_help(stderr);
        rype_library lib = {0};
        if (!rype_open(&lib, argv[2])) drv_fail(argv[2], "cannot load RYPE library");
        int status = 0;
        if (listing) fputs(lib.exports(), stdout);
        else {
            char *out = NULL;
            const char **args = argc > 4 ? drv_alloc((argc - 4) * sizeof(*args)) : NULL;
            for (int i = 4; i < argc; ++i) args[i-4] = drv_utf8(argv[i]);
            status = lib.call(drv_utf8(argv[3]), argc - 4, args, &out);
            if (status < 0) fprintf(stderr, "rype: error: %s\n", out ? out : "call failed");
            else if (status != RYPE_VOID) puts(out ? out : "NILE");
            lib.release(out);
        }
        rype_close(&lib);
        return status < 0;
    }
    if (!wcscmp(argv[1], L"new")) {
        int lib = argc == 4 && (!wcscmp(argv[2], L"--lib") || !wcscmp(argv[3], L"--lib"));
        if (argc != 3 && !lib) return drv_help(stderr);
        const wchar_t *folder = argv[lib && !wcscmp(argv[2], L"--lib") ? 3 : 2];
        if (!*folder || folder[0] == L'-') return drv_help(stderr);
        return drv_new(folder, lib);
    }
    if (!wcscmp(argv[1], L"use")) {
        if ((argc != 3 && argc != 4) || !*argv[2] || argv[2][0] == L'-' ||
            (argc == 4 && (!*argv[3] || argv[3][0] == L'-')))
            drv_fail(L"rype", "usage: rype use \"dependency-source\" [project-dir]");
        // Normal project collection would restore every dependency.
        return drv_package_tool(L"use", drv_project(argc == 4 ? argv[3] : NULL), argv[2]);
    }
    int check = !wcscmp(argv[1], L"check"), emit = !wcscmp(argv[1], L"emit-c");
    int run = !wcscmp(argv[1], L"run"), release = 1, read_edits = 0;
    int pack = !wcscmp(argv[1], L"package"), fetch = !wcscmp(argv[1], L"fetch");
    int compile = !wcscmp(argv[1], L"compile");
    if (!check && !emit && !run && !compile && !pack && !fetch) return drv_help(stderr);
    const wchar_t *arg = NULL, *name = NULL;
    const drv_target *platform = NULL;
    int i = 2;
    for (; i < argc; ++i) {
        if (run && !wcscmp(argv[i], L"--")) { ++i; break; }
        if (argv[i][0] != L'-' && !arg) arg = argv[i];
        else if (compile && !pack && !wcscmp(argv[i], L"--package")) pack = 1;
        else if (pack || fetch) drv_fail(argv[i], "package and fetch accept only a project directory");
        else if (!wcscmp(argv[i], L"--lib") && !r_library) r_library = 1;
        else if (check && !wcscmp(argv[i], L"--stdin") && !read_edits) read_edits = 1;
        else if (!check && !wcscmp(argv[i], L"--debug") && release) release = 0;
        else if (!wcscmp(argv[i], L"--target") && !platform) {
            if (check || run) drv_fail(L"rype", "--target is only supported by compile and emit-c");
            if (++i == argc) drv_fail(L"rype", "--target requires an OS-ARCH name");
            platform = drv_find_target(argv[i]);
        } else if (!check && !wcscmp(argv[i], L"--name") && !name) {
            if (++i == argc) drv_fail(L"rype", "--name requires a filename");
            name = drv_output_name(argv[i]);
        } else if (!check && !wcscmp(argv[i], L"--exclude") && !r_prune) {
            if (++i == argc || _wcsicmp(argv[i], L"Unused"))
                drv_fail(L"rype", "expected --exclude Unused");
            r_prune = 1;
        } else drv_fail(argv[i], "unexpected or repeated option or project path");
    }
    if (pack && (name || platform || !release || r_library || r_prune))
        drv_fail(L"rype", "--package cannot be combined with native build options");
    const wchar_t *dir = drv_project(arg);
    drv_restore = !check;
    if (read_edits) drv_read_edits();
    drv_config config = drv_manifest(dir);
    if (fetch) {
        drv_files files = {0};
        drv_collect(&files, dir, config, 0);
        return 0;
    }
    int compiler = !wcscmp(config.project, L"RYPE");
    r_library |= config.library;
    if (pack) r_library = RYPE_PACKAGE_CHECK;
    if (platform && compiler) drv_fail(dir, "--target cannot cross-compile the RYPE compiler");
    if (platform && platform->os == DRV_ANDROID && !r_library)
        drv_fail(dir, "android-arm64 requires --lib or Kind = \"library\" for an Android host");
    if (r_library && compiler) drv_fail(dir, "cannot build the compiler as a library");
    if (r_library && run) drv_fail(dir, "compile the library and use rype call");
    if (check || pack) {
        int status = drv_translate(dir, NULL, compiler, config);
        r_cleanup();
        while (drv_edits) {
            drv_edit *entry = drv_edits;
            drv_edits = entry->next;
            free(entry->text);
            free(entry->path);
            free(entry);
        }
        if (pack && !status) return drv_package_tool(L"pack", dir, NULL);
        return status;
    }

    const wchar_t *target = drv_join(dir, L"target");
    drv_mkdir(target);
    const wchar_t *extension = r_library ? L".dll" : L".exe";
    if (platform) {
        target = drv_join(target, platform->name);
        drv_mkdir(target);
        if (platform->os != DRV_WINDOWS) {
            extension = !r_library ? L"" : platform->os == DRV_MACOS ? L".dylib" : L".so";
            const wchar_t *dot = name ? wcsrchr(name, L'.') : NULL;
            if (dot && !_wcsicmp(dot, extension)) {
                wchar_t *base = _wcsdup(name);
                base[dot - name] = 0;
                name = drv_output_name(base);
                free(base);
            }
        }
    }
#ifdef RYPE_BOOTSTRAP
    const wchar_t *profile = drv_join(target, L"stage1");
#else
    const wchar_t *profile = drv_join(target, release ? L"release" : L"debug");
#endif
    drv_mkdir(profile);
    const wchar_t *stem = drv_join(profile, name ? name : L"RYPE-Output");
    const wchar_t *source = drv_cat(stem, L".c");
    wchar_t suffix[32];
    swprintf(suffix, 32, L".tmp-%lu", GetCurrentProcessId());
    const wchar_t *tmp = drv_cat(source, suffix);
    FILE *output = _wfopen(tmp, L"wb");
    if (!output) drv_fail(tmp, "cannot write generated C");
    drv_temporary = tmp;
    drv_open_output = output;
    atexit(drv_cleanup);
    int result = drv_translate(dir, output, compiler, config);
    int failed = ferror(output);
    drv_open_output = NULL;
    if (fclose(output) || failed) drv_fail(source, "failed to save generated C");
    if (result) return result;
    int same = drv_same(source, tmp);
    if (same) drv_cleanup();
    else if (!MoveFileExW(tmp, source, MOVEFILE_REPLACE_EXISTING))
        drv_fail(source, "cannot replace generated C");
    drv_temporary = NULL;
    const wchar_t *header = r_library ? drv_cat(stem, L".native.h") : NULL;
    drv_pending_header = header ? drv_stage_header(header, suffix) : NULL;
    if (drv_pending_header) atexit(drv_discard_header);
    r_cleanup();
    const wchar_t *exe = drv_cat(stem, extension);
    if (!emit) {
        result = platform ? drv_cross(platform, source, exe, release)
                          : drv_native(stem, source, exe, suffix, release, compiler, same);
    }
    if (result) return result;
    if (!emit) drv_gamepad_runtime(profile, platform);
    if (drv_pending_header) {
        if (!MoveFileExW(drv_pending_header, header, MOVEFILE_REPLACE_EXISTING))
            drv_fail(header, "cannot replace native header");
        drv_pending_header = NULL;
    }
    if (emit) { puts(drv_utf8(source)); return 0; }
    if (!run) { puts(drv_utf8(exe)); return 0; }
    const wchar_t **args = drv_alloc((argc - i + 2) * sizeof(*args));
    args[0] = exe;
    size_t n = 1;
    while (i < argc) args[n++] = argv[i++];
    args[n] = NULL;
    return drv_spawn(args, 0);
}

#ifndef RYPE_BOOTSTRAP
int wmain(int argc, wchar_t **argv) { return drv_cli(argc, argv); }
#endif
#endif /* RYPE_POSIX_DRIVER */

#elif defined(RYPE_EMBEDDED)
static V rf_main(void);
V r_program(void) { return rf_main(); }
#endif

#ifdef RYPE_BOOTSTRAP
/* ---- Native bootstrap ---- */
static void save_toolchain(void) {
    const wchar_t *keys[] = {L"PATH", L"INCLUDE", L"LIB"};
    const wchar_t *tmp = L"target\\msvc.env.new";
    FILE *file = _wfopen(tmp, L"wb");
    if (!file) drv_fail(tmp, "cannot create toolchain file");
    for (size_t i = 0; i < 3; ++i) {
        const wchar_t *value = _wgetenv(keys[i]);
        if (!value || !*value || wcspbrk(value, L"\r\n"))
            drv_fail(keys[i], "run bootstrap inside an x64 MSVC developer prompt");
        fprintf(file, "%s=%s\n", drv_utf8(keys[i]), drv_utf8(value));
    }
    if (ferror(file) || fclose(file) ||
        !MoveFileExW(tmp, L"target\\msvc.env", MOVEFILE_REPLACE_EXISTING))
        drv_fail(tmp, "cannot save the MSVC environment");
}

int wmain(void) {
    const wchar_t *home = drv_home();
    if (!SetCurrentDirectoryW(home)) drv_fail(home, "cannot enter compiler directory");
    if (wcscmp(drv_manifest(home).project, L"RYPE"))
        drv_fail(home, "expected the RYPE compiler project");
    const wchar_t *arch = _wgetenv(L"VSCMD_ARG_TGT_ARCH");
    if (arch && _wcsicmp(arch, L"x64")) drv_fail(home, "expected an x64 MSVC toolchain");
    wchar_t cl[32768];
    DWORD len = SearchPathW(_wgetenv(L"PATH"), L"cl.exe", NULL, 32768, cl, NULL);
    if (!len || len >= 32768) drv_fail(home, "run bootstrap from an x64 MSVC developer prompt");
    drv_mkdir(L"target");
    save_toolchain();
    const wchar_t *runtime[] = {
        cl, L"/nologo", L"/std:c17", L"/utf-8", L"/O2", L"/Gy", L"/c",
        L"/DRYPE_RUNTIME_IMPL", L"/Fotarget\\runtime.obj", L"bootstrap\\BootStrap.c", NULL
    };
    if (drv_spawn(runtime, 1)) return 1;
    // The snapshot compiles the current frontend. That frontend builds the
    // release compiler, which must then emit identical C for the same source.
    wchar_t *stage1[] = {L"rype", L"compile", L"--name", L"rype"};
    const wchar_t *stage2[] = {L"target\\stage1\\rype.exe", L"compile", L"--name", L"rype", NULL};
    const wchar_t *stage3[] = {L"target\\release\\rype.exe", L"emit-c", L"--debug", L"--name", L"rype", NULL};
    if (drv_cli(4, stage1) || drv_spawn(stage2, 0) || drv_spawn(stage3, 0)) return 1;
    if (!drv_same(L"target\\release\\rype.c", L"target\\debug\\rype.c"))
        drv_fail(home, "self-host check failed: stage 2 and 3 generated different C");
    puts("Self-host check passed. Compiler ready at target\\release\\rype.exe");
    return 0;
}

/* BEGIN GENERATED RYPE SEED */
static V rg_Pass;
static V rg_File;
static V rg_Source;
static V rg_Cursor;
static V rg_Offset;
static V rg_MainAt;
static V rg_Token;
static V rg_Kind;
static V rg_Arity;
static V rg_Target;
static V rg_Classes;
static V rg_Fields;
static V rg_Names;
static V rg_Types;
static V rg_Owner;
static V rg_TempId;
static V rg_Precedence;
static V rg_Operators;
static V rg_Library;
static V rg_PublicClass;
static V rg_Exports;
static V rg_ExportCount;
static V rg_NativeExports;
static V rg_NativeCount;
static V rg_NativeReturn;
static V rg_NativeLeaf;
static V rg_GlobalNames;
static V rg_GlobalCount;
static V rg_Modules;
static V rg_Origins;
static V rg_Included;
static V rg_Permissions;
static V rg_Allowed;
static V rg_Body;
static V rg_Records;
static V rg_Arrays;
static V rg_Constants;
static V rg_ParamRefs;
static V rg_WideLiteral;
static V rg_KnownInt;
static V rg_SnapshotLocals;
static V rf_main(void);
static V rf_Binary(V in_op,V in_priority,V in_name);
static V rf_Register(V in_name,V in_count,V in_symbol,V in_at);
static V rf_Builtin(V in_name,V in_count);
static V rf_Builtins(void);
static V rf_Unit(void);
static V rf_GlobalConst(void);
static V rf_AddField(V in_name,V in_ty,V in_at);
static V rf_Field(void);
static V rf_Class(void);
static V rf_Bind(V in_name,V in_lvalue,V in_ty,V in_at);
static V rf_Resolve(V v_scope,V in_name,V in_at);
static V rf_Function(V in_visible,V in_direct);
static V rf_Wrapper(V in_name,V in_symbol,V in_count,V in_at);
static V rf_SkipBlock(void);
static V rf_Temp(V in_code);
static V rf_Truth(V in_value);
static V rf_Expr(V in_minimum);
static V rf_Pattern(V in_value);
static V rf_RadixLiteral(void);
static V rf_Literal(void);
static V rf_Atom(void);
static V rf_ReadBinding(V in_name,V in_at,V in_deref);
static V rf_Get(void);
static V rf_Call(void);
static V rf_IndexFile(V in_index);
static V rf_IndexName(V in_name,V in_index);
static V rf_Imports(void);
static V rf_ImportFile(V in_count,V in_entry);
static V rf_WalkImports(V in_enable,V in_entry);
static V rf_Definition(V in_symbol);
static V rf_RequireImport(V in_symbol,V in_at);
static V rf_ErrorAt(V in_at,V in_message);
static V rf_Error(V in_message);
static V rf_Letter(V in_c);
static V rf_Decimal(V in_c);
static V rf_Next(void);
static V rf_Accept(V in_expected);
static V rf_Expect(V in_expected);
static V rf_Identifier(void);
static V rf_Expose(V in_name,V in_symbol,V in_count);
static V rf_EmitLibrary(void);
static V rf_NativeType(V in_result);
static V rf_RegisterNative(V v_signature,V in_name,V in_count,V in_result);
static V rf_CType(V in_ty);
static V rf_NativeValue(V in_ty,V in_arg);
static V rf_NativeWrapper(V v_signature);
static V rf_EmitNative(void);
static V rf_Block(V in_nested);
static V rf_Statement(void);
static V rf_Scalar(V in_ty);
static V rf_TypeName(void);
static V rf_IsRef(V in_ty);
static V rf_RefType(V in_ty);
static V rf_Borrow(V in_ty);
static V rf_Cast(V in_ty,V in_code);
static V rf_Record(void);
static V rf_Member(V in_ty,V in_field,V in_at);
static V rf_NewRecord(V in_ty,V in_literal);
static V rf_TypedValue(V in_ty);
static V rf_main(void){
r_enter();
V t0=bi_table();
rg_Records=t0;
V t1=bi_table();
rg_Arrays=t1;
V t2=bi_table();
rg_Constants=t2;
V t3=bi_table();
rg_ParamRefs=t3;
rg_MainAt=r_i(0LL);
V t4=bi_table();
rg_Arity=t4;
V t5=bi_table();
rg_Target=t5;
V t6=bi_table();
rg_Classes=t6;
V t7=bi_table();
rg_Fields=t7;
V t8=bi_table();
rg_Precedence=t8;
V t9=bi_table();
rg_Operators=t9;
V t10=rf_Builtins();
V t11=rf_Binary(r_lit("or"),r_i(1LL),r_lit("or"));
V t12=rf_Binary(r_lit("and"),r_i(2LL),r_lit("and"));
V t13=rf_Binary(r_lit("is"),r_i(3LL),r_lit("is"));
V t14=rf_Binary(r_lit("=="),r_i(3LL),r_lit("eq"));
V t15=rf_Binary(r_lit("!="),r_i(3LL),r_lit("ne"));
V t16=rf_Binary(r_lit(">"),r_i(3LL),r_lit("gt"));
V t17=rf_Binary(r_lit(">="),r_i(3LL),r_lit("ge"));
V t18=rf_Binary(r_lit("<"),r_i(3LL),r_lit("lt"));
V t19=rf_Binary(r_lit("<="),r_i(3LL),r_lit("le"));
V t20=rf_Binary(r_lit("|"),r_i(4LL),r_lit("bor"));
V t21=rf_Binary(r_lit("^"),r_i(5LL),r_lit("bxor"));
V t22=rf_Binary(r_lit("&"),r_i(6LL),r_lit("band"));
V t23=rf_Binary(r_lit("<<"),r_i(7LL),r_lit("shl"));
V t24=rf_Binary(r_lit(">>"),r_i(7LL),r_lit("shr"));
V t25=rf_Binary(r_lit("+"),r_i(8LL),r_lit("add"));
V t26=rf_Binary(r_lit("-"),r_i(8LL),r_lit("sub"));
V t27=rf_Binary(r_lit("*"),r_i(9LL),r_lit("mul"));
V t28=rf_Binary(r_lit("/"),r_i(9LL),r_lit("div"));
V t29=rf_Binary(r_lit("%"),r_i(9LL),r_lit("mod"));
V t30=bi_library();
rg_Library=r_int(t30);
V t31=rg_Library;
if(r_si_truth(t31)){
V t32=bi_table();
rg_Exports=t32;
rg_ExportCount=r_i(0LL);
V t33=bi_table();
rg_NativeExports=t33;
rg_NativeCount=r_i(0LL);
V t34=bi_table();
rg_GlobalNames=t34;
rg_GlobalCount=r_i(0LL);
V t35=bi_section(r_lit("r_api"));
V t36=bi_emit(r_lit("#define RYPE_LIBRARY\n"));
}else{
V t37=bi_section(r_lit("rf_main"));
}
V t38=bi_emit(r_lit("#define RYPE_EMBEDDED\n#include \"BootStrap.c\"\n"));
V t39=rf_Imports();
rg_Pass=r_i(1LL);
for(;;){
V t40=rg_Pass;
V t41=r_si_le(t40,r_i(2LL));
if(!r_si_truth(t41))break;
rg_File=r_i(0LL);
for(;;){
V t42=rg_File;
V t43=bi_files();
V t44=r_lt(t42,t43);
if(!r_si_truth(t44))break;
V t45=rg_Included;
V t46=rg_File;
V t47=bi_str(t46);
V t48=bi_lookup(t45,t47);
V t49=r_ne(t48,r_i(0LL));
if(r_si_truth(t49)){
V t50=rf_Unit();
}
V t51=rg_File;
V t52=r_si_add(t51,r_i(1LL));
rg_File=t52;
}
V t53=rg_Pass;
V t54=r_si_add(t53,r_i(1LL));
rg_Pass=t54;
}
V t55=rg_Library;
if(r_si_truth(t55)){
V t56=rf_EmitLibrary();
}else{
V t57=rg_Arity;
V t58=bi_lookup(t57,r_lit("main"));
V t59=r_ne(t58,r_i(0LL));
if(r_si_truth(t59)){
V t60=rg_Origins;
V t61=bi_lookup(t60,r_lit("rf_main"));
rg_File=r_int(t61);
V t62=rg_File;
V t63=r_eq(t62,r_nil());
if(r_si_truth(t63)){
rg_File=r_i(0LL);
}
V t64=rg_MainAt;
V t65=rf_ErrorAt(t64,r_lit("expected a function named main with no parameters"));
}
}
return r_leave(r_void());
}
static V rf_Binary(V in_op,V in_priority,V in_name){
r_enter();
V v_op=r_string(in_op);
V v_priority=r_int(in_priority);
V v_name=r_string(in_name);
V t0=rg_Precedence;
V t1=bi_put(t0,v_op,v_priority);
V t2=rg_Operators;
V t3=bi_put(t2,v_op,v_name);
return r_leave(r_void());
}
static V rf_Register(V in_name,V in_count,V in_symbol,V in_at){
r_enter();
V v_name=r_string(in_name);
V v_count=r_int(in_count);
V v_symbol=r_string(in_symbol);
V v_at=r_int(in_at);
V t0=rg_Arity;
V t1=bi_lookup(t0,v_name);
V t2=r_ne(t1,r_nil());
if(r_si_truth(t2)){
V t3=bi_cat(3,bi_str(r_lit("duplicate function '")),bi_str(v_name),bi_str(r_lit("'")));
V t4=rf_ErrorAt(v_at,t3);
}
V t5=r_eq(v_name,r_lit("main"));
if(r_si_truth(t5)){
rg_MainAt=v_at;
}
V t6=rg_Arity;
V t7=bi_put(t6,v_name,v_count);
V t8=rg_Target;
V t9=bi_put(t8,v_name,v_symbol);
return r_leave(r_void());
}
static V rf_Builtin(V in_name,V in_count){
r_enter();
V v_name=r_string(in_name);
V v_count=r_int(in_count);
V t0=bi_cat(2,bi_str(r_lit("bi_")),bi_str(v_name));
V t1=rf_Register(v_name,v_count,t0,r_i(0LL));
return r_leave(r_void());
}
static V rf_Builtins(void){
r_enter();
V t0=rf_Builtin(r_lit("arg"),r_i(1LL));
V t1=rf_Builtin(r_lit("print"),r_i(1LL));
V t2=rf_Builtin(r_lit("int"),r_i(1LL));
V t3=rf_Builtin(r_lit("str"),r_i(1LL));
V t4=r_neg(r_i(1LL));
V t5=rf_Builtin(r_lit("cat"),t4);
V t6=rf_Builtin(r_lit("byte"),r_i(2LL));
V t7=rf_Builtin(r_lit("parseDigits"),r_i(3LL));
V t8=rf_Builtin(r_lit("slice"),r_i(3LL));
V t9=rf_Builtin(r_lit("len"),r_i(1LL));
V t10=rf_Builtin(r_lit("table"),r_i(0LL));
V t11=rf_Builtin(r_lit("put"),r_i(3LL));
V t12=rf_Builtin(r_lit("lookup"),r_i(2LL));
V t13=rf_Builtin(r_lit("alloc"),r_i(1LL));
V t14=rf_Builtin(r_lit("free"),r_i(1LL));
V t15=rf_Builtin(r_lit("resize"),r_i(2LL));
V t16=rf_Builtin(r_lit("fill"),r_i(2LL));
V t17=rf_Builtin(r_lit("copy"),r_i(5LL));
V t18=rf_Builtin(r_lit("sizeof"),r_i(1LL));
V t19=rf_Builtin(r_lit("readBytes"),r_i(1LL));
V t20=rf_Builtin(r_lit("writeBytes"),r_i(2LL));
V t21=bi_compiler();
if(r_truth(t21)){
V t22=rf_Builtin(r_lit("compiler"),r_i(0LL));
V t23=rf_Builtin(r_lit("files"),r_i(0LL));
V t24=rf_Builtin(r_lit("input"),r_i(1LL));
V t25=rf_Builtin(r_lit("fail"),r_i(3LL));
V t26=rf_Builtin(r_lit("emit"),r_i(1LL));
V t27=rf_Builtin(r_lit("nativeHeader"),r_i(1LL));
V t28=rf_Builtin(r_lit("section"),r_i(1LL));
V t29=rf_Builtin(r_lit("depend"),r_i(1LL));
V t30=rf_Builtin(r_lit("library"),r_i(0LL));
V t31=rf_Builtin(r_lit("local"),r_i(1LL));
V t32=rf_Builtin(r_lit("module"),r_i(1LL));
}
return r_leave(r_void());
}
static V rf_Unit(void){
r_enter();
V v_0=r_nil();
V t1=rg_File;
V t2=bi_input(t1);
rg_Source=r_string(t2);
V t3=rg_Body;
V t4=rg_File;
V t5=bi_str(t4);
V t6=bi_lookup(t3,t5);
rg_Cursor=r_int(t6);
V t7=rg_Permissions;
V t8=rg_File;
V t9=bi_str(t8);
V t10=bi_lookup(t7,t9);
rg_Allowed=t10;
rg_Owner=r_string(r_lit(""));
V t11=rf_Next();
for(;;){
V t12=rg_Kind;
V t13=r_ne(t12,r_lit("end"));
if(!r_si_truth(t13))break;
V t14=rf_Accept(r_lit("publ"));
v_0=r_int(t14);
V t15=rf_Accept(r_lit("struct"));
if(r_truth(t15)){
V t16=rf_Record();
}else{
V t17=rf_Accept(r_lit("const"));
if(r_truth(t17)){
V t18=rf_GlobalConst();
}else{
V t19=rf_Accept(r_lit("class"));
if(r_truth(t19)){
rg_PublicClass=v_0;
V t20=rf_Class();
}else{
V t21=rf_Accept(r_lit("var"));
if(r_truth(t21)){
V t22=rf_Field();
}else{
V t24=rf_Accept(r_lit("native"));
V v_23=r_int(t24);
V t25=r_i(r_si_truth(v_23));
if(t25.n){
V t26=r_i(!r_si_truth(v_0));
t25=r_i(r_si_truth(t26));}
if(r_si_truth(t25)){
V t27=rf_Error(r_lit("native functions must be public"));
}
V t28=rf_Expect(r_lit("func"));
V t29=rf_Function(v_0,v_23);
}
}
}
}
}
return r_leave(r_void());
}
static V rf_GlobalConst(void){
r_enter();
V t1=rf_TypeName();
V v_0=r_string(t1);
V t2=rf_Scalar(v_0);
V t3=r_i(!r_truth(t2));
if(r_si_truth(t3)){
V t4=rf_Error(r_lit("constant requires a scalar type"));
}
V t6=rg_Offset;
V v_5=t6;
V t8=rf_Identifier();
V v_7=r_string(t8);
V t9=rf_Expect(r_lit("="));
V t10=r_eq(v_0,r_lit("u64"));
rg_WideLiteral=t10;
V t12=rf_Literal();
V v_11=r_string(t12);
rg_WideLiteral=r_i(0LL);
V t13=rf_Expect(r_lit(";"));
V t14=rg_Pass;
V t15=r_si_eq(t14,r_i(1LL));
if(r_si_truth(t15)){
V t16=rg_Constants;
V t17=bi_lookup(t16,v_7);
V t18=r_ne(t17,r_nil());
V t19=r_i(r_si_truth(t18));
if(!t19.n){
V t20=rg_Fields;
V t21=bi_cat(2,bi_str(r_lit(".")),bi_str(v_7));
V t22=bi_lookup(t20,t21);
V t23=r_ne(t22,r_nil());
t19=r_i(r_si_truth(t23));}
if(r_si_truth(t19)){
V t24=rf_ErrorAt(v_5,r_lit("duplicate constant or global"));
}
V t25=rg_Constants;
V t26=bi_cat(2,bi_str(r_lit("!")),bi_str(v_0));
V t27=bi_put(t25,v_7,t26);
V t28=bi_cat(2,bi_str(r_lit("rk_")),bi_str(v_7));
V t29=rf_Definition(t28);
V t30=rf_Cast(v_0,v_11);
V t31=bi_cat(5,bi_str(r_lit("static V rk_")),bi_str(v_7),bi_str(r_lit("(void){return ")),bi_str(t30),bi_str(r_lit(";}\n")));
V t32=bi_emit(t31);
}
return r_leave(r_void());
}
static V rf_AddField(V in_name,V in_ty,V in_at){
r_enter();
V v_name=r_string(in_name);
V v_ty=r_string(in_ty);
V v_at=r_int(in_at);
V v_0=r_nil();
V t1=rf_IsRef(v_ty);
if(r_truth(t1)){
V t2=rf_ErrorAt(v_at,r_lit("references cannot be stored in globals or fields"));
}
V t3=rg_Pass;
V t4=r_si_eq(t3,r_i(1LL));
if(r_si_truth(t4)){
V t5=rg_Owner;
V t6=bi_cat(3,bi_str(t5),bi_str(r_lit(".")),bi_str(v_name));
v_0=r_string(t6);
V t7=rg_Fields;
V t8=bi_lookup(t7,v_0);
V t9=r_ne(t8,r_nil());
V t10=r_i(r_si_truth(t9));
if(!t10.n){
V t11=rg_Owner;
V t12=r_eq(t11,r_lit(""));
V t13=r_i(r_si_truth(t12));
if(t13.n){
V t14=rg_Constants;
V t15=bi_lookup(t14,v_name);
V t16=r_ne(t15,r_nil());
t13=r_i(r_si_truth(t16));}
t10=r_i(r_si_truth(t13));}
if(r_si_truth(t10)){
V t17=bi_cat(3,bi_str(r_lit("duplicate field '")),bi_str(v_name),bi_str(r_lit("'")));
V t18=rf_ErrorAt(v_at,t17);
}
V t19=rg_Fields;
V t20=bi_put(t19,v_0,v_ty);
V t21=rg_Owner;
V t22=r_eq(t21,r_lit(""));
if(r_si_truth(t22)){
V t23=rg_Library;
if(r_si_truth(t23)){
V t24=rg_GlobalNames;
V t25=rg_GlobalCount;
V t26=bi_str(t25);
V t27=bi_put(t24,t26,v_name);
V t28=rg_GlobalCount;
V t29=r_si_add(t28,r_i(1LL));
rg_GlobalCount=t29;
}
V t30=bi_cat(2,bi_str(r_lit("rg_")),bi_str(v_name));
V t31=rf_Definition(t30);
V t32=rg_Library;
if(r_si_truth(t32)){
V t33=bi_cat(3,bi_str(r_lit("static R_TLS V rg_")),bi_str(v_name),bi_str(r_lit(";\n")));
V t34=bi_emit(t33);
}else{
V t35=bi_cat(3,bi_str(r_lit("static V rg_")),bi_str(v_name),bi_str(r_lit(";\n")));
V t36=bi_emit(t35);
}
}else{
V t37=bi_cat(3,bi_str(r_lit("V f_")),bi_str(v_name),bi_str(r_lit(";\n")));
V t38=bi_emit(t37);
}
}
return r_leave(r_void());
}
static V rf_Field(void){
r_enter();
V v_0=r_nil();
V t1=rf_TypeName();
v_0=r_string(t1);
V t3=rg_Offset;
V v_2=t3;
V t4=rf_Identifier();
V t5=rf_AddField(t4,v_0,v_2);
for(;;){
V t6=rf_Accept(r_lit(","));
if(!r_truth(t6))break;
V t7=rg_Offset;
v_2=t7;
V t8=rf_Identifier();
V t9=rf_AddField(t8,v_0,v_2);
}
V t10=rf_Expect(r_lit(";"));
return r_leave(r_void());
}
static V rf_Class(void){
r_enter();
V v_0=r_nil();
V v_1=r_nil();
V v_2=r_nil();
V v_3=r_nil();
V v_4=r_nil();
V v_5=r_nil();
V t7=rg_Offset;
V v_6=t7;
V t8=rf_Identifier();
rg_Owner=r_string(t8);
v_4=r_i(0LL);
v_2=r_string(r_lit(""));
v_3=r_string(r_lit(""));
V t9=rg_Pass;
V t10=r_si_eq(t9,r_i(1LL));
if(r_si_truth(t10)){
V t11=rg_Classes;
V t12=rg_Owner;
V t13=bi_lookup(t11,t12);
V t14=r_ne(t13,r_nil());
if(r_si_truth(t14)){
V t15=rg_Owner;
V t16=bi_cat(3,bi_str(r_lit("duplicate class '")),bi_str(t15),bi_str(r_lit("'")));
V t17=rf_ErrorAt(v_6,t16);
}
V t18=rg_Owner;
V t19=bi_cat(2,bi_str(r_lit("rs_")),bi_str(t18));
V t20=rf_Definition(t19);
V t21=rg_Owner;
V t22=bi_cat(3,bi_str(r_lit("struct rs_")),bi_str(t21),bi_str(r_lit("{int unused;\n")));
V t23=bi_emit(t22);
}
V t24=rf_Expect(r_lit("("));
for(;;){
V t25=rg_Token;
V t26=r_ne(t25,r_lit("{"));
if(!r_si_truth(t26))break;
V t27=rf_Accept(r_lit("var"));
if(r_truth(t27)){
V t28=rf_TypeName();
v_1=r_string(t28);
}else{
V t29=r_si_eq(v_4,r_i(0LL));
if(r_si_truth(t29)){
V t30=rf_Error(r_lit("expected var in class parameters"));
}
}
V t31=rg_Offset;
v_6=t31;
V t32=rf_Identifier();
v_0=r_string(t32);
V t33=rf_Scalar(v_1);
V t34=r_i(!r_truth(t33));
V t35=r_i(r_si_truth(t34));
if(t35.n){
V t36=r_ne(v_1,r_lit("uint32"));
t35=r_i(r_si_truth(t36));}
V t37=r_i(r_si_truth(t35));
if(t37.n){
V t38=r_ne(v_1,r_lit("str32"));
t37=r_i(r_si_truth(t38));}
V t39=r_i(r_si_truth(t37));
if(t39.n){
V t40=bi_byte(v_1,r_i(0LL));
V t41=r_si_ne(t40,r_i(91LL));
t39=r_i(r_si_truth(t41));}
if(r_si_truth(t39)){
V t42=rf_ErrorAt(v_6,r_lit("expected a scalar or array constructor argument"));
}
V t43=rf_AddField(v_0,v_1,v_6);
V t44=r_si_gt(v_4,r_i(0LL));
if(r_si_truth(t44)){
V t45=bi_cat(2,bi_str(v_2),bi_str(r_lit(",")));
v_2=r_string(t45);
}
V t46=bi_cat(3,bi_str(v_2),bi_str(r_lit("V c_")),bi_str(v_4));
v_2=r_string(t46);
V t47=bi_cat(2,bi_str(r_lit("c_")),bi_str(v_4));
V t48=rf_Cast(v_1,t47);
V t49=bi_cat(6,bi_str(v_3),bi_str(r_lit("ctx.f_")),bi_str(v_0),bi_str(r_lit("=")),bi_str(t48),bi_str(r_lit(";\n")));
v_3=r_string(t49);
V t50=r_si_add(v_4,r_i(1LL));
v_4=t50;
V t51=rf_Accept(r_lit(","));
V t52=r_i(!r_truth(t51));
if(r_si_truth(t52)){
V t53=rf_Expect(r_lit(";"));
}
}
V t54=rf_Expect(r_lit("{"));
for(;;){
V t55=rf_Accept(r_lit("var"));
if(!r_truth(t55))break;
V t56=rf_Field();
}
V t57=rg_Pass;
V t58=r_si_eq(t57,r_i(1LL));
if(r_si_truth(t58)){
V t59=rg_Classes;
V t60=rg_Owner;
V t61=bi_put(t59,t60,v_4);
V t62=r_si_eq(v_4,r_i(0LL));
if(r_si_truth(t62)){
v_2=r_string(r_lit("void"));
}
V t63=rg_Owner;
V t64=rg_Owner;
V t65=rg_Owner;
V t66=bi_cat(11,bi_str(r_lit("};\nstatic struct rs_")),bi_str(t63),bi_str(r_lit(" ri_")),bi_str(t64),bi_str(r_lit("(")),bi_str(v_2),bi_str(r_lit("){\nstruct rs_")),bi_str(t65),bi_str(r_lit(" ctx={0};\n")),bi_str(v_3),bi_str(r_lit("return ctx;}\n")));
V t67=bi_emit(t66);
}
for(;;){
V t68=rg_Token;
V t69=r_ne(t68,r_lit("}"));
if(!r_si_truth(t69))break;
V t70=rf_Accept(r_lit("publ"));
v_5=r_int(t70);
V t71=rf_Expect(r_lit("func"));
V t72=rf_Function(v_5,r_i(0LL));
}
V t73=rf_Expect(r_lit("}"));
V t74=rf_Expect(r_lit(")"));
rg_Owner=r_string(r_lit(""));
return r_leave(r_void());
}
static V rf_Bind(V in_name,V in_lvalue,V in_ty,V in_at){
r_enter();
V v_name=r_string(in_name);
V v_lvalue=r_string(in_lvalue);
V v_ty=r_string(in_ty);
V v_at=r_int(in_at);
V t0=rg_NativeLeaf;
if(r_si_truth(t0)){
V v_1=r_string(v_ty);
V t2=bi_byte(v_1,r_i(0LL));
V t3=r_si_eq(t2,r_i(33LL));
if(r_si_truth(t3)){
V t4=bi_len(v_1);
V t5=bi_slice(v_1,r_i(1LL),t4);
v_1=r_string(t5);
}
V t6=r_i(r_truth(r_isstring(v_1))&&(r_truth(r_eq(r_string(v_1),r_lit("int")))||r_truth(r_eq(r_string(v_1),r_lit("i8")))||r_truth(r_eq(r_string(v_1),r_lit("i16")))||r_truth(r_eq(r_string(v_1),r_lit("i32")))||r_truth(r_eq(r_string(v_1),r_lit("i64")))||r_truth(r_eq(r_string(v_1),r_lit("u8")))||r_truth(r_eq(r_string(v_1),r_lit("u16")))||r_truth(r_eq(r_string(v_1),r_lit("u32")))||r_truth(r_eq(r_string(v_1),r_lit("u64")))||r_truth(r_eq(r_string(v_1),r_lit("bool")))||r_truth(r_eq(r_string(v_1),r_lit("string")))||r_truth(r_eq(r_string(v_1),r_lit("ptr")))));
rg_NativeLeaf=t6;
}
V t7=rg_Names;
V t8=bi_lookup(t7,v_name);
V t9=r_ne(t8,r_nil());
if(r_si_truth(t9)){
V t10=bi_cat(3,bi_str(r_lit("duplicate local '")),bi_str(v_name),bi_str(r_lit("'")));
V t11=rf_ErrorAt(v_at,t10);
}
V t12=rg_Names;
V t13=bi_put(t12,v_name,v_lvalue);
V t14=rg_Types;
V t15=bi_put(t14,v_name,v_ty);
return r_leave(r_void());
}
static V rf_Resolve(V v_scope,V in_name,V in_at){
r_enter();
V v_name=r_string(in_name);
V v_at=r_int(in_at);
V t1=rg_Types;
V t2=r_eq(v_scope,t1);
V v_0=t2;
V v_3=r_nil();
for(;;){
V t4=r_ne(v_scope,r_nil());
if(!r_si_truth(t4))break;
V t5=bi_lookup(v_scope,v_name);
v_3=r_string(t5);
V t6=r_ne(v_3,r_nil());
if(r_si_truth(t6)){
return r_leave(v_3);
}
V t7=bi_lookup(v_scope,r_lit(""));
v_scope=t7;
}
V t9=rg_Constants;
V t10=bi_lookup(t9,v_name);
V v_8=r_string(t10);
V t11=r_ne(v_8,r_nil());
if(r_si_truth(t11)){
rg_NativeLeaf=r_i(0LL);
V t13=bi_cat(2,bi_str(r_lit("rk_")),bi_str(v_name));
V v_12=r_string(t13);
V t14=rf_RequireImport(v_12,v_at);
V t15=bi_depend(v_12);
if(r_si_truth(v_0)){
return r_leave(v_8);
}
V t16=bi_cat(2,bi_str(v_12),bi_str(r_lit("()")));
return r_leave(t16);
}
V t17=bi_cat(3,bi_str(r_lit("undefined variable '")),bi_str(v_name),bi_str(r_lit("' (use glob for shared variables)")));
V t18=rf_ErrorAt(v_at,t17);
return r_leave(r_void());
}
static V rf_Function(V in_visible,V in_direct){
r_enter();
V v_visible=r_int(in_visible);
V v_direct=r_int(in_direct);
V v_0=r_nil();
V v_1=r_nil();
V v_2=r_nil();
V v_3=r_nil();
V v_4=r_nil();
V v_5=r_nil();
V v_6=r_nil();
V v_7=r_nil();
V v_8=r_nil();
V v_9=r_nil();
V v_10=r_nil();
rg_NativeReturn=r_string(r_nil());
V t11=r_i(r_si_truth(v_direct));
if(t11.n){
V t12=rg_Library;
t11=r_i(r_si_truth(t12));}
V t13=r_i(r_si_truth(t11));
if(t13.n){
V t14=rg_Pass;
V t15=r_si_eq(t14,r_i(2LL));
t13=r_i(r_si_truth(t15));}
rg_NativeLeaf=t13;
V v_16=r_string(r_lit(""));
V t17=r_i(r_si_truth(v_direct));
if(t17.n){
V t18=rg_Pass;
V t19=r_si_eq(t18,r_i(1LL));
t17=r_i(r_si_truth(t19));}
if(r_si_truth(t17)){
V t20=bi_table();
v_10=t20;
}
V t21=rg_Pass;
V t22=r_si_eq(t21,r_i(2LL));
if(r_si_truth(t22)){
V t23=bi_table();
rg_Names=t23;
V t24=bi_table();
rg_Types=t24;
}
rg_TempId=r_i(0LL);
V t26=rg_Offset;
V v_25=t26;
V t27=rf_Identifier();
v_0=r_string(t27);
v_2=r_string(v_0);
V t28=bi_cat(2,bi_str(r_lit("rf_")),bi_str(v_0));
v_1=r_string(t28);
v_8=r_i(0LL);
v_3=r_string(r_lit(""));
v_4=r_string(r_lit(""));
V t29=rf_Expect(r_lit("("));
for(;;){
V t30=rg_Token;
V t31=r_ne(t30,r_lit("{"));
V t32=r_i(r_si_truth(t31));
if(t32.n){
V t33=rg_Token;
V t34=r_ne(t33,r_lit("->"));
t32=r_i(r_si_truth(t34));}
if(!r_si_truth(t32))break;
V t35=rf_Accept(r_lit("var"));
if(r_truth(t35)){
if(r_si_truth(v_direct)){
V t36=rf_NativeType(r_i(0LL));
v_6=r_string(t36);
}else{
V t37=rf_TypeName();
v_6=r_string(t37);
}
}else{
V t38=r_si_eq(v_8,r_i(0LL));
if(r_si_truth(t38)){
V t39=rf_Error(r_lit("expected var in function parameters"));
}
}
V t41=rg_Offset;
V v_40=t41;
V t42=rf_Identifier();
v_5=r_string(t42);
V t43=r_i(r_si_truth(v_direct));
if(t43.n){
V t44=rg_Pass;
V t45=r_si_eq(t44,r_i(1LL));
t43=r_i(r_si_truth(t45));}
if(r_si_truth(t43)){
V t46=bi_str(v_8);
V t47=bi_put(v_10,t46,v_6);
V t48=r_eq(v_6,r_lit("ptr"));
V t49=r_i(r_si_truth(t48));
if(!t49.n){
V t50=r_eq(v_6,r_lit("buffer"));
t49=r_i(r_si_truth(t50));}
if(r_si_truth(t49)){
V t51=bi_put(v_10,r_lit("binary"),r_i(1LL));
}
}
V t52=rg_Pass;
V t53=r_si_eq(t52,r_i(2LL));
if(r_si_truth(t53)){
V t54=bi_cat(2,bi_str(r_lit("v_")),bi_str(v_5));
V t55=rf_Bind(v_5,t54,v_6,v_40);
if(r_si_truth(v_direct)){
V t56=r_si_gt(v_8,r_i(0LL));
if(r_si_truth(t56)){
V t57=bi_cat(2,bi_str(v_16),bi_str(r_lit(",")));
v_16=r_string(t57);
}
V t58=bi_cat(3,bi_str(v_16),bi_str(r_lit("in_")),bi_str(v_5));
v_16=r_string(t58);
}
}
V t59=r_si_gt(v_8,r_i(0LL));
if(r_si_truth(t59)){
V t60=bi_cat(2,bi_str(v_3),bi_str(r_lit(",")));
v_3=r_string(t60);
}
V t61=rf_IsRef(v_6);
if(r_truth(t61)){
V t62=rg_Owner;
V t63=r_ne(t62,r_lit(""));
V t64=r_i(r_si_truth(t63));
if(!t64.n){
V t65=rg_Library;
V t66=r_i(r_si_truth(t65));
if(t66.n){
t66=r_i(r_si_truth(v_visible));}
t64=r_i(r_si_truth(t66));}
if(r_si_truth(t64)){
V t67=rf_ErrorAt(v_40,r_lit("reference parameters require an internal free function"));
}
V t68=rg_Pass;
V t69=r_si_eq(t68,r_i(1LL));
if(r_si_truth(t69)){
V t70=r_eq(v_9,r_nil());
if(r_si_truth(t70)){
V t71=bi_table();
v_9=t71;
V t72=rg_ParamRefs;
V t73=bi_put(t72,v_1,v_9);
}
V t74=bi_str(v_8);
V t75=bi_put(v_9,t74,v_6);
}
V t76=bi_cat(3,bi_str(v_3),bi_str(r_lit("V *v_")),bi_str(v_5));
v_3=r_string(t76);
}else{
V t77=r_eq(v_6,r_lit("any"));
if(r_si_truth(t77)){
V t78=bi_cat(3,bi_str(v_3),bi_str(r_lit("V v_")),bi_str(v_5));
v_3=r_string(t78);
}else{
V t79=bi_cat(3,bi_str(v_3),bi_str(r_lit("V in_")),bi_str(v_5));
v_3=r_string(t79);
V t80=rg_Pass;
V t81=r_si_eq(t80,r_i(2LL));
if(r_si_truth(t81)){
V t82=bi_cat(2,bi_str(r_lit("in_")),bi_str(v_5));
V t83=rf_Cast(v_6,t82);
V t84=bi_cat(6,bi_str(v_4),bi_str(r_lit("V v_")),bi_str(v_5),bi_str(r_lit("=")),bi_str(t83),bi_str(r_lit(";\n")));
v_4=r_string(t84);
}
}
}
V t85=r_si_add(v_8,r_i(1LL));
v_8=t85;
V t86=rf_Accept(r_lit(","));
V t87=r_i(!r_truth(t86));
if(r_si_truth(t87)){
V t88=rg_Token;
V t89=r_ne(t88,r_lit("{"));
V t90=r_i(r_si_truth(t89));
if(t90.n){
V t91=rg_Token;
V t92=r_ne(t91,r_lit("->"));
t90=r_i(r_si_truth(t92));}
if(r_si_truth(t90)){
V t93=rf_Error(r_lit("expected ',' or '{' after parameter"));
}
}
}
if(r_si_truth(v_direct)){
V t94=rf_Expect(r_lit("->"));
V t95=rf_NativeType(r_i(1LL));
rg_NativeReturn=r_string(t95);
}else{
V t96=rg_Token;
V t97=r_eq(t96,r_lit("->"));
if(r_si_truth(t97)){
V t98=rf_Error(r_lit("only publ native func accepts a native return type"));
}
}
V t99=rg_Owner;
V t100=r_ne(t99,r_lit(""));
if(r_si_truth(t100)){
V t101=rg_Owner;
V t102=bi_len(t101);
V t103=rg_Owner;
V t104=bi_cat(6,bi_str(r_lit("rm_")),bi_str(t102),bi_str(r_lit("_")),bi_str(t103),bi_str(r_lit("_")),bi_str(v_0));
v_1=r_string(t104);
V t105=rg_Owner;
V t106=bi_cat(4,bi_str(r_lit("@")),bi_str(t105),bi_str(r_lit(".")),bi_str(v_0));
v_2=r_string(t106);
V t107=r_si_gt(v_8,r_i(0LL));
if(r_si_truth(t107)){
V t108=bi_cat(2,bi_str(r_lit(",")),bi_str(v_3));
v_3=r_string(t108);
}
V t109=rg_Owner;
V t110=bi_cat(4,bi_str(r_lit("struct rs_")),bi_str(t109),bi_str(r_lit(" *self")),bi_str(v_3));
v_3=r_string(t110);
}
V t111=r_eq(v_3,r_lit(""));
if(r_si_truth(t111)){
v_3=r_string(r_lit("void"));
}
V t112=bi_cat(5,bi_str(r_lit("static V ")),bi_str(v_1),bi_str(r_lit("(")),bi_str(v_3),bi_str(r_lit(")")));
v_7=r_string(t112);
V t113=rf_Definition(v_1);
V t114=rg_Pass;
V t115=r_si_eq(t114,r_i(1LL));
if(r_si_truth(t115)){
V t116=rf_Register(v_2,v_8,v_1,v_25);
V t117=rg_Owner;
V t118=r_ne(t117,r_lit(""));
if(r_si_truth(t118)){
V t119=rg_Owner;
V t120=bi_cat(2,bi_str(r_lit("rs_")),bi_str(t119));
V t121=bi_depend(t120);
}
V t122=bi_cat(2,bi_str(v_7),bi_str(r_lit(";\n")));
V t123=bi_emit(t122);
V t124=rg_Library;
V t125=r_i(r_si_truth(t124));
if(t125.n){
t125=r_i(r_si_truth(v_visible));}
V t126=r_i(r_si_truth(t125));
if(t126.n){
V t127=rg_Owner;
V t128=r_eq(t127,r_lit(""));
t126=r_i(r_si_truth(t128));}
if(r_si_truth(t126)){
V t129=r_i(r_si_truth(v_direct));
if(t129.n){
V t130=rg_File;
V t131=bi_local(t130);
t129=r_i(r_truth(t131));}
if(r_si_truth(t129)){
V t132=rg_NativeReturn;
V t133=rf_RegisterNative(v_10,v_0,v_8,t132);
}
V t134=r_i(!r_si_truth(v_direct));
V t135=r_i(r_si_truth(t134));
if(!t135.n){
V t136=rg_NativeReturn;
V t137=r_ne(t136,r_lit("ptr"));
V t138=r_i(r_si_truth(t137));
if(t138.n){
V t139=bi_lookup(v_10,r_lit("binary"));
V t140=r_eq(t139,r_nil());
t138=r_i(r_si_truth(t140));}
t135=r_i(r_si_truth(t138));}
if(r_si_truth(t135)){
V t141=rf_Expose(v_0,v_1,v_8);
}
}
V t142=rg_Owner;
V t143=r_ne(t142,r_lit(""));
V t144=r_i(r_si_truth(t143));
if(t144.n){
t144=r_i(r_si_truth(v_visible));}
if(r_si_truth(t144)){
V t145=rf_Wrapper(v_0,v_1,v_8,v_25);
}
V t146=rf_SkipBlock();
if(r_truth(t146)){
V t147=rg_ParamRefs;
V t148=bi_cat(2,bi_str(r_lit("#")),bi_str(v_1));
V t149=bi_put(t147,t148,r_i(1LL));
}
}else{
V t150=rg_ParamRefs;
V t151=bi_cat(2,bi_str(r_lit("#")),bi_str(v_1));
V t152=bi_lookup(t150,t151);
rg_SnapshotLocals=r_int(t152);
if(r_si_truth(v_direct)){
V t153=bi_cat(6,bi_str(r_lit("R_INLINE V rb_")),bi_str(v_0),bi_str(r_lit("(")),bi_str(v_3),bi_str(r_lit("){\n")),bi_str(v_4));
V t154=bi_emit(t153);
V t155=rf_Block(r_i(0LL));
V t156=bi_cat(7,bi_str(r_lit("return r_void();\n}\n")),bi_str(v_7),bi_str(r_lit("{\nr_enter();\nreturn r_leave(rb_")),bi_str(v_0),bi_str(r_lit("(")),bi_str(v_16),bi_str(r_lit("));\n}\n")));
V t157=bi_emit(t156);
V t158=rg_NativeLeaf;
if(r_si_truth(t158)){
V t159=rg_NativeExports;
V t160=bi_put(t159,v_1,r_i(1LL));
}
}else{
V t161=bi_cat(3,bi_str(v_7),bi_str(r_lit("{\nr_enter();\n")),bi_str(v_4));
V t162=bi_emit(t161);
V t163=rf_Block(r_i(0LL));
V t164=bi_emit(r_lit("return r_leave(r_void());\n}\n"));
}
}
V t165=rf_Expect(r_lit(")"));
return r_leave(r_void());
}
static V rf_Wrapper(V in_name,V in_symbol,V in_count,V in_at){
r_enter();
V v_name=r_string(in_name);
V v_symbol=r_string(in_symbol);
V v_count=r_int(in_count);
V v_at=r_int(in_at);
V v_0=r_nil();
V v_1=r_nil();
V v_2=r_nil();
V v_3=r_nil();
V v_4=r_nil();
V v_5=r_nil();
V t6=rg_Classes;
V t7=rg_Owner;
V t8=bi_lookup(t6,t7);
v_0=r_int(t8);
V t9=rg_Owner;
V t10=bi_len(t9);
V t11=rg_Owner;
V t12=bi_cat(6,bi_str(r_lit("rx_")),bi_str(t10),bi_str(r_lit("_")),bi_str(t11),bi_str(r_lit("_")),bi_str(v_name));
v_5=r_string(t12);
V t13=rf_Definition(v_5);
V t14=bi_depend(v_symbol);
V t15=rg_Owner;
V t16=bi_cat(3,bi_str(t15),bi_str(r_lit(".")),bi_str(v_name));
V t17=r_si_add(v_0,v_count);
V t18=rf_Register(t16,t17,v_5,v_at);
V t19=rg_Library;
V t20=r_i(r_si_truth(t19));
if(t20.n){
V t21=rg_PublicClass;
t20=r_i(r_si_truth(t21));}
if(r_si_truth(t20)){
V t22=rg_Owner;
V t23=bi_cat(3,bi_str(t22),bi_str(r_lit(".")),bi_str(v_name));
V t24=r_si_add(v_0,v_count);
V t25=rf_Expose(t23,v_5,t24);
}
v_1=r_i(0LL);
v_3=r_string(r_lit(""));
v_4=r_string(r_lit(""));
v_2=r_string(r_lit(""));
for(;;){
V t26=r_si_add(v_0,v_count);
V t27=r_si_lt(v_1,t26);
if(!r_si_truth(t27))break;
V t28=r_si_gt(v_1,r_i(0LL));
if(r_si_truth(t28)){
V t29=bi_cat(2,bi_str(v_3),bi_str(r_lit(",")));
v_3=r_string(t29);
}
V t30=bi_cat(3,bi_str(v_3),bi_str(r_lit("V a")),bi_str(v_1));
v_3=r_string(t30);
V t31=r_si_lt(v_1,v_0);
if(r_si_truth(t31)){
V t32=r_si_gt(v_1,r_i(0LL));
if(r_si_truth(t32)){
V t33=bi_cat(2,bi_str(v_2),bi_str(r_lit(",")));
v_2=r_string(t33);
}
V t34=bi_cat(3,bi_str(v_2),bi_str(r_lit("a")),bi_str(v_1));
v_2=r_string(t34);
}else{
V t35=bi_cat(3,bi_str(v_4),bi_str(r_lit(",a")),bi_str(v_1));
v_4=r_string(t35);
}
V t36=r_si_add(v_1,r_i(1LL));
v_1=t36;
}
V t37=r_eq(v_3,r_lit(""));
if(r_si_truth(t37)){
v_3=r_string(r_lit("void"));
}
V t38=rg_Owner;
V t39=rg_Owner;
V t40=bi_cat(15,bi_str(r_lit("static V ")),bi_str(v_5),bi_str(r_lit("(")),bi_str(v_3),bi_str(r_lit("){\nstruct rs_")),bi_str(t38),bi_str(r_lit(" ctx=ri_")),bi_str(t39),bi_str(r_lit("(")),bi_str(v_2),bi_str(r_lit(");\nreturn ")),bi_str(v_symbol),bi_str(r_lit("(&ctx")),bi_str(v_4),bi_str(r_lit(");}\n")));
V t41=bi_emit(t40);
return r_leave(r_void());
}
static V rf_SkipBlock(void){
r_enter();
V v_0=r_nil();
V v_1=r_i(0LL);
V t2=rf_Expect(r_lit("{"));
v_0=r_i(1LL);
for(;;){
V t3=r_si_gt(v_0,r_i(0LL));
if(!r_si_truth(t3))break;
V t4=rg_Kind;
V t5=r_eq(t4,r_lit("end"));
if(r_si_truth(t5)){
V t6=rf_Error(r_lit("missing '}' at end of function"));
}
V t7=rg_Token;
V t8=r_eq(t7,r_lit("{"));
if(r_si_truth(t8)){
V t9=r_si_add(v_0,r_i(1LL));
v_0=t9;
}
V t10=rg_Token;
V t11=r_eq(t10,r_lit("mut"));
if(r_si_truth(t11)){
v_1=r_i(1LL);
}
V t12=rg_Token;
V t13=r_eq(t12,r_lit("}"));
if(r_si_truth(t13)){
V t14=r_si_sub(v_0,r_i(1LL));
v_0=t14;
}
V t15=rf_Next();
}
return r_leave(v_1);
return r_leave(r_void());
}
static V rf_Temp(V in_code){
r_enter();
V v_code=r_string(in_code);
V v_0=r_nil();
V t1=rg_TempId;
V t2=bi_cat(2,bi_str(r_lit("t")),bi_str(t1));
v_0=r_string(t2);
V t3=rg_TempId;
V t4=r_si_add(t3,r_i(1LL));
rg_TempId=t4;
V t5=bi_cat(5,bi_str(r_lit("V ")),bi_str(v_0),bi_str(r_lit("=")),bi_str(v_code),bi_str(r_lit(";\n")));
V t6=bi_emit(t5);
return r_leave(v_0);
return r_leave(r_void());
}
static V rf_Truth(V in_value){
r_enter();
V v_value=r_string(in_value);
V t0=rg_KnownInt;
if(r_si_truth(t0)){
V t1=bi_cat(3,bi_str(r_lit("r_si_truth(")),bi_str(v_value),bi_str(r_lit(")")));
return r_leave(t1);
}
V t2=bi_cat(3,bi_str(r_lit("r_truth(")),bi_str(v_value),bi_str(r_lit(")")));
return r_leave(t2);
return r_leave(r_void());
}
static V rf_Expr(V in_minimum){
r_enter();
V v_minimum=r_int(in_minimum);
V v_0=r_nil();
V v_1=r_nil();
V v_2=r_nil();
V v_3=r_nil();
V t4=rf_Atom();
v_0=r_string(t4);
V t5=rg_Precedence;
V t6=rg_Token;
V t7=bi_lookup(t5,t6);
v_3=r_int(t7);
for(;;){
V t8=r_si_ge(v_3,v_minimum);
if(!r_si_truth(t8))break;
V t10=rg_KnownInt;
V v_9=t10;
V t11=rg_Operators;
V t12=rg_Token;
V t13=bi_lookup(t11,t12);
v_2=r_string(t13);
V t14=rf_Next();
V t15=r_eq(v_2,r_lit("is"));
if(r_si_truth(t15)){
V t16=rf_Pattern(v_0);
v_0=r_string(t16);
rg_KnownInt=r_i(1LL);
}else{
V t17=r_eq(v_2,r_lit("and"));
V t18=r_i(r_si_truth(t17));
if(!t18.n){
V t19=r_eq(v_2,r_lit("or"));
t18=r_i(r_si_truth(t19));}
if(r_si_truth(t18)){
V t20=rf_Truth(v_0);
V t21=bi_cat(3,bi_str(r_lit("r_i(")),bi_str(t20),bi_str(r_lit(")")));
V t22=rf_Temp(t21);
v_0=r_string(t22);
V t23=r_eq(v_2,r_lit("or"));
if(r_si_truth(t23)){
V t24=bi_cat(3,bi_str(r_lit("if(!")),bi_str(v_0),bi_str(r_lit(".n){\n")));
V t25=bi_emit(t24);
}else{
V t26=bi_cat(3,bi_str(r_lit("if(")),bi_str(v_0),bi_str(r_lit(".n){\n")));
V t27=bi_emit(t26);
}
V t28=r_si_add(v_3,r_i(1LL));
V t29=rf_Expr(t28);
v_1=r_string(t29);
V t30=rf_Truth(v_1);
V t31=bi_cat(4,bi_str(v_0),bi_str(r_lit("=r_i(")),bi_str(t30),bi_str(r_lit(");}\n")));
V t32=bi_emit(t31);
rg_KnownInt=r_i(1LL);
}else{
V t33=r_si_add(v_3,r_i(1LL));
V t34=rf_Expr(t33);
v_1=r_string(t34);
V t35=r_i(r_si_truth(v_9));
if(t35.n){
V t36=rg_KnownInt;
t35=r_i(r_si_truth(t36));}
rg_KnownInt=t35;
V t37=r_eq(v_2,r_lit("mod"));
V t38=r_i(r_si_truth(t37));
if(t38.n){
V t39=bi_slice(v_1,r_i(0LL),r_i(4LL));
V t40=r_eq(t39,r_lit("r_i("));
t38=r_i(r_si_truth(t40));}
if(r_si_truth(t38)){
v_2=r_string(r_lit("mod_const"));
}
V t41=rg_KnownInt;
V t42=r_i(r_si_truth(t41));
if(t42.n){
V t43=r_si_ge(v_3,r_i(8LL));
V t44=r_i(r_si_truth(t43));
if(!t44.n){
V t45=r_si_eq(v_3,r_i(3LL));
t44=r_i(r_si_truth(t45));}
t42=r_i(r_si_truth(t44));}
if(r_si_truth(t42)){
V t46=bi_cat(2,bi_str(r_lit("si_")),bi_str(v_2));
v_2=r_string(t46);
}
V t47=r_si_eq(v_3,r_i(3LL));
if(r_si_truth(t47)){
rg_KnownInt=r_i(1LL);
}
V t48=bi_cat(7,bi_str(r_lit("r_")),bi_str(v_2),bi_str(r_lit("(")),bi_str(v_0),bi_str(r_lit(",")),bi_str(v_1),bi_str(r_lit(")")));
V t49=rf_Temp(t48);
v_0=r_string(t49);
}
}
V t50=rg_Precedence;
V t51=rg_Token;
V t52=bi_lookup(t50,t51);
v_3=r_int(t52);
}
return r_leave(v_0);
return r_leave(r_void());
}
static V rf_Pattern(V in_value){
r_enter();
V v_value=r_string(in_value);
V v_0=r_nil();
V v_1=r_nil();
V v_2=r_nil();
V v_3=r_nil();
V t4=rf_Accept(r_lit("NILE"));
if(r_truth(t4)){
V t5=bi_cat(3,bi_str(r_lit("r_isnil(")),bi_str(v_value),bi_str(r_lit(")")));
V t6=rf_Temp(t5);
return r_leave(t6);
}
V t7=rf_Expect(r_lit("type"));
rg_NativeLeaf=r_i(0LL);
V t8=rf_Expect(r_lit("("));
V t10=rg_Offset;
V v_9=t10;
V t11=rf_Identifier();
v_0=r_string(t11);
V t12=rf_Scalar(v_0);
V t13=r_i(!r_truth(t12));
V t14=r_i(r_si_truth(t13));
if(!t14.n){
V t15=r_eq(v_0,r_lit("any"));
t14=r_i(r_si_truth(t15));}
if(r_si_truth(t14)){
V t16=rf_ErrorAt(v_9,r_lit("type pattern requires a concrete scalar type"));
}
V t17=bi_cat(5,bi_str(r_lit("r_is")),bi_str(v_0),bi_str(r_lit("(")),bi_str(v_value),bi_str(r_lit(")")));
v_1=r_string(t17);
v_2=r_string(r_lit(""));
for(;;){
V t18=rf_Accept(r_lit(","));
if(!r_truth(t18))break;
V t19=rf_Expr(r_i(1LL));
v_3=r_string(t19);
V t20=r_ne(v_2,r_lit(""));
if(r_si_truth(t20)){
V t21=bi_cat(2,bi_str(v_2),bi_str(r_lit("||")));
v_2=r_string(t21);
}
V t22=bi_cat(8,bi_str(v_2),bi_str(r_lit("r_truth(r_eq(r_")),bi_str(v_0),bi_str(r_lit("(")),bi_str(v_value),bi_str(r_lit("),")),bi_str(v_3),bi_str(r_lit("))")));
v_2=r_string(t22);
}
V t23=rf_Expect(r_lit(")"));
V t24=r_ne(v_2,r_lit(""));
if(r_si_truth(t24)){
V t25=bi_cat(5,bi_str(r_lit("r_i(r_truth(")),bi_str(v_1),bi_str(r_lit(")&&(")),bi_str(v_2),bi_str(r_lit("))")));
v_1=r_string(t25);
}
V t26=rf_Temp(v_1);
return r_leave(t26);
return r_leave(r_void());
}
static V rf_RadixLiteral(void){
r_enter();
V t1=rg_Token;
V t2=bi_len(t1);
V v_0=t2;
V t4=rg_Token;
V t5=bi_slice(t4,r_i(2LL),v_0);
V v_3=r_string(t5);
V t6=r_si_eq(v_0,r_i(2LL));
if(r_si_truth(t6)){
V t7=rf_Error(r_lit("expected digits after base prefix"));
}
V t8=rg_Kind;
V t9=r_eq(t8,r_lit("bits"));
if(r_si_truth(t9)){
V t10=r_si_gt(v_0,r_i(66LL));
if(r_si_truth(t10)){
V t11=rf_Error(r_lit("binary literal exceeds 64 bits"));
}
V v_12=r_i(2LL);
V v_13=r_i(0LL);
v_3=r_string(r_lit(""));
for(;;){
V t14=r_si_lt(v_12,v_0);
if(!r_si_truth(t14))break;
V t16=rg_Token;
V t17=bi_byte(t16,v_12);
V t18=r_si_sub(t17,r_i(48LL));
V v_15=t18;
V t19=r_si_gt(v_15,r_i(1LL));
V t20=r_i(r_si_truth(t19));
if(!t20.n){
V t21=r_si_lt(v_15,r_i(0LL));
t20=r_i(r_si_truth(t21));}
if(r_si_truth(t20)){
V t22=rf_Error(r_lit("invalid binary digit"));
}
V t23=r_si_mul(v_13,r_i(2LL));
V t24=r_si_add(t23,v_15);
v_13=t24;
V t25=r_si_add(v_12,r_i(1LL));
v_12=t25;
V t26=r_si_sub(v_0,v_12);
V t27=r_si_mod_const(t26,r_i(4LL));
V t28=r_si_eq(t27,r_i(0LL));
if(r_si_truth(t28)){
V t29=r_si_add(v_13,r_i(1LL));
V t30=bi_slice(r_lit("0123456789abcdef"),v_13,t29);
V t31=bi_cat(2,bi_str(v_3),bi_str(t30));
v_3=r_string(t31);
v_13=r_i(0LL);
}
}
}
V t32=bi_len(v_3);
V t33=r_si_gt(t32,r_i(16LL));
if(r_si_truth(t33)){
V t34=rf_Error(r_lit("hex literal exceeds 64 bits"));
}
V t35=rf_Next();
V t36=bi_len(v_3);
V t37=r_si_eq(t36,r_i(16LL));
V t38=r_i(r_si_truth(t37));
if(t38.n){
V t39=bi_byte(v_3,r_i(0LL));
V t40=r_si_ge(t39,r_i(56LL));
t38=r_i(r_si_truth(t40));}
if(r_si_truth(t38)){
V t41=bi_cat(3,bi_str(r_lit("r_u(0x")),bi_str(v_3),bi_str(r_lit("ULL)")));
return r_leave(t41);
}
V t42=bi_cat(3,bi_str(r_lit("r_i(0x")),bi_str(v_3),bi_str(r_lit("LL)")));
return r_leave(t42);
return r_leave(r_void());
}
static V rf_Literal(void){
r_enter();
V t1=rg_Token;
V v_0=r_string(t1);
V t2=rf_Accept(r_lit("-"));
if(r_truth(t2)){
V t3=rf_Accept(r_lit("9223372036854775808"));
if(r_truth(t3)){
return r_leave(r_lit("r_i(INT64_MIN)"));
}
V t4=rf_Literal();
V t5=bi_cat(3,bi_str(r_lit("r_neg(")),bi_str(t4),bi_str(r_lit(")")));
return r_leave(t5);
}
V t6=rg_Kind;
V t7=r_eq(t6,r_lit("hex"));
V t8=r_i(r_si_truth(t7));
if(!t8.n){
V t9=rg_Kind;
V t10=r_eq(t9,r_lit("bits"));
t8=r_i(r_si_truth(t10));}
if(r_si_truth(t8)){
V t11=rf_RadixLiteral();
return r_leave(t11);
}
V t12=rg_Kind;
V t13=r_eq(t12,r_lit("float"));
if(r_si_truth(t13)){
V t14=rf_Next();
V t15=bi_cat(3,bi_str(r_lit("r_float(")),bi_str(v_0),bi_str(r_lit(")")));
return r_leave(t15);
}
V t16=rg_Kind;
V t17=r_eq(t16,r_lit("number"));
if(r_si_truth(t17)){
V t19=bi_int(v_0);
V v_18=t19;
V t20=r_eq(v_18,r_nil());
if(r_si_truth(t20)){
V t22=bi_len(v_0);
V v_21=t22;
V t23=rg_WideLiteral;
V t24=r_i(r_si_truth(t23));
if(t24.n){
V t25=r_si_le(v_21,r_i(20LL));
t24=r_i(r_si_truth(t25));}
if(r_si_truth(t24)){
V t27=r_si_sub(v_21,r_i(1LL));
V t28=bi_slice(v_0,r_i(0LL),t27);
V t29=bi_int(t28);
V v_26=t29;
V t30=r_si_lt(v_26,r_i(1844674407370955161LL));
V t31=r_i(r_si_truth(t30));
if(!t31.n){
V t32=r_si_eq(v_26,r_i(1844674407370955161LL));
V t33=r_i(r_si_truth(t32));
if(t33.n){
V t34=r_si_sub(v_21,r_i(1LL));
V t35=bi_byte(v_0,t34);
V t36=r_si_le(t35,r_i(53LL));
t33=r_i(r_si_truth(t36));}
t31=r_i(r_si_truth(t33));}
if(r_si_truth(t31)){
V t37=rf_Next();
V t38=r_si_sub(v_21,r_i(1LL));
V t39=bi_slice(v_0,t38,v_21);
V t40=bi_cat(4,bi_str(r_lit("r_u(")),bi_str(v_26),bi_str(t39),bi_str(r_lit("ULL)")));
return r_leave(t40);
}
}
V t41=rf_Error(r_lit("integer literal out of range"));
}
V t42=rf_Next();
V t43=bi_cat(3,bi_str(r_lit("r_i(")),bi_str(v_18),bi_str(r_lit("LL)")));
return r_leave(t43);
}
V t44=rg_Kind;
V t45=r_eq(t44,r_lit("string"));
if(r_si_truth(t45)){
V t46=rf_Next();
V t47=bi_cat(3,bi_str(r_lit("r_lit(")),bi_str(v_0),bi_str(r_lit(")")));
return r_leave(t47);
}
V t48=rf_Accept(r_lit("true"));
if(r_truth(t48)){
return r_leave(r_lit("r_boolean(1)"));
}
V t49=rf_Accept(r_lit("false"));
if(r_truth(t49)){
return r_leave(r_lit("r_boolean(0)"));
}
V t50=rf_Error(r_lit("expected a literal"));
return r_leave(r_void());
}
static V rf_Atom(void){
r_enter();
V v_0=r_nil();
V v_1=r_nil();
V t3=rg_Offset;
V v_2=t3;
rg_KnownInt=r_i(0LL);
V t4=rf_Accept(r_lit("*"));
if(r_truth(t4)){
V t5=rf_Identifier();
v_0=r_string(t5);
V t6=rf_ReadBinding(v_0,v_2,r_i(1LL));
return r_leave(t6);
}
V t7=rf_Accept(r_lit("~"));
if(r_truth(t7)){
V t8=rf_Atom();
V t9=bi_cat(3,bi_str(r_lit("r_bnot(")),bi_str(t8),bi_str(r_lit(")")));
V t10=rf_Temp(t9);
return r_leave(t10);
}
V t11=rf_Accept(r_lit("("));
if(r_truth(t11)){
V t12=rf_Expr(r_i(1LL));
v_1=r_string(t12);
V t13=rf_Expect(r_lit(")"));
return r_leave(v_1);
}
V t14=rf_Accept(r_lit("not"));
if(r_truth(t14)){
V t15=rf_Atom();
V t16=rf_Truth(t15);
v_1=r_string(t16);
rg_KnownInt=r_i(1LL);
V t17=bi_cat(3,bi_str(r_lit("r_i(!")),bi_str(v_1),bi_str(r_lit(")")));
V t18=rf_Temp(t17);
return r_leave(t18);
}
V t19=rf_Accept(r_lit("-"));
if(r_truth(t19)){
V t20=rf_Accept(r_lit("9223372036854775808"));
if(r_truth(t20)){
return r_leave(r_lit("r_i(INT64_MIN)"));
}
V t21=rf_Atom();
v_1=r_string(t21);
V t22=bi_cat(3,bi_str(r_lit("r_neg(")),bi_str(v_1),bi_str(r_lit(")")));
V t23=rf_Temp(t22);
return r_leave(t23);
}
V t24=rf_Accept(r_lit("NILE"));
if(r_truth(t24)){
return r_leave(r_lit("r_nil()"));
}
V t25=rf_Accept(r_lit("SPACE"));
if(r_truth(t25)){
return r_leave(r_lit("r_lit(\" \")"));
}
V t26=rg_Token;
V t27=r_eq(t26,r_lit("Func"));
if(r_si_truth(t27)){
V t28=rf_Call();
return r_leave(t28);
}
V t29=rf_Accept(r_lit("get"));
if(r_truth(t29)){
V t30=rf_Get();
v_1=r_string(t30);
rg_KnownInt=r_i(0LL);
return r_leave(v_1);
}
V t31=rg_Kind;
V t32=r_i(r_truth(r_isstring(t31))&&(r_truth(r_eq(r_string(t31),r_lit("number")))||r_truth(r_eq(r_string(t31),r_lit("float")))||r_truth(r_eq(r_string(t31),r_lit("string")))||r_truth(r_eq(r_string(t31),r_lit("hex")))||r_truth(r_eq(r_string(t31),r_lit("bits")))));
V t33=r_i(r_si_truth(t32));
if(!t33.n){
V t34=rg_Token;
V t35=r_eq(t34,r_lit("true"));
t33=r_i(r_si_truth(t35));}
V t36=r_i(r_si_truth(t33));
if(!t36.n){
V t37=rg_Token;
V t38=r_eq(t37,r_lit("false"));
t36=r_i(r_si_truth(t38));}
if(r_si_truth(t36)){
V t39=rf_Literal();
v_1=r_string(t39);
V t40=bi_slice(v_1,r_i(0LL),r_i(4LL));
V t41=r_eq(t40,r_lit("r_i("));
rg_KnownInt=t41;
return r_leave(v_1);
}
V t42=rg_Kind;
V t43=r_ne(t42,r_lit("name"));
if(r_si_truth(t43)){
V t44=rg_Token;
V t45=bi_cat(3,bi_str(r_lit("expected an expression, found '")),bi_str(t44),bi_str(r_lit("'")));
V t46=rf_Error(t45);
}
V t47=rf_Identifier();
v_0=r_string(t47);
V t48=rg_Token;
V t49=r_eq(t48,r_lit("{"));
V t50=r_i(r_si_truth(t49));
if(t50.n){
V t51=rg_Records;
V t52=bi_lookup(t51,v_0);
V t53=r_ne(t52,r_nil());
t50=r_i(r_si_truth(t53));}
if(r_si_truth(t50)){
V t54=bi_cat(2,bi_str(r_lit("rt_")),bi_str(v_0));
V t55=rf_RequireImport(t54,v_2);
V t56=rf_NewRecord(v_0,r_i(1LL));
v_1=r_string(t56);
rg_KnownInt=r_i(0LL);
return r_leave(v_1);
}
V t57=rf_ReadBinding(v_0,v_2,r_i(0LL));
return r_leave(t57);
return r_leave(r_void());
}
static V rf_ReadBinding(V in_name,V in_at,V in_deref){
r_enter();
V v_name=r_string(in_name);
V v_at=r_int(in_at);
V v_deref=r_int(in_deref);
V t1=rg_Names;
V t2=rf_Resolve(t1,v_name,v_at);
V v_0=r_string(t2);
V t4=rg_Types;
V t5=rf_Resolve(t4,v_name,v_at);
V v_3=r_string(t5);
if(r_si_truth(v_deref)){
V t6=rf_IsRef(v_3);
V t7=r_i(!r_truth(t6));
if(r_si_truth(t7)){
V t8=rf_ErrorAt(v_at,r_lit("dereference requires a reference"));
}
V t9=bi_cat(3,bi_str(r_lit("(*")),bi_str(v_0),bi_str(r_lit(")")));
v_0=r_string(t9);
V t10=rf_RefType(v_3);
v_3=r_string(t10);
}else{
V t11=rf_IsRef(v_3);
if(r_truth(t11)){
V t12=rf_ErrorAt(v_at,r_lit("dereference with * or pass to a reference parameter"));
}
}
V t13=bi_byte(v_3,r_i(0LL));
V t14=r_si_eq(t13,r_i(33LL));
if(r_si_truth(t14)){
V t15=bi_len(v_3);
V t16=bi_slice(v_3,r_i(1LL),t15);
v_3=r_string(t16);
}
V t17=rf_Accept(r_lit("["));
if(r_truth(t17)){
V t18=r_ne(v_3,r_lit("any"));
V t19=r_i(r_si_truth(t18));
if(t19.n){
V t20=r_ne(v_3,r_lit("buffer"));
t19=r_i(r_si_truth(t20));}
V t21=r_i(r_si_truth(t19));
if(t21.n){
V t22=rg_Arrays;
V t23=bi_lookup(t22,v_3);
V t24=r_eq(t23,r_nil());
t21=r_i(r_si_truth(t24));}
if(r_si_truth(t21)){
V t25=rf_ErrorAt(v_at,r_lit("indexing requires an array or buffer"));
}
V t27=rf_Expr(r_i(1LL));
V v_26=r_string(t27);
V t28=rf_Expect(r_lit("]"));
rg_KnownInt=r_i(0LL);
V t29=bi_cat(5,bi_str(r_lit("r_index(")),bi_str(v_0),bi_str(r_lit(",")),bi_str(v_26),bi_str(r_lit(")")));
V t30=rf_Temp(t29);
return r_leave(t30);
}
V t31=rf_Accept(r_lit("."));
if(r_truth(t31)){
V t32=rg_Offset;
v_at=t32;
V t34=rf_Identifier();
V v_33=r_string(t34);
V t36=rf_Member(v_3,v_33,v_at);
V v_35=r_int(t36);
V t37=bi_cat(5,bi_str(r_lit("r_field(")),bi_str(v_0),bi_str(r_lit(",")),bi_str(v_35),bi_str(r_lit(")")));
V t38=rf_Temp(t37);
return r_leave(t38);
}
V t39=r_i(r_truth(r_isstring(v_3))&&(r_truth(r_eq(r_string(v_3),r_lit("int")))||r_truth(r_eq(r_string(v_3),r_lit("i8")))||r_truth(r_eq(r_string(v_3),r_lit("i16")))||r_truth(r_eq(r_string(v_3),r_lit("i32")))||r_truth(r_eq(r_string(v_3),r_lit("i64")))||r_truth(r_eq(r_string(v_3),r_lit("u8")))||r_truth(r_eq(r_string(v_3),r_lit("u16")))||r_truth(r_eq(r_string(v_3),r_lit("u32")))||r_truth(r_eq(r_string(v_3),r_lit("uint32")))));
rg_KnownInt=t39;
V t40=rg_SnapshotLocals;
V t41=r_i(r_si_truth(t40));
if(!t41.n){
V t42=bi_slice(v_0,r_i(0LL),r_i(2LL));
V t43=r_ne(t42,r_lit("v_"));
t41=r_i(r_si_truth(t43));}
if(r_si_truth(t41)){
V t44=rf_Temp(v_0);
return r_leave(t44);
}
return r_leave(v_0);
return r_leave(r_void());
}
static V rf_Get(void){
r_enter();
V v_0=r_nil();
V v_1=r_nil();
V t2=rf_Expect(r_lit("("));
V t3=rf_Expect(r_lit("{"));
V t4=rf_Accept(r_lit("char1"));
if(r_truth(t4)){
v_0=r_string(r_lit("first"));
}else{
V t5=rf_Expect(r_lit("allchar"));
v_0=r_string(r_lit("rest"));
}
V t6=rf_Expect(r_lit("from"));
V t7=rf_Expr(r_i(1LL));
v_1=r_string(t7);
V t8=r_eq(v_0,r_lit("rest"));
if(r_si_truth(t8)){
V t9=rf_Expect(r_lit("after"));
V t10=rf_Expect(r_lit("char1"));
}
V t11=rf_Expect(r_lit("}"));
V t12=rf_Expect(r_lit(")"));
V t13=bi_cat(5,bi_str(r_lit("r_")),bi_str(v_0),bi_str(r_lit("(")),bi_str(v_1),bi_str(r_lit(")")));
V t14=rf_Temp(t13);
return r_leave(t14);
return r_leave(r_void());
}
static V rf_Call(void){
r_enter();
V v_0=r_nil();
V v_1=r_nil();
V v_2=r_nil();
V v_3=r_nil();
V v_4=r_nil();
V v_5=r_nil();
V v_6=r_nil();
V t7=rf_Expect(r_lit("Func"));
V t8=rf_Expect(r_lit("("));
V t9=rg_Kind;
V t10=r_ne(t9,r_lit("string"));
if(r_si_truth(t10)){
V t11=rf_Error(r_lit("Func requires a quoted function name"));
}
V t13=rg_Offset;
V v_12=t13;
V t14=rg_Token;
V t15=rg_Token;
V t16=bi_len(t15);
V t17=r_si_sub(t16,r_i(1LL));
V t18=bi_slice(t14,r_i(1LL),t17);
v_0=r_string(t18);
v_1=r_string(v_0);
v_3=r_string(r_lit(""));
V t19=rg_Owner;
V t20=r_ne(t19,r_lit(""));
if(r_si_truth(t20)){
V t21=rg_Owner;
V t22=bi_cat(4,bi_str(r_lit("@")),bi_str(t21),bi_str(r_lit(".")),bi_str(v_0));
v_1=r_string(t22);
V t23=rg_Target;
V t24=bi_lookup(t23,v_1);
V t25=r_ne(t24,r_nil());
if(r_si_truth(t25)){
v_3=r_string(r_lit("self"));
}else{
v_1=r_string(v_0);
}
}
V t26=rg_Target;
V t27=bi_lookup(t26,v_1);
v_2=r_string(t27);
V t28=rg_NativeLeaf;
V t29=r_i(r_si_truth(t28));
if(t29.n){
V t30=r_i(r_truth(r_isstring(v_2))&&(r_truth(r_eq(r_string(v_2),r_lit("bi_len")))||r_truth(r_eq(r_string(v_2),r_lit("bi_byte")))||r_truth(r_eq(r_string(v_2),r_lit("bi_parseDigits")))||r_truth(r_eq(r_string(v_2),r_lit("bi_sizeof")))||r_truth(r_eq(r_string(v_2),r_lit("bi_int")))||r_truth(r_eq(r_string(v_2),r_lit("bi_slice")))));
V t31=r_i(!r_si_truth(t30));
t29=r_i(r_si_truth(t31));}
if(r_si_truth(t29)){
rg_NativeLeaf=r_i(0LL);
}
V t32=r_eq(v_2,r_nil());
V t33=r_i(r_si_truth(t32));
if(!t33.n){
V t34=bi_byte(v_0,r_i(0LL));
V t35=r_si_eq(t34,r_i(64LL));
t33=r_i(r_si_truth(t35));}
if(r_si_truth(t33)){
V t36=bi_cat(3,bi_str(r_lit("unknown function '")),bi_str(v_0),bi_str(r_lit("' (check using imports)")));
V t37=rf_ErrorAt(v_12,t36);
}
V t38=rg_Arity;
V t39=bi_lookup(t38,v_1);
v_6=r_int(t39);
V t40=bi_slice(v_2,r_i(0LL),r_i(3LL));
V t41=r_ne(t40,r_lit("bi_"));
if(r_si_truth(t41)){
V t42=rf_RequireImport(v_2,v_12);
V t43=bi_depend(v_2);
}
V t44=rf_Next();
v_5=r_i(0LL);
V t46=rg_ParamRefs;
V t47=bi_lookup(t46,v_2);
V v_45=t47;
for(;;){
V t48=rf_Accept(r_lit(","));
if(!r_truth(t48))break;
V v_49=r_nil();
V t50=r_ne(v_45,r_nil());
if(r_si_truth(t50)){
V t51=bi_str(v_5);
V t52=bi_lookup(v_45,t51);
v_49=r_string(t52);
}
V t53=r_ne(v_49,r_nil());
if(r_si_truth(t53)){
V t54=rf_Borrow(v_49);
v_4=r_string(t54);
}else{
V t55=rf_Expr(r_i(1LL));
v_4=r_string(t55);
}
V t56=r_ne(v_3,r_lit(""));
V t57=r_i(r_si_truth(t56));
if(!t57.n){
V t58=r_neg(r_i(1LL));
V t59=r_si_eq(v_6,t58);
t57=r_i(r_si_truth(t59));}
if(r_si_truth(t57)){
V t60=bi_cat(2,bi_str(v_3),bi_str(r_lit(",")));
v_3=r_string(t60);
}
V t61=r_neg(r_i(1LL));
V t62=r_si_eq(v_6,t61);
if(r_si_truth(t62)){
V t63=bi_cat(3,bi_str(r_lit("bi_str(")),bi_str(v_4),bi_str(r_lit(")")));
v_4=r_string(t63);
}
V t64=bi_cat(2,bi_str(v_3),bi_str(v_4));
v_3=r_string(t64);
V t65=r_si_add(v_5,r_i(1LL));
v_5=t65;
}
V t66=r_neg(r_i(1LL));
V t67=r_si_eq(v_6,t66);
if(r_si_truth(t67)){
V t68=bi_cat(2,bi_str(v_5),bi_str(v_3));
v_3=r_string(t68);
}else{
V t69=r_si_ne(v_6,v_5);
if(r_si_truth(t69)){
V t70=bi_cat(6,bi_str(r_lit("'")),bi_str(v_0),bi_str(r_lit("' expects ")),bi_str(v_6),bi_str(r_lit(" argument(s), got ")),bi_str(v_5));
V t71=rf_ErrorAt(v_12,t70);
}
}
V t72=rf_Expect(r_lit(")"));
V t73=r_i(r_truth(r_isstring(v_2))&&(r_truth(r_eq(r_string(v_2),r_lit("bi_len")))||r_truth(r_eq(r_string(v_2),r_lit("bi_byte")))||r_truth(r_eq(r_string(v_2),r_lit("bi_parseDigits")))||r_truth(r_eq(r_string(v_2),r_lit("bi_sizeof")))||r_truth(r_eq(r_string(v_2),r_lit("bi_int")))));
rg_KnownInt=t73;
V t74=bi_cat(4,bi_str(v_2),bi_str(r_lit("(")),bi_str(v_3),bi_str(r_lit(")")));
V t75=rf_Temp(t74);
return r_leave(t75);
return r_leave(r_void());
}
static V rf_IndexFile(V in_index){
r_enter();
V v_index=r_int(in_index);
V t1=bi_module(v_index);
V v_0=r_string(t1);
V v_2=r_i(0LL);
V v_3=r_i(0LL);
V v_4=r_i(0LL);
for(;;){
V t5=bi_len(v_0);
V t6=r_si_lt(v_2,t5);
if(!r_si_truth(t6))break;
V t7=bi_byte(v_0,v_2);
V t8=r_si_eq(t7,r_i(46LL));
if(r_si_truth(t8)){
V t9=r_si_eq(v_3,r_i(0LL));
if(r_si_truth(t9)){
v_3=v_2;
}
v_4=v_2;
}
V t10=r_si_add(v_2,r_i(1LL));
v_2=t10;
}
V t11=rf_IndexName(v_0,v_index);
V t12=r_si_ne(v_3,v_4);
if(r_si_truth(t12)){
V t13=bi_slice(v_0,r_i(0LL),v_3);
V t14=bi_slice(v_0,v_4,v_2);
V t15=bi_cat(3,bi_str(r_lit(".")),bi_str(t13),bi_str(t14));
V t16=rf_IndexName(t15,v_index);
}
V t17=bi_local(v_index);
V t18=r_i(r_truth(t17));
if(t18.n){
V t19=bi_slice(v_0,v_3,v_2);
V t20=r_eq(t19,r_lit(".main"));
t18=r_i(r_si_truth(t20));}
return r_leave(t18);
return r_leave(r_void());
}
static V rf_IndexName(V in_name,V in_index){
r_enter();
V v_name=r_string(in_name);
V v_index=r_int(in_index);
V t0=rg_Modules;
V t1=bi_lookup(t0,v_name);
V t2=r_ne(t1,r_nil());
if(r_si_truth(t2)){
V t3=r_neg(r_i(1LL));
v_index=t3;
}
V t4=rg_Modules;
V t5=bi_put(t4,v_name,v_index);
return r_leave(r_void());
}
static V rf_Imports(void){
r_enter();
V v_0=r_nil();
V v_1=r_nil();
V v_2=r_i(0LL);
V t3=bi_table();
rg_Modules=t3;
V t4=bi_table();
rg_Origins=t4;
V t5=bi_table();
rg_Included=t5;
V t6=bi_table();
rg_Permissions=t6;
V t7=bi_table();
rg_Body=t7;
rg_File=r_i(0LL);
for(;;){
V t8=rg_File;
V t9=bi_files();
V t10=r_lt(t8,t9);
if(!r_si_truth(t10))break;
V t11=rg_File;
V t12=rf_IndexFile(t11);
V t13=r_i(r_truth(t12));
if(t13.n){
V t14=rg_Library;
V t15=r_i(!r_si_truth(t14));
t13=r_i(r_si_truth(t15));}
if(r_si_truth(t13)){
V t16=rg_File;
V t17=bi_str(t16);
v_0=r_string(t17);
}
V t18=rg_File;
V t19=r_si_add(t18,r_i(1LL));
rg_File=t19;
}
rg_File=r_i(0LL);
for(;;){
V t20=rg_File;
V t21=bi_files();
V t22=r_lt(t20,t21);
if(!r_si_truth(t22))break;
V t23=rg_File;
V t24=bi_input(t23);
rg_Source=r_string(t24);
rg_Cursor=r_i(0LL);
V t25=bi_table();
rg_Allowed=t25;
v_1=r_i(0LL);
V t26=rf_Next();
for(;;){
V t27=rg_Token;
V t28=r_eq(t27,r_lit("using"));
if(!r_si_truth(t28))break;
V t29=rf_ImportFile(v_1,v_0);
if(r_truth(t29)){
V t30=r_si_add(v_1,r_i(1LL));
v_1=t30;
}else{
v_2=r_i(1LL);
}
}
V t31=rg_Body;
V t32=rg_File;
V t33=bi_str(t32);
V t34=rg_Offset;
V t35=bi_put(t31,t33,t34);
V t36=rg_Permissions;
V t37=rg_File;
V t38=bi_str(t37);
V t39=rg_Allowed;
V t40=bi_put(t36,t38,t39);
V t41=rg_File;
V t42=r_si_add(t41,r_i(1LL));
rg_File=t42;
}
if(r_si_truth(v_2)){
V t43=rf_WalkImports(r_i(0LL),v_0);
}
V t44=rf_WalkImports(r_i(1LL),v_0);
return r_leave(r_void());
}
static V rf_ImportFile(V in_count,V in_entry){
r_enter();
V v_count=r_int(in_count);
V v_entry=r_string(in_entry);
V v_0=r_nil();
V v_1=r_nil();
V v_2=r_nil();
V v_3=r_nil();
V t4=rf_Expect(r_lit("using"));
V t6=rg_Offset;
V v_5=t6;
V t7=rf_Identifier();
v_0=r_string(t7);
V t8=rf_Expect(r_lit("."));
V t9=rf_Identifier();
V t10=bi_cat(3,bi_str(v_0),bi_str(r_lit(".")),bi_str(t9));
v_0=r_string(t10);
for(;;){
V t11=rf_Accept(r_lit("."));
if(!r_truth(t11))break;
V t12=rf_Identifier();
V t13=bi_cat(3,bi_str(v_0),bi_str(r_lit(".")),bi_str(t12));
v_0=r_string(t13);
}
V t14=rf_Expect(r_lit(":"));
V t15=rf_Expect(r_lit(":"));
V t16=rf_Accept(r_lit("true"));
v_2=r_int(t16);
V t17=r_i(!r_si_truth(v_2));
if(r_si_truth(t17)){
V t18=rf_Expect(r_lit("false"));
}
V t19=rg_Modules;
V t20=bi_lookup(t19,v_0);
v_3=r_int(t20);
V t21=r_eq(v_3,r_nil());
if(r_si_truth(t21)){
V t22=rg_Modules;
V t23=bi_cat(2,bi_str(r_lit(".")),bi_str(v_0));
V t24=bi_lookup(t22,t23);
v_3=r_int(t24);
}
V t25=r_eq(v_3,r_nil());
V t26=r_i(r_si_truth(t25));
if(!t26.n){
V t27=r_neg(r_i(1LL));
V t28=r_si_eq(v_3,t27);
t26=r_i(r_si_truth(t28));}
if(r_si_truth(t26)){
V t29=bi_cat(3,bi_str(r_lit("unknown or ambiguous import '")),bi_str(v_0),bi_str(r_lit("'")));
V t30=rf_ErrorAt(v_5,t29);
}
V t31=rg_File;
V t32=r_si_eq(v_3,t31);
if(r_si_truth(t32)){
V t33=rf_ErrorAt(v_5,r_lit("a file cannot import itself"));
}
V t34=bi_str(v_3);
v_1=r_string(t34);
V t35=rg_Allowed;
V t36=bi_lookup(t35,v_1);
V t37=r_ne(t36,r_nil());
if(r_si_truth(t37)){
V t38=bi_cat(3,bi_str(r_lit("duplicate import '")),bi_str(v_0),bi_str(r_lit("'")));
V t39=rf_ErrorAt(v_5,t38);
}
V t40=rg_Allowed;
V t41=bi_put(t40,v_1,v_2);
if(r_si_truth(v_2)){
V t42=rg_Allowed;
V t43=bi_cat(2,bi_str(r_lit("+")),bi_str(v_count));
V t44=bi_put(t42,t43,v_1);
}else{
V t45=r_ne(v_1,v_entry);
if(r_si_truth(t45)){
V t46=rg_Included;
V t47=bi_put(t46,v_1,r_i(0LL));
}
}
V t48=rf_Expect(r_lit(";"));
return r_leave(v_2);
return r_leave(r_void());
}
static V rf_WalkImports(V in_enable,V in_entry){
r_enter();
V v_enable=r_int(in_enable);
V v_entry=r_string(in_entry);
V t1=bi_table();
V v_0=t1;
V v_2=r_i(0LL);
V v_3=r_i(0LL);
V v_4=r_i(0LL);
V v_5=r_nil();
V v_6=r_nil();
V v_7=r_nil();
for(;;){
V t8=bi_files();
V t9=r_lt(v_4,t8);
if(!r_si_truth(t9))break;
V t10=bi_str(v_4);
v_5=r_string(t10);
V t11=rg_Included;
V t12=bi_lookup(t11,v_5);
V t13=r_ne(t12,r_i(0LL));
V t14=r_si_eq(t13,v_enable);
if(r_si_truth(t14)){
V t15=bi_str(v_3);
V t16=bi_put(v_0,t15,v_5);
V t17=r_si_add(v_3,r_i(1LL));
v_3=t17;
}
V t18=r_si_add(v_4,r_i(1LL));
v_4=t18;
}
for(;;){
V t19=r_si_lt(v_2,v_3);
if(!r_si_truth(t19))break;
V t20=bi_str(v_2);
V t21=bi_lookup(v_0,t20);
v_5=r_string(t21);
V t22=r_si_add(v_2,r_i(1LL));
v_2=t22;
V t23=rg_Permissions;
V t24=bi_lookup(t23,v_5);
v_6=t24;
v_4=r_i(0LL);
V t25=bi_lookup(v_6,r_lit("+0"));
v_5=r_string(t25);
for(;;){
V t26=r_ne(v_5,r_nil());
if(!r_si_truth(t26))break;
V t27=rg_Included;
V t28=bi_lookup(t27,v_5);
v_7=t28;
V t29=r_ne(v_7,v_enable);
V t30=r_i(r_si_truth(t29));
if(t30.n){
V t31=r_i(r_si_truth(v_enable));
if(!t31.n){
V t32=r_ne(v_5,v_entry);
t31=r_i(r_si_truth(t32));}
t30=r_i(r_si_truth(t31));}
if(r_si_truth(t30)){
V t33=rg_Included;
V t34=bi_put(t33,v_5,v_enable);
V t35=r_i(!r_si_truth(v_enable));
V t36=r_i(r_si_truth(t35));
if(!t36.n){
V t37=r_eq(v_7,r_i(0LL));
t36=r_i(r_si_truth(t37));}
if(r_si_truth(t36)){
V t38=bi_str(v_3);
V t39=bi_put(v_0,t38,v_5);
V t40=r_si_add(v_3,r_i(1LL));
v_3=t40;
}
}
V t41=r_si_add(v_4,r_i(1LL));
v_4=t41;
V t42=bi_cat(2,bi_str(r_lit("+")),bi_str(v_4));
V t43=bi_lookup(v_6,t42);
v_5=r_string(t43);
}
}
return r_leave(r_void());
}
static V rf_Definition(V in_symbol){
r_enter();
V v_symbol=r_string(in_symbol);
V t0=rg_Pass;
V t1=r_si_eq(t0,r_i(1LL));
if(r_si_truth(t1)){
V t2=rg_Origins;
V t3=rg_File;
V t4=bi_put(t2,v_symbol,t3);
V t5=rg_Included;
V t6=rg_File;
V t7=bi_str(t6);
V t8=bi_lookup(t5,t7);
V t9=r_eq(t8,r_i(1LL));
if(r_si_truth(t9)){
V t10=rg_Library;
if(r_si_truth(t10)){
V t11=bi_section(r_lit("r_api"));
}else{
V t12=bi_section(r_lit("rf_main"));
}
V t13=bi_depend(v_symbol);
}
}
V t14=bi_section(v_symbol);
return r_leave(r_void());
}
static V rf_RequireImport(V in_symbol,V in_at){
r_enter();
V v_symbol=r_string(in_symbol);
V v_at=r_int(in_at);
V t1=rg_Origins;
V t2=bi_lookup(t1,v_symbol);
V v_0=r_int(t2);
V t3=r_ne(v_0,r_nil());
V t4=r_i(r_si_truth(t3));
if(t4.n){
V t5=rg_File;
V t6=r_si_ne(v_0,t5);
t4=r_i(r_si_truth(t6));}
if(r_si_truth(t4)){
V t7=rg_Allowed;
V t8=bi_str(v_0);
V t9=bi_lookup(t7,t8);
V t10=r_ne(t9,r_i(1LL));
if(r_si_truth(t10)){
V t11=bi_module(v_0);
V t12=bi_cat(3,bi_str(r_lit("missing import: using ")),bi_str(t11),bi_str(r_lit("::true;")));
V t13=rf_ErrorAt(v_at,t12);
}
}
return r_leave(r_void());
}
static V rf_ErrorAt(V in_at,V in_message){
r_enter();
V v_at=r_int(in_at);
V v_message=r_string(in_message);
V t0=rg_File;
V t1=bi_fail(t0,v_at,v_message);
return r_leave(r_void());
}
static V rf_Error(V in_message){
r_enter();
V v_message=r_string(in_message);
V t0=rg_Offset;
V t1=rf_ErrorAt(t0,v_message);
return r_leave(r_void());
}
static V rf_Letter(V in_c){
r_enter();
V v_c=r_int(in_c);
V t0=r_si_eq(v_c,r_i(95LL));
V t1=r_i(r_si_truth(t0));
if(!t1.n){
V t2=r_si_ge(v_c,r_i(65LL));
V t3=r_i(r_si_truth(t2));
if(t3.n){
V t4=r_si_le(v_c,r_i(90LL));
t3=r_i(r_si_truth(t4));}
t1=r_i(r_si_truth(t3));}
V t5=r_i(r_si_truth(t1));
if(!t5.n){
V t6=r_si_ge(v_c,r_i(97LL));
V t7=r_i(r_si_truth(t6));
if(t7.n){
V t8=r_si_le(v_c,r_i(122LL));
t7=r_i(r_si_truth(t8));}
t5=r_i(r_si_truth(t7));}
return r_leave(t5);
return r_leave(r_void());
}
static V rf_Decimal(V in_c){
r_enter();
V v_c=r_int(in_c);
V t0=r_si_ge(v_c,r_i(48LL));
V t1=r_i(r_si_truth(t0));
if(t1.n){
V t2=r_si_le(v_c,r_i(57LL));
t1=r_i(r_si_truth(t2));}
return r_leave(t1);
return r_leave(r_void());
}
static V rf_Next(void){
r_enter();
V v_0=r_nil();
V v_1=r_nil();
V v_2=r_nil();
V t3=rg_Source;
V t4=bi_len(t3);
v_2=t4;
V t5=rg_Source;
V t6=rg_Cursor;
V t7=bi_byte(t5,t6);
v_0=t7;
for(;;){
V t8=r_si_eq(v_0,r_i(32LL));
V t9=r_i(r_si_truth(t8));
if(!t9.n){
V t10=r_si_eq(v_0,r_i(9LL));
t9=r_i(r_si_truth(t10));}
V t11=r_i(r_si_truth(t9));
if(!t11.n){
V t12=r_si_eq(v_0,r_i(10LL));
t11=r_i(r_si_truth(t12));}
V t13=r_i(r_si_truth(t11));
if(!t13.n){
V t14=r_si_eq(v_0,r_i(13LL));
t13=r_i(r_si_truth(t14));}
V t15=r_i(r_si_truth(t13));
if(!t15.n){
V t16=r_si_eq(v_0,r_i(47LL));
V t17=r_i(r_si_truth(t16));
if(t17.n){
V t18=rg_Source;
V t19=rg_Cursor;
V t20=r_si_add(t19,r_i(1LL));
V t21=bi_byte(t18,t20);
V t22=r_si_eq(t21,r_i(47LL));
t17=r_i(r_si_truth(t22));}
t15=r_i(r_si_truth(t17));}
if(!r_si_truth(t15))break;
V t23=r_si_eq(v_0,r_i(47LL));
if(r_si_truth(t23)){
for(;;){
V t24=rg_Cursor;
V t25=r_si_lt(t24,v_2);
V t26=r_i(r_si_truth(t25));
if(t26.n){
V t27=rg_Source;
V t28=rg_Cursor;
V t29=bi_byte(t27,t28);
V t30=r_si_ne(t29,r_i(10LL));
t26=r_i(r_si_truth(t30));}
if(!r_si_truth(t26))break;
V t31=rg_Cursor;
V t32=r_si_add(t31,r_i(1LL));
rg_Cursor=t32;
}
}else{
V t33=rg_Cursor;
V t34=r_si_add(t33,r_i(1LL));
rg_Cursor=t34;
}
V t35=rg_Source;
V t36=rg_Cursor;
V t37=bi_byte(t35,t36);
v_0=t37;
}
V t38=rg_Cursor;
rg_Offset=t38;
V t39=rg_Cursor;
V t40=r_si_ge(t39,v_2);
if(r_si_truth(t40)){
rg_Kind=r_string(r_lit("end"));
rg_Token=r_string(r_lit(""));
return r_leave(r_void());
}
V t41=rg_Cursor;
V t42=r_si_add(t41,r_i(1LL));
rg_Cursor=t42;
V t43=rg_Source;
V t44=rg_Cursor;
V t45=bi_byte(t43,t44);
v_1=t45;
rg_Kind=r_string(r_lit("symbol"));
V t46=rf_Letter(v_0);
if(r_truth(t46)){
rg_Kind=r_string(r_lit("name"));
for(;;){
V t47=rf_Letter(v_1);
V t48=r_i(r_truth(t47));
if(!t48.n){
V t49=rf_Decimal(v_1);
t48=r_i(r_truth(t49));}
if(!r_si_truth(t48))break;
V t50=rg_Cursor;
V t51=r_si_add(t50,r_i(1LL));
rg_Cursor=t51;
V t52=rg_Source;
V t53=rg_Cursor;
V t54=bi_byte(t52,t53);
v_1=t54;
}
}
V t55=rf_Decimal(v_0);
if(r_truth(t55)){
rg_Kind=r_string(r_lit("number"));
V t56=r_si_eq(v_0,r_i(48LL));
V t57=r_i(r_si_truth(t56));
if(t57.n){
V t58=r_si_eq(v_1,r_i(120LL));
V t59=r_i(r_si_truth(t58));
if(!t59.n){
V t60=r_si_eq(v_1,r_i(88LL));
t59=r_i(r_si_truth(t60));}
V t61=r_i(r_si_truth(t59));
if(!t61.n){
V t62=r_si_eq(v_1,r_i(98LL));
t61=r_i(r_si_truth(t62));}
V t63=r_i(r_si_truth(t61));
if(!t63.n){
V t64=r_si_eq(v_1,r_i(66LL));
t63=r_i(r_si_truth(t64));}
t57=r_i(r_si_truth(t63));}
if(r_si_truth(t57)){
V t65=rg_Cursor;
V t66=r_si_add(t65,r_i(1LL));
rg_Cursor=t66;
rg_Kind=r_string(r_lit("hex"));
V t67=r_si_eq(v_1,r_i(98LL));
V t68=r_i(r_si_truth(t67));
if(!t68.n){
V t69=r_si_eq(v_1,r_i(66LL));
t68=r_i(r_si_truth(t69));}
if(r_si_truth(t68)){
rg_Kind=r_string(r_lit("bits"));
}
V t70=rg_Source;
V t71=rg_Cursor;
V t72=bi_byte(t70,t71);
v_1=t72;
for(;;){
V t73=rf_Decimal(v_1);
V t74=r_i(r_truth(t73));
if(!t74.n){
V t75=r_si_ge(v_1,r_i(65LL));
V t76=r_i(r_si_truth(t75));
if(t76.n){
V t77=r_si_le(v_1,r_i(70LL));
t76=r_i(r_si_truth(t77));}
t74=r_i(r_si_truth(t76));}
V t78=r_i(r_si_truth(t74));
if(!t78.n){
V t79=r_si_ge(v_1,r_i(97LL));
V t80=r_i(r_si_truth(t79));
if(t80.n){
V t81=r_si_le(v_1,r_i(102LL));
t80=r_i(r_si_truth(t81));}
t78=r_i(r_si_truth(t80));}
if(!r_si_truth(t78))break;
V t82=rg_Cursor;
V t83=r_si_add(t82,r_i(1LL));
rg_Cursor=t83;
V t84=rg_Source;
V t85=rg_Cursor;
V t86=bi_byte(t84,t85);
v_1=t86;
}
V t87=rg_Source;
V t88=rg_Offset;
V t89=rg_Cursor;
V t90=bi_slice(t87,t88,t89);
rg_Token=r_string(t90);
return r_leave(r_void());
}
for(;;){
V t91=rf_Decimal(v_1);
if(!r_truth(t91))break;
V t92=rg_Cursor;
V t93=r_si_add(t92,r_i(1LL));
rg_Cursor=t93;
V t94=rg_Source;
V t95=rg_Cursor;
V t96=bi_byte(t94,t95);
v_1=t96;
}
V t97=r_si_eq(v_1,r_i(46LL));
V t98=r_i(r_si_truth(t97));
if(t98.n){
V t99=rg_Source;
V t100=rg_Cursor;
V t101=r_si_add(t100,r_i(1LL));
V t102=bi_byte(t99,t101);
V t103=rf_Decimal(t102);
t98=r_i(r_truth(t103));}
if(r_si_truth(t98)){
rg_Kind=r_string(r_lit("float"));
V t104=rg_Cursor;
V t105=r_si_add(t104,r_i(1LL));
rg_Cursor=t105;
for(;;){
V t106=rg_Source;
V t107=rg_Cursor;
V t108=bi_byte(t106,t107);
V t109=rf_Decimal(t108);
if(!r_truth(t109))break;
V t110=rg_Cursor;
V t111=r_si_add(t110,r_i(1LL));
rg_Cursor=t111;
}
V t112=rg_Source;
V t113=rg_Cursor;
V t114=bi_byte(t112,t113);
v_1=t114;
}
V t115=r_si_eq(v_1,r_i(69LL));
V t116=r_i(r_si_truth(t115));
if(!t116.n){
V t117=r_si_eq(v_1,r_i(101LL));
t116=r_i(r_si_truth(t117));}
if(r_si_truth(t116)){
rg_Kind=r_string(r_lit("float"));
V t118=rg_Cursor;
V t119=r_si_add(t118,r_i(1LL));
rg_Cursor=t119;
V t120=rg_Source;
V t121=rg_Cursor;
V t122=bi_byte(t120,t121);
v_1=t122;
V t123=r_si_eq(v_1,r_i(45LL));
V t124=r_i(r_si_truth(t123));
if(!t124.n){
V t125=r_si_eq(v_1,r_i(43LL));
t124=r_i(r_si_truth(t125));}
if(r_si_truth(t124)){
V t126=rg_Cursor;
V t127=r_si_add(t126,r_i(1LL));
rg_Cursor=t127;
}
V t128=rg_Source;
V t129=rg_Cursor;
V t130=bi_byte(t128,t129);
V t131=rf_Decimal(t130);
V t132=r_i(!r_truth(t131));
if(r_si_truth(t132)){
V t133=rf_Error(r_lit("missing decimal exponent"));
}
for(;;){
V t134=rg_Source;
V t135=rg_Cursor;
V t136=bi_byte(t134,t135);
V t137=rf_Decimal(t136);
if(!r_truth(t137))break;
V t138=rg_Cursor;
V t139=r_si_add(t138,r_i(1LL));
rg_Cursor=t139;
}
}
}
V t140=r_si_eq(v_0,r_i(34LL));
if(r_si_truth(t140)){
rg_Kind=r_string(r_lit("string"));
for(;;){
V t141=r_si_ne(v_1,r_i(34LL));
if(!r_si_truth(t141))break;
V t142=rg_Cursor;
V t143=r_si_ge(t142,v_2);
V t144=r_i(r_si_truth(t143));
if(!t144.n){
V t145=r_si_lt(v_1,r_i(32LL));
t144=r_i(r_si_truth(t145));}
if(r_si_truth(t144)){
V t146=rf_Error(r_lit("unterminated string or control character in string"));
}
V t147=r_si_eq(v_1,r_i(92LL));
if(r_si_truth(t147)){
V t148=rg_Cursor;
V t149=r_si_add(t148,r_i(1LL));
rg_Cursor=t149;
V t150=rg_Source;
V t151=rg_Cursor;
V t152=bi_byte(t150,t151);
v_1=t152;
V t153=r_si_ne(v_1,r_i(92LL));
V t154=r_i(r_si_truth(t153));
if(t154.n){
V t155=r_si_ne(v_1,r_i(34LL));
t154=r_i(r_si_truth(t155));}
V t156=r_i(r_si_truth(t154));
if(t156.n){
V t157=r_si_ne(v_1,r_i(110LL));
t156=r_i(r_si_truth(t157));}
V t158=r_i(r_si_truth(t156));
if(t158.n){
V t159=r_si_ne(v_1,r_i(114LL));
t158=r_i(r_si_truth(t159));}
V t160=r_i(r_si_truth(t158));
if(t160.n){
V t161=r_si_ne(v_1,r_i(116LL));
t160=r_i(r_si_truth(t161));}
if(r_si_truth(t160)){
V t162=rf_Error(r_lit("unsupported escape sequence"));
}
}
V t163=rg_Cursor;
V t164=r_si_add(t163,r_i(1LL));
rg_Cursor=t164;
V t165=rg_Source;
V t166=rg_Cursor;
V t167=bi_byte(t165,t166);
v_1=t167;
}
V t168=rg_Cursor;
V t169=r_si_add(t168,r_i(1LL));
rg_Cursor=t169;
}
V t170=r_si_eq(v_0,r_i(45LL));
V t171=r_i(r_si_truth(t170));
if(t171.n){
V t172=r_si_eq(v_1,r_i(62LL));
t171=r_i(r_si_truth(t172));}
if(r_si_truth(t171)){
V t173=rg_Cursor;
V t174=r_si_add(t173,r_i(1LL));
rg_Cursor=t174;
}
V t175=r_si_eq(v_0,r_i(33LL));
V t176=r_i(r_si_truth(t175));
if(!t176.n){
V t177=r_si_eq(v_0,r_i(61LL));
t176=r_i(r_si_truth(t177));}
V t178=r_i(r_si_truth(t176));
if(!t178.n){
V t179=r_si_eq(v_0,r_i(60LL));
t178=r_i(r_si_truth(t179));}
V t180=r_i(r_si_truth(t178));
if(!t180.n){
V t181=r_si_eq(v_0,r_i(62LL));
t180=r_i(r_si_truth(t181));}
V t182=r_i(r_si_truth(t180));
if(t182.n){
V t183=r_si_eq(v_1,r_i(61LL));
t182=r_i(r_si_truth(t183));}
if(r_si_truth(t182)){
V t184=rg_Cursor;
V t185=r_si_add(t184,r_i(1LL));
rg_Cursor=t185;
}
V t186=r_si_eq(v_0,r_i(60LL));
V t187=r_i(r_si_truth(t186));
if(!t187.n){
V t188=r_si_eq(v_0,r_i(62LL));
t187=r_i(r_si_truth(t188));}
V t189=r_i(r_si_truth(t187));
if(t189.n){
V t190=r_si_eq(v_0,v_1);
t189=r_i(r_si_truth(t190));}
if(r_si_truth(t189)){
V t191=rg_Cursor;
V t192=r_si_add(t191,r_i(1LL));
rg_Cursor=t192;
}
V t193=rg_Source;
V t194=rg_Offset;
V t195=rg_Cursor;
V t196=bi_slice(t193,t194,t195);
rg_Token=r_string(t196);
return r_leave(r_void());
}
static V rf_Accept(V in_expected){
r_enter();
V v_expected=r_string(in_expected);
V t0=rg_Token;
V t1=r_ne(t0,v_expected);
if(r_si_truth(t1)){
return r_leave(r_i(0LL));
}
V t2=rf_Next();
return r_leave(r_i(1LL));
return r_leave(r_void());
}
static V rf_Expect(V in_expected){
r_enter();
V v_expected=r_string(in_expected);
V t0=rf_Accept(v_expected);
V t1=r_i(!r_truth(t0));
if(r_si_truth(t1)){
V t2=rg_Token;
V t3=bi_cat(5,bi_str(r_lit("expected '")),bi_str(v_expected),bi_str(r_lit("', found '")),bi_str(t2),bi_str(r_lit("'")));
V t4=rf_Error(t3);
}
return r_leave(r_void());
}
static V rf_Identifier(void){
r_enter();
V v_0=r_nil();
V t1=rg_Kind;
V t2=r_ne(t1,r_lit("name"));
V t3=r_i(r_si_truth(t2));
if(!t3.n){
V t4=rg_Token;
V t5=r_eq(t4,r_lit("NILE"));
t3=r_i(r_si_truth(t5));}
V t6=r_i(r_si_truth(t3));
if(!t6.n){
V t7=rg_Token;
V t8=r_eq(t7,r_lit("SPACE"));
t6=r_i(r_si_truth(t8));}
V t9=r_i(r_si_truth(t6));
if(!t9.n){
V t10=rg_Token;
V t11=r_eq(t10,r_lit("Func"));
t9=r_i(r_si_truth(t11));}
V t12=r_i(r_si_truth(t9));
if(!t12.n){
V t13=rg_Token;
V t14=r_eq(t13,r_lit("get"));
t12=r_i(r_si_truth(t14));}
V t15=r_i(r_si_truth(t12));
if(!t15.n){
V t16=rg_Token;
V t17=r_eq(t16,r_lit("not"));
t15=r_i(r_si_truth(t17));}
V t18=r_i(r_si_truth(t15));
if(!t18.n){
V t19=rg_Token;
V t20=r_eq(t19,r_lit("true"));
t18=r_i(r_si_truth(t20));}
V t21=r_i(r_si_truth(t18));
if(!t21.n){
V t22=rg_Token;
V t23=r_eq(t22,r_lit("false"));
t21=r_i(r_si_truth(t23));}
if(r_si_truth(t21)){
V t24=rf_Error(r_lit("expected identifier"));
}
V t25=rg_Token;
v_0=r_string(t25);
V t26=bi_len(v_0);
V t27=r_si_gt(t26,r_i(100LL));
if(r_si_truth(t27)){
V t28=rf_Error(r_lit("identifier exceeds 100 bytes"));
}
V t29=rf_Next();
return r_leave(v_0);
return r_leave(r_void());
}
static V rf_Expose(V in_name,V in_symbol,V in_count){
r_enter();
V v_name=r_string(in_name);
V v_symbol=r_string(in_symbol);
V v_count=r_int(in_count);
V v_0=r_nil();
V t1=rg_File;
V t2=bi_local(t1);
V t3=r_i(!r_truth(t2));
if(r_si_truth(t3)){
return r_leave(r_void());
}
V t4=bi_table();
v_0=t4;
V t5=bi_put(v_0,r_lit("name"),v_name);
V t6=bi_put(v_0,r_lit("symbol"),v_symbol);
V t7=bi_put(v_0,r_lit("count"),v_count);
V t8=rg_Exports;
V t9=rg_ExportCount;
V t10=bi_str(t9);
V t11=bi_put(t8,t10,v_0);
V t12=rg_ExportCount;
V t13=r_si_add(t12,r_i(1LL));
rg_ExportCount=t13;
return r_leave(r_void());
}
static V rf_EmitLibrary(void){
r_enter();
V v_0=r_nil();
V v_1=r_nil();
V v_2=r_nil();
V v_3=r_nil();
V v_4=r_nil();
V v_5=r_nil();
V t6=rg_ExportCount;
V t7=r_si_eq(t6,r_i(0LL));
V t8=r_i(r_si_truth(t7));
if(t8.n){
V t9=rg_NativeCount;
V t10=r_si_eq(t9,r_i(0LL));
t8=r_i(r_si_truth(t10));}
if(r_si_truth(t8)){
V t11=bi_fail(r_i(0LL),r_i(0LL),r_lit("a library needs a publ func or a publ method on a publ class"));
}
V t12=bi_section(r_lit("r_api"));
V t13=bi_emit(r_lit("static void r_reset(void){\n"));
v_0=r_i(0LL);
for(;;){
V t14=rg_GlobalCount;
V t15=r_si_lt(v_0,t14);
if(!r_si_truth(t15))break;
V t16=rg_GlobalNames;
V t17=bi_str(v_0);
V t18=bi_lookup(t16,t17);
V t19=bi_cat(2,bi_str(r_lit("rg_")),bi_str(t18));
v_3=r_string(t19);
V t20=bi_section(v_3);
V t21=bi_cat(2,bi_str(v_3),bi_str(r_lit("=r_nil();\n")));
V t22=bi_emit(t21);
V t23=r_si_add(v_0,r_i(1LL));
v_0=t23;
}
V t24=bi_section(r_lit("r_api"));
V t25=bi_emit(r_lit("}\nstatic const char *r_export_list(void){return \"\"\n"));
v_0=r_i(0LL);
for(;;){
V t26=rg_ExportCount;
V t27=r_si_lt(v_0,t26);
if(!r_si_truth(t27))break;
V t28=rg_Exports;
V t29=bi_str(v_0);
V t30=bi_lookup(t28,t29);
v_2=t30;
V t31=bi_lookup(v_2,r_lit("name"));
V t32=bi_lookup(v_2,r_lit("count"));
V t33=bi_cat(5,bi_str(r_lit("\"")),bi_str(t31),bi_str(r_lit("/")),bi_str(t32),bi_str(r_lit("\\n\"\n")));
V t34=bi_emit(t33);
V t35=r_si_add(v_0,r_i(1LL));
v_0=t35;
}
V t36=bi_emit(r_lit(";}\nstatic int r_dispatch(const char *name,int argc,V *out){\n"));
v_0=r_i(0LL);
for(;;){
V t37=rg_ExportCount;
V t38=r_si_lt(v_0,t37);
if(!r_si_truth(t38))break;
V t39=rg_Exports;
V t40=bi_str(v_0);
V t41=bi_lookup(t39,t40);
v_2=t41;
V t42=bi_lookup(v_2,r_lit("symbol"));
v_4=r_string(t42);
V t43=bi_lookup(v_2,r_lit("name"));
v_3=r_string(t43);
V t44=bi_lookup(v_2,r_lit("count"));
v_5=r_int(t44);
V t45=bi_depend(v_4);
V t46=bi_cat(7,bi_str(r_lit("if(!strcmp(name,\"")),bi_str(v_3),bi_str(r_lit("\")){\nif(argc!=")),bi_str(v_5),bi_str(r_lit(")return -2;\n*out=")),bi_str(v_4),bi_str(r_lit("(")));
V t47=bi_emit(t46);
v_1=r_i(0LL);
for(;;){
V t48=r_si_lt(v_1,v_5);
if(!r_si_truth(t48))break;
V t49=r_si_gt(v_1,r_i(0LL));
if(r_si_truth(t49)){
V t50=bi_emit(r_lit(","));
}
V t51=bi_cat(3,bi_str(r_lit("bi_arg(r_i(")),bi_str(v_1),bi_str(r_lit("))")));
V t52=bi_emit(t51);
V t53=r_si_add(v_1,r_i(1LL));
v_1=t53;
}
V t54=bi_emit(r_lit(");return 0;}\n"));
V t55=r_si_add(v_0,r_i(1LL));
v_0=t55;
}
V t56=bi_emit(r_lit("return -1;}\n"));
V t57=rf_EmitNative();
return r_leave(r_void());
}
static V rf_NativeType(V in_result){
r_enter();
V v_result=r_int(in_result);
V t1=rg_Offset;
V v_0=t1;
V t3=rf_Identifier();
V v_2=r_string(t3);
V t4=r_i(r_truth(r_isstring(v_2))&&(r_truth(r_eq(r_string(v_2),r_lit("int")))||r_truth(r_eq(r_string(v_2),r_lit("i8")))||r_truth(r_eq(r_string(v_2),r_lit("i16")))||r_truth(r_eq(r_string(v_2),r_lit("i32")))||r_truth(r_eq(r_string(v_2),r_lit("i64")))||r_truth(r_eq(r_string(v_2),r_lit("u8")))||r_truth(r_eq(r_string(v_2),r_lit("u16")))||r_truth(r_eq(r_string(v_2),r_lit("u32")))||r_truth(r_eq(r_string(v_2),r_lit("u64")))||r_truth(r_eq(r_string(v_2),r_lit("f32")))||r_truth(r_eq(r_string(v_2),r_lit("f64")))||r_truth(r_eq(r_string(v_2),r_lit("bool")))||r_truth(r_eq(r_string(v_2),r_lit("ptr")))));
if(r_si_truth(t4)){
return r_leave(v_2);
}
V t5=r_i(r_si_truth(v_result));
if(t5.n){
V t6=r_eq(v_2,r_lit("void"));
t5=r_i(r_si_truth(t6));}
if(r_si_truth(t5)){
return r_leave(v_2);
}
V t7=r_i(!r_si_truth(v_result));
V t8=r_i(r_si_truth(t7));
if(t8.n){
V t9=r_eq(v_2,r_lit("buffer"));
V t10=r_i(r_si_truth(t9));
if(!t10.n){
V t11=r_eq(v_2,r_lit("string"));
t10=r_i(r_si_truth(t11));}
t8=r_i(r_si_truth(t10));}
if(r_si_truth(t8)){
return r_leave(v_2);
}
V t12=bi_cat(3,bi_str(r_lit("unsupported native type '")),bi_str(v_2),bi_str(r_lit("'")));
V t13=rf_ErrorAt(v_0,t12);
return r_leave(r_void());
}
static V rf_RegisterNative(V v_signature,V in_name,V in_count,V in_result){
r_enter();
V v_name=r_string(in_name);
V v_count=r_int(in_count);
V v_result=r_string(in_result);
V t0=bi_put(v_signature,r_lit("name"),v_name);
V t1=bi_put(v_signature,r_lit("count"),v_count);
V t2=bi_put(v_signature,r_lit("result"),v_result);
V t3=rg_NativeExports;
V t4=rg_NativeCount;
V t5=bi_str(t4);
V t6=bi_put(t3,t5,v_signature);
V t7=rg_NativeCount;
V t8=r_si_add(t7,r_i(1LL));
rg_NativeCount=t8;
return r_leave(r_void());
}
static V rf_CType(V in_ty){
r_enter();
V v_ty=r_string(in_ty);
V t0=r_eq(v_ty,r_lit("int"));
if(r_si_truth(t0)){
return r_leave(r_lit("int64_t"));
}
V t1=r_eq(v_ty,r_lit("bool"));
if(r_si_truth(t1)){
return r_leave(r_lit("uint8_t"));
}
V t2=r_eq(v_ty,r_lit("ptr"));
if(r_si_truth(t2)){
return r_leave(r_lit("void *"));
}
V t3=r_eq(v_ty,r_lit("f32"));
if(r_si_truth(t3)){
return r_leave(r_lit("float"));
}
V t4=r_eq(v_ty,r_lit("f64"));
if(r_si_truth(t4)){
return r_leave(r_lit("double"));
}
V t5=r_eq(v_ty,r_lit("string"));
if(r_si_truth(t5)){
return r_leave(r_lit("const char *"));
}
V t6=r_eq(v_ty,r_lit("buffer"));
if(r_si_truth(t6)){
return r_leave(r_lit("uint8_t *"));
}
V t8=bi_len(v_ty);
V t9=bi_slice(v_ty,r_i(1LL),t8);
V v_7=r_string(t9);
V t10=bi_byte(v_ty,r_i(0LL));
V t11=r_si_eq(t10,r_i(117LL));
if(r_si_truth(t11)){
V t12=bi_cat(3,bi_str(r_lit("uint")),bi_str(v_7),bi_str(r_lit("_t")));
return r_leave(t12);
}
V t13=bi_cat(3,bi_str(r_lit("int")),bi_str(v_7),bi_str(r_lit("_t")));
return r_leave(t13);
return r_leave(r_void());
}
static V rf_NativeValue(V in_ty,V in_arg){
r_enter();
V v_ty=r_string(in_ty);
V v_arg=r_string(in_arg);
V t0=r_eq(v_ty,r_lit("buffer"));
if(r_si_truth(t0)){
V t1=bi_cat(7,bi_str(r_lit("r_borrow(&b_")),bi_str(v_arg),bi_str(r_lit(",")),bi_str(v_arg),bi_str(r_lit(",n_")),bi_str(v_arg),bi_str(r_lit(")")));
return r_leave(t1);
}
V t2=r_eq(v_ty,r_lit("string"));
if(r_si_truth(t2)){
V t3=bi_cat(7,bi_str(r_lit("r_view(")),bi_str(v_arg),bi_str(r_lit("?")),bi_str(v_arg),bi_str(r_lit(":\"\",n_")),bi_str(v_arg),bi_str(r_lit(")")));
return r_leave(t3);
}
V v_4=r_string(r_lit("r_i"));
V t5=r_eq(v_ty,r_lit("ptr"));
if(r_si_truth(t5)){
v_4=r_string(r_lit("r_pointer"));
}
V t6=r_eq(v_ty,r_lit("u64"));
if(r_si_truth(t6)){
v_4=r_string(r_lit("r_u"));
}
V t7=r_eq(v_ty,r_lit("bool"));
if(r_si_truth(t7)){
v_4=r_string(r_lit("r_boolean"));
}
V t8=r_eq(v_ty,r_lit("f32"));
if(r_si_truth(t8)){
v_4=r_string(r_lit("r_float32"));
}
V t9=r_eq(v_ty,r_lit("f64"));
if(r_si_truth(t9)){
v_4=r_string(r_lit("r_float"));
}
V t10=bi_cat(4,bi_str(v_4),bi_str(r_lit("(")),bi_str(v_arg),bi_str(r_lit(")")));
return r_leave(t10);
return r_leave(r_void());
}
static V rf_NativeWrapper(V v_signature){
r_enter();
V t1=bi_lookup(v_signature,r_lit("name"));
V v_0=r_string(t1);
V t3=bi_lookup(v_signature,r_lit("result"));
V v_2=r_string(t3);
V v_4=r_string(r_lit(""));
V v_5=r_string(r_lit(""));
V v_6=r_string(r_lit(""));
V v_7=r_i(0LL);
for(;;){
V t8=bi_lookup(v_signature,r_lit("count"));
V t9=r_lt(v_7,t8);
if(!r_si_truth(t9))break;
V t11=bi_str(v_7);
V t12=bi_lookup(v_signature,t11);
V v_10=r_string(t12);
V t14=bi_cat(2,bi_str(r_lit("a")),bi_str(v_7));
V v_13=r_string(t14);
V t15=r_si_gt(v_7,r_i(0LL));
if(r_si_truth(t15)){
V t16=bi_cat(2,bi_str(v_4),bi_str(r_lit(", ")));
v_4=r_string(t16);
V t17=bi_cat(2,bi_str(v_5),bi_str(r_lit(",")));
v_5=r_string(t17);
}
V t18=rf_CType(v_10);
V t19=bi_cat(4,bi_str(v_4),bi_str(t18),bi_str(r_lit(" ")),bi_str(v_13));
v_4=r_string(t19);
V t20=rf_NativeValue(v_10,v_13);
V t21=bi_cat(2,bi_str(v_5),bi_str(t20));
v_5=r_string(t21);
V t22=r_eq(v_10,r_lit("string"));
V t23=r_i(r_si_truth(t22));
if(!t23.n){
V t24=r_eq(v_10,r_lit("buffer"));
t23=r_i(r_si_truth(t24));}
if(r_si_truth(t23)){
V t25=bi_cat(3,bi_str(v_4),bi_str(r_lit(", size_t n_")),bi_str(v_13));
v_4=r_string(t25);
V t26=bi_cat(8,bi_str(v_6),bi_str(r_lit("if((!")),bi_str(v_13),bi_str(r_lit("&&n_")),bi_str(v_13),bi_str(r_lit(")||n_")),bi_str(v_13),bi_str(r_lit(">=INT64_MAX)return RYPE_ARGUMENT;\n")));
v_6=r_string(t26);
V t27=r_eq(v_10,r_lit("buffer"));
if(r_si_truth(t27)){
V t28=bi_cat(4,bi_str(v_6),bi_str(r_lit("RArray b_")),bi_str(v_13),bi_str(r_lit(";\n")));
v_6=r_string(t28);
}
}else{
V t29=r_eq(v_10,r_lit("bool"));
if(r_si_truth(t29)){
V t30=bi_cat(4,bi_str(v_6),bi_str(r_lit("if(")),bi_str(v_13),bi_str(r_lit(">1)return RYPE_ARGUMENT;\n")));
v_6=r_string(t30);
}else{
V t31=r_eq(v_10,r_lit("f32"));
V t32=r_i(r_si_truth(t31));
if(!t32.n){
V t33=r_eq(v_10,r_lit("f64"));
t32=r_i(r_si_truth(t33));}
if(r_si_truth(t32)){
V t34=bi_cat(4,bi_str(v_6),bi_str(r_lit("if(!isfinite(")),bi_str(v_13),bi_str(r_lit("))return RYPE_ARGUMENT;\n")));
v_6=r_string(t34);
}
}
}
V t35=r_si_add(v_7,r_i(1LL));
v_7=t35;
}
V t36=r_ne(v_2,r_lit("void"));
if(r_si_truth(t36)){
V t37=r_ne(v_4,r_lit(""));
if(r_si_truth(t37)){
V t38=bi_cat(2,bi_str(v_4),bi_str(r_lit(", ")));
v_4=r_string(t38);
}
V t39=rf_CType(v_2);
V t40=bi_cat(3,bi_str(v_4),bi_str(t39),bi_str(r_lit(" *out")));
v_4=r_string(t40);
V t41=bi_cat(2,bi_str(v_6),bi_str(r_lit("if(!out)return RYPE_ARGUMENT;\n")));
v_6=r_string(t41);
}
V t42=r_eq(v_4,r_lit(""));
if(r_si_truth(t42)){
v_4=r_string(r_lit("void"));
}
V t44=bi_cat(5,bi_str(r_lit("int32_t rype_native_")),bi_str(v_0),bi_str(r_lit("(")),bi_str(v_4),bi_str(r_lit(")")));
V v_43=r_string(t44);
V t45=bi_nativeHeader(v_43);
V t47=bi_cat(2,bi_str(r_lit("rf_")),bi_str(v_0));
V v_46=r_string(t47);
V t48=bi_depend(v_46);
V t49=bi_cat(4,bi_str(r_lit("RYPE_API ")),bi_str(v_43),bi_str(r_lit("{\n")),bi_str(v_6));
V t50=bi_emit(t49);
V v_51=r_string(r_lit("r_native_finish"));
V t52=rg_NativeExports;
V t53=bi_lookup(t52,v_46);
if(r_truth(t53)){
V t54=bi_cat(2,bi_str(r_lit("rb_")),bi_str(v_0));
v_46=r_string(t54);
v_51=r_string(r_lit(""));
}else{
V t55=bi_emit(r_lit("if(setjmp(r_trap))return r_native_finish(RYPE_RUNTIME);\n"));
}
V t56=bi_cat(5,bi_str(r_lit("V v=")),bi_str(v_46),bi_str(r_lit("(")),bi_str(v_5),bi_str(r_lit(");\n")));
V t57=bi_emit(t56);
V t58=r_eq(v_2,r_lit("void"));
if(r_si_truth(t58)){
V t59=bi_cat(3,bi_str(r_lit("return ")),bi_str(v_51),bi_str(r_lit("(v.tag==R_VOID?0:RYPE_RESULT);\n}\n")));
V t60=bi_emit(t59);
return r_leave(r_void());
}
V t61=bi_cat(3,bi_str(r_lit("if(v.tag==R_NIL)return ")),bi_str(v_51),bi_str(r_lit("(1);\n")));
V t62=bi_emit(t61);
V v_63=r_string(r_lit("n"));
V t65=bi_cat(3,bi_str(r_lit("return ")),bi_str(v_51),bi_str(r_lit("(RYPE_RESULT);\n")));
V v_64=r_string(t65);
V t66=r_eq(v_2,r_lit("ptr"));
if(r_si_truth(t66)){
v_63=r_string(r_lit("ptr"));
V t67=bi_cat(2,bi_str(r_lit("if(v.tag!=R_REF)")),bi_str(v_64));
V t68=bi_emit(t67);
}else{
V t69=r_eq(v_2,r_lit("f32"));
V t70=r_i(r_si_truth(t69));
if(!t70.n){
V t71=r_eq(v_2,r_lit("f64"));
t70=r_i(r_si_truth(t71));}
if(r_si_truth(t70)){
v_63=r_string(r_lit("d"));
}
V t72=r_eq(v_2,r_lit("u64"));
if(r_si_truth(t72)){
v_63=r_string(r_lit("w"));
}
V t73=bi_cat(6,bi_str(r_lit("if(!r_integral(v)&&!r_floating(v)&&v.tag!=R_BOOL)")),bi_str(v_64),bi_str(r_lit("v=r_")),bi_str(v_2),bi_str(r_lit("(v);\nif(v.tag==R_NIL)")),bi_str(v_64));
V t74=bi_emit(t73);
}
V t75=rf_CType(v_2);
V t76=bi_cat(7,bi_str(r_lit("*out=(")),bi_str(t75),bi_str(r_lit(")v.")),bi_str(v_63),bi_str(r_lit(";\nreturn ")),bi_str(v_51),bi_str(r_lit("(0);\n}\n")));
V t77=bi_emit(t76);
return r_leave(r_void());
}
static V rf_EmitNative(void){
r_enter();
V v_0=r_i(0LL);
for(;;){
V t1=rg_NativeCount;
V t2=r_si_lt(v_0,t1);
if(!r_si_truth(t2))break;
V t3=rg_NativeExports;
V t4=bi_str(v_0);
V t5=bi_lookup(t3,t4);
V t6=rf_NativeWrapper(t5);
V t7=r_si_add(v_0,r_i(1LL));
v_0=t7;
}
return r_leave(r_void());
}
static V rf_Block(V in_nested){
r_enter();
V v_nested=r_int(in_nested);
V v_0=r_nil();
V v_1=r_nil();
V t2=rf_Expect(r_lit("{"));
V t3=rg_Names;
v_0=t3;
V t4=rg_Types;
v_1=t4;
for(;;){
V t5=rg_Token;
V t6=r_ne(t5,r_lit("}"));
if(!r_si_truth(t6))break;
V t7=rg_Kind;
V t8=r_eq(t7,r_lit("end"));
if(r_si_truth(t8)){
V t9=rf_Error(r_lit("expected '}'"));
}
V t10=r_i(r_si_truth(v_nested));
if(t10.n){
V t11=rg_Token;
V t12=r_eq(t11,r_lit("var"));
V t13=r_i(r_si_truth(t12));
if(!t13.n){
V t14=rg_Token;
V t15=r_eq(t14,r_lit("glob"));
t13=r_i(r_si_truth(t15));}
V t16=r_i(r_si_truth(t13));
if(!t16.n){
V t17=rg_Token;
V t18=r_eq(t17,r_lit("const"));
t16=r_i(r_si_truth(t18));}
t10=r_i(r_si_truth(t16));}
if(r_si_truth(t10)){
V t19=bi_table();
rg_Names=t19;
V t20=bi_table();
rg_Types=t20;
V t21=rg_Names;
V t22=bi_put(t21,r_lit(""),v_0);
V t23=rg_Types;
V t24=bi_put(t23,r_lit(""),v_1);
v_nested=r_i(0LL);
}
V t25=rf_Statement();
}
V t26=rf_Next();
rg_Names=v_0;
rg_Types=v_1;
return r_leave(r_void());
}
static V rf_Statement(void){
r_enter();
V v_0=r_nil();
V v_1=r_nil();
V v_2=r_nil();
V v_3=r_nil();
V v_4=r_nil();
V v_5=r_nil();
V t7=rf_Accept(r_lit("const"));
V v_6=r_int(t7);
V t8=r_i(r_si_truth(v_6));
if(!t8.n){
V t9=rf_Accept(r_lit("var"));
t8=r_i(r_truth(t9));}
if(r_si_truth(t8)){
V t10=rf_TypeName();
v_1=r_string(t10);
V t11=rg_Offset;
v_5=t11;
V t12=rf_Identifier();
v_0=r_string(t12);
V t13=rg_TempId;
V t14=bi_cat(2,bi_str(r_lit("v_")),bi_str(t13));
v_2=r_string(t14);
V t15=rg_TempId;
V t16=r_si_add(t15,r_i(1LL));
rg_TempId=t16;
V t17=rf_IsRef(v_1);
if(r_truth(t17)){
if(r_si_truth(v_6)){
V t18=rf_ErrorAt(v_5,r_lit("use var for a reference binding"));
}
V t19=rf_Expect(r_lit("="));
V t20=rf_Borrow(v_1);
v_3=r_string(t20);
V t21=rf_Bind(v_0,v_2,v_1,v_5);
V t22=bi_cat(5,bi_str(r_lit("V *const ")),bi_str(v_2),bi_str(r_lit("=")),bi_str(v_3),bi_str(r_lit(";\n")));
V t23=bi_emit(t22);
V t24=rf_Expect(r_lit(";"));
return r_leave(r_void());
}
v_3=r_string(r_lit("r_nil()"));
V t25=rf_Accept(r_lit("="));
if(r_truth(t25)){
V t26=rf_TypedValue(v_1);
v_3=r_string(t26);
}else{
if(r_si_truth(v_6)){
V t27=rf_ErrorAt(v_5,r_lit("a constant requires an initializer"));
}else{
V t28=rg_Arrays;
V t29=bi_lookup(t28,v_1);
V t30=r_ne(t29,r_nil());
if(r_si_truth(t30)){
V t31=rg_Arrays;
V t32=bi_lookup(t31,v_1);
V t33=bi_lookup(t32,r_lit("args"));
V t34=bi_cat(3,bi_str(r_lit("r_array(")),bi_str(t33),bi_str(r_lit(")")));
v_3=r_string(t34);
}else{
V t35=rg_Records;
V t36=bi_lookup(t35,v_1);
V t37=r_ne(t36,r_nil());
if(r_si_truth(t37)){
V t38=rf_NewRecord(v_1,r_i(0LL));
v_3=r_string(t38);
}
}
}
}
if(r_si_truth(v_6)){
V t39=rf_Scalar(v_1);
V t40=r_i(!r_truth(t39));
V t41=r_i(r_si_truth(t40));
if(!t41.n){
V t42=r_eq(v_1,r_lit("any"));
t41=r_i(r_si_truth(t42));}
if(r_si_truth(t41)){
V t43=rf_ErrorAt(v_5,r_lit("constant requires a concrete scalar type"));
}
V t44=bi_cat(2,bi_str(r_lit("!")),bi_str(v_1));
v_1=r_string(t44);
}
V t45=rf_Bind(v_0,v_2,v_1,v_5);
V t46=bi_cat(5,bi_str(r_lit("V ")),bi_str(v_2),bi_str(r_lit("=")),bi_str(v_3),bi_str(r_lit(";\n")));
V t47=bi_emit(t46);
V t48=rf_Expect(r_lit(";"));
return r_leave(r_void());
}
V t49=rf_Accept(r_lit("glob"));
if(r_truth(t49)){
rg_NativeLeaf=r_i(0LL);
V t50=rg_Offset;
v_5=t50;
V t51=rf_Identifier();
v_0=r_string(t51);
V t52=rg_Owner;
V t53=bi_cat(3,bi_str(t52),bi_str(r_lit(".")),bi_str(v_0));
v_4=r_string(t53);
V t54=rg_Fields;
V t55=bi_lookup(t54,v_4);
v_1=r_string(t55);
V t56=bi_cat(2,bi_str(r_lit("self->f_")),bi_str(v_0));
v_2=r_string(t56);
V t57=rg_Owner;
V t58=r_eq(t57,r_lit(""));
V t59=r_i(r_si_truth(t58));
if(!t59.n){
V t60=r_eq(v_1,r_nil());
t59=r_i(r_si_truth(t60));}
if(r_si_truth(t59)){
V t61=rg_Fields;
V t62=bi_cat(2,bi_str(r_lit(".")),bi_str(v_0));
V t63=bi_lookup(t61,t62);
v_1=r_string(t63);
V t64=bi_cat(2,bi_str(r_lit("rg_")),bi_str(v_0));
v_2=r_string(t64);
V t65=rf_RequireImport(v_2,v_5);
V t66=bi_depend(v_2);
}
V t67=r_eq(v_1,r_nil());
if(r_si_truth(t67)){
V t68=bi_cat(3,bi_str(r_lit("unknown global or class field '")),bi_str(v_0),bi_str(r_lit("'")));
V t69=rf_ErrorAt(v_5,t68);
}
V t70=rf_Bind(v_0,v_2,v_1,v_5);
V t71=rf_Expect(r_lit(";"));
return r_leave(r_void());
}
V t72=rf_Accept(r_lit("return"));
if(r_truth(t72)){
v_3=r_string(r_lit("r_void()"));
V t73=rg_NativeReturn;
V t74=r_ne(t73,r_nil());
V t75=r_i(r_si_truth(t74));
if(t75.n){
V t76=rg_Token;
V t77=r_eq(t76,r_lit(";"));
V t78=rg_NativeReturn;
V t79=r_eq(t78,r_lit("void"));
V t80=r_si_ne(t77,t79);
t75=r_i(r_si_truth(t80));}
if(r_si_truth(t75)){
V t81=rf_Error(r_lit("return does not match native result type"));
}
V t82=rg_Token;
V t83=r_ne(t82,r_lit(";"));
if(r_si_truth(t83)){
V t84=rg_NativeReturn;
V t85=r_eq(t84,r_lit("u64"));
rg_WideLiteral=t85;
V t86=rf_Expr(r_i(1LL));
v_3=r_string(t86);
rg_WideLiteral=r_i(0LL);
}
V t87=rf_Expect(r_lit(";"));
V t88=rg_NativeReturn;
V t89=r_ne(t88,r_nil());
if(r_si_truth(t89)){
V t90=bi_cat(3,bi_str(r_lit("return ")),bi_str(v_3),bi_str(r_lit(";\n")));
V t91=bi_emit(t90);
}else{
V t92=bi_cat(3,bi_str(r_lit("return r_leave(")),bi_str(v_3),bi_str(r_lit(");\n")));
V t93=bi_emit(t92);
}
return r_leave(r_void());
}
V t94=rf_Accept(r_lit("if"));
if(r_truth(t94)){
V t95=rf_Expr(r_i(1LL));
v_3=r_string(t95);
V t96=rf_Truth(v_3);
V t97=bi_cat(3,bi_str(r_lit("if(")),bi_str(t96),bi_str(r_lit("){\n")));
V t98=bi_emit(t97);
V t99=rf_Block(r_i(1LL));
V t100=rf_Accept(r_lit("else"));
if(r_truth(t100)){
V t101=bi_emit(r_lit("}else{\n"));
V t102=rg_Token;
V t103=r_eq(t102,r_lit("if"));
if(r_si_truth(t103)){
V t104=rf_Statement();
}else{
V t105=rf_Block(r_i(1LL));
}
}
V t106=bi_emit(r_lit("}\n"));
return r_leave(r_void());
}
V t107=rf_Accept(r_lit("while"));
if(r_truth(t107)){
V t108=bi_emit(r_lit("for(;;){\n"));
V t109=rf_Expr(r_i(1LL));
v_3=r_string(t109);
V t110=rf_Truth(v_3);
V t111=bi_cat(3,bi_str(r_lit("if(!")),bi_str(t110),bi_str(r_lit(")break;\n")));
V t112=bi_emit(t111);
V t113=rf_Block(r_i(1LL));
V t114=bi_emit(r_lit("}\n"));
return r_leave(r_void());
}
V t115=rg_Token;
V t116=r_eq(t115,r_lit("Func"));
if(r_si_truth(t116)){
V t117=rf_Call();
V t118=rf_Expect(r_lit(";"));
return r_leave(r_void());
}
V t120=rf_Accept(r_lit("*"));
V v_119=r_int(t120);
V t121=rg_Offset;
v_5=t121;
V t122=rf_Identifier();
v_0=r_string(t122);
V t123=rg_Names;
V t124=rf_Resolve(t123,v_0,v_5);
v_2=r_string(t124);
V t125=rg_Types;
V t126=rf_Resolve(t125,v_0,v_5);
v_1=r_string(t126);
V t127=bi_byte(v_1,r_i(0LL));
V t128=r_si_eq(t127,r_i(33LL));
if(r_si_truth(t128)){
V t129=rf_ErrorAt(v_5,r_lit("cannot assign to a constant"));
}
if(r_si_truth(v_119)){
V t130=bi_slice(v_1,r_i(0LL),r_i(5LL));
V t131=r_ne(t130,r_lit("&mut "));
if(r_si_truth(t131)){
V t132=rf_ErrorAt(v_5,r_lit("assignment through a reference requires &mut"));
}
V t133=rf_RefType(v_1);
v_1=r_string(t133);
V t134=bi_cat(3,bi_str(r_lit("(*")),bi_str(v_2),bi_str(r_lit(")")));
v_2=r_string(t134);
}else{
V t135=rf_IsRef(v_1);
if(r_truth(t135)){
V t136=rf_ErrorAt(v_5,r_lit("a reference cannot be rebound"));
}
}
V t137=rf_Accept(r_lit("["));
if(r_truth(t137)){
V t139=rg_Arrays;
V t140=bi_lookup(t139,v_1);
V v_138=t140;
V t141=r_ne(v_1,r_lit("any"));
V t142=r_i(r_si_truth(t141));
if(t142.n){
V t143=r_ne(v_1,r_lit("buffer"));
t142=r_i(r_si_truth(t143));}
V t144=r_i(r_si_truth(t142));
if(t144.n){
V t145=r_eq(v_138,r_nil());
t144=r_i(r_si_truth(t145));}
if(r_si_truth(t144)){
V t146=rf_ErrorAt(v_5,r_lit("indexing requires an array or buffer"));
}
V t148=rf_Expr(r_i(1LL));
V v_147=r_string(t148);
V t149=rf_Expect(r_lit("]"));
V t150=rf_Expect(r_lit("="));
V t151=r_ne(v_138,r_nil());
V t152=r_i(r_si_truth(t151));
if(t152.n){
V t153=bi_lookup(v_138,r_lit("type"));
V t154=r_eq(t153,r_lit("u64"));
t152=r_i(r_si_truth(t154));}
if(r_si_truth(t152)){
V t155=rf_TypedValue(r_lit("u64"));
v_3=r_string(t155);
}else{
V t156=rf_Expr(r_i(1LL));
v_3=r_string(t156);
}
V t157=rf_Expect(r_lit(";"));
V t158=bi_cat(7,bi_str(r_lit("r_set(")),bi_str(v_2),bi_str(r_lit(",")),bi_str(v_147),bi_str(r_lit(",")),bi_str(v_3),bi_str(r_lit(");\n")));
V t159=bi_emit(t158);
return r_leave(r_void());
}
V t160=rf_Accept(r_lit("."));
if(r_truth(t160)){
V t161=rg_Offset;
v_5=t161;
V t163=rf_Identifier();
V v_162=r_string(t163);
V t165=rf_Member(v_1,v_162,v_5);
V v_164=r_int(t165);
V t166=rf_Expect(r_lit("="));
V t167=rg_Records;
V t168=bi_lookup(t167,v_1);
V t169=bi_cat(2,bi_str(r_lit(":")),bi_str(v_162));
V t170=bi_lookup(t168,t169);
V t171=rf_TypedValue(t170);
v_3=r_string(t171);
V t172=rf_Expect(r_lit(";"));
V t173=bi_cat(7,bi_str(r_lit("r_setfield(")),bi_str(v_2),bi_str(r_lit(",")),bi_str(v_164),bi_str(r_lit(",")),bi_str(v_3),bi_str(r_lit(");\n")));
V t174=bi_emit(t173);
return r_leave(r_void());
}
V t175=rf_Expect(r_lit("="));
V t176=rf_TypedValue(v_1);
v_3=r_string(t176);
V t177=rf_Expect(r_lit(";"));
V t178=bi_cat(4,bi_str(v_2),bi_str(r_lit("=")),bi_str(v_3),bi_str(r_lit(";\n")));
V t179=bi_emit(t178);
return r_leave(r_void());
}
static V rf_Scalar(V in_ty){
r_enter();
V v_ty=r_string(in_ty);
V t0=r_i(r_truth(r_isstring(v_ty))&&(r_truth(r_eq(r_string(v_ty),r_lit("int")))||r_truth(r_eq(r_string(v_ty),r_lit("string")))||r_truth(r_eq(r_string(v_ty),r_lit("any")))||r_truth(r_eq(r_string(v_ty),r_lit("bool")))||r_truth(r_eq(r_string(v_ty),r_lit("i8")))||r_truth(r_eq(r_string(v_ty),r_lit("i16")))||r_truth(r_eq(r_string(v_ty),r_lit("i32")))||r_truth(r_eq(r_string(v_ty),r_lit("i64")))||r_truth(r_eq(r_string(v_ty),r_lit("u8")))||r_truth(r_eq(r_string(v_ty),r_lit("u16")))||r_truth(r_eq(r_string(v_ty),r_lit("u32")))||r_truth(r_eq(r_string(v_ty),r_lit("u64")))||r_truth(r_eq(r_string(v_ty),r_lit("f32")))||r_truth(r_eq(r_string(v_ty),r_lit("f64")))));
return r_leave(t0);
return r_leave(r_void());
}
static V rf_TypeName(void){
r_enter();
V t1=rg_Offset;
V v_0=t1;
V v_2=r_nil();
V t3=rf_Accept(r_lit("&"));
if(r_truth(t3)){
V v_4=r_string(r_lit("&"));
V t5=rf_Accept(r_lit("mut"));
if(r_truth(t5)){
v_4=r_string(r_lit("&mut "));
}
V t6=rf_TypeName();
v_2=r_string(t6);
V t7=rf_IsRef(v_2);
if(r_truth(t7)){
V t8=rf_ErrorAt(v_0,r_lit("nested references are unsupported"));
}
V t9=bi_cat(2,bi_str(v_4),bi_str(v_2));
return r_leave(t9);
}
V t10=rf_Accept(r_lit("["));
if(r_truth(t10)){
V t12=rf_Identifier();
V v_11=r_string(t12);
V t13=rf_Scalar(v_11);
V t14=r_i(!r_truth(t13));
if(r_si_truth(t14)){
V t15=rf_ErrorAt(v_0,r_lit("expected a scalar array element type"));
}
V t16=rf_Expect(r_lit(";"));
V t18=rg_Token;
V t19=bi_int(t18);
V v_17=t19;
V t20=rg_Kind;
V t21=r_ne(t20,r_lit("number"));
V t22=r_i(r_si_truth(t21));
if(!t22.n){
V t23=r_eq(v_17,r_nil());
t22=r_i(r_si_truth(t23));}
V t24=r_i(r_si_truth(t22));
if(!t24.n){
V t25=r_si_gt(v_17,r_i(4294967295LL));
t24=r_i(r_si_truth(t25));}
if(r_si_truth(t24)){
V t26=rf_Error(r_lit("array length must be a nonnegative 32-bit integer literal"));
}
V t27=rf_Next();
V t28=rf_Expect(r_lit("]"));
V t29=bi_cat(5,bi_str(r_lit("[")),bi_str(v_11),bi_str(r_lit(";")),bi_str(v_17),bi_str(r_lit("]")));
v_2=r_string(t29);
V t30=rg_Arrays;
V t31=bi_lookup(t30,v_2);
V t32=r_eq(t31,r_nil());
if(r_si_truth(t32)){
V t34=bi_table();
V v_33=t34;
V t35=bi_put(v_33,r_lit("size"),v_17);
V t36=bi_put(v_33,r_lit("type"),v_11);
V t37=bi_cat(4,bi_str(r_lit("RA_")),bi_str(v_11),bi_str(r_lit(",")),bi_str(v_17));
V t38=bi_put(v_33,r_lit("args"),t37);
V t39=rg_Arrays;
V t40=bi_put(t39,v_2,v_33);
}
return r_leave(v_2);
}
V t41=rf_Identifier();
v_2=r_string(t41);
V t42=r_eq(v_2,r_lit("u32"));
if(r_si_truth(t42)){
V t43=rf_Accept(r_lit("string"));
if(r_truth(t43)){
return r_leave(r_lit("str32"));
}
V t44=rf_Accept(r_lit("int"));
if(r_truth(t44)){
return r_leave(r_lit("uint32"));
}
V t45=rf_Accept(r_lit("any"));
if(r_truth(t45)){
return r_leave(r_lit("any"));
}
}
V t46=rf_Scalar(v_2);
if(r_truth(t46)){
return r_leave(v_2);
}
V t47=rg_Pass;
V t48=r_si_eq(t47,r_i(2LL));
if(r_si_truth(t48)){
V t49=rg_Records;
V t50=bi_lookup(t49,v_2);
V t51=r_eq(t50,r_nil());
if(r_si_truth(t51)){
V t52=bi_cat(3,bi_str(r_lit("expected int, string, or another known type, found '")),bi_str(v_2),bi_str(r_lit("'")));
V t53=rf_ErrorAt(v_0,t52);
}
V t54=bi_cat(2,bi_str(r_lit("rt_")),bi_str(v_2));
V t55=rf_RequireImport(t54,v_0);
}
return r_leave(v_2);
return r_leave(r_void());
}
static V rf_IsRef(V in_ty){
r_enter();
V v_ty=r_string(in_ty);
V t0=bi_byte(v_ty,r_i(0LL));
V t1=r_si_eq(t0,r_i(38LL));
return r_leave(t1);
return r_leave(r_void());
}
static V rf_RefType(V in_ty){
r_enter();
V v_ty=r_string(in_ty);
V t0=bi_slice(v_ty,r_i(0LL),r_i(5LL));
V t1=r_eq(t0,r_lit("&mut "));
if(r_si_truth(t1)){
V t2=bi_len(v_ty);
V t3=bi_slice(v_ty,r_i(5LL),t2);
return r_leave(t3);
}
V t4=bi_len(v_ty);
V t5=bi_slice(v_ty,r_i(1LL),t4);
return r_leave(t5);
return r_leave(r_void());
}
static V rf_Borrow(V in_ty){
r_enter();
V v_ty=r_string(in_ty);
V t1=rg_Offset;
V v_0=t1;
V t3=bi_slice(v_ty,r_i(0LL),r_i(5LL));
V t4=r_eq(t3,r_lit("&mut "));
V v_2=t4;
V t6=rf_Accept(r_lit("&"));
V v_5=r_int(t6);
V t7=r_i(r_si_truth(v_5));
if(t7.n){
V t8=rf_Accept(r_lit("mut"));
V t9=r_ne(t8,v_2);
t7=r_i(r_si_truth(t9));}
if(r_si_truth(t7)){
V t10=rf_ErrorAt(v_0,r_lit("borrow mutability does not match reference type"));
}
V t12=rf_Identifier();
V v_11=r_string(t12);
V t14=rg_Names;
V t15=rf_Resolve(t14,v_11,v_0);
V v_13=r_string(t15);
V t17=rg_Types;
V t18=rf_Resolve(t17,v_11,v_0);
V v_16=r_string(t18);
V t19=r_i(!r_si_truth(v_5));
V t20=r_i(r_si_truth(t19));
if(t20.n){
V t21=r_eq(v_16,v_ty);
t20=r_i(r_si_truth(t21));}
if(r_si_truth(t20)){
return r_leave(v_13);
}
V t22=r_i(!r_si_truth(v_5));
V t23=r_i(r_si_truth(t22));
if(!t23.n){
V t24=rf_RefType(v_ty);
V t25=r_ne(v_16,t24);
t23=r_i(r_si_truth(t25));}
if(r_si_truth(t23)){
V t26=bi_cat(2,bi_str(r_lit("expected a borrow of type ")),bi_str(v_ty));
V t27=rf_ErrorAt(v_0,t26);
}
V t28=bi_cat(2,bi_str(r_lit("&")),bi_str(v_13));
return r_leave(t28);
return r_leave(r_void());
}
static V rf_Cast(V in_ty,V in_code){
r_enter();
V v_ty=r_string(in_ty);
V v_code=r_string(in_code);
V t0=r_eq(v_ty,r_lit("any"));
if(r_si_truth(t0)){
return r_leave(v_code);
}
V t1=bi_byte(v_ty,r_i(0LL));
V t2=r_si_eq(t1,r_i(91LL));
if(r_si_truth(t2)){
V t3=rg_Arrays;
V t4=bi_lookup(t3,v_ty);
V t5=bi_lookup(t4,r_lit("args"));
V t6=bi_cat(5,bi_str(r_lit("r_array_check(")),bi_str(v_code),bi_str(r_lit(",")),bi_str(t5),bi_str(r_lit(")")));
return r_leave(t6);
}
V t8=rg_Records;
V t9=bi_lookup(t8,v_ty);
V v_7=t9;
V t10=r_ne(v_7,r_nil());
if(r_si_truth(t10)){
V t11=bi_lookup(v_7,r_lit("#id"));
V t12=bi_cat(5,bi_str(r_lit("r_record_copy(")),bi_str(v_code),bi_str(r_lit(",")),bi_str(t11),bi_str(r_lit(")")));
return r_leave(t12);
}
V t13=bi_cat(5,bi_str(r_lit("r_")),bi_str(v_ty),bi_str(r_lit("(")),bi_str(v_code),bi_str(r_lit(")")));
return r_leave(t13);
return r_leave(r_void());
}
static V rf_Record(void){
r_enter();
V t1=rg_Offset;
V v_0=t1;
V t3=rf_Identifier();
V v_2=r_string(t3);
V v_4=r_nil();
V v_5=r_i(0LL);
V t6=rg_Pass;
V t7=r_si_eq(t6,r_i(1LL));
if(r_si_truth(t7)){
V t8=rf_Scalar(v_2);
V t9=r_i(r_truth(t8));
if(!t9.n){
V t10=r_eq(v_2,r_lit("buffer"));
t9=r_i(r_si_truth(t10));}
V t11=r_i(r_si_truth(t9));
if(!t11.n){
V t12=r_eq(v_2,r_lit("ptr"));
t11=r_i(r_si_truth(t12));}
V t13=r_i(r_si_truth(t11));
if(!t13.n){
V t14=rg_Records;
V t15=bi_lookup(t14,v_2);
V t16=r_ne(t15,r_nil());
t13=r_i(r_si_truth(t16));}
if(r_si_truth(t13)){
V t17=rf_ErrorAt(v_0,r_lit("duplicate struct or reserved type name"));
}
V t18=bi_table();
v_4=t18;
V t19=rg_Records;
V t20=bi_put(t19,v_2,v_4);
V t22=rg_Records;
V t23=bi_lookup(t22,r_lit("#next"));
V v_21=r_int(t23);
V t24=r_eq(v_21,r_nil());
if(r_si_truth(t24)){
v_21=r_i(1LL);
}
V t25=bi_put(v_4,r_lit("#id"),v_21);
V t26=rg_Records;
V t27=r_si_add(v_21,r_i(1LL));
V t28=bi_put(t26,r_lit("#next"),t27);
V t29=bi_cat(2,bi_str(r_lit("rt_")),bi_str(v_2));
V t30=rf_Definition(t29);
}
V t31=rf_Expect(r_lit("("));
V t32=rf_Expect(r_lit("{"));
for(;;){
V t33=rf_Accept(r_lit("var"));
if(!r_truth(t33))break;
V t35=rf_TypeName();
V v_34=r_string(t35);
V t36=rf_Scalar(v_34);
V t37=r_i(!r_truth(t36));
V t38=r_i(r_si_truth(t37));
if(t38.n){
V t39=r_ne(v_34,r_lit("uint32"));
t38=r_i(r_si_truth(t39));}
V t40=r_i(r_si_truth(t38));
if(t40.n){
V t41=r_ne(v_34,r_lit("str32"));
t40=r_i(r_si_truth(t41));}
if(r_si_truth(t40)){
V t42=rf_ErrorAt(v_0,r_lit("expected a scalar struct field"));
}
V v_43=r_i(1LL);
for(;;){
if(!r_si_truth(v_43))break;
V t44=rg_Offset;
v_0=t44;
V t46=rf_Identifier();
V v_45=r_string(t46);
V t47=rg_Pass;
V t48=r_si_eq(t47,r_i(1LL));
if(r_si_truth(t48)){
V t49=bi_lookup(v_4,v_45);
V t50=r_ne(t49,r_nil());
if(r_si_truth(t50)){
V t51=rf_ErrorAt(v_0,r_lit("duplicate struct field"));
}
V t52=bi_put(v_4,v_45,v_5);
V t53=bi_cat(2,bi_str(r_lit(":")),bi_str(v_45));
V t54=bi_put(v_4,t53,v_34);
V t55=r_si_add(v_5,r_i(1LL));
v_5=t55;
}
V t56=rf_Accept(r_lit(","));
v_43=r_int(t56);
}
V t57=rf_Expect(r_lit(";"));
}
V t58=rf_Expect(r_lit("}"));
V t59=rf_Expect(r_lit(")"));
V t60=rg_Pass;
V t61=r_si_eq(t60,r_i(1LL));
if(r_si_truth(t61)){
V t62=bi_put(v_4,r_lit("#size"),v_5);
}
return r_leave(r_void());
}
static V rf_Member(V in_ty,V in_field,V in_at){
r_enter();
V v_ty=r_string(in_ty);
V v_field=r_string(in_field);
V v_at=r_int(in_at);
V t1=rg_Records;
V t2=bi_lookup(t1,v_ty);
V t3=bi_lookup(t2,v_field);
V v_0=r_int(t3);
V t4=r_eq(v_0,r_nil());
if(r_si_truth(t4)){
V t5=bi_cat(5,bi_str(r_lit("unknown field '")),bi_str(v_ty),bi_str(r_lit(".")),bi_str(v_field),bi_str(r_lit("'")));
V t6=rf_ErrorAt(v_at,t5);
}
return r_leave(v_0);
return r_leave(r_void());
}
static V rf_NewRecord(V in_ty,V in_literal){
r_enter();
V v_ty=r_string(in_ty);
V v_literal=r_int(in_literal);
rg_NativeLeaf=r_i(0LL);
V t1=rg_Records;
V t2=bi_lookup(t1,v_ty);
V v_0=t2;
V t4=bi_lookup(v_0,r_lit("#id"));
V t5=bi_lookup(v_0,r_lit("#size"));
V t6=bi_cat(5,bi_str(r_lit("r_record(")),bi_str(t4),bi_str(r_lit(",")),bi_str(t5),bi_str(r_lit(")")));
V v_3=r_string(t6);
V t7=r_i(!r_si_truth(v_literal));
if(r_si_truth(t7)){
return r_leave(v_3);
}
V t8=rf_Temp(v_3);
v_3=r_string(t8);
V t10=bi_table();
V v_9=t10;
V t11=rf_Expect(r_lit("{"));
for(;;){
V t12=rg_Token;
V t13=r_ne(t12,r_lit("}"));
if(!r_si_truth(t13))break;
V t15=rg_Offset;
V v_14=t15;
V t17=rf_Identifier();
V v_16=r_string(t17);
V t19=rf_Member(v_ty,v_16,v_14);
V v_18=r_int(t19);
V t20=bi_lookup(v_9,v_16);
V t21=r_ne(t20,r_nil());
if(r_si_truth(t21)){
V t22=rf_ErrorAt(v_14,r_lit("duplicate initializer field"));
}
V t23=bi_put(v_9,v_16,r_i(1LL));
V t24=rf_Expect(r_lit(":"));
V t26=bi_cat(2,bi_str(r_lit(":")),bi_str(v_16));
V t27=bi_lookup(v_0,t26);
V t28=rf_TypedValue(t27);
V v_25=r_string(t28);
V t29=bi_cat(7,bi_str(r_lit("r_setfield(")),bi_str(v_3),bi_str(r_lit(",")),bi_str(v_18),bi_str(r_lit(",")),bi_str(v_25),bi_str(r_lit(");\n")));
V t30=bi_emit(t29);
V t31=rf_Accept(r_lit(","));
V t32=r_i(!r_truth(t31));
if(r_si_truth(t32)){
V t33=rf_Expect(r_lit("}"));
return r_leave(v_3);
}
}
V t34=rf_Next();
return r_leave(v_3);
return r_leave(r_void());
}
static V rf_TypedValue(V in_ty){
r_enter();
V v_ty=r_string(in_ty);
V t1=rg_Arrays;
V t2=bi_lookup(t1,v_ty);
V v_0=t2;
V t3=r_ne(v_0,r_nil());
V t4=r_i(r_si_truth(t3));
if(t4.n){
V t5=rf_Accept(r_lit("["));
t4=r_i(r_truth(t5));}
if(r_si_truth(t4)){
V v_6=r_i(0LL);
V t8=bi_lookup(v_0,r_lit("args"));
V v_7=r_string(t8);
for(;;){
V t9=rg_Token;
V t10=r_ne(t9,r_lit("]"));
if(!r_si_truth(t10))break;
V t12=bi_lookup(v_0,r_lit("type"));
V t13=rf_TypedValue(t12);
V v_11=r_string(t13);
V t14=bi_cat(3,bi_str(v_7),bi_str(r_lit(",")),bi_str(v_11));
v_7=r_string(t14);
V t15=r_si_add(v_6,r_i(1LL));
v_6=t15;
V t16=rg_Token;
V t17=r_ne(t16,r_lit("]"));
if(r_si_truth(t17)){
V t18=rf_Expect(r_lit(","));
}
}
V t19=bi_lookup(v_0,r_lit("size"));
V t20=r_ne(v_6,t19);
if(r_si_truth(t20)){
V t21=rf_Error(r_lit("array literal length does not match its type"));
}
V t22=rf_Next();
V t23=bi_cat(3,bi_str(r_lit("r_array_init(")),bi_str(v_7),bi_str(r_lit(")")));
return r_leave(t23);
}
V t25=rg_WideLiteral;
V v_24=t25;
V t26=r_eq(v_ty,r_lit("u64"));
rg_WideLiteral=t26;
V t28=rf_Expr(r_i(1LL));
V v_27=r_string(t28);
rg_WideLiteral=v_24;
V t29=rg_KnownInt;
V t30=r_i(r_si_truth(t29));
if(t30.n){
V t31=r_eq(v_ty,r_lit("int"));
V t32=r_i(r_si_truth(t31));
if(!t32.n){
V t33=r_eq(v_ty,r_lit("i64"));
t32=r_i(r_si_truth(t33));}
t30=r_i(r_si_truth(t32));}
if(r_si_truth(t30)){
return r_leave(v_27);
}
V t34=rf_Cast(v_ty,v_27);
return r_leave(t34);
return r_leave(r_void());
}
/* END GENERATED RYPE SEED */
#endif
