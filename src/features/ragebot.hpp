// src/features/ragebot.hpp
// HvH-side targeting: multi-hitbox scan, hitchance gate, damage-first ordering.
#pragma once

#include <vector>

#include "../game/entity.hpp"
#include "../game/player.hpp"

struct RagebotConfig {
    bool  enabled        = false;
    bool  team_check     = true;
    bool  visible_only   = false;
    bool  auto_fire      = true;
    bool  prefer_head    = true;
    float fov            = 180.f;
    float max_distance   = 8192.f;
    int   min_hitchance  = 55;      // percent
    int   min_damage     = 1;
    float rcs_x     = 1.0f;
    float rcs_y     = 1.0f;
    float smooth         = 1.0f;
    int   key            = VK_XBUTTON1;
    bool  on_key         = true;
    bool  force_safe     = false;   // skip targets near teammates
    float safe_radius    = 300.f;
};

inline RagebotConfig g_ragecfg;

class Ragebot {
public:
    void run(const std::vector<Entity>& entities,
             const LocalPlayer& local,
             float server_time);

    bool    has_target() const { return m_has_target; }
    Vector3 target_angles() const { return m_angles; }
    int     target_bone() const { return m_bone; }
    int     hitchance() const { return m_hitchance; }

private:
    struct Candidate {
        Vector3 point{};
        int     bone{ -1 };
        int     hitchance{ 0 };
        float   fov{ 1e9f };
        float   distance{ 0.f };
        int     health{ 100 };
    };

    bool  evaluate(const Entity& e, const LocalPlayer& local, Candidate& out) const;
    int   estimate_hitchance(float distance, int bone) const;

    // Fires one button at the target for a single frame — the only thing a
    // one-tick click looks like to the input system.
    void  release_click();

    bool    m_has_target{ false };
    Vector3 m_angles{};
    int     m_bone{ -1 };
    int     m_hitchance{ 0 };
};

inline Ragebot g_ragebot;
