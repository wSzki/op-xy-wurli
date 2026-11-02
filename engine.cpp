#include "core.h"
#include "engine_math.h"
#include "wurli_tables.h"
#include <opxy/q31.hpp>

// wurli — a reduced fixed-point port of openwurli's Wurlitzer 200A physical
// model (hal0zer0/openwurli, GPL-3.0) for the open-xy SDK. Velocity is fixed
// at ff (the render callback carries none). Per-note coefficients are
// generated (tools/gen_tables.py -> wurli_tables.h); the render loop is pure
// Q31 arithmetic plus one log2 per block for pitch-to-MIDI.
//
// Signal chain per voice:
//   7-mode modal reed (sine LUT + multiplicative decay)
//   -> onset ramp (raised cosine over one period, 2 ms floor)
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

// Full-cycle sine lookup, nearest neighbor: the top 10 bits index SINE[1024].
inline opxy::i32 sine_lut(opxy::u32 phase) {
    return tabs::SINE[phase >> 22];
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

// Note-on: quantize the pitch to a reed, then stage the voice. Runs inside the
// first render block because start() does not receive the pitch.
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
    // The envelope chain carries the amplitude: E_k(0) = amps[k]; even ticks
    // decay by decay^2.
    for (unsigned k = 0; k < MODE_COUNT; ++k)
        voice.mode_env[k] = nd.amps[k];
    voice.noise_env = nd.noise_amp;
    voice.noise_remaining = NOISE_LEN;
    voice.rng = (opxy::u32)midi * 2654435761u;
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
}

inline void start(Voice& voice, Shared&, opxy::u32) {
    clear_voice(voice);
    voice.note_pending = 1u;
    voice.active = 1u;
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

    // Network reciprocal from the carried node capacitance. openwurli refines
    // this per sample (one Newton step); per sample cost forced it to per
    // block here. The stale-reciprocal error is a block-rate amplitude
    // flutter of at most ~1.2% of the node's drift (-40 dB, inaudible; the
    // m modulation itself is kept per sample).
    voice.net_r = (opxy::i32)(2147483648.0 * 1073741824.0
                              / (double)(voice.pickup_m_prev + tabs::BETA_Q30));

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
    const opxy::i32 block_gain = opxy::q31::multiply(vol_gain, nd.out_scale);

    // ── sample loop ───────────────────────────────────────────────────────
    for (unsigned i = 0; i < opxy::block_frames; ++i) {
        // Onset ramp: raised cosine, (1 - cos)/2 via the sine LUT quadrature.
        opxy::i32 onset;
        if (voice.onset_count < nd.onset_len) {
            voice.onset_phase += nd.onset_inc;
            const opxy::i32 c = sine_lut(voice.onset_phase + 0x40000000u);
            onset = opxy::q31::add(0x40000000, -opxy::q31::half(c));
            ++voice.onset_count;
        } else {
            onset = 0x7fffffff;
        }

// Modal reed: nearest-neighbor LUT oscillators. The per-mode envelope
        // carries the amplitude (E = amp * decay^n); the decay applies on even
        // ticks with the squared coefficient, a staircase whose error is at
        // most one decay step (~3e-5 relative, inaudible). The mode sum cannot
        // overflow because the amplitudes are scaled so sum|amp| < 1.
        opxy::i32 d = 0;
        if ((voice.tick & 1u) == 0u) {
            for (unsigned k = 0; k < MODE_COUNT; ++k)
                voice.mode_env[k] = opxy::q31::multiply(voice.mode_env[k], nd.decay2[k]);
        }
        for (unsigned k = 0; k < MODE_COUNT; ++k) {
            const opxy::i32 v = sine_lut(voice.mode_phase[k]);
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