// src/lua/lua_engine.cpp
#include "lua_engine.hpp"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}

#include <filesystem>
#include <system_error>

#include "api/api.hpp"

namespace {

// Sandbox policy: no io, no os, no package, no coroutine-based escapes.
// Only pure libraries plus the three API tables we register ourselves.
void open_sandbox(lua_State* L) {
    luaL_requiref(L, LUA_GNAME,     luaopen_base,   1); lua_pop(L, 1);
    luaL_requiref(L, LUA_TABLIBNAME, luaopen_table, 1); lua_pop(L, 1);
    luaL_requiref(L, LUA_STRLIBNAME, luaopen_string, 1); lua_pop(L, 1);
    luaL_requiref(L, LUA_MATHLIBNAME, luaopen_math, 1); lua_pop(L, 1);
    luaL_requiref(L, LUA_UTF8LIBNAME, luaopen_utf8, 1); lua_pop(L, 1);
}

int traceback(lua_State* L) {
    const char* msg = lua_tostring(L, 1);
    luaL_traceback(L, L, msg ? msg : "(non-string error)", 1);
    return 1;
}

bool call_protected(lua_State* L, int nargs, int nresults) {
    const int base = lua_gettop(L) - nargs;
    lua_pushcfunction(L, traceback);
    lua_insert(L, base);
    const int rc = lua_pcall(L, nargs, nresults, base);
    lua_remove(L, base);
    return rc == LUA_OK;
}

constexpr const char* kBootstrap = R"lua(
client = client or {}
__event_callbacks = __event_callbacks or {}
__paint_callbacks = __paint_callbacks or {}

function client.on_event(name, fn)
    if type(name) ~= "string" or type(fn) ~= "function" then return false end
    local bucket = __event_callbacks[name]
    if not bucket then bucket = {}; __event_callbacks[name] = bucket end
    bucket[#bucket + 1] = fn
    return true
end

function client.on_paint(fn)
    if type(fn) ~= "function" then return false end
    __paint_callbacks[#__paint_callbacks + 1] = fn
    return true
end
)lua";

} // namespace

LuaEngine::LuaEngine() {
    open_state();
}

LuaEngine::~LuaEngine() {
    if (m_L) lua_close(m_L);
}

void LuaEngine::open_state() {
    m_L = luaL_newstate();
    if (!m_L) return;

    open_sandbox(m_L);
    register_api();

    if (luaL_dostring(m_L, kBootstrap) != LUA_OK) {
        lua_pop(m_L, 1);   // bootstrap is static: a failure here is a build bug, not user input
    }
}

void LuaEngine::register_api() {
    register_render_api(m_L);
    register_entity_api(m_L);
    register_ui_api(m_L);
}

bool LuaEngine::load_script(const std::string& path) {
    if (!m_L || path.empty()) return false;

    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) return false;

    const int top = lua_gettop(m_L);
    if (luaL_loadfile(m_L, path.c_str()) != LUA_OK) {
        lua_settop(m_L, top);
        return false;
    }
    if (!call_protected(m_L, 0, 0)) {
        lua_settop(m_L, top);
        return false;
    }

    m_loaded.push_back(path);
    return true;
}

void LuaEngine::unload_all() {
    if (m_L) lua_close(m_L);
    m_loaded.clear();
    m_L = nullptr;
    open_state();
}

void LuaEngine::fire_event(const char* event_name) {
    if (!m_L || !event_name) return;

    const int top = lua_gettop(m_L);

    lua_getglobal(m_L, "__event_callbacks");
    if (!lua_istable(m_L, -1)) { lua_settop(m_L, top); return; }

    lua_getfield(m_L, -1, event_name);
    if (!lua_istable(m_L, -1)) { lua_settop(m_L, top); return; }

    const int bucket = lua_gettop(m_L);
    const int count  = static_cast<int>(lua_rawlen(m_L, bucket));

    for (int i = 1; i <= count; ++i) {
        lua_rawgeti(m_L, bucket, i);
        if (!lua_isfunction(m_L, -1)) { lua_pop(m_L, 1); continue; }
        if (!call_protected(m_L, 0, 0)) lua_pop(m_L, 1);   // drop the traceback string
        lua_settop(m_L, bucket);
    }

    lua_settop(m_L, top);
}

void LuaEngine::fire_paint(void* draw_list, int screen_w, int screen_h) {
    if (!m_L || !draw_list) return;

    lua_bind_paint(draw_list, screen_w, screen_h);
    const int top = lua_gettop(m_L);

    lua_getglobal(m_L, "__paint_callbacks");
    if (!lua_istable(m_L, -1)) { lua_settop(m_L, top); return; }

    const int bucket = lua_gettop(m_L);
    const int count  = static_cast<int>(lua_rawlen(m_L, bucket));

    for (int i = 1; i <= count; ++i) {
        lua_rawgeti(m_L, bucket, i);
        if (!lua_isfunction(m_L, -1)) { lua_pop(m_L, 1); continue; }

        lua_pushlightuserdata(m_L, draw_list);
        lua_pushinteger(m_L, screen_w);
        lua_pushinteger(m_L, screen_h);

        if (!call_protected(m_L, 3, 0)) lua_pop(m_L, 1);
        lua_settop(m_L, bucket);
    }

    lua_settop(m_L, top);
    lua_unbind_paint();
}
