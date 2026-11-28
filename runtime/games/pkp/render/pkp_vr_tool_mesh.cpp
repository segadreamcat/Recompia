// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/pkp_vr_tool_mesh.h"
#include "nxrt/log.h"
#include <fstream>
#include <vector>
#include <cmath>
#include <cstring>
namespace nxrt::games::pkp::vr_tool_mesh {
std::span<const Vertex> boxing() {
    static const std::vector<Vertex> mesh = [] {
        std::vector<Vertex> data;
        std::ifstream f("assets/vr/boxing.mesh", std::ios::binary);
        char magic[4];
        uint32_t count = 0;
        if (!f.read(magic, 4) || std::memcmp(magic, "VRM1", 4) || !f.read(reinterpret_cast<char *>(&count), 4) || count > 4500 || count % 3)
            return data;
        data.resize(count);
        if (!f.read(reinterpret_cast<char *>(data.data()), count * sizeof(Vertex)))
            return std::vector<Vertex>{};
        for (const auto &v : data) {
            for (float x : v.point)
                if (!std::isfinite(x) || std::fabs(x) > 4)
                    return std::vector<Vertex>{};
            for (float x : v.color)
                if (!std::isfinite(x) || x < 0 || x > 1)
                    return std::vector<Vertex>{};
        }
        NXLOG_I("vr", "boxing glove view model: %u triangles", count / 3);
        return data;
    }();
    return mesh;
}
} // namespace nxrt::games::pkp::vr_tool_mesh
