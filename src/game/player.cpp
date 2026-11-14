// src/game/player.cpp
#include "player.hpp"
#include "globals.hpp"

#include "../process/memory.hpp"
#include "../process/offsets.hpp"

LocalPlayer local_player() {
    if (!g_client) return LocalPlayer(0);
    const uintptr_t controller = g_mem.read<uintptr_t>(
        g_client + offsets::client::dwLocalPlayerController);
    return LocalPlayer(controller);
}

// The local player's real view angles live in client.dll, not on the pawn: the
// pawn copy is what the server last confirmed and lags a full round trip.
Vector3 LocalPlayer::angles() const {
    if (g_client) {
        const Vector3 view = g_mem.read<Vector3>(g_client + offsets::client::dwViewAngles);
        if (view.finite() && (view.x != 0.f || view.y != 0.f)) return view;
    }
    return m_entity.angles();
}

bool LocalPlayer::can_shoot() const {
    if (!valid()) return false;

    const int next  = m_entity.weapon_tick();
    const int now   = m_entity.tick_base();
    if (next <= 0 || now <= 0) return true;   // no clock: do not fabricate a block

    return now >= next;
}

bool LocalPlayer::is_enemy(const Entity& other) const {
    const int mine = team();
    const int theirs = other.team();
    if (mine <= 1 || theirs <= 1) return false;   // unassigned / spectator
    return mine != theirs;
}
