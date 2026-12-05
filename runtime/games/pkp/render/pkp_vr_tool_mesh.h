// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <span>
namespace nxrt::games::pkp::vr_tool_mesh {
struct Vertex {
    float point[3], color[3];
};
// Optional user-supplied view-model asset; not game data. Empty when unavailable.
std::span<const Vertex> food(uint32_t item);
std::span<const Vertex> boxing();
std::span<const Vertex> strength(int hand);
std::span<const Vertex> rototiller(int hand);
std::span<const Vertex> pokedex();
std::span<const Vertex> backpack();
std::span<const Vertex> backpack_flap();
} // namespace nxrt::games::pkp::vr_tool_mesh
