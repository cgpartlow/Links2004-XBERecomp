#pragma once
// Ray tracing over the frame's own scene (raytrace.cpp): the draws' triangles streamed out as they are drawn
// (gpu/ext.h Extension::Stream), built into an acceleration structure at the end of the scene, and traced against by
// the lighting effects (common/upscaler.cpp: AMBIENT OCCLUSION's RAY TRACED). DXR 1.1 (inline ray queries); the
// shaders are compiled at build time (CMakeLists.txt, LINKS_RT), so a build without DXC has none of it.
#include <cstdint>

#include "gpu/ext.h"

namespace links::rt {

// why ray tracing cannot run: empty when it can (the GPU has DXR 1.1 and the build its shaders)
const char* Unavailable(ID3D12Device* dev);

// a scene draw's alpha test, for the rays: none, or kept where the alpha of stage's texture (read through the
// coordinates streamed with the draw, Extension::Stream's coords) is at least ref (0 to 1)
struct AlphaTest {
    bool on = false;
    uint32_t stage = 0;
    float ref = 0;
};

// the passes of raytrace.hlsl, by its entry points
enum class Pass { Occlusion, OcclusionResolve, Sun, SunResolve, Count };

// a pass's constants (raytrace.hlsl's P): the camera (1 / P11, 1 / P22, a, b: view depth b / (a - d)); ambient
// occlusion's reach, strength, rays per pixel and furthest view depth; towards the sun in view space and its cone (the
// tangent of its half angle); the full and low resolution sizes; full pixels to a low resolution one; the sun's rays a
// pixel, its resolve's footprint (4 or 2 ray pixels across), the mip level its rays read a leaf's alpha at and the share
// of the alpha test's reference a texel needs there
struct Params {
    float cam[4] = {};
    float occ[4] = {};
    float sun[4] = {};
    uint32_t size[4] = {};
    // x full pixels to a ray pixel across; y, z the jitter in full pixels (float bits); w the sun's flags
    // (raytrace.hlsl)
    uint32_t scale[4] = {1, 0, 0, 0};
    float sunq[4] = {1, 4, 0, 1};
};

// a pass's images: depth (R32_FLOAT, the depth buffer's reversed d) and motion (the motion target: the water's mark
// and depth) at full resolution, readable by compute; raw (R32_FLOAT) the rays a resolve reads; raw_out (R32_FLOAT,
// unordered access) the rays a ray pass writes; effect (R32G32B32A32_FLOAT, unordered access) what the resolves write:
// the light the occlusion leaves, the water's depth, the sun's shadow
struct Images {
    ID3D12Resource* depth = nullptr;
    ID3D12Resource* motion = nullptr;
    ID3D12Resource* raw = nullptr;
    ID3D12Resource* raw_out = nullptr;
    ID3D12Resource* effect = nullptr;
};

// whether the GPU can read and write the effect image in one pass (a typed load of R32G32B32A32_FLOAT, which the sun's
// resolve needs)
bool EffectLoads(ID3D12Device* dev);

// the frame's triangles and the structure built over them
class Scene {
public:
    // a draw Stream was asked about: true takes it (room for its triangles this frame), alpha as it draws; own_shadow
    // when the game draws it into its shadow map too (the sun's rays pass it)
    // tag: for Check's log
    bool Take(uint64_t frame, uint32_t triangles, const AlphaTest& alpha, bool own_shadow, uint32_t tag = 0);
    // a check, while on: each draw's streamed vertices counted on the GPU (its stream's filled size) and read back a
    // few frames later; a draw that streamed fewer than it was given room for is logged with its tag (the first 32).
    // Its room's last vertices are then whatever an earlier frame left there.
    void Check(bool on) { check_ = on; }
    // where the draw just taken goes (gpu::Extension::StreamTarget)
    void Target(gpu::Context& c, uint32_t views, D3D12_STREAM_OUTPUT_BUFFER_VIEW& out);
    // the structure over this frame's draws, with to_view taking a streamed vertex (x, y, w) to view space (3 rows of
    // 4, row major); false without draws or when it could not be built
    bool Build(gpu::Context& c, const float to_view[12]);
    // one pass over w x h pixels (after Build); the list's state is restored after, and the pass's output has had
    // its unordered access barrier
    bool Run(gpu::Context& c, Pass pass, const Params& p, const Images& im, uint32_t w, uint32_t h);
    uint32_t Draws() const { return uint32_t(draws_.size()); }
    uint32_t Triangles() const { return vertices_ / 3; }
    // the next frame's draws that would not fit this one's buffers (they grow for the next frame)
    uint32_t Dropped() const { return dropped_; }

private:
    struct Draw {
        uint32_t first = 0, triangles = 0;
        AlphaTest alpha;
        bool own_shadow = false;
        uint32_t views = 0;
        bool streamed = false;  // Target gave it its stretch (a draw whose pipeline failed never gets there)
        uint32_t tag = 0;       // Take's (the upscaler's: the draw's vertex shader)
        uint32_t counter = 0;   // its filled-size counter in counts_
    };
    struct Expect {
        uint32_t counter, vertices, tag;
    };
    bool Ensure(gpu::Context& c);
    bool EnsureBuffer(gpu::Context& c, Microsoft::WRL::ComPtr<ID3D12Resource>& b, uint64_t& have, uint64_t want,
                      D3D12_RESOURCE_STATES state, bool uav, const char* what);

    uint64_t frame_ = ~0ull;
    std::vector<Draw> draws_;
    uint32_t vertices_ = 0, dropped_ = 0, want_vertices_ = 0;
    bool began_ = false;  // this frame's counters zeroed and buffers in stream out

    Microsoft::WRL::ComPtr<ID3D12Device5> dev_;
    bool failed_ = false;
    Microsoft::WRL::ComPtr<ID3D12Resource> verts_, counts_, zeros_;
    uint64_t verts_bytes_ = 0, counts_bytes_ = 0;
    D3D12_RESOURCE_STATES verts_state_ = D3D12_RESOURCE_STATE_STREAM_OUT;
    D3D12_RESOURCE_STATES counts_state_ = D3D12_RESOURCE_STATE_STREAM_OUT;
    Microsoft::WRL::ComPtr<ID3D12Resource> blas_, tlas_, scratch_;
    uint64_t blas_bytes_ = 0, tlas_bytes_ = 0, scratch_bytes_ = 0;
    // Build's: the geometry descriptions (kept, not made again each frame), and the list it last asked for its
    // raytracing interface with that interface
    std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> geoms_;
    ID3D12GraphicsCommandList* list_ = nullptr;
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList4> list4_;
    // per frame in flight: the draws' records and the instance, written by the CPU
    static constexpr int kRing = 4;
    Microsoft::WRL::ComPtr<ID3D12Resource> upload_[kRing];
    uint8_t* upload_map_[kRing] = {};
    uint64_t upload_bytes_[kRing] = {};
    D3D12_GPU_VIRTUAL_ADDRESS records_ = 0;
    bool built_ = false;
    // Check's: each ring slot's counters read back, and what they should hold
    bool check_ = false;
    Microsoft::WRL::ComPtr<ID3D12Resource> readback_[kRing];
    const uint64_t* readback_map_[kRing] = {};
    std::vector<Expect> expect_[kRing];
    uint32_t short_logged_ = 0;
    uint64_t checked_draws_ = 0, short_draws_ = 0;
    // Check's measure of the scene: every few seconds this frame's streamed vertices are copied out, and kRing frames
    // later (the GPU past it) measured in view space: each draw's box, its triangles' boxes, what is not finite
    void Measure();
    Microsoft::WRL::ComPtr<ID3D12Resource> snap_;
    const uint8_t* snap_map_ = nullptr;
    uint64_t snap_bytes_ = 0, snap_frame_ = 0, snap_time_ = 0;
    bool snap_pending_ = false;
    std::vector<Draw> snap_draws_;
    float snap_to_view_[12] = {};
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> passes_[int(Pass::Count)];
    // the clean pass (Build, before the structure): triangles with a vertex that is not a place made inactive
    void Clean(gpu::Context& c, const float to_view[12]);
    Microsoft::WRL::ComPtr<ID3D12RootSignature> clean_root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> clean_pso_;
    bool clean_failed_ = false;
    // and the smooth normals' table it fills (raytrace.hlsl: Locate), emptied first by clear_pso_
    Microsoft::WRL::ComPtr<ID3D12PipelineState> clear_pso_;
    Microsoft::WRL::ComPtr<ID3D12Resource> normals_;
    D3D12_RESOURCE_STATES normals_state_ = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    bool normals_ready_ = false;  // filled this frame
};

}  // namespace links::rt
