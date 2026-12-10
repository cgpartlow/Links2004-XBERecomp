# NVIDIA Streamline headers

The thirteen headers the upscaler (`src/common/upscaler.cpp`) needs to run DLSS, DLSS Frame Generation and Reflex through NVIDIA Streamline, copied unchanged from Streamline SDK 2.14.16 (github.com/NVIDIA-RTX/Streamline, commit 625db07d4bca5abc67d781c42af7e7fb0761f1b6, `include`). They are under the MIT license in `LICENSE.txt`.

Streamline's DLLs and DLSS itself (`sl.interposer.dll`, `sl.common.dll`, `sl.dlss.dll`, `nvngx_dlss.dll`), and DLSS Frame Generation and Reflex (`sl.dlss_g.dll`, `nvngx_dlssg.dll`, `sl.reflex.dll`, `sl.pcl.dll`), are not in this repository: the game takes them out of Streamline's 2.14.16 release zip on NVIDIA's GitHub the first time a DLSS mode or DLSS frame generation is picked on an NVIDIA GPU, checks their SHA-256, and keeps them in `tools\dlss\` beside the exe with NVIDIA's licenses for them (`nvngx_dlss.license.txt`, `reflex.license.txt`, `streamline.license.txt`).
