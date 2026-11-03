// The machine's own sound checks, compiled for the host and run by
// python sdk.py test --machine <folder>.
#include "../engine.cpp"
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

void fill_params(opxy::i32* p, double vol, double depth, double rate, double speaker) {
    p[0] = q31_of(vol);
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

int failures = 0;

void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++failures;
}

}  // namespace

int main() {
    static opxy::i32 params[opxy::parameter_slots];

    // 1. Sounding + bounded at A4, defaults.
    {
        static wurli::Voice voice;
        static opxy::i32 sig[690 * opxy::block_frames];
        fill_params(params, 0.65, 0.5, 0.5111, 0.0);
        run(voice, params, pitch_for_hz(440.0), 690, sig, nullptr);
        bool sounding = false, bounded = true;
        for (unsigned i = 0; i < 690 * opxy::block_frames; ++i) {
            sounding = sounding || sig[i] != 0;
            bounded = bounded && sig[i] >= -PEAK_DECLARED && sig[i] <= PEAK_DECLARED;
        }
        check(sounding, "sounding (A4, defaults)");
        check(bounded, "bounded by the declared peak");
    }

    // 2. Registers: 55 Hz, 262.63 Hz, 2093 Hz all sound within a second.
    {
        const double hz[3] = {55.0, 262.63, 2093.0};
        for (unsigned r = 0; r < 3; ++r) {
            static wurli::Voice voice;
            opxy::i32 out[opxy::block_frames];
            opxy::u32 pitch[opxy::block_frames];
            for (unsigned i = 0; i < opxy::block_frames; ++i) pitch[i] = pitch_for_hz(hz[r]);
            fill_params(params, 0.65, 0.5, 0.5111, 0.0);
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
        fill_params(params, 0.65, 0.0, 0.5111, 0.0);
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
        fill_params(params, 0.65, 0.5, 0.5111, 0.0);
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
        fill_params(params, 0.65, 0.0, 0.5111, 0.0);
        run(v0, params, pitch_for_hz(261.6255653), 690, nullptr, p0);
        fill_params(params, 0.65, 0.9, 0.5111, 0.0);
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

    // 6. Peak calibration: note 60, full volume, defaults otherwise.
    {
        static wurli::Voice voice;
        static double peaks[690];
        fill_params(params, 1.0, 0.5, 0.5111, 0.0);
        run(voice, params, pitch_for_hz(261.6255653), 690, nullptr, peaks);
        double pk = 0.0;
        for (unsigned b = 0; b < 690; ++b) pk = pk > peaks[b] ? pk : peaks[b];
        check(pk >= 0.2 * PEAK_DECLARED && pk <= 0.6 * PEAK_DECLARED,
              "peak calibration (note 60, full volume)");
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
    // passes more high modes and a louder attack burst, so ff has more zero
    // crossings over 1.5-300 ms.
    {
        static wurli::Voice vff, vpp;
        static opxy::i32 sff[207 * opxy::block_frames], spp[207 * opxy::block_frames];
        fill_params(params, 0.65, 0.0, 0.5111, 0.0);
        run(vff, params, pitch_for_hz(261.6255653), 207, sff, nullptr);
        run(vpp, params, pitch_for_hz(261.6255653), 207, spp, nullptr, 20);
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
        long zff = 0, zpp = 0;
        for (unsigned i = 65; i < 13000; ++i) {
            zff += (sff[i - 1] < 0) != (sff[i] < 0) ? 1 : 0;
            zpp += (spp[i - 1] < 0) != (spp[i] < 0) ? 1 : 0;
        }
        check(zff > zpp, "velocity timbre (ff brighter than pp-20)");
        std::printf("     zero crossings 1.5-300 ms: ff %ld, pp %ld\n", zff, zpp);
    }

    // 10. Default strike is ff: no hook call must equal an explicit note(127)
    // bit for bit (initialize's 127 default plus the endpoint equivalence).
    {
        static wurli::Voice a, b;
        static opxy::i32 sa[689 * opxy::block_frames], sb[689 * opxy::block_frames];
        fill_params(params, 0.65, 0.5, 0.5111, 0.0);
        run(a, params, pitch_for_hz(220.0), 689, sa, nullptr, 128);
        run(b, params, pitch_for_hz(220.0), 689, sb, nullptr, 127);
        bool same = true;
        for (unsigned i = 0; i < 689 * opxy::block_frames; ++i)
            same = same && sa[i] == sb[i];
        check(same, "default strike is ff (no hook == note 127)");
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
        fill_params(params, 0.65, 0.0, 0.5111, 0.0);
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

    return failures == 0 ? 0 : 1;
}