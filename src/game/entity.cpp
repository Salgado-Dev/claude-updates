// src/game/entity.cpp
#include "entity.hpp"
#include "globals.hpp"

#include <cmath>
#include <vector>

// ---------------------------------------------------------------- Vector3

float Vector3::length() const {
    return std::sqrt(x * x + y * y + z * z);
}

float Vector3::length2d() const {
    return std::sqrt(x * x + y * y);
}

float Vector3::dot(const Vector3& o) const {
    return x * o.x + y * o.y + z * o.z;
}

Vector3 Vector3::normalize() const {
    const float len = length();
    if (len < 1e-6f) return {};
    return { x / len, y / len, z / len };
}

bool Vector3::finite() const {
    return std::isfinite(x) && std::isfinite(y) && std::isfinite(z);
}

// ---------------------------------------------------------------- entity list

namespace entity_list {

namespace {

std::vector<uintptr_t> g_controllers;
uintptr_t              g_scan_root    = 0;
unsigned long long     g_next_refresh = 0;

constexpr unsigned long long kRefreshMs = 750;

} // namespace

uintptr_t list_root() {
    if (!g_client) return 0;
    return g_mem.read<uintptr_t>(g_client + offsets::client::dwEntityList);
}

int max_index() {
    return offsets::entity_list::scan_cap;
}

uintptr_t resolve_handle(uintptr_t root, uint32_t handle) {
    if (!root) return 0;

    // A handle's low 15 bits ARE the identity index: bits 0..8 slot, 9..14 chunk.
    const uint32_t index = handle & offsets::entity_list::handle_mask;
    if (index == 0) return 0;

    const uint32_t chunk = index >> offsets::entity_list::chunk_shift;
    const uint32_t slot  = index & offsets::entity_list::slot_mask;
    if (chunk >= static_cast<uint32_t>(offsets::entity_list::max_chunks)) return 0;

    const uintptr_t chunk_ptr = g_mem.read<uintptr_t>(
        root + offsets::entity_list::chunk_array +
        offsets::entity_list::chunk_stride * chunk);
    if (!chunk_ptr) return 0;

    return g_mem.read<uintptr_t>(
        chunk_ptr + offsets::entity_list::entry_stride * slot);
}

uintptr_t resolve_index(uintptr_t root, int index) {
    if (!root || index <= 0) return 0;
    return resolve_handle(root, static_cast<uint32_t>(index));
}

void refresh(uintptr_t root) {
    if (!root) return;

    const unsigned long long now = GetTickCount64();
    if (root == g_scan_root && now < g_next_refresh) return;

    g_scan_root    = root;
    g_next_refresh = now + kRefreshMs;

    // The roster is refreshed on a timer, not every pass: a deep scan of 0x2000
    // slots costs thousands of reads and the set of live controllers changes on
    // the order of seconds, not frames. Live fields are re-read every pass.
    std::vector<uintptr_t> found;
    found.reserve(64);

    for (int i = 1; i <= max_index(); ++i) {
        const uintptr_t ctrl = resolve_index(root, i);
        if (!ctrl) continue;

        Entity e(ctrl);
        if (!e.valid()) continue;
        found.push_back(ctrl);
    }

    g_controllers = std::move(found);
}

const std::vector<uintptr_t>& controllers() { return g_controllers; }

} // namespace entity_list

// ---------------------------------------------------------------- Entity

uintptr_t Entity::pawn() const {
    if (!m_controller) return 0;
    const uint32_t handle = g_mem.read<uint32_t>(
        m_controller + offsets::controller::m_hPlayerPawn);
    return entity_list::resolve_handle(entity_list::list_root(), handle);
}

uintptr_t Entity::scene() const {
    const uintptr_t p = pawn();
    if (!p) return 0;
    return g_mem.read<uintptr_t>(p + offsets::pawn::m_pGameSceneNode);
}

bool Entity::valid() const {
    return m_controller != 0 && pawn() != 0;
}

bool Entity::dormant() const {
    const uintptr_t node = scene();
    if (!node) return true;
    return g_mem.read<bool>(node + offsets::scene::m_bDormant);
}

bool Entity::alive() const {
    const uintptr_t p = pawn();
    if (!m_controller || !p) return false;
    const uint8_t life = g_mem.read<uint8_t>(p + offsets::pawn::m_lifeState);
    return life == 0;
}

bool Entity::teammate_of(const Entity& other) const {
    const int a = team();
    const int b = other.team();
    return a == b && a > 1;   // 0 = unassigned, 1 = spectator
}

int Entity::health() const {
    return g_mem.read<int>(m_controller + offsets::controller::m_iPawnHealth);
}

int Entity::armor() const {
    return g_mem.read<int>(m_controller + offsets::controller::m_iPawnArmor);
}

int Entity::team() const {
    const uintptr_t p = pawn();
    if (!p) return 0;
    // m_iTeamNum is a uint8 at 0x3E7 — reading it as int32 overlaps m_fFlags.
    return static_cast<int>(g_mem.read<uint8_t>(p + offsets::pawn::m_iTeamNum));
}

int Entity::flags() const {
    const uintptr_t p = pawn();
    if (!p) return 0;
    return static_cast<int>(g_mem.read<uint32_t>(p + offsets::pawn::m_fFlags));
}

std::string Entity::name() const {
    return g_mem.read_string(m_controller + offsets::controller::m_iszPlayerName, 64);
}

bool Entity::scoped() const {
    const uintptr_t p = pawn();
    if (!p) return false;
    return g_mem.read<bool>(p + offsets::pawn_cs::m_bIsScoped);
}

bool Entity::defusing() const {
    const uintptr_t p = pawn();
    if (!p) return false;
    return g_mem.read<bool>(p + offsets::pawn_cs::m_bIsDefusing);
}

bool Entity::has_defuser() const {
    return g_mem.read<bool>(m_controller + offsets::controller::m_bPawnHasDefuser);
}

bool Entity::has_helmet() const {
    return g_mem.read<bool>(m_controller + offsets::controller::m_bPawnHasHelmet);
}

float Entity::flash_alpha() const {
    const uintptr_t p = pawn();
    if (!p) return 0.f;
    return g_mem.read<float>(p + offsets::pawn_cs::m_flFlashDuration);
}

Vector3 Entity::origin() const {
    // m_vecAbsOrigin lives on CGameSceneNode, not on the pawn.
    const uintptr_t node = scene();
    if (!node) return {};
    return g_mem.read<Vector3>(node + offsets::scene::m_vecAbsOrigin);
}

Vector3 Entity::eye_pos() const {
    const uintptr_t p = pawn();
    if (!p) return {};

    const Vector3 base   = origin();
    const Vector3 offset = g_mem.read<Vector3>(p + offsets::model_entity::m_vecViewOffset);

    if (!offset.finite()) return { base.x, base.y, base.z + 64.f };

    // View offset is already rotated into world space by the engine.
    Vector3 out{ base.x + offset.x, base.y + offset.y, base.z + offset.z };
    if (!out.finite()) return { base.x, base.y, base.z + 64.f };
    return out;
}

Vector3 Entity::velocity() const {
    const uintptr_t p = pawn();
    if (!p) return {};
    return g_mem.read<Vector3>(p + offsets::pawn::m_vecVelocity);
}

Vector3 Entity::angles() const {
    const uintptr_t p = pawn();
    if (!p) return {};
    return g_mem.read<Vector3>(p + offsets::pawn_cs::m_angEyeAngles);
}

Vector3 Entity::aim_punch() const {
    const uintptr_t p = pawn();
    if (!p) return {};

    const uintptr_t services = g_mem.read<uintptr_t>(p + offsets::pawn_cs::m_pAimPunchServices);
    if (!services) return {};

    return g_mem.read<Vector3>(services + offsets::aim_punch::m_unpredictableBaseAngle);
}

int Entity::shots_fired() const {
    const uintptr_t p = pawn();
    if (!p) return 0;
    return g_mem.read<int>(p + offsets::pawn_cs::m_iShotsFired);
}

Vector3 Entity::bone_pos(int bone) const {
    if (bone < 0 || bone > bone_id::max_bone) return {};

    const uintptr_t node = scene();
    if (!node) return {};

    // bone_array == 0 means layout::probe_bones() found the array pointer sitting
    // directly on the scene node, so m_modelState *is* the pointer's offset.
    const uintptr_t arr = offsets::skeleton::bone_array
        ? g_mem.read<uintptr_t>(node + offsets::skeleton::m_modelState +
                                offsets::skeleton::bone_array)
        : g_mem.read<uintptr_t>(node + offsets::skeleton::m_modelState);
    if (!arr) return {};

    const BoneData b = g_mem.read<BoneData>(
        arr + offsets::skeleton::bone_stride * static_cast<uintptr_t>(bone));

    // CTransform: position (3 floats), scale, quaternion rotation.
    const Vector3 out{ b.pos[0], b.pos[1], b.pos[2] };
    return out.finite() ? out : Vector3{};
}

uintptr_t Entity::weapon() const {
    const uintptr_t p = pawn();
    if (!p) return 0;

    const uintptr_t services = g_mem.read<uintptr_t>(p + offsets::player_pawn::m_pWeaponServices);
    if (!services) return 0;

    const uint32_t handle = g_mem.read<uint32_t>(
        services + offsets::weapon_services::m_hActiveWeapon);
    return entity_list::resolve_handle(entity_list::list_root(), handle);
}

int Entity::weapon_id() const {
    const uintptr_t w = weapon();
    if (!w) return 0;

    const uintptr_t attr = g_mem.read<uintptr_t>(w + offsets::econ::m_AttributeManager);
    if (!attr) return 0;

    const uintptr_t item = attr + offsets::econ_item::m_Item;
    return static_cast<int>(g_mem.read<uint16_t>(item + offsets::econ_item::m_iItemDefinitionIndex));
}

int Entity::clip() const {
    const uintptr_t w = weapon();
    if (!w) return 0;
    return g_mem.read<int>(w + offsets::weapon::m_iClip1);
}

int Entity::reserve() const {
    const uintptr_t w = weapon();
    if (!w) return 0;
    return g_mem.read<int>(w + offsets::weapon::m_pReserveAmmo);
}

int Entity::weapon_tick() const {
    const uintptr_t w = weapon();
    if (!w) return 0;
    return static_cast<int>(g_mem.read<uint32_t>(w + offsets::weapon::m_nNextPrimaryAttackTick));
}

int Entity::tick_base() const {
    if (!m_controller) return 0;
    return static_cast<int>(g_mem.read<uint32_t>(m_controller + offsets::controller::m_nTickBase));
}
