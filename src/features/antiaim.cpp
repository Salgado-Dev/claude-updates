// src/features/antiaim.cpp
#include "antiaim.hpp"

#include <cmath>
#include <random>

#include "../game/math.hpp"

namespace {

std::mt19937 rng{ std::random_device{}() };

int rand_range(int lo, int hi) {
    if (hi <= lo) return lo;
    std::uniform_int_distribution<int> dist(lo, hi);
    return dist(rng);
}

bool key_down(int vk) {
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
}

} // namespace

void AntiAim::run(const LocalPlayer& local,
                  const std::vector<Entity>& entities,
                  Vector3& angles,
                  bool& send_packet) {
    send_packet = true;

    if (!g_aacfg.enabled || !local.valid()) return;

    const Vector3 current = local.angles();
    const bool    moving  = local.entity().velocity().length2d() > 5.f;

    // ---- pitch
    switch (g_aacfg.pitch_mode) {
        case 0: angles.x = 89.f;  break;
        case 1: angles.x = -89.f; break;
        case 2: angles.x = 0.f;   break;
        case 3: angles.x = (rand_range(0, 1) ? 89.f : -89.f); break;
        default: break;
    }

    // ---- yaw base
    float yaw = current.y;

    if (g_aacfg.yaw_base != 0) {
        // Find the closest enemy in front, aim relative to them.
        const Vector3 eye = local.eye();
        float best = 1e9f;
        Vector3 ref = eye;

        for (const Entity& e : entities) {
            if (!e.valid() || !e.alive() || e.dormant()) continue;
            const float d = gmath::distance(e.origin(), eye);
            if (d < best) { best = d; ref = e.origin(); }
        }

        if (best < 1e9f) {
            const float to_enemy = std::atan2(ref.y - eye.y, ref.x - eye.x) * gmath::kRad2Deg;
            yaw = (g_aacfg.yaw_base == 1) ? to_enemy : (to_enemy + 180.f);
        }
    }

    yaw += static_cast<float>(g_aacfg.yaw_add);

    if (g_aacfg.jitter) {
        const int j  = rand_range(-g_aacfg.jitter_range, g_aacfg.jitter_range);
        const int half = rand_range(0, 1) ? 1 : -1;
        yaw += static_cast<float>(j * half);
    }

    if (g_aacfg.desync && local.entity().velocity().length2d() > 1.f) {
        // Fake-lag style desync: alternate the yaw by the engine's 58 degree step.
        constexpr float kDesyncStep = 58.f;
        const bool flip = key_down(g_aacfg.desync_flip_key);
        yaw += flip ? kDesyncStep : -kDesyncStep;
    }

    angles.y = gmath::normalize_yaw(yaw);
    angles.z = 0.f;
    gmath::clamp_angles(angles);

    // ---- fakelag: hold the packet back while the choker is under its cap
    if (g_aacfg.fakelag_ticks > 0) {
        const bool allowed =
            (!g_aacfg.fakelag_on_move || moving) &&
            (!g_aacfg.fakelag_on_shoot || !local.can_shoot());

        if (allowed) {
            static int held = 0;
            if (++held % (g_aacfg.fakelag_ticks + 1) != 0)
                send_packet = false;
        }
    }
}
