#pragma once
#include "strike_model.h"
#include "fast_exp.h"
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
    const double power = (double)(float)nd.vel_exp * (double)log_curve;
    float vel_scale;
    if (native) {
        // Same range reduction on the finite native touch grid.
        const double t = power + 0.5;
        int p = (int)t;
        if (t < (double)p) --p;
        const float f = (float)(power - p);
        union {float f; unsigned u;} m;
        m.f = f < 0 ? 1.0f / fast_exp(-f) : fast_exp(f);
        m.u += (unsigned)p << 23;
        vel_scale = m.f;
    } else {
        vel_scale = math::exp2f_impl(power);
    }

    // Dwell (hammer.rs): ff holds the reed 0.75 cycles of the fundamental,
    // pp a full cycle; the longer contact filters out more high modes. The
    // normalized filter is 1.0 at mode 0; at velocity 127 it reconstructs the
    // previous ff dwell (to float rounding) on the now dwell-free table.
    float t_dwell = (0.75f + 0.25f * (1.0f - v)) / (float)f0;
    if (t_dwell < 0.0003f) t_dwell = 0.0003f;
    if (t_dwell > 0.020f) t_dwell = 0.020f;
    float fundamental;
    if (native) {
        const auto& row = factors::base[step][velocity-1];
        const unsigned mask = index<32 ? row.lo : row.hi;
        fundamental = (mask >> (index&31)) & 1 ? row.b : row.a;
        // The generator checked the final Q31 result for every grid point.
        voice.mode_env[4] = 0;
    } else {
        fundamental = dwell_filter(f0 * t_dwell);
    }
    // The fundamental normalizes to exactly one. Keep each upper mode's
    // float division before the two double-precision amplitude products.
    voice.mode_env[0] = (opxy::i32)((double)nd.amps[0] * vel_scale + 0.5);
    for (unsigned k = 1; k < (native ? 4u : MODE_COUNT); ++k) {
        const double freq = native ? factors::freq[index][k-1] :
            f0 * ((double)nd.ratios_q24[k] / 16777216.0);
        const double x = freq * t_dwell;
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

}  // namespace
}  // namespace wurli
