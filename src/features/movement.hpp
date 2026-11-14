// src/features/movement.hpp
// Movement assist driven through synthesized input. All of it is edge-triggered:
// a key is pressed and released inside the same tick, never held across frames.
#pragma once

#include "../game/player.hpp"

#include <Windows.h>

struct MovementConfig {
    bool  bunny_hop     = false;
    bool  auto_strafe   = false;
    bool  edge_jump     = false;
    bool  jump_key_hold = false;
    int   bhop_key      = VK_SPACE;
    float strafe_gain   = 1.0f;
};

inline MovementConfig g_movcfg;

class Movement {
public:
    void run(const LocalPlayer& local);
    void reset();

private:
    bool  m_strafe_left{ false };
    bool  m_was_ground{ true };
};

inline Movement g_movement;
