// src/features/triggerbot.cpp
#include "triggerbot.hpp"

#include <chrono>
#include <cstdint>

#include "../game/math.hpp"
#include "../game/wallcheck.hpp"
#include "../process/memory.hpp"
#include "../process/offsets.hpp"

namespace {

// A shot that arrives this long after its scheduled instant reads as a hitch,
// not a reaction. Drop it and re-acquire instead.
constexpr long long kLateGraceMs = 120;

bool key_down(int vk) {
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
}

long long now_ms() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

// xorshift32. The jitter only has to be unpredictable to someone counting shot
// intervals; a per-session sequence seeded from the clock is enough, and it
// costs nothing per shot.
uint32_t next_rand() {
    static uint32_t s = [] {
        const auto t = std::chrono::steady_clock::now().time_since_epoch().count();
        return static_cast<uint32_t>(t) | 1u;
    }();

    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
}

float rand_unit() {
    return static_cast<float>(next_rand() & 0xFFFFFFu) / static_cast<float>(0x1000000u);
}

void click() {
    INPUT down{};
    down.type       = INPUT_MOUSE;
    down.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;

    INPUT up{};
    up.type         = INPUT_MOUSE;
    up.mi.dwFlags   = MOUSEEVENTF_LEFTUP;

    SendInput(1, &down, sizeof(INPUT));
    SendInput(1, &up,   sizeof(INPUT));
}

} // namespace

void Triggerbot::run(const std::vector<Entity>& entities,
                     const LocalPlayer& local,
                     uintptr_t list_root,
                     float server_time) {
    (void)server_time;   // engine clock is not used: the delay runs on steady_clock

    if (!g_trigcfg.enabled || !local.valid()) {
        m_armed = false;
        return;
    }
    if (g_trigcfg.on_key && !key_down(g_trigcfg.key)) {
        m_armed = false;
        return;
    }
    if (g_trigcfg.scoped_only && !local.entity().scoped()) {
        m_armed = false;
        return;
    }

    // The engine already tells us what the crosshair is over. The field holds an
    // entity index, and resolve_handle returns the *entity* pointer — for a
    // player that is the pawn, not the controller, so match it against the
    // snapshot instead of treating it as a controller index.
    const int crosshair = wall::crosshair_index(local.pawn());
    if (!crosshair) {
        m_armed = false;
        return;
    }

    const uintptr_t target_pawn =
        entity_list::resolve_handle(list_root, static_cast<uint32_t>(crosshair));
    if (!target_pawn) {
        m_armed = false;
        return;
    }

    Entity target{};
    bool   found = false;
    for (const Entity& e : entities) {
        if (e.pawn() == target_pawn) {
            target = e;
            found  = true;
            break;
        }
    }

    if (!found || !target.valid() || !target.alive() || target.dormant()) {
        m_armed = false;
        return;
    }
    if (g_trigcfg.team_check && !local.is_enemy(target)) {
        m_armed = false;
        return;
    }

    // Visibility gate. Mode 0 is a no-op: the crosshair index that got us here
    // is already the engine's own unoccluded trace. Modes 2 and 3 add the
    // server-side spotted mask, which is the only signal that survives an enemy
    // the client has not network-updated yet.
    if (g_trigcfg.wall_check && g_trigcfg.wall_mode > wall::off) {
        const wall::Verdict v = wall::check(local.pawn(), target_pawn, g_trigcfg.wall_mode);
        if (!v.visible) {
            m_armed = false;
            return;
        }
    }

    const Vector3 eye  = local.eye();
    const float   dist = gmath::distance(eye, target.origin());
    if (dist <= 0.f || dist > g_trigcfg.max_distance) {
        m_armed = false;
        return;
    }

    if (g_trigcfg.head_only) {
        // Crosshair is over the body: verify the head is inside the same cone.
        const Vector3 head = target.bone_pos(bone_id::head);
        if (!head.finite()) {
            m_armed = false;
            return;
        }

        const float deg = gmath::fov(local.angles(), gmath::calc_angle(eye, head));
        if (deg > 2.5f) {
            m_armed = false;
            return;
        }
    }

    if (!local.can_shoot()) return;

    const long long t = now_ms();

    // Arm once, roll the delay once. Re-rolling every frame would bias the shot
    // early: with a fresh threshold each pass, the first frame past the floor
    // fires regardless of what the jitter was supposed to add.
    if (!m_armed) {
        m_armed   = true;
        m_fire_at = t + static_cast<long long>(g_trigcfg.delay_ms)
                      + static_cast<long long>(rand_unit() * g_trigcfg.jitter_ms);
        return;
    }

    if (t < m_fire_at) return;

    if (t > m_fire_at + kLateGraceMs) {
        m_armed = false;
        return;
    }

    click();
    m_armed = false;
}
