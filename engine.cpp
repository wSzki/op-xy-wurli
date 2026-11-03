#include "core.h"
#include "engine_math.h"
#include "wurli_tables.h"
#include <opxy/q31.hpp>

// wurli — a reduced fixed-point port of openwurli's Wurlitzer 200A physical
// model (hal0zer0/openwurli, GPL-3.0) for the open-xy SDK. Strike velocity
// arrives through the optional note hook (1..127; 127 = ff when the SDK
// provides none) and drives openwurli's strike model: sigmoid^register-
// exponent reed excitation, dwell-filtered mode distribution, a longer
// softer onset ramp (cos -> cos^2), quadratic attack noise, mode-0 air drag
// and a velocity-aware post-pickup gain curve. Per-note coefficients are
// generated (tools/gen_tables.py -> wurli_tables.h); the render loop is pure
// Q31 arithmetic plus one log2 per block for pitch-to-MIDI.
//
// Signal chain per voice:
//   5-mode modal reed (sine LUT + multiplicative decay)
//   -> onset ramp (raised cosine over 1-2 periods, 2 ms floor; cos^2 at pp)
//   -> attack-noise burst (LCG -> RBJ bandpass, 15 ms, 16-sample fade-in)
//   -> electrostatic pickup (field-solved law LUT + one-pole network)
//   -> tremolo (amplitude LFO)
//   -> speaker stage (fixed 150 Hz HPF / 4500 Hz LPF one-poles, dry/wet)
//   -> per-note voicing gain -> audio-taper volume.

namespace wurli {
namespace {

const unsigned MODE_COUNT = 5;         // modes 6-7 dropped: -63/-66 dB, pre-approved
const opxy::u32 NOISE_LEN = 662u;      // round(0.015 s * 44100)
const opxy::u32 NOISE_FADE = 16u;      // quadratic fade-in samples

// Full-cycle sine lookup, linearly interpolated: the top 10 bits index
// SINE[0..1023], the low 22 bits hold the fraction shifted up to Q31, and the
// table's wrap point (SINE[1024] = 0) keeps index + 1 in range.
inline opxy::i32 sine_lut(opxy::u32 phase) {
    const opxy::u32 index = phase >> 22;
    const opxy::i32 fraction = (opxy::i32)((phase & 0x003fffffu) << 9);
    const opxy::i32 first = tabs::SINE[index];
    return first + opxy::q31::multiply(fraction, tabs::SINE[index + 1u] - first);
}

// Reset every sound field; storage also begins zeroed but initialize() owns it.
inline void clear_voice(Voice& voice) {
    for (unsigned k = 0; k < MODE_COUNT; ++k) {
        voice.mode_phase[k] = 0u;
        voice.mode_env[k] = 0x7fffffff;
    }
    voice.onset_count = 0u;
    voice.onset_phase = 0u;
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

// Note-on: quantize the pitch to a reed, then stage the voice and its strike.
// Runs inside the first render block because start() does not receive the
// pitch. Strike staging follows openwurli's voice/hammer setup and runs in
// float, like the per-block setup region below.
inline void note_on(Voice& voice, opxy::u32 pitch0) {
    const double f0 = (double)pitch0 * (44100.0 / 4294967296.0);
    int midi = 33;
    if (f0 > 0.0) {
        midi = (int)(69.0 + 12.0 * math::log2_pos((float)(f0 / 440.0)) + 0.5);
        if (midi < 33) midi = 33;
        if (midi > 96) midi = 96;
    }
    const tabs::NoteData& nd = tabs::NOTE_DATA[midi - 33];
    clear_voice(voice);
    voice.midi = (opxy::u8)midi;

    // Strike velocity from the note hook (127 = ff, the default when the SDK
    // provides no hook call). openwurli velocity_scurve (k = 1.5), normalized
    // to 0..1, then raised to the reed's velocity exponent (tables.rs bell).
    const float v = (float)voice.vel_raw / 127.0f;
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
    if (t_dwell < 0.0003f) t_dwell = 0.0003f;
    if (t_dwell > 0.020f) t_dwell = 0.020f;
    float a[MODE_COUNT];
    for (unsigned k = 0; k < MODE_COUNT; ++k) {
        const double r = (double)nd.ratios_q24[k] / 16777216.0;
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
    voice.noise_remaining = NOISE_LEN;
    voice.rng = (opxy::u32)midi * 2654435761u;

    // Onset ramp: 1 period at ff, up to 2 at pp (2 ms floor), shaped cos ->
    // cos^2 as the strike softens (blend weight 1 - v).
    float ol = (1.0f + (1.0f - v)) / (float)f0;
    if (ol < 0.002f) ol = 0.002f;
    int len = math::round_nearest(ol * 44100.0f);
    if (len < 1) len = 1;
    voice.onset_len_v = (opxy::u32)len;
    voice.onset_inc_v = (opxy::u32)(2147483648.0 / (double)len + 0.5);
    const double w = (1.0 - (double)v) * 2147483648.0 + 0.5;
    voice.onset_w_q31 = w > 2147483647.0 ? 2147483647 : (opxy::i32)w;

    // Post-pickup gain: 16-step strike curve, linearly interpolated.
    double pos = ((double)voice.vel_raw - 1.0) * (15.0 / 126.0);
    if (pos < 0.0) pos = 0.0;
    unsigned gi = (unsigned)pos;
    double gf = pos - (double)gi;
    if (gi > 14u) { gi = 14u; gf = 1.0; }
    const double g0 = nd.out_scale_v[gi];
    voice.out_gain_q31 = (opxy::i32)(g0 + gf * ((double)nd.out_scale_v[gi + 1] - g0) + 0.5);

    // Mode-0 air drag for this strike: drag_c is nepers/s per unit amplitude,
    // so the per-sample coefficient is drag_c / fs. The strike scaling is
    // already inside the amplitude-bearing mode_env (A = A0 * E), whose square
    // the render loop applies the coefficient to; no extra factor belongs here.
    const double dk = nd.drag_c / 44100.0;
    voice.drag_k_q31 = (opxy::i32)(dk * 2147483648.0 + 0.5);

    voice.net_r = (opxy::i32)(2147483648.0 * 1073741824.0
                              / (double)(1073741824 + tabs::BETA_Q30));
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

inline void render(Voice& voice, Shared&, opxy::u32, opxy::Output output,
                   opxy::Parameters parameters, opxy::Pitch pitch) {
    if (voice.active == 0u) {
        for (unsigned i = 0; i < opxy::block_frames; ++i) output[i] = 0;
        return;
    }
    if (voice.note_pending != 0u) {
        if (pitch[0] == 0u) {           // stock always supplies pitch; wait if not
            for (unsigned i = 0; i < opxy::block_frames; ++i) output[i] = 0;
            return;
        }
        note_on(voice, pitch[0]);
        voice.note_pending = 0u;
    }

    const tabs::NoteData& nd = tabs::NOTE_DATA[voice.midi - 33u];
    const opxy::i32 band = nd.band;

    // ── per-block setup (float allowed here) ──────────────────────────────
    const opxy::u32 pitch0 = pitch[0];
    // Per-note detune (Q30): the fundamental drifts off A440 like a real reed.
    const opxy::u32 pitch_det = (opxy::u32)(((unsigned long long)pitch0 * (opxy::u32)nd.detune) >> 30);
    opxy::u32 inc[7];
    for (unsigned k = 0; k < MODE_COUNT; ++k)
        inc[k] = (opxy::u32)(((unsigned long long)pitch_det * nd.ratios_q24[k]) >> 24);

    const opxy::i32 trem_depth = parameters[1];
    const double trem_rate = 1.0 + 9.0 * ((double)parameters[2] / 2147483648.0);
    const opxy::u32 trem_inc = trem_depth != 0
        ? (opxy::u32)(trem_rate * 4294967296.0 / 44100.0 + 0.5) : 0u;
    const opxy::i32 speaker_p = parameters[3];

    double vol = (double)parameters[0] / 2147483648.0;
    if (vol < 0.0) vol = 0.0;
    if (vol > 1.0) vol = 1.0;
    // Audio-taper pot: 15% at center, two linear slopes.
    const double tap = vol <= 0.5 ? 0.3 * vol : 0.15 + 1.7 * (vol - 0.5);
    opxy::i32 vol_gain = (opxy::i32)(tap * 2147483648.0 + 0.5);
    if (vol_gain > 0x7fffffff) vol_gain = 0x7fffffff;
    // Per-note voicing gain folded into the block gain (one multiply saved
    // per sample; both factors are plain gains).
    const opxy::i32 block_gain = opxy::q31::multiply(vol_gain, voice.out_gain_q31);

    // ── sample loop ───────────────────────────────────────────────────────
    for (unsigned i = 0; i < opxy::block_frames; ++i) {
        // Onset ramp: raised cosine, (1 - cos)/2 via the sine LUT quadrature;
        // softer strikes blend toward the square of the ramp (cos -> cos^2).
        opxy::i32 onset;
        if (voice.onset_count < voice.onset_len_v) {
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
            for (unsigned k = 0; k < MODE_COUNT; ++k)
                voice.mode_env[k] = opxy::q31::multiply(voice.mode_env[k], nd.decay2[k]);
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
        for (unsigned k = 1; k < MODE_COUNT; ++k) {
            const opxy::i32 v = tabs::SINE[voice.mode_phase[k] >> 22];
            voice.mode_phase[k] += inc[k];
            d += opxy::q31::multiply(v, voice.mode_env[k]);
        }
        d = opxy::q31::multiply(d, onset);

        // Attack-noise burst: LCG noise through a bandpass biquad. Coefficients
        // are stored halved (a1 reaches ~1.96); the output is doubled back.
        if (voice.noise_remaining != 0u) {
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

        // Electrostatic pickup. The source s is the law LUT value (Q31, scaled
        // by LAW_SCALE); W = (1 + sign*d)/2 in Q30 indexes the LUT directly.
        const opxy::i32 sd = band < 0 ? -d : d;
        const opxy::u32 W = (opxy::u32)(0x40000000 + opxy::q31::half(sd));
        const opxy::u32 idx = W >> 23;
        const opxy::i32 frac = (opxy::i32)((W & 0x7fffffu) << 8);
        const opxy::i32 s = nd.law[idx]
            + opxy::q31::multiply(frac, nd.law[idx + 1] - nd.law[idx]);
        const opxy::i32 ds = s - voice.pickup_s_prev;
        const opxy::i32 m = 0x40000000
            + opxy::q31::half(opxy::q31::multiply(s, nd.ratio_eff));
        const opxy::i32 m_avg = opxy::q31::half(m) + opxy::q31::half(voice.pickup_m_prev);
        // Network reciprocal, one Newton step per sample: r <- r(2 - a*r),
        // written as r += 2*r*(1 - a*r). q31::multiply(a_Q30, r_Q31) yields the
        // product in Q30, hence a Q30 correction is added twice to reach r's
        // Q31; doubling the denominator instead would overflow.
        const opxy::i32 product_q30 = opxy::q31::multiply(
            m_avg + tabs::BETA_Q30, voice.net_r);
        const opxy::i32 correction = opxy::q31::multiply(
            voice.net_r, 0x40000000 - product_q30);
        voice.net_r = voice.net_r + correction + correction;
        const opxy::i32 t1 = opxy::q31::multiply(voice.pickup_w,
                                                 (m_avg - tabs::BETA_Q30) << 1);
        voice.pickup_w = opxy::q31::multiply(t1 - ds, voice.net_r);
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

        // Speaker: fixed one-pole HPF/LPF, parameter blends the filtered path.
        if (speaker_p != 0) {
            const opxy::i32 hp_y = x - voice.speaker_hpf;
            voice.speaker_hpf = x - opxy::q31::multiply(tabs::SPEAKER_HP_C, hp_y);
            voice.speaker_lpf = opxy::q31::add(voice.speaker_lpf,
                opxy::q31::multiply(tabs::SPEAKER_LP_C, hp_y - voice.speaker_lpf));
            x = opxy::q31::add(x,
                opxy::q31::multiply(speaker_p, voice.speaker_lpf - x));
        }

        // Voicing and volume applied together.
        output[i] = opxy::q31::multiply(x, block_gain);
        ++voice.tick;
    }
}
}  // namespace wurli