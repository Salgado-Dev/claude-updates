// src/lua/lua_engine.hpp
#pragma once

#include <string>
#include <vector>

struct lua_State;

class LuaEngine {
public:
    LuaEngine();
    ~LuaEngine();

    LuaEngine(const LuaEngine&) = delete;
    LuaEngine& operator=(const LuaEngine&) = delete;

    bool load_script(const std::string& path);
    void unload_all();

    const std::vector<std::string>& loaded_scripts() const { return m_loaded; }

    void fire_event(const char* event_name);
    void fire_paint(void* draw_list, int screen_w, int screen_h);

private:
    void open_state();
    void register_api();

    lua_State*               m_L{ nullptr };
    std::vector<std::string> m_loaded;
};

inline LuaEngine g_lua;
