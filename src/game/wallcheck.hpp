// src/game/wallcheck.hpp
// Visibility gate for aim and trigger.
//
// CS2 is not traced here: an external process has no access to the collision
// bvh, and a hand-rolled ray against entity boxes reports "clear" through every
// wall on the map. What the client already publishes is better than a guess:
//
//   m_iIDEntIndex        the entity the engine's own crosshair trace resolved
//                        this frame. It only ever names an entity whose hitbox is
//                        under the crosshair and unoccluded, which is the same
//                        visibility answer the player's own aim gets.
//   m_bSpottedByMask     per-observer bitmask the server keeps for radar and
//                        sound cues. Bit N is set while observer slot N sees the
//                        pawn.
//
// Both fail closed: an unreadable field reports "not visible", because the one
// wrong answer here is a shot through a wall.
#pragma once

#include <cstdint>

namespace wall {

enum Mode : int {
    off       = 0,
    crosshair = 1,   // engine crosshair trace
    spotted   = 2,   // server spotted mask for the local slot
    strict    = 3,   // both must agree
};

struct Verdict {
    bool        visible{ true };
    bool        known{ true };      // false when the signal could not be read
    const char* why{ "off" };
};

// Entity index the crosshair is over, or 0 when unset/unreadable.
int crosshair_index(uintptr_t local_pawn);

// The gate. `local_pawn` is the observer, `target_pawn` the candidate.
Verdict check(uintptr_t local_pawn, uintptr_t target_pawn, int mode);

} // namespace wall
