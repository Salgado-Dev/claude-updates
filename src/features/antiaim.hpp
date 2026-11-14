// src/features/antiaim.hpp
// Angle composition for anti-aim. Pure transformation: it produces the angles,
// the caller decides where they go.
#pragma once

#include <vector>

#include "../game/entity.hpp"
#include "../game/player.hpp"

#include <Windows.h>

struct AntiAimConfig {
    bool  enabled          = false;
    int   pitch_mode       = 0;      // 0 down, 1 up, 2 zero, 3 jitter
    int   yaw_base         = 0;      // 0 local, 1 at enemy, 2 away
    int   yaw_add          = 0;      // degrees, -180..180
    bool  jitter           = false;
    int   jitter_range     = 60;
    bool  desync           = false;
    int   desync_flip_key  = VK_XBUTTON2;
    bool  extend           = false;
    int   fakelag_ticks    = 14;
    bool  fakelag_on_move  = true;
    bool  fakelag_on_shoot = false;
};

inline AntiAimConfig g_aacfg;

class AntiAim {
public:
    // Returns the composed view angles and whether this tick should be sent.
    void run(const LocalPlayer& local,
             const std::vector<Entity>& entities,
             Vector3& in_out_angles,
             bool&    out_send_packet);
};

inline AntiAim g_antiaim;
