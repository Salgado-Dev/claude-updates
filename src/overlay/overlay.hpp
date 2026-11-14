// src/overlay/overlay.hpp
// Layered, click-through D3D11 window glued to the game client area.
#pragma once

#include <Windows.h>
#include <d3d11.h>

#include <functional>

class Overlay {
public:
    bool create(HWND target);
    void destroy();

    void begin_frame();
    void end_frame();

    // Click-through when false (game keeps mouse), hit-testable and focusable
    // when true (menu owns the cursor). Safe to call every frame.
    void set_interactive(bool on);
    bool interactive() const { return m_interactive; }

    bool  alive() const;
    HWND  hwnd()  const { return m_hwnd; }
    HWND  target() const { return m_target; }

    // The device the menu's textures have to be created on.
    ID3D11Device* device() const { return m_device; }

    float width()  const { return m_width; }
    float height() const { return m_height; }

    using DrawCB = std::function<void()>;
    void set_draw_callback(DrawCB cb) { m_draw = std::move(cb); }

private:
    bool  create_window();
    bool  create_device();
    void  release_device();
    void  sync_to_target();
    void  apply_input_style();

    static LRESULT CALLBACK wnd_proc(HWND, UINT, WPARAM, LPARAM);

    HWND                    m_target{ nullptr };
    HWND                    m_hwnd{ nullptr };
    ID3D11Device*           m_device{ nullptr };
    ID3D11DeviceContext*    m_context{ nullptr };
    IDXGISwapChain*         m_swapchain{ nullptr };
    ID3D11RenderTargetView* m_rtv{ nullptr };

    float   m_width{ 1920.f };
    float   m_height{ 1080.f };
    bool    m_imgui{ false };
    bool    m_interactive{ false };
    RECT    m_last_rect{};
    bool    m_rect_valid{ false };
    DrawCB  m_draw;
};

inline Overlay g_overlay;
