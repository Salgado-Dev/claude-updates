// src/features/skinchanger.hpp
// Writes fallback paint attributes onto weapon entities. External writes only —
// no engine callbacks, no material patching.
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>

#include "../game/player.hpp"

struct SkinConfig {
    bool  enabled        = false;
    int   paint_kit      = 0;      // default kit for weapons with no override
    int   seed           = 0;
    float wear           = 0.01f;
    int   stat_trak      = -1;
    int   entity_quality = 3;      // 3 = unusual, 4 = normal

    // Item definition index -> paint kit. Per-weapon overrides win over
    // paint_kit, which is what makes a loadout out of one config.
    std::map<int, int> per_weapon;
};

inline SkinConfig g_skincfg;

class SkinChanger {
public:
    void run(const LocalPlayer& local);

    // Any thread. Forces the next run() to rewrite every weapon instead of
    // diffing, which is what makes a click in the menu land on the next tick
    // even when the kit id happens to be the one already bound.
    void request_refresh() { m_refresh.store(true, std::memory_order_relaxed); }

private:
    int  resolve_kit(int def_index) const;
    int  def_of(uintptr_t weapon) const;

    // The weapon in hand plus every weapon in the roster, each with its def.
    void for_each_weapon(const LocalPlayer& local,
                         const std::function<void(uintptr_t, int)>& fn);

    void apply_one(uintptr_t weapon, int def, int kit);
    void restore_one(uintptr_t weapon, int def);

    struct Applied {
        int   kit{ 0 };
        int   seed{ 0 };
        int   stat{ -1 };
        int   quality{ 3 };
        float wear{ 0.f };

        bool operator==(const Applied& o) const {
            return kit == o.kit && seed == o.seed && stat == o.stat &&
                   quality == o.quality && wear == o.wear;
        }
    };

    std::atomic<bool> m_refresh{ false };
    Applied  m_last{};
    uintptr_t m_active{ 0 };
    bool     m_armed{ false };
    std::chrono::steady_clock::time_point m_last_write{};
};

inline SkinChanger g_skinchanger;
