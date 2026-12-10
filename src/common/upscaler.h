#pragma once
// EXPERIMENTAL > UPSCALER: the 3D scene drawn smaller and brought up to the render scale by AMD FSR or NVIDIA DLSS,
// EXPERIMENTAL > NEURAL RENDERING: NVIDIA DLSS 5 over the upscaled scene, and EXPERIMENTAL > AMBIENT OCCLUSION and
// REFLECTIONS: screen space lighting over the smaller scene before it is upscaled (upscaler.cpp)
#include <cstdint>
#include <string>

namespace links {

extern uint32_t g_upscaler;          // the mode, an index into the modes UpscalerName names (0 off)
extern uint32_t g_upscaler_quality;  // the quality picked, kept while the upscaler is off (0 native to 4 ultra)
extern uint32_t g_neural;    // DLSS 5's strength, an index into the ones NeuralName names (0 off)
extern uint32_t g_neural_passes;  // DLSS 5 run this many times over, less one (0 to 2)
extern uint32_t g_ambient_occlusion;  // an index into the levels AmbientOcclusionName names (0 off)
extern uint32_t g_rt_occlusion;       // RAY TRACED AO: an index into RtOcclusionName's levels (0 off)
extern uint32_t g_rt_shadows;         // RAY TRACED SHADOWS: an index into RtShadowName's modes (0 off)
extern uint32_t g_reflections;        // an index into the modes ReflectionName names (0 off)
extern uint32_t g_frame_generation;   // FRAME GENERATION: 0 off, 1 FSR's, 2 DLSS's (FrameGenerationName)

// The experimental features (the EXPERIMENTAL menu: the upscalers, DLSS 5, the lighting effects, ray tracing, frame
// generation) on or off: asked at the first start (setup.cpp), changed later in the quick menu. Off, they are all OFF
// and the EXPERIMENTAL menu is left out of the game's menus from the next start. settings.toml: experimental_features,
// and experimental_asked once "Don't ask me again" was ticked.
extern bool g_experimental;
extern bool g_experimental_asked;
// turns them on or off; off sets each of their settings to OFF (UPSCALER QUALITY and NEURAL PASSES are kept)
void SetExperimental(bool on);

uint32_t UpscalerModes();               // how many there are
const char* UpscalerName(uint32_t mode);
// what the mode is doing when it is not simply on: downloading, failed, unsupported; empty when on or off
std::string UpscalerState();

// the menus' two rows over the mode: the upscaler (0 off, 1 FSR, 2 DLSS) and its quality (0 native, 1 quality,
// 2 balanced, 3 performance, 4 ultra performance); a step keeps the other
uint32_t UpscalerTech();
const char* UpscalerTechName();
uint32_t UpscalerQuality();
const char* UpscalerQualityName();  // NATIVE AA for FSR, DLAA for DLSS
void StepUpscalerTech(int dir);
void StepUpscalerQuality(int dir);

uint32_t NeuralModes();
const char* NeuralName(uint32_t mode);
// why DLSS 5 is not running when it is asked for (no upscaler, no files, not this GPU); empty when on or off
std::string NeuralState();
uint32_t NeuralPassModes();  // how many NEURAL PASSES there can be (3)

uint32_t AmbientOcclusionModes();
const char* AmbientOcclusionName(uint32_t mode);
uint32_t ReflectionModes();
const char* ReflectionName(uint32_t mode);
// why AMBIENT OCCLUSION or REFLECTIONS at this mode is not running (no upscaler); empty when it runs or is off
std::string LightingState(uint32_t mode);
// AMBIENT OCCLUSION's: LightingState's, or USING RAY TRACED while RAY TRACED AO is on (which takes its place)
std::string AmbientOcclusionState(uint32_t mode);
uint32_t RtOcclusionModes();
const char* RtOcclusionName(uint32_t mode);
uint32_t RtShadowModes();
const char* RtShadowName(uint32_t mode);
// RAY TRACED AO's and SHADOWS': LightingState's, or why the GPU or the build cannot ray trace
std::string RayTracingState(uint32_t mode);
// how far outside the camera's view, in the course's feet, the game should still draw the course's parts while ray
// tracing runs (0 when not): the rays only meet what is drawn, so a tree just off screen still casts its shadow onto
// what is on screen; any thread
float RayCullMargin();
// while RAY TRACED SHADOWS run and the sun is known: towards the sun in the world (z up, unit length), so the course's
// culling keeps what lies outside the view but shadows into it (course.cpp sub_0014EB00); false otherwise; any thread
bool RaySun(float towards[3]);

// FRAME GENERATION: a frame generated between each two the game draws, by AMD FSR's frame generation or NVIDIA DLSS
// frame generation (with Reflex), from the upscaled scene; the one picked at the start runs that session
uint32_t FrameGenerationModes();
const char* FrameGenerationName(uint32_t mode);
// why it is not running when it is picked (no upscaler, downloading, needs a restart, not this GPU); empty when it
// runs or is off
std::string FrameGenerationState();
// frames are being generated now: twice as many are shown as the game draws (the FPS counter's)
bool FrameGenerationRunning();

// the renderer extension that does it; before the renderer is made (game_info.cpp Window)
void InstallUpscaler();

// The downloads the first start offers (setup.cpp), all of a feature's files at once and before the renderer is
// made, so they run that same start: DLSS (Streamline, DLSS, DLSS frame generation and Reflex, into tools\dlss),
// DLSS 5 (tools\dlss5) and FSR (upscaling and frame generation, tools\fidelityfx). Each on threads of its own, as
// the menus start them; the same files and checks.
enum class Pack { kDlss, kDlss5, kFsr };
struct PackStatus {
    bool running = false, done = false, failed = false;
    float share = 0;  // of its bytes, 0 to 1
};
bool PackNeeded(Pack p);         // some of its files are not there
void PackStart(Pack p);          // its downloads, those not running or done already
uint32_t PackMegabytes(Pack p);  // about how much it downloads
PackStatus PackProgress(Pack p);

}  // namespace links
