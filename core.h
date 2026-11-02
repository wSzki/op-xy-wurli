#pragma once
#include <opxy/audio.hpp>

namespace wurli {

// One sounding note. All per-sample audio state is Q31; the pickup network
// runs its node capacitance (m, m_avg) in Q30 because it physically exceeds
// 1.0 (m = 1 + s/80 up to ~1.010). Per-note coefficients live in the generated
// tables (wurli_tables.h); a voice only carries state.
struct Voice {
    opxy::u32 mode_phase[5];       // per-mode phase, mod 2^32 = one cycle
    opxy::i32 mode_env[5];         // per-mode decay envelope, Q31
    opxy::u32 onset_count;         // samples since note start (ramp window)
    opxy::u32 onset_phase;         // raised-cosine ramp phase (cos read via LUT)
    opxy::i32 pickup_w;            // network state w = v / SENSITIVITY, Q31 (law-scaled)
    opxy::i32 pickup_s_prev;       // previous source sample, Q31
    opxy::i32 pickup_m_prev;       // previous node capacitance, Q30
    opxy::i32 net_r;               // 1/(m_avg + beta) Newton state, Q31
    opxy::i32 noise_x1, noise_x2;  // attack-noise biquad input history
    opxy::i32 noise_y1, noise_y2;  // attack-noise biquad output history
    opxy::i32 noise_env;           // burst amplitude incl. decay, Q31
    opxy::u32 noise_remaining;     // burst samples left (includes fade-in)
    opxy::u32 rng;                 // LCG state for the burst
    opxy::u32 trem_phase;          // tremolo LFO phase (runs freely across notes)
    opxy::i32 speaker_hpf;         // speaker lowpass state (HPF is x - state)
    opxy::i32 speaker_lpf;         // speaker lowpass output
    opxy::u32 tick;                // sample counter within the note (decay parity)
    opxy::u8  midi;                // this note's MIDI number, 33..96
    opxy::u8  note_pending;        // 1 until render has seen the note's pitch
    opxy::u8  active;              // 1 from start() until destroy()
};

// Per-note data is compile-time constant (wurli_tables.h), so nothing is shared
// between voices at runtime.
struct Shared {};
}