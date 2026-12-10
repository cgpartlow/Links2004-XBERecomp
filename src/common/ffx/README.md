# AMD FidelityFX API headers

The seven headers the upscaler (`src/common/upscaler.cpp`) needs to call AMD FSR and its frame generation through the FidelityFX loader, copied unchanged from the AMD FidelityFX SDK 2.4.0 (github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK, commit 7539ae8b6568ad29ed78a753404351daf3b5cca7, `Kits/FidelityFX/api/include`, `Kits/FidelityFX/upscalers/include` and `Kits/FidelityFX/framegeneration/include`). They are under the MIT license in `LICENSE.txt`.

The FSR binaries themselves (`amd_fidelityfx_loader_dx12.dll`, `amd_fidelityfx_upscaler_dx12.dll`, `amd_fidelityfx_framegeneration_dx12.dll`) are not in this repository: the game downloads them from the same commit of AMD's repository the first time an FSR mode or FSR frame generation is picked, checks their SHA-256, and keeps them in `tools\fidelityfx\` beside the exe with AMD's license for them (`license.md`).
