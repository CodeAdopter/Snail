// f64 math for GPU code: sin, cos, tan, asin, acos, atan, atan2, sinh, cosh, tanh, pow, hypot and
// erf on doubles. snailc appends this file to the GPU C after runtime/snail_gpu.h, whose exp, log
// and scaling helpers it uses (compiler/src/emit/device.snail).
//
// The trigonometric functions and their inverses follow fdlibm, through musl: Cody and Waite's
// argument reduction with pi/2 in three parts, the same kernel polynomials, and Payne and Hanek's
// exact reduction for arguments of 2^20 * pi/2 and more, as runtime/snail_gpu.h does for f32.
// sinh, cosh and tanh build on expm1. pow computes log2 |x| and its product with y in
// double-double, so that 2^(y log2 |x|) keeps its accuracy even when y log2 |x| is near 1024. erf
// sums its Taylor series below 0.875 and above computes 1 - e^(-x^2) h(x), where h(x) is
// erfc(x) e^(x^2) fitted by Chebyshev polynomials on three intervals (computed with mpmath).
// tests/gpu_math measures every function against the CPU's C library.
//
// fdlibm's notice, for the code derived from it:
//   Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
//   Developed at SunPro, a Sun Microsystems, Inc. business.
//   Permission to use, copy, modify, and distribute this software is freely granted, provided
//   that this notice is preserved.

#define SN_GPU_INF64 __builtin_inf()

// Returns the upper 32 bits of x's representation, which hold its sign, exponent and top fraction
// bits.
SN_INLINE u32 sn_gpu_high(f64 x) { return (u32)(sn_gpu_bits64(x) >> 32); }

// x with the low 32 bits of its representation cleared, the high part of a split of x.
SN_INLINE f64 sn_gpu_clear_low(f64 x) { return sn_gpu_double(sn_gpu_bits64(x) & 0xFFFFFFFF00000000ull); }

// ---- sin, cos, tan -----------------------------------------------------------------------------

// Returns sin(x + y) for |x + y| <= pi/4, where y is the low part of a double-double argument
// (fdlibm __kernel_sin).
SN_INLINE f64 sn_gpu_sin_kernel(f64 x, f64 y)
{
    const f64 s1 = -1.66666666666666324348e-01, s2 = 8.33333333332248946124e-03,
        s3 = -1.98412698298579493134e-04, s4 = 2.75573137070700676789e-06,
        s5 = -2.50507602534068634195e-08, s6 = 1.58969099521155010221e-10;
    f64 z = x * x;
    f64 w = z * z;
    f64 r = s2 + z * (s3 + z * s4) + z * w * (s5 + z * s6);
    f64 v = z * x;
    return x - ((z * (0.5 * y - v * r) - y) - v * s1);
}

// Returns cos(x + y) for |x + y| <= pi/4 (fdlibm __kernel_cos).
SN_INLINE f64 sn_gpu_cos_kernel(f64 x, f64 y)
{
    const f64 c1 = 4.16666666666666019037e-02, c2 = -1.38888888888741095749e-03,
        c3 = 2.48015872894767294178e-05, c4 = -2.75573143513906633035e-07,
        c5 = 2.08757232129817482790e-09, c6 = -1.13596475577881948265e-11;
    f64 z = x * x;
    f64 w = z * z;
    f64 r = z * (c1 + z * (c2 + z * c3)) + w * w * (c4 + z * (c5 + z * c6));
    f64 hz = 0.5 * z;
    w = 1.0 - hz;
    return w + (((1.0 - w) - hz) + (z * r - x * y));
}

// Returns tan(x + y) for |x + y| <= pi/4, or -1 / tan(x + y) when odd is set (fdlibm __kernel_tan,
// as musl writes it). Above 0.6744 it uses tan(pi/4 - x), so the polynomial's argument stays small.
SN_INLINE f64 sn_gpu_tan_kernel(f64 x, f64 y, i32 odd)
{
    const f64 t0 = 3.33333333333334091986e-01, t1 = 1.33333333333201242699e-01,
        t2 = 5.39682539762260521377e-02, t3 = 2.18694882948595424599e-02,
        t4 = 8.86323982359930005737e-03, t5 = 3.59207910759131235356e-03,
        t6 = 1.45620945432529025516e-03, t7 = 5.88041240820264096874e-04,
        t8 = 2.46463134818469906812e-04, t9 = 7.81794442939557092300e-05,
        t10 = 7.14072491382608190305e-05, t11 = -1.85586374855275456654e-05,
        t12 = 2.59073051863633712884e-05;
    const f64 pio4 = 7.85398163397448278999e-01, pio4_lo = 3.06161699786838301793e-17;
    u32 hx = sn_gpu_high(x);
    bool big = (hx & 0x7FFFFFFFu) >= 0x3FE59428u;
    bool negative = hx >> 31;
    if (big)
    {
        if (negative)
        {
            x = -x;
            y = -y;
        }
        x = (pio4 - x) + (pio4_lo - y);
        y = 0.0;
    }
    f64 z = x * x;
    f64 w = z * z;
    f64 r = t1 + w * (t3 + w * (t5 + w * (t7 + w * (t9 + w * t11))));
    f64 v = z * (t2 + w * (t4 + w * (t6 + w * (t8 + w * (t10 + w * t12)))));
    f64 s = z * x;
    r = y + z * (s * (r + v) + y) + s * t0;
    w = x + r;
    if (big)
    {
        s = (f64)(1 - 2 * odd);
        v = s - 2.0 * (x + (r - w * w / (w + s)));
        return negative ? -v : v;
    }
    if (!odd) return w;
    // -1 / (x + r) directly has up to 2 ulp error, so it is computed from split parts of w and of
    // its reciprocal.
    f64 w0 = sn_gpu_clear_low(w);
    v = r - (w0 - x);
    f64 a = -1.0 / w;
    f64 a0 = sn_gpu_clear_low(a);
    return a0 + a * (1.0 + a0 * w0 + a0 * v);
}

// 2/pi's fraction bits, 32 to a word, after two words of zeros that stand for the bits before
// the binary point (computed with mpmath; the first eight words are runtime/snail_gpu.h's
// sn_gpu_two_over_pi).
static const u32 sn_gpu_two_over_pi64[42] = { 0, 0,
    0xA2F9836Eu, 0x4E441529u, 0xFC2757D1u, 0xF534DDC0u, 0xDB629599u, 0x3C439041u, 0xFE5163ABu, 0xDEBBC561u,
    0xB7246E3Au, 0x424DD2E0u, 0x06492EEAu, 0x09D1921Cu, 0xFE1DEB1Cu, 0xB129A73Eu, 0xE88235F5u, 0x2EBB4484u,
    0xE99C7026u, 0xB45F7E41u, 0x3991D639u, 0x835339F4u, 0x9C845F8Bu, 0xBDF9283Bu, 0x1FF897FFu, 0xDE05980Fu,
    0xEF2F118Bu, 0x5A0A6D1Fu, 0x6D367ECFu, 0x27CB09B7u, 0x4F463F66u, 0x9E5FEA2Du, 0x7527BAC7u, 0xEBE5F17Bu,
    0x3D0739F7u, 0x8A5292EAu, 0x6BFB5FB1u, 0x1F8D5D08u, 0x56033046u, 0xFC7B6BABu, 0xF0CFBC20u, 0x9AF4361Du };

// Returns the 64 bits of 2/pi from bit k on, where bit 1 is the first after the binary point and
// the bits before it (k >= -63) are 0.
SN_INLINE u64 sn_gpu_two_over_pi_bits(i32 k)
{
    i32 p = k + 63;
    i32 word = p / 32, offset = p % 32;
    unsigned __int128 v = (unsigned __int128)sn_gpu_two_over_pi64[word] << 64
        | (unsigned __int128)sn_gpu_two_over_pi64[word + 1] << 32 | sn_gpu_two_over_pi64[word + 2];
    return (u64)((v << offset) >> 32);
}

// Payne and Hanek's reduction of a finite ax >= 2^20 * pi/2, exact: ax = m * 2^e with an integer m
// below 2^53, so ax * 2/pi mod 4 needs only the bits of 2/pi from bit e - 1 on, since the earlier
// ones make multiples of 4. With W the next 192 of them as an integer, m * W is a fixed-point
// number with 190 fraction bits, and the bits beyond W change it by less than 2^-137. Returns q
// with ax = r + q * pi/2 mod 2 pi, and r in [-pi/4, pi/4] as the double-double y0 + y1.
SN_INLINE i32 sn_gpu_reduce_large64(f64 ax, f64 *y0, f64 *y1)
{
    u64 b = sn_gpu_bits64(ax);
    i32 e = (i32)(b >> 52) - 1075;
    u64 m = (b & 0x000FFFFFFFFFFFFFull) | 0x0010000000000000ull;
    u64 w2 = sn_gpu_two_over_pi_bits(e - 1);
    u64 w1 = sn_gpu_two_over_pi_bits(e + 63);
    u64 w0 = sn_gpu_two_over_pi_bits(e + 127);
    unsigned __int128 p0 = (unsigned __int128)m * w0;
    unsigned __int128 p1 = (unsigned __int128)m * w1 + (u64)(p0 >> 64);
    unsigned __int128 p2 = (unsigned __int128)m * w2 + (u64)(p1 >> 64);
    // The product is p2 * 2^128 + low64(p1) * 2^64 + low64(p0): its integer part mod 4 is q, and f
    // holds the top 128 of its fraction bits.
    i32 q = (i32)(p2 >> 62) & 3;
    unsigned __int128 f = (unsigned __int128)((u64)p2 & 0x3FFFFFFFFFFFFFFFull) << 66
        | (unsigned __int128)(u64)p1 << 2 | (u64)p0 >> 62;
    // A fraction of a half or more rounds q up, leaving a negative remainder.
    bool negative = (u64)(f >> 127) != 0;
    if (negative)
    {
        q = (q + 1) & 3;
        f = 0 - f;
    }
    if (f == 0)
    {
        *y0 = 0.0;
        *y1 = 0.0;
        return q;
    }
    // The fraction as a double-double: its top 53 bits exactly, then the next 64 rounded.
    u64 top = (u64)(f >> 64);
    i32 z = top ? (i32)__builtin_clzll(top) : 64 + (i32)__builtin_clzll((u64)f);
    f <<= z;
    f64 fh = (f64)(u64)(f >> 75) * sn_gpu_double((u64)(1023 - 53 - z) << 52);
    f64 fl = (f64)(u64)(f >> 11) * sn_gpu_double((u64)(1023 - 117 - z) << 52);
    // r = f * pi/2, with pi/2 as a double-double.
    const f64 pio2_hi = 1.57079632679489655800e+00, pio2_lo = 6.12323399573676603587e-17;
    f64 rh = fh * pio2_hi;
    f64 rl = __builtin_fma(fh, pio2_hi, -rh) + (fh * pio2_lo + fl * pio2_hi);
    f64 r = rh + rl;
    rl = rl - (r - rh);
    *y0 = negative ? -r : r;
    *y1 = negative ? -rl : rl;
    return q;
}

// x reduced to y0 + y1 in [-pi/4, pi/4], a double-double, with x = y0 + y1 + q * pi/2 mod 2 pi;
// returns q (fdlibm __rem_pio2). Below about 2^20 * pi/2 this is Cody and Waite's reduction with
// pi/2 in three parts of 33 bits, each product with the quotient being exact; a second and third
// part are subtracted only when the remainder has cancelled enough bits to need them.
SN_INLINE i32 sn_gpu_reduce64(f64 x, f64 *y0, f64 *y1)
{
    u32 ix = sn_gpu_high(x) & 0x7FFFFFFFu;
    if (ix < 0x413921FBu)
    {
        const f64 pio2_1 = 1.57079632673412561417e+00, pio2_1t = 6.07710050650619224932e-11,
            pio2_2 = 6.07710050630396597660e-11, pio2_2t = 2.02226624879595063154e-21,
            pio2_3 = 2.02226624871116645580e-21, pio2_3t = 8.47842766036889956997e-32;
        f64 fn = __builtin_rint(x * 6.36619772367581382433e-01);
        f64 r = x - fn * pio2_1;
        f64 w = fn * pio2_1t;
        f64 y = r - w;
        i32 ex = (i32)(ix >> 20);
        i32 ey = (i32)((sn_gpu_high(y) >> 20) & 0x7FF);
        if (ex - ey > 16)
        {
            f64 t = r;
            w = fn * pio2_2;
            r = t - w;
            w = fn * pio2_2t - ((t - r) - w);
            y = r - w;
            ey = (i32)((sn_gpu_high(y) >> 20) & 0x7FF);
            if (ex - ey > 49)
            {
                t = r;
                w = fn * pio2_3;
                r = t - w;
                w = fn * pio2_3t - ((t - r) - w);
                y = r - w;
            }
        }
        *y0 = y;
        *y1 = (r - y) - w;
        return (i32)fn & 3;
    }
    i32 q = sn_gpu_reduce_large64(__builtin_fabs(x), y0, y1);
    // The reduction was of |x|, so a negative x is -r + (-q) pi/2.
    if (x < 0.0)
    {
        *y0 = -*y0;
        *y1 = -*y1;
        q = (0 - q) & 3;
    }
    return q;
}

static f64 sn_gpu_sin(f64 x)
{
    u32 ix = sn_gpu_high(x) & 0x7FFFFFFFu;
    if (ix <= 0x3FE921FBu)
        return ix < 0x3E500000u ? x : sn_gpu_sin_kernel(x, 0.0);
    if (ix >= 0x7FF00000u) return x - x;
    f64 y0, y1;
    i32 q = sn_gpu_reduce64(x, &y0, &y1);
    f64 s = (q & 1) ? sn_gpu_cos_kernel(y0, y1) : sn_gpu_sin_kernel(y0, y1);
    return (q & 2) ? -s : s;
}

static f64 sn_gpu_cos(f64 x)
{
    u32 ix = sn_gpu_high(x) & 0x7FFFFFFFu;
    if (ix <= 0x3FE921FBu)
        return ix < 0x3E46A09Eu ? 1.0 : sn_gpu_cos_kernel(x, 0.0);
    if (ix >= 0x7FF00000u) return x - x;
    f64 y0, y1;
    i32 q = sn_gpu_reduce64(x, &y0, &y1);
    f64 c = (q & 1) ? sn_gpu_sin_kernel(y0, y1) : sn_gpu_cos_kernel(y0, y1);
    return ((q + 1) & 2) ? -c : c;
}

static f64 sn_gpu_tan(f64 x)
{
    u32 ix = sn_gpu_high(x) & 0x7FFFFFFFu;
    if (ix <= 0x3FE921FBu)
        return ix < 0x3E400000u ? x : sn_gpu_tan_kernel(x, 0.0, 0);
    if (ix >= 0x7FF00000u) return x - x;
    f64 y0, y1;
    i32 q = sn_gpu_reduce64(x, &y0, &y1);
    return sn_gpu_tan_kernel(y0, y1, q & 1);
}

// ---- asin, acos, atan, atan2 -------------------------------------------------------------------

#define SN_GPU_PIO2_HI 1.57079632679489655800e+00
#define SN_GPU_PIO2_LO 6.12323399573676603587e-17

// Returns the rational approximation R(z) of (asin(x) - x) / x^3 at z = x^2 (fdlibm asin).
SN_INLINE f64 sn_gpu_asin_ratio(f64 z)
{
    const f64 ps0 = 1.66666666666666657415e-01, ps1 = -3.25565818622400915405e-01,
        ps2 = 2.01212532134862925881e-01, ps3 = -4.00555345006794114027e-02,
        ps4 = 7.91534994289814532176e-04, ps5 = 3.47933107596021167570e-05,
        qs1 = -2.40339491173441421878e+00, qs2 = 2.02094576023350569471e+00,
        qs3 = -6.88283971605453293030e-01, qs4 = 7.70381505559019352791e-02;
    f64 p = z * (ps0 + z * (ps1 + z * (ps2 + z * (ps3 + z * (ps4 + z * ps5)))));
    f64 q = 1.0 + z * (qs1 + z * (qs2 + z * (qs3 + z * qs4)));
    return p / q;
}

// Returns asin(x). It is x + x^3 R(x^2) below 0.5. Above, asin(x) = pi/2 - 2 asin(sqrt((1 - x) /
// 2)), with sqrt split into a high and low part where the cancellation would otherwise cost
// accuracy.
static f64 sn_gpu_asin(f64 x)
{
    u32 hx = sn_gpu_high(x);
    u32 ix = hx & 0x7FFFFFFFu;
    if (ix >= 0x3FF00000u)
    {
        // |x| = 1 gives +-pi/2; |x| > 1 and NaN give NaN.
        if (((ix - 0x3FF00000u) | (u32)sn_gpu_bits64(x)) == 0) return x * SN_GPU_PIO2_HI;
        return (x - x) / (x - x);
    }
    if (ix < 0x3FE00000u)
    {
        if (ix < 0x3E500000u) return x;
        return x + x * sn_gpu_asin_ratio(x * x);
    }
    f64 z = (1.0 - __builtin_fabs(x)) * 0.5;
    f64 s = __builtin_sqrt(z);
    f64 r = sn_gpu_asin_ratio(z);
    f64 y;
    if (ix >= 0x3FEF3333u)
        y = SN_GPU_PIO2_HI - (2.0 * (s + s * r) - SN_GPU_PIO2_LO);
    else
    {
        // f + c = sqrt(z).
        f64 f = sn_gpu_clear_low(s);
        f64 c = (z - f * f) / (s + f);
        y = 0.5 * SN_GPU_PIO2_HI - (2.0 * s * r - (SN_GPU_PIO2_LO - 2.0 * c) - (0.5 * SN_GPU_PIO2_HI - 2.0 * f));
    }
    return hx >> 31 ? -y : y;
}

static f64 sn_gpu_acos(f64 x)
{
    u32 hx = sn_gpu_high(x);
    u32 ix = hx & 0x7FFFFFFFu;
    if (ix >= 0x3FF00000u)
    {
        // acos(1) = 0 and acos(-1) = pi; |x| > 1 and NaN give NaN.
        if (((ix - 0x3FF00000u) | (u32)sn_gpu_bits64(x)) == 0) return hx >> 31 ? 2.0 * SN_GPU_PIO2_HI : 0.0;
        return (x - x) / (x - x);
    }
    if (ix < 0x3FE00000u)
    {
        if (ix <= 0x3C600000u) return SN_GPU_PIO2_HI;
        return SN_GPU_PIO2_HI - (x - (SN_GPU_PIO2_LO - x * sn_gpu_asin_ratio(x * x)));
    }
    if (hx >> 31)
    {
        f64 z = (1.0 + x) * 0.5;
        f64 s = __builtin_sqrt(z);
        f64 w = sn_gpu_asin_ratio(z) * s - SN_GPU_PIO2_LO;
        return 2.0 * (SN_GPU_PIO2_HI - (s + w));
    }
    f64 z = (1.0 - x) * 0.5;
    f64 s = __builtin_sqrt(z);
    f64 df = sn_gpu_clear_low(s);
    f64 c = (z - df * df) / (s + df);
    f64 w = sn_gpu_asin_ratio(z) * s + c;
    return 2.0 * (df + w);
}

// atan by fdlibm's reduction to |x| < 7/16 around atan(1/2), atan(1), atan(3/2) and atan(inf),
// each given as a high and low part, then an odd polynomial.
static f64 sn_gpu_atan(f64 x)
{
    const f64 atan_hi[4] = { 4.63647609000806093515e-01, 7.85398163397448278999e-01, 9.82793723247329054082e-01,
        1.57079632679489655800e+00 };
    const f64 atan_lo[4] = { 2.26987774529616870924e-17, 3.06161699786838301793e-17, 1.39033110312309984516e-17,
        6.12323399573676603587e-17 };
    const f64 at0 = 3.33333333333329318027e-01, at1 = -1.99999999998764832476e-01,
        at2 = 1.42857142725034663711e-01, at3 = -1.11111104054623557880e-01,
        at4 = 9.09088713343650656196e-02, at5 = -7.69187620504482999495e-02,
        at6 = 6.66107313738753120669e-02, at7 = -5.83357013379057348645e-02,
        at8 = 4.97687799461593236017e-02, at9 = -3.65315727442169155270e-02,
        at10 = 1.62858201153657823623e-02;
    u32 hx = sn_gpu_high(x);
    bool negative = hx >> 31;
    u32 ix = hx & 0x7FFFFFFFu;
    i32 id;
    if (ix >= 0x44100000u)
    {
        // |x| >= 2^66, or NaN.
        if (x != x) return x;
        return negative ? -atan_hi[3] : atan_hi[3];
    }
    if (ix < 0x3FDC0000u)
    {
        if (ix < 0x3E400000u) return x;
        id = -1;
    }
    else
    {
        x = __builtin_fabs(x);
        if (ix < 0x3FF30000u)
        {
            if (ix < 0x3FE60000u)
            {
                id = 0;
                x = (2.0 * x - 1.0) / (2.0 + x);
            }
            else
            {
                id = 1;
                x = (x - 1.0) / (x + 1.0);
            }
        }
        else if (ix < 0x40038000u)
        {
            id = 2;
            x = (x - 1.5) / (1.0 + 1.5 * x);
        }
        else
        {
            id = 3;
            x = -1.0 / x;
        }
    }
    f64 z = x * x;
    f64 w = z * z;
    f64 s1 = z * (at0 + w * (at2 + w * (at4 + w * (at6 + w * (at8 + w * at10)))));
    f64 s2 = w * (at1 + w * (at3 + w * (at5 + w * (at7 + w * at9))));
    if (id < 0) return x - x * (s1 + s2);
    z = atan_hi[id] - (x * (s1 + s2) - atan_lo[id] - x);
    return negative ? -z : z;
}

// Computes C's `atan2`: its special cases (C17 F.10.1.4), signed zeros included, then atan(|y / x|)
// placed in its quadrant (fdlibm atan2).
static f64 sn_gpu_atan2(f64 y, f64 x)
{
    const f64 pi = 3.1415926535897931160e+00, pi_lo = 1.2246467991473531772e-16;
    if (x != x || y != y) return x + y;
    if (x == 1.0) return sn_gpu_atan(y);
    u32 hx = sn_gpu_high(x), hy = sn_gpu_high(y);
    u32 m = (hy >> 31) | ((hx >> 30) & 2);  // 2 * sign(x) + sign(y)
    u32 ix = hx & 0x7FFFFFFFu, iy = hy & 0x7FFFFFFFu;
    if (y == 0.0) return m == 0 || m == 1 ? y : m == 2 ? pi : -pi;
    if (x == 0.0) return m & 1 ? -SN_GPU_PIO2_HI : SN_GPU_PIO2_HI;
    if (ix == 0x7FF00000u)
    {
        if (iy == 0x7FF00000u)
            return m == 0 ? pi / 4 : m == 1 ? -pi / 4 : m == 2 ? 3 * pi / 4 : -3 * pi / 4;
        return m == 0 ? 0.0 : m == 1 ? -0.0 : m == 2 ? pi : -pi;
    }
    // |y / x| > 2^64.
    if (ix + (64u << 20) < iy || iy == 0x7FF00000u) return m & 1 ? -SN_GPU_PIO2_HI : SN_GPU_PIO2_HI;
    // atan(|y / x|), without a spurious underflow when it is below 2^-64 and x < 0.
    f64 z = (m & 2) && iy + (64u << 20) < ix ? 0.0 : sn_gpu_atan(__builtin_fabs(y / x));
    if (m == 0) return z;
    if (m == 1) return -z;
    if (m == 2) return pi - (z - pi_lo);
    return (z - pi_lo) - pi;
}

// ---- expm1, sinh, cosh, tanh -------------------------------------------------------------------

// e^r - 1 for |r| <= ln2 / 2, as r + r^2 q with q the Taylor series of (e^r - 1 - r) / r^2 to its
// r^11 term; the next is below 2^-60 relative to the result.
SN_INLINE f64 sn_gpu_expm1_series(f64 r)
{
    f64 q = 1.0 / 6227020800.0;
    q = __builtin_fma(q, r, 1.0 / 479001600.0);
    q = __builtin_fma(q, r, 1.0 / 39916800.0);
    q = __builtin_fma(q, r, 1.0 / 3628800.0);
    q = __builtin_fma(q, r, 1.0 / 362880.0);
    q = __builtin_fma(q, r, 1.0 / 40320.0);
    q = __builtin_fma(q, r, 1.0 / 5040.0);
    q = __builtin_fma(q, r, 1.0 / 720.0);
    q = __builtin_fma(q, r, 1.0 / 120.0);
    q = __builtin_fma(q, r, 1.0 / 24.0);
    q = __builtin_fma(q, r, 1.0 / 6.0);
    q = __builtin_fma(q, r, 0.5);
    return __builtin_fma(r, r * q, r);
}

// e^x - 1, accurate near 0 where exp(x) - 1 would cancel: x = n ln2 + r, and e^x - 1 is
// 2^n (e^r - 1) + (2^n - 1), where 2^n - 1 is exact for the n that need it.
static f64 sn_gpu_expm1(f64 x)
{
    if (x != x) return x;
    if (x > 709.782712893383996843) return SN_GPU_INF64;
    if (x < -40.0) return -1.0;
    if (__builtin_fabs(x) <= 0.346573590279972654709) return sn_gpu_expm1_series(x);
    f64 n = __builtin_rint(x * 1.44269504088896340736);
    f64 r = __builtin_fma(n, -6.93147180369123816490e-01, x);
    r = __builtin_fma(n, -1.90821492927058770002e-10, r);
    f64 em = sn_gpu_expm1_series(r);
    i32 k = (i32)n;
    if (k >= 53 || k <= -2) return sn_gpu_scale64(em + 1.0, k) - 1.0;
    return sn_gpu_scale64(em, k) + (sn_gpu_scale64(1.0, k) - 1.0);
}

// e^x / 2 for x up to log(2 * DBL_MAX), past where e^x overflows.
SN_INLINE f64 sn_gpu_exp_half64(f64 x)
{
    if (x > 710.475860073943942) return SN_GPU_INF64;
    f64 n = __builtin_rint(x * 1.44269504088896340736);
    f64 r = __builtin_fma(n, -6.93147180369123816490e-01, x);
    r = __builtin_fma(n, -1.90821492927058770002e-10, r);
    return sn_gpu_scale64(sn_gpu_exp_series(r), (i32)n - 1);
}

// musl's sinh, cosh and tanh: each from expm1 where e^x is near 1, from exp beyond.
static f64 sn_gpu_sinh(f64 x)
{
    f64 a = __builtin_fabs(x);
    if (a != a) return x;
    f64 h = sn_gpu_high(x) >> 31 ? -0.5 : 0.5;
    u32 w = sn_gpu_high(a);
    if (w < 0x40862E42u)
    {
        f64 t = sn_gpu_expm1(a);
        if (w < 0x3FF00000u)
        {
            if (w < 0x3FF00000u - (26u << 20)) return x;
            return h * (2.0 * t - t * t / (t + 1.0));
        }
        return h * (t + t / (t + 1.0));
    }
    return 2.0 * h * sn_gpu_exp_half64(a);
}

static f64 sn_gpu_cosh(f64 x)
{
    f64 a = __builtin_fabs(x);
    if (a != a) return a;
    u32 w = sn_gpu_high(a);
    if (w < 0x3FE62E42u)
    {
        if (w < 0x3FF00000u - (26u << 20)) return 1.0;
        f64 t = sn_gpu_expm1(a);
        return 1.0 + t * t / (2.0 * (1.0 + t));
    }
    if (w < 0x40862E42u)
    {
        f64 t = sn_gpu_exp(a);
        return 0.5 * (t + 1.0 / t);
    }
    return sn_gpu_exp_half64(a);
}

static f64 sn_gpu_tanh(f64 x)
{
    f64 a = __builtin_fabs(x);
    bool negative = sn_gpu_high(x) >> 31;
    u32 w = sn_gpu_high(a);
    f64 t;
    if (w > 0x3FE193EAu)
    {
        // |x| > log(3) / 2, or NaN.
        if (a != a) return x;
        if (w > 0x40340000u)
            t = 1.0;
        else
        {
            t = sn_gpu_expm1(2.0 * a);
            t = 1.0 - 2.0 / (t + 2.0);
        }
    }
    else if (w > 0x3FD058AEu)
    {
        // |x| > log(5/3) / 2.
        t = sn_gpu_expm1(2.0 * a);
        t = t / (t + 2.0);
    }
    else if (w >= 0x00100000u)
    {
        t = sn_gpu_expm1(-2.0 * a);
        t = -t / (t + 2.0);
    }
    else
        t = a;
    return negative ? -t : t;
}

// ---- pow ---------------------------------------------------------------------------------------

// Returns log2(x) for a finite x > 0, as the double-double hi + lo returned and stored in *lo,
// accurate to about 2^-64 relative. x = 2^k m with m in [sqrt(1/2), sqrt(2)), and log(m) = 2
// atanh(s) = 2s + 2s^3/3 + 2s^5 P(s^2) with s = (m - 1) / (m + 1). s, the cubic term and every sum
// that would lose bits are double-doubles; the rest of the series is at most 2^-12 of the result,
// so a plain double suffices for it.
SN_INLINE f64 sn_gpu_log2_dd(f64 x, f64 *lo)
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
    // m - 1 is exact; m + 1 is split exactly into den + den_lo (TwoSum).
    f64 num = m - 1.0;
    f64 den = m + 1.0;
    f64 back = den - 1.0;
    f64 den_lo = (1.0 - (den - back)) + (m - back);
    f64 s = num / den;
    f64 s_lo = (__builtin_fma(-s, den, num) - s * den_lo) / den;
    // s^3 * 2/3 as cube_hi + cube_lo, with 2/3 as a double-double.
    f64 z = s * s;
    f64 z_lo = __builtin_fma(s, s, -z);
    f64 c = s * z;
    f64 c_lo = __builtin_fma(s, z, -c) + s * z_lo;
    const f64 two_thirds = 6.66666666666666629659e-01, two_thirds_lo = 3.70074341541718826e-17;
    f64 cube = c * two_thirds;
    f64 cube_lo = __builtin_fma(c, two_thirds, -cube) + (c * two_thirds_lo + c_lo * two_thirds);
    // 2 s^5 (1/5 + z/7 + ... + z^9/23).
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
    f64 rest = 2.0 * c * z * p;
    // log(m) = 2s + cube + (2 s_lo + cube_lo + 2 s^2 s_lo + rest), summed without losing bits.
    f64 l1 = 2.0 * s + cube;
    f64 e1 = cube - (l1 - 2.0 * s);
    f64 tail = e1 + (2.0 * s_lo + cube_lo + 2.0 * z * s_lo + rest);
    f64 lh = l1 + tail;
    f64 ll = tail - (lh - l1);
    // log2(x) = k + log(m) * log2(e), with log2(e) as a double-double.
    const f64 log2e = 1.44269504088896338700e+00, log2e_lo = 2.03552737409310327e-17;
    f64 ph = lh * log2e;
    f64 pl = __builtin_fma(lh, log2e, -ph) + (lh * log2e_lo + ll * log2e);
    f64 kf = (f64)k;
    f64 h = kf + ph;
    f64 v = h - kf;
    f64 err = (kf - (h - v)) + (ph - v);
    f64 l = err + pl;
    f64 r = h + l;
    *lo = l - (r - h);
    return r;
}

// These return true if `y` is an integer, and if it is an odd one.
SN_INLINE bool sn_gpu_is_integer64(f64 y) { return __builtin_trunc(y) == y; }
SN_INLINE bool sn_gpu_is_odd64(f64 y)
{
    return __builtin_fabs(y) < 0x1p53 && sn_gpu_is_integer64(y) && ((i64)y & 1);
}

// Computes C's `pow`: its special cases (C17 F.10.4.4), then 2^t for t = y log2 |x| in
// double-double: t = n + f with n an integer, and 2^f = e^(f ln2) from the exp series with a
// first-order correction for the low part.
static f64 sn_gpu_pow(f64 x, f64 y)
{
    if (y == 0.0 || x == 1.0) return 1.0;
    if (x != x || y != y) return x + y;
    f64 ax = __builtin_fabs(x), ay = __builtin_fabs(y);
    bool odd = sn_gpu_is_odd64(y);
    bool negative = sn_gpu_bits64(x) >> 63;
    if (ay == SN_GPU_INF64)
    {
        if (ax == 1.0) return 1.0;
        return (ax < 1.0) == (y < 0.0) ? SN_GPU_INF64 : 0.0;
    }
    if (ax == 0.0 || ax == SN_GPU_INF64)
    {
        // x is zero or infinite: the result is 0 or inf, negative only when x is negative and y is
        // an odd integer.
        f64 size = (ax == 0.0) == (y < 0.0) ? SN_GPU_INF64 : 0.0;
        return negative && odd ? -size : size;
    }
    if (negative && !sn_gpu_is_integer64(y)) return __builtin_nan("");
    f64 l_lo;
    f64 l = sn_gpu_log2_dd(ax, &l_lo);
    f64 t = y * l;
    f64 t_lo = __builtin_fma(y, l, -t) + y * l_lo;
    // Beyond these the result overflows to infinity or underflows to zero.
    if (t > 1100.0) return negative && odd ? -SN_GPU_INF64 : SN_GPU_INF64;
    if (t < -1200.0) return negative && odd ? -0.0 : 0.0;
    f64 n = __builtin_rint(t);
    f64 f = (t - n) + t_lo;
    f64 f_lo = t_lo - (f - (t - n));
    // r = f * ln2 as a double-double.
    const f64 ln2 = 6.93147180559945286227e-01, ln2_lo = 2.31904681384629956e-17;
    f64 r = f * ln2;
    f64 r_lo = __builtin_fma(f, ln2, -r) + (f * ln2_lo + f_lo * ln2);
    f64 e = sn_gpu_exp_series(r);
    e = __builtin_fma(e, r_lo, e);
    f64 result = sn_gpu_scale64(e, (i32)n);
    return negative && odd ? -result : result;
}

// ---- hypot -------------------------------------------------------------------------------------

// Returns sqrt(x^2 + y^2) without overflow or underflow. Both are scaled by a power of two so the
// larger is near 1. The squares and their sum are double-doubles, and one Newton step corrects the
// square root, which makes the result nearly always correctly rounded.
static f64 sn_gpu_hypot(f64 x, f64 y)
{
    f64 ax = __builtin_fabs(x), ay = __builtin_fabs(y);
    if (ax == SN_GPU_INF64 || ay == SN_GPU_INF64) return SN_GPU_INF64;
    if (ax != ax || ay != ay) return ax + ay;
    if (ax < ay)
    {
        f64 t = ax;
        ax = ay;
        ay = t;
    }
    // y^2 below 2^-120 x^2 does not change the rounded result.
    if (ay == 0.0 || ay < ax * 0x1p-60) return ax;
    i32 e = (i32)((sn_gpu_bits64(ax) >> 52) & 0x7FF) - 1023;
    f64 xs = sn_gpu_scale64(ax, -e), ys = sn_gpu_scale64(ay, -e);
    f64 sx = xs * xs, ex = __builtin_fma(xs, xs, -sx);
    f64 sy = ys * ys, ey = __builtin_fma(ys, ys, -sy);
    f64 s = sx + sy;
    f64 lo = ((sx - s) + sy) + ex + ey;
    f64 h = __builtin_sqrt(s);
    h += (__builtin_fma(-h, h, s) + lo) / (2.0 * h);
    return sn_gpu_scale64(h, e);
}

// ---- erf ---------------------------------------------------------------------------------------

// Returns erf(x). It is x + x P(x^2) for |x| < 0.875, with P the Taylor series of (erf(x) - x) / x
// to its x^34 term. Above, erf(x) = 1 - e^(-x^2) h(x), where h(x) = erfc(x) e^(x^2) is a polynomial
// in t = |x| - mid on [0.875, 2), [2, 3.5) and [3.5, 6), each fitted to well below what the result
// can show. x^2 is split into hi + lo exactly, so e^(-x^2) = e^(-hi) (1 - lo) loses no accuracy to
// its rounding. From 6 on, erf is 1.
static f64 sn_gpu_erf(f64 x)
{
    f64 a = __builtin_fabs(x);
    if (a != a) return x;
    if (a < 0.875)
    {
        if (a < 0x1p-28) return __builtin_fma(x, 0.1283791670955126, x);
        f64 z = x * x;
        f64 p = -9.063970842808673e-17;
        p = __builtin_fma(p, z, 1.6342614095367152e-15);
        p = __builtin_fma(p, z, -2.7835162072109215e-14);
        p = __builtin_fma(p, z, 4.4632242632864775e-13);
        p = __builtin_fma(p, z, -6.7113668551641105e-12);
        p = __builtin_fma(p, z, 9.422759064650411e-11);
        p = __builtin_fma(p, z, -1.2290555301717928e-09);
        p = __builtin_fma(p, z, 1.4807192815879218e-08);
        p = __builtin_fma(p, z, -1.6365844691234924e-07);
        p = __builtin_fma(p, z, 1.6462114365889248e-06);
        p = __builtin_fma(p, z, -1.492565035840625e-05);
        p = __builtin_fma(p, z, 0.00012055332981789664);
        p = __builtin_fma(p, z, -0.0008548327023450853);
        p = __builtin_fma(p, z, 0.005223977625442188);
        p = __builtin_fma(p, z, -0.026866170645131252);
        p = __builtin_fma(p, z, 0.11283791670955126);
        p = __builtin_fma(p, z, -0.37612638903183754);
        p = __builtin_fma(p, z, 0.1283791670955126);
        return __builtin_fma(x, p, x);
    }
    if (a >= 6.0) return x < 0.0 ? -1.0 : 1.0;
    f64 h;
    if (a < 2.0)
    {
        f64 t = a - 1.4375;
        h = 1.2344060727644067e-09;
        h = __builtin_fma(h, t, -4.775183737159731e-09);
        h = __builtin_fma(h, t, 1.62373004467932e-08);
        h = __builtin_fma(h, t, -5.989732500855935e-08);
        h = __builtin_fma(h, t, 2.1702482881930377e-07);
        h = __builtin_fma(h, t, -7.634534875752719e-07);
        h = __builtin_fma(h, t, 2.6163097356343333e-06);
        h = __builtin_fma(h, t, -8.722718461638224e-06);
        h = __builtin_fma(h, t, 2.823682842584818e-05);
        h = __builtin_fma(h, t, -8.856550967430691e-05);
        h = __builtin_fma(h, t, 0.000268497055213103);
        h = __builtin_fma(h, t, -0.0007845092984877243);
        h = __builtin_fma(h, t, 0.002201720337896718);
        h = __builtin_fma(h, t, -0.005910755531109502);
        h = __builtin_fma(h, t, 0.01510187208964345);
        h = __builtin_fma(h, t, -0.036485829956617144);
        h = __builtin_fma(h, t, 0.08265212474192431);
        h = __builtin_fma(h, t, -0.1735411742514421);
        h = __builtin_fma(h, t, 0.33211756272837234);
    }
    else if (a < 3.5)
    {
        f64 t = a - 2.75;
        h = 8.831959586426476e-11;
        h = __builtin_fma(h, t, -4.056754880659121e-10);
        h = __builtin_fma(h, t, 1.6207327188991065e-09);
        h = __builtin_fma(h, t, -7.156467021431838e-09);
        h = __builtin_fma(h, t, 3.121415013712102e-08);
        h = __builtin_fma(h, t, -1.3264839014463818e-07);
        h = __builtin_fma(h, t, 5.519743740073735e-07);
        h = __builtin_fma(h, t, -2.247366566986457e-06);
        h = __builtin_fma(h, t, 8.94015629298454e-06);
        h = __builtin_fma(h, t, -3.469861074039318e-05);
        h = __builtin_fma(h, t, 0.0001311818005084561);
        h = __builtin_fma(h, t, -0.00048219508487679243);
        h = __builtin_fma(h, t, 0.0017195818852900986);
        h = __builtin_fma(h, t, -0.005934337897002171);
        h = __builtin_fma(h, t, 0.019758592987322854);
        h = __builtin_fma(h, t, -0.06323763756063479);
        h = __builtin_fma(h, t, 0.1936620962790687);
    }
    else
    {
        f64 t = a - 4.75;
        h = -3.637168322786334e-11;
        h = __builtin_fma(h, t, 2.1605238078652918e-10);
        h = __builtin_fma(h, t, -1.0693784384105536e-09);
        h = __builtin_fma(h, t, 6.173315508932439e-09);
        h = __builtin_fma(h, t, -3.5608039480012836e-08);
        h = __builtin_fma(h, t, 2.0036663468155427e-07);
        h = __builtin_fma(h, t, -1.1115609470604207e-06);
        h = __builtin_fma(h, t, 6.081073403414264e-06);
        h = __builtin_fma(h, t, -3.277578290599404e-05);
        h = __builtin_fma(h, t, 0.00017392831480289404);
        h = __builtin_fma(h, t, -0.0009080988968563344);
        h = __builtin_fma(h, t, 0.004661326367919034);
        h = __builtin_fma(h, t, -0.023503448598165916);
        h = __builtin_fma(h, t, 0.1163027072102641);
    }
    f64 hi = a * a;
    f64 lo = __builtin_fma(a, a, -hi);
    f64 e = sn_gpu_exp(-hi);
    e = __builtin_fma(-e, lo, e);
    f64 r = 1.0 - e * h;
    return x < 0.0 ? -r : r;
}
