// src/lua/api/api_entity.cpp
// entity.* — read-only view of the world snapshot. Scripts never touch memory.
#include "api.hpp"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

#include <mutex>

#include "../../game/globals.hpp"
#include "../../game/player.hpp"

namespace {

constexpr int kScriptEntityCap = 64;

void push_vec3(lua_State* L, const Vector3& v) {
    lua_createtable(L, 3, 0);
    lua_pushnumber(L, v.x); lua_rawseti(L, -2, 1);
    lua_pushnumber(L, v.y); lua_rawseti(L, -2, 2);
    lua_pushnumber(L, v.z); lua_rawseti(L, -2, 3);
}

void push_entity(lua_State* L, const Entity& e, const LocalPlayer* local) {
    lua_createtable(L, 0, 12);

    lua_pushinteger(L, e.health());  lua_setfield(L, -2, "health");
    lua_pushinteger(L, e.armor());   lua_setfield(L, -2, "armor");
    lua_pushinteger(L, e.team());    lua_setfield(L, -2, "team");
    lua_pushinteger(L, e.weapon_id()); lua_setfield(L, -2, "weapon_id");
    lua_pushinteger(L, e.clip());    lua_setfield(L, -2, "clip");
    lua_pushboolean(L, e.alive());   lua_setfield(L, -2, "alive");
    lua_pushboolean(L, e.dormant()); lua_setfield(L, -2, "dormant");
    lua_pushboolean(L, e.scoped());  lua_setfield(L, -2, "scoped");

    push_vec3(L, e.origin());   lua_setfield(L, -2, "origin");
    push_vec3(L, e.eye_pos());  lua_setfield(L, -2, "eye");
    push_vec3(L, e.velocity()); lua_setfield(L, -2, "velocity");

    if (local) {
        const float d = (e.origin() - local->origin()).length();
        lua_pushnumber(L, d); lua_setfield(L, -2, "distance");
        lua_pushboolean(L, local->is_enemy(e) ? 1 : 0); lua_setfield(L, -2, "is_enemy");
    }
}

int l_local(lua_State* L) {
    std::lock_guard<std::mutex> lock(g_world.mtx);
    if (!g_world.valid || !g_world.local.valid()) {
        lua_pushnil(L);
        return 1;
    }

    LocalPlayer me(g_world.local.controller());
    push_entity(L, g_world.local, nullptr);
    push_vec3(L, me.angles());
    lua_setfield(L, -2, "angles");
    return 1;
}

int l_list(lua_State* L) {
    std::lock_guard<std::mutex> lock(g_world.mtx);

    lua_createtable(L, 0, 0);
    if (!g_world.valid) return 1;

    LocalPlayer me(g_world.local.controller());
    int n = 0;

    for (const Entity& e : g_world.entities) {
        if (n >= kScriptEntityCap) break;
        if (!e.valid()) continue;

        push_entity(L, e, &me);
        lua_rawseti(L, -2, ++n);
    }
    return 1;
}

int l_count(lua_State* L) {
    std::lock_guard<std::mutex> lock(g_world.mtx);
    lua_pushinteger(L, static_cast<lua_Integer>(
        g_world.valid ? g_world.entities.size() : 0));
    return 1;
}

} // namespace

void register_entity_api(lua_State* L) {
    static const luaL_Reg funcs[] = {
        { "local", l_local },
        { "list",  l_list  },
        { "count", l_count },
        { nullptr, nullptr },
    };

    luaL_newlib(L, funcs);
    lua_setglobal(L, "entity");
}
