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
        excite(voice, nd, f0, v, log_curve, index, step, strike);
        // Gain follows the selected reed, not the exact pitch used for dwell.
        // The table uses the integer strike. Adjusted touch is a float, so
        // its original (16 * (127 * v) - 127) / 127 is exact in double.
        voice.out_gain_q31 = sensitivity == CENTER && strike
            ? tabs::STRIKES[midi - 33][strike - 1].gain
            : strike_gain(nd, 16.0 * v - 1.0);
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
// Mix one oscillator at a time into the caller's buffer. A pair shares the
// same envelope value. A delayed onset can put the first frame on an odd
// tick, in which case the first decay must wait until the second frame.
template<bool Fundamental, class Increment>
inline void mix_mode(Voice& voice, unsigned k, opxy::Output output, unsigned first,
                     Increment increment, opxy::i32 decay) {
    constexpr unsigned end = opxy::block_frames;
    opxy::u32 phase = voice.mode_phase[k];
    opxy::i32 env = voice.mode_env[k];
    const auto mix = [&](unsigned i) {
        if (Fundamental)
            output[i] = opxy::q31::multiply(sine_lut(phase), env);
        else
            output[i] += opxy::q31::multiply(tabs::SINE[phase >> 22], env);
        phase += increment(i);
    };
    const auto advance = [&]() {
        env = opxy::q31::multiply(env, decay);
        if (Fundamental)
            env -= opxy::q31::multiply(voice.drag_k_q31 << 1, opxy::q31::multiply(env, env));
    };
    unsigned i = first;
    if (voice.tick & 1u) mix(i++);
    for (; i + 1 < end; i += 2) {
        advance();
        mix(i);
        mix(i + 1);
    }
    if (i < end) {
        advance();
        mix(i);
    }
    voice.mode_phase[k] = phase;
    voice.mode_env[k] = env;
}

inline void render_reed(Voice& voice, opxy::Output output, opxy::Parameters parameters,
                        opxy::Pitch pitch, unsigned first, opxy::u32* detuned) {
    const tabs::NoteData& nd = tabs::NOTE_DATA[voice.midi - 33u];
    const opxy::i32* decay = nd.decay2;
    opxy::i32 damped[MODE_COUNT];
    // The native preset reader expands 32767 to 0x7fff0000, while the
    // workbench can reach 0x7fffffff. Both must use the original reed.
    constexpr opxy::i32 full_decay = 32767 << 16;
    unsigned modes = MODE_COUNT;
    while (modes > 1 && voice.mode_env[modes - 1] == 0) --modes;
    if (parameters[Decay] < full_decay) {
        const opxy::i32 loss = opxy::q31::subtract(full_decay, parameters[Decay]) >> 10;
        for (unsigned k = 0; k < modes; ++k)
            damped[k] = opxy::q31::subtract(nd.decay2[k], opxy::q31::multiply(nd.decay2[k], loss));
        decay = damped;
    }

    // A constant block needs only five increments. For a glide compute
    // each detuned pitch once, retaining both Q30 and Q24 truncations.
    const opxy::u32 word = pitch[first];
    unsigned next = first + 1;
    while (next < opxy::block_frames && pitch[next] == word) ++next;
    if (next == opxy::block_frames) {
        const opxy::u32 base = pitch_product<30>(word, voice.detune);
        mix_mode<true>(voice, 0, output, first, [base](unsigned) { return base; }, decay[0]);
        for (unsigned k = 1; k < MODE_COUNT; ++k) {
            const opxy::u32 inc = pitch_product<24>(base, nd.ratios_q24[k]);
            if (k < modes)
                mix_mode<false>(voice, k, output, first, [inc](unsigned) { return inc; }, decay[k]);
            else
                voice.mode_phase[k] += inc * (opxy::block_frames - first);
        }
    } else {
        for (unsigned i = first; i < opxy::block_frames; ++i)
            detuned[i] = pitch_product<30>(pitch[i], voice.detune);
        mix_mode<true>(voice, 0, output, first, [detuned](unsigned i) { return detuned[i]; }, decay[0]);
        for (unsigned k = 1; k < MODE_COUNT; ++k) {
            const opxy::i32 ratio = nd.ratios_q24[k];
            const auto inc = [=](unsigned i) { return pitch_product<24>(detuned[i], ratio); };
            if (k < modes)
                mix_mode<false>(voice, k, output, first, inc, decay[k]);
            else
                for (unsigned i = first; i < opxy::block_frames; ++i)
                    voice.mode_phase[k] += inc(i);
        }
    }
    voice.tick += opxy::block_frames - first;
}

// A saturated difference equals the unsigned wrap exactly when it fits.
// Keep the usual path in Q31, but recompute both differences wide if
// either clipped. Saturating before scaling would change loud transients.
inline bool fits_difference(opxy::i32 a, opxy::i32 b, opxy::i32 difference) {
    return (opxy::u32)difference == (opxy::u32)a - (opxy::u32)b;
}

inline opxy::i32 pickup_feedback(opxy::i32 feedback, opxy::i32 s, opxy::i32 prev_s,
                                 opxy::i32 gain) {
    const opxy::i32 ds = opxy::q31::subtract(s, prev_s);
    const opxy::i32 delta = opxy::q31::subtract(feedback, ds);
    if (fits_difference(s, prev_s, ds) && fits_difference(feedback, ds, delta))
        return opxy::q31::multiply(delta, gain);
    return limit(scaled_delta((opxy::i64)feedback - s + prev_s, gain));
}

// Exact Q31 bases for the 2 ms floor. Entry i is the ordinary raised
// cosine below at phase (i+1) * round(2^31 / 88), not an ideal cosine.
// Keep the velocity blend live, including fractional sensitivity changes.
const opxy::i32 minimum_ramp[] = {
    687166, 2740437, 6157199, 10933112, 17062108, 24539999, 33357204, 43498897,
    54952190, 67702532, 81733728, 97034641, 113578933, 131345580, 150312008, 170454122,
    191749353, 214170420, 237685737, 262265426, 287878257, 314491693, 342076928, 370593523,
    400005244, 430274720, 461363497, 493234062, 525845587, 559154535, 593118585, 627694584,
    662838605, 698508560, 734656065, 771235191, 808199464, 845501919, 883095815, 920932988,
    958964581, 997142273, 1035417558, 1073741806, 1112066053, 1150341338, 1188519031, 1226550624,
    1264387797, 1301981693, 1339284148, 1376248422, 1412827549, 1448975054, 1484645009, 1519789031,
    1554365031, 1588329081, 1621638030, 1654249555, 1686120121, 1717208898, 1747478376, 1776890098,
    1805406694, 1832991929, 1859605366, 1885218199, 1909797889, 1933313207, 1955734275, 1977029507,
    1997171621, 2016138051, 2033904699, 2050448992, 2065749906, 2079781104, 2092531447, 2103984742,
    2114126436, 2122943642, 2130421534, 2136550532, 2141326446, 2144743209, 2146796481, 2147483647,
};
static_assert(sizeof(minimum_ramp) / sizeof(*minimum_ramp) == 88, "2 ms onset at 44100 Hz");

template<bool Attack, bool Driven>
inline void shape_reed(Voice& voice, opxy::Output output, opxy::Parameters parameters,
                       unsigned first) {
    const tabs::NoteData& nd = tabs::NOTE_DATA[voice.midi - 33u];
    opxy::i32 bark = voice.bark;
    const opxy::i32 step = (parameters[Bark] - bark) / (int)opxy::block_frames;
    opxy::u32 count = voice.onset_count;
    opxy::u32 phase = voice.onset_phase;
    opxy::u32 remaining = voice.noise_remaining;
    opxy::i32 noise = voice.noise_env;
    for (unsigned i = first; i < opxy::block_frames; ++i) {
        // Onset ramp: raised cosine, (1 - cos)/2 via the sine LUT quadrature;
        // softer strikes blend toward the square of the ramp (cos -> cos^2).
        opxy::i32 onset;
        if (Attack && count < voice.onset_len_v) {
            phase += voice.onset_inc_v;
            opxy::i32 c1;
            if (voice.onset_len_v == 88u) {
                c1 = minimum_ramp[count];
            } else {
                const opxy::i32 c = sine_lut(phase + 0x40000000u);
                c1 = opxy::q31::add(0x40000000, -opxy::q31::half(c));
            }
            if (voice.onset_w_q31 != 0) {
                const opxy::i32 c2 = opxy::q31::multiply(c1, c1);
                // 0 <= c2 <= onset <= c1, so neither sum can clip.
                onset = c1 + opxy::q31::multiply(voice.onset_w_q31, c2 - c1);
            } else {
                onset = c1;
            }
            ++count;
        } else {
            onset = 0x7fffffff;
        }

        opxy::i32 d = output[i];
        // Q31 maximum is just below unity. Keep this multiply in sustain too.
        d = opxy::q31::multiply(d, onset);

        // The filtered noise is seeded by reed alone. Its amplitude, fade
        // and decay stay per voice and retain the original Q31 rounding.
        if (Attack && remaining != 0u) {
            const opxy::u32 pos = NOISE_LEN - remaining;
            const opxy::i32 fade = pos < NOISE_FADE
                ? (opxy::i32)((pos * pos) << 23) : 0x7fffffff;
            const opxy::i32 y = tabs::ATTACK_NOISE[voice.midi - 33][pos];
            d = opxy::q31::add(d,
                opxy::q31::multiply(y, opxy::q31::multiply(noise, fade)));
            noise = opxy::q31::multiply(noise, nd.noise_decay);
            --remaining;
        }

        if (Driven) {
            bark += step;
            // Push the reed further into the nonlinear pickup law. Taper
            // the extra swing to zero at either end of the physical table.
            const opxy::i32 room = d < 0 ? 0x7fffffff + d : 0x7fffffff - d;
            d = opxy::q31::add(d, opxy::q31::multiply(bark, opxy::q31::multiply(d, room)));
        }
        output[i] = d;
    }
    if (Attack) {
        voice.onset_count = count;
        voice.onset_phase = phase;
        voice.noise_remaining = remaining;
        voice.noise_env = noise;
    }
}

inline void render_pickup(Voice& voice, opxy::Output output, unsigned first) {
    const tabs::NoteData& nd = tabs::NOTE_DATA[voice.midi - 33u];
    const opxy::i32 band = nd.band;
    const opxy::i32* center = nd.law + 128;
    const opxy::i32 beta = voice.pickup_beta;
    opxy::i32 prev_s = voice.pickup_s_prev;
    opxy::i32 prev_m = voice.pickup_m_prev;
    opxy::i32 prev_half = opxy::q31::half(prev_m);
    opxy::i32 reciprocal = voice.net_r;
    opxy::i32 w = voice.pickup_w;
    for (unsigned i = first; i < opxy::block_frames; ++i) {
        const opxy::i32 d = output[i];
        // Index from the center with the signed top byte. Discard bit 0
        // as in the original Q30 displacement before interpolating.
        const opxy::i32 sd = band < 0 ? opxy::q31::subtract(0, d) : d;
        const opxy::i32 idx = sd >> 24;
        const opxy::i32 frac = (opxy::i32)(((opxy::u32)sd & 0x00fffffeu) << 7);
        const opxy::i32 s = center[idx]
            + opxy::q31::multiply(frac, center[idx + 1] - center[idx]);
        const opxy::i32 m = 0x40000000
            + opxy::q31::half(opxy::q31::multiply(s, nd.ratio_eff));
        const opxy::i32 half = opxy::q31::half(m);
        const opxy::i32 m_avg = half + prev_half;
        prev_half = half;
        // Network reciprocal, one Newton step per sample: r <- r(2 - a*r),
        // written as r += 2*r*(1 - a*r). q31::multiply(a_Q30, r_Q31) yields the
        // product in Q30, hence a Q30 correction is added twice to reach r's
        // Q31; doubling the denominator instead would overflow.
        const opxy::i32 product_q30 = opxy::q31::multiply(m_avg + beta, reciprocal);
        const opxy::i32 correction = opxy::q31::multiply(reciprocal, 0x40000000 - product_q30);
        reciprocal = reciprocal + correction + correction;
        const opxy::i32 t1 = opxy::q31::multiply(w, (m_avg - beta) << 1);
        w = pickup_feedback(t1, s, prev_s, reciprocal);
        prev_s = s;
        prev_m = m;
        output[i] = w;
    }
    voice.pickup_w = w;
    voice.pickup_s_prev = prev_s;
    voice.pickup_m_prev = prev_m;
    voice.net_r = reciprocal;
}

inline void tremolo(Voice& voice, Shared::Tremolo& row, opxy::Output output,
                    opxy::Parameters parameters, unsigned first) {
    const opxy::i32 depth = parameters[Depth];
    if (!depth) return;
    const opxy::i32 rate = parameters[Rate];
    if (row.phase == voice.trem_phase && row.depth == depth &&
        row.rate == rate && row.first == first) {
        for (unsigned i = first; i < opxy::block_frames; ++i)
            output[i] = opxy::q31::multiply(output[i], row.gain[i]);
        voice.trem_phase = row.end_phase;
        return;
    }
    row.phase = voice.trem_phase;
    row.depth = depth;
    row.rate = rate;
    row.first = first;
    // Round (2^32 + 18 * Rate) / 44100 for a normalized Q31 Rate.
    const opxy::u32 inc = ((opxy::u32)rate + 238610519u) / 2450u;
    opxy::u32 phase = voice.trem_phase;
    for (unsigned i = first; i < opxy::block_frames; ++i) {
        phase += inc;
        const opxy::i32 gain = 0x7fffffff
            - opxy::q31::multiply(depth, 0x40000000 + opxy::q31::half(sine_lut(phase)));
        row.gain[i] = gain;
        output[i] = opxy::q31::multiply(output[i], gain);
    }
    voice.trem_phase = phase;
    row.end_phase = phase;
}

inline void render_speaker(Voice& voice, opxy::Output output, opxy::i32 speaker_p,
                           unsigned first) {
    // Keep both poles running even at dry mix for live Speaker changes.
    opxy::i32 hp = voice.speaker_hpf;
    opxy::i32 lp = voice.speaker_lpf;
    if (!speaker_p) {
        // With x and hp in [-1/4,1/4) and lp in [-1/2,1/2), high stays
        // inside half scale and high - lp fits Q31. Both updates round
        // inside their endpoints, so these bounds hold for the whole block.
        constexpr opxy::u32 quarter = 1u << 29;
        opxy::u32 range = (opxy::u32)hp + quarter;
        for (unsigned i = first; i < opxy::block_frames; ++i)
            range |= (opxy::u32)output[i] + quarter;
        if (range < 2 * quarter && (opxy::u32)lp + 2 * quarter < 4 * quarter) {
            const opxy::i32 gain = voice.out_gain_q31;
            for (unsigned i = first; i < opxy::block_frames; ++i) {
                const opxy::i32 x = output[i];
                const opxy::i32 high = x - hp;
                hp = x - opxy::q31::multiply(high, tabs::SPEAKER_HP_C);
                lp += opxy::q31::multiply(high - lp, tabs::SPEAKER_LP_C);
                output[i] = opxy::q31::multiply(x, gain);
            }
            voice.speaker_hpf = hp;
            voice.speaker_lpf = lp;
            return;
        }
    }
    for (unsigned i = first; i < opxy::block_frames; ++i) {
        opxy::i32 x = output[i];
        const opxy::i32 high = opxy::q31::subtract(x, hp);
        const opxy::i32 low = opxy::q31::subtract(high, lp);
        if (fits_difference(x, hp, high) && fits_difference(high, lp, low)) {
            hp = x - opxy::q31::multiply(high, tabs::SPEAKER_HP_C);
            lp = opxy::q31::add(lp, opxy::q31::multiply(low, tabs::SPEAKER_LP_C));
        } else {
            const opxy::i64 wide = (opxy::i64)x - hp;
            hp = (opxy::i32)(x - scaled_delta(wide, tabs::SPEAKER_HP_C));
            lp = limit(lp + scaled_delta(wide - lp, tabs::SPEAKER_LP_C));
        }
        if (speaker_p != 0) {
            const opxy::i32 delta = opxy::q31::subtract(lp, x);
            x = fits_difference(lp, x, delta)
                ? x + opxy::q31::multiply(delta, speaker_p)
                : (opxy::i32)(x + scaled_delta((opxy::i64)lp - x, speaker_p));
        }

        // Per-note voicing gain; the output leaves at unity otherwise.
        output[i] = limit(opxy::q31::multiply(x, voice.out_gain_q31), -0x40000000, 0x40000000);
    }
    voice.speaker_hpf = hp;
    voice.speaker_lpf = lp;
}

template<bool Driven>
inline void render_block(Voice& voice, opxy::Output output, opxy::Parameters parameters,
                         unsigned first) {
    // A transition block still needs both sample-accurate end checks.
    if (voice.onset_count < voice.onset_len_v || voice.noise_remaining != 0u)
        shape_reed<true, Driven>(voice, output, parameters, first);
    else
        shape_reed<false, Driven>(voice, output, parameters, first);
}

// With equal keys, matching velocity and the complete pitch block also
// proves equal starting tremolo phase. Empty slots fail the pitch check.
inline bool matches(const Shared::Attack& a, const Voice& v, opxy::Parameters p,
                    opxy::Pitch pitch) {
    if (a.after.vel_raw != v.vel_raw)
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
        const opxy::u32 key = pitch[first] ^ voice.vel_raw ^ voice.trem_phase;
        for (unsigned slot = 0; slot < Shared::attacks; ++slot) {
            if (shared.attack_key[slot] != key) continue;
            const auto& a = shared.attack[slot];
            if (matches(a, voice, parameters, pitch)) {
                voice = a.after;
                for (unsigned i = 0; i < opxy::block_frames; ++i) output[i] = a.audio[i];
                return;
            }
        }
        shared.attack_key[shared.replace] = key;
        save = &shared.attack[shared.replace];
        shared.replace = (shared.replace + 1) % Shared::attacks;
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

    render_reed(voice, output, parameters, pitch, first, shared.detuned);
    if (parameters[Bark] || voice.bark) {
        render_block<true>(voice, output, parameters, first);
        voice.bark = parameters[Bark];
    } else {
        render_block<false>(voice, output, parameters, first);
    }
    render_pickup(voice, output, first);
    tremolo(voice, shared.trem, output, parameters, first);
    render_speaker(voice, output, parameters[Speaker], first);
    if (save) {
        save->after = voice;
        for (unsigned i = 0; i < opxy::block_frames; ++i) save->audio[i] = output[i];
    }
}
}  // namespace wurli