// src/game/math.hpp
// Angle math shared by aimbot, ragebot and anti-aim. Header-only, no state.
#pragma once

#include <cmath>
#include <numbers>

#include "entity.hpp"

namespace gmath {

inline constexpr float kDeg2Rad = static_cast<float>(std::numbers::pi) / 180.f;
inline constexpr float kRad2Deg = 180.f / static_cast<float>(std::numbers::pi);
inline constexpr float kPi      = static_cast<float>(std::numbers::pi);

// Source pitch convention: negative pitch looks up.
inline Vector3 calc_angle(const Vector3& src, const Vector3& dst) {
    const Vector3 d = dst - src;
    Vector3 out;
    out.x = std::atan2(-d.z, d.length2d()) * kRad2Deg;
    out.y = std::atan2(d.y, d.x) * kRad2Deg;
    out.z = 0.f;
    return out;
}

inline float normalize_yaw(float yaw) {
    while (yaw > 180.f)  yaw -= 360.f;
    while (yaw < -180.f) yaw += 360.f;
    return yaw;
}

inline void clamp_angles(Vector3& a) {
    a.y = normalize_yaw(a.y);
    a.x = (a.x > 89.f) ? 89.f : (a.x < -89.f ? -89.f : a.x);
    a.z = 0.f;
}

inline float angle_delta_pitch(float a, float b) { return a - b; }
inline float angle_delta_yaw(float a, float b)   { return normalize_yaw(a - b); }

// 2D FOV in degrees between two view angles.
inline float fov(const Vector3& view, const Vector3& want) {
    const float dp = angle_delta_pitch(want.x, view.x);
    const float dy = angle_delta_yaw(want.y, view.y);
    return std::sqrt(dp * dp + dy * dy);
}

inline Vector3 lerp_angle(const Vector3& from, const Vector3& to, float t) {
    if (t <= 0.f) return from;
    if (t >= 1.f) return to;
    Vector3 out;
    out.x = from.x + angle_delta_pitch(to.x, from.x) * t;
    out.y = normalize_yaw(from.y + angle_delta_yaw(to.y, from.y) * t);
    out.z = 0.f;
    return out;
}

// Smoothing as "move a fraction of the remaining delta, with an ease-out tail".
// factor 1 = snap, larger = slower. Never overshoots, never divides by zero.
inline Vector3 smooth(const Vector3& from, const Vector3& to, float factor) {
    if (factor <= 1.f) return to;
    const float step = 1.f / factor;
    return lerp_angle(from, to, step);
}

inline float distance(const Vector3& a, const Vector3& b) {
    return (a - b).length();
}

} // namespace gmath
