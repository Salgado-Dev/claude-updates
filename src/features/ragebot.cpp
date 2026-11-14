// src/features/ragebot.cpp
#include "ragebot.hpp"

#include <cmath>

#include "../game/bone.hpp"
#include "../game/globals.hpp"
#include "../game/math.hpp"
#include "../process/memory.hpp"
#include "../process/offsets.hpp"

#include <Windows.h>

namespace {

// The input path is the one the client actually applies (see aimbot.cpp);
// writing the mirror alone moves nothing the eye can see.
void set_view(const Vector3& v, uintptr_t pawn) {
    if (g_client) {
        g_mem.write_raw(g_client + offsets::client::dwViewAngles, &v, sizeof(v));

        const uintptr_t input = g_mem.read<uintptr_t>(
            g_client + offsets::client::dwCSGOInput);
        if (input) {
            g_mem.write_raw(input + offsets::csgo_input::m_v_angle, &v, sizeof(v));
        }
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

// Approximate hitbox radii in Hammer units; scaled by hitbox, not by model.
float bone_radius(int bone) {
    switch (bone) {
        case bone_id::head:    return 3.6f;
        case bone_id::neck:    return 2.4f;
        case bone_id::spine_3: return 5.5f;
        case bone_id::spine_2: return 6.0f;
        case bone_id::spine_1: return 6.0f;
        case bone_id::pelvis:  return 6.5f;
        default:               return 4.0f;
    }
}

constexpr float kWeaponSpreadDeg = 0.35f;   // baseline for a rifle, first shot

} // namespace

int Ragebot::estimate_hitchance(float distance, int bone) const {
    if (distance <= 0.f) return 0;
    if (distance > g_ragecfg.max_distance) return 0;

    // Angular size of the hitbox as seen from the eye.
    const float radius = bone_radius(bone);
    const float half_angle_deg =
        std::atan2(radius, distance) * gmath::kRad2Deg;

    if (half_angle_deg <= 0.f) return 0;

    const float ratio = half_angle_deg / (kWeaponSpreadDeg * 0.5f);
    const float pct   = (std::min)(100.f, ratio * 100.f);
    return static_cast<int>(pct);
}

bool Ragebot::evaluate(const Entity& e, const LocalPlayer& local, Candidate& out) const {
    if (!e.valid() || !e.alive() || e.dormant()) return false;
    if (g_ragecfg.team_check && !local.is_enemy(e)) return false;

    const Vector3 eye    = local.eye();
    const Vector3 angles = local.angles();

    bool  any = false;
    float best_score = 1e18f;

    for (int bone : skeleton::kHitScan) {
        const Vector3 p = e.bone_pos(bone);
        if (!p.finite()) continue;

        const float dist = gmath::distance(p, eye);
        if (dist <= 0.f || dist > g_ragecfg.max_distance) continue;

        const float f = gmath::fov(angles, gmath::calc_angle(eye, p));
        if (f > g_ragecfg.fov) continue;

        const int hc = estimate_hitchance(dist, bone);
        if (hc < g_ragecfg.min_hitchance) continue;

        // Score: prefer head, then hitchance, then closeness in angle.
        float score = f + (100.f - static_cast<float>(hc)) * 2.f;
        if (g_ragecfg.prefer_head && bone != bone_id::head)
            score += 40.f;
        if (score >= best_score) continue;

        best_score          = score;
        out.point           = p;
        out.bone            = bone;
        out.hitchance       = hc;
        out.fov             = f;
        out.distance        = dist;
        out.health          = e.health();
        any                 = true;
    }

    return any;
}

void Ragebot::release_click() {
    INPUT up{};
    up.type       = INPUT_MOUSE;
    up.mi.dwFlags = MOUSEEVENTF_LEFTUP;
    SendInput(1, &up, sizeof(INPUT));
}

void Ragebot::run(const std::vector<Entity>& entities,
                  const LocalPlayer& local,
                  float server_time) {
    (void)server_time;
    m_has_target  = false;
    m_bone        = -1;
    m_hitchance   = 0;

    release_click();
    const bool key_ok = !g_ragecfg.on_key || g_ragecfg.key == 0 ||
        (GetAsyncKeyState(g_ragecfg.key) & 0x8000) != 0;

    if (!g_ragecfg.enabled || !local.valid() || !key_ok) {
        return;
    }

    Candidate best{};
    Entity    best_entity{};
    bool      found = false;

    for (const Entity& e : entities) {
        Candidate c{};
        if (!evaluate(e, local, c)) continue;

        // Health first: killing the low-HP player removes a shooter from the fight.
        if (!found || c.health < best.health ||
            (c.health == best.health && c.hitchance > best.hitchance)) {
            best        = c;
            best_entity = e;
            found       = true;
        }
    }

    if (!found || !best_entity.valid()) return;

    // Snap FIRST, then shoot. Mouse movement is what the engine turns into
    // angles: moving the cursor and clicking in the same tick means the click
    // is filed before the angle arrives, so the shot leaves in the old
    // direction. Writing the angle store and then clicking on the next pass
    // puts the crosshair where the target is when the bullet goes.
    if (g_ragecfg.auto_fire && !local.can_shoot()) return;

    Vector3 want = gmath::calc_angle(local.eye(), best.point);
    const int shots = local.entity().shots_fired();
    if (shots > 1) {
        const Vector3 punch = aim_punch(local.pawn(), shots,
                                        (g_ragecfg.rcs_x + g_ragecfg.rcs_y) * 0.5f);
        want.x -= punch.x;
        want.y -= punch.y;
    }
    gmath::clamp_angles(want);

    if (g_ragecfg.smooth > 1.0f)
        want = gmath::smooth(local.angles(), want, g_ragecfg.smooth);

    m_angles      = want;
    m_bone        = best.bone;
    m_hitchance   = best.hitchance;
    m_has_target  = true;

    // Write through the input path, not the mirror: the same store the aimbot
    // writes, so both land when the engine applies them.
    set_view(want, local.pawn());

    if (!g_ragecfg.auto_fire) return;

    INPUT click{};
    click.type       = INPUT_MOUSE;
    click.mi.dwFlags = MOUSEEVENTF_LEFTDOWN | MOUSEEVENTF_LEFTUP;
    SendInput(1, &click, sizeof(INPUT));
}
