# Built inside LSPlant's CMake tree (lsplant/src/main/jni/cameraaux).
#
# The parent CMakeLists has already run link_libraries(cxx::cxx), so this
# target inherits the libc++ static runtime (including the C++23 std module)
# that LSPlant was compiled against. The parent also enables the ASM language.
#
# Layout prepared by .github/scripts/build-lsplant.sh:
#   bridge.cpp, xdl.c, xdl.h
#   external/xDL/...                 (xDL source, pinned)
#   shadowhook/                      (ShadowHook source, pinned)

if(ANDROID_ABI STREQUAL "arm64-v8a")
    set(CAMERAAUX_ARCH "arm64")
elseif(ANDROID_ABI STREQUAL "armeabi-v7a")
    set(CAMERAAUX_ARCH "arm")
else()
    message(STATUS "Camera Aux Unlock: skipping unsupported ABI ${ANDROID_ABI}")
    return()
endif()

file(GLOB CAMERAAUX_SHADOWHOOK_SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/shadowhook/*.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/shadowhook/common/*.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/shadowhook/arch/${CAMERAAUX_ARCH}/*.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/shadowhook/arch/${CAMERAAUX_ARCH}/*.S")

add_library(cameraaux_hook SHARED
        bridge.cpp
        # xdl.c is a wrapper that includes external/xDL/.../xdl.c and adds
        # xdl_dsym_prefix(), which LSPlant uses as its prefix resolver.
        xdl.c
        # Do NOT compile external/xDL/.../xdl.c separately: xdl.c includes it.
        external/xDL/xdl/src/main/cpp/xdl_iterate.c
        external/xDL/xdl/src/main/cpp/xdl_linker.c
        external/xDL/xdl/src/main/cpp/xdl_lzma.c
        external/xDL/xdl/src/main/cpp/xdl_util.c
        ${CAMERAAUX_SHADOWHOOK_SOURCES})

set_target_properties(cameraaux_hook PROPERTIES CXX_SCAN_FOR_MODULES ON)

target_include_directories(cameraaux_hook PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/external/xDL/xdl/src/main/cpp/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/shadowhook"
        "${CMAKE_CURRENT_SOURCE_DIR}/shadowhook/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/shadowhook/common"
        "${CMAKE_CURRENT_SOURCE_DIR}/shadowhook/arch/${CAMERAAUX_ARCH}"
        "${CMAKE_CURRENT_SOURCE_DIR}/shadowhook/third_party/bsd"
        "${CMAKE_CURRENT_SOURCE_DIR}/shadowhook/third_party/lss")

target_compile_options(cameraaux_hook PRIVATE
        -fvisibility=hidden
        -Wall
        -Wextra
        -Wno-unused-parameter
        # LSPlant's cxx package injects -Werror; xDL's clang-only pragmas and
        # upstream C sources must not break the build over warnings.
        -Wno-error
        -Wno-unknown-pragmas)

# lsplant_static carries dex_builder_static and cxx::cxx (libc++ static).
target_link_libraries(cameraaux_hook PRIVATE lsplant_static log z dl)

# Keep vendored LSPlant/ShadowHook/xDL symbols out of the dynamic symbol table.
target_link_options(cameraaux_hook PRIVATE -Wl,--exclude-libs,ALL)
if(ANDROID_ABI STREQUAL "arm64-v8a")
    target_link_options(cameraaux_hook PRIVATE -Wl,-z,max-page-size=16384)
endif()
