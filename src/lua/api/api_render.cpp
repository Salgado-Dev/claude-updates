// src/lua/api/api_render.cpp
// draw.* — thin wrapper over ImGui's draw list. Coordinates are screen pixels.
#include "api.hpp"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

#include "imgui.h"

namespace {

ImDrawList* g_dl = nullptr;
float       g_w  = 0.f;
float       g_h  = 0.f;

ImU32 col(int r, int g, int b, int a) {
    const int rr = (r < 0) ? 0 : (r > 255 ? 255 : r);
    const int gg = (g < 0) ? 0 : (g > 255 ? 255 : g);
    const int bb = (b < 0) ? 0 : (b > 255 ? 255 : b);
    const int aa = (a < 0) ? 0 : (a > 255 ? 255 : a);
    return IM_COL32(rr, gg, bb, aa);
}

int arg_int(lua_State* L, int idx, int fallback) {
    if (lua_isnoneornil(L, idx)) return fallback;
    return static_cast<int>(luaL_checkinteger(L, idx));
}

lua_Number arg_num(lua_State* L, int idx, lua_Number fallback) {
    if (lua_isnoneornil(L, idx)) return fallback;
    return luaL_checknumber(L, idx);
}

bool have_context(lua_State* L) {
    if (g_dl) return true;
    lua_pushboolean(L, 0);
    return false;
}

int l_line(lua_State* L) {
    if (!have_context(L)) return 1;
    const float x1 = static_cast<float>(luaL_checknumber(L, 1));
    const float y1 = static_cast<float>(luaL_checknumber(L, 2));
    const float x2 = static_cast<float>(luaL_checknumber(L, 3));
    const float y2 = static_cast<float>(luaL_checknumber(L, 4));
    const int r = arg_int(L, 5, 255), g = arg_int(L, 6, 255), b = arg_int(L, 7, 255);
    const int a = arg_int(L, 8, 255);
    const float th = static_cast<float>(arg_num(L, 9, 1.0));

    g_dl->AddLine({ x1, y1 }, { x2, y2 }, col(r, g, b, a), th);
    lua_pushboolean(L, 1);
    return 1;
}

int l_rect(lua_State* L) {
    if (!have_context(L)) return 1;
    const float x1 = static_cast<float>(luaL_checknumber(L, 1));
    const float y1 = static_cast<float>(luaL_checknumber(L, 2));
    const float x2 = static_cast<float>(luaL_checknumber(L, 3));
    const float y2 = static_cast<float>(luaL_checknumber(L, 4));
    const int r = arg_int(L, 5, 255), g = arg_int(L, 6, 255), b = arg_int(L, 7, 255);
    const int a = arg_int(L, 8, 255);
    const float th = static_cast<float>(arg_num(L, 9, 1.0));
    const float rounding = static_cast<float>(arg_num(L, 10, 0.0));

    g_dl->AddRect({ x1, y1 }, { x2, y2 }, col(r, g, b, a), rounding, 0, th);
    lua_pushboolean(L, 1);
    return 1;
}

int l_filled_rect(lua_State* L) {
    if (!have_context(L)) return 1;
    const float x1 = static_cast<float>(luaL_checknumber(L, 1));
    const float y1 = static_cast<float>(luaL_checknumber(L, 2));
    const float x2 = static_cast<float>(luaL_checknumber(L, 3));
    const float y2 = static_cast<float>(luaL_checknumber(L, 4));
    const int r = arg_int(L, 5, 255), g = arg_int(L, 6, 255), b = arg_int(L, 7, 255);
    const int a = arg_int(L, 8, 255);
    const float rounding = static_cast<float>(arg_num(L, 9, 0.0));

    g_dl->AddRectFilled({ x1, y1 }, { x2, y2 }, col(r, g, b, a), rounding);
    lua_pushboolean(L, 1);
    return 1;
}

int l_text(lua_State* L) {
    if (!have_context(L)) return 1;
    const float x = static_cast<float>(luaL_checknumber(L, 1));
    const float y = static_cast<float>(luaL_checknumber(L, 2));
    const int r = arg_int(L, 3, 255), g = arg_int(L, 4, 255), b = arg_int(L, 5, 255);
    const int a = arg_int(L, 6, 255);
    const char* text = luaL_checkstring(L, 7);
    if (!text) return 0;

    g_dl->AddText({ x, y }, col(r, g, b, a), text);
    lua_pushboolean(L, 1);
    return 1;
}

int l_circle(lua_State* L) {
    if (!have_context(L)) return 1;
    const float x = static_cast<float>(luaL_checknumber(L, 1));
    const float y = static_cast<float>(luaL_checknumber(L, 2));
    const float radius = static_cast<float>(luaL_checknumber(L, 3));
    const int r = arg_int(L, 4, 255), g = arg_int(L, 5, 255), b = arg_int(L, 6, 255);
    const int a = arg_int(L, 7, 255);
    const int segments = arg_int(L, 8, 24);
    const float th = static_cast<float>(arg_num(L, 9, 1.0));

    if (radius <= 0.f) return 0;
    g_dl->AddCircle({ x, y }, radius, col(r, g, b, a), segments, th);
    lua_pushboolean(L, 1);
    return 1;
}

int l_gradient_rect(lua_State* L) {
    if (!have_context(L)) return 1;
    const float x1 = static_cast<float>(luaL_checknumber(L, 1));
    const float y1 = static_cast<float>(luaL_checknumber(L, 2));
    const float x2 = static_cast<float>(luaL_checknumber(L, 3));
    const float y2 = static_cast<float>(luaL_checknumber(L, 4));
    const ImU32 top    = col(arg_int(L, 5, 255), arg_int(L, 6, 255), arg_int(L, 7, 255), arg_int(L, 8, 255));
    const ImU32 bottom = col(arg_int(L, 9, 255), arg_int(L, 10, 255), arg_int(L, 11, 255), arg_int(L, 12, 255));

    g_dl->AddRectFilledMultiColor({ x1, y1 }, { x2, y2 }, top, top, bottom, bottom);
    lua_pushboolean(L, 1);
    return 1;
}

int l_screen(lua_State* L) {
    lua_pushnumber(L, g_w);
    lua_pushnumber(L, g_h);
    return 2;
}

int l_measure(lua_State* L) {
    const char* text = luaL_checkstring(L, 1);
    if (!text) { lua_pushnumber(L, 0); lua_pushnumber(L, 0); return 2; }
    const ImVec2 size = ImGui::CalcTextSize(text);
    lua_pushnumber(L, size.x);
    lua_pushnumber(L, size.y);
    return 2;
}

} // namespace

void lua_bind_paint(void* draw_list, int screen_w, int screen_h) {
    g_dl = static_cast<ImDrawList*>(draw_list);
    g_w  = static_cast<float>(screen_w);
    g_h  = static_cast<float>(screen_h);
}

void lua_unbind_paint() {
    g_dl = nullptr;
}

void register_render_api(lua_State* L) {
    static const luaL_Reg funcs[] = {
        { "line",          l_line          },
        { "rect",          l_rect          },
        { "filled_rect",   l_filled_rect   },
        { "text",          l_text          },
        { "circle",        l_circle        },
        { "gradient_rect", l_gradient_rect },
        { "screen",        l_screen        },
        { "measure",       l_measure       },
        { nullptr, nullptr },
    };

    luaL_newlib(L, funcs);
    lua_setglobal(L, "draw");
}
