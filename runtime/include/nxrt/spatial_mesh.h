// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nxrt/spatial_math.h"
#include "nxrt/xr.h"
#include <algorithm>
#include <array>
#include <cmath>
namespace nxrt::spatial {
class MeshWriter {
    xr::SpatialScene& scene;

  public:
    explicit MeshWriter(xr::SpatialScene& target) : scene(target) {}
    void triangle(Vec3 a, Vec3 b, Vec3 c, Vec3 color, float picture = 0, Vec3 ua = {}, Vec3 ub = {}, Vec3 uc = {}) {
        if (scene.count + 3 > xr::SpatialScene::kMaxVertices)
            return;
        const Vec3 p[] = {a, b, c}, uv[] = {ua, ub, uc};
        for (int i = 0; i < 3; ++i)
            scene.vertices[scene.count++] = {{p[i].x, p[i].y, p[i].z}, {color.x, color.y, color.z, 1}, {uv[i].x, uv[i].y}, picture};
    }
    void rounded_box(Vec3 center, Vec3 right, Vec3 up, float width, float height, float depth, float radius, Vec3 color) {
        const Vec3 normal = cross(right, up);
        radius = std::clamp(radius, 0.f, std::min(width, height) * .5f);
        std::array<Vec3, 32> edge;
        for (int corner = 0; corner < 4; ++corner) {
            const float cx = (corner == 0 || corner == 3 ? 1.f : -1.f) * (width * .5f - radius);
            const float cy = (corner < 2 ? 1.f : -1.f) * (height * .5f - radius);
            for (int j = 0; j < 8; ++j) {
                const float a = (corner + j / 7.f) * 1.57079632679f;
                edge[corner * 8 + j] = center + right * (cx + radius * std::cos(a)) + up * (cy + radius * std::sin(a));
            }
        }
        const Vec3 offset = normal * (depth * .5f);
        for (size_t i = 0; i < edge.size(); ++i) {
            const Vec3 a = edge[i], b = edge[(i + 1) % edge.size()];
            triangle(center + offset, a + offset, b + offset, color);
            if (depth > 0) {
                triangle(center - offset, b - offset, a - offset, color * .65f);
                triangle(a + offset, a - offset, b - offset, color * .78f);
                triangle(a + offset, b - offset, b + offset, color * .78f);
            }
        }
    }
    void quad(Vec3 center, Vec3 right, Vec3 up, float width, float height, Vec3 color, float picture = 0) {
        const Vec3 a = center - right * (width * .5f) + up * (height * .5f), b = a - up * height, d = a + right * width,
                   c = b + right * width;
        triangle(a, b, c, color, picture, {0, 0, 0}, {0, 1, 0}, {1, 1, 0});
        triangle(a, c, d, color, picture, {0, 0, 0}, {1, 1, 0}, {1, 0, 0});
    }
};
} // namespace nxrt::spatial
