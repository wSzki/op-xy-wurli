#pragma once
#include "fast_exp.h"
#include <opxy/math/Q31.hpp>

// Arithmetic for the native strike grid only. All operands are positive
// normals unless noted. No change of precision at a model rounding point.
namespace wurli {
namespace strike_bits {
using U64 = unsigned long long;
using opxy::q31::wide;

inline unsigned bits(float x) {
    unsigned b;
    __builtin_memcpy(&b, &x, sizeof b);
    return b;
}

inline float number(unsigned b) {
    float x;
    __builtin_memcpy(&x, &b, sizeof x);
    return x;
}

inline unsigned mant(unsigned b) { return (b & 0x7fffffu) | 0x800000u; }

// Binary32 division. Newton iteration supplies only an estimate. Resolve
// the last bit by the exact integer remainder, not by reciprocal rounding.
inline float divide(float a, float b) {
    using opxy::q31::multiply;
    const unsigned n = mant(bits(a)), d = mant(bits(b));
    const unsigned down = n < d;
    const opxy::i32 y = d << 7;  // Q31, 1/2 <= y < 1
    // z = 1/(4*y). The linear seed (12 - 8*y)/17 bounds |1-4*y*z|
    // by 1/17 before truncation. Each step squares that error and adds
    // < 16/2^31 from the two truncations (z stays below 0.54).
    opxy::i32 z = multiply(0x60000000 - (y >> 1), 0x78787878);
    for (unsigned i = 0; i < 3; ++i)
        z += 4 * multiply(z, 0x20000000 - multiply(y, z));
    // Relative error < 1e-8: less than 0.17 unit before flooring q.
    // Thus -d/2 < r < 3*d/2, and the low 32 bits recover it exactly.
    // Halfway is impossible: d < 2^24, numerator divisible by 2^23.
    const unsigned q = multiply(n << (1 + down), z);
    const opxy::i32 r = (opxy::i32)((n << (23 + down)) - q * d);
    const unsigned scale = (bits(a) >> 23) + 126u - (bits(b) >> 23) - down;
    return number((scale << 23) + q + (2 * r > (opxy::i32)d));
}

// Positive dyadic value m / 2^shift. Keep the significand split into
// signed-multiplier-sized limbs for the 53 x 24 bit product.
struct Dyadic { U64 m; unsigned shift; };

inline Dyadic times_float(double x, float y) {
    static_assert(sizeof(double) == 8 && sizeof(U64) == 8, "binary64 required");
    U64 raw;
    __builtin_memcpy(&raw, &x, sizeof raw);
    const unsigned hi = ((unsigned)(raw >> 23) & 0x1fffffffu) | 0x20000000u;
    const unsigned lo = (unsigned)raw & 0x7fffffu;
    const unsigned f = mant(bits(y));
    const U64 tail = wide(lo, f);
    const U64 full = wide(hi, f) + (tail >> 23);
    const unsigned up = (unsigned)(full >> 53);
    const unsigned rest = ((unsigned)tail & 0x7fffffu) | (((unsigned)full & up) << 23);
    const unsigned half = 1u << (22 + up);
    const U64 m = full >> up;
    const unsigned shift = 52u + 1023u + 127u - (unsigned)(raw >> 52) - (bits(y) >> 23) - up;
    return {m + (rest > half || (rest == half && (m & 1u))), shift};
}

// Native upper modes 1..3 have 4 < freq*dwell < 41. Square the rounded
// binary64 x and scale by 1/128, with a guard for double-rounding ties.
inline float squared(double freq, float dwell) {
    const Dyadic x = times_float(freq, dwell);
    const unsigned h = (unsigned)(x.m >> 26), l = (unsigned)x.m & 0x3ffffffu;
    // In units of 2^52, omit (l/2^26)^2 and truncate 2*h*l/2^26.
    // Together these lose < 2 units; binary64 rounding adds <= 1.
    const U64 sq = wide(h, h) + (wide(h, l) >> 25);
    const unsigned top = 52u + (unsigned)(sq >> 53);
    const unsigned shift = top - 23;
    const unsigned half = 1u << (shift - 1);
    if ((((unsigned)sq - half + 3u) & (2u * half - 1u)) <= 6u) {
        const double exact = freq * dwell;
        return (float)(exact * exact / 128.0);
    }
    const unsigned scale = top + 126u - (2u * x.shift - 52u + 7u);
    return number((scale << 23) + (unsigned)((sq + half) >> shift));
}

// Convert a positive fraction to binary32, rounding ties to even. Very
// small residues already produce 1.0 in fast_exp, even when rounded up.
inline float fraction(U64 m, unsigned shift) {
    if (!m) return 0.0f;
    const unsigned high = (unsigned)(m >> 32);
    const unsigned top = high ? 63u - __builtin_clz(high) : 31u - __builtin_clz((unsigned)m);
    if (top + 24 < shift) return 0.0f;
    if (top <= 23) return number(((126u + top - shift) << 23) + ((unsigned)m << (23 - top)));
    const unsigned drop = top - 23;
    const unsigned half = 1u << (drop - 1);
    const unsigned odd = (unsigned)(m >> drop) & 1u;
    return number(((126u + top - shift) << 23) + (unsigned)((m + half - 1u + odd) >> drop));
}

// 2^(-e): use the same nearest integer (ties upward for -e) and the
// same separately rounded polynomial and reciprocal as the float path.
inline float negative_power(Dyadic e) {
    unsigned power = 0;
    bool reciprocal = true;
    if (e.shift <= 53) {
        const U64 one = 1ULL << e.shift;
        power = (unsigned)(e.m >> e.shift);
        e.m &= one - 1;
        if (e.m > (one >> 1)) {
            ++power;
            e.m = one - e.m;
            reciprocal = false;
        }
    }
    const float f = fast_exp(fraction(e.m, e.shift));
    return number(bits(reciprocal ? divide(1.0f, f) : f) - (power << 23));
}

inline float velocity_scale(float exponent, float log_curve) {
    // Both arguments are binary32, so their product is exact in binary64.
    const unsigned a = bits(exponent), b = bits(log_curve) & 0x7fffffffu;
    if (!b) return 1.0f;
    return negative_power({(U64)wide(mant(a), mant(b)), 300u - (a >> 23) - (b >> 23)});
}

// Compute int(amp*a*b + 0.5) with the original two binary64 multiplies
// and add at ambiguous boundaries only. All factors are <= 1 except amp.
inline opxy::i32 amplitude(opxy::i32 amp, float a, float b) {
    const unsigned x = bits(a), y = bits(b);
    const U64 m = wide(mant(x), mant(y));
    const unsigned shift = 280u - (x >> 23) - (y >> 23);
    // Exact floor of the integer product / 2^20, less than 2^59. The
    // three binary64 roundings plus truncation cost < 512 of these units.
    const U64 p = wide(amp, (unsigned)(m >> 20)) + (wide(amp, (unsigned)m & 0xfffffu) >> 20);
    if (shift > 59) return 0;
    const U64 half = 1ULL << (shift - 1);
    if (((p - half + 512u) & (2u * half - 1u)) <= 1024u)
        return (opxy::i32)((double)amp * a * b + 0.5);
    return (opxy::i32)((p + half) >> shift);
}

}  // namespace strike_bits
}  // namespace wurli
