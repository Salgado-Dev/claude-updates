// src/main.cpp
// claude — external CS2 overlay.
//
// Two threads and one shared snapshot:
//   game thread   — reads the process, updates WorldSnapshot under g_world.mtx
//   render thread — copies the snapshot, draws, never blocks on the game
//
// The Lua state is owned by the render thread. Scripts are never resumed from
// the game thread, so a script cannot observe a half-written frame.
#include <Windows.h>

#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include "imgui.h"

#include "config/config.hpp"
#include "features/aimbot.hpp"
#include "features/antiaim.hpp"
#include "features/esp.hpp"
#include "features/movement.hpp"
#include "features/ragebot.hpp"
#include "features/skinchanger.hpp"
#include "features/triggerbot.hpp"
#include "game/globals.hpp"
#include "game/layout.hpp"
#include "game/paintkits.hpp"
#include "game/player.hpp"
#include "lua/lua_engine.hpp"
#include "overlay/binds.hpp"
#include "overlay/menu.hpp"
#include "overlay/overlay.hpp"
#include "process/memory.hpp"
#include "process/offsets.hpp"

namespace {

constexpr wchar_t kProcessName[] = L"cs2.exe";
constexpr wchar_t kWindowTitle[] = L"Counter-Strike 2";

volatile bool g_running = true;

struct FrameData {
    std::vector<Entity> entities;
    Entity              local;
    Matrix4x4           view_matrix{};
    float               server_time{ 0.f };
    bool                valid{ false };
};

bool key_pressed(int vk) {
    static bool last[256]{};
    const bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
    const bool edge = down && !last[vk & 0xFF];
    last[vk & 0xFF] = down;
    return edge;
}

// Declared here rather than pulled from the SDK: the header symbol depends on
// _WIN32_WINNT and the installed SDK, and this has to build against both.
using SetDpiContextFn = BOOL(WINAPI*)(void*);

void enable_dpi_awareness() {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        auto fn = reinterpret_cast<SetDpiContextFn>(
            reinterpret_cast<void*>(GetProcAddress(user32, "SetProcessDpiAwarenessContext")));

        if (fn) {
            // -4 = PER_MONITOR_AWARE_V2, -3 = PER_MONITOR_AWARE
            if (fn(reinterpret_cast<void*>(static_cast<INT_PTR>(-4)))) return;
            if (fn(reinterpret_cast<void*>(static_cast<INT_PTR>(-3)))) return;
        }
    }
    SetProcessDPIAware();
}

std::vector<Entity> collect_entities(uintptr_t root) {
    // The roster is the ported scan: deep walk of 0x2000 slots, cached, refreshed
    // on a timer. Live fields are re-read from the same controller pointers every
    // pass, so a player who dies or swaps teams is never stale for longer than a
    // frame.
    entity_list::refresh(root);

    const std::vector<uintptr_t>& ctrls = entity_list::controllers();

    std::vector<Entity> out;
    out.reserve(ctrls.size());
    for (uintptr_t ctrl : ctrls) out.emplace_back(ctrl);
    return out;
}

void game_thread() {
    while (g_running && !g_mem.attach(kProcessName)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1500));
    }
    if (!g_running) return;

    g_client = g_mem.base(L"client.dll");
    if (!g_client) {
        g_running = false;
        return;
    }

    // First layout pass happens before anything tries to read an entity.
    layout::detect();
    layout::probe_bones();

    uintptr_t last_controller = 0;
    LocalPlayer local(0);

    while (g_running && g_mem.attached()) {
        const uintptr_t root = entity_list::list_root();
        if (!root) {
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
            continue;
        }

        // Re-derive the two things the dumper cannot tell us if the local pawn
        // changed under us — a map change or a reconnect reuses the process but
        // not the entity layout. Both calls early-out when already answered.
        layout::detect();
        layout::probe_bones();

        const uintptr_t controller = g_mem.read<uintptr_t>(
            g_client + offsets::client::dwLocalPlayerController);

        if (controller != last_controller) {
            last_controller = controller;
            local = LocalPlayer(controller);
        }

        std::vector<Entity> entities = collect_entities(root);

        // Drop the local player from the target list; every feature assumes
        // the vector holds candidates only.
        for (auto it = entities.begin(); it != entities.end(); ) {
            if (it->controller() == controller) it = entities.erase(it);
            else ++it;
        }

        const float now = current_time();

        if (local.valid()) {
            g_aimbot.run(entities, local, now);
            g_ragebot.run(entities, local, now);
            g_triggerbot.run(entities, local, root, now);
            g_movement.run(local);
            g_skinchanger.run(local);
        } else {
            g_movement.reset();
        }

        {
            std::lock_guard<std::mutex> lock(g_world.mtx);
            g_world.entities   = std::move(entities);
            g_world.local      = local.entity();
            g_world.server_time = now;
            g_world.valid      = local.valid();
            g_world.view_matrix = g_mem.read<Matrix4x4>(
                g_client + offsets::client::dwViewMatrix);
            g_world.local_eye    = local.eye();
            g_world.local_origin = local.origin();
            g_world.local_angles = local.angles();
        }

        // One pass every 2 ms: the entity set rarely changes faster than that,
        // and it keeps the reads well inside a frame at 240 Hz.
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}

FrameData take_frame() {
    FrameData f;

    std::lock_guard<std::mutex> lock(g_world.mtx);
    if (!g_world.valid) return f;

    f.entities     = g_world.entities;
    f.local        = g_world.local;
    f.view_matrix  = g_world.view_matrix;
    f.server_time  = g_world.server_time;
    f.valid        = true;
    return f;
}

void run_ui() {
    HWND target = nullptr;
    while (g_running && (target = FindWindowW(nullptr, kWindowTitle)) == nullptr) {
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
    if (!g_running) return;

    if (!g_overlay.create(target)) {
        MessageBoxW(nullptr,
                    L"Overlay nao criou.\n\n"
                    L"Verifique se o jogo esta em janela/borderless, nao em fullscreen exclusivo,\n"
                    L"e se o processo tem o mesmo nivel de integridade do cs2.exe.",
                    L"claude", MB_ICONERROR | MB_OK);
        g_running = false;
        return;
    }

    MSG msg{};
    while (g_running && g_overlay.alive()) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }

        if (key_pressed(VK_INSERT)) g_menu.toggle();
        if (key_pressed(VK_END))    g_running = false;

        // The menu can also close via its own close button, so the window's
        // hit-test state is reconciled from the menu every frame.
        g_overlay.set_interactive(g_menu.is_open());

        const FrameData frame = take_frame();

        g_overlay.begin_frame();   // also glues the window to the client rect

        const float sw = g_overlay.width();
        const float sh = g_overlay.height();
        ImDrawList* bg = ImGui::GetBackgroundDrawList();

        if (frame.valid) {
            LocalPlayer local(frame.local.controller());

            g_esp.draw(bg, frame.entities, frame.view_matrix, local, sw, sh);

            g_lua.fire_event("paint_begin");
            g_lua.fire_paint(bg, static_cast<int>(sw), static_cast<int>(sh));
            g_lua.fire_event("paint_end");
        }

        g_menu.draw();

        // After the menu, so a right-click that opened a capture is already
        // recorded, and before the next draw sees the toggled state.
        binds::poll();

        g_overlay.end_frame();
    }
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
    enable_dpi_awareness();

    // Registry first: the config loader writes saved keys into existing entries.
    binds::init();
    paintkits::load();
    g_config.load("default");

    std::thread worker(game_thread);
    worker.detach();

    run_ui();

    g_running = false;
    g_overlay.destroy();
    g_mem.detach();
    return 0;
}
