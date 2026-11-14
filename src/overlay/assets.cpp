// src/overlay/assets.cpp
#include "assets.hpp"

#include <filesystem>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <objbase.h>
#include <wincodec.h>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

namespace assets {
namespace {

// Thumbnails are shown at ~100px; 160 keeps them sharp on a scaled display and
// costs 100 KB of VRAM instead of the 256 KB a full-size render would.
constexpr float kMaxEdge = 160.f;

// A 256px PNG decode is ~0.4 ms. Six a frame fills a grid over a handful of
// frames without ever costing the frame more than ~2.5 ms.
constexpr int kUploadsPerFrame = 6;

// 600 skin thumbs at 160px is ~61 MB. Weapon renders are pinned: they are 55
// files and the picker is useless without them. Past the cap the skin cache is
// dropped on the next frame boundary, when no draw list holds an SRV.
constexpr std::size_t kSkinCap = 600;

constexpr const char* kSkinPrefix = "res/skins/";

struct Texture {
    ID3D11ShaderResourceView* srv = nullptr;
    float                     w{ 0.f };
    float                     h{ 0.f };
};

ID3D11Device*       g_device = nullptr;
IWICImagingFactory* g_wic    = nullptr;

std::unordered_map<std::string, Texture> g_cache;
std::unordered_map<ImTextureID, std::pair<float, float>> g_dim;

int  g_budget     = kUploadsPerFrame;
int  g_skin_count = 0;
bool g_trim_next  = false;

std::filesystem::path exe_dir() {
    wchar_t buf[MAX_PATH]{};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return std::filesystem::path(buf).parent_path();
}

void release_all() {
    for (auto& entry : g_cache) {
        if (entry.second.srv) entry.second.srv->Release();
    }
    g_cache.clear();
    g_dim.clear();
    g_skin_count = 0;
}

// Drops every skin thumbnail and keeps the weapon renders. Called at a frame
// boundary so nothing freed here is still referenced by a live draw list.
void trim_skins() {
    for (auto it = g_cache.begin(); it != g_cache.end();) {
        if (it->first.rfind(kSkinPrefix, 0) != 0) {
            ++it;
            continue;
        }

        if (it->second.srv) {
            g_dim.erase(reinterpret_cast<ImTextureID>(it->second.srv));
            it->second.srv->Release();
        }

        it = g_cache.erase(it);
    }

    g_skin_count = 0;
}

// WIC -> 32bpp RGBA -> D3D11 texture. The converter path handles PNG, JPEG, BMP
// and GIF without a vendored decoder; anything WIC cannot open returns null.
ID3D11ShaderResourceView* upload(const std::wstring& path, float* out_w, float* out_h) {
    if (!g_device || !g_wic || path.empty()) return nullptr;

    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* conv = nullptr;
    IWICBitmapScaler* scaler = nullptr;
    IWICBitmapSource* src = nullptr;
    ID3D11Texture2D* tex = nullptr;
    ID3D11ShaderResourceView* srv = nullptr;
    std::vector<unsigned char> pixels;

    const auto give_up = [&]() -> ID3D11ShaderResourceView* {
        if (srv)          srv->Release();
        if (tex)          tex->Release();
        if (src)          src->Release();
        if (scaler)       scaler->Release();
        if (conv)         conv->Release();
        if (frame)        frame->Release();
        if (decoder)      decoder->Release();
        return nullptr;
    };

    if (FAILED(g_wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                WICDecodeMetadataCacheOnDemand, &decoder)))
        return give_up();

    if (FAILED(decoder->GetFrame(0, &frame))) return give_up();

    if (FAILED(g_wic->CreateFormatConverter(&conv))) return give_up();

    if (FAILED(conv->Initialize(frame, GUID_WICPixelFormat32bppRGBA,
                                WICBitmapDitherTypeNone, nullptr, 0.0,
                                WICBitmapPaletteTypeCustom)))
        return give_up();

    UINT w = 0;
    UINT h = 0;
    if (FAILED(conv->GetSize(&w, &h)) || w == 0 || h == 0) return give_up();

    src = conv;
    conv->AddRef();

    // Scale down on the CPU once instead of sampling a 256px surface down to
    // 100px every frame, and keep the cache ceiling somewhere sane.
    const float longest = static_cast<float>(w > h ? w : h);
    if (longest > kMaxEdge) {
        const float k = kMaxEdge / longest;
        const UINT  sw = static_cast<UINT>(static_cast<float>(w) * k + 0.5f);
        const UINT  sh = static_cast<UINT>(static_cast<float>(h) * k + 0.5f);

        if (FAILED(g_wic->CreateBitmapScaler(&scaler))) return give_up();
        if (FAILED(scaler->Initialize(conv, sw, sh, WICBitmapInterpolationModeFant)))
            return give_up();

        src->Release();
        src = scaler;
        scaler->AddRef();
        w = sw;
        h = sh;
    }

    // 4 bytes per pixel, no padding (WIC outputs tight rows for RGBA32).
    const UINT stride = w * 4;
    const UINT bytes  = stride * h;

    pixels.resize(bytes);

    if (FAILED(src->CopyPixels(nullptr, stride, bytes, pixels.data()))) return give_up();

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width            = w;
    desc.Height           = h;
    desc.MipLevels        = 1;
    desc.ArraySize        = 1;
    desc.Format           = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage            = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags        = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA data{};
    data.pSysMem     = pixels.data();
    data.SysMemPitch = stride;

    if (FAILED(g_device->CreateTexture2D(&desc, &data, &tex))) return give_up();

    D3D11_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format                    = desc.Format;
    view.ViewDimension             = D3D11_SRV_DIMENSION_TEXTURE2D;
    view.Texture2D.MipLevels       = 1;
    view.Texture2D.MostDetailedMip = 0;

    if (FAILED(g_device->CreateShaderResourceView(tex, &view, &srv))) return give_up();

    if (out_w) *out_w = static_cast<float>(w);
    if (out_h) *out_h = static_cast<float>(h);

    // The SRV holds the texture alive; the source chain is done here.
    tex->Release();
    src->Release();
    scaler->Release();
    conv->Release();
    frame->Release();
    decoder->Release();

    return srv;
}

} // namespace

void init(ID3D11Device* device) {
    g_device = device;

    if (!g_wic) {
        // RPC_E_CHANGED_MODE means somebody already initialised COM differently;
        // WIC still works, so the return value is not worth branching on.
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                         IID_PPV_ARGS(&g_wic));
    }
}

void shutdown() {
    release_all();

    if (g_wic) {
        g_wic->Release();
        g_wic = nullptr;
    }

    g_device = nullptr;
}

void begin_frame() {
    // Deferred so the trim never frees an SRV that the previous frame's draw
    // list is still holding.
    if (g_trim_next) {
        trim_skins();
        g_trim_next = false;
    }

    g_budget = kUploadsPerFrame;
}

ImTextureID texture(const char* relative) {
    if (!relative || !*relative) return nullptr;

    const std::string key = relative;

    const auto cached = g_cache.find(key);
    if (cached != g_cache.end()) {
        return reinterpret_cast<ImTextureID>(cached->second.srv);
    }

    // Out of budget: leave the path uncached so the next frame picks it up and
    // the caller draws its vector stand-in in the meantime.
    if (g_budget <= 0) return nullptr;

    --g_budget;

    Texture t{};

    // Asset paths are ASCII ("res/skins/44_507.png"), so the widening here is a
    // copy, not a conversion. Skips the deprecated filesystem::u8path overload.
    const std::filesystem::path file = exe_dir() / std::wstring(key.begin(), key.end());

    std::error_code ec;
    if (std::filesystem::exists(file, ec) && !ec) {
        t.srv = upload(file.wstring(), &t.w, &t.h);
    }

    // Failures are cached on purpose: the page asks for every thumbnail each
    // frame and a missing file must not turn into a filesystem call per frame.
    if (t.srv) {
        g_dim[reinterpret_cast<ImTextureID>(t.srv)] = { t.w, t.h };
    }

    const bool skin = key.rfind(kSkinPrefix, 0) == 0;
    if (skin && t.srv) ++g_skin_count;

    g_cache.emplace(key, t);

    if (g_skin_count >= static_cast<int>(kSkinCap)) g_trim_next = true;

    return reinterpret_cast<ImTextureID>(t.srv);
}

void size_of(ImTextureID id, float* w, float* h) {
    if (w) *w = 0.f;
    if (h) *h = 0.f;
    if (!id) return;

    const auto it = g_dim.find(id);
    if (it == g_dim.end()) return;

    if (w) *w = it->second.first;
    if (h) *h = it->second.second;
}

} // namespace assets
