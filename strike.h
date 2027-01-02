#pragma once
#include "strike_model.h"
#include "strike_math.h"
#include "factors.h"

namespace wurli {
namespace {

// Same rounding and polynomial as exp_neg(x*x/128), but only for dwell.
// For x < 56 the binary exponent fits in [-35, 0], so a 32-bit conversion
// suffices and scaling the normal mantissa cannot underflow.
inline float dwell_filter(double x) {
    const double e = (double)(float)(x * x / 128.0) * 1.4426950408889634;
    if (e <= 0.5) return 1.0f / fast_exp((float)e);
    unsigned power = (unsigned)e;
    const double fraction = e - power;
    union { float f; unsigned u; } value;
    // Round -e to nearest, breaking ties toward positive infinity.
    if (fraction > 0.5) {
        ++power;
        value.f = fast_exp((float)(1.0 - fraction));
    } else {
        value.f = 1.0f / fast_exp((float)fraction);
    }
    value.u -= power << 23;
    return value.f;
}

// The engine supplies the pitch and touch indices. Off-grid strikes still
// evaluate all five modes with the specialized dwell polynomial.
inline void excite(Voice& voice, const tabs::NoteData& nd, double f0,
                   float v, float log_curve, unsigned index, unsigned step, unsigned velocity) {
    const bool native = index<64 && step<=100 && velocity;
    const float exponent = (float)nd.vel_exp;
    const float vel_scale = native ? strike_bits::velocity_scale(exponent, log_curve)
                                   : math::exp2f_impl((double)exponent * log_curve);

    // Dwell (hammer.rs): ff holds the reed 0.75 cycles of the fundamental,
    // pp a full cycle; the longer contact filters out more high modes. The
    // normalized filter is 1.0 at mode 0; at velocity 127 it reconstructs the
    // previous ff dwell (to float rounding) on the now dwell-free table.
    const float contact = 0.75f + 0.25f * (1.0f - v);
    if (native) {
        // The generated grid has no dwell clamps. Modes 1..3 are below
        // the 56-cycle cutoff; the fifth Q31 result was verified zero.
        const float t_dwell = strike_bits::divide(contact, (float)f0);
        const auto& row = factors::base[step][velocity-1];
        const unsigned mask = index<32 ? row.lo : row.hi;
        const float fundamental = (mask >> (index&31)) & 1 ? row.b : row.a;
        voice.mode_env[0] = strike_bits::amplitude(nd.amps[0], 1.0f, vel_scale);
        for (unsigned k = 1; k < 4; ++k) {
            const float square = strike_bits::squared(factors::freq[index][k-1], t_dwell);
            const float filtered = strike_bits::negative_power(
                strike_bits::times_float(1.4426950408889634, square));
            const float a = strike_bits::divide(filtered, fundamental);
            voice.mode_env[k] = strike_bits::amplitude(nd.amps[k], a, vel_scale);
        }
        voice.mode_env[4] = 0;
        voice.noise_env = strike_bits::amplitude(nd.noise_amp, v, v);
    } else {
        float t_dwell = contact / (float)f0;
        if (t_dwell < 0.0003f) t_dwell = 0.0003f;
        if (t_dwell > 0.020f) t_dwell = 0.020f;
        const float fundamental = dwell_filter(f0 * t_dwell);
        voice.mode_env[0] = (opxy::i32)((double)nd.amps[0] * vel_scale + 0.5);
        for (unsigned k = 1; k < MODE_COUNT; ++k) {
            const double freq = f0 * ((double)nd.ratios_q24[k] / 16777216.0);
            const double x = freq * t_dwell;
            // The fundamental filter is > 1/4. Even 2^31 * 4 * 2 *
            // exp(-56^2/128) is below half a Q31 bit (velocity scale < 2).
            if (x >= 56.0) {
                voice.mode_env[k] = 0;
            } else {
                const float a = dwell_filter(x) / fundamental;
                voice.mode_env[k] = (opxy::i32)((double)nd.amps[k] * a * vel_scale + 0.5);
            }
        }
        voice.noise_env = (opxy::i32)(nd.noise_amp * (double)v * v + 0.5);
    }
    // Onset ramp: 1 period at ff, up to 2 at pp (2 ms floor), shaped cos ->
    // cos^2 as the strike softens (blend weight 1 - v).
    const float periods = 1.0f + (1.0f - v);
    float ol = native ? strike_bits::divide(periods, (float)f0) : periods / (float)f0;
    if (ol < 0.002f) ol = 0.002f;
    // At pitch word 1 even an ff period is 2^32 samples. A half-cycle
    // of onset phase can last at most 2^31 samples at one phase bit/sample.
    float samples = ol * 44100.0f;
    if (samples > 2147483648.0f) samples = 2147483648.0f;
    voice.onset_len_v = (opxy::u32)(samples + 0.5f);
    // Round 2^31 / length half up. Even at maximum length the sum fits u32.
    voice.onset_inc_v = (0x80000000u + voice.onset_len_v / 2u) / voice.onset_len_v;
    const unsigned touch = strike_bits::bits(v);
    if (native && (touch >> 23) >= 119) {
        // For v >= 2^-8 the product v*2^31 is already an integer.
        voice.onset_w_q31 = 0x80000000u - (strike_bits::mant(touch) << ((touch >> 23) - 119));
    } else {
        const double w = (1.0 - (double)v) * 2147483648.0 + 0.5;
        voice.onset_w_q31 = w > 2147483647.0 ? 2147483647 : (opxy::i32)w;
    }
}

// The adjusted velocity is binary32. Between the first and last knot
// 16*v is exactly representable in Q23. At a rounding boundary retain
// the double multiply/add sequence, including its possible double rounding.
inline opxy::i32 touch_gain(const tabs::NoteData& nd, float v) {
    const unsigned raw = strike_bits::bits(v);
    if (raw <= 0x3d800000u) return nd.out_scale_v[0];
    if (raw >= 0x3f800000u) return nd.out_scale_v[15];
    const unsigned position = strike_bits::mant(raw) << ((raw >> 23) - 123);
    const unsigned k = (position >> 23) - 1;
    const opxy::i32 base = nd.out_scale_v[k];
    const opxy::i64 product = opxy::q31::wide(nd.out_scale_v[k + 1] - base, position & 0x7fffffu);
    if ((((unsigned)product - 0x400000u + 8u) & 0x7fffffu) <= 16u)
        return strike_gain(nd, 16.0 * v - 1.0);
    return base + (opxy::i32)((product + 0x400000) >> 23);
}

}  // namespace
}  // namespace wurli
