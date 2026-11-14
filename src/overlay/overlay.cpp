// src/overlay/overlay.cpp
#include "overlay.hpp"

#include <dwmapi.h>

#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"

#include "assets.hpp"
#include "ui.hpp"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace {

constexpr wchar_t kClassName[] = L"claude_overlay";

// SetForegroundWindow is refused when the calling process is not the foreground
// process. Attaching to the foreground thread's input queue bypasses that.
void force_foreground(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd)) return;

    const HWND fg = GetForegroundWindow();
    if (fg == hwnd) return;

    DWORD fg_pid = 0;
    const DWORD fg_thread = fg ? GetWindowThreadProcessId(fg, &fg_pid) : 0;
    const DWORD self_thread = GetCurrentThreadId();

    if (fg_thread != 0 && fg_thread != self_thread) {
        AttachThreadInput(fg_thread, self_thread, TRUE);
        BringWindowToTop(hwnd);
        SetForegroundWindow(hwnd);
        SetActiveWindow(hwnd);
        AttachThreadInput(fg_thread, self_thread, FALSE);
    } else {
        BringWindowToTop(hwnd);
        SetForegroundWindow(hwnd);
    }
}

// The palette and metrics live in ui.cpp. Kept as a named step so create() reads
// in the order the context is built.
void apply_theme() {
    ImGui::StyleColorsDark();
    ui::apply_style();
}

} // namespace

bool Overlay::create(HWND target) {
    if (!target || !IsWindow(target)) return false;
    m_target = target;

    if (!create_window()) return false;
    if (!create_device()) { destroy(); return false; }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    m_imgui = true;

    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableGamepad;
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;

    // Fonts before the first NewFrame: the DX11 backend builds the atlas lazily,
    // but the path must be registered while the atlas is still mutable.
    ui::load_fonts();
    apply_theme();

    if (!ImGui_ImplWin32_Init(m_hwnd))       { destroy(); return false; }
    if (!ImGui_ImplDX11_Init(m_device, m_context)) { destroy(); return false; }

    // Texture loader needs the device that is now alive.
    assets::init(m_device);

    ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
    UpdateWindow(m_hwnd);
    return true;
}

bool Overlay::create_window() {
    RECT r{};
    GetClientRect(m_target, &r);
    m_width  = static_cast<float>(r.right - r.left);
    m_height = static_cast<float>(r.bottom - r.top);
    if (m_width < 1.f || m_height < 1.f) return false;

    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = wnd_proc;
    wc.hInstance     = GetModuleHandleW(nullptr);
    wc.lpszClassName = kClassName;
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassExW(&wc);

    POINT origin{ r.left, r.top };
    ClientToScreen(m_target, &origin);

    m_hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TOOLWINDOW,
        kClassName, L"claude",
        WS_POPUP,
        origin.x, origin.y,
        static_cast<int>(m_width), static_cast<int>(m_height),
        nullptr, nullptr, wc.hInstance, nullptr);

    if (!m_hwnd) return false;

    // Fully transparent by default; only ImGui's draw list paints pixels.
    SetLayeredWindowAttributes(m_hwnd, 0, 255, LWA_ALPHA);

    MARGINS margins{ -1, -1, -1, -1 };
    DwmExtendFrameIntoClientArea(m_hwnd, &margins);

    // Start click-through: the game owns the cursor until the menu opens.
    apply_input_style();
    return true;
}

void Overlay::apply_input_style() {
    if (!m_hwnd) return;

    const LONG_PTR want_transparent = m_interactive ? 0 : WS_EX_TRANSPARENT;
    const LONG_PTR want_noactivate  = m_interactive ? 0 : WS_EX_NOACTIVATE;

    LONG_PTR ex = GetWindowLongPtrW(m_hwnd, GWL_EXSTYLE);
    LONG_PTR next = (ex & ~(WS_EX_TRANSPARENT | WS_EX_NOACTIVATE))
                  | want_transparent | want_noactivate;
    if (next == ex) return;

    SetWindowLongPtrW(m_hwnd, GWL_EXSTYLE, next);
    SetWindowPos(m_hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_FRAMECHANGED | SWP_NOACTIVATE);
}

void Overlay::set_interactive(bool on) {
    if (!m_hwnd || m_interactive == on) return;
    m_interactive = on;

    apply_input_style();

    if (on) {
        ShowWindow(m_hwnd, SW_SHOW);
        force_foreground(m_hwnd);
        // The ImGui Win32 backend samples the cursor from the client area, so
        // the OS cursor has to actually be over this window.
        SetFocus(m_hwnd);
    } else {
        // Hand input back: park the cursor state and let the game reclaim focus.
        if (m_target && IsWindow(m_target)) SetForegroundWindow(m_target);
    }
}

bool Overlay::create_device() {
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount        = 2;
    sd.BufferDesc.Width   = static_cast<UINT>(m_width);
    sd.BufferDesc.Height  = static_cast<UINT>(m_height);
    sd.BufferDesc.Format  = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 0;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.BufferUsage        = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow       = m_hwnd;
    sd.SampleDesc.Count   = 1;
    sd.SampleDesc.Quality = 0;
    sd.Windowed           = TRUE;
    sd.SwapEffect         = DXGI_SWAP_EFFECT_DISCARD;

    D3D_FEATURE_LEVEL levels[]{ D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };
    D3D_FEATURE_LEVEL got{};

    const HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
        levels, _countof(levels), D3D11_SDK_VERSION,
        &sd, &m_swapchain, &m_device, &got, &m_context);
    if (FAILED(hr)) return false;

    ID3D11Texture2D* back = nullptr;
    if (FAILED(m_swapchain->GetBuffer(0, IID_PPV_ARGS(&back)))) return false;
    m_device->CreateRenderTargetView(back, nullptr, &m_rtv);
    back->Release();
    return m_rtv != nullptr;
}

void Overlay::release_device() {
    // Textures hold the device alive through their SRVs, so they go first.
    assets::shutdown();

    if (m_rtv)       { m_rtv->Release();       m_rtv = nullptr; }
    if (m_swapchain) { m_swapchain->Release();  m_swapchain = nullptr; }
    if (m_context)   { m_context->Release();    m_context = nullptr; }
    if (m_device)    { m_device->Release();     m_device = nullptr; }
}

void Overlay::sync_to_target() {
    if (!m_target || !IsWindow(m_target)) return;

    RECT r{};
    GetClientRect(m_target, &r);
    POINT origin{ r.left, r.top };
    ClientToScreen(m_target, &origin);

    const float w = static_cast<float>(r.right - r.left);
    const float h = static_cast<float>(r.bottom - r.top);
    if (w < 1.f || h < 1.f) return;

    const RECT want{ origin.x, origin.y, origin.x + r.right - r.left, origin.y + r.bottom - r.top };
    const bool moved = !m_rect_valid ||
                       want.left   != m_last_rect.left  || want.top    != m_last_rect.top ||
                       want.right  != m_last_rect.right || want.bottom != m_last_rect.bottom;

    if (moved) {
        SetWindowPos(m_hwnd, HWND_TOPMOST, origin.x, origin.y,
                     static_cast<int>(w), static_cast<int>(h),
                     SWP_NOACTIVATE | SWP_NOOWNERZORDER);
        m_last_rect  = want;
        m_rect_valid = true;
    }

    if (w == m_width && h == m_height) return;

    m_width  = w;
    m_height = h;

    // Rebuild the swapchain at the new size; ImGui handles the rest.
    if (m_context) m_context->OMSetRenderTargets(0, nullptr, nullptr);
    if (m_rtv)     { m_rtv->Release(); m_rtv = nullptr; }

    if (m_swapchain) {
        if (FAILED(m_swapchain->ResizeBuffers(0, static_cast<UINT>(w), static_cast<UINT>(h),
                                              DXGI_FORMAT_UNKNOWN, 0))) {
            release_device();
            create_device();
            return;
        }
        ID3D11Texture2D* back = nullptr;
        if (SUCCEEDED(m_swapchain->GetBuffer(0, IID_PPV_ARGS(&back)))) {
            m_device->CreateRenderTargetView(back, nullptr, &m_rtv);
            back->Release();
        }
    }
}

void Overlay::begin_frame() {
    sync_to_target();

    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();

    if (m_draw) m_draw();
}

void Overlay::end_frame() {
    ImGui::Render();

    constexpr float clear[4]{ 0.f, 0.f, 0.f, 0.f };
    m_context->OMSetRenderTargets(1, &m_rtv, nullptr);
    m_context->ClearRenderTargetView(m_rtv, clear);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    m_swapchain->Present(0, 0);   // no vsync: the overlay follows the game's own pacing
}

bool Overlay::alive() const {
    return m_hwnd != nullptr && IsWindow(m_target) != FALSE && IsWindow(m_hwnd) != FALSE;
}

void Overlay::destroy() {
    if (m_imgui) {
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        m_imgui = false;
    }

    release_device();

    if (m_hwnd) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
    UnregisterClassW(kClassName, GetModuleHandleW(nullptr));
}

LRESULT CALLBACK Overlay::wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) return 1;

    switch (msg) {
        case WM_SETCURSOR:
            // Without this the game's hidden-cursor state leaks onto the menu.
            if (LOWORD(lp) == HTCLIENT) {
                SetCursor(LoadCursorW(nullptr, IDC_ARROW));
                return TRUE;
            }
            break;

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;

        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
