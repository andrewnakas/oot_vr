/**
 * vr_openxr.h — public interface for the ootvr OpenXR layer.
 *
 * This is the surface the host engine (a Ship of Harkinian fork) calls into each
 * frame. It deliberately hides all OpenXR types from the engine so the engine's
 * render/game code only ever sees plain floats and integers.
 *
 * Lifecycle per frame:
 *
 *     VR_PollEvents();                       // session state changes, quit, etc.
 *     if (VR_BeginFrame()) {                 // false => skip rendering this frame
 *         for (int eye = 0; eye < 2; eye++) {
 *             VrEyeView view;
 *             VR_GetEyeView(eye, &view);     // pose + fov for this eye
 *             uint32_t glTex = VR_AcquireEyeSwapchainImage(eye);
 *             // ... engine renders the scene for `eye` into GL texture `glTex`,
 *             //     using view.viewMatrix / view.projMatrix ...
 *             VR_ReleaseEyeSwapchainImage(eye);
 *         }
 *     }
 *     VR_EndFrame();                         // submit projection layer to compositor
 *
 * NOTE: this file is scaffolding for a Shipwright fork. It does not compile in the
 * OoT decompilation repo (no OpenXR SDK / no libultraship). See vr/README.md.
 */
#ifndef OOTVR_VR_OPENXR_H
#define OOTVR_VR_OPENXR_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VR_EYE_LEFT  0
#define VR_EYE_RIGHT 1
#define VR_EYE_COUNT 2

/**
 * Per-eye view data for one frame, in engine-friendly form.
 *
 * `viewMatrix` and `projMatrix` are column-major 4x4 (OpenGL convention) and are
 * ready to be pushed onto Fast3D's matrix stack for that eye. `projMatrix` encodes
 * the eye's asymmetric frustum built from the runtime-reported FOV (see
 * VR_BuildProjection in vr_camera.c).
 */
typedef struct VrEyeView {
    float viewMatrix[16]; /* world -> eye (view) */
    float projMatrix[16]; /* eye -> clip (asymmetric perspective) */

    /* Raw pose, exposed for game-camera compositing (see vr_camera.h). */
    float posePosition[3];    /* meters, in the local reference space */
    float poseOrientation[4]; /* quaternion x,y,z,w */

    /* Raw asymmetric FOV half-angles in radians (as reported by the runtime). */
    float fovAngleLeft;
    float fovAngleRight;
    float fovAngleUp;
    float fovAngleDown;

    /* Eye render-target dimensions for this frame. */
    int32_t width;
    int32_t height;
} VrEyeView;

/**
 * Platform init parameters. On Android/Quest the loader needs the JavaVM and the
 * Activity so it can initialize via XR_KHR_android_create_instance. The GL context
 * must already be current (libultraship creates it) so the session can bind to it.
 *
 * On desktop PCVR builds `androidVm`/`androidActivity` are NULL and the
 * corresponding platform bindings are used instead.
 */
typedef struct VrInitInfo {
    void* androidVm;        /* JavaVM*        (Android only, else NULL) */
    void* androidActivity;  /* jobject/ANativeActivity (Android only, else NULL) */
    const char* appName;    /* application name reported to the runtime */

    /* Metric scale: how many game world units correspond to one real meter.
     * OoT world units are ~1 unit ≈ 1 cm at Link's scale; tuned in vr_camera.c. */
    float worldUnitsPerMeter;
} VrInitInfo;

/* --- Lifecycle ---------------------------------------------------------- */

/** Create the OpenXR instance, system, session, reference space and swapchains.
 *  Requires a current GLES context. Returns false on any failure (logged). */
bool VR_Init(const VrInitInfo* info);

/** Poll the OpenXR event queue: session state transitions, interaction-profile
 *  changes, pending-quit. Call once per frame before VR_BeginFrame. */
void VR_PollEvents(void);

/** True while the runtime wants the app to keep running (no exit requested). */
bool VR_IsRunning(void);

/** True once the session is in a state where rendering should occur
 *  (SYNCHRONIZED/VISIBLE/FOCUSED). */
bool VR_IsSessionRunning(void);

/** Destroy all OpenXR objects. Safe to call even if VR_Init failed. */
void VR_Shutdown(void);

/* --- Per-frame render loop --------------------------------------------- */

/** xrWaitFrame + xrBeginFrame + xrLocateViews. Returns false if the frame should
 *  not be rendered (shouldRender == false); still call VR_EndFrame in that case. */
bool VR_BeginFrame(void);

/** Fill `out` with the pose/fov/matrices for `eye` (VR_EYE_LEFT/RIGHT), valid for
 *  the current frame. Must be called between VR_BeginFrame and VR_EndFrame. */
void VR_GetEyeView(int eye, VrEyeView* out);

/** Acquire + wait the next swapchain image for `eye` and return the GL texture id
 *  the engine should render into (as a color attachment). Returns 0 on failure. */
uint32_t VR_AcquireEyeSwapchainImage(int eye);

/** Release the swapchain image previously acquired for `eye`. */
void VR_ReleaseEyeSwapchainImage(int eye);

/** xrEndFrame: submit the stereo projection layer to the compositor. */
void VR_EndFrame(void);

/* --- Convenience -------------------------------------------------------- */

/** Recenter the local reference space to the current head pose (long-press menu,
 *  etc.). Rebuilds the app-space with the current yaw/position as origin. */
void VR_Recenter(void);

#ifdef __cplusplus
}
#endif

#endif /* OOTVR_VR_OPENXR_H */
