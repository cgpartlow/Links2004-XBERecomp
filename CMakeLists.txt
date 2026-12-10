# Links 2004 (original Xbox), statically recompiled

cmake_minimum_required(VERSION 3.25)
project(links2004 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# the SDK: sdk/ here, two folders up inside the SDK's templates, a checkout beside this repository, else downloaded
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/sdk/cmake/XbeRecomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/sdk)
elseif(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/XbeRecomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/../..)
elseif(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../XboxXBE-Recomp/cmake/XbeRecomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/../XboxXBE-Recomp)
else()
    include(FetchContent)
    FetchContent_Declare(xbe_sdk GIT_REPOSITORY https://github.com/TGP482/XboxXBE-Recomp.git GIT_TAG main)
    FetchContent_MakeAvailable(xbe_sdk)
    set(SDK ${xbe_sdk_SOURCE_DIR})
endif()
include(${SDK}/cmake/XbeRecomp.cmake)

file(GLOB XBE_HOST_SOURCES CONFIGURE_DEPENDS src/*/*.cpp)
list(FILTER XBE_HOST_SOURCES EXCLUDE REGEX "/src/game/")

# partitions as xbe_symbols wrote them into config/game.toml
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS config/game.toml)
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/config/game.toml)
    file(STRINGS config/game.toml GAME_PARTITIONS REGEX "^partitions *=")
    string(REGEX MATCH "[0-9]+" GAME_PARTITIONS "${GAME_PARTITIONS}")
endif()
# no config yet: build.bat writes it with xbe_symbols, the change reconfigures
if(NOT GAME_PARTITIONS)
    set(GAME_PARTITIONS 8)
endif()

# target name = GAME_EXE in build.bat, xbe = GAME_XBE
add_xbe_image(Links2004 default.xbe game.toml ${GAME_PARTITIONS} game)

# Dear ImGui (the SDK's, built as part of the game) memsets and memcpys its own classes, which newer clang warns about
# (-Wnontrivial-memcall, clang 20); the warning is silenced for its sources alone, where the compiler knows it
include(CheckCXXCompilerFlag)
check_cxx_compiler_flag(-Wnontrivial-memcall LINKS_HAS_NONTRIVIAL_MEMCALL)
if(LINKS_HAS_NONTRIVIAL_MEMCALL AND XBE_IMGUI_SOURCES)
    set_source_files_properties(${XBE_IMGUI_SOURCES} PROPERTIES COMPILE_OPTIONS -Wno-nontrivial-memcall)
endif()

# NVIDIA's NGX library and its headers (DLSS SDK 310.9.16, NVIDIA's GitHub), for DLSS 5 run without Streamline on a GPU
# whose driver does not offer it (src/common/upscaler.cpp). Downloaded here at configure time,
# each file checked against its SHA-256; not part of this repository. Without them the game builds without that path.
set(NGX_DIR ${CMAKE_BINARY_DIR}/_deps/ngx)
set(NGX_URL https://raw.githubusercontent.com/NVIDIA/DLSS/v310.9.16)
set(NGX_FILES
    include/nvsdk_ngx.h dc38e7467cf415379c9d12ae1b6e4a494c453ed92720fb53e92aecb523e7b848
    include/nvsdk_ngx_defs.h ea23f33497cd274860d1c25a97644fce807dcb0037c594547203343103fad03e
    include/nvsdk_ngx_params.h 943bc8cc5cdae03b6303016fbad3183636f2335ae27a2d18776798c3b4efabbc
    lib/Windows_x86_64/x64/nvsdk_ngx_d.lib bc43df9ec032004fde681d3e3afd01cde239e03a0125b822e88674c84287f99c
    lib/Windows_x86_64/x64/nvsdk_ngx_d_dbg.lib 3f804d50b0323baa2c4976c4c94e2454c4a3f9c6c04e7d1f2302392d5add0009)
set(NGX_OK TRUE)
list(LENGTH NGX_FILES NGX_COUNT)
math(EXPR NGX_LAST "${NGX_COUNT} - 1")
foreach(i RANGE 0 ${NGX_LAST} 2)
    math(EXPR j "${i} + 1")
    list(GET NGX_FILES ${i} NGX_PATH)
    list(GET NGX_FILES ${j} NGX_HASH)
    set(NGX_FILE ${NGX_DIR}/${NGX_PATH})
    if(EXISTS ${NGX_FILE})
        file(SHA256 ${NGX_FILE} NGX_HAVE)
    else()
        set(NGX_HAVE "")
    endif()
    if(NOT NGX_HAVE STREQUAL NGX_HASH)
        file(DOWNLOAD ${NGX_URL}/${NGX_PATH} ${NGX_FILE}.part STATUS NGX_STATUS TLS_VERIFY ON)
        list(GET NGX_STATUS 0 NGX_CODE)
        set(NGX_HAVE "")
        if(NGX_CODE EQUAL 0)
            file(SHA256 ${NGX_FILE}.part NGX_HAVE)
        endif()
        if(NGX_HAVE STREQUAL NGX_HASH)
            file(RENAME ${NGX_FILE}.part ${NGX_FILE})
        else()
            file(REMOVE ${NGX_FILE}.part)
            message(WARNING "NGX: ${NGX_PATH} could not be downloaded or is not the file expected (${NGX_STATUS}); "
                            "DLSS 5 without Streamline is left out of this build")
            set(NGX_OK FALSE)
        endif()
    endif()
endforeach()
if(NGX_OK)
    # the library DLSS 5's model is called from when it runs without Streamline: the model accepts only a caller in a
    # module whose name contains "nvngx.dll" (src/common/nvngx_caller/links_nvngx.cpp). Beside the exe.
    add_library(links_nvngx SHARED src/common/nvngx_caller/links_nvngx.cpp)
    set_target_properties(links_nvngx PROPERTIES PREFIX "" RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
    target_link_options(links_nvngx PRIVATE -fuse-ld=lld)
    add_dependencies(Links2004 links_nvngx)
    target_compile_definitions(Links2004 PRIVATE LINKS_NGX=1)
    target_include_directories(Links2004 SYSTEM PRIVATE ${NGX_DIR}/include)
    target_link_libraries(Links2004 PRIVATE
        $<IF:$<CONFIG:Debug>,${NGX_DIR}/lib/Windows_x86_64/x64/nvsdk_ngx_d_dbg.lib,${NGX_DIR}/lib/Windows_x86_64/x64/nvsdk_ngx_d.lib>)
endif()

# Microsoft's DirectX shader compiler (DXC 1.8.2407, its GitHub release), for the ray traced effects' shaders
# (src/common/raytrace.hlsl: shader model 6.5, inline ray queries; the renderer's own compiler, d3dcompiler, stops at
# 5.1). Downloaded here at configure time and checked against its SHA-256, run at build time to turn each entry point
# into a header of its bytecode; not part of this repository, and not shipped (the game carries the compiled
# shaders). Without it the game builds without ray tracing.
set(DXC_DIR ${CMAKE_BINARY_DIR}/_deps/dxc)
set(DXC_ZIP ${DXC_DIR}/dxc_2024_07_31.zip)
set(DXC_HASH e2627f004f0f9424d8c71ea1314d04f38c5a5096884ae9217f1f18bd320267b5)
set(DXC_EXE ${DXC_DIR}/bin/x64/dxc.exe)
if(NOT EXISTS ${DXC_EXE})
    file(DOWNLOAD https://github.com/microsoft/DirectXShaderCompiler/releases/download/v1.8.2407/dxc_2024_07_31.zip
         ${DXC_ZIP}.part STATUS DXC_STATUS TLS_VERIFY ON)
    list(GET DXC_STATUS 0 DXC_CODE)
    set(DXC_HAVE "")
    if(DXC_CODE EQUAL 0)
        file(SHA256 ${DXC_ZIP}.part DXC_HAVE)
    endif()
    if(DXC_HAVE STREQUAL DXC_HASH)
        file(RENAME ${DXC_ZIP}.part ${DXC_ZIP})
        file(ARCHIVE_EXTRACT INPUT ${DXC_ZIP} DESTINATION ${DXC_DIR})
        file(REMOVE ${DXC_ZIP})
    else()
        file(REMOVE ${DXC_ZIP}.part)
        message(WARNING "DXC could not be downloaded or is not the file expected (${DXC_STATUS}); ray tracing is left "
                        "out of this build")
    endif()
endif()
if(EXISTS ${DXC_EXE})
    set(RT_HLSL ${CMAKE_CURRENT_SOURCE_DIR}/src/common/raytrace.hlsl)
    set(RT_GEN ${CMAKE_BINARY_DIR}/raytrace_shaders)
    set(RT_HEADERS)
    # entry point, the header's array
    foreach(RT_ENTRY ao aoresolve sunray sunresolve clean clearnormals)
        set(RT_HEADER ${RT_GEN}/raytrace_${RT_ENTRY}.h)
        string(TOUPPER ${RT_ENTRY} RT_UPPER)
        string(SUBSTRING ${RT_UPPER} 0 1 RT_FIRST)
        string(SUBSTRING ${RT_ENTRY} 1 -1 RT_REST)
        add_custom_command(OUTPUT ${RT_HEADER}
            COMMAND ${CMAKE_COMMAND} -E make_directory ${RT_GEN}
            COMMAND ${DXC_EXE} -nologo -T cs_6_5 -E ${RT_ENTRY} -HV 2021 -O3 -Fh ${RT_HEADER} -Vn kRt${RT_FIRST}${RT_REST} ${RT_HLSL}
            DEPENDS ${RT_HLSL}
            COMMENT "DXC: raytrace.hlsl ${RT_ENTRY}"
            VERBATIM)
        list(APPEND RT_HEADERS ${RT_HEADER})
    endforeach()
    add_custom_target(links_rt_shaders DEPENDS ${RT_HEADERS})
    add_dependencies(Links2004 links_rt_shaders)
    target_include_directories(Links2004 PRIVATE ${RT_GEN})
    target_compile_definitions(Links2004 PRIVATE LINKS_RT=1)
endif()
