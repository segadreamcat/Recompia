// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/pkp_vr_tool_mesh.h"
#include "nxrt/log.h"
#include <cmath>
#include <cstring>
#include <fstream>
#include <vector>
namespace nxrt::games::pkp::vr_tool_mesh {
namespace {
std::vector<Vertex> load(const char* path) {
    std::vector<Vertex> data;
    std::ifstream f(path, std::ios::binary);
    char magic[4];
    uint32_t count = 0;
    if (!f.read(magic, 4) || std::memcmp(magic, "VRM1", 4) || !f.read(reinterpret_cast<char*>(&count), 4) || count > 4500 || count % 3)
        return data;
    data.resize(count);
    if (!f.read(reinterpret_cast<char*>(data.data()), count * sizeof(Vertex)))
        return std::vector<Vertex>{};
    for (const auto& v : data) {
        for (float x : v.point)
            if (!std::isfinite(x) || std::fabs(x) > 4)
                return std::vector<Vertex>{};
        for (float x : v.color)
            if (!std::isfinite(x) || x < 0 || x > 1)
                return std::vector<Vertex>{};
    }
    NXLOG_I("vr", "view model %s: %u triangles", path, count / 3);
    return data;
}
} // namespace
std::span<const Vertex> rototiller(int hand) {
    static const auto left=load("assets/vr/rototiller-left.mesh"),right=load("assets/vr/rototiller-right.mesh");
    return hand ? right : left;
}
std::span<const Vertex> boxing() {
    static const auto mesh = load("assets/vr/boxing.mesh");
    return mesh;
}
std::span<const Vertex> pokedex() {
    static const auto mesh = load("assets/vr/pokedex.mesh");
    return mesh;
}
std::span<const Vertex> backpack() {static const auto mesh=load("assets/vr/backpack.mesh");return mesh;}
std::span<const Vertex> backpack_flap() {static const auto mesh=load("assets/vr/backpack-flap.mesh");return mesh;}
} // namespace nxrt::games::pkp::vr_tool_mesh
