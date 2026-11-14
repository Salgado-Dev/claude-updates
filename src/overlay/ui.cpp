// src/overlay/ui.cpp
#include "ui.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>

#include <windows.h>

#include "binds.hpp"

namespace ui {

ImFont* font_body  = nullptr;
ImFont* font_small = nullptr;
ImFont* font_big   = nullptr;

std::string filter;

namespace {

int  g_visible_sections = 0;
int* g_key_capture      = nullptr;   // row that is waiting for a key
bool g_key_release_wait = false;     // the click that opened it is still down

bool icontains(const char* hay, const char* needle) {
    if (!hay || !needle || !*needle) return true;

    const std::size_t nh = std::strlen(hay);
    const std::size_t nn = std::strlen(needle);
    if (nn > nh) return false;

    for (std::size_t i = 0; i + nn <= nh; ++i) {
        std::size_t k = 0;
        for (; k < nn; ++k) {
            const unsigned char a = static_cast<unsigned char>(hay[i + k]);
            const unsigned char b = static_cast<unsigned char>(needle[k]);
            if (static_cast<char>(std::tolower(a)) != static_cast<char>(std::tolower(b)))
                break;
        }
        if (k == nn) return true;
    }
    return false;
}

// One line of text vertically centred inside a kRowH-high row.
void row_text(ImDrawList* dl, const ImVec2& row, float x, ImU32 col, const char* s) {
    dl->AddText(ImVec2(row.x + x, row.y + (kRowH - ImGui::GetFontSize()) * 0.5f), col, s);
}

void right_text(ImDrawList* dl, const ImVec2& row, float right_x, ImU32 col, const char* s) {
    const ImVec2 ts = ImGui::CalcTextSize(s);
    dl->AddText(ImVec2(right_x - ts.x, row.y + (kRowH - ts.y) * 0.5f), col, s);
}

void caret(ImDrawList* dl, ImVec2 c, ImU32 col) {
    dl->AddLine({ c.x - 4.f, c.y - 2.f }, { c.x, c.y + 2.f }, col, 1.4f);
    dl->AddLine({ c.x, c.y + 2.f }, { c.x + 4.f, c.y - 2.f }, col, 1.4f);
}

// Thirty-pixel glyphs drawn from primitives. No icon font, no atlas cost.
void draw_icon(ImDrawList* dl, int icon, ImVec2 c, ImU32 col) {
    const float s = 13.f;

    switch (icon) {
        case 0: {  // crosshair
            dl->AddCircle(c, s * 0.44f, col, 16, 1.3f);
            dl->AddCircleFilled(c, 1.2f, col);
            dl->AddLine({ c.x - s * 0.62f, c.y }, { c.x - s * 0.30f, c.y }, col, 1.3f);
            dl->AddLine({ c.x + s * 0.30f, c.y }, { c.x + s * 0.62f, c.y }, col, 1.3f);
            dl->AddLine({ c.x, c.y - s * 0.62f }, { c.x, c.y - s * 0.30f }, col, 1.3f);
            dl->AddLine({ c.x, c.y + s * 0.30f }, { c.x, c.y + s * 0.62f }, col, 1.3f);
            break;
        }
        case 1: {  // eye
            // Both beziers share the two corner points; the path has to be seeded
            // with the left corner or the first curve reads an empty path buffer.
            dl->PathClear();
            dl->PathLineTo({ c.x - s * 0.62f, c.y });
            dl->PathBezierQuadraticCurveTo({ c.x, c.y - s * 0.62f },
                                           { c.x + s * 0.62f, c.y }, 14);
            dl->PathBezierQuadraticCurveTo({ c.x, c.y + s * 0.62f },
                                           { c.x - s * 0.62f, c.y }, 14);
            dl->PathStroke(col, ImDrawFlags_Closed, 1.3f);
            dl->AddCircleFilled(c, s * 0.22f, col);
            break;
        }
        case 2: {  // movement chevrons
            for (int i = 0; i < 2; ++i) {
                const float y = c.y - 3.f + static_cast<float>(i) * 7.f;
                dl->AddLine({ c.x - s * 0.42f, y + 3.f }, { c.x, y - 2.f }, col, 1.5f);
                dl->AddLine({ c.x, y - 2.f }, { c.x + s * 0.42f, y + 3.f }, col, 1.5f);
            }
            break;
        }
        case 3: {  // spray can
            dl->AddRect({ c.x - s * 0.34f, c.y - s * 0.30f },
                        { c.x + s * 0.22f, c.y + s * 0.55f }, col, 2.f, 0, 1.3f);
            dl->AddRectFilled({ c.x - s * 0.20f, c.y - s * 0.52f },
                              { c.x + s * 0.08f, c.y - s * 0.32f }, col, 1.f);
            dl->AddCircleFilled({ c.x + s * 0.46f, c.y - s * 0.34f }, 1.3f, col);
            dl->AddCircleFilled({ c.x + s * 0.60f, c.y - s * 0.10f }, 1.3f, col);
            break;
        }
        case 4: {  // keyboard
            dl->AddRect({ c.x - s * 0.62f, c.y - s * 0.36f },
                        { c.x + s * 0.62f, c.y + s * 0.38f }, col, 3.f, 0, 1.3f);
            for (int i = 0; i < 3; ++i)
                dl->AddCircleFilled({ c.x - s * 0.30f + static_cast<float>(i) * s * 0.30f,
                                      c.y - s * 0.05f }, 1.2f, col);
            dl->AddLine({ c.x - s * 0.30f, c.y + s * 0.20f },
                        { c.x + s * 0.30f, c.y + s * 0.20f }, col, 1.3f);
            break;
        }
        case 5: {  // code
            dl->AddLine({ c.x - s * 0.18f, c.y - s * 0.44f },
                        { c.x - s * 0.58f, c.y }, col, 1.4f);
            dl->AddLine({ c.x - s * 0.58f, c.y },
                        { c.x - s * 0.18f, c.y + s * 0.44f }, col, 1.4f);
            dl->AddLine({ c.x + s * 0.18f, c.y - s * 0.44f },
                        { c.x + s * 0.58f, c.y }, col, 1.4f);
            dl->AddLine({ c.x + s * 0.58f, c.y },
                        { c.x + s * 0.18f, c.y + s * 0.44f }, col, 1.4f);
            break;
        }
        case 6: {  // sliders
            const float xs[3]{ -0.36f, 0.10f, -0.10f };
            for (int i = 0; i < 3; ++i) {
                const float y = c.y - s * 0.40f + static_cast<float>(i) * s * 0.40f;
                dl->AddLine({ c.x - s * 0.58f, y }, { c.x + s * 0.58f, y }, col, 1.3f);
                dl->AddCircleFilled({ c.x + s * xs[i], y }, 2.0f, col);
            }
            break;
        }
        case 7: {  // save / disk
            dl->AddRect({ c.x - s * 0.50f, c.y - s * 0.50f },
                        { c.x + s * 0.50f, c.y + s * 0.50f }, col, 2.f, 0, 1.3f);
            dl->AddRectFilled({ c.x - s * 0.24f, c.y - s * 0.50f },
                              { c.x + s * 0.24f, c.y - s * 0.12f }, col, 1.f);
            break;
        }
        default: break;
    }
}

} // namespace

// ---------------------------------------------------------------- colour math

ImU32 with_alpha(ImU32 c, float a) {
    a = std::clamp(a, 0.f, 1.f);
    const ImU32 alpha = static_cast<ImU32>(a * 255.f + 0.5f);
    return (c & 0x00FFFFFFu) | (alpha << IM_COL32_A_SHIFT);
}

ImU32 lerp_col(ImU32 a, ImU32 b, float t) {
    t = std::clamp(t, 0.f, 1.f);
    const float ar = static_cast<float>((a >> IM_COL32_R_SHIFT) & 0xFF);
    const float ag = static_cast<float>((a >> IM_COL32_G_SHIFT) & 0xFF);
    const float ab = static_cast<float>((a >> IM_COL32_B_SHIFT) & 0xFF);
    const float aa = static_cast<float>((a >> IM_COL32_A_SHIFT) & 0xFF);

    const float br = static_cast<float>((b >> IM_COL32_R_SHIFT) & 0xFF);
    const float bg = static_cast<float>((b >> IM_COL32_G_SHIFT) & 0xFF);
    const float bb = static_cast<float>((b >> IM_COL32_B_SHIFT) & 0xFF);
    const float ba = static_cast<float>((b >> IM_COL32_A_SHIFT) & 0xFF);

    return IM_COL32(
        static_cast<int>(ar + (br - ar) * t),
        static_cast<int>(ag + (bg - ag) * t),
        static_cast<int>(ab + (bb - ab) * t),
        static_cast<int>(aa + (ba - aa) * t));
}

// ---------------------------------------------------------------- fonts/style

void load_fonts() {
    ImGuiIO& io = ImGui::GetIO();

    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const std::filesystem::path dir  = std::filesystem::path(exe).parent_path();
    const std::filesystem::path file = dir / "res" / "ui.ttf";

    if (std::filesystem::exists(file)) {
        ImFontConfig cfg;
        cfg.OversampleH = 2;
        cfg.OversampleV = 2;
        cfg.PixelSnapH  = true;

        const std::string path = file.string();
        font_body  = io.Fonts->AddFontFromFileTTF(path.c_str(), 15.0f, &cfg);
        font_small = io.Fonts->AddFontFromFileTTF(path.c_str(), 12.5f, &cfg);
        font_big   = io.Fonts->AddFontFromFileTTF(path.c_str(), 21.0f, &cfg);
    }

    if (!font_body)  font_body  = io.Fonts->AddFontDefault();
    if (!font_small) font_small = font_body;
    if (!font_big)   font_big   = font_body;

    io.FontDefault = font_body;
}

void apply_style() {
    ImGuiStyle& s = ImGui::GetStyle();

    s.WindowPadding     = ImVec2(12.f, 12.f);
    s.FramePadding      = ImVec2(10.f, 6.f);
    s.ItemSpacing       = ImVec2(8.f, 5.f);
    s.ItemInnerSpacing  = ImVec2(6.f, 5.f);
    s.CellPadding       = ImVec2(6.f, 3.f);
    s.ScrollbarSize     = 7.f;
    s.GrabMinSize       = 10.f;

    s.WindowRounding    = 14.f;
    s.ChildRounding     = 10.f;
    s.FrameRounding     = 7.f;
    s.PopupRounding     = 9.f;
    s.ScrollbarRounding = 6.f;
    s.GrabRounding      = 6.f;
    s.TabRounding       = 6.f;

    s.WindowBorderSize  = 0.f;
    s.ChildBorderSize   = 0.f;
    s.FrameBorderSize   = 0.f;
    s.PopupBorderSize   = 1.f;

    ImVec4* c = s.Colors;
    c[ImGuiCol_Text]                 = ImColor(c_text);
    c[ImGuiCol_TextDisabled]         = ImColor(c_dim);
    c[ImGuiCol_WindowBg]             = ImColor(c_bg);
    c[ImGuiCol_ChildBg]              = ImVec4(0.f, 0.f, 0.f, 0.f);
    c[ImGuiCol_PopupBg]              = ImColor(IM_COL32(19, 23, 31, 252));
    c[ImGuiCol_Border]               = ImColor(c_stroke);
    c[ImGuiCol_BorderShadow]         = ImVec4(0.f, 0.f, 0.f, 0.f);

    c[ImGuiCol_FrameBg]              = ImColor(c_card);
    c[ImGuiCol_FrameBgHovered]       = ImColor(c_card_hi);
    c[ImGuiCol_FrameBgActive]        = ImColor(c_card_hi);

    c[ImGuiCol_TitleBg]              = ImColor(c_panel);
    c[ImGuiCol_TitleBgActive]        = ImColor(c_panel);
    c[ImGuiCol_TitleBgCollapsed]     = ImColor(c_panel);
    c[ImGuiCol_MenuBarBg]            = ImColor(c_panel);

    c[ImGuiCol_ScrollbarBg]          = ImVec4(0.f, 0.f, 0.f, 0.f);
    c[ImGuiCol_ScrollbarGrab]        = ImColor(with_alpha(c_stroke, 1.f));
    c[ImGuiCol_ScrollbarGrabHovered] = ImColor(c_dim);
    c[ImGuiCol_ScrollbarGrabActive]  = ImColor(c_accent);
    c[ImGuiCol_CheckMark]            = ImColor(c_accent);
    c[ImGuiCol_SliderGrab]           = ImColor(c_accent);
    c[ImGuiCol_SliderGrabActive]     = ImColor(c_accent2);

    c[ImGuiCol_Button]               = ImColor(c_card);
    c[ImGuiCol_ButtonHovered]        = ImColor(c_card_hi);
    c[ImGuiCol_ButtonActive]         = ImColor(c_accent);

    c[ImGuiCol_Header]               = ImColor(with_alpha(c_accent, 0.18f));
    c[ImGuiCol_HeaderHovered]        = ImColor(with_alpha(c_accent, 0.26f));
    c[ImGuiCol_HeaderActive]         = ImColor(with_alpha(c_accent, 0.34f));

    c[ImGuiCol_Separator]            = ImColor(c_stroke);
    c[ImGuiCol_SeparatorHovered]     = ImColor(c_accent);
    c[ImGuiCol_SeparatorActive]      = ImColor(c_accent2);

    c[ImGuiCol_ResizeGrip]           = ImVec4(0.f, 0.f, 0.f, 0.f);
    c[ImGuiCol_ResizeGripHovered]    = ImColor(with_alpha(c_accent, 0.4f));
    c[ImGuiCol_ResizeGripActive]     = ImColor(c_accent);

    c[ImGuiCol_Tab]                  = ImColor(c_panel);
    c[ImGuiCol_TabHovered]           = ImColor(c_card_hi);
    c[ImGuiCol_TabSelected]          = ImColor(c_card);
    c[ImGuiCol_TabDimmed]            = ImColor(c_panel);
    c[ImGuiCol_TabDimmedSelected]    = ImColor(c_card);

    c[ImGuiCol_TextSelectedBg]       = ImColor(with_alpha(c_accent, 0.35f));
    c[ImGuiCol_NavHighlight]         = ImColor(c_accent);
    c[ImGuiCol_NavWindowingHighlight]= ImColor(c_accent);
    c[ImGuiCol_NavWindowingDimBg]    = ImColor(IM_COL32(0, 0, 0, 120));
    c[ImGuiCol_ModalWindowDimBg]     = ImColor(IM_COL32(0, 0, 0, 150));
}

// ---------------------------------------------------------------- animations

float anim(ImGuiID id, bool on, float speed) {
    ImGuiStorage* st = ImGui::GetStateStorage();
    float* v = st->GetFloatRef(id, on ? 1.f : 0.f);
    if (!v) return on ? 1.f : 0.f;

    const float target = on ? 1.f : 0.f;
    const float dt     = std::clamp(ImGui::GetIO().DeltaTime, 0.f, 0.1f);
    const float step   = 1.f - std::exp(-dt * speed);

    *v += (target - *v) * step;
    if (std::fabs(target - *v) < 0.002f) *v = target;
    return *v;
}

// ---------------------------------------------------------------- filtering

bool filter_matches(const char* title, const char* keys) {
    if (filter.empty()) return true;
    return icontains(title, filter.c_str()) || icontains(keys, filter.c_str());
}

void begin_page() {
    g_visible_sections = 0;
}

int sections_visible() {
    return g_visible_sections;
}

// -------------------------------------------------------------------- layout

void gap(float px) {
    ImGui::Dummy(ImVec2(1.f, px));
}

void rule() {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float  w = ImGui::GetContentRegionAvail().x;

    ImGui::Dummy(ImVec2(w, 9.f));
    ImGui::GetWindowDrawList()->AddLine(ImVec2(p.x, p.y + 4.f),
                                        ImVec2(p.x + w, p.y + 4.f), c_stroke, 1.f);
}

// ------------------------------------------------------------------ sections

bool section(const char* title, const char* keys) {
    if (!filter_matches(title, keys)) return false;
    ++g_visible_sections;

    ImGui::Dummy(ImVec2(1.f, 7.f));

    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float  w = ImGui::GetContentRegionAvail().x;

    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(ImVec2(p.x, p.y + 2.f), ImVec2(p.x + 3.f, p.y + 16.f), c_accent, 2.f);
    dl->AddText(ImVec2(p.x + 12.f, p.y), c_text, title);
    dl->AddLine(ImVec2(p.x + 12.f, p.y + 23.f), ImVec2(p.x + w, p.y + 23.f),
                with_alpha(c_stroke, 0.85f), 1.f);

    ImGui::Dummy(ImVec2(w, 27.f));
    ImGui::Spacing();

    return true;
}

void hint(const char* text) {
    if (!text) return;

    ImGui::PushFont(font_small);
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(with_alpha(c_dim, 0.95f)));
    ImGui::Indent(12.f);

    // Wrap position is a window-local x, not a width: cursor after the indent
    // plus the remaining room is the only form that holds inside table cells.
    const float wrap = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - 10.f;
    ImGui::PushTextWrapPos(wrap);
    ImGui::TextWrapped("%s", text);
    ImGui::PopTextWrapPos();

    ImGui::Unindent(12.f);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

void tag(const char* text, ImU32 col) {
    if (!text) return;

    ImGui::PushFont(font_small);

    const ImVec2 ts = ImGui::CalcTextSize(text);
    const ImVec2 p  = ImGui::GetCursorScreenPos();
    const float  h  = 19.f;
    const float  w  = ts.x + 16.f;

    ImGui::Dummy(ImVec2(w, h));

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), with_alpha(col, 0.15f), h * 0.5f);
    dl->AddText(ImVec2(p.x + 8.f, p.y + (h - ts.y) * 0.5f), col, text);

    ImGui::PopFont();
}

// ------------------------------------------------------------------- widgets

bool toggle(const char* label, bool* v, const char* bind_id, const char* tip) {
    if (!v) return false;

    ImGui::PushID(v);
    ImGui::PushID(label);

    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float  w = ImGui::GetContentRegionAvail().x;

    ImGui::InvisibleButton("##row", ImVec2(w, kRowH));
    const bool hovered = ImGui::IsItemHovered();
    const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);

    const float t = anim(ImGui::GetID("##knob"), *v);

    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + kRowH),
                      hovered ? with_alpha(c_card_hi, 0.92f) : with_alpha(c_card, 0.42f), 6.f);

    if (t > 0.02f) {
        dl->AddRectFilled(ImVec2(p.x, p.y + 7.f), ImVec2(p.x + 2.f, p.y + kRowH - 7.f),
                          with_alpha(c_accent, 0.85f * t), 2.f);
    }

    dl->AddText(ImVec2(p.x + 12.f, p.y + (kRowH - ImGui::GetFontSize()) * 0.5f),
                *v ? c_text : lerp_col(c_dim, c_text, 0.55f), label);

    const float sx = p.x + w - kSwitchW - 12.f;

    if (bind_id) {
        char buf[40]{};

        if (binds::capturing(bind_id)) {
            right_text(dl, p, sx - 14.f, c_accent, "press a key");
        } else {
            const int k = binds::key_of(bind_id);
            std::snprintf(buf, sizeof(buf), "%s", k ? binds::key_name(k) : "-");
            right_text(dl, p, sx - 14.f, k ? with_alpha(c_dim, 0.95f) : with_alpha(c_dim, 0.35f), buf);
        }

        if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
            binds::toggle_capture(bind_id);
    }

    const float sy = p.y + (kRowH - kSwitchH) * 0.5f;

    dl->AddRectFilled(ImVec2(sx, sy), ImVec2(sx + kSwitchW, sy + kSwitchH),
                      lerp_col(c_track, c_accent, t), kSwitchH * 0.5f);

    if (t > 0.01f) {
        dl->AddRectFilled(ImVec2(sx, sy), ImVec2(sx + kSwitchW, sy + kSwitchH),
                          with_alpha(c_accent2, 0.22f * t), kSwitchH * 0.5f);
    }

    const float kx = sx + kSwitchH * 0.5f + (kSwitchW - kSwitchH) * t;
    dl->AddCircleFilled(ImVec2(kx, sy + kSwitchH * 0.5f), kSwitchH * 0.5f - 2.5f,
                        IM_COL32(255, 255, 255, 235));

    if (hovered && tip) ImGui::SetTooltip("%s", tip);
    if (clicked) *v = !*v;

    ImGui::PopID();
    ImGui::PopID();
    return clicked;
}

bool slider_float(const char* label, float* v, float lo, float hi,
                  const char* fmt, const char* tip) {
    if (!v || hi <= lo) return false;

    ImGui::PushID(v);
    ImGui::PushID(label);

    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float  w = ImGui::GetContentRegionAvail().x;

    ImGui::InvisibleButton("##slider", ImVec2(w, kSliderH));
    const bool hovered = ImGui::IsItemHovered();
    const bool active  = ImGui::IsItemActive();

    bool changed = false;

    const float x0 = p.x + 12.f;
    const float x1 = p.x + w - 12.f;

    if (active && x1 > x0) {
        const float mx = ImGui::GetIO().MousePos.x;
        const float t  = std::clamp((mx - x0) / (x1 - x0), 0.f, 1.f);
        const float nv = lo + (hi - lo) * t;
        if (nv != *v) { *v = nv; changed = true; }
    }

    const float t = std::clamp((*v - lo) / (hi - lo), 0.f, 1.f);

    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + kSliderH),
                      hovered ? with_alpha(c_card_hi, 0.92f) : with_alpha(c_card, 0.42f), 6.f);

    char buf[40]{};
    std::snprintf(buf, sizeof(buf), fmt, static_cast<double>(*v));

    dl->AddText(ImVec2(p.x + 12.f, p.y + 5.f), c_text, label);

    const ImVec2 vs = ImGui::CalcTextSize(buf);
    dl->AddText(ImVec2(p.x + w - 12.f - vs.x, p.y + 5.f),
                active ? c_accent : c_dim, buf);

    const float ty = p.y + 29.f;

    dl->AddRectFilled(ImVec2(x0, ty), ImVec2(x1, ty + 4.f), c_track, 2.f);

    if (t > 0.001f) {
        const float fx = x0 + (x1 - x0) * t;
        dl->AddRectFilledMultiColor(ImVec2(x0, ty), ImVec2(fx, ty + 4.f),
                                    c_accent, c_accent2, c_accent2, c_accent);
        dl->AddCircleFilled(ImVec2(fx, ty + 2.f), hovered || active ? 5.5f : 4.5f,
                            IM_COL32(245, 247, 252, 245));
    }

    if (hovered && tip) ImGui::SetTooltip("%s", tip);

    ImGui::PopID();
    ImGui::PopID();
    return changed;
}

bool slider_int(const char* label, int* v, int lo, int hi, const char* tip) {
    if (!v || hi <= lo) return false;

    float f = static_cast<float>(*v);
    const bool changed = slider_float(label, &f, static_cast<float>(lo),
                                      static_cast<float>(hi), "%.0f", tip);
    if (changed) *v = static_cast<int>(std::lround(f));
    return changed;
}

bool combo(const char* label, int* v, const char* const* items, int n,
           const char* tip) {
    if (!v || !items || n <= 0) return false;

    ImGui::PushID(v);
    ImGui::PushID(label);

    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float  w = ImGui::GetContentRegionAvail().x;

    ImGui::InvisibleButton("##combo", ImVec2(w, kRowH));
    const bool hovered = ImGui::IsItemHovered();
    const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);

    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + kRowH),
                      hovered ? c_card_hi : with_alpha(c_card, 0.42f), 6.f);

    dl->AddText(ImVec2(p.x + 12.f, p.y + (kRowH - ImGui::GetFontSize()) * 0.5f),
                c_text, label);

    const int idx = std::clamp(*v, 0, n - 1);
    right_text(dl, p, p.x + w - 30.f, c_dim, items[idx]);
    caret(dl, ImVec2(p.x + w - 16.f, p.y + kRowH * 0.5f), c_dim);

    if (clicked) ImGui::OpenPopup("##items");

    bool changed = false;

    if (ImGui::BeginPopup("##items")) {
        for (int i = 0; i < n; ++i) {
            const bool sel = (i == *v);
            if (ImGui::Selectable(items[i], sel)) {
                *v = i;
                changed = true;
                ImGui::CloseCurrentPopup();
            }
            if (sel) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndPopup();
    }

    if (hovered && tip) ImGui::SetTooltip("%s", tip);

    ImGui::PopID();
    ImGui::PopID();
    return changed;
}

bool segmented(const char* const* items, int n, int* v) {
    if (!items || n <= 0 || !v) return false;

    ImGui::PushID(v);

    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float  w = ImGui::GetContentRegionAvail().x;
    constexpr float h = 32.f;

    ImGui::InvisibleButton("##seg", ImVec2(w, h));
    const bool hovered = ImGui::IsItemHovered();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), with_alpha(c_panel, 0.95f), 8.f);

    const float seg_w = (w - 8.f) / static_cast<float>(n);
    bool changed = false;

    for (int i = 0; i < n; ++i) {
        const float x0 = p.x + 4.f + seg_w * static_cast<float>(i);
        const ImVec2 sp(x0, p.y + 4.f);
        const ImVec2 se(x0 + seg_w, p.y + h - 4.f);

        const float t = anim(ImGui::GetID(items[i]), i == *v);

        if (t > 0.01f) {
            dl->AddRectFilled(sp, se, lerp_col(with_alpha(c_card, 0.f), c_card, t), 6.f);
            if (i == *v) {
                dl->AddRectFilledMultiColor(
                    ImVec2(sp.x, se.y - 2.f), ImVec2(se.x, se.y),
                    with_alpha(c_accent, 0.f), with_alpha(c_accent2, 0.f),
                    c_accent2, c_accent);
            }
        } else if (hovered && ImGui::IsMouseHoveringRect(sp, se)) {
            dl->AddRectFilled(sp, se, with_alpha(c_card, 0.5f), 6.f);
        }

        const ImVec2 ts = ImGui::CalcTextSize(items[i]);
        const ImU32  col = i == *v ? c_text : c_dim;
        dl->AddText(ImVec2(sp.x + (seg_w - ts.x) * 0.5f,
                           sp.y + (se.y - sp.y - ts.y) * 0.5f), col, items[i]);

        if (hovered && ImGui::IsMouseHoveringRect(sp, se) &&
            ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            if (*v != i) { *v = i; changed = true; }
        }
    }

    ImGui::PopID();
    return changed;
}

bool color_row(const char* label, float col[4]) {
    if (!col) return false;

    ImGui::PushID(col);
    ImGui::PushID(label);

    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float  w = ImGui::GetContentRegionAvail().x;

    ImGui::InvisibleButton("##color", ImVec2(w, kRowH));
    const bool hovered = ImGui::IsItemHovered();
    const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);

    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + kRowH),
                      hovered ? with_alpha(c_card_hi, 0.92f) : with_alpha(c_card, 0.42f), 6.f);

    dl->AddText(ImVec2(p.x + 12.f, p.y + (kRowH - ImGui::GetFontSize()) * 0.5f),
                c_text, label);

    const ImVec2 s0(p.x + w - 48.f, p.y + 6.f);
    const ImVec2 s1(p.x + w - 12.f, p.y + kRowH - 6.f);

    dl->AddRectFilled(s0, s1, ImGui::ColorConvertFloat4ToU32(
        ImVec4(col[0], col[1], col[2], 1.f)), 4.f);
    dl->AddRect(s0, s1, hovered ? c_text : c_stroke, 4.f, 0, 1.f);

    if (col[3] < 0.999f) {
        const float a = std::clamp(col[3], 0.f, 1.f);
        dl->AddRectFilled(ImVec2(s0.x, s1.y - 2.f), ImVec2(s1.x, s1.y),
                          with_alpha(IM_COL32(255, 255, 255, 255), 0.85f), 1.f);
        dl->AddRectFilled(ImVec2(s0.x, s1.y - 2.f),
                          ImVec2(s0.x + (s1.x - s0.x) * a, s1.y), c_accent, 1.f);
    }

    if (clicked) ImGui::OpenPopup("##picker");

    bool changed = false;
    if (ImGui::BeginPopup("##picker")) {
        ImGui::SetNextItemWidth(232.f);
        changed = ImGui::ColorPicker4("##p", col,
                                      ImGuiColorEditFlags_AlphaBar |
                                      ImGuiColorEditFlags_AlphaPreviewHalf);
        ImGui::EndPopup();
    }

    ImGui::PopID();
    ImGui::PopID();
    return changed;
}

bool input_text(const char* label, char* buf, std::size_t size, const char* tip) {
    if (!buf || size == 0) return false;

    ImGui::PushID(static_cast<const void*>(buf));
    ImGui::PushID(label);

    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float  w = ImGui::GetContentRegionAvail().x;

    const float label_w = std::min(ImGui::CalcTextSize(label).x + 16.f, w * 0.40f);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddText(ImVec2(p.x + 12.f, p.y + (kRowH - ImGui::GetFontSize()) * 0.5f),
                c_text, label);

    ImGui::SetCursorScreenPos(ImVec2(p.x + label_w, p.y));
    ImGui::SetNextItemWidth(std::max(w - label_w, 40.f));
    const bool changed = ImGui::InputText("##in", buf, size);

    if (ImGui::IsItemHovered() && tip) ImGui::SetTooltip("%s", tip);

    ImGui::PopID();
    ImGui::PopID();
    return changed;
}

bool key_row(const char* label, int* key) {
    if (!key) return false;

    ImGui::PushID(key);

    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float  w = ImGui::GetContentRegionAvail().x;

    ImGui::InvisibleButton("##key", ImVec2(w, kRowH));
    const bool hovered = ImGui::IsItemHovered();

    bool changed = false;

    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        g_key_capture      = key;
        g_key_release_wait = true;
    }

    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        if (g_key_capture == key) g_key_capture = nullptr;
        if (*key != 0) { *key = 0; changed = true; }
    }

    if (g_key_capture == key) {
        if (g_key_release_wait) {
            if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) g_key_release_wait = false;
        } else if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            g_key_capture = nullptr;
        } else {
            for (int vk = 0x01; vk <= 0xFE; ++vk) {
                if (vk == VK_ESCAPE || vk == VK_RBUTTON) continue;
                if ((GetAsyncKeyState(vk) & 0x8000) == 0) continue;

                *key          = vk;
                changed       = true;
                g_key_capture = nullptr;
                break;
            }
        }
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + kRowH),
                      hovered ? with_alpha(c_card_hi, 0.92f) : with_alpha(c_card, 0.42f), 6.f);

    dl->AddText(ImVec2(p.x + 12.f, p.y + (kRowH - ImGui::GetFontSize()) * 0.5f),
                c_text, label);

    if (g_key_capture == key) {
        right_text(dl, p, p.x + w - 12.f, c_accent, "press a key");
    } else {
        right_text(dl, p, p.x + w - 12.f,
                   *key ? c_dim : with_alpha(c_dim, 0.35f),
                   *key ? binds::key_name(*key) : "-");
    }

    ImGui::PopID();
    return changed;
}

bool button(const char* label, const ImVec2& size, bool accent) {
    if (!label) return false;

    ImGui::PushID(label);

    const ImVec2 ts = ImGui::CalcTextSize(label);
    const ImVec2 sz(size.x > 0.f ? size.x : ts.x + 28.f,
                    size.y > 0.f ? size.y : 28.f);

    const ImVec2 p = ImGui::GetCursorScreenPos();

    ImGui::InvisibleButton("##btn", sz);
    const bool hovered = ImGui::IsItemHovered();
    const bool held    = ImGui::IsItemActive();
    const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);

    ImDrawList* dl = ImGui::GetWindowDrawList();

    ImU32 bg = accent ? c_accent : with_alpha(c_card, 0.85f);
    if (hovered) bg = accent ? c_accent2 : c_card_hi;
    if (held)    bg = accent ? c_accent2 : c_track;

    dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), bg, 6.f);

    const ImU32 fg = accent ? IM_COL32(255, 255, 255, 245) : c_text;
    dl->AddText(ImVec2(p.x + (sz.x - ts.x) * 0.5f, p.y + (sz.y - ts.y) * 0.5f), fg, label);

    ImGui::PopID();
    return clicked;
}

bool tab(const char* label, bool active, int icon) {
    if (!label) return false;

    ImGui::PushID(label);

    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float  w = ImGui::GetContentRegionAvail().x;

    ImGui::InvisibleButton("##tab", ImVec2(w, 34.f));
    const bool hovered = ImGui::IsItemHovered();
    const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);

    const float t = anim(ImGui::GetID("##state"), active);

    ImDrawList* dl = ImGui::GetWindowDrawList();

    if (t > 0.01f) {
        dl->AddRectFilled(p, ImVec2(p.x + w, p.y + 34.f),
                          lerp_col(with_alpha(c_card, 0.f), c_card, t), 7.f);
    } else if (hovered) {
        dl->AddRectFilled(p, ImVec2(p.x + w, p.y + 34.f),
                          with_alpha(c_card, 0.55f), 7.f);
    }

    if (t > 0.01f) {
        dl->AddRectFilled(ImVec2(p.x, p.y + 9.f), ImVec2(p.x + 3.f, p.y + 25.f),
                          lerp_col(with_alpha(c_accent, 0.f), c_accent, t), 2.f);
    }

    const ImU32 col = t > 0.5f ? c_text : (hovered ? lerp_col(c_dim, c_text, 0.6f) : c_dim);

    float tx = p.x + 16.f;
    if (icon >= 0) {
        draw_icon(dl, icon, ImVec2(p.x + 26.f, p.y + 17.f),
                  t > 0.5f ? c_accent : col);
        tx = p.x + 44.f;
    }

    dl->AddText(ImVec2(tx, p.y + (34.f - ImGui::GetFontSize()) * 0.5f), col, label);

    ImGui::PopID();
    return clicked;
}

bool bind_row(const char* label, const char* bind_id) {
    if (!bind_id) return false;

    ImGui::PushID(bind_id);

    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float  w = ImGui::GetContentRegionAvail().x;

    ImGui::InvisibleButton("##bind", ImVec2(w, kRowH));
    const bool hovered = ImGui::IsItemHovered();

    bool changed = false;

    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        binds::clear(bind_id);
        changed = true;
    } else if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        binds::toggle_capture(bind_id);
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + kRowH),
                      hovered ? with_alpha(c_card_hi, 0.92f) : with_alpha(c_card, 0.42f), 6.f);

    dl->AddText(ImVec2(p.x + 12.f, p.y + (kRowH - ImGui::GetFontSize()) * 0.5f),
                c_text, label);

    const bool cap = binds::capturing(bind_id);
    const int  k   = binds::key_of(bind_id);

    const char* text = cap ? "press a key" : (k ? binds::key_name(k) : "-");

    ImGui::PushFont(font_small);
    const ImVec2 ts = ImGui::CalcTextSize(text);
    ImGui::PopFont();

    const float pw = std::max(ts.x + 20.f, 44.f);
    const ImVec2 q0(p.x + w - pw - 10.f, p.y + 5.f);
    const ImVec2 q1(p.x + w - 10.f, p.y + kRowH - 5.f);

    const ImU32 pc = cap ? c_accent : (k ? c_text : c_dim);

    dl->AddRectFilled(q0, q1, with_alpha(cap ? c_accent : c_card_hi, cap ? 0.22f : 0.75f),
                      (q1.y - q0.y) * 0.5f);

    ImGui::PushFont(font_small);
    const ImVec2 tsz = ImGui::CalcTextSize(text);
    dl->AddText(ImVec2(q0.x + (pw - tsz.x) * 0.5f, q0.y + (q1.y - q0.y - tsz.y) * 0.5f),
                pc, text);
    ImGui::PopFont();

    ImGui::PopID();
    return changed;
}

bool search_box(char* buf, std::size_t size, float width, const char* hint) {
    if (!buf || size == 0) return false;

    ImGui::PushID("##search");

    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float  w = width > 0.f ? width : ImGui::GetContentRegionAvail().x;

    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(30.f, 7.f));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImGui::ColorConvertU32ToFloat4(c_card));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImGui::ColorConvertU32ToFloat4(c_card_hi));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImGui::ColorConvertU32ToFloat4(c_card_hi));

    ImGui::SetNextItemWidth(w);
    const bool changed = ImGui::InputTextWithHint("##q", hint && *hint ? hint : "Search",
                                                 buf, size);

    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddCircle(ImVec2(p.x + 15.f, p.y + 14.5f), 4.2f, c_dim, 12, 1.4f);
    dl->AddLine(ImVec2(p.x + 18.2f, p.y + 17.7f), ImVec2(p.x + 21.5f, p.y + 21.f),
                c_dim, 1.6f);

    ImGui::PopID();
    return changed;
}

void cancel_capture() {
    g_key_capture      = nullptr;
    g_key_release_wait = false;
}

void status_row(const char* label, const char* value, ImU32 value_col) {
    if (!label || !value) return;

    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float  w = ImGui::GetContentRegionAvail().x;

    ImGui::Dummy(ImVec2(w, 19.f));

    ImDrawList* dl = ImGui::GetWindowDrawList();

    ImGui::PushFont(font_small);

    const float y = p.y + (19.f - ImGui::GetFontSize()) * 0.5f;

    dl->AddText(ImVec2(p.x, y), c_dim, label);

    const ImVec2 ts = ImGui::CalcTextSize(value);
    dl->AddText(ImVec2(p.x + w - ts.x, y), value_col, value);

    ImGui::PopFont();
}

} // namespace ui
