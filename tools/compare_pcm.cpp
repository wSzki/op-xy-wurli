// Build once per engine with -I<engine-root>, the same SDK includes and
// -std=c++17 -O3 -ffp-contract=off. The pitch fixture stays with this
// harness even for pre-table b59e351. Redirect each run's raw Q31 stdout
// to a file, check both exit codes, then compare the files with cmp.
// Hammer, Attack and Stretch are retired at 50: both engines receive 50 by
// default. --legacy-words keeps the former arbitrary words (including zero)
// for the candidate over the identical schedule; its stream must still match
// the centered run.
#include <engine.cpp>
#include "pitches.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
using opxy::i32;
using opxy::u32;
const unsigned N = opxy::block_frames;
const i32 mid = 0x40000000, full = 0x7fffffff;
enum Slot { Velocity, Depth, Rate, Speaker, Bark, Bell, Noise, Decay,
            Sensitivity, Hammer, Attack, Balance, Age, Stretch, Drag, Pickup, Slots };
using Patch = std::array<i32, Slots>;
const Patch normal = {{0x00800000, mid, i32(0.5111 * 2147483648.0), 0,
                       0, 0, 0, 0x7fff0000, mid, mid, mid, mid, 0, mid, mid, mid}};

u32 pitch(double key) {
    return u32(440.0 * std::exp2((key - 69.0) / 12.0) * (4294967296.0 / 44100.0) + 0.5);
}

i32 fixed(unsigned velocity) { return i32((velocity << 24) | 0x800000u); }

bool legacyWords = false;
constexpr bool retired(unsigned slot) {
    return slot == Hammer || slot == Attack || slot == Stretch;
}

unsigned long long frames = 0, nonzero = 0;
unsigned notes = 0;
void check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "note %u, frame %llu: %s\n", notes, frames, what);
    std::exit(1);
}

struct Player {
    wurli::Voice voice{};
    wurli::Shared shared{};
    Player() { wurli::initialize(voice, shared, 1); }
    void start(unsigned velocity) {
        ++notes;
        if (velocity) wurli::note(voice, shared, velocity); // 0 omits the hook
        wurli::start(voice, shared, 1);
    }
    void block(const Patch& p, const u32 (&words)[N], i32 (&out)[N], unsigned prefix = 0) {
        std::fill_n(out, N, full); // An unwritten frame violates the declared peak.
        wurli::render(voice, shared, 1, out, p.data(), words);
        for (unsigned i = 0; i < N; ++i) {
            check(out[i] >= -mid && out[i] <= mid, "unwritten or out-of-range sample");
            if (i < prefix) check(out[i] == 0, "sound before strike or after destroy");
            nonzero += out[i] != 0;
        }
        check(std::fwrite(out, sizeof(i32), N, stdout) == N, "stdout write failed");
        frames += N;
    }
};

// Independent of the voice's internal counters: cover the longer of 662 noise
// frames and two reed periods at centered Attack (2 ms floor), then at least
// 256 sustain frames. Retired Attack words cannot extend the schedule.
u32 strike(Patch p, unsigned velocity, u32 word, unsigned prefix = 0) {
    if (!legacyWords) p[Hammer] = p[Attack] = p[Stretch] = mid;
    Player player;
    player.start(velocity);
    const double ramp = std::max(88.2, 8589934592.0 / word);
    const unsigned attack = std::max(662u, unsigned(std::ceil(ramp)));
    u32 words[N];
    std::fill_n(words, N, word);
    std::fill_n(words, prefix, 0u);
    i32 out[N];
    unsigned early = 0, late = 0;
    // Fingerprints only check stimulus diversity; cmp compares the full stream.
    u32 tag = 2166136261u;
    for (unsigned base = 0; base < prefix + attack + 256; base += N) {
        player.block(p, words, out, base ? 0 : prefix);
        for (unsigned i = 0; i < N; ++i) {
            tag = (tag ^ u32(out[i])) * 16777619u;
            if (out[i] > 32 || out[i] < -32)
                ++(base + i < prefix + attack ? early : late);
        }
        if (!base) std::fill_n(words, prefix, word);
    }
    check(early >= 64 && late >= 64, "insufficient attack or sustain signal");
    return tag;
}

void sweep() {
    for (unsigned key = 33; key <= 96; ++key) {
        const u32 center = pitch(key);
        u32 previous = 0;
        for (unsigned v = 1; v <= 127; ++v) {
            const u32 clean = strike(normal, v, center);
            check(v == 1 || clean != previous, "adjacent velocities indistinguishable");
            previous = clean;
            Patch p = normal;
            p[Velocity] = fixed(v);
            p[Sensitivity] = (v & 1) ? 0 : full; // Fixed must ignore it and the hook.
            check(strike(p, v % 127 + 1, center) == clean, "fixed and Auto disagree");

            // Exercise continuous Auto response at off-grid pitches and, in
            // the legacy run, the original words for the retired controls.
            const unsigned seed = key * 127 + v;
            const u32 detuned = seed % 4 == 0 ? center - 1 : seed % 4 == 1 ? center + 1
                                : pitch(key + ((seed & 1) ? 0.43 : -0.37));
            p = normal;
            p[Depth] = v & 1 ? 0 : mid;
            p[Rate] = v & 2 ? full : 0;
            p[Speaker] = v & 4 ? full : 0x31234567;
            p[Bark] = 0x51234567;
            p[Bell] = full;
            p[Noise] = mid;
            p[Decay] = v & 8 ? full : 0x61000000;
            const i32 sensitivity[] = {0, full, 0x31234567, 0x58abcdef};
            p[Sensitivity] = sensitivity[(seed >> 2) & 3];
            p[Hammer] = seed & 8 ? 0 : full;
            p[Attack] = seed & 16 ? 0 : full;
            p[Balance] = seed & 32 ? mid / 2 : mid + mid / 2;
            p[Age] = full;
            p[Stretch] = seed & 64 ? full : 0;
            p[Drag] = seed & 1 ? 0 : full;
            p[Pickup] = seed & 2 ? full : 0;
            strike(p, v, detuned, seed % N);
        }
    }
}

void controls() {
    const u32 word = pitch(48);
    const u32 base = strike(normal, 83, word);
    for (unsigned slot = 0; slot < Slots; ++slot) {
        Patch p = normal;
        p[slot] = slot == Velocity ? fixed(19) : slot == Decay ? 0 : full;
        const u32 changed = strike(p, 83, word);
        if (retired(slot)) check(changed == base, "retired control changed sound");
        else check(changed != base, "control produced no change");
    }
    const u32 no_hook = strike(normal, 0, word);
    check(no_hook == strike(normal, 127, word), "no-hook default changed");
}

void sequence(unsigned key) {
    Player player;
    Patch p = normal;
    u32 words[N] = {};
    i32 out[N];
    player.start(34);
    player.block(p, words, out, N); // Pending for a full block, then only one sounding frame.
    words[N - 1] = pitch(key - 0.6);
    player.block(p, words, out, N - 1);
    std::fill_n(words, N, pitch(key));
    player.block(p, words, out);
    player.start(121); // Interrupt an attack, preserving the free-running tremolo.
    if (legacyWords) {
        p[Hammer] = 0x21000000;
        p[Stretch] = p[Attack] = full;
    }
    p[Sensitivity] = mid / 2;
    const u32 start = pitch(key + 0.31), end = pitch(key + 2.31);
    unsigned long long audible = nonzero;
    for (unsigned b = 0; b * N < 6 * 44100; ++b) {
        if (b == 2) p[Velocity] = fixed(8); // Latched only on the next strike.
        if (b == 5) p[Speaker] = full;
        if (b == 11) p[Speaker] = 0;
        if (b == 19) p[Bark] = full;
        if (b == 48) p[Bark] = 0;
        if (b == 700 || b == 2400) {
            check(nonzero - audible > 4410, "silent held note");
            audible = nonzero;
            p[Speaker] = full;
        }
        if (b == 701 || b == 2401) p[Speaker] = mid;
        if (b == 730 || b == 2500) p[Speaker] = 0;
        if (b == 1100) p[Depth] = 0;
        if (b == 2100) p[Depth] = mid;
        if (b == 2300) p[Rate] = full;
        if (b == 3000) p[Decay] = 0;
        for (unsigned i = 0; i < N; ++i) {
            const unsigned t = (b % 800) * N + i;
            words[i] = t < 1024 ? start + u32(opxy::i64(end - start) * t / 1024) : end;
        }
        player.block(p, words, out);
    }
    player.start(103);
    std::fill_n(words, N, pitch(key + 0.47));
    audible = nonzero;
    for (unsigned b = 0; b < 120; ++b) player.block(p, words, out);
    check(nonzero - audible > 512, "silent retrigger");
    wurli::destroy(player.voice, player.shared, 1);
    player.block(p, words, out, N);
}
} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--legacy-words") == 0) legacyWords = true;
        else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[i]);
            return 2;
        }
    }
    sweep();
    // Cross every native Vel Sens step with every raw velocity in Auto.
    for (unsigned step = 0; step <= 100; ++step) {
        Patch p = normal;
        p[Sensitivity] = i32((step * 0x7fffffffLL + 50) / 100);
        for (unsigned v = 1; v <= 127; ++v)
            strike(p, v, keyboard_pitch[(step + v) % 64]);
    }
    // Measured low notes and inherited track tuning. Exercise both sides
    // of each exact lookup, including a delayed start and all pickup steps.
    for (u32 word : {3374404u, 4251484u, 5055894u, 42537097u, 60602276u, 60602558u}) {
        for (unsigned v = 1; v <= 127; ++v) {
            Patch p = normal;
            p[Pickup] = i32(((v % 101) * 0x7fffffffLL + 50) / 100);
            strike(p, v, word, v % N);
            p[Pickup] += p[Pickup] == full ? -1 : 1;
            strike(p, v, word + (v & 1 ? 1 : -1));
        }
    }
    for (u32 word : keyboard_pitch) {
        for (unsigned v = 1; v <= 127; ++v) {
            const auto original = strike(normal, v, word);
            Patch p = normal;
            p[Velocity] = fixed(v);
            p[Sensitivity] = 1;
            check(strike(p, 127, word) == original, "native fixed strike");
            p[Bell] = p[Noise] = p[Speaker] = full;
            p[Balance] = p[Age] = p[Pickup] = p[Drag] = 0x64120000;
            strike(p, v, word, v % N);
        }
        for (unsigned slot : {Sensitivity, Hammer, Stretch, Attack}) {
            Patch p = normal;
            p[slot] = full;
            strike(p, 97, word);
        }
        strike(normal, 53, word - 1);
        strike(normal, 53, word + 1);
    }
    controls();
    for (unsigned key : {33u, 60u, 84u, 96u}) sequence(key);
    check(std::fflush(stdout) == 0, "stdout flush failed");
    std::fprintf(stderr, "%u strikes; %llu frames (%llu nonzero); %llu Q31 bytes\n",
                 notes, frames, nonzero, frames * sizeof(i32));
}
