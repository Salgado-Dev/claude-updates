// src/features/skinchanger.cpp
#include "skinchanger.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <vector>

#include "../core/log.hpp"
#include "../game/entity.hpp"
#include "../game/globals.hpp"
#include "../game/paintkits.hpp"
#include "../process/memory.hpp"
#include "../process/offsets.hpp"
#include "../process/signatures.hpp"
#include <mutex>

namespace {

constexpr int kMaxRoster = 64;   // CNetworkUtlVectorBase for a player tops out far below

// C_NetworkUtlVectorBase<T>: int32 size at +0x00, T* data at +0x08.
constexpr uintptr_t kVectorSize = 0x00;
constexpr uintptr_t kVectorData = 0x08;

// The client re-syncs econ data on round start, respawn and pickup, and there is
// no callback for any of that from outside. Comparing the live fields on this
// cadence heals it without turning the reader into a busy loop.
constexpr auto kPollEvery = std::chrono::milliseconds(100);
constexpr auto kRegenEvery = std::chrono::milliseconds(80);

// Direct per-weapon econ functions (internal patterns from public refs:
// joeykoch1/neverlose, Batman123n/cs2-skin-changer). Called via remote stubs.
constexpr const char* kPostDataUpdatePattern =
    "48 89 5C 24 08 57 48 83 EC 20 8B DA 48 8B F9 E8 ? ? ? ? F6 C3 01 74 ? 48 8B CF E8 ? ? ? ? C6 87";
constexpr const char* kCompositePattern =
    "48 89 5C 24 10 48 89 6C 24 18 48 89 74 24 20 57 41 56 41 57 48 83 EC 20 44 0F B6 F2 48 8B F9";
constexpr const char* kUpdateSkinPattern =
    "40 55 56 41 57 48 8D 6C 24 ? 48 81 EC ? ? ? ? 48 8B 05 ? ? ? ? 44 0F B6 FA 48 8B F1";
constexpr const char* kMeshGroupPattern =
    "48 89 5C 24 ? 48 89 74 24 ? 57 48 83 EC ? 48 8D 99 ? ? ? ? 48 8B 71";

// RegenerateWeaponSkins signature and patch geometry.
// Multiple patterns because this moves between builds.
constexpr const char* kRegenPatterns[] = {
    "48 83 EC ? E8 ? ? ? ? 48 85 C0 0F 84 ? ? ? ? 48 8B 10",
    "40 53 48 83 EC 20 48 8B D9 E8 ? ? ? ? 48 85 C0 0F 84 ? ? ? ? 48 8B 10",
    "48 89 5C 24 ? 57 48 83 EC 20 48 8B D9 E8 ? ? ? ? 48 85 C0 0F 84",
};
constexpr int kRegenPatternCount = static_cast<int>(sizeof(kRegenPatterns) / sizeof(kRegenPatterns[0]));

// Compare site is searched in a window after the function start (builds shift it).
constexpr uintptr_t kRegenCompareScanMin = 0x20;
constexpr uintptr_t kRegenCompareScanMax = 0xC0;
constexpr uint16_t  kRegenCompareOpcode = 0xBB83;  // cmp dword ptr [rbx+disp32], imm8
constexpr uint8_t   kRegenCompareImm    = 0x00;
constexpr uint16_t  kRegenOriginalWord  = 0x0AA8;  // legacy expected disp32 (informational)
constexpr int       kMaxRegenMisses     = 30;       // keep retrying; builds/signatures drift

constexpr const char* kSetModelPattern =
    "40 53 48 83 EC 20 48 8B D9 4C 8B C2 48 8B 0D ? ? ? ? 48 8D 54 24 40 48 8B 01 "
    "FF 50 60 48 8B 54 24 40 48 8B CB E8 ? ? ? ? 48 83 C4 20 5B C3";

constexpr const char* kLegacyConVar = "weapon_skin_force_legacy";
constexpr const char* kLegacyRegisterPattern = "48 8D 15 ? ? ? ? 48 8D 0D ? ? ? ? E8";
constexpr uintptr_t kConVarRefDataOffset = 0x8;
constexpr uintptr_t kConVarValueOffset   = 0x58;   // 88
constexpr int       kForceLegacyPerPaintKit = 2;

// Fallback item identity (stable, memory-only external path).
constexpr uint64_t kItemId64        = 0xFFFFFFFFFFFFFFFFull;
constexpr uint32_t kItemIdHigh      = 0xFFFFFFFFu;
constexpr uint32_t kItemIdLow       = 0xFFFFFFFFu;
constexpr uint32_t kFallbackAccount = 1u;

struct RemoteCall2 {
    // rcx = a0, rdx = a1, call fn, ret
    // sub rsp,28h; mov rcx,imm64; mov rdx,imm64; mov rax,imm64; call rax; add rsp,28h; ret
    uint8_t code[64];
    size_t size{0};
};

inline RemoteCall2 make_call2(uint64_t a0, uint64_t a1, uint64_t fn) {
    RemoteCall2 c{};
    uint8_t* p = c.code;
    auto emit = [&](auto... bytes){ (( *p++ = static_cast<uint8_t>(bytes) ), ...); };
    auto put64 = [&](uint64_t v){ for(int i=0;i<8;i++) *p++ = static_cast<uint8_t>((v>>(i*8))&0xFF); };
    // sub rsp, 0x28
    emit(0x48,0x83,0xEC,0x28);
    // mov rcx, a0
    emit(0x48,0xB9); put64(a0);
    // mov rdx, a1
    emit(0x48,0xBA); put64(a1);
    // mov rax, fn
    emit(0x48,0xB8); put64(fn);
    // call rax
    emit(0xFF,0xD0);
    // add rsp, 0x28
    emit(0x48,0x83,0xC4,0x28);
    // ret
    emit(0xC3);
    c.size = static_cast<size_t>(p - c.code);
    return c;
}

inline bool call2(uintptr_t fn, uint64_t a0, uint64_t a1, DWORD wait_ms = 250) {
    if (!fn) return false;
    const RemoteCall2 stub = make_call2(a0, a1, static_cast<uint64_t>(fn));
    return g_mem.call_stub(stub.code, stub.size, wait_ms);
}

struct RemoteCall1 {
    uint8_t code[48];
    size_t size{0};
};
inline RemoteCall1 make_call1(uint64_t a0, uint64_t fn) {
    RemoteCall1 c{};
    uint8_t* p = c.code;
    auto emit = [&](auto... bytes){ (( *p++ = static_cast<uint8_t>(bytes) ), ...); };
    auto put64 = [&](uint64_t v){ for(int i=0;i<8;i++) *p++ = static_cast<uint8_t>((v>>(i*8))&0xFF); };
    emit(0x48,0x83,0xEC,0x28);      // sub rsp,28
    emit(0x48,0xB9); put64(a0);      // mov rcx,a0
    emit(0x48,0xB8); put64(fn);      // mov rax,fn
    emit(0xFF,0xD0);                 // call rax
    emit(0x48,0x83,0xC4,0x28);       // add rsp,28
    emit(0xC3);
    c.size = static_cast<size_t>(p-c.code);
    return c;
}
inline bool call1(uintptr_t fn, uint64_t a0, DWORD wait_ms = 250) {
    if (!fn) return false;
    const RemoteCall1 stub = make_call1(a0, static_cast<uint64_t>(fn));
    return g_mem.call_stub(stub.code, stub.size, wait_ms);
}

constexpr int kKnifeDefCT = 42;
constexpr int kKnifeDefT  = 59;
constexpr int kKnifeMin   = 500;
constexpr int kKnifeMax   = 599;

constexpr size_t kAttrBlockSize = 3 * offsets::attr_list::kAttributeSize;  // paint / seed / wear

struct AttrHead {
    int32_t  size{ 0 };
    uint64_t elements{ 0 };
    uint32_t marker{ 0 };
};

inline uintptr_t item_view(uintptr_t weapon) {
    // C_AttributeContainer is embedded in C_EconEntity; m_Item is its inline
    // C_EconItemView. Never dereference m_AttributeManager as a pointer.
    return weapon + offsets::econ::m_AttributeManager + offsets::econ_item::m_Item;
}

inline uintptr_t attr_head_addr(uintptr_t item) {
    return item + offsets::econ_item::m_AttributeList + offsets::attr_list::m_Attributes;
}

int econ_def_of(uintptr_t weapon) {
    if (!weapon) return 0;
    const uintptr_t item = item_view(weapon);
    uint16_t def = 0;
    if (!g_mem.read(item + offsets::econ_item::m_iItemDefinitionIndex, def)) return 0;
    return static_cast<int>(def);
}

bool is_knife(int def) {
    return def == kKnifeDefCT || def == kKnifeDefT || (def >= kKnifeMin && def <= kKnifeMax);
}

// Quality is derived, not chosen: a StatTrak counter means Strange (9), a melee
// definition means Unusual (3), everything else Unique (4).
int fallback_quality(int def, int stat_trak) {
    if (stat_trak >= 0) return 9;
    if (def == kKnifeDefCT || def == kKnifeDefT || (def >= kKnifeMin && def <= 526)) return 3;
    return 4;
}

bool kit_fits(int kit, int def) {
    for (int i = 0, n = paintkits::count(); i < n; ++i) {
        if (paintkits::id_at(i) != kit) continue;
        return paintkits::matches(i, def);
    }
    return true;   // not in the table: let the game decide
}

bool read_head(uintptr_t item, AttrHead& out) {
    const uintptr_t h = attr_head_addr(item);
    if (!g_mem.read(h + offsets::attr_list::kSize, out.size)) return false;
    if (!g_mem.read(h + offsets::attr_list::kElements, out.elements)) return false;
    if (!g_mem.read(h + offsets::attr_list::kAllocMarker, out.marker)) return false;
    return true;
}

// Builds the three CEconItemAttribute entries (size 0x48 each) that make up the
// paint kit / seed / wear vector. Padding stays zero; defs sit at +0x30, value
// at +0x34 and initial value at +0x38.
void build_attr_block(uint8_t (&buf)[kAttrBlockSize], uint64_t vtable, int kit, int seed, float wear) {
    std::memset(buf, 0, sizeof(buf));

    const uint16_t defs[3]{ static_cast<uint16_t>(offsets::attr_list::kAttrPaintKit),
                            static_cast<uint16_t>(offsets::attr_list::kAttrSeed),
                            static_cast<uint16_t>(offsets::attr_list::kAttrWear) };
    const float values[3]{ static_cast<float>(kit), static_cast<float>(seed), wear };

    for (int i = 0; i < 3; ++i) {
        const size_t off = static_cast<size_t>(i) * offsets::attr_list::kAttributeSize;
        std::memcpy(buf + off, &vtable, sizeof(vtable));
        std::memcpy(buf + off + offsets::attr_list::kAttributeDefIndex, &defs[i], sizeof(uint16_t));
        std::memcpy(buf + off + offsets::attr_list::kAttributeValue, &values[i], sizeof(float));
        std::memcpy(buf + off + offsets::attr_list::kAttributeInitial, &values[i], sizeof(float));
    }
}

void put_u64(std::vector<uint8_t>& out, uint64_t v) {
    uint8_t b[8];
    std::memcpy(b, &v, sizeof(b));
    out.insert(out.end(), b, b + sizeof(b));
}

void put_u32(std::vector<uint8_t>& out, uint32_t v) {
    uint8_t b[4];
    std::memcpy(b, &v, sizeof(b));
    out.insert(out.end(), b, b + sizeof(b));
}

// IMAGE-relative call stub for ModelSwap: calls itemView->vtable[16]() to get
// the item definition, then definition->vtable[7]() for its model path, then
// CBaseModelEntity::SetModel(weapon, modelPath). Two null checks skip the call
// when the definition has no model; stack stays 16-byte aligned for both calls.
std::vector<uint8_t> build_model_stub(uintptr_t weapon, uintptr_t item, uintptr_t set_model) {
    std::vector<uint8_t> c;
    c.reserve(72);

    c.insert(c.end(), { 0x48, 0x83, 0xEC, 0x28 });  // sub rsp, 28h
    c.insert(c.end(), { 0x48, 0xB9 });              // mov rcx, item
    put_u64(c, item);
    c.insert(c.end(), { 0x48, 0x8B, 0x01 });        // mov rax, [rcx]
    c.insert(c.end(), { 0xFF, 0x90 });              // call qword ptr [rax+disp32]
    put_u32(c, 16u * 8u);
    c.insert(c.end(), { 0x48, 0x85, 0xC0 });        // test rax, rax
    c.insert(c.end(), { 0x74, 0x27 });              // jz done (39 bytes ahead)
    c.insert(c.end(), { 0x48, 0x8B, 0xC8 });        // mov rcx, rax
    c.insert(c.end(), { 0x48, 0x8B, 0x01 });        // mov rax, [rcx]
    c.insert(c.end(), { 0xFF, 0x50, 0x38 });        // call qword ptr [rax+38h]
    c.insert(c.end(), { 0x48, 0x85, 0xC0 });        // test rax, rax
    c.insert(c.end(), { 0x74, 0x19 });              // jz done (25 bytes ahead)
    c.insert(c.end(), { 0x48, 0x8B, 0xD0 });        // mov rdx, rax
    c.insert(c.end(), { 0x48, 0xB9 });              // mov rcx, weapon
    put_u64(c, weapon);
    c.insert(c.end(), { 0x48, 0xB8 });              // mov rax, setModel
    put_u64(c, set_model);
    c.insert(c.end(), { 0xFF, 0xD0 });              // call rax
    c.insert(c.end(), { 0x48, 0x83, 0xC4, 0x28 });  // add rsp, 28h
    c.insert(c.end(), { 0xC3 });                    // ret
    return c;
}

uintptr_t rip_target(uintptr_t instr, size_t disp_offset, size_t instr_len) {
    int32_t disp = 0;
    if (!g_mem.read(instr + disp_offset, disp)) return 0;
    return instr + instr_len + static_cast<intptr_t>(disp);
}

} // namespace

int SkinChanger::resolve_kit(int def_index) const {
    const auto it = m_cfg.per_weapon.find(def_index);
    if (it != m_cfg.per_weapon.end()) return it->second;
    return m_cfg.paint_kit;
}

void SkinChanger::gather_weapons(const LocalPlayer& local, std::vector<WeaponRef>& out) const {
    out.clear();

    const uintptr_t pawn   = local.pawn();
    const uintptr_t active = local.entity().weapon();

    const auto add = [&out](uintptr_t weapon) {
        if (!weapon) return;
        for (const WeaponRef& existing : out) {
            if (existing.weapon == weapon) return;
        }
        const int def = econ_def_of(weapon);
        if (def > 0) out.push_back({ weapon, def });
    };

    add(active);

    const uintptr_t services = pawn
        ? g_mem.read<uintptr_t>(pawn + offsets::player_pawn::m_pWeaponServices)
        : 0;
    if (!services) return;

    const uintptr_t vec = services + offsets::weapon_services::m_hMyWeapons;
    const int count = std::clamp(g_mem.read<int>(vec + kVectorSize), 0, kMaxRoster);
    const uintptr_t data = g_mem.read<uintptr_t>(vec + kVectorData);
    if (count <= 0 || !data) return;

    const uintptr_t root = entity_list::list_root();
    for (int i = 0; i < count; ++i) {
        const uint32_t handle = g_mem.read<uint32_t>(data + static_cast<uintptr_t>(i) * 4);
        if (!handle) continue;
        add(entity_list::resolve_handle(root, handle));
    }
}

void SkinChanger::reset_process_state() {
    // Old process or old client.dll image: every pointer and patch flag below
    // belongs to a world that no longer exists. Never write during a reset.
    m_client_size = 0;

    m_regen = 0;
    m_regen_patched = false;
    m_regen_misses = 0;
    m_regen_gave_up = false;
    m_warned_regen_patch = false;
    m_last_regen_try = std::chrono::steady_clock::time_point{};

    m_setmodel_done = false;
    m_setmodel = 0;

    m_legacy_done = false;
    m_legacy_value = 0;
    m_legacy_original = 0;
    m_legacy_overridden = false;

    m_weapon_fns_done = false;
    m_fn_econ_update = 0;
    m_fn_composite = 0;
    m_fn_update_skin = 0;
    m_fn_invalidate = 0;
    m_fn_mesh_group = 0;
    m_composite_owner_off = 0x608;
    m_warned_weapon_fns = false;

    m_attr_vtable = 0;
    m_applied.clear();

    m_regen_pending = false;
    m_last_regen = std::chrono::steady_clock::time_point{};
    m_last_poll = std::chrono::steady_clock::time_point{};
    m_have_poll = false;
    m_warned_regen_call = false;
}

bool SkinChanger::ensure_regen_patch() {
    if (m_regen_patched) return true;
    if (!g_client || m_client_size == 0) return false;

    const auto now = std::chrono::steady_clock::now();
    const auto retry_after = m_regen_gave_up ? std::chrono::seconds(30) : std::chrono::seconds(1);
    if (m_last_regen_try != std::chrono::steady_clock::time_point{} &&
        now - m_last_regen_try < retry_after) {
        return false;
    }
    m_last_regen_try = now;
    if (m_regen_gave_up) {
        // periodic retry - signatures/offsets may settle after load
        m_regen_gave_up = false;
        m_regen_misses = 0;
    }

    if (m_regen == 0) {
        if (m_regen_misses >= kMaxRegenMisses) {
            m_regen_gave_up = true;
            logx::warn("[skin] RegenerateWeaponSkins not found after %d scans - trying fallback writes only",
                       m_regen_misses);
            return false;
        }

        sig::Match hit{};
        for (int i = 0; i < kRegenPatternCount; ++i) {
            hit = sig::find(g_client, m_client_size, sig::Pattern::parse(kRegenPatterns[i]));
            if (hit.ok) {
                logx::info("[skin] RegenerateWeaponSkins pattern[%d] matched at client+0x%llX",
                           i, static_cast<unsigned long long>(hit.address - g_client));
                break;
            }
        }
        if (!hit.ok) {
            ++m_regen_misses;
            if (m_regen_misses >= kMaxRegenMisses) {
                m_regen_gave_up = true;
                logx::warn("[skin] RegenerateWeaponSkins not found after %d scans - trying fallback writes only",
                           m_regen_misses);
            } else {
                logx::info("[skin] RegenerateWeaponSkins scan missed (%d/%d)", m_regen_misses, kMaxRegenMisses);
            }
            return false;
        }
        m_regen = hit.address;
    }

    const uint16_t target_word = static_cast<uint16_t>(
        offsets::econ::m_AttributeManager + offsets::econ_item::m_Item +
        offsets::econ_item::m_AttributeList + offsets::attr_list::m_Attributes);

    // Scan a window for `83 BB <disp32> 00` (cmp dword ptr [rbx+disp32], 0).
    uintptr_t compare_off = 0;
    for (uintptr_t off = kRegenCompareScanMin; off + 6 <= kRegenCompareScanMax; off += 1) {
        uint8_t b[7]{};
        if (!g_mem.read_raw(m_regen + off, b, sizeof(b))) continue;
        if (b[0] == 0x83 && b[1] == 0xBB && b[6] == kRegenCompareImm) {
            compare_off = off;
            break;
        }
    }

    // Fallback to legacy fixed offset if scan missed but bytes still look right.
    if (compare_off == 0) {
        uint16_t opcode = 0;
        if (g_mem.read(m_regen + 0x50, opcode) && opcode == kRegenCompareOpcode) {
            compare_off = 0x50;
        }
    }

    if (compare_off == 0) {
        logx::warn("[skin] RegenerateWeaponSkins compare site not found (window scan) - will call unpatched");
        m_regen_patched = false;
        return false;
    }

    const uintptr_t word_off = compare_off + 2;
    uint16_t word = 0;
    if (!g_mem.read(m_regen + word_off, word)) {
        ++m_regen_misses;
        logx::warn("[skin] RegenerateWeaponSkins patch site unreadable");
        if (m_regen_misses >= kMaxRegenMisses) m_regen_gave_up = true;
        return false;
    }

    if (word == target_word) {
        m_regen_patched = true;
        m_regen_misses = 0;
        m_last_regen_try = std::chrono::steady_clock::time_point{};
        logx::info("[skin] RegenerateWeaponSkins already patched at client+0x%llX (off 0x%llX)",
                   static_cast<unsigned long long>(m_regen - g_client),
                   static_cast<unsigned long long>(compare_off));
        return true;
    }

    logx::info("[skin] RegenerateWeaponSkins compare word 0x%04X -> 0x%04X (off 0x%llX)",
               static_cast<unsigned>(word), static_cast<unsigned>(target_word),
               static_cast<unsigned long long>(compare_off));

    if (!g_mem.write_protected(m_regen + word_off, &target_word, sizeof(target_word))) {
        ++m_regen_misses;
        if (!m_warned_regen_patch) {
            m_warned_regen_patch = true;
            logx::warn("[skin] could not patch RegenerateWeaponSkins (missing PROCESS_VM_OPERATION?) - will call unpatched");
        }
        return false;
    }

    m_regen_patched = true;
    m_regen_misses = 0;
    m_last_regen_try = std::chrono::steady_clock::time_point{};
    logx::info("[skin] RegenerateWeaponSkins patched at client+0x%llX (cmp word 0x%04X -> 0x%04X)",
               static_cast<unsigned long long>(m_regen - g_client),
               static_cast<unsigned>(word),
               static_cast<unsigned>(target_word));
    return true;
}

bool SkinChanger::ensure_legacy() {
    if (m_legacy_done) return m_legacy_value != 0;
    if (!g_client || m_client_size == 0) return false;
    m_legacy_done = true;

    // 1. The convar name string inside client.dll.
    sig::Pattern name_pat;
    for (const char* p = kLegacyConVar; *p; ++p) {
        name_pat.bytes.push_back(static_cast<uint8_t>(*p));
        name_pat.wildcard.push_back(false);
    }
    name_pat.bytes.push_back(0);
    name_pat.wildcard.push_back(false);

    const sig::Match name = sig::find(g_client, m_client_size, name_pat);
    if (!name.ok) {
        logx::warn("[skin] %s string not found in client.dll - legacy kits keep the game default",
                   kLegacyConVar);
        return false;
    }

    // 2. Every convar registration tail, then keep the one whose lea rdx points
    // at that exact string. The adjacent lea rcx lands on the ConVarRef.
    const sig::Pattern reg = sig::Pattern::parse(kLegacyRegisterPattern);
    const std::vector<sig::Match> sites = sig::find_all(g_client, m_client_size, reg, 20000);

    uintptr_t value_addr = 0;
    for (const sig::Match& site : sites) {
        if (rip_target(site.address, 3, 7) != name.address) continue;

        const uintptr_t ref = rip_target(site.address + 7, 3, 7);
        if (!ref) continue;

        uint64_t data = 0;
        if (!g_mem.read(ref + kConVarRefDataOffset, data) || data == 0) continue;

        value_addr = static_cast<uintptr_t>(data) + kConVarValueOffset;
        break;
    }

    if (!value_addr) {
        logx::warn("[skin] %s registration site not found - legacy kits keep the game default",
                   kLegacyConVar);
        return false;
    }

    int original = 0;
    if (!g_mem.read(value_addr, original)) {
        logx::warn("[skin] %s value unreadable", kLegacyConVar);
        return false;
    }

    m_legacy_value = value_addr;
    m_legacy_original = original;
    logx::info("[skin] %s = %d (1 always legacy, 0 never, other per paint kit)",
               kLegacyConVar, original);
    return true;
}

bool SkinChanger::any_legacy_configured() const {
    if (m_cfg.paint_kit > 0 && paintkits::legacy_of(m_cfg.paint_kit)) return true;
    for (const auto& entry : m_cfg.per_weapon) {
        if (entry.second > 0 && paintkits::legacy_of(entry.second)) return true;
    }
    return false;
}

void SkinChanger::sync_legacy() {
    if (!m_legacy_value) return;

    int current = 0;
    if (!g_mem.read(m_legacy_value, current)) return;

    if (m_cfg.enabled && any_legacy_configured()) {
        // The game refuses every legacy mesh while the convar reads 0, before
        // it even looks at the paint kit. Only nudge it when it is actually 0.
        if (!m_legacy_overridden && current == 0) {
            const int per_kit = kForceLegacyPerPaintKit;
            if (g_mem.write(m_legacy_value, per_kit)) {
                m_legacy_overridden = true;
                logx::info("[skin] %s 0 -> %d while a legacy skin is configured",
                           kLegacyConVar, kForceLegacyPerPaintKit);
            }
        }
        return;
    }

    if (m_legacy_overridden) {
        if (current == kForceLegacyPerPaintKit) {
            g_mem.write(m_legacy_value, m_legacy_original);
            logx::info("[skin] %s restored to %d", kLegacyConVar, m_legacy_original);
        }
        m_legacy_overridden = false;
    }
}

void SkinChanger::restore_patch_and_convar() {
    if (m_legacy_overridden && m_legacy_value && g_mem.attached()) {
        g_mem.write(m_legacy_value, m_legacy_original);
        logx::info("[skin] %s restored to %d", kLegacyConVar, m_legacy_original);
    }
    m_legacy_overridden = false;

    // Best-effort restore: only when we know the original word/offset we patched.
    // We don't store the dynamic compare offset, so skip unsafe restore on newer builds.
    m_regen_patched = false;
}

void SkinChanger::flush_regen(std::chrono::steady_clock::time_point now, bool immediate) {
    if (!m_regen_pending) return;
    (void)ensure_regen_patch();
    if (m_regen == 0) { m_regen_pending = false; return; }
    if (!immediate && (now - m_last_regen) < kRegenEvery) return;
    m_last_regen = now;
    m_regen_pending = false;

    // One-shot on explicit user action only. No per-weapon remote stubs.
    if (!immediate) return;
    if (m_warned_regen_call) return;
    if (!g_mem.call_thread(m_regen, 0, 350)) {
        m_warned_regen_call = true;
        logx::warn("[skin] RegenerateWeaponSkins call failed (staying memory-only)");
        return;
    }
    logx::info("[skin] regen called (immediate patched=%d)", m_regen_patched ? 1 : 0);
}


void SkinChanger::observe_attr_vtable(uintptr_t item) {
    if (m_attr_vtable != 0) return;

    AttrHead head;
    if (!read_head(item, head)) return;
    if (head.size <= 0 || head.size > 64 || head.elements == 0) return;

    uint64_t vtable = 0;
    if (!g_mem.read(static_cast<uintptr_t>(head.elements), vtable) || vtable == 0) return;

    m_attr_vtable = static_cast<uintptr_t>(vtable);
    logx::info("[skin] captured CEconItemAttribute vtable 0x%llX from a live item",
               static_cast<unsigned long long>(m_attr_vtable));
}

bool SkinChanger::update_in_place(uintptr_t elements, int count, int kit, int seed, float wear,
                                  std::vector<AttrBackup>* backup) const {
    const float want[3]{ static_cast<float>(kit), static_cast<float>(seed), wear };
    bool wrote_paint = false;

    for (int i = 0; i < count; ++i) {
        const uintptr_t entry = elements +
            static_cast<uintptr_t>(i) * offsets::attr_list::kAttributeSize;

        uint16_t def = 0;
        if (!g_mem.read(entry + offsets::attr_list::kAttributeDefIndex, def)) return false;
        if (def < offsets::attr_list::kAttrPaintKit || def > offsets::attr_list::kAttrWear) continue;

        const float value = want[def - offsets::attr_list::kAttrPaintKit];

        if (backup != nullptr) {
            AttrBackup saved{};
            saved.index = i;
            saved.def = def;
            if (!g_mem.read(entry + offsets::attr_list::kAttributeValue, saved.value)) return false;
            if (!g_mem.read(entry + offsets::attr_list::kAttributeInitial, saved.initial)) return false;
            backup->push_back(saved);
        }

        if (!g_mem.write(entry + offsets::attr_list::kAttributeValue, value)) return false;
        if (!g_mem.write(entry + offsets::attr_list::kAttributeInitial, value)) return false;
        if (def == offsets::attr_list::kAttrPaintKit) wrote_paint = true;
    }

    return wrote_paint;
}

void SkinChanger::apply_attributes(uintptr_t item, int kit, int seed, float wear, Applied& st) {
    AttrHead head;
    if (!read_head(item, head)) return;

    const uintptr_t head_addr = attr_head_addr(item);

    // Recover vtable from our own existing block if we lost it (process restart path / missed capture).
    if (m_attr_vtable == 0 && st.attrs_owned && st.attr_block != 0) {
        uint64_t vt = 0;
        if (g_mem.remote_read(st.attr_block, &vt, sizeof(vt)) && vt != 0) {
            m_attr_vtable = static_cast<uintptr_t>(vt);
        }
    }

    // 1. Our own block is still installed.
    // Republish with a fresh pointer so regen sees the change. If we can't
    // build a fresh block (no vtable) keep the old one and rewrite values.
    if (st.attrs_owned && st.attr_block != 0) {
        if (head.size == 3 && head.elements == st.attr_block &&
            head.marker == offsets::attr_list::kExternalBuffer) {
            if (m_attr_vtable != 0) {
                // retire old block, fall through to path 5 to republish at new address
                g_mem.write(head_addr + offsets::attr_list::kSize, static_cast<int32_t>(0));
                g_mem.write(head_addr + offsets::attr_list::kElements, static_cast<uint64_t>(0));
                g_mem.write(head_addr + offsets::attr_list::kAllocMarker, static_cast<uint32_t>(0));
                g_mem.remote_free(st.attr_block);
                st.attrs_owned = false;
                st.attr_block = 0;
                head.size = 0;
                head.elements = 0;
                head.marker = 0;
            } else {
                // No vtable cached (shouldn't happen) - rewrite values in place.
                const float values[3]{ static_cast<float>(kit), static_cast<float>(seed), wear };
                for (int i = 0; i < 3; ++i) {
                    const uintptr_t entry = st.attr_block +
                        static_cast<uintptr_t>(i) * offsets::attr_list::kAttributeSize;
                    g_mem.write(entry + offsets::attr_list::kAttributeValue, values[i]);
                    g_mem.write(entry + offsets::attr_list::kAttributeInitial, values[i]);
                }
                const int32_t sz = head.size;
                g_mem.write(head_addr + offsets::attr_list::kSize, static_cast<int32_t>(0));
                g_mem.write(head_addr + offsets::attr_list::kSize, sz);
                return;
            }
        } else {
            // The game replaced or cleared the list: our page is no longer
            // referenced anywhere, so it is safe to release and forget.
            g_mem.remote_free(st.attr_block);
            st.attrs_owned = false;
            st.attr_block = 0;
        }
    }

    // 2. A game-owned list moved: the old snapshot no longer describes it.
    if (st.attrs_in_place &&
        (head.elements != st.attr_list_elems || head.size <= 0 || head.size > 64)) {
        st.attrs_in_place = false;
        st.attr_list_elems = 0;
        st.attr_list_size = 0;
        st.backup.clear();
    }

    // 3. Existing non-empty list: update matching attributes in place, but only
    // if it already carries a paint-kit attribute. Otherwise fall through and
    // publish our own block so the kit actually applies.
    if (head.size > 0 && head.elements != 0) {
        if (head.size > 64) return;

        // Opportunistic vtable capture (needed for path 5 on other weapons).
        if (m_attr_vtable == 0) {
            uint64_t vt = 0;
            if (g_mem.read(static_cast<uintptr_t>(head.elements), vt) && vt) {
                m_attr_vtable = static_cast<uintptr_t>(vt);
                logx::info("[skin] captured CEconItemAttribute vtable 0x%llX (attr list)",
                           static_cast<unsigned long long>(m_attr_vtable));
            }
        }

        if (st.attrs_in_place) {
            update_in_place(static_cast<uintptr_t>(head.elements), head.size, kit, seed, wear, nullptr);
            // Nudge size so regen notices the change.
            const int32_t sz = head.size;
            g_mem.write(head_addr + offsets::attr_list::kSize, static_cast<int32_t>(0));
            g_mem.write(head_addr + offsets::attr_list::kSize, sz);
            return;
        }

        std::vector<AttrBackup> backup;
        backup.reserve(3);
        if (update_in_place(static_cast<uintptr_t>(head.elements), head.size, kit, seed, wear, &backup)) {
            st.attrs_in_place = true;
            st.attr_list_elems = static_cast<uintptr_t>(head.elements);
            st.attr_list_size = head.size;
            st.backup = std::move(backup);
            // Nudge size so regen notices the change.
            const int32_t sz = head.size;
            g_mem.write(head_addr + offsets::attr_list::kSize, static_cast<int32_t>(0));
            g_mem.write(head_addr + offsets::attr_list::kSize, sz);
            return;
        }

        // List exists but has no paint/seed/wear attrs. Fall through to path 5
        // to install our own block (original game buffer is left alone).
        head.size = 0;
        head.elements = 0;
        head.marker = 0;
    }

    // 4. Inconsistent shape (size and pointer disagree): leave it alone.
    if (head.size != 0 || head.elements != 0) return;

    // 5. Empty list: create the three attributes in a page we own. Publish the
    // pointer first, then the external-buffer marker, then the count, so the
    // game can never see a non-zero size pointing at a partial array.
    if (m_attr_vtable == 0) return;  // need a live vtable sample before we can build attrs
    uint8_t buf[kAttrBlockSize];
    build_attr_block(buf, static_cast<uint64_t>(m_attr_vtable), kit, seed, wear);

    const uintptr_t block = g_mem.remote_alloc(sizeof(buf));
    if (!block) return;

    if (!g_mem.remote_write(block, buf, sizeof(buf))) {
        g_mem.remote_free(block);
        return;
    }

    const uint64_t ptr = static_cast<uint64_t>(block);
    const uint32_t marker = offsets::attr_list::kExternalBuffer;
    const int32_t size = 3;

    if (!g_mem.write(head_addr + offsets::attr_list::kElements, ptr)) {
        g_mem.remote_free(block);
        return;
    }
    if (!g_mem.write(head_addr + offsets::attr_list::kAllocMarker, marker)) {
        g_mem.write(head_addr + offsets::attr_list::kElements, static_cast<uint64_t>(0));
        g_mem.remote_free(block);
        return;
    }
    if (!g_mem.write(head_addr + offsets::attr_list::kSize, size)) {
        g_mem.write(head_addr + offsets::attr_list::kAllocMarker, head.marker);
        g_mem.write(head_addr + offsets::attr_list::kElements, static_cast<uint64_t>(0));
        g_mem.remote_free(block);
        return;
    }

    st.attrs_owned = true;
    st.attr_block = block;

    // Force the item's network/visual dirty state so the engine picks up the
    // brand-new attribute list on this same regen pass.
    g_mem.write(item + offsets::econ_item::m_bInitialized, static_cast<uint8_t>(0));
}

void SkinChanger::remove_attributes(uintptr_t item, Applied& st) {
    AttrHead head;
    const bool have_head = read_head(item, head);
    const uintptr_t head_addr = attr_head_addr(item);

    if (st.attrs_owned && st.attr_block != 0) {
        // Retire the count, pointer and marker only when the list still points
        // at our page; the page itself is always released because we own it.
        if (have_head && head.elements == st.attr_block &&
            head.marker == offsets::attr_list::kExternalBuffer) {
            g_mem.write(head_addr + offsets::attr_list::kSize, static_cast<int32_t>(0));
            g_mem.write(head_addr + offsets::attr_list::kElements, static_cast<uint64_t>(0));
            g_mem.write(head_addr + offsets::attr_list::kAllocMarker, static_cast<uint32_t>(0));
        }
        g_mem.remote_free(st.attr_block);
        st.attrs_owned = false;
        st.attr_block = 0;
    }

    if (st.attrs_in_place) {
        if (have_head && head.elements == st.attr_list_elems && head.size == st.attr_list_size) {
            for (const AttrBackup& saved : st.backup) {
                const uintptr_t entry = st.attr_list_elems +
                    static_cast<uintptr_t>(saved.index) * offsets::attr_list::kAttributeSize;

                uint16_t def = 0;
                if (!g_mem.read(entry + offsets::attr_list::kAttributeDefIndex, def) ||
                    def != saved.def) {
                    continue;
                }

                g_mem.write(entry + offsets::attr_list::kAttributeValue, saved.value);
                g_mem.write(entry + offsets::attr_list::kAttributeInitial, saved.initial);
            }
        }
        st.attrs_in_place = false;
        st.attr_list_elems = 0;
        st.attr_list_size = 0;
        st.backup.clear();
    }
}

bool SkinChanger::attributes_healthy(uintptr_t item, const Applied& st) const {
    const float want[3]{ static_cast<float>(st.kit), static_cast<float>(st.seed), st.wear };

    if (st.attrs_owned && st.attr_block != 0) {
        AttrHead head;
        if (!read_head(item, head)) return false;
        if (head.size != 3 || head.elements != st.attr_block ||
            head.marker != offsets::attr_list::kExternalBuffer) {
            return false;
        }

        uint8_t buf[kAttrBlockSize];
        if (!g_mem.remote_read(st.attr_block, buf, sizeof(buf))) return false;

        for (int i = 0; i < 3; ++i) {
            const size_t off = static_cast<size_t>(i) * offsets::attr_list::kAttributeSize;
            uint16_t def = 0;
            float value = 0.f;
            std::memcpy(&def, buf + off + offsets::attr_list::kAttributeDefIndex, sizeof(def));
            std::memcpy(&value, buf + off + offsets::attr_list::kAttributeValue, sizeof(value));
            const uint16_t expected_def = static_cast<uint16_t>(offsets::attr_list::kAttrPaintKit + i);
            if (def != expected_def || value != want[i]) return false;
        }
        return true;
    }

    if (st.attrs_in_place) {
        AttrHead head;
        if (!read_head(item, head)) return false;
        if (head.elements != st.attr_list_elems || head.size != st.attr_list_size) return false;
        if (head.size <= 0 || head.size > 64) return false;

        bool saw_paint = false;
        for (int i = 0; i < head.size; ++i) {
            const uintptr_t entry = static_cast<uintptr_t>(head.elements) +
                static_cast<uintptr_t>(i) * offsets::attr_list::kAttributeSize;

            uint16_t def = 0;
            if (!g_mem.read(entry + offsets::attr_list::kAttributeDefIndex, def)) return false;
            if (def < offsets::attr_list::kAttrPaintKit || def > offsets::attr_list::kAttrWear) continue;

            float value = 0.f;
            if (!g_mem.read(entry + offsets::attr_list::kAttributeValue, value)) return false;
            if (value != want[def - offsets::attr_list::kAttrPaintKit]) return false;
            if (def == offsets::attr_list::kAttrPaintKit) saw_paint = true;
        }
        return saw_paint;
    }

    // Nothing of ours is installed (no vtable / couldn't allocate / list shape odd).
    // Fallback fields + itemID were written; don't force infinite reapply loop.
    return true;
}

bool SkinChanger::weapon_drifted(uintptr_t weapon, const Applied& st) const {
    const uintptr_t item = item_view(weapon);
    int32_t paint = 0; int32_t seed = 0; float wear = 0.f; int32_t stat = 0;
    const char* why = nullptr;
    long long got = 0, want = 0;
    double gotf = 0.0, wantf = 0.0;
    bool isf = false;

    if (!g_mem.read(weapon + offsets::econ::m_nFallbackPaintKit, paint) || paint != st.kit) {
        why = "paintkit"; got = paint; want = st.kit;
    } else if (!g_mem.read(weapon + offsets::econ::m_nFallbackSeed, seed) || seed != st.seed) {
        why = "seed"; got = seed; want = st.seed;
    } else if (!g_mem.read(weapon + offsets::econ::m_flFallbackWear, wear) || wear < st.wear - 0.001f || wear > st.wear + 0.001f) {
        why = "wear"; gotf = (double)wear; wantf = (double)st.wear; isf = true;
    } else if (!g_mem.read(weapon + offsets::econ::m_nFallbackStatTrak, stat) ||
               stat != (st.stat >= 0 ? st.stat : -1)) {
        why = "stattrak"; got = stat; want = (st.stat >= 0 ? st.stat : -1);
    } else if (st.target_def != 0) {
        uint16_t def = 0;
        if (!g_mem.read(item + offsets::econ_item::m_iItemDefinitionIndex, def) || static_cast<int>(def) != st.target_def) {
            why = "def"; got = (long long)def; want = st.target_def;
        }
    }

    if (!why) return false;

    static std::chrono::steady_clock::time_point last{};
    const auto now = std::chrono::steady_clock::now();
    if (last.time_since_epoch().count() == 0 || now - last >= std::chrono::seconds(2)) {
        last = now;
        if (isf) logx::warn("[skin] drift why=%s weapon=0x%llX got=%.4f want=%.4f", why, (unsigned long long)weapon, gotf, wantf);
        else     logx::warn("[skin] drift why=%s weapon=0x%llX got=%lld want=%lld", why, (unsigned long long)weapon, got, want);
    }
    return true;
}

void SkinChanger::ensure_weapon_fns() {
    if (m_weapon_fns_done) return;
    if (!g_client || m_client_size == 0) return;
    m_weapon_fns_done = true;

    auto find1 = [&](const char* pat, const char* name) -> uintptr_t {
        const sig::Match hit = sig::find(g_client, m_client_size, sig::Pattern::parse(pat));
        if (hit.ok) {
            logx::info("[skin] %s at client+0x%llX", name,
                       static_cast<unsigned long long>(hit.address - g_client));
            return hit.address;
        }
        logx::warn("[skin] %s not found", name);
        return 0;
    };

    m_fn_econ_update = find1(kPostDataUpdatePattern, "C_EconEntity::PostDataUpdate");
    m_fn_composite   = find1(kCompositePattern, "composite_material");
    m_fn_mesh_group  = find1(kMeshGroupPattern, "SetMeshGroupMask");

    // update_skin can move; try direct pattern then derive from regen site.
    m_fn_update_skin = find1(kUpdateSkinPattern, "update_skin");
    if (!m_fn_update_skin && m_regen != 0) {
        // regen handler pattern: ... call composite; xor edx,edx; mov rcx,rbx; call update_skin
        // we already scanned m_regen; look for "33 D2 48 8B CB E8" nearby.
        for (uintptr_t off = 0x20; off + 16 < 0x200; off++) {
            uint8_t b[8]{};
            if (!g_mem.read_raw(m_regen + off, b, sizeof(b))) continue;
            if (b[0] == 0x33 && b[1] == 0xD2 && b[2] == 0x48 && b[3] == 0x8B && b[4] == 0xCB && b[5] == 0xE8) {
                m_fn_update_skin = rip_target(m_regen + off + 5, 1, 5);
                if (m_fn_update_skin) {
                    logx::info("[skin] update_skin derived at client+0x%llX",
                               static_cast<unsigned long long>(m_fn_update_skin - g_client));
                }
                break;
            }
        }
    }

    // composite owner offset: try to read from regen/composite usage? keep fallback 0x608.
    // Also try common 0x5F0/0x600/0x608 by probing? not safe; keep 0x608.
    logx::info("[skin] weapon fns: econ=%d composite=%d skin=%d mesh=%d",
               m_fn_econ_update?1:0, m_fn_composite?1:0, m_fn_update_skin?1:0, m_fn_mesh_group?1:0);
}

bool SkinChanger::refresh_model(uintptr_t weapon, uintptr_t item) {
    // Disabled: remote stub execution into game process caused crashes.
    // Knife def index is still written; visual model may require respawn/pickup.
    (void)weapon; (void)item;
    if (!m_setmodel_done) {
        m_setmodel_done = true;
        logx::info("[skin] SetModel remote call disabled (crash-safe mode)");
    }
    return false;
}

void SkinChanger::refresh_visuals(uintptr_t weapon, int kit) {
    // CRASH-SAFE PATH: direct memory writes only.
    const uintptr_t item = item_view(weapon);
    const bool legacy = paintkits::legacy_of(kit);

    // Mesh group on scene node (legacy skins use group 2).
    const uintptr_t node = g_mem.read<uintptr_t>(weapon + offsets::pawn::m_pGameSceneNode);
    if (node) {
        const uint64_t mask = legacy ? 2ull : 1ull;
        g_mem.write<uint64_t>(node + offsets::skeleton::m_modelState + offsets::model_state::m_MeshGroupMask, mask);
        const uintptr_t dirty = g_mem.read<uintptr_t>(node + offsets::skeleton::m_modelState + offsets::model_state::m_pDirtyModelData);
        if (dirty) {
            g_mem.write<uint64_t>(dirty + offsets::model_state::m_DirtyMeshGroupMask, mask);
        }
    }

    // Keep restore flag on; avoid flipping initialized off/on repeatedly (causes drift loops).
    if (item) {
        g_mem.write<uint8_t>(item + offsets::econ_item::m_bRestoreCustomMaterialAfterPrecache, static_cast<uint8_t>(1));
    }
}

void SkinChanger::apply_weapon(uintptr_t weapon, int target_def, int kit, Applied& st) {
    const uintptr_t item = item_view(weapon);
    if (!item) return;

    observe_attr_vtable(item);

    uint16_t live_def = 0;
    if (!g_mem.read(item + offsets::econ_item::m_iItemDefinitionIndex, live_def)) return;

    const int seed = m_cfg.seed;
    const float wear = m_cfg.wear;
    const int stat = m_cfg.stat_trak;
    const int effective_def = target_def != 0 ? target_def : static_cast<int>(live_def);
    const int quality = fallback_quality(effective_def, stat);

    if (target_def != 0) {
        if (!st.def_swapped) {
            st.original_def = static_cast<int>(live_def);
            uint32_t account = 0;
            if (g_mem.read(item + offsets::econ_item::m_iAccountID, account)) {
                st.original_account = account;
                st.original_account_valid = true;
            }
            st.def_swapped = true;
        }

        if (static_cast<int>(live_def) != target_def) {
            g_mem.write<uint16_t>(item + offsets::econ_item::m_iItemDefinitionIndex,
                                  static_cast<uint16_t>(target_def));
            g_mem.write<int32_t>(item + offsets::econ_item::m_iEntityQuality, quality);
            g_mem.write<uint32_t>(item + offsets::econ_item::m_iAccountID, kFallbackAccount);
            refresh_model(weapon, item);
        }
    }

    // Write fallback fields (memory-only, crash-safe).
    g_mem.write<int32_t>(weapon + offsets::econ::m_nFallbackPaintKit, kit);
    g_mem.write<int32_t>(weapon + offsets::econ::m_nFallbackSeed, seed);
    g_mem.write<float>(weapon + offsets::econ::m_flFallbackWear, wear);
    g_mem.write<int32_t>(weapon + offsets::econ::m_nFallbackStatTrak, stat >= 0 ? stat : -1);

    // Keep owner xuid stable.
    g_mem.write<uint32_t>(weapon + offsets::econ::m_OriginalOwnerXuidLow, 0u);
    g_mem.write<uint32_t>(weapon + offsets::econ::m_OriginalOwnerXuidHigh, 0u);

    g_mem.write<int32_t>(item + offsets::econ_item::m_iEntityQuality, quality);
    g_mem.write<uint8_t>(item + offsets::econ_item::m_bRestoreCustomMaterialAfterPrecache,
                         static_cast<uint8_t>(1));

    // ItemID marks local fallback item.
    g_mem.write<uint64_t>(item + offsets::econ_item::m_iItemID, kItemId64);
    g_mem.write<uint32_t>(item + offsets::econ_item::m_iItemIDHigh, kItemIdHigh);
    g_mem.write<uint32_t>(item + offsets::econ_item::m_iItemIDLow,  kItemIdLow);

    uint32_t acct = 0;
    if (!g_mem.read(item + offsets::econ_item::m_iAccountID, acct) || acct == 0) {
        g_mem.write<uint32_t>(item + offsets::econ_item::m_iAccountID, kFallbackAccount);
    }

    st.target_def = target_def;
    st.kit = kit;
    st.seed = seed;
    st.wear = wear;
    st.stat = stat;
    st.quality = quality;

    apply_attributes(item, kit, seed, wear, st);

    // Mark dirty then nudge visual state (no remote calls).
    g_mem.write<uint8_t>(item + offsets::econ_item::m_bInitialized, static_cast<uint8_t>(0));
    refresh_visuals(weapon, kit);
    logx::info("[skin] applied weapon=0x%llX def=%d kit=%d seed=%d wear=%.3f stat=%d",
               static_cast<unsigned long long>(weapon), effective_def, kit, seed,
               static_cast<double>(wear), stat);
}

void SkinChanger::restore_weapon(uintptr_t weapon, Applied& st) {
    const uintptr_t item = item_view(weapon);
    if (!item) return;

    uint16_t live_def = 0;
    g_mem.read(item + offsets::econ_item::m_iItemDefinitionIndex, live_def);
    const int natural_def = st.def_swapped ? st.original_def : static_cast<int>(live_def);

    g_mem.write<int32_t>(weapon + offsets::econ::m_nFallbackPaintKit, 0);
    g_mem.write<int32_t>(weapon + offsets::econ::m_nFallbackSeed, 0);
    g_mem.write<float>(weapon + offsets::econ::m_flFallbackWear, 0.f);
    g_mem.write<int32_t>(weapon + offsets::econ::m_nFallbackStatTrak, -1);

    g_mem.write<uint32_t>(weapon + offsets::econ::m_OriginalOwnerXuidLow, 0u);
    g_mem.write<uint32_t>(weapon + offsets::econ::m_OriginalOwnerXuidHigh, 0u);

    g_mem.write<uint8_t>(item + offsets::econ_item::m_bInitialized, static_cast<uint8_t>(0));
    g_mem.write<int32_t>(item + offsets::econ_item::m_iEntityQuality,
                         is_knife(natural_def) ? 3 : 4);
    g_mem.write<uint64_t>(item + offsets::econ_item::m_iItemID, static_cast<uint64_t>(0));
    g_mem.write<uint32_t>(item + offsets::econ_item::m_iItemIDHigh, 0u);
    g_mem.write<uint32_t>(item + offsets::econ_item::m_iItemIDLow, 0u);

    remove_attributes(item, st);

    if (st.def_swapped) {
        g_mem.write<uint16_t>(item + offsets::econ_item::m_iItemDefinitionIndex,
                              static_cast<uint16_t>(st.original_def));
        if (st.original_account_valid) {
            g_mem.write<uint32_t>(item + offsets::econ_item::m_iAccountID, st.original_account);
        }
        refresh_model(weapon, item);
        st.def_swapped = false;
    }

    // Push visual refresh so stock shows immediately.
    refresh_visuals(weapon, 0);
}

void SkinChanger::run(const LocalPlayer& local) {
    const bool forced = m_refresh.exchange(false, std::memory_order_relaxed);

    // Snapshot config under the menu/config lock so we never race the map.
    {
        std::lock_guard<std::mutex> lk(g_skincfg_mtx);
        m_cfg = g_skincfg;
    }

    if (!g_mem.attached() || g_client == 0) {
        if (m_client != 0 || m_pid != 0 || !m_applied.empty()) {
            reset_process_state();
        }
        m_client = 0;
        m_pid = 0;
        return;
    }

    if (g_client != m_client || g_mem.pid() != m_pid) {
        reset_process_state();
        m_client = g_client;
        m_pid = g_mem.pid();
        m_client_size = g_mem.module_size(L"client.dll");
    }

    const auto now = std::chrono::steady_clock::now();

    // ------------------------------------------------------------- disabled
    if (!m_cfg.enabled) {
        // A dead or missing local pawn means the roster cannot be trusted yet;
        // keep tracking and restore once a live player exists again.
        if (!local.valid()) return;

        if (m_applied.empty()) {
            restore_patch_and_convar();
            return;
        }

        std::vector<WeaponRef> roster;
        gather_weapons(local, roster);

        bool restored_any = false;
        for (auto it = m_applied.begin(); it != m_applied.end();) {
            const uintptr_t weapon = it->first;
            Applied& st = it->second;

            bool present = false;
            for (const WeaponRef& ref : roster) {
                if (ref.weapon == weapon) { present = true; break; }
            }

            if (present) {
                restore_weapon(weapon, st);
                restored_any = true;
            } else if (st.attrs_owned && st.attr_block) {
                // Entity is gone from the roster: its pages can be released, but
                // the stale address itself must not be touched.
                g_mem.remote_free(st.attr_block);
            }
            it = m_applied.erase(it);
        }

        if (restored_any && ensure_regen_patch()) {
            m_regen_pending = true;
            flush_regen(now, true);   // patch still active here: rebuild before restoring it
        }

        if (m_applied.empty()) {
            restore_patch_and_convar();
        }
        return;
    }

    if (!local.valid()) return;

    // Patch regen compare (memory write only). Remote thread call is attempted
    // only once on explicit refresh; per-weapon stubs are never called.
    ensure_regen_patch();
    ensure_legacy();
    sync_legacy();

    std::vector<WeaponRef> roster;
    gather_weapons(local, roster);

    // 1. Drop tracked weapons no longer carried by this player.
    for (auto it = m_applied.begin(); it != m_applied.end();) {
        bool present = false;
        for (const WeaponRef& ref : roster) {
            if (ref.weapon == it->first) { present = true; break; }
        }
        if (!present) {
            if (it->second.attrs_owned && it->second.attr_block) {
                g_mem.remote_free(it->second.attr_block);
            }
            it = m_applied.erase(it);
        } else {
            ++it;
        }
    }

    const int seed = m_cfg.seed;
    const float wear = m_cfg.wear;
    const int stat = m_cfg.stat_trak;

    const bool poll_due = forced || !m_have_poll || (now - m_last_poll) >= kPollEvery;
    bool changed = false;

    // Capture attribute vtable from any weapon that already has attrs (needed
    // to build our own block for weapons with empty attribute lists).
    if (m_attr_vtable == 0) {
        for (const WeaponRef& ref : roster) {
            observe_attr_vtable(item_view(ref.weapon));
            if (m_attr_vtable != 0) break;
        }
    }

    for (const WeaponRef& ref : roster) {
        const uintptr_t weapon = ref.weapon;

        uint16_t live_def_raw = 0;
        if (!g_mem.read(item_view(weapon) + offsets::econ_item::m_iItemDefinitionIndex,
                        live_def_raw)) {
            continue;
        }
        const int live_def = static_cast<int>(live_def_raw);
        if (live_def <= 0) continue;

        int target_def = 0;
        int kit = 0;

        if (is_knife(live_def)) {
            // Keep the knife type already chosen for this weapon while that
            // entry is still configured; otherwise scan the loadout ascending.
            const auto previous = m_applied.find(weapon);
            if (previous != m_applied.end() && previous->second.target_def != 0) {
                const int candidate = previous->second.target_def;
                const auto cfg = m_cfg.per_weapon.find(candidate);
                if (cfg != m_cfg.per_weapon.end() && cfg->second > 0 &&
                    kit_fits(cfg->second, candidate)) {
                    target_def = candidate;
                }
            }
            if (target_def == 0) {
                for (const auto& entry : m_cfg.per_weapon) {
                    if (entry.first < kKnifeMin || entry.first > kKnifeMax) continue;
                    if (entry.second <= 0 || !kit_fits(entry.second, entry.first)) continue;
                    target_def = entry.first;
                    break;
                }
            }

            const int lookup_def = target_def != 0 ? target_def : live_def;
            kit = resolve_kit(lookup_def);
            if (kit <= 0 || !kit_fits(kit, lookup_def)) {
                // No kit configured for this knife anymore: restore original state.
                const auto it = m_applied.find(weapon);
                if (it != m_applied.end()) {
                    restore_weapon(weapon, it->second); // frees owned attr block
                    m_applied.erase(it);
                    changed = true;
                }
                continue;
            }
        } else {
            kit = resolve_kit(live_def);
            if (kit <= 0 || !kit_fits(kit, live_def)) {
                // Deselected / invalid kit: restore so the in-hand weapon goes back to stock immediately.
                const auto it = m_applied.find(weapon);
                if (it != m_applied.end()) {
                    restore_weapon(weapon, it->second); // frees owned attr block
                    m_applied.erase(it);
                    changed = true;
                }
                continue;
            }
        }

        const auto found = m_applied.find(weapon);
        if (found == m_applied.end()) {
            Applied fresh;
            apply_weapon(weapon, target_def, kit, fresh);
            logx::info("[skin] apply weapon=0x%llX def=%d kit=%d",
                       static_cast<unsigned long long>(weapon), target_def != 0 ? target_def : ref.def, kit);
            m_applied.emplace(weapon, std::move(fresh));
            changed = true;
            continue;
        }

        Applied& st = found->second;
        const uintptr_t item = item_view(weapon);

        // Config changed but weapon stayed in applied map (e.g. same weapon, different kit)
        // — force apply now so the in-hand view updates immediately.
        (void)item;

        if (m_attr_vtable == 0 && poll_due) observe_attr_vtable(item);

        // Knife definition is networked: the server writes the stock knife back
        // a tick or two after our write. Re-assert it every pass, outside the
        // applied guard, and let the model reload follow the change.
        if (target_def != 0) {
            uint16_t current = 0;
            if (g_mem.read(item + offsets::econ_item::m_iItemDefinitionIndex, current) &&
                static_cast<int>(current) != target_def) {
                if (!st.def_swapped) {
                    st.original_def = static_cast<int>(current);
                    uint32_t account = 0;
                    if (g_mem.read(item + offsets::econ_item::m_iAccountID, account)) {
                        st.original_account = account;
                        st.original_account_valid = true;
                    }
                    st.def_swapped = true;
                }

                g_mem.write<uint16_t>(item + offsets::econ_item::m_iItemDefinitionIndex,
                                      static_cast<uint16_t>(target_def));
                g_mem.write<int32_t>(item + offsets::econ_item::m_iEntityQuality,
                                     fallback_quality(target_def, stat));
                g_mem.write<uint32_t>(item + offsets::econ_item::m_iAccountID, kFallbackAccount);
                refresh_model(weapon, item);
                changed = true;
            }
        }

        const bool config_changed = st.kit != kit || st.seed != seed ||
                                    st.wear != wear || st.stat != stat ||
                                    st.target_def != target_def;

        // External memory-only: game can overwrite anytime; force on poll/changes.
        bool need = forced || config_changed || poll_due;
        if (poll_due && !forced && !config_changed) {
            // still compute drift for logging
            (void)weapon_drifted(weapon, st);
        }

        if (!need) continue;

        {
            const char* why = "-";
            if (!config_changed && !forced) {
                int32_t p=0,s2=0,st2=0; float w2=0.f; uint16_t d2=0;
                if (!g_mem.read(weapon + offsets::econ::m_nFallbackPaintKit, p) || p != kit) why="paintkit";
                else if (!g_mem.read(weapon + offsets::econ::m_nFallbackSeed, s2) || s2 != seed) why="seed";
                else if (!g_mem.read(weapon + offsets::econ::m_flFallbackWear, w2) || w2 < wear-0.001f || w2 > wear+0.001f) why="wear";
                else if (!g_mem.read(weapon + offsets::econ::m_nFallbackStatTrak, st2) || st2 != (stat>=0?stat:-1)) why="stattrak";
                else if (target_def!=0 && (!g_mem.read(item + offsets::econ_item::m_iItemDefinitionIndex, d2) || (int)d2!=target_def)) why="def";
                else why="other";
            }
            logx::info("[skin] reapply weapon=0x%llX def=%d kit=%d forced=%d cfg_changed=%d poll=%d drift=%d why=%s",
                       static_cast<unsigned long long>(weapon), target_def != 0 ? target_def : live_def, kit,
                       forced ? 1 : 0, config_changed ? 1 : 0, poll_due ? 1 : 0, (need && !forced && !config_changed) ? 1 : 0, why);
        }
        apply_weapon(weapon, target_def, kit, st);
        changed = true;
    }

    if (poll_due) {
        m_last_poll = now;
        m_have_poll = true;
    }

    const bool want_regen = changed || forced;
    if (want_regen) m_regen_pending = true;
    // User-driven changes flush immediately so the skin shows in hand on the
    // next frame instead of waiting out the regen cooldown.
    flush_regen(now, want_regen);
}
