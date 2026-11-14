// src/overlay/menu.cpp
#include "menu.hpp"

#include "imgui.h"

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "../config/config.hpp"
#include "../features/aimbot.hpp"
#include "../features/antiaim.hpp"
#include "../features/esp.hpp"
#include "../features/movement.hpp"
#include "../features/ragebot.hpp"
#include "../features/skinchanger.hpp"
#include "../features/triggerbot.hpp"
#include "../game/paintkits.hpp"
#include "../game/weapon.hpp"
#include "../lua/lua_engine.hpp"
#include "../process/memory.hpp"

#include "binds.hpp"
#include "assets.hpp"
#include "ui.hpp"

namespace {

constexpr float kWinW = 884.f;
constexpr float kWinH = 700.f;
constexpr float kColGap = 12.f;

constexpr const char* kTabNames[]{
    "AIMBOT", "VISUALS", "MISC", "SKIN", "KEYS", "LUA", "CONFIG"
};
constexpr int kTabCount = static_cast<int>(sizeof(kTabNames) / sizeof(kTabNames[0]));

constexpr const char* kTitles[]{
    "Aim control", "Visuals", "Miscellaneous", "Skin changer",
    "Key bindings", "Lua runtime", "Configurations"
};
constexpr const char* kSubtitles[]{
    "Acquisition, smoothing and recoil",
    "Player overlay, colours and range",
    "Movement, triggerbot and utility",
    "Paint kits, wear and seed",
    "Every toggle in a single table",
    "Scripts, events and console output",
    "Presets, files and defaults"
};

constexpr const char* kGates[]{ "Off", "Crosshair", "Spotted", "Strict" };

constexpr const char* kPitches[]{ "Down", "Up", "Zero", "Jitter" };
constexpr const char* kYawBase[]{ "Local", "At enemy", "Away" };
constexpr const char* kQualities[]{ "Unusual", "Normal" };

constexpr const char* kBones[]{ "Head", "Neck", "Chest", "Stomach", "Pelvis" };
constexpr int kBoneIds[]{ bone_id::head, bone_id::neck, bone_id::spine_2,
                          bone_id::spine_1, bone_id::pelvis };
constexpr int kBoneCount = static_cast<int>(sizeof(kBones) / sizeof(kBones[0]));

// Every item definition index the skin page can key an override by, grouped the
// way the buy menu groups them. Gloves are absent on purpose: they hang off the
// player pawn, not off the weapon roster the changer walks.
enum class WeaponTab { pistols, smgs, rifles, snipers, heavy, gear, knives, count };

struct WeaponEntry {
    int       def;
    WeaponTab tab;
};

constexpr WeaponEntry kWeapons[]{
    {   1, WeaponTab::pistols }, {   2, WeaponTab::pistols },
    {   3, WeaponTab::pistols }, {   4, WeaponTab::pistols },
    {  30, WeaponTab::pistols }, {  32, WeaponTab::pistols },
    {  36, WeaponTab::pistols }, {  61, WeaponTab::pistols },
    {  63, WeaponTab::pistols }, {  64, WeaponTab::pistols },

    {  17, WeaponTab::smgs    }, {  19, WeaponTab::smgs    },
    {  23, WeaponTab::smgs    }, {  24, WeaponTab::smgs    },
    {  26, WeaponTab::smgs    }, {  33, WeaponTab::smgs    },
    {  34, WeaponTab::smgs    },

    {   7, WeaponTab::rifles  }, {   8, WeaponTab::rifles  },
    {  10, WeaponTab::rifles  }, {  13, WeaponTab::rifles  },
    {  16, WeaponTab::rifles  }, {  39, WeaponTab::rifles  },
    {  60, WeaponTab::rifles  },

    {   9, WeaponTab::snipers }, {  11, WeaponTab::snipers },
    {  38, WeaponTab::snipers }, {  40, WeaponTab::snipers },

    {  14, WeaponTab::heavy   }, {  25, WeaponTab::heavy   },
    {  27, WeaponTab::heavy   }, {  28, WeaponTab::heavy   },
    {  29, WeaponTab::heavy   }, {  35, WeaponTab::heavy   },

    {  31, WeaponTab::gear    },

    { 500, WeaponTab::knives  }, { 503, WeaponTab::knives  },
    { 505, WeaponTab::knives  }, { 506, WeaponTab::knives  },
    { 507, WeaponTab::knives  }, { 508, WeaponTab::knives  },
    { 509, WeaponTab::knives  }, { 512, WeaponTab::knives  },
    { 514, WeaponTab::knives  }, { 515, WeaponTab::knives  },
    { 516, WeaponTab::knives  }, { 517, WeaponTab::knives  },
    { 518, WeaponTab::knives  }, { 519, WeaponTab::knives  },
    { 520, WeaponTab::knives  }, { 521, WeaponTab::knives  },
    { 522, WeaponTab::knives  }, { 523, WeaponTab::knives  },
    { 525, WeaponTab::knives  }, { 526, WeaponTab::knives  },
};
constexpr int kWeaponCount = static_cast<int>(sizeof(kWeapons) / sizeof(kWeapons[0]));

constexpr const char* kWeaponTabs[]{
    "PISTOLS", "SMGS", "RIFLES", "SNIPERS", "HEAVY", "GEAR", "KNIVES"
};
constexpr int kWeaponTabCount = static_cast<int>(sizeof(kWeaponTabs) / sizeof(kWeaponTabs[0]));
static_assert(kWeaponTabCount == static_cast<int>(WeaponTab::count),
              "one tab label per WeaponTab");

// Paint kit names read "AK-47 | Nightwish". The card sits under a weapon that
// already says AK-47, so it shows the pattern only.
std::string pattern_of(const char* full) {
    std::string s = full ? full : "";
    const std::size_t bar = s.rfind('|');
    if (bar != std::string::npos) s.erase(0, bar + 1);
    while (!s.empty() && s.front() == ' ') s.erase(s.begin());
    return s;
}

std::string shorten(std::string s, std::size_t max) {
    if (s.size() <= max) return s;
    if (max <= 2) { s.resize(max); return s; }
    s.resize(max - 2);
    return s + "..";
}

// One selectable line with a right-aligned chip. Used by the weapon list, where
// every row carries the kit currently bound to it.
bool list_row(const char* label, const char* chip, bool selected, bool chip_dim) {
    ImGui::PushID(label);

    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float  w = ImGui::GetContentRegionAvail().x;

    ImGui::InvisibleButton("##row", ImVec2(w, ui::kRowH));
    const bool hovered = ImGui::IsItemHovered();
    const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);

    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + ui::kRowH),
                      selected ? ui::with_alpha(ui::c_accent, 0.16f)
                               : (hovered ? ui::c_card_hi
                                          : ui::with_alpha(ui::c_card, 0.42f)), 6.f);

    if (selected) {
        dl->AddRectFilled(ImVec2(p.x, p.y + 7.f),
                          ImVec2(p.x + 2.f, p.y + ui::kRowH - 7.f), ui::c_accent, 2.f);
    }

    dl->AddText(ImVec2(p.x + 12.f, p.y + (ui::kRowH - ImGui::GetFontSize()) * 0.5f),
                selected ? ui::c_text : ui::c_dim, label);

    const ImVec2 ts = ImGui::CalcTextSize(chip);
    dl->AddText(ImVec2(p.x + w - 12.f - ts.x, p.y + (ui::kRowH - ts.y) * 0.5f),
                chip_dim ? ui::with_alpha(ui::c_dim, 0.55f) : ui::c_accent, chip);

    ImGui::PopID();
    return clicked;
}

int bone_index(int id) {
    for (int i = 0; i < kBoneCount; ++i) {
        if (kBoneIds[i] == id) return i;
    }
    return 0;
}

// Deterministic colour per kit id for the skin cards. The golden-ratio hue
// step keeps neighbours in the grid visually apart without a real palette.
ImU32 kit_colour(int kit) {
    if (kit <= 0) return ui::c_dim;

    const float h = std::fmod(static_cast<float>(kit) * 0.6180339887f, 1.f);
    const float s = 0.52f;
    const float v = 0.92f;
    const float c = v * s;
    const float x = c * (1.f - std::fabs(std::fmod(h * 6.f, 2.f) - 1.f));
    const float m = v - c;
    float r, g, b;
    if      (h < 1.f / 6.f) { r = c; g = x; b = 0.f; }
    else if (h < 2.f / 6.f) { r = x; g = c; b = 0.f; }
    else if (h < 3.f / 6.f) { r = 0.f; g = c; b = x; }
    else if (h < 4.f / 6.f) { r = 0.f; g = x; b = c; }
    else if (h < 5.f / 6.f) { r = x; g = 0.f; b = c; }
    else                    { r = c; g = 0.f; b = x; }
    return IM_COL32(static_cast<int>((r + m) * 255.f),
                    static_cast<int>((g + m) * 255.f),
                    static_cast<int>((b + m) * 255.f), 255);
}

// Rarity colour from the kit table, or the deterministic hue when the file does
// not carry one. Skin cards and their fallback silhouettes share the tint.
ImU32 kit_tint(int index, int kit) {
    const uint32_t rgb = paintkits::colour_at(index);
    if (rgb != 0) {
        return IM_COL32(static_cast<int>((rgb >> 16) & 0xFFu),
                        static_cast<int>((rgb >> 8) & 0xFFu),
                        static_cast<int>(rgb & 0xFFu), 255);
    }
    return kit_colour(kit);
}

// Two equal columns in one row. The table sizes the row to the taller cell, so
// the left panel never leaves a gap under the right one.
struct Columns {
    Columns() {
        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(kColGap * 0.5f, 0.f));
        m_ok = ImGui::BeginTable("##columns", 2,
                                 ImGuiTableFlags_SizingStretchSame |
                                 ImGuiTableFlags_NoSavedSettings);
        if (m_ok) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
        }
    }

    ~Columns() {
        if (m_ok) ImGui::EndTable();
        ImGui::PopStyleVar();
    }

    Columns(const Columns&) = delete;
    Columns& operator=(const Columns&) = delete;

    void next() { if (m_ok) ImGui::TableNextColumn(); }

    bool m_ok{ false };
};

void empty_state() {
    ui::gap(36.f);
    ImGui::PushFont(ui::font_small);
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(ui::c_dim));
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 24.f);
    ImGui::TextUnformatted("nothing matches that search.");
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

// Vector silhouette in a normalised 100x40 box, used when
// res/weapons/<def>.png is not on disk so the picker is never blank.
void draw_weapon_art(ImDrawList* dl, weapons::Class cls, ImVec2 origin, ImVec2 size, ImU32 col) {
    if (!dl) return;

    const float w = size.x;
    const float h = size.y;
    if (w <= 1.f || h <= 1.f) return;

    const ImVec2 a(origin.x + w * 0.52f, origin.y + h * 0.46f); // receiver
    const ImVec2 b(origin.x + w * 0.93f, origin.y + h * 0.50f); // muzzle

    const auto line = [&](ImVec2 p, ImVec2 q, float t) {
        dl->AddLine(p, q, col, t);
    };
    const auto seg = [&](float f, float i, float g, float j, float t) {
        line(ImVec2(origin.x + w * f, origin.y + h * i),
             ImVec2(origin.x + w * g, origin.y + h * j), t);
    };

    switch (cls) {
        case weapons::Class::rifle:
        case weapons::Class::machinegun:
            line(a, b, std::max(2.f, h * 0.09f));
            seg(0.42f, 0.58f, 0.34f, 0.86f, std::max(2.f, h * 0.08f)); // grip
            seg(0.55f, 0.50f, 0.60f, 0.34f, std::max(1.5f, h * 0.06f)); // sight
            seg(0.66f, 0.54f, 0.66f, 0.68f, std::max(1.5f, h * 0.06f)); // mag
            seg(0.90f, 0.48f, 0.96f, 0.44f, std::max(1.5f, h * 0.06f)); // muzzle
            break;
        case weapons::Class::sniper:
            line(a, b, std::max(2.f, h * 0.08f));
            seg(0.20f, 0.47f, 0.96f, 0.48f, std::max(1.5f, h * 0.05f)); // long barrel
            seg(0.55f, 0.47f, 0.61f, 0.33f, std::max(1.5f, h * 0.06f)); // scope
            seg(0.42f, 0.54f, 0.35f, 0.84f, std::max(2.f, h * 0.08f));
            seg(0.68f, 0.52f, 0.68f, 0.66f, std::max(1.5f, h * 0.06f));
            seg(0.08f, 0.50f, 0.20f, 0.50f, std::max(2.f, h * 0.08f)); // stock
            break;
        case weapons::Class::smg:
        case weapons::Class::shotgun:
            line(a, b, std::max(2.f, h * 0.09f));
            seg(0.44f, 0.54f, 0.38f, 0.80f, std::max(2.f, h * 0.08f));
            seg(0.63f, 0.54f, 0.63f, 0.72f, std::max(1.5f, h * 0.06f));
            seg(0.86f, 0.48f, 0.90f, 0.42f, std::max(1.5f, h * 0.06f));
            break;
        case weapons::Class::pistol:
            line(ImVec2(origin.x + w * 0.28f, origin.y + h * 0.44f),
                 ImVec2(origin.x + w * 0.74f, origin.y + h * 0.44f),
                 std::max(2.f, h * 0.10f));
            seg(0.38f, 0.47f, 0.33f, 0.76f, std::max(2.f, h * 0.09f)); // grip
            seg(0.66f, 0.42f, 0.70f, 0.36f, std::max(1.5f, h * 0.06f)); // sight
            break;
        case weapons::Class::knife:
            seg(0.20f, 0.50f, 0.62f, 0.42f, std::max(2.5f, h * 0.10f)); // blade
            seg(0.62f, 0.42f, 0.80f, 0.56f, std::max(2.f, h * 0.08f)); // handle
            seg(0.46f, 0.48f, 0.50f, 0.62f, std::max(1.5f, h * 0.06f)); // guard
            line(ImVec2(origin.x + w * 0.62f, origin.y + h * 0.42f),
                 ImVec2(origin.x + w * 0.80f, origin.y + h * 0.56f),
                 std::max(2.f, h * 0.08f));
            break;
        case weapons::Class::other:
        default:
            dl->AddRect(origin, ImVec2(origin.x + w * 0.92f, origin.y + h * 0.60f),
                        col, 0, 0, std::max(1.5f, h * 0.05f));
            break;
    }
}

// ---------------------------------------------------------------- skin widgets

// Rarity names in drop order, so the filter reads like the game's own ladder
// instead of alphabetically. Index 0 is "no filter".
const std::vector<const char*>& rarity_names() {
    static std::vector<const char*> out;
    if (!out.empty()) return out;

    static const char* const kOrder[]{
        "Consumer Grade", "Industrial Grade", "Mil-Spec Grade",
        "Restricted", "Classified", "Covert", "Contraband"
    };

    out.push_back("Any rarity");

    for (const char* wanted : kOrder) {
        for (int i = 0, n = paintkits::count(); i < n; ++i) {
            if (std::strcmp(paintkits::rarity_at(i), wanted) == 0) {
                out.push_back(wanted);
                break;
            }
        }
    }

    return out;
}

// Table index for a kit id, or -1. The grid already walks the table; this is for
// the single lookup the preview needs.
int kit_index_of(int id) {
    for (int i = 0, n = paintkits::count(); i < n; ++i) {
        if (paintkits::id_at(i) == id) return i;
    }
    return -1;
}

std::string lowered(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

bool contains_ci(const char* hay, const char* needle) {
    if (!needle || !*needle) return true;
    if (!hay) return false;

    return lowered(hay).find(lowered(needle)) != std::string::npos;
}

// Render inside [a,b], letterboxed with a little breathing room. A missing
// texture falls back to the vector silhouette in the rarity tint.
void art(ImDrawList* dl, ImTextureID tex, weapons::Class cls, ImU32 tint,
         ImVec2 a, ImVec2 b) {
    const float w = b.x - a.x;
    const float h = b.y - a.y;

    if (tex) {
        float iw = 0.f;
        float ih = 0.f;
        assets::size_of(tex, &iw, &ih);

        if (iw > 1.f && ih > 1.f) {
            const float fit = std::min(w / iw, h / ih) * 0.90f;
            const ImVec2 sz(iw * fit, ih * fit);
            const ImVec2 at(a.x + (w - sz.x) * 0.5f, a.y + (h - sz.y) * 0.5f);

            dl->AddImage(tex, at, ImVec2(at.x + sz.x, at.y + sz.y));
        } else {
            dl->AddImage(tex, a, b);
        }
        return;
    }

    draw_weapon_art(dl, cls, ImVec2(a.x + w * 0.05f, a.y + h * 0.20f),
                    ImVec2(w * 0.90f, h * 0.60f), ui::with_alpha(tint, 0.88f));
}

// Inventory tile: flat panel, render, one-line name bar, rarity rule along the
// bottom. Square corners and no gradient — the game's own inspect grid.
bool tile(int id, const char* label, ImTextureID tex, weapons::Class cls,
          ImU32 tint, bool selected, float w, float h) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 e(p.x + w, p.y + h);

    ImGui::PushID(id);
    ImGui::PushID(label);

    ImGui::InvisibleButton("##tile", ImVec2(w, h));
    const bool hovered = ImGui::IsItemHovered();
    const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);

    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(p, e, selected ? ui::with_alpha(ui::c_accent, 0.12f)
                                     : (hovered ? ui::c_card_hi : ui::c_card), 4.f);

    const ImVec2 ia(p.x + 5.f, p.y + 5.f);
    const ImVec2 ib(e.x - 5.f, e.y - 27.f);

    dl->AddRectFilled(ia, ib, ui::with_alpha(ui::c_panel, 0.80f), 3.f);
    art(dl, tex, cls, tint, ia, ib);

    // Name bar sits on the bottom edge, full width, with the rarity rule under.
    dl->AddRectFilled(ImVec2(p.x, e.y - 23.f), e,
                      ui::with_alpha(ui::c_panel, 0.96f), 3.f,
                      ImDrawFlags_RoundCornersBottom);
    dl->AddRectFilled(ImVec2(p.x, e.y - 3.f), ImVec2(e.x, e.y - 1.f),
                      ui::with_alpha(tint, 0.90f), 1.f);

    dl->AddRect(p, e, selected ? ui::c_accent
                               : (hovered ? ui::c_card_hi : ui::with_alpha(ui::c_stroke, 0.75f)),
                4.f, 0, selected ? 1.5f : 1.f);

    ImGui::PushFont(ui::font_small);
    dl->AddText(ImVec2(p.x + 7.f, e.y - 19.f), selected ? ui::c_text : ui::c_dim, label);
    ImGui::PopFont();

    ImGui::PopID();
    ImGui::PopID();
    return clicked;
}

// One weapon in the strip: render only, name on hover, accent underline when it
// is the one being inspected.
bool weapon_icon(int def, ImTextureID tex, weapons::Class cls, bool selected,
                 float w, float h) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 e(p.x + w, p.y + h);

    ImGui::PushID(def);

    ImGui::InvisibleButton("##wicon", ImVec2(w, h));
    const bool hovered = ImGui::IsItemHovered();
    const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);

    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(p, e, selected ? ui::with_alpha(ui::c_accent, 0.14f)
                                     : (hovered ? ui::c_card_hi : ui::with_alpha(ui::c_card, 0.85f)),
                      4.f);
    art(dl, tex, cls, selected ? ui::c_accent : ui::c_dim,
        ImVec2(p.x + 3.f, p.y + 3.f), ImVec2(e.x - 3.f, e.y - 3.f));

    dl->AddRect(p, e, selected ? ui::c_accent : ui::with_alpha(ui::c_stroke, 0.55f),
                4.f, 0, selected ? 1.5f : 1.f);

    if (hovered) ImGui::SetTooltip("%s", weapons::display_name(def));

    ImGui::PopID();
    return clicked;
}

// The inspect panel: weapon name and power chip on top, big render in the
// middle, pattern and rarity along the bottom edge.
void preview_panel(float w, float h, int def, const char* pattern, const char* rarity,
                   ImTextureID tex, weapons::Class cls, ImU32 tint,
                   bool* enabled, float flash) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 e(p.x + w, p.y + h);

    ImGui::Dummy(ImVec2(w, h));
    const ImVec2 after = ImGui::GetCursorScreenPos();

    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(p, e, ui::with_alpha(ui::c_panel, 0.92f), 6.f);
    dl->AddRect(p, e, ui::with_alpha(ui::c_stroke, 0.85f), 6.f, 0, 1.f);

    const char* name = def > 0 ? weapons::display_name(def).data() : "no weapon";
    dl->AddText(ImVec2(p.x + 14.f, p.y + 12.f), ui::c_text, name);

    // Power chip: the only place the changer's state shows on this page.
    const char* chip = *enabled ? "ON" : "OFF";
    const ImVec2 chip_size = ImGui::CalcTextSize(chip);
    const float  chip_w = chip_size.x + 18.f;
    const ImVec2 c0(e.x - 12.f - chip_w, p.y + 10.f);
    const ImVec2 c1(e.x - 12.f, p.y + 28.f);

    ImGui::SetCursorScreenPos(c0);
    ImGui::InvisibleButton("##power", ImVec2(chip_w, 18.f));
    const bool chip_hover = ImGui::IsItemHovered();
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
        *enabled = !*enabled;
        // A click is an order: force the next tick to rewrite every weapon so the
        // toggle lands in the hands instead of waiting for a config reload.
        g_skinchanger.request_refresh();
    }

    dl->AddRectFilled(c0, c1,
                      ui::with_alpha(*enabled ? ui::c_good : ui::c_dim,
                                     chip_hover ? 0.30f : 0.16f), 4.f);
    dl->AddText(ImVec2(c0.x + 9.f, c0.y + 2.f),
                *enabled ? ui::c_good : ui::c_dim, chip);

    // Soft backdrop behind the render: three nested fills of the same colour, so
    // the centre reads a shade lighter than the panel and the gun sits in a
    // pool of light instead of floating on a flat slab.
    const ImVec2 ga(p.x + 16.f, p.y + 30.f);
    const ImVec2 gb(e.x - 16.f, e.y - 28.f);

    for (int i = 3; i >= 1; --i) {
        const float k     = static_cast<float>(i) / 3.f;
        const float pad_x = (gb.x - ga.x) * (1.f - k) * 0.20f;
        const float pad_y = (gb.y - ga.y) * (1.f - k) * 0.26f;

        dl->AddRectFilled(ImVec2(ga.x + pad_x, ga.y + pad_y),
                          ImVec2(gb.x - pad_x, gb.y - pad_y),
                          ui::with_alpha(ui::c_card_hi, 0.22f), 8.f);
    }

    art(dl, tex, cls, tint, ga, gb);

    if (flash > 0.f) {
        dl->AddRectFilled(ImVec2(p.x + 1.f, e.y - 25.f), ImVec2(e.x - 1.f, e.y - 23.f),
                          ui::with_alpha(ui::c_good, flash), 1.f);
    }

    dl->AddRectFilled(ImVec2(p.x + 1.f, e.y - 3.f), ImVec2(e.x - 1.f, e.y - 1.f),
                      ui::with_alpha(tint, 0.90f), 1.f);

    dl->AddText(ImVec2(p.x + 14.f, e.y - 21.f), tint, pattern);

    if (rarity && *rarity) {
        const ImVec2 rs = ImGui::CalcTextSize(rarity);
        dl->AddText(ImVec2(e.x - 14.f - rs.x, e.y - 21.f), ui::c_dim, rarity);
    }

    ImGui::SetCursorScreenPos(after);
}

struct BindInfo {
    const char* id;
    const char* label;
};

constexpr BindInfo kBindList[]{
    { "aimbot.enabled",    "Aim assist" },
    { "aimbot.auto_fire",  "Aim auto fire" },
    { "ragebot.enabled",   "Ragebot" },
    { "ragebot.auto_fire", "Rage auto fire" },
    { "antiaim.enabled",   "Anti-aim" },
    { "trigger.enabled",   "Triggerbot" },
    { "esp.enabled",       "Player ESP" },
    { "move.bunny_hop",    "Bunny hop" },
    { "move.auto_strafe",  "Auto strafe" },
    { "move.edge_jump",    "Edge jump" },
    { "skin.enabled",      "Skin changer" }
};
constexpr int kBindCount = static_cast<int>(sizeof(kBindList) / sizeof(kBindList[0]));

} // namespace

// ---------------------------------------------------------------------- helpers

void Menu::log(const char* line) {
    if (!line) return;

    const std::size_t used = std::strlen(m_console.data());
    if (used + 2 >= m_console.size()) {
        m_console[0] = '\0';
        return;
    }

    std::snprintf(m_console.data() + used, m_console.size() - used, "%s\n", line);
}

void Menu::close() {
    m_open = false;
    ui::cancel_capture();
    binds::cancel_captures();
    ui::filter.clear();
    m_search.fill('\0');
}

void Menu::toggle() {
    if (m_open) close();
    else        m_open = true;
}

// ---------------------------------------------------------------------- chrome

void Menu::handle_drag(float x, float y, float w, float h) {
    const float search_w = 214.f;
    const float handle_w = std::max(w - 20.f - search_w - 46.f - 24.f, 40.f);

    ImGui::SetCursorScreenPos(ImVec2(x + 20.f, y + 8.f));
    ImGui::InvisibleButton("##drag", ImVec2(handle_w, h - 16.f));

    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
        const ImVec2 d = ImGui::GetIO().MouseDelta;
        m_pos_x += d.x;
        m_pos_y += d.y;
    }
}

void Menu::draw_sidebar(float x, float y, float w, float h) {
    ImGui::SetCursorScreenPos(ImVec2(x, y));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.f, 16.f));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.f, 0.f, 0.f, 0.f));
    ImGui::BeginChild("##sidebar", ImVec2(w, h), ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    ImDrawList* dl = ImGui::GetWindowDrawList();

    const ImVec2 origin = ImGui::GetCursorScreenPos();

    for (int i = 0; i < 3; ++i) {
        const ImVec2 e(origin.x + 6.f + static_cast<float>(i) * 11.f, origin.y + 11.f);
        dl->AddCircleFilled(e, 3.6f, i == 1 ? ui::c_accent : ui::c_accent2);
        dl->AddCircleFilled(e, 1.3f, ui::c_bg);
    }

    dl->AddText(ui::font_big, ui::font_big->FontSize,
                ImVec2(origin.x + 44.f, origin.y - 4.f), ui::c_text, "claude");
    dl->AddText(ui::font_small, ui::font_small->FontSize,
                ImVec2(origin.x + 2.f, origin.y + 27.f), ui::c_dim,
                "cs2 external  \xc2\xb7  v1.0.0");

    ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + 58.f));
    ImGui::Dummy(ImVec2(1.f, 4.f));

    for (int i = 0; i < kTabCount; ++i) {
        if (ui::tab(kTabNames[i], m_tab == i, i)) {
            m_tab = i;
            m_search.fill('\0');
            ui::filter.clear();
            ui::cancel_capture();
        }
        ImGui::Dummy(ImVec2(1.f, 3.f));
    }

    // Bottom status card.
    const float cw = w - 28.f;
    ImGui::SetCursorPos(ImVec2(14.f, h - 116.f));
    const ImVec2 p = ImGui::GetCursorScreenPos();

    ImGui::Dummy(ImVec2(cw, 92.f));

    dl->AddRectFilled(p, ImVec2(p.x + cw, p.y + 92.f), ui::with_alpha(ui::c_card, 0.55f), 8.f);
    dl->AddRect(p, ImVec2(p.x + cw, p.y + 92.f), ui::c_stroke, 8.f, 0, 1.f);

    int bound = 0;
    for (int i = 0; i < kBindCount; ++i) {
        if (binds::key_of(kBindList[i].id)) ++bound;
    }

    char value[48]{};

    dl->AddText(ui::font_small, ui::font_small->FontSize,
                ImVec2(p.x + 12.f, p.y + 11.f), ui::c_dim, "BINDS");

    std::snprintf(value, sizeof(value), "%d / %d", bound, kBindCount);
    {
        const ImVec2 ts = ui::font_small->CalcTextSizeA(ui::font_small->FontSize, FLT_MAX, 0.f, value);
        dl->AddText(ui::font_small, ui::font_small->FontSize,
                    ImVec2(p.x + cw - 12.f - ts.x, p.y + 11.f), ui::c_text, value);
    }

    dl->AddText(ui::font_small, ui::font_small->FontSize,
                ImVec2(p.x + 12.f, p.y + 38.f), ui::c_dim, "MENU");

    {
        const char* key = "INSERT";
        const ImVec2 ts = ui::font_small->CalcTextSizeA(ui::font_small->FontSize, FLT_MAX, 0.f, key);
        dl->AddText(ui::font_small, ui::font_small->FontSize,
                    ImVec2(p.x + cw - 12.f - ts.x, p.y + 38.f), ui::c_accent, key);
    }

    dl->AddText(ui::font_small, ui::font_small->FontSize,
                ImVec2(p.x + 12.f, p.y + 65.f), ui::c_dim, "RUNTIME");

    {
        const bool live = g_mem.attached();
        const char* key = live ? "attached" : "waiting";

        const ImVec2 ts = ui::font_small->CalcTextSizeA(ui::font_small->FontSize, FLT_MAX, 0.f, key);
        dl->AddText(ui::font_small, ui::font_small->FontSize,
                    ImVec2(p.x + cw - 12.f - ts.x, p.y + 65.f),
                    live ? ui::c_good : ui::c_warn, key);
    }

    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
}

void Menu::draw_header(float x, float y, float w, float h) {
    const int tab = std::clamp(m_tab, 0, kTabCount - 1);

    handle_drag(x, y, w, h);

    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddText(ui::font_big, ui::font_big->FontSize,
                ImVec2(x + 22.f, y + 9.f), ui::c_text, kTitles[tab]);
    dl->AddText(ui::font_small, ui::font_small->FontSize,
                ImVec2(x + 23.f, y + 36.f), ui::c_dim, kSubtitles[tab]);

    const float search_w = 214.f;
    const float search_x = x + w - 16.f - 34.f - 10.f - search_w;

    ImGui::SetCursorScreenPos(ImVec2(search_x, y + 16.f));
    if (ui::search_box(m_search.data(), m_search.size(), search_w)) {
        ui::filter = m_search.data();
    }

    const ImVec2 cb(x + w - 50.f, y + 16.f);
    ImGui::SetCursorScreenPos(cb);
    ImGui::InvisibleButton("##close", ImVec2(26.f, 26.f));

    const bool hovered = ImGui::IsItemHovered();

    dl->AddRectFilled(cb, ImVec2(cb.x + 26.f, cb.y + 26.f),
                      hovered ? ui::with_alpha(ui::c_bad, 0.18f)
                              : ui::with_alpha(ui::c_card, 0.7f), 6.f);

    const ImU32 xc = hovered ? ui::c_bad : ui::c_dim;
    dl->AddLine(ImVec2(cb.x + 9.f, cb.y + 9.f), ImVec2(cb.x + 17.f, cb.y + 17.f), xc, 1.5f);
    dl->AddLine(ImVec2(cb.x + 17.f, cb.y + 9.f), ImVec2(cb.x + 9.f, cb.y + 17.f), xc, 1.5f);

    if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) close();
}

void Menu::draw_footer(float x, float y, float w, float h) {
    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddText(ui::font_small, ui::font_small->FontSize,
                ImVec2(x + 20.f, y + 8.f), ui::c_dim,
                "claude 1.0.0  \xc2\xb7  right-click a switch to bind it");

    char buf[64]{};
    std::snprintf(buf, sizeof(buf), "%.0f fps", ImGui::GetIO().Framerate);

    const ImVec2 ts = ui::font_small->CalcTextSizeA(ui::font_small->FontSize, FLT_MAX, 0.f, buf);
    dl->AddText(ui::font_small, ui::font_small->FontSize,
                ImVec2(x + w - ts.x - 20.f, y + 8.f), ui::c_good, buf);

    (void)h;
}

// ---------------------------------------------------------------------- pages

void Menu::page_aimbot() {
    const char* const kSub[]{ "LEGIT", "RAGE", "ANTI-AIM" };
    ui::segmented(kSub, 3, &m_aim_sub);
    ui::gap(2.f);

    switch (m_aim_sub) {
        case 0:  aim_legit();   break;
        case 1:  aim_rage();    break;
        default: aim_antiaim(); break;
    }
}

void Menu::aim_legit() {
    Columns c;

    if (ui::section("AIM ASSIST")) {
        ui::toggle("Enabled", &g_aimcfg.enabled, "aimbot.enabled");
        ui::toggle("Auto fire", &g_aimcfg.auto_fire, "aimbot.auto_fire");
        ui::toggle("Team check", &g_aimcfg.team_check);
        ui::gap(4.f);
        ui::toggle("Hold to aim", &g_aimcfg.on_key);
        if (g_aimcfg.on_key) {
            ui::key_row("Aim key", &g_aimcfg.key);
        }
    }

    if (ui::section("TARGETING")) {
        int bi = bone_index(g_aimcfg.bone);
        if (ui::combo("Hitbox", &bi, kBones, kBoneCount)) {
            g_aimcfg.bone = kBoneIds[bi];
        }
        ui::slider_float("FOV", &g_aimcfg.fov, 0.5f, 40.f, "%.1f deg");
        ui::slider_float("Smooth", &g_aimcfg.smooth, 1.f, 40.f, "%.1f");
        ui::slider_float("Max distance", &g_aimcfg.max_distance, 256.f, 8192.f, "%.0f");
        ui::slider_float("Min health", &g_aimcfg.min_health, 0.f, 100.f, "%.0f");
    }

    c.next();

    if (ui::section("VISIBILITY")) {
        ui::toggle("Wall gate", &g_aimcfg.wall_check);
        if (g_aimcfg.wall_check) {
            ui::combo("Gate", &g_aimcfg.wall_mode, kGates, 4);
            ui::toggle("Wallbang", &g_aimcfg.wallbang);
        }
    }

    if (ui::section("RECOIL")) {
        ui::slider_float("RCS X", &g_aimcfg.rcs_x, 0.f, 2.f, "%.2f");
        ui::slider_float("RCS Y", &g_aimcfg.rcs_y, 0.f, 2.f, "%.2f");
    }
}

void Menu::aim_rage() {
    Columns c;

    if (ui::section("RAGEBOT")) {
        ui::toggle("Enabled", &g_ragecfg.enabled, "ragebot.enabled");
        ui::toggle("Auto fire", &g_ragecfg.auto_fire, "ragebot.auto_fire");
        ui::toggle("Team check", &g_ragecfg.team_check);
        ui::toggle("Prefer head", &g_ragecfg.prefer_head);
        ui::toggle("Visible only", &g_ragecfg.visible_only);
        ui::gap(4.f);
        ui::toggle("Force safe", &g_ragecfg.force_safe);
        if (g_ragecfg.force_safe) {
            ui::slider_float("Safe radius", &g_ragecfg.safe_radius, 40.f, 900.f, "%.0f");
        }
    }

    c.next();

    if (ui::section("TARGETING")) {
        ui::slider_float("FOV", &g_ragecfg.fov, 10.f, 180.f, "%.0f deg");
        ui::slider_float("Max distance", &g_ragecfg.max_distance, 256.f, 8192.f, "%.0f");
        ui::slider_int("Min hitchance", &g_ragecfg.min_hitchance, 0, 100, "%");
        ui::slider_int("Min damage", &g_ragecfg.min_damage, 1, 130);
        ui::slider_float("Smooth", &g_ragecfg.smooth, 1.f, 20.f, "%.1f");
        ui::gap(4.f);
        ui::toggle("Hold to aim", &g_ragecfg.on_key);
        if (g_ragecfg.on_key) {
            ui::key_row("Aim key", &g_ragecfg.key);
        }
    }
}

void Menu::aim_antiaim() {
    Columns c;

    if (ui::section("ANTI-AIM")) {
        ui::toggle("Enabled", &g_aacfg.enabled, "antiaim.enabled");
        ui::combo("Pitch", &g_aacfg.pitch_mode, kPitches, 4);
        ui::combo("Yaw base", &g_aacfg.yaw_base, kYawBase, 3);
        ui::slider_int("Yaw add", &g_aacfg.yaw_add, -180, 180);
        ui::gap(4.f);
        ui::toggle("Jitter", &g_aacfg.jitter);
        if (g_aacfg.jitter) {
            ui::slider_int("Jitter range", &g_aacfg.jitter_range, 0, 180);
        }
    }

    c.next();

    if (ui::section("DESYNC")) {
        ui::toggle("Desync", &g_aacfg.desync);
        if (g_aacfg.desync) {
            ui::key_row("Flip key", &g_aacfg.desync_flip_key);
        }
        ui::toggle("Extend", &g_aacfg.extend);
        ui::gap(4.f);
        ui::slider_int("Fakelag ticks", &g_aacfg.fakelag_ticks, 0, 16);
        ui::toggle("Fakelag on move", &g_aacfg.fakelag_on_move);
        ui::toggle("Fakelag on shoot", &g_aacfg.fakelag_on_shoot);
    }
}

void Menu::page_visuals() {
    Columns c;

    if (ui::section("PLAYERS")) {
        ui::toggle("Enabled", &g_espcfg.enabled, "esp.enabled");
        ui::gap(4.f);
        ui::toggle("Boxes", &g_espcfg.boxes);
        if (g_espcfg.boxes) {
            ui::toggle("Corner box", &g_espcfg.box_corner);
            ui::toggle("Filled box", &g_espcfg.box_filled);
        }
        ui::toggle("Skeleton", &g_espcfg.skeleton);
        ui::toggle("Head dot", &g_espcfg.head_dot);
        ui::toggle("Health bar", &g_espcfg.health_bar);
        ui::toggle("Armor bar", &g_espcfg.armor_bar);
        ui::toggle("Name", &g_espcfg.name);
        ui::toggle("Weapon", &g_espcfg.weapon);
        ui::toggle("Distance", &g_espcfg.distance);
        ui::toggle("Flags", &g_espcfg.flags);
        ui::toggle("Offscreen arrows", &g_espcfg.offscreen);
    }

    c.next();

    if (ui::section("COLOURS")) {
        ui::color_row("Enemy", g_espcfg.color_enemy.data());
        ui::color_row("Team", g_espcfg.color_team.data());
        ui::color_row("Downed", g_espcfg.color_downed.data());
        ui::color_row("Skeleton", g_espcfg.color_skeleton.data());
        ui::color_row("Visible", g_espcfg.color_visible.data());
    }

    if (ui::section("RANGE")) {
        ui::slider_float("Max distance", &g_espcfg.max_distance, 128.f, 8192.f, "%.0f");
        ui::slider_float("Box padding", &g_espcfg.box_padding, 0.f, 8.f, "%.1f");
    }
}

void Menu::page_misc() {
    Columns c;

    if (ui::section("MOVEMENT")) {
        ui::toggle("Bunny hop", &g_movcfg.bunny_hop, "move.bunny_hop");
        ui::toggle("Auto strafe", &g_movcfg.auto_strafe, "move.auto_strafe");
        ui::toggle("Edge jump", &g_movcfg.edge_jump, "move.edge_jump");
        ui::gap(4.f);
        ui::toggle("Hold jump key", &g_movcfg.jump_key_hold);
        ui::key_row("Jump key", &g_movcfg.bhop_key);
        ui::slider_float("Strafe gain", &g_movcfg.strafe_gain, 0.1f, 3.f, "%.2f");
    }

    c.next();

    if (ui::section("TRIGGERBOT")) {
        ui::toggle("Enabled", &g_trigcfg.enabled, "trigger.enabled");
        ui::gap(4.f);
        ui::toggle("Hold to fire", &g_trigcfg.on_key);
        if (g_trigcfg.on_key) {
            ui::key_row("Fire key", &g_trigcfg.key);
        }
        ui::toggle("Team check", &g_trigcfg.team_check);
        ui::toggle("Head only", &g_trigcfg.head_only);
        ui::gap(4.f);
        ui::toggle("Wall gate", &g_trigcfg.wall_check);
        if (g_trigcfg.wall_check) {
            ui::combo("Gate", &g_trigcfg.wall_mode, kGates, 4);
        }
        ui::slider_float("Delay", &g_trigcfg.delay_ms, 0.f, 300.f, "%.0f ms");
        ui::slider_float("Jitter", &g_trigcfg.jitter_ms, 0.f, 120.f, "%.0f ms");
        ui::slider_float("Max distance", &g_trigcfg.max_distance, 256.f, 8192.f, "%.0f");
    }
}

void Menu::page_skin() {
    if (!ui::section("SKIN CHANGER")) return;

    ui::segmented(kWeaponTabs, kWeaponTabCount, &m_skin_tab);
    ui::gap(6.f);

    // A tab switch lands on that tab's first weapon, so the strip, the preview
    // and the grid never disagree about what is being inspected.
    int first_of_tab = -1;
    for (int i = 0; i < kWeaponCount; ++i) {
        if (static_cast<int>(kWeapons[i].tab) == m_skin_tab) {
            first_of_tab = i;
            break;
        }
    }

    if (m_skin_weapon < 0 || m_skin_weapon >= kWeaponCount ||
        static_cast<int>(kWeapons[m_skin_weapon].tab) != m_skin_tab) {
        m_skin_weapon = first_of_tab;
    }

    // Weapon strip: one flat row of renders. The cell width compresses to fit
    // the category, so a tab with twenty guns still lands as a single clean row
    // instead of a scrollbar in a 44px strip.
    ImGui::PushStyleColor(ImGuiCol_ChildBg,
                          ImGui::ColorConvertU32ToFloat4(ui::with_alpha(ui::c_panel, 0.45f)));
    ImGui::BeginChild("##strip", ImVec2(0.f, 44.f), ImGuiChildFlags_None,
                      ImGuiWindowFlags_HorizontalScrollbar);

    int tab_count = 0;
    for (int i = 0; i < kWeaponCount; ++i) {
        if (static_cast<int>(kWeapons[i].tab) == m_skin_tab) ++tab_count;
    }

    constexpr float icon_h = 36.f;

    // Knife rosters run to twenty; a tighter gap keeps a full category on one
    // row instead of spilling into a scrollbar.
    const float icon_gap = tab_count > 12 ? 2.f : 4.f;

    const float strip_w = ImGui::GetContentRegionAvail().x;
    const float icon_w  = tab_count > 0
        ? std::clamp((strip_w - (tab_count - 1) * icon_gap) / tab_count, 26.f, 58.f)
        : 58.f;

    int shown = 0;
    for (int i = 0; i < kWeaponCount; ++i) {
        if (static_cast<int>(kWeapons[i].tab) != m_skin_tab) continue;
        if (shown++ > 0) ImGui::SameLine(0.f, icon_gap);

        const int def = kWeapons[i].def;

        char path[48]{};
        std::snprintf(path, sizeof(path), "res/weapons/%d.png", def);

        if (weapon_icon(def, assets::texture(path), weapons::class_of(def),
                        m_skin_weapon == i, icon_w, icon_h)) {
            m_skin_weapon = i;
        }
    }

    ImGui::EndChild();
    ImGui::PopStyleColor();

    const int def = m_skin_weapon >= 0 ? kWeapons[m_skin_weapon].def : 0;

    const auto kit_it = g_skincfg.per_weapon.find(def);
    const int  current = kit_it == g_skincfg.per_weapon.end() ? 0 : kit_it->second;
    const int  kit_index = current > 0 ? kit_index_of(current) : -1;

    const std::string pattern = current > 0
        ? shorten(pattern_of(paintkits::name_of(current)), 44)
        : std::string("No skin");
    const std::string rarity = kit_index >= 0 ? paintkits::rarity_at(kit_index) : "";

    const ImU32 tint = kit_index >= 0 ? kit_tint(kit_index, current) : ui::c_dim;

    char hero[64]{};
    if (current > 0) {
        std::snprintf(hero, sizeof(hero), "res/skins/%d_%d.png", current, def);
    } else {
        std::snprintf(hero, sizeof(hero), "res/weapons/%d.png", def);
    }

    ui::gap(8.f);

    preview_panel(ImGui::GetContentRegionAvail().x, 150.f, def, pattern.c_str(),
                  rarity.c_str(), assets::texture(hero), weapons::class_of(def), tint,
                  &g_skincfg.enabled, m_skin_flash);

    // Filters: rarity, name search, the wear/seed panel behind Setup, and the
    // one destructive control on the page.
    ui::gap(8.f);

    const auto& rarities = rarity_names();
    int rarity_pick = std::clamp(m_skin_rarity, 0, static_cast<int>(rarities.size()) - 1);

    if (ImGui::BeginTable("##skin_filters", 4,
                          ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings)) {
        ImGui::TableSetupColumn("rarity", ImGuiTableColumnFlags_WidthFixed, 178.f);
        ImGui::TableSetupColumn("search", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("setup",  ImGuiTableColumnFlags_WidthFixed, 76.f);
        ImGui::TableSetupColumn("clear",  ImGuiTableColumnFlags_WidthFixed, 92.f);

        ImGui::TableNextRow();

        ImGui::TableNextColumn();
        if (ui::combo("Rarity", &rarity_pick, rarities.data(),
                      static_cast<int>(rarities.size()))) {
            m_skin_rarity = rarity_pick;
        }

        ImGui::TableNextColumn();
        ui::search_box(m_skin_query.data(), m_skin_query.size(), 0.f, "Search skins");

        ImGui::TableNextColumn();
        if (ui::button("Setup", ImVec2(68.f, ui::kRowH))) {
            ImGui::OpenPopup("##skin_setup");
        }

        ImGui::TableNextColumn();
        if (ui::button("Clear all", ImVec2(86.f, ui::kRowH))) {
            g_skincfg.per_weapon.clear();
            g_skinchanger.request_refresh();
            m_skin_flash = 1.f;
        }

        ImGui::EndTable();
    }

    ImGui::SetNextWindowSize(ImVec2(250.f, 0.f), ImGuiCond_Appearing);

    if (ImGui::BeginPopup("##skin_setup")) {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.f, 12.f));

        ui::slider_float("Wear", &g_skincfg.wear, 0.f, 1.f, "%.4f");
        ui::slider_int("Seed", &g_skincfg.seed, 0, 1000);
        ui::slider_int("StatTrak", &g_skincfg.stat_trak, -1, 1000);

        static int quality = 0;
        quality = std::clamp(g_skincfg.entity_quality - 3, 0, 1);
        if (ui::combo("Quality", &quality, kQualities, 2)) {
            g_skincfg.entity_quality = quality + 3;
            g_skinchanger.request_refresh();
        }

        ui::gap(4.f);
        ui::hint("wear, seed and StatTrak apply to every weapon.");

        ImGui::PopStyleVar();
        ImGui::EndPopup();
    }

    // Tile grid. Fills whatever height is left, so the page itself never
    // scrolls — only the thumbnails do.
    ui::gap(8.f);

    constexpr float tile_gap = 6.f;
    constexpr float tile_min = 128.f;   // narrowest tile width that still reads

    ImGui::PushStyleColor(ImGuiCol_ChildBg,
                          ImGui::ColorConvertU32ToFloat4(ui::with_alpha(ui::c_panel, 0.45f)));
    ImGui::BeginChild("##skins", ImVec2(0.f, ImGui::GetContentRegionAvail().y),
                      ImGuiChildFlags_None, ImGuiWindowFlags_AlwaysVerticalScrollbar);

    // Width and height are both derived from the space the child actually got,
    // so the grid lands flush on every resolution instead of leaving a gap or a
    // clipped third row.
    const float grid_w = ImGui::GetContentRegionAvail().x;
    const float grid_h = ImGui::GetContentRegionAvail().y;

    const int   per_row = std::max(1, static_cast<int>((grid_w + tile_gap) / tile_min));
    const float tile_w  = std::min(168.f,
                                   (grid_w - (per_row - 1) * tile_gap) / per_row);

    const int   rows   = grid_h >= 186.f ? 2 : 1;
    const float tile_h = std::clamp((grid_h - (rows - 1) * tile_gap) / rows, 84.f, 132.f);

    int col = 0;

    if (tile(0, "No Skin", nullptr, weapons::class_of(def), ui::c_dim, current == 0,
             tile_w, tile_h)) {
        g_skincfg.per_weapon.erase(def);
        g_skinchanger.request_refresh();
        m_skin_flash = 1.f;
    }

    if (++col >= per_row) col = 0;

    const char* query       = m_skin_query.data();
    const char* want_rarity = m_skin_rarity > 0
        ? rarities[static_cast<std::size_t>(m_skin_rarity)] : nullptr;

    for (int i = 0; i < paintkits::count(); ++i) {
        if (!paintkits::matches(i, def)) continue;
        if (want_rarity && std::strcmp(paintkits::rarity_at(i), want_rarity) != 0) continue;
        if (!contains_ci(paintkits::name_at(i), query)) continue;

        if (col > 0) ImGui::SameLine(0.f, tile_gap);

        const int kit = paintkits::id_at(i);

        char skin_path[64]{};
        std::snprintf(skin_path, sizeof(skin_path), "res/skins/%d_%d.png", kit, def);

        const std::string label = shorten(pattern_of(paintkits::name_at(i)), 15);

        if (tile(kit, label.c_str(), assets::texture(skin_path), weapons::class_of(def),
                 kit_tint(i, kit), kit == current, tile_w, tile_h)) {
            g_skincfg.per_weapon[def] = kit;
            // Picking a skin is the order: never leave the changer off behind a
            // click, or the tile looks broken.
            g_skincfg.enabled = true;
            g_skinchanger.request_refresh();
            m_skin_flash = 1.f;
        }

        if (++col == per_row) col = 0;
    }

    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void Menu::page_keys() {
    if (ui::section("BOUND TOGGLES")) {
        for (int i = 0; i < kBindCount; ++i) {
            ui::bind_row(kBindList[i].label, kBindList[i].id);
        }
        ui::gap(6.f);
        if (ui::button("Clear every bind")) {
            for (int i = 0; i < kBindCount; ++i) binds::clear(kBindList[i].id);
        }
    }

    if (ui::section("CONTEXT")) {
        ui::status_row("Menu key", "INSERT", ui::c_text);
        ui::status_row("Capture", binds::any_capturing() ? "waiting" : "idle",
                       binds::any_capturing() ? ui::c_warn : ui::c_good);
        ui::status_row("Registry", "11 toggles", ui::c_text);
    }
}

void Menu::page_lua() {
    if (ui::section("SCRIPT")) {
        ui::input_text("Path", m_script_path.data(), m_script_path.size(),
                       "Absolute or relative to the working directory.");

        ui::gap(6.f);

        if (ui::button("Load", ImVec2(84.f, 28.f), true)) {
            const bool ok = g_lua.load_script(m_script_path.data());
            log(ok ? "loaded" : "load failed");
        }
        ImGui::SameLine();
        if (ui::button("Reload all")) {
            const auto scripts = g_lua.loaded_scripts();
            g_lua.unload_all();
            for (const auto& s : scripts) g_lua.load_script(s);
            log("reloaded");
        }
        ImGui::SameLine();
        if (ui::button("Unload all")) {
            g_lua.unload_all();
            log("unloaded");
        }
    }

    if (ui::section("LOADED")) {
        const auto& scripts = g_lua.loaded_scripts();
        if (scripts.empty()) {
            ui::hint("no scripts loaded.");
        } else {
            for (const auto& s : scripts) {
                ImGui::BulletText("%s", s.c_str());
            }
        }
    }

    if (ui::section("CONSOLE")) {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.f, 0.f, 0.f, 0.f));
        ImGui::BeginChild("##console", ImVec2(0.f, 132.f), ImGuiChildFlags_None,
                          ImGuiWindowFlags_AlwaysVerticalScrollbar);
        ImGui::PushFont(ui::font_small);
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 1.f, 1.f, 0.6f));
        ImGui::TextUnformatted(m_console.data());
        ImGui::PopStyleColor();
        ImGui::PopFont();

        if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 4.f) {
            ImGui::SetScrollHereY(1.f);
        }

        ImGui::EndChild();
        ImGui::PopStyleColor();
    }
}

void Menu::page_config() {
    if (m_config_name[0] == '\0') {
        std::snprintf(m_config_name.data(), m_config_name.size(), "default");
    }

    Columns c;

    if (ui::section("PRESET")) {
        ui::input_text("Name", m_config_name.data(), m_config_name.size());

        ui::gap(6.f);

        if (ui::button("Save", ImVec2(78.f, 28.f), true)) {
            log(g_config.save(m_config_name.data()) ? "config saved" : "save failed");
        }
        ImGui::SameLine();
        if (ui::button("Load", ImVec2(78.f, 28.f))) {
            log(g_config.load(m_config_name.data()) ? "config loaded" : "config load failed");
        }
        ImGui::SameLine();
        if (ui::button("Delete", ImVec2(78.f, 28.f))) {
            std::error_code ec;
            const std::filesystem::path file =
                std::filesystem::path(Config::directory()) /
                (std::string(m_config_name.data()) + ".json");
            const bool removed = std::filesystem::remove(file, ec);
            log(removed && !ec ? "config deleted" : "delete failed");
        }

        ui::gap(4.f);

        if (ui::button("Restore defaults", ImVec2(150.f, 28.f))) {
            g_config.reset_defaults();
            log("defaults restored");
        }
    }

    c.next();

    if (ui::section("FILES")) {
        const auto files = g_config.list();

        if (files.empty()) {
            ui::hint("no config files yet.");
        } else {
            for (const auto& name : files) {
                const bool selected = std::strcmp(name.c_str(), m_config_name.data()) == 0;

                ImGui::PushID(name.c_str());

                const ImVec2 p = ImGui::GetCursorScreenPos();
                const float  w = ImGui::GetContentRegionAvail().x;

                ImGui::InvisibleButton("##file", ImVec2(w, ui::kRowH));
                const bool hovered = ImGui::IsItemHovered();

                ImDrawList* dl = ImGui::GetWindowDrawList();
                dl->AddRectFilled(p, ImVec2(p.x + w, p.y + ui::kRowH),
                                  selected ? ui::with_alpha(ui::c_accent, 0.16f)
                                           : (hovered ? ui::c_card_hi
                                                      : ui::with_alpha(ui::c_card, 0.42f)), 6.f);

                if (selected) {
                    dl->AddRectFilled(ImVec2(p.x, p.y + 7.f),
                                      ImVec2(p.x + 2.f, p.y + ui::kRowH - 7.f),
                                      ui::c_accent, 2.f);
                }

                dl->AddText(ImVec2(p.x + 12.f, p.y + (ui::kRowH - ImGui::GetFontSize()) * 0.5f),
                            selected ? ui::c_text : ui::c_dim, name.c_str());

                if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                    std::snprintf(m_config_name.data(), m_config_name.size(), "%s", name.c_str());
                    log(g_config.load(name) ? "config loaded" : "load failed");
                } else if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
                    std::snprintf(m_config_name.data(), m_config_name.size(), "%s", name.c_str());
                }

                ImGui::PopID();
            }
        }

        ui::gap(6.f);
        ui::status_row("Folder", "claude\\configs", ui::c_dim);
    }
}

// ----------------------------------------------------------------------- draw

void Menu::draw() {
    const float dt = std::clamp(ImGui::GetIO().DeltaTime, 0.f, 0.1f);

    if (m_skin_flash > 0.f) {
        m_skin_flash = std::max(0.f, m_skin_flash - dt * 0.7f);
    }

    const float target = m_open ? 1.f : 0.f;
    m_appear += (target - m_appear) * (1.f - std::exp(-dt * 24.f));
    if (m_appear < 0.004f) {
        m_appear = 0.f;
        return;
    }

    assets::begin_frame();

    ImGuiIO& io = ImGui::GetIO();

    const float w = std::min(kWinW, std::max(760.f, io.DisplaySize.x - 60.f));
    const float h = std::min(kWinH, std::max(470.f, io.DisplaySize.y - 60.f));

    if (m_pos_x < 0.f || m_pos_y < 0.f) {
        m_pos_x = (io.DisplaySize.x - w) * 0.5f;
        m_pos_y = (io.DisplaySize.y - h) * 0.5f;
    }

    m_pos_x = std::clamp(m_pos_x, 120.f - w, io.DisplaySize.x - 120.f);
    m_pos_y = std::clamp(m_pos_y, 0.f, std::max(0.f, io.DisplaySize.y - 64.f));

    const float slide = (1.f - m_appear) * 14.f;

    ImGui::SetNextWindowPos(ImVec2(m_pos_x, m_pos_y + slide));
    ImGui::SetNextWindowSize(ImVec2(w, h));

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 14.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);

    constexpr ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoBringToFrontOnFocus;

    ImGui::Begin("##claude", nullptr, flags);

    const ImVec2 wp = ImGui::GetWindowPos();
    const float  ww = ImGui::GetWindowSize().x;
    const float  wh = ImGui::GetWindowSize().y;

    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(ImVec2(wp.x + 2.f, wp.y + 12.f),
                      ImVec2(wp.x + ww + 2.f, wp.y + wh + 12.f),
                      IM_COL32(0, 0, 0, 120), 18.f);
    dl->AddRectFilled(ImVec2(wp.x - 1.f, wp.y - 1.f),
                      ImVec2(wp.x + ww + 1.f, wp.y + wh + 1.f),
                      ui::c_stroke, 15.f);
    dl->AddRectFilled(wp, ImVec2(wp.x + ww, wp.y + wh), ui::c_bg, 14.f);

    dl->AddRectFilledMultiColor(ImVec2(wp.x + 18.f, wp.y),
                                ImVec2(wp.x + ww - 18.f, wp.y + 2.f),
                                ui::c_accent, ui::c_accent2, ui::c_accent2, ui::c_accent);

    dl->AddRectFilled(wp, ImVec2(wp.x + ui::kSideW, wp.y + wh),
                      ui::c_panel, 14.f, ImDrawFlags_RoundCornersLeft);

    dl->AddLine(ImVec2(wp.x + ui::kSideW, wp.y + ui::kHeaderH),
                ImVec2(wp.x + ww, wp.y + ui::kHeaderH), ui::c_stroke, 1.f);

    dl->AddLine(ImVec2(wp.x + ui::kSideW, wp.y + wh - ui::kFooterH),
                ImVec2(wp.x + ww, wp.y + wh - ui::kFooterH), ui::c_stroke, 1.f);

    draw_sidebar(wp.x, wp.y, ui::kSideW, wh);
    draw_header(wp.x + ui::kSideW, wp.y, ww - ui::kSideW, ui::kHeaderH);

    ImGui::SetCursorScreenPos(ImVec2(wp.x + ui::kSideW, wp.y + ui::kHeaderH));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.f, 13.f));

    ImGui::BeginChild("##body",
                      ImVec2(ww - ui::kSideW, wh - ui::kHeaderH - ui::kFooterH),
                      ImGuiChildFlags_None, ImGuiWindowFlags_None);

    ui::begin_page();

    switch (m_tab) {
        case 0: page_aimbot();  break;
        case 1: page_visuals(); break;
        case 2: page_misc();    break;
        case 3: page_skin();    break;
        case 4: page_keys();    break;
        case 5: page_lua();     break;
        case 6: page_config();  break;
        default: break;
    }

    if (ui::sections_visible() == 0) {
        empty_state();
    }

    ImGui::EndChild();
    ImGui::PopStyleVar();

    draw_footer(wp.x + ui::kSideW, wp.y + wh - ui::kFooterH,
                ww - ui::kSideW, ui::kFooterH);

    ImGui::End();

    ImGui::PopStyleVar(3);
}
