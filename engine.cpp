#include "core.h"
#include "engine_math.h"
#include "wurli_tables.h"
#include <opxy/math/Q31.hpp>

// wurli — a reduced fixed-point port of openwurli's Wurlitzer 200A physical
// model (hal0zer0/openwurli, GPL-3.0) for the open-xy SDK. Strike velocity
// comes from the Velocity control, latched once at note onset: Auto (choice
// 0, the default) keeps the optional note hook's velocity (1..127; 127 = ff
// when the SDK provides none) and choices 1..127 fix the raw strike amount.
// Either way it drives openwurli's strike model: sigmoid^register-
// exponent reed excitation, dwell-filtered mode distribution, a longer
// softer onset ramp (cos -> cos^2), quadratic attack noise, mode-0 air drag
// and a velocity-aware post-pickup gain curve. Per-note coefficients are
// generated (tools/gen_tables.py -> wurli_tables.h). The reed is selected
// once at note-on; its oscillators follow the per-sample pitch in fixed point.
//
// Signal chain per voice:
//   5-mode modal reed (sine LUT + multiplicative decay)
//   -> onset ramp (raised cosine over 1-2 periods, 2 ms floor; cos^2 at pp)
//   -> attack-noise burst (LCG -> RBJ bandpass, 15 ms, 16-sample fade-in)
//   -> electrostatic pickup (field-solved law LUT + one-pole network)
//   -> tremolo (amplitude LFO)
//   -> speaker stage (fixed 150 Hz HPF / 4500 Hz LPF one-poles, dry/wet)
//   -> per-note voicing gain (unity output; no level pot).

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

// A pickup or speaker difference can span three Q31 terms. Its raw product
// with a coefficient need not fit even in 64 bits. Split off whole units
// before multiplying; only the fractional product needs Q31 truncation.
inline opxy::i64 scaled_delta(opxy::i64 delta, opxy::i32 gain) {
    // Bias by four units so even the most negative three-term difference
    // splits with a shift and mask. Subtract the bias from the whole part.
    // Moving whole units out of the fraction preserves floor(delta*gain/2^31).
    const unsigned long long biased = (unsigned long long)(delta + (4LL << 31));
    const opxy::i32 whole = (opxy::i32)(biased >> 31) - 4;
    const opxy::i32 fraction = (opxy::i32)(biased & 0x7fffffffu);
    return opxy::q31::wide(whole, gain) + opxy::q31::multiply(fraction, gain);
}

// Keep the full difference through the filter. Limit only the stored state
// (Q31) or the voiced output (the machine's declared half-scale peak).
inline opxy::i32 limit(opxy::i64 x, opxy::i32 low = -0x7fffffff - 1, opxy::i32 high = 0x7fffffff) {
    return x < low ? low : x > high ? high : (opxy::i32)x;
}

// Full-cycle sine lookup, linearly interpolated: the top 10 bits index
// SINE[0..1023], the low 22 bits hold the fraction shifted up to Q31, and the
// table's wrap point (SINE[1024] = 0) keeps index + 1 in range.
inline opxy::i32 sine_lut(opxy::u32 phase) {
    const opxy::u32 index = phase >> 22;
    const opxy::i32 fraction = (opxy::i32)((phase & 0x003fffffu) << 9);
    const opxy::i32 first = tabs::SINE[index];
    return first + opxy::q31::multiply(fraction, tabs::SINE[index + 1u] - first);
}

// The table factors fit signed 32 bits, but a pitch word can use all 32.
// Its high bit contributes an integer after either shift, so add it back
// after the native signed product, with the same modulo-2^32 phase wrap.
template<unsigned Shift>
inline opxy::u32 pitch_product(opxy::u32 word, opxy::i32 factor) {
    const opxy::i64 low = opxy::q31::wide((opxy::i32)(word & 0x7fffffffu), factor);
    const opxy::u32 high = (word >> 31) ? (opxy::u32)factor << (31 - Shift) : 0u;
    return (opxy::u32)(low >> Shift) + high;
}

// Keep both fixed-point truncations: Q30 reed detune, then each Q24 mode ratio.
inline void mode_increments(const Voice& voice, opxy::u32 word,
                            opxy::u32 (&inc)[MODE_COUNT]) {
    const opxy::u32 detuned = pitch_product<30>(word, voice.detune);
    inc[0] = detuned;  // The fundamental's Q24 ratio is exactly 1.
    for (unsigned k = 1; k < MODE_COUNT; ++k)
        inc[k] = pitch_product<24>(detuned, voice.upper_ratio[k - 1]);
}

// Reset every sound field; storage also begins zeroed but initialize() owns it.
inline void clear_voice(Voice& voice) {
    for (unsigned k = 0; k < MODE_COUNT; ++k) {
        voice.mode_phase[k] = 0u;
        voice.mode_env[k] = 0x7fffffff;
    }
    voice.onset_count = 0u;
    voice.onset_phase = 0u;
    voice.bark = 0;
    voice.pickup_w = 0;
    voice.pickup_s_prev = 0;
    voice.pickup_m_prev = 0x40000000;   // m = 1.0 in Q30
    voice.net_r = 0;
    voice.noise_x1 = 0;
    voice.noise_x2 = 0;
    voice.noise_y1 = 0;
    voice.noise_y2 = 0;
    voice.noise_env = 0;
    voice.noise_remaining = 0u;
    voice.rng = 0u;
    voice.speaker_hpf = 0;
    voice.speaker_lpf = 0;
    voice.midi = 0u;
    voice.tick = 0u;
}

// The first nonzero pitch word selects the reed and starts the hammer once.
// start() has no pitch argument; later bends change phase, not this strike.
// strike is latched by render at this onset: Auto keeps the note hook's
// velocity (voice.vel_raw stays untouched), 1..127 fix the strike amount.
inline void note_on(Voice& voice, opxy::u32 pitch0, opxy::Parameters p, unsigned choice) {
    const double f0 = (double)pitch0 * (44100.0 / 4294967296.0);
    int midi = (int)(69.0 + 12.0 * math::log2_pos((float)(f0 / 440.0)) + 0.5);
    if (midi < 33) midi = 33;
    if (midi > 96) midi = 96;
    const tabs::NoteData& nd = tabs::NOTE_DATA[midi - 33];
    clear_voice(voice);
    voice.midi = (opxy::u8)midi;

    // Age gives each reed a repeatable pitch offset (at most 14 cents).
    // Bends and glides reuse the struck reed's tuning, not a new random draw.
    const opxy::i32 spread = (opxy::i32)((opxy::u32)midi * 2654435761u) >> 8;
    voice.detune = nd.detune + opxy::q31::multiply(spread, p[Age]);
    for (unsigned k = 1; k < MODE_COUNT; ++k) {
        const opxy::i32 ratio = (opxy::i32)nd.ratios_q24[k];
        voice.upper_ratio[k - 1] = ratio +
            opxy::q31::multiply(ratio >> 3, p[Stretch] - CENTER);
    }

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
    if (p[Bell] || p[Hammer] != CENTER || p[Stretch] != CENTER) {
        // Boost only the upper modes. Reserve enough room for their worst
        // simultaneous peak without saturating each oscillator sum.
        opxy::i32 room = 0x7fffffff;
        for (unsigned k = 1; k < MODE_COUNT; ++k) {
            const opxy::i32 extra = opxy::q31::multiply(voice.mode_env[k], p[Bell]);
            voice.mode_env[k] += 7 * extra;
            room -= voice.mode_env[k];
        }
        if (voice.mode_env[0] > room) voice.mode_env[0] = room;
    }

    // Attack noise scales quadratically with the strike (0.025 at ff).
    voice.noise_env = (opxy::i32)(nd.noise_amp * (double)v * v + 0.5);
    voice.noise_env += opxy::q31::multiply(voice.noise_env, p[Noise]);
    voice.noise_remaining = NOISE_LEN;
    voice.rng = (opxy::u32)midi * 2654435761u;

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
    // Tilt the register by attenuating the opposite end, never boosting
    // a reed beyond its calibrated output gain.
    if (p[Balance] != CENTER) {
        const int offset = midi - 64;
        const opxy::i32 tilt = (p[Balance] - CENTER) >> 5;
        if (tilt * offset < 0)
            voice.out_gain_q31 += opxy::q31::multiply(voice.out_gain_q31, tilt * offset);
    }

    // Mode-0 air drag for this strike: drag_c is nepers/s per unit amplitude,
    // so the per-sample coefficient is drag_c / fs. The strike scaling is
    // already inside the amplitude-bearing mode_env (A = A0 * E), whose square
    // the render loop applies the coefficient to; no extra factor belongs here.
    const double dk = nd.drag_c / 44100.0;
    voice.drag_k_q31 = (opxy::i32)(dk * 2147483648.0 + 0.5);
    voice.drag_k_q31 += opxy::q31::multiply(voice.drag_k_q31 * 2, p[Drag] - CENTER);

    // Pickup changes electrical loading, not the amplitude of the strike.
    // A closer pickup raises the corner frequency, favoring upper harmonics.
    voice.pickup_beta = tabs::BETA_Q30 + opxy::q31::multiply(tabs::BETA_Q30 / 2, p[Pickup] - CENTER);
    voice.net_r = (opxy::i32)(2147483648.0 * 1073741824.0
                              / (double)(1073741824 + voice.pickup_beta));
}

}  // namespace

// Callbacks run serially per voice; owner is a stable nonzero voice ID.
inline void initialize(Voice& voice, Shared&, opxy::u32) {
    clear_voice(voice);
    voice.note_pending = 0u;
    voice.trem_phase = 0u;
    voice.active = 0u;
    voice.vel_raw = 127u;  // fresh voice = ff; the note hook may lower it
}

inline void start(Voice& voice, Shared&, opxy::u32) {
    clear_voice(voice);
    voice.note_pending = 1u;
    voice.active = 1u;
}

// The optional note hook: the adapter calls it between initialize and start
// with the note's raw velocity (1..127). Store only — note_on() consumes it
// on the first render block, so clear_voice() must not reset it.
inline void note(Voice& voice, Shared&, opxy::u32 velocity) {
    voice.vel_raw = velocity > 127u ? 127u : (opxy::u8)velocity;
}

inline void destroy(Voice& voice, Shared&, opxy::u32) {
    voice.active = 0u;
}

namespace {
template<bool Attack, bool FundamentalOnly, bool Driven>
inline void render_samples(Voice& voice, opxy::Output output, opxy::Parameters parameters,
                           opxy::Pitch pitch, unsigned first) {
    const tabs::NoteData& nd = tabs::NOTE_DATA[voice.midi - 33u];
    const opxy::i32 band = nd.band;

    // ── per-block setup (float allowed here) ──────────────────────────────
    opxy::u32 last_pitch = pitch[first];
    opxy::u32 inc[MODE_COUNT];
    mode_increments(voice, last_pitch, inc);

    // An exactly zero envelope stays zero until the next strike. Skip only
    // the silent suffix; advance its phases once per run of identical pitch.
    unsigned modes = FundamentalOnly ? 1u : MODE_COUNT;
    while (modes > 1 && voice.mode_env[modes - 1] == 0) --modes;
    unsigned run_start = first;
    const auto advance_silent = [&](unsigned end) {
        for (unsigned k = modes; k < MODE_COUNT; ++k)
            voice.mode_phase[k] += inc[k] * (end - run_start);
        run_start = end;
    };

    // Ramp Bark over one block on a held note, never through the initial
    // attack. The unmodified pickup path needs no ramp or extra multiplies.
    opxy::i32 bark = voice.bark;
    const opxy::i32 step = (parameters[Bark] - bark) / (int)opxy::block_frames;
    const opxy::i32 beta = voice.pickup_beta;
    const opxy::i32* decay = nd.decay2;
    opxy::i32 damped[MODE_COUNT];
    // The native preset reader expands 32767 to 0x7fff0000, while the
    // workbench can reach 0x7fffffff. Both must use the original reed.
    constexpr opxy::i32 full_decay = 32767 << 16;
    if (parameters[Decay] < full_decay) {
        const opxy::i32 loss = opxy::q31::subtract(full_decay, parameters[Decay]) >> 10;
        for (unsigned k = 0; k < modes; ++k)
            damped[k] = opxy::q31::subtract(nd.decay2[k], opxy::q31::multiply(nd.decay2[k], loss));
        decay = damped;
    }
    const opxy::i32 trem_depth = parameters[Depth];
    // Round (2^32 + 18 * Rate) / 44100 for a normalized Q31 Rate.
    // After adding half the denominator, divide both by 18: the discarded
    // 4/18 of a numerator unit cannot change the final integer quotient.
    const opxy::u32 trem_inc = trem_depth != 0
        ? ((opxy::u32)parameters[Rate] + 238610519u) / 2450u : 0u;
    const opxy::i32 speaker_p = parameters[Speaker];

    // No output pot: the signal leaves at unity through the per-note voicing
    // gain; loudness stays on the track's own level controls.

    // ── sample loop ───────────────────────────────────────────────────────
    for (unsigned i = first; i < opxy::block_frames; ++i) {
        // A held word reuses all five increments, just as on a steady block.
        const opxy::u32 word = pitch[i];
        if (word != last_pitch) {
            advance_silent(i);
            mode_increments(voice, word, inc);
            last_pitch = word;
        }
        // Onset ramp: raised cosine, (1 - cos)/2 via the sine LUT quadrature;
        // softer strikes blend toward the square of the ramp (cos -> cos^2).
        opxy::i32 onset;
        if (Attack && voice.onset_count < voice.onset_len_v) {
            voice.onset_phase += voice.onset_inc_v;
            const opxy::i32 c = sine_lut(voice.onset_phase + 0x40000000u);
            const opxy::i32 c1 = opxy::q31::add(0x40000000, -opxy::q31::half(c));
            if (voice.onset_w_q31 != 0) {
                const opxy::i32 c2 = opxy::q31::multiply(c1, c1);
                onset = opxy::q31::add(c1, opxy::q31::multiply(voice.onset_w_q31,
                                        opxy::q31::add(c2, -c1)));
            } else {
                onset = c1;
            }
            ++voice.onset_count;
        } else {
            onset = 0x7fffffff;
        }

        // Modal reed: five LUT oscillators whose per-mode envelope carries the
        // amplitude (E = amp * decay^n). The decay applies on even ticks with
        // the squared coefficient, a staircase whose error is at most one
        // decay step (~3e-5 relative, inaudible). The mode sum cannot overflow
        // because the amplitudes are scaled so sum|amp| < 1.
        if ((voice.tick & 1u) == 0u) {
            for (unsigned k = 0; k < modes; ++k)
                voice.mode_env[k] = opxy::q31::multiply(voice.mode_env[k], decay[k]);
            // Mode-0 air drag (openwurli), half-rate like the decay: the
            // fundamental sheds energy at a rate quadratic in its amplitude.
            // Doubling the coefficient is only a first-order two-sample
            // approximation (the nonlinear recurrence is not exactly
            // equivalent per second); e0 >= d0 always (drag_k << 1).
            if (voice.drag_k_q31 != 0) {
                const opxy::i32 e0 = voice.mode_env[0];
                voice.mode_env[0] = e0 - opxy::q31::multiply(
                    voice.drag_k_q31 << 1, opxy::q31::multiply(e0, e0));
            }
        }
        // Fundamental: full amplitude, so the interpolated LUT's price buys the
        // removal of its nearest-neighbour images. Modes 1..4 are >= 46 dB below
        // the fundamental and decay quickly; their images stay below the
        // spectral target (and the attack noise masks their onset), so they
        // keep nearest-neighbour indexing.
        const opxy::i32 v0 = sine_lut(voice.mode_phase[0]);
        voice.mode_phase[0] += inc[0];
        opxy::i32 d = opxy::q31::multiply(v0, voice.mode_env[0]);
        for (unsigned k = 1; k < modes; ++k) {
            const opxy::i32 v = tabs::SINE[voice.mode_phase[k] >> 22];
            voice.mode_phase[k] += inc[k];
            d += opxy::q31::multiply(v, voice.mode_env[k]);
        }
        // Q31 maximum is just below unity. Keep this multiply in sustain too.
        d = opxy::q31::multiply(d, onset);

        // Attack-noise burst: LCG noise through a bandpass biquad. Coefficients
        // are stored halved (a1 reaches ~1.96); the output is doubled back.
        if (Attack && voice.noise_remaining != 0u) {
            const opxy::u32 pos = NOISE_LEN - voice.noise_remaining;
            const opxy::i32 fade = pos < NOISE_FADE
                ? (opxy::i32)((pos * pos) << 23) : 0x7fffffff;
            voice.rng = voice.rng * 1664525u + 1013904223u;
            const opxy::i32 nz = (opxy::i32)voice.rng;
            opxy::i32 y = opxy::q31::add(
                opxy::q31::add(opxy::q31::multiply(nd.noise_b[0], nz),
                               opxy::q31::multiply(nd.noise_b[1], voice.noise_x2)),
                opxy::q31::add(opxy::q31::multiply(nd.noise_b[2], voice.noise_y1),
                               opxy::q31::multiply(nd.noise_b[3], voice.noise_y2)));
            y = opxy::q31::add(y, y);
            voice.noise_x2 = voice.noise_x1;
            voice.noise_x1 = nz;
            voice.noise_y2 = voice.noise_y1;
            voice.noise_y1 = y;
            d = opxy::q31::add(d,
                opxy::q31::multiply(y, opxy::q31::multiply(voice.noise_env, fade)));
            voice.noise_env = opxy::q31::multiply(voice.noise_env, nd.noise_decay);
            --voice.noise_remaining;
        }

        if (Driven) {
            bark += step;
            // Push the reed further into the nonlinear pickup law. Taper
            // the extra swing to zero at either end of the physical table.
            const opxy::i32 room = d < 0 ? 0x7fffffff + d : 0x7fffffff - d;
            d = opxy::q31::add(d, opxy::q31::multiply(bark, opxy::q31::multiply(d, room)));
        }

        // Electrostatic pickup. The source s is the law LUT value (Q31, scaled
        // by LAW_SCALE); W = (1 + sign*d)/2 in Q30 indexes the LUT directly.
        const opxy::i32 sd = band < 0 ? opxy::q31::subtract(0, d) : d;
        const opxy::u32 W = (opxy::u32)(0x40000000 + opxy::q31::half(sd));
        const opxy::u32 idx = W >> 23;
        const opxy::i32 frac = (opxy::i32)((W & 0x7fffffu) << 8);
        const opxy::i32 s = nd.law[idx]
            + opxy::q31::multiply(frac, nd.law[idx + 1] - nd.law[idx]);
        const opxy::i64 ds = (opxy::i64)s - voice.pickup_s_prev;
        const opxy::i32 m = 0x40000000
            + opxy::q31::half(opxy::q31::multiply(s, nd.ratio_eff));
        const opxy::i32 m_avg = opxy::q31::half(m) + opxy::q31::half(voice.pickup_m_prev);
        // Network reciprocal, one Newton step per sample: r <- r(2 - a*r),
        // written as r += 2*r*(1 - a*r). q31::multiply(a_Q30, r_Q31) yields the
        // product in Q30, hence a Q30 correction is added twice to reach r's
        // Q31; doubling the denominator instead would overflow.
        const opxy::i32 product_q30 = opxy::q31::multiply(
            m_avg + beta, voice.net_r);
        const opxy::i32 correction = opxy::q31::multiply(
            voice.net_r, 0x40000000 - product_q30);
        voice.net_r = voice.net_r + correction + correction;
        const opxy::i32 t1 = opxy::q31::multiply(voice.pickup_w,
                                                 (m_avg - beta) << 1);
        voice.pickup_w = limit(scaled_delta(t1 - ds, voice.net_r));
        voice.pickup_s_prev = s;
        voice.pickup_m_prev = m;
        opxy::i32 x = voice.pickup_w;

        // Tremolo: gain dips to 1 - depth at the LFO peak.
        if (trem_depth != 0) {
            voice.trem_phase += trem_inc;
            const opxy::i32 tv = sine_lut(voice.trem_phase);
            const opxy::i32 g = 0x7fffffff
                - opxy::q31::multiply(trem_depth, 0x40000000 + opxy::q31::half(tv));
            x = opxy::q31::multiply(x, g);
        }

        // Speaker: both poles follow the note even at dry mix. The HP state
        // and the dry/wet blend interpolate between Q31 endpoints; the high
        // pass itself can exceed Q31, so keep it wide through the LP update.
        const opxy::i64 hp_y = (opxy::i64)x - voice.speaker_hpf;
        voice.speaker_hpf = (opxy::i32)(x - scaled_delta(hp_y, tabs::SPEAKER_HP_C));
        voice.speaker_lpf = limit(voice.speaker_lpf
            + scaled_delta(hp_y - voice.speaker_lpf, tabs::SPEAKER_LP_C));
        if (speaker_p != 0)
            x = (opxy::i32)(x + scaled_delta((opxy::i64)voice.speaker_lpf - x, speaker_p));

        // Per-note voicing gain; the output leaves at unity otherwise.
        output[i] = limit(opxy::q31::multiply(x, voice.out_gain_q31), -0x40000000, 0x40000000);
        ++voice.tick;
    }
    advance_silent(opxy::block_frames);
}

template<bool Driven>
inline void render_block(Voice& voice, opxy::Output output, opxy::Parameters parameters,
                         opxy::Pitch pitch, unsigned first) {
    // A transition block still needs both sample-accurate end checks.
    if (voice.onset_count < voice.onset_len_v || voice.noise_remaining != 0u)
        render_samples<true, false, Driven>(voice, output, parameters, pitch, first);
    else if (voice.mode_env[1] == 0 && voice.mode_env[2] == 0 &&
             voice.mode_env[3] == 0 && voice.mode_env[4] == 0)
        render_samples<false, true, Driven>(voice, output, parameters, pitch, first);
    else
        render_samples<false, false, Driven>(voice, output, parameters, pitch, first);
}
}  // namespace

inline void render(Voice& voice, Shared&, opxy::u32, opxy::Output output,
                   opxy::Parameters parameters, opxy::Pitch pitch) {
    if (voice.active == 0u) {
        for (unsigned i = 0; i < opxy::block_frames; ++i) output[i] = 0;
        return;
    }
    unsigned first = 0;
    if (voice.note_pending != 0u) {
        while (first < opxy::block_frames && pitch[first] == 0u)
            output[first++] = 0;
        if (first == opxy::block_frames) return;
        // Latch the strike velocity once for this note, from the Velocity
        // control as the SDK quantizes an enum: at 128 choices the word's
        // top 8 bits select the choice (0 = Auto keeps the note hook's
        // velocity; 1..127 fix the strike). vel_raw is not overwritten.
        const opxy::u32 choice =
            static_cast<opxy::u32>(parameters[Velocity] < 0 ? 0 : parameters[Velocity]) >> 24;
        note_on(voice, pitch[first], parameters, choice);
        voice.bark = parameters[Bark];
        voice.note_pending = 0u;
    }

    if (parameters[Bark] || voice.bark) {
        render_block<true>(voice, output, parameters, pitch, first);
        voice.bark = parameters[Bark];
    } else {
        render_block<false>(voice, output, parameters, pitch, first);
    }
}
}  // namespace wurli