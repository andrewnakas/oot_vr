# Ocarina of Time — Standalone Meta Quest 6DOF VR: Engineering Roadmap

> Status: **planning / reference document.** No VR engine code lives in this
> repository — it *cannot* (see "The hard reality" below). This document is the
> executable roadmap for building a standalone-Quest, room-scale, motion-controlled
> OoT VR port by forking **Ship of Harkinian**, following the pattern proven by the
> fan-made **Perfect Dark VR** port.

---

## 1. The hard reality (read this first)

This repository (`zeldaret/oot`) is a **matching decompilation**. Its build
pipeline — `Makefile` → IDO / MIPS-GCC → `build/<version>/oot-<version>.z64` —
produces a **byte-identical Nintendo 64 ROM** and nothing else. It has:

- **No PC / host build target.** The only compilers are MIPS-targeted
  (`COMPILER ?= ido`, or `$(MIPS_BINUTILS_PREFIX)gcc`). Every `VERSION` is a real
  N64 / GameCube / iQue ROM.
- **No platform-abstraction layer, no CMake, no libultraship, no SDL / OpenGL.**
- The README says it directly: *"It is not producing a PC port."*

So you cannot "add VR to this repo." A VR headset needs a renderer that runs on the
Quest's ARM GPU and an OpenXR loop — neither of which an N64 ROM provides.

**Why Perfect Dark VR could exist:** Perfect Dark's decomp
(`n64decomp/perfect_dark`) additionally ships a real **native PC port** (CMake,
OpenGL via libultraship's **Fast3D**, SDL input/audio) *and* a **standalone-Quest
Android ARM64 target** with **OpenXR**. VR was layered on top of that *native port*,
not on the raw decomp.

**The OoT equivalent of that native port already exists:**
**Ship of Harkinian** (`HarbourMasters/Shipwright`) — a native OoT PC port built on
**libultraship + Fast3D**, the very engine Perfect Dark's port credits. That is the
correct base to fork.

**This repo's role going forward:** it is the *source-of-truth reference* for where
rendering and camera live in the game logic. The seam mapping in §4 ties this
decomp's functions to the changes made in the Shipwright fork.

---

## 2. Chosen approach

Fork `HarbourMasters/Shipwright`, stand up a **standalone Quest (Android
`arm64-v8a`)** build, and add an **OpenXR** VR layer to its Fast3D renderer:

- per-eye stereo rendering with asymmetric frustums,
- HMD head-pose driving the game camera (true 6DOF),
- Quest controller → input mapping, with optional motion-aim.

Model the Android + OpenXR scaffolding directly on
`perfect-dark-pc-port/perfect_dark` (its `port` branch `/android` directory), since
it solves the same problem on the same Fast3D engine.

### Why not the existing Shipwright-VR forks as-is

`ShinyWindow/Shipwright-VR` and its siblings are **OpenVR, PCVR-tethered,
DirectX11, stereoscopic-only** — no standalone Quest, no head tracking into the game
camera, no motion controls, and the HUD/2D layer is explicitly unaligned. They are a
useful reference for the per-eye render hook, but **not** a finished base for
standalone 6DOF.

---

## 3. Reference projects

| Project | What it gives us |
|---|---|
| [`HarbourMasters/Shipwright`](https://github.com/HarbourMasters/Shipwright) | **The fork base** — native OoT port on libultraship + Fast3D. |
| [`perfect-dark-pc-port/perfect_dark`](https://github.com/perfect-dark-pc-port/perfect_dark) | Fast3D native port with **Android/Quest ARM64** target — the platform template. |
| [`Tsuey/perfect_dark_VR` (`port` branch)](https://github.com/Tsuey/perfect_dark_VR/tree/port) | **Standalone Quest VR** on Fast3D — the OpenXR + Android JNI template. |
| [`ShinyWindow/Shipwright-VR`](https://github.com/ShinyWindow/Shipwright-VR) | OoT-specific per-eye render hook reference (OpenVR/DX11, PCVR-only). |

---

## 4. Seam mapping — this decomp → the ported engine

Shipwright already ports the systems below; the VR changes attach to the *ported*
equivalents. These functions in **this** repo are the conceptual injection points.

### 4.1 Display-list rendering → per-eye replay
`src/code/graph.c` — the `GraphicsContext` holds the `polyOpa` / `polyXlu` /
`overlay` `Gfx` command buffers; `Graph_TaskSet00` (`graph.c:217`) packs them into
the RSP task; `Graph_Update` is the per-frame entry. All rendering funnels through
the standard **F3DEX2 / S2DEX2 GBI stream** (`graph.c:54`, `gspF3DZEX2_*`), which is
exactly what Fast3D interprets.

> **Per-eye rendering = interpret this GBI stream twice**, once per eye, with a
> per-eye view/projection. In the fork this happens inside Fast3D's display-list
> interpreter, not here.

### 4.2 Camera / projection → stereo injection point
`src/code/z_view.c` — `View_ApplyPerspective` (`z_view.c:299`) builds the camera:
`guPerspective(...)` (`z_view.c:342`) and `guLookAt(view->eye, view->at, view->up)`
(`z_view.c:384`).

> **Single clean stereo injection point.** Per eye: offset `view->eye` laterally by
> ±IPD/2 along the camera-right vector, use an **asymmetric per-eye frustum** (from
> OpenXR's per-view FOV instead of `guPerspective`'s symmetric one), and compose the
> HMD head-pose transform onto `eye`/`at`/`up`.
>
> Watch out for the hardcoded 4:3 aspect and `View_ApplyLetterbox` (`z_view.c:154`,
> called at `z_view.c:316`) — VR needs full per-eye FOV, no letterbox.

### 4.3 Camera source → head-pose compositing
`src/code/z_camera.c` feeds `eye`/`at`/`up`. Treat the game's world camera as the
"neck" anchor and composite the HMD pose as the head offset on top of it.

### 4.4 2D / HUD → floating VR layer
`View_ApplyOrtho` (`z_view.c:413`) drives the 2D/HUD pass. In VR the HUD must be
reprojected to a comfortable floating layer rather than plastered on the near plane
— this is the known hard problem the OpenVR forks punted on.

---

## 5. Phased roadmap

Each phase is independently buildable and verified **on-device** before the next.

### Phase 0 — Fork & desktop baseline
Fork `HarbourMasters/Shipwright`; build unmodified **desktop** SoH from an extracted
`oot.otr` asset archive.
**Done when:** window opens, Link moves with a gamepad.

### Phase 1 — Standalone Quest bring-up (no VR yet) — *biggest risk*
Add/enable an **Android `arm64-v8a`** target for libultraship + Shipwright, modeled
on `perfect_dark`'s `/android` JNI shell. Get **Fast3D running on GLES** on-device.
**Done when:** APK installs on Quest, SoH renders 2D in a flat panel, gamepad works.
*(Go/no-go gate for the whole effort.)*

### Phase 2 — OpenXR session + headlocked stereo
Integrate the **OpenXR** loader (Quest native runtime). Create the session, a stereo
**swapchain**, and submit the existing SoH frame to both eyes (headlocked).
**Done when:** in-headset headlocked stereo image, stable framerate, no swapchain
errors in `adb logcat`.

### Phase 3 — True per-eye rendering in Fast3D
Interpret the GBI display list **twice** with per-eye view + **asymmetric
projection** (from OpenXR per-view FOV), into the two eye swapchain images. Add
IPD / world-scale. *(Analog of the §4.2 injection.)*
**Done when:** correct stereo depth, no double-vision, IPD feels right.

### Phase 4 — 6DOF head tracking into the camera
Feed the OpenXR HMD pose into the game view: world camera (`z_camera`) = neck/
position, HMD pose = head rotation + translation offset. Rework the 4:3/letterbox
assumptions; widen FOV.
**Done when:** head-look tracks the world 1:1; leaning translates the viewpoint.

### Phase 5 — Quest motion controllers
Map the Quest controller OpenXR action set → N64 buttons/stick. Add optional
**motion-aim / pointer** where it fits OoT (menus, item aiming, first-person Z-look,
bow / slingshot / hookshot). Choose locomotion (smooth vs teleport) + comfort
(vignette, snap-turn).
**Done when:** controllers drive Link; aiming and menus are usable.

### Phase 6 — VR UX & performance
Reproject HUD/2D (`View_ApplyOrtho` path, §4.4) to a floating comfortable layer; add
a VR settings menu; hit the Quest GPU budget (Fast3D-GLES perf, resolution /
foveation, target framerate); package the APK.
**Done when:** HUD readable and comfortable; sustained target framerate on-device.

---

## 6. Effort & risk — be honest

This is a **months-scale, expert-level** effort. Even the Perfect Dark VR author
labels their standalone build *"not stable enough for public release."* No single
work session produces a finished port. Highest-risk items:

1. **Phase 1** — getting SoH / libultraship to build and render on Android/Quest
   ARM64 (Fast3D on GLES). This is the make-or-break gate.
2. **Phase 6** — HUD / 2D reprojection to a comfortable VR layer.
3. **Phase 6** — Quest standalone GPU performance.

---

## 7. Getting started

The engine work happens in the **Shipwright fork**, not in this repo. To begin
Phase 0, fork `HarbourMasters/Shipwright` and add it to your working set, then
follow that project's build docs to produce a desktop build from your `oot.otr`.
See `tools/vr/bootstrap_shipwright_vr.sh` in this repo for the exact clone/checkout
commands and the Android/OpenXR integration entry points.
