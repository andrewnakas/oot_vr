# ootvr — VR module for a Ship of Harkinian fork (standalone Quest 6DOF).
#
# Intended usage from the fork's top-level CMake:
#
#     add_subdirectory(vr)              # this directory copied into the fork
#     target_link_libraries(soh PRIVATE ootvr)
#
# The module is a no-op unless OOTVR_ENABLE_OPENXR is ON and an OpenXR loader is
# found, so it can sit in the tree harmlessly on desktop builds that don't want VR.
#
# NOTE: this file does nothing useful in the OoT decompilation repo (there is no
# libultraship / OpenXR here). See vr/README.md.

cmake_minimum_required(VERSION 3.16)

option(OOTVR_ENABLE_OPENXR "Build the ootvr OpenXR layer" OFF)

add_library(ootvr STATIC
    src/vr_camera.c          # pure math — always builds
    src/vr_fast3d_hooks.c    # bridge — always builds (no OpenXR calls)
    src/vr_openxr.c          # OpenXR — compiled only when enabled
    src/vr_input.c           # OpenXR — compiled only when enabled
)

target_include_directories(ootvr PUBLIC include)

if(OOTVR_ENABLE_OPENXR)
    target_compile_definitions(ootvr PUBLIC OOTVR_ENABLE_OPENXR=1)

    # Prefer the OpenXR SDK's exported target if available (find_package), else
    # fall back to the Khronos OpenXR Android Loader shipped with the NDK build.
    find_package(OpenXR CONFIG QUIET)
    if(TARGET OpenXR::openxr_loader)
        target_link_libraries(ootvr PUBLIC OpenXR::openxr_loader)
    else()
        # Expect openxr_loader provided by the Android build (prefab / AAR) or a
        # path set by the fork via -DOOTVR_OPENXR_LOADER=<path>.
        if(NOT OOTVR_OPENXR_LOADER)
            message(FATAL_ERROR
                "OOTVR_ENABLE_OPENXR=ON but no OpenXR loader found. "
                "Install the OpenXR SDK or pass -DOOTVR_OPENXR_LOADER=<lib>.")
        endif()
        target_link_libraries(ootvr PUBLIC ${OOTVR_OPENXR_LOADER})
    endif()

    if(ANDROID)
        target_link_libraries(ootvr PUBLIC EGL GLESv3 android log)
    endif()
endif()
