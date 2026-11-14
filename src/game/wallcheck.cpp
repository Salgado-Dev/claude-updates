// src/game/wallcheck.cpp
#include "wallcheck.hpp"

#include "entity.hpp"
#include "globals.hpp"
#include "layout.hpp"

#include "../process/memory.hpp"
#include "../process/offsets.hpp"

namespace wall {

namespace {

bool spotted_by(uintptr_t target_pawn, int slot) {
    if (!layout::plausible(target_pawn) || slot < 0) return false;

    const uintptr_t base = target_pawn +
                           offsets::spotted::m_entitySpottedState +
                           offsets::spotted::m_bSpottedByMask;

    const uint32_t mask = g_mem.read<uint32_t>(base + (slot < 32 ? 0u : 4u));
    const int      bit  = slot < 32 ? slot : slot - 32;
    return ((mask >> bit) & 1u) != 0;
}

bool in_range(int index) {
    return index > 0 && index < 0x8000;
}

} // namespace

int crosshair_index(uintptr_t local_pawn) {
    if (!layout::plausible(local_pawn)) return 0;

    const int idx = g_mem.read<int>(local_pawn + offsets::pawn_cs::m_iIDEntIndex);
    return in_range(idx) ? idx : 0;
}

Verdict check(uintptr_t local_pawn, uintptr_t target_pawn, int mode) {
    if (mode <= off) return { true, true, "off" };
    if (!layout::plausible(local_pawn))  return { false, false, "no local pawn" };
    if (!layout::plausible(target_pawn)) return { false, true,  "no target" };

    if (mode == crosshair || mode == strict) {
        const int idx = crosshair_index(local_pawn);
        if (!idx) return { false, false, "crosshair unreadable" };

        // The field holds an entity index, so resolving it gives the entity the
        // trace landed on — for a player that is the pawn, not the controller.
        const uintptr_t hit = entity_list::resolve_handle(entity_list::list_root(), idx);
        const bool under = (hit == target_pawn);

        if (mode == crosshair)
            return under ? Verdict{ true, true, "crosshair" }
                         : Verdict{ false, true, "not under crosshair" };

        if (!under) return { false, true, "not under crosshair" };

        const int slot = layout::local_index();
        if (slot <= 0) return { false, false, "local slot unknown" };

        return spotted_by(target_pawn, slot)
            ? Verdict{ true, true, "crosshair+spotted" }
            : Verdict{ false, true, "not spotted" };
    }

    const int slot = layout::local_index();
    if (slot <= 0) return { false, false, "local slot unknown" };

    return spotted_by(target_pawn, slot)
        ? Verdict{ true, true, "spotted" }
        : Verdict{ false, true, "not spotted" };
}

} // namespace wall
