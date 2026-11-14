// src/features/triggerbot.hpp
#pragma once

#include <cstdint>
#include <vector>

#include "../game/entity.hpp"
#include "../game/player.hpp"

#include <Windows.h>

struct TriggerConfig {
    bool  enabled      = false;
    bool  on_key       = true;
    int   key          = VK_XBUTTON1;
    bool  team_check   = true;
    bool  head_only    = false;
    bool  scoped_only  = false;
    float delay_ms     = 80.f;    // reaction floor, not a "humanizer" gimmick
    float jitter_ms    = 30.f;
    float max_distance = 8192.f;

    // Visibility gate, values match wall::Mode: 0 off, 1 engine crosshair trace,
    // 2 server spotted mask, 3 both. Default 0 because the crosshair signal is
    // already the trigger's own acquisition path — adding it back changes
    // nothing, while `spotted` and `strict` do.
    int   wall_mode    = 0;
    bool  wall_check   = true;
};

inline TriggerConfig g_trigcfg;

class Triggerbot {
public:
    void run(const std::vector<Entity>& entities,
             const LocalPlayer& local,
             uintptr_t list_root,
             float server_time);

private:
    // Wall clock, not engine time: curtime is a dumped global that can go stale
    // after a patch, and a triggerbot that silently stops firing is worse than
    // one that fires a few ms early.
    long long m_fire_at{ 0 };
    bool      m_armed{ false };
};

inline Triggerbot g_triggerbot;
