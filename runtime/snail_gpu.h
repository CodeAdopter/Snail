// Snail's prelude for GPU code: the counterpart of runtime/snail.h for the C the emitter writes
// for @kernel functions and the functions they call (compiler/src/emit/device.snail), which clang
// compiles for the NVPTX target with -ffreestanding. The GPU has no C library, so this file
// defines what the CPU's C gets from it: the math functions, and memcpy, memmove and memset
// through clang's builtins, which NVPTX expands inline.
//
// The math functions are accurate to a few ulp; tests/gpu_math measures each against the CPU's C
// library. Most f32 functions reduce the argument and evaluate the classic minimax polynomials
// (after Cephes). pow and hypot compute in f64, which makes the f32 result nearly always correctly
// rounded. The fast_ forms use the hardware's approximate instructions (ex2.approx, lg2.approx,
// sin.approx, cos.approx, tanh.approx, rsqrt.approx), which are several times faster but less
// accurate; docs/gpu.md lists their measured errors.
//
// Every definition is static or inline, so clang drops what the kernels do not use.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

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
typedef struct { u8 *ptr; i64 len; } str;

#define SN_INLINE static inline __attribute__((always_inline))

#define memcpy __builtin_memcpy
#define memmove __builtin_memmove
#define memset __builtin_memset

// ---- Bits, as in runtime/snail.h ---------------------------------------------------------------

SN_INLINE int sn_ctz(u64 x) { return (int)__builtin_ctzg(x, 64); }
SN_INLINE int sn_clz(u64 x) { return (int)__builtin_clzg(x, 64); }
SN_INLINE int sn_popcount(u64 x) { return (int)__builtin_popcountll(x); }
SN_INLINE bool sn_many(u64 x) { return (x & (x - 1)) != 0; }
#define sn_pop(p) ({ __typeof__(*(p)) *sn_p_ = (p); int sn_s_ = sn_ctz(*sn_p_); *sn_p_ &= *sn_p_ - 1; sn_s_; })
#define sn_min(a, b) ({ __auto_type sn_a_ = (a); __auto_type sn_b_ = (b); sn_a_ < sn_b_ ? sn_a_ : sn_b_; })
#define sn_max(a, b) ({ __auto_type sn_a_ = (a); __auto_type sn_b_ = (b); sn_a_ > sn_b_ ? sn_a_ : sn_b_; })
#define sn_abs(a) ({ __auto_type sn_a_ = (a); sn_a_ < 0 ? -sn_a_ : sn_a_; })

#define SN_HAS_PEXT 0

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

// ---- Failures ----------------------------------------------------------------------------------

// The GPU's printf, which the CUDA driver provides: the format, then a buffer holding the
// arguments, each aligned to its size. The driver writes what kernels print to the program's
// standard output when the launch's work is synchronized, a failed one included.
int vprintf(const char *format, const void *arguments);

// The block and thread a failure message names, as the arguments of its %u conversions.
typedef struct { u32 bx, by, bz, tx, ty, tz; } sn_gpu_place;

SN_INLINE sn_gpu_place sn_gpu_here(void)
{
    return (sn_gpu_place){ __nvvm_read_ptx_sreg_ctaid_x(), __nvvm_read_ptx_sreg_ctaid_y(),
        __nvvm_read_ptx_sreg_ctaid_z(), __nvvm_read_ptx_sreg_tid_x(), __nvvm_read_ptx_sreg_tid_y(),
        __nvvm_read_ptx_sreg_tid_z() };
}

// Set by the first thread of the module's launches to fail. Only that thread prints its message,
// as the CPU prints one, although many threads usually fail together. A failure leaves the CUDA
// context unusable, so the flag never needs clearing.
static u32 sn_gpu_failed;

SN_INLINE bool sn_gpu_first_failure(void) { return __atomic_exchange_n(&sn_gpu_failed, 1u, __ATOMIC_RELAXED) == 0; }

// The end of a failed thread. The first stops the launch with a trap once its message is printed.
// Any other waits for that trap: its own would stop the launch before the first one's message is
// out.
__attribute__((noreturn, cold)) static void sn_gpu_stop(bool first)
{
    if (first) __builtin_trap();
    for (;;)
        __nvvm_nanosleep(1000);
}

// A failed assert or a panic: prints "panic: " and the message, as the CPU does, with the block
// and thread that failed, then stops the kernel. The launch reports an error at the next
// synchronization.
__attribute__((noreturn, cold)) static void sn_gpu_fail(const char *message)
{
    bool first = sn_gpu_first_failure();
    if (first)
    {
        struct { const char *message; sn_gpu_place at; } args = { message, sn_gpu_here() };
        vprintf("panic: %s (block %u %u %u, thread %u %u %u)\n", &args);
    }
    sn_gpu_stop(first);
}

// A failed bounds check, in debug builds: the CPU's message, with the Snail line from the #line
// directives of the GPU C.
__attribute__((noreturn, cold)) static i64 sn_gpu_check_failed(i64 index, i64 length, const char *file, i32 line)
{
    bool first = sn_gpu_first_failure();
    if (first)
    {
        struct { i64 index, length; const char *file; i32 line; sn_gpu_place at; } args = { index, length, file,
            line, sn_gpu_here() };
        vprintf("panic: index %lld out of range 0..%lld at %s:%d (block %u %u %u, thread %u %u %u)\n", &args);
    }
    sn_gpu_stop(first);
}

#define sn_check(i, n) ({ i64 sn_i_ = (i64)(i); i64 sn_n_ = (i64)(n); (u64)sn_i_ < (u64)sn_n_ ? sn_i_ : sn_gpu_check_failed(sn_i_, sn_n_, __FILE__, __LINE__); })

// A pointer given to load_aligned or store_aligned that is not aligned to the vector's size, in
// debug builds.
__attribute__((noreturn, cold)) static void *sn_gpu_misaligned(u64 address, i64 bytes, const char *file, i32 line)
{
    bool first = sn_gpu_first_failure();
    if (first)
    {
        struct { u64 address; i64 bytes; const char *file; i32 line; sn_gpu_place at; } args = { address, bytes,
            file, line, sn_gpu_here() };
        vprintf("panic: address 0x%llx is not aligned to %lld bytes at %s:%d (block %u %u %u, thread %u %u %u)\n", &args);
    }
    sn_gpu_stop(first);
}

#define sn_check_aligned(p, bytes) ({ void *sn_p_ = (void *)(p); ((u64)sn_p_ & (u64)((bytes) - 1)) == 0 ? sn_p_ : sn_gpu_misaligned((u64)sn_p_, (bytes), __FILE__, __LINE__); })

// ---- Threads, blocks and warps -----------------------------------------------------------------

// The launch's dynamic shared memory, which shared_memory[T]() points at.
extern __attribute__((address_space(3))) u8 sn_gpu_dynamic_shared_bytes[] __attribute__((aligned(16)));
SN_INLINE void *sn_gpu_dynamic_shared(void) { return (void *)sn_gpu_dynamic_shared_bytes; }

// warp_shuffle and its xor, down and up forms over the full warp, for 32- and 64-bit integers
// and floats; a 64-bit value moves as two 32-bit halves. The last argument of the intrinsics is
// the lane clamp for a 32-lane segment: 31, or 0 for up.
#define SN_GPU_SHUFFLES(KIND, INTRINSIC, CLAMP) \
    SN_INLINE i32 sn_gpu_shuffle_##KIND##_i32(i32 v, i32 x) { return INTRINSIC##_i32(0xFFFFFFFFu, v, x, CLAMP); } \
    SN_INLINE u32 sn_gpu_shuffle_##KIND##_u32(u32 v, i32 x) { return (u32)INTRINSIC##_i32(0xFFFFFFFFu, (i32)v, x, CLAMP); } \
    SN_INLINE f32 sn_gpu_shuffle_##KIND##_f32(f32 v, i32 x) { return INTRINSIC##_f32(0xFFFFFFFFu, v, x, CLAMP); } \
    SN_INLINE u64 sn_gpu_shuffle_##KIND##_u64(u64 v, i32 x) \
    { \
        u32 lo = (u32)INTRINSIC##_i32(0xFFFFFFFFu, (i32)(u32)v, x, CLAMP); \
        u32 hi = (u32)INTRINSIC##_i32(0xFFFFFFFFu, (i32)(u32)(v >> 32), x, CLAMP); \
        return (u64)hi << 32 | lo; \
    } \
    SN_INLINE i64 sn_gpu_shuffle_##KIND##_i64(i64 v, i32 x) { return (i64)sn_gpu_shuffle_##KIND##_u64((u64)v, x); } \
    SN_INLINE f64 sn_gpu_shuffle_##KIND##_f64(f64 v, i32 x) \
    { \
        return __builtin_bit_cast(f64, sn_gpu_shuffle_##KIND##_u64(__builtin_bit_cast(u64, v), x)); \
    }

SN_GPU_SHUFFLES(idx, __nvvm_shfl_sync_idx, 31)
SN_GPU_SHUFFLES(xor, __nvvm_shfl_sync_bfly, 31)
SN_GPU_SHUFFLES(down, __nvvm_shfl_sync_down, 31)
SN_GPU_SHUFFLES(up, __nvvm_shfl_sync_up, 0)

// shared_copy_async: queues a copy of 16 bytes from GPU memory to shared memory that the thread
// does not wait for (cp.async, sm_80 and later). Only the first `valid` bytes are read; the rest
// of the 16 are written as zero, so a copy that reaches past the end of its source reads nothing
// there. shared_copy_commit ends a group of queued copies, and shared_copy_wait(n) waits until
// at most the thread's n latest groups are still copying. Both addresses are multiples of 16.
#if !defined(SN_GPU_ARCH) || SN_GPU_ARCH >= 80
SN_INLINE void sn_gpu_copy_async(void *to, const void *from, u32 valid)
{
    __attribute__((address_space(3))) u8 *s = (__attribute__((address_space(3))) u8 *)to;
    __asm__ volatile("cp.async.cg.shared.global [%0], [%1], 16, %2;" : : "l"(s), "l"(from), "r"(valid) : "memory");
}

SN_INLINE void sn_gpu_copy_commit(void) { __asm__ volatile("cp.async.commit_group;" : : : "memory"); }

#define sn_gpu_copy_wait(pending) ({ __asm__ volatile("cp.async.wait_group " #pending ";" : : : "memory"); })
#else
__attribute__((error("shared_copy_async needs sm_80 or later, and this program's GPU code is also built for an "
    "older architecture: put it under `if gpu_arch() >= 80`, or set gpu_arch = \"sm_80\""))) void
    sn_gpu_copy_unavailable(void);
#define sn_gpu_copy_async(to, from, valid) sn_gpu_copy_unavailable()
#define sn_gpu_copy_commit() sn_gpu_copy_unavailable()
#define sn_gpu_copy_wait(pending) sn_gpu_copy_unavailable()
#endif

// ---- Math helpers ------------------------------------------------------------------------------

SN_INLINE u32 sn_gpu_bits(f32 x) { return __builtin_bit_cast(u32, x); }
SN_INLINE f32 sn_gpu_float(u32 b) { return __builtin_bit_cast(f32, b); }
SN_INLINE u64 sn_gpu_bits64(f64 x) { return __builtin_bit_cast(u64, x); }
SN_INLINE f64 sn_gpu_double(u64 b) { return __builtin_bit_cast(f64, b); }

#define SN_GPU_INF __builtin_inff()
#define SN_GPU_NAN __builtin_nanf("")
#define SN_GPU_PI 3.14159265358979323846f
#define SN_GPU_PIO2 1.57079632679489661923f
#define SN_GPU_PIO4 0.785398163397448309616f

// x * 2^n for a normal x near 1, rounded once: the optional first scaling of x is exact, and the
// final factor is a normal power of two.
SN_INLINE f32 sn_gpu_scale(f32 x, i32 n)
{
    if (n > 127)
    {
        x *= 0x1p64f;
        n -= 64;
    }
    if (n < -125)
    {
        x *= 0x1p-100f;
        n += 100;
    }
    return x * sn_gpu_float((u32)(n + 127) << 23);
}

SN_INLINE f64 sn_gpu_scale64(f64 x, i32 n)
{
    if (n > 1023)
    {
        x *= 0x1p512;
        n -= 512;
    }
    if (n < -1021)
    {
        x *= 0x1p-600;
        n += 600;
    }
    return x * sn_gpu_double((u64)(n + 1023) << 52);
}

// ---- exp ---------------------------------------------------------------------------------------

// e^r for |r| <= ln2 / 2 (Cephes expf).
SN_INLINE f32 sn_gpu_exp_poly(f32 r)
{
    f32 p = 1.9875691500e-4f;
    p = __builtin_fmaf(p, r, 1.3981999507e-3f);
    p = __builtin_fmaf(p, r, 8.3334519073e-3f);
    p = __builtin_fmaf(p, r, 4.1665795894e-2f);
    p = __builtin_fmaf(p, r, 1.6666665459e-1f);
    p = __builtin_fmaf(p, r, 5.0000001201e-1f);
    return __builtin_fmaf(p, r * r, r) + 1.0f;
}

static f32 sn_gpu_expf(f32 x)
{
    if (x != x) return x;
    if (x > 88.72283935546875f) return SN_GPU_INF;
    if (x < -103.97208404541015625f) return 0.0f;
    // x = n ln2 + r; ln2 is split (Cody and Waite) so that n * ln2_hi is exact.
    f32 n = __builtin_rintf(x * 1.44269504088896341f);
    f32 r = __builtin_fmaf(n, -0.693359375f, x);
    r = __builtin_fmaf(n, 2.12194440e-4f, r);
    return sn_gpu_scale(sn_gpu_exp_poly(r), (i32)n);
}

static f32 sn_gpu_exp2f(f32 x)
{
    if (x != x) return x;
    if (x >= 128.0f) return SN_GPU_INF;
    if (x < -150.0f) return 0.0f;
    f32 n = __builtin_rintf(x);
    return sn_gpu_scale(sn_gpu_exp_poly((x - n) * 0.693147180559945309f), (i32)n);
}

// e^r for |r| <= ln2 / 2 in f64, by the Taylor series to r^13; the next term is below 2^-57.
SN_INLINE f64 sn_gpu_exp_series(f64 r)
{
    f64 p = 1.0 / 6227020800.0;
    p = __builtin_fma(p, r, 1.0 / 479001600.0);
    p = __builtin_fma(p, r, 1.0 / 39916800.0);
    p = __builtin_fma(p, r, 1.0 / 3628800.0);
    p = __builtin_fma(p, r, 1.0 / 362880.0);
    p = __builtin_fma(p, r, 1.0 / 40320.0);
    p = __builtin_fma(p, r, 1.0 / 5040.0);
    p = __builtin_fma(p, r, 1.0 / 720.0);
    p = __builtin_fma(p, r, 1.0 / 120.0);
    p = __builtin_fma(p, r, 1.0 / 24.0);
    p = __builtin_fma(p, r, 1.0 / 6.0);
    p = __builtin_fma(p, r, 0.5);
    p = __builtin_fma(p, r, 1.0);
    return __builtin_fma(p, r, 1.0);
}

static f64 sn_gpu_exp(f64 x)
{
    if (x != x) return x;
    if (x > 709.782712893383996843) return __builtin_inf();
    if (x < -745.13321910194110842) return 0.0;
    // ln2 split as in fdlibm: n * ln2_hi is exact for |n| < 2048.
    f64 n = __builtin_rint(x * 1.44269504088896340736);
    f64 r = __builtin_fma(n, -6.93147180369123816490e-01, x);
    r = __builtin_fma(n, -1.90821492927058770002e-10, r);
    return sn_gpu_scale64(sn_gpu_exp_series(r), (i32)n);
}

static f64 sn_gpu_exp2(f64 x)
{
    if (x != x) return x;
    if (x >= 1024.0) return __builtin_inf();
    if (x < -1075.0) return 0.0;
    f64 n = __builtin_rint(x);
    return sn_gpu_scale64(sn_gpu_exp_series((x - n) * 0.693147180559945309417), (i32)n);
}

// ---- log ---------------------------------------------------------------------------------------

// Returns the correction y in log(1 + f) ~ f + y (Cephes logf), where a finite x > 0 is split into
// 2^e * (1 + f) with 1 + f in [sqrt(1/2), sqrt(2)); e and f are stored. A subnormal x is scaled up
// first.
SN_INLINE f32 sn_gpu_log_parts(f32 x, i32 *e, f32 *f)
{
    i32 k = 0;
    if (x < 0x1p-126f)
    {
        x *= 0x1p23f;
        k = -23;
    }
    u32 b = sn_gpu_bits(x);
    k += (i32)((b >> 23) & 0xFF) - 126;
    f32 m = sn_gpu_float((b & 0x007FFFFFu) | 0x3F000000u);   // in [0.5, 1)
    if (m < 0.70710678118654752440f)
    {
        k -= 1;
        m = m + m - 1.0f;
    }
    else
        m = m - 1.0f;
    f32 z = m * m;
    f32 y = 7.0376836292e-2f;
    y = __builtin_fmaf(y, m, -1.1514610310e-1f);
    y = __builtin_fmaf(y, m, 1.1676998740e-1f);
    y = __builtin_fmaf(y, m, -1.2420140846e-1f);
    y = __builtin_fmaf(y, m, 1.4249322787e-1f);
    y = __builtin_fmaf(y, m, -1.6668057665e-1f);
    y = __builtin_fmaf(y, m, 2.0000714765e-1f);
    y = __builtin_fmaf(y, m, -2.4999993993e-1f);
    y = __builtin_fmaf(y, m, 3.3333331174e-1f);
    y = y * m * z;
    y = __builtin_fmaf(-0.5f, z, y);
    *e = k;
    *f = m;
    return y;
}

// C's special cases of log: NaN and +inf return x, a negative x gives NaN, and a zero gives -inf.
#define SN_GPU_LOG_SPECIAL(x) \
    if ((x) != (x) || (x) == SN_GPU_INF) return (x); \
    if ((x) < 0.0f) return SN_GPU_NAN; \
    if ((x) == 0.0f) return -SN_GPU_INF;

static f32 sn_gpu_logf(f32 x)
{
    SN_GPU_LOG_SPECIAL(x)
    i32 e;
    f32 f;
    f32 y = sn_gpu_log_parts(x, &e, &f);
    f32 fe = (f32)e;
    y = __builtin_fmaf(fe, -2.12194440e-4f, y);
    return __builtin_fmaf(fe, 0.693359375f, f + y);
}

// e + log2(1 + f), so a power of two gives its exponent exactly.
static f32 sn_gpu_log2f(f32 x)
{
    SN_GPU_LOG_SPECIAL(x)
    i32 e;
    f32 f;
    f32 y = sn_gpu_log_parts(x, &e, &f);
    return __builtin_fmaf(f + y, 1.44269504088896341f, (f32)e);
}

// Cephes log10f: log10(2) and log10(e) split into a short high part and a low part.
static f32 sn_gpu_log10f(f32 x)
{
    SN_GPU_LOG_SPECIAL(x)
    i32 e;
    f32 f;
    f32 y = sn_gpu_log_parts(x, &e, &f);
    f32 fe = (f32)e;
    f32 z = y * 7.00731903251827651129e-4f;
    z = __builtin_fmaf(f, 7.00731903251827651129e-4f, z);
    z = __builtin_fmaf(fe, 2.48745663981195213739e-4f, z);
    z = __builtin_fmaf(y, 4.3359375e-1f, z);
    z = __builtin_fmaf(f, 4.3359375e-1f, z);
    return __builtin_fmaf(fe, 3.0078125e-1f, z);
}

// Returns log(m) in f64, where a finite x > 0 is split into 2^e * m with m in [sqrt(1/2), sqrt(2));
// e is stored. log(m) = 2 atanh(s) = 2 (s + s^3/3 + s^5/5 + ...) with s = (m - 1) / (m + 1), |s| <=
// 0.1716, summed to s^23.
SN_INLINE f64 sn_gpu_log_m(f64 x, i32 *e)
{
    i32 k = 0;
    if (x < 0x1p-1022)
    {
        x *= 0x1p54;
        k = -54;
    }
    u64 b = sn_gpu_bits64(x);
    k += (i32)((b >> 52) & 0x7FF) - 1022;
    f64 m = sn_gpu_double((b & 0x000FFFFFFFFFFFFFull) | 0x3FE0000000000000ull);   // in [0.5, 1)
    if (m < 0.70710678118654752440)
    {
        k -= 1;
        m = m + m;
    }
    f64 s = (m - 1.0) / (m + 1.0);
    f64 z = s * s;
    f64 p = 1.0 / 23.0;
    p = __builtin_fma(p, z, 1.0 / 21.0);
    p = __builtin_fma(p, z, 1.0 / 19.0);
    p = __builtin_fma(p, z, 1.0 / 17.0);
    p = __builtin_fma(p, z, 1.0 / 15.0);
    p = __builtin_fma(p, z, 1.0 / 13.0);
    p = __builtin_fma(p, z, 1.0 / 11.0);
    p = __builtin_fma(p, z, 1.0 / 9.0);
    p = __builtin_fma(p, z, 1.0 / 7.0);
    p = __builtin_fma(p, z, 1.0 / 5.0);
    p = __builtin_fma(p, z, 1.0 / 3.0);
    *e = k;
    return __builtin_fma(2.0 * s, z * p, 2.0 * s);
}

#define SN_GPU_LOG64_SPECIAL(x) \
    if ((x) != (x) || (x) == __builtin_inf()) return (x); \
    if ((x) < 0.0) return __builtin_nan(""); \
    if ((x) == 0.0) return -__builtin_inf();

static f64 sn_gpu_log(f64 x)
{
    SN_GPU_LOG64_SPECIAL(x)
    i32 e;
    f64 l = sn_gpu_log_m(x, &e);
    f64 fe = (f64)e;
    return __builtin_fma(fe, 6.93147180369123816490e-01, __builtin_fma(fe, 1.90821492927058770002e-10, l));
}

static f64 sn_gpu_log2(f64 x)
{
    SN_GPU_LOG64_SPECIAL(x)
    i32 e;
    f64 l = sn_gpu_log_m(x, &e);
    return __builtin_fma(l, 1.44269504088896340736, (f64)e);
}

static f64 sn_gpu_log10(f64 x)
{
    SN_GPU_LOG64_SPECIAL(x)
    i32 e;
    f64 l = sn_gpu_log_m(x, &e);
    return __builtin_fma((f64)e, 0.301029995663981195214, l * 0.434294481903251827651);
}

// ---- pow and hypot, through f64 ----------------------------------------------------------------

// These return true if `y` is an integer, and if it is an odd one.
SN_INLINE bool sn_gpu_is_integer(f32 y) { return __builtin_truncf(y) == y; }
SN_INLINE bool sn_gpu_is_odd(f32 y) { return __builtin_fabsf(y) < 0x1p24f && sn_gpu_is_integer(y) && ((i32)y & 1); }

// Computes C's `powf`: its special cases (C17 F.10.4.4), then 2^(y log2 |x|) in f64.
static f32 sn_gpu_powf(f32 x, f32 y)
{
    if (y == 0.0f || x == 1.0f) return 1.0f;
    if (x != x || y != y) return x + y;
    f32 ax = __builtin_fabsf(x), ay = __builtin_fabsf(y);
    bool odd = sn_gpu_is_odd(y);
    bool negative = sn_gpu_bits(x) >> 31;
    if (ay == SN_GPU_INF)
    {
        if (ax == 1.0f) return 1.0f;
        return (ax < 1.0f) == (y < 0.0f) ? SN_GPU_INF : 0.0f;
    }
    if (ax == 0.0f || ax == SN_GPU_INF)
    {
        // x is zero or infinite: the result is 0 or inf, negative only when x is negative and y is
        // an odd integer.
        f32 size = (ax == 0.0f) == (y < 0.0f) ? SN_GPU_INF : 0.0f;
        return negative && odd ? -size : size;
    }
    if (negative && !sn_gpu_is_integer(y)) return SN_GPU_NAN;
    f64 t = (f64)y * sn_gpu_log2((f64)ax);
    t = t > 1100.0 ? 1100.0 : t < -1100.0 ? -1100.0 : t;
    f32 r = (f32)sn_gpu_exp2(t);
    return negative && odd ? -r : r;
}

static f32 sn_gpu_hypotf(f32 x, f32 y)
{
    f32 ax = __builtin_fabsf(x), ay = __builtin_fabsf(y);
    if (ax == SN_GPU_INF || ay == SN_GPU_INF) return SN_GPU_INF;
    return (f32)__builtin_sqrt((f64)ax * ax + (f64)ay * ay);
}

// ---- sin, cos, tan -----------------------------------------------------------------------------

// These return sin(x) and cos(x) for |x| <= pi / 4 (Cephes sinf and cosf).
SN_INLINE f32 sn_gpu_sin_poly(f32 x)
{
    f32 z = x * x;
    f32 p = -1.9515295891e-4f;
    p = __builtin_fmaf(p, z, 8.3321608736e-3f);
    p = __builtin_fmaf(p, z, -1.6666654611e-1f);
    return __builtin_fmaf(p * z, x, x);
}

SN_INLINE f32 sn_gpu_cos_poly(f32 x)
{
    f32 z = x * x;
    f32 p = 2.443315711809948e-5f;
    p = __builtin_fmaf(p, z, -1.388731625493765e-3f);
    p = __builtin_fmaf(p, z, 4.166664568298827e-2f);
    return __builtin_fmaf(p * z, z, __builtin_fmaf(-0.5f, z, 1.0f));
}

// The first 256 bits of the fraction of 2/pi, 32 to a word (computed with mpmath; the same bits
// as fdlibm's ipio2 table).
static const u32 sn_gpu_two_over_pi[8] = { 0xA2F9836Eu, 0x4E441529u, 0xFC2757D1u, 0xF534DDC0u, 0xDB629599u,
    0x3C439041u, 0xFE5163ABu, 0xDEBBC561u };

// Payne and Hanek's reduction of |x|, exact for every finite |x| > pi/4 (sn_gpu_reduce returns
// smaller x unchanged): |x| = m * 2^e with an integer m below 2^24, so |x| * 2/pi mod 4 needs
// only the 96 bits of 2/pi from bit e - 1 on (the bits before it make multiples of 4). With W
// those 96 bits as an integer, m * W is a fixed-point number with 94 fraction bits.
SN_INLINE i32 sn_gpu_reduce_large(f32 x, f32 *r)
{
    u32 b = sn_gpu_bits(x) & 0x7FFFFFFFu;
    i32 e = (i32)(b >> 23) - 150;
    u64 m = (b & 0x007FFFFFu) | 0x00800000u;
    i32 start = e - 1;  // the first bit of 2/pi used: bit 1 is the first after the point
    unsigned __int128 w;
    if (start >= 1)
    {
        i32 word = (start - 1) / 32, offset = (start - 1) % 32;
        unsigned __int128 a = (unsigned __int128)sn_gpu_two_over_pi[word] << 96
            | (unsigned __int128)sn_gpu_two_over_pi[word + 1] << 64
            | (unsigned __int128)sn_gpu_two_over_pi[word + 2] << 32 | sn_gpu_two_over_pi[word + 3];
        w = (a << offset) >> 32;
    }
    else
    {
        // The bits before the binary point belong to 2/pi's integer part, which is 0.
        unsigned __int128 a = (unsigned __int128)sn_gpu_two_over_pi[0] << 96
            | (unsigned __int128)sn_gpu_two_over_pi[1] << 64
            | (unsigned __int128)sn_gpu_two_over_pi[2] << 32 | sn_gpu_two_over_pi[3];
        w = a >> (32 + 1 - start);
    }
    unsigned __int128 p = (unsigned __int128)m * w;
    i32 q = (i32)(p >> 94) & 3;
    u64 fraction = (u64)(p >> 30);  // the top 64 of the 94 fraction bits
    // A fraction of a half or more rounds q up, leaving a negative r.
    f32 f;
    if (fraction >> 63)
    {
        q = (q + 1) & 3;
        f = -(f32)(0 - fraction) * 0x1p-64f;
    }
    else
        f = (f32)fraction * 0x1p-64f;
    // f * pi/2, with pi/2 as a sum of two f32.
    *r = __builtin_fmaf(f, 1.57079637050628662109f, f * -4.37113900018624283e-8f);
    return q;
}

// x reduced to r in [-pi/4, pi/4] with x = r + q * pi/2; returns q mod 4. Larger arguments use
// Payne and Hanek's reduction, which is exact. Cody and Waite's, with pi/2 in three f32 parts, is
// shorter but loses a few ulp when r is far smaller than x; code that needs speed more than
// accuracy uses fast_sin and fast_cos.
SN_INLINE i32 sn_gpu_reduce(f32 x, f32 *r)
{
    if (__builtin_fabsf(x) <= SN_GPU_PIO4)
    {
        *r = x;
        return 0;
    }
    i32 q = sn_gpu_reduce_large(x, r);
    // The reduction was of |x|, so a negative x is -r + (-q) pi/2.
    if (x < 0.0f)
    {
        *r = -*r;
        q = (0 - q) & 3;
    }
    return q;
}

static f32 sn_gpu_sinf(f32 x)
{
    if (x != x || __builtin_fabsf(x) == SN_GPU_INF) return SN_GPU_NAN;
    f32 r;
    i32 q = sn_gpu_reduce(x, &r);
    f32 s = (q & 1) ? sn_gpu_cos_poly(r) : sn_gpu_sin_poly(r);
    return (q & 2) ? -s : s;
}

static f32 sn_gpu_cosf(f32 x)
{
    if (x != x || __builtin_fabsf(x) == SN_GPU_INF) return SN_GPU_NAN;
    f32 r;
    i32 q = sn_gpu_reduce(x, &r);
    f32 c = (q & 1) ? sn_gpu_sin_poly(r) : sn_gpu_cos_poly(r);
    return ((q + 1) & 2) ? -c : c;
}

// Returns tan(r) for |r| <= pi/4 by its own polynomial (Cephes tanf). In an odd quadrant, tan is
// -1/tan(r).
static f32 sn_gpu_tanf(f32 x)
{
    if (x != x || __builtin_fabsf(x) == SN_GPU_INF) return SN_GPU_NAN;
    f32 r;
    i32 q = sn_gpu_reduce(x, &r);
    f32 z = r * r;
    f32 p = 9.38540185543e-3f;
    p = __builtin_fmaf(p, z, 3.11992232697e-3f);
    p = __builtin_fmaf(p, z, 2.44301354525e-2f);
    p = __builtin_fmaf(p, z, 5.34112807005e-2f);
    p = __builtin_fmaf(p, z, 1.33387994085e-1f);
    p = __builtin_fmaf(p, z, 3.33331568548e-1f);
    f32 t = __builtin_fmaf(p * z, r, r);
    return (q & 1) ? -1.0f / t : t;
}

// ---- asin, acos, atan, atan2 -------------------------------------------------------------------

// Returns asin(a) for 0 <= a <= 1 (Cephes asinf).
SN_INLINE f32 sn_gpu_asin_positive(f32 a)
{
    bool large = a > 0.5f;
    f32 z = large ? 0.5f * (1.0f - a) : a * a;
    f32 x = large ? __builtin_sqrtf(z) : a;
    f32 p = 4.2163199048e-2f;
    p = __builtin_fmaf(p, z, 2.4181311049e-2f);
    p = __builtin_fmaf(p, z, 4.5470025998e-2f);
    p = __builtin_fmaf(p, z, 7.4953002686e-2f);
    p = __builtin_fmaf(p, z, 1.6666752422e-1f);
    f32 y = __builtin_fmaf(p * z, x, x);
    return large ? SN_GPU_PIO2 - (y + y) : y;
}

static f32 sn_gpu_asinf(f32 x)
{
    f32 a = __builtin_fabsf(x);
    if (!(a <= 1.0f)) return SN_GPU_NAN;
    f32 y = sn_gpu_asin_positive(a);
    return x < 0.0f ? -y : y;
}

static f32 sn_gpu_acosf(f32 x)
{
    if (!(__builtin_fabsf(x) <= 1.0f)) return SN_GPU_NAN;
    if (x < -0.5f) return SN_GPU_PI - 2.0f * sn_gpu_asin_positive(__builtin_sqrtf(0.5f * (1.0f + x)));
    if (x > 0.5f) return 2.0f * sn_gpu_asin_positive(__builtin_sqrtf(0.5f * (1.0f - x)));
    return SN_GPU_PIO2 - sn_gpu_asinf(x);
}

// Returns atan(a) for a >= 0 (Cephes atanf). Above tan(3 pi / 8) it uses atan(a) = pi/2 +
// atan(-1/a), and above tan(pi / 8) otherwise atan(a) = pi/4 + atan((a - 1) / (a + 1)), so the
// polynomial's argument stays within tan(pi / 8).
SN_INLINE f32 sn_gpu_atan_positive(f32 a)
{
    f32 base = 0.0f;
    f32 x = a;
    if (a > 2.414213562373095f)
    {
        base = SN_GPU_PIO2;
        x = -1.0f / a;
    }
    else if (a > 0.4142135623730950f)
    {
        base = SN_GPU_PIO4;
        x = (a - 1.0f) / (a + 1.0f);
    }
    f32 z = x * x;
    f32 p = 8.05374449538e-2f;
    p = __builtin_fmaf(p, z, -1.38776856032e-1f);
    p = __builtin_fmaf(p, z, 1.99777106478e-1f);
    p = __builtin_fmaf(p, z, -3.33329491539e-1f);
    return base + __builtin_fmaf(p * z, x, x);
}

static f32 sn_gpu_atanf(f32 x)
{
    if (x != x) return x;
    f32 y = sn_gpu_atan_positive(__builtin_fabsf(x));
    return x < 0.0f ? -y : y;
}

// Computes C's `atan2f` with its special cases (C17 F.10.1.4), signed zeros included.
static f32 sn_gpu_atan2f(f32 y, f32 x)
{
    if (x != x || y != y) return x + y;
    bool left = sn_gpu_bits(x) >> 31;
    bool down = sn_gpu_bits(y) >> 31;
    f32 ax = __builtin_fabsf(x), ay = __builtin_fabsf(y);
    f32 r;
    if (ay == 0.0f)
        r = left ? SN_GPU_PI : 0.0f;
    else if (ax == SN_GPU_INF)
        r = ay == SN_GPU_INF ? (left ? 3.0f * SN_GPU_PIO4 : SN_GPU_PIO4) : (left ? SN_GPU_PI : 0.0f);
    else if (ay == SN_GPU_INF || ax == 0.0f)
        r = SN_GPU_PIO2;
    else
    {
        f32 a = sn_gpu_atan_positive(ay / ax);
        r = left ? SN_GPU_PI - a : a;
    }
    return down ? -r : r;
}

// ---- sinh, cosh, tanh --------------------------------------------------------------------------

// e^x / 2, computed as expf with the power of two one less, so it stays finite up to x = 89.41
// while e^x overflows above 88.72.
SN_INLINE f32 sn_gpu_exp_half(f32 x)
{
    if (x > 89.41598629223294f) return SN_GPU_INF;
    f32 n = __builtin_rintf(x * 1.44269504088896341f);
    f32 r = __builtin_fmaf(n, -0.693359375f, x);
    r = __builtin_fmaf(n, 2.12194440e-4f, r);
    return sn_gpu_scale(sn_gpu_exp_poly(r), (i32)n - 1);
}

static f32 sn_gpu_sinhf(f32 x)
{
    f32 a = __builtin_fabsf(x);
    f32 r;
    if (a != a) return x;
    if (a > 88.0f)
        r = sn_gpu_exp_half(a);
    else if (a > 1.0f)
    {
        f32 e = sn_gpu_expf(a);
        r = 0.5f * e - 0.5f / e;
    }
    else
    {
        // Cephes sinhf.
        f32 z = a * a;
        f32 p = 2.03721912945e-4f;
        p = __builtin_fmaf(p, z, 8.33028376239e-3f);
        p = __builtin_fmaf(p, z, 1.66667160211e-1f);
        r = __builtin_fmaf(p * z, a, a);
    }
    return x < 0.0f ? -r : r;
}

static f32 sn_gpu_coshf(f32 x)
{
    f32 a = __builtin_fabsf(x);
    if (a > 88.0f) return sn_gpu_exp_half(a);
    f32 e = sn_gpu_expf(a);
    return 0.5f * e + 0.5f / e;
}

static f32 sn_gpu_tanhf(f32 x)
{
    f32 a = __builtin_fabsf(x);
    f32 r;
    if (a != a) return x;
    if (a > 9.01f)
        r = 1.0f;
    else if (a >= 0.625f)
        r = 1.0f - 2.0f / (sn_gpu_expf(a + a) + 1.0f);
    else
    {
        // Cephes tanhf.
        f32 z = a * a;
        f32 p = -5.70498872745e-3f;
        p = __builtin_fmaf(p, z, 2.06390887954e-2f);
        p = __builtin_fmaf(p, z, -5.37397155531e-2f);
        p = __builtin_fmaf(p, z, 1.33314422036e-1f);
        p = __builtin_fmaf(p, z, -3.33332819422e-1f);
        r = __builtin_fmaf(p * z, a, a);
    }
    return x < 0.0f ? -r : r;
}

// ---- erf ---------------------------------------------------------------------------------------

// erf after N. Juffa's minimax approximations: for |x| below 0.921875 an odd polynomial, and from
// there up 1 - e^p(|x|) with the sign of x.
static f32 sn_gpu_erff(f32 x)
{
    f32 t = __builtin_fabsf(x);
    f32 s = x * x;
    f32 r;
    if (t >= 0.921875f)
    {
        r = __builtin_fmaf(-1.72853470e-5f, t, 3.83197126e-4f);
        f32 u = __builtin_fmaf(-3.88396438e-3f, t, 2.42546219e-2f);
        r = __builtin_fmaf(r, s, u);
        r = __builtin_fmaf(r, t, -1.06777877e-1f);
        r = __builtin_fmaf(r, t, -6.34846687e-1f);
        r = __builtin_fmaf(r, t, -1.28717512e-1f);
        r = __builtin_fmaf(r, t, -t);
        r = 1.0f - sn_gpu_expf(r);
        return __builtin_copysignf(r, x);
    }
    r = -5.96761703e-4f;
    r = __builtin_fmaf(r, s, 4.99119423e-3f);
    r = __builtin_fmaf(r, s, -2.67681349e-2f);
    r = __builtin_fmaf(r, s, 1.12819925e-1f);
    r = __builtin_fmaf(r, s, -3.76125336e-1f);
    r = __builtin_fmaf(r, s, 1.28379166e-1f);
    return __builtin_fmaf(r, x, x);
}

// ---- fmod, exact -------------------------------------------------------------------------------

// Returns the remainder of `x / y` by repeated subtraction of the significands (after musl's
// fmodf), so the result is exact, as C requires.
static f32 sn_gpu_fmodf(f32 x, f32 y)
{
    u32 ux = sn_gpu_bits(x), uy = sn_gpu_bits(y);
    i32 ex = (ux >> 23) & 0xFF, ey = (uy >> 23) & 0xFF;
    u32 sx = ux & 0x80000000u;
    if ((uy << 1) == 0 || y != y || ex == 0xFF) return (x * y) / (x * y);
    if ((ux << 1) <= (uy << 1)) return (ux << 1) == (uy << 1) ? 0.0f * x : x;
    u32 i;
    if (!ex)
    {
        for (i = ux << 9; (i >> 31) == 0; ex--, i <<= 1) {}
        ux <<= -ex + 1;
    }
    else
    {
        ux &= 0xFFFFFFFFu >> 9;
        ux |= 1u << 23;
    }
    if (!ey)
    {
        for (i = uy << 9; (i >> 31) == 0; ey--, i <<= 1) {}
        uy <<= -ey + 1;
    }
    else
    {
        uy &= 0xFFFFFFFFu >> 9;
        uy |= 1u << 23;
    }
    for (; ex > ey; ex--)
    {
        i = ux - uy;
        if ((i >> 31) == 0)
        {
            if (i == 0) return 0.0f * x;
            ux = i;
        }
        ux <<= 1;
    }
    i = ux - uy;
    if ((i >> 31) == 0)
    {
        if (i == 0) return 0.0f * x;
        ux = i;
    }
    for (; (ux >> 23) == 0; ux <<= 1, ex--) {}
    if (ex > 0)
    {
        ux -= 1u << 23;
        ux |= (u32)ex << 23;
    }
    else
        ux >>= -ex + 1;
    return sn_gpu_float(ux | sx);
}

static f64 sn_gpu_fmod(f64 x, f64 y)
{
    u64 ux = sn_gpu_bits64(x), uy = sn_gpu_bits64(y);
    i32 ex = (ux >> 52) & 0x7FF, ey = (uy >> 52) & 0x7FF;
    u64 sx = ux & 0x8000000000000000ull;
    if ((uy << 1) == 0 || y != y || ex == 0x7FF) return (x * y) / (x * y);
    if ((ux << 1) <= (uy << 1)) return (ux << 1) == (uy << 1) ? 0.0 * x : x;
    u64 i;
    if (!ex)
    {
        for (i = ux << 12; (i >> 63) == 0; ex--, i <<= 1) {}
        ux <<= -ex + 1;
    }
    else
    {
        ux &= 0xFFFFFFFFFFFFFFFFull >> 12;
        ux |= 1ull << 52;
    }
    if (!ey)
    {
        for (i = uy << 12; (i >> 63) == 0; ey--, i <<= 1) {}
        uy <<= -ey + 1;
    }
    else
    {
        uy &= 0xFFFFFFFFFFFFFFFFull >> 12;
        uy |= 1ull << 52;
    }
    for (; ex > ey; ex--)
    {
        i = ux - uy;
        if ((i >> 63) == 0)
        {
            if (i == 0) return 0.0 * x;
            ux = i;
        }
        ux <<= 1;
    }
    i = ux - uy;
    if ((i >> 63) == 0)
    {
        if (i == 0) return 0.0 * x;
        ux = i;
    }
    for (; (ux >> 52) == 0; ux <<= 1, ex--) {}
    if (ex > 0)
    {
        ux -= 1ull << 52;
        ux |= (u64)ex << 52;
    }
    else
        ux >>= -ex + 1;
    return sn_gpu_double(ux | sx);
}

// ---- rsqrt, and the fast forms -----------------------------------------------------------------

static f32 sn_gpu_rsqrtf(f32 x) { return 1.0f / __builtin_sqrtf(x); }

SN_INLINE f32 sn_gpu_fast_exp2f(f32 x) { return __nvvm_ex2_approx_f(x); }
SN_INLINE f32 sn_gpu_fast_expf(f32 x) { return __nvvm_ex2_approx_f(x * 1.44269504088896341f); }
SN_INLINE f32 sn_gpu_fast_log2f(f32 x) { return __nvvm_lg2_approx_f(x); }
SN_INLINE f32 sn_gpu_fast_logf(f32 x) { return __nvvm_lg2_approx_f(x) * 0.693147180559945309f; }
SN_INLINE f32 sn_gpu_fast_sinf(f32 x) { return __nvvm_sin_approx_f(x); }
SN_INLINE f32 sn_gpu_fast_cosf(f32 x) { return __nvvm_cos_approx_f(x); }
// tanh.approx (sm_75 and later) has no clang builtin, so it is written as PTX.
SN_INLINE f32 sn_gpu_fast_tanhf(f32 x)
{
    f32 r;
    __asm__("tanh.approx.f32 %0, %1;" : "=f"(r) : "f"(x));
    return r;
}
SN_INLINE f32 sn_gpu_fast_rsqrtf(f32 x) { return __nvvm_rsqrt_approx_f(x); }
