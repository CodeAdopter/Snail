// f16 (IEEE binary16) and bf16 (bfloat16) for the generated C, CPU and GPU alike: snailc adds this
// file after runtime/snail.h or runtime/snail_gpu.h when a program uses either type.
//
// Each is a 16-bit struct, so C never converts one silently: the emitter writes every conversion,
// and arithmetic computes in f32 (f64 when an operand is f64) with each result rounded back
// (compiler/src/emit/halves.snail). The conversions use integer arithmetic, plus a power-of-two
// scaling and rint for subnormals, and round to nearest, ties to even, so the CPU and the GPU
// produce the same bits. From f64 they round directly, not through f32, as snailc's compile-time
// folding does (compiler/src/check/halves.snail).

typedef struct { u16 bits; } f16;
typedef struct { u16 bits; } bf16;

// ---- f16 ---------------------------------------------------------------------------------------

// GPU code converts between f32 and the 16-bit types with the hardware's instructions, which give
// the same results: widening is exact, and narrowing rounds to nearest, ties to even, keeping
// subnormals. The instructions turn every NaN into one canonical NaN, so a NaN takes the integer
// conversion below, which keeps its sign and payload as the CPU does.

// Widens `h` to an f32. This is exact, since every f16 value is representable as an f32.
SN_INLINE f32 sn_f16_f32(f16 h)
{
#ifdef __NVPTX__
    if ((h.bits & 0x7FFF) <= 0x7C00)
    {
        f32 r;
        __asm__("cvt.f32.f16 %0, %1;" : "=f"(r) : "h"(h.bits));
        return r;
    }
#endif
    u32 sign = (u32)(h.bits & 0x8000) << 16;
    u32 e = (h.bits >> 10) & 0x1F, m = h.bits & 0x3FF;
    if (e == 0x1F) return __builtin_bit_cast(f32, sign | 0x7F800000u | (m << 13));
    if (e == 0)
    {
        f32 v = (f32)m * 0x1p-24f;
        return sign ? -v : v;
    }
    return __builtin_bit_cast(f32, sign | ((e + 112) << 23) | (m << 13));
}

SN_INLINE f16 sn_f32_f16(f32 x)
{
#ifdef __NVPTX__
    if (x == x)
    {
        u16 r;
        __asm__("cvt.rn.f16.f32 %0, %1;" : "=h"(r) : "f"(x));
        return (f16){ r };
    }
#endif
    u32 b = __builtin_bit_cast(u32, x);
    u16 sign = (u16)((b >> 16) & 0x8000);
    u32 a = b & 0x7FFFFFFFu;
    // A NaN converts to a quiet NaN that keeps the top bits of its payload.
    if (a > 0x7F800000u) return (f16){ (u16)(sign | 0x7E00 | ((a >> 13) & 0x3FF)) };
    // Magnitudes of 65520 and above round to infinity. 65520 is halfway between the largest f16
    // (65504) and 2^16, and that tie rounds to even, which is infinity.
    if (a >= 0x477FF000u) return (f16){ (u16)(sign | 0x7C00) };
    if (a >= 0x38800000u)
    {
        // A normal f16 (2^-14 and above): rebias the exponent from 127 to 15, then round off the
        // low 13 fraction bits, ties to even. A carry out of the fraction correctly increments
        // the exponent.
        u32 r = a - 0x38000000u;
        r = (r + 0xFFFu + ((r >> 13) & 1)) >> 13;
        return (f16){ (u16)(sign | r) };
    }
    // A subnormal f16 is a multiple of 2^-24, so x * 2^24 is exact and rint rounds it to an
    // integer, ties to even. A result of 1024 encodes the smallest normal f16.
    f32 n = __builtin_rintf(__builtin_bit_cast(f32, a) * 0x1p24f);
    return (f16){ (u16)(sign | (u16)n) };
}

SN_INLINE f16 sn_f64_f16(f64 x)
{
    u64 b = __builtin_bit_cast(u64, x);
    u16 sign = (u16)((b >> 48) & 0x8000);
    u64 a = b & 0x7FFFFFFFFFFFFFFFull;
    if (a > 0x7FF0000000000000ull) return (f16){ (u16)(sign | 0x7E00 | ((a >> 42) & 0x3FF)) };
    if (a >= 0x40EFFE0000000000ull) return (f16){ (u16)(sign | 0x7C00) };
    if (a >= 0x3F10000000000000ull)
    {
        u64 r = a - 0x3F00000000000000ull;
        r = (r + 0x1FFFFFFFFFFull + ((r >> 42) & 1)) >> 42;
        return (f16){ (u16)(sign | r) };
    }
    f64 n = __builtin_rint(__builtin_bit_cast(f64, a) * 0x1p24);
    return (f16){ (u16)(sign | (u16)n) };
}

// ---- bf16 --------------------------------------------------------------------------------------

// Widens `h` to an f32. This is exact, since a bf16 is the top 16 bits of an f32.
SN_INLINE f32 sn_bf16_f32(bf16 h) { return __builtin_bit_cast(f32, (u32)h.bits << 16); }

SN_INLINE bf16 sn_f32_bf16(f32 x)
{
#if defined(__NVPTX__) && (!defined(SN_GPU_ARCH) || SN_GPU_ARCH >= 80)
    // cvt.rn.bf16.f32 needs sm_80; older GPUs use the integer conversion below.
    if (x == x)
    {
        u16 r;
        __asm__("cvt.rn.bf16.f32 %0, %1;" : "=h"(r) : "f"(x));
        return (bf16){ r };
    }
#endif
    u32 b = __builtin_bit_cast(u32, x);
    if ((b & 0x7FFFFFFFu) > 0x7F800000u) return (bf16){ (u16)((b >> 16) | 0x40) };
    // Round off the low 16 bits, ties to even. A value that rounds past the largest bf16 carries
    // into infinity.
    return (bf16){ (u16)((b + 0x7FFFu + ((b >> 16) & 1)) >> 16) };
}

SN_INLINE bf16 sn_f64_bf16(f64 x)
{
    u64 b = __builtin_bit_cast(u64, x);
    u16 sign = (u16)((b >> 48) & 0x8000);
    u64 a = b & 0x7FFFFFFFFFFFFFFFull;
    if (a > 0x7FF0000000000000ull) return (bf16){ (u16)(sign | 0x7FC0 | ((a >> 45) & 0x7F)) };
    // Magnitudes of (2 - 2^-8) * 2^127 and above round to infinity. That value is halfway between
    // the largest bf16, (2 - 2^-7) * 2^127, and 2^128, and the tie rounds to even, which is
    // infinity.
    if (a >= 0x47EFF00000000000ull) return (bf16){ (u16)(sign | 0x7F80) };
    if (a >= 0x3810000000000000ull)
    {
        u64 r = a - 0x3800000000000000ull;
        r = (r + 0xFFFFFFFFFFFull + ((r >> 45) & 1)) >> 45;
        return (bf16){ (u16)(sign | r) };
    }
    // A subnormal bf16 is a multiple of 2^-133.
    f64 n = __builtin_rint(__builtin_bit_cast(f64, a) * 0x1p133);
    return (bf16){ (u16)(sign | (u16)n) };
}

// ---- Vectors -----------------------------------------------------------------------------------

// SN_HALF_VECTOR(N, NAME) declares NAME, a vector of N f16 or bf16 lanes: a struct holding the
// lanes' bits as a clang vector of u16, so that, as with the scalar types, C never converts a lane
// silently. Its u32, i32 and f32 vector types serve the conversions. Loads and stores go through
// memcpy, and sn_vmask_NAME sets bit i when lane i is nonzero (neither +0 nor -0), as SN_VECTOR
// does for other vectors (runtime/snail.h).
#define SN_HALF_VECTOR(N, NAME) \
    typedef u16 NAME##_sn_bits __attribute__((ext_vector_type(N))); \
    typedef u32 NAME##_sn_u32 __attribute__((ext_vector_type(N))); \
    typedef i32 NAME##_sn_i32 __attribute__((ext_vector_type(N))); \
    typedef f32 NAME##_sn_f32 __attribute__((ext_vector_type(N))); \
    typedef bool NAME##_sn_mask __attribute__((ext_vector_type(N))); \
    typedef struct { NAME##_sn_bits bits; } NAME; \
    SN_INLINE NAME sn_load_##NAME(const void *p) { NAME v; memcpy(&v, p, sizeof v); return v; } \
    SN_INLINE void sn_store_##NAME(void *p, NAME v) { memcpy(p, &v, sizeof v); } \
    SN_INLINE u64 sn_vmask_##NAME(NAME v) \
    { \
        NAME##_sn_mask m = __builtin_convertvector((v.bits & 0x7FFF) != 0, NAME##_sn_mask); \
        u64 bits = 0; \
        memcpy(&bits, &m, (N + 7) / 8); \
        return (N) == 64 ? bits : bits & ((1ULL << ((N) & 63)) - 1); \
    }

#ifdef __NVPTX__
// In GPU code each lane converts with the scalar conversion's instruction, since the GPU computes
// a vector one lane at a time anyway.
#define SN_HALF_LANE_CONVERSIONS(N, NAME, H) \
    SN_INLINE NAME##_sn_f32 sn_##NAME##_f32(NAME v) \
    { \
        NAME##_sn_f32 r; \
        for (int i = 0; i < N; i++) \
            r[i] = sn_##H##_f32((H){ v.bits[i] }); \
        return r; \
    } \
    SN_INLINE NAME sn_f32_##NAME(NAME##_sn_f32 x) \
    { \
        NAME r; \
        for (int i = 0; i < N; i++) \
            r.bits[i] = sn_f32_##H(x[i]).bits; \
        return r; \
    }
#define SN_F16_VECTOR(N, NAME) SN_HALF_VECTOR(N, NAME) SN_HALF_LANE_CONVERSIONS(N, NAME, f16)
#define SN_BF16_VECTOR(N, NAME) SN_HALF_VECTOR(N, NAME) SN_HALF_LANE_CONVERSIONS(N, NAME, bf16)
#else
// SN_F16_VECTOR(N, NAME) declares a vector of N f16 lanes with sn_NAME_f32, which widens every
// lane to f32 exactly, and sn_f32_NAME, which rounds every lane of an f32 vector back. Both are
// sn_f16_f32 and sn_f32_f16 written with vector operations, giving the same bits lane for lane;
// the subnormal results are rounded with integer shifts, as rint would round them.
#define SN_F16_VECTOR(N, NAME) \
    SN_HALF_VECTOR(N, NAME) \
    SN_INLINE NAME##_sn_f32 sn_##NAME##_f32(NAME v) \
    { \
        NAME##_sn_u32 h = __builtin_convertvector(v.bits, NAME##_sn_u32); \
        NAME##_sn_u32 sign = (h & 0x8000) << 16, e = (h >> 10) & 0x1F, m = h & 0x3FF; \
        NAME##_sn_f32 small = __builtin_convertvector(__builtin_bit_cast(NAME##_sn_i32, m), NAME##_sn_f32) * 0x1p-24f; \
        NAME##_sn_u32 sub = __builtin_bit_cast(NAME##_sn_u32, small) | sign; \
        NAME##_sn_u32 special = sign | 0x7F800000u | m << 13; \
        NAME##_sn_u32 normal = sign | (e + 112) << 23 | m << 13; \
        return __builtin_bit_cast(NAME##_sn_f32, e == 0x1F ? special : e == 0 ? sub : normal); \
    } \
    SN_INLINE NAME sn_f32_##NAME(NAME##_sn_f32 x) \
    { \
        NAME##_sn_u32 b = __builtin_bit_cast(NAME##_sn_u32, x); \
        NAME##_sn_u32 sign = (b >> 16) & 0x8000, a = b & 0x7FFFFFFFu; \
        NAME##_sn_u32 nan = 0x7E00 | ((a >> 13) & 0x3FF); \
        NAME##_sn_u32 r = a - 0x38000000u; \
        NAME##_sn_u32 normal = (r + 0xFFFu + ((r >> 13) & 1)) >> 13; \
        /* Below 2^-14 the result is x * 2^24 rounded to an integer, ties to even: the significand */ \
        /* m * 2^(e - 150) shifted right by 126 - e. Shifts past 25 leave 0 for every input. */ \
        NAME##_sn_u32 m = (a & 0x007FFFFFu) | 0x00800000u; \
        NAME##_sn_u32 s = 126 - (a >> 23); \
        s = s > 31 ? 31 : s; \
        NAME##_sn_u32 sub = (m + ((NAME##_sn_u32)1 << (s - 1)) - 1 + ((m >> s) & 1)) >> s; \
        r = a > 0x7F800000u ? nan : a >= 0x477FF000u ? (NAME##_sn_u32)0x7C00 : a >= 0x38800000u ? normal : sub; \
        return (NAME){ __builtin_convertvector(sign | r, NAME##_sn_bits) }; \
    }

// SN_BF16_VECTOR(N, NAME): the same for bf16 lanes, sn_bf16_f32 and sn_f32_bf16 lane by lane.
#define SN_BF16_VECTOR(N, NAME) \
    SN_HALF_VECTOR(N, NAME) \
    SN_INLINE NAME##_sn_f32 sn_##NAME##_f32(NAME v) \
    { \
        return __builtin_bit_cast(NAME##_sn_f32, __builtin_convertvector(v.bits, NAME##_sn_u32) << 16); \
    } \
    SN_INLINE NAME sn_f32_##NAME(NAME##_sn_f32 x) \
    { \
        NAME##_sn_u32 b = __builtin_bit_cast(NAME##_sn_u32, x); \
        NAME##_sn_u32 r = (b & 0x7FFFFFFFu) > 0x7F800000u ? (b >> 16) | 0x40 : (b + 0x7FFFu + ((b >> 16) & 1)) >> 16; \
        return (NAME){ __builtin_convertvector(r, NAME##_sn_bits) }; \
    }
#endif

// ---- Atomics -----------------------------------------------------------------------------------

// atomic_add on f16 and bf16 gives the value held before the addition, which computes in f32 and
// rounds once, as + does. f32 has more than twice the precision of either type plus two bits, so
// that result is also the correctly rounded sum, which the GPU's own f16 atomic computes; bf16,
// whose atomic add needs sm_90, and the CPU use a compare-and-swap loop on the bits.
#ifdef __NVPTX__
SN_INLINE f16 sn_atomic_add_f16(f16 *p, f16 v)
{
    u16 old;
    __asm__ volatile("atom.add.noftz.f16 %0, [%1], %2;" : "=h"(old) : "l"(p), "h"(v.bits) : "memory");
    return (f16){ old };
}
#endif

#define SN_HALF_ATOMIC_ADD(H) \
    SN_INLINE H sn_atomic_add_##H(H *p, H v) \
    { \
        u16 old = __atomic_load_n(&p->bits, __ATOMIC_RELAXED); \
        for (;;) \
        { \
            H sum = sn_f32_##H(sn_##H##_f32((H){ old }) + sn_##H##_f32(v)); \
            if (__atomic_compare_exchange_n(&p->bits, &old, sum.bits, true, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) \
                return (H){ old }; \
        } \
    }

#ifndef __NVPTX__
SN_HALF_ATOMIC_ADD(f16)
#endif
SN_HALF_ATOMIC_ADD(bf16)

// ---- Tensor cores (GPU code) -------------------------------------------------------------------

#ifdef __NVPTX__
// warp_mma: the warp computes d = a * b + d, where a is a 16x16 tile, b a 16x8 tile and d a 16x8
// tile of f32 (mma.sync m16n8k16, sm_80 and later). Each thread passes its 8 values of a, 4 of b
// and 4 of d in PTX's fragment layout (docs/gpu.md). Two 16-bit values share a register, the
// first in its low half.
#define SN_GPU_MMA(T, PTX_TYPE) \
    SN_INLINE void sn_gpu_mma_##T(f32 *d, const void *a_values, const void *b_values) \
    { \
        const T *a = (const T *)a_values; \
        const T *b = (const T *)b_values; \
        u32 a0 = a[0].bits | (u32)a[1].bits << 16, a1 = a[2].bits | (u32)a[3].bits << 16; \
        u32 a2 = a[4].bits | (u32)a[5].bits << 16, a3 = a[6].bits | (u32)a[7].bits << 16; \
        u32 b0 = b[0].bits | (u32)b[1].bits << 16, b1 = b[2].bits | (u32)b[3].bits << 16; \
        /* The accumulator has separate input and output operands, since tied "+f" operands */ \
        /* let clang give an input the register of an output. */ \
        f32 c0 = d[0], c1 = d[1], c2 = d[2], c3 = d[3]; \
        f32 r0, r1, r2, r3; \
        __asm__ volatile("mma.sync.aligned.m16n8k16.row.col.f32." PTX_TYPE "." PTX_TYPE ".f32 " \
            "{%0, %1, %2, %3}, {%4, %5, %6, %7}, {%8, %9}, {%10, %11, %12, %13};" \
            : "=f"(r0), "=f"(r1), "=f"(r2), "=f"(r3) \
            : "r"(a0), "r"(a1), "r"(a2), "r"(a3), "r"(b0), "r"(b1), "f"(c0), "f"(c1), "f"(c2), "f"(c3)); \
        d[0] = r0; \
        d[1] = r1; \
        d[2] = r2; \
        d[3] = r3; \
    }

#if !defined(SN_GPU_ARCH) || SN_GPU_ARCH >= 80
SN_GPU_MMA(f16, "f16")
SN_GPU_MMA(bf16, "bf16")
#else
// The copy of the GPU code for an architecture without these tensor cores (sm_75 and older). A
// warp_mma that the optimizer cannot remove, such as one not under `if gpu_arch() >= 80`, calls
// sn_gpu_mma_unavailable, and clang reports the error at its Snail line (the call is a macro, so
// it expands there). A guarded one is removed with its branch before code generation.
__attribute__((error("warp_mma needs the tensor cores of sm_80 or later, and this program's GPU code is also built "
    "for an older architecture: put it under `if gpu_arch() >= 80`, or set gpu_arch = \"sm_80\""))) void
    sn_gpu_mma_unavailable(void);
#define sn_gpu_mma_f16(d, a, b) sn_gpu_mma_unavailable()
#define sn_gpu_mma_bf16(d, a, b) sn_gpu_mma_unavailable()
#endif

// warp_load_matrix and warp_load_matrix_transposed: the warp loads four 8 x 8 matrices of 16-bit
// values from shared memory (ldmatrix m8n8.x4, sm_75 and later). Lane 8 i + r passes the address
// of row r of matrix i, 8 values that start at a multiple of 16 bytes. Each lane receives two
// values of every matrix: of row lane / 4 the columns 2 (lane % 4) and the next, or, transposed,
// of column lane / 4 the rows 2 (lane % 4) and the next. These are the values a lane passes to
// warp_mma for its a and b tiles (docs/gpu.md). The instruction takes a shared-memory address,
// which the cast to address space 3 converts the generic pointer to.
#define SN_GPU_LDMATRIX(NAME, FORM) \
    SN_INLINE void NAME(void *out_values, const void *row) \
    { \
        u16 *out = (u16 *)out_values; \
        const __attribute__((address_space(3))) u8 *s = (const __attribute__((address_space(3))) u8 *)row; \
        u32 r0, r1, r2, r3; \
        __asm__ volatile("ldmatrix.sync.aligned.m8n8.x4" FORM ".shared.b16 {%0, %1, %2, %3}, [%4];" \
            : "=r"(r0), "=r"(r1), "=r"(r2), "=r"(r3) : "l"(s)); \
        out[0] = (u16)r0; \
        out[1] = (u16)(r0 >> 16); \
        out[2] = (u16)r1; \
        out[3] = (u16)(r1 >> 16); \
        out[4] = (u16)r2; \
        out[5] = (u16)(r2 >> 16); \
        out[6] = (u16)r3; \
        out[7] = (u16)(r3 >> 16); \
    }

SN_GPU_LDMATRIX(sn_gpu_ldmatrix, "")
SN_GPU_LDMATRIX(sn_gpu_ldmatrix_trans, ".trans")
#endif
