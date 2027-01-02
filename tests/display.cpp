#include "../display.cpp"
#include <opxy/testing/Doubles.hpp>
#include <cassert>
#include <cstring>
#include <initializer_list>

namespace {
using Node = opxy::draw::AffineNode;

const Node& key(const wurli::Frame& frame, unsigned midi) {
    return frame.nodes[50 + (midi - 33)];
}

bool same_transform(const Node& a, const Node& b) {
    return a.a == b.a && a.b == b.b && a.c == b.c && a.d == b.d && a.x == b.x && a.y == b.y;
}

// Compare the direction of the transformed horizontal axis, not translation or zoom.
bool turned(const Node& a, const Node& b) {
    return 1LL * a.a * b.b != 1LL * a.b * b.a || 1LL * a.a * b.a + 1LL * a.b * b.b < 0;
}

bool hidden(const Node& node) {
    return node.paint == opxy::draw::Paint::hidden;
}

struct Screen {
    wurli::DisplayState state{};
    opxy::draw::Input input{};
    opxy::draw::ShiftRow shift{};
    wurli::Frame frame{};

    Screen() {
        wurli::display_reset(state);
        page(0);
    }

    void page(unsigned index) {
        shift.line = input.line = index;
        for (unsigned i = 0; i < 4; ++i) input.shown[i] = 4 * index + i;
    }

    void tick(int elapsed = 0) {
        input.elapsed = elapsed;
        for (unsigned i = 0; i < 4; ++i) input.parameters[i] = input.slots[input.shown[i]];
        opxy::testing::setSynthShiftRow(input.track, shift);
        const opxy::SynthScreenInput view{input, false, {}, {}, {}};
        wurli::display(state, view, frame);
        assert(opxy::draw::valid(frame));
    }

    void note(unsigned midi, bool down) {
        auto& word = input.trigger_controls[midi / 32];
        const auto bit = static_cast<opxy::i32>(1u << (midi % 32));
        if (down) {
            word |= bit;
            ++input.held_notes;
            ++input.note_on_serial;
        } else {
            word &= ~bit;
            --input.held_notes;
            ++input.note_off_serial;
        }
    }
};

template <class View>
constexpr auto reports_pitches(int) -> decltype(&View::hasHeldPitches, &View::pitchHeld, true) {
    return true;
}

template <class View>
constexpr bool reports_pitches(...) { return false; }

constexpr bool sdk_pitches = reports_pitches<opxy::SynthScreenInput>(0);

// Exercise key travel and folding even when the SDK only exposes note counts.
struct PitchScreen : Screen {
    bool held[128]{};

    void note(unsigned midi, bool down) { held[midi] = down; }
    bool hasHeldPitches() const { return input.trigger_controls[4] == 1; }
    bool pitchHeld(opxy::u32 midi) const { return held[midi]; }
    bool reducedMotion() const { return input.reduced_motion; }

    void tick() {
        const wurli::Camera view{opxy::draw::rotation(220)};
        wurli::keyboard(frame, view, *this);
    }
};

template <class TestScreen>
void keyboard(bool reduced_motion, bool reports_keys) {
    TestScreen screen;
    screen.input.reduced_motion = reduced_motion;
    screen.tick();
    const auto rest = screen.frame;

    // Freeze the viewing angle so key travel is independent of the swivel.
    auto expect = [&](std::initializer_list<unsigned> held) {
        screen.tick();
        for (unsigned midi = 33; midi <= 96; ++midi) {
            bool down = false;
            if (reports_keys) for (unsigned pitch : held) down |= pitch == midi;
            const auto& before = key(rest, midi);
            const auto& now = key(screen.frame, midi);
            assert((now.shade != before.shade) == down);
            if (!down) {
                assert(same_transform(now, before));
            } else {
                assert(now.paint != opxy::draw::Paint::keep && now.paint != opxy::draw::Paint::hidden);
                const unsigned pitch = midi % 12;
                if (pitch == 1 || pitch == 3 || pitch == 6 || pitch == 8 || pitch == 10) {
                    // The sharp's rear center meets the two natural keys at their seam.
                    const auto& left = key(screen.frame, midi - 1);
                    const auto& right = key(screen.frame, midi + 1);
                    assert(now.x == left.x + 6 * left.a && now.y == left.y + 6 * left.b);
                    assert(now.x == right.x && now.y == right.y);
                    assert(now.a == right.a && now.b == right.b);
                }
                // The key pivots at its rear. Compare a point near the player.
                if (reduced_motion) assert(same_transform(now, before));
                else assert(now.y + 22 * now.d > before.y + 22 * before.d);
            }
        }
    };

    // A stock host reports note counts and serials, but not individual pitches.
    screen.input.held_notes = 2;
    ++screen.input.note_on_serial;
    expect({});
    screen.input.held_notes = 0;
    screen.input.trigger_controls[4] = 1;
    for (unsigned midi = 33; midi <= 96; ++midi) {
        screen.note(midi, true);
        expect({midi});
        screen.note(midi, false);
    }
    expect({});

    // A chord spanning all four mask words, including bit 31 and octave folds.
    for (unsigned midi : {0u, 31u, 32u, 63u, 64u, 95u, 97u, 127u}) screen.note(midi, true);
    expect({36, 43, 44, 63, 64, 85, 91, 95});
    screen.note(63, false);
    screen.note(97, false);
    expect({36, 43, 44, 64, 91, 95});

    // Both 0 and 36 play the same displayed key. Releasing one must not lift it.
    screen.note(36, true);
    screen.note(0, false);
    expect({36, 43, 44, 64, 91, 95});
    screen.note(36, false);
    expect({43, 44, 64, 91, 95});
    screen.input.trigger_controls[4] = 0;
    expect({});  // Ignore stale words when pitch information disappears.
}

void controls(bool reduced_motion) {
    Screen screen;
    screen.input.reduced_motion = reduced_motion;
    for (unsigned bank = 0; bank < 4; ++bank) {
        screen.page(bank % 2);
        screen.shift.held = bank / 2;
        screen.tick();
        const auto rest = screen.frame;
        for (unsigned control = 0; control < 4; ++control) {
            const unsigned shift_slot = 4 * (bank % 2) + control;
            const bool absent = screen.shift.held &&
                                (shift_slot == 1 || shift_slot == 2 || shift_slot == 5);
            if (absent) {
                for (opxy::i32 value : {0x7fffffff, 0x12345678, 0}) {
                    screen.shift.values[shift_slot] = value;
                    screen.tick();
                    for (unsigned i = 0; i < 4; ++i) {
                        const auto& before = rest.nodes[42 + i];
                        const auto& now = screen.frame.nodes[42 + i];
                        assert(same_transform(before, now));
                        assert(before.shade == now.shade && before.paint == now.paint);
                    }
                    assert(hidden(screen.frame.nodes[42 + control]));
                    assert(screen.frame.nodes[42 + control].shade == 0);
                    assert(!screen.frame.header[control][0]);
                }
                continue;
            }
            auto& value = (screen.shift.held ? screen.shift.values : screen.input.slots)[screen.input.shown[control]];
            value = 0x7fffffff;
            screen.tick();
            for (unsigned i = 0; i < 4; ++i) {
                const auto& before = rest.nodes[42 + i];
                const auto& now = screen.frame.nodes[42 + i];
                if (i == control) assert(turned(before, now));
                else assert(same_transform(before, now));
                const unsigned slot = 4 * (bank % 2) + i;
                const bool other_absent = screen.shift.held &&
                                          (slot == 1 || slot == 2 || slot == 5);
                assert(hidden(now) == other_absent);
            }
            const char* high = bank == 0 && control == 0 ? "127" :
                               bank == 0 && control == 2 ? "10.0" : "100";
            assert(!std::strcmp(screen.frame.header[control], high));
            value = 0;
        }
    }
}

void pages() {
    using opxy::draw::unit;
    Screen screen;
    screen.input.slots[1] = 0x40000000;
    screen.input.slots[2] = 0x416c0000;
    screen.input.slots[7] = 0x7fff0000;
    for (auto& value : screen.shift.values) value = 0x40000000;
    screen.shift.values[1] = 0x7fffffff;  // legacy nonzero words in absent slots
    screen.shift.values[2] = 0x12345678;
    screen.shift.values[4] = 0;
    screen.shift.values[5] = 0x7fffffff;
    screen.input.trigger_controls[4] = 1;
    screen.tick();
    const auto rest = screen.frame;
    screen.note(61, true);
    screen.tick();

    const auto& frame = screen.frame;
    const auto& bar = frame.nodes[wurli::header_start];
    auto row = [&](unsigned start, std::initializer_list<const char*> expected) {
        for (auto text : expected) assert(!std::strcmp(frame.texts[start++].chars, text));
    };
    row(0, {"velocity", "depth", "rate hz", "speaker", "Auto", "50", "5.6", "0"});
    row(8, {"bark", "bell", "noise", "decay", "0", "0", "0", "100"});
    assert(bar.y == 0 && frame.texts[0].y < frame.texts[8].y);
    assert((key(frame, 61).shade != key(rest, 61).shade) == sdk_pitches);

    screen.shift.held = 1;
    screen.tick();
    row(0, {"vel sens", "", "", "balance", "50", "", "", "50"});
    row(8, {"age", "", "drag", "pickup", "0", "", "50", "50"});
    assert(bar.y == 0 && turned(frame.nodes[42], rest.nodes[42]));
    if (sdk_pitches) assert(key(frame, 61).d > key(rest, 61).d);
    else assert(same_transform(key(frame, 61), key(rest, 61)));
    assert(!std::strcmp(frame.header[0], "50") && !frame.header[1][0] &&
           !frame.header[2][0] && !std::strcmp(frame.header[3], "50"));
    assert(!hidden(frame.nodes[42]) && hidden(frame.nodes[43]) &&
           hidden(frame.nodes[44]) && !hidden(frame.nodes[45]));

    // A press reroutes the encoders immediately, while the bar travels.
    screen.page(1);
    screen.tick(16);
    assert(bar.y == 0 && !std::strcmp(frame.header[0], "0"));
    assert(!frame.header[1][0] && !std::strcmp(frame.header[2], "50") &&
           !std::strcmp(frame.header[3], "50"));
    screen.tick(16);
    assert(bar.y > 0 && bar.y < 18 * unit);
    screen.tick(154);
    row(0, {"age", "", "drag", "pickup", "0", "", "50", "50"});
    row(8, {"vel sens", "", "", "balance", "50", "", "", "50"});
    assert(!hidden(frame.nodes[42]) && hidden(frame.nodes[43]) &&
           !hidden(frame.nodes[44]) && !hidden(frame.nodes[45]));
    assert(frame.texts[0].y > frame.texts[8].y);
    for (int i = 0; i < 8; ++i) {
        const auto& step = frame.nodes[wurli::header_start + i];
        assert(step.x == 60 * i * unit && step.y == 18 * unit);
        assert(step.a == unit && step.d == unit && !step.b && !step.c);
        assert(step.paint == opxy::draw::Paint::keep);
    }
    screen.input.slots[5] = 0x20000000;
    screen.shift.held = 0;
    screen.tick();
    row(0, {"bark", "bell", "noise", "decay", "0", "25", "0", "100"});
    row(8, {"velocity", "depth", "rate hz", "speaker"});
    for (unsigned i = 0; i < 4; ++i) assert(!hidden(frame.nodes[42 + i]));
    assert(bar.y == 18 * unit);
    assert((key(frame, 61).shade != key(rest, 61).shade) == sdk_pitches);
    screen.note(61, false);
    screen.input.reduced_motion = 1;
    screen.input.slots[0] = 0x01000000;
    screen.page(0);
    screen.tick();
    row(4, {"1", "50", "5.6", "0"});
    assert(bar.y == 0 && key(frame, 61).shade == key(rest, 61).shade);
}

void knob_row(const wurli::Frame& frame) {
    // Use the panel's horizontal axis; key widths are scaled and rounded separately.
    const auto& panel = frame.nodes[120];
    const auto& rail = key(frame, 60);
    const auto height = [&](const Node& node) {
        return 1LL * panel.a * (rail.y - node.y) - 1LL * panel.b * (rail.x - node.x);
    };
    const auto row = height(frame.nodes[114]);
    assert(row > 0);
    auto x = frame.nodes[26].x;
    for (unsigned i = 114; i <= 117; ++i) {
        const auto& cap = frame.nodes[i];
        assert(cap.x > x && height(cap) == row);
        x = cap.x;
    }
    assert(x < frame.nodes[34].x);
}

void motion() {
    Screen screen;
    screen.tick();
    const auto start = key(screen.frame, 60);
    bool swivel = false;
    for (unsigned i = 0; i < 128; ++i) {
        screen.tick(16);
        swivel |= turned(start, key(screen.frame, 60));
    }
    assert(swivel);

    // Sample a complete swivel, including both extremes.
    for (unsigned i = 0; i < 256; ++i) {
        screen.tick(64);
        knob_row(screen.frame);
    }

    screen.input.reduced_motion = 1;
    screen.input.trigger_controls[4] = 1;
    screen.note(60, true);
    screen.tick();
    const auto still = screen.frame;
    for (unsigned i = 0; i < 128; ++i) {
        screen.tick(16);
        for (unsigned n = 0; n < still.node_count; ++n) {
            const auto& now = screen.frame.nodes[n];
            assert(same_transform(still.nodes[n], now));
            assert(still.nodes[n].shade == now.shade && still.nodes[n].paint == now.paint);
        }
    }
}
}

int main() {
    for (bool reduced : {false, true}) {
        keyboard<Screen>(reduced, sdk_pitches);
        keyboard<PitchScreen>(reduced, true);
    }
    controls(false);
    controls(true);
    pages();
    motion();
}
