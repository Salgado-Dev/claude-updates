// src/overlay/ui.hpp
// The menu's visual language: one palette, one type scale, one set of widgets.
//
// Everything the menu draws comes from here, so a change of accent or spacing is
// a change in one file. Widgets paint with the window draw list instead of
// ImGui's stock frames: a switch and a track read faster than a checkbox and a
// grab bar, and they cost the same number of API calls.
//
// The palette is deliberately narrow: obsidian surfaces, one iris accent and one
// violet second, three state colours. Anything that needs a fourth accent is a
// layout problem, not a colour problem.
#pragma once

#include <cstddef>
#include <string>

#include <imgui.h>

namespace ui {

// ---------------------------------------------------------------- dimensions
inline constexpr float kHeaderH  = 82.f;   // breadcrumb, title, search
inline constexpr float kFooterH  = 34.f;   // status strip
inline constexpr float kSideW    = 212.f;  // logo, nav, quick card
inline constexpr float kRowH     = 32.f;   // switch, combo, key row
inline constexpr float kSliderH  = 48.f;   // label line + value + track
inline constexpr float kPad      = 16.f;
inline constexpr float kRadius   = 8.f;    // control rounding
inline constexpr float kCard     = 10.f;   // panel rounding
inline constexpr float kSwitchW  = 36.f;
inline constexpr float kSwitchH  = 19.f;

// ------------------------------------------------------------------- palette
// MemeSense-style: dark neutral surfaces + red accent.
inline constexpr ImU32 c_bg      = IM_COL32( 12,  12,  12, 255);
inline constexpr ImU32 c_bg2     = IM_COL32( 16,  16,  16, 255);
inline constexpr ImU32 c_panel   = IM_COL32( 20,  20,  20, 255);
inline constexpr ImU32 c_card    = IM_COL32( 26,  26,  26, 255);
inline constexpr ImU32 c_card_hi = IM_COL32( 34,  34,  34, 255);
inline constexpr ImU32 c_track   = IM_COL32( 40,  40,  40, 255);
inline constexpr ImU32 c_stroke  = IM_COL32( 45,  45,  45, 255);
inline constexpr ImU32 c_stroke2 = IM_COL32( 62,  62,  62, 255);
inline constexpr ImU32 c_text    = IM_COL32(240, 240, 240, 255);
inline constexpr ImU32 c_text2   = IM_COL32(200, 200, 200, 255);
inline constexpr ImU32 c_dim     = IM_COL32(140, 140, 140, 255);
inline constexpr ImU32 c_faint   = IM_COL32( 95,  95,  95, 255);
inline constexpr ImU32 c_accent  = IM_COL32(210,  72,  72, 255);  // MemeSense red
inline constexpr ImU32 c_accent2 = IM_COL32(170,  48,  48, 255);
inline constexpr ImU32 c_good    = IM_COL32( 90, 200, 120, 255);
inline constexpr ImU32 c_warn    = IM_COL32(240, 190,  80, 255);
inline constexpr ImU32 c_bad     = IM_COL32(230,  80,  80, 255);

ImU32 with_alpha(ImU32 c, float a);
ImU32 lerp_col(ImU32 a, ImU32 b, float t);

// ---------------------------------------------------------------- fonts/style
extern ImFont* font_micro;   // 10.5, uppercase captions and chips
extern ImFont* font_small;   // 12.5, secondary lines
extern ImFont* font_body;    // 15,   rows
extern ImFont* font_med;     // 18,   page titles and headline values
extern ImFont* font_big;     // 24,   only the wordmark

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
// A section header: index, caption, hairline. Returns false when the search
// filter excludes it, and the caller skips the widgets that belong to it.
bool section(const char* title, const char* keys = nullptr);

void hint(const char* text);
void tag(const char* text, ImU32 col);

// Primitive glyphs, no icon font. Returns nothing; `scale` 1 is a 26px box.
void icon(int id, ImVec2 center, ImU32 col, float scale = 1.f);

// A 54px metric tile. Caller lays them out with SameLine(0, 8).
void stat_card(const char* label, const char* value, float w, ImU32 col = c_text);

bool toggle(const char* label, bool* v, const char* bind_id = nullptr,
            const char* tip = nullptr);

bool slider_float(const char* label, float* v, float lo, float hi,
                  const char* fmt = "%.2f", const char* tip = nullptr);

bool slider_int(const char* label, int* v, int lo, int hi,
                const char* tip = nullptr);

bool combo(const char* label, int* v, const char* const* items, int n,
           const char* tip = nullptr);

bool segmented(const char* const* items, int n, int* v, float width = 0.f);

bool color_row(const char* label, float col[4]);

bool input_text(const char* label, char* buf, std::size_t size,
                const char* tip = nullptr);

// Hold-key row: click, then press the key. Right click clears. This is for keys
// the feature reads every frame, not a toggle bind.
bool key_row(const char* label, int* key);

bool button(const char* label, const ImVec2& size = ImVec2(0, 0),
            bool accent = false);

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

// Label on the left, value on the right, both on the small font.
void status_row(const char* label, const char* value, ImU32 value_col = c_text);

// ---------------------------------------------------------------- donkey mode
// "sou jumentinho": every option label is painted as a bare "?" and the
// explanation moves into the hover tooltip, in Portuguese. Ids, bindings and the
// search index keep the English label, so flipping the mode on never changes
// what a row does - only what it says.
extern bool g_donkey;

// What a widget should paint: "?" with the mode on, the label otherwise.
const char* shown(const char* label);

// What a widget should put in its tooltip: the Portuguese explanation of `label`
// with the mode on, the caller's own tip otherwise.
const char* explain(const char* label, const char* tip);

} // namespace ui
