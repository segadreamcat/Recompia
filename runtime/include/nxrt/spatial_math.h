// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cmath>
namespace nxrt::spatial {
struct Vec3 {
    float x = 0, y = 0, z = 0;
};
inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator*(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float length(Vec3 a) { return std::sqrt(dot(a, a)); }
inline Vec3 norm(Vec3 a) {
    const float l = length(a);
    return l > .0001f ? a * (1 / l) : Vec3{0, 1, 0};
}
inline Vec3 vec(const float* p) { return {p[0], p[1], p[2]}; }
inline Vec3 rotate(const float* q, Vec3 v) {
    const Vec3 u{q[0], q[1], q[2]}, t = cross(u, v) * 2;
    return v + t * q[3] + cross(u, t);
}
} // namespace nxrt::spatial
