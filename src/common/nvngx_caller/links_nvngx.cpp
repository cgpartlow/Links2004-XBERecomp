// links_nvngx.dll: the calls into DLSS 5's model (nvngx_dlssnr.dll) for common/upscaler.cpp, made from a library
// whose name the model accepts.
//
// The model is an NGX feature library ("snippet"): normally NVIDIA's driver core (_nvngx.dll) loads and calls it. On
// a GPU or driver the core does not offer DLSS 5 on (an RTX 40), the core will not build it (FAIL_UnableToInitialize-
// Feature), so the game loads the model itself and calls its D3D12 entry points directly, as the RTX 40 mods do. The
// model checks who calls it: it looks up the module its caller's return address is in and refuses (FAIL_Platform-
// Error) any whose path does not contain "nvngx.dll", the core's name. Hence this library and its name, and why each
// call below keeps its result in a volatile before returning it: "return fn(...)" would be a tail call, a jump that
// leaves this module's frame behind, and the model would see the game's executable as its caller instead.
//
// The model's D3D12 exports, as its own NGX core calls them (their signatures differ from the public SDK's):
//   NVSDK_NGX_D3D12_Init_Ext(application id, data path, device, SDK version, parameters)
//   NVSDK_NGX_D3D12_PopulateParameters_Impl(parameters)  - publishes its callbacks into the parameters
//   NVSDK_NGX_D3D12_CreateFeature(command list, feature, parameters, handle out)
//   NVSDK_NGX_D3D12_EvaluateFeature(command list, handle, parameters, progress callback)
//   NVSDK_NGX_D3D12_ReleaseFeature(handle)
// The parameters are the core's capability parameters (NVSDK_NGX_D3D12_GetCapabilityParameters), which the game fills
// through the NGX library's own setters: they belong to the driver and check no caller.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace {

using PFN_Init = int(__cdecl*)(unsigned long long, const wchar_t*, void*, int, void*);
using PFN_Populate = int(__cdecl*)(void*);
using PFN_Create = int(__cdecl*)(void*, int, void*, void**);
using PFN_Evaluate = int(__cdecl*)(void*, void*, void*, void*);
using PFN_Release = int(__cdecl*)(void*);

HMODULE g_model = nullptr;
PFN_Init g_init = nullptr;
PFN_Populate g_populate = nullptr;
PFN_Create g_create = nullptr;
PFN_Evaluate g_evaluate = nullptr;
PFN_Release g_release = nullptr;

}  // namespace

extern "C" {

// Loads the model; a bit for each entry point found (1 init, 2 create, 4 evaluate, 8 release, 16 populate), 0 when it
// would not load. The whole path is passed so the model's own dependencies are looked for beside it.
__declspec(dllexport) int links_nvngx_load(const wchar_t* path) {
    if (!g_model) {
        g_model = LoadLibraryExW(path, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (!g_model) return 0;
        g_init = reinterpret_cast<PFN_Init>(GetProcAddress(g_model, "NVSDK_NGX_D3D12_Init_Ext"));
        g_populate = reinterpret_cast<PFN_Populate>(GetProcAddress(g_model, "NVSDK_NGX_D3D12_PopulateParameters_Impl"));
        g_create = reinterpret_cast<PFN_Create>(GetProcAddress(g_model, "NVSDK_NGX_D3D12_CreateFeature"));
        g_evaluate = reinterpret_cast<PFN_Evaluate>(GetProcAddress(g_model, "NVSDK_NGX_D3D12_EvaluateFeature"));
        g_release = reinterpret_cast<PFN_Release>(GetProcAddress(g_model, "NVSDK_NGX_D3D12_ReleaseFeature"));
    }
    return (g_init ? 1 : 0) | (g_create ? 2 : 0) | (g_evaluate ? 4 : 0) | (g_release ? 8 : 0) | (g_populate ? 16 : 0);
}

// The results are NGX's: 1 success, 0xBAD0.... a failure; -1 when the entry point is missing.
__declspec(dllexport) __declspec(noinline) int links_nvngx_init(unsigned long long app_id, const wchar_t* data_path,
                                                                void* device, int sdk_version, void* params) {
    if (!g_init) return -1;
    volatile int r = g_init(app_id, data_path, device, sdk_version, params);
    return r;
}

__declspec(dllexport) __declspec(noinline) int links_nvngx_populate(void* params) {
    if (!g_populate) return -1;
    volatile int r = g_populate(params);
    return r;
}

__declspec(dllexport) __declspec(noinline) int links_nvngx_create(void* command_list, int feature, void* params,
                                                                  void** handle) {
    if (!g_create) return -1;
    volatile int r = g_create(command_list, feature, params, handle);
    return r;
}

__declspec(dllexport) __declspec(noinline) int links_nvngx_evaluate(void* command_list, void* handle, void* params) {
    if (!g_evaluate) return -1;
    volatile int r = g_evaluate(command_list, handle, params, nullptr);
    return r;
}

__declspec(dllexport) __declspec(noinline) int links_nvngx_release(void* handle) {
    if (!g_release) return -1;
    volatile int r = g_release(handle);
    return r;
}

}  // extern "C"
