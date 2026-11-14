// src/overlay/menu.hpp
#pragma once

#include <array>
#include <cstddef>

class Menu {
public:
    void draw();
    bool is_open() const { return m_open; }
    void toggle();

private:
    // Pages.
    void page_aimbot();
    void page_visuals();
    void page_misc();
    void page_skin();
    void page_keys();
    void page_lua();
    void page_config();

    void aim_legit();
    void aim_rage();
    void aim_antiaim();

    void draw_sidebar(float x, float y, float w, float h);
    void draw_header(float x, float y, float w, float h);
    void draw_footer(float x, float y, float w, float h);
    void handle_drag(float x, float y, float w, float h);

    void log(const char* line);
    void close();

    bool  m_open{ false };
    float m_pos_x{ -1.f };
    float m_pos_y{ -1.f };
    float m_appear{ 0.f };

    int m_tab{ 0 };
    int m_aim_sub{ 0 };
    int m_skin_tab{ 0 };          // weapon category shown in the strip
    int m_skin_weapon{ -1 };      // index into kWeapons, -1 = nothing selected
    int m_skin_rarity{ 0 };       // rarity filter, 0 = any
    float m_skin_flash{ 0.f };    // "applied" line in the preview, decays in draw()
    std::array<char, 40> m_skin_query{};

    std::array<char, 64>   m_search{};
    std::array<char, 64>   m_config_name{};
    std::array<char, 512>  m_script_path{};
    std::array<char, 4096> m_console{};
};

inline Menu g_menu;
