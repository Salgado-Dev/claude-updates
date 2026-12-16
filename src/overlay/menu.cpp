// src/overlay/menu.cpp
#include "menu.hpp"

#include <Windows.h>
#include <shellapi.h>

#include "imgui.h"

#pragma comment(lib, "shell32.lib")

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
#include "../core/diag.hpp"
#include "../features/aimbot.hpp"
#include "../features/esp.hpp"
#include "../features/movement.hpp"
#include "../features/ragebot.hpp"
#include "../features/skinchanger.hpp"
#include "../features/triggerbot.hpp"
#include <mutex>
#include "../game/paintkits.hpp"
#include "../game/weapon.hpp"
#include "../lua/lua_engine.hpp"
#include "../process/memory.hpp"
#include "../process/offsets.hpp"

#include "assets.hpp"
#include "binds.hpp"
#include "ui.hpp"

namespace {

constexpr float kWinW   = 960.f;
constexpr float kWinH   = 808.f;
constexpr float kColGap = 18.f;

constexpr const char* kTabNames[]{
    "AIMBOT", "VISUALS", "MISC", "SKIN", "KEYS", "LUA", "CONFIG"
};
constexpr int kTabCount = static_cast<int>(sizeof(kTabNames) / sizeof(kTabNames[0]));

constexpr const char* kNavLabels[]{
    "Aimbot", "Visuals", "Misc", "Skins", "Binds", "Lua", "Config"
};
static_assert(kTabCount == static_cast<int>(sizeof(kNavLabels) / sizeof(kNavLabels[0])),
              "one nav label per tab");

constexpr int kNavIcons[]{ 0, 1, 8, 3, 4, 5, 6 };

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

constexpr const char* kGates[]{ "Off", "Confirm", "Spotted", "Strict" };

// What the scan optimises when two candidates are both inside the FOV. The
// scoring lives in Aimbot::pick(); the order here is the order of the values.
constexpr const char* kPriority[]{ "FOV", "Distance", "Health" };

constexpr const char* kBones[]{ "Head", "Neck", "Chest", "Stomach", "Pelvis" };
// AnimGraph 2 ids (build 14201): the chest entry resolves through the pose's
// classified chest bone (23 on every stock agent); a custom model that moved it
// still aims right.
constexpr int kBoneIds[]{ bone_id::head, bone_id::neck, bone_id::chest,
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

struct BindInfo {
    const char* id;
    const char* label;
};

constexpr BindInfo kBindList[]{
    { "aimbot.enabled",    "Aim assist" },
    { "aimbot.auto_fire",  "Aim auto fire" },
    { "ragebot.enabled",   "Ragebot" },
    { "ragebot.auto_fire", "Rage auto fire" },
    { "ragebot.brockall",  "Brockall" },
    { "trigger.enabled",   "Triggerbot" },
    { "esp.enabled",       "Player ESP" },
    { "move.bunny_hop",    "Bunny hop" },
    { "move.auto_strafe",  "Auto strafe" },
    { "move.edge_jump",    "Edge jump" },
    { "skin.enabled",      "Skin changer" }
};
constexpr int kBindCount = static_cast<int>(sizeof(kBindList) / sizeof(kBindList[0]));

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

// Mirrors SkinChanger's derived quality: a StatTrak counter means Strange,
// knife definitions mean Unusual, everything else Unique. The page only shows
// it; the changer writes it.
const char* quality_name(int def, int stat_trak) {
    if (stat_trak >= 0) return "STRANGE";
    if (def == 42 || def == 59 || (def >= 500 && def <= 526)) return "UNUSUAL";
    return "UNIQUE";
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
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float  w = ImGui::GetContentRegionAvail().x;

    ImGui::Dummy(ImVec2(w, 92.f));

    ImDrawList* dl = ImGui::GetWindowDrawList();

    const ImVec2 c(p.x + w * 0.5f, p.y + 30.f);

    dl->AddCircle(c, 15.f, ui::with_alpha(ui::c_stroke2, 0.9f), 24, 1.4f);
    dl->AddLine(ImVec2(c.x + 11.f, c.y + 11.f), ImVec2(c.x + 19.f, c.y + 19.f),
                ui::with_alpha(ui::c_stroke2, 0.9f), 1.6f);

    ImGui::PushFont(ui::font_small);
    const char* line = "nothing in this page matches that search";
    const float tw = ImGui::CalcTextSize(line).x;
    dl->AddText(ImVec2(p.x + (w - tw) * 0.5f, p.y + 58.f), ui::c_dim, line);
    ImGui::PopFont();
}

// A wordmark bled into the bottom corner of the body: it gives the light pages
// weight without inventing a control to fill the space.
void ghost_mark(ImDrawList* dl, ImVec2 a, ImVec2 b) {
    dl->PushClipRect(a, b, true);

    ImGui::PushFont(ui::font_big);

    const char* word = "claude";
    const ImVec2 ts  = ImGui::CalcTextSize(word);

    dl->AddText(ImVec2(b.x - ts.x - 8.f, b.y - ts.y - 6.f),
                IM_COL32(126, 148, 214, 10), word);

    ImGui::PopFont();
    dl->PopClipRect();
}

// Vector silhouette in a normalised 100x40 box, used when
// res/weapons/<def>.png is not on disk so the picker is never blank. Guns are
// built from axis-aligned bars, which is what makes them read at 40px: a stock,
// a receiver, a barrel, then the one part that identifies the class.
void draw_weapon_art(ImDrawList* dl, weapons::Class cls, ImVec2 origin, ImVec2 size, ImU32 col) {
    if (!dl || size.x < 2.f || size.y < 2.f) return;

    constexpr float kUnitW = 100.f;
    constexpr float kUnitH = 40.f;

    const float fit = std::min(size.x / kUnitW, size.y / kUnitH);
    const ImVec2 o(origin.x + (size.x - kUnitW * fit) * 0.5f,
                   origin.y + (size.y - kUnitH * fit) * 0.5f);

    const float rad = std::max(0.8f, 1.1f * fit);

    const auto bar = [&](float x0, float y0, float x1, float y1) {
        dl->AddRectFilled(ImVec2(o.x + x0 * fit, o.y + y0 * fit),
                          ImVec2(o.x + x1 * fit, o.y + y1 * fit), col, rad);
    };

    switch (cls) {
        case weapons::Class::rifle:
        case weapons::Class::machinegun:
            bar(2.f, 17.f, 17.f, 23.f);    // stock
            bar(17.f, 14.f, 61.f, 23.f);   // receiver
            bar(61.f, 18.f, 94.f, 21.f);   // barrel
            bar(43.f, 8.f, 51.f, 14.f);    // sight
            bar(29.f, 23.f, 38.f, 31.f);   // grip
            bar(44.f, 23.f, 53.f, 32.f);   // magazine
            break;
        case weapons::Class::sniper:
            bar(2.f, 16.f, 15.f, 24.f);
            bar(15.f, 14.f, 55.f, 22.f);
            bar(55.f, 17.f, 96.f, 20.f);
            bar(39.f, 6.f, 64.f, 12.f);    // scope
            bar(45.f, 12.f, 48.f, 15.f);
            bar(55.f, 12.f, 58.f, 15.f);
            bar(27.f, 22.f, 35.f, 31.f);
            bar(41.f, 22.f, 49.f, 29.f);
            break;
        case weapons::Class::smg:
            bar(4.f, 17.f, 10.f, 20.f);    // wire stock
            bar(10.f, 14.f, 58.f, 23.f);
            bar(58.f, 18.f, 78.f, 21.f);
            bar(21.f, 23.f, 29.f, 32.f);
            bar(33.f, 23.f, 40.f, 34.f);
            break;
        case weapons::Class::shotgun:
            bar(4.f, 16.f, 16.f, 23.f);
            bar(16.f, 15.f, 58.f, 23.f);
            bar(58.f, 17.f, 95.f, 20.f);
            bar(63.f, 21.f, 79.f, 26.f);   // pump
            bar(19.f, 23.f, 27.f, 31.f);
            break;
        case weapons::Class::pistol:
            bar(22.f, 13.f, 78.f, 20.f);   // slide
            bar(22.f, 20.f, 52.f, 24.f);   // frame
            bar(26.f, 24.f, 40.f, 37.f);   // grip
            dl->AddCircle(ImVec2(o.x + 48.f * fit, o.y + 24.f * fit), 4.f * fit, col, 14, 1.2f);
            break;
        case weapons::Class::knife:
            dl->AddTriangleFilled(ImVec2(o.x + 20.f * fit, o.y + 27.f * fit),
                                  ImVec2(o.x + 62.f * fit, o.y + 15.f * fit),
                                  ImVec2(o.x + 62.f * fit, o.y + 27.f * fit), col);
            bar(62.f, 15.f, 78.f, 27.f);   // spine of the blade
            bar(10.f, 25.f, 22.f, 34.f);   // handle
            bar(20.f, 20.f, 24.f, 34.f);   // guard
            break;
        case weapons::Class::other:
        default:
            bar(6.f, 15.f, 88.f, 24.f);
            bar(30.f, 24.f, 38.f, 33.f);
            break;
    }
}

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

// Render inside [a,b]. The shipped renders are 256x256 squares with the weapon in
// a centred band about 62% tall, so the sampler takes that band: the strip, the
// grid and the inspect panel then fill with the gun instead of its empty margin.
void art(ImDrawList* dl, ImTextureID tex, weapons::Class cls, ImU32 tint,
         ImVec2 a, ImVec2 b) {
    const float w = b.x - a.x;
    const float h = b.y - a.y;

    if (w <= 1.f || h <= 1.f) return;

    if (tex) {
        float iw = 0.f;
        float ih = 0.f;
        assets::size_of(tex, &iw, &ih);

        if (iw > 1.f && ih > 1.f) {
            constexpr float kBand = 0.62f;

            const float band = ih * kBand;
            const float fit  = std::min(w / iw, h / band);

            const ImVec2 sz(iw * fit, band * fit);
            const ImVec2 at(a.x + (w - sz.x) * 0.5f, a.y + (h - sz.y) * 0.5f);

            const float pad = (ih - band) * 0.5f / ih;

            dl->AddImage(tex, at, ImVec2(at.x + sz.x, at.y + sz.y),
                         ImVec2(0.f, pad), ImVec2(1.f, 1.f - pad));
        } else {
            dl->AddImage(tex, a, b);
        }
        return;
    }

    draw_weapon_art(dl, cls, ImVec2(a.x + 8.f, a.y + 8.f),
                    ImVec2(w - 16.f, h - 16.f), ui::with_alpha(tint, 0.72f));
}

// ---------------------------------------------------------------- skin widgets

// Soft radial tint inside a clipped well. Three stacked discs read as a gradient
// without a texture or a shader.
void well_glow(ImDrawList* dl, ImVec2 a, ImVec2 b, ImVec2 c, float r, ImU32 tint) {
    dl->PushClipRect(a, b, true);
    dl->AddCircleFilled(c, r, ui::with_alpha(tint, 0.07f), 48);
    dl->AddCircleFilled(c, r * 0.62f, ui::with_alpha(tint, 0.08f), 40);
    dl->AddCircleFilled(c, r * 0.30f, ui::with_alpha(tint, 0.08f), 32);
    dl->PopClipRect();
}

// Inventory tile: flat card, render well with a rarity aura, one-line name bar,
// rarity rule along the bottom. No clutter - the game's own inspect grid.
bool tile(int id, const char* label, const char* tooltip, ImTextureID tex, weapons::Class cls,
          ImU32 tint, bool selected, float w, float h) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 e(p.x + w, p.y + h);

    ImGui::PushID(id);
    ImGui::PushID(label);

    ImGui::InvisibleButton("##tile", ImVec2(w, h));
    const bool hovered = ImGui::IsItemHovered();
    const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);

    const float lift = hovered && !selected ? 2.f : 0.f;

    ImDrawList* dl = ImGui::GetWindowDrawList();

    const ImVec2 t0(p.x, p.y - lift);
    const ImVec2 t1(e.x, e.y - lift);

    dl->AddRectFilled(t0, t1, selected ? ui::with_alpha(ui::c_accent, 0.10f)
                                       : (hovered ? ui::c_card_hi : ui::c_card), 10.f);

    const ImVec2 ia(t0.x + 6.f, t0.y + 6.f);
    const ImVec2 ib(t1.x - 6.f, t1.y - 26.f);

    dl->AddRectFilled(ia, ib, ui::with_alpha(ui::c_bg2, 0.92f), 7.f);
    well_glow(dl, ia, ib, ImVec2((ia.x + ib.x) * 0.5f, ib.y - (ib.y - ia.y) * 0.16f),
              (ib.y - ia.y) * 0.80f, tint);
    art(dl, tex, cls, tint, ImVec2(ia.x + 6.f, ia.y + 5.f), ImVec2(ib.x - 6.f, ib.y - 4.f));

    // Selected check in the well corner.
    if (selected) {
        const ImVec2 c(ib.x - 12.f, ia.y + 12.f);
        dl->AddCircleFilled(c, 8.f, ui::c_accent, 20);
        dl->AddLine(ImVec2(c.x - 3.2f, c.y), ImVec2(c.x - 1.f, c.y + 2.6f),
                    IM_COL32(255, 255, 255, 252), 1.6f);
        dl->AddLine(ImVec2(c.x - 1.f, c.y + 2.6f), ImVec2(c.x + 3.6f, c.y - 2.6f),
                    IM_COL32(255, 255, 255, 252), 1.6f);
    }

    // Name bar sits on the bottom edge, full width, with the rarity rule under.
    dl->AddRectFilled(ImVec2(t0.x, t1.y - 25.f), t1,
                      ui::with_alpha(ui::c_panel, 0.97f), 10.f,
                      ImDrawFlags_RoundCornersBottom);
    dl->AddRectFilled(ImVec2(t0.x + 12.f, t1.y - 5.f), ImVec2(t1.x - 12.f, t1.y - 3.f),
                      ui::with_alpha(tint, selected ? 0.95f : 0.72f), 1.f);

    dl->AddRect(t0, t1, selected ? ui::c_accent
                                 : (hovered ? ui::with_alpha(ui::c_stroke2, 1.f)
                                            : ui::with_alpha(ui::c_stroke, 0.8f)),
                10.f, 0, selected ? 1.6f : 1.f);

    ImGui::PushFont(ui::font_small);
    const ImVec2 ts = ImGui::CalcTextSize(label);
    dl->AddText(ImVec2(t0.x + 10.f, t1.y - 15.f - ts.y * 0.5f),
                selected ? ui::c_text : (hovered ? ui::c_text2 : ui::c_dim), label);
    ImGui::PopFont();

    if (hovered && tooltip && *tooltip) ImGui::SetTooltip("%s", tooltip);

    ImGui::PopID();
    ImGui::PopID();
    return clicked;
}

// One weapon in the strip: render only, name on hover, accent underline when it
// is the one being inspected, and a pinhole in the kit's colour when the weapon
// already carries a configured finish.
bool weapon_icon(int def, ImTextureID tex, weapons::Class cls, bool selected,
                 ImU32 dot, const char* dot_tip, float w, float h) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 e(p.x + w, p.y + h);

    ImGui::PushID(def);

    ImGui::InvisibleButton("##wicon", ImVec2(w, h));
    const bool hovered = ImGui::IsItemHovered();
    const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);

    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(p, e, selected ? ui::with_alpha(ui::c_accent, 0.14f)
                                     : (hovered ? ui::c_card_hi
                                                : ui::with_alpha(ui::c_card, 0.90f)),
                      8.f);
    art(dl, tex, cls, selected ? ui::c_accent : ui::c_dim,
        ImVec2(p.x + 5.f, p.y + 5.f), ImVec2(e.x - 5.f, e.y - 6.f));

    dl->AddRect(p, e, selected ? ui::with_alpha(ui::c_accent, 0.90f)
                               : (hovered ? ui::with_alpha(ui::c_stroke2, 0.95f)
                                          : ui::with_alpha(ui::c_stroke, 0.6f)),
                8.f, 0, selected ? 1.4f : 1.f);

    if (selected) {
        dl->AddRectFilled(ImVec2(p.x + w * 0.28f, e.y - 4.f),
                          ImVec2(e.x - w * 0.28f, e.y - 2.f), ui::c_accent, 1.f);
    }

    if (dot != 0) {
        const ImVec2 c(e.x - 9.f, p.y + 9.f);
        dl->AddCircleFilled(c, 4.5f, ui::with_alpha(ui::c_bg2, 0.95f), 16);
        dl->AddCircleFilled(c, 2.8f, dot, 14);
    }

    if (hovered) {
        const std::string_view name = weapons::display_name(def);
        if (dot != 0 && dot_tip && *dot_tip) {
            ImGui::SetTooltip("%.*s\n%s", static_cast<int>(name.size()), name.data(), dot_tip);
        } else {
            ImGui::SetTooltip("%.*s", static_cast<int>(name.size()), name.data());
        }
    }

    ImGui::PopID();
    return clicked;
}

// The inspect panel: render on the left, everything the changer will write on
// the right. One card, no nested boxes, so the eye reads weapon -> finish ->
// values without crossing a border. Returns true when Setup was clicked.
bool preview_panel(float w, float h, int def, int current, const char* pattern, const char* rarity,
                   bool legacy, const char* quality, ImTextureID tex, weapons::Class cls,
                   ImU32 tint, bool* enabled, float flash) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 e(p.x + w, p.y + h);

    ImGui::Dummy(ImVec2(w, h));
    const ImVec2 after = ImGui::GetCursorScreenPos();

    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(p, e, ui::c_card, 12.f);

    const float fl = std::clamp(flash, 0.f, 1.f);
    if (fl > 0.f) {
        dl->AddRect(ImVec2(p.x - 1.f, p.y - 1.f), ImVec2(e.x + 1.f, e.y + 1.f),
                    ui::with_alpha(tint, 0.42f * fl), 13.f, 0, 1.5f);
    }

    const ImU32 edge = ui::lerp_col(ui::with_alpha(ui::c_stroke, 0.95f),
                                    ui::with_alpha(tint, 0.65f), fl);
    dl->AddRect(p, e, edge, 12.f, 0, 1.f);

    // Rarity rule along the bottom edge: the card's only colour reference.
    dl->AddRectFilled(ImVec2(p.x + 16.f, e.y - 2.f), ImVec2(e.x - 16.f, e.y - 1.f),
                      ui::with_alpha(tint, def > 0 ? 0.60f : 0.18f), 1.f);

    // Render well.
    const float well_w = std::clamp(w * 0.40f, 240.f, 300.f);
    const ImVec2 a(p.x + 14.f, p.y + 14.f);
    const ImVec2 b(p.x + 14.f + well_w, e.y - 16.f);

    dl->AddRectFilled(a, b, ui::with_alpha(ui::c_bg2, 0.88f), 10.f);
    dl->AddRect(a, b, ui::with_alpha(ui::c_stroke, 0.55f), 10.f, 0, 1.f);
    well_glow(dl, a, b, ImVec2((a.x + b.x) * 0.5f, (a.y + b.y) * 0.58f),
              (b.y - a.y) * 0.62f, def > 0 ? tint : ui::c_stroke2);
    art(dl, tex, cls, def > 0 ? tint : ui::c_dim,
        ImVec2(a.x + 12.f, a.y + 9.f), ImVec2(b.x - 12.f, b.y - 9.f));

    // Legacy finishes need the force-legacy convar, so the card says so.
    if (legacy) {
        ImGui::PushFont(ui::font_micro);
        const char* tag_text = "LEGACY MODEL";
        const ImVec2 ts = ImGui::CalcTextSize(tag_text);
        const ImVec2 g0(a.x + 9.f, a.y + 9.f);
        const ImVec2 g1(g0.x + ts.x + 14.f, g0.y + 18.f);
        dl->AddRectFilled(g0, g1, ui::with_alpha(ui::c_bg, 0.82f), 9.f);
        dl->AddRect(g0, g1, ui::with_alpha(ui::c_accent2, 0.45f), 9.f, 0, 1.f);
        dl->AddText(ImVec2(g0.x + 7.f, g0.y + (18.f - ts.y) * 0.5f),
                    ui::with_alpha(ui::c_accent2, 0.95f), tag_text);
        ImGui::PopFont();
    }

    const float tx = b.x + 22.f;
    const float tw = e.x - 18.f - tx;

    // Top-right controls: Setup on the left, power pill at the corner.
    constexpr float ctrl_h = 26.f;
    const float ctrl_y = p.y + 14.f;

    const ImVec2 setup_pos(e.x - 18.f - 62.f - 8.f - 80.f, ctrl_y);

    ImGui::SetCursorScreenPos(setup_pos);
    bool setup_clicked = false;
    if (ui::button("Setup", ImVec2(80.f, ctrl_h))) setup_clicked = true;

    const ImVec2 q0(e.x - 18.f - 62.f, ctrl_y);
    const ImVec2 q1(q0.x + 62.f, q0.y + ctrl_h);

    ImGui::SetCursorScreenPos(q0);
    ImGui::PushID("##power");
    ImGui::InvisibleButton("##pwr", ImVec2(62.f, ctrl_h));
    const bool p_hover = ImGui::IsItemHovered();
    if (enabled && ImGui::IsItemClicked(ImGuiMouseButton_Left)) *enabled = !*enabled;
    ImGui::PopID();

    const bool on = enabled && *enabled;

    dl->AddRectFilled(q0, q1, on ? ui::with_alpha(ui::c_good, 0.14f)
                                 : IM_COL32(9, 11, 16, 190), ctrl_h * 0.5f);
    dl->AddRect(q0, q1, on ? ui::with_alpha(ui::c_good, p_hover ? 0.70f : 0.45f)
                           : ui::with_alpha(ui::c_stroke2, p_hover ? 0.95f : 0.70f),
                ctrl_h * 0.5f, 0, 1.f);

    const ImVec2 dot_c(q0.x + 15.f, q0.y + ctrl_h * 0.5f);
    if (on) dl->AddCircleFilled(dot_c, 6.f, ui::with_alpha(ui::c_good, 0.22f), 16);
    dl->AddCircleFilled(dot_c, 3.f, on ? ui::c_good : ui::c_faint, 12);

    ImGui::PushFont(ui::font_micro);
    const char* pill = on ? "ON" : "OFF";
    const ImVec2 pt = ImGui::CalcTextSize(pill);
    dl->AddText(ImVec2(q0.x + 25.f, q0.y + (ctrl_h - pt.y) * 0.5f),
                on ? ui::c_text : ui::c_dim, pill);
    ImGui::PopFont();

    // Weapon name.
    const std::string wname(def > 0 ? std::string(weapons::display_name(def)) : std::string("No weapon"));
    ImGui::PushFont(ui::font_med);
    dl->PushClipRect(ImVec2(tx, p.y + 12.f), ImVec2(setup_pos.x - 8.f, p.y + 42.f), true);
    dl->AddText(ImVec2(tx, p.y + 15.f), ui::c_text, wname.c_str());
    dl->PopClipRect();
    ImGui::PopFont();

    // Finish name.
    ImGui::PushFont(ui::font_body);
    dl->PushClipRect(ImVec2(tx, p.y + 42.f), ImVec2(e.x - 18.f, p.y + 68.f), true);
    dl->AddText(ImVec2(tx, p.y + 46.f), current > 0 ? ui::c_text : ui::c_dim, pattern);
    dl->PopClipRect();
    ImGui::PopFont();

    // Rarity line, legacy chip, derived quality chip.
    const float my = p.y + 72.f;

    ImGui::PushFont(ui::font_micro);
    const float fs = ImGui::GetFontSize();
    dl->AddCircleFilled(ImVec2(tx + 3.f, my + fs * 0.5f + 1.f), 3.f,
                        def > 0 && current > 0 ? tint : ui::c_faint, 12);
    const char* rar = rarity && *rarity ? rarity : "stock finish";
    dl->AddText(ImVec2(tx + 12.f, my), current > 0 ? tint : ui::c_dim, rar);
    float meta_x = tx + 12.f + ImGui::CalcTextSize(rar).x + 10.f;

    if (legacy) {
        const char* leg = "LEGACY";
        const ImVec2 ls = ImGui::CalcTextSize(leg);
        const ImVec2 l0(meta_x, my - 2.f);
        const ImVec2 l1(l0.x + ls.x + 12.f, my + ls.y + 2.f);
        dl->AddRectFilled(l0, l1, ui::with_alpha(ui::c_accent2, 0.12f), 4.f);
        dl->AddRect(l0, l1, ui::with_alpha(ui::c_accent2, 0.35f), 4.f, 0, 1.f);
        dl->AddText(ImVec2(l0.x + 6.f, my), ui::with_alpha(ui::c_accent2, 0.95f), leg);
        meta_x = l1.x + 8.f;
    }
    (void)meta_x;

    const ImVec2 qs = ImGui::CalcTextSize(quality);
    const ImVec2 qq0(e.x - 18.f - qs.x - 16.f, my - 2.f);
    const ImVec2 qq1(e.x - 18.f, my + qs.y + 2.f);
    dl->AddRectFilled(qq0, qq1, IM_COL32(9, 11, 16, 160), 4.f);
    dl->AddRect(qq0, qq1, ui::with_alpha(ui::c_stroke2, 0.7f), 4.f, 0, 1.f);
    dl->AddText(ImVec2(qq0.x + 8.f, my), ui::c_text2, quality);
    ImGui::PopFont();

    dl->AddLine(ImVec2(tx, p.y + 93.f), ImVec2(e.x - 18.f, p.y + 93.f),
                ui::with_alpha(ui::c_stroke, 0.8f), 1.f);

    // What the next refresh will write, on one line.
    char wear[32]{};
    char seed[32]{};
    char stat[32]{};

    SkinConfig snap;
    { std::lock_guard<std::mutex> _slk(g_skincfg_mtx); snap = g_skincfg; }
    std::snprintf(wear, sizeof(wear), "%.3f", static_cast<double>(snap.wear));
    std::snprintf(seed, sizeof(seed), "%d", snap.seed);

    if (snap.stat_trak < 0) std::snprintf(stat, sizeof(stat), "-");
    else std::snprintf(stat, sizeof(stat), "%d", snap.stat_trak);

    const float sg = 8.f;
    const float sw = (tw - sg * 2.f) / 3.f;
    const float sy = p.y + 103.f;
    const float sh = 44.f;

    const char* labels[3]{ "WEAR", "SEED", "STATTRAK" };
    const char* values[3]{ wear, seed, stat };
    const ImU32  vcol[3]{ ui::c_text, ui::c_text,
                          snap.stat_trak >= 0 ? ui::c_warn : ui::c_dim };

    for (int i = 0; i < 3; ++i) {
        const ImVec2 s0(tx + static_cast<float>(i) * (sw + sg), sy);
        const ImVec2 s1(s0.x + sw, s0.y + sh);

        dl->AddRectFilled(s0, s1, ui::with_alpha(ui::c_bg2, 0.68f), 7.f);
        dl->AddRect(s0, s1, ui::with_alpha(ui::c_stroke, 0.62f), 7.f, 0, 1.f);

        ImGui::PushFont(ui::font_micro);
        dl->AddText(ImVec2(s0.x + 9.f, s0.y + 7.f), ui::c_faint, labels[i]);
        ImGui::PopFont();

        ImGui::PushFont(ui::font_body);
        dl->AddText(ImVec2(s0.x + 9.f, s0.y + 20.f), vcol[i], values[i]);
        ImGui::PopFont();
    }

    ImGui::PushFont(ui::font_micro);
    dl->PushClipRect(ImVec2(tx, p.y + 152.f), ImVec2(e.x - 18.f, e.y - 8.f), true);
    dl->AddText(ImVec2(tx, p.y + 155.f), ui::c_faint,
                "Setup tunes wear, seed and StatTrak");
    dl->PopClipRect();
    ImGui::PopFont();

    ImGui::SetCursorScreenPos(after);
    return setup_clicked;
}

bool list_row(const char* label, const char* chip, bool selected) {
    ImGui::PushID(label);

    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float  w = ImGui::GetContentRegionAvail().x;

    ImGui::InvisibleButton("##row", ImVec2(w, ui::kRowH));
    const bool hovered = ImGui::IsItemHovered();
    const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);

    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + ui::kRowH),
                      selected ? ui::with_alpha(ui::c_accent, 0.13f)
                               : (hovered ? ui::c_card_hi : ui::c_card), 6.f);
    dl->AddRect(p, ImVec2(p.x + w, p.y + ui::kRowH),
                selected ? ui::with_alpha(ui::c_accent, 0.50f)
                         : ui::with_alpha(ui::c_stroke, 0.6f), 6.f, 0, 1.f);

    dl->AddText(ImVec2(p.x + 13.f, p.y + (ui::kRowH - ImGui::GetFontSize()) * 0.5f),
                selected ? ui::c_text : ui::c_text2, label);

    if (chip && *chip) {
        ImGui::PushFont(ui::font_micro);
        const ImVec2 ts = ImGui::CalcTextSize(chip);
        dl->AddText(ImVec2(p.x + w - 13.f - ts.x,
                           p.y + (ui::kRowH - ImGui::GetFontSize()) * 0.5f),
                    selected ? ui::c_accent : ui::c_faint, chip);
        ImGui::PopFont();
    }

    ImGui::PopID();
    return clicked;
}

bool file_row(const char* name, bool selected) {
    ImGui::PushID(name);

    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float  w = ImGui::GetContentRegionAvail().x;

    ImGui::InvisibleButton("##file", ImVec2(w, ui::kRowH));
    const bool hovered = ImGui::IsItemHovered();
    const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
    const bool dbl     = hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);

    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + ui::kRowH),
                      selected ? ui::with_alpha(ui::c_accent, 0.13f)
                               : (hovered ? ui::c_card_hi : ui::c_card), 6.f);
    dl->AddRect(p, ImVec2(p.x + w, p.y + ui::kRowH),
                selected ? ui::with_alpha(ui::c_accent, 0.50f)
                         : ui::with_alpha(ui::c_stroke, 0.6f), 6.f, 0, 1.f);

    ui::icon(7, ImVec2(p.x + 17.f, p.y + ui::kRowH * 0.5f),
             selected ? ui::c_accent : ui::c_faint, 0.62f);

    dl->AddText(ImVec2(p.x + 32.f, p.y + (ui::kRowH - ImGui::GetFontSize()) * 0.5f),
                selected ? ui::c_text : ui::c_text2, name);

    const char* hint = dbl ? "load" : "json";
    ImGui::PushFont(ui::font_micro);
    const ImVec2 ts = ImGui::CalcTextSize(hint);
    dl->AddText(ImVec2(p.x + w - 13.f - ts.x,
                       p.y + (ui::kRowH - ImGui::GetFontSize()) * 0.5f),
                dbl ? ui::c_accent : ui::c_faint, hint);
    ImGui::PopFont();

    ImGui::PopID();
    return clicked || dbl;
}

} // namespace

// ---------------------------------------------------------------------- helpers

void Menu::log(const char* line) {
    if (!line) return;
    log_raw(line);
    log_raw("\n");
}

void Menu::log_raw(const char* text) {
    if (!text || !*text) return;

    const std::size_t used = std::strlen(m_console.data());
    if (used + 1 >= m_console.size()) {
        m_console[0] = '\0';       // the console keeps the tail, never the history
        return;
    }

    std::snprintf(m_console.data() + used, m_console.size() - used, "%s", text);
}

void Menu::close() {
    m_open = false;
    ui::cancel_capture();
    binds::cancel_captures();
    ui::filter.clear();
    m_search.fill('\0');
}

void Menu::toggle() {
    if (m_open) {
        close();
    } else {
        m_open  = true;
        m_nav   = static_cast<float>(m_tab);
        m_page  = 0.f;
    }
}

// ---------------------------------------------------------------------- chrome

void Menu::handle_drag(float x, float y, float w, float h) {
    constexpr float search_w = 210.f;
    const float handle_w = std::max(w - 20.f - search_w - 34.f - 12.f, 60.f);

    ImGui::SetCursorScreenPos(ImVec2(x + 16.f, y + 9.f));
    ImGui::InvisibleButton("##drag", ImVec2(handle_w, h - 18.f));

    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
        const ImVec2 d = ImGui::GetIO().MouseDelta;
        m_pos_x += d.x;
        m_pos_y += d.y;
    }
}

void Menu::draw_sidebar(float x, float y, float w, float h) {
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // ---- logo
    const ImVec2 mark(x + 18.f, y + 20.f);
    const ImVec2 mark_e(mark.x + 32.f, mark.y + 32.f);

    dl->AddRectFilled(ImVec2(mark.x - 6.f, mark.y - 6.f),
                      ImVec2(mark_e.x + 6.f, mark_e.y + 6.f),
                      ui::with_alpha(ui::c_accent, 0.06f), 14.f);

    dl->AddRectFilledMultiColor(mark, mark_e,
                                ui::with_alpha(ui::c_accent, 0.34f),
                                ui::with_alpha(ui::c_accent2, 0.22f),
                                ui::with_alpha(ui::c_accent2, 0.12f),
                                ui::with_alpha(ui::c_accent, 0.20f));
    dl->AddRect(mark, mark_e, ui::with_alpha(ui::c_accent, 0.42f), 10.f, 0, 1.f);

    dl->PathClear();
    dl->PathArcTo(ImVec2(mark.x + 16.f, mark.y + 16.f), 7.f, 0.62f, 5.66f, 26);
    dl->PathStroke(ui::c_text, 0, 2.f);

    ImGui::PushFont(ui::font_med);
    dl->AddText(ImVec2(mark.x + 44.f, mark.y + 4.5f), IM_COL32(0, 0, 0, 90), "claude");
    dl->AddText(ImVec2(mark.x + 44.f, mark.y + 3.5f), ui::c_text, "claude");
    ImGui::PopFont();

    ImGui::PushFont(ui::font_micro);
    dl->AddText(ImVec2(mark.x + 45.f, mark.y + 25.f), ui::c_faint, "cs2  external");

    const char* ver = "v2.0";
    const float vw  = ImGui::CalcTextSize(ver).x;
    dl->AddText(ImVec2(x + w - 18.f - vw, y + 16.f), ui::c_faint, ver);
    ImGui::PopFont();

    dl->AddLine(ImVec2(x + 16.f, y + 70.f), ImVec2(x + w - 16.f, y + 70.f),
                ui::with_alpha(ui::c_stroke, 0.75f), 1.f);

    // ---- navigation
    constexpr float item_h = 38.f;
    constexpr float pitch  = 42.f;
    const float nav_x = x + 12.f;
    const float nav_w = w - 24.f;
    const float top   = y + 84.f;

    // One sliding pill for the whole stack: a shared eased index reads calmer
    // than seven independent fades.
    const float active_y = top + m_nav * pitch;
    const ImVec2 pa(nav_x, active_y);
    const ImVec2 pb(nav_x + nav_w, active_y + item_h);

    dl->AddRectFilled(pa, pb, ui::with_alpha(ui::c_card, 0.95f), 9.f);
    dl->AddRectFilledMultiColor(pa, pb,
                                ui::with_alpha(ui::c_accent, 0.15f),
                                ui::with_alpha(ui::c_accent2, 0.03f),
                                ui::with_alpha(ui::c_accent2, 0.03f),
                                ui::with_alpha(ui::c_accent, 0.15f));
    dl->AddRect(pa, pb, ui::with_alpha(ui::c_accent, 0.24f), 9.f, 0, 1.f);
    dl->AddRectFilled(ImVec2(pa.x + 1.f, active_y + 11.f),
                      ImVec2(pa.x + 3.5f, active_y + item_h - 11.f),
                      ui::c_accent, 1.25f);

    bool hovered[kTabCount]{};
    int  clicked = -1;

    for (int i = 0; i < kTabCount; ++i) {
        ImGui::PushID(700 + i);
        ImGui::SetCursorScreenPos(ImVec2(nav_x, top + static_cast<float>(i) * pitch));
        ImGui::InvisibleButton("##nav", ImVec2(nav_w, item_h));

        hovered[i] = ImGui::IsItemHovered();
        if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) clicked = i;

        ImGui::PopID();
    }

    for (int i = 0; i < kTabCount; ++i) {
        const ImVec2 row(nav_x, top + static_cast<float>(i) * pitch);
        const bool on = (i == m_tab);

        if (!on && hovered[i]) {
            dl->AddRectFilled(row, ImVec2(row.x + nav_w, row.y + item_h),
                              ui::with_alpha(ui::c_card, 0.55f), 9.f);
        }

        const ImU32 col = on ? ui::c_text : (hovered[i] ? ui::c_text2 : ui::c_dim);

        ui::icon(kNavIcons[i], ImVec2(row.x + 29.f, row.y + item_h * 0.5f),
                 on ? ui::c_accent : col, 0.92f);

        ImGui::PushFont(ui::font_body);
        dl->AddText(ImVec2(row.x + 47.f, row.y + (item_h - ImGui::GetFontSize()) * 0.5f),
                    col, kNavLabels[i]);
        ImGui::PopFont();

        if (on) {
            dl->AddCircleFilled(ImVec2(row.x + nav_w - 15.f, row.y + item_h * 0.5f),
                                2.4f, ui::c_accent, 12);
        }
    }

    if (clicked >= 0 && clicked != m_tab) {
        m_tab  = clicked;
        m_page = 0.f;
        m_search.fill('\0');
        ui::filter.clear();
        ui::cancel_capture();
    }

    // ---- quick card
    constexpr float card_h = 196.f;

    const ImVec2 q0(x + 12.f, y + h - card_h - 12.f);
    const ImVec2 q1(q0.x + w - 24.f, q0.y + card_h);

    dl->AddRectFilled(q0, q1, ui::with_alpha(ui::c_card, 0.42f), 12.f);
    dl->AddRect(q0, q1, ui::with_alpha(ui::c_stroke, 0.85f), 12.f, 0, 1.f);

    ImGui::PushFont(ui::font_micro);
    dl->AddText(ImVec2(q0.x + 14.f, q0.y + 13.f), ui::c_faint, "QUICK TOGGLES");
    ImGui::PopFont();

    dl->AddLine(ImVec2(q0.x + 14.f, q0.y + 31.f), ImVec2(q1.x - 14.f, q0.y + 31.f),
                ui::with_alpha(ui::c_stroke, 0.75f), 1.f);

    constexpr float pill_gap = 8.f;
    const float pill_w = (q1.x - q0.x - 28.f - pill_gap) * 0.5f;

    const auto pill = [&](float px, float py, const char* label, bool* v, ImU32 col) {
        const ImVec2 pp(px, py);
        const ImVec2 pe(px + pill_w, py + 30.f);

        ImGui::SetCursorScreenPos(pp);
        ImGui::PushID(label);
        ImGui::InvisibleButton("##quick", ImVec2(pill_w, 30.f));

        const bool hovered_pill = ImGui::IsItemHovered();
        if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) *v = !*v;

        ImGui::PopID();

        const bool on = *v;

        dl->AddRectFilled(pp, pe, on ? ui::with_alpha(col, 0.13f)
                                     : (hovered_pill ? ui::c_card_hi
                                                     : IM_COL32(9, 11, 16, 170)), 7.f);
        dl->AddRect(pp, pe, on ? ui::with_alpha(col, 0.38f)
                               : ui::with_alpha(ui::c_stroke, 0.65f), 7.f, 0, 1.f);

        dl->AddCircleFilled(ImVec2(pp.x + 12.f, pp.y + 15.f), 2.6f,
                            on ? col : ui::c_faint, 12);

        ImGui::PushFont(ui::font_small);
        dl->AddText(ImVec2(pp.x + 22.f, pp.y + (30.f - ImGui::GetFontSize()) * 0.5f),
                    on ? ui::c_text : ui::c_dim, label);
        ImGui::PopFont();
    };

    pill(q0.x + 14.f, q0.y + 40.f, "Aim", &g_aimcfg.enabled, ui::c_accent);
    pill(q0.x + 22.f + pill_w, q0.y + 40.f, "ESP", &g_espcfg.enabled, ui::c_accent);
    pill(q0.x + 14.f, q0.y + 76.f, "Trigger", &g_trigcfg.enabled, ui::c_accent);
    pill(q0.x + 22.f + pill_w, q0.y + 76.f, "Hop", &g_movcfg.bunny_hop, ui::c_accent);

    dl->AddLine(ImVec2(q0.x + 14.f, q0.y + 118.f), ImVec2(q1.x - 14.f, q0.y + 118.f),
                ui::with_alpha(ui::c_stroke, 0.75f), 1.f);

    int bound = 0;
    for (int i = 0; i < kBindCount; ++i) {
        if (binds::key_of(kBindList[i].id)) ++bound;
    }

    const bool live = g_mem.attached();

    const auto stat = [&](float ry, const char* label, const char* value, ImU32 col,
                          bool dot) {
        ImGui::PushFont(ui::font_micro);

        dl->AddText(ImVec2(q0.x + 14.f, q0.y + ry), ui::c_faint, label);

        const ImVec2 ts = ImGui::CalcTextSize(value);
        const float  vx = q1.x - 14.f - ts.x;

        if (dot) {
            dl->AddCircleFilled(ImVec2(vx - 9.f, q0.y + ry + ImGui::GetFontSize() * 0.5f),
                                2.4f, col, 10);
        }

        dl->AddText(ImVec2(vx, q0.y + ry), dot ? col : ui::c_text2, value);

        ImGui::PopFont();
    };

    char bind_buf[24]{};
    std::snprintf(bind_buf, sizeof(bind_buf), "%d / %d", bound, kBindCount);

    char build_buf[24]{};
    const unsigned build = diag::r().game_build ? diag::r().game_build
                                                : static_cast<unsigned>(offsets::kFallbackBuild);
    std::snprintf(build_buf, sizeof(build_buf), "%u", build);

    stat(126.f, "RUNTIME", live ? "attached" : "waiting",
         live ? ui::c_good : ui::c_warn, true);
    stat(146.f, "BINDS", bind_buf, ui::c_text2, false);
    stat(166.f, "BUILD", build_buf, ui::c_text2, false);
}

void Menu::draw_header(float x, float y, float w, float h) {
    const int tab = std::clamp(m_tab, 0, kTabCount - 1);

    handle_drag(x, y, w, h);

    ImDrawList* dl = ImGui::GetWindowDrawList();

    ImGui::PushFont(ui::font_micro);

    float bx = x + 24.f;
    const float by = y + 13.f;

    dl->AddText(ImVec2(bx, by), ui::c_faint, "CLAUDE");
    bx += ImGui::CalcTextSize("CLAUDE").x + 7.f;

    dl->AddText(ImVec2(bx, by), ui::c_faint, "/");
    bx += ImGui::CalcTextSize("/").x + 7.f;

    dl->AddText(ImVec2(bx, by), ui::with_alpha(ui::c_accent, 0.9f), kTabNames[tab]);

    // The breadcrumb carries the mode so a screenshot of a "?"-only page is
    // self-explanatory: the labels are gone on purpose.
    if (ui::g_donkey) {
        bx += ImGui::CalcTextSize(kTabNames[tab]).x + 7.f;
        dl->AddText(ImVec2(bx, by), ui::c_faint, "/");
        bx += ImGui::CalcTextSize("/").x + 7.f;
        dl->AddText(ImVec2(bx, by), ui::with_alpha(ui::c_accent2, 0.9f), "JUMENTINHO");
    }

    ImGui::PopFont();

    ImGui::PushFont(ui::font_med);
    dl->AddText(ImVec2(x + 24.f, y + 28.f), ui::c_text, kTitles[tab]);
    ImGui::PopFont();

    ImGui::PushFont(ui::font_small);
    dl->AddText(ImVec2(x + 25.f, y + 53.f), ui::c_dim, kSubtitles[tab]);
    ImGui::PopFont();

    constexpr float search_w = 210.f;
    const float search_x = x + w - 22.f - 32.f - 10.f - search_w;

    ImGui::SetCursorScreenPos(ImVec2(search_x, y + 23.f));
    ui::search_box(m_search.data(), m_search.size(), search_w);
    ui::filter = m_search.data();

    const ImVec2 cb(x + w - 22.f - 32.f, y + 23.f);
    ImGui::SetCursorScreenPos(cb);
    ImGui::InvisibleButton("##close", ImVec2(32.f, 32.f));

    const bool hovered = ImGui::IsItemHovered();

    dl->AddRectFilled(cb, ImVec2(cb.x + 32.f, cb.y + 32.f),
                      hovered ? ui::with_alpha(ui::c_bad, 0.16f) : ui::c_card,
                      8.f);
    dl->AddRect(cb, ImVec2(cb.x + 32.f, cb.y + 32.f),
                hovered ? ui::with_alpha(ui::c_bad, 0.45f)
                        : ui::with_alpha(ui::c_stroke, 0.7f), 8.f, 0, 1.f);

    const ImU32 xc = hovered ? ui::c_bad : ui::c_dim;
    dl->AddLine(ImVec2(cb.x + 11.f, cb.y + 11.f), ImVec2(cb.x + 21.f, cb.y + 21.f), xc, 1.5f);
    dl->AddLine(ImVec2(cb.x + 21.f, cb.y + 11.f), ImVec2(cb.x + 11.f, cb.y + 21.f), xc, 1.5f);

    if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) close();
}

void Menu::draw_footer(float x, float y, float w, float h) {
    ImDrawList* dl = ImGui::GetWindowDrawList();

    const bool live = g_mem.attached();
    const float cy = y + h * 0.5f;

    dl->AddCircle(ImVec2(x + 24.f, cy), 5.5f,
                  ui::with_alpha(live ? ui::c_good : ui::c_warn, 0.22f), 18, 1.f);
    dl->AddCircleFilled(ImVec2(x + 24.f, cy), 2.8f,
                        live ? ui::c_good : ui::c_warn, 12);

    char left[160]{};
    if (live) {
        const diag::Report& d = diag::r();
        std::snprintf(left, sizeof(left),
                      "attached   \xc2\xb7   %.0f fps   \xc2\xb7   %u rpm/s   \xc2\xb7   %u%% cache",
                      ImGui::GetIO().Framerate, d.rpm_per_sec, d.cache_hit_pct);
    } else {
        std::snprintf(left, sizeof(left), "waiting   \xc2\xb7   %.0f fps",
                      ImGui::GetIO().Framerate);
    }

    ImGui::PushFont(ui::font_micro);

    const float ly = y + (h - ImGui::GetFontSize()) * 0.5f;
    dl->AddText(ImVec2(x + 35.f, ly), ui::c_dim, left);

    const char* right = "insert closes   \xc2\xb7   right-click a switch to bind";
    const ImVec2 rs = ImGui::CalcTextSize(right);
    dl->AddText(ImVec2(x + w - 24.f - rs.x, ly), ui::c_faint, right);

    ImGui::PopFont();
}

// ---------------------------------------------------------------------- pages

void Menu::page_aimbot() {
    const char* const kSub[]{ "LEGIT", "RAGE" };

    const ImVec2 line = ImGui::GetCursorScreenPos();
    const float  line_w = ImGui::GetContentRegionAvail().x;

    ui::segmented(kSub, 2, &m_aim_sub);

    // One readout on the same line as the switch: the thing this mode does that
    // the rows below do not spell out at a glance.
    const char* note = m_aim_sub == 0
        ? (g_aimcfg.wall_check ? "wall gate  on" : "wall gate  off")
        : (g_ragecfg.psilent ? "psilent  armed" : "psilent  off");

    const ImU32 note_col = m_aim_sub == 0
        ? (g_aimcfg.wall_check ? ui::with_alpha(ui::c_good, 0.75f) : ui::c_faint)
        : (g_ragecfg.psilent ? ui::with_alpha(ui::c_good, 0.75f) : ui::c_faint);

    ImGui::PushFont(ui::font_micro);
    const ImVec2 ns = ImGui::CalcTextSize(note);
    ImGui::GetWindowDrawList()->AddText(
        ImVec2(line.x + line_w - ns.x, line.y + (32.f - ns.y) * 0.5f), note_col, note);
    ImGui::PopFont();

    ui::gap(14.f);

    const float avail = ImGui::GetContentRegionAvail().x;
    const float card_w = (avail - 8.f * 3.f) / 4.f;

    char fov[24]{};
    char smooth[24]{};

    if (m_aim_sub == 0) {
        std::snprintf(fov, sizeof(fov), "%.1f\xc2\xb0", static_cast<double>(g_aimcfg.fov));
        std::snprintf(smooth, sizeof(smooth), "%.1f", static_cast<double>(g_aimcfg.smooth));

        ui::stat_card("STATUS", g_aimcfg.enabled ? "On" : "Off", card_w,
                      g_aimcfg.enabled ? ui::c_good : ui::c_dim);
        ImGui::SameLine(0.f, 8.f);
        ui::stat_card("FIELD OF VIEW", fov, card_w);
        ImGui::SameLine(0.f, 8.f);
        ui::stat_card("SMOOTHING", smooth, card_w);
        ImGui::SameLine(0.f, 8.f);
        ui::stat_card("HITBOX", kBones[bone_index(g_aimcfg.bone)], card_w);
    } else {
        std::snprintf(fov, sizeof(fov), "%.0f\xc2\xb0", static_cast<double>(g_ragecfg.fov));
        std::snprintf(smooth, sizeof(smooth), "%d%%",
                      g_ragecfg.perfect_only ? 100 : g_ragecfg.min_hitchance);

        ui::stat_card("STATUS", g_ragecfg.enabled ? "On" : "Off", card_w,
                      g_ragecfg.enabled ? ui::c_good : ui::c_dim);
        ImGui::SameLine(0.f, 8.f);
        ui::stat_card("FIELD OF VIEW", fov, card_w);
        ImGui::SameLine(0.f, 8.f);
        ui::stat_card("HITCHANCE", smooth, card_w);
        ImGui::SameLine(0.f, 8.f);
        ui::stat_card("PSILENT", g_ragecfg.psilent ? "On" : "Off", card_w,
                      g_ragecfg.psilent ? ui::c_good : ui::c_dim);
    }

    ui::gap(14.f);

    switch (m_aim_sub) {
        case 0:  aim_legit(); break;
        default: aim_rage();  break;
    }
}

void Menu::aim_legit() {
    Columns c;

    if (ui::section("ASSIST", "aim assist enable auto fire tolerance team hold key")) {
        ui::toggle("Enabled", &g_aimcfg.enabled, "aimbot.enabled");
        ui::toggle("Auto fire", &g_aimcfg.auto_fire, "aimbot.auto_fire");
        if (g_aimcfg.auto_fire) {
            ui::slider_float("Fire tolerance", &g_aimcfg.fire_tolerance, 0.1f, 5.f,
                             "%.1f deg");
        }
        ui::toggle("Team check", &g_aimcfg.team_check);
        ui::gap(4.f);
        ui::toggle("Hold to aim", &g_aimcfg.on_key);
        if (g_aimcfg.on_key) {
            ui::key_row("Aim key", &g_aimcfg.key);
            if (g_aimcfg.key == 0) ui::hint("no key set - the assist runs on its own.");
        }
    }

    if (ui::section("RECOIL", "recoil rcs control")) {
        ui::slider_float("RCS X", &g_aimcfg.rcs_x, 0.f, 2.f, "%.2f");
        ui::slider_float("RCS Y", &g_aimcfg.rcs_y, 0.f, 2.f, "%.2f");
    }

    c.next();

    if (ui::section("TARGETING", "target hitbox fov smooth distance health fov circle")) {
        int bi = bone_index(g_aimcfg.bone);
        if (ui::combo("Hitbox", &bi, kBones, kBoneCount)) {
            g_aimcfg.bone = kBoneIds[bi];
        }
        ui::slider_float("FOV", &g_aimcfg.fov, 0.5f, 40.f, "%.1f deg");
        ui::slider_float("Smooth", &g_aimcfg.smooth, 1.f, 40.f, "%.1f");
        ui::slider_float("Max distance", &g_aimcfg.max_distance, 256.f, 8192.f, "%.0f");
        ui::slider_float("Min health", &g_aimcfg.min_health, 0.f, 100.f, "%.0f");
        ui::combo("Priority", &g_aimcfg.priority, kPriority, 3);
        ui::toggle("FOV circle", &g_espcfg.fov_circle);
    }

    if (ui::section("VISIBILITY", "wall gate visible wallbang stickiness")) {
        ui::toggle("Wall gate", &g_aimcfg.wall_check);
        if (g_aimcfg.wall_check) {
            ui::combo("Gate", &g_aimcfg.wall_mode, kGates, 4);
            ui::toggle("Visible only", &g_aimcfg.visible_only);
            ui::toggle("Wallbang", &g_aimcfg.wallbang);
        }
        ui::gap(4.f);
        ui::slider_float("Stickiness", &g_aimcfg.stick_bonus, 0.f, 10.f, "%.1f deg");
    }
}

void Menu::aim_rage() {
    Columns c;

    if (ui::section("RAGEBOT", "rage enable auto fire psilent silent brockall wallbang wall team head visible safe")) {
        ui::toggle("Enabled", &g_ragecfg.enabled, "ragebot.enabled");
        ui::toggle("Auto fire", &g_ragecfg.auto_fire, "ragebot.auto_fire");
        ui::toggle("PSilent aim", &g_ragecfg.psilent);
        ui::hint("the camera stays in your hands; the shot is redirected on the "
                 "command boundary and the view is restored the moment it exists.");
        if (g_ragecfg.psilent && !g_ragecfg.auto_fire) {
            ui::hint("auto fire is off, so the click is yours and the angle cannot "
                     "be phased around it - psilent does nothing here.");
        }
        ui::gap(4.f);
        const bool brockall_was = g_ragecfg.brockall;
        ui::toggle("Brockall", &g_ragecfg.brockall, "ragebot.brockall");
        if (!brockall_was && g_ragecfg.brockall) {
            // The switch is the whole stack, not one third of it: rage target,
            // auto fire and the silent excursion come with it, so the three rows
            // above stop lying about what is running.
            g_ragecfg.enabled   = true;
            g_ragecfg.auto_fire = true;
            g_ragecfg.psilent   = true;
        }
        if (g_ragecfg.brockall) {
            ui::hint("ragebot + auto fire + psilent in one switch. no aim key, no "
                     "press: a kill shows up and the silent shot is already gone.");
            ui::toggle("Open targets", &g_ragecfg.brockall_open,
                       nullptr, "also take the ones in the clear");
            ui::slider_float("Wall power", &g_ragecfg.brockall_power, 0.40f, 0.95f, "%.2f");
            ui::slider_float("Wall range", &g_ragecfg.brockall_max_distance,
                             256.f, 4096.f, "%.0f");
            ui::slider_int("Min damage", &g_ragecfg.brockall_min_damage, 1, 150);
            ui::hint("damage the shot has to predict through the wall. the kill line "
                     "always wins: 105 is only when it kills, 40 is chip them through "
                     "the corner.");
        }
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

    if (ui::section("TARGETING", "target fov distance hitchance smooth fov circle hold key")) {
        ui::slider_float("FOV", &g_ragecfg.fov, 10.f, 180.f, "%.0f deg");
        ui::slider_float("Max distance", &g_ragecfg.max_distance, 256.f, 8192.f, "%.0f");
        ui::slider_int("Min hitchance", &g_ragecfg.min_hitchance, 0, 100);
        if (g_ragecfg.perfect_only) {
            ui::hint("100% only is on: the min hitchance row above is ignored, every "
                     "shot has to fit the whole spread cone.");
        }
        ui::toggle("100% only", &g_ragecfg.perfect_only);
        ui::hint("only fire when the whole spread cone fits inside the hitbox, and a "
                 "wall shot only when the damage model still kills. no maybe shots.");
        ui::slider_float("Smooth", &g_ragecfg.smooth, 1.f, 20.f, "%.1f");
        ui::toggle("FOV circle", &g_espcfg.fov_circle);
        ui::gap(4.f);
        ui::toggle("Hold to aim", &g_ragecfg.on_key);
        if (g_ragecfg.on_key) {
            ui::key_row("Aim key", &g_ragecfg.key);

            // The same key doing two jobs is the classic "sometimes it does not
            // work": one press toggles the switch off and aims with the other.
            if (g_ragecfg.key != 0) {
                for (int i = 0; i < kBindCount; ++i) {
                    if (binds::key_of(kBindList[i].id) != g_ragecfg.key) continue;

                    char msg[160]{};
                    std::snprintf(msg, sizeof(msg),
                                  "%s is also bound to %s - one press toggles that "
                                  "and aims at the same time.",
                                  binds::key_name(g_ragecfg.key), kBindList[i].label);
                    ui::hint(msg);
                    break;
                }
            }
        }
    }
}

void Menu::page_visuals() {
    Columns c;

    if (ui::section("PLAYERS", "players esp box skeleton head dot health armor")) {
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
        if (g_espcfg.health_bar) ui::toggle("Health text", &g_espcfg.health_text);
        ui::toggle("Armor bar", &g_espcfg.armor_bar);
        ui::gap(4.f);
        ui::toggle("Damage crosshair", &g_espcfg.damage_crosshair);
        ui::hint("under the crosshair: the damage the held weapon would do to the "
                 "enemy under it, the hitbox it lands in, and a green line when the "
                 "shot kills. only appears while the crosshair is on an enemy.");
    }

    if (ui::section("RANGE", "range max distance padding box")) {
        ui::slider_float("Max distance", &g_espcfg.max_distance, 128.f, 8192.f, "%.0f");
        ui::slider_float("Box padding", &g_espcfg.box_padding, 0.f, 8.f, "%.1f");
        ui::gap(4.f);
        ui::toggle("FOV circle", &g_espcfg.fov_circle);
    }

    c.next();

    if (ui::section("LABELS", "name weapon distance flags offscreen arrows")) {
        ui::toggle("Name", &g_espcfg.name);
        ui::toggle("Weapon", &g_espcfg.weapon);
        ui::toggle("Distance", &g_espcfg.distance);
        ui::toggle("Flags", &g_espcfg.flags);
        ui::gap(4.f);
        ui::toggle("Offscreen arrows", &g_espcfg.offscreen);
    }

    if (ui::section("COLOURS", "colour color enemy team downed skeleton visible aim")) {
        ui::color_row("Enemy", g_espcfg.color_enemy.data());
        ui::color_row("Team", g_espcfg.color_team.data());
        ui::color_row("Downed", g_espcfg.color_downed.data());
        ui::color_row("Skeleton", g_espcfg.color_skeleton.data());
        ui::color_row("Visible", g_espcfg.color_visible.data());
        ui::color_row("Aim", g_espcfg.color_aim.data());
    }
}

void Menu::page_misc() {
    Columns c;

    if (ui::section("MOVEMENT", "movement bunny hop auto strafe edge jump key gain")) {
        ui::toggle("Bunny hop", &g_movcfg.bunny_hop, "move.bunny_hop");
        ui::toggle("Auto strafe", &g_movcfg.auto_strafe, "move.auto_strafe");
        ui::toggle("Edge jump", &g_movcfg.edge_jump, "move.edge_jump");
        ui::gap(4.f);
        ui::toggle("Hold jump key", &g_movcfg.jump_key_hold);
        ui::key_row("Jump key", &g_movcfg.bhop_key);
        ui::slider_float("Strafe gain", &g_movcfg.strafe_gain, 0.1f, 3.f, "%.2f");
        ui::hint("a mouse button works here; keys are sent with scan codes.");
    }

    c.next();

    if (ui::section("TRIGGERBOT", "trigger enable fire team head wall gate delay jitter distance")) {
        ui::toggle("Enabled", &g_trigcfg.enabled, "trigger.enabled");
        ui::gap(4.f);
        ui::toggle("Hold to fire", &g_trigcfg.on_key);
        if (g_trigcfg.on_key) {
            ui::key_row("Fire key", &g_trigcfg.key);
        }
        ui::toggle("Team check", &g_trigcfg.team_check);
        ui::toggle("Head only", &g_trigcfg.head_only);
        ui::toggle("Scoped only", &g_trigcfg.scoped_only);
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
    SkinConfig cfg;
    { std::lock_guard<std::mutex> _skinlk(g_skincfg_mtx); cfg = g_skincfg; }
    bool dirty = false;
    (void)ui::section("SKIN CHANGER", "skin changer paint kit wear seed stattrak"); // always render

    const float avail = ImGui::GetContentRegionAvail().x;

    ui::segmented(kWeaponTabs, kWeaponTabCount, &m_skin_tab, avail);
    ui::gap(10.f);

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

    int tab_count = 0;
    for (int i = 0; i < kWeaponCount; ++i) {
        if (static_cast<int>(kWeapons[i].tab) == m_skin_tab) ++tab_count;
    }

    // Weapon strip: one flat row of renders. The cell width compresses to fit
    // the category, so a tab with twenty knives still lands as a single clean
    // row instead of a scrollbar in a 60px strip.
    constexpr float icon_h = 60.f;
    const float icon_gap = tab_count > 12 ? 3.f : 5.f;
    const float icon_w = tab_count > 0
        ? std::clamp((avail - (tab_count - 1) * icon_gap) / tab_count, 30.f, 96.f)
        : 96.f;

    int shown = 0;
    for (int i = 0; i < kWeaponCount; ++i) {
        if (static_cast<int>(kWeapons[i].tab) != m_skin_tab) continue;
        if (shown++ > 0) ImGui::SameLine(0.f, icon_gap);

        const int wdef = kWeapons[i].def;

        char path[48]{};
        std::snprintf(path, sizeof(path), "res/weapons/%d.png", wdef);

        ImU32 dot = 0;
        const char* dot_tip = nullptr;
        const auto it_cfg = cfg.per_weapon.find(wdef);
        if (it_cfg != cfg.per_weapon.end() && it_cfg->second > 0) {
            dot = kit_tint(kit_index_of(it_cfg->second), it_cfg->second);
            dot_tip = paintkits::name_of(it_cfg->second);
        }

        if (weapon_icon(wdef, assets::texture(path), weapons::class_of(wdef),
                        m_skin_weapon == i, dot, dot_tip, icon_w, icon_h)) {
            m_skin_weapon = i;
        }
    }

    ui::gap(10.f);

    const int def = m_skin_weapon >= 0 ? kWeapons[m_skin_weapon].def : 0;

    const auto kit_it = cfg.per_weapon.find(def);
    const int  current = kit_it == cfg.per_weapon.end() ? 0 : kit_it->second;
    const int  kit_index = current > 0 ? kit_index_of(current) : -1;

    const std::string pattern = current > 0
        ? shorten(pattern_of(paintkits::name_of(current)), 38)
        : std::string("No finish applied");
    const std::string rarity = kit_index >= 0 ? paintkits::rarity_at(kit_index) : "";

    const ImU32 tint = kit_index >= 0 ? kit_tint(kit_index, current) : ui::c_dim;
    const bool legacy = current > 0 && paintkits::legacy_of(current);
    const char* quality = quality_name(def, cfg.stat_trak);

    char hero[64]{};
    if (current > 0) {
        std::snprintf(hero, sizeof(hero), "res/skins/%d_%d.png", current, def);
    } else {
        std::snprintf(hero, sizeof(hero), "res/weapons/%d.png", def);
    }

    const bool was_enabled = cfg.enabled;
    if (preview_panel(avail, 172.f, def, current, pattern.c_str(), rarity.c_str(),
                      legacy, quality, assets::texture(hero), weapons::class_of(def), tint,
                      &cfg.enabled, m_skin_flash)) {
        ImGui::OpenPopup("##skin_setup");
    }
    if (was_enabled != cfg.enabled) dirty = true;

    ImGui::SetNextWindowSize(ImVec2(268.f, 0.f), ImGuiCond_Appearing);

    if (ImGui::BeginPopup("##skin_setup")) {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.f, 12.f));

        bool touched = false;
        touched |= ui::slider_float("Wear", &cfg.wear, 0.f, 1.f, "%.4f");
        touched |= ui::slider_int("Seed", &cfg.seed, 0, 1000);
        touched |= ui::slider_int("StatTrak", &cfg.stat_trak, -1, 1000);
        if (touched) dirty = true;

        ui::gap(4.f);
        ui::hint("Wear, seed and StatTrak apply to every weapon. Quality follows the item: "
                 "Strange with a StatTrak counter, Unusual on knives, Unique otherwise.");

        ImGui::PopStyleVar();
        ImGui::EndPopup();
    }

    ui::gap(10.f);

    // Filters: rarity, name search, and the one destructive control on the page.
    const auto& rarities = rarity_names();
    int rarity_pick = std::clamp(m_skin_rarity, 0, static_cast<int>(rarities.size()) - 1);

    if (ImGui::BeginTable("##skin_filters", 3,
                          ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings)) {
        ImGui::TableSetupColumn("rarity", ImGuiTableColumnFlags_WidthFixed, 178.f);
        ImGui::TableSetupColumn("search", ImGuiTableColumnFlags_WidthStretch);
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
        if (ui::button("Clear all", ImVec2(92.f, ui::kRowH))) {
            cfg.per_weapon.clear();
            dirty = true;
            m_skin_flash = 1.f;
        }

        ImGui::EndTable();
    }

    ui::gap(10.f);

    // Tile grid. Fills whatever height is left, so the page itself never
    // scrolls - only the thumbnails do.
    constexpr float tile_gap = 9.f;
    constexpr float tile_min = 154.f;   // narrowest tile that still shows the art

    ImGui::PushStyleColor(ImGuiCol_ChildBg,
                          ImGui::ColorConvertU32ToFloat4(ui::with_alpha(ui::c_panel, 0.35f)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.f, 6.f));
    ImGui::BeginChild("##skins", ImVec2(0.f, ImGui::GetContentRegionAvail().y),
                      ImGuiChildFlags_None, ImGuiWindowFlags_AlwaysVerticalScrollbar);

    // Width and height are both derived from the space the child actually got,
    // so the grid lands flush on every resolution instead of leaving a gap or a
    // clipped third row.
    const float grid_w = ImGui::GetContentRegionAvail().x;
    const float grid_h = ImGui::GetContentRegionAvail().y;

    const int   per_row = std::max(1, static_cast<int>((grid_w + tile_gap) / (tile_min + tile_gap)));
    const float tile_w  = std::min(176.f,
                                   (grid_w - (per_row - 1) * tile_gap) / per_row);

    const int   rows   = grid_h >= 200.f ? 2 : 1;
    const float tile_h = std::clamp((grid_h - (rows - 1) * tile_gap) / rows, 92.f, 142.f);

    int col = 0;
    int matches = 0;

    const char* query       = m_skin_query.data();
    const char* want_rarity = m_skin_rarity > 0
        ? rarities[static_cast<std::size_t>(m_skin_rarity)] : nullptr;

    char stock_path[48]{};
    std::snprintf(stock_path, sizeof(stock_path), "res/weapons/%d.png", def);

    if (!want_rarity && contains_ci("No Skin", query)) {
        if (tile(0, "No Skin", "Stock finish - no paint kit", assets::texture(stock_path),
                 weapons::class_of(def), ui::c_dim, current == 0, tile_w, tile_h)) {
            cfg.per_weapon.erase(def);
            dirty = true;
            m_skin_flash = 1.f;
        }

        ++matches;
        if (++col >= per_row) col = 0;
    }

    for (int i = 0; i < paintkits::count(); ++i) {
        if (!paintkits::matches(i, def)) continue;
        if (want_rarity && std::strcmp(paintkits::rarity_at(i), want_rarity) != 0) continue;
        if (!contains_ci(paintkits::name_at(i), query)) continue;

        if (col > 0) ImGui::SameLine(0.f, tile_gap);

        const int kit = paintkits::id_at(i);

        char skin_path[64]{};
        std::snprintf(skin_path, sizeof(skin_path), "res/skins/%d_%d.png", kit, def);

        const std::string label = shorten(pattern_of(paintkits::name_at(i)), 21);

        if (tile(kit, label.c_str(), paintkits::name_at(i), assets::texture(skin_path),
                 weapons::class_of(def), kit_tint(i, kit), kit == current, tile_w, tile_h)) {
            cfg.per_weapon[def] = kit;
            // Picking a skin is the order: never leave the changer off behind a
            // click, or the tile looks broken.
            cfg.enabled = true;
            dirty = true;
            m_skin_flash = 1.f;
        }

        ++matches;
        if (++col >= per_row) col = 0;
    }

    if (matches == 0) {
        const ImVec2 o = ImGui::GetWindowPos();
        const ImVec2 c(o.x + grid_w * 0.5f, o.y + grid_h * 0.34f);
        ImDrawList* dl = ImGui::GetWindowDrawList();

        dl->AddCircle(ImVec2(c.x - 2.f, c.y - 16.f), 15.f,
                      ui::with_alpha(ui::c_stroke2, 0.9f), 24, 1.4f);
        dl->AddLine(ImVec2(c.x + 9.f, c.y - 5.f), ImVec2(c.x + 17.f, c.y + 3.f),
                    ui::with_alpha(ui::c_stroke2, 0.9f), 1.6f);

        ImGui::PushFont(ui::font_small);
        const char* line = "no finish in this weapon matches those filters";
        const float lw = ImGui::CalcTextSize(line).x;
        dl->AddText(ImVec2(c.x - lw * 0.5f, c.y + 14.f), ui::c_dim, line);
        ImGui::PopFont();
    }

    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    if (dirty) {
        { std::lock_guard<std::mutex> _skinlk(g_skincfg_mtx); g_skincfg = cfg; }
        g_skinchanger.request_refresh();
    }
}

void Menu::page_keys() {
    Columns c;

    if (ui::section("BOUND TOGGLES", "binds keys toggles")) {
        for (int i = 0; i < kBindCount; ++i) {
            ui::bind_row(kBindList[i].label, kBindList[i].id);
        }
        ui::gap(6.f);
        if (ui::button("Clear every bind", ImVec2(150.f, ui::kRowH))) {
            for (int i = 0; i < kBindCount; ++i) binds::clear(kBindList[i].id);
        }
    }

    c.next();

    if (ui::section("CONTEXT", "menu key capture registry")) {
        char registry[32]{};
        std::snprintf(registry, sizeof(registry), "%d toggles", kBindCount);

        ui::status_row("Menu key", "INSERT", ui::c_text);
        ui::status_row("Capture", binds::any_capturing() ? "waiting" : "idle",
                       binds::any_capturing() ? ui::c_warn : ui::c_good);
        ui::status_row("Registry", registry, ui::c_text);
    }

    if (ui::section("HOW IT WORKS", "help bind right click")) {
        ui::hint("a bind is a key that flips its switch from anywhere, menu open or "
                 "closed. left-click a row and press the key; right-click clears it. "
                 "the same slot lives beside the switch on every page.");
    }

    // The registry ids are what a config file stores, so they are worth showing
    // next to the human labels on the left.
    if (ui::section("REGISTRY", "registry ids config keys")) {
        for (int i = 0; i < kBindCount; ++i) {
            const int k = binds::key_of(kBindList[i].id);
            ui::status_row(kBindList[i].id, k ? binds::key_name(k) : "unbound",
                           k ? ui::c_text2 : ui::c_faint);
        }
    }
}

void Menu::page_lua() {
    // The folder is the contract: rescan twice a second so a file dropped in
    // there shows up without restarting the cheat.
    const unsigned long long now = GetTickCount64();
    if (now - m_scripts_at >= 500) {
        m_scripts_at = now;
        m_scripts    = g_lua.discover();
    }

    {
        Columns c;

        if (ui::section("SCRIPT", "lua script path load reload unload run")) {
            ui::input_text("Path", m_script_path.data(), m_script_path.size(),
                           LuaEngine::scripts_dir().c_str());

            ui::gap(8.f);

            if (ui::button("Load", ImVec2(74.f, ui::kRowH), true)) {
                log(g_lua.load_script(m_script_path.data())
                        ? "loaded" : g_lua.last_error().c_str());
            }
            ImGui::SameLine(0.f, 6.f);
            if (ui::button("Reload", ImVec2(82.f, ui::kRowH))) {
                log(g_lua.reload_all() ? "reloaded" : g_lua.last_error().c_str());
            }
            ImGui::SameLine(0.f, 6.f);
            if (ui::button("Unload", ImVec2(82.f, ui::kRowH))) {
                g_lua.unload_all();
                log("unloaded");
            }

            ui::gap(6.f);

            if (ui::button("Open scripts folder", ImVec2(176.f, ui::kRowH))) {
                g_lua.ensure_scripts_dir();
                const std::string dir = LuaEngine::scripts_dir();
                ShellExecuteA(nullptr, "open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                log("scripts folder opened");
            }

            ui::hint("a bare name resolves inside scripts/. f5 reloads every loaded "
                     "script from anywhere, menu open or not.");
        }

        if (ui::section("SCRIPTS", "scripts folder files discovered drop")) {
            if (m_scripts.empty()) {
                ui::hint("scripts folder is empty. drop a .lua in there, or press "
                         "Open scripts folder and write one.");
            } else {
                int shown = 0;

                for (const std::string& path : m_scripts) {
                    if (++shown > 6) {
                        char more[48]{};
                        std::snprintf(more, sizeof(more), "%zu more",
                                      m_scripts.size() - 6);
                        ui::status_row("folder", more, ui::c_faint);
                        break;
                    }

                    const bool running = g_lua.is_loaded(path);

                    if (list_row(LuaEngine::display_name(path).c_str(),
                                 running ? "running" : "run", running)) {
                        if (running) {
                            log(g_lua.unload_script(path) ? "unloaded" : "unload failed");
                        } else {
                            log(g_lua.load_script(path) ? "loaded"
                                                        : g_lua.last_error().c_str());
                        }
                    }
                }
            }
        }

        c.next();

        if (ui::section("LOADED", "loaded scripts running files")) {
            const auto& scripts = g_lua.loaded_scripts();

            if (scripts.empty()) {
                ui::hint("nothing running. a script only draws and reacts while it is "
                         "loaded.");
            } else {
                for (const std::string& s : scripts) {
                    list_row(LuaEngine::display_name(s).c_str(), "running", false);
                }
            }
        }

        if (ui::section("RUNTIME", "runtime state errors engine")) {
            char count[48]{};
            std::snprintf(count, sizeof(count), "%zu running / %zu found",
                          g_lua.loaded_scripts().size(), m_scripts.size());

            ui::status_row("State", g_lua.ready() ? "ready" : "down",
                           g_lua.ready() ? ui::c_good : ui::c_bad);
            ui::status_row("Scripts", count, ui::c_text2);
            ui::status_row("Last error", g_lua.last_error().empty() ? "none" : "see console",
                           g_lua.last_error().empty() ? ui::c_good : ui::c_warn);
        }

        if (ui::section("API", "api reference draw entity ui client require")) {
            ui::hint("draw: line rect filled_rect text circle gradient_rect screen measure");
            ui::hint("entity: local() list() count()");
            ui::hint("ui: get set toggle log names   |   require('file')");
        }
    }

    if (ui::section("CONSOLE", "console output log clear")) {
        const float w = ImGui::GetContentRegionAvail().x;

        const ImVec2 p = ImGui::GetCursorScreenPos();

        // The console is the one block on any page that should take the room it
        // is given: a log that stops halfway down the window is a log nobody
        // reads. Clamped so a short window still shows a usable pane.
        const float h = std::clamp(ImGui::GetContentRegionAvail().y - 14.f, 140.f, 520.f);

        ImGui::Dummy(ImVec2(w, h));

        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 e(p.x + w, p.y + h);

        dl->AddRectFilled(p, e, ui::with_alpha(ui::c_bg2, 0.9f), ui::kCard);
        dl->AddRect(p, e, ui::with_alpha(ui::c_stroke, 0.8f), ui::kCard, 0, 1.f);

        ImGui::PushFont(ui::font_micro);
        dl->AddText(ImVec2(p.x + 14.f, p.y + 11.f), ui::c_faint, "OUTPUT");
        ImGui::PopFont();

        const ImVec2 cb(e.x - 14.f - 40.f, p.y + 8.f);
        ImGui::SetCursorScreenPos(cb);
        ImGui::InvisibleButton("##clearconsole", ImVec2(40.f, 18.f));

        const bool clear_hover = ImGui::IsItemHovered();
        dl->AddText(ImVec2(cb.x + 4.f, cb.y + 3.f), clear_hover ? ui::c_bad : ui::c_faint,
                    "clear");

        if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
            m_console[0] = '\0';
        }

        ImGui::SetCursorScreenPos(ImVec2(p.x + 10.f, p.y + 30.f));

        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.f, 0.f, 0.f, 0.f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
        ImGui::BeginChild("##console", ImVec2(w - 20.f, h - 40.f), ImGuiChildFlags_None,
                          ImGuiWindowFlags_None);
        ImGui::PushFont(ui::font_small);
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.72f, 0.77f, 0.86f, 1.f));

        ImGui::TextUnformatted(m_console[0] ? m_console.data() : "ready.\n");

        ImGui::PopStyleColor();
        ImGui::PopFont();

        if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 4.f) {
            ImGui::SetScrollHereY(1.f);
        }

        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
    }
}

void Menu::page_config() {
    if (m_config_name[0] == '\0') {
        std::snprintf(m_config_name.data(), m_config_name.size(), "default");
    }

    Columns c;

    if (ui::section("PRESET", "preset config name save load delete defaults")) {
        ui::input_text("Name", m_config_name.data(), m_config_name.size());

        ui::gap(8.f);

        if (ui::button("Save", ImVec2(76.f, ui::kRowH), true)) {
            log(g_config.save(m_config_name.data()) ? "config saved" : "save failed");
        }
        ImGui::SameLine(0.f, 6.f);
        if (ui::button("Load", ImVec2(76.f, ui::kRowH))) {
            log(g_config.load(m_config_name.data()) ? "config loaded" : "config load failed");
        }
        ImGui::SameLine(0.f, 6.f);
        if (ui::button("Delete", ImVec2(78.f, ui::kRowH))) {
            std::error_code ec;
            const std::filesystem::path file =
                std::filesystem::path(Config::directory()) /
                (std::string(m_config_name.data()) + ".json");
            const bool removed = std::filesystem::remove(file, ec);
            log(removed && !ec ? "config deleted" : "delete failed");
        }

        ui::gap(6.f);

        if (ui::button("Restore defaults", ImVec2(150.f, ui::kRowH))) {
            g_config.reset_defaults();
            log("defaults restored");
        }
    }

    // The joke is the feature: every row keeps its name and grows a "?" on the
    // end, and the hover text says what the row actually does, in Portuguese. It
    // is a learning mode for someone who just installed this and has no idea
    // what half the page means.
    if (ui::section("INTERFACE", "interface language donkey jumentinho labels help portuguese")) {
        ui::toggle("Sou jumentinho", &ui::g_donkey);
        if (ui::g_donkey) {
            ui::hint("cada linha ganhou um ponto de interrogação no fim. passe o "
                     "mouse em cima de qualquer uma para ler, em português, o que "
                     "ela faz.");
        }
    }

    // What the file on the right is actually going to hold. Reads the live
    // config, so it is never a guess at what save() would write.
    if (ui::section("SESSION", "session modules enabled state aimbot visuals trigger movement skins")) {
        const auto module = [](const char* name, bool on) {
            ui::status_row(name, on ? "on" : "off", on ? ui::c_good : ui::c_faint);
        };

        module("Aimbot", g_aimcfg.enabled);
        module("Visuals", g_espcfg.enabled);
        module("Triggerbot", g_trigcfg.enabled);
        module("Movement", g_movcfg.bunny_hop || g_movcfg.auto_strafe);
        module("Skins", g_skincfg.enabled);
    }

    // The same numbers the F1 panel carries, where a profile is decided. A pass
    // time that climbs or a cache hit that collapses is the difference between
    // dragging a slider and diagnosing a build.
    if (ui::section("PERFORMANCE", "performance reads cache pass time ticks players rpm diag")) {
        const diag::Report& d = diag::r();

        char pass[64]{};
        std::snprintf(pass, sizeof(pass), "%.0f / %.0f us", d.pass.p50_us, d.pass.p99_us);

        char reads[32]{};
        std::snprintf(reads, sizeof(reads), "%u /s", d.rpm_per_sec);

        char cache[32]{};
        std::snprintf(cache, sizeof(cache), "%u%%", d.cache_hit_pct);

        char posed[32]{};
        std::snprintf(posed, sizeof(posed), "%u / %u", d.posed, d.players);

        ui::status_row("Pass p50 / p99", pass, ui::c_text2);
        ui::status_row("Kernel reads", reads, ui::c_text2);
        ui::status_row("Cache hit", cache, d.cache_hit_pct >= 60u ? ui::c_good : ui::c_warn);
        ui::status_row("Skeletons", posed, ui::c_text2);
    }

    c.next();

    if (ui::section("FILES", "files list configs folder")) {
        const auto files = g_config.list();

        if (files.empty()) {
            ui::hint("no config files yet.");
        } else {
            for (const auto& name : files) {
                const bool selected = std::strcmp(name.c_str(), m_config_name.data()) == 0;

                if (file_row(name.c_str(), selected)) {
                    std::snprintf(m_config_name.data(), m_config_name.size(), "%s",
                                  name.c_str());
                    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                        log(g_config.load(name) ? "config loaded" : "load failed");
                    }
                }
            }
        }

        ui::gap(6.f);
        ui::status_row("Folder", "claude\\configs", ui::c_dim);
    }

    if (ui::section("FILE FORMAT", "format schema version binds json")) {
        char schema[16]{};
        char sections[16]{};
        char bound[32]{};

        // Must track Config::save(): version plus the aim, rage, esp, misc,
        // trigger, skin, ui and binds objects.
        std::snprintf(schema, sizeof(schema), "v%d", 7);
        std::snprintf(sections, sizeof(sections), "%d", 9);

        int keys = 0;
        for (const BindInfo& b : kBindList) {
            if (binds::key_of(b.id) != 0) ++keys;
        }
        std::snprintf(bound, sizeof(bound), "%d / %d", keys, kBindCount);

        ui::status_row("Schema", schema, ui::c_text2);
        ui::status_row("Sections", sections, ui::c_text2);
        ui::status_row("Bound keys", bound, ui::c_text2);
        ui::status_row("Encoding", "json", ui::c_dim);
        ui::status_row("Autosave", g_config.active().c_str(), ui::c_dim);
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

    // Whatever a script printed since the last frame lands in the console. This
    // is the only place a print() can be read: a windowed build has no stdout.
    if (std::string printed = g_lua.drain_output(); !printed.empty()) {
        log_raw(printed.c_str());
    }

    // Chrome easing: one number for the nav pill, one for the page fade.
    m_nav += (static_cast<float>(m_tab) - m_nav) * (1.f - std::exp(-dt * 18.f));
    if (std::fabs(static_cast<float>(m_tab) - m_nav) < 0.002f) m_nav = static_cast<float>(m_tab);

    m_page += (1.f - m_page) * (1.f - std::exp(-dt * 16.f));
    if (m_page > 0.999f) m_page = 1.f;

    assets::begin_frame();

    ImGuiIO& io = ImGui::GetIO();

    const float w = std::min(kWinW, std::max(820.f, io.DisplaySize.x - 80.f));
    const float h = std::min(kWinH, std::max(620.f, io.DisplaySize.y - 80.f));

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
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 16.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, m_appear);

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
    const ImVec2 we(wp.x + ww, wp.y + wh);

    ImDrawList* dl = ImGui::GetWindowDrawList();

    // Three stacked shadows: enough to lift the window off a bright scene
    // without turning into a black box on a dark one.
    for (int i = 4; i >= 1; --i) {
        const float g = static_cast<float>(i) * 5.f;
        dl->AddRectFilled(ImVec2(wp.x - g, wp.y - g + 12.f),
                          ImVec2(we.x + g, we.y + g + 12.f),
                          IM_COL32(0, 0, 0, 20), 16.f + g);
    }

    dl->AddRectFilled(wp, we, ui::c_bg, 16.f);

    // Sidebar plate.
    dl->AddRectFilled(wp, ImVec2(wp.x + ui::kSideW, we.y), ui::c_bg2, 16.f,
                      ImDrawFlags_RoundCornersLeft);

    // Header tint, rounded only where the window is.
    dl->AddRectFilled(ImVec2(wp.x + ui::kSideW, wp.y), ImVec2(we.x, wp.y + ui::kHeaderH),
                      ui::with_alpha(ui::c_panel, 0.55f), 16.f,
                      ImDrawFlags_RoundCornersTopRight);

    // Accent laser at the top of the content column: the one piece of ornament in
    // the chrome, and it never competes with a control.
    dl->AddRectFilledMultiColor(ImVec2(wp.x + ui::kSideW + 1.f, wp.y),
                                ImVec2(wp.x + ui::kSideW + 158.f, wp.y + 2.f),
                                ui::with_alpha(ui::c_accent, 0.85f),
                                ui::with_alpha(ui::c_accent2, 0.0f),
                                ui::with_alpha(ui::c_accent2, 0.0f),
                                ui::with_alpha(ui::c_accent, 0.85f));

    // Separators.
    dl->AddLine(ImVec2(wp.x + ui::kSideW, wp.y), ImVec2(wp.x + ui::kSideW, we.y),
                ui::with_alpha(ui::c_stroke, 0.85f), 1.f);
    dl->AddLine(ImVec2(wp.x + ui::kSideW, wp.y + ui::kHeaderH),
                ImVec2(we.x - 16.f, wp.y + ui::kHeaderH),
                ui::with_alpha(ui::c_stroke, 0.9f), 1.f);
    dl->AddLine(ImVec2(wp.x + ui::kSideW, we.y - ui::kFooterH),
                ImVec2(we.x - 16.f, we.y - ui::kFooterH),
                ui::with_alpha(ui::c_stroke, 0.9f), 1.f);

    // Window edge and an inner highlight, the two lines that make a flat panel
    // read as glass.
    dl->AddRect(wp, we, ui::with_alpha(ui::c_stroke2, 0.55f), 16.f, 0, 1.f);
    dl->AddRect(ImVec2(wp.x + 1.f, wp.y + 1.f), ImVec2(we.x - 1.f, we.y - 1.f),
                IM_COL32(255, 255, 255, 6), 15.f, 0, 1.f);

    ghost_mark(dl, ImVec2(wp.x + ui::kSideW, wp.y + ui::kHeaderH),
               ImVec2(we.x, we.y - ui::kFooterH));

    draw_sidebar(wp.x, wp.y, ui::kSideW, wh);
    draw_header(wp.x + ui::kSideW, wp.y, ww - ui::kSideW, ui::kHeaderH);

    ImGui::SetCursorScreenPos(ImVec2(wp.x + ui::kSideW, wp.y + ui::kHeaderH));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(24.f, 12.f));

    ImGui::BeginChild("##body",
                      ImVec2(ww - ui::kSideW, wh - ui::kHeaderH - ui::kFooterH),
                      ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_None);

    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, std::clamp(m_appear * m_page, 0.02f, 1.f));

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

    ImGui::PopStyleVar();

    ImGui::EndChild();
    ImGui::PopStyleVar();

    draw_footer(wp.x + ui::kSideW, wp.y + wh - ui::kFooterH,
                ww - ui::kSideW, ui::kFooterH);

    ImGui::End();

    ImGui::PopStyleVar(4);
}
