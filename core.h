#pragma once
#include <opxy/hardware/AudioFormat.hpp>

namespace wurli {

// One sounding note. All per-sample audio state is Q31; the pickup network
// runs its node capacitance (m, m_avg) in Q30 because it physically exceeds
// 1.0 (m = 1 + s/80 up to ~1.010). Per-note coefficients live in the generated
// tables (wurli_tables.h); a voice only carries state, plus the strike
// coefficients staged from the note hook's velocity at note-on.
struct Voice {
    // initialize owns the lifecycle fields; the first pitched frame
    // initializes the complete signal path, including on slot reuse.
    static constexpr unsigned zeroed_bytes = 0;
    opxy::u32 mode_phase[5];       // per-mode phase, mod 2^32 = one cycle
    opxy::i32 mode_env[5];         // per-mode decay envelope, Q31
    opxy::u32 onset_count;         // samples since note start (ramp window)
    opxy::u32 onset_phase;         // raised-cosine ramp phase (cos read via LUT)
    opxy::i32 pickup_w;            // network state w = v / SENSITIVITY, Q31 (law-scaled)
    opxy::i32 pickup_s_prev;       // previous source sample, Q31
    opxy::i32 pickup_m_prev;       // previous node capacitance, Q30
    opxy::i32 net_r;               // 1/(m_avg + beta) Newton state, Q31
    opxy::i32 noise_env;           // burst amplitude incl. decay, Q31
    opxy::u32 noise_remaining;     // burst samples left (includes fade-in)
    opxy::u32 trem_phase;          // tremolo LFO phase (runs freely across notes)
    opxy::i32 speaker_hpf;         // speaker lowpass state (HPF is x - state)
    opxy::i32 speaker_lpf;         // speaker lowpass output
    opxy::u32 tick;                // sample counter within the note (decay parity)
    opxy::u8  midi;                // this note's MIDI number, 33..96
    opxy::u8  note_pending;        // 1 until render has seen the note's pitch
    opxy::u8  active;              // 1 from start() until destroy()
    opxy::u8  vel_raw;             // strike velocity 1..127 from the note hook; 127 = ff
    opxy::i32 bark;                // drive at the end of the previous block
    opxy::i32 onset_w_q31;         // onset shape blend weight (1 - v), Q31; 0 = ff cos, full = cos^2
    opxy::i32 drag_k_q31;          // mode-0 air-drag coefficient for this strike, Q31
    opxy::i32 out_gain_q31;        // interpolated post-pickup gain for this strike, Q31
    opxy::u32 onset_len_v;         // strike-dependent ramp length, samples
    opxy::u32 onset_inc_v;         // strike-dependent ramp phase increment
    opxy::i32 detune;              // Q30 including per-key Age offset
    opxy::i32 pickup_beta;         // Q30 pickup network pole
};

namespace tabs {
struct Strike {
    opxy::i32 env[5], noise;
    opxy::u32 len, inc;
    opxy::i32 weight, gain;
};
}

// Two eight-note chords. Pitch zero cannot start a note, so a zeroed
// entry never matches. Replace in insertion order, not on every hit.
struct Shared {
    // Adjacent voices can share the gain curve, never the oscillator.
    // Zero depth is a bypass, so the zero-initialized row cannot match.
    struct Tremolo {
        opxy::i32 depth, rate;
        opxy::u32 phase, end_phase;
        unsigned first;
        opxy::i32 gain[opxy::block_frames];
    } trem;

    struct Entry {
        opxy::u32 pitch;
        opxy::i32 sensitivity;
        opxy::u8 velocity, midi;
        tabs::Strike strike;
    };
    static constexpr unsigned capacity = 16;
    Entry recent[capacity];
    unsigned next;

    // A hit restores both the audio and the state for the next block.
    struct Attack {
        opxy::u32 pitch[opxy::block_frames];
        opxy::i32 controls[16];
        Voice after;
        opxy::i32 audio[opxy::block_frames];
    };
    // Keep both sets of starts when eight tracks alternate pitches.
    static constexpr unsigned attacks = 16;
    // Index all slots without stepping through their audio and voice state.
    opxy::u32 attack_key[attacks];
    Attack attack[attacks];
    unsigned replace;
    // Render calls are serial. Each bend overwrites its entire sounding span.
    opxy::u32 detuned[opxy::block_frames];
};
}