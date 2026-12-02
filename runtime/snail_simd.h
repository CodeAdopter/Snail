// SIMD helpers for the built-ins that need specific x86 instructions: dot4, widened i16 sums and
// compress_store. snailc appends this file after snail.h, whose SN_INLINE and integer types it
// uses, only when the program calls one of them.
//
// It is C because each helper selects its instruction sequence from clang's target-feature
// macros (__AVX512VNNI__, __AVX2__, __SSSE3__) when the emitted C is compiled. A universal build
// compiles the same file once per CPU variant, so snailc cannot make the choice itself. Every
// helper ends in a portable fallback, so the file also compiles for targets other than x86.

#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#endif

// Fixed vector types the helpers operate on. Generated code converts its own vector types to and
// from them with __builtin_bit_cast.
typedef int sn_vi32x4 __attribute__((vector_size(16)));
typedef int sn_vi32x8 __attribute__((vector_size(32)));
typedef int sn_vi32x16 __attribute__((vector_size(64)));
typedef signed char sn_vi8x16 __attribute__((vector_size(16)));
typedef signed char sn_vi8x32 __attribute__((vector_size(32)));
typedef signed char sn_vi8x64 __attribute__((vector_size(64)));

// ---- dot4 --------------------------------------------------------------------------------------
// dot4(acc, a, b) adds to each i32 lane of acc the four products of the unsigned bytes of a and
// the signed bytes of b in that lane, as VNNI's vpdpbusd does. Every target computes the exact
// sums, so a universal build gives the same result on every CPU. Without VNNI the bytes of a are
// zero-extended and those of b sign-extended to 16 bits, the even and the odd bytes apart, and
// pmaddwd adds each pair of products in 32 bits, where they cannot overflow. (pmaddubsw, which
// would save two instructions, saturates the 16-bit sum of two products, which a pair of bytes of
// a of 128 or more can exceed.)
//
// The 128- and 256-bit forms of AVX512-VNNI also need AVX512VL; AVX-VNNI provides the same
// instructions on CPUs without AVX-512. A width with no suitable instruction is computed as two
// halves of the next narrower width.

// Computes `dot4` one lane at a time, for targets without SSSE3.
static inline __attribute__((unused)) void sn_dot4_lanes(int *acc, const unsigned char *a, const signed char *b,
    int lanes)
{
    for (int i = 0; i < lanes; i++)
        acc[i] += a[4 * i] * b[4 * i] + a[4 * i + 1] * b[4 * i + 1] + a[4 * i + 2] * b[4 * i + 2]
            + a[4 * i + 3] * b[4 * i + 3];
}

SN_INLINE __attribute__((unused)) sn_vi32x4 sn_dot4_4(sn_vi32x4 acc, sn_vi8x16 a, sn_vi8x16 b)
{
#if defined(__AVX512VNNI__) && defined(__AVX512VL__)
    return (sn_vi32x4)_mm_dpbusd_epi32((__m128i)acc, (__m128i)a, (__m128i)b);
#elif defined(__AVXVNNI__)
    return (sn_vi32x4)_mm_dpbusd_avx_epi32((__m128i)acc, (__m128i)a, (__m128i)b);
#elif defined(__SSE2__)
    __m128i x = (__m128i)a, y = (__m128i)b;
    __m128i even = _mm_madd_epi16(_mm_and_si128(x, _mm_set1_epi16(0xFF)), _mm_srai_epi16(_mm_slli_epi16(y, 8), 8));
    __m128i odd = _mm_madd_epi16(_mm_srli_epi16(x, 8), _mm_srai_epi16(y, 8));
    return acc + (sn_vi32x4)_mm_add_epi32(even, odd);
#else
    int r[4];
    unsigned char x[16];
    signed char y[16];
    memcpy(r, &acc, sizeof r);
    memcpy(x, &a, sizeof x);
    memcpy(y, &b, sizeof y);
    sn_dot4_lanes(r, x, y, 4);
    memcpy(&acc, r, sizeof r);
    return acc;
#endif
}

SN_INLINE __attribute__((unused)) sn_vi32x8 sn_dot4_8(sn_vi32x8 acc, sn_vi8x32 a, sn_vi8x32 b)
{
#if defined(__AVX512VNNI__) && defined(__AVX512VL__)
    return (sn_vi32x8)_mm256_dpbusd_epi32((__m256i)acc, (__m256i)a, (__m256i)b);
#elif defined(__AVXVNNI__)
    return (sn_vi32x8)_mm256_dpbusd_avx_epi32((__m256i)acc, (__m256i)a, (__m256i)b);
#elif defined(__AVX2__)
    __m256i x = (__m256i)a, y = (__m256i)b;
    __m256i even = _mm256_madd_epi16(_mm256_and_si256(x, _mm256_set1_epi16(0xFF)),
        _mm256_srai_epi16(_mm256_slli_epi16(y, 8), 8));
    __m256i odd = _mm256_madd_epi16(_mm256_srli_epi16(x, 8), _mm256_srai_epi16(y, 8));
    return acc + (sn_vi32x8)_mm256_add_epi32(even, odd);
#else
    sn_vi32x4 lo, hi;
    sn_vi8x16 alo, ahi, blo, bhi;
    memcpy(&lo, &acc, 16);
    memcpy(&hi, (char *)&acc + 16, 16);
    memcpy(&alo, &a, 16);
    memcpy(&ahi, (char *)&a + 16, 16);
    memcpy(&blo, &b, 16);
    memcpy(&bhi, (char *)&b + 16, 16);
    lo = sn_dot4_4(lo, alo, blo);
    hi = sn_dot4_4(hi, ahi, bhi);
    memcpy(&acc, &lo, 16);
    memcpy((char *)&acc + 16, &hi, 16);
    return acc;
#endif
}

SN_INLINE __attribute__((unused)) sn_vi32x16 sn_dot4_16(sn_vi32x16 acc, sn_vi8x64 a, sn_vi8x64 b)
{
#if defined(__AVX512VNNI__)
    return (sn_vi32x16)_mm512_dpbusd_epi32((__m512i)acc, (__m512i)a, (__m512i)b);
#elif defined(__AVX512BW__)
    __m512i x = (__m512i)a, y = (__m512i)b;
    __m512i even = _mm512_madd_epi16(_mm512_and_si512(x, _mm512_set1_epi16(0xFF)),
        _mm512_srai_epi16(_mm512_slli_epi16(y, 8), 8));
    __m512i odd = _mm512_madd_epi16(_mm512_srli_epi16(x, 8), _mm512_srai_epi16(y, 8));
    return acc + (sn_vi32x16)_mm512_add_epi32(even, odd);
#else
    sn_vi32x8 lo, hi;
    sn_vi8x32 alo, ahi, blo, bhi;
    memcpy(&lo, &acc, 32);
    memcpy(&hi, (char *)&acc + 32, 32);
    memcpy(&alo, &a, 32);
    memcpy(&ahi, (char *)&a + 32, 32);
    memcpy(&blo, &b, 32);
    memcpy(&bhi, (char *)&b + 32, 32);
    lo = sn_dot4_8(lo, alo, blo);
    hi = sn_dot4_8(hi, ahi, bhi);
    memcpy(&acc, &lo, 32);
    memcpy((char *)&acc + 32, &hi, 32);
    return acc;
#endif
}

// ---- Widened sums of i16 lanes -----------------------------------------------------------------
// (v as i32xN).sum for an i16xN vector. pmaddwd against a vector of ones adds each adjacent pair
// of lanes into an i32, doing the sign extension and half of the additions in one instruction:
// 8 lanes per SSE2 pmaddwd, 16 per AVX2, 32 per AVX-512BW. The sum of two i16 always fits in an
// i32, so the result equals the sum of the widened lanes exactly.
typedef short sn_vi16x8 __attribute__((vector_size(16)));
typedef short sn_vi16x16 __attribute__((vector_size(32)));
typedef short sn_vi16x32 __attribute__((vector_size(64)));
typedef short sn_vi16x64 __attribute__((vector_size(128)));

// Returns the sums of adjacent pairs: lane i of the result is v[2i] + v[2i + 1].
SN_INLINE __attribute__((unused)) sn_vi32x4 sn_pairs_8(sn_vi16x8 v)
{
#if defined(__SSE2__)
    return (sn_vi32x4)_mm_madd_epi16((__m128i)v, _mm_set1_epi16(1));
#else
    sn_vi32x4 r;
    for (int i = 0; i < 4; i++)
        r[i] = v[2 * i] + v[2 * i + 1];
    return r;
#endif
}

SN_INLINE __attribute__((unused)) sn_vi32x8 sn_pairs_16(sn_vi16x16 v)
{
#if defined(__AVX2__)
    return (sn_vi32x8)_mm256_madd_epi16((__m256i)v, _mm256_set1_epi16(1));
#else
    sn_vi16x8 lo, hi;
    memcpy(&lo, &v, 16);
    memcpy(&hi, (char *)&v + 16, 16);
    sn_vi32x4 a = sn_pairs_8(lo), b = sn_pairs_8(hi);
    sn_vi32x8 r;
    memcpy(&r, &a, 16);
    memcpy((char *)&r + 16, &b, 16);
    return r;
#endif
}

SN_INLINE __attribute__((unused)) int sn_sum_i16_8(sn_vi16x8 v)
{
    return __builtin_reduce_add(sn_pairs_8(v));
}

SN_INLINE __attribute__((unused)) int sn_sum_i16_16(sn_vi16x16 v)
{
    return __builtin_reduce_add(sn_pairs_16(v));
}

SN_INLINE __attribute__((unused)) int sn_sum_i16_32(sn_vi16x32 v)
{
#if defined(__AVX512BW__)
    return __builtin_reduce_add((sn_vi32x16)_mm512_madd_epi16((__m512i)v, _mm512_set1_epi16(1)));
#else
    sn_vi16x16 lo, hi;
    memcpy(&lo, &v, 32);
    memcpy(&hi, (char *)&v + 32, 32);
    return __builtin_reduce_add(sn_pairs_16(lo) + sn_pairs_16(hi));
#endif
}

SN_INLINE __attribute__((unused)) int sn_sum_i16_64(sn_vi16x64 v)
{
#if defined(__AVX512BW__)
    sn_vi16x32 lo, hi;
    memcpy(&lo, &v, 64);
    memcpy(&hi, (char *)&v + 64, 64);
    __m512i ones = _mm512_set1_epi16(1);
    return __builtin_reduce_add((sn_vi32x16)_mm512_madd_epi16((__m512i)lo, ones)
        + (sn_vi32x16)_mm512_madd_epi16((__m512i)hi, ones));
#else
    sn_vi16x16 q[4];
    memcpy(q, &v, 128);
    return __builtin_reduce_add(sn_pairs_16(q[0]) + sn_pairs_16(q[1]) + sn_pairs_16(q[2])
        + sn_pairs_16(q[3]));
#endif
}

// ---- compress_store ----------------------------------------------------------------------------
// v.compress_store(dst, mask) writes the lanes of v whose bit is set in mask to dst, packed and in
// order, and returns how many it wrote. Lanes after them, up to a whole vector, may also be
// written, so dst needs room for the full vector. 32-bit lanes use vpcompressd on AVX-512, vpermd
// with a table of lane indices on AVX2, pshufb with a table of byte indices on SSSE3, and a loop
// otherwise; other lane widths always take the loop.

// Branch-free: every lane is copied to the current output slot, which advances only when the
// lane's mask bit is set. This is why lanes past the count may be written.
static inline __attribute__((unused)) int sn_compress_scalar(void *dst, const void *src, int size, int lanes,
    u64 mask)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    int n = 0;
    for (int i = 0; i < lanes; i++)
    {
        memcpy(d + (size_t)n * (size_t)size, s + (size_t)i * (size_t)size, (size_t)size);
        n += (int)((mask >> i) & 1);
    }
    return n;
}

// vpermd controls for 8 x 32-bit lanes: entry m lists, in ascending order, the indices of the bits
// set in m, padded with zeros. Line r of the initializer holds masks 8r to 8r + 7. Defined exactly
// when sn_compress_32x8 reads it: AVX2 without AVX-512VL.
#if defined(__AVX2__) && !(defined(__AVX512F__) && defined(__AVX512VL__))
static const unsigned char sn_pack8[256][8] __attribute__((aligned(64), unused)) = {
    {0,0,0,0,0,0,0,0}, {0,0,0,0,0,0,0,0}, {1,0,0,0,0,0,0,0}, {0,1,0,0,0,0,0,0}, {2,0,0,0,0,0,0,0}, {0,2,0,0,0,0,0,0}, {1,2,0,0,0,0,0,0}, {0,1,2,0,0,0,0,0},
    {3,0,0,0,0,0,0,0}, {0,3,0,0,0,0,0,0}, {1,3,0,0,0,0,0,0}, {0,1,3,0,0,0,0,0}, {2,3,0,0,0,0,0,0}, {0,2,3,0,0,0,0,0}, {1,2,3,0,0,0,0,0}, {0,1,2,3,0,0,0,0},
    {4,0,0,0,0,0,0,0}, {0,4,0,0,0,0,0,0}, {1,4,0,0,0,0,0,0}, {0,1,4,0,0,0,0,0}, {2,4,0,0,0,0,0,0}, {0,2,4,0,0,0,0,0}, {1,2,4,0,0,0,0,0}, {0,1,2,4,0,0,0,0},
    {3,4,0,0,0,0,0,0}, {0,3,4,0,0,0,0,0}, {1,3,4,0,0,0,0,0}, {0,1,3,4,0,0,0,0}, {2,3,4,0,0,0,0,0}, {0,2,3,4,0,0,0,0}, {1,2,3,4,0,0,0,0}, {0,1,2,3,4,0,0,0},
    {5,0,0,0,0,0,0,0}, {0,5,0,0,0,0,0,0}, {1,5,0,0,0,0,0,0}, {0,1,5,0,0,0,0,0}, {2,5,0,0,0,0,0,0}, {0,2,5,0,0,0,0,0}, {1,2,5,0,0,0,0,0}, {0,1,2,5,0,0,0,0},
    {3,5,0,0,0,0,0,0}, {0,3,5,0,0,0,0,0}, {1,3,5,0,0,0,0,0}, {0,1,3,5,0,0,0,0}, {2,3,5,0,0,0,0,0}, {0,2,3,5,0,0,0,0}, {1,2,3,5,0,0,0,0}, {0,1,2,3,5,0,0,0},
    {4,5,0,0,0,0,0,0}, {0,4,5,0,0,0,0,0}, {1,4,5,0,0,0,0,0}, {0,1,4,5,0,0,0,0}, {2,4,5,0,0,0,0,0}, {0,2,4,5,0,0,0,0}, {1,2,4,5,0,0,0,0}, {0,1,2,4,5,0,0,0},
    {3,4,5,0,0,0,0,0}, {0,3,4,5,0,0,0,0}, {1,3,4,5,0,0,0,0}, {0,1,3,4,5,0,0,0}, {2,3,4,5,0,0,0,0}, {0,2,3,4,5,0,0,0}, {1,2,3,4,5,0,0,0}, {0,1,2,3,4,5,0,0},
    {6,0,0,0,0,0,0,0}, {0,6,0,0,0,0,0,0}, {1,6,0,0,0,0,0,0}, {0,1,6,0,0,0,0,0}, {2,6,0,0,0,0,0,0}, {0,2,6,0,0,0,0,0}, {1,2,6,0,0,0,0,0}, {0,1,2,6,0,0,0,0},
    {3,6,0,0,0,0,0,0}, {0,3,6,0,0,0,0,0}, {1,3,6,0,0,0,0,0}, {0,1,3,6,0,0,0,0}, {2,3,6,0,0,0,0,0}, {0,2,3,6,0,0,0,0}, {1,2,3,6,0,0,0,0}, {0,1,2,3,6,0,0,0},
    {4,6,0,0,0,0,0,0}, {0,4,6,0,0,0,0,0}, {1,4,6,0,0,0,0,0}, {0,1,4,6,0,0,0,0}, {2,4,6,0,0,0,0,0}, {0,2,4,6,0,0,0,0}, {1,2,4,6,0,0,0,0}, {0,1,2,4,6,0,0,0},
    {3,4,6,0,0,0,0,0}, {0,3,4,6,0,0,0,0}, {1,3,4,6,0,0,0,0}, {0,1,3,4,6,0,0,0}, {2,3,4,6,0,0,0,0}, {0,2,3,4,6,0,0,0}, {1,2,3,4,6,0,0,0}, {0,1,2,3,4,6,0,0},
    {5,6,0,0,0,0,0,0}, {0,5,6,0,0,0,0,0}, {1,5,6,0,0,0,0,0}, {0,1,5,6,0,0,0,0}, {2,5,6,0,0,0,0,0}, {0,2,5,6,0,0,0,0}, {1,2,5,6,0,0,0,0}, {0,1,2,5,6,0,0,0},
    {3,5,6,0,0,0,0,0}, {0,3,5,6,0,0,0,0}, {1,3,5,6,0,0,0,0}, {0,1,3,5,6,0,0,0}, {2,3,5,6,0,0,0,0}, {0,2,3,5,6,0,0,0}, {1,2,3,5,6,0,0,0}, {0,1,2,3,5,6,0,0},
    {4,5,6,0,0,0,0,0}, {0,4,5,6,0,0,0,0}, {1,4,5,6,0,0,0,0}, {0,1,4,5,6,0,0,0}, {2,4,5,6,0,0,0,0}, {0,2,4,5,6,0,0,0}, {1,2,4,5,6,0,0,0}, {0,1,2,4,5,6,0,0},
    {3,4,5,6,0,0,0,0}, {0,3,4,5,6,0,0,0}, {1,3,4,5,6,0,0,0}, {0,1,3,4,5,6,0,0}, {2,3,4,5,6,0,0,0}, {0,2,3,4,5,6,0,0}, {1,2,3,4,5,6,0,0}, {0,1,2,3,4,5,6,0},
    {7,0,0,0,0,0,0,0}, {0,7,0,0,0,0,0,0}, {1,7,0,0,0,0,0,0}, {0,1,7,0,0,0,0,0}, {2,7,0,0,0,0,0,0}, {0,2,7,0,0,0,0,0}, {1,2,7,0,0,0,0,0}, {0,1,2,7,0,0,0,0},
    {3,7,0,0,0,0,0,0}, {0,3,7,0,0,0,0,0}, {1,3,7,0,0,0,0,0}, {0,1,3,7,0,0,0,0}, {2,3,7,0,0,0,0,0}, {0,2,3,7,0,0,0,0}, {1,2,3,7,0,0,0,0}, {0,1,2,3,7,0,0,0},
    {4,7,0,0,0,0,0,0}, {0,4,7,0,0,0,0,0}, {1,4,7,0,0,0,0,0}, {0,1,4,7,0,0,0,0}, {2,4,7,0,0,0,0,0}, {0,2,4,7,0,0,0,0}, {1,2,4,7,0,0,0,0}, {0,1,2,4,7,0,0,0},
    {3,4,7,0,0,0,0,0}, {0,3,4,7,0,0,0,0}, {1,3,4,7,0,0,0,0}, {0,1,3,4,7,0,0,0}, {2,3,4,7,0,0,0,0}, {0,2,3,4,7,0,0,0}, {1,2,3,4,7,0,0,0}, {0,1,2,3,4,7,0,0},
    {5,7,0,0,0,0,0,0}, {0,5,7,0,0,0,0,0}, {1,5,7,0,0,0,0,0}, {0,1,5,7,0,0,0,0}, {2,5,7,0,0,0,0,0}, {0,2,5,7,0,0,0,0}, {1,2,5,7,0,0,0,0}, {0,1,2,5,7,0,0,0},
    {3,5,7,0,0,0,0,0}, {0,3,5,7,0,0,0,0}, {1,3,5,7,0,0,0,0}, {0,1,3,5,7,0,0,0}, {2,3,5,7,0,0,0,0}, {0,2,3,5,7,0,0,0}, {1,2,3,5,7,0,0,0}, {0,1,2,3,5,7,0,0},
    {4,5,7,0,0,0,0,0}, {0,4,5,7,0,0,0,0}, {1,4,5,7,0,0,0,0}, {0,1,4,5,7,0,0,0}, {2,4,5,7,0,0,0,0}, {0,2,4,5,7,0,0,0}, {1,2,4,5,7,0,0,0}, {0,1,2,4,5,7,0,0},
    {3,4,5,7,0,0,0,0}, {0,3,4,5,7,0,0,0}, {1,3,4,5,7,0,0,0}, {0,1,3,4,5,7,0,0}, {2,3,4,5,7,0,0,0}, {0,2,3,4,5,7,0,0}, {1,2,3,4,5,7,0,0}, {0,1,2,3,4,5,7,0},
    {6,7,0,0,0,0,0,0}, {0,6,7,0,0,0,0,0}, {1,6,7,0,0,0,0,0}, {0,1,6,7,0,0,0,0}, {2,6,7,0,0,0,0,0}, {0,2,6,7,0,0,0,0}, {1,2,6,7,0,0,0,0}, {0,1,2,6,7,0,0,0},
    {3,6,7,0,0,0,0,0}, {0,3,6,7,0,0,0,0}, {1,3,6,7,0,0,0,0}, {0,1,3,6,7,0,0,0}, {2,3,6,7,0,0,0,0}, {0,2,3,6,7,0,0,0}, {1,2,3,6,7,0,0,0}, {0,1,2,3,6,7,0,0},
    {4,6,7,0,0,0,0,0}, {0,4,6,7,0,0,0,0}, {1,4,6,7,0,0,0,0}, {0,1,4,6,7,0,0,0}, {2,4,6,7,0,0,0,0}, {0,2,4,6,7,0,0,0}, {1,2,4,6,7,0,0,0}, {0,1,2,4,6,7,0,0},
    {3,4,6,7,0,0,0,0}, {0,3,4,6,7,0,0,0}, {1,3,4,6,7,0,0,0}, {0,1,3,4,6,7,0,0}, {2,3,4,6,7,0,0,0}, {0,2,3,4,6,7,0,0}, {1,2,3,4,6,7,0,0}, {0,1,2,3,4,6,7,0},
    {5,6,7,0,0,0,0,0}, {0,5,6,7,0,0,0,0}, {1,5,6,7,0,0,0,0}, {0,1,5,6,7,0,0,0}, {2,5,6,7,0,0,0,0}, {0,2,5,6,7,0,0,0}, {1,2,5,6,7,0,0,0}, {0,1,2,5,6,7,0,0},
    {3,5,6,7,0,0,0,0}, {0,3,5,6,7,0,0,0}, {1,3,5,6,7,0,0,0}, {0,1,3,5,6,7,0,0}, {2,3,5,6,7,0,0,0}, {0,2,3,5,6,7,0,0}, {1,2,3,5,6,7,0,0}, {0,1,2,3,5,6,7,0},
    {4,5,6,7,0,0,0,0}, {0,4,5,6,7,0,0,0}, {1,4,5,6,7,0,0,0}, {0,1,4,5,6,7,0,0}, {2,4,5,6,7,0,0,0}, {0,2,4,5,6,7,0,0}, {1,2,4,5,6,7,0,0}, {0,1,2,4,5,6,7,0},
    {3,4,5,6,7,0,0,0}, {0,3,4,5,6,7,0,0}, {1,3,4,5,6,7,0,0}, {0,1,3,4,5,6,7,0}, {2,3,4,5,6,7,0,0}, {0,2,3,4,5,6,7,0}, {1,2,3,4,5,6,7,0}, {0,1,2,3,4,5,6,7}};
#endif

// pshufb controls for 4 x 32-bit lanes: entry m moves the bytes of the lanes selected by m to the
// front; 128 zeroes a byte. aligned(64) keeps every 16-byte entry aligned for _mm_load_si128.
// Defined exactly when sn_compress_32x4 reads it: SSSE3, AVX2 included, without AVX-512VL.
#if defined(__SSSE3__) && !(defined(__AVX512F__) && defined(__AVX512VL__))
static const unsigned char sn_pack4[16][16] __attribute__((aligned(64), unused)) = {
    {128,128,128,128,128,128,128,128,128,128,128,128,128,128,128,128},
    {0,1,2,3,128,128,128,128,128,128,128,128,128,128,128,128},
    {4,5,6,7,128,128,128,128,128,128,128,128,128,128,128,128},
    {0,1,2,3,4,5,6,7,128,128,128,128,128,128,128,128},
    {8,9,10,11,128,128,128,128,128,128,128,128,128,128,128,128},
    {0,1,2,3,8,9,10,11,128,128,128,128,128,128,128,128},
    {4,5,6,7,8,9,10,11,128,128,128,128,128,128,128,128},
    {0,1,2,3,4,5,6,7,8,9,10,11,128,128,128,128},
    {12,13,14,15,128,128,128,128,128,128,128,128,128,128,128,128},
    {0,1,2,3,12,13,14,15,128,128,128,128,128,128,128,128},
    {4,5,6,7,12,13,14,15,128,128,128,128,128,128,128,128},
    {0,1,2,3,4,5,6,7,12,13,14,15,128,128,128,128},
    {8,9,10,11,12,13,14,15,128,128,128,128,128,128,128,128},
    {0,1,2,3,8,9,10,11,12,13,14,15,128,128,128,128},
    {4,5,6,7,8,9,10,11,12,13,14,15,128,128,128,128},
    {0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15}};
#endif

SN_INLINE __attribute__((unused)) int sn_compress_32x4(void *dst, const void *v, u64 mask)
{
#if defined(__AVX512F__) && defined(__AVX512VL__)
    _mm_storeu_si128((__m128i *)dst,
        _mm_maskz_compress_epi32((__mmask8)(mask & 15), _mm_loadu_si128((const __m128i *)v)));
    return __builtin_popcount((unsigned)(mask & 15));
#elif defined(__SSSE3__)
    _mm_storeu_si128((__m128i *)dst,
        _mm_shuffle_epi8(_mm_loadu_si128((const __m128i *)v), _mm_load_si128((const __m128i *)sn_pack4[mask & 15])));
    return __builtin_popcount((unsigned)(mask & 15));
#else
    return sn_compress_scalar(dst, v, 4, 4, mask & 15);
#endif
}

SN_INLINE __attribute__((unused)) int sn_compress_32x8(void *dst, const void *v, u64 mask)
{
#if defined(__AVX512F__) && defined(__AVX512VL__)
    _mm256_storeu_si256((__m256i *)dst,
        _mm256_maskz_compress_epi32((__mmask8)mask, _mm256_loadu_si256((const __m256i *)v)));
    return __builtin_popcount((unsigned)(mask & 255));
#elif defined(__AVX2__)
    // vpmovzxbd widens the table's eight byte indices to the vpermd control.
    const __m256i idx = _mm256_cvtepu8_epi32(_mm_loadl_epi64((const __m128i *)sn_pack8[mask & 255]));
    _mm256_storeu_si256((__m256i *)dst, _mm256_permutevar8x32_epi32(_mm256_loadu_si256((const __m256i *)v), idx));
    return __builtin_popcount((unsigned)(mask & 255));
#else
    int n = sn_compress_32x4(dst, v, mask & 15);
    return n + sn_compress_32x4((char *)dst + 4 * n, (const char *)v + 16, (mask >> 4) & 15);
#endif
}

SN_INLINE __attribute__((unused)) int sn_compress_32x16(void *dst, const void *v, u64 mask)
{
#if defined(__AVX512F__)
    _mm512_storeu_si512(dst, _mm512_maskz_compress_epi32((__mmask16)mask, _mm512_loadu_si512(v)));
    return __builtin_popcount((unsigned)(mask & 0xFFFF));
#else
    int n = sn_compress_32x8(dst, v, mask & 255);
    return n + sn_compress_32x8((char *)dst + 4 * n, (const char *)v + 32, (mask >> 8) & 255);
#endif
}
