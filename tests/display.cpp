#include "../display.cpp"
#include <cassert>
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

struct Screen {
    wurli::DisplayState state{};
    opxy::draw::Input input{};
    wurli::Frame frame{};

    Screen() { wurli::display_reset(state); }

    void tick(int elapsed = 0) {
        input.elapsed = elapsed;
        wurli::display(state, input, frame);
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

void keyboard(bool reduced_motion) {
    Screen screen;
    screen.input.reduced_motion = reduced_motion;
    screen.tick();
    const auto rest = screen.frame;

    // Freeze the viewing angle so key travel is independent of the swivel.
    auto expect = [&](std::initializer_list<unsigned> held) {
        screen.tick();
        for (unsigned midi = 33; midi <= 96; ++midi) {
            bool down = false;
            for (unsigned pitch : held) down |= pitch == midi;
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
                if (!reduced_motion) assert(now.y + 22 * now.d > before.y + 22 * before.d);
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
    screen.tick();
    const auto rest = screen.frame;
    for (unsigned control = 0; control < 4; ++control) {
        screen.input.parameters[control] = 0x7fffffff;
        screen.tick();
        for (unsigned i = 0; i < 4; ++i) {
            const auto& before = rest.nodes[42 + i];
            const auto& now = screen.frame.nodes[42 + i];
            if (i == control) assert(turned(before, now));
            else assert(same_transform(before, now));
        }
        screen.input.parameters[control] = 0;
    }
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
    keyboard(false);
    keyboard(true);
    controls(false);
    controls(true);
    motion();
}
