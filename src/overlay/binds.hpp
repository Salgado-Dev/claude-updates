// src/overlay/binds.hpp
// Key bindings for the feature toggles.
//
// Every activatable switch carries a slot beside it. Right-clicking the row
// starts a capture — the slot goes to `...` and the next key pressed becomes the
// bind. From then on a press of that key toggles the feature, menu open or
// closed.
//
// The registry is the single source of truth: the menu draws from it, the config
// saves from it, and the poll reads it. Nothing is registered by the drawing
// code, so a bind keeps working on a frame where the menu is not drawn.
#pragma once

namespace binds {

// Declare every bindable toggle and wire its pointer. Idempotent.
void init();

// Rising-edge toggle for every bound key. Capture lives here too, so a key being
// assigned never also flips the feature it is being assigned to.
void poll();

// Persistence surface.
int         count();
const char* id_at(int index);
int         key_at(int index);
void        set_key(const char* id, int key);

// Widget surface, used by ui::toggle and the keys page.
int  key_of(const char* id);        // 0 when unbound or unknown
bool capturing(const char* id);
bool any_capturing();               // a capture is open somewhere
void toggle_capture(const char* id);
void cancel_captures();             // drop every pending capture
void clear(const char* id);         // remove the bind

// "F1", "MB4", "ALT". Falls back to the hex code for keys without a name.
const char* key_name(int vk);

} // namespace binds
