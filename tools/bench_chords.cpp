// Build twice with -I pointing at each engine. --pcm emits raw Q31 blocks
// [block][voice][frame] before mixing, so loud keys cannot hide soft ones.
#include <engine.cpp>
#include "pitches.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
using opxy::i32;
using opxy::u32;
constexpr unsigned keys = 8, frames = opxy::block_frames, blocks = 2048;
using Block = i32[keys][frames];
struct Player {
    wurli::Voice voice{};
    i32 controls[16];
    u32 pitch[frames];
};

// Cover all reeds, both evenly struck and accented chords, synchronized
// tremolo, a rolled start, a bend and live switches on a ringing voice.
void play(unsigned bank, unsigned velocity, bool live, bool emit, u32& digest) {
    wurli::Shared shared{};
    Player players[keys]{};
    for (unsigned j = 0; j < keys; ++j) {
        auto& p = players[j];
        auto& v = p.voice;
        wurli::initialize(v, shared, j + 1);
        wurli::note(v, shared, velocity ? velocity : 1 + j * 18);
        wurli::start(v, shared, j + 1);
        const i32 mid = 0x40000000;
        const i32 controls[] = {0x800000, mid, 0x41666666, 0, 0, 0, 0, 0x7fff0000,
                                mid, mid, mid, mid, 0, mid, mid, mid};
        std::copy_n(controls, 16, p.controls);
        if (live) {
            p.controls[wurli::Age] = mid;
            p.controls[wurli::Bell] = 0x7fffffff;
            p.controls[wurli::Bark] = 0x7fffffff;
            p.controls[wurli::Pickup] = j % 2 ? 0x7fffffff : 0;
            p.controls[wurli::Sensitivity] = wurli::amount(52);
        }
        std::fill_n(p.pitch, frames, keyboard_pitch[bank * keys + j]);
        if (live) std::fill_n(p.pitch, j * 7, 0u);
    }
    Block out;
    for (unsigned b = 0; b < blocks; ++b) {
        for (unsigned j = 0; j < keys; ++j) {
            auto& p = players[j];
            if (live) {
                const u32 base = keyboard_pitch[bank * keys + j];
                if (b == 1 || b == 25) std::fill_n(p.pitch, frames, base);
                if (b == 24)
                    for (unsigned i = 0; i < frames; ++i) p.pitch[i] = base + 1000 * i;
                if (b == 32) p.controls[wurli::Speaker] = 0x7fffffff;
                if (b == 96) p.controls[wurli::Depth] = 0;
                if (b == 256) p.controls[wurli::Depth] = 0x60000000;
                if (b == 512) p.controls[wurli::Bark] = 0;
            }
            wurli::render(p.voice, shared, j + 1, out[j], p.controls, p.pitch);
        }
        if (emit) {
            if (std::fwrite(out, sizeof(out), 1, stdout) != 1) std::abort();
        } else {
            for (const auto& key : out) digest = digest * 16777619u ^ u32(key[b % frames]);
        }
    }
}
}

int main(int argc, char** argv) {
    const bool emit = argc == 2 && !std::strcmp(argv[1], "--pcm");
    if (argc != 1 && !emit) return 2;
    for (bool live : {false, true}) {
        u32 digest = 0;
        double times[9];
        for (unsigned r = 0; r < (emit ? 1u : 9u); ++r) {
            const auto start = std::chrono::steady_clock::now();
            for (unsigned bank = 0; bank < 8; ++bank) {
                if (emit) {
                    for (unsigned v : {1, 28, 56, 84, 108, 127, 0}) play(bank, v, live, true, digest);
                } else play(bank, 0, live, false, digest);
            }
            const auto dt = std::chrono::steady_clock::now() - start;
            times[r] = std::chrono::duration<double, std::nano>(dt).count() / (8 * blocks);
        }
        if (!emit) {
            std::sort(times, times + 9);
            std::printf("%s: %.0f ns/eight voices, digest %08x\n", live ? "rolled/live" : "synchronized", times[4], digest);
        }
    }
    return std::fflush(stdout) != 0;
}
