// src/features/movement.cpp
#include "movement.hpp"

#include <cmath>

#include "../game/math.hpp"
#include "../process/offsets.hpp"

namespace {

constexpr int kKeyLeft  = 'A';
constexpr int kKeyRight = 'D';

void key_event(int vk, bool down) {
    INPUT in{};
    in.type       = INPUT_KEYBOARD;
    in.ki.wVk     = static_cast<WORD>(vk);
    in.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
    SendInput(1, &in, sizeof(INPUT));
}

// Tap: down then up, two events, one call site.
void tap(int vk) {
    key_event(vk, true);
    key_event(vk, false);
}

} // namespace

void Movement::reset() {
    m_strafe_left = false;
    m_was_ground  = true;
}

void Movement::run(const LocalPlayer& local) {
    if (!local.valid()) {
        reset();
        return;
    }

    const bool  on_ground = local.on_ground();
    const float speed2d   = local.entity().velocity().length2d();

    if (g_movcfg.bunny_hop && on_ground) {
        tap(g_movcfg.bhop_key);
    }

    if (g_movcfg.edge_jump && m_was_ground && !on_ground) {
        // Re-press on the frame the engine reports us leaving the ground.
        if (speed2d > 250.f) tap(g_movcfg.bhop_key);
    }

    if (g_movcfg.auto_strafe && !on_ground && speed2d > 1.f) {
        const Vector3 vel    = local.entity().velocity();
        const Vector3 angles = local.angles();

        // Desired direction is perpendicular to velocity, rotated by the view yaw.
        const float yaw = angles.y * gmath::kDeg2Rad;
        const float sign = (vel.x * std::cos(yaw) + vel.y * std::sin(yaw)) >= 0.f ? 1.f : -1.f;

        const bool want_left = sign > 0.f;
        if (want_left != m_strafe_left) {
            key_event(kKeyLeft, want_left);
            key_event(kKeyRight, !want_left);
            m_strafe_left = want_left;
        }
    } else if (m_strafe_left) {
        key_event(kKeyLeft, false);
        key_event(kKeyRight, false);
        m_strafe_left = false;
    }

    m_was_ground = on_ground;
}
