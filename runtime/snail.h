// Snail runtime prelude. snailc pastes this file into every C program it generates, after the
// headers named by `extern include`. It defines Snail's primitive and string types and the
// built-ins that need the C library, the operating system or clang extensions: bit operations,
// vector types, printing and panics, parsing, timing, aligned and large-page memory, and threads.
//
// It is C because it is the base layer the generated C is written against, and because its
// platform and CPU-feature selection (_WIN32, __BMI2__) happens when clang compiles the emitted
// file: a universal build compiles that one file once per CPU variant.
//
// Every definition is static, so each translation unit keeps a private copy and clang drops
// whatever the program does not call. A split build includes this file in every translation
// unit; the three globals it must share are described at sn_argc.

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#ifdef _WIN32
#include <malloc.h>
#include <io.h>
#include <fcntl.h>
#else
#include <time.h>
#include <unistd.h>
#endif

typedef int8_t i8;
typedef int16_t i16;
typedef int32_t i32;
typedef int64_t i64;
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef float f32;
typedef double f64;

// A byte string: pointer and length, not necessarily zero-terminated.
typedef struct { u8 *ptr; i64 len; } str;

// SN_INLINE forces inlining even in unoptimized builds, so these few-instruction helpers never
// become calls.
#define SN_INLINE static inline __attribute__((always_inline))

// SN_BIG_ARGS marks a function that takes a struct of more than 16 bytes by value. The System V
// ABI passes such an argument in memory, and clang 23.1 at -O2 turns a call of the function to
// itself in the last position into a loop that writes the next call's argument over the current
// one before it has read all of it: `return total(*node.next) + node.value` added the wrong
// value, and once the function was inlined the write went into the caller's own variable. Without
// tail calls in the function there is no such loop. Windows passes a pointer to a copy the caller
// makes, which clang leaves alone.
#if defined(__clang__) && !defined(_WIN32)
#define SN_BIG_ARGS __attribute__((disable_tail_calls))
#else
#define SN_BIG_ARGS
#endif

// --check address (ASan) sees only the memory a program asked for as its own, so a runtime that
// hands out more, such as the padding of sn_alloc, poisons the rest: a read or write there stops
// the program as one past the end of the block does. Without ASan this is nothing.
#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define SN_ASAN 1
#endif
#endif
#ifdef SN_ASAN
void __asan_poison_memory_region(void const volatile *addr, size_t size);
#define sn_poison(p, n) __asan_poison_memory_region((p), (n))
#else
#define sn_poison(p, n) ((void)0)
#endif

// Makes a `str` from a string literal, without its terminating zero. The length comes from
// `sizeof`, so `lit` must be an array, not a pointer.
#define sn_str(lit) ((str){ (u8 *)(lit), (i64)sizeof(lit) - 1 })

// `cpu_variant()`: the CPU variant a universal build compiled this copy for ("v4icl" through
// "v2"), which the driver passes with -DSN_VARIANT. It is empty in any other build.
#ifndef SN_VARIANT
#define SN_VARIANT ""
#endif

// Returns the date the C was compiled, for `build_date()`, in ISO 8601 form ("2026-10-29"). It is
// converted from `__DATE__` ("Oct 29 2026", day padded with a space) on first use, into a static
// buffer.
static __attribute__((unused)) str sn_build_date(void)
{
    static char iso[11];
    if (!iso[0])
    {
        const char *d = __DATE__;
        const char *months = "JanFebMarAprMayJunJulAugSepOctNovDec";
        int month = 0;
        for (int i = 0; i < 12; i++)
            if (d[0] == months[3 * i] && d[1] == months[3 * i + 1] && d[2] == months[3 * i + 2])
                month = i + 1;
        int day = (d[4] == ' ' ? 0 : d[4] - '0') * 10 + (d[5] - '0');
        snprintf(iso, sizeof iso, "%.4s-%02d-%02d", d + 7, month, day);
    }
    return (str){ (u8 *)iso, 10 };
}

// Storage class of embed() data. A universal build links one object per CPU variant, so there the
// bytes get external linkage and the linker keeps a single copy for all of them: selectany on
// Windows; weak elsewhere, where the driver also compiles with -fdata-sections and links with
// --gc-sections so the other copies' bytes are dropped.
#ifndef SN_UNIVERSAL
#define SN_EMBEDDED static
#elif defined(_WIN32)
#define SN_EMBEDDED __declspec(selectany)
#else
#define SN_EMBEDDED __attribute__((weak))
#endif

// ---- Bits --------------------------------------------------------------------------------------

// __builtin_ctzg and __builtin_clzg take a result for zero input, so sn_ctz(0) and sn_clz(0) are
// 64 instead of undefined.
SN_INLINE int sn_ctz(u64 x) { return (int)__builtin_ctzg(x, 64); }
SN_INLINE int sn_clz(u64 x) { return (int)__builtin_clzg(x, 64); }
SN_INLINE int sn_popcount(u64 x) { return (int)__builtin_popcountll(x); }

// Returns true if more than one bit of `x` is set.
SN_INLINE bool sn_many(u64 x) { return (x & (x - 1)) != 0; }

// Clears the lowest set bit of `*p` and yields its index. The macros below are statement
// expressions so that each argument is evaluated once.
#define sn_pop(p) ({ __typeof__(*(p)) *sn_p_ = (p); int sn_s_ = sn_ctz(*sn_p_); *sn_p_ &= *sn_p_ - 1; sn_s_; })
#define sn_min(a, b) ({ __auto_type sn_a_ = (a); __auto_type sn_b_ = (b); sn_a_ < sn_b_ ? sn_a_ : sn_b_; })
#define sn_max(a, b) ({ __auto_type sn_a_ = (a); __auto_type sn_b_ = (b); sn_a_ > sn_b_ ? sn_a_ : sn_b_; })
#define sn_abs(a) ({ __auto_type sn_a_ = (a); sn_a_ < 0 ? -sn_a_ : sn_a_; })

// pext and pdep use the BMI2 instructions when the target has them, and otherwise a loop with one
// iteration per set bit of mask that gives identical results. SN_HAS_PEXT (has_pext()) tells a
// program which it gets, so it can choose another algorithm when PEXT is emulated (for example
// in the universal build's v3m variant, compiled with -mno-bmi2). The loops are not forced
// inline.
#if defined(__BMI2__)
#define SN_HAS_PEXT 1
SN_INLINE u64 sn_pext(u64 x, u64 mask) { return __builtin_ia32_pext_di(x, mask); }
SN_INLINE u64 sn_pdep(u64 x, u64 mask) { return __builtin_ia32_pdep_di(x, mask); }
#else
#define SN_HAS_PEXT 0

// mask & (0 - mask) isolates the lowest remaining bit of mask; mask &= mask - 1 clears it.
static u64 sn_pext(u64 x, u64 mask)
{
    u64 result = 0;
    for (u64 bit = 1; mask; bit <<= 1, mask &= mask - 1)
        if (x & mask & (0 - mask)) result |= bit;
    return result;
}

static u64 sn_pdep(u64 x, u64 mask)
{
    u64 result = 0;
    for (u64 bit = 1; mask; bit <<= 1, mask &= mask - 1)
        if (x & bit) result |= mask & (0 - mask);
    return result;
}
#endif

// ---- SIMD --------------------------------------------------------------------------------------

// SN_VECTOR(T, N, NAME) declares the Snail vector type NAME as a clang vector of N lanes of T, so
// the same source compiles to SSE, AVX2, AVX-512 or NEON. It also declares a bool mask type,
// unaligned loads and stores through memcpy (no alignment or aliasing requirement), and
// sn_vmask_NAME, which sets bit i when lane i is nonzero. A bool vector stores one bit per lane,
// padded to whole bytes, so the result is masked to its low N bits; (N) & 63 keeps the shift count
// in range for N == 64, the one case that needs no mask.
#define SN_VECTOR(T, N, NAME) \
    typedef T NAME __attribute__((ext_vector_type(N))); \
    typedef bool NAME##_sn_mask __attribute__((ext_vector_type(N))); \
    SN_INLINE NAME sn_load_##NAME(const void *p) { NAME v; __builtin_memcpy(&v, p, sizeof v); return v; } \
    SN_INLINE void sn_store_##NAME(void *p, NAME v) { __builtin_memcpy(p, &v, sizeof v); } \
    SN_INLINE NAME sn_load_aligned_##NAME(const void *p) { return *(const NAME *)__builtin_assume_aligned(p, sizeof(NAME)); } \
    SN_INLINE void sn_store_aligned_##NAME(void *p, NAME v) { *(NAME *)__builtin_assume_aligned(p, sizeof(NAME)) = v; } \
    SN_INLINE u64 sn_vmask_##NAME(NAME v) \
    { \
        NAME##_sn_mask m = __builtin_convertvector(v != 0, NAME##_sn_mask); \
        u64 bits = 0; \
        __builtin_memcpy(&bits, &m, (N + 7) / 8); \
        return (N) == 64 ? bits : bits & ((1ULL << ((N) & 63)) - 1); \
    }

// ---- Output and failure ------------------------------------------------------------------------

// Flushes stdout, for `flush()` and when main returns.
static void sn_flush(void) { fflush(stdout); }

// Adds `count` bytes at `bytes` to the text in `out`, which holds `used` bytes of the `room` it
// has, and returns how many it holds then. Bytes past the room are counted and not written, as
// `snprintf` counts them. It is not inlined: clang writes the copy out at every call, which put
// 2 KB of code in every program. An empty text may have no address, as that of an empty list has
// none, and `memcpy` takes none even for no bytes.
static __attribute__((noinline)) size_t sn_format_put(char *out, size_t room, size_t used, const void *bytes, size_t count)
{
    if (used < room && count > 0) memcpy(out + used, bytes, count < room - used ? count : room - used);
    return used + count;
}

// Adds `count` spaces to the text in `out`, as `sn_format_put` adds bytes.
static __attribute__((noinline)) size_t sn_format_pad(char *out, size_t room, size_t used, size_t count)
{
    if (used < room) memset(out + used, ' ', count < room - used ? count : room - used);
    return used + count;
}

// Formats as `vsnprintf` does, with its result and its zero byte after what fits, except that
// "%.*s" writes every byte of the text it is given. A `str` is a pointer and a length and may hold
// zero bytes, where printf's %s stops at the first, so "{text}" would lose the rest. Interpolated
// text, `print`, `write` and `format` all format through this. It takes the conversions the
// compiler writes (compiler/src/emit/printing.snail): flags, a width and a precision in digits,
// then s (also as .*s), c, d, i, u, x or X with l, ll or z, f, e, g or p. Text and 64-bit integers
// are written here, and any other number by `snprintf` with its own conversion. A conversion that
// is none of these ends the text where it stands.
static int sn_vformat(char *out, size_t room, const char *format, va_list args)
{
    size_t used = 0;
    const char *rest = format;
    for (;;)
    {
        const char *percent = strchr(rest, '%');
        used = sn_format_put(out, room, used, rest, percent ? (size_t)(percent - rest) : strlen(rest));
        if (!percent) break;
        const char *at = percent + 1;
        if (*at == '%')
        {
            used = sn_format_put(out, room, used, "%", 1);
            rest = at + 1;
            continue;
        }
        bool left = false, zeros = false, other_flags = false;
        for (; *at == '-' || *at == '+' || *at == ' ' || *at == '0' || *at == '#'; at++)
        {
            if (*at == '-') left = true;
            else if (*at == '0') zeros = true;
            else other_flags = true;
        }
        size_t width = 0;
        for (; *at >= '0' && *at <= '9'; at++) width = width * 10 + (size_t)(*at - '0');
        bool has_precision = false, given_length = false;
        size_t precision = 0;
        if (*at == '.')
        {
            has_precision = true;
            at++;
            if (*at == '*')
            {
                given_length = true;
                at++;
            }
            else
                for (; *at >= '0' && *at <= '9'; at++) precision = precision * 10 + (size_t)(*at - '0');
        }
        int longs = 0;
        bool size_wide = false;
        for (; *at == 'l' || *at == 'z'; at++)
        {
            if (*at == 'l') longs++;
            else size_wide = true;
        }
        char kind = *at;
        if (kind == 's')
        {
            const char *text;
            size_t count;
            if (given_length)
            {
                int length = va_arg(args, int);
                text = va_arg(args, const char *);
                count = length > 0 ? (size_t)length : 0;
            }
            else
            {
                text = va_arg(args, const char *);
                if (!text) text = "(null)";
                count = strlen(text);
                if (has_precision && precision < count) count = precision;
            }
            size_t pad = width > count ? width - count : 0;
            if (!left) used = sn_format_pad(out, room, used, pad);
            used = sn_format_put(out, room, used, text, count);
            if (left) used = sn_format_pad(out, room, used, pad);
            rest = at + 1;
            continue;
        }
        // A 64-bit integer, which is how the compiler passes every integer, is written here: most
        // of what a program formats is integers, and a `snprintf` call for each costs more than
        // its digits do. A sign flag or a precision leaves it to `snprintf` below.
        if (longs >= 2 && !has_precision && !other_flags && (kind == 'd' || kind == 'u' || kind == 'x' || kind == 'X'))
        {
            unsigned long long magnitude;
            bool negative = false;
            if (kind == 'd')
            {
                long long value = va_arg(args, long long);
                negative = value < 0;
                magnitude = negative ? 0ULL - (unsigned long long)value : (unsigned long long)value;
            }
            else
                magnitude = va_arg(args, unsigned long long);
            char digits[24];
            size_t count = 0;
            if (kind == 'd' || kind == 'u')
                do
                {
                    digits[sizeof digits - ++count] = (char)('0' + magnitude % 10);
                    magnitude /= 10;
                } while (magnitude);
            else
            {
                const char *set = kind == 'x' ? "0123456789abcdef" : "0123456789ABCDEF";
                do
                {
                    digits[sizeof digits - ++count] = set[magnitude & 15];
                    magnitude >>= 4;
                } while (magnitude);
            }
            size_t body = count + (negative ? 1 : 0);
            size_t pad = width > body ? width - body : 0;
            // Zeros go between the sign and the digits; spaces before the sign, or after the digits.
            if (!left && !zeros) used = sn_format_pad(out, room, used, pad);
            if (negative) used = sn_format_put(out, room, used, "-", 1);
            if (!left && zeros)
                for (; pad > 0; pad--) used = sn_format_put(out, room, used, "0", 1);
            used = sn_format_put(out, room, used, digits + sizeof digits - count, count);
            if (left) used = sn_format_pad(out, room, used, pad);
            rest = at + 1;
            continue;
        }
        // Any other number: its own conversion, copied out, formats it where the text stands.
        char one[40];
        size_t length = (size_t)(at + 1 - percent);
        if (!kind || given_length || length >= sizeof one) break;
        memcpy(one, percent, length);
        one[length] = 0;
        char *place = used < room ? out + used : NULL;
        size_t space = used < room ? room - used : 0;
        int wrote;
        if (kind == 'd' || kind == 'i' || kind == 'u' || kind == 'x' || kind == 'X')
        {
            if (longs >= 2) wrote = snprintf(place, space, one, va_arg(args, long long));
            else if (longs == 1) wrote = snprintf(place, space, one, va_arg(args, long));
            else if (size_wide) wrote = snprintf(place, space, one, va_arg(args, size_t));
            else wrote = snprintf(place, space, one, va_arg(args, int));
        }
        else if (kind == 'c') wrote = snprintf(place, space, one, va_arg(args, int));
        else if (kind == 'f' || kind == 'e' || kind == 'g') wrote = snprintf(place, space, one, va_arg(args, double));
        else if (kind == 'p') wrote = snprintf(place, space, one, va_arg(args, void *));
        else break;
        if (wrote < 0) return wrote;
        used += (size_t)wrote;
        rest = at + 1;
    }
    if (room > 0) out[used < room ? used : room - 1] = 0;
    return (int)used;
}

// Formats into the `room` bytes at `out` as `snprintf` does, through `sn_vformat`, for `format()`.
__attribute__((format(printf, 3, 4))) static int sn_format(char *out, size_t room, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    int count = sn_vformat(out, room, format, args);
    va_end(args);
    return count;
}

// Prints formatted text, for `print()` and `write()`. Every call ends with a flush, so output is
// never left waiting in the buffer. Because stdout is fully buffered (see `sn_start`), a call that
// fits the buffer reaches the OS as one write. The text is formatted first, on the stack if it is
// short, and written by its length, so a zero byte in it is written like any other. The format
// attribute lets clang check each generated format string against its arguments.
__attribute__((format(printf, 1, 2))) static void sn_print(const char *format, ...)
{
    char stack_text[1024];
    va_list args;
    va_start(args, format);
    int count = sn_vformat(stack_text, sizeof stack_text, format, args);
    va_end(args);
    if (count >= 0 && (size_t)count < sizeof stack_text)
        fwrite(stack_text, 1, (size_t)count, stdout);
    else if (count >= 0)
    {
        char *heap_text = (char *)malloc((size_t)count + 1);
        if (heap_text)
        {
            va_start(args, format);
            sn_vformat(heap_text, (size_t)count + 1, format, args);
            va_end(args);
            fwrite(heap_text, 1, (size_t)count, stdout);
            free(heap_text);
        }
    }
    fflush(stdout);
}

// @on_panic: the function a program names to run its last words when it panics or crashes, such as
// saving the game, before it ends. The compiler defines SN_ON_PANIC and sn_on_panic, which calls the
// function (compiler/src/emit/panic_hook.snail). It runs once: a panic or a crash inside it, or in
// another thread meanwhile, ends the program without running it again.
#ifdef SN_ON_PANIC
void sn_on_panic(void);
#endif
static void sn_on_panic_run(void)
{
#ifdef SN_ON_PANIC
    static int started;
    if (__atomic_exchange_n(&started, 1, __ATOMIC_SEQ_CST)) return;
    sn_on_panic();
    fflush(stdout);
#endif
}

// A panic in a running hot build goes back to main's frame loop, where the program waits for the
// code to be fixed, instead of ending (runtime/snail_hot.c). sn_hot_panicked returns when it
// cannot, and the program then ends as any other does. Any other build runs @on_panic first.
#ifdef SN_HOT
void sn_hot_panicked(void);
#define SN_PANICKED() sn_hot_panicked()
#else
#define SN_PANICKED() sn_on_panic_run()
#endif

// sn_exit and sn_panic flush stdout first, so output printed before a panic precedes its message
// on stderr. noreturn and cold keep the failure path out of the caller's hot code.
__attribute__((noreturn, cold)) static void sn_exit(int code)
{
    fflush(stdout);
    exit(code);
}

__attribute__((noreturn, cold)) static void sn_panic(str message)
{
    fflush(stdout);
    fprintf(stderr, "panic: %.*s\n", (int)message.len, (const char *)message.ptr);
    SN_PANICKED();
    exit(1);
}

// Panics with `message`, for `panic(message)`. `where` is the Snail place of the call,
// "file:line:col", so the report names it.
__attribute__((noreturn, cold)) static void sn_panic_at(str where, str message)
{
    fflush(stdout);
    fprintf(stderr, "panic: %.*s: %.*s\n", (int)where.len, (const char *)where.ptr, (int)message.len,
        (const char *)message.ptr);
    SN_PANICKED();
    exit(1);
}

// Panics for a failed `assert(cond)`. `where` is the "file:line: assertion failed" message. The
// failure call is cold and out of line, and `sn_assert` marks the condition unlikely.
__attribute__((cold)) static void sn_assert_failed(str where)
{
    sn_panic(where);
}

#define sn_assert(cond, where) do { if (__builtin_expect(!(cond), 0)) sn_assert_failed(where); } while (0)

// Panics for a failed assert of a comparison. `where` is its place, and the format and values show
// what was compared, as "4 == 5". The text goes through `sn_panic` like any other panic, cut at
// 4 KB.
__attribute__((noreturn, cold, format(printf, 2, 3))) static void sn_assert_failed_values(str where, const char *format, ...)
{
    static char text[4096];
    int n = snprintf(text, sizeof text, "%.*s: assertion failed: ", (int)where.len, (const char *)where.ptr);
    if (n > 0 && n < (int)sizeof text)
    {
        va_list args;
        va_start(args, format);
        sn_vformat(text + n, sizeof text - (size_t)n, format, args);
        va_end(args);
    }
    sn_panic((str){ (u8 *)text, (i64)strlen(text) });
}

// Panics for an index out of range. Never returns. Its `i64` result type gives both arms of
// `sn_check`'s conditional the same type.
static i64 sn_check_failed(i64 index, i64 length)
{
    fflush(stdout);
    fprintf(stderr, "panic: index %lld out of range 0..%lld\n", (long long)index, (long long)length);
    SN_PANICKED();
    exit(1);
}

// Checks that `i` is an index below `n`, and yields `i`. Debug builds apply it to array, slice and
// list indices, and `list.remove` uses it in every build. It evaluates `i` and `n` once, so it can
// stand in for the index expression. One unsigned comparison rejects both negative and too-large
// indices. Debug builds redefine it to report the Snail line (`DebugCheck` in
// compiler/src/emit/emitter.snail).
#define sn_check(i, n) ({ i64 sn_i_ = (i64)(i); i64 sn_n_ = (i64)(n); (u64)sn_i_ < (u64)sn_n_ ? sn_i_ : sn_check_failed(sn_i_, sn_n_); })

// ---- Strings -----------------------------------------------------------------------------------

// Returns true if `a` and `b` hold the same bytes. An empty `str` may have a null pointer, as a
// zeroed list read as text does. `memcmp`'s arguments must not be null even for no bytes, so an
// empty one is never passed to it.
static bool sn_str_eq(str a, str b)
{
    return a.len == b.len && (a.len == 0 || memcmp(a.ptr, b.ptr, (size_t)a.len) == 0);
}

// Compares two `str` by bytes, as `memcmp` does. Returns below 0 if `a` comes first, where a `str`
// that begins the other comes first.
static int sn_str_cmp(str a, str b)
{
    size_t n = (size_t)(a.len < b.len ? a.len : b.len);
    int c = n ? memcmp(a.ptr, b.ptr, n) : 0;
    return c != 0 ? c : a.len < b.len ? -1 : a.len > b.len;
}

// Returns the shortest text that reads back as `d`, as Python writes a float: 0.1, 3.5, 100.0,
// 1e-05, nan, inf. `single` reads it back as an `f32`, which needs at most 9 digits. A double
// needs at most 17. Any decimal of at most 15 digits (6 for an `f32`) that reads back equals the
// value rounded to that many, and %g drops trailing zeros, so the first precision tried that reads
// back is the shortest.
//
// Most values printed have few digits, and those take a path ten times as fast that gives the same
// text: a value between 1e-4 and 1e15 (1e6 for an f32), which %g writes without an exponent, that
// is k / 10^p for an integer k of at most 15 digits (6) and the fewest decimals p that read back.
// k and 10^p are exact doubles, so their quotient rounds as strtod rounds the decimal, and that
// decimal is the value rounded to 15 (6) digits, which %g writes.
static const double sn_pow10[23] = { 1e0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9, 1e10, 1e11, 1e12, 1e13,
    1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22 };

static const char *sn_float_text(char *buf, double d, int single)
{
    if (d != d) return "nan";
    if (d == 1.0 / 0.0) return "inf";
    if (d == -1.0 / 0.0) return "-inf";
    double a = d < 0 ? -d : d;
    if (a >= 1e-4 && a < (single ? 1e6 : 1e15))
    {
        double limit = sn_pow10[single ? 6 : 15];
        for (int p = 0; p <= 22; p++)
        {
            double scaled = a * sn_pow10[p];
            if (scaled >= limit) break;
            double k = __builtin_rint(scaled);
            if (k == 0 || k >= limit) continue;
            double back = k / sn_pow10[p];
            if (single ? (float)back != (float)a : back != a) continue;
            char digits[24];
            int n = 0;
            unsigned long long v = (unsigned long long)k;
            do { digits[n++] = (char)('0' + v % 10); v /= 10; } while (v);
            char *o = buf;
            if (d < 0) *o++ = '-';
            if (n <= p)
            {
                *o++ = '0';
                *o++ = '.';
                for (int z = 0; z < p - n; z++) *o++ = '0';
                while (n) *o++ = digits[--n];
            }
            else
            {
                while (n > p) *o++ = digits[--n];
                *o++ = '.';
                if (p == 0) *o++ = '0';
                while (n) *o++ = digits[--n];
            }
            *o = 0;
            return buf;
        }
    }
    for (int p = single ? 6 : 15; p <= (single ? 9 : 17); p++)
    {
        snprintf(buf, 32, "%.*g", p, d);
        double back = strtod(buf, 0);
        if (single ? (float)back == (float)d : back == d) break;
    }
    if (!strpbrk(buf, ".e")) strcat(buf, ".0");
    return buf;
}

// Returns bytes `lo` to `hi` of `s`, excluding `hi`. It is not bounds-checked.
SN_INLINE str sn_str_slice(str s, i64 lo, i64 hi) { return (str){ s.ptr + lo, hi - lo }; }

// ---- split: the piece bounds a `for piece in text.split(...)` loop finds as it runs -------------
// A loop holds the start and end of the current piece and asks for the next pair, so the pieces
// are views into the text and nothing is allocated.

// Returns the end of the piece that starts at `from`: the index of the next `sep` at or after
// `from`, or `s.len`. A one-byte separator is found with `memchr`. `sep` is not empty, since the
// loop checks it first.
SN_INLINE i64 sn_split_end(str s, str sep, i64 from)
{
    if (from >= s.len) return s.len;
    if (sep.len == 1)
    {
        const u8 *hit = (const u8 *)memchr(s.ptr + from, sep.ptr[0], (size_t)(s.len - from));
        return hit ? (i64)(hit - s.ptr) : s.len;
    }
    for (i64 i = from; i + sep.len <= s.len; i++)
        if (s.ptr[i] == sep.ptr[0] && memcmp(s.ptr + i, sep.ptr, (size_t)sep.len) == 0) return i;
    return s.len;
}

// Returns the start of the piece that ends at `to`, for a reversed split at a one-byte separator.
// It is one past the last `sep` before `to`, or 0.
SN_INLINE i64 sn_split_start(str s, u8 sep, i64 to)
{
    for (i64 i = to - 1; i >= 0; i--)
        if (s.ptr[i] == sep) return i + 1;
    return 0;
}

// Returns the number of pieces that a split at a one-byte separator gives: one more than the
// separators.
SN_INLINE i64 sn_split_count(str s, u8 sep)
{
    i64 n = 1;
    for (i64 i = 0; i < s.len; i++) n += s.ptr[i] == sep;
    return n;
}

// `split()` with no separator: runs of spaces, tabs, line breaks, vertical tabs and form feeds
// separate the pieces, and no piece is empty.
SN_INLINE bool sn_is_space(u8 c) { return c == ' ' || (c >= '\t' && c <= '\r'); }

// These return the first index at or after `i` that is not whitespace, and the first that is.
SN_INLINE i64 sn_space_end(str s, i64 i) { while (i < s.len && sn_is_space(s.ptr[i])) i++; return i; }
SN_INLINE i64 sn_word_end(str s, i64 i) { while (i < s.len && !sn_is_space(s.ptr[i])) i++; return i; }

// These return the start of the run of whitespace, or of a word, that ends at `i`.
SN_INLINE i64 sn_space_start(str s, i64 i) { while (i > 0 && sn_is_space(s.ptr[i - 1])) i--; return i; }
SN_INLINE i64 sn_word_start(str s, i64 i) { while (i > 0 && !sn_is_space(s.ptr[i - 1])) i--; return i; }

// Returns the number of words that `split()` gives.
SN_INLINE i64 sn_word_count(str s)
{
    i64 n = 0;
    for (i64 i = sn_space_end(s, 0); i < s.len; i = sn_space_end(s, sn_word_end(s, i))) n++;
    return n;
}

// ---- in: a byte among bytes, and a piece of text in a str (compiler/src/emit/membership) --------

// Returns true if byte `c` is among the `n` bytes at `p`, for `c in text` and `c in bytes`.
// `memchr` compares many bytes at a time.
SN_INLINE bool sn_has_byte(const void *p, i64 n, u8 c)
{
    return n > 0 && memchr(p, c, (size_t)n) != NULL;
}

// Returns true if `piece` occurs in `s`, for `piece in s`. An empty piece occurs in every `str`.
// Each place where `memchr` finds the piece's first byte is compared in full.
SN_INLINE bool sn_str_has(str s, str piece)
{
    if (piece.len == 0) return true;
    if (piece.len > s.len) return false;
    const u8 *at = s.ptr, *last = s.ptr + (s.len - piece.len);
    while (at <= last)
    {
        const u8 *hit = (const u8 *)memchr(at, piece.ptr[0], (size_t)(last - at + 1));
        if (!hit) return false;
        if (memcmp(hit, piece.ptr, (size_t)piece.len) == 0) return true;
        at = hit + 1;
    }
    return false;
}

// Parses an optionally signed decimal integer after leading spaces and tabs. Parsing stops at the
// first non-digit, and no digits gives 0. Overflow is not detected.
static i64 sn_parse_int(str s)
{
    i64 i = 0, value = 0;
    bool negative = false;
    while (i < s.len && (s.ptr[i] == ' ' || s.ptr[i] == '\t')) i++;
    if (i < s.len && (s.ptr[i] == '-' || s.ptr[i] == '+')) negative = s.ptr[i++] == '-';
    while (i < s.len && s.ptr[i] >= '0' && s.ptr[i] <= '9') value = value * 10 + (s.ptr[i++] - '0');
    return negative ? -value : value;
}

// Parses a decimal number such as -1.5, 2e3 or .25 after leading white space. Returns 0 if there
// is none. `strtod` needs a zero-terminated string, so the number's text is copied: the leading
// white space and the bytes after it up to the next white space or control byte, on the stack
// unless that is long. A number of any length is read whole, and no more of `s` is copied than
// the number can take.
static f64 sn_parse_float(str s)
{
    i64 n = 0;
    while (n < s.len && (s.ptr[n] == ' ' || (s.ptr[n] >= '\t' && s.ptr[n] <= '\r'))) n++;
    while (n < s.len && s.ptr[n] > ' ') n++;
    char buffer[64];
    char *text = n < (i64)sizeof buffer ? buffer : (char *)malloc((size_t)n + 1);
    if (!text) return 0;
    if (n > 0) memcpy(text, s.ptr, (size_t)n);
    text[n] = 0;
    f64 value = strtod(text, NULL);
    if (text != buffer) free(text);
    return value;
}

// Reads one line of stdin into `*line` for `read_line()`, without its "\n" or "\r\n". The line
// lives in a buffer shared by every call, so it is valid only until the next call, and the
// function is not thread-safe. Returns false at end of input if nothing was read. A last line
// without a line break is still returned.
static bool sn_read_line_into(str *line)
{
    static char *buffer;
    static size_t capacity;
    if (!buffer)
    {
        capacity = 1 << 16;
        buffer = (char *)malloc(capacity);
    }
    size_t length = 0;
    int c;
    while ((c = getchar()) != EOF && c != '\n')
    {
        if (length + 1 >= capacity)
        {
            capacity *= 2;
            buffer = (char *)realloc(buffer, capacity);
        }
        buffer[length++] = (char)c;
    }
    if (c == EOF && length == 0)
    {
        *line = (str){ (u8 *)buffer, 0 };
        return false;
    }
    if (length > 0 && buffer[length - 1] == '\r') length--;
    *line = (str){ (u8 *)buffer, (i64)length };
    return true;
}

// ---- Program arguments -------------------------------------------------------------------------

// Set by sn_start. A split build shares sn_argc, sn_argv and sn_large_pages_active between its
// translation units: split_runtime (compiler/src/emit/split.snail) finds each declaration by its
// exact text, such as "static int sn_argc;", rewrites it to extern, and defines the variable once
// in sn_data.c. Keep these three declarations on one line each, spelled exactly as they are.
static int sn_argc;
static char **sn_argv;

// Returns argument `i`, or an empty string if `i` is out of range.
static str sn_arg(int i)
{
    if (i < 0 || i >= sn_argc) return (str){ (u8 *)"", 0 };
    return (str){ (u8 *)sn_argv[i], (i64)strlen(sn_argv[i]) };
}

// Returns the items of `fn main(args: []str)`: the `sn_arg_total()` arguments after the program's
// name. The list is made once, since a hot build calls main again after a patch replaced it.
static str *sn_args(void)
{
    static str *list;
    if (!list)
    {
        int n = sn_argc > 1 ? sn_argc - 1 : 0;
        list = (str *)malloc((size_t)(n + 1) * sizeof(str));
        for (int i = 0; i < n; i++) list[i] = sn_arg(i + 1);
    }
    return list;
}

static i64 sn_arg_total(void) { return sn_argc > 1 ? sn_argc - 1 : 0; }

// ---- Time --------------------------------------------------------------------------------------

// Win32 functions here and below are declared by hand rather than through windows.h, which would
// add its parsing time to every build. A prototype that lib/base/c/sys_windows.h also declares must
// match it exactly, since snailc's own C includes both. A program that includes Windows headers
// before the runtime (extern include "windows.h") gets every Win32 function from windows.h
// instead, since some of these prototypes use other parameter types than its own; SN_WINDOWS_H
// marks that case. Calls pass such pointers as void *, which converts to either declaration's
// parameter type.
#ifdef _WIN32
#ifdef _MINWINDEF_
#include <windows.h>
#define SN_WINDOWS_H 1
#endif

#ifndef SN_WINDOWS_H
__declspec(dllimport) int __stdcall QueryPerformanceCounter(long long *count);
__declspec(dllimport) int __stdcall QueryPerformanceFrequency(long long *frequency);
__declspec(dllimport) void __stdcall Sleep(unsigned long milliseconds);
#endif

// Returns a monotonic clock in nanoseconds, for `now_ns()`. The conversion uses double arithmetic
// because `count * 1e9` overflows 64-bit integers within minutes of boot.
static i64 sn_now_ns(void)
{
    static long long frequency;
    if (!frequency) QueryPerformanceFrequency((void *)&frequency);
    long long count;
    QueryPerformanceCounter((void *)&count);
    return (i64)((double)count * 1e9 / (double)frequency);
}

// Windows rounds the delay up to its timer resolution.
static void sn_sleep_ms(int ms) { Sleep((unsigned long)ms); }
#else
static i64 sn_now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (i64)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

static void sn_sleep_ms(int ms) { usleep((useconds_t)ms * 1000); }
#endif

static f64 sn_now_ms(void) { return (f64)sn_now_ns() / 1e6; }

// ---- Memory ------------------------------------------------------------------------------------

#ifdef SN_HOT
// A hot build's runtime knows where each block begins and how large it is, to move the values in
// it when their struct changes (runtime/snail_hot_move.c).
void sn_hot_note_alloc(void *p, unsigned long long bytes);
int sn_hot_note_free(void *p);
#endif

#ifdef SN_LEAKS
// The leak check of `snailc test` hears of each block that is handed out and taken back, and looks
// for lost ones when a test ends (runtime/snail_leaks.c).
void sn_leak_note(void *p, unsigned long long bytes, int large);
void sn_leak_forget(void *p);
void sn_leak_begin(void);
int sn_leak_check(void);
#endif

// Allocates zeroed memory aligned to a 64-byte cache line, for `alloc()`. The size is rounded up
// to a multiple of 64, at least 64, because `aligned_alloc` requires a multiple of the alignment.
// Panics if out of memory. Release it with `sn_free`, since Windows memory from `_aligned_malloc`
// needs `_aligned_free`.
static void *sn_alloc(u64 bytes)
{
    u64 size = (bytes + 63) & ~(u64)63;
    if (size == 0) size = 64;
#ifdef _WIN32
    void *p = _aligned_malloc(size, 64);
#else
    void *p = aligned_alloc(64, size);
#endif
    if (!p)
    {
        fprintf(stderr, "panic: out of memory (%llu bytes)\n", (unsigned long long)bytes);
        exit(1);
    }
    memset(p, 0, size);
    sn_poison((u8 *)p + bytes, size - bytes);
#ifdef SN_HOT
    sn_hot_note_alloc(p, bytes);
#endif
#ifdef SN_LEAKS
    sn_leak_note(p, bytes, 0);
#endif
    return p;
}

static void sn_free(void *p)
{
#ifdef SN_HOT
    // A block a checkpoint holds stays, so the checkpoint can come back (runtime/snail_hot_save.c).
    if (sn_hot_note_free(p)) return;
#endif
#ifdef SN_LEAKS
    sn_leak_forget(p);
#endif
#ifdef _WIN32
    _aligned_free(p);
#else
    free(p);
#endif
}

// `alloc_large()`: memory for large tables, on 2 MB pages instead of 4 KB ones when the OS allows
// it, so random accesses miss the TLB far less often. It falls back to ordinary pages, and the
// memory is always zeroed. `large_pages()` reads `sn_large_pages_active`, set by the most recent
// call. Release it with `sn_free_large`. See `sn_argc` before changing the declaration below.
static bool sn_large_pages_active;

#ifdef _WIN32
#pragma comment(lib, "advapi32")

// LUID and a TOKEN_PRIVILEGES with room for one privilege.
typedef struct { unsigned long low; long high; } sn_luid;
typedef struct { unsigned long count; sn_luid luid; unsigned long attributes; } sn_token_privileges;

#ifndef SN_WINDOWS_H
__declspec(dllimport) void *__stdcall VirtualAlloc(void *address, size_t size, unsigned long type,
    unsigned long protect);
__declspec(dllimport) int __stdcall VirtualFree(void *address, size_t size, unsigned long type);
__declspec(dllimport) size_t __stdcall GetLargePageMinimum(void);
__declspec(dllimport) int __stdcall OpenProcessToken(void *process, unsigned long access, void **token);
__declspec(dllimport) int __stdcall LookupPrivilegeValueA(const char *system, const char *name, sn_luid *luid);
__declspec(dllimport) int __stdcall AdjustTokenPrivileges(void *token, int disableAll, sn_token_privileges *state,
    unsigned long length, void *previous, unsigned long *returned);
__declspec(dllimport) unsigned long __stdcall GetLastError(void);
__declspec(dllimport) int __stdcall CloseHandle(void *handle);
__declspec(dllimport) void *__stdcall GetCurrentProcess(void);
#endif

// Both paths allocate with VirtualAlloc, which returns zeroed pages, so sn_free_large releases
// either kind with VirtualFree.
static void *sn_alloc_large(u64 bytes)
{
    size_t page = GetLargePageMinimum();
    if (page)
    {
        // Large pages need the "Lock pages in memory" privilege (SeLockMemoryPrivilege) granted to
        // the user and enabled in this process's token. The access 0x0020 | 0x0008 is
        // TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, and 0x2 is SE_PRIVILEGE_ENABLED.
        // AdjustTokenPrivileges also succeeds when the privilege is not granted, setting the last
        // error to ERROR_NOT_ALL_ASSIGNED, so GetLastError must also return 0.
        void *token;
        if (OpenProcessToken(GetCurrentProcess(), 0x0020 | 0x0008, &token))
        {
            sn_token_privileges privileges = { 1, { 0, 0 }, 0x2 };
            if (LookupPrivilegeValueA(NULL, "SeLockMemoryPrivilege", (void *)&privileges.luid)
                && AdjustTokenPrivileges(token, 0, (void *)&privileges, 0, NULL, NULL) && GetLastError() == 0)
            {
                // The size must be a multiple of the large-page size. The flags are MEM_COMMIT |
                // MEM_RESERVE | MEM_LARGE_PAGES, and 0x04 is PAGE_READWRITE.
                size_t size = (bytes + page - 1) & ~(page - 1);
                void *p = VirtualAlloc(NULL, size, 0x1000 | 0x2000 | 0x20000000, 0x04);
                CloseHandle(token);
                if (p)
                {
                    sn_large_pages_active = true;
#ifdef SN_LEAKS
                    sn_leak_note(p, size, 1);
#endif
                    return p;
                }
            }
            else
            {
                CloseHandle(token);
            }
        }
    }
    sn_large_pages_active = false;
    void *p = VirtualAlloc(NULL, (size_t)bytes, 0x1000 | 0x2000, 0x04);
    if (!p)
    {
        fprintf(stderr, "panic: out of memory (%llu bytes)\n", (unsigned long long)bytes);
        exit(1);
    }
#ifdef SN_LEAKS
    sn_leak_note(p, bytes, 1);
#endif
    return p;
}

// 0x8000 is MEM_RELEASE.
static void sn_free_large(void *p)
{
#ifdef SN_LEAKS
    sn_leak_forget(p);
#endif
    if (p) VirtualFree(p, 0, 0x8000);
}
#else
#include <sys/mman.h>

// Returns true if transparent huge pages are enabled at all.
// /sys/kernel/mm/transparent_hugepage/enabled reads "always [madvise] never", with the active mode
// in brackets.
static bool sn_huge_pages_enabled(void)
{
    FILE *f = fopen("/sys/kernel/mm/transparent_hugepage/enabled", "r");
    if (!f) return false;
    char mode[128] = { 0 };
    size_t n = fread(mode, 1, sizeof mode - 1, f);
    fclose(f);
    mode[n] = 0;
    return strstr(mode, "[never]") == NULL;
}

// Allocates on Linux an anonymous mapping, which is zeroed, aligned to 2 MB and advised
// MADV_HUGEPAGE, so the kernel backs it with transparent huge pages as far as it can.
// `large_pages()` is true if huge pages are enabled and the advice was taken. The kernel does not
// promise every page. The mapping's start and length are kept just before the returned pointer,
// for `sn_free_large`.
static void *sn_alloc_large(u64 bytes)
{
    size_t huge = (size_t)2 << 20;
    size_t size = ((size_t)bytes + huge - 1) & ~(huge - 1);
    if (size == 0) size = huge;
    // One extra huge page leaves room to align. p is the first 2 MB boundary at least 16 bytes past
    // the mapping's start, leaving room for the start and length; since mmap returns a page-aligned
    // start, p is at most 2 MB past it.
    size_t total = size + huge;
    u8 *base = (u8 *)mmap(NULL, total, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (base == (u8 *)MAP_FAILED)
    {
        fprintf(stderr, "panic: out of memory (%llu bytes)\n", (unsigned long long)bytes);
        exit(1);
    }
    u8 *p = (u8 *)(((uintptr_t)base + 16 + huge - 1) & ~(uintptr_t)(huge - 1));
    ((void **)p)[-1] = base;
    ((size_t *)p)[-2] = total;
    sn_large_pages_active = sn_huge_pages_enabled() && madvise(p, size, MADV_HUGEPAGE) == 0;
#ifdef SN_LEAKS
    sn_leak_note(p, size, 1);
#endif
    return p;
}

static void sn_free_large(void *p)
{
#ifdef SN_LEAKS
    sn_leak_forget(p);
#endif
    if (p) munmap(((void **)p)[-1], ((size_t *)p)[-2]);
}
#endif

// ---- Threads -----------------------------------------------------------------------------------

// spawn() and join(). The start record is heap-allocated because it must outlive sn_spawn; the new
// thread frees it. Every thread gets a 16 MB stack on every platform, reserved as address space and
// committed only as it grows, and so does the main thread (`sn_start`). The thread is returned as a u64 holding its HANDLE or pthread_t;
// join() waits for it and releases it. A thread that cannot start is a panic, as running on
// without it would be.
typedef struct { void (*fn)(void *); void *data; } sn_thread_start;

static sn_thread_start *sn_thread_record(void (*fn)(void *), void *data)
{
    sn_thread_start *start = (sn_thread_start *)malloc(sizeof *start);
    if (!start) sn_panic(sn_str("spawn: out of memory"));
    start->fn = fn;
    start->data = data;
    return start;
}

#ifdef _WIN32
#ifndef SN_WINDOWS_H
__declspec(dllimport) void *__stdcall CreateThread(void *attributes, size_t stack,
    unsigned long (__stdcall *start)(void *), void *data, unsigned long flags, unsigned long *id);
__declspec(dllimport) unsigned long __stdcall WaitForSingleObject(void *handle, unsigned long ms);
__declspec(dllimport) int __stdcall CloseHandle(void *handle);
__declspec(dllimport) unsigned short __stdcall GetActiveProcessorGroupCount(void);
__declspec(dllimport) unsigned long __stdcall GetActiveProcessorCount(unsigned short group);
#endif

static unsigned long __stdcall sn_thread_main(void *p)
{
    sn_thread_start start = *(sn_thread_start *)p;
    free(p);
    start.fn(start.data);
    return 0;
}

// 0x00010000 is STACK_SIZE_PARAM_IS_A_RESERVATION: without it the size is committed memory.
static u64 sn_spawn(void (*fn)(void *), void *data)
{
    void *thread = CreateThread(NULL, (size_t)16 << 20, sn_thread_main, sn_thread_record(fn, data), 0x00010000, NULL);
    if (!thread) sn_panic(sn_str("spawn: could not start a thread"));
    return (u64)thread;
}

// 0xFFFFFFFF is INFINITE.
static void sn_join(u64 thread)
{
    WaitForSingleObject((void *)thread, 0xFFFFFFFFUL);
    CloseHandle((void *)thread);
}

// Returns the logical processors in every processor group, for `cpu_count()`. 0xFFFF is
// ALL_PROCESSOR_GROUPS.
static int sn_cpu_count(void) { return (int)GetActiveProcessorCount(0xFFFF); }

#ifndef SN_WINDOWS_H
__declspec(dllimport) void __stdcall GetCurrentThreadStackLimits(size_t *low, size_t *high);
#endif

// Returns the bytes of stack the calling thread has left, for `stack_left()`: from this call's
// frame down to the end of the stack's reserved memory, which Windows keeps in the thread's
// block. The last pages of a stack are its guard, so the program overflows a few thousand bytes
// before the count reaches 0.
static i64 sn_stack_left(void)
{
    size_t low = 0, high = 0;
    GetCurrentThreadStackLimits(&low, &high);
    return (i64)((size_t)__builtin_frame_address(0) - low);
}
#else
#include <pthread.h>
#include <sys/resource.h>

static void *sn_thread_main(void *p)
{
    sn_thread_start start = *(sn_thread_start *)p;
    free(p);
    start.fn(start.data);
    return NULL;
}

static u64 sn_spawn(void (*fn)(void *), void *data)
{
    sn_thread_start *start = sn_thread_record(fn, data);
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_setstacksize(&attributes, (size_t)16 << 20);
    pthread_t thread;
    int failed = pthread_create(&thread, &attributes, sn_thread_main, start);
    pthread_attr_destroy(&attributes);
    if (failed) sn_panic(sn_str("spawn: could not start a thread"));
    return (u64)thread;
}

static void sn_join(u64 thread) { pthread_join((pthread_t)thread, NULL); }
static int sn_cpu_count(void) { return (int)sysconf(_SC_NPROCESSORS_ONLN); }

// glibc and musl declare it only with _GNU_SOURCE, which must be defined before the first header.
extern int pthread_getattr_np(pthread_t thread, pthread_attr_t *attributes);

// Returns the bytes of stack the calling thread has left, for `stack_left()`: from this call's
// frame down to the end of the thread's stack. The end is looked up once per thread, since for the
// main thread the C library reads /proc/self/maps to find it. A stack it cannot find counts as one
// that ends 8 MB below this frame.
static i64 sn_stack_left(void)
{
    static _Thread_local char *low;
    char *frame = (char *)__builtin_frame_address(0);
    if (!low)
    {
        pthread_attr_t attributes;
        void *address = NULL;
        size_t size = 0;
        if (pthread_getattr_np(pthread_self(), &attributes) == 0)
        {
            pthread_attr_getstack(&attributes, &address, &size);
            pthread_attr_destroy(&attributes);
        }
        low = address ? (char *)address : frame - ((size_t)8 << 20);
    }
    return (i64)(frame - low);
}

// Gives the main thread the 16 MB of stack that a spawned thread has, where the system's limit is
// lower and may be raised. Linux lets the main thread's stack grow as far as the limit in force
// when it grows, and keeps at least 128 MB below it free of other mappings.
static void sn_main_stack(void)
{
    struct rlimit limit;
    rlim_t want = (rlim_t)16 << 20;
    if (getrlimit(RLIMIT_STACK, &limit) != 0 || limit.rlim_cur == RLIM_INFINITY || limit.rlim_cur >= want) return;
    if (limit.rlim_max != RLIM_INFINITY && limit.rlim_max < want) want = limit.rlim_max;
    limit.rlim_cur = want;
    setrlimit(RLIMIT_STACK, &limit);
}
#endif

// pin(mask) and pin(cpus): raise the process's priority and restrict it to some CPUs, so a
// benchmark is not migrated between cores while it runs. mask is a bit per CPU, for the first 64;
// zero sets only the priority. cpus lists CPU numbers, which count on through every processor
// group on Windows, so any CPU of any machine can be named. On Windows the priority is
// HIGH_PRIORITY_CLASS (0x80). On Linux the CPUs are set with sched_setaffinity, called through
// syscall() since its C wrapper needs _GNU_SOURCE before the first header, and the priority is
// nice -10, which needs CAP_SYS_NICE; without it the call fails and the priority is unchanged.
#ifdef _WIN32
#ifndef SN_WINDOWS_H
__declspec(dllimport) void *__stdcall GetCurrentProcess(void);
__declspec(dllimport) void *__stdcall GetCurrentThread(void);
__declspec(dllimport) int __stdcall SetProcessAffinityMask(void *process, size_t mask);
__declspec(dllimport) int __stdcall SetPriorityClass(void *process, unsigned long priority);
__declspec(dllimport) int __stdcall SetThreadGroupAffinity(void *thread, const void *affinity, void *previous);
__declspec(dllimport) void *__stdcall GetModuleHandleA(const char *name);
__declspec(dllimport) void *__stdcall GetProcAddress(void *module, const char *name);
#endif

static void sn_pin(u64 mask)
{
    SetPriorityClass(GetCurrentProcess(), 0x80);
    if (mask) SetProcessAffinityMask(GetCurrentProcess(), (size_t)mask);
}

// GROUP_AFFINITY: the CPUs of one processor group.
typedef struct { unsigned long long mask; unsigned short group; unsigned short reserved[3]; } sn_group_affinity;

// Each CPU number is placed in its processor group, the groups numbering their CPUs in turn.
// Windows 11's SetProcessDefaultCpuSetMasks, looked up at run time since older versions lack it,
// restricts every thread of the process to those CPUs, across groups. The calling thread is also
// set to the first group's CPUs, which holds on every version.
static void sn_pin_cpus(const i32 *cpus, i64 count)
{
    SetPriorityClass(GetCurrentProcess(), 0x80);
    sn_group_affinity groups[64];
    memset(groups, 0, sizeof groups);
    int group_count = GetActiveProcessorGroupCount();
    if (group_count > 64) group_count = 64;
    for (i64 i = 0; i < count; i++)
    {
        i64 cpu = cpus[i];
        for (int g = 0; g < group_count && cpu >= 0; g++)
        {
            i64 size = (i64)GetActiveProcessorCount((unsigned short)g);
            if (cpu < size)
            {
                groups[g].mask |= 1ULL << cpu;
                break;
            }
            cpu -= size;
        }
    }
    int used = 0;
    for (int g = 0; g < group_count; g++)
    {
        if (!groups[g].mask) continue;
        groups[g].group = (unsigned short)g;
        groups[used++] = groups[g];
    }
    if (!used) return;
    typedef int (__stdcall *set_masks)(void *, sn_group_affinity *, unsigned short);
    set_masks set = (set_masks)GetProcAddress(GetModuleHandleA("kernel32.dll"), "SetProcessDefaultCpuSetMasks");
    if (set) set(GetCurrentProcess(), groups, (unsigned short)used);
    SetThreadGroupAffinity(GetCurrentThread(), (const void *)&groups[0], NULL);
}
#else
#include <sys/resource.h>
#include <sys/syscall.h>

static void sn_pin(u64 mask)
{
    setpriority(PRIO_PROCESS, 0, -10);
    if (mask)
    {
        unsigned long cpus = (unsigned long)mask;
        syscall(SYS_sched_setaffinity, 0, sizeof cpus, &cpus);
    }
}

// The CPUs as a bit set of 4096, passed to the kernel up to its last nonzero word.
static void sn_pin_cpus(const i32 *cpus, i64 count)
{
    setpriority(PRIO_PROCESS, 0, -10);
    unsigned long set[4096 / (8 * sizeof(unsigned long))];
    memset(set, 0, sizeof set);
    size_t words = 0;
    size_t bits = 8 * sizeof(unsigned long);
    for (i64 i = 0; i < count; i++)
    {
        i32 cpu = cpus[i];
        if (cpu < 0 || cpu >= 4096) continue;
        set[(size_t)cpu / bits] |= 1UL << ((size_t)cpu % bits);
        if ((size_t)cpu / bits + 1 > words) words = (size_t)cpu / bits + 1;
    }
    if (words) syscall(SYS_sched_setaffinity, 0, words * sizeof(unsigned long), set);
}
#endif

// Parses hexadecimal digits after an optional 0x or 0X prefix, up to the first other character,
// for `parse_hex()`. Wraps modulo 2^64 on overflow.
static u64 sn_parse_hex(str s)
{
    u64 value = 0;
    i64 i = s.len > 2 && s.ptr[0] == '0' && (s.ptr[1] == 'x' || s.ptr[1] == 'X') ? 2 : 0;
    for (; i < s.len; i++)
    {
        u8 c = s.ptr[i];
        int digit = c >= '0' && c <= '9' ? c - '0'
            : c >= 'a' && c <= 'f' ? c - 'a' + 10
            : c >= 'A' && c <= 'F' ? c - 'A' + 10
            : -1;
        if (digit < 0) break;
        value = value * 16 + (u64)digit;
    }
    return value;
}

// lock() and unlock(): a spin lock on an i32 (0 free, 1 held) for short, rarely contended
// sections, such as reporting a finished iteration. Waiters spin on a relaxed load, so the cache
// line stays shared until the holder releases it, and retry the exchange only then. PAUSE
// reduces the cost of spinning on x86.
static void sn_lock(i32 *lock)
{
    while (__atomic_exchange_n(lock, 1, __ATOMIC_ACQUIRE))
    {
        while (__atomic_load_n(lock, __ATOMIC_RELAXED))
        {
#if defined(__x86_64__) || defined(_M_X64)
            __builtin_ia32_pause();
#endif
        }
    }
}

static void sn_unlock(i32 *lock) { __atomic_store_n(lock, 0, __ATOMIC_RELEASE); }

// ---- Crash reports -----------------------------------------------------------------------------

// A crash (an access violation or segmentation fault, a stack overflow, an integer division by
// zero, an illegal instruction) prints what happened and the stack as offsets in each module to
// standard error, writes the same report to crash-<date>-<time>.txt beside the executable (and a
// minidump beside it on Windows), then ends the program as the crash would have, with the same
// exit code. The program holds no symbols, so this costs nothing until a crash: snailc run and
// snailc test, and snailc crash for a saved report, turn the offsets into Snail files and lines
// from the build's debug information (compiler/src/driver/crash_reports.snail). A hot build
// handles its own crashes (runtime/snail_hot.c), and a sanitizer of --check reports them itself.
//
// A C header included before the runtime may add to the report by defining two hooks, as
// lib/base's sys.h does for base/sys's `crash_place` and `set_crash_folder`. They run in the crash
// handler (on Linux, a signal handler), so they must not depend on the heap.
// - SN_CRASH_NOTE(out, size) writes a line saying what the program was doing to `out`, without a
//   line break, and returns its length, or 0 for none. The report holds it after its headline.
// - SN_CRASH_PATH(out, size, name) writes the path of the report named `name`, without its
//   extension, to `out` and returns nonzero, or returns 0 for the default place beside the
//   executable.
#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#define SN_SANITIZED 1
#endif
#endif
#if !defined(SN_HOT) && !defined(SN_SANITIZED)
#define SN_CRASH_REPORTS 1
#endif

#ifdef SN_CRASH_REPORTS
#include <time.h>
#if defined(_WIN32) && !defined(SN_WINDOWS_H)
__declspec(dllimport) unsigned long __stdcall GetCurrentProcessId(void);
#endif

// The report is built in static memory, since the heap may be what failed.
static char sn_crash_text[16384];
static int sn_crash_len;

__attribute__((format(printf, 1, 2))) static void sn_crash_add(const char *format, ...)
{
    if (sn_crash_len >= (int)sizeof sn_crash_text - 1) return;
    va_list args;
    va_start(args, format);
    int n = vsnprintf(sn_crash_text + sn_crash_len, sizeof sn_crash_text - (size_t)sn_crash_len, format, args);
    va_end(args);
    if (n > 0) sn_crash_len += n;
    if (sn_crash_len > (int)sizeof sn_crash_text - 1) sn_crash_len = (int)sizeof sn_crash_text - 1;
}

// Writes the report's file name, "crash-20261130-151202-4242", from the time in seconds (UTC) and
// the process id. The date is computed by hand, since the C library's time functions are not safe
// in a signal handler. The process id lets programs that crash in the same second, as tests may,
// keep a report each.
static void sn_crash_name(char *out, size_t size, long long seconds, long long process)
{
    long long days = seconds / 86400 + 719468, rest = seconds % 86400;
    long long era = days / 146097, day_of_era = days - era * 146097;
    long long year_of_era = (day_of_era - day_of_era / 1460 + day_of_era / 36524 - day_of_era / 146096) / 365;
    long long day_of_year = day_of_era - (365 * year_of_era + year_of_era / 4 - year_of_era / 100);
    long long m5 = (5 * day_of_year + 2) / 153, day = day_of_year - (153 * m5 + 2) / 5 + 1;
    long long month = m5 < 10 ? m5 + 3 : m5 - 9, year = year_of_era + era * 400 + (month <= 2);
    snprintf(out, size, "crash-%04lld%02lld%02lld-%02lld%02lld%02lld-%lld", year, month, day, rest / 3600,
        rest / 60 % 60, rest % 60, process);
}

// Writes the report's path without its extension: where SN_CRASH_PATH puts it, or else beside the
// executable, whose path is `exe`.
static void sn_crash_base(char *out, size_t size, const char *exe)
{
    const char *end = exe;
    for (const char *p = exe; *p; p++)
        if (*p == '/' || *p == '\\') end = p + 1;
    char name[64];
#ifdef _WIN32
    sn_crash_name(name, sizeof name, (long long)time(0), (long long)GetCurrentProcessId());
#else
    sn_crash_name(name, sizeof name, (long long)time(0), (long long)getpid());
#endif
#ifdef SN_CRASH_PATH
    if (SN_CRASH_PATH(out, (int)size, name)) return;
#endif
    snprintf(out, size, "%.*s%s", (int)(end - exe), exe, name);
}

// Adds the line saying what the program was doing, if SN_CRASH_NOTE gives one.
static void sn_crash_note(void)
{
#ifdef SN_CRASH_NOTE
    char note[1024];
    int length = SN_CRASH_NOTE(note, (int)sizeof note);
    if (length > 0) sn_crash_add("%.*s\n", length, note);
#endif
}
#endif

#if defined(SN_CRASH_REPORTS) && defined(_WIN32)
// EXCEPTION_RECORD and EXCEPTION_POINTERS, declared by hand like the other Win32 types here.
typedef struct sn_exception_record
{
    unsigned long code;
    unsigned long flags;
    struct sn_exception_record *next;
    void *address;
    unsigned long parameter_count;
    unsigned long long parameters[15];
} sn_exception_record;
typedef struct { sn_exception_record *record; void *context; } sn_exception_pointers;

// MINIDUMP_EXCEPTION_INFORMATION, which dbghelp.h packs to 4 bytes.
#pragma pack(push, 4)
typedef struct { unsigned long thread; sn_exception_pointers *pointers; int client_pointers; } sn_minidump_exception;
#pragma pack(pop)
typedef int (__stdcall *sn_minidump_writer)(void *process, unsigned long process_id, void *file, int type,
    sn_minidump_exception *exception, void *user_streams, void *callback);

#ifndef SN_WINDOWS_H
__declspec(dllimport) void *__stdcall SetUnhandledExceptionFilter(void *filter);
__declspec(dllimport) unsigned short __stdcall RtlCaptureStackBackTrace(unsigned long skip, unsigned long count,
    void **trace, unsigned long *hash);
__declspec(dllimport) void *__stdcall RtlPcToFileHeader(void *pc, void **base);
__declspec(dllimport) unsigned long __stdcall GetModuleFileNameA(void *module, char *name, unsigned long size);
__declspec(dllimport) int __stdcall SetThreadStackGuarantee(unsigned long *size);
__declspec(dllimport) void *__stdcall LoadLibraryA(const char *name);
__declspec(dllimport) void *__stdcall GetProcAddress(void *module, const char *name);
__declspec(dllimport) void *__stdcall CreateFileA(const char *name, unsigned long access, unsigned long share,
    void *security, unsigned long disposition, unsigned long flags, void *template_file);
__declspec(dllimport) unsigned long __stdcall GetCurrentProcessId(void);
__declspec(dllimport) unsigned long __stdcall GetCurrentThreadId(void);
__declspec(dllimport) void *__stdcall AddVectoredExceptionHandler(unsigned long first, void *handler);
__declspec(dllimport) int __stdcall TerminateProcess(void *process, unsigned int code);
#endif

static const char *sn_crash_kind(unsigned long code)
{
    switch (code)
    {
    case 0xC00000FD: return "stack overflow";
    case 0xC0000094: return "integer division by zero";
    case 0xC0000095: return "integer overflow";
    case 0xC000001D: return "illegal instruction";
    case 0xC0000096: return "privileged instruction";
    case 0x80000002: return "misaligned data access";
    case 0x80000003: return "breakpoint instruction";
    case 0xC000008C: return "array bounds exceeded";
    case 0xC000008E: case 0xC0000090: case 0xC0000091: case 0xC0000093: return "floating-point error";
    default: return "unhandled exception";
    }
}

// Writes the minidump that a debugger opens with the program's PDB. dbghelp is loaded only now,
// so a program that never crashes never loads it.
static void sn_crash_dump(const char *path, sn_exception_pointers *pointers)
{
    void *dbghelp = LoadLibraryA("dbghelp.dll");
    if (!dbghelp) return;
    sn_minidump_writer write_dump = (sn_minidump_writer)GetProcAddress(dbghelp, "MiniDumpWriteDump");
    if (!write_dump) return;
    // GENERIC_WRITE, no sharing, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL.
    void *file = CreateFileA(path, 0x40000000, 0, 0, 2, 0x80, 0);
    if (file == (void *)(long long)-1) return;
    sn_minidump_exception exception = { GetCurrentThreadId(), pointers, 0 };
    write_dump(GetCurrentProcess(), GetCurrentProcessId(), file, 0, &exception, 0, 0);
    CloseHandle(file);
}

// Writes the report of a crash: what happened, the stack, the report file and the minidump, then
// runs @on_panic. Returns false when a report is already being written: a crash while reporting
// one, or in another thread meanwhile, is left to Windows.
static int sn_crash_report(sn_exception_pointers *pointers)
{
    static long reporting;
    if (__atomic_exchange_n(&reporting, 1, __ATOMIC_SEQ_CST)) return 0;
    sn_exception_record *r = pointers->record;
    fflush(stdout);
    if (r->code == 0xC0000005 && r->parameter_count >= 2)
    {
        const char *access = r->parameters[0] == 1 ? "writing" : r->parameters[0] == 8 ? "executing" : "reading";
        sn_crash_add("crash: access violation %s address 0x%llx (exception 0xC0000005)\n", access, r->parameters[1]);
    }
    else
        sn_crash_add("crash: %s (exception 0x%08lX)\n", sn_crash_kind(r->code), r->code);
    sn_crash_note();

    // The walk starts here and passes through the exception dispatch, so the program's frames start
    // at the faulting instruction.
    void *frames[64];
    int count = RtlCaptureStackBackTrace(0, 64, frames, 0);
    int first = 0;
    for (int i = 0; i < count; i++)
        if (frames[i] == r->address)
        {
            first = i;
            break;
        }
    for (int i = first; i < count; i++)
    {
        void *base = 0;
        RtlPcToFileHeader(frames[i], &base);
        char module[520] = "?";
        if (base) GetModuleFileNameA(base, module, sizeof module);
        sn_crash_add("    0x%llx %s\n", (unsigned long long)((char *)frames[i] - (char *)base), module);
    }

    char exe[520], path[600];
    GetModuleFileNameA(0, exe, sizeof exe);
    sn_crash_base(path, sizeof path - 8, exe);
    size_t base_length = strlen(path);
    strcpy(path + base_length, ".txt");
    FILE *file = fopen(path, "wb");
    if (file)
    {
        fwrite(sn_crash_text, 1, (size_t)sn_crash_len, file);
        fclose(file);
        sn_crash_add("report: %s\n", path);
    }
    fwrite(sn_crash_text, 1, (size_t)sn_crash_len, stderr);
    fflush(stderr);
    strcpy(path + base_length, ".dmp");
    sn_crash_dump(path, pointers);
    sn_on_panic_run();
    return 1;
}

// The exceptions that end a program unless something catches them.
static int sn_crash_fatal(unsigned long code)
{
    return code == 0xC0000005 || code == 0xC00000FD || code == 0xC0000094 || code == 0xC0000095
        || code == 0xC000001D || code == 0xC0000096 || code == 0x80000002 || code == 0x80000003
        || code == 0xC000008C;
}

// The base address of the executable's image, where the program's own code is.
static void *sn_crash_image;

// Called first for every exception, before Windows walks the stack for a handler. A release build
// has no unwind tables, so that walk cannot get past the program's own frames to the unhandled
// exception filter; this reports a fatal exception raised in the program's own code, which nothing
// catches, since Snail code has no exception handlers. An exception raised elsewhere, as by a
// driver that catches its own, is left to its handlers and to the filter below.
static long __stdcall sn_crash_vectored(sn_exception_pointers *pointers)
{
    sn_exception_record *r = pointers->record;
    if (!sn_crash_fatal(r->code)) return 0;
    void *base = 0;
    RtlPcToFileHeader(r->address, &base);
    if (base != sn_crash_image || !sn_crash_report(pointers)) return 0;
    // The program ends with the exception's code, as the crash would have ended it.
    TerminateProcess(GetCurrentProcess(), (unsigned int)r->code);
    return 0;
}

static long __stdcall sn_crash_filter(sn_exception_pointers *pointers)
{
    sn_crash_report(pointers);
    // EXCEPTION_EXECUTE_HANDLER: the program ends with the exception's code.
    return 1;
}

static void sn_crash_install(void)
{
    // Room for the handlers to run after a stack overflow has used up the stack.
    unsigned long reserve = 32768;
    SetThreadStackGuarantee(&reserve);
    RtlPcToFileHeader((void *)sn_crash_install, &sn_crash_image);
#ifdef SN_WINDOWS_H
    AddVectoredExceptionHandler(0, (PVECTORED_EXCEPTION_HANDLER)(void *)sn_crash_vectored);
    SetUnhandledExceptionFilter((LPTOP_LEVEL_EXCEPTION_FILTER)(void *)sn_crash_filter);
#else
    AddVectoredExceptionHandler(0, (void *)sn_crash_vectored);
    SetUnhandledExceptionFilter((void *)sn_crash_filter);
#endif
}
#elif defined(SN_CRASH_REPORTS)
#include <signal.h>
#include <fcntl.h>
#if defined(__GLIBC__)
#include <execinfo.h>
#define SN_BACKTRACE 1
#endif

// The stack a crash report is written on, so a stack overflow can still be reported.
static char sn_crash_stack[65536];
static char sn_crash_maps[65536];

// The load address of the module holding address, and its path, from /proc/self/maps: the start
// of the first mapping of that file. Only read and open, which are safe in a signal handler.
static unsigned long long sn_crash_module(unsigned long long address, char *path, size_t size)
{
    int fd = open("/proc/self/maps", O_RDONLY);
    if (fd < 0) return 0;
    int length = 0, n;
    while (length < (int)sizeof sn_crash_maps - 1 && (n = (int)read(fd, sn_crash_maps + length,
        sizeof sn_crash_maps - 1 - (size_t)length)) > 0)
        length += n;
    close(fd);
    sn_crash_maps[length] = 0;
    // One line per mapping: "start-end perms offset device inode path".
    for (int i = 0; i < length; i++)
        if (sn_crash_maps[i] == '\n') sn_crash_maps[i] = 0;
    path[0] = '?';
    path[1] = 0;
    int found = 0;
    for (char *line = sn_crash_maps; line < sn_crash_maps + length; line += strlen(line) + 1)
    {
        char *dash = strchr(line, '-');
        char *file = strchr(line, '/');
        if (!dash || !file) continue;
        unsigned long long start = strtoull(line, 0, 16), end = strtoull(dash + 1, 0, 16);
        if (address >= start && address < end)
        {
            snprintf(path, size, "%s", file);
            found = 1;
            break;
        }
    }
    if (!found) return 0;
    // The maps are in address order, so the file's first mapping is its load address.
    for (char *line = sn_crash_maps; line < sn_crash_maps + length; line += strlen(line) + 1)
    {
        char *file = strchr(line, '/');
        if (file && strcmp(file, path) == 0) return strtoull(line, 0, 16);
    }
    return 0;
}

static void sn_crash_signal(int signal_number, siginfo_t *info, void *context)
{
    (void)context;
    const char *what = signal_number == SIGSEGV ? "segmentation fault" : signal_number == SIGBUS ? "bus error"
        : signal_number == SIGILL ? "illegal instruction"
        : info->si_code == FPE_INTDIV ? "integer division by zero" : "arithmetic error";
    if (signal_number == SIGSEGV || signal_number == SIGBUS)
        sn_crash_add("crash: %s at address %p (signal %d)\n", what, info->si_addr, signal_number);
    else
        sn_crash_add("crash: %s (signal %d)\n", what, signal_number);
    sn_crash_note();
#ifdef SN_BACKTRACE
    // The walk starts in this handler and passes through the signal frame; the program's frames
    // start at the faulting instruction.
    void *frames[64];
    int count = backtrace(frames, 64);
    int first = 0;
#if defined(__x86_64__)
    unsigned long long pc = (unsigned long long)((ucontext_t *)context)->uc_mcontext.gregs[16];
    for (int i = 0; i < count; i++)
        if ((unsigned long long)frames[i] == pc)
        {
            first = i;
            break;
        }
#endif
    for (int i = first; i < count; i++)
    {
        char module[512];
        unsigned long long base = sn_crash_module((unsigned long long)frames[i], module, sizeof module);
        sn_crash_add("    0x%llx %s\n", (unsigned long long)frames[i] - base, module);
    }
#endif
    char exe[512], path[600];
    long n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n > 0)
    {
        exe[n] = 0;
        sn_crash_base(path, sizeof path - 8, exe);
        strcat(path, ".txt");
        int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd >= 0)
        {
            if (write(fd, sn_crash_text, (size_t)sn_crash_len) < 0) {}
            close(fd);
            sn_crash_add("report: %s\n", path);
        }
    }
    if (write(2, sn_crash_text, (size_t)sn_crash_len) < 0) {}
    sn_on_panic_run();
    // SA_RESETHAND restored the default action, so the faulting instruction runs again and ends
    // the program with the signal.
}

static void sn_crash_install(void)
{
    stack_t alternate = { 0 };
    alternate.ss_sp = sn_crash_stack;
    alternate.ss_size = sizeof sn_crash_stack;
    sigaltstack(&alternate, 0);
    struct sigaction action;
    memset(&action, 0, sizeof action);
    action.sa_sigaction = sn_crash_signal;
    // SA_RESETHAND is the int's top bit, written unsigned, so the cast says the bits are meant.
    action.sa_flags = (int)(SA_SIGINFO | SA_ONSTACK | SA_RESETHAND);
    sigemptyset(&action.sa_mask);
    int signals[] = { SIGSEGV, SIGBUS, SIGFPE, SIGILL };
    for (int i = 0; i < 4; i++)
        sigaction(signals[i], &action, 0);
}
#else
static void sn_crash_install(void) {}
#endif

#ifdef SN_HOT
// Loads the patches that have arrived, for `hot_point()` (runtime/snail_hot.c).
void sn_hot_point(void);
// Puts in the patches that waited for a moment when no Snail code runs. The C main calls it
// between two calls of main.
void sn_hot_settle(void);
// The count of patches that replaced main; the loop of main's top level that main returned from to
// be called again as its new copy, or 0 (emit/hot_main.snail); and the loop main is in.
extern int sn_hot_main_gen;
extern int sn_hot_main_loop;
extern int sn_hot_main_now;
// The C main's place to come back to when main crashes or panics, and whether main is running.
// Called first, with the function that computes the globals' starting values again on a reset;
// then, after a crash, it waits for the code to be fixed.
#include <setjmp.h>
extern jmp_buf sn_hot_crash_point;
extern volatile int sn_hot_guarded;
void sn_hot_begin(void (*reinit)(void));
void sn_hot_crashed(void);
// `hot_changes()`: how many changes the program has taken, which goes up with each patch put in,
// reset and checkpoint brought back.
int sn_hot_changes(void);
// `hot_message()` and `hot_reply(text)`: a message `snailc hot` sent the program, such as "shot
// file.png", and the program's answer to the message it took last.
str sn_hot_message(void);
void sn_hot_reply(str text);
#endif

#ifdef _WIN32
// Windows gives main its arguments in the system's ANSI code page, which has no room for most of
// Unicode: "日本" arrives as "??". When the command line holds anything but ASCII, the program
// takes the C runtime's wide arguments instead, split by the same rules, as UTF-8. All of them
// live in one block after the pointers, kept for the whole run.
#ifndef SN_WINDOWS_H
__declspec(dllimport) unsigned short *__stdcall GetCommandLineW(void);
__declspec(dllimport) int __stdcall WideCharToMultiByte(unsigned int page, unsigned long flags,
    const unsigned short *wide, int chars, char *text, int bytes, const char *fallback, int *used);
#endif
// From corecrt_startup.h, where mode 1 is _crt_argv_unexpanded_arguments. With the C runtime as a
// DLL (_DLL), as a hot build links it, the C runtime's headers declare it dllimport, and a
// declaration without it warns when a header included before or after the runtime declares it too.
#ifdef _DLL
__declspec(dllimport)
#endif
int __cdecl _configure_wide_argv(int mode);

static char **sn_utf8_argv(int *argc, char **argv)
{
    const unsigned short *c = GetCommandLineW();
    while (*c && *c < 0x80) c++;
    if (!*c || _configure_wide_argv(1) != 0) return argv;
    unsigned short **wide = (unsigned short **)__wargv;
    int n = __argc;
    int bytes = 0;
    for (int i = 0; i < n; i++) bytes += WideCharToMultiByte(65001, 0, wide[i], -1, NULL, 0, NULL, NULL);
    char **out = (char **)malloc((size_t)(n + 1) * sizeof(char *) + (size_t)bytes);
    char *text = (char *)(out + n + 1);
    for (int i = 0; i < n; i++)
    {
        out[i] = text;
        int len = WideCharToMultiByte(65001, 0, wide[i], -1, text, bytes, NULL, NULL);
        text += len;
        bytes -= len;
    }
    out[n] = NULL;
    *argc = n;
    return out;
}
#endif

// Called first in main. stdout gets a 64 KB, fully buffered stream (see sn_print); the buffer is
// static because it must outlive every use of stdout. The main thread has a 16 MB stack: on
// Windows the link reserves it (`link_flags`, compiler/src/driver/builder.snail), on Linux the
// limit is raised here.
//
// Standard output and error carry the bytes the program writes, on Windows as elsewhere. The C
// library opens them there in text mode, which writes every line break as a carriage return and a
// line break: a program's output would differ by system, and bytes that are not text would be
// changed on their way out.
static void sn_start(int argc, char **argv)
{
#ifdef _WIN32
    argv = sn_utf8_argv(&argc, argv);
    _setmode(_fileno(stdout), _O_BINARY);
    _setmode(_fileno(stderr), _O_BINARY);
#else
    sn_main_stack();
#endif
    sn_argc = argc;
    sn_argv = argv;
    static char out[1 << 16];
    setvbuf(stdout, out, _IOFBF, sizeof out);
    sn_crash_install();
}
