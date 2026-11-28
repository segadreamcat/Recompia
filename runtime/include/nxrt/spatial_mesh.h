// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nxrt/spatial_math.h"
#include "nxrt/xr.h"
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
    void quad(Vec3 center, Vec3 right, Vec3 up, float width, float height, Vec3 color, float picture = 0) {
        const Vec3 a = center - right * (width * .5f) + up * (height * .5f), b = a - up * height, d = a + right * width,
                   c = b + right * width;
        triangle(a, b, c, color, picture, {0, 0, 0}, {0, 1, 0}, {1, 1, 0});
        triangle(a, c, d, color, picture, {0, 0, 0}, {1, 1, 0}, {1, 0, 0});
    }
};
} // namespace nxrt::spatial
