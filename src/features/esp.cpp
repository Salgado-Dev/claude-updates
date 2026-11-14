// src/features/esp.cpp
#include "esp.hpp"

#include "imgui.h"

#include <cmath>
#include <cstdio>
#include <string>

#include "../game/bone.hpp"
#include "../game/math.hpp"
#include "../game/weapon.hpp"

namespace {

ImU32 to_u32(const std::array<float, 4>& c, float alpha_mul = 1.f) {
    return ImGui::ColorConvertFloat4ToU32(
        { c[0], c[1], c[2], c[3] * alpha_mul });
}

ImU32 black(float a) { return IM_COL32(0, 0, 0, static_cast<int>(a * 255.f)); }

void text_centered(ImDrawList* dl, float cx, float y, ImU32 col, const char* text) {
    if (!text || !*text) return;
    const ImVec2 size = ImGui::CalcTextSize(text);
    dl->AddText({ cx - size.x * 0.5f, y }, col, text);
}

void text_shadowed(ImDrawList* dl, float cx, float y, ImU32 col, const char* text) {
    if (!text || !*text) return;
    const ImVec2 size = ImGui::CalcTextSize(text);
    const ImVec2 pos{ cx - size.x * 0.5f, y };
    dl->AddText({ pos.x + 1.f, pos.y + 1.f }, black(0.8f), text);
    dl->AddText(pos, col, text);
}

} // namespace

bool world_to_screen(const Vector3& pos, const Matrix4x4& vm,
                     float sw, float sh, Vector2& out) {
    const float w = vm.m[3][0] * pos.x + vm.m[3][1] * pos.y +
                    vm.m[3][2] * pos.z + vm.m[3][3];
    if (!std::isfinite(w) || w < 0.001f) return false;

    const float x = vm.m[0][0] * pos.x + vm.m[0][1] * pos.y +
                    vm.m[0][2] * pos.z + vm.m[0][3];
    const float y = vm.m[1][0] * pos.x + vm.m[1][1] * pos.y +
                    vm.m[1][2] * pos.z + vm.m[1][3];

    out.x = (sw * 0.5f) + (sw * 0.5f) * x / w;
    out.y = (sh * 0.5f) - (sh * 0.5f) * y / w;
    return std::isfinite(out.x) && std::isfinite(out.y);
}

ESP::Rect2D ESP::bounds(const Entity& e, const Matrix4x4& vm,
                        float sw, float sh) const {
    Rect2D r{ 0.f, 0.f, 0.f, 0.f, false };

    Vector2 head_s{}, feet_s{};
    Vector3 head = e.bone_pos(bone_id::head);
    if (!head.finite()) head = e.origin();

    head.z += 9.f;
    Vector3 feet = e.origin();
    feet.z -= 8.f;

    if (!world_to_screen(head, vm, sw, sh, head_s)) return r;
    if (!world_to_screen(feet, vm, sw, sh, feet_s)) return r;

    const float h = feet_s.y - head_s.y;
    if (h <= 1.f || h > sh * 2.f) return r;

    const float w = h * 0.42f;
    r.x1 = head_s.x - w * 0.5f - g_espcfg.box_padding;
    r.y1 = head_s.y - g_espcfg.box_padding;
    r.x2 = head_s.x + w * 0.5f + g_espcfg.box_padding;
    r.y2 = feet_s.y + g_espcfg.box_padding;
    r.ok = true;
    return r;
}

void ESP::draw_box(ImDrawList* dl, const Rect2D& r,
                   const std::array<float, 4>& col) const {
    const ImU32 c  = to_u32(col);
    const ImU32 sh = black(0.55f);

    if (!g_espcfg.box_corner) {
        if (g_espcfg.box_filled) {
            dl->AddRectFilled({ r.x1, r.y1 }, { r.x2, r.y2 }, to_u32(col, 0.12f));
        }
        dl->AddRect({ r.x1 - 1.f, r.y1 - 1.f }, { r.x2 + 1.f, r.y2 + 1.f }, sh);
        dl->AddRect({ r.x1, r.y1 }, { r.x2, r.y2 }, c, 0.f, 0, 1.2f);
        return;
    }

    const float h = r.y2 - r.y1;
    const float w = r.x2 - r.x1;
    const float len = (std::min)(w * 0.28f, h * 0.22f);

    auto bracket = [&](float x, float y, float dx, float dy) {
        dl->AddLine({ x + dx, y }, { x + dx * 0.05f, y }, c, 1.6f);
        dl->AddLine({ x, y }, { x, y + dy }, c, 1.6f);
    };

    // top-left, top-right, bottom-left, bottom-right
    dl->AddLine({ r.x1, r.y1 }, { r.x1 + len, r.y1 }, c, 1.6f);
    dl->AddLine({ r.x1, r.y1 }, { r.x1, r.y1 + len }, c, 1.6f);

    dl->AddLine({ r.x2 - len, r.y1 }, { r.x2, r.y1 }, c, 1.6f);
    dl->AddLine({ r.x2, r.y1 }, { r.x2, r.y1 + len }, c, 1.6f);

    dl->AddLine({ r.x1, r.y2 - len }, { r.x1, r.y2 }, c, 1.6f);
    dl->AddLine({ r.x1, r.y2 }, { r.x1 + len, r.y2 }, c, 1.6f);

    dl->AddLine({ r.x2, r.y2 - len }, { r.x2, r.y2 }, c, 1.6f);
    dl->AddLine({ r.x2 - len, r.y2 }, { r.x2, r.y2 }, c, 1.6f);

    // corner pixels for definition at distance
    dl->AddRectFilled({ r.x1 - 1.f, r.y1 - 1.f }, { r.x1, r.y1 }, sh);
    dl->AddRectFilled({ r.x2, r.y1 - 1.f }, { r.x2 + 1.f, r.y1 }, sh);
    dl->AddRectFilled({ r.x1 - 1.f, r.y2 }, { r.x1, r.y2 + 1.f }, sh);
    dl->AddRectFilled({ r.x2, r.y2 }, { r.x2 + 1.f, r.y2 + 1.f }, sh);

    (void)bracket;
}

void ESP::draw_skeleton(ImDrawList* dl, const Entity& e, const Matrix4x4& vm,
                        float sw, float sh) const {
    const ImU32 col = to_u32(g_espcfg.color_skeleton);
    const ImU32 shade = black(0.45f);

    for (const auto& link : skeleton::kLinks) {
        Vector2 a{}, b{};
        if (!world_to_screen(e.bone_pos(link.from), vm, sw, sh, a)) continue;
        if (!world_to_screen(e.bone_pos(link.to),   vm, sw, sh, b)) continue;

        dl->AddLine({ a.x + 1.f, a.y + 1.f }, { b.x + 1.f, b.y + 1.f }, shade, 2.f);
        dl->AddLine({ a.x, a.y }, { b.x, b.y }, col, 1.2f);
    }

    if (g_espcfg.head_dot) {
        Vector2 head{};
        if (world_to_screen(e.bone_pos(bone_id::head), vm, sw, sh, head))
            dl->AddCircle({ head.x, head.y }, 2.4f, col, 12, 1.4f);
    }
}

void ESP::draw_bars(ImDrawList* dl, const Entity& e, const Rect2D& r) const {
    const float h = r.y2 - r.y1;

    if (g_espcfg.health_bar) {
        const int   hp = (std::max)(0, (std::min)(100, e.health()));
        const float filled = h * (static_cast<float>(hp) / 100.f);
        const float t = static_cast<float>(hp) / 100.f;

        const ImU32 col = IM_COL32(
            static_cast<int>((1.f - t) * 255.f),
            static_cast<int>(t * 255.f),
            60, 235);

        const float x = r.x1 - 5.f;
        dl->AddRectFilled({ x - 1.f, r.y1 - 1.f }, { x + 3.f, r.y2 + 1.f }, black(0.55f));
        dl->AddRectFilled({ x, r.y1 }, { x + 2.f, r.y1 + h }, black(0.35f));
        dl->AddRectFilled({ x, r.y2 - filled }, { x + 2.f, r.y2 }, col);
    }

    if (g_espcfg.armor_bar) {
        const int   ap = (std::max)(0, (std::min)(100, e.armor()));
        const float filled = h * (static_cast<float>(ap) / 100.f);
        const float x = r.x2 + 2.f;
        dl->AddRectFilled({ x, r.y1 }, { x + 2.f, r.y1 + h }, black(0.35f));
        dl->AddRectFilled({ x, r.y2 - filled }, { x + 2.f, r.y2 },
                          IM_COL32(110, 170, 255, 235));
    }
}

void ESP::draw_labels(ImDrawList* dl, const Entity& e, const Rect2D& r,
                      float distance, float sw) const {
    const float cx = (r.x1 + r.x2) * 0.5f;
    float y = r.y1 - 14.f;

    if (g_espcfg.name) {
        const std::string nm = e.name();
        text_shadowed(dl, cx, y, IM_COL32(235, 235, 235, 240), nm.c_str());
        y -= 12.f;
    }

    if (g_espcfg.weapon) {
        const auto wname = weapons::name_of(e.weapon_id());
        std::string w(wname);
        text_shadowed(dl, cx, r.y2 + 2.f, IM_COL32(205, 205, 205, 215), w.c_str());
    }

    if (g_espcfg.distance) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.0fm", distance / 39.37f);
        text_shadowed(dl, cx, r.y2 + 14.f, IM_COL32(180, 180, 180, 200), buf);
    }

    if (g_espcfg.flags) {
        float fy = r.y1;
        auto flag = [&](const char* t, ImU32 col) {
            if (!t || !*t) return;
            dl->AddText({ r.x2 + 6.f, fy }, col, t);
            fy += 12.f;
        };

        if (e.scoped())      flag("SCOPE", IM_COL32(120, 200, 255, 230));
        if (e.defusing())    flag("DEFUSE", IM_COL32(255, 220, 60, 230));
        if (e.flash_alpha() > 0.1f) flag("FLASH", IM_COL32(255, 255, 130, 200));
        if (e.has_defuser()) flag("KIT", IM_COL32(150, 255, 150, 200));
        if (e.health() < 30) flag("LOW", IM_COL32(255, 120, 120, 220));
    }

    (void)sw;
}

void ESP::draw(ImDrawList* dl,
               const std::vector<Entity>& entities,
               const Matrix4x4& vm,
               const LocalPlayer& local,
               float sw,
               float sh) {
    if (!g_espcfg.enabled || !dl) return;

    const bool  have_local = local.valid();
    const Vector3 local_origin = have_local ? local.origin() : Vector3{};

    for (const Entity& e : entities) {
        if (!e.valid() || !e.alive() || e.dormant()) continue;

        const Vector3 origin = e.origin();
        if (!origin.finite()) continue;

        const float dist = have_local ? gmath::distance(origin, local_origin) : 0.f;
        if (have_local && dist > g_espcfg.max_distance) continue;

        const bool is_team = have_local && !local.is_enemy(e);
        const bool downed  = e.health() <= 0;

        const auto& col = is_team ? g_espcfg.color_team
                        : downed  ? g_espcfg.color_downed
                                  : g_espcfg.color_enemy;

        const Rect2D r = bounds(e, vm, sw, sh);
        if (!r.ok) continue;

        if (g_espcfg.skeleton) draw_skeleton(dl, e, vm, sw, sh);
        if (g_espcfg.boxes)    draw_box(dl, r, col);
        draw_bars(dl, e, r);
        draw_labels(dl, e, r, dist, sw);
    }
}
