/**
 * vr_camera.h — compose the OpenXR HMD pose onto the game camera and build per-eye
 * asymmetric projection matrices.
 *
 * This is the analog, in the ported engine, of `View_ApplyPerspective` in the OoT
 * decompilation (src/code/z_view.c:299). In the N64 game that function calls
 * guPerspective()/guLookAt() from view->eye/at/up/fovy. In VR we instead:
 *
 *   - treat the game's world camera (fed by src/code/z_camera.c) as the "neck"
 *     anchor: a position + yaw in the world;
 *   - add the runtime HMD pose (rotation + translation) on top of it, scaled from
 *     meters into game world units;
 *   - build an ASYMMETRIC frustum per eye from the runtime-reported FOV instead of
 *     the game's symmetric fovy, and drop the 4:3 letterbox (z_view.c
 *     View_ApplyLetterbox) entirely.
 *
 * Scaffolding for a Shipwright fork — see vr/README.md.
 */
#ifndef OOTVR_VR_CAMERA_H
#define OOTVR_VR_CAMERA_H

#include <stdbool.h>
#include "ootvr/vr_openxr.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The game camera anchor, extracted from the engine's current View before VR
 * override. Positions are in game world units; `yaw` is the horizontal facing in
 * radians. In OoT terms this is derived from view->eye and (at - eye).
 */
typedef struct VrGameCamera {
    float position[3]; /* world-unit anchor (the "neck" base) */
    float yaw;         /* base horizontal facing, radians */
    float nearZ;       /* view->zNear */
    float farZ;        /* view->zFar  */
} VrGameCamera;

/**
 * Build a column-major asymmetric perspective projection from OpenXR FOV
 * half-angles. Mirrors the reference implementation in the OpenXR SDK
 * (XrMatrix4x4f_CreateProjectionFov) but emitted in the GL clip convention used by
 * Fast3D. `nearZ`/`farZ` are in game world units.
 */
void VR_BuildProjection(const VrEyeView* eye, float nearZ, float farZ,
                        float outProj[16]);

/**
 * Compose the final per-eye VIEW matrix: start from the game camera anchor, apply
 * recenter yaw, then apply the HMD pose (this eye's position/orientation) scaled by
 * worldUnitsPerMeter. Result is world -> eye, column-major, ready for Fast3D.
 *
 * `cam` is the engine's current world camera; `eye` is the VrEyeView filled by
 * VR_GetEyeView for this frame.
 */
void VR_ComposeEyeView(const VrGameCamera* cam, const VrEyeView* eye,
                       float worldUnitsPerMeter, float outView[16]);

/**
 * Optional: derive a "look direction" from the fused head pose so gameplay systems
 * that want first-person aim (Z-targeting, bow, slingshot) can use where the player
 * is actually looking instead of the auto-camera. Returns a normalized forward
 * vector in world space.
 */
void VR_GetHeadForward(const VrGameCamera* cam, const VrEyeView* centerEye,
                       float outForward[3]);

#ifdef __cplusplus
}
#endif

#endif /* OOTVR_VR_CAMERA_H */
