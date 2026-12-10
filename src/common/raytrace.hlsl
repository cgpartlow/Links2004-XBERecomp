// The ray traced effects (common/raytrace.cpp), shader model 6.5 with inline ray queries: compiled at build time by
// DXC (CMakeLists.txt) into a header each entry point, since the renderer's own compiler (d3dcompiler) stops at 5.1.
//
// The scene they trace is the one the frame drew: each draw's triangles as the renderer streamed them out (gpu/ext.h
// StreamVertex: console pixels times w and w, then the coordinates of the stage its alpha comes from), in one
// acceleration structure whose single instance takes them to view space (x right, y up, z ahead, the course's units).
// Draws with an alpha test are non-opaque: a ray's candidate hit on one is kept only where that stage's texture's
// alpha passes the draw's reference. So are
// the draws the game also draws into its own shadow map (the golfer): the sun's rays pass them, as the game shadows
// them itself.
//
// Entry points, each a compute shader over 8 by 8 pixels:
//   ao         ambient occlusion's rays, at the low resolution (size.zw, each pixel scale.x full ones across)
//   aoresolve  the low resolution occlusion averaged over 4 by 4 of its pixels of about the same depth (its pattern
//              out) and up to full resolution, into the effect image with the water's depth and the overlays:
//              (light left, water, 0, overlay)
//   sunray     rays to the sun, at the level's resolution (size.zw, scale.x) and rays a pixel (sunq.x): the share
//              that something is in the way of
//   sunresolve the sun's rays averaged over 4 by 4 (or 2 by 2, sunq.y) of their pixels of about the same depth and up
//              to full resolution, into the effect image's z
// and two over the streamed triangles, 128 a group, run before the structure is built:
//   clearnormals  the smooth normals' table emptied (one a slot)
//   clean      a triangle with a vertex that is not a place (not finite, or over kFar from the camera in view space)
//              made inactive, its vertices' x NaN: a draw whose w the console's reciprocal clamped (2^64, a sky at
//              infinity in some flyover views) streamed vertices 10^30 units out, and the structure built around them
//              made every ray slow (2026-12-09); the others' normals added to the smooth normals' table at
//              each of their vertices

cbuffer P : register(b0) {
    // the camera: the inverse of the projection's x and y scales, then a and b, where the depth buffer's reversed d
    // is a view depth of b / (a - d)
    float4 cam;
    // ambient occlusion: how far the rays reach, the strength, the rays per pixel, the most view depth it shades
    float4 occ;
    // the sun: towards it in view space, and the cone its rays spread over (the tangent of its half angle)
    float4 sun;
    uint4 size;   // the full image's width and height, the low resolution's
    // x: full pixels to a low resolution one across; y, z (float bits) the upscaler's jitter this frame in full
    // pixels; w: 1 the sun's rays fade by the triangles' own normals (XBE_RT_FLAT), 2 they take the pixel's surface
    // from the depth buffer alone (XBE_RT_NO_LOCATE), 4 the smooth normals' table was filled this frame
    uint4 scale;
    // the sun's shadows: x the rays a pixel, y the resolve's footprint in ray pixels across (4 or 2), z the mip level
    // its rays read a cut out texture (a leaf) at, w how much of the alpha test's reference a texel needs there
    float4 sunq;
};

RaytracingAccelerationStructure scene : register(t0);
ByteAddressBuffer verts : register(t1);  // StreamVertex, 20 bytes each
struct Record {
    uint first;  // the draw's first vertex in verts
    uint tex;    // the view in the heap of the texture its alpha comes from, 0xFFFFFFFF without an alpha test
    float ref;   // the alpha a texel needs to be kept, 0 to 1
    uint flags;  // 1: the game shadows it itself (in its shadow map), the sun's rays pass it
};
StructuredBuffer<Record> records : register(t2);
Texture2D<float> depthimg : register(t3);
Texture2D<float4> motion : register(t4);  // the motion target: z the draw's mark, w the water's own depth
Texture2D<float> raw : register(t5);      // a pass's rays, for its resolve
RWTexture2D<float> rawout : register(u0);
RWTexture2D<float4> effect : register(u1);
Texture2D<float4> textures[] : register(t0, space1);  // the renderer's whole shader visible heap
SamplerState wrap : register(s0);

static const float kSky = 1e-6;
static const uint kStride = 20;

// The smooth normals' table: for each streamed vertex position (its bits: the game's shared vertices stream
// bit for bit alike in each triangle that uses them), the sum of the unit normals of the triangles there, in view
// space, 1/kNormalScale units in integers. Open addressing: a slot is 16 bytes, a key (never 0) then the sum.
// kNormalSlots matches raytrace.cpp's.
static const uint kNormalSlots = 1u << 21, kNormalProbes = 32;
static const float kNormalScale = 4096;
ByteAddressBuffer normals : register(t6);
uint Mix(uint h) {
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return h;
}
// x: the first slot to look in, y: the key
uint2 NormalKey(uint3 p) {
    uint a = Mix(p.x ^ Mix(p.y ^ Mix(p.z + 0x9e3779b9u)));
    return uint2(a & (kNormalSlots - 1), Mix(a ^ 0x85ebca6bu) | 1u);
}

float rawdepth(int2 q) { return depthimg.Load(int3(clamp(q, int2(0, 0), int2(size.xy) - 1), 0)); }
float viewz(float d) { return cam.w / (cam.z - max(d, kSky)); }
float3 viewpos(float2 uv, float d) {
    float z = viewz(d);
    return float3((uv.x * 2 - 1) * cam.x * z, (1 - uv.y * 2) * cam.y * z, z);
}
// the surface's normal from its neighbours' depths, on each axis the side nearer in depth, facing the camera
float3 normalat(int2 q, float3 P) {
    float2 s = float2(size.xy), uv = (float2(q) + 0.5) / s, px = 1 / s;
    float3 r = viewpos(uv + float2(px.x, 0), rawdepth(q + int2(1, 0))) - P;
    float3 l = P - viewpos(uv - float2(px.x, 0), rawdepth(q - int2(1, 0)));
    float3 dn = viewpos(uv + float2(0, px.y), rawdepth(q + int2(0, 1))) - P;
    float3 up = P - viewpos(uv - float2(0, px.y), rawdepth(q - int2(0, 1)));
    float3 dx = abs(r.z) < abs(l.z) ? r : l;
    float3 dy = abs(dn.z) < abs(up.z) ? dn : up;
    float3 n = cross(dx, dy);
    float len = length(n);
    if (!(len > 1e-12)) return -normalize(P);
    n /= len;
    return dot(n, P) > 0 ? -n : n;
}
// the motion target's z, the draws' marks (upscaler.cpp): 1 the water (w its depth), 0.5 to 0.9 an overlay (0.5 plus
// 0.4 times its alpha), 0.25 the 3D grass
float water(int2 q) {
    float4 m = motion.Load(int3(clamp(q, int2(0, 0), int2(size.xy) - 1), 0));
    return m.z > 0.95 ? m.w : 0;
}
// how much of the pixel an overlay covers (the aim marker, the aim line and the putting grid; a see-through one by
// its alpha, all of it from a third up): the lighting leaves that much of it as the game drew it
float overlay(int2 q) {
    float z = motion.Load(int3(q, 0)).z;
    return z >= 0.45 && z <= 0.95 ? saturate((z - 0.5) / 0.4 * 3) : 0;
}
// the 3D grass's blades: no ambient occlusion of their own (the sun's shadows from all else still fall on them)
bool grass(int2 q) {
    float z = motion.Load(int3(q, 0)).z;
    return z > 0.2 && z < 0.3;
}

// The sun's rays read a cut out texture (the leaves) sunq.z levels down: LOW and MEDIUM two (a sixteenth of its texels,
// cheaper under the trees, where a ray crosses leaf after leaf, each its own texture read), HIGH one, ULTRA the full
// texture, for the leaves' fine gaps. A smaller level averages alpha over the texels it covers, so a leaf's thin parts
// fall under the alpha test's reference there: the reference is lowered for it (sunq.w of it) to keep about the same
// leaf. The ambient occlusion's rays, short and near the surface, read the full texture.

// a candidate hit on a non-opaque draw: kept where the texel at the hit passes its alpha test; the sun's rays pass a
// draw the game shadows itself
bool Solid(uint geometry, uint prim, float2 bary, bool sunray) {
    Record r = records[geometry];
    if (sunray && (r.flags & 1)) return false;
    if (r.tex == 0xFFFFFFFF) return true;
    uint base = (r.first + prim * 3) * kStride + 12;
    float2 t0 = asfloat(verts.Load2(base));
    float2 t1 = asfloat(verts.Load2(base + kStride));
    float2 t2 = asfloat(verts.Load2(base + kStride * 2));
    float2 uv = t0 * (1 - bary.x - bary.y) + t1 * bary.x + t2 * bary.y;
    Texture2D<float4> t = textures[NonUniformResourceIndex(r.tex)];
    if (sunray) return t.SampleLevel(wrap, uv, sunq.z).a >= r.ref * sunq.w;
    return t.SampleLevel(wrap, uv, 0).a >= r.ref;
}

// true when something is between near and reach along the ray
bool Hit(float3 origin, float3 dir, float near, float reach, bool sunray) {
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = dir;
    ray.TMin = near;
    ray.TMax = reach;
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> q;
    q.TraceRayInline(scene, RAY_FLAG_NONE, 0xFF, ray);
    while (q.Proceed()) {
        if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE &&
            Solid(q.CandidateGeometryIndex(), q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(), sunray))
            q.CommitNonOpaqueTriangleHit();
    }
    return q.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
}

// a 4 by 4 pattern: the resolves' 4 pixels across and down average it out, and it is the same every frame
static const uint kBayer[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
float2 Pattern(uint2 p, uint k, uint count) {
    float n = float(kBayer[(p.y & 3) * 4 + (p.x & 3)] * count + k) + 0.5;
    return frac(n * float2(0.7548776662, 0.5698402910));  // a low discrepancy sequence through the 16 pixels' rays
}
// a pixel's surface: false for the sky and the water (neither is shaded by the rays)
bool Surface(int2 q, out float3 P, out float3 N) {
    P = N = 0;
    float d = rawdepth(q);
    if (d <= kSky || water(q) > 0) return false;
    P = viewpos((float2(q) + 0.5) / float2(size.xy), d);
    N = normalat(q, P);
    return true;
}
// off the surface by a little more far away, where a pixel spans more and the depth buffer's surface and the streamed
// one (drawn half a pixel apart by the upscaler's jitter) differ more
float3 Origin(float3 P, float3 N) { return P + N * (0.02 + 0.0015 * P.z); }

// Ambient occlusion: rays over the hemisphere about the pixel's surface, as many towards each direction as the light
// from it counts (cosine weighted), each one that meets something within reach hiding that much of the sky. At the
// low resolution, a pixel takes the full pixel at its centre. Out (rawout): the share of its rays that met something,
// -1 for the sky, the water and beyond the furthest depth shaded.
// The rays' first round decides for a whole 8 by 8 group of pixels at once (kTileAgree of them or more shaded) when
// all of them agree: open ground where every first ray met nothing (and, for the sun, a shadow every first ray met
// something in) takes that answer without the rest of its rays. Only where they differ, at an edge, under the leaves,
// in a corner, do the pixels cast all their rays. The answer is the same in all but a sliver of an edge that only the
// later rays would have found, which the resolve's averaging leaves out of sight; the rays it saves are most of them
// where the frame is open course or deep shade.
static const uint kTileAgree = 8;
groupshared uint g_met, g_missed;  // the group's first rays that met something, that did not

[numthreads(8, 8, 1)] void ao(uint2 id : SV_DispatchThreadID, uint gi : SV_GroupIndex) {
    if (gi == 0) g_met = g_missed = 0;
    GroupMemoryBarrierWithGroupSync();
    bool inside = all(id < size.zw);
    int2 q = int2(id * scale.x + scale.x / 2);
    float3 P = 0, N = float3(0, 0, -1);
    bool shaded = inside && Surface(q, P, N) && P.z <= occ.w && !grass(q);
    float3 origin = Origin(P, N);
    float3 T = normalize(abs(N.y) < 0.9 ? cross(N, float3(0, 1, 0)) : cross(N, float3(1, 0, 0)));
    float3 B = cross(N, T);
    uint rays = max(uint(occ.z), 1u);
    float hidden = 0;
    // the first ray, every shaded pixel of the group
    if (shaded) {
        float2 u = Pattern(id, 0, rays);
        float r = sqrt(u.x), phi = u.y * 6.2831853;
        float3 dir = T * (r * cos(phi)) + B * (r * sin(phi)) + N * sqrt(max(0, 1 - u.x));
        bool met = Hit(origin, dir, 0, occ.x, false);
        hidden = met ? 1 : 0;
        if (met) InterlockedAdd(g_met, 1);
        else InterlockedAdd(g_missed, 1);
    }
    GroupMemoryBarrierWithGroupSync();
    if (!inside) return;
    if (!shaded) {
        rawout[id] = -1;
        return;
    }
    // open ground: nothing near for any first ray (a group all hidden is still traced: a corner is seldom whole)
    if (g_met == 0 && g_missed >= kTileAgree) {
        rawout[id] = 0;
        return;
    }
    for (uint k = 1; k < rays; k++) {
        float2 u = Pattern(id, k, rays);
        float r = sqrt(u.x), phi = u.y * 6.2831853;
        float3 dir = T * (r * cos(phi)) + B * (r * sin(phi)) + N * sqrt(max(0, 1 - u.x));
        if (Hit(origin, dir, 0, occ.x, false)) hidden += 1;
    }
    rawout[id] = hidden / rays;
}

// how much a nearby sample counts for a pixel at view depth z: by how near its depth is
float DepthWeight(float sz, float z) { return exp(-abs(sz - z) / (0.02 * z + 0.05)); }

[numthreads(8, 8, 1)] void aoresolve(uint2 id : SV_DispatchThreadID) {
    if (any(id >= size.xy)) return;
    int2 q = int2(id);
    float tag = water(q), ov = overlay(q);
    float d = rawdepth(q);
    if (d <= kSky || tag > 0 || grass(q)) {
        effect[id] = float4(1, tag, 0, ov);
        return;
    }
    float z = viewz(d);
    // the 4 by 4 low resolution pixels about this one: a whole turn of the pattern
    float s = float(scale.x);
    int2 base = int2(floor((float2(q) + 0.5) / s - 0.5)) - 1;
    float sum = 0, wsum = 0;
    [unroll] for (int y = 0; y < 4; y++) {
        [unroll] for (int x = 0; x < 4; x++) {
            int2 l = clamp(base + int2(x, y), int2(0, 0), int2(size.zw) - 1);
            float v = raw.Load(int3(l, 0));
            if (v < 0) continue;
            float w = DepthWeight(viewz(rawdepth(int2(l * scale.x + scale.x / 2))), z);
            sum += v * w;
            wsum += w;
        }
    }
    float hidden = wsum > 1e-4 ? sum / wsum : 0;
    float fade = saturate((occ.w - z) / (occ.w * 0.25));
    effect[id] = float4(1 - saturate(hidden * occ.y) * fade, tag, 0, ov);
}

// The sun's rays take the pixel's surface from the structure, not the depth buffer: the streamed triangle seen
// through the pixel's centre (back by the upscaler's jitter, which drew the depth buffer that much aside), near the
// depth buffer's depth. Its point, its own normal, and a smooth normal: the table's sums at its three vertices,
// mixed by where the pixel falls in it, as the game lights its ground (each vertex its own normal where the sum
// turns more than about 60 degrees from it: an edge meant to be sharp). Why, 2026-12-09 and 10:
// - far away the depth buffer's surface is not the streamed one. The title's vertex programs hand on depth as z / w,
//   which rounds near 1 to about 6e-8, so a surface 0.3 / w deep keeps it to about 0.4% at 20,000 units out (80
//   units), each vertex rounded its own way: from behind the streamed surface the sun's rays met the far hills
//   themselves (black triangles, flickering);
// - the triangles' own normals face the sun or not by facet: on a bunker's slope at a low sun the shadow came out in
//   patches the shape of the triangles (SunFacing).
// Not found (not streamed, or an edge the ray slips past): the depth buffer's surface and normal.
static const float kSmoothCos = 0.5;
float LocateSpan(float z) { return 0.02 + 0.0005 * z + 4e-7 * z * z; }
float3 SmoothAt(uint3 p, float3 own) {
    if ((scale.w & 4u) == 0) return own;
    uint2 k = NormalKey(p);
    for (uint i = 0; i < kNormalProbes; i++) {
        uint slot = ((k.x + i) & (kNormalSlots - 1)) * 16;
        uint key = normals.Load(slot);
        if (key == k.y) {
            float3 n = float3(asint(normals.Load3(slot + 4)));
            float len = length(n);
            if (!(len > 0)) return own;
            n /= len;
            float c = dot(n, own);  // a mirrored draw winds the other way: its sums turned as a whole
            return abs(c) > kSmoothCos ? (c > 0 ? n : -n) : own;
        }
        if (key == 0) break;
    }
    return own;
}
bool Locate(int2 q, inout float3 P, out float3 N, out float3 Ns) {
    N = Ns = 0;
    float2 jitter = asfloat(scale.yz);
    float2 uv = (float2(q) + 0.5 - jitter) / float2(size.xy);
    float3 d = normalize(float3((uv.x * 2 - 1) * cam.x, (1 - uv.y * 2) * cam.y, 1));
    float span = LocateSpan(P.z);
    RayDesc ray;
    ray.Origin = 0;
    ray.Direction = d;
    ray.TMin = max(P.z - span, 0) / d.z;
    ray.TMax = (P.z + span) / d.z;
    // the first triangle met in the span, a cut out one taken without its alpha test: the pixel the depth buffer
    // holds passed it there, and the span is thinner than anything in front of it could be (about 0.05 units at 50
    // out). A texture read a pixel, and the search for the nearest, were most of the cost (2026-12-10)
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> rq;
    rq.TraceRayInline(scene, RAY_FLAG_NONE, 0xFF, ray);
    while (rq.Proceed()) {
        if (rq.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE) rq.CommitNonOpaqueTriangleHit();
    }
    if (rq.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return false;
    uint base = (records[rq.CommittedGeometryIndex()].first + rq.CommittedPrimitiveIndex() * 3) * kStride;
    uint3 pa = verts.Load3(base), pb = verts.Load3(base + kStride), pc = verts.Load3(base + kStride * 2);
    float3x4 m = rq.CommittedObjectToWorld3x4();
    float3 a = mul(m, float4(asfloat(pa), 1)), b = mul(m, float4(asfloat(pb), 1)), c = mul(m, float4(asfloat(pc), 1));
    float3 n = cross(b - a, c - a);
    float len = length(n);
    if (!(len > 1e-12)) return false;
    n /= len;
    float2 bc = rq.CommittedTriangleBarycentrics();
    float3 s = SmoothAt(pa, n) * (1 - bc.x - bc.y) + SmoothAt(pb, n) * bc.x + SmoothAt(pc, n) * bc.y;
    float sl = length(s);
    s = sl > 1e-6 ? s / sl : n;
    // both facing the camera, the side the pixel sees
    if (dot(n, d) > 0) {
        n = -n;
        s = -s;
    }
    P = d * rq.CommittedRayT();
    N = n;
    Ns = s;
    return true;
}

// How much of the sun's shadow a surface takes, by how squarely its smooth normal (Locate) faces the sun: all of it
// from kSunFade up, less towards the terminator, none facing away (left as the game lit it). A surface lit edge on
// gets little of the sun's light, so taking little shadow there is what the light would do.
static const float kSunFade = 0.25;
float SunFacing(float nl) { return saturate(nl / kSunFade); }

// how far a sun's ray goes before it counts what it meets: just clear of the surface it leaves (further in the
// distance, where the depth buffer's surface is coarser), so shadows reach all the way to what casts them, the
// golfer's feet (the 3D grass casts none: it is not in the structure)
float SunNear(float z) { return 0.05 + 0.001 * z; }

// The sun: rays from a pixel's surface towards it, through the pattern's spread over the sun's cone (soft edges once
// resolved), for as far as the course goes, at the level's resolution (size.zw, each pixel scale.x full ones across,
// taking the full pixel at its centre) and rays a pixel (sunq.x). Surfaces facing away from it are left as the game
// lit them, and those nearly edge on take less (SunFacing). Out (rawout): the share of the rays that met something
// times SunFacing, -1 for what is not shaded.
[numthreads(8, 8, 1)] void sunray(uint2 id : SV_DispatchThreadID, uint gi : SV_GroupIndex) {
    if (gi == 0) g_met = g_missed = 0;
    GroupMemoryBarrierWithGroupSync();
    bool inside = all(id < size.zw);
    int2 q = int2(id * scale.x + scale.x / 2);
    float3 P = 0, N = 0;
    float3 L = normalize(sun.xyz);
    bool shaded = inside && Surface(q, P, N);
    float3 Ns = N;
    if (shaded && (scale.w & 2u) == 0) {
        float3 n, ns;
        if (Locate(q, P, n, ns)) {
            N = n;
            Ns = (scale.w & 1u) ? n : ns;
        }
    }
    float facing = SunFacing(dot(Ns, L));
    shaded = shaded && facing > 0;
    float3 T = normalize(abs(L.y) < 0.9 ? cross(L, float3(0, 1, 0)) : cross(L, float3(1, 0, 0)));
    float3 B = cross(L, T);
    float3 origin = Origin(P, N);
    uint rays = max(uint(sunq.x), 1u);
    float hidden = 0;
    // the first ray, every shaded pixel of the group (the same ray as before: the pattern's first)
    if (shaded) {
        float2 u = Pattern(id, 0, rays);
        float r = sqrt(u.x) * sun.w, phi = u.y * 6.2831853;
        float3 dir = normalize(L + T * (r * cos(phi)) + B * (r * sin(phi)));
        bool met = Hit(origin, dir, SunNear(P.z), 100000, true);
        hidden = met ? 1 : 0;
        if (met) InterlockedAdd(g_met, 1);
        else InterlockedAdd(g_missed, 1);
    }
    GroupMemoryBarrierWithGroupSync();
    if (!inside) return;
    if (!shaded) {
        rawout[id] = -1;
        return;
    }
    // the whole group in sunlight, or the whole group in shadow: no edge in it
    if ((g_met == 0 && g_missed >= kTileAgree) || (g_missed == 0 && g_met >= kTileAgree)) {
        rawout[id] = hidden * facing;
        return;
    }
    for (uint k = 1; k < rays; k++) {
        float2 u = Pattern(id, k, rays);
        float r = sqrt(u.x) * sun.w, phi = u.y * 6.2831853;
        float3 dir = normalize(L + T * (r * cos(phi)) + B * (r * sin(phi)));
        if (Hit(origin, dir, SunNear(P.z), 100000, true)) hidden += 1;
    }
    rawout[id] = hidden / rays * facing;
}

// The sun's rays up to the full resolution, into the effect image's z: averaged over the level's footprint (sunq.y,
// 4 or 2 of the ray pixels across and down: 4 a whole turn of the pattern, 2 the sharper edges of ULTRA's 4 rays a
// pixel) of about the same depth; a surface facing away from the sun has none (sunray's -1 or 0). With the rays at full resolution
// (scale.x 1) sunray has already decided that for this very pixel, its -1: its own ray pixel is read instead of the
// surface and its normal worked out again (five depth loads).
[numthreads(8, 8, 1)] void sunresolve(uint2 id : SV_DispatchThreadID) {
    if (any(id >= size.xy)) return;
    int2 q = int2(id);
    float4 e = effect[id];
    float z;
    if (scale.x == 1) {
        if (raw.Load(int3(q, 0)) < 0) {
            e.z = 0;
            effect[id] = e;
            return;
        }
        z = viewz(rawdepth(q));
    } else {
        // the ray pixels carry how squarely their surface faces the sun (sunray): not decided again here by this
        // pixel's flat normal, which would bring the triangles' facets back
        float3 P, N;
        if (!Surface(q, P, N)) {
            e.z = 0;
            effect[id] = e;
            return;
        }
        z = P.z;
    }
    float s = float(scale.x);
    int k = sunq.y > 3 ? 4 : 2;
    int2 base = int2(floor((float2(q) + 0.5) / s - 0.5)) - (k / 2 - 1);
    float sum = 0, wsum = 0;
    for (int y = 0; y < k; y++) {
        for (int x = 0; x < k; x++) {
            int2 l = clamp(base + int2(x, y), int2(0, 0), int2(size.zw) - 1);
            float v = raw.Load(int3(l, 0));
            if (v < 0) continue;
            float w = DepthWeight(viewz(rawdepth(int2(l * scale.x + scale.x / 2))), z);
            sum += v * w;
            wsum += w;
        }
    }
    e.z = wsum > 1e-4 ? sum / wsum : 0;
    effect[id] = e;
}

// clean's: the instance's transform (its rows), the triangles; the streamed vertices, written
cbuffer Clean : register(b1) {
    float4 tv[3];
    uint4 tris;  // x: how many
};
RWByteAddressBuffer cleanverts : register(u2);
RWByteAddressBuffer cleannormals : register(u3);  // the smooth normals' table

static const float kFar = 1e6;  // view space units; the courses' scenes reach about 10^4

// the bits, not a compare, for not finite: a compare may be taken as never NaN
bool finite3(float3 v) { return all((asuint(v) & 0x7F800000u) != 0x7F800000u); }
float3 toview(float3 s) {
    float4 h = float4(s, 1);
    return float3(dot(tv[0], h), dot(tv[1], h), dot(tv[2], h));
}
bool place(float3 s, float3 v) { return finite3(s) && finite3(v) && all(abs(v) < kFar); }

void AddNormal(uint3 p, int3 n) {
    uint2 k = NormalKey(p);
    for (uint i = 0; i < kNormalProbes; i++) {
        uint slot = ((k.x + i) & (kNormalSlots - 1)) * 16;
        uint was;
        cleannormals.InterlockedCompareExchange(slot, 0, k.y, was);
        if (was == 0 || was == k.y) {
            cleannormals.InterlockedAdd(slot + 4, uint(n.x));
            cleannormals.InterlockedAdd(slot + 8, uint(n.y));
            cleannormals.InterlockedAdd(slot + 12, uint(n.z));
            return;
        }
    }
    // the table full here: the vertex keeps each triangle's own normal (Locate)
}

[numthreads(128, 1, 1)] void clearnormals(uint id : SV_DispatchThreadID) {
    if (id < kNormalSlots) cleannormals.Store4(id * 16, uint4(0, 0, 0, 0));
}

[numthreads(128, 1, 1)] void clean(uint id : SV_DispatchThreadID) {
    if (id >= tris.x) return;
    uint a = id * 3 * kStride;
    uint3 p[3];
    float3 v[3];
    bool ok = true;
    [unroll] for (uint k = 0; k < 3; k++) {
        p[k] = cleanverts.Load3(a + k * kStride);
        v[k] = toview(asfloat(p[k]));
        ok = place(asfloat(p[k]), v[k]) && ok;
    }
    if (!ok) {
        [unroll] for (uint j = 0; j < 3; j++) cleanverts.Store(a + j * kStride, 0x7FC00000u);
        return;
    }
    // the triangle's unit normal by its winding (the game's meshes wind alike), at each of its vertices
    float3 n = cross(v[1] - v[0], v[2] - v[0]);
    float len = length(n);
    if (!(len > 1e-12)) return;
    int3 ni = int3(round(n / len * kNormalScale));
    [unroll] for (uint j = 0; j < 3; j++) AddNormal(p[j], ni);
}
