/**
 * vr_fast3d_hooks.c — where VR plugs into Ship of Harkinian's frame + Fast3D.
 *
 * This file is the *bridge* and is intentionally documentation-heavy: it shows the
 * exact call sequence the fork must adopt, expressed against the ootvr API. It does
 * not itself call into libultraship (that would require its headers); instead it
 * defines the small functions the fork will call from its main loop and its Fast3D
 * display-list interpreter, and comments each with the SoH/libultraship function to
 * modify.
 *
 * Seam map (decomp reference -> ported location):
 *   - Frame/graphics thread     src/code/graph.c  Graph_Update / Graph_ThreadEntry
 *                               -> SoH main loop (libultraship Ship::MainLoop /
 *                                  GameEngine run loop)
 *   - GBI display-list submit    src/code/graph.c:217 Graph_TaskSet00
 *                               -> Fast3D gfx_run() / the display-list interpreter
 *   - Per-eye view/projection    src/code/z_view.c:299 View_ApplyPerspective
 *                               -> the matrices ootvr builds (vr_camera.c)
 *   - Input delivery             libultraship input manager -> VrPadState
 *
 * ⚠ Scaffolding for a Ship of Harkinian fork — see vr/README.md.
 */

#include <string.h>

#include "ootvr/vr_openxr.h"
#include "ootvr/vr_camera.h"
#include "ootvr/vr_input.h"

/*
 * The engine records the current world camera anchor here at the top of each frame
 * (extracted from its View before VR override). vr_camera.c uses it to compose the
 * per-eye view. In the fork, populate this from the active View's eye/at just
 * before View_ApplyPerspective's equivalent runs.
 *
 * FORK-TODO: set from soh's View (eye -> position; atan2(at - eye) -> yaw;
 * view->zNear/zFar -> nearZ/farZ).
 */
static VrGameCamera s_gameCamera;

void VR_SetGameCamera(const float position[3], float yaw,
                      float nearZ, float farZ) {
    memcpy(s_gameCamera.position, position, sizeof(s_gameCamera.position));
    s_gameCamera.yaw = yaw;
    s_gameCamera.nearZ = nearZ;
    s_gameCamera.farZ = farZ;
}

/*
 * Frame driver. Call this from the fork's main loop INSTEAD of the flat
 * single-view render. It renders the game's display list once per eye into that
 * eye's OpenXR swapchain image.
 *
 * `renderSceneForEye` is a fork-provided callback that:
 *   1. binds an FBO with `glColorTex` as color attachment (+ a depth buffer),
 *   2. sets the viewport to (0,0,width,height),
 *   3. pushes `view`/`proj` onto Fast3D's matrix stack as the projection+view for
 *      this eye (replacing what View_ApplyPerspective would compute), and
 *   4. runs the SAME recorded GBI display list (gfx_run) — i.e. the per-eye replay.
 *
 * Building the display list ONCE per frame and replaying it twice (only swapping
 * the view/projection) is the cheap path; see INTEGRATION.md for the alternative of
 * re-recording per eye if per-eye culling is wanted.
 */
typedef void (*VrRenderSceneForEyeFn)(int eye,
                                      unsigned int glColorTex,
                                      int width, int height,
                                      const float view[16],
                                      const float proj[16],
                                      void* user);

void VR_RenderFrame(VrRenderSceneForEyeFn renderSceneForEye, void* user) {
    VR_PollEvents();
    if (VR_IsSessionRunning())
        VR_InputUpdate();

    if (!VR_BeginFrame())      /* shouldRender == false: still end the frame */
        goto end;

    for (int eye = 0; eye < VR_EYE_COUNT; eye++) {
        VrEyeView ev;
        VR_GetEyeView(eye, &ev);

        /* Build this eye's matrices from the game camera + runtime pose/fov. */
        float view[16], proj[16];
        VR_ComposeEyeView(&s_gameCamera, &ev,
                          /* worldUnitsPerMeter */ 100.0f, view);
        VR_BuildProjection(&ev, s_gameCamera.nearZ, s_gameCamera.farZ, proj);

        unsigned int tex = VR_AcquireEyeSwapchainImage(eye);
        if (tex != 0 && renderSceneForEye)
            renderSceneForEye(eye, tex, ev.width, ev.height, view, proj, user);
        VR_ReleaseEyeSwapchainImage(eye);
    }

end:
    VR_EndFrame();
}

/*
 * Input bridge. Call from the fork's per-frame input gather, mapping the returned
 * VrPadState onto the OSContPad delivered to the game (libultraship
 * ControlDeck / the pad struct read by src/code padmgr in the decomp).
 *
 * FORK-TODO: copy pad.button/stick_x/stick_y into the OSContPad the game polls.
 */
void VR_FillPad(unsigned short* outButton, signed char* outStickX,
                signed char* outStickY) {
    VrPadState pad;
    VR_InputGetPad(&pad);
    *outButton = pad.button;
    *outStickX = pad.stick_x;
    *outStickY = pad.stick_y;
}
