// The round on a PC: the frame rate unlocked (and what moved by the frame because of it: the stick's and the
// D-pad's aiming, the camera's turn, the detail fades), LOD DISTANCE, GRASS DISTANCE, FIELD OF VIEW and SKIP INTRO.
// Moved out of pc_graphics.cpp as they were; the settings are PC GRAPHICS's (game/pc_graphics.h).
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "common/upscaler.h"
#include "core/log.h"
#include "game/pc_graphics.h"
#include "kernel/kernel.h"
#include "xdk/d3d8.h"
#include "xdk/hle.h"

// The round's main loop (0x1F04E0) updates and draws, then waits until two vertical blanks have passed since the
// frame began (0x1F0572..0x1F05A0, BlockUntilVerticalBlank): rounds at 30 FPS on a 60 Hz console. The game moves
// everything by the time a frame took (its clock 0x42AD34 +0x14, from the timer by 0x34C37), so it does not need
// the wait. 0x1F058B, the jump past the wait: taken unless FRAME RATE is ORIGINAL; the frame rate cap paces it then.
bool UnlockGameFps(X86Context&, uint8_t*) { return !links::g_original_fps; }

// Aiming is the exception: the left stick moves the aim by its deflection each frame, so at 60 FPS it moved twice as
// fast. Every stick move ends in one of two functions: 0x125C40 (to the aiming camera's vtable +0x18) and 0x125D30
// (+0x1C), called from the aim states' command handlers (0x210050, 0x215760, 0x2157C0, 0x215E10). Just after their
// dead zone and before the call (0x125D19 and 0x125E09) the stick's x ([esp + 4]) and y ([esp]) are scaled by the
// frame's time over the Xbox's 1/30 s, from the game's own clock (0x42AD34 +0x14, at most 0.1 s). FRAME RATE:
// ORIGINAL keeps them as they are.
namespace {
// the time the frame took, by the game's own clock (0x42AD34 +0x14, at most 0.1 s), 0 before it runs
float FrameTime() {
    uint32_t clock = ::kernel::R32(0x0042AD34);
    if (!clock) return 0.0f;
    uint32_t raw = ::kernel::R32(clock + 0x14);
    float dt;
    std::memcpy(&dt, &raw, 4);
    return dt > 0.0f ? dt : 0.0f;
}

void ScaleStick(X86Context& ctx, int which) {
    if (links::g_original_fps) return;
    uint32_t clock = ::kernel::R32(0x0042AD34);
    if (!clock) return;
    float dt, x, y;
    uint32_t raw = ::kernel::R32(clock + 0x14);
    std::memcpy(&dt, &raw, 4);
    if (!(dt > 0.0f)) return;
    float k = std::min(dt * 30.0f, 3.0f);
    raw = ::kernel::R32(ctx.esp + 4);
    std::memcpy(&x, &raw, 4);
    raw = ::kernel::R32(ctx.esp);
    std::memcpy(&y, &raw, 4);
    static uint32_t logged[2];
    if ((x != 0.0f || y != 0.0f) && logged[which] < 5) {
        logged[which]++;
        LOGR("aim: stick %d move %.3f %.3f, frame %.4f s, scaled by %.2f", which, x, y, dt, k);
    }
    x *= k;
    y *= k;
    std::memcpy(&raw, &x, 4);
    ::kernel::W32(ctx.esp + 4, raw);
    std::memcpy(&raw, &y, 4);
    ::kernel::W32(ctx.esp, raw);
}
}  // namespace
void ScaleAimMove(X86Context& ctx, uint8_t*) { ScaleStick(ctx, 0); }
void ScaleAimMoveTurn(X86Context& ctx, uint8_t*) { ScaleStick(ctx, 1); }

// The cameras behind them (the aiming cameras, vtables 0x3EE5C0 and 0x3EEDF8, the only ones whose moves do anything)
// step their angles by the amount times a constant (0.06) per call, no frame time: that is why the stick needs the
// scale. Their turn (vtable +0x20, 0x136370), reached through 0x125E20 (thiscall (amount), ret 4), is the same: the
// triggers raising and lowering the camera before the shot (COMMAND_CAMHEIGHT_RAISE/LOWER, 0x215820 and 0x215850)
// and the D-pad in the aim view (0x210050, 0.5 a frame) call it every frame they are held. 0x125E20, on entry: the
// amount ([esp + 4]) scaled the same way.
void ScaleCameraTurn(X86Context& ctx, uint8_t*) {
    if (links::g_original_fps) return;
    float dt = FrameTime(), v;
    if (!(dt > 0.0f)) return;
    uint32_t raw = ::kernel::R32(ctx.esp + 4);
    std::memcpy(&v, &raw, 4);
    v *= std::min(dt * 30.0f, 3.0f);
    std::memcpy(&raw, &v, 4);
    ::kernel::W32(ctx.esp + 4, raw);
}

// The objects' level of detail (trees, buildings, the crowd: 0x14F340 and its neighbours, for each object each
// frame): an object at distance d from the camera is at full detail while d <= near x k + bias, fades to its lower
// detail (for trees, a 64 x 64 picture, the imposter) out to far x k + bias, and fades out past that (its LOD entry's
// +0x34, +0x38 and +0xA0; the fade, +0x30, goes from 1, full detail, through 0 to -1, gone, by 1/30 a frame). k is
// 0x434CA0, which the camera's update (0x1254D0, every frame) works out from the camera's aspect and the hole's
// RangeMultiplier (0x434CA4, from the course's settings, CourseSettings Hole<n>, 1 to 5, set as a hole starts by
// 0x1EEB3D). 0x125983, just after it stored k: k times LOD DISTANCE.
// The fades step 1/30 a frame times 0x434CA8 (1, read nowhere else): it becomes the frame's time in 1/30 s, so they
// take as long as on the Xbox at any frame rate.
namespace {
float ReadFloat(uint32_t va) {
    uint32_t raw = ::kernel::R32(va);
    float v;
    std::memcpy(&v, &raw, 4);
    return v;
}
void WriteFloat(uint32_t va, float v) {
    uint32_t raw;
    std::memcpy(&raw, &v, 4);
    ::kernel::W32(va, raw);
}
}  // namespace

void ScaleLodDistance(X86Context&, uint8_t*) {
    constexpr uint32_t kLodScale = 0x00434CA0, kRangeMultiplier = 0x00434CA4, kLodFadeRate = 0x00434CA8;
    float scale = float(std::clamp(links::g_lod_percent, 25u, 1000u)) / 100.0f;
    float game = ReadFloat(kLodScale), range = ReadFloat(kRangeMultiplier), k = game * scale;
    WriteFloat(kLodScale, k);
    float dt = FrameTime();
    WriteFloat(kLodFadeRate, links::g_original_fps || !(dt > 0.0f) ? 1.0f : std::min(dt * 30.0f, 3.0f));
    static bool logged = false;
    if (!logged) {
        logged = true;
        LOGR("lod: the hole's RangeMultiplier is %.2f, detail distance multiplier %.3f, LOD DISTANCE %u%% makes it %.3f",
             range, game, links::g_lod_percent, k);
    }
}

// The course's parts are kept in a tree of nodes, each with a box (min x y z at its +4, max at +0x10), and the
// culling visitors (0x14F1F0 and its neighbours) leave out a node, and all under it, whose box is outside the camera's
// six planes: 0x14EB00, cdecl (planes, count, box), -1 outside, 0 partly inside, 1 inside, which takes each plane's
// distance to the box's min corner and adds the box's size along the plane's normal. Some nodes that only hold other
// nodes never get a box: theirs stays empty, min FLT_MAX and max -FLT_MAX, and the sums overflow to infinities. Whether
// such a node is outside then turns on the camera's angle, not on where it is: as a hole's flyover turns, a node under
// which a whole hillside of trees lies flips from outside to inside, and the hillside appears at once. A box with min
// past max is taken as partly inside, so the nodes under it are tested on their own boxes.
// While ray tracing runs, a node is only outside when it lies further than links::RayCullMargin() beyond a plane (the
// planes are 16 bytes each, a b c d, inside where a x + b y + c z + d is positive; per plane the game takes d at the
// box's min corner and the box's size along the normal, 0x153B20, as here): the rays meet only what the game draws,
// and the trees and the crowd's stands just outside the view cast shadows into it. With RAY TRACED SHADOWS the box is
// tested as its shadow stretches it too (links::RaySun): swept away from the sun as far as a shadow from its top can
// fall, its height (at least a tall tree's) plus some for ground lower than its foot, over the sun's height
// (kTallestCaster, kShadowSlack, kLowSun, kLongestShadow). A tree off to the side whose shadow crosses the view is
// kept; one whose shadow falls away from it, or behind the camera, is left out as the game would. What is drawn outside the view is clipped away, but streamed
// out for the rays all the same.
namespace {
float F32(uint32_t va) {
    uint32_t raw = ::kernel::R32(va);
    float f;
    std::memcpy(&f, &raw, 4);
    return f;
}
}  // namespace
// A node's box holds its ground, not always what stands on it: the trees are objects listed under the node (0x14F1F0
// walks them), and the box can be as low as the ground's bumps. So a box is taken to cast from at least the height of
// a tall tree above its foot.
constexpr float kTallestCaster = 100.0f;   // feet
constexpr float kShadowSlack = 40.0f;      // feet: the ground a shadow lands on may lie this much below a box's foot
constexpr float kLowSun = 0.087f;          // the sine of 5 degrees: the lowest sun a shadow's length is taken at
constexpr float kLongestShadow = 2000.0f;  // feet
X86_EXTERN_FUNC(__imp__sub_0014EB00);
X86_FUNC(sub_0014EB00) {
    uint32_t box = ::kernel::R32(ctx.esp + 0x0C);
    float lo[3], hi[3];
    bool empty = false;
    for (uint32_t i = 0; i < 3; i++) {
        lo[i] = F32(box + 4 * i);
        hi[i] = F32(box + 0x0C + 4 * i);
        empty = empty || !(lo[i] <= hi[i]);
    }
    float margin = links::RayCullMargin();
    if (!empty && margin > 0.0f) {
        uint32_t planes = ::kernel::R32(ctx.esp + 4);
        int32_t count = int32_t(::kernel::R32(ctx.esp + 8));
        // how far the box's shadow may stretch away from the sun (0 without RAY TRACED SHADOWS)
        float sun[3] = {}, sweep = 0.0f;
        bool shadows = links::RaySun(sun);
        if (shadows)
            sweep = std::min((std::max(hi[2] - lo[2], kTallestCaster) + kShadowSlack) / std::max(sun[2], kLowSun),
                             kLongestShadow);
        static float told = 0.0f;
        static bool told_shadows = false;
        if (told != margin || told_shadows != shadows) {
            told = margin;
            told_shadows = shadows;
            if (shadows)
                LOGR("cull: ray tracing: the course's parts are drawn out to %.0f feet beyond the camera's view, and "
                     "wherever their shadows reach into it (the sun %.0f degrees up)",
                     margin, double(std::asin(std::min(sun[2], 1.0f)) * 57.29578f));
            else
                LOGR("cull: ray tracing: the course's parts are drawn out to %.0f feet beyond the camera's view", margin);
        }
        int result = 1;
        for (int32_t p = 0; p < count; p++) {
            uint32_t at = planes + uint32_t(p) * 16;
            float a = F32(at), b = F32(at + 4), c = F32(at + 8), d = F32(at + 12);
            float dist = a * lo[0] + b * lo[1] + c * lo[2] + d;
            float size = std::fabs(a) * (hi[0] - lo[0]) + std::fabs(b) * (hi[1] - lo[1]) + std::fabs(c) * (hi[2] - lo[2]);
            if (dist > size) continue;  // inside this plane, as the game takes it
            float len = std::sqrt(a * a + b * b + c * c);
            // the shadow, from sun to ground, goes along minus the sun's direction: it nears the plane's inside by
            // that much of the normal (the normal unnormalised, as the plane's distances are)
            float toward = -(a * sun[0] + b * sun[1] + c * sun[2]);
            if (dist + size + sweep * std::max(toward, 0.0f) < -margin * len) {
                result = -1;
                break;
            }
            result = 0;
        }
        ::kernel::Return(ctx, uint32_t(result), 0);
        return;
    }
    if (!empty) return __imp__sub_0014EB00(ctx, base);
    static bool logged = false;
    if (!logged) {
        logged = true;
        LOGR("cull: a node with an empty box is tested on what is under it, not left out by the camera's angle");
    }
    ::kernel::Return(ctx, 0, 0);
}

// Each object the nodes hold is then tested on its own, by its bounding sphere: 0x14EA80, cdecl (planes, count,
// sphere: centre x y z, radius), -1 outside, 0 partly inside, 1 inside; each plane's distance to the centre (0x153B00)
// against the radius. The meshes are tested again as they are drawn (0x17FD40, against the planes at 0x498C48, through
// 0x14EB90), so a tree whose node is kept still drops out as soon as its sphere leaves the view. While ray tracing runs
// the sphere gets the same margin and, with RAY TRACED SHADOWS, the same sweep away from the sun as the nodes' boxes:
// as far as a shadow from the sphere's top falls (its diameter, plus kShadowSlack, over the sun's height).
X86_EXTERN_FUNC(__imp__sub_0014EA80);
X86_FUNC(sub_0014EA80) {
    float margin = links::RayCullMargin();
    if (!(margin > 0.0f)) return __imp__sub_0014EA80(ctx, base);
    uint32_t planes = ::kernel::R32(ctx.esp + 4);
    int32_t count = int32_t(::kernel::R32(ctx.esp + 8));
    uint32_t sphere = ::kernel::R32(ctx.esp + 0x0C);
    float c[3] = {F32(sphere), F32(sphere + 4), F32(sphere + 8)}, r = F32(sphere + 0x0C);
    float sun[3] = {}, sweep = 0.0f;
    if (links::RaySun(sun))
        sweep = std::min((2.0f * std::max(r, 0.0f) + kShadowSlack) / std::max(sun[2], kLowSun), kLongestShadow);
    int result = 1;
    for (int32_t p = 0; p < count; p++) {
        uint32_t at = planes + uint32_t(p) * 16;
        float a = F32(at), b = F32(at + 4), cz = F32(at + 8), d = F32(at + 12);
        float dist = a * c[0] + b * c[1] + cz * c[2] + d;
        if (dist - r >= 0.0f) continue;  // inside this plane, as the game takes it
        float len = std::sqrt(a * a + b * b + cz * cz);
        float toward = -(a * sun[0] + b * sun[1] + cz * sun[2]);
        if (dist + r + sweep * std::max(toward, 0.0f) < -margin * len) {
            result = -1;
            break;
        }
        result = 0;
    }
    static bool told = false;
    if (!told) {
        told = true;
        LOGR("cull: ray tracing: the course's objects (trees, by their spheres) get the same margin and shadow reach");
    }
    ::kernel::Return(ctx, uint32_t(result), 0);
}

// The 3D grass (the "VolumeGrass" pass, 0x171730): each frame the terrain's triangles inside a sphere are gathered
// (the gatherer at 0x14BB60, its triangle test 0x14DEF0) and drawn again in the grass material's own way. The sphere
// lies ahead of the camera: its centre is the camera's position plus its direction times 27 and its radius 27 (both
// read from 0x3F1C64, at 0x17195A and 0x1719D7), so the grass ends about 54 units ahead. Just after each of the two
// reads (0x171962, 0x1719DF) ScaleGrassSphere makes xmm0 27 times GRASS DISTANCE: the sphere reaches that much further.
// The gatherer keeps its indices in one index buffer made at boot (0x14BB20: 0x1B58 bytes, 3500 indices) and stops
// at 0xDA9 of them (0x14E4A3); a bigger sphere holds up to the square of GRASS DISTANCE as many triangles. The buffer
// is made for the largest choice (GrowGrassIndices) and the stop moves with it (GrassIndexRoom; the grass draws each
// piece's indices with a 32 bit count, 0x170830, so more than 65535 of them is fine). It also holds up to 31 meshes
// (0x14E462: the terrain pieces the triangles come from, in a fixed array inside the gatherer on the pass's stack),
// which cannot grow: GrassMeshesFull logs reaching it, past which the grass leaves out the pieces it could not hold.
// EXTREME (5X) reaches about 270 units ahead; if the log shows the pieces or the indices running out there, the far
// grass is patchy, and the step below is the furthest that stays whole.
namespace {
constexpr uint32_t kGrassIndexBytes = 0x1B58;  // the game's buffer, 3500 indices
constexpr uint32_t kGrassIndexScale = 25;      // the area of the largest GRASS DISTANCE, 5X
constexpr uint32_t kGrassMaxPercent = 500;
}  // namespace
void ScaleGrassSphere(X86Context& ctx, uint8_t*) {
    if (links::g_grass_percent != 100)
        ctx.xmm[0].f[0] *= float(std::clamp(links::g_grass_percent, 50u, kGrassMaxPercent)) / 100.0f;
}

// 0x14BB2D, the call making the gatherer's index buffer: [esp] its size in bytes
void GrowGrassIndices(X86Context& ctx, uint8_t*) {
    if (::kernel::R32(ctx.esp) != kGrassIndexBytes) return;
    ::kernel::W32(ctx.esp, kGrassIndexBytes * kGrassIndexScale);
    LOGR("grass: room for %u indices, the game had %u", kGrassIndexBytes * kGrassIndexScale / 2, kGrassIndexBytes / 2);
}

// 0x14E4A3, before a triangle's three indices go in (esi the gatherer, its index count at +0x1A0): true adds them
// (0x14E4AF) while the bigger buffer has room; false leaves the game's own stop at 0xDA9
bool GrassIndexRoom(X86Context& ctx, uint8_t*) {
    if (links::g_grass_percent == 100) return false;
    if (::kernel::R32(ctx.esi + 0x1A0) + 3 <= kGrassIndexBytes * kGrassIndexScale / 2) return true;
    static int logged = 0;
    if (logged < 5) {
        logged++;
        LOGR("grass: the gatherer's indices are full (%u, GRASS DISTANCE %u%%): the far grass leaves out triangles",
             ::kernel::R32(ctx.esi + 0x1A0), links::g_grass_percent);
    }
    return false;
}

// The pass's draws (0x171A34 to 0x171A8E: for each gathered piece, its material set, 0x170600 and 0x170760, the draw,
// 0x170830, and the material undone, 0x170620) marked in the GPU state (State::title_mark 1), for the lighting
// effects (common/upscaler.cpp: the ray traced ones leave the blades out, and give them no occlusion of their own).
// The render thread takes the mark with each draw, as it does the rest of the state.
void GrassDrawsBegin(X86Context&, uint8_t*) {
    std::lock_guard lock(d3d::Lock());
    d3d::State().title_mark = 1;
}
void GrassDrawsEnd(X86Context&, uint8_t*) {
    std::lock_guard lock(d3d::Lock());
    d3d::State().title_mark = 0;
}

// 0x14E462, before a new mesh's entry (esi the gatherer, its mesh count at +0x1C, at most 31)
void GrassMeshesFull(X86Context& ctx, uint8_t*) {
    static int logged = 0;
    if (::kernel::R32(ctx.esi + 0x1C) == 0x1F && logged < 5) {
        logged++;
        LOGR("grass: the gatherer is full at 31 terrain pieces (%u indices, GRASS DISTANCE %u%%)",
             ::kernel::R32(ctx.esi + 0x1A0), links::g_grass_percent);
    }
}

// SKIP INTRO. The boot shows LegalScreen1 from the game's start-up (0x37ACE), then a thread (0x36BB7) waits about five
// seconds (0x1356 ms) after each legal screen and shows the next (LegalScreen2, LegalScreen3), then ShortLoad, the
// loading screen; plays the Microsoft Game Studios and XSN Sports logo movies (MGSShortL, XSNShortL, through the movie
// player 0x455228's 0x803E0, which plays one to its end); then, the first time, the Links logo without the start
// button, the intro and the PRESS START loop (linksaniwoutstbtn, linksintro, startbtnloop), else the Links logo with
// the start button (linksaniwstbtn). The PRESS START screen then loops logoloop, and START there (0x7FC90) plays the
// intro unless the boot did (the byte 0x4552FC), then opens the main menu.
// With SKIP INTRO on, the hooks go from the start straight to ShortLoad and from there to the end of the boot's
// movies, with the intro marked as played: the boot goes from the loading screen to PRESS START, which stays (START
// there is how the game picks the player's controller), and START goes to the main menu.
namespace {
constexpr uint32_t kIntroPlayed = 0x004552FC;  // byte: the boot played the intro, so START does not
}  // namespace

// 0x37BD0, about to show LegalScreen1: on true it is left out (to 0x37BDB, where the time it was shown is noted)
bool SkipLegalScreen(X86Context&, uint8_t*) { return links::g_skip_intro; }

// FIELD OF VIEW. A 3D camera sets its projection with 0x1826F0 (thiscall (field of view up and down in radians, aspect,
// near, far, flag)): it keeps the four at +0x0C and +0x190, builds the matrix (D3DXMatrixPerspectiveFovLH) and the
// frustum its objects are culled by (0x1823C0), both from the field of view it loads at 0x182700 ([esp + 0x0C] there).
// That one is widened, by its tangent so 1.5X shows 1.5 times as much each way at the same distance, as if the camera
// stood further back; the one the camera keeps stays the game's own, so nothing that reads it back widens twice.
void CameraFieldOfView(X86Context& ctx, uint8_t*) {
    if (links::g_fov_percent <= 100) return;
    float* fov = static_cast<float*>(::kernel::HostPtr(ctx.esp + 0x0C));
    if (!(*fov > 0.01f) || !(*fov < 3.0f)) return;
    float wide = 2.0f * std::atan(std::tan(*fov * 0.5f) * float(std::min(links::g_fov_percent, 200u)) / 100.0f);
    if (wide > 0.01f && wide < 3.0f) *fov = wide;
}

// 0x36BD2, the boot thread just started: on true, past the three waits and LegalScreen2 and 3, to ShortLoad (0x36C4E)
bool SkipLegalScreens(X86Context&, uint8_t*) {
    if (links::g_skip_intro) LOGR("boot: SKIP INTRO, the legal screens, logo movies and intro are left out");
    return links::g_skip_intro;
}

// 0x36CA7, the boot's movies about to play: on true, past all of them (to 0x36DB0, which frees the movie name's
// CString, made just before here, and ends the thread), the intro marked as played. The frame's unwind state, which
// the skipped code sets to 1 as the CString is made, is set too.
bool SkipBootMovies(X86Context& ctx, uint8_t*) {
    if (!links::g_skip_intro) return false;
    *static_cast<uint8_t*>(::kernel::HostPtr(ctx.ebp - 4)) = 1;
    *static_cast<uint8_t*>(::kernel::HostPtr(kIntroPlayed)) = 1;
    return true;
}

// The D-pad, which aims before the shot (idlehuman.cm: COMMAND_AIM_TURNLEFT/RIGHT, MOVEFORWARD/BACKWARD), comes to
// the aim marker's turn (0x208B40) and move (0x208AA0) once a frame while held: thiscall (event, direction), ret 8,
// the event's state at +0x10 (1 pressed, 2 held, else released). Each call steps the marker by the direction ([esp +
// 8], a float, +1 or -1) times an amount that grows with how long the button has been held, by the game clock (the
// held time's share of its most, the aim's +0x138 for a move and +0x13C for a turn, scaled, plus a least step: 0x206C50
// on the green, 0x208A00 off it). So a frame was a step, and the marker moved faster the higher the frame rate.
// The aim's thunks 0x215F10 and 0x215F20 jump to them, and the recompiler folds each body into its thunk, so the
// overrides go on the thunks (same arguments: the jump leaves the stack as the call made it; the thunk's this + 0x10,
// plus 0x9AA8, is the aim's).
// A held call's direction is scaled by the frame's time over the Xbox's 1/30 s: every frame steps, by its share of an
// Xbox frame's step, so the marker moves as fast as on the Xbox and moves on every frame. That matters on the green:
// the putting line hides while the marker moves and shows again as soon as a frame does not move it. Holding calls
// back to the Xbox's rate (and the calls between made steps of nothing) moved it at the right speed, but it stood
// still on the frames between, and above about 60 FPS the line came back on them: it flickered as you aimed. Presses
// and releases go through as they are; FRAME RATE: ORIGINAL leaves every call as it is.
namespace {
void ScaleDpad(X86Context& ctx) {
    if (links::g_original_fps) return;
    uint32_t event = ::kernel::R32(ctx.esp + 4);
    uint32_t state = event ? ::kernel::R32(event + 0x10) : 0;
    if (state != 2) return;
    uint32_t raw = ::kernel::R32(ctx.esp + 8);
    float direction;
    std::memcpy(&direction, &raw, 4);
    direction *= FrameTime() * 30.0f;
    std::memcpy(&raw, &direction, 4);
    ::kernel::W32(ctx.esp + 8, raw);
}
}  // namespace
X86_EXTERN_FUNC(__imp__sub_00215F10);
X86_FUNC(sub_00215F10) {
    ScaleDpad(ctx);
    __imp__sub_00215F10(ctx, base);
}
X86_EXTERN_FUNC(__imp__sub_00215F20);
X86_FUNC(sub_00215F20) {
    ScaleDpad(ctx);
    __imp__sub_00215F20(ctx, base);
}
