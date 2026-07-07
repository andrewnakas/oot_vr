# `ootvr` — Standalone Meta Quest 6DOF VR module for Ocarina of Time

This directory is a **self-contained VR module** intended to be dropped into a
[Ship of Harkinian](https://github.com/HarbourMasters/Shipwright) fork to add
**standalone Meta Quest, room-scale, 6DOF, motion-controlled** OoT VR — following
the pattern of the fan-made **Perfect Dark VR** port.

See the top-level roadmap: [`../docs/VR_QUEST_PORT.md`](../docs/VR_QUEST_PORT.md).

---

## ⚠️ This does not (and cannot) compile in this repository

This repo (`zeldaret/oot`) is a **matching decompilation** that builds an N64 ROM.
It has no renderer, no libultraship, no OpenXR SDK. This `vr/` module is
**scaffolding**: real OpenXR-on-Quest bring-up code + a precise integration guide,
written against APIs that only exist once it lives inside a Shipwright fork built
with the Android NDK.

It depends on, and will only build with:

- the **OpenXR SDK** headers + the **Khronos OpenXR Android Loader** (≥ 1.0.34),
- **OpenGL ES 3.x** (Fast3D's GLES backend on Android),
- **libultraship / Fast3D** (provided by Ship of Harkinian),
- the **Android NDK** (target ABI `arm64-v8a`).

You build and test it **locally**, on your machine, with a Quest attached. Nothing
here runs in a headless CI/remote environment.

---

## Layout

```
vr/
  CMakeLists.txt            # 'ootvr' library; add_subdirectory() from SoH's CMake
  android/
    AndroidManifest.xml     # Quest VR manifest (immersive HMD, headtracking, arm64)
    build.gradle            # NDK + externalNativeBuild(CMake), arm64-v8a
  include/ootvr/
    vr_openxr.h             # public API the engine calls each frame
    vr_camera.h             # HMD pose -> game camera compositing
    vr_input.h              # Quest controllers -> N64 input state
  src/
    vr_openxr.c             # OpenXR instance/session/swapchain/frame loop
    vr_camera.c             # per-eye asymmetric projection + head-pose compositing
    vr_input.c              # OpenXR action set + button mapping
    vr_fast3d_hooks.c       # where SoH/Fast3D replays the GBI list per-eye
  docs/
    INTEGRATION.md          # exact SoH/libultraship files to modify
```

## How to integrate (summary — full detail in `docs/INTEGRATION.md`)

1. Fork `HarbourMasters/Shipwright`; get the **desktop** build working first
   (roadmap Phase 0). You need an `oot.otr` extracted from your own OoT ROM.
2. Copy this `vr/` directory into the fork (e.g. `soh/vr/`).
3. `add_subdirectory(vr)` in the fork's CMake and link `ootvr` into the `soh`
   target; add the OpenXR loader as a dependency.
4. Stand up the **Android `arm64-v8a`** target (roadmap Phase 1) using
   `vr/android/*`, modeled on `perfect-dark-pc-port/perfect_dark`'s `/android`.
5. Wire the hooks in `vr/src/vr_fast3d_hooks.c` into libultraship's Fast3D
   display-list interpreter and the game's view/camera + input paths, following the
   seam map in `docs/INTEGRATION.md`.
6. Build the APK with the NDK, `adb install`, and iterate on-device through roadmap
   Phases 2–6.

## Asset placement on-device (Perfect Dark VR pattern)

Put your extracted asset archive on the headset at:

```
Android/data/<your.package.name>/files/oot.otr
```

## References

- Roadmap: [`../docs/VR_QUEST_PORT.md`](../docs/VR_QUEST_PORT.md)
- Ship of Harkinian: <https://github.com/HarbourMasters/Shipwright>
- Perfect Dark PC port (Android/arm64): <https://github.com/perfect-dark-pc-port/perfect_dark>
- Perfect Dark VR (Quest): <https://github.com/Tsuey/perfect_dark_VR/tree/port>
- Meta OpenXR SDK + samples: <https://github.com/meta-quest/Meta-OpenXR-SDK>
- OpenXR spec: <https://registry.khronos.org/OpenXR/specs/1.1/html/xrspec.html>
