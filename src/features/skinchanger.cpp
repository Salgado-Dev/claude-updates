// src/features/skinchanger.cpp
#include "skinchanger.hpp"

#include <algorithm>

#include "../game/entity.hpp"
#include "../game/paintkits.hpp"
#include "../process/memory.hpp"
#include "../process/offsets.hpp"

namespace {

constexpr int kMaxRoster = 64;   // CNetworkUtlVectorBase for a player tops out far below

// C_NetworkUtlVectorBase<T>: int32 size at +0x00, T* data at +0x08.
constexpr uintptr_t kVectorSize = 0x00;
constexpr uintptr_t kVectorData = 0x08;

// The client re-syncs econ data on round start, respawn and pickup, and there is
// no callback for any of that from outside. Re-writing on a slow cadence heals
// it without turning the reader into a busy loop.
constexpr auto kRewriteEvery = std::chrono::milliseconds(100);

uintptr_t item_view(uintptr_t weapon) {
    const uintptr_t attr = g_mem.read<uintptr_t>(weapon + offsets::econ::m_AttributeManager);
    if (!attr) return 0;

    return attr + offsets::econ_item::m_Item;
}

// The definition index an econ entity's item view reports, or 0 when the entity
// has no readable attribute container. Used as a validity gate before touching
// anything that might not be an econ entity.
int econ_def_of(uintptr_t entity) {
    if (!entity) return 0;

    const uintptr_t attr = g_mem.read<uintptr_t>(entity + offsets::econ::m_AttributeManager);
    if (!attr) return 0;

    return static_cast<int>(
        g_mem.read<uint16_t>(attr + offsets::econ_item::m_Item +
                             offsets::econ_item::m_iItemDefinitionIndex));
}

// The first-person model hangs off the world weapon as a separate graph. It only
// carries fallback attributes when it is itself an econ entity — a plain
// C_BaseAnimGraph has no attribute container at 0x1290, and writing an econ
// offset into it would land in its animation state. Gate on the item definition
// matching the world weapon, so the write only happens on a real econ copy.
uintptr_t viewmodel_of(uintptr_t weapon, int def) {
    if (!weapon || def <= 0) return 0;

    const uint32_t handle =
        g_mem.read<uint32_t>(weapon + offsets::econ::m_hViewmodelAttachment);
    if (!handle) return 0;

    const uintptr_t vm = entity_list::resolve_handle(entity_list::list_root(), handle);
    if (!vm || vm == weapon) return 0;

    return econ_def_of(vm) == def ? vm : 0;
}

// Paint one weapon and, when it exists, its first-person twin.
void write_kit(uintptr_t weapon, int def, int kit) {
    if (!weapon) return;

    const uintptr_t item = item_view(weapon);
    if (!item) return;

    // The fallback block lives on C_EconEntity, not on the item view inside its
    // attribute container — writing it off `item` lands 0x12E0 bytes past the
    // entity into unrelated memory.
    g_mem.write<int>(weapon + offsets::econ::m_nFallbackPaintKit, kit);
    g_mem.write<int>(weapon + offsets::econ::m_nFallbackSeed,     g_skincfg.seed);
    g_mem.write<float>(weapon + offsets::econ::m_flFallbackWear,  g_skincfg.wear);

    g_mem.write<int>(weapon + offsets::econ::m_nFallbackStatTrak,
                     g_skincfg.stat_trak >= 0 ? g_skincfg.stat_trak : -1);

    g_mem.write<int>(item + offsets::econ_item::m_iEntityQuality, g_skincfg.entity_quality);

    // Item id high = -1 marks the item as clientside, which is what makes the
    // client read the fallback block instead of the inventory item. Without it
    // the fallback paint is written and then ignored.
    g_mem.write<uint32_t>(item + offsets::econ_item::m_iItemIDHigh, 0xFFFFFFFFu);

    const uintptr_t vm = viewmodel_of(weapon, def);
    if (!vm) return;

    const uintptr_t vm_item = item_view(vm);
    if (!vm_item) return;

    g_mem.write<int>(vm + offsets::econ::m_nFallbackPaintKit, kit);
    g_mem.write<int>(vm + offsets::econ::m_nFallbackSeed,     g_skincfg.seed);
    g_mem.write<float>(vm + offsets::econ::m_flFallbackWear,  g_skincfg.wear);
    g_mem.write<int>(vm + offsets::econ_item::m_iEntityQuality, g_skincfg.entity_quality);
    g_mem.write<uint32_t>(vm_item + offsets::econ_item::m_iItemIDHigh, 0xFFFFFFFFu);
}

// Back to the inventory item: paint cleared, id high returned to 0.
void clear_kit(uintptr_t weapon, int def) {
    if (!weapon) return;

    const uintptr_t item = item_view(weapon);
    if (!item) return;

    g_mem.write<int>(weapon + offsets::econ::m_nFallbackPaintKit, 0);
    g_mem.write<int>(weapon + offsets::econ::m_nFallbackSeed,     0);
    g_mem.write<float>(weapon + offsets::econ::m_flFallbackWear,  0.f);
    g_mem.write<int>(weapon + offsets::econ::m_nFallbackStatTrak, -1);

    g_mem.write<uint32_t>(item + offsets::econ_item::m_iItemIDHigh, 0u);

    const uintptr_t vm = viewmodel_of(weapon, def);
    if (!vm) return;

    const uintptr_t vm_item = item_view(vm);
    if (!vm_item) return;

    g_mem.write<int>(vm + offsets::econ::m_nFallbackPaintKit, 0);
    g_mem.write<int>(vm + offsets::econ::m_nFallbackSeed,     0);
    g_mem.write<float>(vm + offsets::econ::m_flFallbackWear,  0.f);
    g_mem.write<uint32_t>(vm_item + offsets::econ_item::m_iItemIDHigh, 0u);
}

// A kit only renders on the weapons its line in res/paintkits.txt lists. A
// global default applied to the wrong gun shows as a purple checker, so it is
// dropped instead.
bool kit_fits(int kit, int def) {
    for (int i = 0, n = paintkits::count(); i < n; ++i) {
        if (paintkits::id_at(i) != kit) continue;
        return paintkits::matches(i, def);
    }
    return true;   // not in the table: let the game decide
}

} // namespace

int SkinChanger::resolve_kit(int def_index) const {
    const auto it = g_skincfg.per_weapon.find(def_index);
    if (it != g_skincfg.per_weapon.end()) return it->second;
    return g_skincfg.paint_kit;
}

int SkinChanger::def_of(uintptr_t weapon) const {
    const uintptr_t item = item_view(weapon);
    if (!item) return 0;

    return static_cast<int>(
        g_mem.read<uint16_t>(item + offsets::econ_item::m_iItemDefinitionIndex));
}

void SkinChanger::for_each_weapon(const LocalPlayer& local,
                                  const std::function<void(uintptr_t, int)>& fn) {
    const uintptr_t pawn   = local.pawn();
    const uintptr_t active = local.entity().weapon();

    if (active) {
        const int def = def_of(active);
        if (def > 0) fn(active, def);
    }

    const uintptr_t services = pawn
        ? g_mem.read<uintptr_t>(pawn + offsets::player_pawn::m_pWeaponServices)
        : 0;
    if (!services) return;

    const int count = std::clamp(g_mem.read<int>(services + kVectorSize), 0, kMaxRoster);
    const uintptr_t data = g_mem.read<uintptr_t>(services + kVectorData);
    if (count <= 0 || !data) return;

    for (int i = 0; i < count; ++i) {
        const uint32_t handle = g_mem.read<uint32_t>(data + static_cast<uintptr_t>(i) * 4);
        if (!handle) continue;

        const uintptr_t weapon = entity_list::resolve_handle(
            entity_list::list_root(), handle);
        if (!weapon || weapon == active) continue;

        const int def = def_of(weapon);
        if (def > 0) fn(weapon, def);
    }
}

void SkinChanger::apply_one(uintptr_t weapon, int def, int kit) {
    write_kit(weapon, def, kit);
}

void SkinChanger::restore_one(uintptr_t weapon, int def) {
    clear_kit(weapon, def);
}

void SkinChanger::run(const LocalPlayer& local) {
    const bool forced = m_refresh.exchange(false, std::memory_order_relaxed);

    if (!g_skincfg.enabled || !local.valid()) {
        // Disabling has to undo the last write, otherwise the gun keeps the skin
        // it was last given until the entity is rebuilt.
        if (m_armed && local.valid()) {
            for_each_weapon(local, [this](uintptr_t weapon, int def) {
                restore_one(weapon, def);
            });
        }

        m_last   = Applied{};
        m_active = 0;
        m_armed  = false;
        return;
    }

    Applied next;
    next.kit     = g_skincfg.paint_kit;
    next.seed    = g_skincfg.seed;
    next.stat    = g_skincfg.stat_trak;
    next.quality = g_skincfg.entity_quality;
    next.wear    = g_skincfg.wear;

    const uintptr_t active = local.entity().weapon();
    const auto now = std::chrono::steady_clock::now();

    const bool changed = !m_armed || active != m_active || !(next == m_last);
    const bool due     = forced || changed || (now - m_last_write) >= kRewriteEvery;

    if (!due) return;

    // A forced pass is a menu click: clear first, then paint. That makes the
    // "No Skin" tile and a kit swap land in the same tick instead of layering
    // the new kit on top of the old one.
    if (forced) {
        for_each_weapon(local, [this](uintptr_t weapon, int def) { restore_one(weapon, def); });
    }

    for_each_weapon(local, [this](uintptr_t weapon, int def) {
        int kit = resolve_kit(def);
        if (kit <= 0) return;                 // nothing bound: leave the item alone
        if (!kit_fits(kit, def)) return;      // wrong gun for that kit: no paint

        apply_one(weapon, def, kit);
    });

    m_last       = next;
    m_active     = active;
    m_last_write = now;
    m_armed      = true;
}
