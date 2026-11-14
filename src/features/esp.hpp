// src/features/esp.hpp
#pragma once

#include <array>
#include <vector>

#include "../game/entity.hpp"
#include "../game/player.hpp"

struct ImDrawList;

struct ESPConfig {
    bool  enabled      = true;
    bool  boxes        = true;
    bool  box_corner   = true;
    bool  box_filled   = false;
    bool  skeleton     = true;
    bool  head_dot     = true;
    bool  health_bar   = true;
    bool  armor_bar    = true;
    bool  name         = true;
    bool  weapon       = true;
    bool  distance     = true;
    bool  flags        = true;
    bool  offscreen    = false;
    float max_distance = 8192.f;
    float box_padding  = 2.f;

    std::array<float, 4> color_enemy    { 1.00f, 0.22f, 0.28f, 1.00f };
    std::array<float, 4> color_team     { 0.25f, 0.80f, 1.00f, 1.00f };
    std::array<float, 4> color_downed   { 0.85f, 0.80f, 0.25f, 1.00f };
    std::array<float, 4> color_skeleton { 1.00f, 1.00f, 1.00f, 0.55f };
    std::array<float, 4> color_visible  { 0.55f, 1.00f, 0.55f, 1.00f };
};

inline ESPConfig g_espcfg;

// Row-major view matrix projection. Returns false when the point is behind the
// camera or the homogeneous divisor is degenerate.
bool world_to_screen(const Vector3& world, const Matrix4x4& vm,
                     float screen_w, float screen_h, Vector2& out);

class ESP {
public:
    void draw(ImDrawList* dl,
              const std::vector<Entity>& entities,
              const Matrix4x4& vm,
              const LocalPlayer& local,
              float screen_w,
              float screen_h);

private:
    struct Rect2D { float x1, y1, x2, y2; bool ok; };

    Rect2D bounds(const Entity& e, const Matrix4x4& vm,
                  float sw, float sh) const;

    void draw_box(ImDrawList* dl, const Rect2D& r, const std::array<float, 4>& col) const;
    void draw_skeleton(ImDrawList* dl, const Entity& e, const Matrix4x4& vm,
                       float sw, float sh) const;
    void draw_bars(ImDrawList* dl, const Entity& e, const Rect2D& r) const;
    void draw_labels(ImDrawList* dl, const Entity& e, const Rect2D& r,
                     float distance, float sw) const;
};

inline ESP g_esp;
