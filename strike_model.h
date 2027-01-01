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

// Knot i is calibrated at (i+1)/16 of a full strike.
inline opxy::i32 strike_gain(const tabs::NoteData& nd, double pos) {
    if (pos <= 0.0) return nd.out_scale_v[0];
    if (pos >= 15.0) return nd.out_scale_v[15];
    const unsigned gi = (unsigned)pos;
    const opxy::i32 g0 = nd.out_scale_v[gi];
    return (opxy::i32)(g0 + (pos - gi) * (nd.out_scale_v[gi + 1] - g0) + 0.5);
}

// Both generators and the sound tests use the original floating-point model.
// Keep it independent of the integer polynomial and the tables it verifies.
inline float reference_filter(double x) {
    const double e = (double)(float)(x * x / 128.0) * 1.4426950408889634;
    if (e <= 0.5) return 1.0f / math::exp2_frac<volatile float>((float)e);
    unsigned power = (unsigned)e;
    const double fraction = e - power;
    union { float f; unsigned u; } value;
    if (fraction > 0.5) {
        ++power;
        value.f = math::exp2_frac<volatile float>((float)(1.0 - fraction));
    } else {
        value.f = 1.0f / math::exp2_frac<volatile float>((float)fraction);
    }
    value.u -= power << 23;
    return value.f;
}

inline double mode_frequency(const tabs::NoteData& nd, double f0, unsigned k) {
    return f0 * ((double)nd.ratios_q24[k] / 16777216.0);
}

// Expose the actual intermediate values rather than recomputing them in
// gen_factors. gen_strikes and sound tests only need the resulting voice.
struct ReferenceDwell {
    float unclamped, applied, fundamental;
};

inline ReferenceDwell excite(Voice& voice, const tabs::NoteData& nd, double f0,
                             float v, float log_curve) {
    const float vel_scale = math::exp2f_impl<volatile float>((double)(float)nd.vel_exp * (double)log_curve);
    const float unclamped = (0.75f + 0.25f * (1.0f - v)) / (float)f0;
    float t_dwell = unclamped;
    if (t_dwell < 0.0003f) t_dwell = 0.0003f;
    if (t_dwell > 0.020f) t_dwell = 0.020f;
    const float fundamental = reference_filter(f0 * t_dwell);
    voice.mode_env[0] = (opxy::i32)((double)nd.amps[0] * vel_scale + 0.5);
    for (unsigned k = 1; k < MODE_COUNT; ++k) {
        const double x = mode_frequency(nd, f0, k) * t_dwell;
        if (x >= 56.0) {
            voice.mode_env[k] = 0;
        } else {
            const float a = reference_filter(x) / fundamental;
            voice.mode_env[k] = (opxy::i32)((double)nd.amps[k] * a * vel_scale + 0.5);
        }
    }
    voice.noise_env = (opxy::i32)(nd.noise_amp * (double)v * v + 0.5);
    float ol = (1.0f + (1.0f - v)) / (float)f0;
    if (ol < 0.002f) ol = 0.002f;
    float samples = ol * 44100.0f;
    if (samples > 2147483648.0f) samples = 2147483648.0f;
    voice.onset_len_v = (opxy::u32)(samples + 0.5f);
    voice.onset_inc_v = (0x80000000u + voice.onset_len_v / 2u) / voice.onset_len_v;
    const double w = (1.0 - (double)v) * 2147483648.0 + 0.5;
    voice.onset_w_q31 = w > 2147483647.0 ? 2147483647 : (opxy::i32)w;
    return {unclamped, t_dwell, fundamental};
}

}  // namespace
}  // namespace wurli
