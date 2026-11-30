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

// A str from a string literal, without its terminating zero. The length comes from sizeof, so
// lit must be an array, not a pointer.
#define sn_str(lit) ((str){ (u8 *)(lit), (i64)sizeof(lit) - 1 })

// cpu_variant(): the CPU variant a universal build compiled this copy for ("v4icl" through "v2"),
// passed by the driver with -DSN_VARIANT; empty in any other build.
#ifndef SN_VARIANT
#define SN_VARIANT ""
#endif

// build_date(): the date the C was compiled, in ISO 8601 form ("2026-10-29"), converted from
// __DATE__ ("Oct 29 2026", day padded with a space). Computed on first use into a static buffer.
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

// True when more than one bit is set.
SN_INLINE bool sn_many(u64 x) { return (x & (x - 1)) != 0; }

// sn_pop(p): the index of the lowest set bit of *p, which it clears. The macros below are
// statement expressions so that each argument is evaluated once.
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

// flush(); also called when main returns.
static void sn_flush(void) { fflush(stdout); }

// print() and write(). Every call ends with a flush, so output is never left waiting in the
// buffer; because stdout is fully buffered (see sn_start), a call that fits the buffer reaches the
// OS as one write. The format attribute lets clang check each generated format string against
// its arguments.
__attribute__((format(printf, 1, 2))) static void sn_print(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vfprintf(stdout, format, args);
    va_end(args);
    fflush(stdout);
}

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
    exit(1);
}

// panic(message): where is the Snail place of the call, "file:line:col", so the report names it.
__attribute__((noreturn, cold)) static void sn_panic_at(str where, str message)
{
    fflush(stdout);
    fprintf(stderr, "panic: %.*s: %.*s\n", (int)where.len, (const char *)where.ptr, (int)message.len,
        (const char *)message.ptr);
    exit(1);
}

// assert(cond, where): where is the "file:line: assertion failed" message. The failure call is
// cold and out of line, and the condition is marked unlikely.
__attribute__((cold)) static void sn_assert_failed(str where)
{
    sn_panic(where);
}

#define sn_assert(cond, where) do { if (__builtin_expect(!(cond), 0)) sn_assert_failed(where); } while (0)

// A failed assert of a comparison: where is its place, and the format and values show what was
// compared, as "4 == 5". The text goes through sn_panic like any other panic, cut at 4 KB.
__attribute__((noreturn, cold, format(printf, 2, 3))) static void sn_assert_failed_values(str where, const char *format, ...)
{
    static char text[4096];
    int n = snprintf(text, sizeof text, "%.*s: assertion failed: ", (int)where.len, (const char *)where.ptr);
    if (n > 0 && n < (int)sizeof text)
    {
        va_list args;
        va_start(args, format);
        vsnprintf(text + n, sizeof text - (size_t)n, format, args);
        va_end(args);
    }
    sn_panic((str){ (u8 *)text, (i64)strlen(text) });
}

// Never returns; its i64 result type gives both arms of sn_check's conditional the same type.
static i64 sn_check_failed(i64 index, i64 length)
{
    fflush(stdout);
    fprintf(stderr, "panic: index %lld out of range 0..%lld\n", (long long)index, (long long)length);
    exit(1);
}

// Bounds check: debug builds apply it to array, slice and list indices, and list.remove uses it in
// every build. It evaluates i and n once and yields i, so it can stand in for the index
// expression. One unsigned comparison rejects both negative and too-large indices. Debug builds
// redefine it to report the Snail line (DebugCheck in compiler/src/emit/emitter.snail).
#define sn_check(i, n) ({ i64 sn_i_ = (i64)(i); i64 sn_n_ = (i64)(n); (u64)sn_i_ < (u64)sn_n_ ? sn_i_ : sn_check_failed(sn_i_, sn_n_); })

// ---- Strings -----------------------------------------------------------------------------------

static bool sn_str_eq(str a, str b) { return a.len == b.len && memcmp(a.ptr, b.ptr, (size_t)a.len) == 0; }

// The byte order of two str, as memcmp gives it: below 0 when a comes first, a str that begins
// the other first.
static int sn_str_cmp(str a, str b)
{
    size_t n = (size_t)(a.len < b.len ? a.len : b.len);
    int c = n ? memcmp(a.ptr, b.ptr, n) : 0;
    return c != 0 ? c : a.len < b.len ? -1 : a.len > b.len;
}

// The shortest text that reads back as d, as Python writes a float: 0.1, 3.5, 100.0, 1e-05, nan,
// inf. single reads it back as an f32, which needs at most 9 digits; a double needs at most 17. Any
// decimal of at most 15 digits (6 for an f32) that reads back equals the value rounded to that many,
// and %g drops trailing zeros, so the first precision tried that reads back is the shortest.
static const char *sn_float_text(char *buf, double d, int single)
{
    if (d != d) return "nan";
    if (d == 1.0 / 0.0) return "inf";
    if (d == -1.0 / 0.0) return "-inf";
    for (int p = single ? 6 : 15; p <= (single ? 9 : 17); p++)
    {
        snprintf(buf, 32, "%.*g", p, d);
        double back = strtod(buf, 0);
        if (single ? (float)back == (float)d : back == d) break;
    }
    if (!strpbrk(buf, ".e")) strcat(buf, ".0");
    return buf;
}

// Bytes lo to hi, exclusive; not bounds-checked.
SN_INLINE str sn_str_slice(str s, i64 lo, i64 hi) { return (str){ s.ptr + lo, hi - lo }; }

// ---- split: the piece bounds a `for piece in text.split(...)` loop finds as it runs -------------
// A loop holds the start and end of the current piece and asks for the next pair, so the pieces
// are views into the text and nothing is allocated.

// The end of the piece that starts at from: the index of the next sep at or after from, or s.len.
// A one-byte separator is found with memchr. sep is not empty; the loop checks it first.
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

// Reversed, at a one-byte separator: the start of the piece that ends at to, one past the last
// sep before to, or 0.
SN_INLINE i64 sn_split_start(str s, u8 sep, i64 to)
{
    for (i64 i = to - 1; i >= 0; i--)
        if (s.ptr[i] == sep) return i + 1;
    return 0;
}

// The number of pieces a split at a one-byte separator gives: one more than the separators.
SN_INLINE i64 sn_split_count(str s, u8 sep)
{
    i64 n = 1;
    for (i64 i = 0; i < s.len; i++) n += s.ptr[i] == sep;
    return n;
}

// split() with no separator: runs of spaces, tabs, line breaks, vertical tabs and form feeds
// separate the pieces, and no piece is empty.
SN_INLINE bool sn_is_space(u8 c) { return c == ' ' || (c >= '\t' && c <= '\r'); }

// The first index at or after i that is not whitespace, and the first that is.
SN_INLINE i64 sn_space_end(str s, i64 i) { while (i < s.len && sn_is_space(s.ptr[i])) i++; return i; }
SN_INLINE i64 sn_word_end(str s, i64 i) { while (i < s.len && !sn_is_space(s.ptr[i])) i++; return i; }

// Reversed: the start of the run of whitespace, or of a word, that ends at i.
SN_INLINE i64 sn_space_start(str s, i64 i) { while (i > 0 && sn_is_space(s.ptr[i - 1])) i--; return i; }
SN_INLINE i64 sn_word_start(str s, i64 i) { while (i > 0 && !sn_is_space(s.ptr[i - 1])) i--; return i; }

// The number of words split() gives.
SN_INLINE i64 sn_word_count(str s)
{
    i64 n = 0;
    for (i64 i = sn_space_end(s, 0); i < s.len; i = sn_space_end(s, sn_word_end(s, i))) n++;
    return n;
}

// An optionally signed decimal integer after leading spaces and tabs. Parsing stops at the first
// non-digit; no digits gives 0. Overflow is not detected.
static i64 sn_parse_int(str s)
{
    i64 i = 0, value = 0;
    bool negative = false;
    while (i < s.len && (s.ptr[i] == ' ' || s.ptr[i] == '\t')) i++;
    if (i < s.len && (s.ptr[i] == '-' || s.ptr[i] == '+')) negative = s.ptr[i++] == '-';
    while (i < s.len && s.ptr[i] >= '0' && s.ptr[i] <= '9') value = value * 10 + (s.ptr[i++] - '0');
    return negative ? -value : value;
}

// A decimal number such as -1.5, 2e3 or .25 after leading white space; 0 when there is none.
// strtod needs a zero-terminated string, so only the first 63 bytes are considered.
static f64 sn_parse_float(str s)
{
    char buffer[64];
    i64 n = s.len < 63 ? s.len : 63;
    memcpy(buffer, s.ptr, (size_t)n);
    buffer[n] = 0;
    return strtod(buffer, NULL);
}

// read_line(): one line of stdin without its "\n" or "\r\n". The line lives in a buffer shared by
// every call, so it is valid only until the next call, and the function is not thread-safe.
// Returns false at end of input when nothing was read; a last line without a line break is still
// returned.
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

// Argument i, or an empty string when i is out of range.
static str sn_arg(int i)
{
    if (i < 0 || i >= sn_argc) return (str){ (u8 *)"", 0 };
    return (str){ (u8 *)sn_argv[i], (i64)strlen(sn_argv[i]) };
}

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

// now_ns(): a monotonic clock. The conversion uses double arithmetic because count * 1e9
// overflows 64-bit integers within minutes of boot.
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

// alloc(): zeroed memory aligned to a 64-byte cache line. The size is rounded up to a multiple of
// 64, at least 64, because aligned_alloc requires a multiple of the alignment. Panics when out of
// memory. Release with sn_free, since Windows memory from _aligned_malloc needs _aligned_free.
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
    return p;
}

static void sn_free(void *p)
{
#ifdef _WIN32
    _aligned_free(p);
#else
    free(p);
#endif
}

// alloc_large(): memory for large tables, on 2 MB pages instead of 4 KB ones when the OS allows
// it, so random accesses miss the TLB far less often. Falls back to ordinary pages; the memory is
// always zeroed. large_pages() reads sn_large_pages_active, set by the most recent call. Release
// with sn_free_large. See sn_argc before changing the declaration below.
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
    return p;
}

// 0x8000 is MEM_RELEASE.
static void sn_free_large(void *p)
{
    if (p) VirtualFree(p, 0, 0x8000);
}
#else
#include <sys/mman.h>

// Whether transparent huge pages are enabled at all: /sys/kernel/mm/transparent_hugepage/enabled
// reads "always [madvise] never" with the active mode in brackets.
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

// Linux: an anonymous mapping, which is zeroed, aligned to 2 MB and advised MADV_HUGEPAGE, so the
// kernel backs it with transparent huge pages as far as it can. large_pages() is true when huge
// pages are enabled and the advice was taken; the kernel does not promise every page. The mapping's
// start and length are kept just before the returned pointer, for sn_free_large.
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
    return p;
}

static void sn_free_large(void *p)
{
    if (p) munmap(((void **)p)[-1], ((size_t *)p)[-2]);
}
#endif

// ---- Threads -----------------------------------------------------------------------------------

// spawn() and join(). The start record is heap-allocated because it must outlive sn_spawn; the new
// thread frees it. Every thread gets a 16 MB stack on every platform, reserved as address space and
// committed only as it grows. The thread is returned as a u64 holding its HANDLE or pthread_t;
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

// cpu_count(): logical processors in every processor group; 0xFFFF is ALL_PROCESSOR_GROUPS.
static int sn_cpu_count(void) { return (int)GetActiveProcessorCount(0xFFFF); }
#else
#include <pthread.h>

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

// parse_hex(): hexadecimal digits after an optional 0x or 0X prefix, up to the first other
// character. Wraps modulo 2^64 on overflow.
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

#ifdef SN_HOT
// hot_point(): where a hot build loads the patches that have arrived (runtime/snail_hot.c).
void sn_hot_point(void);
// Counts the patches that replaced main; the loop of main's top level that main returned from to
// be called again as its new copy, or 0 (emit/hot_main.snail).
extern int sn_hot_main_gen;
extern int sn_hot_main_loop;
#endif

// Called first in main. stdout gets a 64 KB, fully buffered stream (see sn_print); the buffer is
// static because it must outlive every use of stdout.
static void sn_start(int argc, char **argv)
{
    sn_argc = argc;
    sn_argv = argv;
    static char out[1 << 16];
    setvbuf(stdout, out, _IOFBF, sizeof out);
}
