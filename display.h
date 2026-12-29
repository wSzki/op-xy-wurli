#pragma once
#include <opxy/draw.hpp>

namespace wurli {
// Matches resources.display in definition.json: paths, points, nodes, texts, palette.
using Frame = opxy::draw::AffineFrame<0, 0, 121, 0, 4>;
struct DisplayState { opxy::u32 phase; };
}
