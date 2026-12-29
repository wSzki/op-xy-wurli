#pragma once
#include <opxy/ui/Drawing.hpp>
#include <opxy/ui/MachineScreen.hpp>
#include <opxy/ui/PageHeader.hpp>

namespace wurli {
// Matches resources.display in definition.json: paths, points, nodes, texts, palette.
constexpr opxy::u32 header_start = 121;
using Frame = opxy::draw::AffineFrame<0, 0, header_start + opxy::draw::page_header_nodes,
                                      opxy::draw::page_header_texts, 4>;
struct DisplayState {
    opxy::u32 phase;
    opxy::draw::PageHeader header;
};
}
