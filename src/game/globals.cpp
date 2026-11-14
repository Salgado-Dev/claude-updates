// src/game/globals.cpp
#include "globals.hpp"

#include "../process/memory.hpp"
#include "../process/offsets.hpp"

uintptr_t     g_client{ 0 };
WorldSnapshot g_world;

float current_time() {
    if (!g_client) return 0.f;

    const uintptr_t vars = g_mem.read<uintptr_t>(g_client + offsets::client::dwGlobalVars);
    if (!vars) return 0.f;

    const float t = g_mem.read<float>(vars + offsets::globals::curtime);
    return (t > 0.f && t < 1e7f) ? t : 0.f;
}
