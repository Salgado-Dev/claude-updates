// src/game/globals.hpp
// Process-wide state. One definition site (globals.cpp), extern everywhere else.
#pragma once

#include <cstdint>
#include <mutex>
#include <vector>

#include "entity.hpp"

// client.dll base, resolved once at attach.
extern uintptr_t g_client;

struct WorldSnapshot {
    std::mutex          mtx;
    std::vector<Entity> entities;
    Entity              local;
    Matrix4x4           view_matrix{};
    Vector3             local_eye{};
    Vector3             local_origin{};
    Vector3             local_angles{};
    float               server_time{ 0.f };
    int                 screen_w{ 0 };
    int                 screen_h{ 0 };
    bool                valid{ false };
};

extern WorldSnapshot g_world;

// Reads g_client + dwGlobalVars -> curtime. Returns 0.f on failure.
float current_time();
