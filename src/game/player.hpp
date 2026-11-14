// src/game/player.hpp
// Thin facade over the local controller + pawn: the only place that knows how
// "me" differs from "everyone else".
#pragma once

#include "entity.hpp"

class LocalPlayer {
public:
    explicit LocalPlayer(uintptr_t controller) : m_entity(controller) {}

    bool      valid()  const { return m_entity.valid() && m_entity.alive(); }
    Entity    entity() const { return m_entity; }
    uintptr_t pawn()   const { return m_entity.pawn(); }

    Vector3   origin() const { return m_entity.origin(); }
    Vector3   eye()    const { return m_entity.eye_pos(); }
    Vector3   angles() const;
    Vector3   punch()  const { return m_entity.aim_punch(); }

    int       team()   const { return m_entity.team(); }
    int       health() const { return m_entity.health(); }
    int       flags()  const { return m_entity.flags(); }

    bool      on_ground() const { return (m_entity.flags() & flags::on_ground) != 0; }
    bool      can_shoot() const;
    bool      is_enemy(const Entity& other) const;

private:
    Entity m_entity;
};

// Reads the controller pointer straight out of client.dll.
LocalPlayer local_player();
