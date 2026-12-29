// The machine's own sound checks, compiled for the host and run by
// python sdk.py test --machine <folder>.
#include "../engine.cpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {

const opxy::i32 PEAK_DECLARED = 1073741824;  // definition.json outputPeakQ31

opxy::i32 q31_of(double x) {
    const double v = x * 2147483648.0;
    return v >= 2147483647.0 ? 2147483647 : (v <= -2147483648.0 ? -2147483648 : (opxy::i32)v);
}

opxy::u32 pitch_for_hz(double hz) {
    return (opxy::u32)(hz * 4294967296.0 / 44100.0 + 0.5);
}

// Spectral measurements: component power is a Hann-windowed I/Q sum
// (sum re^2 + im^2, phase referenced to the window's first sample), so any
// gain and the window's gain cancel out of every ratio below.

const double TWO_PI = 6.283185307179586476925286766559;

// Power of the component at hz over samples [begin, end).
double tone_power(const opxy::i32* sig, unsigned begin, unsigned end, double hz) {
    const unsigned n = end - begin;
    const double w = TWO_PI * hz / 44100.0;
    double re = 0.0, im = 0.0;
    for (unsigned i = 0; i < n; ++i) {
        const double win = 0.5 - 0.5 * std::cos(TWO_PI * (double)i / (double)(n - 1));
        const double v = (double)sig[begin + i] * win;
        re += v * std::cos(w * (double)i);
        im -= v * std::sin(w * (double)i);
    }
    return re * re + im * im;
}

// Fold a component frequency into 0..fs/2: a discrete-time component at
// k*fs +- f is indistinguishable from f in a 44.1 kHz render.
double fold_hz(double hz) {
    hz = std::fmod(hz < 0.0 ? -hz : hz, 44100.0);
    return hz > 22050.0 ? 44100.0 - hz : hz;
}

// The two fixed-point products truncate separately, including the wrap to
// a 32-bit pitch word between them.
opxy::u32 reference_increment(opxy::u32 pitch, const wurli::tabs::NoteData& nd, unsigned k) {
    const opxy::u32 detuned = (opxy::u32)(((unsigned long long)pitch * nd.detune) >> 30);
    return (opxy::u32)(((unsigned long long)detuned * nd.ratios_q24[k]) >> 24);
}

double rendered_hz(opxy::u32 pitch0, const wurli::tabs::NoteData& nd) {
    return (double)reference_increment(pitch0, nd, 0) * (44100.0 / 4294967296.0);
}

// Harmonic richness: power at harmonics 2..8 over the fundamental's power in
// the selected window. False (ratio untouched) only if the fundamental is
// silent; a clean tone with no harmonic power is valid and yields ratio 0.
bool harmonic_ratio(const opxy::i32* sig, double f0, unsigned begin, unsigned end, double* ratio) {
    const double fund = tone_power(sig, begin, end, f0);
    double harm = 0.0;
    for (unsigned h = 2; h <= 8; ++h)
        harm += tone_power(sig, begin, end, (double)h * f0);
    if (!(fund > 0.0)) return false;
    *ratio = harm / fund;
    return true;
}

// Slot 0 is the velocity knob: an enum of 128 choices, 0 = Auto (follow the
// incoming note velocity; 127 without a hook call), 1..127 = a fixed raw
// strike amount, latched once at note onset. The SDK stores a choice's
// middle word; the engine reads the knob as word >> 24 (negative words
// clamp down to Auto), so choice c owns every word in
// [c << 24, (c + 1) << 24). The canonical centre of choice c is its bin's
// midpoint.
const unsigned VEL_AUTO = 0;

opxy::i32 velocity_word(unsigned choice) {
    return (opxy::i32)(((unsigned long long)choice << 24) + 0x800000ull);
}

// Choice c's bin: bottom and top edge words of [c << 24, (c + 1) << 24).
// Choice 0's bottom edge is the raw word 0; choice 127's top edge is the
// raw full-scale word 0x7fffffff.
opxy::i32 velocity_bin_edge(unsigned choice, bool top) {
    const unsigned long long base = (unsigned long long)choice << 24;
    return (opxy::i32)(top ? base + 0xffffffull : base);
}

// depth/rate/speaker keep their meanings; slot 0 carries the knob word.
void fill_params(opxy::i32* p, unsigned velocity_choice,
                 double depth, double rate, double speaker) {
    p[0] = velocity_word(velocity_choice);
    p[1] = q31_of(depth);
    p[2] = q31_of(rate);
    p[3] = q31_of(speaker);
    for (unsigned i = 4; i < opxy::parameter_slots; ++i) p[i] = 0;
}

wurli::Shared& shared_storage() {
    static wurli::Shared shared;
    return shared;
}

// Renders n blocks; returns the accumulated |max| per block in peaks (if
// given). velocity < 128 calls the note hook before start (the adapter's
// ordering); 128 means "no hook call" — the engine's ff default must then
// match an explicit note(127).
void run(wurli::Voice& voice, opxy::i32* params, opxy::u32 pitch_hz_pitch,
         unsigned blocks, opxy::i32* storage, double* peaks, unsigned velocity = 127) {
    opxy::u32 pitch[opxy::block_frames];
    for (unsigned i = 0; i < opxy::block_frames; ++i) pitch[i] = pitch_hz_pitch;
    opxy::i32 out[opxy::block_frames];
    wurli::initialize(voice, shared_storage(), 1);
    if (velocity < 128u) wurli::note(voice, shared_storage(), velocity);
    wurli::start(voice, shared_storage(), 1);
    for (unsigned b = 0; b < blocks; ++b) {
        wurli::render(voice, shared_storage(), 1, out, params, pitch);
        double pk = 0.0;
        for (unsigned i = 0; i < opxy::block_frames; ++i) {
            if (storage) storage[b * opxy::block_frames + i] = out[i];
            const double a = out[i] < 0 ? -(double)out[i] : (double)out[i];
            if (a > pk) pk = a;
        }
        if (peaks) peaks[b] = pk;
    }
}

// Renders blocks [begin, begin + count) into storage, for sequences that
// move parameters or strike again between blocks.
void render_into(wurli::Voice& voice, opxy::i32* params, opxy::u32 pitch_hz_pitch,
                 unsigned begin, unsigned count, opxy::i32* storage) {
    opxy::u32 pitch[opxy::block_frames];
    for (unsigned i = 0; i < opxy::block_frames; ++i) pitch[i] = pitch_hz_pitch;
    opxy::i32 out[opxy::block_frames];
    for (unsigned b = 0; b < count; ++b) {
        wurli::render(voice, shared_storage(), 1, out, params, pitch);
        for (unsigned i = 0; i < opxy::block_frames; ++i)
            storage[(begin + b) * opxy::block_frames + i] = out[i];
    }
}

bool same_samples(const opxy::i32* a, const opxy::i32* b, unsigned blocks) {
    for (unsigned i = 0; i < blocks * opxy::block_frames; ++i)
        if (a[i] != b[i]) return false;
    return true;
}

int failures = 0;

void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++failures;
}

// Host oracle: a direct 128-bit product has room for three signed Q31 terms
// times a coefficient. Arithmetic shift floors negative products as on the DSP.
long long product(long long x, long long k) {
    return (long long)(((__int128)x * k) >> 31);
}

void held_c2_pitch_step() {
    const unsigned n = opxy::block_frames, blocks = 21;
    const opxy::u32 c2 = pitch_for_hz(65.406391325);
    const auto& reed = wurli::tabs::NOTE_DATA[36 - 33];
    const long long one = 1LL << 31, beta = wurli::tabs::BETA_Q30;
    const auto limit = [](long long x) { return std::max(-one, std::min(one - 1, x)); };
    bool aligned = true, rising = false, falling = false, wide_feedback = false;
    bool sustain = true, distinguishes_unity = false;
    bool network = true, speaker = true, audio = true;
    const opxy::i32 mixes[] = {0, 0x40000000, 0x7fffffff};
    for (auto mix : mixes) {
        opxy::i32 params[opxy::parameter_slots] = {};
        params[3] = mix;
        long long s = 0, m = 0, r = 0, w = 0, hp = 0, lp = 0;
        // Trade leading silence for one extra retuned sample at a time,
        // always after the same 1308 C2 samples.
        for (unsigned steps = 0; steps <= 36; ++steps) {
            wurli::Voice v{};
            wurli::initialize(v, shared_storage(), 1);
            wurli::note(v, shared_storage(), 127);
            wurli::start(v, shared_storage(), 1);
            opxy::i32 out[n];
            opxy::u32 pitch[n];
            for (unsigned b = 0; b < blocks; ++b) {
                for (unsigned i = 0; i < n; ++i) {
                    const unsigned frame = b * n + i;
                    pitch[i] = frame < 36 - steps ? 0u : frame < blocks * n - steps ? c2 : 0x20000000u;
                }
                wurli::render(v, shared_storage(), 1, out, params, pitch);
            }
            if (!steps) {
                aligned &= v.midi == 36 && v.mode_phase[0] > 0xef000000u && v.mode_phase[0] < 0xf1000000u;
                s = v.pickup_s_prev; m = v.pickup_m_prev; r = v.net_r;
                w = v.pickup_w; hp = v.speaker_hpf; lp = v.speaker_lpf;
                continue;
            }
            // Reconstruct the last noise-free reed sample. A positive sum
            // loses one bit-unit even at the maximum Q31 onset gain.
            if (mix == 0) {
                long long d = 0;
                for (unsigned k = 0; k < 5; ++k) {
                    const opxy::u32 phase = 1308u * reference_increment(c2, reed, k)
                        + (steps - 1) * reference_increment(0x20000000u, reed, k);
                    const unsigned j = phase >> 22;
                    long long wave = wurli::tabs::SINE[j];
                    if (!k) wave += ((wurli::tabs::SINE[j + 1] - wave) * (phase & 0x3fffffu)) >> 22;
                    d += product(wave, v.mode_env[k]);
                }
                const auto source = [&](long long displacement) {
                    const long long pos = one / 2 + (displacement >> 1);  // C2: positive band
                    const unsigned j = pos >> 23;
                    return reed.law[j] + (((pos & 0x7fffff) * (reed.law[j + 1] - reed.law[j])) >> 23);
                };
                const long long expected = source(product(d, one - 1));
                distinguishes_unity |= expected != source(d);
                sustain &= v.pickup_s_prev == expected;
            }
            const long long ds = v.pickup_s_prev - s;
            rising |= ds >= one;
            falling |= ds < -one;
            s = v.pickup_s_prev;
            const long long next_m = one / 2 + (product(s, reed.ratio_eff) >> 1);
            const long long avg = m / 2 + next_m / 2;
            m = next_m;
            r += 2 * product(r, one / 2 - product(avg + beta, r));
            const long long feedback = product(w, 2 * (avg - beta)) - ds;
            wide_feedback |= feedback >= one || feedback < -one;
            w = limit(product(feedback, r));
            network &= v.pickup_w == w && v.net_r == r;
            const long long high = w - hp;
            hp = w - product(high, wurli::tabs::SPEAKER_HP_C);
            lp = limit(lp + product(high - lp, wurli::tabs::SPEAKER_LP_C));
            speaker &= v.speaker_hpf == hp && v.speaker_lpf == lp;
            const long long sample = product(w + product(lp - w, mix), reed.out_scale_v[15]);
            audio &= out[n - 1] == std::max(-one / 2, std::min(one / 2, sample));
        }
    }
    check(aligned && rising && falling && wide_feedback,
          "held ff C2 near 15/16: step 0x20000000 crosses both Q31 difference limits");
    check(sustain && distinguishes_unity, "sustain retains the maximum Q31 onset multiply");
    check(network, "pickup feedback matches the wide reference after reciprocal scaling");
    check(speaker, "speaker poles match the wide reference at every mix");
    check(audio, "retuned C2 keeps the reference polarity and half-scale ceiling");
}

}  // namespace

int main() {
    static opxy::i32 params[opxy::parameter_slots];

    // Reference strikes for the velocity-knob checks, filled by check 18 and
    // read by 19: choice k's dry note-60 render, 16 blocks.
    static opxy::i32 ref_strike[128][16 * opxy::block_frames];

    // 1. Sounding + bounded at A4, defaults.
    {
        static wurli::Voice voice;
        static opxy::i32 sig[690 * opxy::block_frames];
        fill_params(params, VEL_AUTO, 0.5, 0.5111, 0.0);
        run(voice, params, pitch_for_hz(440.0), 690, sig, nullptr);
        bool sounding = false, bounded = true;
        long long sum = 0;
        double attack = 0.0, body = 0.0;
        for (unsigned i = 0; i < 690 * opxy::block_frames; ++i) {
            sounding = sounding || sig[i] != 0;
            bounded = bounded && sig[i] >= -PEAK_DECLARED && sig[i] <= PEAK_DECLARED;
            sum += sig[i];
            if (i < opxy::block_frames) attack += (double)sig[i] * sig[i];
            if (i >= 640 && i < 704) body += (double)sig[i] * sig[i];
        }
        check(sounding, "sounding (A4, defaults)");
        check(bounded, "bounded by the declared peak");
        check(std::fabs((double)sum) < 0.001 * PEAK_DECLARED * 690 * opxy::block_frames,
              "A4 DC below 0.1% of the declared peak");
        check(attack > 0.0 && attack < body, "A4 attack ramps into the sounding note");
        const double a4 = tone_power(sig, 4410, 13230, 440.0);
        check(a4 > 100 * (tone_power(sig, 4410, 13230, 415.305) + tone_power(sig, 4410, 13230, 466.164)),
              "A4 pitch dominates both neighbouring semitones");
        wurli::destroy(voice, shared_storage(), 1);
        render_into(voice, params, pitch_for_hz(440.0), 0, 1, sig);
        bool silent = true;
        for (unsigned i = 0; i < opxy::block_frames; ++i) silent &= sig[i] == 0;
        check(silent, "destroyed voice writes a silent block after a sounding A4");
    }

    // 2. Registers: 55 Hz, 262.63 Hz, 2093 Hz all sound within a second.
    {
        const double hz[3] = {55.0, 262.63, 2093.0};
        for (unsigned r = 0; r < 3; ++r) {
            static wurli::Voice voice;
            opxy::i32 out[opxy::block_frames];
            opxy::u32 pitch[opxy::block_frames];
            for (unsigned i = 0; i < opxy::block_frames; ++i) pitch[i] = pitch_for_hz(hz[r]);
            fill_params(params, VEL_AUTO, 0.5, 0.5111, 0.0);
            wurli::initialize(voice, shared_storage(), 1);
            wurli::start(voice, shared_storage(), 1);
            bool sounding = false;
            for (unsigned b = 0; b < 690 && !sounding; ++b) {
                wurli::render(voice, shared_storage(), 1, out, params, pitch);
                for (unsigned i = 0; i < opxy::block_frames; ++i)
                    sounding = sounding || out[i] != 0;
            }
            check(sounding, hz[r] == 55.0 ? "register 55 Hz"
                          : hz[r] == 262.63 ? "register 262.6 Hz" : "register 2093 Hz");
        }
    }

    // 3. Natural decay: early RMS far above the tail RMS (10 s render;
    // note 60 decays ~5.2 dB/s, so the 9.4-10 s tail sits ~48 dB down).
    {
        static wurli::Voice voice;
        opxy::u32 pitch[opxy::block_frames];
        for (unsigned i = 0; i < opxy::block_frames; ++i) pitch[i] = pitch_for_hz(261.6255653);
        opxy::i32 out[opxy::block_frames];
        fill_params(params, VEL_AUTO, 0.0, 0.5111, 0.0);
        wurli::initialize(voice, shared_storage(), 1);
        wurli::start(voice, shared_storage(), 1);
        double early = 0.0, tail = 0.0;
        for (unsigned b = 0; b < 6900; ++b) {
            wurli::render(voice, shared_storage(), 1, out, params, pitch);
            for (unsigned i = 0; i < opxy::block_frames; ++i) {
                const double e = (double)out[i] * out[i];
                if (b < 20) early += e;
                if (b >= 6200) tail += e;
            }
        }
        early = std::sqrt(early / (20.0 * opxy::block_frames));
        tail = std::sqrt(tail / (700.0 * opxy::block_frames));
        check(early > 3.0 * tail && tail > 0.0, "natural decay");
    }

    // 4. Determinism: two fresh voices, identical output.
    {
        static wurli::Voice a, b;
        static opxy::i32 sa[690 * opxy::block_frames], sb[690 * opxy::block_frames];
        fill_params(params, VEL_AUTO, 0.5, 0.5111, 0.0);
        run(a, params, pitch_for_hz(220.0), 690, sa, nullptr);
        run(b, params, pitch_for_hz(220.0), 690, sb, nullptr);
        bool same = true;
        for (unsigned i = 0; i < 690 * opxy::block_frames; ++i)
            same = same && sa[i] == sb[i];
        check(same, "determinism");
    }

    // 5. Tremolo modulation: depth 0.9 gives far more block-peak variance.
    {
        static wurli::Voice v0, v9;
        static double p0[690], p9[690];
        fill_params(params, VEL_AUTO, 0.0, 0.5111, 0.0);
        run(v0, params, pitch_for_hz(261.6255653), 690, nullptr, p0);
        fill_params(params, VEL_AUTO, 0.9, 0.5111, 0.0);
        run(v9, params, pitch_for_hz(261.6255653), 690, nullptr, p9);
        double m0 = 0, m9 = 0;
        for (unsigned b = 200; b < 400; ++b) { m0 += p0[b]; m9 += p9[b]; }
        m0 /= 200.0; m9 /= 200.0;
        double v0v = 0, v9v = 0;
        for (unsigned b = 200; b < 400; ++b) {
            v0v += (p0[b] - m0) * (p0[b] - m0);
            v9v += (p9[b] - m9) * (p9[b] - m9);
        }
        v0v /= 200.0; v9v /= 200.0;
        check(v9v > 10.0 * v0v && v9v > 0.0, "tremolo modulation");
    }

    // 6. Peak calibration: note 60, ff strike (knob Auto), defaults otherwise.
    // The pot is gone: the voicing gain is the only gain left, so this pins
    // the unity-gain headroom contract.
    {
        static wurli::Voice voice;
        static double peaks[690];
        fill_params(params, VEL_AUTO, 0.5, 0.5111, 0.0);
        run(voice, params, pitch_for_hz(261.6255653), 690, nullptr, peaks);
        double pk = 0.0;
        for (unsigned b = 0; b < 690; ++b) pk = pk > peaks[b] ? pk : peaks[b];
        check(pk >= 0.2 * PEAK_DECLARED && pk <= 0.6 * PEAK_DECLARED,
              "peak calibration (note 60, ff strike, unity gain)");
        std::printf("     measured peak: %.4f x PEAK_DECLARED\n", pk / PEAK_DECLARED);
    }

    // 7. Math helpers.
    {
        bool ok = wurli::math::exp_neg(0.0f) == 1.0f;
        ok = ok && std::fabs((double)wurli::math::exp_neg(1.0f) - 0.36787944) < 1e-3;
        ok = ok && std::fabs((double)wurli::math::log2_pos(4.0f) - 2.0) < 1e-3;
        float s = 0, c = 0;
        wurli::math::sincos_poly(1.5707963267948966f, &s, &c);
        ok = ok && std::fabs((double)s - 1.0) < 1e-3;
        check(ok, "math helpers");
    }

    // 8/9. Velocity dynamics and timbre: note 60, ff vs a soft strike (20).
    // Dynamics: the reed excitation (sigmoid^exponent) makes the soft strike
    // much quieter in RMS over the first 300 ms. Timbre: the shorter ff dwell
    // and deeper pickup-law traversal lift the harmonics, so compare the
    // normalized harmonic richness (power at harmonics 2..8 over the
    // fundamental's power, 100-300 ms) instead of zero crossings: level
    // cancels out, so the metric measures timbre alone.
    {
        static wurli::Voice vff, vpp;
        static opxy::i32 sff[207 * opxy::block_frames], spp[207 * opxy::block_frames];
        const opxy::u32 p60 = pitch_for_hz(261.6255653);
        fill_params(params, VEL_AUTO, 0.0, 0.5111, 0.0);
        run(vff, params, p60, 207, sff, nullptr);
        run(vpp, params, p60, 207, spp, nullptr, 20);
        double rff = 0.0, rpp = 0.0;
        const unsigned n = 207 * opxy::block_frames;
        for (unsigned i = 0; i < n; ++i) {
            rff += (double)sff[i] * sff[i];
            rpp += (double)spp[i] * spp[i];
        }
        rff = std::sqrt(rff / n);
        rpp = std::sqrt(rpp / n);
        check(rff > 8.0 * rpp && rpp > 0.0, "velocity dynamics (ff vs pp-20, 300 ms)");
        std::printf("     rms ratio ff/pp: %.2f (%.1f dB)\n", rff / rpp,
                    20.0 * std::log10(rff / rpp));

        const double f0 = rendered_hz(p60, wurli::tabs::NOTE_DATA[60 - 33]);
        double hff = 0.0, hpp = 0.0;
        const bool okff = harmonic_ratio(sff, f0, 4410, 13230, &hff);
        const bool okpp = harmonic_ratio(spp, f0, 4410, 13230, &hpp);
        check(okff && okpp && hff > 16.0 * hpp,
              "velocity timbre (ff harmonic richness > 16x pp-20)");
        if (!okff || !okpp)
            std::printf("     harmonic ratio: no fundamental power\n");
        else if (hff > 0.0 && hpp > 0.0)
            std::printf("     harmonic ratio h2-8/h1 100-300 ms: ff %.2f dB, "
                        "pp %.2f dB (contrast %.2f dB)\n",
                        10.0 * std::log10(hff), 10.0 * std::log10(hpp),
                        10.0 * std::log10(hff / hpp));
        else
            std::printf("     harmonic ratio h2-8/h1 100-300 ms: ff %g, pp %g "
                        "(linear; zero harmonic power)\n", hff, hpp);
    }

    // Dry ff pickup of hal0zer0/openwurli c05403b9, before the amp. Compare
    // H2..8/H1 power at 0.015–0.075 s (attack) and 0.150–0.300 s (ring).
    {
        const struct { unsigned midi; double hz, db[2]; } refs[] = {
            {48, 130.8127827, {6.79, 4.16}}, {60, 261.6255653, {-3.57, -6.49}}
        };
        const unsigned begin[] = {662, 6615}, end[] = {3308, 13230};
        const unsigned blocks = (13230 + opxy::block_frames - 1) / opxy::block_frames;
        static opxy::i32 sig[blocks * opxy::block_frames];
        fill_params(params, VEL_AUTO, 0.0, 0.5111, 0.0);
        for (const auto& ref : refs) {
            wurli::Voice voice{};
            const opxy::u32 pitch = pitch_for_hz(ref.hz);
            run(voice, params, pitch, blocks, sig, nullptr, 127);
            const double f0 = rendered_hz(pitch, wurli::tabs::NOTE_DATA[ref.midi - 33]);
            for (unsigned w = 0; w < 2; ++w) {
                double ratio = 0.0;
                const bool sounding = harmonic_ratio(sig, f0, begin[w], end[w], &ratio);
                const double db = 10.0 * std::log10(ratio);  // -inf for silence
                std::printf("     ff MIDI %u %s: H2..8/H1 %.2f dB (pickup %.2f dB)\n",
                            ref.midi, w == 0 ? "attack" : "ring", db, ref.db[w]);
                check(sounding && std::fabs(db - ref.db[w]) <= 1.0,
                      "dry ff harmonics within 1 dB of upstream pickup");
            }
        }
    }

    // 10. Auto fallback: with the knob at Auto, no hook call must equal an
    // explicit note(127) bit for bit (initialize's 127 default plus the
    // endpoint equivalence).
    {
        static wurli::Voice a, b;
        static opxy::i32 sa[689 * opxy::block_frames], sb[689 * opxy::block_frames];
        fill_params(params, VEL_AUTO, 0.5, 0.5111, 0.0);
        run(a, params, pitch_for_hz(220.0), 689, sa, nullptr, 128);
        run(b, params, pitch_for_hz(220.0), 689, sb, nullptr, 127);
        bool same = true;
        for (unsigned i = 0; i < 689 * opxy::block_frames; ++i)
            same = same && sa[i] == sb[i];
        check(same, "Auto fallback: no hook call plays ff (== note 127)");
    }

    // 11. Air drag: the drag term is quadratic in the fundamental's envelope,
    // so it is strongest while that envelope is large and fades as the note
    // decays. A harder strike excites the fundamental more, so ff must shed
    // more of its early energy than pp-30. Note 84; compare mean power in an
    // early window past the attack (0.10-0.20 s) against a late window
    // (1.5-2.0 s), and require ff's drop to exceed pp's by 0.5 dB.
    {
        static wurli::Voice vff, vpp;
        static opxy::i32 sff[1379 * opxy::block_frames], spp[1379 * opxy::block_frames];
        fill_params(params, VEL_AUTO, 0.0, 0.5111, 0.0);
        run(vff, params, pitch_for_hz(1046.5022), 1379, sff, nullptr);
        run(vpp, params, pitch_for_hz(1046.5022), 1379, spp, nullptr, 30);
        const unsigned early_begin = 4410u, early_end = 8820u;    // 0.10-0.20 s
        const unsigned late_begin = 66150u, late_end = 88200u;    // 1.50-2.00 s
        double eff = 0.0, lff = 0.0, epp = 0.0, lpp = 0.0;
        const unsigned n = 1379 * opxy::block_frames;
        for (unsigned i = 0; i < n; ++i) {
            const double a = (double)sff[i] * sff[i];
            const double b = (double)spp[i] * spp[i];
            if (i >= early_begin && i < early_end) { eff += a; epp += b; }
            if (i >= late_begin && i < late_end) { lff += a; lpp += b; }
        }
        // The windows differ in length, so compare mean power per sample,
        // not raw energy sums.
        const double mean_ff_early = eff / (double)(early_end - early_begin);
        const double mean_ff_late = lff / (double)(late_end - late_begin);
        const double mean_pp_early = epp / (double)(early_end - early_begin);
        const double mean_pp_late = lpp / (double)(late_end - late_begin);
        const bool nonzero = mean_ff_early > 0.0 && mean_ff_late > 0.0
                          && mean_pp_early > 0.0 && mean_pp_late > 0.0;
        double drop_ff = 0.0, drop_pp = 0.0;
        if (nonzero) {
            drop_ff = 10.0 * std::log10(mean_ff_early / mean_ff_late);
            drop_pp = 10.0 * std::log10(mean_pp_early / mean_pp_late);
        }
        check(nonzero && drop_ff > drop_pp + 0.5,
              "air drag (treble decays faster at ff)");
        if (nonzero)
            std::printf("     drop 0.10-0.20 s -> 1.5-2.0 s: ff %.2f dB, pp %.2f dB\n",
                        drop_ff, drop_pp);
    }

    // 12. Spectral artifacts: render A4 (note 69) at ff, dry (no tremolo or
    // speaker). Four non-harmonic components must each stay 80 dB below the
    // fundamental: the block-rate pickup-reciprocal flutter (fs/64 = 689.06 Hz
    // and its sideband folded about the second harmonic) and the 1024-point
    // sine table's phase images at 1023*f0 and 1025*f0 folded into 0..fs/2.
    {
        static wurli::Voice voice;
        static opxy::i32 sig[207 * opxy::block_frames];
        const opxy::u32 p69 = pitch_for_hz(440.0);
        fill_params(params, VEL_AUTO, 0.0, 0.5111, 0.0);
        run(voice, params, p69, 207, sig, nullptr);
        const double f0 = rendered_hz(p69, wurli::tabs::NOTE_DATA[69 - 33]);
        const double targets[4] = {
            std::fabs(44100.0 / 64.0 - 2.0 * f0),
            44100.0 / 64.0,
            fold_hz(1023.0 * f0),
            fold_hz(1025.0 * f0),
        };
        const char* const names[4] = {
            "block sideband", "block rate", "sine image 1023", "sine image 1025",
        };
        const double fund = tone_power(sig, 4410, 13230, f0);
        bool ok = fund > 0.0;
        for (unsigned t = 0; t < 4; ++t) {
            const double p = tone_power(sig, 4410, 13230, targets[t]);
            ok = ok && p < 1e-8 * fund;
            if (fund > 0.0 && p > 0.0)
                std::printf("     spur %s at %.2f Hz: %.2f dBc, power %.3e\n",
                            names[t], targets[t], 10.0 * std::log10(p / fund), p);
            else if (fund > 0.0)
                std::printf("     spur %s at %.2f Hz: zero power (-inf dBc)\n",
                            names[t], targets[t]);
            else
                std::printf("     spur %s at %.2f Hz: power %.3e (no fundamental)\n",
                            names[t], targets[t], p);
        }
        check(ok, "no block-rate or sine-table image spurs (each < -80 dBc, A4 ff)");
        if (fund > 0.0)
            std::printf("     fundamental %.3f Hz, power %.3e\n", f0, fund);
        else
            std::printf("     no fundamental power at %.3f Hz\n", f0);
    }

    // 13. The interpolated bass/mid reeds and their neighboring knots must
    // remain audible, velocity-sensitive and inside the half-scale contract
    // at the ff strike, both dry and through the speaker. No output snapshots:
    // the mathematical interpolation and gain-proxy oracles live in Python.
    {
        const unsigned notes[8] = {33, 34, 35, 36, 60, 61, 62, 63};
        for (unsigned speaker = 0; speaker < 2; ++speaker) {
            for (unsigned ni = 0; ni < 8; ++ni) {
                static wurli::Voice vff, vpp;
                static opxy::i32 sff[207 * opxy::block_frames], spp[207 * opxy::block_frames];
                const double hz = 440.0 * std::pow(2.0, ((double)notes[ni] - 69.0) / 12.0);
                fill_params(params, VEL_AUTO, 0.0, 0.5111, (double)speaker);
                run(vff, params, pitch_for_hz(hz), 207, sff, nullptr, 127);
                run(vpp, params, pitch_for_hz(hz), 207, spp, nullptr, 20);
                bool bounded = true;
                double eff = 0.0, epp = 0.0, peak = 0.0;
                const unsigned n = 207 * opxy::block_frames;
                for (unsigned i = 0; i < n; ++i) {
                    bounded = bounded && sff[i] >= -PEAK_DECLARED && sff[i] <= PEAK_DECLARED
                                      && spp[i] >= -PEAK_DECLARED && spp[i] <= PEAK_DECLARED;
                    eff += (double)sff[i] * sff[i];
                    epp += (double)spp[i] * spp[i];
                    const double a = std::fabs((double)sff[i]);
                    if (a > peak) peak = a;
                }
                std::printf("     MIDI %u %s: ff peak %.4f x PEAK_DECLARED",
                            notes[ni], speaker ? "speaker" : "dry", peak / PEAK_DECLARED);
                if (eff > 0.0 && epp > 0.0)
                    std::printf(", ff/pp-20 %.2f dB\n", 10.0 * std::log10(eff / epp));
                else
                    std::printf(", silent strike\n");
                check(bounded, "interpolated reed and knot outputs obey the half-scale ceiling");
                check(eff > epp && epp > 0.0,
                      "interpolated reed and knot outputs retain strike dynamics");
            }
        }
    }

    // 14. A glide within each block versus the same pitch words held one
    // whole block at a time. Both paths give every entry of the bend buffer
    // the same total duration, so every mode must end at the same phase.
    {
        const unsigned n = opxy::block_frames, hold = n / 4;
        const opxy::u32 lo = pitch_for_hz(220.0), hi = pitch_for_hz(440.0);
        opxy::u32 bend[n], flat[n];
        for (unsigned i = 0; i < n; ++i)
            bend[i] = i < hold ? lo : lo + (hi - lo) * (i - hold + 1) / (n - hold);
        fill_params(params, VEL_AUTO, 0.0, 0.0, 0.0);
        wurli::Voice gliding{};
        run(gliding, params, lo, 1, nullptr, nullptr);
        wurli::Voice held = gliding;
        opxy::i32 a[n], b[n];
        bool prefix_matches = true, bend_audible = false;
        for (unsigned block = 0; block < n; ++block) {
            for (unsigned i = 0; i < n; ++i) flat[i] = bend[block];
            wurli::render(gliding, shared_storage(), 1, a, params, bend);
            wurli::render(held, shared_storage(), 1, b, params, flat);
            if (block == 0) {
                for (unsigned i = 0; i < hold; ++i) prefix_matches &= a[i] == b[i];
                for (unsigned i = hold; i < n; ++i) bend_audible |= a[i] != b[i];
            }
        }
        check(prefix_matches && bend_audible, "bend changes audio inside its first block");
        bool same_phase = true;
        const auto& reed = wurli::tabs::NOTE_DATA[57 - 33];
        for (unsigned k = 0; k < 5; ++k) {
            opxy::u32 phase = n * reference_increment(lo, reed, k);
            for (auto word : bend) phase += n * reference_increment(word, reed, k);
            same_phase &= gliding.mode_phase[k] == phase && held.mode_phase[k] == phase;
        }
        check(same_phase && gliding.midi == 57 && held.midi == 57,
              "all five modes follow the pitch words without replacing the struck A3 reed");
    }

    // 15. Isolate post-pickup calibration: strike RMS also depends on the
    // hammer and reed. At raw 64 the weights of knots 7 and 8 are 119:8.
    {
        const opxy::i32* gain = wurli::tabs::NOTE_DATA[48 - 33].out_scale_v;
        const opxy::u32 p48 = pitch_for_hz(130.81278265);
        wurli::Voice voice{};
        fill_params(params, VEL_AUTO, 0.0, 0.0, 0.0);
        run(voice, params, p48, 1, nullptr, nullptr, 7);
        check(voice.out_gain_q31 == gain[0], "strike below 1/16 uses the first calibrated gain");
        run(voice, params, p48, 1, nullptr, nullptr, 64);
        check(voice.out_gain_q31 == (119LL * gain[7] + 8LL * gain[8] + 63) / 127,
              "middle strike interpolates on the generator's velocity grid");
        run(voice, params, p48, 1, nullptr, nullptr, 127);
        check(voice.out_gain_q31 == gain[15], "full strike uses the last calibrated gain exactly");
    }

    // 16. The smallest nonzero pitch has a period of 2^32 samples. Also
    // exercise a pending note whose first pitched sample is inside the block.
    {
        const unsigned n = opxy::block_frames;
        opxy::u32 pitch[n];
        opxy::i32 out[n];
        fill_params(params, VEL_AUTO, 0.0, 0.0, 0.0);
        const unsigned leads[] = {0u, 11u};
        for (unsigned lead : leads) {
            wurli::Voice voice{};
            wurli::initialize(voice, shared_storage(), 1);
            wurli::start(voice, shared_storage(), 1);
            for (unsigned i = 0; i < n; ++i) {
                pitch[i] = i < lead ? 0u : 1u;
                out[i] = -1;
            }
            wurli::render(voice, shared_storage(), 1, out, params, pitch);
            bool quiet_prefix = true;
            for (unsigned i = 0; i < lead; ++i) quiet_prefix &= out[i] == 0;
            check(quiet_prefix && voice.midi == 33 && voice.onset_len_v == 0x80000000u
                  && voice.onset_phase == n - lead,
                  "tiny-pitch onset starts at the first pitched sample and advances one phase bit");
        }
    }

    // 17. The knob at Auto plays the incoming strike; a fixed choice
    // overrides it, with or without a hook call. Note 60, dry.
    {
        static wurli::Voice voice;
        static opxy::i32 sa[16 * opxy::block_frames], sb[16 * opxy::block_frames];
        const opxy::u32 p60 = pitch_for_hz(261.6255653);
        fill_params(params, VEL_AUTO, 0.0, 0.0, 0.0);
        run(voice, params, p60, 16, sa, nullptr, 20);
        params[0] = velocity_word(20);
        run(voice, params, p60, 16, sb, nullptr, 127);
        check(same_samples(sa, sb, 16), "fixed velocity 20 overrides a hard incoming strike");
        run(voice, params, p60, 16, sb, nullptr, 128);
        check(same_samples(sa, sb, 16), "fixed velocity 20 plays the same without a hook call");
        fill_params(params, VEL_AUTO, 0.0, 0.0, 0.0);
        run(voice, params, p60, 16, sa, nullptr, 127);
        params[0] = velocity_word(127);
        run(voice, params, p60, 16, sb, nullptr, 20);
        check(same_samples(sa, sb, 16), "fixed velocity 127 overrides a soft incoming strike");
    }

    // 18. Every fixed choice 1..127 is reachable and renders exactly the
    // strike its number names: fixed k under a conflicting hook must equal
    // Auto on an incoming k, and adjacent choices strike differently. The
    // reference strikes also serve the bin checks in 19.
    {
        static wurli::Voice voice;
        static opxy::i32 probe[16 * opxy::block_frames];
        const opxy::u32 p60 = pitch_for_hz(261.6255653);
        fill_params(params, VEL_AUTO, 0.0, 0.0, 0.0);
        for (unsigned k = 1; k <= 127; ++k)
            run(voice, params, p60, 16, ref_strike[k], nullptr, k);
        bool reachable = true, distinct = true;
        for (unsigned k = 1; k <= 127; ++k) {
            params[0] = velocity_word(k);
            run(voice, params, p60, 16, probe, nullptr, 127);
            reachable = reachable && same_samples(probe, ref_strike[k], 16);
            if (k > 1) distinct = distinct && !same_samples(ref_strike[k], ref_strike[k - 1], 16);
        }
        check(reachable, "every fixed velocity 1..127 renders exactly its named strike");
        check(distinct, "adjacent fixed velocities strike differently");
    }

    // 19. Knob words quantize on the native 128-choice bins: the knob reads
    // word >> 24, so choice c owns every word in [c << 24, (c + 1) << 24).
    // The extremes are raw words 0 (Auto's bottom edge) and full scale
    // (127's top edge); a negative word clamps down to Auto.
    {
        static wurli::Voice voice;
        static opxy::i32 probe[16 * opxy::block_frames];
        static opxy::i32 auto_ref[16 * opxy::block_frames];
        const opxy::u32 p60 = pitch_for_hz(261.6255653);
        fill_params(params, VEL_AUTO, 0.0, 0.0, 0.0);
        run(voice, params, p60, 16, auto_ref, nullptr, 20);
        bool binned = true;
        for (unsigned k = 0; k < 128 && binned; ++k) {
            const opxy::i32* reference = k == 0 ? auto_ref : ref_strike[k];
            const unsigned hook = k == 0 ? 20u : 127u;
            for (unsigned edge = 0; edge < 2 && binned; ++edge) {
                params[0] = velocity_bin_edge(k, edge != 0);
                run(voice, params, p60, 16, probe, nullptr, hook);
                binned = same_samples(probe, reference, 16);
            }
        }
        params[0] = (opxy::i32)0x80000000;
        run(voice, params, p60, 16, probe, nullptr, 20);
        binned = binned && same_samples(probe, auto_ref, 16);
        check(binned, "knob words quantize on the 128-choice bins (0, full scale, negative)");
    }

    // 20. The knob latches once per strike: moving it under a held note —
    // to another fixed choice, to Auto, to a raw edge word — changes
    // nothing until the next strike.
    {
        static wurli::Voice moved, held;
        static opxy::i32 smoved[64 * opxy::block_frames], sheld[64 * opxy::block_frames];
        const opxy::u32 p60 = pitch_for_hz(261.6255653);
        fill_params(params, 90, 0.0, 0.0, 0.0);
        wurli::initialize(moved, shared_storage(), 1);
        wurli::note(moved, shared_storage(), 40);
        wurli::start(moved, shared_storage(), 1);
        wurli::initialize(held, shared_storage(), 1);
        wurli::note(held, shared_storage(), 40);
        wurli::start(held, shared_storage(), 1);
        render_into(moved, params, p60, 0, 16, smoved);
        render_into(held, params, p60, 0, 64, sheld);
        params[0] = velocity_word(30);
        render_into(moved, params, p60, 16, 16, smoved);
        params[0] = velocity_word(VEL_AUTO);
        render_into(moved, params, p60, 32, 16, smoved);
        params[0] = 0;
        render_into(moved, params, p60, 48, 8, smoved);
        params[0] = 0x7fffffff;
        render_into(moved, params, p60, 56, 8, smoved);
        bool held_steady = true;
        for (unsigned i = 16 * opxy::block_frames; i < 64 * opxy::block_frames; ++i)
            held_steady = held_steady && smoved[i] == sheld[i];
        check(held_steady, "a held note ignores every knob move until its next strike");
    }

    // 21. The next strike adopts the knob: a different fixed choice, then a
    // switch back to Auto, which follows the incoming velocity again.
    {
        static wurli::Voice chain, fresh;
        static opxy::i32 schain[96 * opxy::block_frames], sfresh[32 * opxy::block_frames];
        const opxy::u32 p60 = pitch_for_hz(261.6255653);
        fill_params(params, 100, 0.0, 0.0, 0.0);
        wurli::initialize(chain, shared_storage(), 1);
        wurli::note(chain, shared_storage(), 5);
        wurli::start(chain, shared_storage(), 1);
        render_into(chain, params, p60, 0, 32, schain);   // strike at fixed 100
        params[0] = velocity_word(30);
        wurli::note(chain, shared_storage(), 5);          // the adapter's ordering: hook, then start
        wurli::start(chain, shared_storage(), 1);
        render_into(chain, params, p60, 32, 32, schain);  // the new strike adopts 30
        fill_params(params, 30, 0.0, 0.0, 0.0);
        run(fresh, params, p60, 32, sfresh, nullptr, 5);
        bool adopted = same_samples(schain + 32 * opxy::block_frames, sfresh, 32);
        bool changed = !same_samples(schain, schain + 32 * opxy::block_frames, 32);
        check(changed, "a knob move between strikes really re-strikes");
        check(adopted, "the next strike adopts the new fixed choice");
        params[0] = velocity_word(VEL_AUTO);
        wurli::note(chain, shared_storage(), 20);
        wurli::start(chain, shared_storage(), 1);
        render_into(chain, params, p60, 64, 32, schain);  // back to Auto: follows the hook again
        fill_params(params, VEL_AUTO, 0.0, 0.0, 0.0);
        run(fresh, params, p60, 32, sfresh, nullptr, 20);
        check(adopted && same_samples(schain + 64 * opxy::block_frames, sfresh, 32),
              "switching back to Auto follows the incoming velocity again");
    }

    // 22. Large per-sample retune of a sounding bass reed, after its attack.
    held_c2_pitch_step();

    // 23. Dry is a mix setting, not a bypass that freezes the speaker poles.
    {
        const unsigned n = opxy::block_frames, held = 21, after = 4;
        const opxy::u32 c2 = pitch_for_hz(65.406391325);
        opxy::i32 switched[(held + after) * n], wet[(held + after) * n];
        wurli::Voice a{}, b{};
        fill_params(params, VEL_AUTO, 0.4, 0.5111, 1.0);
        run(a, params, c2, held + after, wet, nullptr);
        for (unsigned warm : {0u, 3u}) {
            run(b, params, c2, warm, switched, nullptr);
            params[3] = 0;
            render_into(b, params, c2, warm, held - warm, switched);
            params[3] = 0x7fffffff;
            render_into(b, params, c2, held, after, switched);
            check(!same_samples(switched, wet, held)
                  && same_samples(switched + held * n, wet + held * n, after),
                  warm ? "wet-dry-wet resumes without stale speaker history"
                       : "dry-to-wet matches continuously wet from the first wet sample");
        }
    }

    // 24. Straddle both whole-unit boundaries in the pickup/speaker product.
    {
        const long long unit = 1LL << 31;
        bool exact = true;
        for (long long edge : {-unit, unit})
            for (int offset : {-1, 0, 1})
                for (int gain : {-0x7fffffff - 1, 1, 0x40000001, 0x7fffffff})
                    exact &= wurli::scaled_delta(edge + offset, gain) == product(edge + offset, gain);
        check(exact, "filter differences preserve wide rounding across both Q31 boundaries");
    }

    // 25. The original 1..10 Hz mapping, including adjacent Rate words
    // on opposite sides of a rounding threshold and a pause at zero Depth.
    {
        wurli::Voice v{};
        wurli::initialize(v, shared_storage(), 1);
        wurli::start(v, shared_storage(), 1);
        opxy::u32 phase = 0;
        bool exact = true;
        for (int rate : {0, 2330, 2331, 0x40000000, 1908873128, 1908873129, 0x7fffffff}) {
            fill_params(params, VEL_AUTO, 1.0, 0.0, 0.0);
            params[2] = rate;
            const double hz = 1.0 + 9.0 * (rate / 2147483648.0);
            for (int depth : {1, 0, 1}) {
                params[1] = depth ? 0x7fffffff : 0;
                opxy::i32 block[opxy::block_frames];
                render_into(v, params, pitch_for_hz(440.0), 0, 1, block);
                if (depth)
                    phase += opxy::block_frames * (opxy::u32)(hz * 4294967296.0 / 44100.0 + 0.5);
                exact &= v.trem_phase == phase;
            }
        }
        check(exact, "tremolo preserves phase through Rate changes and zero Depth");
    }

    // 26. A 41-sample delay puts the end of the treble ramp just after a
    // block boundary and the end of the noise burst just before another.
    {
        const unsigned n = opxy::block_frames, blocks = 32, lead = 41;
        const opxy::u32 c7 = pitch_for_hz(2093.0045), c0 = pitch_for_hz(16.351598);
        opxy::i32 direct[blocks * n], delayed[(blocks + 1) * n];
        opxy::u32 pitch[n];
        wurli::Voice a{}, b{};
        fill_params(params, VEL_AUTO, 0.0, 0.0, 0.5);
        run(a, params, c7, blocks, direct, nullptr, 64);
        run(b, params, c7, 0, nullptr, nullptr, 64);
        for (unsigned i = 0; i < n; ++i) pitch[i] = i < lead ? 0u : c7;
        wurli::render(b, shared_storage(), 1, delayed, params, pitch);
        render_into(b, params, c7, 1, blocks, delayed);
        bool tail = a.mode_env[0] > 0;
        for (unsigned k = 1; k < 5; ++k) tail &= a.mode_env[k] == 0;
        check(tail && same_samples(direct, delayed + lead, blocks),
              "attack and sustain match across blocks through exact-zero upper envelopes");

        // C0 uses the lowest reed with a capped hammer dwell: all five
        // modes sound again. Apply unsigned extremes only after the strike.
        wurli::note(a, shared_storage(), 127);
        wurli::start(a, shared_storage(), 1);
        render_into(a, params, c0, 0, 1, direct);
        run(b, params, c0, 2, delayed, nullptr);
        check(same_samples(direct, delayed, 1), "retrigger after mode decay matches a fresh strike");
        const auto& reed = wurli::tabs::NOTE_DATA[0];
        const opxy::u32 words[] = {0x80000000u, 0x7fffffffu, 0x80000001u,
                                   0xfedcba98u, 0xffffffffu, 0u, 0xc0000001u};
        for (unsigned i = 0; i < n; ++i) pitch[i] = words[i % 7];
        wurli::render(a, shared_storage(), 1, direct + n, params, pitch);
        bool exact = true;
        for (unsigned k = 0; k < 5; ++k) {
            opxy::u32 phase = n * reference_increment(c0, reed, k);
            for (auto word : pitch) phase += reference_increment(word, reed, k);
            exact &= a.mode_env[k] > 0 && a.mode_phase[k] == phase;
        }
        check(exact && !same_samples(direct + n, delayed + n, 1),
              "unsigned bends change the audio and advance all five live modes exactly");
    }

    return failures == 0 ? 0 : 1;
}