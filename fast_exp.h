#pragma once
// Include after engine_math.h. Match math::exp2_frac with separate binary32
// multiplies and adds, round-to-nearest-even, not fused multiply-add.
namespace wurli {
namespace exp_bits {

// Return RN(a*b / 2^23) at binary32 precision, in the original exponent
// scale. A product with bit 47 set therefore has an even significand here.
inline unsigned product(unsigned a, unsigned b) {
    const unsigned al = a & 65535u, ah = a >> 16;
    const unsigned bl = b & 65535u, bh = b >> 16;
    const unsigned low = al * bl;
    unsigned high = (ah * bh << 16) + ah * bl + al * bh + (low >> 16);
    high |= (low & 65535u) != 0;  // Sticky below both possible guard bits.
    const unsigned wide = high >> 31;
    const unsigned odd = (high >> (7 + wide)) & 1u;
    return ((high + ((64u << wide) - 1u) + odd) >> 7) & ~wide;
}

// RN(c + p / 2^shift) in units of the result's last bit. In a tie the
// parity of the entire truncated sum matters, not just the product's.
inline unsigned add(unsigned c, unsigned p, unsigned shift) {
    const unsigned odd = (c + (p >> shift)) & 1u;
    return c + ((p + ((1u << (shift - 1)) - 1u) + odd) >> shift);
}

}  // namespace exp_bits

inline float fast_exp(float x) {
    static_assert(sizeof(float) == 4 && sizeof(unsigned) == 4, "binary32 required");
    unsigned bits;
    __builtin_memcpy(&bits, &x, sizeof bits);
    if (bits > 0x3f000000u) return math::exp2_frac(x);
    // The penultimate value is at most 0.828428, so the final increment
    // for x < 2^-24 is strictly below half an ulp of 1, even after RN.
    if (bits < 0x33800000u) return 1.0f;

    using exp_bits::product;
    using exp_bits::add;
    const unsigned m = (bits & 0x7fffffu) | 0x800000u;
    const unsigned k = 127u - (bits >> 23);  // x = m * 2^(-23-k), k = 1..24.

    // Hidden-bit significands of c6..c0. By monotonicity the endpoints
    // bound each sum: exponents -13,-10,-7,-5,(-3 or -2),-1,0.
    unsigned y = add(0xa24c71u, product(0xe55585u, m), k + 3);
    y = add(0x9eb2d3u, product(y, m), k + 3);
    y = add(0xe33ddbu, product(y, m), k + 2);

    // Pick the c2 sum's scale BEFORE rounding. c2 is even, so shifting it
    // loses nothing. A carry to exactly 2^24 from below is also exact in
    // the lower scale: the next product still fits because m < 2^24.
    const unsigned p = product(y, m);
    const unsigned up = (0xf5ff24u + (p >> (k + 2))) >> 24;
    y = add(0xf5ff24u >> up, p, k + 2 + up);
    y = add(0xb17212u, product(y, m), k + 2 - up);
    y = add(0x800000u, product(y, m), k + 1);

    bits = (126u << 23) + y;  // y already includes the hidden bit of 1.x.
    float result;
    __builtin_memcpy(&result, &bits, sizeof result);
    return result;
}

}  // namespace wurli
