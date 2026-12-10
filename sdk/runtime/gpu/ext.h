#pragma once
// A game's additions to the D3D12 renderer: hooks at fixed points of the console path, none of which run without one
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <cstdint>
#include <memory>
#include <vector>

#include "gpu/shaders.h"
#include "gpu/state.h"
#include "gpu/texture.h"

namespace gpu {

// Extension::Motion's target: per pixel, where its surface was last frame minus where it is, in uv (x and y), the mark
// of the draw that laid the surface down (z: DrawConstants::ext.w as Extension::Constants set it, 0 unless the
// extension marks its draws; a negative ext.w writes 0.5 - ext.w times the pixel's alpha, 0 where the pixel's alpha
// is 0), and a marked surface's own depth (w: its depth buffer value, 0 unmarked or marked negative). A blended draw
// that writes no depth only raises z and w, never lowers them, so a see-through surface's mark and depth (the water's,
// over the bed the depth buffer holds) stay over what is under it.
constexpr DXGI_FORMAT kMotionFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;

// A vertex of a draw's triangles streamed out for the extension (Extension::Stream), as the draw's vertex shader
// hands it on with motion: where it lands in console pixels times w, and w (the motion target's current position,
// VOut::mcur, TEXCOORD6), then one stage's texture coordinates (tc0.xy to tc3.xy, as Extension::Stream picks). A
// strip comes out as its triangles, three vertices each.
struct StreamVertex {
    float x, y, w;
    float u, v;
};

// a console surface the renderer draws into
struct Target {
    Microsoft::WRL::ComPtr<ID3D12Resource> res;
    bool depth = false;
    bool shadow = false;  // a shadow map: depth drawn without a colour target, at its own size (Settings::shadow_quality)
    uint32_t gw = 0, gh = 0, w = 0, h = 0;
    uint32_t view = 0;
    D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
    uint32_t data = 0, bytes = 0;
    uint64_t epoch = 0, sig = 0;  // last lock seen, guest memory as last matched
    bool drawn = false;           // the GPU wrote it since the last readback
    std::vector<uint8_t> read;    // what Sync left in guest memory
    Microsoft::WRL::ComPtr<ID3D12Resource> fb;  // copy read by draws that sample the target they render to
    D3D12_RESOURCE_STATES fb_state = D3D12_RESOURCE_STATE_COPY_DEST;
    DXGI_FORMAT fmt = DXGI_FORMAT_B8G8R8A8_UNORM;
    float range = 1;         // colour held divided by it until the extension resolves the target
    uint8_t stencil_bits = 0;  // a depth target's stencil bits that may be set: written by a draw or a clear since made
    uint64_t tag = ~0ull;    // the extension's
};

// what the renderer lends an extension, on the render thread
class Context {
public:
    virtual ID3D12Device* Device() = 0;
    virtual ID3D12GraphicsCommandList* List() = 0;
    virtual void Transition(ID3D12Resource* r, D3D12_RESOURCE_STATES& cur, D3D12_RESOURCE_STATES want) = 0;
    virtual void Release(Microsoft::WRL::ComPtr<ID3D12Resource> r) = 0;  // once the GPU is past this frame
    virtual D3D12_CPU_DESCRIPTOR_HANDLE View(const Target& t) = 0;       // a colour target's RTV
    virtual void Unbind() = 0;                                           // the next draw binds its targets again
    virtual ID3D12Resource* Feedback(Target& t) = 0;                     // a copy of t to read while drawing to it
    // src over the bound viewport; taps per axis, colour times mul
    virtual void Blit(ID3D12Resource* src, DXGI_FORMAT fmt, const float uvrect[4], bool gamma, bool alpha, uint32_t taps, float mul,
                      DXGI_FORMAT rtv) = 0;
    // a full screen pass: hlsl holds vs and entry, src is t0 to t2, p is b1, blend >= 0 blends by that factor; false
    // when its pipeline could not be made, and nothing was drawn
    virtual bool Pass(const char* hlsl, const char* entry, DXGI_FORMAT rtv, D3D12_CPU_DESCRIPTOR_HANDLE rh, uint32_t w, uint32_t h,
                      ID3D12Resource* const src[3], const DXGI_FORMAT fmt[3], const float p[8], float blend) = 0;
    virtual void Capture(Target& t, const char* tag, float mul) = 0;  // F3: saves t as NNNN_tag_data
    virtual float Scale() const = 0;                                  // render scale
    virtual void GuestSize(uint32_t& w, uint32_t& h) const = 0;       // the title's back buffer
    virtual uint64_t Presents() const = 0;
    // perf diagnostic: a GPU timestamp on List(), a section named name starting there and running to the next mark;
    // LogPerf shows each section's GPU time a frame (name: a string literal). Nothing without the perf log.
    virtual void GpuMark(const char* /*name*/) {}
    // the renderer's descriptor heaps and root signature set again on List(), after commands recorded there by other
    // code (an upscaler's dispatch); the next draw binds everything again
    virtual void Restore() = 0;
    // src's depth over all of dst at dst's size, each pixel the farthest of the four of src's nearest it, so a
    // surface drawn over the copy at dst's size (a line on the ground) stays in front of what src had there; and
    // src's stencil, nearest, for the title's stencil tests after it
    virtual void CopyDepth(Target& src, Target& dst) = 0;
    // the shader visible CBV/SRV/UAV heap, bound on List() (all the renderer's views: draws' stage textures too), and
    // n slots of it for this frame
    virtual ID3D12DescriptorHeap* Views() = 0;
    virtual uint32_t AllocViews(uint32_t n) = 0;
    virtual D3D12_CPU_DESCRIPTOR_HANDLE ViewCpu(uint32_t slot) = 0;
    virtual D3D12_GPU_DESCRIPTOR_HANDLE ViewGpu(uint32_t slot) = 0;
};

class Extension {
public:
    virtual ~Extension() = default;
    virtual const ShaderHooks* Shaders() const { return nullptr; }
    // the device is made, on the adapter (null: the default one), before the swap chain: the extension may put a
    // factory of its own in place of the DXGI factory the swap chain is made from (an SDK's proxy that sees its
    // presents)
    virtual void Device(ID3D12Device* /*dev*/, IDXGIAdapter1* /*adapter*/,
                        Microsoft::WRL::ComPtr<IDXGIFactory4>& /*factory*/) {}
    // settings at init and each present; true remakes the targets Remakes picks
    virtual bool Settings() { return false; }
    // a remake Settings asked for (the render scale and shadows as they were): whether the target of this key is made
    // again; the others keep their size and what was drawn in them
    virtual bool Remakes(uint64_t /*key*/, const Target&) { return true; }
    // after Init, and after the targets were dropped for a remake
    virtual void Reset(Context&) {}
    // a surface looked up as a target: false leaves it unbound, key picks another copy of it
    virtual bool TargetKey(const Surface&, bool /*depth*/, uint64_t& /*key*/) { return true; }
    // a new target: scale from the render scale, fmt of a colour target
    virtual void MakeTarget(const Surface&, bool /*depth*/, uint32_t /*gw*/, uint32_t /*gh*/, float& /*scale*/, DXGI_FORMAT& /*fmt*/) {}
    virtual void BeginDraw(const State&) {}
    // true leaves out the draw BeginDraw just saw (the extension draws what it stood for its own way)
    virtual bool Skips() { return false; }
    // a clear (D3DCLEAR flags), before its targets are looked up; EndDraw follows it
    virtual void BeginClear(const State&, uint32_t /*flags*/) {}
    virtual void EndDraw() {}
    // targets bound for a draw; true binds them again. Return true after recording anything on the list here (a pass,
    // a copy, a dispatch): the renderer then sets all of the draw's state again. Other hooks called during a draw
    // record nothing but barriers and buffer copies (StreamTarget), or end with Context::Restore.
    virtual bool Bound(Context&, const State&, Target* /*rt*/, Target* /*ds*/, bool /*pretransformed*/) { return false; }
    // stage samples surface data: key picks the copy, k its texels per render scale texel, box allows the spread taps
    virtual void Sample(uint32_t /*data*/, bool /*depth*/, int /*stage*/, uint64_t& /*key*/, float& /*k*/, bool& /*box*/) {}
    // bound: the target, or a texture with the flags Decoded gave it
    virtual void Sampled(const TextureDesc&, const Target*, uint8_t /*flags*/, TexInfo&) {}
    // a texture level decoded for upload
    virtual void Decoded(const TextureDesc&, const FormatInfo&, uint32_t /*face*/, uint32_t /*level*/, const std::vector<uint8_t>& /*px*/,
                         uint32_t /*pitch*/, uint8_t& /*flags*/) {}
    // a draw with motion (Motion) of triangles: true streams them out (StreamVertex each, triangles * 3 of them), to
    // the buffer StreamTarget then gives, with coords the stage whose texture coordinates go with them (0 to 3)
    virtual bool Stream(const State&, uint32_t /*triangles*/, uint32_t& /*coords*/) { return false; }
    // where a draw Stream took goes: views is its stage textures' four slots of Context::Views (stage 0 first); out
    // gets the buffer (its BufferFilledSizeLocation 0 when the draw begins, the buffer and the count in
    // D3D12_RESOURCE_STATE_STREAM_OUT)
    virtual void StreamTarget(Context&, uint32_t /*views*/, D3D12_STREAM_OUTPUT_BUFFER_VIEW& /*out*/) {}
    // true lights every lookup into the title's shadow maps (their comparison always passes): the extension shadows
    // the scene itself
    virtual bool ShadowMapsLit() { return false; }
    // true reads the title's texture as white, every channel 1 (its view's component mapping): a texture the title
    // shades with that the extension's own lighting takes the place of
    virtual bool Blank(const TextureDesc&) { return false; }
    // a draw's constants: the vertex registers as uploaded, DrawConstants::ext; src_blend 1 without blending. vsc is
    // null when EditsVertexConstants is false and the draw's registers are the last draw's (their upload reused)
    virtual void Constants(float (*/*vsc*/)[4], float* /*ext*/, const Target* /*rt*/, uint32_t /*src_blend*/) {}
    // whether Constants changes the vertex registers: while it does, every draw uploads its own copy of them
    virtual bool EditsVertexConstants() const { return true; }
    // a target with range other than 1 is read, copied or presented
    virtual void Resolve(Context&, Target&) {}
    // draws into rt: true has them write their motion to rtv as well (kMotionFormat, the vertex constants each had
    // last frame give where it was) and moves their positions by jitter[0] and [1], in clip units; jitter[2] and [3]
    // move a polygon stipple's pattern, in whole pixels (a dither that changes each frame averages out over time);
    // mip_bias is added to their textures' LOD bias (an upscaler's smaller scene keeps the detail of the bigger one),
    // cutout_bias in its place for an alpha tested draw's (sharper cut-outs shimmer as the jitter moves them)
    virtual bool Motion(const Target* /*rt*/, float* /*jitter*/, float& /*mip_bias*/, float& /*cutout_bias*/,
                        D3D12_CPU_DESCRIPTOR_HANDLE& /*rtv*/) {
        return false;
    }
    // the frame is anti-aliased already: the post AA (Settings::anti_aliasing) is skipped
    virtual bool Antialiased() const { return false; }
    // the front buffer's target, before it is shown; null when there is none
    virtual void Present(Context&, Target* /*front*/) {}

    // Frame generation: an SDK that shows frames of its own between the title's, from its own swap chain.
    // The swap chain, made by the extension in place of the usual one (desc as the backend would make it, the queue
    // its frames are drawn on); false makes the usual one. After Device, from the factory Device left, and again each
    // time SwapChainStale asks for a new one.
    virtual bool SwapChain(IDXGIFactory4* /*factory*/, ID3D12CommandQueue* /*queue*/, HWND /*hwnd*/,
                           DXGI_SWAP_CHAIN_DESC1& /*desc*/, Microsoft::WRL::ComPtr<IDXGISwapChain1>& /*out*/) {
        return false;
    }
    // the swap chain should be made again (frame generation picked that needs the other kind): asked at the start of
    // each Present, before the frame is drawn into a back buffer
    virtual bool SwapChainStale() { return false; }
    // just before the backend lets go of the swap chain to make it again, the GPU idle and the back buffers released:
    // the extension lets go of its own hold (its generation stopped, its contexts destroyed). The backend then
    // releases the last reference and calls SwapChain.
    virtual void SwapChainGoing() {}
    // the frame without its HUD: an image of the front buffer target's size, in D3D12_RESOURCE_STATE_PIXEL_SHADER_
    // RESOURCE, which the backend draws to the back buffer's size as it draws the frame (fmt its format); null when
    // there is none this frame (or none is wanted). After Present.
    virtual ID3D12Resource* HudLess(DXGI_FORMAT& /*fmt*/) { return nullptr; }
    // the frame is drawn into back buffer bb (in D3D12_RESOURCE_STATE_PRESENT), the list still open: hudless is
    // HudLess's picture at the back buffer's size (in D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE |
    // NON_PIXEL_SHADER_RESOURCE, null without one), rect where the frame lies in the back buffer (x, y, w, h)
    virtual void Swap(Context&, ID3D12Resource* /*bb*/, ID3D12Resource* /*hudless*/, const uint32_t /*rect*/[4]) {}
    // around the swap chain's present: just before it (after false), then just after
    virtual void Presenting(bool /*after*/) {}
};

inline std::unique_ptr<Extension> g_extension;

// before the backend is made
inline void SetExtension(std::unique_ptr<Extension> e) {
    g_extension = std::move(e);
    g_shader_hooks = g_extension ? g_extension->Shaders() : nullptr;
}

}  // namespace gpu
