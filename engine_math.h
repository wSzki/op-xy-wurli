#pragma once
// wurli math helpers: freestanding C++11, no <cmath>, no allocation, no statics.
// Note-on uses log2 and exponentials to stage the reed and its strike.
// None of these floating-point helpers run in the per-sample oscillator loop.
// Coefficients are Chebyshev fits, verified in float32 arithmetic:
//   2^x on [0,1):  max relative error 1.2e-7
//   log2(1+m):     max absolute error 8.1e-7 (deg 7)
//   sin/cos on [0,pi/2): max absolute error 1.7e-5 (deg 7/6)

namespace wurli {

const float PI_F = 3.14159265358979f;

namespace math {

// 2^x for x in [0, 1), degree-6 Chebyshev fit.
// The host oracle uses volatile products to prevent fused multiply-add.
// Blackfin already rounds each product; keep its intermediates in registers.
template<class Product = float>
inline float exp2_frac(float x) {
    const float c0 = 1.0f;
    const float c1 = 0.69314682f;
    const float c2 = 0.24023110f;
    const float c3 = 0.05547891f;
    const float c4 = 0.00968619f;
    const float c5 = 0.00123824f;
    const float c6 = 0.00021871f;
    const Product p5 = c6 * x;
    const Product p4 = (p5 + c5) * x;
    const Product p3 = (p4 + c4) * x;
    const Product p2 = (p3 + c3) * x;
    const Product p1 = (p2 + c2) * x;
    const Product p0 = (p1 + c1) * x;
    return p0 + c0;
}

// floor(x + 0.5) for inputs whose rounded result fits int, without <cmath>.
inline int round_nearest(float x) {
    const float t = x + 0.5f;
    const int ti = (int)t;
    return (t < 0.0f && t != (float)ti) ? ti - 1 : ti;
}

// 2^x for any double x: integer part by bit assembly, fraction by polynomial.
// The argument is taken as double so callers can scale it (x * log2 e) without
// losing the exponent at large |x|.
template<class Product = float>
inline float exp2f_impl(double x) {
    const double t = x + 0.5;
    const double tf = (double)(long long)t;
    const int xi = (t < 0.0 && t != tf) ? (int)tf - 1 : (int)tf;
    const float f = (float)(x - (double)xi);    // in [-0.5, 0.5]
    float m;
    if (f >= 0.0f) {
        m = exp2_frac<Product>(f);
    } else {
        m = 1.0f / exp2_frac<Product>(-f);      // -f in (0, 0.5]
    }
    union { float f; unsigned u; } v;
    v.f = m;
    int e = (int)((v.u >> 23) & 255u) - 127;
    const unsigned mant = v.u & 0x007fffffu;
    e += xi;
    if (e > 127) return 3.4028235e38f;
    if (e < -126) return 0.0f;
    v.u = ((unsigned)(e + 127) << 23) | mant;
    return v.f;
}

// exp(-x) for x >= 0.
inline float exp_neg(float x) {
    if (x <= 0.0f) return 1.0f;
    if (x > 87.0f) return 0.0f;
    return exp2f_impl(-(double)x * 1.4426950408889634);
}

// exp(x) for moderate x.
inline float exp_pos(float x) {
    if (x < -87.0f) return 0.0f;
    if (x > 87.0f) return 3.4028235e38f;
    return exp2f_impl((double)x * 1.4426950408889634);
}

// log2(x) for x > 0: exponent bits + degree-7 Chebyshev fit on the mantissa.
inline float log2_pos(float x) {
    union { float f; unsigned u; } v;
    v.f = x;
    const int e = (int)((v.u >> 23) & 255u) - 127;
    v.u = (v.u & 0x007fffffu) | (127u << 23);   // m in [1, 2)
    const float mm = v.f - 1.0f;                // in [0, 1)
    const float c0 = 0.0000000f;
    const float c1 = 1.4426336f;
    const float c2 = -0.7202026f;
    const float c3 = 0.4717214f;
    const float c4 = -0.3214825f;
    const float c5 = 0.1886517f;
    const float c6 = -0.0759203f;
    const float c7 = 0.0145985f;
    const float poly = ((((((c7 * mm + c6) * mm + c5) * mm + c4) * mm + c3) * mm + c2) * mm + c1) * mm + c0;
    return poly + (float)e;
}

// 10^(db/20) for any db.
inline float pow10_db(float db) {
    return exp2f_impl((double)db * 0.1660964047443681);  // log2(10)/20
}

// sin and cos of x via range reduction to [0, pi/2) and quadrant folding.
inline void sincos_poly(float x, float* s, float* c) {
    const float kf = x * 0.15915494309189535f;  // x / (2 pi)
    const int ki = round_nearest(kf);
    float q = x - (float)ki * 6.283185307179586f;
    if (q < 0.0f) q += 6.283185307179586f;
    const int quad = (int)(q * 0.6366197723675814f);        // q / (pi/2), 0..3
    const float t = q - (float)quad * 1.5707963267948966f;  // in [0, pi/2)
    const float s1 = 0.9999975f;
    const float s3 = -0.16665168f;
    const float s5 = 0.00830951f;
    const float s7 = -0.00018447f;
    const float c0 = 0.99999529f;
    const float c2 = -0.49993092f;
    const float c4 = 0.04151172f;
    const float c6 = -0.00127871f;
    const float t2 = t * t;
    const float st = t * (s1 + t2 * (s3 + t2 * (s5 + t2 * s7)));
    const float ct = c0 + t2 * (c2 + t2 * (c4 + t2 * c6));
    switch (quad & 3) {
        case 0: *s = st;  *c = ct;  break;
        case 1: *s = ct;  *c = -st; break;
        case 2: *s = -st; *c = -ct; break;
        default: *s = -ct; *c = st; break;
    }
}

inline float cosh_poly(float x) {
    const float e = exp_pos(x);
    return 0.5f * (e + 1.0f / e);
}

inline float sinh_poly(float x) {
    const float e = exp_pos(x);
    return 0.5f * (e - 1.0f / e);
}

}  // namespace math
}  // namespace wurli