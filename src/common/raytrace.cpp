// Ray tracing over the frame's own scene: see raytrace.h.
//
// Each scene draw the upscaler takes (opaque or alpha tested, writing depth) is drawn as usual with its triangles
// streamed out as well (gpu/ext.h StreamVertex), each draw to its own stretch of one buffer, its own filled-size
// counter zeroed at the frame's first. At the end of the scene the draws become one bottom level structure, a geometry
// each (opaque unless alpha tested), built anew every frame (the console's scene is redrawn from scratch each frame,
// its vertices moved by its shaders), and one instance over it whose transform takes the streamed positions (console
// pixels times w, and w) to view space. Buffers that were too small for a frame grow for the next; that frame's rays
// miss what did not fit. Before the build a pass (raytrace.hlsl clean) makes inactive the triangles with a vertex that
// is not a place: one such draw (a sky the console put at infinity, its w clamped to 2^64) made every ray slow.
#include "common/raytrace.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>

#include "core/log.h"

#if defined(LINKS_RT)
// raytrace.hlsl's entry points, compiled at build time
#include "raytrace_ao.h"          // kRtAo
#include "raytrace_aoresolve.h"   // kRtAoresolve
#include "raytrace_sunray.h"      // kRtSunray
#include "raytrace_sunresolve.h"  // kRtSunresolve
#include "raytrace_clean.h"       // kRtClean
#include "raytrace_clearnormals.h"  // kRtClearnormals
#endif

namespace links::rt {

using Microsoft::WRL::ComPtr;

namespace {

constexpr uint32_t kMaxDraws = 8192;
constexpr uint64_t kCountStride = 8;  // a draw's filled-size counter
constexpr uint64_t kMaxVertices = 12u << 20;  // 4M triangles, 240 MB of streamed vertices
// the smooth normals' table (raytrace.hlsl kNormalSlots): 16 bytes a slot, 32 MB, for about 300,000 to 1,000,000
// vertex positions a frame
constexpr uint64_t kNormalSlots = 1u << 21;
constexpr uint64_t kVertexBytes = sizeof(gpu::StreamVertex);

D3D12_RESOURCE_DESC BufferDesc(uint64_t bytes, bool uav) {
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    d.Width = bytes;
    d.Height = 1;
    d.DepthOrArraySize = 1;
    d.MipLevels = 1;
    d.SampleDesc.Count = 1;
    d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    d.Flags = uav ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE;
    return d;
}

D3D12_HEAP_PROPERTIES Heap(D3D12_HEAP_TYPE type) {
    D3D12_HEAP_PROPERTIES p{};
    p.Type = type;
    return p;
}

void UavBarrier(ID3D12GraphicsCommandList* cl, ID3D12Resource* r) {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    b.UAV.pResource = r;
    cl->ResourceBarrier(1, &b);
}

// the record raytrace.hlsl reads for each geometry
struct Record {
    uint32_t first;
    uint32_t tex;
    float ref;
    uint32_t flags;  // 1: the game shadows it itself
};

}  // namespace

const char* Unavailable(ID3D12Device* dev) {
#if !defined(LINKS_RT)
    (void)dev;
    return "NOT IN THIS BUILD";
#else
    static ID3D12Device* checked = nullptr;
    static const char* why = "";
    if (!dev) return "NOT ON THIS GPU";
    if (dev == checked) return why;
    checked = dev;
    why = "NOT ON THIS GPU";
    ComPtr<ID3D12Device5> d5;
    D3D12_FEATURE_DATA_D3D12_OPTIONS5 o5{};
    D3D12_FEATURE_DATA_SHADER_MODEL sm{D3D_SHADER_MODEL_6_5};
    if (FAILED(dev->QueryInterface(IID_PPV_ARGS(&d5)))) {
        LOGR("raytrace: the device has no ID3D12Device5, no ray tracing");
    } else if (FAILED(dev->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &o5, sizeof(o5))) ||
               o5.RaytracingTier < D3D12_RAYTRACING_TIER_1_1) {
        LOGR("raytrace: the GPU's ray tracing tier is %d, inline ray queries need 1.1 (11)", int(o5.RaytracingTier));
    } else if (FAILED(dev->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &sm, sizeof(sm))) ||
               sm.HighestShaderModel < D3D_SHADER_MODEL_6_5) {
        LOGR("raytrace: the driver's highest shader model is 0x%x, ray queries need 6.5", unsigned(sm.HighestShaderModel));
    } else {
        why = "";
        LOGR("raytrace: DXR 1.1 available (ray tracing tier %d)", int(o5.RaytracingTier));
    }
    return why;
#endif
}

static_assert(sizeof(Params) == 96, "raytrace.hlsl's constants: six float4s");

bool EffectLoads(ID3D12Device* dev) {
    // asked once a device, as Unavailable does: the answer cannot change while it lives, and this runs every frame
    static ID3D12Device* checked = nullptr;
    static bool loads = false;
    if (!dev) return false;
    if (dev == checked) return loads;
    checked = dev;
    D3D12_FEATURE_DATA_D3D12_OPTIONS o{};
    loads = SUCCEEDED(dev->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &o, sizeof(o))) &&
            o.TypedUAVLoadAdditionalFormats;
    return loads;
}

bool Scene::Take(uint64_t frame, uint32_t triangles, const AlphaTest& alpha, bool own_shadow, uint32_t tag) {
    if (frame != frame_) {
        frame_ = frame;
        draws_.clear();
        vertices_ = dropped_ = want_vertices_ = 0;
        began_ = built_ = false;
    }
    uint64_t need = uint64_t(triangles) * 3;
    want_vertices_ = uint32_t(std::min<uint64_t>(want_vertices_ + need, kMaxVertices));
    if (failed_ || draws_.size() >= kMaxDraws || vertices_ + need > verts_bytes_ / kVertexBytes) {
        dropped_++;
        return false;
    }
    Draw d;
    d.first = vertices_;
    d.triangles = triangles;
    d.alpha = alpha;
    d.own_shadow = own_shadow;
    d.tag = tag;
    draws_.push_back(d);
    vertices_ += uint32_t(need);
    return true;
}

void Scene::Target(gpu::Context& c, uint32_t views, D3D12_STREAM_OUTPUT_BUFFER_VIEW& out) {
    if (draws_.empty()) return;  // Take refused it: nothing bound, nothing written
    Draw& d = draws_.back();
    d.views = views;
    d.streamed = true;
    d.counter = uint32_t(draws_.size() - 1);
    ID3D12GraphicsCommandList* cl = c.List();
    if (!began_) {
        began_ = true;
        c.Transition(counts_.Get(), counts_state_, D3D12_RESOURCE_STATE_COPY_DEST);
        cl->CopyBufferRegion(counts_.Get(), 0, zeros_.Get(), 0, kMaxDraws * kCountStride);
        c.Transition(counts_.Get(), counts_state_, D3D12_RESOURCE_STATE_STREAM_OUT);
        c.Transition(verts_.Get(), verts_state_, D3D12_RESOURCE_STATE_STREAM_OUT);
    }
    out.BufferLocation = verts_->GetGPUVirtualAddress() + uint64_t(d.first) * kVertexBytes;
    out.SizeInBytes = uint64_t(d.triangles) * 3 * kVertexBytes;
    out.BufferFilledSizeLocation = counts_->GetGPUVirtualAddress() + uint64_t(draws_.size() - 1) * kCountStride;
}

bool Scene::EnsureBuffer(gpu::Context& c, ComPtr<ID3D12Resource>& b, uint64_t& have, uint64_t want,
                         D3D12_RESOURCE_STATES state, bool uav, const char* what) {
    if (b && have >= want) return true;
    if (b) c.Release(b);
    b.Reset();
    have = 0;
    uint64_t bytes = (want + 0xFFFF) & ~uint64_t(0xFFFF);
    D3D12_HEAP_PROPERTIES hp = Heap(D3D12_HEAP_TYPE_DEFAULT);
    D3D12_RESOURCE_DESC d = BufferDesc(bytes, uav);
    if (FAILED(c.Device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, state, nullptr, IID_PPV_ARGS(&b)))) {
        LOGE("raytrace: the %s buffer (%llu bytes) could not be made, ray tracing is off until the next start", what,
             (unsigned long long)bytes);
        failed_ = true;
        return false;
    }
    have = bytes;
    return true;
}

// the buffers the streamed draws need from the next frame on, sized by what this frame asked for
bool Scene::Ensure(gpu::Context& c) {
    if (failed_) return false;
    if (!dev_ && FAILED(c.Device()->QueryInterface(IID_PPV_ARGS(&dev_)))) {
        failed_ = true;
        return false;
    }
    if (!counts_) {
        if (!EnsureBuffer(c, counts_, counts_bytes_, kMaxDraws * kCountStride, D3D12_RESOURCE_STATE_STREAM_OUT, false,
                          "stream counter"))
            return false;
        counts_state_ = D3D12_RESOURCE_STATE_STREAM_OUT;
        D3D12_HEAP_PROPERTIES hp = Heap(D3D12_HEAP_TYPE_UPLOAD);
        D3D12_RESOURCE_DESC d = BufferDesc(kMaxDraws * kCountStride, false);
        void* p = nullptr;
        if (FAILED(dev_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_GENERIC_READ,
                                                 nullptr, IID_PPV_ARGS(&zeros_))) ||
            FAILED(zeros_->Map(0, nullptr, &p))) {
            failed_ = true;
            return false;
        }
        std::memset(p, 0, kMaxDraws * kCountStride);
        zeros_->Unmap(0, nullptr);
    }
    uint64_t want = std::max<uint64_t>(want_vertices_, 1u << 20);
    if (verts_bytes_ / kVertexBytes < want) {
        uint64_t grow = std::min<uint64_t>(want + want / 4, kMaxVertices);
        // the old buffer may still be written this frame: Release keeps it until the GPU is past it
        bool had = verts_ != nullptr;
        // written by the clean pass as well (unordered access)
        if (!EnsureBuffer(c, verts_, verts_bytes_, grow * kVertexBytes, D3D12_RESOURCE_STATE_STREAM_OUT, true,
                          "streamed vertex"))
            return false;
        verts_state_ = D3D12_RESOURCE_STATE_STREAM_OUT;
        LOGR("raytrace: room for %llu streamed vertices (%llu triangles)%s",
             (unsigned long long)(verts_bytes_ / kVertexBytes), (unsigned long long)(verts_bytes_ / kVertexBytes / 3),
             had ? ", grown for the scene" : "");
        return false;  // this frame's draws went to the old one, or nowhere
    }
    return true;
}

bool Scene::Build(gpu::Context& c, const float to_view[12]) {
    built_ = false;
    normals_ready_ = false;
    bool ready = Ensure(c);
    if (!ready || draws_.empty() || !began_) return false;
    // the list is the same object frame after frame: its raytracing interface asked for once
    if (c.List() != list_) {
        list4_.Reset();
        list_ = nullptr;
        if (FAILED(c.List()->QueryInterface(IID_PPV_ARGS(&list4_)))) return false;
        list_ = c.List();
    }
    ID3D12GraphicsCommandList4* cl = list4_.Get();

    // a geometry each draw that streamed, its triangles where it streamed them
    draws_.erase(std::remove_if(draws_.begin(), draws_.end(), [](const Draw& d) { return !d.streamed; }), draws_.end());
    if (draws_.empty()) {
        c.Transition(verts_.Get(), verts_state_, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        return false;
    }
    Clean(c, to_view);
    c.Transition(verts_.Get(), verts_state_, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

    // Check's measure: the last copy measured once the GPU is past it; a new one every 3 seconds
    if (check_) {
        if (snap_pending_ && frame_ >= snap_frame_ + kRing) {
            Measure();
            snap_pending_ = false;
        }
        uint64_t now = GetTickCount64();
        uint64_t bytes = uint64_t(vertices_) * kVertexBytes;
        if (!snap_pending_ && now - snap_time_ > 3000 && bytes) {
            if (snap_bytes_ < bytes) {
                if (snap_) c.Release(snap_);
                snap_.Reset();
                snap_map_ = nullptr;
                snap_bytes_ = 0;
                D3D12_HEAP_PROPERTIES rh = Heap(D3D12_HEAP_TYPE_READBACK);
                D3D12_RESOURCE_DESC rd = BufferDesc(bytes + bytes / 4, false);
                void* m = nullptr;
                if (SUCCEEDED(dev_->CreateCommittedResource(&rh, D3D12_HEAP_FLAG_NONE, &rd,
                                                            D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                            IID_PPV_ARGS(&snap_))) &&
                    SUCCEEDED(snap_->Map(0, nullptr, &m))) {
                    snap_map_ = static_cast<const uint8_t*>(m);
                    snap_bytes_ = bytes + bytes / 4;
                }
            }
            if (snap_map_) {
                c.Transition(verts_.Get(), verts_state_, D3D12_RESOURCE_STATE_COPY_SOURCE);
                cl->CopyBufferRegion(snap_.Get(), 0, verts_.Get(), 0, bytes);
                c.Transition(verts_.Get(), verts_state_, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                snap_draws_ = draws_;
                std::memcpy(snap_to_view_, to_view, sizeof(snap_to_view_));
                snap_frame_ = frame_;
                snap_time_ = now;
                snap_pending_ = true;
            }
        }
    }
    geoms_.resize(draws_.size());
    D3D12_GPU_VIRTUAL_ADDRESS base = verts_->GetGPUVirtualAddress();
    for (size_t i = 0; i < draws_.size(); i++) {
        const Draw& d = draws_[i];
        D3D12_RAYTRACING_GEOMETRY_DESC& g = geoms_[i];
        g = {};
        g.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
        // alpha tested, or passed by the sun's rays: decided per hit (raytrace.hlsl Solid)
        bool opaque = !d.alpha.on && !d.own_shadow;
        g.Flags = opaque ? D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE : D3D12_RAYTRACING_GEOMETRY_FLAG_NONE;
        g.Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
        g.Triangles.VertexCount = d.triangles * 3;
        g.Triangles.VertexBuffer = {base + uint64_t(d.first) * kVertexBytes, kVertexBytes};
    }
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS bottom{};
    bottom.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
    // built for fast rays, not a fast build: the scene is rebuilt each frame, but the rays cost more than the build,
    // most of all under the trees, where leaf cards overlap and a quickly built tree's boxes overlap with them.
    // Built in full every frame: a structure that can be updated (ALLOW_UPDATE, to refit it when the scene is
    // unchanged) is built without the driver's best splitting, and the rays under the trees took 20 to 38 ms
    // instead of 2 to 5 (2026-12-09).
    bottom.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
    bottom.NumDescs = UINT(geoms_.size());
    bottom.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
    bottom.pGeometryDescs = geoms_.data();
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO bpre{}, tpre{};
    dev_->GetRaytracingAccelerationStructurePrebuildInfo(&bottom, &bpre);
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS top{};
    top.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
    top.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
    top.NumDescs = 1;
    top.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
    dev_->GetRaytracingAccelerationStructurePrebuildInfo(&top, &tpre);
    constexpr D3D12_RESOURCE_STATES kAs = D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE;
    if (!EnsureBuffer(c, blas_, blas_bytes_, bpre.ResultDataMaxSizeInBytes, kAs, true, "scene structure") ||
        !EnsureBuffer(c, tlas_, tlas_bytes_, tpre.ResultDataMaxSizeInBytes, kAs, true, "instance structure") ||
        !EnsureBuffer(c, scratch_, scratch_bytes_,
                      std::max(bpre.ScratchDataSizeInBytes, tpre.ScratchDataSizeInBytes),
                      D3D12_RESOURCE_STATE_UNORDERED_ACCESS, true, "structure scratch"))
        return false;

    // this frame's records and instance, written where the GPU reads them
    int slot = int(frame_ % kRing);
    uint64_t records_at = 256;
    uint64_t bytes = records_at + draws_.size() * sizeof(Record);
    if (upload_bytes_[slot] < bytes) {
        if (upload_[slot]) c.Release(upload_[slot]);
        upload_[slot].Reset();
        upload_map_[slot] = nullptr;
        upload_bytes_[slot] = 0;
        uint64_t size = std::max<uint64_t>(bytes * 2, 64 << 10);
        D3D12_HEAP_PROPERTIES hp = Heap(D3D12_HEAP_TYPE_UPLOAD);
        D3D12_RESOURCE_DESC d = BufferDesc(size, false);
        void* p = nullptr;
        if (FAILED(dev_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_GENERIC_READ,
                                                 nullptr, IID_PPV_ARGS(&upload_[slot]))) ||
            FAILED(upload_[slot]->Map(0, nullptr, &p))) {
            LOGE("raytrace: the upload buffer could not be made");
            failed_ = true;
            return false;
        }
        upload_map_[slot] = static_cast<uint8_t*>(p);
        upload_bytes_[slot] = size;
    }
    D3D12_RAYTRACING_INSTANCE_DESC inst{};
    std::memcpy(inst.Transform, to_view, sizeof(inst.Transform));
    inst.InstanceMask = 0xFF;
    inst.Flags = D3D12_RAYTRACING_INSTANCE_FLAG_TRIANGLE_CULL_DISABLE;
    inst.AccelerationStructure = blas_->GetGPUVirtualAddress();
    std::memcpy(upload_map_[slot], &inst, sizeof(inst));
    auto* rec = reinterpret_cast<Record*>(upload_map_[slot] + records_at);
    for (size_t i = 0; i < draws_.size(); i++) {
        const Draw& d = draws_[i];
        rec[i] = {d.first, d.alpha.on ? d.views + d.alpha.stage : 0xFFFFFFFFu, d.alpha.ref, d.own_shadow ? 1u : 0u};
    }
    D3D12_GPU_VIRTUAL_ADDRESS up = upload_[slot]->GetGPUVirtualAddress();
    records_ = up + records_at;

    // Check: what this slot's counters held kRing frames ago (the GPU is past that frame, as the upload ring has it),
    // then this frame's copied there
    if (check_) {
        if (readback_map_[slot]) {
            for (const Expect& e : expect_[slot]) {
                uint64_t got = readback_map_[slot][e.counter] / kVertexBytes;
                checked_draws_++;
                if (got == e.vertices) continue;
                short_draws_++;
                if (short_logged_ < 32) {
                    short_logged_++;
                    LOGR("raytrace check: a draw (vertex shader %08X) streamed %llu of the %u vertices it had room for",
                         e.tag, (unsigned long long)got, e.vertices);
                }
            }
            if (checked_draws_ >= 200000) {
                LOGR("raytrace check: %llu of the last %llu draws streamed fewer vertices than they had room for",
                     (unsigned long long)short_draws_, (unsigned long long)checked_draws_);
                checked_draws_ = short_draws_ = 0;
            }
        }
        if (!readback_[slot]) {
            D3D12_HEAP_PROPERTIES rh = Heap(D3D12_HEAP_TYPE_READBACK);
            D3D12_RESOURCE_DESC rd = BufferDesc(kMaxDraws * kCountStride, false);
            void* m = nullptr;
            if (SUCCEEDED(dev_->CreateCommittedResource(&rh, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST,
                                                        nullptr, IID_PPV_ARGS(&readback_[slot]))) &&
                SUCCEEDED(readback_[slot]->Map(0, nullptr, &m)))
                readback_map_[slot] = static_cast<const uint64_t*>(m);
        }
        expect_[slot].clear();
        if (readback_map_[slot]) {
            c.Transition(counts_.Get(), counts_state_, D3D12_RESOURCE_STATE_COPY_SOURCE);
            cl->CopyBufferRegion(readback_[slot].Get(), 0, counts_.Get(), 0, kMaxDraws * kCountStride);
            c.Transition(counts_.Get(), counts_state_, D3D12_RESOURCE_STATE_STREAM_OUT);
            for (const Draw& d : draws_) expect_[slot].push_back({d.counter, d.triangles * 3, d.tag});
        }
    }

    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC b{};
    b.Inputs = bottom;
    b.DestAccelerationStructureData = blas_->GetGPUVirtualAddress();
    b.ScratchAccelerationStructureData = scratch_->GetGPUVirtualAddress();
    cl->BuildRaytracingAccelerationStructure(&b, 0, nullptr);
    UavBarrier(cl, nullptr);  // the bottom level done, the scratch free again
    top.InstanceDescs = up;
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC t{};
    t.Inputs = top;
    t.DestAccelerationStructureData = tlas_->GetGPUVirtualAddress();
    t.ScratchAccelerationStructureData = scratch_->GetGPUVirtualAddress();
    cl->BuildRaytracingAccelerationStructure(&t, 0, nullptr);
    UavBarrier(cl, tlas_.Get());
    built_ = true;
    return true;
}

// the clean pass (raytrace.hlsl clean) over every triangle streamed this frame: a stretch whose draw did not stream
// holds an older frame's, which nothing reads. It also fills the smooth normals' table, emptied first
// (clearnormals), for the sun's rays (Run: scale.w 4 once filled). XBE_RT_NO_CLEAN leaves it out, to compare.
void Scene::Clean(gpu::Context& c, const float to_view[12]) {
#if !defined(LINKS_RT)
    (void)c, (void)to_view;
#else
    static const bool off = std::getenv("XBE_RT_NO_CLEAN") != nullptr;
    if (off || clean_failed_ || vertices_ < 3) return;
    if (!clean_pso_) {
        D3D12_ROOT_PARAMETER params[3] = {};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants = {1, 0, 16};  // b1: the transform's rows, then the triangles
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
        params[1].Descriptor = {2, 0};  // u2: the streamed vertices
        params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
        params[2].Descriptor = {3, 0};  // u3: the smooth normals' table
        D3D12_ROOT_SIGNATURE_DESC rsd{3, params, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE};
        ComPtr<ID3DBlob> blob, err;
        D3D12_COMPUTE_PIPELINE_STATE_DESC pd{}, pz{};
        pd.CS = {kRtClean, sizeof(kRtClean)};
        pz.CS = {kRtClearnormals, sizeof(kRtClearnormals)};
        uint64_t bytes = 0;
        if (FAILED(D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err)) ||
            FAILED(c.Device()->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
                                                   IID_PPV_ARGS(&clean_root_))) ||
            (pd.pRootSignature = pz.pRootSignature = clean_root_.Get(),
             FAILED(c.Device()->CreateComputePipelineState(&pd, IID_PPV_ARGS(&clean_pso_)))) ||
            FAILED(c.Device()->CreateComputePipelineState(&pz, IID_PPV_ARGS(&clear_pso_)))) {
            LOGE("raytrace: the clean pipelines could not be made, the scene is built as streamed");
            clean_pso_.Reset();
            clean_failed_ = true;
            return;
        }
        if (!EnsureBuffer(c, normals_, bytes, kNormalSlots * 16, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, true,
                          "smooth normals")) {
            failed_ = false;  // the rays still run, with the triangles' own normals
            clean_pso_.Reset();
            clean_failed_ = true;
            return;
        }
        normals_state_ = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        LOGR("raytrace: the clean pipelines made, and the smooth normals' table (%llu slots)",
             (unsigned long long)kNormalSlots);
    }
    uint32_t k[16];
    std::memcpy(k, to_view, 12 * sizeof(float));
    k[12] = vertices_ / 3;
    k[13] = k[14] = k[15] = 0;
    ID3D12GraphicsCommandList* cl = c.List();
    c.Transition(verts_.Get(), verts_state_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    c.Transition(normals_.Get(), normals_state_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    cl->SetComputeRootSignature(clean_root_.Get());
    cl->SetComputeRoot32BitConstants(0, 16, k, 0);
    cl->SetComputeRootUnorderedAccessView(1, verts_->GetGPUVirtualAddress());
    cl->SetComputeRootUnorderedAccessView(2, normals_->GetGPUVirtualAddress());
    cl->SetPipelineState(clear_pso_.Get());
    cl->Dispatch(uint32_t((kNormalSlots + 127) / 128), 1, 1);
    UavBarrier(cl, normals_.Get());
    cl->SetPipelineState(clean_pso_.Get());
    cl->Dispatch((k[12] + 127) / 128, 1, 1);
    UavBarrier(cl, nullptr);  // the vertices and the table
    c.Transition(normals_.Get(), normals_state_, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    normals_ready_ = true;
    c.Restore();
#endif
}

// Check's measure of a copied frame (Build): in view space, the scene's box; per draw its box, the summed surface of
// its triangles' boxes (what makes a structure slow: big triangles, and many in one place), those over 100 units
// across and the vertices that are not finite; the draws with the most, and draws that lie exactly where another of
// the same vertex shader does (copies in one place)
void Scene::Measure() {
    struct Stat {
        uint32_t tag = 0, triangles = 0, big = 0, bad = 0;
        double surface = 0;
        float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    };
    const float* m = snap_to_view_;
    const auto* v = reinterpret_cast<const gpu::StreamVertex*>(snap_map_);
    std::vector<Stat> stats;
    stats.reserve(snap_draws_.size());
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    double surface = 0;
    uint64_t triangles = 0, big = 0, bad = 0;
    for (const Draw& d : snap_draws_) {
        Stat s;
        s.tag = d.tag;
        s.triangles = d.triangles;
        if (uint64_t(d.first + d.triangles * 3) * kVertexBytes > snap_bytes_) continue;
        for (uint32_t t = 0; t < d.triangles; t++) {
            float tl[3] = {1e30f, 1e30f, 1e30f}, th[3] = {-1e30f, -1e30f, -1e30f};
            bool finite = true;
            for (int k = 0; k < 3; k++) {
                const gpu::StreamVertex& q = v[d.first + t * 3 + k];
                float p[3];
                for (int r = 0; r < 3; r++) p[r] = m[r * 4] * q.x + m[r * 4 + 1] * q.y + m[r * 4 + 2] * q.w + m[r * 4 + 3];
                for (int r = 0; r < 3; r++) {
                    if (!std::isfinite(p[r])) finite = false;
                    tl[r] = std::min(tl[r], p[r]);
                    th[r] = std::max(th[r], p[r]);
                }
            }
            if (!finite) {
                s.bad++;
                continue;
            }
            float e[3] = {th[0] - tl[0], th[1] - tl[1], th[2] - tl[2]};
            s.surface += double(e[0]) * e[1] + double(e[1]) * e[2] + double(e[2]) * e[0];
            if (std::max({e[0], e[1], e[2]}) > 100.0f) s.big++;
            for (int r = 0; r < 3; r++) {
                s.lo[r] = std::min(s.lo[r], tl[r]);
                s.hi[r] = std::max(s.hi[r], th[r]);
            }
        }
        for (int r = 0; r < 3; r++) {
            lo[r] = std::min(lo[r], s.lo[r]);
            hi[r] = std::max(hi[r], s.hi[r]);
        }
        surface += s.surface;
        triangles += s.triangles;
        big += s.big;
        bad += s.bad;
        stats.push_back(s);
    }
    uint32_t copies = 0;
    for (size_t i = 0; i < stats.size(); i++)
        for (size_t j = i + 1; j < stats.size() && j < i + 64; j++)
            if (stats[i].tag == stats[j].tag && stats[i].triangles == stats[j].triangles &&
                !std::memcmp(stats[i].lo, stats[j].lo, sizeof(stats[i].lo)) &&
                !std::memcmp(stats[i].hi, stats[j].hi, sizeof(stats[i].hi))) {
                copies++;
                break;
            }
    LOGR("raytrace measure: %zu draws, %llu triangles, box x %.0f to %.0f, y %.0f to %.0f, z %.0f to %.0f; triangle "
         "boxes' surface %.3g; %llu triangles over 100 units across, %llu not finite; %u draws where another of their "
         "shader lies",
         stats.size(), (unsigned long long)triangles, double(lo[0]), double(hi[0]), double(lo[1]), double(hi[1]),
         double(lo[2]), double(hi[2]), surface, (unsigned long long)big, (unsigned long long)bad, copies);
    std::sort(stats.begin(), stats.end(), [](const Stat& a, const Stat& b) { return a.surface > b.surface; });
    for (size_t i = 0; i < stats.size() && i < 8; i++) {
        const Stat& s = stats[i];
        LOGR("raytrace measure:   vertex shader %08X, %u triangles, box x %.0f to %.0f, y %.0f to %.0f, z %.0f to "
             "%.0f, surface %.3g (%.0f%%), %u over 100 units, %u not finite",
             s.tag, s.triangles, double(s.lo[0]), double(s.hi[0]), double(s.lo[1]), double(s.hi[1]), double(s.lo[2]),
             double(s.hi[2]), s.surface, surface > 0 ? 100.0 * s.surface / surface : 0.0, s.big, s.bad);
    }
}

bool Scene::Run(gpu::Context& c, Pass pass, const Params& p, const Images& im, uint32_t w, uint32_t h) {
#if !defined(LINKS_RT)
    (void)c, (void)pass, (void)p, (void)im, (void)w, (void)h;
    return false;
#else
    if (!built_ || failed_) return false;
    if (!root_) {
        // b0 constants; the structure, the vertices and the records as root views; the depth, motion and raw images
        // and the two outputs as a table; the whole heap as the textures' table (space1); a wrapping linear sampler
        D3D12_DESCRIPTOR_RANGE ranges[3] = {};
        ranges[0] = {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 3, 3, 0, 0};
        ranges[1] = {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 2, 0, 0, 3};
        ranges[2] = {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, UINT(-1), 0, 1, 0};
        D3D12_ROOT_PARAMETER params[7] = {};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants = {0, 0, sizeof(Params) / 4};
        for (int i = 0; i < 3; i++) {
            params[1 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
            params[1 + i].Descriptor = {UINT(i), 0};
        }
        params[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[4].DescriptorTable = {2, ranges};
        params[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[5].DescriptorTable = {1, ranges + 2};
        params[6].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
        params[6].Descriptor = {6, 0};  // t6: the smooth normals' table (the sun's rays)
        D3D12_STATIC_SAMPLER_DESC smp{};
        smp.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        smp.AddressU = smp.AddressV = smp.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        smp.MaxLOD = D3D12_FLOAT32_MAX;
        smp.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        D3D12_ROOT_SIGNATURE_DESC rsd{7, params, 1, &smp, D3D12_ROOT_SIGNATURE_FLAG_NONE};
        ComPtr<ID3DBlob> blob, err;
        if (FAILED(D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err)) ||
            FAILED(c.Device()->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
                                                   IID_PPV_ARGS(&root_)))) {
            LOGE("raytrace: the root signature could not be made: %s",
                 err ? static_cast<const char*>(err->GetBufferPointer()) : "");
            failed_ = true;
            return false;
        }
    }
    struct Code {
        const unsigned char* data;
        size_t size;
        const char* name;
    };
    static const Code kCode[int(Pass::Count)] = {{kRtAo, sizeof(kRtAo), "ambient occlusion"},
                                                 {kRtAoresolve, sizeof(kRtAoresolve), "ambient occlusion's resolve"},
                                                 {kRtSunray, sizeof(kRtSunray), "sun"},
                                                 {kRtSunresolve, sizeof(kRtSunresolve), "sun's resolve"}};
    ComPtr<ID3D12PipelineState>& pso = passes_[int(pass)];
    if (!pso) {
        D3D12_COMPUTE_PIPELINE_STATE_DESC pd{};
        pd.pRootSignature = root_.Get();
        pd.CS = {kCode[int(pass)].data, kCode[int(pass)].size};
        if (FAILED(c.Device()->CreateComputePipelineState(&pd, IID_PPV_ARGS(&pso)))) {
            LOGE("raytrace: the %s pipeline could not be made", kCode[int(pass)].name);
            failed_ = true;
            return false;
        }
        LOGR("raytrace: the %s pipeline made", kCode[int(pass)].name);
    }

    // the table: depth, motion, raw (t3 to t5), raw out, effect (u0, u1); a missing image a null view
    uint32_t views = c.AllocViews(5);
    ID3D12Device* dev = c.Device();
    D3D12_SHADER_RESOURCE_VIEW_DESC sv{};
    sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sv.Texture2D.MipLevels = 1;
    sv.Format = DXGI_FORMAT_R32_FLOAT;
    dev->CreateShaderResourceView(im.depth, &sv, c.ViewCpu(views));
    sv.Format = gpu::kMotionFormat;
    dev->CreateShaderResourceView(im.motion, &sv, c.ViewCpu(views + 1));
    sv.Format = DXGI_FORMAT_R32_FLOAT;
    dev->CreateShaderResourceView(im.raw, &sv, c.ViewCpu(views + 2));
    D3D12_UNORDERED_ACCESS_VIEW_DESC uv{};
    uv.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
    uv.Format = DXGI_FORMAT_R32_FLOAT;
    dev->CreateUnorderedAccessView(im.raw_out, nullptr, &uv, c.ViewCpu(views + 3));
    uv.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
    dev->CreateUnorderedAccessView(im.effect, nullptr, &uv, c.ViewCpu(views + 4));

    ID3D12GraphicsCommandList* cl = c.List();
    cl->SetComputeRootSignature(root_.Get());
    cl->SetPipelineState(pso.Get());
    Params pp = p;
    if (normals_ready_) pp.scale[3] |= 4u;  // the table filled this frame
    cl->SetComputeRoot32BitConstants(0, sizeof(Params) / 4, &pp, 0);
    cl->SetComputeRootShaderResourceView(1, tlas_->GetGPUVirtualAddress());
    cl->SetComputeRootShaderResourceView(2, verts_->GetGPUVirtualAddress());
    cl->SetComputeRootShaderResourceView(3, records_);
    cl->SetComputeRootDescriptorTable(4, c.ViewGpu(views));
    cl->SetComputeRootDescriptorTable(5, c.ViewGpu(0));
    // without the table a view of the vertices stands in: scale.w's 4 unset, nothing reads it
    cl->SetComputeRootShaderResourceView(6, (normals_ready_ ? normals_ : verts_)->GetGPUVirtualAddress());
    cl->Dispatch((w + 7) / 8, (h + 7) / 8, 1);
    UavBarrier(cl, im.raw_out ? im.raw_out : im.effect);
    c.Restore();
    return true;
#endif
}

}  // namespace links::rt
