#include <engine.cpp>
#include "pitches.h"
#include <type_traits>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>

namespace {
using opxy::i32;
using opxy::u32;
using Clock = std::chrono::steady_clock;
static_assert(opxy::block_frames == 64, "timings assume 64-frame blocks");

const unsigned notes = 256, repeats = 11, span = 9, sustain = 96;
enum Phase { Strike, First, Attack, Sustain, Count };
struct Input {
    i32 params[16];
    u32 pitch[opxy::block_frames];
    wurli::Voice pending, attack, held;
};
Input inputs[notes];
wurli::Shared shared;
wurli::Voice voices[notes];
i32 audio[notes * span][opxy::block_frames];

i32 q31(double x) { return static_cast<i32>(x * 2147483648.0); }

enum Scenario { Default, Sensitive, OffGrid, Repeated };
void prepare(Scenario scenario) {
    const bool offGrid = scenario == OffGrid;
    // Auto velocity, in saved order (main bank, then Shift). Native full decay.
    const i32 defaults[] = {0x800000, q31(.5), q31(.5111), 0, 0, 0, 0, 0x7fff0000,
        q31(.5), q31(.5), q31(.5), q31(.5), 0, q31(.5), q31(.5), q31(.5)};
    const i32 adjusted[] = {0x800000, q31(.37), q31(.63), q31(.43), q31(.29),
        q31(.38), q31(.31), q31(.87), q31(.68), q31(.5), q31(.5), q31(.39),
        q31(.23), q31(.5), q31(.47), q31(.67)};
    const i32* params = offGrid ? adjusted : defaults;
    for (unsigned n = 0; n < notes; ++n) {
        Input& in = inputs[n];
        std::copy(params, params + 16, in.params);
        if (scenario == Sensitive || scenario == Repeated)
            in.params[wurli::Sensitivity] = (52LL * 0x7fffffff + 50) / 100;
        // Repeat the same eight touches or visit every reed four times.
        const int midi = scenario == Repeated ? 57 + n % 8 : 33 + (37 * n) % 64;
        const double bend = offGrid ? ((n & 1) ? .273 : -.183) : 0.0;
        const double hz = 440.0 * std::exp2((midi - 69 + bend) / 12.0);
        std::fill_n(in.pitch, opxy::block_frames, offGrid ? u32(hz * (4294967296.0 / 44100.0) + .5) : keyboard_pitch[midi-33]);
        wurli::Voice v = {};
        wurli::initialize(v, shared, n + 1);
        wurli::note(v, shared, scenario == Repeated ? 80 : 1 + (53 * n) % 127);
        wurli::start(v, shared, n + 1);
        in.pending = v;
        i32 discard[opxy::block_frames];
        for (unsigned b = 0; b < sustain; ++b) {
            wurli::render(v, shared, n + 1, discard, in.params, in.pitch);
            if (b == 0) in.attack = v;
        }
        in.held = v;
    }
}

// Time the same work on either side of the introduction of Shared strikes.
template<class Setup>
void strike(Setup setup, wurli::Voice& voice, const Input& in) {
    if constexpr (std::is_invocable_v<Setup, wurli::Voice&, wurli::Shared&, u32, const i32*, unsigned>)
        setup(voice, shared, in.pitch[0], in.params, 0);
    else
        setup(voice, in.pitch[0], in.params, 0);
}

double measure(Phase phase, u32& digest) {
    const unsigned blocks = phase == First || phase == Strike ? 1 : span;
    for (unsigned n = 0; n < notes; ++n) {
        const Input& in = inputs[n];
        voices[n] = phase == Sustain ? in.held : phase == Attack ? in.attack : in.pending;
    }

    // One clock pair per batch, never per note. Keep resets and reads outside it.
    std::atomic_signal_fence(std::memory_order_seq_cst);
    const auto start = Clock::now();
    std::atomic_signal_fence(std::memory_order_seq_cst);
    if (phase == Strike) {
        for (unsigned n = 0; n < notes; ++n) {
            strike(wurli::note_on, voices[n], inputs[n]);
        }
    } else {
        for (unsigned n = 0; n < notes; ++n) {
            const Input& in = inputs[n];
            for (unsigned b = 0; b < blocks; ++b)
                wurli::render(voices[n], shared, n + 1, audio[n * blocks + b], in.params, in.pitch);
        }
    }
    std::atomic_signal_fence(std::memory_order_seq_cst);
    const auto end = Clock::now();
    std::atomic_signal_fence(std::memory_order_seq_cst);

    // Consume every sample. For setup alone continue into block zero *untimed*,
    // so the strike coefficients stay live and its digest can match First.
    if (phase == Strike) {
        for (unsigned n = 0; n < notes; ++n) {
            const Input& in = inputs[n];
            voices[n].note_pending = 0;
            voices[n].bark = in.params[wurli::Bark];
            wurli::render(voices[n], shared, n + 1, audio[n], in.params, in.pitch);
        }
    }
    for (unsigned b = 0; b < notes * blocks; ++b)
        for (i32 value : audio[b]) digest = (digest ^ u32(value)) * 16777619u;
    return std::chrono::duration<double, std::nano>(end - start).count() / (notes * blocks);
}
} // namespace

int main() {
    std::printf("Host median of %u batches x %u notes; block indices start at zero\n", repeats, notes);
    const char* labels[] = {"note_on only", "first [0]", "attack [1..9]", "sustain [96..104]"};
    const char* scenarios[] = {"stock pitch / default", "stock pitch / Vel Sens 52",
                              "off-grid / non-default", "repeated chord / Vel Sens 52"};
    for (Scenario scenario : {Default, Sensitive, OffGrid, Repeated}) {
        prepare(scenario);
        double samples[Count][repeats];
        u32 digests[Count] = {};
        // Warm each path and rotate measurement order to spread short-term drift.
        for (unsigned r = 0; r <= repeats; ++r) {
            for (unsigned i = 0; i < Count; ++i) {
                const Phase p = Phase((r + i) % Count);
                const double ns = measure(p, digests[p]);
                if (r) samples[p][r - 1] = ns;
            }
        }
        if (digests[Strike] != digests[First]) {
            std::fprintf(stderr, "Isolated strike disagrees with first render\n");
            return 1;
        }
        std::puts(scenarios[scenario]);
        for (unsigned p = 0; p < Count; ++p) {
            std::sort(samples[p], samples[p] + repeats);
            std::printf("  %-18s %8.1f ns/%-6s  digest %08x\n", labels[p],
                        samples[p][repeats / 2], p == Strike ? "strike" : "64f", digests[p]);
        }
    }
}
