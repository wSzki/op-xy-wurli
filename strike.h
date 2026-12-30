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
    Sensitivity, Hammer, AttackTime, Balance, Age, Stretch, Drag, Pickup
};
const opxy::i32 CENTER = 0x40000000;

inline float bipolar(opxy::i32 word) {
    return (float)(word - CENTER) * (1.0f / 1073741824.0f);
}

// The generator and off-grid notes use the same physical model. Only the
// excitation depends on hammer, stretch, sensitivity and exact start pitch.
inline void excite(Voice& voice, const tabs::NoteData& nd, double f0,
                   opxy::Parameters p, unsigned choice) {
    // The latched strike velocity (Auto = the note hook's velocity, 127 = ff
    // when the SDK provides no hook call). openwurli velocity_scurve
    // (k = 1.5), normalized to 0..1, then raised to the reed's velocity
    // exponent (tables.rs bell).
    const unsigned strike = choice ? choice : voice.vel_raw;
    float v = (float)strike / 127.0f;
    double strike_level = strike;
    if (!choice && p[Sensitivity] != CENTER) {
        // Higher sensitivity gives more excitation at the same touch.
        // Keep the continuous velocity between MIDI steps.
        v += 0.75f * bipolar(p[Sensitivity]) * v * (1.0f - v);
        strike_level = (double)v * 127.0;
    }
    const float e = 1.5f * (v - 0.5f);
    const float s = e >= 0.0f ? 1.0f / (1.0f + math::exp_neg(e))
                              : 1.0f / (1.0f + math::exp_pos(-e));
    const float s0 = 1.0f / (1.0f + math::exp_pos(0.75f));
    const float s1 = 1.0f / (1.0f + math::exp_neg(0.75f));
    const float scurve = (s - s0) / (s1 - s0);
    const float vel_scale = math::f_pow(scurve, (float)nd.vel_exp);

    // Dwell (hammer.rs): ff holds the reed 0.75 cycles of the fundamental,
    // pp a full cycle; the longer contact filters out more high modes. The
    // normalized filter is 1.0 at mode 0; at velocity 127 it reconstructs the
    // previous ff dwell (to float rounding) on the now dwell-free table.
    float t_dwell = (0.75f + 0.25f * (1.0f - v)) / (float)f0;
    if (p[Hammer] != CENTER) t_dwell *= 1.0f - 0.5f * bipolar(p[Hammer]);
    if (t_dwell < 0.0003f) t_dwell = 0.0003f;
    if (t_dwell > 0.020f) t_dwell = 0.020f;
    float a[MODE_COUNT];
    for (unsigned k = 0; k < MODE_COUNT; ++k) {
        const double r = k ? (double)voice.upper_ratio[k - 1] / 16777216.0 : 1.0;
        const double x = f0 * r * t_dwell;
        a[k] = math::exp_neg((float)(x * x / 128.0));
    }
    for (unsigned k = MODE_COUNT; k > 0; --k)
        a[k - 1] /= a[0];
    // The envelope chain carries the amplitude: E_k(0) = amps[k] * dwell_k *
    // vel_scale; even ticks decay by decay^2.
    for (unsigned k = 0; k < MODE_COUNT; ++k)
        voice.mode_env[k] = (opxy::i32)((double)nd.amps[k] * a[k] * vel_scale + 0.5);
    // Attack noise scales quadratically with the strike (0.025 at ff).
    voice.noise_env = (opxy::i32)(nd.noise_amp * (double)v * v + 0.5);
    // Onset ramp: 1 period at ff, up to 2 at pp (2 ms floor), shaped cos ->
    // cos^2 as the strike softens (blend weight 1 - v).
    float ol = (1.0f + (1.0f - v)) / (float)f0;
    if (ol < 0.002f) ol = 0.002f;
    if (p[AttackTime] != CENTER) {
        const float shape = bipolar(p[AttackTime]);
        ol *= 1.0f + (shape < 0 ? 0.75f : 3.0f) * shape;
    }
    // At pitch word 1 even an ff period is 2^32 samples. A half-cycle
    // of onset phase can last at most 2^31 samples at one phase bit/sample.
    float samples = ol * 44100.0f;
    if (samples > 2147483648.0f) samples = 2147483648.0f;
    voice.onset_len_v = (opxy::u32)(samples + 0.5f);
    voice.onset_inc_v = (opxy::u32)(2147483648.0 / (double)voice.onset_len_v + 0.5);
    const double w = (1.0 - (double)v) * 2147483648.0 + 0.5;
    voice.onset_w_q31 = w > 2147483647.0 ? 2147483647 : (opxy::i32)w;

    // The generator calibrates knot i at (i+1)/16 of a full strike.
    const double vel16 = 16.0 * strike_level;
    if (vel16 <= 127.0) {
        voice.out_gain_q31 = nd.out_scale_v[0];
    } else if (strike_level >= 127.0) {
        voice.out_gain_q31 = nd.out_scale_v[15];
    } else {
        const double pos = (vel16 - 127.0) / 127.0;
        const unsigned gi = (unsigned)pos;
        const double g0 = nd.out_scale_v[gi];
        voice.out_gain_q31 = (opxy::i32)(g0 + (pos - gi) * (nd.out_scale_v[gi + 1] - g0) + 0.5);
    }
}

}  // namespace
}  // namespace wurli
