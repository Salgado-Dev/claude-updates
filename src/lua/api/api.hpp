// src/lua/api/api.hpp
// Registration entry points for the script-facing API. Each api_*.cpp defines one.
#pragma once

struct lua_State;

void register_render_api(lua_State* L);
void register_entity_api(lua_State* L);
void register_ui_api(lua_State* L);

// Paint context: the engine binds the ImDrawList for the duration of a paint
// callback, so scripts never hold a raw pointer across frames.
void lua_bind_paint(void* draw_list, int screen_w, int screen_h);
void lua_unbind_paint();
