// src/lua/api/api_ui.cpp
// ui.* — script access to a whitelisted set of config switches, plus logging.
// A script can only reach fields that are explicitly bound here; there is no
// reflective path into arbitrary memory.
#include "api.hpp"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

#include <Windows.h>
#include <cstring>

#include "../../features/aimbot.hpp"
#include "../../features/antiaim.hpp"
#include "../../features/esp.hpp"
#include "../../features/movement.hpp"
#include "../../features/ragebot.hpp"
#include "../../features/skinchanger.hpp"
#include "../../features/triggerbot.hpp"

namespace {

struct Binding {
    const char* name;
    bool*       target;
};

Binding g_bindings[] = {
    { "aimbot.enabled",     &g_aimcfg.enabled     },
    { "aimbot.team_check",  &g_aimcfg.team_check  },
    { "aimbot.auto_fire",   &g_aimcfg.auto_fire   },
    { "ragebot.enabled",    &g_ragecfg.enabled    },
    { "ragebot.auto_fire",  &g_ragecfg.auto_fire  },
    { "ragebot.prefer_head",&g_ragecfg.prefer_head},
    { "antiaim.enabled",    &g_aacfg.enabled      },
    { "antiaim.desync",     &g_aacfg.desync       },
    { "esp.enabled",        &g_espcfg.enabled     },
    { "esp.boxes",          &g_espcfg.boxes       },
    { "esp.skeleton",       &g_espcfg.skeleton    },
    { "esp.names",          &g_espcfg.name        },
    { "esp.weapons",        &g_espcfg.weapon      },
    { "misc.bunny_hop",     &g_movcfg.bunny_hop   },
    { "misc.auto_strafe",   &g_movcfg.auto_strafe },
    { "trigger.enabled",    &g_trigcfg.enabled    },
    { "trigger.head_only",  &g_trigcfg.head_only  },
    { "skin.enabled",       &g_skincfg.enabled    },
};

bool* find_binding(const char* name) {
    if (!name) return nullptr;
    for (auto& b : g_bindings) {
        if (std::strcmp(b.name, name) == 0) return b.target;
    }
    return nullptr;
}

int l_get(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    bool* slot = find_binding(name);
    if (!slot) {
        lua_pushnil(L);
        return 1;
    }
    lua_pushboolean(L, *slot ? 1 : 0);
    return 1;
}

int l_set(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    if (!lua_isboolean(L, 2)) {
        lua_pushboolean(L, 0);
        return 1;
    }

    bool* slot = find_binding(name);
    if (!slot) {
        lua_pushboolean(L, 0);
        return 1;
    }

    *slot = lua_toboolean(L, 2) != 0;
    lua_pushboolean(L, 1);
    return 1;
}

int l_toggle(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    bool* slot = find_binding(name);
    if (!slot) {
        lua_pushboolean(L, 0);
        return 1;
    }
    *slot = !*slot;
    lua_pushboolean(L, *slot ? 1 : 0);
    return 1;
}

int l_log(lua_State* L) {
    const char* text = luaL_checkstring(L, 1);
    if (text) OutputDebugStringA(text);
    return 0;
}

int l_names(lua_State* L) {
    const int n = static_cast<int>(sizeof(g_bindings) / sizeof(g_bindings[0]));
    lua_createtable(L, n, 0);
    for (int i = 0; i < n; ++i) {
        lua_pushstring(L, g_bindings[i].name);
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}

} // namespace

void register_ui_api(lua_State* L) {
    static const luaL_Reg funcs[] = {
        { "get",    l_get    },
        { "set",    l_set    },
        { "toggle", l_toggle },
        { "log",    l_log    },
        { "names",  l_names  },
        { nullptr, nullptr },
    };

    luaL_newlib(L, funcs);
    lua_setglobal(L, "ui");
}
