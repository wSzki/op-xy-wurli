// Regenerate strike_tables.h first. Build with -std=c++17 -ffp-contract=off
// and the SDK include path. Only the generated header goes to stdout.
#include "../strike_model.h"
#include "../strike_tables.h"
#include <cstdio>
#include <iterator>
#include <limits>

namespace {
using namespace wurli;

constexpr unsigned steps = std::size(tabs::TOUCH);
constexpr unsigned velocities = std::size(tabs::TOUCH[0]);
constexpr unsigned keys = std::size(tabs::PITCH);
static_assert(steps == 101 && velocities == 127 && keys == 64);
static_assert(keys == std::size(tabs::NOTE_DATA) && MODE_COUNT == 5);
static_assert(std::numeric_limits<unsigned>::digits == 32);

// Validate the entire grid before writing any output. A row stores the first
// key's gain, an optional second gain, and one selector bit per native key.
struct Row {
    float a, b;
    unsigned mask[2];
};
Row rows[steps][velocities] = {};

double pitch_hz(unsigned key) {
    return tabs::PITCH[key] * (44100.0 / 4294967296.0);
}

bool collect(unsigned step, unsigned velocity, Row& row) {
    const auto& touch = tabs::TOUCH[step][velocity - 1];
    const float speed = strike_velocity(velocity, amount(step));
    if (touch.velocity != speed || touch.log_curve != log_response(speed)) {
        std::fprintf(stderr, "step %u velocity %u: stale touch curve; regenerate strike_tables.h\n",
                     step, velocity);
        return false;
    }
    for (unsigned key = 0; key < keys; ++key) {
        const unsigned midi = key + 33;
        Voice voice{};
        const auto dwell = excite(voice, tabs::NOTE_DATA[key], pitch_hz(key),
                                  touch.velocity, touch.log_curve);
        if (dwell.unclamped != dwell.applied) {
            std::fprintf(stderr, "step %u velocity %u MIDI %u: dwell clamped from %.9g to %.9g\n",
                         step, velocity, midi, dwell.unclamped, dwell.applied);
            return false;
        }
        if (voice.mode_env[4] != 0) {
            std::fprintf(stderr, "step %u velocity %u MIDI %u: fifth envelope is %d Q31, expected zero\n",
                         step, velocity, midi, int(voice.mode_env[4]));
            return false;
        }
        const float gain = dwell.fundamental;
        if (key == 0) row.a = gain;
        if (gain == row.a) continue;
        if (!row.mask[0] && !row.mask[1]) row.b = gain;
        if (gain != row.b) {
            std::fprintf(stderr, "step %u velocity %u MIDI %u: third gain %.9g after %.9g and %.9g\n",
                         step, velocity, midi, gain, row.a, row.b);
            return false;
        }
        row.mask[key / 32] |= 1u << (key % 32);
    }
    return true;
}

void emit() {
    std::puts("#pragma once\nnamespace wurli { namespace factors {\n"
              "struct Row { float a,b; unsigned lo,hi; };\nconst Row base[101][127]={");
    for (const auto& step : rows) {
        std::puts("{");
        for (const auto& row : step) {
            std::printf("{%.8ef,%.8ef,%uu,%uu},\n", row.a, row.b, row.mask[0], row.mask[1]);
        }
        std::puts("},");
    }
    std::puts("};\nconst double freq[64][3]={");
    for (unsigned key = 0; key < keys; ++key) {
        std::puts("{");
        const double f0 = pitch_hz(key);
        for (unsigned k = 1; k <= 3; ++k) {
            std::printf("%.16e,", mode_frequency(tabs::NOTE_DATA[key], f0, k));
        }
        std::puts("},");
    }
    std::puts("};\n} }");
}
}  // namespace

int main() {
    unsigned split = 0;
    for (unsigned step = 0; step < steps; ++step) {
        for (unsigned velocity = 1; velocity <= velocities; ++velocity) {
            Row& row = rows[step][velocity - 1];
            if (!collect(step, velocity, row)) return 1;
            if (row.mask[0] || row.mask[1]) ++split;
        }
    }
    emit();
    if (std::fflush(stdout) != 0 || std::ferror(stdout)) {
        std::perror("writing factors.h");
        return 1;
    }
    std::fprintf(stderr, "%u split rows; all %u fifth envelopes verified zero\n",
                 split, steps * velocities * keys);
    return 0;
}
