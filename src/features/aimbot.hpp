// src/features/aimbot.hpp
// Legit-style aim assist. Writes the client's own view-angle store, which is the
// same value the game sends to the server — no fake mouse movement, no
// dependence on the player's in-game sensitivity.
#pragma once

#include <vector>

#include "../game/entity.hpp"
#include "../game/player.hpp"
#include "../process/offsets.hpp"

#include <Windows.h>

struct AimbotConfig {
    bool  enabled       = false;
    bool  visible_only  = true;
    bool  team_check    = true;
    bool  on_key        = true;
    int   key           = VK_LBUTTON;
    int   bone          = bone_id::head;
    float fov           = 5.0f;    // degrees, not pixels
    float smooth        = 8.0f;    // 1 = snap; larger = slower exponential
    float rcs_x         = 1.0f;
    float rcs_y         = 1.0f;
    bool  auto_fire     = false;
    float max_distance  = 8192.0f;
    float min_health    = 0.f;

    // Visibility gate, values match wall::Mode. 1 = engine crosshair trace,
    // 2 = server spotted mask, 3 = both. Ignored when wall_check is false.
    int   wall_mode     = 1;
    bool  wall_check    = true;
    bool  wallbang      = false;   // keep the target when the gate says occluded
};

inline AimbotConfig g_aimcfg;

class Aimbot {
public:
    void run(const std::vector<Entity>& entities,
             const LocalPlayer& local,
             float server_time);

    Vector3 last_target_angles() const { return m_target_angles; }
    bool    has_target() const { return m_has_target; }

private:
    bool  pick(const std::vector<Entity>& entities,
               const LocalPlayer& local,
               Vector3& out_bone,
               float& out_distance);

    // Seconds since the previous step, clamped. The angle write is exponential
    // in dt, so a stalled or resumed thread must not produce a snap.
    float step_dt();

    bool    m_has_target{ false };
    Vector3 m_target_angles{};
    Vector3 m_last_angles{};
    long long m_last_ms{ 0 };
};

inline Aimbot g_aimbot;
