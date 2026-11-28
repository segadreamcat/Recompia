// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <span>
namespace nxrt::games::pkp::vr_tool_mesh {
struct Vertex {
    float point[3], color[3];
};
// Optional user-supplied view-model asset; not game data. Empty when unavailable.
std::span<const Vertex> boxing();
std::span<const Vertex> pokedex();
} // namespace nxrt::games::pkp::vr_tool_mesh
