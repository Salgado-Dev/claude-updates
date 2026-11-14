// src/overlay/assets.hpp
// Image loading for the menu: WIC decode -> D3D11 texture, cached per path.
//
// The skin page wants weapon and paint-kit thumbnails, and the executable has no
// idea which ones exist. A missing file is not an error here: texture() returns
// null and the page draws its own vector stand-in, so the UI is complete with an
// empty res/ folder and gets photographic the moment the folder is populated.
#pragma once

#include <d3d11.h>

#include <imgui.h>

namespace assets {

// Called once, right after the overlay creates its device.
void init(ID3D11Device* device);
void shutdown();

// Called once per frame, before anything asks for a texture. Resets the decode
// budget and drops the cache when it has grown past its ceiling — 2000 thumbs at
// 160px is ~65 MB, so the ceiling is what keeps a long browsing session flat.
void begin_frame();

// Path relative to the executable directory, e.g. "res/weapons/7.png".
// Decoded and uploaded on first use, then cached — including failures, so a
// missing file costs one metadata hit per session. Uploads are capped per frame:
// past the cap this returns null and the same path is retried next frame, which
// spreads a grid of thumbs over a few frames instead of stalling one.
ImTextureID texture(const char* relative);

// Intrinsic size of a loaded image, or (0,0) when it is not there.
void size_of(ImTextureID id, float* w, float* h);

} // namespace assets
