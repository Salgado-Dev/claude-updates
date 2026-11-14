// src/game/layout.cpp
#include "layout.hpp"

#include <cmath>

#include "globals.hpp"
#include "../process/memory.hpp"
#include "../process/offsets.hpp"

namespace layout {

namespace {

Report    g_report;
uintptr_t g_probed_pawn = 0;
uintptr_t g_bone_pawn   = 0;
unsigned long long g_next_bone_probe = 0;

// Every invariant a real player pawn satisfies at once. A single one of them is
// cheap to satisfy by accident; the set is not.
bool valid_pawn_entry(uintptr_t e) {
    if (!plausible(e)) return false;

    const uintptr_t node = g_mem.read<uintptr_t>(e + offsets::pawn::m_pGameSceneNode);
    if (!plausible(node)) return false;
    if (g_mem.read<uintptr_t>(node + offsets::scene::m_pOwner) != e) return false;

    const int hp = g_mem.read<int>(e + offsets::pawn::m_iHealth);
    if (hp < 1 || hp > 100) return false;

    const int team = static_cast<int>(g_mem.read<uint8_t>(e + offsets::pawn::m_iTeamNum));
    return team >= 0 && team <= 3;
}

int score_stride(uintptr_t list, uintptr_t stride) {
    int good = 0;
    uintptr_t chunk = 0;
    int loaded = -1;

    for (int i = 1; i <= 0x1000; ++i) {
        const int ci = i >> offsets::entity_list::chunk_shift;
        if (ci != loaded) {
            loaded = ci;
            chunk = g_mem.read<uintptr_t>(
                list + offsets::entity_list::chunk_array +
                offsets::entity_list::chunk_stride * static_cast<uintptr_t>(ci));
        }
        if (!plausible(chunk)) continue;

        const uintptr_t e = g_mem.read<uintptr_t>(
            chunk + stride * static_cast<uintptr_t>(
                i & static_cast<int>(offsets::entity_list::slot_mask)));
        if (valid_pawn_entry(e)) ++good;
    }
    return good;
}

// The local pawn is a known-good entity: the right stride finds the slot that
// points straight at it. Scanning the whole addressable range matters — the slot
// allocator parks the local pawn past 1024 on a live server.
bool find_local_slot(uintptr_t list, uintptr_t lp, uintptr_t stride, int& out_index) {
    uintptr_t chunk = 0;
    int loaded = -1;

    for (int i = 1; i <= 0x8000; ++i) {
        const int ci = i >> offsets::entity_list::chunk_shift;
        if (ci != loaded) {
            loaded = ci;
            chunk = g_mem.read<uintptr_t>(
                list + offsets::entity_list::chunk_array +
                offsets::entity_list::chunk_stride * static_cast<uintptr_t>(ci));
        }
        if (!plausible(chunk)) continue;

        const uintptr_t e = g_mem.read<uintptr_t>(
            chunk + stride * static_cast<uintptr_t>(
                i & static_cast<int>(offsets::entity_list::slot_mask)));
        if (e == lp) {
            out_index = i;
            return true;
        }
    }
    return false;
}

// A slot holding the local pawn's address by coincidence does not make the
// stride right; the entry has to validate as a pawn too.
bool stride_resolves_local(uintptr_t list, uintptr_t lp, uintptr_t stride, int& out_index) {
    int idx = 0;
    if (!find_local_slot(list, lp, stride, idx)) return false;

    const int ci = idx >> offsets::entity_list::chunk_shift;
    const uintptr_t chunk = g_mem.read<uintptr_t>(
        list + offsets::entity_list::chunk_array +
        offsets::entity_list::chunk_stride * static_cast<uintptr_t>(ci));
    if (!plausible(chunk)) return false;

    const uintptr_t e = g_mem.read<uintptr_t>(
        chunk + stride * static_cast<uintptr_t>(
            idx & static_cast<int>(offsets::entity_list::slot_mask)));
    if (e != lp || !valid_pawn_entry(e)) return false;

    out_index = idx;
    return true;
}

// Head bone sits 40..100 units above the origin and within 60 horizontal. That
// window is narrow enough that no other pointer in the node window passes it by
// accident.
bool head_fits(const Vector3& head, const Vector3& origin) {
    if (!head.finite()) return false;

    const float dz = head.z - origin.z;
    const float dx = head.x - origin.x;
    const float dy = head.y - origin.y;

    if (dz < 40.f || dz > 100.f) return false;
    return std::sqrt(dx * dx + dy * dy) <= 60.f;
}

bool head_of(uintptr_t arr, uintptr_t stride, Vector3& out) {
    const uintptr_t addr = arr + stride * static_cast<uintptr_t>(offsets::skeleton::head_bone);
    BoneData b{};
    if (!g_mem.read(addr, b)) return false;
    out = Vector3{ b.pos[0], b.pos[1], b.pos[2] };
    return out.finite();
}

} // namespace

bool plausible(uintptr_t p) {
    return p > 0x10000ull && p < 0x00007FFFFFFEFFFFull;
}

bool sane_origin(const Vector3& v) {
    if (!v.finite()) return false;

    const float ax = std::fabs(v.x), ay = std::fabs(v.y), az = std::fabs(v.z);
    if (ax > 20000.f || ay > 20000.f) return false;
    if (v.z < -2048.f || v.z > 5000.f) return false;

    // An unset or desynced network field reads as turns-to-zero. A live player is
    // never within 4 units of the world origin.
    if (ax + ay + az < 4.f) return false;
    return true;
}

const Report& report() { return g_report; }

int local_index() { return g_report.local_index; }

void detect() {
    const uintptr_t list = entity_list::list_root();
    if (!list) return;

    const uintptr_t lp = g_mem.read<uintptr_t>(g_client + offsets::client::dwLocalPlayerPawn);

    // Cached: same pawn, already answered.
    if (g_report.detected && lp != 0 && lp == g_probed_pawn) return;

    static constexpr uintptr_t kStrides[] = { 0x70, 0x78, 0x80 };

    uintptr_t best_stride = offsets::entity_list::entry_stride;
    int  best_score = -1;
    bool best_local = false;
    int  best_index = 0;
    bool best_set = false;

    for (uintptr_t s : kStrides) {
        const int score = score_stride(list, s);

        int idx = 0;
        const bool local_ok = plausible(lp) && stride_resolves_local(list, lp, s, idx);

        // A stride that lands on the local pawn outranks one that does not; among
        // equals, the one that explains more verified pawns wins.
        const bool better = !best_set ||
            (local_ok && !best_local) ||
            (local_ok == best_local && score > best_score);
        if (!better) continue;

        best_set    = true;
        best_local  = local_ok;
        best_score  = score;
        best_stride = s;
        best_index  = idx;
    }

    if (!best_set) return;

    offsets::entity_list::entry_stride = best_stride;

    g_report.detected    = true;
    g_report.entry_stride = best_stride;
    g_report.pawns       = best_score;
    g_report.local_known = best_local;
    g_report.local_index = best_local ? best_index : 0;
    g_report.bones       = false;        // probe_bones() decides
    g_probed_pawn        = lp;
}

void probe_bones() {
    const uintptr_t lp = g_mem.read<uintptr_t>(g_client + offsets::client::dwLocalPlayerPawn);
    if (!plausible(lp)) return;

    // A validated chain is stable for the life of that pawn. A failed one is
    // retried on a timer: a pawn that spawned at the world origin during warmup
    // cannot satisfy the head invariant yet.
    if (g_report.bones && lp == g_bone_pawn) return;
    if (lp == g_bone_pawn && GetTickCount64() < g_next_bone_probe) return;
    g_bone_pawn       = lp;
    g_next_bone_probe = GetTickCount64() + 2000;

    const uintptr_t node = g_mem.read<uintptr_t>(lp + offsets::pawn::m_pGameSceneNode);
    if (!plausible(node)) return;

    const Vector3 origin = g_mem.read<Vector3>(node + offsets::scene::m_vecAbsOrigin);
    if (!sane_origin(origin)) return;

    static constexpr uintptr_t kModelStates[] = { 0x140, 0x170, 0x1B0, 0x1D0, 0x1F0 };
    static constexpr uintptr_t kBoneArrays[]  = { 0x80, 0x00, 0x08 };
    static constexpr uintptr_t kBoneStrides[] = { 0x20, 0x30 };

    for (uintptr_t ms : kModelStates) {
        for (uintptr_t ba : kBoneArrays) {
            const uintptr_t arr = g_mem.read<uintptr_t>(node + ms + ba);
            if (!plausible(arr)) continue;

            for (uintptr_t st : kBoneStrides) {
                Vector3 head{};
                if (!head_of(arr, st, head)) continue;
                if (!head_fits(head, origin)) continue;

                offsets::skeleton::m_modelState = ms;
                offsets::skeleton::bone_array   = ba;
                offsets::skeleton::bone_stride  = st;

                g_report.bones       = true;
                g_report.model_state = ms;
                g_report.bone_array  = ba;
                g_report.bone_stride = st;
                return;
            }
        }
    }

    // The known offsets are a hint, not a promise. Scan the node window for a
    // pointer whose head bone satisfies the same invariant, then confirm it
    // against the pelvis — a false hit would have to satisfy both.
    for (uintptr_t off = 0; off <= 0x400; off += 8) {
        const uintptr_t arr = g_mem.read<uintptr_t>(node + off);
        if (!plausible(arr)) continue;

        for (uintptr_t st : kBoneStrides) {
            Vector3 head{};
            if (!head_of(arr, st, head)) continue;
            if (!head_fits(head, origin)) continue;

            BoneData pelvis{};
            if (!g_mem.read(arr, pelvis)) continue;
            const Vector3 p{ pelvis.pos[0], pelvis.pos[1], pelvis.pos[2] };
            if (!p.finite()) continue;

            const float dz = head.z - p.z;
            if (dz < 20.f || dz > 120.f) continue;

            // Here the array pointer sits directly on the node.
            offsets::skeleton::m_modelState = off;
            offsets::skeleton::bone_array   = 0;
            offsets::skeleton::bone_stride  = st;

            g_report.bones       = true;
            g_report.model_state = off;
            g_report.bone_array  = 0;
            g_report.bone_stride = st;
            return;
        }
    }

    // Nothing validated: force the origin-based head fallback so the ESP keeps
    // drawing boxes instead of skeleton lines into the sky.
    offsets::skeleton::bone_array = 0;
    g_report.bones = false;
}

} // namespace layout
