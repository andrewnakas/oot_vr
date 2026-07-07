# Integrating `ootvr` into a Ship of Harkinian fork

This maps each part of the `ootvr` module to the exact place in **Ship of
Harkinian** (`HarbourMasters/Shipwright`) + **libultraship** it hooks into, keyed
to the seams in the OoT decompilation (this repo) for reference. Work top-to-bottom;
each step corresponds to a phase in [`../../docs/VR_QUEST_PORT.md`](../../docs/VR_QUEST_PORT.md).

> Nothing here builds in the decomp repo. You do this inside the fork, with the
> Android NDK + a Quest attached.

---

## 0. Prerequisites (roadmap Phase 0)

1. Fork `HarbourMasters/Shipwright`; build the **desktop** target and confirm it
   runs from an `oot.otr` you extracted from your own OoT ROM.
2. Copy this `vr/` directory into the fork (suggested: `soh/vr/`).
3. Top-level CMake: `add_subdirectory(soh/vr)` and
   `target_link_libraries(soh PRIVATE ootvr)`.

## 1. Android/Quest target (roadmap Phase 1)

- Add an Android app module using `vr/android/build.gradle` +
  `vr/android/AndroidManifest.xml` as the template. Set `android.app.lib_name` to
  the fork's native lib (`soh`).
- Get **libultraship's Fast3D on GLES** building for `arm64-v8a`. libultraship
  already has an OpenGL/GLES (opengl) render backend; select it for Android.
- Milestone: APK renders SoH **2D flat** on Quest, gamepad works. This proves the
  ARM64 + GLES path before any VR code runs. *(Biggest risk in the whole project.)*

## 2. OpenXR session + headlocked stereo (roadmap Phase 2)

- Call `VR_Init()` **after** libultraship has created and made-current its EGL/GLES
  context (VR_Init binds the session to `eglGetCurrentContext()`; see the
  `FORK-TODO` in `vr_openxr.c::CreateSession`).
  - On Android, pass `androidVm` = the JavaVM and `androidActivity` = the
    `ANativeActivity`'s `clazz`/context from `android_main`.
- Replace the fork's normal per-frame present with `VR_RenderFrame(...)` from
  `vr_fast3d_hooks.c`. For Phase 2, the `renderSceneForEye` callback can just blit
  the existing flat frame into both eyes (headlocked) to validate the XR loop.
- **libultraship touch points:**
  - `Ship::MainLoop` / the app's run loop → drive `VR_RenderFrame` here (analog of
    `Graph_ThreadEntry` in this repo's `src/code/graph.c`).
  - Fast3D `gfx_run()` / `GraphicsApi_*` present → the per-eye FBO bind + swapchain
    submit happens around it.

## 3. Per-eye rendering in Fast3D (roadmap Phase 3)

- Record the game's GBI display list **once** per frame (unchanged), then **replay
  it twice** — once per eye — swapping only the projection+view matrices.
- The matrices come from `ootvr`: `VR_ComposeEyeView()` + `VR_BuildProjection()`
  (in `vr_camera.c`) — the VR analog of `View_ApplyPerspective`
  (`src/code/z_view.c:299` in the decomp, which calls `guPerspective`/`guLookAt`).
- **Fast3D touch points:**
  - Where Fast3D loads the projection matrix (`G_MTX_PROJECTION`) and the viewing
    matrix, override with the per-eye `proj`/`view`. This is the interpreter-side
    equivalent of the decomp's `gSPMatrix(..., G_MTX_PROJECTION)` /
    `gSPViewport` in `z_view.c`.
  - Bind an FBO whose color attachment is the eye swapchain texture returned by
    `VR_AcquireEyeSwapchainImage(eye)`; set the GL viewport to the eye's
    `width`/`height`.
- **Drop the 4:3 letterbox:** libultraship's equivalent of `View_ApplyLetterbox`
  (`z_view.c:154`) and the hardcoded aspect (`z_view.c:334`) must be bypassed — VR
  uses the runtime's full asymmetric FOV per eye.

## 4. 6DOF head tracking into the game camera (roadmap Phase 4)

- Each frame, before rendering, extract the game's world camera and feed it to
  `VR_SetGameCamera(position, yaw, nearZ, farZ)` (in `vr_fast3d_hooks.c`).
  - `position` ← the active `View`'s `eye` (world units).
  - `yaw` ← `atan2f(at.x - eye.x, at.z - eye.z)` from the same `View`.
  - `nearZ`/`farZ` ← `view->zNear`/`view->zFar`.
- `VR_ComposeEyeView` then composites the HMD pose on top: game camera = "neck",
  HMD = head offset (scaled by `worldUnitsPerMeter`, ~100 for OoT's ~1cm units).
- Decide how much of the auto-camera's rotation to keep vs. let the head drive
  (fully head-driven pitch is most comfortable; keep the game camera for position
  and gross yaw following Link).

## 5. Quest motion controllers (roadmap Phase 5)

- Call `VR_InputInit()` once (after `VR_Init`), `VR_InputUpdate()` each frame while
  focused, and bridge with `VR_FillPad(&button, &sx, &sy)` into the OSContPad the
  game polls (libultraship `ControlDeck`; decomp analog is the padmgr pad struct).
- Expose the raw hand poses (`VR_InputGetHand`) to gameplay systems that benefit
  from motion-aim: bow, slingshot, hookshot, and menu pointer. Map the aim ray from
  the hand pose; use `VR_InputHaptic` for feedback.
- Tune the default binding table in `vr_input.c` (Touch profile) to taste; add
  locomotion mode (smooth vs teleport) and comfort (snap-turn, vignette).

## 6. VR UX + performance (roadmap Phase 6)

- **HUD/2D:** the decomp draws HUD via `View_ApplyOrtho` (`z_view.c:413`) /
  `Play_DrawOverlayElements` (`z_play.c:1120`). In VR, render these 2D passes to an
  offscreen texture and composite as a **floating quad** (an OpenXR quad layer or an
  in-world billboard) at a comfortable depth, instead of the near plane. This is the
  single biggest UX task and the one the OpenVR forks left unsolved.
- **Performance:** hold the Quest frame budget — enable fixed-foveated rendering,
  pick a sensible eye-buffer resolution, and profile Fast3D-GLES. Target the HMD's
  native refresh.

---

## Call-order cheat sheet (fork main loop)

```c
VrInitInfo info = { .androidVm = vm, .androidActivity = activity,
                    .appName = "OoT VR", .worldUnitsPerMeter = 100.0f };
VR_Init(&info);
VR_InputInit();

while (VR_IsRunning()) {
    // ... game sim tick; build the GBI display list once ...
    VR_SetGameCamera(camPos, camYaw, nearZ, farZ);
    VR_RenderFrame(renderSceneForEye, ctx);   // replays the list per-eye
}

VR_InputShutdown();
VR_Shutdown();
```
