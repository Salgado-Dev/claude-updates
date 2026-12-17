// src/features/skinchanger.hpp
// Writes fallback paint fields, econ attributes and the RegenerateWeaponSkins
// compare patch onto weapon entities. External writes only — no engine callbacks,
// no material patching.
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <map>
#include <mutex>
#include <vector>

#include "../game/player.hpp"

struct SkinConfig {
    bool  enabled        = false;
    int   paint_kit      = 0;      // default kit for weapons with no override
    int   seed           = 0;
    float wear           = 0.01f;
    int   stat_trak      = -1;
    int   entity_quality = 3;      // legacy config field, quality is derived on write

    // Item definition index -> paint kit. Per-weapon overrides win over
    // paint_kit, which is what makes a loadout out of one config.
    std::map<int, int> per_weapon;
};

inline SkinConfig        g_skincfg;
inline std::mutex        g_skincfg_mtx;  // guards g_skincfg (render thread writes, game thread reads)

class SkinChanger {
public:
    void run(const LocalPlayer& local);

    // Any thread. Forces the next run() to rewrite every weapon instead of
    // diffing, which is what makes a click in the menu land on the next tick
    // even when the kit id happens to be the one already bound.
    void request_refresh() { m_refresh.store(true, std::memory_order_relaxed); }

    // Menu edits g_skincfg under g_skincfg_mtx; run() snapshots it.
private:
    // Snapshot of g_skincfg taken at the start of each run() under g_skincfg_mtx.
    SkinConfig m_cfg;

    struct AttrBackup {
        int      index{ 0 };
        uint16_t def{ 0 };
        float    value{ 0.f };
        float    initial{ 0.f };
    };

    struct Applied {
        int       target_def{ 0 };           // knife definition we swapped to, 0 = none
        int       kit{ 0 };
        int       seed{ 0 };
        float     wear{ 0.f };
        int       stat{ -1 };
        int       quality{ 0 };

        bool      attrs_owned{ false };      // block came from remote_alloc
        uintptr_t attr_block{ 0 };
        bool      attrs_in_place{ false };   // edited a game-owned attribute list
        uintptr_t attr_list_elems{ 0 };
        int       attr_list_size{ 0 };
        std::vector<AttrBackup> backup;      // originals for in-place restore

        bool      def_swapped{ false };
        int       original_def{ 0 };
        bool      original_account_valid{ false };
        uint32_t  original_account{ 0 };
    };

    struct WeaponRef {
        uintptr_t weapon{ 0 };
        int       def{ 0 };
    };

    int  resolve_kit(int def_index) const;
    void gather_weapons(const LocalPlayer& local, std::vector<WeaponRef>& out) const;

    void reset_process_state();
    bool ensure_regen_patch();
    bool ensure_legacy();
    void sync_legacy();
    void restore_patch_and_convar();
    void flush_regen(std::chrono::steady_clock::time_point now, bool immediate);
    bool any_legacy_configured() const;

    void apply_weapon(uintptr_t weapon, int target_def, int kit, Applied& st);
    void restore_weapon(uintptr_t weapon, Applied& st);
    void apply_attributes(uintptr_t item, int kit, int seed, float wear, Applied& st);
    void remove_attributes(uintptr_t item, Applied& st);
    bool update_in_place(uintptr_t elements, int count, int kit, int seed, float wear,
                         std::vector<AttrBackup>* backup) const;
    bool attributes_healthy(uintptr_t item, const Applied& st) const;
    bool weapon_drifted(uintptr_t weapon, const Applied& st) const;
    bool refresh_model(uintptr_t weapon, uintptr_t item);
    void ensure_weapon_fns();
    void refresh_visuals(uintptr_t weapon, int kit);
    void observe_attr_vtable(uintptr_t item);

    std::atomic<bool> m_refresh{ false };

    // Process-local state, reset when client.dll base or pid changes.
    uintptr_t m_client{ 0 };
    size_t    m_client_size{ 0 };
    uint32_t  m_pid{ 0 };

    uintptr_t m_regen{ 0 };
    bool      m_regen_patched{ false };
    int       m_regen_misses{ 0 };
    bool      m_regen_gave_up{ false };
    bool      m_warned_regen_patch{ false };
    std::chrono::steady_clock::time_point m_last_regen_try{};

    bool      m_setmodel_done{ false };
    uintptr_t m_setmodel{ 0 };

    bool      m_legacy_done{ false };
    uintptr_t m_legacy_value{ 0 };
    int       m_legacy_original{ 0 };
    bool      m_legacy_overridden{ false };

    uintptr_t m_attr_vtable{ 0 };
    std::map<uintptr_t, Applied> m_applied;

    bool      m_regen_pending{ false };
    std::chrono::steady_clock::time_point m_last_regen{};
    std::chrono::steady_clock::time_point m_last_poll{};
    bool      m_have_poll{ false };

    bool m_warned_regen_call{ false };

    // Direct per-weapon econ update functions (signature-resolved).
    bool      m_weapon_fns_done{ false };
    uintptr_t m_fn_econ_update{ 0 };    // C_EconEntity::PostDataUpdate(this, int)
    uintptr_t m_fn_composite{ 0 };      // composite_material(weapon+owner, bool)
    uintptr_t m_fn_update_skin{ 0 };    // update_skin(weapon, bool)
    uintptr_t m_fn_invalidate{ 0 };     // invalidate(item_view)
    uintptr_t m_fn_mesh_group{ 0 };     // set_mesh_group(scene_node, uint64_t)
    uintptr_t m_composite_owner_off{ 0x608 };
    bool      m_warned_weapon_fns{ false };
};

inline SkinChanger g_skinchanger;
