#include "strike.h"
#include "strike_tables.h"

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

// Only state read before its first update needs resetting. The strike sets
// all five envelopes, coefficients, gain, noise and Bark before rendering.
inline void reset_history(Voice& voice) {
    for (auto& phase : voice.mode_phase) phase = 0u;
    voice.onset_count = 0u;
    voice.onset_phase = 0u;
    voice.pickup_w = 0;
    voice.pickup_s_prev = 0;
    voice.pickup_m_prev = 0x40000000;   // m = 1.0 in Q30
    voice.speaker_hpf = 0;
    voice.speaker_lpf = 0;
    voice.tick = 0u;
}

// Never round a detuned or gliding onset to a tabulated key.
inline unsigned grid_index(opxy::u32 word) {
    unsigned lo = 0, hi = 64;
    while (lo < hi) {
        const unsigned mid = (lo + hi) / 2;
        if (tabs::PITCH[mid] < word) lo = mid + 1;
        else hi = mid;
    }
    return lo < 64 && tabs::PITCH[lo] == word ? lo : 64;
}

// Infer the nearest step from the high bits, then require an exact match.
// Workbench controls between steps must use the continuous response.
inline unsigned native_step(opxy::i32 word) {
    const unsigned step = (((opxy::u32)word >> 15) * 100u + 32768u) >> 16;
    return step <= 100 && amount(step) == word ? step : 101;
}

// The first nonzero pitch word selects the reed and starts the hammer once.
// start() has no pitch argument; later bends change phase, not this strike.
// strike is latched by render at this onset: Auto keeps the note hook's
// velocity (voice.vel_raw stays untouched), 1..127 fix the strike amount.
inline void note_on(Voice& voice, Shared& shared, opxy::u32 pitch0, opxy::Parameters p, unsigned choice) {
    const unsigned strike = choice ? choice : voice.vel_raw;
    const unsigned index = grid_index(pitch0);
    const opxy::i32 sensitivity = choice ? CENTER : p[Sensitivity];
    // At full velocity the sensitivity correction is exactly zero.
    const tabs::Strike* cached = nullptr;
    int midi = 33 + index;
    if (strike && (sensitivity == CENTER || strike == 127)) {
        if (index < 64) {
            cached = &tabs::STRIKES[index][strike - 1];
        } else if (pitch0 < tabs::PITCH[0]) {
            // The lowest reed's calibration, but the played pitch's dwell and ramp.
            for (unsigned i = 0; i < sizeof(tabs::BASS_PITCH) / sizeof(*tabs::BASS_PITCH); ++i) {
                if (tabs::BASS_PITCH[i] == pitch0) {
                    cached = &tabs::BASS_STRIKES[i][strike - 1];
                    midi = 33;
                    break;
                }
            }
        }
    }
    // The reed and its unmodified excitation depend only on these three
    // inputs. Apply Age, Bell, Noise, Balance, Drag and Pickup per voice.
    if (!cached) {
        for (const auto& entry : shared.recent) {
            if (entry.pitch == pitch0 && entry.velocity == strike && entry.sensitivity == sensitivity) {
                cached = &entry.strike;
                midi = entry.midi;
                break;
            }
        }
    }
    double f0 = 0;
    if (!cached) {
        f0 = (double)pitch0 * (44100.0 / 4294967296.0);
        if (index == 64) {
            midi = (int)(69.0 + 12.0 * math::log2_pos((float)(f0 / 440.0)) + 0.5);
            if (midi < 33) midi = 33;
            if (midi > 96) midi = 96;
        }
    }
    const tabs::NoteData& nd = tabs::NOTE_DATA[midi - 33];
    reset_history(voice);
    voice.midi = (opxy::u8)midi;

    // Age gives each reed a repeatable pitch offset (at most 14 cents).
    // Bends and glides reuse the struck reed's tuning, not a new random draw.
    const opxy::i32 spread = (opxy::i32)((opxy::u32)midi * 2654435761u) >> 8;
    voice.detune = nd.detune + opxy::q31::multiply(spread, p[Age]);
    for (unsigned k = 1; k < MODE_COUNT; ++k)
        voice.upper_ratio[k - 1] = nd.ratios_q24[k];

    if (cached) {
        const auto& s = *cached;
        for (unsigned k = 0; k < MODE_COUNT; ++k) voice.mode_env[k] = s.env[k];
        voice.noise_env = s.noise;
        voice.onset_len_v = s.len;
        voice.onset_inc_v = s.inc;
        voice.onset_w_q31 = s.weight;
        voice.out_gain_q31 = s.gain;
    } else {
        const unsigned step = native_step(sensitivity);
        float v, log_curve;
        if (step <= 100 && strike != 0) {
            const auto& touch = tabs::TOUCH[step][strike - 1];
            v = touch.velocity;
            log_curve = touch.log_curve;
        } else {
            v = strike_velocity(strike, sensitivity);
            log_curve = log_response(v);
        }
        // The original gain interpolation uses the integer for unmodified strikes.
        excite(voice, nd, f0, v, log_curve, sensitivity == CENTER ? strike : (double)v * 127.0);
        auto& entry = shared.recent[shared.next];
        shared.next = (shared.next + 1) % Shared::capacity;
        entry.pitch = pitch0;
        entry.velocity = (opxy::u8)strike;
        entry.sensitivity = sensitivity;
        entry.midi = voice.midi;
        auto& s = entry.strike;
        for (unsigned k = 0; k < MODE_COUNT; ++k) s.env[k] = voice.mode_env[k];
        s.noise = voice.noise_env;
        s.len = voice.onset_len_v;
        s.inc = voice.onset_inc_v;
        s.weight = voice.onset_w_q31;
        s.gain = voice.out_gain_q31;
    }
    if (p[Bell]) {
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

    voice.noise_env += opxy::q31::multiply(voice.noise_env, p[Noise]);
    voice.noise_remaining = NOISE_LEN;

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
    voice.drag_k_q31 = tabs::DRAG_BASE[midi - 33];
    voice.drag_k_q31 += opxy::q31::multiply(voice.drag_k_q31 * 2, p[Drag] - CENTER);

    // Pickup changes electrical loading, not the amplitude of the strike.
    // A closer pickup raises the corner frequency, favoring upper harmonics.
    voice.pickup_beta = tabs::BETA_Q30 + opxy::q31::multiply(tabs::BETA_Q30 / 2, p[Pickup] - CENTER);
    const unsigned pickup = native_step(p[Pickup]);
    voice.net_r = pickup <= 100 ? tabs::PICKUP_R[pickup]
        : (opxy::i32)(2147483648.0 * 1073741824.0 / (double)(1073741824 + voice.pickup_beta));
}

}  // namespace

// Callbacks run serially per voice; owner is a stable nonzero voice ID.
inline void initialize(Voice& voice, Shared&, opxy::u32) {
    voice.note_pending = 0u;
    voice.trem_phase = 0u;
    voice.active = 0u;
    voice.vel_raw = 127u;  // fresh voice = ff; the note hook may lower it
}

inline void start(Voice& voice, Shared&, opxy::u32) {
    voice.note_pending = 1u;
    voice.active = 1u;
}

// The optional note hook: the adapter calls it between initialize and start
// with the note's raw velocity (1..127). Store only — note_on() consumes it
// on the first pitched frame. Same-owner restarts keep tremolo phase.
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

        // The filtered noise is seeded by reed alone. Its amplitude, fade
        // and decay stay per voice and retain the original Q31 rounding.
        if (Attack && voice.noise_remaining != 0u) {
            const opxy::u32 pos = NOISE_LEN - voice.noise_remaining;
            const opxy::i32 fade = pos < NOISE_FADE
                ? (opxy::i32)((pos * pos) << 23) : 0x7fffffff;
            const opxy::i32 y = tabs::ATTACK_NOISE[voice.midi - 33][pos];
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

// The first sounding pitch also rejects empty entries. Compare every
// sample, including leading rests and bends within the block.
inline bool matches(const Shared::Attack& a, const Voice& v, opxy::Parameters p,
                    opxy::Pitch pitch, unsigned first) {
    if (a.pitch[first] != pitch[first] || a.after.vel_raw != v.vel_raw || a.phase != v.trem_phase)
        return false;
    for (unsigned i = 0; i <= Pickup; ++i)
        if (a.controls[i] != p[i]) return false;
    for (unsigned i = 0; i < opxy::block_frames; ++i)
        if (a.pitch[i] != pitch[i]) return false;
    return true;
}

}  // namespace

inline void render(Voice& voice, Shared& shared, opxy::u32, opxy::Output output,
                   opxy::Parameters parameters, opxy::Pitch pitch) {
    if (voice.active == 0u) {
        for (unsigned i = 0; i < opxy::block_frames; ++i) output[i] = 0;
        return;
    }
    unsigned first = 0;
    Shared::Attack* save = nullptr;
    if (voice.note_pending != 0u) {
        while (first < opxy::block_frames && pitch[first] == 0u)
            output[first++] = 0;
        if (first == opxy::block_frames) return;
        for (const auto& a : shared.attack) {
            if (matches(a, voice, parameters, pitch, first)) {
                voice = a.after;
                for (unsigned i = 0; i < opxy::block_frames; ++i) output[i] = a.audio[i];
                return;
            }
        }
        save = &shared.attack[shared.replace];
        shared.replace = (shared.replace + 1) % Shared::attacks;
        save->phase = voice.trem_phase;
        for (unsigned i = 0; i <= Pickup; ++i) save->controls[i] = parameters[i];
        for (unsigned i = 0; i < opxy::block_frames; ++i) save->pitch[i] = pitch[i];
        // Latch the strike velocity once for this note, from the Velocity
        // control as the SDK quantizes an enum: at 128 choices the word's
        // top 8 bits select the choice (0 = Auto keeps the note hook's
        // velocity; 1..127 fix the strike). vel_raw is not overwritten.
        const opxy::u32 choice =
            static_cast<opxy::u32>(parameters[Velocity] < 0 ? 0 : parameters[Velocity]) >> 24;
        note_on(voice, shared, pitch[first], parameters, choice);
        voice.bark = parameters[Bark];
        voice.note_pending = 0u;
    }

    if (parameters[Bark] || voice.bark) {
        render_block<true>(voice, output, parameters, pitch, first);
        voice.bark = parameters[Bark];
    } else {
        render_block<false>(voice, output, parameters, pitch, first);
    }
    if (save) {
        save->after = voice;
        for (unsigned i = 0; i < opxy::block_frames; ++i) save->audio[i] = output[i];
    }
}
}  // namespace wurli