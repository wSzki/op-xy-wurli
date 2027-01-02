// The machine's own sound checks, compiled for the host and run by
// python sdk.py test --machine <folder>.
#include "../engine.cpp"
#include <algorithm>
#include <cmath>
#include <iterator>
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

// The render vector has eight main words followed by eight Shift words.
// opxy::parameter_slots counts only the main bank.
enum Control : unsigned {
    Bark = 4, Bell, Noise, Decay, Sensitivity = 8, Hammer, Attack, Balance,
    Age, Stretch, Drag, Pickup, ControlCount
};
using Params = opxy::i32[ControlCount];

void fill_params(Params& p, unsigned velocity_choice,
                 double depth, double rate, double speaker) {
    p[0] = velocity_word(velocity_choice);
    p[1] = q31_of(depth);
    p[2] = q31_of(rate);
    p[3] = q31_of(speaker);
    for (unsigned i = Bark; i < Decay; ++i) p[i] = 0;
    p[Decay] = 0x7fff0000;  // Native Q15 maximum, expanded to a render word.
    for (unsigned i = Sensitivity; i < ControlCount; ++i) p[i] = 0x40000000;
    p[Age] = 0;
}

wurli::Shared& shared_storage() {
    static wurli::Shared shared;
    return shared;
}

// Renders n blocks; returns the accumulated |max| per block in peaks (if
// given). velocity < 128 calls the note hook before start (the adapter's
// ordering); 128 means "no hook call" — the engine's ff default must then
// match an explicit note(127).
void run(wurli::Voice& voice, const Params& params, opxy::u32 pitch_hz_pitch,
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
void render_into(wurli::Voice& voice, const Params& params, opxy::u32 pitch_hz_pitch,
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
        Params params;
        fill_params(params, VEL_AUTO, 0.0, 0.0, 0.0);
        params[0] = 0;  // Keep the original raw Auto word.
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

double energy(const opxy::i32* sig, unsigned begin, unsigned end) {
    double sum = 0.0;
    for (unsigned i = begin; i < end; ++i) sum += (double)sig[i] * sig[i];
    return sum;
}

void held_controls() {
    const unsigned blocks = 345, move = 64;
    const opxy::u32 pitch = pitch_for_hz(261.6255653);
    static opxy::i32 dry[blocks * opxy::block_frames], moved[blocks * opxy::block_frames];
    wurli::Voice voice{};
    Params p;
    fill_params(p, VEL_AUTO, 0.0, 0.0, 0.0);
    run(voice, p, pitch, blocks, dry, nullptr, 90);
    p[Decay] = 0x7fffffff;
    run(voice, p, pitch, blocks, moved, nullptr, 90);
    check(same_samples(dry, moved, blocks),
          "native and full Q31 Decay at 100 sound identical from attack through sustain");

    // Both endpoints must use the original reed decay, not just agree with each other.
    long long env = voice.mode_env[0];
    const auto& reed = wurli::tabs::NOTE_DATA[60 - 33];
    for (unsigned i = 0; i < opxy::block_frames; i += 2) {
        env = product(env, reed.decay2[0]);
        env -= product(voice.drag_k_q31 * 2LL, product(env, env));
    }
    render_into(voice, p, pitch, 0, 1, moved);
    check(env > 0 && voice.mode_env[0] == env, "Decay 100 adds no damping to the natural reed");

    // Wait until well past the attack. Continue the SAME note after each turn.
    run(voice, p, pitch, move, moved, nullptr, 90);
    p[Bark] = q31_of(1.0);
    render_into(voice, p, pitch, move, blocks - move, moved);
    p[Bark] = 0;
    double before = 0.0, after = 0.0;
    check(harmonic_ratio(dry, 261.9, 6615, 13230, &before)
          && harmonic_ratio(moved, 261.9, 6615, 13230, &after)
          && after > before, "Bark adds harmonics to a held C4");

    double early = energy(dry, 4410, 6615), late = energy(dry, 17640, 22050);
    bool shorter = true;
    for (int setting : {0x40000000, 0}) {
        p[Decay] = 0x7fff0000;
        run(voice, p, pitch, move, moved, nullptr, 90);
        p[Decay] = setting;
        render_into(voice, p, pitch, move, blocks - move, moved);
        const double next_early = energy(moved, 4410, 6615), next_late = energy(moved, 17640, 22050);
        shorter &= next_late > 0.0 && next_late * early < next_early * late;
        early = next_early;
        late = next_late;
    }
    check(shorter, "lowering Decay from 100 to 50 to 0 shortens a held C4");
}

void strike_controls() {
    const unsigned blocks = 64;
    static opxy::i32 original[blocks * opxy::block_frames], changed[blocks * opxy::block_frames];
    static opxy::i32 played[blocks * opxy::block_frames];
    const struct { Control slot; const char* name; } controls[] = {
        {Bell, "Bell"}, {Noise, "Noise"}, {Sensitivity, "Sensitivity"},
        {Balance, "Balance"}, {Age, "Age"}, {Drag, "Drag"}, {Pickup, "Pickup"}
    };
    Params p;
    fill_params(p, VEL_AUTO, 0.0, 0.0, 0.0);
    wurli::Voice ref{}, chain{};
    for (const auto& control : controls) {
        bool audible = false, latched = true, reset = true;
        const auto initial = p[control.slot];
        for (double hz : {261.6255653, 440.0}) {
            const auto pitch = pitch_for_hz(hz);
            run(ref, p, pitch, blocks, original, nullptr, 80);
            run(chain, p, 0, 1, nullptr, nullptr, 80);  // pending, no pitch yet
            p[control.slot] = q31_of(1.0);
            run(ref, p, pitch, blocks, changed, nullptr, 80);
            audible |= !same_samples(original, changed, blocks);
            render_into(chain, p, pitch, 0, 1, played);
            p[control.slot] = initial;  // move during the ramp and noise burst
            render_into(chain, p, pitch, 1, blocks - 1, played);
            latched &= same_samples(changed, played, blocks);
            wurli::note(chain, shared_storage(), 80);
            wurli::start(chain, shared_storage(), 1);
            render_into(chain, p, pitch, 0, blocks, played);
            reset &= same_samples(original, played, blocks);
        }
        std::printf("     %s: ", control.name);
        check(audible && latched && reset, "changes sound at first pitch, holds until restrike");
    }
}

void control_response() {
    const unsigned blocks = 207;
    static opxy::i32 sig[blocks * opxy::block_frames], fixed[blocks * opxy::block_frames];
    Params p;
    wurli::Voice v{};
    const auto play = [&](Control slot, double setting, double hz, unsigned velocity) {
        fill_params(p, VEL_AUTO, 0.0, 0.0, 0.0);
        p[slot] = q31_of(setting);
        run(v, p, pitch_for_hz(hz), blocks, sig, nullptr, velocity);
    };
    // C4's first inharmonic partial rings near 1.64 kHz, clear of H6 and H7.
    // Normalize to the fundamental to reject simple changes in gain.
    const auto partial = [&]() {
        return tone_power(sig, 882, 5292, 1641.0) / tone_power(sig, 882, 5292, 261.9);
    };
    const double c4 = 261.6255653;
    play(Bell, 0.0, c4, 80);
    const double natural = partial();
    play(Bell, 1.0, c4, 80);
    check(natural > 0.0 && partial() > natural, "Bell lifts the first upper mode relative to C4");

    // The first millisecond of a bass strike is dominated by the noise burst.
    play(Noise, 0.0, 55.0, 127);
    const double burst = energy(sig, 0, 44);
    play(Noise, 1.0, 55.0, 127);
    check(burst > 0.0 && energy(sig, 0, 44) > burst, "Noise strengthens the attack burst");

    double sensitivity[3], balance[3], drag[3], pickup[3];
    bool fixed_unchanged = true, sounding = true;
    for (unsigned i = 0; i < 3; ++i) {
        const double setting = i * 0.5;
        play(Sensitivity, setting, c4, 64);
        sensitivity[i] = energy(sig, 4410, 13230);
        p[0] = velocity_word(64);
        run(v, p, pitch_for_hz(c4), blocks, i ? sig : fixed, nullptr, 110);
        if (i) fixed_unchanged &= same_samples(fixed, sig, blocks);
        play(Balance, setting, 130.8127827, 80);
        const double bass = energy(sig, 4410, 13230);
        play(Balance, setting, 1046.5022, 80);
        balance[i] = energy(sig, 4410, 13230) / bass;
        play(Drag, setting, 1046.5022, 127);
        drag[i] = energy(sig, 11025, 13230) / energy(sig, 2205, 4410);
        play(Pickup, setting, c4, 80);
        sounding &= harmonic_ratio(sig, 261.9, 4410, 13230, &pickup[i]);
    }
    check(0.0 < sensitivity[0] && sensitivity[0] < sensitivity[1] && sensitivity[1] < sensitivity[2],
          "higher Sensitivity makes a middle Auto strike louder");
    check(fixed_unchanged, "Sensitivity has no effect on fixed velocity");
    check(balance[0] < balance[1] && balance[1] < balance[2], "Balance tilts from bass to treble");
    check(drag[0] > drag[1] && drag[1] > drag[2], "more Drag damps a hard treble strike faster");
    check(sounding && pickup[0] < pickup[1] && pickup[1] < pickup[2],
          "a closer Pickup increases harmonic richness");
}

// Hammer, Attack and Stretch keep their old Shift slot indices but are
// retired: every input word must produce the same raw PCM as 50. Cover exact
// and off-grid starts, Auto at noncenter Sensitivity, fixed strikes, legacy
// simultaneous values and the raw zero words of absent Shift slots.
void retired_controls() {
    const unsigned blocks = 64;
    static opxy::i32 base[blocks * opxy::block_frames];
    static opxy::i32 probe[blocks * opxy::block_frames];
    const unsigned retired[3] = {Hammer, Attack, Stretch};
    const opxy::u32 exact = wurli::tabs::PITCH[36];  // A4, MIDI 69
    const opxy::u32 off_grid = exact + 1;
    const struct {
        const char* name;
        opxy::u32 pitch;
        unsigned hook;
        unsigned choice;
        opxy::i32 sensitivity;
    } cases[] = {
        {"exact-grid Auto", exact, 80, 0, 0x40000000},
        {"off-grid Auto", off_grid, 80, 0, 0x40000000},
        {"exact-grid Auto Sens 0", exact, 80, 0, 0},
        {"exact-grid Auto Sens 100", exact, 80, 0, 0x7fffffff},
        {"off-grid Auto Sens 0", off_grid, 80, 0, 0},
        {"off-grid Auto Sens 100", off_grid, 80, 0, 0x7fffffff},
        {"exact-grid fixed 20", exact, 127, 20, 0x40000000},
        {"off-grid fixed 20 Sens 100", off_grid, 127, 20, 0x7fffffff},
        {"exact-grid fixed 127 Sens 0", exact, 1, 127, 0},
        {"off-grid fixed 64", off_grid, 1, 64, 0x40000000},
    };
    const opxy::i32 words[] = {
        0, 1, 0x1fffffff, 0x3fffffff, 0x7fffffff, 0x12345678, -0x7fffffff - 1
    };
    const opxy::i32 simultaneous[][3] = {
        {0, 0, 0},                                          // absent slots
        {0x7fffffff, 0, 0x7fffffff},
        {0x20000000, 0x60000000, 0x00000001},
        {0x12345678, 0x7fffffff, -0x7fffffff - 1},
    };
    for (const auto& c : cases) {
        Params p;
        fill_params(p, c.choice, 0.0, 0.0, 0.0);
        p[Sensitivity] = c.sensitivity;
        wurli::Voice v{};
        run(v, p, c.pitch, blocks, base, nullptr, c.hook);
        bool nonzero = false;
        for (unsigned i = 0; i < blocks * opxy::block_frames; ++i)
            nonzero |= base[i] != 0;
        bool singles = true;
        for (unsigned slot : retired) {
            for (opxy::i32 word : words) {
                p[slot] = word;
                run(v, p, c.pitch, blocks, probe, nullptr, c.hook);
                singles &= same_samples(base, probe, blocks);
            }
            p[slot] = 0x40000000;
        }
        bool together = true;
        for (const auto& row : simultaneous) {
            for (unsigned i = 0; i < 3; ++i) p[retired[i]] = row[i];
            run(v, p, c.pitch, blocks, probe, nullptr, c.hook);
            together &= same_samples(base, probe, blocks);
        }
        for (unsigned slot : retired) p[slot] = 0x40000000;
        std::printf("     %s: ", c.name);
        check(nonzero && singles, "retired single values match 50 raw PCM");
        check(nonzero && together, "legacy simultaneous and zero slots match 50 raw PCM");

        // A held note must ignore automation of the retired controls too.
        wurli::Voice chain{};
        wurli::initialize(chain, shared_storage(), 1);
        wurli::note(chain, shared_storage(), c.hook < 128u ? c.hook : 127u);
        wurli::start(chain, shared_storage(), 1);
        render_into(chain, p, c.pitch, 0, blocks / 2, probe);
        for (unsigned i = 0; i < 3; ++i) p[retired[i]] = simultaneous[3][i];
        render_into(chain, p, c.pitch, blocks / 2, blocks / 2, probe);
        check(nonzero && same_samples(base, probe, blocks),
              "held note ignores retired-control automation");
    }
}

// Time many cycles after the burst on a medium strike, where there is one
// rising zero crossing per period. The ratio cancels the reed's base tuning.
double period(const opxy::i32* sig) {
    double first = 0.0, last = 0.0;
    unsigned count = 0;
    for (unsigned i = 2205; i < 13230; ++i) {
        if (sig[i - 1] >= 0 || sig[i] < 0) continue;
        last = i - sig[i] / ((double)sig[i] - sig[i - 1]);
        if (!count++) first = last;
    }
    return count > 1 ? (last - first) / (count - 1) : 0.0;
}

void aged_tuning() {
    const unsigned blocks = 207;
    static opxy::i32 a[blocks * opxy::block_frames], b[blocks * opxy::block_frames];
    Params p;
    wurli::Voice v{}, repeat{};
    bool stable = true;
    double low = 2.0, high = 0.0;
    for (double hz : {261.6255653, 329.6275569, 391.995436, 440.0}) {
        fill_params(p, VEL_AUTO, 0.0, 0.0, 0.0);
        run(v, p, pitch_for_hz(hz), blocks, a, nullptr, 64);
        const double original = period(a);
        p[Age] = q31_of(1.0);
        run(v, p, pitch_for_hz(hz), blocks, a, nullptr, 64);
        run(repeat, p, pitch_for_hz(hz), blocks, b, nullptr, 64);
        const double aged = period(a);
        stable &= same_samples(a, b, blocks) && original > 0.0 && aged > 0.0;
        if (aged > 0.0) {
            low = std::min(low, original / aged);
            high = std::max(high, original / aged);
        }
    }
    check(stable && high - low > 0.0001, "Age changes tuning by key and repeats exactly");
}

void control_extremes() {
    Params p;
    wurli::Voice v{};
    double peaks[64];
    bool bounded = true;
    for (double speaker : {0.0, 1.0}) {
        for (unsigned setting = 0; setting < 4; ++setting) {
            fill_params(p, VEL_AUTO, 0.0, 0.0, speaker);
            std::fill(p + Bark, p + ControlCount, setting ? q31_of(1.0) : 0);
            if (setting >= 2) {
                // Maximum drive with minimum damping and both tilts.
                p[Drag] = 0;
                if (setting == 2) p[Balance] = 0;
            }
            for (unsigned midi = 33; midi <= 96; ++midi) {
                const double hz = 440.0 * std::pow(2.0, (midi - 69.0) / 12.0);
                run(v, p, pitch_for_hz(hz), 64, nullptr, peaks);
                const double peak = *std::max_element(peaks, peaks + 64);
                bounded &= peak > 0.0 && peak <= PEAK_DECLARED;
            }
        }
    }
    check(bounded, "all 64 keys sound within the declared peak at control extremes, dry and wet");
}

// Compare public callback output, not cache counters or private fields.
constexpr unsigned probe_blocks = 16;
using Probe = opxy::i32[probe_blocks * opxy::block_frames];

void probe_note(wurli::Voice& voice, wurli::Shared& shared, opxy::u32 owner,
                const Params& params, unsigned velocity, opxy::u32 pitch,
                Probe& out, bool restart = false) {
    if (!restart) wurli::initialize(voice, shared, owner);
    wurli::note(voice, shared, velocity);
    wurli::start(voice, shared, owner);
    opxy::u32 words[opxy::block_frames] = {};
    for (unsigned b = 0; b < probe_blocks; ++b) {
        // A restart waits one block and 17 samples for its first pitch.
        for (unsigned i = 0; i < opxy::block_frames; ++i)
            words[i] = restart && (b == 0 || (b == 1 && i < 17)) ? 0 : pitch;
        wurli::render(voice, shared, owner, out + b * opxy::block_frames, params, words);
    }
}

void stale_voice_and_restart() {
    Params history, target;
    fill_params(history, VEL_AUTO, 0.7, 0.51, 0.6);
    history[Bark] = history[Bell] = history[Noise] = q31_of(0.8);
    history[Age] = history[Pickup] = q31_of(0.9);
    fill_params(target, VEL_AUTO, 0.6, 0.51, 0.45);
    target[Sensitivity] = q31_of(0.35);
    const auto pitch = pitch_for_hz(329.6275569) + 5u;
    wurli::Voice a{}, b{}, clean{};
    wurli::Shared shared{}, fresh{};
    Probe left, right, reference;
    probe_note(a, shared, 1, history, 35, pitch_for_hz(130.81), left);
    probe_note(b, fresh, 2, target, 111, pitch_for_hz(1046.50), right);
    // Equal histories for the free-running LFO, unequal for the signal path.
    probe_note(a, shared, 1, target, 91, pitch, left, true);
    probe_note(b, fresh, 2, target, 91, pitch, right, true);
    wurli::initialize(clean, fresh, 3);
    probe_note(clean, fresh, 3, target, 91, pitch, reference, true);
    check(same_samples(left, right, probe_blocks) && !same_samples(left, reference, probe_blocks),
          "delayed same-owner restart retains only tremolo phase across histories");
    probe_note(a, shared, 1, target, 91, pitch, left);
    wurli::Voice cold{};
    wurli::Shared empty{};
    probe_note(cold, empty, 1, target, 91, pitch, reference);
    check(same_samples(left, reference, probe_blocks),
          "initialize resets dirty voice state even on a repeated strike");
}

void strike_result_reuse() {
    wurli::Shared hot{};
    wurli::Voice tracks[2] = {};
    Probe actual, expected;
    unsigned turn = 0;
    auto matches = [&](opxy::u32 pitch, unsigned velocity, double sensitivity, double age) {
        Params p;
        fill_params(p, VEL_AUTO, 0.0, 0.0, 0.0);
        p[Sensitivity] = q31_of(sensitivity);
        p[Age] = q31_of(age);
        p[Bell] = p[Noise] = q31_of(1.0 - age);
        const unsigned track = turn++ % 2;
        probe_note(tracks[track], hot, track + 1, p, velocity, pitch, actual);
        wurli::Voice cold{};
        wurli::Shared empty{};
        probe_note(cold, empty, track + 1, p, velocity, pitch, expected);
        return std::any_of(std::begin(expected), std::end(expected), [](opxy::i32 v) { return v != 0; })
            && same_samples(actual, expected, probe_blocks);
    };
    const auto word = wurli::tabs::PITCH[60 - 33];
    check(matches(word, 32, 0.0, 0) && matches(word, 32, 0.73, 0)
              && matches(word, 91, 0.73, 0) && matches(word, 32, 0.0, 0.8),
          "shared strikes distinguish touch and apply each track's Age, Bell and Noise");
    check(matches(word + 1, 73, 0.66, 0) && matches(word - 1, 73, 0.66, 0)
              && matches(word + 1, 73, 0.66, 0.6) && matches(word + 2, 73, 0.66, 0),
          "one-word pitch changes near table entries match cold strikes");
    bool ok = true;
    for (unsigned k = 0; k < 32; ++k)
        ok &= matches(wurli::tabs::PITCH[k] + 1, 31 + k, 0.27, 0.1);
    check(ok && matches(word + 1, 73, 0.66, 0),
          "replaying a strike after 32 other keys matches a cold start");
}

void attack_continuation() {
    // Compare the complete note, including changes after the first block,
    // with a cold render. The variants share the same first sounding pitch.
    auto play = [](wurli::Shared& shared, unsigned lead, bool bend, unsigned velocity,
                   double speaker, Probe& out) {
        wurli::Voice v{};
        wurli::initialize(v, shared, 1);
        wurli::note(v, shared, velocity);
        wurli::start(v, shared, 1);
        Params p;
        fill_params(p, VEL_AUTO, 0.4, 0.51, speaker);
        p[Bark] = q31_of(0.6);
        p[Noise] = q31_of(0.75);
        opxy::u32 pitch[opxy::block_frames];
        for (unsigned b = 0; b < probe_blocks; ++b) {
            if (b == 1) {
                p[wurli::Speaker] = q31_of(0.9);
                p[Bark] = 0;
            }
            for (unsigned i = 0; i < opxy::block_frames; ++i) {
                const bool glide = b > 0 || (bend && i >= 32);
                pitch[i] = b == 0 && i < lead ? 0u
                    : wurli::tabs::PITCH[60 - 33] + (glide ? i * 12000u : 0u);
            }
            wurli::render(v, shared, 1, out + b * opxy::block_frames, p, pitch);
        }
    };
    wurli::Shared warm{};
    Probe actual, expected;
    auto matches = [&](unsigned lead, bool bend, unsigned velocity, double speaker) {
        wurli::Shared cold{};
        play(cold, lead, bend, velocity, speaker, expected);
        play(warm, lead, bend, velocity, speaker, actual);
        return same_samples(actual, expected, probe_blocks);
    };
    check(matches(7, false, 61, 0) && matches(7, false, 61, 0)
              && matches(7, true, 61, 0) && matches(7, true, 61, 0)
              && matches(8, true, 61, 0) && matches(8, true, 99, 0)
              && matches(8, true, 99, 0.7) && matches(7, false, 61, 0),
          "repeated attacks preserve timing, in-block bends, velocity and live speaker history");
}

// The same lookup key can describe different touches, pitches or phases.
// None may inherit another attack's samples or its continuation state.
void attack_collisions() {
    wurli::Shared pool{};
    auto play = [](wurli::Shared& shared, unsigned delta, unsigned velocity, Probe& out) {
        wurli::Voice v{};
        wurli::initialize(v, shared, 1);
        v.trem_phase = 0x20000000u ^ delta ^ velocity;
        wurli::note(v, shared, velocity);
        wurli::start(v, shared, 1);
        Params p;
        fill_params(p, VEL_AUTO, 0.8, 0.3, 0.65);
        render_into(v, p, wurli::tabs::PITCH[36] ^ delta, 0, probe_blocks, out);
    };
    bool exact = true;
    for (unsigned delta : {0u, 1u, 0x100000u, 0u}) {
        for (unsigned velocity : {32u, 127u, 32u}) {
            wurli::Shared fresh{};
            Probe reference, actual;
            play(fresh, delta, velocity, reference);
            play(pool, delta, velocity, actual);
            exact &= same_samples(actual, reference, probe_blocks);
        }
    }
    check(exact, "colliding attack keys retain individual pitch, phase and touch");
}

// Sharing gain must not synchronize voices that start late, change rate,
// pause at zero depth or retrigger while other notes continue to ring.
void independent_tremolo() {
    wurli::Shared together{}, separate[8]{};
    wurli::Voice live[8]{}, solo[8]{};
    bool exact = true;
    for (unsigned b = 0; b < 48; ++b) {
        for (unsigned j = 0; j < 8; ++j) {
            Params p;
            fill_params(p, VEL_AUTO, 0.55, 0.51, b < 17 ? 0 : 0.85);
            if (j == 2 && b >= 4) p[wurli::Rate] = q31_of(0.8);
            if (j == 4 && b == 3) p[wurli::Depth] = q31_of(0.8);
            if (j == 6 && b == 8) p[wurli::Depth] = 0;
            const bool start = !b || (b == 23 && j < 5);
            opxy::u32 pitch[opxy::block_frames];
            for (unsigned i = 0; i < opxy::block_frames; ++i)
                pitch[i] = start && j == 0 && i < 17 ? 0 : wurli::tabs::PITCH[20 + j];
            auto play = [&](wurli::Voice& v, wurli::Shared& shared, opxy::i32* out) {
                if (!b) wurli::initialize(v, shared, j + 1);
                if (start) {
                    wurli::note(v, shared, 22 + j * 15);
                    wurli::start(v, shared, j + 1);
                }
                wurli::render(v, shared, j + 1, out, p, pitch);
            };
            opxy::i32 actual[opxy::block_frames], expected[opxy::block_frames];
            play(live[j], together, actual);
            play(solo[j], separate[j], expected);
            exact &= same_samples(actual, expected, 1);
        }
    }
    check(exact, "interleaved voices retain independent tremolo through locks and restarts");
}

bool same_excitation(const wurli::Voice& a, const wurli::Voice& b) {
    return std::equal(std::begin(a.mode_env), std::end(a.mode_env), b.mode_env)
        && a.noise_env == b.noise_env && a.onset_len_v == b.onset_len_v
        && a.onset_inc_v == b.onset_inc_v && a.onset_w_q31 == b.onset_w_q31;
}

// Each (pitch, velocity, sensitivity) occurs once, so the recent-strike
// cache cannot mask a difference. Compare before the first sample decays.
void strike_grid() {
    wurli::Shared shared{};
    Params p;
    fill_params(p, VEL_AUTO, 0, 0, 0);
    for (unsigned step = 0; step <= 100; ++step) {
        p[Sensitivity] = (opxy::i32)((step * 2147483647LL + 50) / 100);
        const float offset = (p[Sensitivity] - 0x40000000) / 1073741824.0f;
        for (unsigned vel = 1; vel <= 127; ++vel) {
            const auto& t = wurli::tabs::TOUCH[step][vel - 1];
            const float raw = vel / 127.0f;
            // The generated touch curve rounds the correction before adding it.
            const volatile float correction = 0.75f * offset * raw * (1.0f - raw);
            const float v = raw + correction;
            // Centered gain uses the exact MIDI ratio, not its binary32 value.
            const double pos = step == 50 ? (16.0 * vel - 127.0) / 127.0 : 16.0 * v - 1.0;
            for (unsigned i = 0; i < 64; ++i) {
                const auto& nd = wurli::tabs::NOTE_DATA[i];
                const double hz = wurli::tabs::PITCH[i] * (44100.0 / 4294967296.0);
                wurli::Voice ref{}, grid{};
                wurli::excite(ref, nd, hz, v, t.log_curve);
                ref.out_gain_q31 = wurli::strike_gain(nd, pos);
                wurli::note(grid, shared, vel);
                wurli::note_on(grid, shared, wurli::tabs::PITCH[i], p, VEL_AUTO);
                bool exact = same_excitation(ref, grid) && ref.out_gain_q31 == grid.out_gain_q31;
                // At these touches note_on uses precomputed strikes. Exercise
                // the calculated excitation here too, including the ff endpoint.
                if (step == 50 || vel == 127) {
                    wurli::Voice calculated{};
                    wurli::excite(calculated, nd, hz, t.velocity, t.log_curve, i, step, vel);
                    exact &= same_excitation(ref, calculated);
                }
                if (!exact) {
                    std::printf("MIDI %u, Vel Sens %u, velocity %u: ", i + 33, step, vel);
                    check(false, "native strike differs from reference excitation or gain");
                    return;
                }
            }
        }
    }
    check(true, "native excitation and gain match the model at every pitch and touch");

    // One word either side of center leaves binary32 velocity unchanged,
    // but only center uses the exact MIDI ratio. Detune to bypass STRIKES
    // even at full velocity, where interpolation must stop at the last knot.
    // The top reed's gain rises and falls, unlike the flat middle registers.
    constexpr unsigned reed = 96 - 33;
    opxy::i32 mid_gain[3]{};
    bool exact = true;
    for (int delta : {-1, 0, 1}) {
        p[Sensitivity] = 0x40000000 + delta;
        for (unsigned vel : {1u, 64u, 95u, 105u, 126u, 127u}) {
            wurli::Voice voice{};
            wurli::note(voice, shared, vel);
            wurli::note_on(voice, shared, wurli::tabs::PITCH[reed] + 1, p, VEL_AUTO);
            const double pos = delta ? 16.0 * (vel / 127.0f) - 1.0 : (16.0 * vel - 127.0) / 127.0;
            exact &= voice.out_gain_q31 == wurli::strike_gain(wurli::tabs::NOTE_DATA[reed], pos);
            if (vel == 64) mid_gain[delta + 1] = voice.out_gain_q31;
        }
    }
    check(exact, "off-grid gain preserves centered and adjusted touch at velocity boundaries");
    check(mid_gain[0] == mid_gain[2] && mid_gain[0] != mid_gain[1],
          "adjacent sensitivity words use adjusted touch, not the exact centered MIDI ratio");
}

}  // namespace

int main() {
    static Params params;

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

        // Measure excitation before pickup coloration and gain calibration.
        bool increasing = true, bypass = true;
        for (int setting : {0, 0x40000000, 0x7fffffff}) {
            params[Sensitivity] = setting;
            opxy::i32 previous = 0;
            for (unsigned k = 1; k <= 127; ++k) {
                params[0] = velocity_word(VEL_AUTO);
                run(voice, params, p60, 1, nullptr, nullptr, k);
                increasing &= voice.mode_env[0] > previous;
                previous = voice.mode_env[0];
                params[0] = velocity_word(k);
                run(voice, params, p60, 16, probe, nullptr, 128 - k);
                bypass &= same_samples(probe, ref_strike[k], 16);
            }
        }
        check(increasing, "Auto excitation rises for every velocity 1..127 at Sensitivity 0, 50 and 100");
        check(bypass, "all fixed strikes match Auto at Sensitivity 50 regardless of Sensitivity");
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
        check(held_steady, "a held note ignores every Velocity move until its next strike");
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

    held_controls();
    strike_controls();
    control_response();
    retired_controls();
    aged_tuning();
    control_extremes();
    stale_voice_and_restart();
    strike_grid();
    strike_result_reuse();
    attack_continuation();
    attack_collisions();
    independent_tremolo();

    return failures == 0 ? 0 : 1;
}