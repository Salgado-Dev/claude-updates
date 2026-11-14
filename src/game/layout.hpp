// src/game/layout.hpp
// Runtime layout probe.
//
// Three numbers are not in any schema dump and move between builds:
//
//   entity_list::entry_stride   sizeof(CEntityIdentity) — 0x70, 0x78 or 0x80
//   skeleton::bone_array        CModelState -> CTransform[]
//   skeleton::bone_stride       sizeof(CTransform)
//
// Guessing any of them does not crash: the entity list resolves every slot to a
// neighbouring struct and health reads as zero, or bones read as garbage and the
// ESP draws lines into the sky. So they are measured against invariants that only
// a real value can satisfy, once per attach.
#pragma once

#include <cstdint>

#include "entity.hpp"

namespace layout {

struct Report {
    bool      detected{ false };
    bool      local_known{ false };
    int       local_index{ 0 };
    int       pawns{ 0 };
    uintptr_t entry_stride{ 0 };
    bool      bones{ false };
    uintptr_t model_state{ 0 };
    uintptr_t bone_array{ 0 };
    uintptr_t bone_stride{ 0 };
};

const Report& report();

// A pointer that can plausibly live in the target's user address space.
bool plausible(uintptr_t p);

// A coordinate a live player can actually stand at. Rejects NaN, the world
// origin and the subnormal magnitudes an unset network field reads as.
bool sane_origin(const Vector3& v);

// Resolve the entry stride and the local pawn's entity-list slot.
// Cached on the local pawn address: a reconnect or a map change re-runs it.
void detect();

// Confirm or correct the bone chain once detect() has a reference pawn.
void probe_bones();

// Entity-list slot of the local pawn, 0 when not yet resolved. The spotted mask
// is indexed by this, so it is a prerequisite for wall::Mode::spotted.
int local_index();

} // namespace layout
