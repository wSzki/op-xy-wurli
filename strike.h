#pragma once
#include "core.h"
#include "engine_math.h"
#include "wurli_tables.h"
#include <opxy/math/Q31.hpp>

namespace wurli {
namespace {

const unsigned MODE_COUNT = 5;         // modes 6-7 dropped: -63/-66 dB, pre-approved
const opxy::u32 NOISE_LEN = 662u;      // round(0.015 s * 44100)
const opxy::u32 NOISE_FADE = 16u;      // quadratic fade-in samples

// Schema 1: the first eight words are the two engine pages. The SDK unpacks
// the Shift row after them; its exact midpoint (step 50) is 0x40000000.
enum Control {
    Velocity, Depth, Rate, Speaker, Bark, Bell, Noise, Decay,
    Sensitivity, Balance = 11, Age, Drag = 14, Pickup
};
const opxy::i32 CENTER = 0x40000000;

// Native Shift steps are round(step * (2^31 - 1) / 100).
inline opxy::i32 amount(unsigned step) {
    return (opxy::i32)(step * 21474836u + (((step * 47u + 50u) * 5243u) >> 19));
}

inline float strike_velocity(unsigned strike, opxy::i32 sensitivity) {
    const float v = (float)strike / 127.0f;
    const float offset = (float)(sensitivity - CENTER) * (1.0f / 1073741824.0f);
    return v + 0.75f * offset * v * (1.0f - v);
}

// Store the pitch-independent part of the curve, not a rounded MIDI strike.
inline float log_response(float v) {
    const float e = 1.5f * (v - 0.5f);
    const float s = e >= 0.0f ? 1.0f / (1.0f + math::exp_neg(e))
                              : 1.0f / (1.0f + math::exp_pos(-e));
    const float s0 = 1.0f / (1.0f + math::exp_pos(0.75f));
    const float s1 = 1.0f / (1.0f + math::exp_neg(0.75f));
    const float scurve = (s - s0) / (s1 - s0);
    return math::log2_pos(scurve);
}

// Same rounding and polynomial as exp_neg(x*x/128), but only for dwell.
// For x < 56 the binary exponent fits in [-35, 0], so a 32-bit conversion
// suffices and scaling the normal mantissa cannot underflow.
inline float dwell_filter(double x) {
    const double e = (double)(float)(x * x / 128.0) * 1.4426950408889634;
    if (e <= 0.5) return 1.0f / math::exp2_frac((float)e);
    unsigned power = (unsigned)e;
    const double fraction = e - power;
    union { float f; unsigned u; } value;
    // Round -e to nearest, breaking ties toward positive infinity.
    if (fraction > 0.5) {
        ++power;
        value.f = math::exp2_frac((float)(1.0 - fraction));
    } else {
        value.f = 1.0f / math::exp2_frac((float)fraction);
    }
    value.u -= power << 23;
    return value.f;
}

// The generator and continuous path use the same reed model at the exact pitch.
inline void excite(Voice& voice, const tabs::NoteData& nd, double f0,
                   float v, float log_curve) {
    const float vel_scale = math::exp2f_impl((double)(float)nd.vel_exp * (double)log_curve);

    // Dwell (hammer.rs): ff holds the reed 0.75 cycles of the fundamental,
    // pp a full cycle; the longer contact filters out more high modes. The
    // normalized filter is 1.0 at mode 0; at velocity 127 it reconstructs the
    // previous ff dwell (to float rounding) on the now dwell-free table.
    float t_dwell = (0.75f + 0.25f * (1.0f - v)) / (float)f0;
    if (t_dwell < 0.0003f) t_dwell = 0.0003f;
    if (t_dwell > 0.020f) t_dwell = 0.020f;
    const float fundamental = dwell_filter(f0 * t_dwell);
    // The fundamental normalizes to exactly one. Keep each upper mode's
    // float division before the two double-precision amplitude products.
    voice.mode_env[0] = (opxy::i32)((double)nd.amps[0] * vel_scale + 0.5);
    for (unsigned k = 1; k < MODE_COUNT; ++k) {
        const double r = (double)nd.ratios_q24[k] / 16777216.0;
        const double x = f0 * r * t_dwell;
        // At most 44100 Hz * 0.3 ms = 13.23 cycles at the fundamental,
        // so its filter is > 1/4. Even 2^31 * 4 * 2 * exp(-56^2/128)
        // is below half a Q31 bit (velocity scale < 2).
        if (x >= 56.0) {
            voice.mode_env[k] = 0;
        } else {
            const float a = dwell_filter(x) / fundamental;
            voice.mode_env[k] = (opxy::i32)((double)nd.amps[k] * a * vel_scale + 0.5);
        }
    }
    // Attack noise scales quadratically with the strike (0.025 at ff).
    voice.noise_env = (opxy::i32)(nd.noise_amp * (double)v * v + 0.5);
    // Onset ramp: 1 period at ff, up to 2 at pp (2 ms floor), shaped cos ->
    // cos^2 as the strike softens (blend weight 1 - v).
    float ol = (1.0f + (1.0f - v)) / (float)f0;
    if (ol < 0.002f) ol = 0.002f;
    // At pitch word 1 even an ff period is 2^32 samples. A half-cycle
    // of onset phase can last at most 2^31 samples at one phase bit/sample.
    float samples = ol * 44100.0f;
    if (samples > 2147483648.0f) samples = 2147483648.0f;
    voice.onset_len_v = (opxy::u32)(samples + 0.5f);
    // Round 2^31 / length half up. Even at maximum length the sum fits u32.
    voice.onset_inc_v = (0x80000000u + voice.onset_len_v / 2u) / voice.onset_len_v;
    const double w = (1.0 - (double)v) * 2147483648.0 + 0.5;
    voice.onset_w_q31 = w > 2147483647.0 ? 2147483647 : (opxy::i32)w;
}

// Knot i is calibrated at (i+1)/16 of a full strike.
inline opxy::i32 strike_gain(const tabs::NoteData& nd, double pos) {
    if (pos <= 0.0) return nd.out_scale_v[0];
    if (pos >= 15.0) return nd.out_scale_v[15];
    const unsigned gi = (unsigned)pos;
    const opxy::i32 g0 = nd.out_scale_v[gi];
    return (opxy::i32)(g0 + (pos - gi) * (nd.out_scale_v[gi + 1] - g0) + 0.5);
}

}  // namespace
}  // namespace wurli
