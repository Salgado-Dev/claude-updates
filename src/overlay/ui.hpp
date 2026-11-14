// src/overlay/ui.hpp
// The menu's visual language: one palette, one set of sizes, one set of widgets.
//
// Everything the menu draws comes from here, so a change of accent or spacing is
// a change in one file. The widgets are drawn with the window draw list instead
// of ImGui's stock frames — a toggle switch and a slider track read faster than a
// checkbox and a grab bar, and they cost the same number of API calls.
#pragma once

#include <cstddef>
#include <string>

#include <imgui.h>

namespace ui {

// ---------------------------------------------------------------- dimensions
inline constexpr float kHeaderH  = 62.f;
inline constexpr float kFooterH  = 28.f;
inline constexpr float kSideW    = 184.f;
inline constexpr float kRowH     = 28.f;
inline constexpr float kSliderH  = 38.f;
inline constexpr float kSectionH = 30.f;
inline constexpr float kPad      = 13.f;
inline constexpr float kRound    = 8.f;
inline constexpr float kSwitchW  = 33.f;
inline constexpr float kSwitchH  = 17.f;

// ------------------------------------------------------------------- palette
inline constexpr ImU32 c_bg      = IM_COL32( 10,  12,  17, 255);
inline constexpr ImU32 c_panel   = IM_COL32( 15,  18,  25, 255);
inline constexpr ImU32 c_card    = IM_COL32( 22,  26,  36, 255);
inline constexpr ImU32 c_card_hi = IM_COL32( 31,  37,  50, 255);
inline constexpr ImU32 c_track   = IM_COL32( 34,  40,  53, 255);
inline constexpr ImU32 c_stroke  = IM_COL32( 37,  44,  58, 255);
inline constexpr ImU32 c_text    = IM_COL32(232, 235, 242, 255);
inline constexpr ImU32 c_dim     = IM_COL32(125, 134, 156, 255);
inline constexpr ImU32 c_accent  = IM_COL32( 91, 140, 255, 255);
inline constexpr ImU32 c_accent2 = IM_COL32(168, 138, 252, 255);
inline constexpr ImU32 c_good    = IM_COL32( 74, 222, 128, 255);
inline constexpr ImU32 c_warn    = IM_COL32(250, 191,  71, 255);
inline constexpr ImU32 c_bad     = IM_COL32(248, 113, 113, 255);

ImU32 with_alpha(ImU32 c, float a);
ImU32 lerp_col(ImU32 a, ImU32 b, float t);

// ---------------------------------------------------------------- fonts/style
extern ImFont* font_body;
extern ImFont* font_small;
extern ImFont* font_big;

void load_fonts();
void apply_style();

// ---------------------------------------------------------------- animations
// Per-id eased 0..1 value, stored in ImGui's own state storage so there is no
// global map to leak and nothing to reset between sessions.
float anim(ImGuiID id, bool on, float speed = 15.f);

// ------------------------------------------------------------------ filtering
extern std::string filter;
bool filter_matches(const char* title, const char* keys);
void begin_page();

// -------------------------------------------------------------------- layout
void gap(float px = 6.f);
void rule();

// -------------------------------------------------------------------- widgets
// A section header: accent bar, title, rule. Returns false when the search
// filter excludes it, and the caller skips the widgets that belong to it.
bool section(const char* title, const char* keys = nullptr);

void hint(const char* text);
void tag(const char* text, ImU32 col);

bool toggle(const char* label, bool* v, const char* bind_id = nullptr,
            const char* tip = nullptr);

bool slider_float(const char* label, float* v, float lo, float hi,
                  const char* fmt = "%.2f", const char* tip = nullptr);

bool slider_int(const char* label, int* v, int lo, int hi,
                const char* tip = nullptr);

bool combo(const char* label, int* v, const char* const* items, int n,
           const char* tip = nullptr);

bool segmented(const char* const* items, int n, int* v);

bool color_row(const char* label, float col[4]);

bool input_text(const char* label, char* buf, std::size_t size,
                const char* tip = nullptr);

// Hold-key row: click, then press the key. Right click clears. This is for keys
// the feature reads every frame, not a toggle bind.
bool key_row(const char* label, int* key);

bool button(const char* label, const ImVec2& size = ImVec2(0, 0),
            bool accent = false);

// Sidebar entry. `icon` < 0 draws no glyph.
bool tab(const char* label, bool active, int icon = -1);

// A row for the keys page: label, bind slot, right-click to clear, left-click
// to start a capture.
bool bind_row(const char* label, const char* bind_id);

// Number of section headers that survived the search filter this page.
int sections_visible();

// Search pill. `width` <= 0 fills the available region.
bool search_box(char* buf, std::size_t size, float width = 0.f,
                const char* hint = "Search settings");

// Drop any half-finished key capture. Called when the menu closes so a capture
// cannot survive into the game.
void cancel_capture();

// Small horizontal rule with optional caption on the right.
void status_row(const char* label, const char* value, ImU32 value_col = c_text);

} // namespace ui
