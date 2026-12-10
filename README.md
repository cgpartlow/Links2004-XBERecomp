# Links 2004 - XBE Recomp

An unofficial native PC port of the original Xbox version of Links 2004, made with static recompilation and built as a 64-bit Windows executable. The game's x86 code is translated to C++ ahead of time. The Xbox kernel, Direct3D, DirectSound, XACT and XNet calls are implemented on Windows. Everything is drawn with Direct3D 12 and played through XAudio2.

This port was created with the [Xbox XBE Recomp](https://github.com/TGP482/XboxXBE-Recomp) tool by TGP482.

> [!NOTE]
> This project does not include any game assets or game code. You must provide the files from your own legally acquired copy of the game to install or build. The recompiled code is built on your PC from your own copy.

## Installation
The latest version can be downloaded from the [Releases](../../releases) page.

1. Extract the zip anywhere you like.
2. Put your game files in the `assets` folder. This can be a disc image (`.iso`), or the extracted data files with `default.xbe` and the game's folders beside it.
3. Run `Links2004.exe`. The first start compiles the game's code for your PC behind a progress window. This only happens once.

### Which version of the game you need
The port is made from the **North American (NTSC-U) release** of Links 2004 for the original Xbox:

| | |
|---|---|
| Region | North America (NTSC-U) |
| Title ID | MS-005D (`4D53005D`) |
| `default.xbe` version | 1, dated 2003-10-10 |
| `default.xbe` SHA-1 | `c679f2c6cb9c90c93e0727d4a258808ee517a756` |

To check extracted files, run `certutil -hashfile default.xbe SHA1` in the folder with your `default.xbe`. The game checks it too, for an `.iso` as well: with any other release (another region or version), it says so and asks before starting, as it will most likely crash.

## Features
### Quick Menu
Press **F1**, or **Back + Start** on a controller, at any time. The quick menu has the port's settings on its DISPLAY, GRAPHICS and EXPERIMENTAL pages (the same ones as the PC GRAPHICS and EXPERIMENTAL menus below, plus ULTRAWIDE, and the switch that turns the experimental features on or off) and the keyboard's and mouse's keys on its CONTROLS page. A controller, the keyboard or the mouse works it, and every change is saved at once.

### Keyboard and Mouse
The whole game can be played without a controller. The keyboard and mouse act as controller 1, beside a real one if it is plugged in.

| Action | Xbox controller | Keyboard and mouse |
|---|---|---|
| Swing | Left stick down, then up | Hold left click, pull the mouse back, then push it forward |
| Draw and fade | Left stick left or right while swinging | Drift the mouse sideways while swinging |
| Menus, aim marker | D-pad | Arrow keys or W A S D |
| Select, aim marker view | A | Enter or Space |
| Back, shot type (hold), mulligan | B | Backspace or right click |
| Top view, replay | X | F |
| Y | Y | R |
| Change club | Triggers | Q and E |
| White, Black | White, Black | Z, C |
| Ball spin | Right stick | I J K L |
| Putting grid | Left stick click | G |
| Pause | Start | Esc or P |
| Back button | Back | Tab |
| Quick menu | Back + Start | F1 |

In the game's menus the mouse points and clicks: move over an item to select it, left click to choose it, and right click to go back. On the name entry screen you can simply type the name on your keyboard, with Backspace to delete. Enter presses the selected on-screen key, such as Done, and Esc goes back. On a row with a value, such as a setting or a volume slider, click the value's left or right side to change it, or turn the mouse wheel over the row. While the keyboard and mouse are the last thing you used, the game's button prompts show your keys instead of the controller's buttons, such as `[ENT]SELECT [BKS]BACK`. They switch back as soon as you touch a controller.

Every key can be changed on the quick menu's CONTROLS page: select a key, press Enter (or A), then press the new key. Each action has a key and an alternate. **MOUSE SWING SENSITIVITY** sets how far the mouse travels for a full swing, and **KEYBOARD AND MOUSE: OFF** leaves the game to the controllers.

### PC GRAPHICS Menu
The port's settings are in the game's own menus, under **Options > Graphics > PC GRAPHICS**, from the main menu or the pause menu during a round. Left and Right (or A) change the selected setting, and every change is saved at once. The list scrolls, with the game's own scroll arrows.

| Setting | What it does |
|---|---|
| **Monitor** | The monitor the game shows on, numbered left to right as Windows places them. |
| **Display** | Fullscreen, Borderless (default) or Windowed. |
| **Resolution** | Any of the monitor's resolutions, defaulting to the desktop's instead of the original 640x480. |
| **Frame Rate** | 30, 60 (default), the monitor's refresh rate, 120, 144, 165, 240 or Unlimited, for the menus and rounds alike. **Original** plays as the Xbox did: menus at 60 and rounds at 30. |
| **FPS Counter** | Shows the frame rate in the top left corner. |
| **V-Sync** | On by default. |
| **Overscan** | Trims a little from each edge of the picture, as a TV did. The game was drawn with that in mind, and some main menu course pictures leave a stray column at the left edge without it. |
| **Render Scale** | Renders the game at 0.5x to 2x the output resolution, for supersampling or for speed. |
| **Anti-Aliasing** | Off, FXAA or SMAA, over the finished frame. SMAA keeps text and fine detail sharper. |
| **Texture Filter** | Forces 2x to 16x anisotropic filtering on all textures. |
| **Upscaled UI** | Turns the upscaled menus, HUD and fonts on or off at any time (see Upscaled UI below). Reads NOT BUILT until they are built. |
| **Build Upscaled UI** | Asks first, then closes the game, builds the upscaled menus, HUD and fonts from your own copy of the game, and starts the game again. |
| **Shadows** | Low (default), Medium, High or Ultra: sharper shadow edges on the golfer, the trees and the ground. Ultra uses up to about 1 GB of video memory; Medium suits the Steam Deck. The course's shadows come back after a change by the next hole at the latest. |
| **LOD Distance** | How far away objects keep their full detail and stay drawn, for less pop-in: Low (the original), Medium, High, Very High or Ultra, 1.5x to 4x the original distance. |
| **Grass Distance** | How far ahead the 3D grass reaches: Low (the original), Medium, High, Ultra or Extreme, 1.5x to 5x the original distance. Extreme costs some CPU time. |
| **Field of View** | Widens what the camera sees on the course, up to 1.5x the original, as if it stood further back. Handy on ultrawide displays. Takes effect from the next camera change. |
| **Smooth Animation** | On by default. Some of the game's animations (the golfers' reactions, the crowd) step at 30 FPS; this makes them move smoothly at any frame rate. |
| **Skip Intro** | Starts the game at PRESS START, leaving out the legal screens, the logo movies and the intro. |

### Upscaled UI
The menus, HUD and fonts can be upscaled 4x for sharp text and art at high resolutions. **PC GRAPHICS > BUILD UPSCALED UI** closes the game, builds them on your own PC from your own copy of the game, and starts the game again; **UPSCALED UI** turns them on or off at any time. Nothing of the game's is shared or downloaded.
- The menu art goes through [HDcube4Digital](https://github.com/Venomalia/HDcube) by Venomalia, a model made for compressed game textures, run by [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN). Both are downloaded the first time you build (about 110 MB, into `tools\realesrgan`).
- The text is drawn fresh from real typefaces, including **Blue Highway Bold**, the menus' own font, from the `fonts` folder.
- Building needs a GPU with Vulkan support. If you built the upscaled UI with an earlier version, build it again for the latest art and text.

### Experimental
Newer PC graphics features are under **Options > Graphics > EXPERIMENTAL**. They are optional: the first start asks whether you want them, and the quick menu (F1) turns them on or off at any time. With them off, the game plays as it was and the EXPERIMENTAL menu is hidden.

| Setting | What it does |
|---|---|
| **Upscaler** | AMD FSR or NVIDIA DLSS: the 3D course is drawn at a lower resolution and upscaled, for higher frame rates. **Upscaler Quality** picks how much (Native, Quality, Balanced, Performance or Ultra Performance); Native (FSR Native AA or DLAA) keeps the full resolution and gives sharp, stable anti-aliasing. The menus and HUD stay at full resolution. |
| **Neural Rendering** | NVIDIA DLSS 5 relights the course (Low, Medium or High), with **Neural Passes** to run it more than once for a stronger look. Very demanding. |
| **Ambient Occlusion** | Soft shading in the nooks and corners of the course, worked out from the screen. |
| **Ray Traced AO** | The same shading done with ray tracing, so it also comes from things off screen. Takes Ambient Occlusion's place. |
| **Ray Traced Shadows** | Real sun shadows from the trees, buildings and golfer across the whole course, in place of the game's baked shadows. |
| **Reflections** | The water reflects the course around it. |
| **Frame Generation** | FSR or DLSS frame generation: a frame between each two the game draws, for about twice the frames shown. |

All of them need an Upscaler mode on. The ray tracing levels go from Low (fastest, softest) to Ultra (sharpest); **Show** draws the effect on its own, to see what it does.

**Hardware:**
- FSR and the screen space effects run on any DirectX 12 GPU.
- DLSS needs an NVIDIA RTX GPU, and DLSS Frame Generation an RTX 40 or 50 series GPU with Windows' Hardware-accelerated GPU scheduling on.
- Ray tracing needs DirectX Raytracing 1.1: NVIDIA RTX 20, AMD RX 6000, Intel Arc or newer.
- DLSS 5 is made for NVIDIA RTX 50 series GPUs. On older RTX cards it runs through a community-patched model, at your own risk.

**Downloads:** nothing of AMD's or NVIDIA's is included with the port. The first start offers to download what the features need (DLSS, FSR, and DLSS 5 if you tick it) from AMD's and NVIDIA's own GitHub releases (DLSS 5 from the [SmarterGamers DLSS5 Swapper](https://github.com/SmarterGamers/SmarterGamers-DLSS5-Swapper) repository). Every file is checked before it is used, and kept in the `tools` folder beside the exe with its license. Anything you skip is downloaded the first time you pick it in the menu. DLSS starts from the next start after its download.

**Tips:**
- With an Upscaler on, leave **Render Scale** at 1x: the upscaler brings the course up to your display's resolution.
- With Frame Generation on, the frame rate cap and V-Sync apply to the frames the game draws, so twice as many are shown. For the smoothest motion, cap the frame rate at half your monitor's refresh rate.

### Graphics
- **Widescreen**: The course is drawn in the proportions of a 16:9 screen. The Xbox only did that with its HDTV cable, and with any other cable it drew the course a little too wide.
- **Ultrawide**: On a display wider than 16:9 (21:9, 32:9), the course fills the screen and shows more at the sides, with the HUD at the screen's edges. The menus and movies stay 16:9 in the middle, with black either side, as the menus' art was not made to be seen past 16:9. Set `ultrawide = false` in the settings file for 16:9 with black bars instead.
- **Shader Cache**: Shaders are compiled once and kept beside the exe, and the release's `shaders.list` lets the game compile the ones it needs in the background while it boots, so even the first round plays without stutter.
- **No Pop-In on Distant Hills**: Fixes an original game bug where whole hillsides of trees could suddenly appear as the camera turned, most noticeably during a hole's flyover.
- **Clean Golfer Shadows**: The golfer's own shadows fall smoothly across their clothes, without dark blocks that flicker as they move.
- **Higher Frame Rates**: Rounds run past the Xbox's 30 FPS, with aiming, the camera and D-pad aiming kept at the original speed. As on the Xbox, the putting line hides while you move the aim marker.
- **Widescreen Menu Backgrounds**: The PC GRAPHICS and EXPERIMENTAL screens have the Graphics menu's widescreen bars during a round.
- **Texture Replacement**: Replaces the game's textures with `.dds` or `.png` images in the `textures\replacement` folder beside the exe.
- **Texture Dumping**: Saves every texture the game uses into `textures\dumps` beside the exe, as PNG or DDS.

### Audio
- **Custom Soundtracks**: The Xbox let you rip CDs to the hard drive and play them in games. Here, put folders of music in the `soundtracks` folder beside the exe. Each folder becomes a soundtrack, and loose files become one called "Music". MP3, WMA, M4A, AAC, FLAC and WAV are supported. New songs are converted when the game starts, with a progress window. They then show up in the game's Sound options under Soundtracks.

### Multiplayer
- **System Link**: LAN play between PCs, as with linked consoles.
- **Direct Connect**: System Link over the internet. **Multiplayer > DIRECT CONNECT** takes the host's public IP address, and a port if they chose one, picked digit by digit with the D-pad or typed on the keyboard (Ctrl+V pastes one), then goes into System Link, whose search finds the host's game there. The host forwards UDP 1000-1001 and TCP 1002 on their router to their PC, or a port of their choice and the two after it to 1000-1002, then creates a System Link game.
- **Xbox Live**: The original service is gone. The sign-in menu stays where it is, and B goes back.

### Input
- **Controller**: Xbox, PlayStation and Switch controllers, with hot plugging and rumble. Pushed mostly straight in one direction, a stick at the edge of its round gate counts as fully pushed, so a full backswing is reached as it was on the Xbox's controller.
- **Steam**: Steam Input can interfere with the controls if Steam is open in desktop mode and the game hasn't been added to Steam.
- **Quit from the Main Menu**: B on the main menu asks "Are you sure you want to quit?" and closes the game on YES.

### Downloadable Courses
- **Xbox Live Content**: The courses once sold on Xbox Live (Kapalua Plantation, Gallery Golf Club and O.M. Directors Cut) work if you have them. Put your downloaded content anywhere in the `assets` folder, such as a content installer disc's files or a `TDATA\4d53005d\$c` folder copied off a console, and the game installs it when it starts. Content from any console works, as long as the files are unchanged. The courses are not included with the port.

### Miscellaneous
- **Long Play Sessions**: The game has more memory than the Xbox could give it, so it no longer runs out and restarts after a few hours of play.
- **Boot Splash**: Place a `splash.png` (or `.bmp`) beside the exe to display a splash screen at launch.

## Settings
Settings are kept in `settings.toml` beside the exe. It is written on the first start, and you can edit it while the game is closed.

| Setting | Values |
|---|---|
| `monitor` | the monitor's device name (`\\.\DISPLAY2`), `""` for the primary |
| `display_mode` | `"fullscreen"`, `"borderless"`, `"windowed"` |
| `width`, `height` | output resolution, `0` for your desktop's |
| `render_percent` | render resolution, percent of the output (`50` to `200`) |
| `fps_cap` | frame rate cap, `0` for none, `1` for the monitor's refresh rate (default `60`) |
| `original_frame_rate` | `true` plays as the Xbox did: menus at 60 FPS, rounds at 30 |
| `fps_counter` | `true` or `false` |
| `vsync` | `true` or `false` |
| `ultrawide` | `true` fills a display wider than 16:9 (default), `false` keeps 16:9 between black bars |
| `overscan` | tenths of a percent trimmed from each edge, `0` to `50` (default `10`) |
| `anti_aliasing` | `"off"`, `"fxaa"` or `"smaa"` |
| `upscaler` | `0` off, `1` FSR Native AA, `2` FSR Quality, `3` FSR Balanced, `4` FSR Performance, `5` FSR Ultra Performance, `6` DLAA, `7` DLSS Quality, `8` DLSS Balanced, `9` DLSS Performance, `10` DLSS Ultra Performance |
| `upscaler_quality` | `0` native, `1` quality, `2` balanced, `3` performance, `4` ultra performance: the one kept while `upscaler` is `0`; otherwise `upscaler` holds it |
| `neural_rendering` | `0` off, `1` low, `2` medium, `3` high (DLSS 5, needs an `upscaler` mode) |
| `neural_passes` | `0` one pass, `1` two, `2` three |
| `ambient_occlusion` | `0` off, `1` low, `2` high, `3` show (needs an `upscaler` mode) |
| `rt_ambient_occlusion` | `0` off, `1` low, `2` medium, `3` high, `4` ultra, `5` show (needs an `upscaler` mode and DirectX Raytracing 1.1) |
| `rt_shadows` | `0` off, `1` low, `2` medium, `3` high, `4` ultra, `5` show (the same needs) |
| `reflections` | `0` off, `1` water, `2` show water (needs an `upscaler` mode) |
| `frame_generation` | `0` off, `1` FSR, `2` DLSS (needs an `upscaler` mode; either can be switched while the game runs) |
| `downloads_offered` | `true` once the first start's downloads finished or were not to be asked again (set it to `false` to see them offered again) |
| `experimental_features` | `true` (default) or `false`: the experimental features and the EXPERIMENTAL menu |
| `experimental_asked` | `true` once the first start's window was told not to ask again (set it to `false` to see it again) |
| `anisotropic_filtering` | `0` (as the game asks), `2`, `4`, `8` or `16` |
| `shadow_quality` | `"low"` (default), `"medium"`, `"high"` or `"ultra"` |
| `lod_distance` | percent of the game's detail distances: `100` (Low), `150` (Medium), `200` (High), `300` (Very High) or `400` (Ultra) |
| `grass_distance` | percent of the game's grass distance: `100` (Low), `150` (Medium), `200` (High), `300` (Ultra) or `500` (Extreme) |
| `skip_intro` | `true` starts at PRESS START |
| `keyboard_mouse` | `true` or `false`: the keyboard and mouse play as controller 1 |
| `mouse_swing_sensitivity` | `1` to `10` (default `5`): higher needs less mouse travel for a full swing |
| `[keys]` | each action's keys, such as `a = ["Enter", "Space"]`; easiest to change on the quick menu's CONTROLS page |
| `smooth_animation` | `true` (default) or `false` |
| `field_of_view` | percent of the game's field of view: `100`, `110`, `120`, `130`, `140` or `150` |
| `custom_textures` | `true` or `false`: images in `textures\replacement` |
| `generated_textures` | `true` or `false`: images in `textures\generated`, such as the upscaled UI |
| `dump_textures` | `true` or `false` |
| `texture_dump_format` | `0` PNG, `1` DDS |
| `join_ip` | the Direct Connect host, `"ip"` or `"ip:port"` (a host name also works here), that the System Link search also asks |

## System Requirements
### Minimum
- **OS**: Windows 10 64-bit
- **CPU**: Intel Core i3, i5 or i7 (first generation, 2008) or AMD FX (2011), or anything newer
- **GPU** with support for Direct3D 12

## Building
### 1. Clone the Repository
Clone this repository using [Git](https://git-scm.com/).
```
git clone https://github.com/<your-account>/Links2004-XBERecomp.git
```

### 2. Add the Required Game Files
Place your extracted game data files in the `assets` folder. `default.xbe` must be there, with the game's folders beside it.

> [!NOTE]
> Building does not support the ISO format, so the files must be extracted. ISOs only work for playing.

### 3. Install Dependencies
Install [Visual Studio 2022](https://visualstudio.microsoft.com/downloads/) and select the following:
- Desktop development with C++
- C++ Clang tools for Windows
- C++ CMake tools for Windows

> [!TIP]
> `build.bat` offers to install the Clang and CMake components for you if they are missing.

### 4. Build the Project
- Run `build.bat`. The first build recompiles the entire game and takes a while. It also downloads NVIDIA's NGX library and headers (DLSS SDK 310.9.16, from NVIDIA's GitHub, checked by SHA-256) into the build folder, for running DLSS 5 without Streamline; without an internet connection the game builds without that. It downloads Microsoft's DirectX Shader Compiler (DXC 1.8.2407, from its GitHub release, checked by SHA-256) into the build folder too, to compile the ray traced effects' shaders; without it the game builds without ray tracing.
- When it finishes, run `out\build\release\Links2004.exe`.

### Making a Release
Run `release.bat`, which needs [7-Zip](https://www.7-zip.org). It writes `Links2004-XBERecomp.zip`, containing the executable, the bundled compiler, an empty `assets` folder and, if you have played with this build, the `shaders.list` from beside the exe. It contains no game files and no game code. To give a release the most complete `shaders.list`, play through the menus and a few holes on a few courses before running it.

## Repository Layout
- `src/game`: the hooks that replace or patch the game's functions: the PC GRAPHICS and EXPERIMENTAL menus, the string table and button prompts (`pc_graphics.cpp`), the round's frame rate, aiming, detail, grass, field of view and SKIP INTRO (`course.cpp`), typing a name (`name_entry.cpp`), and the game's start-up, memory and downloadable content (`hooks.cpp`).
- `src/common`: the game's description for the runtime, the custom soundtrack support, the UI upscaler (`ui_upscale.cpp`, with `zip_read.cpp` for the game's packs) the Direct Connect window (`direct_connect.cpp`), the keyboard and mouse controls (`pc_controls.cpp`), the mouse in the game's menus (`menu_mouse.cpp`), the quick menu (`quick_menu.cpp`), the font they share (`ui_font.cpp`), the downloadable courses from assets (`dlc.cpp`), the upscalers and lighting effects (`upscaler.cpp`) and the ray tracing over the captured scene (`raytrace.cpp`, its shaders in `raytrace.hlsl`).
- `fonts`: the typeface the upscaled UI draws its menu text from, with its licence (`fonts/README.md`).
- `config/game.toml`: the recompiler's config, with function and data addresses in the game's executable.
- `sdk`: the Xbox XBE Recomp recompiler and runtime, with the changes this port needed, among them the shader cache and precompile list (`sdk/runtime/gpu/shader_warm.cpp`).

## Credits
- [TGP482](https://github.com/TGP482) for [Xbox XBE Recomp](https://github.com/TGP482/XboxXBE-Recomp), the recompiler and runtime this port is built on.
- [XenonRecomp](https://github.com/hedge-dev/XenonRecomp) for the overridable function layout and instruction hooks.
- [SMAA](https://github.com/iryoku/smaa) by Jorge Jimenez et al. for the SMAA anti-aliasing.
- [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN) by Xintao Wang et al. and [HDcube](https://github.com/Venomalia/HDcube) by Venomalia for the upscaled UI. They are downloaded on your PC when you build the upscaled UI, and are not part of this project.
- [AMD FidelityFX](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK) for FSR and its frame generation. The API headers in `src/common/ffx` are under the MIT license; the FSR DLLs are downloaded on your PC from AMD's GitHub when you pick an FSR mode or FSR frame generation, under AMD's license, and are not part of this project.
- [NVIDIA Streamline](https://github.com/NVIDIA-RTX/Streamline) for DLSS, DLSS Frame Generation and Reflex. Its headers in `src/common/sl` are under the MIT license; Streamline's DLLs, DLSS, DLSS Frame Generation and Reflex are downloaded on your PC from NVIDIA's GitHub when you pick a DLSS mode or DLSS frame generation, under NVIDIA's licenses, and are not part of this project. DLSS 5's DLLs are downloaded on your PC from the SmarterGamers DLSS5 Swapper repository when you pick a Neural Rendering strength; NVIDIA has not published them, they are not part of this project, and this project does not ship them. NVIDIA's NGX library and headers from the [DLSS SDK](https://github.com/NVIDIA/DLSS) are downloaded into the build folder when you build, under NVIDIA's license, and are not part of this project.
- [DirectX Shader Compiler](https://github.com/microsoft/DirectXShaderCompiler) compiles the ray tracing shaders at build time. It is downloaded into the build folder under its own licenses and is not part of this project or its releases.
- [Blue Highway](https://typodermicfonts.com/public-domain/) by Ray Larabie (public domain, CC0) for the upscaled UI's text, in the `fonts` folder.
- [Zydis](https://github.com/zyantific/zydis) for decoding x86 instructions, [toml++](https://github.com/marzer/tomlplusplus) for the configs, [Dear ImGui](https://github.com/ocornut/imgui) for the overlay and [SDL](https://github.com/libsdl-org/SDL) for the window, input and controllers.

## License
This project is under the MIT license (see `LICENSE`). The `sdk` folder is TGP482's Xbox XBE Recomp, also under the MIT license (see `sdk/LICENSE`). Links 2004 is a trademark of its respective owners. This project is not affiliated with or endorsed by them.
