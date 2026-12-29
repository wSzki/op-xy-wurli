#include "display.h"

namespace wurli {
namespace {
using namespace opxy::draw;
using opxy::i32;
using opxy::u32;

// Local coordinates are pixels along the keyboard, toward the player and up.
// Project the two tangent vectors of each surface, not its individual vertices.
struct Camera {
    Turn yaw;
    static constexpr i32 vertical = 887;  // cos(30 degrees), Q10

    Matrix deck(i32 x, i32 y, i32 z) const {
        return {yaw.cos, -yaw.sin / 2, yaw.sin, yaw.cos / 2,
                240 * unit + x * yaw.cos + y * yaw.sin,
                102 * unit - x * (yaw.sin / 2) + y * (yaw.cos / 2) - z * vertical};
    }
    Matrix front(i32 x, i32 y, i32 z) const {
        Matrix m = deck(x, y, z);
        m.c = 0;
        m.d = vertical;
        return m;
    }
    // The front slopes from (depth -6, height 26) to the key rail at (6, 2).
    Matrix fascia(i32 x) const {
        Matrix m = deck(x, 0, 14);
        m.c /= 2;
        m.d = m.d / 2 + vertical;
        return m;
    }
};

void cabinet(Frame& frame, const Camera& view) {
    // Rear legs first. The slight opposing rake keeps all four feet visible.
    for (int i = 0; i < 4; ++i) {
        const int side = i & 1 ? 1 : -1, end = i < 2 ? -1 : 1;
        Matrix leg = view.front(side * 119, end * 30, -12);
        leg.c = (side * view.yaw.cos + end * view.yaw.sin) / 7;
        leg.d += (end * view.yaw.cos - side * view.yaw.sin) / 14;
        for (int part = 0; part < 3; ++part) affine(frame, 3 * i + part, leg);
    }
    const Matrix apron = view.front(0, 44, 0);
    for (int i = 12; i <= 14; ++i) affine(frame, i, apron);
    Matrix cheek = view.front(-143, 0, 0);
    cheek.a = view.yaw.sin;
    cheek.b = view.yaw.cos / 2;
    affine(frame, 15, cheek);
    affine(frame, 16, cheek);
    const Matrix bed = view.deck(0, 0, 0);
    affine(frame, 17, bed);
    affine(frame, 18, bed);
    affine(frame, 119, bed);
    const Matrix lid = view.deck(0, 0, 30);
    affine(frame, 21, lid);
    affine(frame, 22, lid);
    Matrix roll = view.deck(0, -14, 30);
    roll.d += Camera::vertical / 2;
    affine(frame, 23, roll);
    affine(frame, 24, roll);
    const Matrix face = view.fascia(0);
    affine(frame, 19, face);
    affine(frame, 120, face);
    affine(frame, 118, face);
    affine(frame, 25, face);
    for (int i = 0; i < 2; ++i) {
        const Matrix grille = view.fascia(i ? 107 : -107);
        for (int part = 0; part < 8; ++part) affine(frame, 26 + 8 * i + part, grille);
    }
}

void controls(Frame& frame, const Camera& view, const Input& input) {
    // Scale the collars, caps and pointers together, not the spacing on the panel.
    Matrix collar = view.fascia(-48);
    const i32 step_x = 32 * collar.a, step_y = 32 * collar.b;
    collar.a = collar.a * 5 / 6;
    collar.b = collar.b * 5 / 6;
    collar.c = collar.c * 5 / 6;
    collar.d = collar.d * 5 / 6;
    for (int i = 0; i < 4; ++i) {
        affine(frame, 46 + i, collar);
        Matrix cap = collar;
        cap.x += 3 * view.yaw.sin;
        cap.y += 3 * (view.yaw.cos / 2);
        affine(frame, 114 + i, cap);
        const Turn t = sweep(input.parameters[i], 1400);
        const Matrix pointer = {floor_q10(cap.a * t.cos + cap.c * t.sin),
                                floor_q10(cap.b * t.cos + cap.d * t.sin),
                                floor_q10(cap.c * t.cos - cap.a * t.sin),
                                floor_q10(cap.d * t.cos - cap.b * t.sin), cap.x, cap.y};
        affine(frame, 42 + i, pointer);
        collar.x += step_x;
        collar.y += step_y;
    }
}

void keyboard(Frame& frame, const Camera& view, const Input& input) {
    // The local SDK lends synth screens a pitch bitmap in the otherwise unused
    // pad snapshot. A stock SDK has only counts; never invent a note for them.
    u32 down[2] = {};
    if (input.trigger_controls[4] == 1) {
        for (int note = 0; note < 128; ++note) {
            if (!(static_cast<u32>(input.trigger_controls[note / 32]) & (1u << (note % 32)))) continue;
            int key = note - 33; // A1..C7; fold overflow by whole octaves.
            while (key < 0) key += 12;
            while (key >= 64) key -= 12;
            down[key / 32] |= 1u << (key % 32);
        }
    }
    // Spread 38 naturals symmetrically between the two narrow end cheeks.
    Matrix keybed = view.deck(0, 6, 2);
    keybed.a = keybed.a * 9 / 8;
    keybed.b = keybed.b * 9 / 8;
    keybed.x -= 114 * keybed.a;
    keybed.y -= 114 * keybed.b;
    for (int key = 0; key < 64; ++key) {
        const bool black = (0x54au >> ((key + 9) % 12)) & 1u;
        const bool pressed = down[key / 32] & (1u << (key % 32));
        // All keys meet the same rail. Raise only the tip of each 23-unit sharp.
        Matrix m = keybed;
        if (black) m.d -= 3 * Camera::vertical / 23;
        if (pressed && !input.reduced_motion) m.d += black ? 112 : 92;
        const u32 shade = black ? (pressed ? 3 : 2) : (pressed ? 1 : 0);
        affine(frame, 50 + key, m, shade, fill_and_stroke);
        if (!black) {
            keybed.x += 6 * keybed.a;
            keybed.y += 6 * keybed.b;
        }
    }
}
} // namespace

inline void display_reset(DisplayState& state) { state.phase = 0; }

inline void display(DisplayState& state, const opxy::draw::Input& input, Frame& frame) {
    using namespace opxy::draw;
    if (!input.reduced_motion)
        state.phase = (state.phase + clamp(input.elapsed, 0, 102)) & 16383u;
    const int drift = input.reduced_motion ? 0 : sine((state.phase * 3600u) >> 14) * 50 / unit;
    const Camera view{rotation(220 + drift)};
    cabinet(frame, view);
    controls(frame, view, input);
    keyboard(frame, view, input);
}
} // namespace wurli
