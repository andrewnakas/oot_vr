/**
 * vr_input.h — map Quest controller state (via an OpenXR action set) to the N64
 * controller inputs the game expects.
 *
 * In Ship of Harkinian, controller input is normally produced by libultraship's
 * input manager and consumed by the game as an OSContPad (N64 pad: buttons,
 * stick_x, stick_y). This module produces the same OSContPad-shaped state from
 * Quest controllers, plus raw 6DOF hand poses for motion-aim.
 *
 * Scaffolding for a Shipwright fork — see vr/README.md.
 */
#ifndef OOTVR_VR_INPUT_H
#define OOTVR_VR_INPUT_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VR_HAND_LEFT  0
#define VR_HAND_RIGHT 1
#define VR_HAND_COUNT 2

/* N64 button bitmask (matches OoT include/controller.h / ultra64 CONT_* bits). */
enum {
    VR_BTN_A       = 0x8000,
    VR_BTN_B       = 0x4000,
    VR_BTN_Z       = 0x2000,
    VR_BTN_START   = 0x1000,
    VR_BTN_DUP     = 0x0800,
    VR_BTN_DDOWN   = 0x0400,
    VR_BTN_DLEFT   = 0x0200,
    VR_BTN_DRIGHT  = 0x0100,
    VR_BTN_L       = 0x0020,
    VR_BTN_R       = 0x0010,
    VR_BTN_CUP     = 0x0008,
    VR_BTN_CDOWN   = 0x0004,
    VR_BTN_CLEFT   = 0x0002,
    VR_BTN_CRIGHT  = 0x0001,
};

/** N64-pad-shaped output the engine feeds into the game as an OSContPad. */
typedef struct VrPadState {
    uint16_t button;  /* VR_BTN_* bitmask */
    int8_t   stick_x; /* -128..127 */
    int8_t   stick_y; /* -128..127 */
} VrPadState;

/** Raw 6DOF pose of one hand controller, in the same local space as VrEyeView. */
typedef struct VrHandPose {
    float position[3];
    float orientation[4]; /* quaternion x,y,z,w */
    bool  active;         /* pose currently tracked */
} VrHandPose;

/** Create the OpenXR action set, actions, and suggested bindings for the Quest
 *  Touch interaction profile (/interaction_profiles/oculus/touch_controller).
 *  Must be called after VR_Init (needs the instance) and before session focus. */
bool VR_InputInit(void);

/** xrSyncActions + read all action states; call once per frame (when focused). */
void VR_InputUpdate(void);

/** Get the mapped N64 pad state for the current frame. Left stick -> analog stick;
 *  face buttons/triggers/grips -> A/B/Z/R/L; right stick -> C-buttons (or motion). */
void VR_InputGetPad(VrPadState* out);

/** Get a hand's raw 6DOF pose (for motion-aim: bow, slingshot, hookshot). */
void VR_InputGetHand(int hand, VrHandPose* out);

/** Trigger a haptic pulse on a hand (amplitude 0..1, durationMs). */
void VR_InputHaptic(int hand, float amplitude, int durationMs);

void VR_InputShutdown(void);

#ifdef __cplusplus
}
#endif

#endif /* OOTVR_VR_INPUT_H */
