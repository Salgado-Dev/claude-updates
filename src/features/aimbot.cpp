// src/features/aimbot.cpp
#include "aimbot.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "../game/globals.hpp"
#include "../game/math.hpp"
#include "../game/wallcheck.hpp"
#include "../process/memory.hpp"
#include "../process/offsets.hpp"

namespace {

constexpr float kMinDt = 0.0005f;   // 2 kHz ceiling, matches the game thread
constexpr float kMaxDt = 0.1000f;   // a stall longer than this is not a smooth step

bool key_down(int vk) {
    return vk != 0 && (GetAsyncKeyState(vk) & 0x8000) != 0;
}

// Left button held rather than tapped: CS2 reads the button state, so an event
// pair every frame reads as a stutter of taps instead of one trigger pull.
void fire_hold(bool want) {
    static bool down = false;
    if (want == down) return;
    down = want;

    INPUT in{};
    in.type       = INPUT_MOUSE;
    in.mi.dwFlags = want ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
    SendInput(1, &in, sizeof(INPUT));
}

bool zero_vec(const Vector3& v) {
    return v.x == 0.f && v.y == 0.f && v.z == 0.f;
}

void set_view(const Vector3& v, uintptr_t pawn) {
    if (!g_client) return;

    // Three stores have to move together. dwViewAngles alone is a mirror the
    // engine reads back from CCSGOInput, so writing only that does nothing the
    // eye can see; the input path is the one the client applies.
    g_mem.write_raw(g_client + offsets::client::dwViewAngles, &v, sizeof(v));

    const uintptr_t input = g_mem.read<uintptr_t>(
        g_client + offsets::client::dwCSGOInput);
    if (input) {
        g_mem.write_raw(input + offsets::csgo_input::m_v_angle, &v, sizeof(v));
    }

    if (pawn) {
        g_mem.write_raw(pawn + offsets::player_pawn::v_angle, &v, sizeof(v));
    }
}

// The punch the engine applied, in the direction the gun actually kicked. RCS
// targets the recoil *magnitude* — about twice the stored punch angle — so the
// multiplier than that is always higher.
Vector3 aim_punch(uintptr_t pawn, int shots, float scale) {
    const uintptr_t services = pawn
        ? g_mem.read<uintptr_t>(pawn + offsets::pawn_cs::m_pAimPunchServices) : 0;
    if (!services) return {};

    const Vector3 punch = g_mem.read<Vector3>(
        services + offsets::aim_punch::m_unpredictableBaseAngle);
    if (!punch.finite()) return {};

    // Half for the first round (it is the only shot at centre), two halves
    // after that — the spray pattern the gun is actually pushing.
    const float mult = shots > 1 ? 2.f : 1.f;

    return { punch.x * scale * mult, punch.y * scale * mult, 0.f };
}

Vector3 get_view(uintptr_t pawn) {
    if (g_client) {
        const uintptr_t input = g_mem.read<uintptr_t>(
            g_client + offsets::client::dwCSGOInput);
        if (input) {
            const Vector3 v = g_mem.read<Vector3>(
                input + offsets::csgo_input::m_v_angle);
            if (v.finite()) return v;
        }
    }

    if (pawn) {
        const Vector3 v = g_mem.read<Vector3>(pawn + offsets::player_pawn::v_angle);
        if (v.finite()) return v;
    }

    return {};
}

} // namespace

float Aimbot::step_dt() {
    using namespace std::chrono;

    const long long now =
        duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();

    if (m_last_ms == 0) {
        m_last_ms = now;
        return kMinDt;
    }

    const long long delta = now - m_last_ms;
    m_last_ms = now;

    const float dt = static_cast<float>(delta) / 1000.f;
    return std::clamp(dt, kMinDt, kMaxDt);
}

bool Aimbot::pick(const std::vector<Entity>& entities,
                  const LocalPlayer& local,
                  Vector3& out_bone,
                  float& out_distance) {
    const Vector3 eye    = local.eye();
    const Vector3 angles = local.angles();
    if (!eye.finite() || !angles.finite()) return false;

    float best_fov = g_aimcfg.fov;
    bool  found    = false;

    for (const Entity& e : entities) {
        if (!e.valid() || !e.alive() || e.dormant()) continue;
        if (g_aimcfg.team_check && !local.is_enemy(e)) continue;

        const int hp = e.health();
        if (hp <= 0) continue;
        if (static_cast<float>(hp) < g_aimcfg.min_health) continue;

        Vector3 bone = e.bone_pos(g_aimcfg.bone);

        // A failed bone probe returns a zeroed vector, which is finite and would
        // otherwise aim at the world origin. Fall back to head height over the
        // origin: a body-level lock beats no lock at all while the chain is
        // still being re-derived.
        if (!bone.finite() || zero_vec(bone)) {
            const Vector3 base = e.origin();
            if (!base.finite() || zero_vec(base)) continue;
            bone = { base.x, base.y, base.z + 64.f };
        }

        const float dist = gmath::distance(bone, eye);
        if (dist <= 0.f || dist > g_aimcfg.max_distance) continue;

        const float f = gmath::fov(angles, gmath::calc_angle(eye, bone));
        if (f >= best_fov) continue;

        // Visibility gate. Evaluated after the FOV test so only candidates that
        // would actually displace the current best pay for the extra reads, and
        // before the assignment so an occluded target never becomes the best.
        // `wallbang` keeps the target: a shot through a wall is a choice, not a
        // bug, and the config names it.
        if (g_aimcfg.wall_check && !g_aimcfg.wallbang) {
            const wall::Verdict v = wall::check(local.pawn(), e.pawn(),
                                                g_aimcfg.wall_mode);
            if (!v.visible) continue;
        }

        best_fov     = f;
        out_bone     = bone;
        out_distance = dist;
        found        = true;
    }

    return found;
}

void Aimbot::run(const std::vector<Entity>& entities,
                 const LocalPlayer& local,
                 float server_time) {
    (void)server_time;
    m_has_target = false;

    if (!g_aimcfg.enabled || !local.valid()) {
        fire_hold(false);
        m_last_ms = 0;
        return;
    }
    if (g_aimcfg.on_key && !key_down(g_aimcfg.key)) {
        fire_hold(false);
        m_last_ms = 0;
        return;
    }

    Vector3 bone{};
    float   dist = 0.f;
    if (!pick(entities, local, bone, dist)) {
        fire_hold(false);
        return;
    }

    const Vector3 eye = local.eye();
    if (!eye.finite()) {
        fire_hold(false);
        return;
    }

    Vector3 wanted = gmath::calc_angle(eye, bone);
    if (!wanted.finite()) {
        fire_hold(false);
        return;
    }

    // Recoil compensation: subtract the punch the engine already applied twice —
    // the stored angle is half the actual kick.
    const int shots = local.entity().shots_fired();
    if (shots > 1) {
        const Vector3 punch = aim_punch(local.pawn(), shots,
                                        (g_aimcfg.rcs_x + g_aimcfg.rcs_y) * 0.5f);
        wanted.x -= punch.x;
        wanted.y -= punch.y;
    }
    gmath::clamp_angles(wanted);

    Vector3 current = get_view(local.pawn());
    if (!current.finite()) {
        fire_hold(false);
        return;
    }

    const float dt = step_dt();

    Vector3 next;
    if (g_aimcfg.smooth <= 1.0001f) {
        next = wanted;
    } else {
        // Exponential approach: the fraction of the remaining delta covered is a
        // function of elapsed time, not of frame count. A frame-rate dependent
        // step would aim at different speeds on different machines.
        const float alpha = std::clamp(1.f - std::exp(-dt * g_aimcfg.smooth), 0.f, 1.f);

        next.x = current.x + gmath::angle_delta_pitch(wanted.x, current.x) * alpha;
        next.y = gmath::normalize_yaw(
            current.y + gmath::angle_delta_yaw(wanted.y, current.y) * alpha);
        next.z = 0.f;
    }
    gmath::clamp_angles(next);

    if (!next.finite()) {
        fire_hold(false);
        return;
    }

    set_view(next, local.pawn());

    m_target_angles = wanted;
    m_last_angles   = next;
    m_has_target    = true;

    if (g_aimcfg.auto_fire) {
        // Residual measured after the write: the question is whether the
        // crosshair is on the target now, not whether it started there.
        fire_hold(gmath::fov(next, wanted) < 1.5f);
    } else {
        fire_hold(false);
    }
}
