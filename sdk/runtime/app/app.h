#pragma once
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace input {
struct Pad;
}

// the host side: window, settings
namespace app {

enum class DisplayMode : uint32_t { Fullscreen, Borderless, Windowed };
inline constexpr uint32_t kFpsCapRefresh = 1;  // fps_cap: the monitor's refresh rate

struct Settings {
    // the monitor the game goes on, its device name (\\.\DISPLAY2); empty is wherever the window is, the primary at
    // first. Read and written under MonitorLock: the render thread reads it each frame.
    std::string monitor;
    DisplayMode display_mode = DisplayMode::Borderless;
    uint32_t width = 0, height = 0;  // 0 is the desktop mode
    uint32_t render_percent = 100;   // of the output height
    uint32_t fps_cap = 60;           // 0 unlimited, kFpsCapRefresh the monitor's refresh rate
    // tenths of a percent of the picture cut off each edge, as a TV's overscan hid the edges the game was drawn for
    // (Links 2004's main menu leaves 2 old pixels at the left edge); 0 shows every pixel, up to 50
    uint32_t overscan = 10;
    bool vsync = true;
    uint32_t aniso = 0;              // 0 as the game asks
    uint32_t anti_aliasing = 0;      // over the finished frame: 0 off, 1 FXAA, 2 SMAA (gpu/aa.h)
    // shadow maps (depth targets drawn without a colour target, at their own size): 0 LOW at render scale, as every
    // target; 1 MEDIUM, 2 HIGH, 3 ULTRA at 4, 6 and 8 host texels per console texel (gpu/d3d12.cpp ShadowScale)
    uint32_t shadow_quality = 0;
    bool ultrawide = true;           // an output wider than 16:9 is filled (DisplayAspect), else 16:9 between bars
    bool custom_textures = true;     // images in textures\replacement\ beside the exe replace the game's
    bool generated_textures = true;  // and those in textures\generated\, packs the game's own tools made on this PC
    bool dump_textures = false;      // each texture once into textures\dumps\ beside the exe
    uint32_t texture_dump_format = 0;  // 0 PNG, 1 DDS
    std::string join_ip;                   // co-op: a host past the LAN the system link search also asks
};

Settings& Get();
void Load();
void Save();
void LogSettings();  // every setting, as the settings file has them
void LogSystem();    // the machine and the settings, at a run's start
void ApplyDisplay();  // any thread
struct Mode {
    uint32_t width, height;
};
// the monitors attached to the desktop, left to right
struct Monitor {
    std::string device;      // \\.\DISPLAYn, as Settings::monitor holds it
    uint32_t width, height;  // its current mode
    bool primary;
    void* handle;            // HMONITOR
};
std::vector<Monitor> Monitors();
std::mutex& MonitorLock();  // around Settings::monitor
void* GameMonitor();         // HMONITOR: Settings::monitor's when it is attached, else the window's
Mode Desktop();
Mode Output();
float RenderScale(uint32_t guest_height);
// the output is 3:2 or wider: the console reports a widescreen TV and the frame is shown 16:9, else 4:3 as on a 4:3 TV
bool Widescreen();
// the shape the frame is shown in: 4:3 without Widescreen, else 16:9, or the output's own when it is wider than 16:9
// and Settings::ultrawide is on. A title widens its 3D cameras to it and keeps its menus and HUD 16:9 in the middle.
float DisplayAspect();

std::filesystem::path ExeDir();
// the game in assets (game_files.cpp): its folder and this executable's xbe, from the extracted files or a disc
// image (.iso), which it mounts as D:; false after telling the player what is missing
struct GameFiles {
    std::filesystem::path dir;
    std::vector<uint8_t> xbe;
};
bool FindGame(GameFiles& game);
// where FindGame found the game's files (the assets folder), empty before it has; with a disc image the files are
// in the image (kernel::MountedDisc)
std::filesystem::path GameDir();
std::string Sha1(const std::vector<uint8_t>& data);  // lower case hex
// the recompiled code, <exe>.dll, built from the game in assets when missing or out of date (game_code.cpp) and
// loaded; false after telling the player why the game cannot start, or when they chose not to start it yet
bool PrepareGameCode(const GameFiles& game);
int Instance();  // --instance N on the command line, 0 without: a second copy on this PC for system link tests
void* Window();  // HWND
// boot splash: GameInfo::splash .bmp or .png beside the exe, up before the game window
bool OpenSplash();        // window thread, at launch; false without one, and the game window opens at once
void SplashFirstFrame();  // the game's first Swap: waits out the splash's minimum, then opens the game window
void CloseSplash();       // window thread
void OpenGameWindow(bool apply = true);  // any thread but the window thread's; returns once the window is up
// relaunched: the previous instance keeps its window up until this one has shown its first frames (handover.cpp)
bool StartHandover();   // window thread, at launch; true: the game window starts hidden
bool HandingOver();
void FinishHandover();  // any thread but the window thread's: opens the game window, lets the old instance go

// held around ImGui: the window thread's messages and the renderer's frame
std::recursive_mutex& UiLock();

// what the game repo defines once
struct Option {  // a setting in the settings file, flag or value
    const char* key;
    bool* flag;
    uint32_t* value;
};
// a draw as the title made it, for a title that reads its own picture (where its menus put their text, say)
struct DrawProbe {
    uint32_t prim, count;         // the console's primitive type, and vertices
    const uint8_t* vertices;      // stream 0's: the first one drawn, or the one index 0 is
    const uint16_t* indices;      // null when the draw is not indexed, and count is then of vertices
    uint32_t stride, position;    // bytes per vertex, and where its position's three floats are
    const float (*constants)[4];  // the vertex shader constants in hardware order: D3D register r is [r + 96]
    uint32_t frame;               // counts the title's presents
    bool depth;                   // a depth buffer is bound: a 3D scene's draw, not a flat menu's
    bool program;                 // drawn by a vertex program, so constants are its; else fixed function
};
struct GameInfo {
    const wchar_t* title;        // window and splash
    const wchar_t* short_title;  // message boxes
    const wchar_t* name;         // window classes, crash dumps, handover event
    const char* log;             // log prefix
    const char* settings;        // settings file beside the exe
    const wchar_t* splash;       // .bmp or .png beside the exe
    const wchar_t* missing;      // message when neither the game files nor a disc image are found
    std::vector<std::pair<const char*, const char*>> images;  // xbe file name, executable name
    std::vector<Option> options;
    // the settings file's toml::table, for what options cannot hold
    void (*load)(const void* table);
    void (*save)(void* table);
    void (*init)();                // after the settings load, before the window and boot
    void (*loaded)();              // image in memory, before its entry runs
    void (*window)(void* hwnd);    // the game window is up, before boot
    // window thread, each message after ImGui's; true returns result instead of the host's handling
    bool (*message)(void* hwnd, uint32_t msg, uintptr_t wp, intptr_t lp, intptr_t* result);
    void (*ui)(double fps);        // each frame inside the ImGui frame, UiLock held
    void (*pad)(int port, input::Pad& pad);  // a polled pad before the game gets it
    void (*rumble)(int port, uint16_t& left, uint16_t& right);
    // the title's thread, each draw (but one indexed from the bound index buffer), before the renderer gets it
    void (*draw)(const DrawProbe& draw);
};
extern const GameInfo kGame;

// sleeps out the rest of the frame for the fps cap
void Pace();

}  // namespace app
