// src/game/entity.hpp
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "../process/memory.hpp"
#include "../process/offsets.hpp"

struct Vector3 {
    float x{ 0.f }, y{ 0.f }, z{ 0.f };

    Vector3 operator-(const Vector3& o) const { return { x - o.x, y - o.y, z - o.z }; }
    Vector3 operator+(const Vector3& o) const { return { x + o.x, y + o.y, z + o.z }; }
    Vector3 operator*(float s)          const { return { x * s, y * s, z * s }; }

    float   length()   const;
    float   length2d() const;
    float   dot(const Vector3& o) const;
    Vector3 normalize() const;
    bool    finite() const;
};

struct Vector2 {
    float x{ 0.f }, y{ 0.f };
};

// Source 2 / D3D convention: row-major, translation in row 3.
struct Matrix4x4 {
    float m[4][4]{};
};

// CTransform layout from CS2's CModelState bone array.
struct BoneData {
    float pos[3];
    float scale;
    float rot[4];
};

class Entity {
public:
    Entity() = default;
    explicit Entity(uintptr_t controller) : m_controller(controller) {}

    bool valid() const;
    bool alive() const;
    bool dormant() const;
    bool teammate_of(const Entity& other) const;

    uintptr_t   controller() const { return m_controller; }
    uintptr_t   pawn()       const;

    int         health()  const;
    int         armor()   const;
    int         team()    const;
    int         flags()   const;
    std::string name()    const;

    bool  scoped()      const;
    bool  defusing()    const;
    bool  has_defuser() const;
    bool  has_helmet()  const;
    float flash_alpha() const;

    Vector3 origin()   const;
    Vector3 eye_pos()  const;
    Vector3 velocity() const;
    Vector3 angles()   const;
    Vector3 aim_punch() const;
    int     shots_fired() const;
    Vector3 bone_pos(int bone) const;

    uintptr_t weapon()      const;
    int       weapon_id()   const;
    int       clip()        const;
    int       reserve()     const;

    // Weapon readiness is tick based in CS2: there is no m_flNextPrimaryAttack
    // float any more, only m_nNextPrimaryAttackTick against the controller's
    // m_nTickBase.
    int       weapon_tick() const;
    int       tick_base()   const;

private:
    uintptr_t scene() const;

    uintptr_t m_controller{ 0 };
};

// Single source of truth for the CS2 entity-list walk. Used by every caller.
namespace entity_list {
    uintptr_t resolve_handle(uintptr_t list_root, uint32_t handle);
    uintptr_t resolve_index(uintptr_t list_root, int index);
    uintptr_t list_root();
    int       max_index();

    // Roster: the controllers found by a deep scan, cached and refreshed on a
    // timer. Re-scanning every pass costs thousands of reads for a set that
    // changes on the order of seconds.
    void                          refresh(uintptr_t list_root);
    const std::vector<uintptr_t>& controllers();
}
