// EXPERIMENTAL > UPSCALER (upscaler.h): the 3D scene drawn at a fraction of the render scale and brought up to it by
// AMD FSR or NVIDIA DLSS, the menus and HUD drawn over it at the render scale as before.
//
// The frame. The title draws a round (capture 142841) as: a few small render to texture draws, the golfer's shadow
// map (depth only), then a clear of the back buffer and its depth buffer, the 3D scene (every draw with that depth
// buffer bound), and last the HUD and menus, drawn without depth. So a frame's scene starts at the first clear or
// draw into a back buffer (a surface it has presented) with the depth buffer of the console's frame size bound, and
// ends at the first draw into that back buffer without depth. Scene draws go to a second copy of both surfaces at
// the smaller size (the renderer's targets keyed apart by kLowKey); when the scene ends, its colour, its depth and
// its motion vectors go through the upscaler into the back buffer's own target, and the HUD draws over that. A frame
// with no HUD is upscaled as it is presented. A 3D draw after the HUD began (the aiming line, drawn after the first HUD
// icons with the depth test on) goes to the back buffer at full size, over the scene's depth brought up to that size
// (gpu::Context::CopyDepth) so the ground still hides what it should.
//
// The motion vectors come from the renderer (gpu/ext.h Extension::Motion, gpu/shaders.cpp): every scene draw runs
// its vertex program a second time on the constants the same draw had last frame and writes where each pixel was
// then. That covers the camera, the golfer's skinned swing, the ball and anything else whose movement is in its
// constants. Every scene draw is moved by the upscaler's sub-pixel jitter, a new one each frame.
//
// FSR. The FidelityFX API's loader and upscaler DLLs (AMD FidelityFX SDK 2.4.0, the upscaler 4.1.2: FSR 4 on the
// GPUs that run it, FSR 3.1 elsewhere) are downloaded from AMD's GitHub the first time an FSR mode is picked, checked
// against their SHA-256 and kept in tools\fidelityfx beside the exe, with AMD's license for them; the API's headers
// are in common/ffx (MIT). Until they are there the frames are drawn as without it, and the menu says why.
//
// DLSS. Through NVIDIA Streamline (2.14.16, its headers in common/sl, MIT), loaded at run time: the interposer, its
// common and DLSS plugins and NVIDIA's DLSS (nvngx_dlss.dll, 310.9.16) come out of Streamline's release zip on NVIDIA's
// GitHub the first time a DLSS mode is picked, on an NVIDIA GPU. Only those files are fetched, by HTTP ranges (31 MB
// of the zip's 263), checked against their SHA-256 and kept in tools\dlss with NVIDIA's licenses. Streamline sees
// every present through a proxy of the DXGI factory the swap chain is made from (gpu::Extension::Device), which it
// needs from the start, so DLSS starts from the next start of the game after the download. A newer Streamline or
// DLSS dropped into tools\dlss in their place is used when NVIDIA signed it (Authenticode, checked by Windows).
//
// NEURAL RENDERING (DLSS 5, Streamline's DLSS_NR, "3D-guided neural rendering"): a pass between the upscale and the
// HUD that relights the upscaled scene. Its plugin and model (sl.dlss_nr.dll, nvngx_dlssnr.dll) are not in a public
// Streamline release yet. The first time a strength is picked, the game downloads them with the Streamline they came
// with (2.13.0) from the SmarterGamers DLSS5 Swapper repository on GitHub, at a pinned commit and each file checked by
// SHA-256, and NVIDIA's DLSS from NVIDIA's own DLSS repository, into tools\dlss5. Streamline is started from there
// rather than tools\dlss when NEURAL RENDERING is on at the start of the game (one Streamline a process, of one
// version), so it runs from the next start. NVIDIA-signed files dropped into tools\dlss with a Streamline of their
// version are used too. It gets the upscaler's output as its colour, the motion vectors
// and depth brought up to that size, and its own intensity from the menu (DLSSNROptions below: the plugin evaluates
// nothing until it has them).
//
// Which way DLSS 5 runs is the driver's to say. When it offers DLSS 5 on the GPU (an RTX 50, with a driver from
// 616.64 on), Streamline keeps its DLSS 5 plugin and DLSS 5 runs through it and the driver, as NVIDIA means it to.
// Should that route still fail before DLSS 5 has run once (the driver turning the model down, say), the game falls
// back to the direct route below for the rest of the session.
//
// On a GPU whose driver does not offer DLSS 5 (an RTX 40), Streamline drops its DLSS 5 plugin as it starts, and the
// driver's NGX core will not build it either. Then, when the build has NVIDIA's NGX library (CMakeLists.txt downloads
// it), the game loads the model in tools\dlss5 (a patched one, for an RTX 40) itself and calls it through
// links_nvngx.dll, the way the RTX 40 mods do (see "DLSS 5 without Streamline" below). NGX's own log lines go into the
// game's log.
//
// NEURAL PASSES: DLSS 5 run up to three times over, each pass on the one before's picture, each its own feature with
// its own history (a Streamline viewport, or an NGX feature, apiece), the pictures alternating between two images.
// Later passes leave local tone alone (its strength 0), as the multipass mods found, so the tone does not compound.
// Each pass costs as much as the first.
//
// AMBIENT OCCLUSION and REFLECTIONS (the first of the lighting effects; ray traced shadows and occlusion come later):
// passes over the smaller scene before it goes through the upscaler, so they need an UPSCALER mode. They rebuild each pixel's place from the depth buffer and the camera the
// scene's draws were made with (their projection and view transforms: the title's vertex shaders draw with them set,
// though they do their own maths). Ambient occlusion darkens what nearby surfaces hide from the sky, each
// pixel's samples in a fixed 4 by 4 pattern the blur averages out, so it holds still from frame to frame (the first
// version turned its samples each frame for the upscaler to average, which DLSS left as blotches). Reflections are screen space, on the water only: a scene
// draw that reflects a cube map through its pixel shader (texture modes 0xB, 0xC and 0x12: the course's water, over
// the game's own reflection of the sky), reads a cube map or bump maps its texture is marked as water, its mark and
// its own depth carried to the motion target (gpu/ext.h kMotionFormat; the water writes no depth, the depth buffer
// holds the bed under it), and the marked pixels reflect what the screen shows above them, from the water's surface. SHOW in either row draws what the effect sees: the occlusion alone, or the water tinted red.
//
// Upscaled textures: the scene's draws read their textures one mip level sharper than their smaller size would pick
// (log2 of the scale, less one), as AMD and NVIDIA both advise, so the upscaler has the detail of the bigger frame.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#include <softpub.h>
#include <wininet.h>
#include <wintrust.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <thread>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "app/app.h"
#include "common/raytrace.h"
#include "common/upscaler.h"
#include "common/zip_read.h"
#include "core/log.h"
#include "gpu/backend.h"
#include "gpu/ext.h"
#include "gpu/texture.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"

#include "common/ffx/api/include/dx12/ffx_api_dx12.h"
#include "common/ffx/api/include/ffx_api.h"
#include "common/ffx/framegeneration/include/dx12/ffx_api_framegeneration_dx12.h"
#include "common/ffx/framegeneration/include/ffx_framegeneration.h"
#include "common/ffx/upscalers/include/ffx_upscale.h"
#include "common/sl/sl.h"
#include "common/sl/sl_dlss.h"
#include "common/sl/sl_dlss_g.h"
#include "common/sl/sl_reflex.h"
#if defined(LINKS_NGX)
#include <nvsdk_ngx.h>
#endif

// DLSS 5's options. There is no public header for them yet: this is the layout sl.dlss_nr.dll (Streamline 2.13.0)
// reads in slDLSSNRSetOptions, the names those of the NGX parameters it passes each field on as. Version 1 ends at
// globalToneStrength; versions 2 and 3 added the rest, which the plugin defaults (shown) when they are left out.
namespace sl {
enum class DLSSNRMode : uint32_t { eOff = 0, eOn = 1 };  // the plugin evaluates only with eOn
SL_STRUCT_BEGIN(DLSSNROptions, StructType({0x29dfdfe0, 0x273a, 0x4e72, {0xb4, 0x92, 0x2d, 0xc8, 0x23, 0xd5, 0xb1, 0xad}}),
                kStructVersion3)
    DLSSNRMode mode = DLSSNRMode::eOff;
    float intensity = 0.0f;               // DLSSNR.Intensity
    float localToneStrength = 0.0f;       // DLSSNR.LocalToneStrength
    float localStructureStrength = 0.0f;  // DLSSNR.LocalStructureStrength
    float globalToneStrength = 0.0f;      // DLSSNR.GlobalToneStrength
    uint32_t style = 0;                   // DLSSNR.Style
    uint32_t preset = 0;                  // DLSSNR.Hint.Render.Preset; a change remakes the NGX feature
    Boolean useAutoMask = Boolean::eFalse;  // DLSSNR.UseAutoMask
    float skinStructureStrength = 1.0f;   // DLSSNR.SkinStructureStrength
    // the model's own scale, as DLSSMode numbers it (1 performance, 2 balanced, 3 quality, 4 ultra performance,
    // 6 DLAA; no others); a change remakes the NGX feature
    uint32_t performanceMode = 3;
SL_STRUCT_END()
}  // namespace sl
// (offsetof on Streamline's structs, which have constructors: fine with clang and MSVC, which this is built with)
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Winvalid-offsetof"
#endif
static_assert(offsetof(sl::DLSSNROptions, mode) == 0x20 && offsetof(sl::DLSSNROptions, intensity) == 0x24 &&
                  offsetof(sl::DLSSNROptions, style) == 0x34 && offsetof(sl::DLSSNROptions, useAutoMask) == 0x3c &&
                  offsetof(sl::DLSSNROptions, skinStructureStrength) == 0x40 &&
                  offsetof(sl::DLSSNROptions, performanceMode) == 0x44 && sizeof(sl::DLSSNROptions) == 0x48,
              "the layout sl.dlss_nr.dll reads");
#if defined(__clang__)
#pragma clang diagnostic pop
#endif
using PFun_slDLSSNRSetOptions = sl::Result(const sl::ViewportHandle& viewport, const sl::DLSSNROptions& options);

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "version.lib")
#pragma comment(lib, "wininet.lib")
#pragma comment(lib, "wintrust.lib")

// the first n times, into the log a release build keeps (LOG_FIRST's info lines are left out of it)
#define UPSCALER_LOG_FIRST(n, ...)               \
    do {                                         \
        static std::atomic<int> logged_{0};      \
        if (logged_++ < (n)) LOGR(__VA_ARGS__);  \
    } while (0)

namespace links {

uint32_t g_upscaler = 0;
uint32_t g_upscaler_quality = 1;  // QUALITY until one is picked
uint32_t g_neural = 0;
uint32_t g_neural_passes = 0;  // DLSS 5 run this many times over, less one
uint32_t g_ambient_occlusion = 0;
uint32_t g_rt_occlusion = 0;
uint32_t g_rt_shadows = 0;
uint32_t g_reflections = 0;
uint32_t g_frame_generation = 0;
ID3D12Device* g_rt_device = nullptr;  // the game's device, for whether it can ray trace (AmbientOcclusionState)
std::atomic<float> g_ray_cull_margin{0.0f};  // RayCullMargin, set at each present
std::atomic<float> g_ray_sun[3];  // RaySun, set at each present (zero to start, as static storage is)
std::atomic<bool> g_ray_sun_on{false};

namespace {

namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;

// the menu's modes: FSR's quality modes (FfxApiUpscaleQualityMode) and DLSS's (sl::DLSSMode), each with its scale
// per axis; their order is the setting's value, kept in the settings file
enum Tech { kOff, kFsr, kDlss };
struct Mode {
    const char* name;
    Tech tech;
    float ratio;  // output pixels per scene pixel, across and down
    sl::DLSSMode dlss;
};
const Mode kModes[] = {
    {"OFF", kOff, 1.0f, sl::DLSSMode::eOff},
    {"FSR NATIVE AA", kFsr, 1.0f, sl::DLSSMode::eOff},
    {"FSR QUALITY", kFsr, 1.5f, sl::DLSSMode::eOff},
    {"FSR BALANCED", kFsr, 1.7f, sl::DLSSMode::eOff},
    {"FSR PERFORMANCE", kFsr, 2.0f, sl::DLSSMode::eOff},
    {"FSR ULTRA PERFORMANCE", kFsr, 3.0f, sl::DLSSMode::eOff},
    {"DLAA", kDlss, 1.0f, sl::DLSSMode::eDLAA},
    {"DLSS QUALITY", kDlss, 1.5f, sl::DLSSMode::eMaxQuality},
    {"DLSS BALANCED", kDlss, 1.724f, sl::DLSSMode::eBalanced},
    {"DLSS PERFORMANCE", kDlss, 2.0f, sl::DLSSMode::eMaxPerformance},
    {"DLSS ULTRA PERFORMANCE", kDlss, 3.0f, sl::DLSSMode::eUltraPerformance},
};
constexpr uint32_t kModeCount = sizeof(kModes) / sizeof(kModes[0]);
// the menus' two rows over those modes: the upscaler (off, FSR, DLSS) and its quality, each upscaler's modes in
// this order from its first
const char* const kTechNames[] = {"OFF", "FSR", "DLSS"};
constexpr uint32_t kTechCount = 3, kQualityCount = 5;
const char* const kQualityNames[kQualityCount] = {"NATIVE", "QUALITY", "BALANCED", "PERFORMANCE", "ULTRA PERFORMANCE"};
static_assert(kModeCount == 1 + (kTechCount - 1) * kQualityCount, "a mode for each upscaler and quality");

// FRAME GENERATION: off, AMD's (FSR 3's frame generation, from its own swap chain) or NVIDIA's (DLSS frame generation,
// through Streamline's swap chain with Reflex). Either can be picked at any time: DLSS's plugins are loaded at the start
// whenever their files are there (off until picked), and the swap chain is made again when the pick needs the other
// kind (SwapChainStale). Picked off, it stops at once and the swap chain stays as it is.
enum FrameGen : uint32_t { kFgOff, kFgFsr, kFgDlss, kFgCount };
const char* const kFgNames[kFgCount] = {"OFF", "FSR", "DLSS"};
std::atomic<bool> g_fg_swap_made{false};     // FSR's swap chain is the game's now
std::atomic<bool> g_fg_failed{false};        // the pick did not start or kept failing: off until it is picked again
std::atomic<bool> g_fg_running{false};       // frames are being generated (the FPS counter's)

// ---- the DLLs ----

// AMD FidelityFX SDK 2.4.0, as published at this commit; AMD's license allows them to be copied in binary form with
// its notice, which goes beside them
const wchar_t kSdkUrl[] = L"https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/raw/"
                          L"7539ae8b6568ad29ed78a753404351daf3b5cca7/Kits/FidelityFX/";
struct Dll {
    const wchar_t* name;
    const char* sha256;
    uint32_t bytes;
};
// the upscaler first: the loader finds it loaded already
const Dll kDlls[] = {
    {L"amd_fidelityfx_upscaler_dx12.dll", "aad4fccccb29084a655f9a4f9f613bd22c8c03fb4a0f8840148cc6543b4ccace", 57664272},
    {L"amd_fidelityfx_loader_dx12.dll", "e2191d3c0828be45eb8affd4e3ec0378f2293adc345b772a7170edcf3b021ecb", 39184},
};

// FSR's frame generation, downloaded the first time FRAME GENERATION FSR is picked; loaded before the loader too
const Dll kFgDll = {L"amd_fidelityfx_framegeneration_dx12.dll",
                    "e6843252f58b0341a0d80f6a20bc0d840643ee95bc48c22cac08745344577bb6", 29679376};

fs::path DllDir() { return app::ExeDir() / "tools" / "fidelityfx"; }

bool FgDllPresent() {
    std::error_code ec;
    return fs::file_size(DllDir() / kFgDll.name, ec) == kFgDll.bytes && !ec;
}

bool DllsPresent() {
    std::error_code ec;
    for (const Dll& d : kDlls)
        if (fs::file_size(DllDir() / d.name, ec) != d.bytes || ec) return false;
    return true;
}

std::string Sha256(const std::vector<uint8_t>& data) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    uint8_t digest[32] = {};
    bool ok = BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0 &&
              BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) == 0 &&
              BCryptHashData(hash, const_cast<PUCHAR>(data.data()), ULONG(data.size()), 0) == 0 &&
              BCryptFinishHash(hash, digest, sizeof digest, 0) == 0;
    if (hash) BCryptDestroyHash(hash);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    if (!ok) return {};
    char hex[65];
    for (int i = 0; i < 32; i++) std::snprintf(hex + i * 2, 3, "%02x", digest[i]);
    return hex;
}

enum Fetch : int { kFetchIdle, kFetchRunning, kFetchDone, kFetchFailed };
std::atomic<int> g_fetch{kFetchIdle};  // FSR's
std::atomic<int> g_fetch_permille{0};  // of all the bytes
std::atomic<int> g_fg_fetch{kFetchIdle};  // FSR's frame generation's
std::atomic<int> g_fg_permille{0};
std::atomic<bool> g_broken{false};     // FSR could not be loaded or started: off until the next start
std::atomic<int> g_dlss_fetch{kFetchIdle};
std::atomic<int> g_dlss_permille{0};

// a file into memory through the system's proxy settings (GitHub redirects to its file host, which WinINet follows)
bool Download(const std::wstring& address, uint64_t before, uint64_t total, std::vector<uint8_t>& out,
              std::atomic<int>& permille = g_fetch_permille) {
    HINTERNET net = InternetOpenW(L"Links2004-XBERecomp", INTERNET_OPEN_TYPE_PRECONFIG, nullptr, nullptr, 0);
    if (!net) return false;
    HINTERNET url = InternetOpenUrlW(net, address.c_str(), nullptr, 0,
                                     INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_SECURE, 0);
    bool ok = url != nullptr;
    out.clear();
    std::vector<uint8_t> chunk(1 << 16);
    DWORD got = 0;
    while (ok) {
        if (!InternetReadFile(url, chunk.data(), DWORD(chunk.size()), &got)) ok = false;
        else if (got == 0) break;
        else {
            out.insert(out.end(), chunk.begin(), chunk.begin() + got);
            if (total) permille = int(std::min<uint64_t>(999, (before + out.size()) * 1000 / total));
        }
    }
    if (url) InternetCloseHandle(url);
    InternetCloseHandle(net);
    return ok;
}

bool WriteFile(const fs::path& p, const std::vector<uint8_t>& bytes) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    fs::path part = p;
    part += L".part";
    {
        std::ofstream f(part, std::ios::binary);
        f.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
        if (!f) return false;
    }
    fs::rename(part, p, ec);
    return !ec;
}

// both DLLs and the license, on a thread of its own; g_fetch says how it went
void FetchDlls() {
    int idle = kFetchIdle;
    if (!g_fetch.compare_exchange_strong(idle, kFetchRunning)) return;
    std::thread([] {
        uint64_t total = 0, before = 0;
        for (const Dll& d : kDlls) total += d.bytes;
        LOGR("upscaler: downloading AMD FidelityFX (%.0f MB) into %s", double(total) / (1 << 20),
             DllDir().string().c_str());
        for (const Dll& d : kDlls) {
            std::vector<uint8_t> bytes;
            std::wstring url = std::wstring(kSdkUrl) + L"signedbin/" + d.name;
            if (!Download(url, before, total, bytes)) {
                LOGE("upscaler: the download of %ls failed after %u bytes", d.name, unsigned(bytes.size()));
                g_fetch = kFetchFailed;
                return;
            }
            std::string sha = Sha256(bytes);
            if (sha != d.sha256) {
                LOGE("upscaler: %ls is not AMD's file (%u bytes, sha256 %s), it was not kept", d.name,
                     unsigned(bytes.size()), sha.c_str());
                g_fetch = kFetchFailed;
                return;
            }
            if (!WriteFile(DllDir() / d.name, bytes)) {
                LOGE("upscaler: %ls could not be written to %s", d.name, DllDir().string().c_str());
                g_fetch = kFetchFailed;
                return;
            }
            before += d.bytes;
        }
        std::vector<uint8_t> license;
        if (Download(std::wstring(kSdkUrl) + L"docs/license.md", 0, 0, license) && !license.empty())
            WriteFile(DllDir() / "license.md", license);
        LOGR("upscaler: AMD FidelityFX downloaded and checked");
        g_fetch = kFetchDone;
    }).detach();
}

// FSR's frame generation and its license, on a thread of its own; g_fg_fetch says how it went
void FetchFgDll() {
    int idle = kFetchIdle;
    if (!g_fg_fetch.compare_exchange_strong(idle, kFetchRunning)) return;
    std::thread([] {
        LOGR("upscaler: downloading AMD FidelityFX frame generation (%.0f MB) into %s",
             double(kFgDll.bytes) / (1 << 20), DllDir().string().c_str());
        std::vector<uint8_t> bytes;
        if (!Download(std::wstring(kSdkUrl) + L"signedbin/" + kFgDll.name, 0, kFgDll.bytes, bytes, g_fg_permille)) {
            LOGE("upscaler: the download of %ls failed after %u bytes", kFgDll.name, unsigned(bytes.size()));
            g_fg_fetch = kFetchFailed;
            return;
        }
        std::string sha = Sha256(bytes);
        if (sha != kFgDll.sha256) {
            LOGE("upscaler: %ls is not AMD's file (%u bytes, sha256 %s), it was not kept", kFgDll.name,
                 unsigned(bytes.size()), sha.c_str());
            g_fg_fetch = kFetchFailed;
            return;
        }
        if (!WriteFile(DllDir() / kFgDll.name, bytes)) {
            LOGE("upscaler: %ls could not be written to %s", kFgDll.name, DllDir().string().c_str());
            g_fg_fetch = kFetchFailed;
            return;
        }
        std::error_code ec;
        std::vector<uint8_t> license;
        if (!fs::exists(DllDir() / "license.md", ec) &&
            Download(std::wstring(kSdkUrl) + L"docs/license.md", 0, 0, license, g_fg_permille) && !license.empty())
            WriteFile(DllDir() / "license.md", license);
        LOGR("upscaler: AMD FidelityFX frame generation downloaded and checked; it starts from the next start of the "
             "game");
        g_fg_fetch = kFetchDone;
    }).detach();
}

// the API through the loader
struct Ffx {
    PfnFfxCreateContext create = nullptr;
    PfnFfxDestroyContext destroy = nullptr;
    PfnFfxConfigure configure = nullptr;
    PfnFfxQuery query = nullptr;
    PfnFfxDispatch dispatch = nullptr;
    bool fg = false;  // frame generation's DLL was loaded with it
};

// the effects first, then the loader, which finds them loaded already; frame generation's too when fg (without it
// the upscaler still loads)
bool LoadFfx(Ffx& f, bool fg = false) {
    auto load = [](const wchar_t* name) {
        fs::path p = DllDir() / name;
        HMODULE m = LoadLibraryExW(p.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (!m) LOGE("upscaler: %s could not be loaded (error %lu)", p.string().c_str(), GetLastError());
        return m;
    };
    static_assert(std::size(kDlls) == 2, "the upscaler, then the loader");
    if (!load(kDlls[0].name)) return false;
    bool fg_loaded = fg && load(kFgDll.name);
    HMODULE loader = load(kDlls[1].name);
    if (!loader) return false;
    f.create = reinterpret_cast<PfnFfxCreateContext>(GetProcAddress(loader, "ffxCreateContext"));
    f.destroy = reinterpret_cast<PfnFfxDestroyContext>(GetProcAddress(loader, "ffxDestroyContext"));
    f.configure = reinterpret_cast<PfnFfxConfigure>(GetProcAddress(loader, "ffxConfigure"));
    f.query = reinterpret_cast<PfnFfxQuery>(GetProcAddress(loader, "ffxQuery"));
    f.dispatch = reinterpret_cast<PfnFfxDispatch>(GetProcAddress(loader, "ffxDispatch"));
    f.fg = fg_loaded && f.configure;
    if (f.create && f.destroy && f.query && f.dispatch) return true;
    LOGE("upscaler: the FidelityFX loader lacks its functions");
    f = {};
    return false;
}

void FfxMessage(uint32_t type, const wchar_t* message) {
    char text[512];
    WideCharToMultiByte(CP_UTF8, 0, message, -1, text, sizeof text, nullptr, nullptr);
    if (type == FFX_API_MESSAGE_TYPE_ERROR) UPSCALER_LOG_FIRST(32, "upscaler: FSR: %s", text);
    else UPSCALER_LOG_FIRST(32, "upscaler: FSR warns: %s", text);
}

// ---- DLSS ----

// Streamline 2.14.16's release zip on NVIDIA's GitHub, and the files taken from it (bin/x64, and its license)
const wchar_t kSlZipUrl[] =
    L"https://github.com/NVIDIA-RTX/Streamline/releases/download/v2.14.16/streamline-sdk-v2.14.16.zip";
struct ZipFile {
    const char* entry;   // in the zip
    const wchar_t* name; // in tools\dlss
    const char* sha256;
    uint32_t bytes;
    bool fg = false;     // DLSS frame generation's (with Reflex), which DLSS itself runs without
};
const ZipFile kSlFiles[] = {
    {"bin/x64/sl.interposer.dll", L"sl.interposer.dll",
     "b1d7395aebd7b9722841d64dcf7433680020b6a8e421f851c16d5ba0c2182edf", 652928},
    {"bin/x64/sl.common.dll", L"sl.common.dll", "38eea3b4209afc455636ea372b5933d65fcc13becec6c84d101dcfc4d8648f75",
     843904},
    {"bin/x64/sl.dlss.dll", L"sl.dlss.dll", "18871eea87c90345da97d8109faa81ea7d5840e8d99b51b55b0e46cfa177f84e", 422016},
    {"bin/x64/nvngx_dlss.dll", L"nvngx_dlss.dll", "d00b5b0ab29c3ca101b70c3a5ecb3a01b7ef33766a3383a28a18623083e6123e",
     58956912},
    {"bin/x64/nvngx_dlss.license.txt", L"nvngx_dlss.license.txt",
     "3027f23ca5a46dd9cb8183fbd522983a86f64d7daac5982912bf9f214671f294", 26727},
    {"license.txt", L"streamline.license.txt", "7b6f23e7d6f3ad6292f9308d2b42cdc3d82ae4e9b2abb55f230279d83bedd43d", 1591},
    {"bin/x64/sl.dlss_g.dll", L"sl.dlss_g.dll", "3ed9538df724993bea8a050195a6a78b9c8c8a566d5b05ade477aab3c390e90f",
     637056, true},
    {"bin/x64/sl.reflex.dll", L"sl.reflex.dll", "443577e869352436ff7ec8f4d9c90418d3e95368436ce219261e0f4f07a38122",
     388736, true},
    {"bin/x64/sl.pcl.dll", L"sl.pcl.dll", "5698c38e722318681f215c9fe68e45b9bedd51378acc699d8eee26e961e57770", 360064,
     true},
    {"bin/x64/nvngx_dlssg.dll", L"nvngx_dlssg.dll", "8d59d49b36410dd6b62fef2503a5871d347415bd85d943fa0848563a95dd50c7",
     7506544, true},
    {"bin/x64/reflex.license.txt", L"reflex.license.txt",
     "ebf83c07fb3b2939908c3795d887afde3161c89a28ba391724efc784ce1bdabe", 20504, true},
};
constexpr uint32_t kNvidia = 0x10DE;  // PCI vendor id

fs::path SlDir() { return app::ExeDir() / "tools" / "dlss"; }

std::string Narrow(const wchar_t* w) {
    char out[512];
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, out, sizeof out, nullptr, nullptr);
    return n > 0 ? std::string(out) : std::string();
}

// who signed a file (Authenticode), when Windows trusts the signature; empty when it does not or there is none. The
// revocation check, which would go online, is left out.
std::string Signer(const fs::path& p) {
    WINTRUST_FILE_INFO file{};
    file.cbStruct = sizeof file;
    file.pcwszFilePath = p.c_str();
    WINTRUST_DATA wd{};
    wd.cbStruct = sizeof wd;
    wd.dwUIChoice = WTD_UI_NONE;
    wd.fdwRevocationChecks = WTD_REVOKE_NONE;
    wd.dwUnionChoice = WTD_CHOICE_FILE;
    wd.pFile = &file;
    wd.dwStateAction = WTD_STATEACTION_VERIFY;
    wd.dwProvFlags = WTD_CACHE_ONLY_URL_RETRIEVAL;
    GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    std::string signer;
    if (WinVerifyTrust(nullptr, &action, &wd) == ERROR_SUCCESS) {
        CRYPT_PROVIDER_DATA* data = WTHelperProvDataFromStateData(wd.hWVTStateData);
        CRYPT_PROVIDER_SGNR* sgnr = data ? WTHelperGetProvSignerFromChain(data, 0, FALSE, 0) : nullptr;
        CRYPT_PROVIDER_CERT* cert = sgnr ? WTHelperGetProvCertFromChain(sgnr, 0) : nullptr;
        wchar_t name[256] = {};
        if (cert && cert->pCert &&
            CertGetNameStringW(cert->pCert, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, nullptr, name, 256) > 1)
            signer = Narrow(name);
    }
    wd.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(nullptr, &action, &wd);
    return signer;
}

bool NvidiaSigned(const fs::path& p) { return Signer(p) == "NVIDIA Corporation"; }

// a file's version from its resources, "310.9.16.0"; empty without one
std::string FileVersion(const fs::path& p) {
    DWORD ignored = 0, size = GetFileVersionInfoSizeW(p.c_str(), &ignored);
    if (!size) return {};
    std::vector<uint8_t> info(size);
    VS_FIXEDFILEINFO* fixed = nullptr;
    UINT len = 0;
    if (!GetFileVersionInfoW(p.c_str(), 0, size, info.data()) ||
        !VerQueryValueW(info.data(), L"\\", reinterpret_cast<void**>(&fixed), &len) || !fixed)
        return {};
    char v[64];
    std::snprintf(v, sizeof v, "%u.%u.%u.%u", unsigned(HIWORD(fixed->dwFileVersionMS)),
                  unsigned(LOWORD(fixed->dwFileVersionMS)), unsigned(HIWORD(fixed->dwFileVersionLS)),
                  unsigned(LOWORD(fixed->dwFileVersionLS)));
    return v;
}

// a file is "signed" when it is the one downloaded (its size: it was checked as it came) or NVIDIA signed it. Windows'
// check reads the whole file, so its answer is kept for as long as the file's size and time stay the same.
struct SignCheck {
    uint64_t bytes = 0;
    int64_t time = 0;
    bool signed_ = false;
    bool warned = false;
};
std::mutex g_sign_lock;
std::unordered_map<std::wstring, SignCheck> g_signs;

bool Signed(const fs::path& p, uint64_t pinned_bytes) {
    std::error_code ec;
    uint64_t n = fs::file_size(p, ec);
    if (ec) return false;
    if (pinned_bytes && n == pinned_bytes) return true;
    int64_t t = int64_t(fs::last_write_time(p, ec).time_since_epoch().count());
    {
        std::lock_guard<std::mutex> lock(g_sign_lock);
        auto it = g_signs.find(p.wstring());
        if (it != g_signs.end() && it->second.bytes == n && it->second.time == t) return it->second.signed_;
    }
    bool ok = NvidiaSigned(p);
    std::lock_guard<std::mutex> lock(g_sign_lock);
    g_signs[p.wstring()] = SignCheck{n, t, ok, false};
    return ok;
}

// a file of tools\dlss or tools\dlss5 that may be loaded: any that is there. The one downloaded or one NVIDIA signed
// (a newer Streamline or DLSS put there by hand) is trusted; any other (a modded DLSS 5, say) is used at the player's
// own risk, with a warning in the log, once a file, and UNSIGNED beside NEURAL RENDERING. It is never downloaded over.
bool Usable(const fs::path& p, uint64_t pinned_bytes) {
    std::error_code ec;
    if (!fs::is_regular_file(p, ec)) return false;
    if (Signed(p, pinned_bytes)) return true;
    std::lock_guard<std::mutex> lock(g_sign_lock);
    SignCheck& c = g_signs[p.wstring()];
    if (!c.warned) {
        c.warned = true;
        LOGE("upscaler: WARNING %s is not signed by NVIDIA; it is used at your own risk", p.string().c_str());
    }
    return true;
}

bool IsDll(const wchar_t* name) { return std::wcsstr(name, L".dll") != nullptr; }

// Streamline and DLSS, downloaded or dropped in
bool SlPresent() {
    for (const ZipFile& f : kSlFiles)
        if (!f.fg && IsDll(f.name) && !Usable(SlDir() / f.name, f.bytes)) return false;
    return true;
}

// DLSS frame generation's plugins and model, and Reflex's, in dir (tools\dlss's as downloaded, or signed)
bool SlFgPresent(const fs::path& dir) {
    for (const ZipFile& f : kSlFiles)
        if (f.fg && IsDll(f.name) && !Usable(dir / f.name, dir == SlDir() ? f.bytes : 0)) return false;
    return true;
}

// DLSS 5's plugin and model, dropped into tools\dlss or downloaded into tools\dlss5
const wchar_t kNrPlugin[] = L"sl.dlss_nr.dll";
const wchar_t kNrModel[] = L"nvngx_dlssnr.dll";
bool NrPresent(const fs::path& dir) { return Usable(dir / kNrPlugin, 0); }

// tools\dlss5: DLSS 5 with the Streamline it came with. The SmarterGamers DLSS5 Swapper repository at this commit
// (its resources/payload/streamline; the model is a Git LFS file, served from GitHub's media host), NVIDIA's DLSS and
// its license from NVIDIA's DLSS repository, Streamline's license from Streamline's.
fs::path Dlss5Dir() { return app::ExeDir() / "tools" / "dlss5"; }
#define DLSS5_SWAPPER L"SmarterGamers/SmarterGamers-DLSS5-Swapper/d7c15333bfa9c8fedc700475ca6709afabb77f9a/resources/payload/streamline/"
struct WebFile {
    const wchar_t* url;
    const wchar_t* name;  // in tools\dlss5
    const char* sha256;
    uint32_t bytes;
};
const WebFile kDlss5Files[] = {
    {L"https://raw.githubusercontent.com/" DLSS5_SWAPPER L"sl.interposer.dll", L"sl.interposer.dll",
     "27b2190057994c0b287c2c5716953bf1586f6499ac12fbbb2092b9aaf8396570", 651392},
    {L"https://raw.githubusercontent.com/" DLSS5_SWAPPER L"sl.common.dll", L"sl.common.dll",
     "a4b2b5acbe49fbc6d44dd432cac19cd53218f698b2539dc7ed0fb268c72cfc8d", 830592},
    {L"https://raw.githubusercontent.com/" DLSS5_SWAPPER L"sl.dlss.dll", L"sl.dlss.dll",
     "1eb5fb3d6f01d340fe086d981cc2de4f18aa6d05ee276e5cf28ecd54818dcc8b", 421504},
    {L"https://raw.githubusercontent.com/" DLSS5_SWAPPER L"sl.dlss_nr.dll", L"sl.dlss_nr.dll",
     "9f6672e5e0170dc118a3188d21bda187e1fc1aa3502895b21ab846d23165c11d", 401024},
    {L"https://media.githubusercontent.com/media/" DLSS5_SWAPPER L"nvngx_dlssnr.dll", L"nvngx_dlssnr.dll",
     "8270b350cd82de5ce89806872cdd6b6a9249b80836b91bbeb3573470744cc206", 165840496},
    {L"https://raw.githubusercontent.com/NVIDIA/DLSS/v310.9.16/lib/Windows_x86_64/rel/nvngx_dlss.dll", L"nvngx_dlss.dll",
     "d00b5b0ab29c3ca101b70c3a5ecb3a01b7ef33766a3383a28a18623083e6123e", 58956912},
    {L"https://raw.githubusercontent.com/NVIDIA/DLSS/v310.9.16/LICENSE.txt", L"nvngx_dlss.license.txt",
     "d4216e39ebef5f9b50a6712ebb37beeb5379862a67733a9999c651f21592aaf0", 26620},
    {L"https://raw.githubusercontent.com/NVIDIA-RTX/Streamline/v2.14.16/license.txt", L"streamline.license.txt",
     "7b6f23e7d6f3ad6292f9308d2b42cdc3d82ae4e9b2abb55f230279d83bedd43d", 1591},
};
#undef DLSS5_SWAPPER

// all of tools\dlss5's DLLs there (their sizes: each was checked as it came) or NVIDIA-signed ones in their place
bool Dlss5Present() {
    for (const WebFile& f : kDlss5Files)
        if (IsDll(f.name) && !Usable(Dlss5Dir() / f.name, f.bytes)) return false;
    return true;
}

std::atomic<int> g_dlss5_fetch{kFetchIdle};
std::atomic<int> g_dlss5_permille{0};

// tools\dlss5's files, on a thread of its own; each kept only when its SHA-256 is the pinned one, none overwritten
// that is already usable
void FetchDlss5() {
    int idle = kFetchIdle;
    if (!g_dlss5_fetch.compare_exchange_strong(idle, kFetchRunning)) return;
    std::thread([] {
        uint64_t total = 0, before = 0;
        for (const WebFile& f : kDlss5Files) total += f.bytes;
        LOGR("upscaler: downloading DLSS 5 (%.0f MB) into %s", double(total) / (1 << 20), Dlss5Dir().string().c_str());
        for (const WebFile& f : kDlss5Files) {
            fs::path dest = Dlss5Dir() / f.name;
            std::error_code ec;
            if (IsDll(f.name) ? Usable(dest, f.bytes) : fs::exists(dest, ec)) {
                before += f.bytes;
                continue;
            }
            std::vector<uint8_t> bytes;
            if (!Download(f.url, before, total, bytes, g_dlss5_permille)) {
                LOGE("upscaler: the download of %ls failed after %u bytes", f.name, unsigned(bytes.size()));
                g_dlss5_fetch = kFetchFailed;
                return;
            }
            std::string sha = Sha256(bytes);
            if (sha != f.sha256) {
                LOGE("upscaler: %ls is not the file expected (%u bytes, sha256 %s), it was not kept", f.name,
                     unsigned(bytes.size()), sha.c_str());
                g_dlss5_fetch = kFetchFailed;
                return;
            }
            if (!WriteFile(dest, bytes)) {
                LOGE("upscaler: %ls could not be written to %s", f.name, Dlss5Dir().string().c_str());
                g_dlss5_fetch = kFetchFailed;
                return;
            }
            before += f.bytes;
        }
        LOGR("upscaler: DLSS 5 downloaded and checked; it starts from the next start of the game");
        g_dlss5_fetch = kFetchDone;
    }).detach();
}

uint32_t Le16(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8; }
uint32_t Le32(const uint8_t* p) { return Le16(p) | Le16(p + 2) << 16; }

// a remote file read in parts (HTTP ranges): GitHub's release link redirects to a signed address, which is asked
// for each part
struct Remote {
    HINTERNET net = nullptr;
    std::wstring url;   // after the redirect
    uint64_t size = 0;
    ~Remote() {
        if (net) InternetCloseHandle(net);
    }
};

constexpr DWORD kUrlFlags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_SECURE;

// bytes [from, from + n) into out; with progress, the share of total done moves the menu's figure
bool ReadRange(Remote& r, uint64_t from, uint64_t n, std::vector<uint8_t>& out, uint64_t before = 0,
               uint64_t total = 0) {
    wchar_t range[96];
    std::swprintf(range, 96, L"Range: bytes=%llu-%llu\r\n", (unsigned long long)from,
                  (unsigned long long)(from + n - 1));
    HINTERNET h = InternetOpenUrlW(r.net, r.url.c_str(), range, DWORD(-1), kUrlFlags, 0);
    if (!h) return false;
    DWORD status = 0, len = sizeof status;
    HttpQueryInfoW(h, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &len, nullptr);
    out.clear();
    bool ok = status == 206;
    std::vector<uint8_t> chunk(1 << 16);
    DWORD got = 0;
    while (ok && out.size() < n) {
        if (!InternetReadFile(h, chunk.data(), DWORD(chunk.size()), &got)) ok = false;
        else if (got == 0) break;
        else {
            out.insert(out.end(), chunk.begin(), chunk.begin() + got);
            if (total) g_dlss_permille = int(std::min<uint64_t>(999, (before + out.size()) * 1000 / total));
        }
    }
    InternetCloseHandle(h);
    return ok && out.size() == n;
}

// the redirect followed once, then the size from a one byte range
bool OpenRemote(const wchar_t* address, Remote& r) {
    r.net = InternetOpenW(L"Links2004-XBERecomp", INTERNET_OPEN_TYPE_PRECONFIG, nullptr, nullptr, 0);
    if (!r.net) return false;
    HINTERNET h = InternetOpenUrlW(r.net, address, L"Range: bytes=0-0\r\n", DWORD(-1), kUrlFlags, 0);
    if (!h) return false;
    wchar_t final_url[4096];
    DWORD len = sizeof final_url;
    r.url = InternetQueryOptionW(h, INTERNET_OPTION_URL, final_url, &len) ? final_url : address;
    InternetCloseHandle(h);
    h = InternetOpenUrlW(r.net, r.url.c_str(), L"Range: bytes=0-0\r\n", DWORD(-1), kUrlFlags, 0);
    if (!h) return false;
    wchar_t content_range[128];
    len = sizeof content_range;
    DWORD status = 0, slen = sizeof status;
    HttpQueryInfoW(h, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &slen, nullptr);
    bool ok = status == 206 && HttpQueryInfoW(h, HTTP_QUERY_CONTENT_RANGE, content_range, &len, nullptr);
    InternetCloseHandle(h);
    if (!ok) {
        LOGE("upscaler: the DLSS download's server does not send parts (HTTP %lu)", status);
        return false;
    }
    const wchar_t* slash = std::wcschr(content_range, L'/');
    r.size = slash ? std::wcstoull(slash + 1, nullptr, 10) : 0;
    return r.size > 22;
}

// Streamline's files out of its release zip: the zip's directory from its end, then each file's own bytes
void FetchDlss() {
    int idle = kFetchIdle;
    if (!g_dlss_fetch.compare_exchange_strong(idle, kFetchRunning)) return;
    std::thread([] {
        auto fail = [](const char* why) {
            LOGE("upscaler: DLSS could not be downloaded: %s", why);
            g_dlss_fetch = kFetchFailed;
        };
        if (SlPresent() && SlFgPresent(SlDir())) {
            g_dlss_fetch = kFetchDone;
            return;
        }
        Remote r;
        if (!OpenRemote(kSlZipUrl, r)) return fail("Streamline's release could not be reached");
        std::vector<uint8_t> tail;
        uint64_t tail_size = std::min<uint64_t>(r.size, 65536 + 22);
        if (!ReadRange(r, r.size - tail_size, tail_size, tail)) return fail("the zip's end could not be read");
        size_t eocd = std::string::npos;
        for (size_t i = tail.size() - 22 + 1; i-- > 0;)
            if (Le32(&tail[i]) == 0x06054B50) {
                eocd = i;
                break;
            }
        if (eocd == std::string::npos) return fail("no zip directory");
        uint32_t dir_size = Le32(&tail[eocd + 12]), dir_at = Le32(&tail[eocd + 16]);
        std::vector<uint8_t> dir;
        if (dir_at == 0xFFFFFFFFu || !ReadRange(r, dir_at, dir_size, dir)) return fail("the zip's directory");
        struct Found {
            const ZipFile* file;
            uint32_t method, packed, local;
        };
        std::vector<Found> found;
        uint64_t total = 0;
        for (size_t at = 0; at + 46 <= dir.size() && Le32(&dir[at]) == 0x02014B50;) {
            uint32_t name_len = Le16(&dir[at + 28]), extra = Le16(&dir[at + 30]), comment = Le16(&dir[at + 32]);
            if (at + 46 + name_len > dir.size()) break;
            std::string name(reinterpret_cast<const char*>(&dir[at + 46]), name_len);
            for (const ZipFile& f : kSlFiles)
                if (name == f.entry) {
                    found.push_back({&f, Le16(&dir[at + 10]), Le32(&dir[at + 20]), Le32(&dir[at + 42])});
                    total += Le32(&dir[at + 20]);
                }
            at += 46 + name_len + extra + comment;
        }
        if (found.size() != std::size(kSlFiles)) return fail("the zip lacks a file it should have");
        LOGR("upscaler: downloading NVIDIA DLSS and Streamline (%.0f MB of the release's %.0f MB) into %s",
             double(total) / (1 << 20), double(r.size) / (1 << 20), SlDir().string().c_str());
        uint64_t before = 0;
        for (const Found& f : found) {
            std::vector<uint8_t> head, packed, bytes;
            // one put there by hand stays
            if (IsDll(f.file->name) && Usable(SlDir() / f.file->name, f.file->bytes)) {
                before += f.packed;
                continue;
            }
            if (!ReadRange(r, f.local, 30, head) || Le32(&head[0]) != 0x04034B50) return fail("a file's header");
            uint64_t data = f.local + 30 + Le16(&head[26]) + Le16(&head[28]);
            if (!ReadRange(r, data, f.packed, packed, before, total)) return fail("a file's bytes");
            before += f.packed;
            if (f.method == 8) {
                if (!zip::Inflate(packed.data(), packed.size(), bytes)) return fail("a file would not unpack");
            } else if (f.method == 0) {
                bytes = std::move(packed);
            } else {
                return fail("a file is packed some other way");
            }
            std::string sha = Sha256(bytes);
            if (sha != f.file->sha256) {
                LOGE("upscaler: %s is not NVIDIA's file (%u bytes, sha256 %s), it was not kept", f.file->entry,
                     unsigned(bytes.size()), sha.c_str());
                return fail("a file did not match");
            }
            if (!WriteFile(SlDir() / f.file->name, bytes)) return fail("a file could not be written");
        }
        LOGR("upscaler: NVIDIA DLSS downloaded and checked; it starts from the next start of the game");
        g_dlss_fetch = kFetchDone;
    }).detach();
}

// Streamline's functions, through its interposer, and what became of it at the device's making
struct Sl {
    PFun_slInit* init = nullptr;
    PFun_slSetD3DDevice* set_device = nullptr;
    PFun_slUpgradeInterface* upgrade = nullptr;
    PFun_slIsFeatureSupported* supported = nullptr;
    PFun_slGetFeatureFunction* feature_function = nullptr;
    PFun_slGetNewFrameToken* new_frame = nullptr;
    PFun_slSetConstants* set_constants = nullptr;
    PFun_slSetTagForFrame* tag = nullptr;
    PFun_slEvaluateFeature* evaluate = nullptr;
    PFun_slFreeResources* free_resources = nullptr;
    PFun_slDLSSSetOptions* set_options = nullptr;
    PFun_slDLSSNRSetOptions* nr_set_options = nullptr;
    PFun_slGetFeatureVersion* feature_version = nullptr;
    PFun_slDLSSGSetOptions* dlssg_set_options = nullptr;
    PFun_slDLSSGGetState* dlssg_get_state = nullptr;
    PFun_slReflexSetOptions* reflex_set_options = nullptr;
    PFun_slReflexSleep* reflex_sleep = nullptr;
    PFun_slPCLSetMarker* pcl_marker = nullptr;
    bool running = false;  // initialised and the device set
    bool hooked = false;   // the factory a proxy: a swap chain made through it runs Streamline's present
    bool dlss = false;     // ...and DLSS runs on this GPU
    bool nr_loaded = false;  // DLSS 5's plugin was there and asked for
    bool nr = false;         // ...and it can be run (asked to on a GPU it says it does not support)
    bool nr_unsigned = false;  // Streamline or DLSS 5 from files NVIDIA did not sign
    bool nr_ngx_tried = false;  // DLSS 5 tried through NGX instead (and failed, when not NgxReady)
    bool dlssg_loaded = false;  // DLSS frame generation and Reflex asked for (FRAME GENERATION DLSS at the start)
    bool dlssg_dlss5 = false;   // ...but Streamline came from tools\dlss5, which lacks them
    bool reflex = false;        // Reflex's sleep and markers run each frame
    bool dlssg = false;         // DLSS frame generation runs on this GPU (with Reflex)
    int dlssg_support = 0;      // slIsFeatureSupported's answer when it does not (sl::Result)
};
Sl g_sl;
std::atomic<uint32_t> g_vendor{0};   // the GPU's PCI vendor, once the device is made
std::atomic<bool> g_sl_failed{false};  // Streamline was there but did not start
std::atomic<bool> g_dlss_broken{false};
std::atomic<bool> g_nr_broken{false};  // DLSS 5 kept failing: off until the next start
// what the direct route needs, should the driver's route fail and the game fall back to it mid-session
ComPtr<ID3D12Device> g_nr_device;
fs::path g_nr_dir;
// the DXGI factory as it was before Streamline made it a proxy: FidelityFX's swap chain is made through it, so
// Streamline does not see FSR's presents (two a frame) as its own
ComPtr<IDXGIFactory4> g_raw_factory;

void SlLog(sl::LogType type, const char* msg) {
    std::string m = msg ? msg : "";
    while (!m.empty() && (m.back() == '\n' || m.back() == '\r')) m.pop_back();
    if (type == sl::LogType::eError) UPSCALER_LOG_FIRST(64, "upscaler: Streamline: %s", m.c_str());
    else if (type == sl::LogType::eWarn) UPSCALER_LOG_FIRST(64, "upscaler: Streamline warns: %s", m.c_str());
}

template <typename F>
bool Proc(HMODULE m, const char* name, F*& f) {
    f = reinterpret_cast<F*>(reinterpret_cast<void*>(GetProcAddress(m, name)));
    return f != nullptr;
}

// FRAME GENERATION DLSS: Reflex (which it needs: its sleep each frame, and PC Latency's markers with the frame's token
// from the simulation's start to the present's end) on low latency, then DLSS frame generation's functions
void StartFrameGeneration(const sl::AdapterInfo& adapter) {
    Sl& s = g_sl;
    void* fn = nullptr;
    sl::Result reflex = s.supported(sl::kFeatureReflex, adapter);
    if (s.feature_function(sl::kFeatureReflex, "slReflexSetOptions", fn) == sl::Result::eOk && fn)
        s.reflex_set_options = reinterpret_cast<PFun_slReflexSetOptions*>(fn);
    fn = nullptr;
    if (s.feature_function(sl::kFeatureReflex, "slReflexSleep", fn) == sl::Result::eOk && fn)
        s.reflex_sleep = reinterpret_cast<PFun_slReflexSleep*>(fn);
    fn = nullptr;
    if (s.feature_function(sl::kFeaturePCL, "slPCLSetMarker", fn) == sl::Result::eOk && fn)
        s.pcl_marker = reinterpret_cast<PFun_slPCLSetMarker*>(fn);
    if (reflex == sl::Result::eOk && s.reflex_set_options && s.reflex_sleep && s.pcl_marker) {
        sl::ReflexOptions o{};
        o.mode = sl::ReflexMode::eOff;  // on while FRAME GENERATION DLSS is picked (SetReflex)
        sl::Result r = s.reflex_set_options(o);
        s.reflex = r == sl::Result::eOk;
        if (s.reflex) LOGR("upscaler: NVIDIA Reflex is ready, on while FRAME GENERATION DLSS is picked");
        else LOGE("upscaler: Reflex did not take its options (%d)", int(r));
    } else {
        LOGR("upscaler: Reflex does not run on this GPU (%d), DLSS frame generation stays off", int(reflex));
    }
    sl::Result g = s.supported(sl::kFeatureDLSS_G, adapter);
    fn = nullptr;
    if (s.feature_function(sl::kFeatureDLSS_G, "slDLSSGSetOptions", fn) == sl::Result::eOk && fn)
        s.dlssg_set_options = reinterpret_cast<PFun_slDLSSGSetOptions*>(fn);
    fn = nullptr;
    if (s.feature_function(sl::kFeatureDLSS_G, "slDLSSGGetState", fn) == sl::Result::eOk && fn)
        s.dlssg_get_state = reinterpret_cast<PFun_slDLSSGGetState*>(fn);
    s.dlssg_support = int(g);
    s.dlssg = g == sl::Result::eOk && s.dlssg_set_options && s.reflex;
    sl::FeatureVersion v{};
    if (s.feature_version(sl::kFeatureDLSS_G, v) == sl::Result::eOk)
        LOGR("upscaler: DLSS frame generation plugin %s, model %s", v.versionSL.toStr().c_str(),
             v.versionNGX.toStr().c_str());
    if (s.dlssg) LOGR("upscaler: DLSS frame generation is available");
    else if (g == sl::Result::eErrorOSDisabledHWS)
        LOGR("upscaler: DLSS frame generation needs Windows' hardware-accelerated GPU scheduling (Settings > System > "
             "Display > Graphics), it stays off");
    else LOGR("upscaler: DLSS frame generation does not run on this GPU or driver (%d), it stays off", int(g));
}

// Reflex on (low latency), with its sleep and markers each frame, while FRAME GENERATION DLSS is picked and
// Streamline's swap chain is the game's; off otherwise. On the render thread.
bool g_reflex_on = false;
void SetReflex(bool on) {
    Sl& s = g_sl;
    if (!s.reflex || on == g_reflex_on) return;
    sl::ReflexOptions o{};
    o.mode = on ? sl::ReflexMode::eLowLatency : sl::ReflexMode::eOff;
    sl::Result r = s.reflex_set_options(o);
    if (r != sl::Result::eOk) {
        UPSCALER_LOG_FIRST(4, "upscaler: Reflex did not take its options (%d)", int(r));
        return;
    }
    g_reflex_on = on;
    LOGR("upscaler: NVIDIA Reflex %s", on ? "on (low latency), for DLSS frame generation" : "off");
}

// Streamline started before the swap chain is made: manual hooking (the renderer keeps its own device and lists), the
// DXGI factory a proxy so the swap chain it makes runs Streamline's present each frame. The factory as it was is kept
// (g_raw_factory) for FSR's frame generation, whose swap chain presents twice a frame and is made around Streamline:
// DLSS and DLSS 5 run on the frame's own images and need no present of Streamline's; DLSS's frame generation and
// Reflex, which do, run only while Streamline's swap chain is the game's.
void StartStreamline(ID3D12Device* dev, LUID luid, ComPtr<IDXGIFactory4>& factory, const fs::path& dir) {
    fs::path interposer = dir / "sl.interposer.dll";
    HMODULE m = LoadLibraryExW(interposer.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!m) {
        LOGE("upscaler: %s could not be loaded (error %lu)", interposer.string().c_str(), GetLastError());
        g_sl_failed = true;
        return;
    }
    Sl& s = g_sl;
    if (!Proc(m, "slInit", s.init) || !Proc(m, "slSetD3DDevice", s.set_device) ||
        !Proc(m, "slUpgradeInterface", s.upgrade) || !Proc(m, "slIsFeatureSupported", s.supported) ||
        !Proc(m, "slGetFeatureFunction", s.feature_function) || !Proc(m, "slGetNewFrameToken", s.new_frame) ||
        !Proc(m, "slSetConstants", s.set_constants) || !Proc(m, "slSetTagForFrame", s.tag) ||
        !Proc(m, "slEvaluateFeature", s.evaluate) || !Proc(m, "slFreeResources", s.free_resources) ||
        !Proc(m, "slGetFeatureVersion", s.feature_version)) {
        LOGE("upscaler: Streamline's interposer lacks its functions");
        g_sl_failed = true;
        return;
    }
    static std::wstring plugins = dir.wstring();
    static const wchar_t* paths[] = {plugins.c_str()};
    static std::vector<sl::Feature> features;
    s.nr_loaded = NrPresent(dir);
    features = {sl::kFeatureDLSS};
    if (s.nr_loaded) features.push_back(sl::kFeatureDLSS_NR);
    // FRAME GENERATION DLSS: its plugin and Reflex's (with PC Latency's markers), whenever they are beside this
    // Streamline, so it can be picked at any time; loaded, they stay off until it is (tools\dlss5's has neither;
    // another version's plugins would not load with it)
    s.dlssg_loaded = SlFgPresent(dir);
    s.dlssg_dlss5 = !s.dlssg_loaded && dir == Dlss5Dir();
    if (s.dlssg_loaded) {
        features.insert(features.end(), {sl::kFeatureDLSS_G, sl::kFeatureReflex, sl::kFeaturePCL});
    } else if (g_frame_generation % kFgCount == kFgDlss) {
        if (s.dlssg_dlss5)
            LOGR("upscaler: FRAME GENERATION DLSS is not with NEURAL RENDERING's Streamline (tools\\dlss5), it stays off");
        else LOGR("upscaler: FRAME GENERATION DLSS's files are not in %s yet, it stays off", dir.string().c_str());
    }
    LOGR("upscaler: Streamline from %s", dir.string().c_str());
    // the files it may load that NVIDIA did not sign (the downloaded ones, by their size, are signed)
    for (const ZipFile& f : kSlFiles)
        if (IsDll(f.name) && fs::exists(dir / f.name) && !Signed(dir / f.name, dir == SlDir() ? f.bytes : 0))
            s.nr_unsigned = true;
    for (const WebFile& f : kDlss5Files)
        if (IsDll(f.name) && fs::exists(dir / f.name) && !Signed(dir / f.name, dir == Dlss5Dir() ? f.bytes : 0))
            s.nr_unsigned = true;
    if (s.nr_unsigned)
        LOGE("upscaler: WARNING Streamline or DLSS from %s includes files NVIDIA did not sign; used at your own risk. "
             "Streamline itself loads only NVIDIA-signed plugins (sl.*.dll), and NVIDIA's driver may refuse others too",
             dir.string().c_str());
    // what is there, for the log: Streamline's parts must be of one version
    for (const wchar_t* f : {L"sl.interposer.dll", L"sl.common.dll", L"sl.dlss.dll", kNrPlugin, L"nvngx_dlss.dll", kNrModel,
                             L"sl.dlss_g.dll", L"nvngx_dlssg.dll", L"sl.reflex.dll", L"sl.pcl.dll"}) {
        fs::path path = dir / f;
        std::error_code ec;
        if (!fs::exists(path, ec)) continue;
        LOGR("upscaler: %ls %s", f, FileVersion(path).c_str());
    }
    if (fs::exists(dir / kNrModel) && !s.nr_loaded)
        LOGR("upscaler: %ls is there without %ls, DLSS 5 stays off", kNrModel, kNrPlugin);
    sl::Preferences pref{};
    pref.showConsole = false;
    pref.logLevel = sl::LogLevel::eDefault;
    pref.pathsToPlugins = paths;
    pref.numPathsToPlugins = 1;
    pref.pathToLogsAndData = nullptr;
    pref.logMessageCallback = SlLog;
    // no over the air updates: the DLSS that was checked is the one that runs; the images are tagged for each frame
    // (slSetTagForFrame), which Streamline only takes with frame based tagging
    pref.flags = sl::PreferenceFlags::eDisableCLStateTracking | sl::PreferenceFlags::eUseManualHooking |
                 sl::PreferenceFlags::eDisableDebugText | sl::PreferenceFlags::eUseFrameBasedResourceTagging;
    pref.featuresToLoad = features.data();
    pref.numFeaturesToLoad = uint32_t(features.size());
    pref.engine = sl::EngineType::eCustom;
    pref.engineVersion = "1.0";
    pref.projectId = "5f7c2a61-3d8e-4b0a-9c4e-2b1d6a8f0e37";  // this port's own
    pref.renderAPI = sl::RenderAPI::eD3D12;
    sl::Result r = s.init(pref, sl::kSDKVersion);
    if (r != sl::Result::eOk) {
        LOGE("upscaler: Streamline did not start (%d)", int(r));
        g_sl_failed = true;
        return;
    }
    r = s.set_device(dev);
    if (r != sl::Result::eOk) {
        LOGE("upscaler: Streamline did not take the device (%d)", int(r));
        g_sl_failed = true;
        return;
    }
    g_raw_factory = factory;
    IDXGIFactory4* raw = factory.Detach();
    void* proxy = raw;
    r = s.upgrade(&proxy);
    factory.Attach(r == sl::Result::eOk && proxy ? static_cast<IDXGIFactory4*>(proxy) : raw);
    if (r != sl::Result::eOk) {
        LOGE("upscaler: Streamline did not take the DXGI factory (%d)", int(r));
        g_sl_failed = true;
        return;
    }
    s.hooked = true;
    s.running = true;
    sl::AdapterInfo adapter{};
    adapter.deviceLUID = reinterpret_cast<uint8_t*>(&luid);
    adapter.deviceLUIDSizeInBytes = sizeof(LUID);
    r = s.supported(sl::kFeatureDLSS, adapter);
    void* fn = nullptr;
    if (r == sl::Result::eOk && s.feature_function(sl::kFeatureDLSS, "slDLSSSetOptions", fn) == sl::Result::eOk && fn)
        s.set_options = reinterpret_cast<PFun_slDLSSSetOptions*>(fn);
    s.dlss = r == sl::Result::eOk && s.set_options;
    sl::FeatureVersion version{};
    if (s.feature_version(sl::kFeatureDLSS, version) == sl::Result::eOk)
        LOGR("upscaler: Streamline %s, DLSS %s", version.versionSL.toStr().c_str(), version.versionNGX.toStr().c_str());
    if (s.dlss) LOGR("upscaler: Streamline started, DLSS is available");
    else LOGR("upscaler: Streamline started, but DLSS does not run on this GPU (%d)", int(r));
    if (s.nr_loaded) {
        sl::Result nr = s.supported(sl::kFeatureDLSS_NR, adapter);
        // asked for even when it says this GPU is not one it runs on (a modded DLSS 5 on an RTX 40, say): if it then
        // fails, it turns itself off (Neural)
        void* fn = nullptr;
        if (s.feature_function(sl::kFeatureDLSS_NR, "slDLSSNRSetOptions", fn) == sl::Result::eOk && fn)
            s.nr_set_options = reinterpret_cast<PFun_slDLSSNRSetOptions*>(fn);
        s.nr = s.nr_set_options != nullptr;
        sl::FeatureVersion v{};
        if (s.feature_version(sl::kFeatureDLSS_NR, v) == sl::Result::eOk)
            LOGR("upscaler: DLSS 5 plugin %s, model %s", v.versionSL.toStr().c_str(), v.versionNGX.toStr().c_str());
        if (nr == sl::Result::eOk && s.nr) LOGR("upscaler: DLSS 5 (neural rendering) is available");
        else if (s.nr)
            LOGE("upscaler: WARNING DLSS 5 says it does not run on this GPU (%d); it is tried anyway, at your own risk",
                 int(nr));
        else LOGR("upscaler: DLSS 5 (neural rendering) could not be started on this GPU (%d)", int(nr));
    }
    if (s.dlssg_loaded) StartFrameGeneration(adapter);
}

// ---- DLSS 5 without Streamline ----

#if defined(LINKS_NGX)
// The NGX core on an RTX 40 does not build DLSS 5 (CreateFeature answers FAIL_UnableToInitializeFeature without
// loading the model), so the game loads the model (nvngx_dlssnr.dll) itself and calls it through links_nvngx.dll
// (src/common/nvngx_caller), the library whose name the model accepts as its caller. NGX itself is still started on
// the device: its capability parameters are the block the model is created and run with, filled through the NGX
// library's setters. The feature and parameters are what sl.dlss_nr.dll and the RTX 40 mods use: feature 18, the
// model's SDK version 0x15, its DLSSNR.* parameters; it reads its tuning (intensity and the rest) when it is created,
// so a change of strength creates it again.
constexpr int kNgxNeural = 18;
constexpr int kNgxModelSdk = 0x15;

struct NgxCaller {
    HMODULE dll = nullptr;
    int (*load)(const wchar_t*) = nullptr;
    int (*init)(unsigned long long, const wchar_t*, void*, int, void*) = nullptr;
    int (*populate)(void*) = nullptr;
    int (*create)(void*, int, void*, void**) = nullptr;
    int (*evaluate)(void*, void*, void*) = nullptr;
    int (*release)(void*) = nullptr;
};

struct Retired {
    void* handle;
    int frames;  // until it is released: the GPU may still be running the frames that used it
};

struct NgxPass {
    void* handle = nullptr;
    uint32_t w = 0, h = 0, level = 0;
};

struct Ngx {
    bool started = false;  // NGX initialised on the device, the model loaded and initialised
    bool failed = false;   // ...or not, or DLSS 5 could not be created: not tried again
    NVSDK_NGX_Parameter* params = nullptr;
    NgxCaller call;
    NgxPass pass[3];  // NEURAL PASSES' features
    std::vector<Retired> retired;
};
Ngx g_ngx;

// NGX's log lines, from any thread. It logs verbosely (why a feature is or is not loaded); the first 2000 lines are
// kept, enough for the start and the first frames of DLSS 5.
std::atomic<int> g_ngx_lines{0};
void NVSDK_CONV NgxLog(const char* message, NVSDK_NGX_Logging_Level, NVSDK_NGX_Feature) {
    int n = g_ngx_lines.fetch_add(1);
    if (n > 2000) return;
    if (n == 2000) {
        LOGR("upscaler: NGX: (its further lines are left out of this log)");
        return;
    }
    std::string line = message ? message : "";
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();
    if (!line.empty()) LOGR("upscaler: NGX: %s", line.c_str());
}

template <class F>
bool CallerProc(HMODULE m, const char* name, F& out) {
    out = reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(m, name)));
    return out != nullptr;
}

// NGX on the game's device and DLSS 5's model from dir, loaded and initialised; NGX writes its own logs into logs
void StartNgx(ID3D12Device* dev, const fs::path& dir) {
    auto fail = [](const char* what, unsigned r) {
        LOGE("upscaler: DLSS 5 without Streamline: %s (0x%08x), DLSS 5 stays off", what, r);
        g_ngx.failed = true;
    };
    static std::wstring path = dir.wstring();
    static const wchar_t* paths[] = {path.c_str()};
    static std::wstring data = (app::ExeDir() / "logs").wstring();
    NVSDK_NGX_FeatureCommonInfo info{};
    info.PathListInfo.Path = paths;
    info.PathListInfo.Length = 1;
    info.LoggingInfo.LoggingCallback = NgxLog;
    info.LoggingInfo.MinimumLoggingLevel = NVSDK_NGX_LOGGING_LEVEL_VERBOSE;
    info.LoggingInfo.DisableOtherLoggingSinks = false;
    NVSDK_NGX_Result r = NVSDK_NGX_D3D12_Init_with_ProjectID("5a1c8e2f-7d34-4b90-a6e1-2c004f1b2004",
                                                             NVSDK_NGX_ENGINE_TYPE_CUSTOM, "1.0", data.c_str(), dev, &info);
    if (NVSDK_NGX_FAILED(r)) return fail("NGX did not start", unsigned(r));
    r = NVSDK_NGX_D3D12_GetCapabilityParameters(&g_ngx.params);
    if (NVSDK_NGX_FAILED(r) || !g_ngx.params) return fail("NGX gave no parameters", unsigned(r));

    NgxCaller& c = g_ngx.call;
    fs::path caller = app::ExeDir() / "links_nvngx.dll";
    c.dll = LoadLibraryExW(caller.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!c.dll || !CallerProc(c.dll, "links_nvngx_load", c.load) || !CallerProc(c.dll, "links_nvngx_init", c.init) ||
        !CallerProc(c.dll, "links_nvngx_populate", c.populate) || !CallerProc(c.dll, "links_nvngx_create", c.create) ||
        !CallerProc(c.dll, "links_nvngx_evaluate", c.evaluate) || !CallerProc(c.dll, "links_nvngx_release", c.release))
        return fail("links_nvngx.dll is not beside the exe", unsigned(GetLastError()));
    fs::path model = dir / kNrModel;
    int found = c.load(model.c_str());
    LOGR("upscaler: DLSS 5's model %s loaded, entry points 0x%x", model.string().c_str(), unsigned(found));
    if ((found & 7) != 7) return fail("the model did not load or lacks its D3D12 entry points", unsigned(found));
    int i = c.init(0, data.c_str(), dev, kNgxModelSdk, g_ngx.params);
    if (i != NVSDK_NGX_Result_Success) return fail("the model did not initialise", unsigned(i));
    int p = c.populate(g_ngx.params);
    LOGR("upscaler: DLSS 5's model initialised; its parameters published (0x%08x)", unsigned(p));
    g_ngx.started = true;
    LOGE("upscaler: WARNING DLSS 5 runs without Streamline, its model called directly (%s); used at your own risk",
         model.string().c_str());
}

bool NgxReady() { return g_ngx.started && !g_ngx.failed; }

// what the model reads when it is created, and again each time it runs (the block is shared with Streamline's DLSS,
// which may write over it between frames)
void NgxTuning(NVSDK_NGX_Parameter* p, uint32_t w, uint32_t h, float intensity, uint32_t pass) {
    NVSDK_NGX_Parameter_SetUI(p, "DLSSNR.Enabled", 1);
    NVSDK_NGX_Parameter_SetUI(p, "DLSSNR.Width", w);
    NVSDK_NGX_Parameter_SetUI(p, "DLSSNR.Height", h);
    NVSDK_NGX_Parameter_SetUI(p, "DLSSNR.Hint.Render.Preset", 0);
    NVSDK_NGX_Parameter_SetF(p, "DLSSNR.Intensity", intensity);
    NVSDK_NGX_Parameter_SetUI(p, "DLSSNR.Style", 0);
    NVSDK_NGX_Parameter_SetF(p, "DLSSNR.LocalStructureStrength", 1.0f);
    NVSDK_NGX_Parameter_SetF(p, "DLSSNR.LocalToneStrength", pass ? 0.0f : 1.0f);
    NVSDK_NGX_Parameter_SetF(p, "DLSSNR.SkinStructureStrength", 1.0f);
    NVSDK_NGX_Parameter_SetI(p, "DLSSNR.UseAutoMask", 0);
    NVSDK_NGX_Parameter_SetI(p, "DLSSNR.UICorrection", 1);
}

// once a frame, before the passes: the features let go a few frames ago released (the GPU is done with them), and
// those of passes no longer run let go
void NgxFrame(uint32_t passes) {
    NgxCaller& c = g_ngx.call;
    for (size_t i = 0; i < g_ngx.retired.size();) {
        if (--g_ngx.retired[i].frames > 0) {
            ++i;
            continue;
        }
        c.release(g_ngx.retired[i].handle);
        g_ngx.retired.erase(g_ngx.retired.begin() + std::ptrdiff_t(i));
    }
    for (uint32_t i = passes; i < 3; i++) {
        NgxPass& f = g_ngx.pass[i];
        if (f.handle) g_ngx.retired.push_back({f.handle, 8});
        f = NgxPass{};
    }
}

// one DLSS 5 pass over colour into output, at w x h, on the frame's command list. The caller has the images in their
// states (the inputs readable by compute, the output unordered access) and restores the list's state after.
bool NgxNeural(ID3D12GraphicsCommandList* cl, uint32_t pass, ID3D12Resource* colour, ID3D12Resource* motion,
               ID3D12Resource* depth, ID3D12Resource* output, uint32_t w, uint32_t h, uint32_t level, float intensity,
               bool reset) {
    NVSDK_NGX_Parameter* p = g_ngx.params;
    NgxCaller& c = g_ngx.call;
    NgxPass& f = g_ngx.pass[pass];
    if (f.handle && (f.w != w || f.h != h || f.level != level)) {
        g_ngx.retired.push_back({f.handle, 8});
        f.handle = nullptr;
    }
    if (!f.handle) {
        NVSDK_NGX_Parameter_SetI(p, NVSDK_NGX_Parameter_CreationNodeMask, 1);
        NVSDK_NGX_Parameter_SetI(p, NVSDK_NGX_Parameter_VisibilityNodeMask, 1);
        NVSDK_NGX_Parameter_SetI(p, NVSDK_NGX_Parameter_PerfQualityValue, 2);
        NgxTuning(p, w, h, intensity, pass);
        int r = c.create(cl, kNgxNeural, p, &f.handle);
        if (r != NVSDK_NGX_Result_Success || !f.handle) {
            LOGE("upscaler: DLSS 5's model could not be created at %ux%u for pass %u (0x%08x); NEURAL RENDERING is off "
                 "until the next start",
                 w, h, pass + 1, unsigned(r));
            f.handle = nullptr;
            g_ngx.failed = true;
            return false;
        }
        f.w = w;
        f.h = h;
        f.level = level;
        LOGR("upscaler: DLSS 5 pass %u created at %ux%u, intensity %.2f", pass + 1, w, h, intensity);
    }
    NVSDK_NGX_Parameter_SetVoidPointer(p, "DLSSNR.Color", colour);
    NVSDK_NGX_Parameter_SetVoidPointer(p, "DLSSNR.MVec", motion);
    NVSDK_NGX_Parameter_SetVoidPointer(p, "DLSSNR.Depth", depth);
    NVSDK_NGX_Parameter_SetVoidPointer(p, "DLSSNR.Output", output);
    for (const char* none : {"DLSSNR.ControlMask", "DLSSNR.Backbuffer", "DLSSNR.UI", "DLSSNR.UIAlpha",
                             "DLSSNR.BidirectionalDistortionField"})
        NVSDK_NGX_Parameter_SetVoidPointer(p, none, nullptr);
    for (const char* image : {"DLSSNR.Color", "DLSSNR.MVec", "DLSSNR.Depth", "DLSSNR.Output"}) {
        std::string n = image;
        NVSDK_NGX_Parameter_SetUI(p, (n + "SubrectBaseX").c_str(), 0);
        NVSDK_NGX_Parameter_SetUI(p, (n + "SubrectBaseY").c_str(), 0);
        NVSDK_NGX_Parameter_SetUI(p, (n + "SubrectWidth").c_str(), w);
        NVSDK_NGX_Parameter_SetUI(p, (n + "SubrectHeight").c_str(), h);
    }
    NgxTuning(p, w, h, intensity, pass);
    // the motion vectors are in uv, the model's scale takes them to pixels
    NVSDK_NGX_Parameter_SetF(p, "DLSSNR.MVecScaleX", float(w));
    NVSDK_NGX_Parameter_SetF(p, "DLSSNR.MVecScaleY", float(h));
    NVSDK_NGX_Parameter_SetI(p, "DLSSNR.DepthInverted", 1);
    NVSDK_NGX_Parameter_SetI(p, "DLSSNR.Reset", reset ? 1 : 0);
    int r = c.evaluate(cl, f.handle, p);
    if (r != NVSDK_NGX_Result_Success) {
        UPSCALER_LOG_FIRST(8, "upscaler: DLSS 5 pass %u failed (0x%08x)", pass + 1, unsigned(r));
        return false;
    }
    return true;
}
#else
bool NgxReady() { return false; }
#endif

// NVIDIA's driver runs DLSS 5 itself (through Streamline's plugin) on an RTX 50 (Blackwell) or newer; on the others its
// model is called directly. Told by the GPU's name: "RTX 5090", "RTX 5060 Laptop GPU", "RTX PRO 6000 Blackwell".
bool DriverRunsNeural(const wchar_t* name) {
    std::wstring n = name ? name : L"";
    if (n.find(L"Blackwell") != std::wstring::npos) return true;
    for (size_t at = n.find(L"RTX "); at != std::wstring::npos; at = n.find(L"RTX ", at + 4)) {
        const wchar_t* d = n.c_str() + at + 4;
        if (iswdigit(d[0]) && iswdigit(d[1]) && iswdigit(d[2]) && iswdigit(d[3]) && !iswdigit(d[4]))
            return std::wcstoul(d, nullptr, 10) >= 5000;
    }
    return false;
}

// the folder with DLSS 5's model: tools\dlss5 as downloaded, or tools\dlss with it dropped in beside DLSS 5's plugin;
// empty when neither has it
fs::path NeuralDir() {
    if (Dlss5Present()) return Dlss5Dir();
    std::error_code ec;
    if (NrPresent(SlDir()) && fs::exists(SlDir() / kNrModel, ec)) return SlDir();
    return {};
}

std::atomic<bool> g_nr_direct_unsigned{false};  // the model called directly is one NVIDIA did not sign

// NEURAL RENDERING where Streamline does not run DLSS 5 (a GPU whose driver does not, or Streamline from tools\dlss):
// its model called directly, at the start or whenever NEURAL RENDERING is picked later; once a session. On the render
// thread.
void StartNeural() {
#if defined(LINKS_NGX)
    if (g_sl.nr || g_ngx.started || g_ngx.failed || !g_nr_device) return;
    fs::path dir = NeuralDir();
    if (dir.empty()) return;
    g_nr_dir = dir;
    g_sl.nr_ngx_tried = true;
    uint64_t pinned = 0;
    for (const WebFile& f : kDlss5Files)
        if (dir == Dlss5Dir() && std::wcscmp(f.name, kNrModel) == 0) pinned = f.bytes;
    g_nr_direct_unsigned = !Signed(dir / kNrModel, pinned);
    LOGR("upscaler: DLSS 5's model is called directly, from %s", dir.string().c_str());
    StartNgx(g_nr_device.Get(), dir);
#endif
}

// ---- the passes ----

const char* kPassHlsl = R"(
cbuffer P : register(b1) { float4 p0; float4 p1; };
Texture2D img : register(t0);
Texture2D<float> depthimg : register(t1);
SamplerState ls : register(s0);
struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };
O vs(uint id : SV_VertexID) {
    O o;
    o.uv = float2((id << 1) & 2, id & 2);
    o.p = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}
// the same size: texel for texel
float4 copy(O i) : SV_Target { return float4(img.Load(int3(i.p.xy, 0)).rgb, 1); }
// another size: filtered
float4 shrink(O i) : SV_Target { return img.SampleLevel(ls, i.uv, 0); }
// the depth buffer's depth (D32 with stencil) alone, for FSR
float depth(O i) : SV_Target { return depthimg.Load(int3(i.p.xy, 0)); }
// where the upscaler should take this frame's colour over its history (DLSS's bias, FSR's reactive mask): the
// overlays the upscaler marks in the motion target's z (0.5 to 0.9, the aim marker and the aiming lines), whose
// motion its vectors may not follow, so they leave no trail of doubles as they move
float reactive(O i) : SV_Target {
    float z = img.Load(int3(i.p.xy, 0)).z;
    return z >= 0.45 && z <= 0.95 ? 0.9 * saturate((z - 0.5) / 0.4 * 3) : 0;
}
// DLSS 5's inputs at the output's size, nearest texel: p0.xy the source's size
float4 upmv(O i) : SV_Target { return float4(img.Load(int3(i.uv * p0.xy, 0)).xy, 0, 0); }
float updepth(O i) : SV_Target { return depthimg.Load(int3(i.uv * p0.xy, 0)); }
)";

// AMBIENT OCCLUSION and REFLECTIONS, over the smaller scene: its colour, its depth (depth_) and the draws' marks (the
// motion target's z)
const char* kLightHlsl = R"(
cbuffer P : register(b1) { float4 p0; float4 p1; };
Texture2D img : register(t0);
Texture2D<float> depthimg : register(t1);
Texture2D aux : register(t2);
SamplerState ls : register(s0);
struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };
O vs(uint id : SV_VertexID) {
    O o;
    o.uv = float2((id << 1) & 2, id & 2);
    o.p = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}
// aux and the effect images: x the light left by the occlusion, y the water's own depth where a draw marked as water
// covers the pixel (the motion target's z and w; the depth buffer there holds the bed under it), 0 elsewhere, z the
// sun's shadow (the ray traced shadows, raytrace.hlsl: 1 shadowed), w how much of the pixel an overlay covers (the
// aim marker, the aim line: the motion target's z, kOverlayMark): neither the occlusion nor the sun's shadow darkens
// that much of it. The 3D grass (z kGrassMark) has no occlusion of its own.
// The camera, p0: the inverse of the projection's x and y scales, then a and b, where the depth buffer's reversed d
// is a view depth of b / (a - d) (an infinite far plane: a 0, b minus the near plane). Nothing drawn is d 0.
static const float kSky = 1e-6;
static const float kSunLeft = 0.6;  // the colour a surface keeps in the ray traced sun's shadow
float2 size() {
    uint w, h;
    depthimg.GetDimensions(w, h);
    return float2(w, h);
}
float rawdepth(int2 q, float2 s) { return depthimg.Load(int3(clamp(q, int2(0, 0), int2(s) - 1), 0)); }
float viewz(float d) { return p0.w / (p0.z - max(d, kSky)); }
float3 viewpos(float2 uv, float d) {
    float z = viewz(d);
    return float3((uv.x * 2 - 1) * p0.x * z, (1 - uv.y * 2) * p0.y * z, z);
}
float2 touv(float3 v) {
    float2 n = v.xy / (p0.xy * v.z);
    return float2(n.x * 0.5 + 0.5, 0.5 - n.y * 0.5);
}
// the surface's normal from its neighbours' depths, on each axis the side nearer in depth (an edge's far side is
// another surface), facing the camera
float3 normalat(int2 q, float3 P, float2 s) {
    float2 uv = (float2(q) + 0.5) / s, px = 1 / s;
    float3 r = viewpos(uv + float2(px.x, 0), rawdepth(q + int2(1, 0), s)) - P;
    float3 l = P - viewpos(uv - float2(px.x, 0), rawdepth(q - int2(1, 0), s));
    float3 dn = viewpos(uv + float2(0, px.y), rawdepth(q + int2(0, 1), s)) - P;
    float3 up = P - viewpos(uv - float2(0, px.y), rawdepth(q - int2(0, 1), s));
    float3 dx = abs(r.z) < abs(l.z) ? r : l;
    float3 dy = abs(dn.z) < abs(up.z) ? dn : up;
    float3 n = cross(dx, dy);
    float len = length(n);
    if (!(len > 1e-12)) return -normalize(P);
    n /= len;
    return dot(n, P) > 0 ? -n : n;
}
// a number from 0 to 1 that changes from pixel to pixel (interleaved gradient noise) and frame to frame
float ign(float2 p, float frame) {
    p += frame * 5.588238;
    return frac(52.9829189 * frac(dot(p, float2(0.06711056, 0.00583715))));
}

// Ambient occlusion: points in a spiral over a disc of the radius about the pixel, each a nearby surface that may
// hide some of the sky from it, by how far it rises over the pixel's surface (the cosine to its normal) and how near
// it is (none at the radius), less a little height (grass tufts and blades, which would darken every patch of grass
// the game draws them on and leave a line where it stops). Each point counts for at most its share, so a pixel buried on all sides darkens by the
// strength and no more. The spiral turns and starts by a 4 by 4 pattern of the pixel's place, the same every frame:
// the blur's 4 pixels across and down take the pattern out, and nothing is left to crawl from frame to frame. Far
// away, where the disc spans only a few pixels, the occlusion fades out rather than stopping at a line. p1: the
// radius in the course's units, the strength, unused, the most pixels the disc may span. Out: the light left (1 none
// hidden; the water none, its bed's occlusion is not its own), the water's depth.
static const int kAoTaps = 12;
static const float kBayer[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
// the motion target's z, the draws' marks: 1 the water, 0.5 to 0.9 an overlay (kOverlayMark), 0.25 the 3D grass
float water(int2 q) {
    float4 m = img.Load(int3(q, 0));
    return m.z > 0.95 ? m.w : 0;
}
float overlay(int2 q) {
    float z = img.Load(int3(q, 0)).z;
    return z >= 0.45 && z <= 0.95 ? saturate((z - 0.5) / 0.4 * 3) : 0;
}
bool grass(int2 q) {
    float z = img.Load(int3(q, 0)).z;
    return z > 0.2 && z < 0.3;
}
float4 ao(O i) : SV_Target {
    float2 s = size();
    int2 q = int2(i.p.xy);
    float tag = water(q), ov = overlay(q);
    float d = rawdepth(q, s);
    if (d <= kSky || tag > 0 || grass(q)) return float4(1, tag, 0, ov);
    float3 P = viewpos((float2(q) + 0.5) / s, d);
    float radius = p1.x, r2 = radius * radius;
    float px = min(radius * s.y * 0.5 / (p0.y * P.z), p1.w);
    float fade = saturate((px - 2) / 6);
    if (fade <= 0) return float4(1, tag, 0, ov);
    float3 N = normalat(q, P, s);
    float bias = 0.3 + 0.0005 * P.z;
    uint2 c = uint2(q) & 3;
    float turn = kBayer[c.y * 4 + c.x] / 16;
    float start = kBayer[c.x * 4 + c.y] / 16;
    float sum = 0;
    [loop] for (int k = 0; k < kAoTaps; k++) {
        float a = (k + start) / kAoTaps;
        float ang = (k + turn) * 2.3999632;  // the golden angle
        float2 o = float2(cos(ang), sin(ang)) * max(a * px, 1.5);
        int2 sq = q + int2(round(o));
        float sd = rawdepth(sq, s);
        if (sd <= kSky) continue;
        float3 v = viewpos((float2(sq) + 0.5) / s, sd) - P;
        float vv = dot(v, v);
        if (vv < 1e-8) continue;
        float rise = (dot(v, N) - bias) * rsqrt(vv);
        sum += saturate(rise) * saturate(1 - vv / r2);
    }
    float A = 1 - saturate(sum / kAoTaps * 3.5) * p1.y * fade;
    return float4(A, tag, 0, ov);
}
// no occlusion, the water and the overlays alone (reflections or the sun without ambient occlusion)
float4 mark(O i) : SV_Target { return float4(1, water(int2(i.p.xy)), 0, overlay(int2(i.p.xy))); }
// the occlusion averaged over 4 pixels along p1.xy (-2 to 1: one turn of ao's pattern), across pixels of about the
// same depth; the mark as it was
float4 aoblur(O i) : SV_Target {
    float2 s = size();
    int2 q = int2(i.p.xy);
    float4 c = img.Load(int3(q, 0));
    float d = rawdepth(q, s);
    if (d <= kSky) return c;
    float z = viewz(d);
    int2 dir = int2(p1.xy);
    float sum = c.x, wsum = 1;
    [unroll] for (int k = -2; k <= 1; k++) {
        if (k == 0) continue;
        int2 sq = clamp(q + dir * k, int2(0, 0), int2(s) - 1);
        float sd = rawdepth(sq, s);
        if (sd <= kSky) continue;
        float w = exp(-abs(viewz(sd) - z) / (0.02 * z + 0.05));
        sum += img.Load(int3(sq, 0)).x * w;
        wsum += w;
    }
    return float4(sum / wsum, c.yzw);
}

float luma(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }

// The scene with both: img the scene's colour, aux the occlusion and mark. p1: the world's up in view space, then 0
// without reflections, or 1 and the frame (the rays' jitter moves each frame, for the upscaler to average). The
// colour is gamma encoded, so the light left is taken to that power. Marked
// surfaces (the water) reflect what the screen shows above them: a ray from the camera bounced off a flat surface
// (the world's up; the water's own picture, its brightness's slope, bends it a little) and walked across the depth
// buffer until it passes behind something, the colour there mixed in by the Fresnel term. Rays that leave the screen
// or find only the sky leave the water as the game drew it (its own sky reflection).
float4 shade(O i, int show) {
    float2 s = size();
    int2 q = int2(i.p.xy);
    float4 col = img.Load(int3(q, 0));
    float4 am = aux.Load(int3(q, 0));
    // an overlay as the game drew it
    float lit = saturate(am.w);
    float A = lerp(saturate(am.x), 1, lit), sh = saturate(am.z) * (1 - lit);
    if (show == 1) return float4(A.xxx, 1);
    if (show == 3) return float4((1 - sh).xxx, 1);
    col.rgb *= pow(A, 0.4545);
    // in the sun's shadow: the light the game's own shadows leave (its colours are gamma encoded)
    col.rgb *= lerp(1, kSunLeft, sh);
    if (p1.w > 0 && am.y > kSky) {
        // from the water's surface, not the bed the depth buffer holds under it
        float2 uv = (float2(q) + 0.5) / s;
        float3 P = viewpos(uv, am.y);
        float3 V = normalize(P);
        float3 N = normalize(p1.xyz);
        float3 R = reflect(V, N);
        float2 ripple = float2(luma(img.Load(int3(clamp(q + int2(1, 0), int2(0, 0), int2(s) - 1), 0)).rgb) -
                                   luma(img.Load(int3(clamp(q - int2(1, 0), int2(0, 0), int2(s) - 1), 0)).rgb),
                               luma(img.Load(int3(clamp(q + int2(0, 1), int2(0, 0), int2(s) - 1), 0)).rgb) -
                                   luma(img.Load(int3(clamp(q - int2(0, 1), int2(0, 0), int2(s) - 1), 0)).rgb));
        if (R.z > 0.01) {
            // the ray to far away, the part of it on the screen; its depth's inverse goes straight across the screen
            float3 E = P + R * 4000;
            float2 su = uv, eu = touv(E), du = eu - su;
            float sz = 1 / P.z, ez = 1 / E.z;
            float tmax = 1;
            [unroll] for (int ax = 0; ax < 2; ax++) {
                if (du[ax] > 0) tmax = min(tmax, (1 - su[ax]) / du[ax]);
                else if (du[ax] < 0) tmax = min(tmax, -su[ax] / du[ax]);
            }
            float jit = ign(i.p.xy, p1.w);
            float prev = 0, prevz = P.z, hit = -1;
            const int kSteps = 48;
            [loop] for (int k = 1; k <= kSteps; k++) {
                float f = (k - 1 + jit) / kSteps;
                float t = tmax * f * f;  // closer steps near the water
                float2 u = lerp(su, eu, t);
                float rz = 1 / lerp(sz, ez, t);
                float sd = rawdepth(int2(u * s), s);
                // a hit: the ray behind a surface, near it or having passed through it since the last step; the
                // first few pixels are the water itself
                if (sd > kSky && length((u - su) * s) > 2.5) {
                    float zs = viewz(sd), diff = rz - zs;
                    if (diff > 0 && (diff < 0.05 * rz + 0.5 || zs > prevz)) {
                        float lo = prev, hi = t;
                        [unroll] for (int b = 0; b < 5; b++) {
                            float m = (lo + hi) * 0.5;
                            float2 mu = lerp(su, eu, m);
                            float mz = 1 / lerp(sz, ez, m);
                            float md = rawdepth(int2(mu * s), s);
                            if (md > kSky && mz > viewz(md)) hi = m;
                            else lo = m;
                        }
                        hit = hi;
                        break;
                    }
                }
                prev = t;
                prevz = rz;
            }
            if (hit >= 0) {
                float2 u = lerp(su, eu, hit) + ripple * 24 / s;
                float edge = saturate(min(min(u.x, 1 - u.x), min(u.y, 1 - u.y)) / 0.15);
                float fresnel = 0.04 + 0.96 * pow(1 - saturate(dot(-V, N)), 5);
                float w = edge * saturate(R.z * 4) * saturate(fresnel * 1.5);
                float3 r = img.SampleLevel(ls, saturate(u), 0).rgb;
                col.rgb = lerp(col.rgb, r, w);
            }
        }
    }
    if (show == 2 && am.y > kSky) col.rgb = lerp(col.rgb, float3(1, 0.1, 0.1), 0.45);
    return col;
}
float4 light(O i) : SV_Target { return shade(i, 0); }
float4 lightao(O i) : SV_Target { return shade(i, 1); }
float4 lightmark(O i) : SV_Target { return shade(i, 2); }
float4 lightsun(O i) : SV_Target { return shade(i, 3); }
)";

// AMBIENT OCCLUSION's levels (screen space): how much a pixel buried on all sides darkens, and SHOW, the occlusion
// drawn alone
struct Occlusion {
    const char* name;
    float strength;
    bool show;
};
const Occlusion kOcclusion[] = {{"OFF", 0.0f, false}, {"LOW", 0.6f, false}, {"HIGH", 1.0f, false}, {"SHOW", 1.0f, true}};
constexpr uint32_t kOcclusionCount = sizeof(kOcclusion) / sizeof(kOcclusion[0]);
constexpr uint32_t kOcclusionFallback = 2;  // HIGH, in a frame RAY TRACED AO could not trace
// RAY TRACED AO's levels (raytrace.cpp): full pixels to each traced one across (4 a quarter of the resolution across
// and down), the rays per traced pixel (with the 4 by 4 pattern, 16 times that many directions over each 16 pixels),
// and SHOW (ULTRA's occlusion drawn alone). It takes AMBIENT OCCLUSION's place
struct RtOcclusion {
    const char* name;
    uint32_t scale;
    float rays;
    bool show;
};
const RtOcclusion kRtOcclusion[] = {{"OFF", 0, 0, false},  {"LOW", 4, 2, false},   {"MEDIUM", 2, 2, false},
                                    {"HIGH", 1, 2, false}, {"ULTRA", 1, 4, false}, {"SHOW", 1, 4, true}};
constexpr uint32_t kRtOcclusionCount = sizeof(kRtOcclusion) / sizeof(kRtOcclusion[0]);
// how far its rays reach (about five feet), its strength, and the furthest view depth it shades (fading over the
// last quarter)
constexpr float kRtOcclusionReach = 5.0f, kRtOcclusionStrength = 1.0f, kRtOcclusionFar = 800.0f;
// RayCullMargin's: with RAY TRACED AO alone its reach and a little more. With RAY TRACED SHADOWS the course's culling
// keeps, besides, whatever shadows into the view along the sun (RaySun), so theirs is small too; until the game has
// drawn its shadow map (no sun yet) a wide one, about as far as a tall tree's shadow falls at a low sun (an 80 foot
// tree's is about 140 feet at 30 degrees up)
constexpr float kRtOcclusionCullMargin = 10.0f, kRtShadowCullMargin = 20.0f, kRtShadowNoSunMargin = 150.0f;
// RAY TRACED SHADOWS: the sun's shadow from everything the scene drew, over the whole course, the game's own shadow
// map (the golfer's shadow) lit while they run. The levels trade the shadows' definition for speed, as RAY TRACED
// AO's do: the rays at a quarter, half or the full resolution across, so many a pixel, then averaged up to the full
// resolution over 4 by 4 or 2 by 2 of their pixels. LOW (a quarter across, 2 rays, 2 by 2: an 8 pixel footprint,
// soft), MEDIUM (a half, 2 rays, 4 by 4: 8 pixels, smoother), HIGH (full, 2 rays, 4 by 4: 4 pixels), ULTRA (full, 4
// rays, 2 by 2: 2 pixels, the sharpest edges). SHOW is ULTRA's shadow alone (white lit)
struct RtShadow {
    const char* name;
    uint32_t scale;      // full pixels to a ray pixel across
    float rays;          // a ray pixel's
    uint32_t footprint;  // the resolve's, in ray pixels across: 4 or 2
    bool show;
    float leaf_mip;      // the mip level the rays read a leaf's alpha at (raytrace.hlsl Solid): finer leaves higher up
    float leaf_ref;      // ...and the share of its alpha test's reference a texel needs there
};
const RtShadow kRtShadow[] = {{"OFF", 0, 0, 4, false, 2, 0.75f},  {"LOW", 4, 2, 2, false, 2, 0.75f},
                              {"MEDIUM", 2, 2, 4, false, 2, 0.75f}, {"HIGH", 2, 4, 2, false, 1, 0.85f},
                              {"ULTRA", 1, 4, 2, false, 0, 1.0f},   {"SHOW", 1, 4, 2, true, 0, 1.0f}};
// HIGH was ULTRA's resolution with 2 rays (4 times MEDIUM's ray pixels: on a course of trees 55 fps to MEDIUM's 111,
// 2026-12-10); now MEDIUM's resolution with ULTRA's 4 rays and smaller footprint, about twice MEDIUM's cost
constexpr uint32_t kRtShadowCount = sizeof(kRtShadow) / sizeof(kRtShadow[0]);
constexpr float kSunCone = 0.0105f;  // the tangent of the sun's spread (0.6 degrees): soft edges
// how far around a pixel the occlusion looks, in the course's units (about a foot), and at most how much of the
// screen's height that may span up close (wider, its 12 samples spread too thin: blotches on the golfer). It leaves
// out the first 0.3 units of height over a surface (the shader's bias): grass tufts
constexpr float kOcclusionRadius = 2.0f, kOcclusionMaxScreen = 0.05f;
const char* const kReflectionNames[] = {"OFF", "WATER", "SHOW WATER"};
constexpr uint32_t kReflectionCount = 3, kReflectionShow = 2;
constexpr float kWaterMark = 1.0f;  // a water draw's DrawConstants::ext.w
// an overlay's: a scene draw with a vertex shader the HUD draws with (the aim marker, a ring laid on the ground), or
// one without a texture or a vertex shader of its own, blended (the game's aiming lines): the lighting effects leave
// it as the game drew it, and the rays pass it. A see-through draw laid over the course (blended by its alpha,
// writing no depth: the aim line's ribbon) marks -kOverlayAlpha: the pixel shader writes 0.5 plus that times its
// alpha (gpu/shaders.cpp; the motion target blends its z by the largest, so the course under it keeps its own), and
// the lighting leaves that share of the pixel as drawn, all of it from an alpha of a third. Between the 3D grass's and
// the water's.
constexpr float kOverlayMark = 0.9f, kOverlayAlpha = 0.4f;
// the 3D grass's blades (the title marks their draws, State::title_mark kTitleGrass): no ambient occlusion of their
// own, and they cast neither it nor the sun's shadow (they are left out of the rays), as they would speckle every
// patch of grass; the sun's shadows from all else still fall on them
constexpr float kGrassMark = 0.25f;
constexpr uint32_t kTitleGrass = 1;
constexpr size_t kHudShaders = 32;  // the HUD's vertex shaders remembered
// the effect images: the light the occlusion leaves, and the water's own depth (a depth buffer value, so 32 bits)
constexpr DXGI_FORMAT kEffectFormat = DXGI_FORMAT_R32G32B32A32_FLOAT;  // and the sun's shadow (z)

// NEURAL RENDERING's strengths: DLSS 5's intensity
struct Neural {
    const char* name;
    float strength;
};
const Neural kNeural[] = {{"OFF", 0.0f}, {"LOW", 0.33f}, {"MEDIUM", 0.66f}, {"HIGH", 1.0f}};
constexpr uint32_t kNeuralCount = sizeof(kNeural) / sizeof(kNeural[0]);
constexpr uint32_t kNeuralPassCount = 3;  // NEURAL PASSES: 1 to 3

// a frame's progress through its scene
enum Phase { kNone, kScene, kDone };

// targets_ key bit of the scene's smaller copies: above a surface's address (bits 1 to 32), below the sizes of a
// smaller depth surface (from 34)
constexpr uint64_t kLowKey = 1ull << 33;


// the camera FSR is told of: it weighs depth differences by them; the course's units are about a foot
constexpr float kCameraNear = 0.5f, kCameraFar = 30000.0f, kCameraFov = 0.9f, kMetres = 0.3048f;

uint32_t Virtual(uint32_t physical) { return mem::VirtualFromPhysical(physical); }

class Upscaler final : public gpu::Extension {
public:
    void Device(ID3D12Device* dev, IDXGIAdapter1* adapter, ComPtr<IDXGIFactory4>& factory) override;
    bool Settings() override;
    bool Remakes(uint64_t key, const gpu::Target&) override { return key & kLowKey; }  // only the scene's copies
    void Reset(gpu::Context& c) override;
    bool TargetKey(const gpu::Surface& s, bool depth, uint64_t& key) override;
    void MakeTarget(const gpu::Surface&, bool depth, uint32_t, uint32_t, float& scale, DXGI_FORMAT&) override;
    void BeginDraw(const gpu::State& s) override {
        pending_ = SceneOp(s, s.rs[gpu::kRsZEnable] || s.rs[gpu::kRsStencilEnable], false);
        mark_ = 0;
        water_ = overlay_ = grass_ = false;
        // The title's laid down shadows (the pole's and the flag's, long across the green): see-through, no depth
        // test, kept off themselves by the stencil (drawn where it isn't the reference, then set to it). The sun's
        // rays shadow the pin themselves, so while they run these are left out, or the pole's shadow falls twice.
        // They come after the aiming aids, so this is before the scene's own test.
        if (sun_ran_ && PlanarShadow(s)) {
            skip_ = true;
            rt_decals_++;
            return;
        }
        if (!pending_) {
            if (!s.rt.data && s.zs.data) ShadowPass(s);
            else Hud(s);
            return;
        }
        uint32_t water = Water(s);
        water_ = water != 0;
        if (water && g_reflections % kReflectionCount) mark_ = kWaterMark;
        bool blended = s.simple[gpu::kMBlendEnable >> 2] != 0, zwrite = s.simple[gpu::kMZWriteEnable >> 2] != 0;
        // The shadow at the pin's foot: the game lays a dark see-through disc on the green round the hole (fixed
        // function, no texture, no depth written, sloped depth bias). The sun's rays shadow the pin themselves, so
        // while they run it is left out (it fell beside theirs, softer); without them it is drawn as the game draws
        // it, with the course. The pole's and the flag's long shadows come later, after the aiming aids, over the
        // stencil the course wrote (CopyDepth carries it to the full size depth buffer).
        if (blended && !zwrite && !s.textures[0] && !(s.vs_handle & 1)) {
            if (sun_ran_) {
                skip_ = true;
                rt_decals_++;
                return;
            }
        }
        overlay_ = !water && (((s.vs_handle & 1) && std::find(hud_vs_.begin(), hud_vs_.begin() + hud_vs_count_,
                                                              s.vs_handle) != hud_vs_.begin() + hud_vs_count_) ||
                              (blended && zwrite && !s.textures[0]));
        // The game draws its aiming aids last, after all of the course (and after the pin's shadow): the target
        // pole, the pin marker. The first of them ends the scene early, as the HUD's first draw would: the scene goes through the
        // upscaler, and they are drawn after it, at the full size over its depth (Bound), as the 3D drawn after the
        // HUD is. The upscaler never sees them move, so they leave no trail; DLSS's own presets now take no mask
        // that would tell it to (FSR's reactive mask, below, still covers what is left).
        if (overlay_ && begun_ && phase_ == kScene) {
            hud_ = resumed_ = true;
            pending_ = overlay_ = water_ = false;
            mark_ = 0;
            rt_late_++;
            return;
        }
        grass_ = !water && !overlay_ && s.title_mark == kTitleGrass;
        if (overlay_) {
            mark_ = kOverlayMark;
            rt_overlays_++;
        } else if (grass_) {
            mark_ = kGrassMark;
            rt_grass_++;
        } else if (!water && blended && !zwrite && s.textures[0] &&
                   s.simple[gpu::kMSrcBlend >> 2] == 0x302) {  // D3DBLEND_SRCALPHA
            mark_ = -kOverlayAlpha;
            rt_seethrough_++;
        }
        Survey(s, water);
        Camera(s);
    }
    void BeginClear(const gpu::State& s, uint32_t flags) override {
        pending_ = SceneOp(s, flags & (gpu::kClearZ | gpu::kClearStencil), flags & gpu::kClearTarget);
    }
    bool Skips() override { return skip_; }
    void EndDraw() override {
        pending_ = skip_ = false;
        water_ = overlay_ = grass_ = false;
        mark_ = 0;
    }
    // the draw's mark: water or an overlay to the motion target's z (gpu/ext.h kMotionFormat); the vertex registers
    // are left as the title set them, so a draw with the last one's reuses their upload
    void Constants(float (*)[4], float* ext, const gpu::Target*, uint32_t) override { ext[3] = mark_; }
    bool EditsVertexConstants() const override { return false; }
    // RAY TRACED SHADOWS in place of the game's shadow map (the golfer's shadow), while they run
    bool ShadowMapsLit() override { return sun_ran_; }
    bool Blank(const gpu::TextureDesc& d) override { return sun_ran_ && BakedShadows(d); }
    // RAY TRACED: the scene's draws that lay down solid surfaces streamed out for the rays (rt::Scene)
    bool Stream(const gpu::State& s, uint32_t triangles, uint32_t& coords) override;
    void StreamTarget(gpu::Context& c, uint32_t views, D3D12_STREAM_OUTPUT_BUFFER_VIEW& out) override {
        rt_.Target(c, views, out);
    }
    bool Bound(gpu::Context& c, const gpu::State& s, gpu::Target* rt, gpu::Target* ds, bool) override;
    void Sample(uint32_t data, bool depth, int, uint64_t& key, float& k, bool&) override;
    bool Motion(const gpu::Target* rt, float* jitter, float& mip_bias, float& cutout_bias,
                D3D12_CPU_DESCRIPTOR_HANDLE& rtv) override;
    bool Antialiased() const override { return mode_ && upscaled_; }
    void Present(gpu::Context& c, gpu::Target* front) override;
    // FRAME GENERATION
    bool SwapChain(IDXGIFactory4* factory, ID3D12CommandQueue* queue, HWND hwnd, DXGI_SWAP_CHAIN_DESC1& desc,
                   ComPtr<IDXGISwapChain1>& out) override;
    bool SwapChainStale() override;
    void SwapChainGoing() override;
    ID3D12Resource* HudLess(DXGI_FORMAT& fmt) override;
    void Swap(gpu::Context& c, ID3D12Resource* bb, ID3D12Resource* hudless, const uint32_t rect[4]) override;
    void Presenting(bool after) override;

private:
    // what the scene's draws are made of, for the lighting effects to come (ambient occlusion, reflections, ray
    // traced shadows): logged a few times a session
    struct SceneSurvey {
        uint32_t draws = 0, program = 0, fixed = 0, lit = 0, zbuf = 0, wbuf = 0, blended = 0, alphatest = 0;
        uint32_t water_cube = 0, water_bump = 0, water_blended = 0, water_zwrite = 0;
        bool water_seen = false;
        std::string water_first;  // the first water draw's textures and states
        bool fixed_seen = false, program_seen = false, lit_seen = false;
        std::array<float, 16> proj{}, view{}, prog_proj{}, prog_view{};
        float zscale = 0;
        // the draws into a depth target without a colour target (the golfer's shadow map), for the sun's direction
        uint32_t shadow = 0;
        bool shadow_seen = false;
        uint32_t shadow_program = 0;
        std::array<float, 16> shadow_proj{}, shadow_view{};
        std::array<std::array<float, 4>, 16> shadow_c{};  // its vertex constants c0 to c15
        uint32_t light_enable = 0;
        std::array<std::array<uint32_t, 26>, 8> lights{};
    };
    void Survey(const gpu::State& s, uint32_t water);
    void SurveyShadow(const gpu::State& s);
    void ShadowPass(const gpu::State& s);
    // a shadow laid over the course the old way: blended, no depth test, the stencil test not equal and its pass
    // writing the reference (each pixel darkened once)
    static bool PlanarShadow(const gpu::State& s) {
        constexpr uint32_t kNotEqual = 0x205, kReplace = 0x1E01;  // the NV2A's (GL's) values
        return s.rs[gpu::kRsStencilEnable] && !s.rs[gpu::kRsZEnable] && s.simple[gpu::kMBlendEnable >> 2] &&
               s.simple[gpu::kMStencilFunc >> 2] == kNotEqual && s.simple[gpu::kMStencilPass >> 2] == kReplace;
    }
    void LogSurvey();
    // what marks a scene draw as water: 1 it reads a cube map, 2 it bump maps a texture (its pixel shader's stage
    // modes); 0 neither
    uint32_t Water(const gpu::State& s) const;
    // the course's baked sun shadows: a big square DXT1 texture of grey only, mostly white (lit) with the trees',
    // buildings' and the pin's shadows black, laid over the course from above by the terrain, the trees and the
    // green's shadow pass. Kept by address, with a signature of its bytes for when a new hole loads over it.
    bool BakedShadows(const gpu::TextureDesc& d);
    struct Baked {
        uint64_t sig = 0;
        bool yes = false;
    };
    std::unordered_map<uint32_t, Baked> baked_;
    // a draw into the front buffer without a depth buffer (the HUD's): its vertex shader remembered, so a scene draw
    // with it is known for an overlay
    void Hud(const gpu::State& s);
    std::array<uint32_t, kHudShaders> hud_vs_{};
    size_t hud_vs_count_ = 0;
    bool overlay_ = false;  // this draw is an overlay (kOverlayMark)
    bool grass_ = false;    // this draw is the 3D grass (kGrassMark)
    bool skip_ = false;     // this draw is left out (the pin's shadow while the sun's rays run)

    // the camera the scene was drawn with: the projection (and its view) most of its depth writing draws had
    struct CameraSeen {
        std::array<float, 16> proj{}, view{};
        uint32_t draws = 0;
    };
    void Camera(const gpu::State& s);
    std::array<CameraSeen, 4> cameras_{};
    float mark_ = 0;      // this draw's (Constants)
    bool water_ = false;  // this draw is the water's (Water)
    // towards the sun in the world, from the game's shadow map pass (its camera looks along the sunlight), kept from the
    // last frame it drew
    float sun_world_[3] = {};
    bool sun_seen_ = false, sun_logged_ = false;
    bool sun_ran_ = false;  // RAY TRACED SHADOWS ran on the last frame: the game's shadow map is lit
    bool sun_level_logged_[8] = {};  // RAY TRACED SHADOWS' level, by index: its sizes logged
    rt::Scene rt_;
    bool rt_on_ = false;  // this frame's scene draws stream out (a RAY TRACED level, ray tracing available)
    uint64_t frames_ = 0;
    uint32_t rt_ran_ = 0, rt_draws_ = 0, rt_triangles_ = 0, rt_dropped_ = 0;  // since the last survey
    // the draws streamed since the last survey: alpha tested by one stage's texture, by more than one (or a read
    // the rays cannot make) or by none (both solid to the rays), not alpha tested; the overlays left out
    uint32_t rt_alpha_ = 0, rt_mixed_ = 0, rt_solid_ = 0, rt_plain_ = 0, rt_overlays_ = 0, rt_seethrough_ = 0,
             rt_grass_ = 0, rt_late_ = 0, rt_decals_ = 0,  // the scenes the aiming aids ended early; the pin's
                                                           // shadows left out
             rt_stencilled_ = 0;                           // draws kept to part of their area by the stencil
    std::vector<std::pair<uint32_t, uint32_t>> rt_alpha_formats_;  // the survey: alpha tested draws by texture format
    bool rt_logged_ = false;
    // AMBIENT OCCLUSION and REFLECTIONS over the smaller scene, before the upscaler: the occlusion and the marks in
    // effect_, blurred through effect2_
    void Effects(gpu::Context& c, uint32_t rw, uint32_t rh);
    bool effects_logged_ = false;
    uint32_t effects_ran_ = 0, effects_skipped_ = 0;  // frames since the last survey
    SceneSurvey survey_;
    uint32_t surveys_logged_ = 0;
    uint64_t survey_at_ = 0;

    struct Image {
        ComPtr<ID3D12Resource> res;
        D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
        uint32_t w = 0, h = 0;
    };
    bool SceneOp(const gpu::State& s, bool depth, bool colour_clear);
    bool BeginScene(gpu::Context& c);
    bool EnsureImage(gpu::Context& c, Image& im, DXGI_FORMAT fmt, uint32_t w, uint32_t h, bool rtv, uint32_t view,
                     bool uav = false);
    bool EnsureContext(uint32_t w, uint32_t h);
    void DestroyContext();
    void Upscale(gpu::Context& c, gpu::Target& full);
    bool DispatchFsr(gpu::Context& c, gpu::Target& full, uint32_t rw, uint32_t rh, float ms);
    bool DispatchDlss(gpu::Context& c, gpu::Target& full, uint32_t rw, uint32_t rh);
    sl::FrameToken* FrameToken();
    void SlConstants(sl::Constants& k, uint32_t w, uint32_t h, bool jitter) const;
    bool Neural(gpu::Context& c, gpu::Target& full, uint32_t rw, uint32_t rh);
    bool NeuralPass(gpu::Context& c, uint32_t pass, Image& in, Image& out, uint32_t w, uint32_t h, uint32_t level);
    void Fallback(gpu::Context& c, gpu::Target& full);
    D3D12_CPU_DESCRIPTOR_HANDLE Rtv(uint32_t i) const {
        D3D12_CPU_DESCRIPTOR_HANDLE h = rtv_heap_->GetCPUDescriptorHandleForHeapStart();
        h.ptr += size_t(i) * rtv_inc_;
        return h;
    }

    Ffx ffx_;
    bool load_tried_ = false;
    bool broken_ = false;  // FSR failed: off until the next start
    uint32_t mode_ = 0;    // as running: 0 until its upscaler is ready
    Tech tech_ = kOff;
    float ratio_ = 1;
    ID3D12Device* dev_ = nullptr;
    uint32_t guest_w_ = 640, guest_h_ = 480;

    // FSR's context and what it was made for
    ffxContext ctx_ = nullptr;
    uint32_t ctx_w_ = 0, ctx_h_ = 0;
    bool reset_history_ = true;
    std::chrono::steady_clock::time_point last_upscale_ = std::chrono::steady_clock::now();
    uint32_t failures_ = 0;

    // DLSS's options as last set, and whether it made its resources
    uint32_t dlss_w_ = 0, dlss_h_ = 0;
    sl::DLSSMode dlss_mode_ = sl::DLSSMode::eOff;
    bool dlss_used_ = false;

    // this frame
    Phase phase_ = kNone;
    bool pending_ = false;   // the draw or clear under way is the scene's: its targets are the smaller copies
    bool making_low_ = false;  // TargetKey to MakeTarget: the target being made is a smaller copy
    bool begun_ = false;     // the scene's first draw was bound
    bool cleared_colour_ = false;
    bool touched_full_ = false;  // a back buffer was drawn or cleared at full size before the scene
    bool hud_ = false;           // a draw into the scene's back buffer without depth: the scene is over
    bool resumed_ = false;       // ...and a scene draw came after it
    bool depth_copied_ = false;  // the scene's depth brought up to the back buffer's size for it
    bool upscaled_now_ = false;  // this frame's scene went through FSR
    bool upscaled_ = false;      // the frame being presented did (Antialiased)
    uint32_t scene_rt_ = 0, scene_zs_ = 0;  // the back buffer and depth buffer, virtual addresses
    gpu::Target* low_rt_ = nullptr;
    gpu::Target* low_ds_ = nullptr;

    // back buffers: what was presented, and its target at full size
    std::unordered_map<uint32_t, gpu::Target*> fronts_;

    // the jitter: FSR's sequence (DLSS's the same Halton 2, 3), in render pixels and in clip units
    int32_t jitter_index_ = 0;
    uint32_t stipple_frame_ = 0;  // counts frames: the stipple's shift (Motion), the AO's and reflections' noise
    // Motion's, worked out when its inputs change (once a frame at most)
    float motion_ratio_ = -1, motion_mip_bias_ = 0, motion_cutout_bias_ = 0, motion_stipple_shift_[2] = {};
    uint32_t motion_stipple_ = ~0u;
    bool motion_upscaled_ = false;
    float jitter_px_[2] = {};
    float jitter_clip_[2] = {};

    // the motion vectors and FSR's depth at the scene's size, FSR's output at the back buffer's
    ComPtr<ID3D12DescriptorHeap> rtv_heap_;  // kRtvMotion to kRtvEffect2
    uint32_t rtv_inc_ = 0;
    static constexpr uint32_t kRtvMotion = 0, kRtvDepth = 1, kRtvMotionFull = 2, kRtvDepthFull = 3, kRtvEffect = 4,
                              kRtvEffect2 = 5, kRtvReactive = 6, kRtvCount = 7;
    Image motion_, depth_, out_;
    Image reactive_;           // the overlays, for the upscaler to take as they are now (kPassHlsl reactive)
    bool reactive_ok_ = false;  // made this frame
    // DLSS 5: its motion vectors and depth at the output's size, its output
    Image motion_full_, depth_full_, neural_, neural2_;
    // AMBIENT OCCLUSION and REFLECTIONS: the occlusion and the marks (Effects), and the blur's other half
    Image effect_, effect2_;
    Image rt_raw_, rt_sun_;  // the rays of RAY TRACED AO (at its resolution) and of the sun
    Image* neural_result_ = nullptr;  // the image the last pass wrote
    sl::FrameToken* token_ = nullptr;  // Streamline's for this frame, once asked for
    bool constants_set_ = false;       // ...and its constants were set (a second set for one frame is an error)
    uint32_t neural_failures_ = 0;
    bool neural_ran_ = false;  // DLSS 5 has run once this session (no falling back after)
    uint32_t neural_set_[3] = {};  // the strength each pass's Streamline viewport was last given (0 none yet)
    uint32_t neural_passes_ = 0;    // the passes run last frame

    // FRAME GENERATION. The scene as Upscale left it, for the frames generated after it: its picture (the
    // upscaler's or DLSS 5's, at the front buffer target's size), its size, jitter, time and whether its history
    // began again; the frame being shown's, from Present to the swap
    struct FgScene {
        ID3D12Resource* pic = nullptr;
        uint32_t rw = 0, rh = 0;
        float jitter[2] = {};
        float ms = 16.7f;
        bool reset = true;
    };
    bool FgActive() const;
    bool SwapFsr(gpu::Context& c, ID3D12Resource* bb, ID3D12Resource* hudless, const uint32_t rect[4], bool on);
    bool EnsureFsrFg(uint32_t dw, uint32_t dh, uint32_t rw, uint32_t rh);
    void DestroyFsrFg();
    static ffxReturnCode_t FsrGenerate(ffxDispatchDescFrameGeneration* params, void* self);
    bool SwapDlss(gpu::Context& c, ID3D12Resource* hudless, const uint32_t rect[4], bool on);
    void Marker(sl::PCLMarker m);
    FgScene fg_now_, fg_shown_;
    // FSR's: its swap chain (the backend holds the reference) and the context that generates
    ffxContext fg_swap_ctx_ = nullptr;
    IDXGISwapChain4* fg_swap_ = nullptr;
    ffxContext fg_ctx_ = nullptr;
    uint32_t fg_dw_ = 0, fg_dh_ = 0, fg_mw_ = 0, fg_mh_ = 0;  // the back buffer and the largest scene it takes
    uint64_t fg_frame_ = 0;  // each swap's, one more each time
    uint32_t fg_failures_ = 0;
    bool fg_on_ = false;     // generated at the last swap
    uint32_t fg_toggles_ = 0;
    // DLSS's: its mode as last set, and whether it made its resources since it was picked
    bool dlssg_set_ = false, dlssg_on_ = false, dlssg_used_ = false;
    uint64_t dlssg_checked_ = 0;
    static constexpr uint32_t kReflexHold = 60;  // presents Reflex stays on after DLSS's frame generation goes off
    uint32_t reflex_hold_ = 0;
    uint32_t fg_looked_ = ~0u;     // the FRAME GENERATION pick Settings last saw
    bool fsr_fg_ready_ = false;    // FSR's frame generation files are there (looked for at most every two seconds)
    uint64_t fsr_fg_checked_ = 0;
    uint64_t neural_looked_ = 0;   // when NEURAL RENDERING's files were last looked for
    uint64_t fsr_looked_ = 0;      // when FSR's DLLs were last looked for (Settings), and the download's state then
    int fsr_fetch_seen_ = -1;
    // XBE_RT_BISECT (a diagnosis): the rays leave out one vertex shader's draws at a time, to find which lays down
    // what they should not meet; and rt::Scene's check of each draw's streamed vertices
    static bool Bisecting() {
        static const bool on = std::getenv("XBE_RT_BISECT") != nullptr;
        return on;
    }
    void BisectKeys();
    std::vector<std::pair<uint32_t, uint32_t>> rt_vs_now_, rt_vs_last_;  // each vertex shader's streamed draws
    uint32_t rt_skip_vs_ = 0;
    int rt_skip_at_ = -1;
    bool f4_down_ = false, f5_down_ = false;
};

uint32_t g_logged_mode = ~0u;

// the device is made: its GPU's vendor, and Streamline started when DLSS was downloaded and the GPU is NVIDIA's
void Upscaler::Device(ID3D12Device* dev, IDXGIAdapter1* adapter, ComPtr<IDXGIFactory4>& factory) {
    g_rt_device = dev;
    LUID luid = dev->GetAdapterLuid();
    DXGI_ADAPTER_DESC1 ad{};
    ComPtr<IDXGIAdapter1> found;
    if (adapter) {
        adapter->GetDesc1(&ad);
    } else {
        ComPtr<IDXGIFactory4> f4 = factory;
        if (f4 && SUCCEEDED(f4->EnumAdapterByLuid(luid, IID_PPV_ARGS(&found)))) found->GetDesc1(&ad);
    }
    g_vendor = ad.VendorId;
    if (ad.VendorId != kNvidia) return;
    // the driver's version, as NVIDIA numbers it (the user-mode driver's 32.0.15.6614 is 566.14)
    IDXGIAdapter1* a = adapter ? adapter : found.Get();
    LARGE_INTEGER umd{};
    if (a && SUCCEEDED(a->CheckInterfaceSupport(__uuidof(IDXGIDevice), &umd))) {
        uint32_t nv = (HIWORD(umd.LowPart) % 10) * 10000 + LOWORD(umd.LowPart);
        LOGR("upscaler: NVIDIA driver %u.%02u", nv / 100, nv % 100);
    }
    LOGR("upscaler: GPU %s", Narrow(ad.Description).c_str());
    // The one DLSS downloaded, with DLSS's frame generation, so NEURAL RENDERING and FRAME GENERATION can both be
    // picked at any time; DLSS 5's own Streamline (tools\dlss5, without frame generation) only where NVIDIA's driver
    // runs DLSS 5 and NEURAL RENDERING is on at the start, or where it is the only Streamline there. Elsewhere DLSS 5's
    // model is called directly whenever NEURAL RENDERING is picked (StartNeural).
    bool neural = g_neural % kNeuralCount;
    bool driver = DriverRunsNeural(ad.Description);
    fs::path dir = neural && Dlss5Present() && (driver || !SlPresent()) ? Dlss5Dir() : SlDir();
    if (dir == Dlss5Dir() || SlPresent()) StartStreamline(dev, luid, factory, dir);
    g_nr_device = dev;
    if (NrPresent(dir)) g_nr_dir = dir;  // the driver's route's fallback (Neural)
    if (!neural) return;
    if (g_sl.nr) {
        LOGR("upscaler: DLSS 5 runs through Streamline and NVIDIA's driver, which offers it on this GPU");
        return;
    }
    if (!driver) LOGR("upscaler: NVIDIA's driver does not offer DLSS 5 on this GPU; the model is called directly");
    StartNeural();
}

// XBE_RT_BISECT: F4 leaves the next of the last frame's vertex shaders out of the rays (only it), F5 brings them all
// back; each step is logged. The game's window has to be in front.
void Upscaler::BisectKeys() {
    rt_.Check(true);
    bool front = GetForegroundWindow() == static_cast<HWND>(app::Window());
    bool f4 = front && (GetAsyncKeyState(VK_F4) & 0x8000), f5 = front && (GetAsyncKeyState(VK_F5) & 0x8000);
    if (f4 && !f4_down_ && !rt_vs_last_.empty()) {
        rt_skip_at_ = (rt_skip_at_ + 1) % int(rt_vs_last_.size());
        rt_skip_vs_ = rt_vs_last_[size_t(rt_skip_at_)].first;
        LOGR("raytrace bisect: step %d of %zu, the rays leave out vertex shader %08X (%u draws last frame)",
             rt_skip_at_ + 1, rt_vs_last_.size(), rt_skip_vs_, rt_vs_last_[size_t(rt_skip_at_)].second);
    }
    if (f5 && !f5_down_) {
        rt_skip_at_ = -1;
        rt_skip_vs_ = 0;
        LOGR("raytrace bisect: every draw back in the rays");
    }
    f4_down_ = f4;
    f5_down_ = f5;
}

bool Upscaler::Settings() {
    if (Bisecting()) BisectKeys();
    uint32_t want = g_upscaler % kModeCount;
    Tech tech = kModes[want].tech;
    bool ready = false;
    if (tech == kFsr) {
        // the DLLs looked for at most every two seconds while they are missing (and not while they download)
        uint64_t now = GetTickCount64();
        int fetch = g_fetch.load();
        if (!ffx_.create && !load_tried_ && !broken_ && fetch != kFetchRunning &&
            (now - fsr_looked_ > 2000 || fetch != fsr_fetch_seen_)) {
            fsr_looked_ = now;
            fsr_fetch_seen_ = fetch;
            if (DllsPresent()) {
                load_tried_ = true;
                // with frame generation's DLL when it is there, so FRAME GENERATION FSR can start later
                if (!LoadFfx(ffx_, FgDllPresent())) broken_ = g_broken = true;
            } else if (fetch == kFetchIdle) {
                FetchDlls();
            }
        }
        ready = ffx_.create && !broken_;
    } else if (tech == kDlss) {
        // DLSS needs Streamline from the start: downloaded now, it runs from the next start
        if (!g_sl.running && !g_sl_failed && g_vendor == kNvidia && g_dlss_fetch == kFetchIdle)
            FetchDlss();
        ready = g_sl.running && g_sl.dlss && !g_dlss_broken;
    }
    // NEURAL RENDERING picked where Streamline does not run DLSS 5: its model started (StartNeural), or its files
    // downloaded first. Its files are looked for at most every two seconds.
    uint64_t now = GetTickCount64();
    if (g_neural % kNeuralCount && !g_sl.nr && !NgxReady() && g_vendor == kNvidia && now - neural_looked_ > 2000) {
        neural_looked_ = now;
        if (!NeuralDir().empty()) StartNeural();
        else if (g_dlss5_fetch == kFetchIdle) FetchDlss5();
    }
    // FRAME GENERATION picked: tried again if it had failed, its files downloaded when they are not there (looked for
    // once a pick); the swap chain is made again when the pick needs it (SwapChainStale)
    uint32_t fg = g_frame_generation % kFgCount;
    if (fg != fg_looked_) {
        if (fg_looked_ != ~0u) {
            g_fg_failed = false;
            fg_failures_ = 0;
        }
        fg_looked_ = fg;
        fsr_fg_checked_ = 0;
        if (fg == kFgFsr) {
            if (!DllsPresent() && g_fetch == kFetchIdle) FetchDlls();
            if (!FgDllPresent() && g_fg_fetch == kFetchIdle) FetchFgDll();
        } else if (fg == kFgDlss && g_vendor == kNvidia && g_dlss_fetch == kFetchIdle &&
                   (!SlPresent() || !SlFgPresent(SlDir()))) {
            FetchDlss();
        }
    }
    uint32_t mode = ready ? want : 0;
    if (want != g_logged_mode) {
        g_logged_mode = want;
        if (want && !mode)
            LOGR("upscaler: %s picked, it starts once %s is ready", kModes[want].name, tech == kFsr ? "FSR" : "DLSS");
    }
    if (mode == mode_) return false;
    LOGR("upscaler: %s%s", kModes[mode].name,
         mode ? ", the 3D scene drawn smaller and brought up to the render scale" : "");
    mode_ = mode;
    tech_ = kModes[mode].tech;
    ratio_ = kModes[mode].ratio;
    return true;  // the scene's copies made again at their new size (Remakes)
}

// after the targets were dropped, the GPU idle (and at the start)
void Upscaler::Reset(gpu::Context& c) {
    dev_ = c.Device();
    c.GuestSize(guest_w_, guest_h_);
    DestroyContext();
    if (dlss_used_ && g_sl.free_resources) g_sl.free_resources(sl::kFeatureDLSS, sl::ViewportHandle(0));
    dlss_used_ = false;
    dlss_w_ = dlss_h_ = 0;
    dlss_mode_ = sl::DLSSMode::eOff;
    for (Image* im : {&motion_, &depth_, &out_, &motion_full_, &depth_full_, &neural_, &neural2_, &effect_, &effect2_,
                      &rt_raw_, &rt_sun_}) {
        if (im->res) c.Release(im->res);
        *im = Image{};
    }
    phase_ = kNone;
    pending_ = begun_ = hud_ = resumed_ = upscaled_now_ = upscaled_ = false;
    low_rt_ = low_ds_ = nullptr;
    fronts_.clear();
    reset_history_ = true;
    fg_now_ = fg_shown_ = FgScene{};  // their pictures went with the images
}

void Upscaler::DestroyContext() {
    if (ctx_ && ffx_.destroy) ffx_.destroy(&ctx_, nullptr);
    ctx_ = nullptr;
    ctx_w_ = ctx_h_ = 0;
}

// whether a draw or clear belongs to the scene, moving the frame through its phases
bool Upscaler::SceneOp(const gpu::State& s, bool depth, bool colour_clear) {
    if (!mode_ || !s.rt.header) return false;
    uint32_t rt = Virtual(s.rt.data);
    if (!fronts_.count(rt)) return false;
    uint32_t zs = s.zs.header ? Virtual(s.zs.data) : 0;
    switch (phase_) {
        case kNone: {
            uint32_t w = 0, h = 0;
            if (zs) gpu::SurfaceSize(s.zs, w, h);
            if (!depth || !zs || w != guest_w_ || h != guest_h_) {
                touched_full_ = true;
                return false;
            }
            phase_ = kScene;
            scene_rt_ = rt;
            scene_zs_ = zs;
            begun_ = false;
            cleared_colour_ = colour_clear;
            return true;
        }
        case kScene:
            if (rt != scene_rt_) return false;
            if (depth && zs == scene_zs_) return true;
            if (!depth) hud_ = true;
            return false;
        case kDone:
            if (rt == scene_rt_ && depth && zs == scene_zs_) resumed_ = true;
            return false;
    }
    return false;
}

bool Upscaler::TargetKey(const gpu::Surface& s, bool depth, uint64_t& key) {
    making_low_ = false;
    if (!pending_ || !s.header) return true;
    uint32_t data = Virtual(s.data);
    if (data == (depth ? scene_zs_ : scene_rt_)) {
        key |= kLowKey;
        making_low_ = true;
    }
    return true;
}

void Upscaler::MakeTarget(const gpu::Surface&, bool, uint32_t, uint32_t, float& scale, DXGI_FORMAT&) {
    if (making_low_) scale /= ratio_;
}

// the scene's colour or depth read as a texture while it is drawn: its smaller copy
void Upscaler::Sample(uint32_t data, bool depth, int, uint64_t& key, float& k, bool&) {
    if (!mode_ || phase_ != kScene || data != (depth ? scene_zs_ : scene_rt_)) return;
    key |= kLowKey;
    k /= ratio_;
}

bool Upscaler::EnsureImage(gpu::Context& c, Image& im, DXGI_FORMAT fmt, uint32_t w, uint32_t h, bool rtv,
                           uint32_t view, bool uav) {
    if (im.res && im.w == w && im.h == h) return true;
    if (im.res) c.Release(im.res);
    im = Image{};
    D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC td{};
    td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    td.Width = w;
    td.Height = h;
    td.DepthOrArraySize = 1;
    td.MipLevels = 1;
    td.Format = fmt;
    td.SampleDesc.Count = 1;
    td.Flags = rtv ? D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET : D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    if (rtv && uav) td.Flags |= D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    D3D12_CLEAR_VALUE cv{};
    cv.Format = fmt;
    im.state = rtv ? D3D12_RESOURCE_STATE_RENDER_TARGET : D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    if (FAILED(c.Device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, im.state, rtv ? &cv : nullptr,
                                                   IID_PPV_ARGS(&im.res)))) {
        LOGE("upscaler: a %ux%u image could not be made", w, h);
        im = Image{};
        return false;
    }
    im.w = w;
    im.h = h;
    if (rtv) c.Device()->CreateRenderTargetView(im.res.Get(), nullptr, Rtv(view));
    return true;
}

// FSR's context for the back buffer's size, scenes up to that size
bool Upscaler::EnsureContext(uint32_t w, uint32_t h) {
    if (ctx_ && ctx_w_ == w && ctx_h_ == h) return true;
    if (ctx_) {
        // made for another size without a reset between: FSR's resources may be in flight, so it is left as it is
        UPSCALER_LOG_FIRST(4, "upscaler: the back buffer is %ux%u, FSR was made for %ux%u", w, h, ctx_w_, ctx_h_);
        return false;
    }
    ffxCreateBackendDX12Desc backend{};
    backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
    backend.device = dev_;
    ffxCreateContextDescUpscale cd{};
    cd.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
    cd.header.pNext = &backend.header;
    // depth 1 near, 0 far; the colour as the console's, gamma encoded and never above 1
    cd.flags = FFX_UPSCALE_ENABLE_DEPTH_INVERTED | FFX_UPSCALE_ENABLE_NON_LINEAR_COLORSPACE;
    cd.maxRenderSize = {w, h};
    cd.maxUpscaleSize = {w, h};
    cd.fpMessage = FfxMessage;
    ffxReturnCode_t r = ffx_.create(&ctx_, &cd.header, nullptr);
    if (r != FFX_API_RETURN_OK) {
        LOGE("upscaler: FSR could not start (%u): this GPU or driver may not run it; UPSCALER is off until the next start",
             unsigned(r));
        ctx_ = nullptr;
        broken_ = g_broken = true;
        return false;
    }
    ctx_w_ = w;
    ctx_h_ = h;
    ffxQueryGetProviderVersion version{};
    version.header.type = FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION;
    ffx_.query(&ctx_, &version.header);
    LOGR("upscaler: %s up to %ux%u", version.versionName ? version.versionName : "FSR", w, h);
    reset_history_ = true;
    return true;
}

// the scene's first draw: its motion target cleared, this frame's jitter, and the back buffer's full size drawing so
// far (a 2D background under the 3D) carried into the smaller copy; true when the targets need binding again
bool Upscaler::BeginScene(gpu::Context& c) {
    begun_ = true;
    auto full = fronts_.find(scene_rt_);
    uint32_t ow = full != fronts_.end() ? full->second->w : uint32_t(std::lround(low_rt_->w * ratio_));
    uint32_t oh = full != fronts_.end() ? full->second->h : uint32_t(std::lround(low_rt_->h * ratio_));
    if (!rtv_heap_) {
        D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, kRtvCount, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
        if (FAILED(c.Device()->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&rtv_heap_)))) return true;
        rtv_inc_ = c.Device()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    }
    if ((tech_ == kFsr && !EnsureContext(ow, oh)) ||
        !EnsureImage(c, motion_, gpu::kMotionFormat, low_rt_->w, low_rt_->h, true, kRtvMotion))
        return true;
    c.Transition(motion_.res.Get(), motion_.state, D3D12_RESOURCE_STATE_RENDER_TARGET);
    float none[4] = {0, 0, 0, 0};
    c.List()->ClearRenderTargetView(Rtv(kRtvMotion), none, 0, nullptr);

    // FSR's sequence for this ratio; DLSS takes the same, Halton 2 and 3 over 8 times the ratio squared
    int32_t phases = 0;
    jitter_px_[0] = jitter_px_[1] = 0;
    if (tech_ == kDlss) {
        float ratio = float(ow) / float(low_rt_->w);
        phases = std::max(8, int32_t(std::ceil(8.0f * ratio * ratio)));
        jitter_index_ = (jitter_index_ + 1) % phases;
        auto halton = [](int32_t i, int32_t base) {
            float f = 1, r = 0;
            for (; i > 0; i /= base) {
                f /= float(base);
                r += f * float(i % base);
            }
            return r;
        };
        jitter_px_[0] = halton(jitter_index_ + 1, 2) - 0.5f;
        jitter_px_[1] = halton(jitter_index_ + 1, 3) - 0.5f;
        phases = 0;
    } else {
        ffxQueryDescUpscaleGetJitterPhaseCount count{};
        count.header.type = FFX_API_QUERY_DESC_TYPE_UPSCALE_GETJITTERPHASECOUNT;
        count.renderWidth = low_rt_->w;
        count.displayWidth = ow;
        count.pOutPhaseCount = &phases;
        ffx_.query(&ctx_, &count.header);
    }
    if (phases > 0) {
        jitter_index_ = (jitter_index_ + 1) % phases;
        ffxQueryDescUpscaleGetJitterOffset offset{};
        offset.header.type = FFX_API_QUERY_DESC_TYPE_UPSCALE_GETJITTEROFFSET;
        offset.index = jitter_index_;
        offset.phaseCount = phases;
        offset.pOutX = &jitter_px_[0];
        offset.pOutY = &jitter_px_[1];
        ffx_.query(&ctx_, &offset.header);
    }
    stipple_frame_ = (stipple_frame_ + 1) % 4096;
    jitter_clip_[0] = 2.0f * jitter_px_[0] / float(low_rt_->w);
    jitter_clip_[1] = -2.0f * jitter_px_[1] / float(low_rt_->h);

    if (touched_full_ && !cleared_colour_ && full != fronts_.end()) {
        gpu::Target& f = *full->second;
        c.Transition(f.res.Get(), f.state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        c.Transition(low_rt_->res.Get(), low_rt_->state, D3D12_RESOURCE_STATE_RENDER_TARGET);
        ID3D12Resource* src[3] = {f.res.Get(), nullptr, nullptr};
        DXGI_FORMAT fmt[3] = {f.fmt, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_FLOAT};
        float p[8] = {};
        c.Pass(kPassHlsl, "shrink", low_rt_->fmt, c.View(*low_rt_), low_rt_->w, low_rt_->h, src, fmt, p, -1);
    }
    return true;
}

bool Upscaler::Bound(gpu::Context& c, const gpu::State& s, gpu::Target* rt, gpu::Target* ds, bool) {
    if (!mode_) return false;
    if (pending_) {
        if (!rt) return false;
        low_rt_ = rt;
        if (ds) low_ds_ = ds;
        return begun_ ? false : BeginScene(c);
    }
    // the HUD's first draw over the scene: the scene goes through the upscaler into the back buffer first
    bool upscaled = false;
    if (phase_ == kScene && hud_ && begun_ && rt && rt->data == scene_rt_ && s.rt.header) {
        Upscale(c, *rt);
        // the aiming aids ended the scene (BeginDraw): this draw tests depth, which the scene's gives it, below
        if (!resumed_) return true;
        upscaled = true;
    }
    // a 3D draw after that, with the depth test: the back buffer's own depth buffer gets the scene's depth first
    if (phase_ == kDone && resumed_ && !depth_copied_ && rt && rt->data == scene_rt_ && ds && ds->data == scene_zs_ &&
        low_ds_) {
        depth_copied_ = true;
        UPSCALER_LOG_FIRST(1, "upscaler: 3D drawn after the HUD began (the aiming line) goes over the scene's depth "
                              "at full size");
        c.CopyDepth(*low_ds_, *ds);
        return true;
    }
    return upscaled;
}

bool Upscaler::Motion(const gpu::Target* rt, float* jitter, float& mip_bias, float& cutout_bias,
                      D3D12_CPU_DESCRIPTOR_HANDLE& rtv) {
    if (!pending_ || !begun_ || (tech_ == kFsr && !ctx_) || !motion_.res || rt != low_rt_ || motion_.w != rt->w ||
        motion_.h != rt->h)
        return false;
    jitter[0] = jitter_clip_[0];
    jitter[1] = jitter_clip_[1];
    // worked out once a frame, not each draw: they change with the render scale and the frame
    if (ratio_ != motion_ratio_ || stipple_frame_ != motion_stipple_ || upscaled_ != motion_upscaled_) {
        motion_ratio_ = ratio_;
        motion_stipple_ = stipple_frame_;
        motion_upscaled_ = upscaled_;
        // the textures as sharp as the bigger frame would draw them, less one level for the upscaler to average
        motion_mip_bias_ = std::log2(1.0f / ratio_) - 1.0f;
        // the cut-outs (the trees' leaves, alpha tested) as sharp as the bigger frame, no sharper: a level sharper
        // and their edges shimmer from frame to frame as the jitter moves them, at DLAA most of all
        motion_cutout_bias_ = std::log2(1.0f / ratio_);
        // the stipple of the trees fading in and out of the distance, moved to a new place each frame (R2 sequence)
        // while the upscaler is averaging the frames; a frame it could not take shows the stipple as it is
        motion_stipple_shift_[0] = motion_stipple_shift_[1] = 0;
        if (upscaled_) {
            motion_stipple_shift_[0] = std::floor(std::fmod(0.5f + float(stipple_frame_) * 0.7548777f, 1.0f) * 32.0f);
            motion_stipple_shift_[1] = std::floor(std::fmod(0.5f + float(stipple_frame_) * 0.5698403f, 1.0f) * 32.0f);
        }
    }
    mip_bias = motion_mip_bias_;
    cutout_bias = motion_cutout_bias_;
    jitter[2] = motion_stipple_shift_[0];
    jitter[3] = motion_stipple_shift_[1];
    rtv = Rtv(kRtvMotion);
    return true;
}

// the smaller scene as it is, stretched over the back buffer, when FSR can't take it this frame
void Upscaler::Fallback(gpu::Context& c, gpu::Target& full) {
    c.Transition(low_rt_->res.Get(), low_rt_->state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    c.Transition(full.res.Get(), full.state, D3D12_RESOURCE_STATE_RENDER_TARGET);
    ID3D12Resource* src[3] = {low_rt_->res.Get(), nullptr, nullptr};
    DXGI_FORMAT fmt[3] = {low_rt_->fmt, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_FLOAT};
    float p[8] = {};
    c.Pass(kPassHlsl, "shrink", full.fmt, c.View(full), full.w, full.h, src, fmt, p, -1);
}

void Upscaler::Upscale(gpu::Context& c, gpu::Target& full) {
    phase_ = kDone;
    if (!low_rt_) return;
    uint32_t rw = low_rt_->w, rh = low_rt_->h;
    if (!low_ds_ || low_ds_->w != rw || low_ds_->h != rh || !motion_.res || rw > full.w || rh > full.h ||
        (tech_ == kFsr && (!ctx_ || !EnsureContext(full.w, full.h))) ||
        !EnsureImage(c, depth_, DXGI_FORMAT_R32_FLOAT, rw, rh, true, kRtvDepth) ||
        !EnsureImage(c, out_, DXGI_FORMAT_R8G8B8A8_UNORM, full.w, full.h, false, 0)) {
        Fallback(c, full);
        return;
    }
    // the perf log's GPU sections (GpuMark): the game's scene ends here
    c.GpuMark("depth, mask");
    // F3's capture: the scene as drawn, before the effects and the upscaler, and its depth
    c.Capture(*low_rt_, "scene", low_rt_->range);
    c.Capture(*low_ds_, "scenez", 1);
    // the upscaler's depth: the depth buffer's own, without its stencil
    c.Transition(low_ds_->res.Get(), low_ds_->state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    c.Transition(depth_.res.Get(), depth_.state, D3D12_RESOURCE_STATE_RENDER_TARGET);
    {
        ID3D12Resource* src[3] = {nullptr, low_ds_->res.Get(), nullptr};
        DXGI_FORMAT fmt[3] = {DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS, DXGI_FORMAT_R32_FLOAT};
        float p[8] = {};
        if (!c.Pass(kPassHlsl, "depth", DXGI_FORMAT_R32_FLOAT, Rtv(kRtvDepth), rw, rh, src, fmt, p, -1)) {
            Fallback(c, full);
            return;
        }
    }
    // the overlays' mask
    reactive_ok_ = false;
    if (EnsureImage(c, reactive_, DXGI_FORMAT_R8_UNORM, rw, rh, true, kRtvReactive)) {
        c.Transition(motion_.res.Get(), motion_.state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        c.Transition(reactive_.res.Get(), reactive_.state, D3D12_RESOURCE_STATE_RENDER_TARGET);
        ID3D12Resource* src[3] = {motion_.res.Get(), nullptr, nullptr};
        DXGI_FORMAT fmt[3] = {gpu::kMotionFormat, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_FLOAT};
        float p[8] = {};
        reactive_ok_ = c.Pass(kPassHlsl, "reactive", DXGI_FORMAT_R8_UNORM, Rtv(kRtvReactive), rw, rh, src, fmt, p, -1);
        if (!reactive_ok_) UPSCALER_LOG_FIRST(1, "upscaler: the overlays' mask did not draw");
    }
    Effects(c, rw, rh);
    c.Capture(*low_rt_, "lit", low_rt_->range);  // F3: after the lighting effects
    constexpr D3D12_RESOURCE_STATES kRead = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    c.Transition(low_rt_->res.Get(), low_rt_->state, kRead);
    c.Transition(depth_.res.Get(), depth_.state, kRead);
    c.Transition(motion_.res.Get(), motion_.state, kRead);
    if (reactive_ok_) c.Transition(reactive_.res.Get(), reactive_.state, kRead);
    c.Transition(out_.res.Get(), out_.state, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

    auto now = std::chrono::steady_clock::now();
    float ms = std::chrono::duration<float, std::milli>(now - last_upscale_).count();
    last_upscale_ = now;
    c.GpuMark(tech_ == kDlss ? "DLSS" : "FSR");
    bool ok = tech_ == kDlss ? DispatchDlss(c, full, rw, rh) : DispatchFsr(c, full, rw, rh, ms);
    c.Restore();  // the upscaler set its own heaps and signature
    if (!ok) {
        if (++failures_ >= 30) {
            LOGE("upscaler: %s keeps failing, UPSCALER is off until the next start", tech_ == kDlss ? "DLSS" : "FSR");
            if (tech_ == kDlss) g_dlss_broken = true;
            else broken_ = g_broken = true;
        }
        Fallback(c, full);
        return;
    }
    c.GpuMark("DLSS 5");
    bool neural = Neural(c, full, rw, rh);
    c.GpuMark("HUD, menus, frame generation");
    fg_now_ = FgScene{};
    fg_now_.rw = rw;
    fg_now_.rh = rh;
    fg_now_.jitter[0] = jitter_px_[0];
    fg_now_.jitter[1] = jitter_px_[1];
    fg_now_.ms = std::clamp(ms, 1.0f, 100.0f);
    fg_now_.reset = reset_history_;
    reset_history_ = false;
    upscaled_now_ = true;
    c.Transition(out_.res.Get(), out_.state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    c.Transition(full.res.Get(), full.state, D3D12_RESOURCE_STATE_RENDER_TARGET);
    float p[8] = {};
    Image* last = neural ? neural_result_ : nullptr;
    if (last) c.Transition(last->res.Get(), last->state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    ID3D12Resource* src[3] = {last ? last->res.Get() : out_.res.Get(), nullptr, nullptr};
    DXGI_FORMAT fmt[3] = {DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_FLOAT};
    c.Pass(kPassHlsl, "copy", full.fmt, c.View(full), full.w, full.h, src, fmt, p, -1);
    fg_now_.pic = src[0];  // left in D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE (HudLess)
    c.Capture(full, "upscaled", full.range);  // F3: the upscaler's picture
}

// Streamline's token for this frame, one for DLSS and DLSS 5 alike
sl::FrameToken* Upscaler::FrameToken() {
    if (token_) return token_;
    sl::Result r = g_sl.new_frame(token_, nullptr);
    if (r != sl::Result::eOk) {
        UPSCALER_LOG_FIRST(8, "upscaler: Streamline had no frame token (%d)", int(r));
        token_ = nullptr;
    }
    return token_;
}

// Streamline's constants: the motion vectors hold the camera's movement, so the matrices are only there to be valid
void Upscaler::SlConstants(sl::Constants& k, uint32_t w, uint32_t h, bool jitter) const {
    sl::float4x4 identity;
    for (uint32_t i = 0; i < 4; i++)
        identity.setRow(i, sl::float4(i == 0 ? 1.0f : 0.0f, i == 1 ? 1.0f : 0.0f, i == 2 ? 1.0f : 0.0f,
                                      i == 3 ? 1.0f : 0.0f));
    k.cameraViewToClip = k.clipToCameraView = k.clipToLensClip = k.clipToPrevClip = k.prevClipToClip = identity;
    k.jitterOffset = jitter ? sl::float2(jitter_px_[0], jitter_px_[1]) : sl::float2(0.0f, 0.0f);
    k.mvecScale = sl::float2(1.0f, 1.0f);  // the shaders write uv
    k.cameraPinholeOffset = sl::float2(0.0f, 0.0f);
    k.cameraPos = sl::float3(0.0f, 0.0f, 0.0f);
    k.cameraUp = sl::float3(0.0f, 1.0f, 0.0f);
    k.cameraRight = sl::float3(1.0f, 0.0f, 0.0f);
    k.cameraFwd = sl::float3(0.0f, 0.0f, 1.0f);
    k.cameraNear = kCameraNear;
    k.cameraFar = kCameraFar;
    k.cameraFOV = kCameraFov;
    k.cameraAspectRatio = float(w) / float(h);
    k.depthInverted = sl::Boolean::eTrue;
    k.cameraMotionIncluded = sl::Boolean::eTrue;
    k.motionVectors3D = sl::Boolean::eFalse;
    k.reset = reset_history_ ? sl::Boolean::eTrue : sl::Boolean::eFalse;
    k.orthographicProjection = sl::Boolean::eFalse;
    k.motionVectorsDilated = sl::Boolean::eFalse;
    k.motionVectorsJittered = sl::Boolean::eFalse;
}

// DLSS 5 over the upscaled scene, NEURAL PASSES times, into neural_result_ (neural_ or neural2_), its inputs at the
// output's size; false leaves the upscaler's picture as it is
bool Upscaler::Neural(gpu::Context& c, gpu::Target& full, uint32_t rw, uint32_t rh) {
    if (!(g_neural % kNeuralCount) || (!g_sl.nr && !NgxReady()) || g_nr_broken) return false;
    uint32_t w = full.w, h = full.h;
    uint32_t passes = 1 + g_neural_passes % kNeuralPassCount;
    if (!EnsureImage(c, motion_full_, gpu::kMotionFormat, w, h, true, kRtvMotionFull) ||
        !EnsureImage(c, depth_full_, DXGI_FORMAT_R32_FLOAT, w, h, true, kRtvDepthFull) ||
        !EnsureImage(c, neural_, DXGI_FORMAT_R8G8B8A8_UNORM, w, h, false, 0) ||
        (passes > 1 && !EnsureImage(c, neural2_, DXGI_FORMAT_R8G8B8A8_UNORM, w, h, false, 0)))
        return false;
    constexpr D3D12_RESOURCE_STATES kPixel = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    constexpr D3D12_RESOURCE_STATES kRead = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    c.Transition(motion_.res.Get(), motion_.state, kPixel);
    c.Transition(depth_.res.Get(), depth_.state, kPixel);
    c.Transition(motion_full_.res.Get(), motion_full_.state, D3D12_RESOURCE_STATE_RENDER_TARGET);
    c.Transition(depth_full_.res.Get(), depth_full_.state, D3D12_RESOURCE_STATE_RENDER_TARGET);
    float size[8] = {float(rw), float(rh)};
    {
        ID3D12Resource* src[3] = {motion_.res.Get(), nullptr, nullptr};
        DXGI_FORMAT fmt[3] = {gpu::kMotionFormat, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_FLOAT};
        if (!c.Pass(kPassHlsl, "upmv", gpu::kMotionFormat, Rtv(kRtvMotionFull), w, h, src, fmt, size, -1)) return false;
    }
    {
        ID3D12Resource* src[3] = {nullptr, depth_.res.Get(), nullptr};
        DXGI_FORMAT fmt[3] = {DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_FLOAT};
        if (!c.Pass(kPassHlsl, "updepth", DXGI_FORMAT_R32_FLOAT, Rtv(kRtvDepthFull), w, h, src, fmt, size, -1))
            return false;
    }
    c.Transition(motion_full_.res.Get(), motion_full_.state, kRead);
    c.Transition(depth_full_.res.Get(), depth_full_.state, kRead);

    // the passes no longer run let go: their features and histories
#if defined(LINKS_NGX)
    if (!g_sl.nr) NgxFrame(passes);
#endif
    if (g_sl.nr && g_sl.free_resources) {
        for (uint32_t i = passes; i < neural_passes_; i++) {
            g_sl.free_resources(sl::kFeatureDLSS_NR, sl::ViewportHandle(1 + i));
            neural_set_[i] = 0;
        }
    }
    if (passes != neural_passes_) LOGR("upscaler: DLSS 5 in %u pass%s", passes, passes > 1 ? "es" : "");
    neural_passes_ = passes;

    // each pass over the one before's picture, the pictures alternating between neural_ and neural2_
    uint32_t level = g_neural % kNeuralCount;
    Image* outs[2] = {&neural_, &neural2_};
    for (uint32_t i = 0; i < passes; i++) {
        Image& in = i == 0 ? out_ : *outs[(i - 1) % 2];
        Image& o = *outs[i % 2];
        c.Transition(in.res.Get(), in.state, kRead);
        c.Transition(o.res.Get(), o.state, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        if (!NeuralPass(c, i, in, o, w, h, level)) {
            ++neural_failures_;
#if defined(LINKS_NGX)
            // the driver's route failed before DLSS 5 ever ran: the direct route from here on
            if (g_sl.nr && !neural_ran_ && neural_failures_ >= 3 && !g_ngx.started && !g_ngx.failed && g_nr_device) {
                LOGE("upscaler: DLSS 5 did not run through NVIDIA's driver; falling back to calling the model directly");
                if (g_sl.free_resources)
                    for (uint32_t v = 0; v < kNeuralPassCount; v++)
                        g_sl.free_resources(sl::kFeatureDLSS_NR, sl::ViewportHandle(1 + v));
                g_sl.nr = false;
                g_sl.nr_ngx_tried = true;
                neural_failures_ = 0;
                StartNgx(g_nr_device.Get(), g_nr_dir);
                c.Restore();
                return false;
            }
#endif
            if (neural_failures_ >= 30) {
                LOGE("upscaler: DLSS 5 keeps failing, NEURAL RENDERING is off until the next start");
                g_nr_broken = true;
            }
            c.Restore();
            return false;
        }
        c.Restore();
    }
    neural_result_ = outs[(passes - 1) % 2];
    if (!neural_ran_) LOGR("upscaler: DLSS 5 is running %s", g_sl.nr ? "through NVIDIA's driver" : "directly");
    neural_ran_ = true;
    UPSCALER_LOG_FIRST(1, "upscaler: DLSS 5 ran%s, %ux%u, at %s", g_sl.nr ? "" : " without Streamline", w, h,
                       kNeural[level].name);
    return true;
}

// one DLSS 5 pass, in into out (in readable by compute, out unordered access): through Streamline on its viewport
// (1 + the pass), or straight to the model
bool Upscaler::NeuralPass(gpu::Context& c, uint32_t pass, Image& in, Image& out, uint32_t w, uint32_t h,
                          uint32_t level) {
    auto fail = [&](const char* what, int r) {
        UPSCALER_LOG_FIRST(8, "upscaler: DLSS 5 pass %u %s (%d)", pass + 1, what, r);
        return false;
    };
    float intensity = kNeural[level].strength;
#if defined(LINKS_NGX)
    if (!g_sl.nr) {
        bool ok = NgxNeural(c.List(), pass, in.res.Get(), motion_full_.res.Get(), depth_full_.res.Get(),
                            out.res.Get(), w, h, level, intensity, reset_history_);
        if (!ok && g_ngx.failed) g_nr_broken = true;
        return ok;
    }
#endif
    sl::FrameToken* token = FrameToken();
    if (!token) return fail("had no frame token", 0);
    sl::ViewportHandle viewport(1 + pass);
    if (level != neural_set_[pass]) {
        sl::DLSSNROptions o{};
        o.mode = sl::DLSSNRMode::eOn;
        o.intensity = intensity;
        // the model's own tone and structure as it was trained (later passes leave local tone alone); skin and the
        // model's scale at the plugin's defaults
        o.localToneStrength = pass ? 0.0f : 1.0f;
        o.localStructureStrength = o.globalToneStrength = 1.0f;
        sl::Result set = g_sl.nr_set_options(viewport, o);
        if (set != sl::Result::eOk) return fail("did not take its options", int(set));
        neural_set_[pass] = level;
        LOGR("upscaler: DLSS 5 pass %u at %s, intensity %.2f", pass + 1, kNeural[level].name, o.intensity);
    }
    sl::Constants k{};
    SlConstants(k, w, h, false);  // the upscaled picture has no jitter left in it
    sl::Result r = g_sl.set_constants(k, *token, viewport);
    if (r != sl::Result::eOk) return fail("did not take its constants", int(r));
    constexpr uint32_t kReadState = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    sl::Resource colour(sl::ResourceType::eTex2d, in.res.Get(), kReadState);
    sl::Resource result(sl::ResourceType::eTex2d, out.res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    sl::Resource depth(sl::ResourceType::eTex2d, depth_full_.res.Get(), kReadState);
    sl::Resource motion(sl::ResourceType::eTex2d, motion_full_.res.Get(), kReadState);
    sl::Extent extent{0, 0, w, h};
    sl::ResourceTag tags[] = {
        sl::ResourceTag(&colour, sl::kBufferTypeUpliftInputColor, sl::eValidUntilPresent, &extent),
        sl::ResourceTag(&result, sl::kBufferTypeUpliftOutputColor, sl::eValidUntilPresent, &extent),
        sl::ResourceTag(&depth, sl::kBufferTypeDepth, sl::eValidUntilPresent, &extent),
        sl::ResourceTag(&motion, sl::kBufferTypeMotionVectors, sl::eValidUntilPresent, &extent),
    };
    auto* cl = reinterpret_cast<sl::CommandBuffer*>(c.List());
    r = g_sl.tag(*token, viewport, tags, uint32_t(std::size(tags)), cl);
    if (r != sl::Result::eOk) return fail("did not take its images", int(r));
    const sl::BaseStructure* inputs[] = {&viewport};
    r = g_sl.evaluate(sl::kFeatureDLSS_NR, *token, inputs, 1, cl);
    if (r != sl::Result::eOk) return fail("failed", int(r));
    return true;
}

bool Upscaler::DispatchFsr(gpu::Context& c, gpu::Target& full, uint32_t rw, uint32_t rh, float ms) {
    ffxDispatchDescUpscale d{};
    d.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
    d.commandList = c.List();
    d.color = ffxApiGetResourceDX12(low_rt_->res.Get(), FFX_API_RESOURCE_STATE_COMPUTE_READ);
    d.depth = ffxApiGetResourceDX12(depth_.res.Get(), FFX_API_RESOURCE_STATE_COMPUTE_READ);
    d.motionVectors = ffxApiGetResourceDX12(motion_.res.Get(), FFX_API_RESOURCE_STATE_COMPUTE_READ);
    d.output = ffxApiGetResourceDX12(out_.res.Get(), FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
    d.jitterOffset = {jitter_px_[0], jitter_px_[1]};
    d.motionVectorScale = {float(rw), float(rh)};  // the shaders write uv
    d.renderSize = {rw, rh};
    d.upscaleSize = {full.w, full.h};
    d.enableSharpening = false;
    d.sharpness = 0;
    d.frameTimeDelta = std::clamp(ms, 1.0f, 100.0f);
    d.preExposure = 1;
    d.reset = reset_history_;
    d.cameraNear = kCameraNear;
    d.cameraFar = kCameraFar;
    d.cameraFovAngleVertical = kCameraFov;
    d.viewSpaceToMetersFactor = kMetres;
    d.flags = FFX_UPSCALE_FLAG_NON_LINEAR_COLOR_SRGB;
    if (reactive_ok_) d.reactive = ffxApiGetResourceDX12(reactive_.res.Get(), FFX_API_RESOURCE_STATE_COMPUTE_READ);
    ffxReturnCode_t r = ffx_.dispatch(&ctx_, &d.header);
    if (r != FFX_API_RETURN_OK) UPSCALER_LOG_FIRST(8, "upscaler: FSR's dispatch failed (%u)", unsigned(r));
    return r == FFX_API_RETURN_OK;
}

// DLSS through Streamline: this frame's token, the constants (the motion vectors hold the camera's movement, so the
// matrices are only there to be valid), the options when they changed, the four images tagged (and the overlays' mask), then the upscale
bool Upscaler::DispatchDlss(gpu::Context& c, gpu::Target& full, uint32_t rw, uint32_t rh) {
    Sl& s = g_sl;
    sl::ViewportHandle viewport(0);
    sl::FrameToken* token = FrameToken();
    if (!token) return false;
    sl::Result r;
    sl::Constants k{};
    SlConstants(k, rw, rh, true);
    r = constants_set_ ? sl::Result::eOk : s.set_constants(k, *token, viewport);
    if (r != sl::Result::eOk) {
        UPSCALER_LOG_FIRST(8, "upscaler: DLSS did not take its constants (%d)", int(r));
        return false;
    }
    constants_set_ = true;
    sl::DLSSMode mode = kModes[mode_].dlss;
    if (mode != dlss_mode_ || full.w != dlss_w_ || full.h != dlss_h_) {
        sl::DLSSOptions o{};
        o.mode = mode;
        o.outputWidth = full.w;
        o.outputHeight = full.h;
        o.colorBuffersHDR = sl::Boolean::eFalse;  // the console's colour, gamma encoded and never above 1
        o.useAutoExposure = sl::Boolean::eFalse;
        r = s.set_options(viewport, o);
        if (r != sl::Result::eOk) {
            UPSCALER_LOG_FIRST(8, "upscaler: DLSS did not take its options (%d)", int(r));
            return false;
        }
        dlss_mode_ = mode;
        dlss_w_ = full.w;
        dlss_h_ = full.h;
        LOGR("upscaler: DLSS %s, %ux%u to %ux%u", kModes[mode_].name, rw, rh, full.w, full.h);
    }
    constexpr uint32_t kRead = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    sl::Resource colour(sl::ResourceType::eTex2d, low_rt_->res.Get(), kRead);
    sl::Resource depth(sl::ResourceType::eTex2d, depth_.res.Get(), kRead);
    sl::Resource motion(sl::ResourceType::eTex2d, motion_.res.Get(), kRead);
    sl::Resource output(sl::ResourceType::eTex2d, out_.res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    sl::Resource mask(sl::ResourceType::eTex2d, reactive_.res.Get(), kRead);
    sl::Extent in_extent{0, 0, rw, rh}, out_extent{0, 0, full.w, full.h};
    // the overlays' mask last, as DLSS's bias towards this frame's colour, when it was made (the tags last until
    // present: a frame without it has none)
    sl::ResourceTag tags[] = {
        sl::ResourceTag(&depth, sl::kBufferTypeDepth, sl::eValidUntilPresent, &in_extent),
        sl::ResourceTag(&motion, sl::kBufferTypeMotionVectors, sl::eValidUntilPresent, &in_extent),
        sl::ResourceTag(&colour, sl::kBufferTypeScalingInputColor, sl::eValidUntilPresent, &in_extent),
        sl::ResourceTag(&output, sl::kBufferTypeScalingOutputColor, sl::eValidUntilPresent, &out_extent),
        sl::ResourceTag(&mask, sl::kBufferTypeBiasCurrentColorHint, sl::eValidUntilPresent, &in_extent),
    };
    auto* cl = reinterpret_cast<sl::CommandBuffer*>(c.List());
    r = s.tag(*token, viewport, tags, uint32_t(std::size(tags)) - (reactive_ok_ ? 0 : 1), cl);
    if (r != sl::Result::eOk) {
        UPSCALER_LOG_FIRST(8, "upscaler: DLSS did not take its images (%d)", int(r));
        return false;
    }
    const sl::BaseStructure* inputs[] = {&viewport};
    r = s.evaluate(sl::kFeatureDLSS, *token, inputs, 1, cl);
    if (r != sl::Result::eOk) {
        UPSCALER_LOG_FIRST(8, "upscaler: DLSS failed (%d)", int(r));
        return false;
    }
    dlss_used_ = true;
    return true;
}

// D3DTRANSFORMSTATETYPE and D3DZBUFFERTYPE numbers the survey reads
constexpr size_t kSurveyView = 2, kSurveyProjection = 3;
constexpr uint32_t kSurveyZUseW = 2;

void Upscaler::Survey(const gpu::State& s, uint32_t water) {
    SceneSurvey& v = survey_;
    v.draws++;
    if (water) {
        (water == 1 ? v.water_cube : v.water_bump)++;
        if (s.simple[gpu::kMBlendEnable >> 2]) v.water_blended++;
        if (s.simple[gpu::kMZWriteEnable >> 2]) v.water_zwrite++;
        if (!v.water_seen) {
            v.water_seen = true;
            char b[160];
            std::snprintf(b, sizeof b, "pixel shader %s, stage modes 0x%05x, blend %u (%u, %u), z write %u, alpha test %u;",
                          s.ps ? "yes" : "no", s.ps ? s.rs[gpu::kRsPsTextureModes] : 0u,
                          s.simple[gpu::kMBlendEnable >> 2], s.simple[gpu::kMSrcBlend >> 2], s.simple[gpu::kMDestBlend >> 2],
                          s.simple[gpu::kMZWriteEnable >> 2], s.simple[gpu::kMAlphaTestEnable >> 2]);
            v.water_first = b;
            for (int i = 0; i < 4; i++) {
                gpu::TextureDesc d;
                if (!s.textures[size_t(i)] || !gpu::Describe(s.textures[size_t(i)], d)) continue;
                std::snprintf(b, sizeof b, " stage %d %ux%u format 0x%x%s", i, d.width, d.height, d.format,
                              d.cube ? " cube" : "");
                v.water_first += b;
            }
        }
    }
    bool program = s.vs_handle & 1;
    (program ? v.program : v.fixed)++;
    (s.rs[gpu::kRsZEnable] == kSurveyZUseW ? v.wbuf : v.zbuf)++;
    if (s.simple[gpu::kMBlendEnable >> 2]) v.blended++;
    if (s.simple[gpu::kMAlphaTestEnable >> 2]) v.alphatest++;
    v.zscale = s.zscale;
    if (!program && !v.fixed_seen) {
        v.fixed_seen = true;
        v.proj = s.transforms[kSurveyProjection];
        v.view = s.transforms[kSurveyView];
    }
    if (program && !v.program_seen) {
        v.program_seen = true;
        v.prog_proj = s.transforms[kSurveyProjection];
        v.prog_view = s.transforms[kSurveyView];
    }
    if (!program && s.rs[gpu::kRsLighting]) {
        v.lit++;
        if (!v.lit_seen) {
            v.lit_seen = true;
            v.light_enable = s.light_enable;
            v.lights = s.lights;
        }
    }
}

void Upscaler::LogSurvey() {
    const SceneSurvey& v = survey_;
    auto m = [](const std::array<float, 16>& a) {
        char b[400];
        std::snprintf(b, sizeof b, "[%g %g %g %g | %g %g %g %g | %g %g %g %g | %g %g %g %g]", a[0], a[1], a[2], a[3], a[4],
                      a[5], a[6], a[7], a[8], a[9], a[10], a[11], a[12], a[13], a[14], a[15]);
        return std::string(b);
    };
    LOGR("upscaler: survey: scene of %u draws: %u title vertex shaders, %u fixed function (%u lit); depth %u z, %u w "
         "(zscale %g); %u blended, %u alpha tested; render %ux%u",
         v.draws, v.program, v.fixed, v.lit, v.zbuf, v.wbuf, double(v.zscale), v.blended, v.alphatest,
         low_rt_ ? low_rt_->w : 0, low_rt_ ? low_rt_->h : 0);
    if (v.shadow_seen) {
        auto row = [](const std::array<float, 16>& m) {
            char b[256];
            std::snprintf(b, sizeof b, "[%g %g %g %g | %g %g %g %g | %g %g %g %g | %g %g %g %g]", m[0], m[1], m[2],
                          m[3], m[4], m[5], m[6], m[7], m[8], m[9], m[10], m[11], m[12], m[13], m[14], m[15]);
            return std::string(b);
        };
        LOGR("upscaler: survey: %u draws into a depth target alone (%s), the first's view %s, projection %s", v.shadow,
             v.shadow_program ? "a title vertex shader" : "fixed function", row(v.shadow_view).c_str(),
             row(v.shadow_proj).c_str());
        for (size_t i = 0; i < v.shadow_c.size(); i += 4) {
            const auto& c = v.shadow_c;
            LOGR("upscaler: survey: its c%zu-c%zu [%g %g %g %g | %g %g %g %g | %g %g %g %g | %g %g %g %g]", i, i + 3,
                 c[i][0], c[i][1], c[i][2], c[i][3], c[i + 1][0], c[i + 1][1], c[i + 1][2], c[i + 1][3], c[i + 2][0],
                 c[i + 2][1], c[i + 2][2], c[i + 2][3], c[i + 3][0], c[i + 3][1], c[i + 3][2], c[i + 3][3]);
        }
    }
    if (rt_ran_ || rt_draws_)
        LOGR("upscaler: survey: RAY TRACED ran on %u frames, the last with %u draws, %u triangles in its structure (%u "
             "draws did not fit)",
             rt_ran_, rt_draws_, rt_triangles_, rt_dropped_);
    if (!rt_alpha_formats_.empty()) {
        std::sort(rt_alpha_formats_.begin(), rt_alpha_formats_.end(),
                  [](const auto& a, const auto& b) { return a.second > b.second; });
        std::string list;
        for (size_t i = 0; i < rt_alpha_formats_.size() && i < 8; i++) {
            uint32_t f = rt_alpha_formats_[i].first;
            char one[64];
            std::snprintf(one, sizeof one, "%s%s %u", i ? ", " : "", f == ~0u ? "none" : gpu::Format(f).name,
                          rt_alpha_formats_[i].second);
            list += one;
        }
        LOGR("upscaler: survey: the rays' alpha tested draws by their texture's format: %s", list.c_str());
        rt_alpha_formats_.clear();
    }
    if (rt_alpha_ || rt_mixed_ || rt_solid_ || rt_plain_ || rt_overlays_ || rt_seethrough_ || rt_grass_ || rt_late_ ||
        rt_decals_ || rt_stencilled_)
        LOGR("upscaler: survey: draws for the rays: %u alpha tested by a texture's alpha, %u by more than one (solid "
             "to them), %u by no texture (solid), %u not alpha tested; %u overlays left out (%zu HUD shaders known); "
             "%u see-through draws left as drawn by their alpha; %u 3D grass draws left out; %u scenes whose "
             "aiming aids were drawn after the upscaler; %u of the pin's own shadows left out for the sun's rays; "
             "%u draws kept to part of their area by the stencil left out",
             rt_alpha_, rt_mixed_, rt_solid_, rt_plain_, rt_overlays_, hud_vs_count_, rt_seethrough_, rt_grass_,
             rt_late_, rt_decals_, rt_stencilled_);
    rt_ran_ = rt_alpha_ = rt_mixed_ = rt_solid_ = rt_plain_ = rt_overlays_ = rt_seethrough_ = rt_grass_ = rt_late_ =
        rt_decals_ = rt_stencilled_ = 0;
    LOGR("upscaler: survey: water: %u draws reflect or read a cube map, %u bump map; %u of them blended, %u write depth",
         v.water_cube, v.water_bump, v.water_blended, v.water_zwrite);
    if (v.water_seen) LOGR("upscaler: survey: the first water draw: %s", v.water_first.c_str());
    if (effects_ran_ || effects_skipped_)
        LOGR("upscaler: survey: AMBIENT OCCLUSION and REFLECTIONS ran on %u frames since the last survey, skipped %u "
             "(no camera)",
             effects_ran_, effects_skipped_);
    effects_ran_ = effects_skipped_ = 0;
    if (v.fixed_seen) {
        LOGR("upscaler: survey: fixed function projection %s", m(v.proj).c_str());
        LOGR("upscaler: survey: fixed function view %s", m(v.view).c_str());
    }
    if (v.program_seen) {
        LOGR("upscaler: survey: with title shaders, projection %s", m(v.prog_proj).c_str());
        LOGR("upscaler: survey: with title shaders, view %s", m(v.prog_view).c_str());
    }
    for (int i = 0; i < 8; i++) {
        if (!(v.light_enable >> i & 1)) continue;
        const auto& l = v.lights[size_t(i)];
        auto f = [&](int k) { return double(std::bit_cast<float>(l[size_t(k)])); };
        // D3DLIGHT8: type, diffuse, specular, ambient, position, direction, range, falloff, attenuation, theta, phi
        LOGR("upscaler: survey: light %d type %u diffuse %.2f %.2f %.2f ambient %.2f %.2f %.2f position %g %g %g "
             "direction %.3f %.3f %.3f",
             i, l[0], f(1), f(2), f(3), f(9), f(10), f(11), f(13), f(14), f(15), f(16), f(17), f(18));
    }
}

// The stage whose texture a draw's alpha comes from (its alpha test's): 0 to 3, kAlphaNone when no texture's alpha
// reaches it (the vertices' colour or a constant: the test keeps all of the draw or none), kAlphaMixed when more than
// one does, or one read any way but straight from its coordinates (a dot product's, a bump map's, a shadow map's).
// The pixel shader's combiners followed from the stages' fetches to the final alpha, each register's alpha and blue
// (its rgb) by the stages they came from; fixed function, the stages' alpha operations. The golfer's pixel shader
// reads a normal map at stage 0 and takes its alpha from stage 1's colour map.
constexpr int kAlphaNone = -1, kAlphaMixed = -2;
constexpr uint32_t kAlphaOdd = 0x10;  // a stage's texture read other than straight from its coordinates

// a stage whose texture the rays can read as the draw does: a swizzled 2D texture, not a depth buffer (a shadow map)
bool PlainStage(const gpu::State& s, int i) {
    gpu::TextureDesc d;
    // a linear texture's coordinates are in texels, which the rays do not scale
    if (!s.textures[size_t(i)] || !gpu::Describe(s.textures[size_t(i)], d) || d.cube || d.depth > 1 || d.linear)
        return false;
    return d.format < 0x2A || d.format > 0x31;  // the depth formats (D24S8, F24S8, D16, F16, swizzled and linear)
}

// the pixel shader's combiners followed from the stages' fetches (from: each stage's, 0 for none) to the final alpha
uint32_t CombinedAlpha(const uint32_t* d, const uint32_t from[4]) {
    uint32_t a[16] = {}, c[16] = {};  // registers: the stages their alpha and their rgb came from
    for (int i = 0; i < 4; i++) a[8 + i] = c[8 + i] = from[i];
    a[0xC] = a[8];  // r0's alpha starts as t0's
    // an input: its alpha (PS_CHANNEL_ALPHA), else its blue (an alpha input's) or rgb (an rgb input's)
    auto in = [&](uint32_t v) { return (v & 0x10) ? a[v & 0xF] : c[v & 0xF]; };
    uint32_t n = std::min<uint32_t>(d[53] & 0xFF, 8);
    for (uint32_t st = 0; st < n; st++) {
        uint32_t wa[16], wc[16];
        std::copy(a, a + 16, wa);
        std::copy(c, c + 16, wc);
        for (int half = 0; half < 2; half++) {
            bool alpha = half == 1;
            uint32_t inputs = alpha ? d[st] : d[34 + st], out = alpha ? d[26 + st] : d[45 + st];
            uint32_t ab = in(inputs >> 24) | in((inputs >> 16) & 0xFF);
            uint32_t cd = in((inputs >> 8) & 0xFF) | in(inputs & 0xFF);
            uint32_t fl = out >> 12, sum = ab | cd | ((fl & 4) ? a[0xC] : 0);
            uint32_t cd_dst = out & 0xF, ab_dst = (out >> 4) & 0xF, sum_dst = (out >> 8) & 0xF;
            auto put = [&](uint32_t reg, uint32_t stages, bool to_alpha) {
                if (reg == 4 || reg == 5 || (reg >= 8 && reg <= 13)) (to_alpha ? wa : wc)[reg] = stages;
            };
            // as the shader writes them: rgb (blue to alpha with it), then alpha, sum last in each
            put(ab_dst, ab, alpha);
            if (!alpha && (fl & 0x80)) put(ab_dst, ab, true);
            put(cd_dst, cd, alpha);
            if (!alpha && (fl & 0x40)) put(cd_dst, cd, true);
            put(sum_dst, sum, alpha);
        }
        std::copy(wa, wa + 16, a);
        std::copy(wc, wc + 16, c);
    }
    if (!d[8] && !d[9]) return a[0xC];
    uint32_t g = (d[9] >> 8) & 0xFF, reg = g & 0xF;
    if (reg == 0xE) return c[5] | c[0xC];                                   // v1 + r0
    if (reg == 0xF) return c[(d[9] >> 24) & 0xF] | c[(d[9] >> 16) & 0xF];  // E * F
    return (g & 0x10) ? a[reg] : c[reg];
}

int AlphaStage(const gpu::State& s) {
    uint32_t used = 0;
    if (s.ps) {
        // what the stages fetch, then the combiners' answer for that program and those fetches, remembered: the
        // analysis is the same for every draw of a mesh, and a streamed scene has hundreds (render thread only)
        uint32_t modes = s.rs[gpu::kRsPsTextureModes];
        uint32_t from[4] = {};
        uint32_t key = 0;
        for (int i = 0; i < 4; i++) {
            uint32_t m = (modes >> (i * 5)) & 0x1F;
            if (!m || m == 4 || m == 5 || m == 0xA || m == 0x11 || !s.textures[size_t(i)]) continue;  // no fetch
            from[i] = (1u << i) | (m == 1 && PlainStage(s, i) ? 0 : kAlphaOdd);
            key |= (from[i] & kAlphaOdd ? 3u : 1u) << (i * 2);
        }
        struct Cached {
            std::shared_ptr<gpu::PixelShader> ps;  // held, so that its address names this program while cached
            uint32_t key = 0;
            uint32_t used = 0;
        };
        static std::array<Cached, 64> cache;
        size_t at = (std::hash<const void*>{}(s.ps.get()) ^ key * 0x9E3779B9u) & (cache.size() - 1);
        Cached& e = cache[at];
        if (e.ps == s.ps && e.key == key) {
            used = e.used;
        } else {
            used = CombinedAlpha(s.ps->def, from);
            e = {s.ps, key, used};
        }
    } else {
        uint32_t cur = 0, tmp = 0;
        for (int i = 0; i < 4; i++) {
            const auto& t = s.tss[size_t(i)];
            if (t[gpu::kTssColorOp] <= 1) break;
            uint32_t tex = s.textures[size_t(i)] ? (1u << i) | (PlainStage(s, i) ? 0 : kAlphaOdd) : 0;
            auto arg = [&](uint32_t v) {
                switch (v & 0xF) {
                    case 1: return cur;
                    case 2: return tex;
                    case 5: return tmp;
                    default: return 0u;  // the vertices' colours, the texture factor
                }
            };
            uint32_t op = t[gpu::kTssAlphaOp], from = cur;
            if (op == 2) from = arg(t[gpu::kTssAlphaArg1]);
            else if (op == 3) from = arg(t[gpu::kTssAlphaArg2]);
            else if (op > 3) {
                from = arg(t[gpu::kTssAlphaArg1]) | arg(t[gpu::kTssAlphaArg2]) | arg(t[gpu::kTssAlphaArg0]);
                if (op == 13) from |= cur;               // D3DTOP_BLENDCURRENTALPHA
                if (op == 14 || op == 16) from |= tex;   // BLENDTEXTUREALPHA(PM)
            }
            (t[gpu::kTssResultArg] == 5 ? tmp : cur) = from;
        }
        used = cur;
    }
    if (!used) return kAlphaNone;
    if ((used & kAlphaOdd) || std::popcount(used & 0xF) != 1) return kAlphaMixed;
    return std::countr_zero(used & 0xF);
}

// a scene draw that lays down a solid surface (writes depth, is neither the water nor an overlay) streamed out for
// RAY TRACED, its alpha test with it when it keeps texels by one stage's texture alpha (NV2A's GREATER or GEQUAL),
// or a stage's alpha kill (texels of alpha 0 dropped): the rays read that stage's texture through its coordinates
bool Upscaler::Stream(const gpu::State& s, uint32_t triangles, uint32_t& coords) {
    // blended draws are left out too: what the course is made of is drawn opaque or cut out (alpha tested); blended
    // with depth are the course's blend layers over ground already there and the aiming lines
    if (!rt_on_ || !pending_ || water_ || overlay_ || grass_ || !s.simple[gpu::kMZWriteEnable >> 2] ||
        s.simple[gpu::kMBlendEnable >> 2])
        return false;
    // A draw the stencil keeps to part of what it covers is left out too: the rays cannot tell which part shows, and
    // the rest lies where something else was drawn. Links 2004 lays a neighbouring hole's ground where the two holes
    // overlap only where the stencil says no ground is yet; whole, it lies over the hole's own ground in places (a
    // foot or two above it, unseen), and the rays met it there: black patches across that fairway.
    // (XBE_RT_KEEP_STENCIL, a diagnosis: they are kept)
    constexpr uint32_t kStencilAlways = 0x207;  // the NV2A's (GL's) value
    static const bool keep_stencil = std::getenv("XBE_RT_KEEP_STENCIL") != nullptr;
    if (!keep_stencil && s.rs[gpu::kRsStencilEnable] && s.simple[gpu::kMStencilFunc >> 2] != kStencilAlways) {
        rt_stencilled_++;
        return false;
    }
    rt::AlphaTest alpha;
    uint32_t func = s.simple[gpu::kMAlphaFunc >> 2];
    bool tested = s.simple[gpu::kMAlphaTestEnable >> 2] && (func == 0x204 || func == 0x206);
    int stage = tested ? AlphaStage(s) : kAlphaNone;
    if (stage >= 0) {
        alpha.on = true;
        alpha.stage = uint32_t(stage);
        alpha.ref = float(s.simple[gpu::kMAlphaRef >> 2] & 0xFF) / 255.0f + (func == 0x204 ? 0.5f / 255.0f : 0.0f);
    } else {
        // a fetch with its alpha kill on (the pixel shader's stages, or fixed function's while they run)
        for (int i = 0; i < 4 && !alpha.on; i++) {
            if (!s.ps && s.tss[size_t(i)][gpu::kTssColorOp] <= 1) break;
            uint32_t m = s.ps ? (s.rs[gpu::kRsPsTextureModes] >> (i * 5)) & 0x1F : 1;
            if (s.tss[size_t(i)][gpu::kTssAlphaKill] != 4 || m != 1 || !PlainStage(s, i)) continue;
            alpha.on = true;
            alpha.stage = uint32_t(i);
            alpha.ref = 0.5f / 255.0f;
        }
    }
    (stage >= 0 ? rt_alpha_ : stage == kAlphaMixed ? rt_mixed_ : tested ? rt_solid_ : rt_plain_)++;
    coords = alpha.stage;
    // the game's own shadow map is lit while RAY TRACED SHADOWS run (ShadowMapsLit), so everything, the golfer too,
    // casts the sun's shadow by the rays
    // XBE_RT_BISECT's: the draws of one vertex shader left out (F4 steps through the last frame's, F5 brings all back)
    if (Bisecting()) {
        auto it = std::find_if(rt_vs_now_.begin(), rt_vs_now_.end(),
                               [&](const std::pair<uint32_t, uint32_t>& e) { return e.first == s.vs_handle; });
        if (it == rt_vs_now_.end()) rt_vs_now_.push_back({s.vs_handle, 1});
        else it->second++;
        if (s.vs_handle == rt_skip_vs_) return false;
    }
    // the survey: the formats of the textures alpha tested for the rays
    if (alpha.on) {
        gpu::TextureDesc d;
        uint32_t f = s.textures[alpha.stage] && gpu::Describe(s.textures[alpha.stage], d) ? d.format : ~0u;
        auto it = std::find_if(rt_alpha_formats_.begin(), rt_alpha_formats_.end(),
                               [&](const std::pair<uint32_t, uint32_t>& e) { return e.first == f; });
        if (it == rt_alpha_formats_.end()) rt_alpha_formats_.push_back({f, 1});
        else it->second++;
    }
    return rt_.Take(frames_, triangles, alpha, false, s.vs_handle);
}

// a draw into the game's shadow map: the sun from its camera (an orthographic view looking along the sunlight: its z
// axis, the view transform's third column, points away from the sun)
void Upscaler::ShadowPass(const gpu::State& s) {
    SurveyShadow(s);
    const auto& v = s.transforms[2];
    const auto& p = s.transforms[3];
    float x = -v[2], y = -v[6], z = -v[10];
    float len = std::sqrt(x * x + y * y + z * z);
    // an orthographic projection (w 1) and a unit axis, the sun above the horizon (the world is z up)
    if (p[15] != 1.0f || p[11] != 0.0f || !(len > 0.9f && len < 1.1f) || !(z > 0.0f)) return;
    // the sun the game's shadow camera looks along moving (more than about 2 degrees from the last one logged): the
    // ray traced shadows follow it
    static float logged[3] = {};
    if (sun_logged_ && (x * logged[0] + y * logged[1] + z * logged[2]) / len < 0.9994f) {
        UPSCALER_LOG_FIRST(24, "upscaler: the sun moved: towards it %.3f %.3f %.3f, %.1f degrees up",
                           double(x / len), double(y / len), double(z / len), double(std::asin(z / len) * 57.29578f));
        logged[0] = x / len;
        logged[1] = y / len;
        logged[2] = z / len;
    } else if (!sun_logged_) {
        logged[0] = x / len;
        logged[1] = y / len;
        logged[2] = z / len;
    }
    sun_world_[0] = x / len;
    sun_world_[1] = y / len;
    sun_world_[2] = z / len;
    sun_seen_ = true;
    if (!sun_logged_) {
        sun_logged_ = true;
        LOGR("upscaler: the sun (from the game's shadow map camera): towards it %.3f %.3f %.3f, %.1f degrees up",
             double(sun_world_[0]), double(sun_world_[1]), double(sun_world_[2]),
             double(std::asin(sun_world_[2]) * 57.29578f));
    }
}

void Upscaler::SurveyShadow(const gpu::State& s) {
    SceneSurvey& v = survey_;
    v.shadow++;
    if (v.shadow_seen) return;
    v.shadow_seen = true;
    v.shadow_program = (s.vs_handle & 1) ? 1u : 0u;
    v.shadow_proj = s.transforms[3];
    v.shadow_view = s.transforms[2];
    for (size_t i = 0; i < v.shadow_c.size(); i++) v.shadow_c[i] = s.vsc[96 + i];  // c0 is register 96
}

bool Upscaler::BakedShadows(const gpu::TextureDesc& d) {
    if (d.format != 0x0C || d.cube || d.depth > 1 || d.linear || d.width != d.height || d.width < 512) return false;
    const uint8_t* p = static_cast<const uint8_t*>(kernel::HostPtr(d.data));
    uint32_t blocks = (d.width / 4) * (d.height / 4);
    uint64_t sig = 0xCBF29CE484222325ull;
    for (uint32_t i = 0; i < 16; i++) {
        uint64_t v;
        std::memcpy(&v, p + size_t(blocks / 16 * i) * 8, 8);
        sig = (sig ^ v) * 0x100000001B3ull;
    }
    Baked& b = baked_[d.data];
    if (b.sig == sig) return b.yes;
    b.sig = sig;
    // each block's two colours (R5G6B5): grey when red, green and blue agree, white when every texel is 0xFFFF, dark
    // when a colour is under a quarter
    uint32_t grey = 0, white = 0, dark = 0;
    for (uint32_t i = 0; i < blocks; i++) {
        uint16_t c[2];
        uint32_t idx;
        std::memcpy(c, p + size_t(i) * 8, 4);
        std::memcpy(&idx, p + size_t(i) * 8 + 4, 4);
        bool g = true;
        for (uint16_t e : c) {
            int r = (e >> 11) * 2, gr = (e >> 5) & 63, bl = (e & 31) * 2;
            g = g && std::abs(r - gr) <= 2 && std::abs(bl - gr) <= 2;
        }
        grey += g;
        white += (c[0] == 0xFFFF && (c[1] == 0xFFFF || idx == 0)) || (c[1] == 0xFFFF && idx == 0x55555555u);
        dark += ((c[0] >> 5) & 63) < 16 || ((c[1] >> 5) & 63) < 16;
    }
    b.yes = grey >= blocks / 100 * 98 && white >= blocks / 10 * 3 && dark >= blocks / 100;
    if (b.yes)
        LOGR("upscaler: the course's baked sun shadows (%ux%u at %08X: %u%% white, %u%% dark) read as lit while RAY "
             "TRACED SHADOWS run",
             d.width, d.height, d.data, white * 100 / blocks, dark * 100 / blocks);
    return b.yes;
}

// (a HUD draw tests no depth; the depth buffer may still be set, unused)
void Upscaler::Hud(const gpu::State& s) {
    if (!(s.vs_handle & 1) || s.rs[gpu::kRsZEnable] || s.rs[gpu::kRsStencilEnable] || !s.rt.header ||
        !fronts_.count(Virtual(s.rt.data)))
        return;
    auto end = hud_vs_.begin() + hud_vs_count_;
    if (std::find(hud_vs_.begin(), end, s.vs_handle) != end || hud_vs_count_ == kHudShaders) return;
    hud_vs_[hud_vs_count_++] = s.vs_handle;
}

// PS_TEXTUREMODES 0xB, 0xC and 0x12: the dot products' normal reflecting the eye into a cube map (the course's water:
// stage 3 reflects the sky's cube, which the game draws a face of each frame); 6 and 7: bump env map
uint32_t Upscaler::Water(const gpu::State& s) const {
    uint32_t modes = s.ps ? s.rs[gpu::kRsPsTextureModes] : 0;
    for (int i = 0; i < 4; i++) {
        uint32_t m = (modes >> (i * 5)) & 0x1F;
        if (s.ps && (m == 0xB || m == 0xC || m == 0x12)) return 1;
        if (s.ps && (m == 6 || m == 7)) return 2;
        uint32_t t = s.textures[size_t(i)];
        if (!t) continue;
        // a stage that is used: its texture mode set, or its colour operation on (above D3DTOP_DISABLE)
        if (s.ps ? !m : s.tss[size_t(i)][gpu::kTssColorOp] <= 1) continue;
        gpu::TextureDesc d;
        if (gpu::Describe(t, d) && d.cube) return 1;
    }
    return 0;
}

// D3DTRANSFORMSTATETYPE's view and projection
constexpr size_t kViewTransform = 2, kProjectionTransform = 3;

void Upscaler::Camera(const gpu::State& s) {
    if (!s.simple[gpu::kMZWriteEnable >> 2]) return;
    const auto& proj = s.transforms[kProjectionTransform];
    for (CameraSeen& c : cameras_) {
        if (c.draws && c.proj != proj) continue;
        if (!c.draws) {
            c.proj = proj;
            c.view = s.transforms[kViewTransform];
        }
        c.draws++;
        return;
    }
}

void Upscaler::Effects(gpu::Context& c, uint32_t rw, uint32_t rh) {
    sun_ran_ = false;  // until the sun's rays run this frame
    uint32_t rtocc = g_rt_occlusion % kRtOcclusionCount, rtsun = g_rt_shadows % kRtShadowCount;
    // RAY TRACED AO takes the screen space occlusion's place
    uint32_t occlusion = rtocc ? 0 : g_ambient_occlusion % kOcclusionCount, reflect = g_reflections % kReflectionCount;
    if (!occlusion && !reflect && !rtocc && !rtsun) return;
    const CameraSeen* cam = nullptr;
    for (const CameraSeen& k : cameras_)
        if (k.draws && (!cam || k.draws > cam->draws)) cam = &k;
    // a perspective projection, D3D's rows: x and y scales, z by A and B ([2][2], [3][2]), w the view depth
    const float* p = cam ? cam->proj.data() : nullptr;
    if (!p || !(p[0] > 0) || !(p[5] > 0) || p[11] != 1.0f || p[15] != 0.0f || p[14] == 0.0f) {
        UPSCALER_LOG_FIRST(4, "upscaler: no perspective camera this frame (%s), the lighting effects skip it",
                           cam ? "its projection is not one" : "no draw wrote depth");
        effects_skipped_++;
        return;
    }
    // the reversed depth buffer's d is 1 less the projection's z over w: (1 - A) - B / z, so z = B / ((1 - A) - d)
    float a = 1.0f - p[10], b = p[14];
    // the world is z up: its up in view space is the view transform's third row
    const float* v = cam->view.data();
    float up[3] = {v[8], v[9], v[10]};
    float len = std::sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
    if (!(len > 0.5f && len < 2.0f)) {
        up[0] = up[2] = 0;
        up[1] = len = 1;
    }
    if (!effects_logged_) {
        effects_logged_ = true;
        LOGR("upscaler: lighting effects (AMBIENT OCCLUSION %s, RAY TRACED AO %s, RAY TRACED SHADOWS %s, REFLECTIONS "
             "%s): camera x %g y %g, view depth %g / (%g - d) (near %g), up %.3f %.3f %.3f, %ux%u",
             kOcclusion[occlusion].name, kRtOcclusion[rtocc].name, kRtShadow[rtsun].name, kReflectionNames[reflect],
             double(p[0]), double(p[5]), double(b), double(a), double(b / (a - 1.0f)), double(up[0] / len),
             double(up[1] / len), double(up[2] / len), rw, rh);
    }
    if (!EnsureImage(c, effect_, kEffectFormat, rw, rh, true, kRtvEffect, true)) return;
    // readable by the passes and by the rays' compute shaders
    constexpr D3D12_RESOURCE_STATES kPixel = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
    constexpr D3D12_RESOURCE_STATES kTarget = D3D12_RESOURCE_STATE_RENDER_TARGET;
    constexpr D3D12_RESOURCE_STATES kUav = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    c.Transition(depth_.res.Get(), depth_.state, kPixel);
    c.Transition(motion_.res.Get(), motion_.state, kPixel);
    float frame = float(stipple_frame_ % 64);

    // the rays: the frame's streamed draws built into a structure in view space (a streamed vertex is console pixels
    // times w, and w: x = (2 px / width - 1) w / P11, y = (1 - 2 py / height) w / P22, z = w)
    bool built = false;
    rt::Params rp;
    if ((rtocc || rtsun) && rt_on_ && guest_w_ && guest_h_) {
        float sx = float(guest_w_), sy = float(guest_h_);
        float to_view[12] = {2.0f / (sx * p[0]), 0, -1.0f / p[0], 0,  //
                             0, -2.0f / (sy * p[5]), 1.0f / p[5], 0,  //
                             0, 0, 1, 0};
        rt_draws_ = rt_.Draws();
        rt_triangles_ = rt_.Triangles();
        rt_dropped_ = rt_.Dropped();
        c.GpuMark("RT build");
        built = rt_.Build(c, to_view);
        if (!built)
            UPSCALER_LOG_FIRST(4, "upscaler: the rays did not run this frame (%u draws streamed), the screen space "
                                  "effects in their place",
                               rt_.Draws());
        float cam4[4] = {1.0f / p[0], 1.0f / p[5], a, b};
        std::copy(cam4, cam4 + 4, rp.cam);
        rp.size[0] = rw;
        rp.size[1] = rh;
    }

    // ambient occlusion and the water's depth into effect_: RAY TRACED AO's rays at its resolution, then resolved
    // to the full one; or the screen space occlusion (HIGH in a frame the rays could not run), or the water alone
    bool traced = false;
    if (rtocc && built) {
        const RtOcclusion& lv = kRtOcclusion[rtocc];
        uint32_t lw = (rw + lv.scale - 1) / lv.scale, lh = (rh + lv.scale - 1) / lv.scale;
        rt::Params op = rp;
        float occ[4] = {kRtOcclusionReach, kRtOcclusionStrength, lv.rays, kRtOcclusionFar};
        std::copy(occ, occ + 4, op.occ);
        op.size[2] = lw;
        op.size[3] = lh;
        op.scale[0] = lv.scale;
        if (EnsureImage(c, rt_raw_, DXGI_FORMAT_R32_FLOAT, lw, lh, false, 0)) {
            c.Transition(rt_raw_.res.Get(), rt_raw_.state, kUav);
            rt::Images im;
            im.depth = depth_.res.Get();
            im.motion = motion_.res.Get();
            im.raw_out = rt_raw_.res.Get();
            c.GpuMark("RT AO rays");
            if (rt_.Run(c, rt::Pass::Occlusion, op, im, lw, lh)) {
                c.Transition(rt_raw_.res.Get(), rt_raw_.state, kPixel);
                c.Transition(effect_.res.Get(), effect_.state, kUav);
                im.raw_out = nullptr;
                im.raw = rt_raw_.res.Get();
                im.effect = effect_.res.Get();
                c.GpuMark("RT AO resolve");
                traced = rt_.Run(c, rt::Pass::OcclusionResolve, op, im, rw, rh);
            }
        }
        if (traced) {
            rt_ran_++;
            if (!rt_logged_) {
                rt_logged_ = true;
                LOGR("upscaler: RAY TRACED AO %s: %ux%u, %.0f rays a pixel; %u draws, %u triangles (%u did not fit)",
                     lv.name, lw, lh, double(lv.rays), rt_draws_, rt_triangles_, rt_dropped_);
            }
        }
    }
    if (!traced) {
        c.GpuMark("AO");
        uint32_t level = rtocc ? kOcclusionFallback : occlusion;
        float k[8] = {1.0f / p[0], 1.0f / p[5], a, b, kOcclusionRadius, kOcclusion[level].strength, frame,
                      kOcclusionMaxScreen * float(rh)};
        if (level && !EnsureImage(c, effect2_, kEffectFormat, rw, rh, true, kRtvEffect2)) return;
        c.Transition(effect_.res.Get(), effect_.state, kTarget);
        ID3D12Resource* src[3] = {motion_.res.Get(), depth_.res.Get(), nullptr};
        DXGI_FORMAT fmt[3] = {gpu::kMotionFormat, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_FLOAT};
        if (!c.Pass(kLightHlsl, level ? "ao" : "mark", kEffectFormat, Rtv(kRtvEffect), rw, rh, src, fmt, k, -1)) {
            UPSCALER_LOG_FIRST(1, "upscaler: AMBIENT OCCLUSION's pass did not compile");
            return;
        }
        // across, then down
        for (int pass = 0; level && pass < 2; pass++) {
            Image& from = pass ? effect2_ : effect_;
            Image& to = pass ? effect_ : effect2_;
            c.Transition(from.res.Get(), from.state, kPixel);
            c.Transition(to.res.Get(), to.state, kTarget);
            float q[8] = {k[0], k[1], a, b, pass ? 0.0f : 1.0f, pass ? 1.0f : 0.0f, 0, 0};  // across, down
            ID3D12Resource* bsrc[3] = {from.res.Get(), depth_.res.Get(), nullptr};
            DXGI_FORMAT bfmt[3] = {kEffectFormat, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_FLOAT};
            if (!c.Pass(kLightHlsl, "aoblur", kEffectFormat, Rtv(pass ? kRtvEffect : kRtvEffect2), rw, rh, bsrc,
                        bfmt, q, -1))
                return;
        }
    }

    // the sun's shadow into effect_'s z: the level's rays at its resolution, then resolved up to the full one
    bool shadowed = false;
    if (rtsun && built && sun_seen_ && rt::EffectLoads(c.Device())) {
        rt::Params sp = rp;
        // towards the sun in view space: the world's direction through the view transform's rotation (row vectors)
        for (int i = 0; i < 3; i++)
            sp.sun[i] = sun_world_[0] * v[0 * 4 + i] + sun_world_[1] * v[1 * 4 + i] + sun_world_[2] * v[2 * 4 + i];
        sp.sun[3] = kSunCone;
        const RtShadow& lv = kRtShadow[rtsun];
        uint32_t lw = (rw + lv.scale - 1) / lv.scale, lh = (rh + lv.scale - 1) / lv.scale;
        sp.size[2] = lw;
        sp.size[3] = lh;
        sp.scale[0] = lv.scale;
        // the jitter the depth buffer was drawn with (Locate looks through the pixel where it was before), and the
        // diagnoses: XBE_RT_FLAT the triangles' own normals for the fade, XBE_RT_NO_LOCATE the depth buffer's surface
        std::memcpy(&sp.scale[1], &jitter_px_[0], sizeof(float));
        std::memcpy(&sp.scale[2], &jitter_px_[1], sizeof(float));
        static const uint32_t sun_flags = (std::getenv("XBE_RT_FLAT") ? 1u : 0u) |
                                          (std::getenv("XBE_RT_NO_LOCATE") ? 2u : 0u);
        sp.scale[3] = sun_flags;
        sp.sunq[0] = lv.rays;
        sp.sunq[1] = float(lv.footprint);
        sp.sunq[2] = lv.leaf_mip;
        sp.sunq[3] = lv.leaf_ref;
        // XBE_RT_LEAF_MIP2 (a diagnosis): every level reads the leaves at mip 2, reference x 0.75, as before 2026-12-08
        static const bool leaf_mip2 = std::getenv("XBE_RT_LEAF_MIP2") != nullptr;
        if (leaf_mip2) {
            sp.sunq[2] = 2;
            sp.sunq[3] = 0.75f;
        }
        if (!sun_level_logged_[rtsun]) {
            sun_level_logged_[rtsun] = true;
            LOGR("upscaler: RAY TRACED SHADOWS %s: %ux%u, %.0f rays a pixel, resolved over %u by %u, leaves at mip %.0f",
                 lv.name, lw, lh, double(lv.rays), lv.footprint, lv.footprint, double(lv.leaf_mip));
        }
        if (EnsureImage(c, rt_sun_, DXGI_FORMAT_R32_FLOAT, lw, lh, false, 0)) {
            c.Transition(rt_sun_.res.Get(), rt_sun_.state, kUav);
            rt::Images im;
            im.depth = depth_.res.Get();
            im.motion = motion_.res.Get();
            im.raw_out = rt_sun_.res.Get();
            c.GpuMark("RT shadow rays");
            if (rt_.Run(c, rt::Pass::Sun, sp, im, lw, lh)) {
                c.Transition(rt_sun_.res.Get(), rt_sun_.state, kPixel);
                c.Transition(effect_.res.Get(), effect_.state, kUav);
                im.raw_out = nullptr;
                im.raw = rt_sun_.res.Get();
                im.effect = effect_.res.Get();
                c.GpuMark("RT shadow resolve");
                shadowed = rt_.Run(c, rt::Pass::SunResolve, sp, im, rw, rh);
            }
        }
    }
    sun_ran_ = shadowed;
    if (rtsun && !shadowed)
        UPSCALER_LOG_FIRST(4, "upscaler: RAY TRACED SHADOWS did not run this frame (%s)",
                           !built ? "no rays" : !sun_seen_ ? "the game has not drawn its shadow map yet, no sun"
                                                           : "the GPU cannot read and write the effect image at once");

    c.GpuMark("lighting pass");
    c.Transition(effect_.res.Get(), effect_.state, kPixel);
    // the scene's colour read from a copy while the pass draws over it
    ID3D12Resource* colour = c.Feedback(*low_rt_);
    if (!colour) return;
    c.Transition(low_rt_->res.Get(), low_rt_->state, kTarget);
    float q[8] = {1.0f / p[0], 1.0f / p[5], a, b, up[0] / len, up[1] / len, up[2] / len, reflect ? 1.0f + frame : 0.0f};
    ID3D12Resource* src[3] = {colour, depth_.res.Get(), effect_.res.Get()};
    DXGI_FORMAT fmt[3] = {low_rt_->fmt, DXGI_FORMAT_R32_FLOAT, kEffectFormat};
    bool show_ao = rtocc ? kRtOcclusion[rtocc].show : kOcclusion[occlusion].show;
    const char* entry = show_ao                    ? "lightao"
                        : kRtShadow[rtsun].show    ? "lightsun"
                        : reflect == kReflectionShow ? "lightmark"
                                                     : "light";
    if (!c.Pass(kLightHlsl, entry, low_rt_->fmt, c.View(*low_rt_), rw, rh, src, fmt, q, -1))
        UPSCALER_LOG_FIRST(1, "upscaler: the lighting effects' last pass did not compile");
    else {
        UPSCALER_LOG_FIRST(1, "upscaler: the lighting effects ran, %ux%u", rw, rh);
        effects_ran_++;
    }
}

void Upscaler::Present(gpu::Context& c, gpu::Target* front) {
    c.GuestSize(guest_w_, guest_h_);
    // Reflex (FRAME GENERATION DLSS): the title's frame is in, what is left is drawing and showing it
    if (g_reflex_on) {
        Marker(sl::PCLMarker::eSimulationEnd);
        Marker(sl::PCLMarker::eRenderSubmitStart);
    }
    // the scene survey: the first big scene, then once a minute, five times a session
    uint64_t now = c.Presents();
    if (survey_.draws >= 50 && surveys_logged_ < 5 && (!surveys_logged_ || now - survey_at_ >= 3600)) {
        LogSurvey();
        surveys_logged_++;
        survey_at_ = now;
    }
    if (front && front->gw == guest_w_ && front->gh == guest_h_) fronts_[front->data] = front;
    if (mode_ && phase_ == kScene && begun_ && front && front->data == scene_rt_) Upscale(c, *front);  // no HUD
    survey_ = SceneSurvey{};
    cameras_ = {};
    // the next frame's draws stream out for the rays when a RAY TRACED level is on and the GPU can trace them
    frames_++;
    if (Bisecting()) {
        rt_vs_last_.swap(rt_vs_now_);
        rt_vs_now_.clear();
    }
    if (!mode_ || !(g_rt_shadows % kRtShadowCount)) sun_ran_ = false;  // the game's shadow map back
    rt_on_ = mode_ && (g_rt_occlusion % kRtOcclusionCount || g_rt_shadows % kRtShadowCount) &&
             !*rt::Unavailable(c.Device());
    bool sweep = rt_on_ && g_rt_shadows % kRtShadowCount && sun_seen_;
    g_ray_cull_margin.store(!rt_on_                         ? 0.0f
                            : sweep                         ? kRtShadowCullMargin
                            : g_rt_shadows % kRtShadowCount ? kRtShadowNoSunMargin
                                                            : kRtOcclusionCullMargin,
                            std::memory_order_relaxed);
    for (int i = 0; i < 3; i++) g_ray_sun[i].store(sun_world_[i], std::memory_order_relaxed);
    g_ray_sun_on.store(sweep, std::memory_order_release);
    // a frame without the scene (a menu, a load) breaks FSR's history
    if (!upscaled_now_) reset_history_ = true;
    upscaled_ = upscaled_now_;
    // the scene frame generation works from, until the swap: none in a frame without it
    fg_shown_ = upscaled_now_ ? fg_now_ : FgScene{};
    fg_now_ = FgScene{};
    phase_ = kNone;
    pending_ = begun_ = hud_ = resumed_ = depth_copied_ = touched_full_ = cleared_colour_ = upscaled_now_ = false;
    low_rt_ = low_ds_ = nullptr;
    // Streamline's token stays until the swap (Presenting), frame generation's tags and markers go with it
}

// ---- FRAME GENERATION ----

// FRAME GENERATION FSR: the swap chain is FidelityFX's, which shows a generated frame before each of the title's (the
// game's queue draws both), made around Streamline (g_raw_factory); the usual one (Streamline's, when it runs) for
// any other pick, when the files are not there yet, or when it cannot be made. At the start, and again whenever
// SwapChainStale asks.
bool Upscaler::SwapChain(IDXGIFactory4* factory, ID3D12CommandQueue* queue, HWND hwnd, DXGI_SWAP_CHAIN_DESC1& desc,
                         ComPtr<IDXGISwapChain1>& out) {
    g_fg_swap_made = false;
    if (g_frame_generation % kFgCount != kFgFsr || g_fg_failed) return false;
    bool dlls = DllsPresent(), fg = FgDllPresent();
    if (!dlls || !fg) {
        if (!dlls && g_fetch == kFetchIdle) FetchDlls();
        if (!fg && g_fg_fetch == kFetchIdle) FetchFgDll();
        LOGR("upscaler: FRAME GENERATION FSR needs AMD FidelityFX's files, which are being downloaded; it starts once "
             "they are");
        return false;
    }
    if (!ffx_.create) {
        load_tried_ = true;
        if (!LoadFfx(ffx_, true)) {
            broken_ = g_broken = true;
            g_fg_failed = true;
            return false;
        }
    }
    if (!ffx_.fg) {
        // FSR was loaded before frame generation's DLL was there: it now, for the loader to find
        fs::path p = DllDir() / kFgDll.name;
        if (LoadLibraryExW(p.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH)) ffx_.fg = ffx_.configure != nullptr;
        else LOGE("upscaler: %s could not be loaded (error %lu)", p.string().c_str(), GetLastError());
    }
    if (!ffx_.fg) {
        LOGE("upscaler: FSR's frame generation could not be loaded; FRAME GENERATION is off until it is picked again");
        g_fg_failed = true;
        return false;
    }
    ffxCreateContextDescFrameGenerationSwapChainVersionDX12 version{};
    version.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATIONSWAPCHAIN_VERSION_DX12;
    version.version = FFX_FRAMEGENERATION_SWAPCHAIN_DX12_VERSION;
    ffxCreateContextDescFrameGenerationSwapChainForHwndDX12 sc{};
    sc.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATIONSWAPCHAIN_FOR_HWND_DX12;
    sc.header.pNext = &version.header;
    IDXGISwapChain4* made = nullptr;
    sc.swapchain = &made;
    sc.hwnd = hwnd;
    sc.desc = &desc;
    sc.fullscreenDesc = nullptr;
    sc.dxgiFactory = g_raw_factory ? g_raw_factory.Get() : factory;
    sc.gameQueue = queue;
    ffxReturnCode_t r = ffx_.create(&fg_swap_ctx_, &sc.header, nullptr);
    if (r != FFX_API_RETURN_OK || !made) {
        LOGE("upscaler: FSR's frame generation could not make the swap chain (%u); FRAME GENERATION is off until it is "
             "picked again",
             unsigned(r));
        fg_swap_ctx_ = nullptr;
        g_fg_failed = true;
        return false;
    }
    out.Attach(made);  // the reference the call gave
    fg_swap_ = made;
    g_fg_swap_made = true;
    LOGR("upscaler: FSR frame generation's swap chain, %ux%u", desc.Width, desc.Height);
    return true;
}

// the picked frame generation is up, its swap chain the game's, and the upscaler runs (frame generation works from its
// scene)
bool Upscaler::FgActive() const {
    uint32_t want = g_frame_generation % kFgCount;
    if (want == kFgOff || !mode_ || g_fg_failed) return false;
    return want == kFgFsr ? fg_swap_ != nullptr : !fg_swap_ && g_sl.hooked && g_sl.dlssg;
}

ID3D12Resource* Upscaler::HudLess(DXGI_FORMAT& fmt) {
    if (!fg_shown_.pic || !FgActive()) return nullptr;
    fmt = DXGI_FORMAT_R8G8B8A8_UNORM;
    return fg_shown_.pic;
}

// the frame is drawn: frame generation told of it (on when there is a scene and its picture without the HUD, off for
// a menu or a load), its inputs given
void Upscaler::Swap(gpu::Context& c, ID3D12Resource* bb, ID3D12Resource* hudless, const uint32_t rect[4]) {
    bool on = hudless && fg_shown_.pic && FgActive() && depth_.res && motion_.res;
    if (on) {
        // left for DLSS 5 or the lighting's passes to read: back where the dispatches read them
        constexpr D3D12_RESOURCE_STATES kRead = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        c.Transition(depth_.res.Get(), depth_.state, kRead);
        c.Transition(motion_.res.Get(), motion_.state, kRead);
    }
    // Reflex on before DLSS's frame generation is; off a second after it is, as its pacing thread finishes the frames
    // it still holds by Reflex's markers (turned off together, it waited for them and the game stalled)
    bool reflex = g_frame_generation % kFgCount == kFgDlss && !fg_swap_ && g_sl.hooked && g_sl.dlssg && !g_fg_failed;
    if (reflex) {
        SetReflex(true);
        reflex_hold_ = kReflexHold;
    }
    if (fg_swap_) on = SwapFsr(c, bb, hudless, rect, on);
    else if (g_sl.dlssg) on = SwapDlss(c, hudless, rect, on);
    else on = false;
    if (!reflex) {
        if (reflex_hold_) reflex_hold_--;
        else SetReflex(false);
    }
    if (on != fg_on_ && fg_toggles_ < 16) {
        fg_toggles_++;
        LOGR("upscaler: frame generation %s", on ? "on" : "off (no scene to generate from, or it was turned off)");
    }
    fg_on_ = on;
    g_fg_running = on;
}

// FSR: the generating context told of the swap chain and the frame without its HUD, then given this frame's depth and
// motion; its frames are generated as the swap chain presents
bool Upscaler::SwapFsr(gpu::Context& c, ID3D12Resource* bb, ID3D12Resource* hudless, const uint32_t rect[4], bool on) {
    D3D12_RESOURCE_DESC bd = bb->GetDesc();
    if (on && !EnsureFsrFg(uint32_t(bd.Width), bd.Height, fg_shown_.rw, fg_shown_.rh)) on = false;
    if (!fg_ctx_) return false;
    ffxConfigureDescFrameGeneration cfg{};
    cfg.header.type = FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION;
    cfg.swapChain = fg_swap_;
    cfg.presentCallback = nullptr;  // the HUD and menus kept from the title's frame, as FidelityFX finds them
    cfg.frameGenerationCallback = FsrGenerate;
    cfg.frameGenerationCallbackUserContext = this;
    cfg.frameGenerationEnabled = on;
    cfg.allowAsyncWorkloads = false;
    cfg.HUDLessColor = on ? ffxApiGetResourceDX12(hudless, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ) : FfxApiResource{};
    cfg.flags = 0;
    cfg.onlyPresentGenerated = false;
    cfg.generationRect = {int32_t(rect[0]), int32_t(rect[1]), int32_t(rect[2]), int32_t(rect[3])};
    cfg.frameID = fg_frame_;
    ffxReturnCode_t r = ffx_.configure(&fg_ctx_, &cfg.header);
    if (r != FFX_API_RETURN_OK) {
        UPSCALER_LOG_FIRST(8, "upscaler: FSR frame generation did not take its settings (%u)", unsigned(r));
        on = false;
    }
    if (on) {
        ffxDispatchDescFrameGenerationPrepareV2 p{};
        p.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE_V2;
        p.frameID = fg_frame_;
        p.flags = 0;
        p.commandList = c.List();
        p.renderSize = {fg_shown_.rw, fg_shown_.rh};
        p.jitterOffset = {fg_shown_.jitter[0], fg_shown_.jitter[1]};
        p.motionVectorScale = {float(fg_shown_.rw), float(fg_shown_.rh)};  // the shaders write uv
        p.frameTimeDelta = fg_shown_.ms;
        p.reset = fg_shown_.reset;
        p.cameraNear = kCameraNear;
        p.cameraFar = kCameraFar;
        p.cameraFovAngleVertical = kCameraFov;
        p.viewSpaceToMetersFactor = kMetres;
        p.depth = ffxApiGetResourceDX12(depth_.res.Get(), FFX_API_RESOURCE_STATE_COMPUTE_READ);
        p.motionVectors = ffxApiGetResourceDX12(motion_.res.Get(), FFX_API_RESOURCE_STATE_COMPUTE_READ);
        // the motion vectors hold the camera's movement: the camera itself only has to be valid
        p.cameraUp[1] = 1;
        p.cameraRight[0] = 1;
        p.cameraForward[2] = 1;
        r = ffx_.dispatch(&fg_ctx_, &p.header);
        c.Restore();  // FidelityFX set its own heaps and signature
        if (r != FFX_API_RETURN_OK) {
            UPSCALER_LOG_FIRST(8, "upscaler: FSR frame generation's preparation failed (%u)", unsigned(r));
            if (++fg_failures_ >= 30) {
                LOGE("upscaler: FSR frame generation keeps failing, FRAME GENERATION is off until it is picked again");
                g_fg_failed = true;
            }
            on = false;
        }
    }
    fg_frame_++;
    return on;
}

// called by the swap chain as it presents: the frame generated between the last frame and this one
ffxReturnCode_t Upscaler::FsrGenerate(ffxDispatchDescFrameGeneration* params, void* self) {
    Upscaler* u = static_cast<Upscaler*>(self);
    return u->ffx_.dispatch(&u->fg_ctx_, &params->header);
}

// FSR's generating context, for this back buffer and scenes up to this size; made again when either grows past it
bool Upscaler::EnsureFsrFg(uint32_t dw, uint32_t dh, uint32_t rw, uint32_t rh) {
    if (fg_ctx_ && fg_dw_ == dw && fg_dh_ == dh && rw <= fg_mw_ && rh <= fg_mh_) return true;
    if (g_fg_failed || !dev_) return false;
    DestroyFsrFg();
    ffxCreateBackendDX12Desc backend{};
    backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
    backend.device = dev_;
    ffxCreateContextDescFrameGenerationVersion version{};
    version.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION_VERSION;
    version.header.pNext = &backend.header;
    version.version = FFX_FRAMEGENERATION_VERSION;
    ffxCreateContextDescFrameGeneration cd{};
    cd.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION;
    cd.header.pNext = &version.header;
    cd.flags = FFX_FRAMEGENERATION_ENABLE_DEPTH_INVERTED;  // depth 1 near, 0 far
    cd.displaySize = {dw, dh};
    cd.maxRenderSize = {std::max(dw, rw), std::max(dh, rh)};
    cd.backBufferFormat = ffxApiGetSurfaceFormatDX12(DXGI_FORMAT_B8G8R8A8_UNORM);
    ffxReturnCode_t r = ffx_.create(&fg_ctx_, &cd.header, nullptr);
    if (r != FFX_API_RETURN_OK) {
        LOGE("upscaler: FSR frame generation could not start (%u): this GPU or driver may not run it; FRAME "
             "GENERATION is off until it is picked again",
             unsigned(r));
        fg_ctx_ = nullptr;
        g_fg_failed = true;
        return false;
    }
    fg_dw_ = dw;
    fg_dh_ = dh;
    fg_mw_ = cd.maxRenderSize.width;
    fg_mh_ = cd.maxRenderSize.height;
    ffxQueryGetProviderVersion v{};
    v.header.type = FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION;
    ffx_.query(&fg_ctx_, &v.header);
    LOGR("upscaler: %s frame generation for %ux%u, scenes up to %ux%u", v.versionName ? v.versionName : "FSR", dw, dh,
         fg_mw_, fg_mh_);
    return true;
}

// the swap chain stops generating and shows what it has, then the context goes
void Upscaler::DestroyFsrFg() {
    if (!fg_ctx_) return;
    ffxConfigureDescFrameGeneration cfg{};
    cfg.header.type = FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION;
    cfg.swapChain = fg_swap_;
    cfg.frameGenerationEnabled = false;
    cfg.frameID = fg_frame_++;
    ffx_.configure(&fg_ctx_, &cfg.header);
    ffxDispatchDescFrameGenerationSwapChainWaitForPresentsDX12 wait{};
    wait.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATIONSWAPCHAIN_WAIT_FOR_PRESENTS_DX12;
    if (fg_swap_ctx_) ffx_.dispatch(&fg_swap_ctx_, &wait.header);
    ffx_.destroy(&fg_ctx_, nullptr);
    fg_ctx_ = nullptr;
}

// the swap chain is not the kind the pick needs: FidelityFX's for FRAME GENERATION FSR (once its files are there),
// Streamline's for FRAME GENERATION DLSS (when it runs here). Picked OFF, the swap chain stays as it is. Each present.
bool Upscaler::SwapChainStale() {
    if (g_fg_failed) return false;
    switch (g_frame_generation % kFgCount) {
        case kFgFsr: {
            if (fg_swap_) return false;
            uint64_t now = GetTickCount64();
            if (!fsr_fg_checked_ || now - fsr_fg_checked_ > 2000) {
                fsr_fg_ready_ = DllsPresent() && FgDllPresent();
                fsr_fg_checked_ = now;
            }
            return fsr_fg_ready_;
        }
        case kFgDlss: return fg_swap_ && g_sl.hooked && g_sl.dlssg;
        default: return false;
    }
}

// the backend is about to let go of the swap chain and make it again (SwapChainStale), the GPU idle: FSR's generation
// stopped and its swap chain's context destroyed (the backend then releases the swap chain's last reference, as
// FidelityFX asks), DLSS's generation off with its memory given back and Reflex off
void Upscaler::SwapChainGoing() {
    LOGR("upscaler: the swap chain is made again, for FRAME GENERATION %s", kFgNames[g_frame_generation % kFgCount]);
    DestroyFsrFg();
    if (fg_swap_ctx_) ffx_.destroy(&fg_swap_ctx_, nullptr);
    fg_swap_ctx_ = nullptr;
    fg_swap_ = nullptr;
    g_fg_swap_made = false;
    Sl& s = g_sl;
    if (s.dlssg && dlssg_set_) {
        sl::ViewportHandle viewport(0);
        sl::DLSSGOptions o{};
        o.mode = sl::DLSSGMode::eOff;
        s.dlssg_set_options(viewport, o);
        if (dlssg_used_) s.free_resources(sl::kFeatureDLSS_G, viewport);
    }
    dlssg_set_ = dlssg_on_ = dlssg_used_ = false;
    reflex_hold_ = 0;
    SetReflex(false);
    fg_on_ = false;
    g_fg_running = false;
    fg_failures_ = 0;
}

// DLSS: this frame's constants (unless DLSS set them), its depth, motion, picture without the HUD and the part of the
// back buffer the frame is in tagged, the mode set when it changes; Streamline's swap chain generates as it presents
bool Upscaler::SwapDlss(gpu::Context& c, ID3D12Resource* hudless, const uint32_t rect[4], bool on) {
    Sl& s = g_sl;
    sl::ViewportHandle viewport(0);
    sl::FrameToken* token = FrameToken();
    if (!token) on = false;
    sl::Result r = sl::Result::eOk;
    // the constants every frame, as Streamline wants them while a feature is loaded: a frame without a scene's start
    // its history again
    if (token && !constants_set_) {
        sl::Constants k{};
        SlConstants(k, std::max(fg_shown_.rw, 1u), std::max(fg_shown_.rh, 1u), true);
        k.jitterOffset = sl::float2(fg_shown_.jitter[0], fg_shown_.jitter[1]);
        k.reset = fg_shown_.reset ? sl::Boolean::eTrue : sl::Boolean::eFalse;
        r = s.set_constants(k, *token, viewport);
        if (r == sl::Result::eOk) {
            constants_set_ = true;
        } else {
            UPSCALER_LOG_FIRST(8, "upscaler: DLSS frame generation did not take its constants (%d)", int(r));
            on = false;
        }
    }
    if (on) {
        constexpr uint32_t kRead = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        constexpr uint32_t kHudLess = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | kRead;
        sl::Resource depth(sl::ResourceType::eTex2d, depth_.res.Get(), kRead);
        sl::Resource motion(sl::ResourceType::eTex2d, motion_.res.Get(), kRead);
        sl::Resource scene(sl::ResourceType::eTex2d, hudless, kHudLess);
        sl::Extent in_extent{0, 0, fg_shown_.rw, fg_shown_.rh}, frame{rect[1], rect[0], rect[2], rect[3]};
        // the back buffer only for where the frame lies in it (its letterbox kept as it is)
        sl::ResourceTag tags[] = {
            sl::ResourceTag(&depth, sl::kBufferTypeDepth, sl::eValidUntilPresent, &in_extent),
            sl::ResourceTag(&motion, sl::kBufferTypeMotionVectors, sl::eValidUntilPresent, &in_extent),
            sl::ResourceTag(&scene, sl::kBufferTypeHUDLessColor, sl::eValidUntilPresent),
            sl::ResourceTag(nullptr, sl::kBufferTypeBackbuffer, sl::eValidUntilPresent, &frame),
        };
        r = s.tag(*token, viewport, tags, uint32_t(std::size(tags)), reinterpret_cast<sl::CommandBuffer*>(c.List()));
        if (r != sl::Result::eOk) {
            UPSCALER_LOG_FIRST(8, "upscaler: DLSS frame generation did not take its images (%d)", int(r));
            on = false;
        }
    }
    if (!dlssg_set_ || on != dlssg_on_) {
        sl::DLSSGOptions o{};
        o.mode = on ? sl::DLSSGMode::eOn : sl::DLSSGMode::eOff;
        o.numFramesToGenerate = 1;
        // kept through a menu or a load, so it comes back without a stutter
        o.flags = sl::DLSSGFlags::eRetainResourcesWhenOff;
        r = s.dlssg_set_options(viewport, o);
        if (r != sl::Result::eOk) {
            UPSCALER_LOG_FIRST(8, "upscaler: DLSS frame generation did not take its mode (%d)", int(r));
            if (++fg_failures_ >= 30) {
                LOGE("upscaler: DLSS frame generation keeps failing, FRAME GENERATION is off until it is picked again");
                g_fg_failed = true;
            }
            return false;
        }
        dlssg_set_ = true;
        dlssg_on_ = on;
    }
    // turned off in the menu, its memory is kept (eRetainResourcesWhenOff), so it comes back without a stall; freeing
    // it while its pacing thread still held frames stalled the game. It is given back when the swap chain is made
    // again (SwapChainGoing), with the GPU idle.
    if (on) dlssg_used_ = true;
    // now and then, why it is not generating when it should be
    if (on && s.dlssg_get_state && dlssg_checked_++ % 600 == 60) {
        sl::DLSSGState st{};
        if (s.dlssg_get_state(viewport, st, nullptr) == sl::Result::eOk && st.status != sl::DLSSGStatus::eOk)
            UPSCALER_LOG_FIRST(8, "upscaler: DLSS frame generation reports a problem (status %u)", unsigned(st.status));
    }
    return on;
}

// Reflex's marker for this frame's token
void Upscaler::Marker(sl::PCLMarker m) {
    if (sl::FrameToken* token = FrameToken()) g_sl.pcl_marker(m, *token);
}

// around the swap chain's present: Reflex's markers, then, after it, the next frame begins with Reflex's sleep and
// a new token
void Upscaler::Presenting(bool after) {
    if (!after) {
        if (g_reflex_on) {
            Marker(sl::PCLMarker::eRenderSubmitEnd);
            Marker(sl::PCLMarker::ePresentStart);
        }
        return;
    }
    if (g_reflex_on) Marker(sl::PCLMarker::ePresentEnd);
    token_ = nullptr;
    constants_set_ = false;
    if (!g_reflex_on) return;
    if (sl::FrameToken* token = FrameToken()) {
        g_sl.reflex_sleep(*token);
        g_sl.pcl_marker(sl::PCLMarker::eSimulationStart, *token);
    }
}

}  // namespace

// ---- the first start's downloads (setup.cpp's window): each pack its fetches, as the menus would start them ----

bool PackNeeded(Pack p) {
    switch (p) {
        case Pack::kDlss: return !SlPresent() || !SlFgPresent(SlDir());
        case Pack::kDlss5: return !Dlss5Present();
        case Pack::kFsr: return !DllsPresent() || !FgDllPresent();
    }
    return false;
}

void PackStart(Pack p) {
    switch (p) {
        case Pack::kDlss: FetchDlss(); break;
        case Pack::kDlss5: FetchDlss5(); break;
        case Pack::kFsr:
            if (!DllsPresent()) FetchDlls();
            if (!FgDllPresent()) FetchFgDll();
            break;
    }
}

uint32_t PackMegabytes(Pack p) {
    switch (p) {
        case Pack::kDlss: return 35;  // Streamline's release's parts, packed
        case Pack::kDlss5: {
            uint64_t total = 0;
            for (const WebFile& f : kDlss5Files) total += f.bytes;
            return uint32_t((total + (1 << 19)) >> 20);
        }
        case Pack::kFsr: {
            uint64_t total = kFgDll.bytes;
            for (const Dll& d : kDlls) total += d.bytes;
            return uint32_t((total + (1 << 19)) >> 20);
        }
    }
    return 0;
}

PackStatus PackProgress(Pack p) {
    // a fetch's state and its share done, as one: running while either runs, failed when either failed
    auto one = [](int state, int permille) {
        PackStatus r;
        r.running = state == kFetchRunning;
        r.failed = state == kFetchFailed;
        r.done = state == kFetchDone;
        r.share = r.done ? 1.0f : float(permille) / 1000.0f;
        return r;
    };
    switch (p) {
        case Pack::kDlss: return one(g_dlss_fetch, g_dlss_permille);
        case Pack::kDlss5: return one(g_dlss5_fetch, g_dlss5_permille);
        case Pack::kFsr: {
            // the two fetches weighted by their bytes; one not needed counts as done
            uint64_t dlls = 0;
            for (const Dll& d : kDlls) dlls += d.bytes;
            PackStatus a = g_fetch == kFetchIdle && DllsPresent() ? PackStatus{false, true, false, 1.0f}
                                                                   : one(g_fetch, g_fetch_permille);
            PackStatus b = g_fg_fetch == kFetchIdle && FgDllPresent() ? PackStatus{false, true, false, 1.0f}
                                                                       : one(g_fg_fetch, g_fg_permille);
            PackStatus r;
            r.running = a.running || b.running;
            r.failed = a.failed || b.failed;
            r.done = a.done && b.done;
            r.share = float((a.share * double(dlls) + b.share * double(kFgDll.bytes)) / double(dlls + kFgDll.bytes));
            return r;
        }
    }
    return {};
}

uint32_t UpscalerModes() { return kModeCount; }
const char* UpscalerName(uint32_t mode) { return kModes[mode % kModeCount].name; }

// the menus' font has no percent sign
std::string UpscalerState() {
    Tech tech = kModes[g_upscaler % kModeCount].tech;
    if (tech == kFsr) {
        if (g_broken) return "FSR DID NOT START";
        switch (g_fetch.load()) {
            case kFetchRunning: return "GETTING FSR, " + std::to_string(g_fetch_permille.load() / 10) + " PERCENT";
            case kFetchFailed: return "FSR DOWNLOAD FAILED";
            default: return {};
        }
    }
    if (tech == kDlss) {
        if (g_sl.running) {
            if (!g_sl.dlss) return "DLSS NOT ON THIS GPU";
            return g_dlss_broken ? "DLSS DID NOT START" : std::string();
        }
        if (g_sl_failed) return "DLSS DID NOT START";
        uint32_t vendor = g_vendor;
        if (vendor && vendor != kNvidia) return "DLSS NEEDS AN NVIDIA GPU";
        switch (g_dlss_fetch.load()) {
            case kFetchRunning: return "GETTING DLSS, " + std::to_string(g_dlss_permille.load() / 10) + " PERCENT";
            case kFetchFailed: return "DLSS DOWNLOAD FAILED";
            case kFetchDone: return "DLSS AFTER A RESTART";
            default: return {};
        }
    }
    return {};
}

uint32_t UpscalerTech() {
    uint32_t mode = g_upscaler % kModeCount;
    return mode ? 1 + (mode - 1) / kQualityCount : 0;
}
const char* UpscalerTechName() { return kTechNames[UpscalerTech()]; }

uint32_t UpscalerQuality() {
    uint32_t mode = g_upscaler % kModeCount;
    return mode ? (mode - 1) % kQualityCount : g_upscaler_quality % kQualityCount;
}
const char* UpscalerQualityName() {
    uint32_t q = UpscalerQuality();
    if (q) return kQualityNames[q];
    switch (UpscalerTech()) {  // each one's own name for full resolution
        case 1: return "NATIVE AA";
        case 2: return "DLAA";
        default: return kQualityNames[0];
    }
}

void StepUpscalerTech(int dir) {
    uint32_t q = UpscalerQuality(), tech = (UpscalerTech() + (dir < 0 ? kTechCount - 1 : 1)) % kTechCount;
    g_upscaler_quality = q;
    g_upscaler = tech ? 1 + (tech - 1) * kQualityCount + q : 0;
}

void StepUpscalerQuality(int dir) {
    uint32_t q = (UpscalerQuality() + (dir < 0 ? kQualityCount - 1 : 1)) % kQualityCount, tech = UpscalerTech();
    g_upscaler_quality = q;
    if (tech) g_upscaler = 1 + (tech - 1) * kQualityCount + q;
}

uint32_t NeuralModes() { return kNeuralCount; }
uint32_t NeuralPassModes() { return kNeuralPassCount; }
const char* NeuralName(uint32_t mode) { return kNeural[mode % kNeuralCount].name; }

std::string NeuralState() {
    if (!(g_neural % kNeuralCount)) return {};
    if (!(g_upscaler % kModeCount)) return "NEEDS AN UPSCALER";
    if (g_nr_broken) return "DID NOT START";
    // files NVIDIA did not sign: the strength, and a reminder
    std::string unsigned_ = std::string(kNeural[g_neural % kNeuralCount].name) + ", UNSIGNED";
    if (g_sl.nr) return g_sl.nr_unsigned ? unsigned_ : std::string();
    if (NgxReady()) return g_nr_direct_unsigned ? unsigned_ : std::string();
    if (g_sl.nr_ngx_tried) return "DID NOT START";
#if !defined(LINKS_NGX)
    if (g_sl.running && g_sl.nr_loaded) return "NOT ON THIS GPU";
#endif
    uint32_t vendor = g_vendor;
    if (vendor && vendor != kNvidia) return "NEEDS AN NVIDIA GPU";
    // the row is at most kRowChars (40) long with its label: "NEURAL RENDERING: " leaves 22
    switch (g_dlss5_fetch.load()) {
        case kFetchRunning: return "GETTING " + std::to_string(g_dlss5_permille.load() / 10) + " PERCENT";
        case kFetchFailed: return "DOWNLOAD FAILED";
        default: break;
    }
    // the files' signatures are checked at most every two seconds, the menu asks every frame
    static uint64_t checked = 0;
    static bool present = false;
    uint64_t now = GetTickCount64();
    if (!checked || now - checked > 2000) {
        present = !NeuralDir().empty();
        checked = now;
    }
    if (!present) return "NEEDS DLSS 5 FILES";
#if defined(LINKS_NGX)
    return {};  // the strength's own name: the render thread starts it within two seconds (Settings)
#else
    return "AFTER A RESTART";
#endif
}

uint32_t FrameGenerationModes() { return kFgCount; }
const char* FrameGenerationName(uint32_t mode) { return kFgNames[mode % kFgCount]; }

// the row is at most kRowChars (40) long with its label: "FRAME GENERATION: " leaves 22
std::string FrameGenerationState() {
    uint32_t want = g_frame_generation % kFgCount;
    if (want == kFgOff) return {};
    if (!(g_upscaler % kModeCount)) return "NEEDS AN UPSCALER";
    auto getting = [](std::atomic<int>& fetch, std::atomic<int>& permille) -> std::string {
        switch (fetch.load()) {
            case kFetchRunning: return "GETTING " + std::to_string(permille.load() / 10) + " PERCENT";
            case kFetchFailed: return "DOWNLOAD FAILED";
            default: return {};
        }
    };
    if (want == kFgFsr) {
        std::string state = getting(g_fg_fetch, g_fg_permille);
        if (state.empty()) state = getting(g_fetch, g_fetch_permille);
        if (!state.empty()) return state;
        // the pick's own name while its swap chain is made (at the next present): the menu keeps the text it shows
        return g_fg_failed ? "DID NOT START" : std::string();
    }
    uint32_t vendor = g_vendor;
    if (vendor && vendor != kNvidia) return "NEEDS AN NVIDIA GPU";
    std::string state = getting(g_dlss_fetch, g_dlss_permille);
    if (!state.empty()) return state;
    if (g_sl_failed) return "DID NOT START";
    // its files came after the start: Streamline loads its plugins only as it starts
    if (!g_sl.running || (!g_sl.dlssg_loaded && !g_sl.dlssg_dlss5)) return "AFTER A RESTART";
    if (g_sl.dlssg_dlss5) return "OFF WITH DLSS 5";
    if (!g_sl.dlssg)
        return g_sl.dlssg_support == int(sl::Result::eErrorOSDisabledHWS) ? "NEEDS GPU SCHEDULING" : "NOT ON THIS GPU";
    return g_fg_failed ? "DID NOT START" : std::string();
}

bool FrameGenerationRunning() { return g_fg_running.load(std::memory_order_relaxed); }

uint32_t AmbientOcclusionModes() { return kOcclusionCount; }
const char* AmbientOcclusionName(uint32_t mode) { return kOcclusion[mode % kOcclusionCount].name; }
uint32_t ReflectionModes() { return kReflectionCount; }
const char* ReflectionName(uint32_t mode) { return kReflectionNames[mode % kReflectionCount]; }

std::string LightingState(uint32_t mode) {
    if (!mode) return {};
    if (!(g_upscaler % kModeCount)) return "NEEDS AN UPSCALER";
    return {};
}

std::string AmbientOcclusionState(uint32_t mode) {
    if (g_rt_occlusion % kRtOcclusionCount) return "USING RAY TRACED";
    return LightingState(mode % kOcclusionCount);
}

uint32_t RtOcclusionModes() { return kRtOcclusionCount; }
const char* RtOcclusionName(uint32_t mode) { return kRtOcclusion[mode % kRtOcclusionCount].name; }
uint32_t RtShadowModes() { return kRtShadowCount; }
float RayCullMargin() { return g_ray_cull_margin.load(std::memory_order_relaxed); }
bool RaySun(float towards[3]) {
    if (!g_ray_sun_on.load(std::memory_order_acquire)) return false;
    for (int i = 0; i < 3; i++) towards[i] = g_ray_sun[i].load(std::memory_order_relaxed);
    return towards[2] > 0.0f;
}
const char* RtShadowName(uint32_t mode) { return kRtShadow[mode % kRtShadowCount].name; }

std::string RayTracingState(uint32_t mode) {
    std::string state = LightingState(mode);
    if (!state.empty() || !mode) return state;
    return rt::Unavailable(g_rt_device);
}

void InstallUpscaler() { gpu::SetExtension(std::make_unique<Upscaler>()); }

}  // namespace links
