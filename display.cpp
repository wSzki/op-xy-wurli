#include "display.h"

namespace wurli {
inline void display_reset(DisplayState& state) { state.phase = 0; }

// Two vibrating reed bars (long over short, screen-centered). The wobble
// amplitude follows the tremolo Depth control; with reduced motion the reeds
// rest flat. The bars redraw the panel's two node outlines every frame.
inline void display(DisplayState& state, const opxy::draw::Input& input, Frame& frame) {
    using namespace opxy::draw;
    if (!input.reduced_motion)
        state.phase = (state.phase + static_cast<opxy::u32>(clamp(input.elapsed, 0, 102))) & 8191u;
    // Depth control (Q31) scaled to a wobble of up to ~8 px (Q10).
    const opxy::i32 depth = input.reduced_motion ? 0 : (input.parameters[1] >> 21);
    // Drift phase in tenths of a degree.
    const opxy::i32 base_tenths = (opxy::i32)(((state.phase * 3600u) >> 13) % 3600u);
    for (opxy::u32 p = 0; p < Frame::path_count; ++p) {
        Frame::path_type& path = frame.paths[p];
        path.key = 1;
        const opxy::i32 half_span = p == 0 ? 48 : 28;   // long and short reed
        for (opxy::u32 i = 0; i < Frame::point_count; ++i) {
            const opxy::i32 x = -half_span + (opxy::i32)((i * 2u * (opxy::u32)half_span) / 63u);
            // Fundamental bending shape: half a wave across the bar.
            const opxy::i32 tenths = base_tenths + (opxy::i32)((i * 1800u) / 63u);
            const opxy::i32 y = (depth * 8 * sine(tenths)) >> 10;
            path.points[i].x = x * unit;
            path.points[i].y = y;
        }
    }
    place(frame, 0, 240 * unit, 96 * unit, unit, 15, stroke);
    place(frame, 1, 240 * unit, 144 * unit, unit, 15, stroke);
}
}