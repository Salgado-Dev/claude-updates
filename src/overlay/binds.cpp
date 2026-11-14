// src/overlay/binds.cpp
#include "binds.hpp"

#include <windows.h>

#include <cstdio>
#include <cstring>

#include "../features/aimbot.hpp"
#include "../features/antiaim.hpp"
#include "../features/esp.hpp"
#include "../features/movement.hpp"
#include "../features/ragebot.hpp"
#include "../features/skinchanger.hpp"
#include "../features/triggerbot.hpp"

namespace binds {

namespace {

constexpr int kMaxBinds = 32;

struct Entry {
    const char* id{ nullptr };
    bool*       value{ nullptr };
    int         key{ 0 };
    bool        down{ false };       // physical state on the previous poll
    bool        capturing{ false };
    bool        released{ false };   // right button is up; a key may be taken
};

Entry g_entry[kMaxBinds];
int   g_count = 0;

Entry* find(const char* id) {
    if (!id) return nullptr;
    for (int i = 0; i < g_count; ++i) {
        if (g_entry[i].id && std::strcmp(g_entry[i].id, id) == 0) return &g_entry[i];
    }
    return nullptr;
}

Entry* add(const char* id, bool* value) {
    if (g_count >= kMaxBinds) return nullptr;
    Entry& e = g_entry[g_count++];
    e.id    = id;
    e.value = value;
    return &e;
}

bool capturing_any() {
    for (int i = 0; i < g_count; ++i) {
        if (g_entry[i].capturing) return true;
    }
    return false;
}

bool down(int vk) {
    return vk != 0 && (GetAsyncKeyState(vk) & 0x8000) != 0;
}

// Escape cancels a capture, and the right button started it — neither is a
// usable bind.
bool bindable(int vk) {
    return vk >= 0x01 && vk <= 0xFE && vk != VK_ESCAPE && vk != VK_RBUTTON;
}

} // namespace

// ------------------------------------------------------------------- registry

void init() {
    if (g_count) return;

    add("aimbot.enabled",    &g_aimcfg.enabled);
    add("aimbot.auto_fire",  &g_aimcfg.auto_fire);
    add("ragebot.enabled",   &g_ragecfg.enabled);
    add("ragebot.auto_fire", &g_ragecfg.auto_fire);
    add("antiaim.enabled",   &g_aacfg.enabled);
    add("trigger.enabled",   &g_trigcfg.enabled);
    add("esp.enabled",       &g_espcfg.enabled);
    add("move.bunny_hop",    &g_movcfg.bunny_hop);
    add("move.auto_strafe",  &g_movcfg.auto_strafe);
    add("move.edge_jump",    &g_movcfg.edge_jump);
    add("skin.enabled",      &g_skincfg.enabled);
}

int         count()       { return g_count; }
const char* id_at(int i)  { return (i >= 0 && i < g_count) ? g_entry[i].id : ""; }
int         key_at(int i) { return (i >= 0 && i < g_count) ? g_entry[i].key : 0; }

void set_key(const char* id, int key) {
    Entry* e = find(id);
    if (!e) return;
    e->key  = (key > 0 && key <= 0xFE) ? key : 0;
    e->down = down(e->key);
}

int  key_of(const char* id)       { const Entry* e = find(id); return e ? e->key : 0; }
bool capturing(const char* id)    { const Entry* e = find(id); return e && e->capturing; }
bool any_capturing()              { return capturing_any(); }

void toggle_capture(const char* id) {
    Entry* e = find(id);
    if (!e) return;

    // One capture at a time: opening a second slot must not leave the first one
    // armed, or the next key press would bind both.
    const bool start = !e->capturing;
    for (int i = 0; i < g_count; ++i) g_entry[i].capturing = false;

    if (!start) return;

    e->capturing = true;

    // The button that opened the capture is still held; wait for every mouse
    // button to come up so the click cannot bind itself.
    e->released = !down(VK_LBUTTON) && !down(VK_RBUTTON);
}

void cancel_captures() {
    for (int i = 0; i < g_count; ++i) {
        g_entry[i].capturing = false;
    }
}

void clear(const char* id) {
    Entry* e = find(id);
    if (!e) return;

    e->key       = 0;
    e->down      = false;
    e->capturing = false;
}

// ------------------------------------------------------------------------ poll

void poll() {
    const bool blocked = capturing_any();

    for (int i = 0; i < g_count; ++i) {
        Entry& e = g_entry[i];

        if (e.capturing) {
            // The button that opened the capture is still held; wait for it to
            // come up so it cannot bind itself.
            if (!e.released) {
                if (!down(VK_RBUTTON) && !down(VK_LBUTTON)) e.released = true;
                continue;
            }

            if (down(VK_ESCAPE)) {
                e.capturing = false;
                continue;
            }

            for (int vk = 0x01; vk <= 0xFE; ++vk) {
                if (!bindable(vk) || !down(vk)) continue;

                e.key       = vk;
                e.down      = true;   // this press is consumed by the capture
                e.capturing = false;
                break;
            }
            continue;
        }

        if (!e.value || e.key == 0) {
            e.down = down(e.key);
            continue;
        }

        // A capture elsewhere in the registry must not leak an edge into a
        // toggle, so the previous state is still tracked while blocked.
        const bool now = down(e.key);
        if (!blocked && now && !e.down) *e.value = !*e.value;
        e.down = now;
    }
}

// ----------------------------------------------------------------------- names

const char* key_name(int vk) {
    static char buf[16];

    if (vk >= VK_F1 && vk <= VK_F24) {
        std::snprintf(buf, sizeof(buf), "F%d", vk - VK_F1 + 1);
        return buf;
    }
    if (vk >= 'A' && vk <= 'Z') { buf[0] = static_cast<char>(vk); buf[1] = '\0'; return buf; }
    if (vk >= '0' && vk <= '9') { buf[0] = static_cast<char>(vk); buf[1] = '\0'; return buf; }

    switch (vk) {
        case 0:            return "-";
        case VK_LBUTTON:   return "MB1";
        case VK_MBUTTON:   return "MB3";
        case VK_XBUTTON1:  return "MB4";
        case VK_XBUTTON2:  return "MB5";
        case VK_SPACE:     return "SPACE";
        case VK_TAB:       return "TAB";
        case VK_CAPITAL:   return "CAPS";
        case VK_SHIFT:     return "SHIFT";
        case VK_CONTROL:   return "CTRL";
        case VK_MENU:      return "ALT";
        case VK_INSERT:    return "INS";
        case VK_DELETE:    return "DEL";
        case VK_HOME:      return "HOME";
        case VK_END:       return "END";
        case VK_PRIOR:     return "PGUP";
        case VK_NEXT:      return "PGDN";
        case VK_UP:        return "UP";
        case VK_DOWN:      return "DOWN";
        case VK_LEFT:      return "LEFT";
        case VK_RIGHT:     return "RIGHT";
        case VK_OEM_3:     return "`";
        case VK_OEM_MINUS: return "-";
        case VK_OEM_PLUS:  return "=";
        case VK_OEM_4:     return "[";
        case VK_OEM_6:     return "]";
        case VK_OEM_1:     return ";";
        case VK_OEM_7:     return "'";
        case VK_OEM_COMMA: return ",";
        case VK_OEM_PERIOD:return ".";
        case VK_OEM_2:     return "/";
        default: break;
    }

    std::snprintf(buf, sizeof(buf), "0x%02X", vk);
    return buf;
}

} // namespace binds
