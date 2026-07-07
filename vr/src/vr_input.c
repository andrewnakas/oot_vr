/**
 * vr_input.c — Quest Touch controllers -> N64 pad via an OpenXR action set.
 *
 * Produces an OSContPad-shaped VrPadState the engine feeds into the game exactly
 * where libultraship would normally deliver controller input. Also exposes raw
 * 6DOF hand poses for motion-aim (bow / slingshot / hookshot).
 *
 * Default mapping (Quest Touch -> N64):
 *   Left stick            -> analog stick
 *   Right stick           -> C-buttons (digital) OR camera; configurable
 *   Right trigger         -> A            Right grip  -> R (shield/target assist)
 *   Left trigger          -> Z (target)   Left grip   -> L
 *   A / B (right)         -> A / B        X / Y (left) -> C-up / C-down (items)
 *   Menu (left)           -> Start
 *
 * ⚠ Scaffolding for a Ship of Harkinian fork. Requires <openxr/openxr.h>. Places
 * that need the session handle from vr_openxr.c are marked `// FORK-TODO`.
 */

#if defined(OOTVR_ENABLE_OPENXR)

#include <string.h>
#include <math.h>

#include <openxr/openxr.h>

#include "ootvr/vr_input.h"

/* The session/instance are owned by vr_openxr.c. In the fork, expose small
 * accessors (e.g. VR_GetSession()/VR_GetInstance()/VR_GetAppSpace()) rather than
 * duplicating global state. Declared here as extern for scaffolding clarity. */
extern XrInstance VR_GetInstance(void); // FORK-TODO: implement in vr_openxr.c
extern XrSession  VR_GetSession(void);  // FORK-TODO
extern XrSpace    VR_GetAppSpace(void); // FORK-TODO
extern XrTime     VR_GetPredictedDisplayTime(void); // FORK-TODO

typedef struct {
    XrActionSet actionSet;
    XrAction    aim;        /* pose,  both hands */
    XrAction    thumbstick; /* vec2,  both hands */
    XrAction    trigger;    /* float, both hands */
    XrAction    grip;       /* float, both hands */
    XrAction    aButton;    /* bool,  right (A/right) */
    XrAction    bButton;    /* bool,  right (B/left)  */
    XrAction    xButton;    /* bool,  left  (X)       */
    XrAction    yButton;    /* bool,  left  (Y)       */
    XrAction    menu;       /* bool,  left            */
    XrAction    haptic;     /* vibration, both hands  */

    XrPath      handPath[VR_HAND_COUNT];
    XrSpace     aimSpace[VR_HAND_COUNT];

    VrPadState  pad;
    VrHandPose  hand[VR_HAND_COUNT];
} InputState;

static InputState in;

static XrAction makeAction(const char* name, const char* localized,
                           XrActionType type, int subactionCount) {
    XrActionCreateInfo ci = { XR_TYPE_ACTION_CREATE_INFO };
    ci.actionType = type;
    strncpy(ci.actionName, name, XR_MAX_ACTION_NAME_SIZE - 1);
    strncpy(ci.localizedActionName, localized,
            XR_MAX_LOCALIZED_ACTION_NAME_SIZE - 1);
    ci.countSubactionPaths = subactionCount;
    ci.subactionPaths = subactionCount ? in.handPath : NULL;
    XrAction a = XR_NULL_HANDLE;
    xrCreateAction(in.actionSet, &ci, &a);
    return a;
}

bool VR_InputInit(void) {
    XrInstance instance = VR_GetInstance();
    XrSession  session  = VR_GetSession();

    XrActionSetCreateInfo asci = { XR_TYPE_ACTION_SET_CREATE_INFO };
    strncpy(asci.actionSetName, "gameplay", XR_MAX_ACTION_SET_NAME_SIZE - 1);
    strncpy(asci.localizedActionSetName, "Gameplay",
            XR_MAX_LOCALIZED_ACTION_SET_NAME_SIZE - 1);
    if (XR_FAILED(xrCreateActionSet(instance, &asci, &in.actionSet)))
        return false;

    xrStringToPath(instance, "/user/hand/left",  &in.handPath[VR_HAND_LEFT]);
    xrStringToPath(instance, "/user/hand/right", &in.handPath[VR_HAND_RIGHT]);

    in.aim        = makeAction("aim", "Aim Pose", XR_ACTION_TYPE_POSE_INPUT, 2);
    in.thumbstick = makeAction("stick", "Thumbstick", XR_ACTION_TYPE_VECTOR2F_INPUT, 2);
    in.trigger    = makeAction("trigger", "Trigger", XR_ACTION_TYPE_FLOAT_INPUT, 2);
    in.grip       = makeAction("grip", "Grip", XR_ACTION_TYPE_FLOAT_INPUT, 2);
    in.aButton    = makeAction("a", "A", XR_ACTION_TYPE_BOOLEAN_INPUT, 0);
    in.bButton    = makeAction("b", "B", XR_ACTION_TYPE_BOOLEAN_INPUT, 0);
    in.xButton    = makeAction("x", "X", XR_ACTION_TYPE_BOOLEAN_INPUT, 0);
    in.yButton    = makeAction("y", "Y", XR_ACTION_TYPE_BOOLEAN_INPUT, 0);
    in.menu       = makeAction("menu", "Menu", XR_ACTION_TYPE_BOOLEAN_INPUT, 0);
    in.haptic     = makeAction("haptic", "Haptic", XR_ACTION_TYPE_VIBRATION_OUTPUT, 2);

    /* Suggested bindings for the Oculus Touch interaction profile. */
    XrPath profile;
    xrStringToPath(instance,
        "/interaction_profiles/oculus/touch_controller", &profile);

    XrPath p[32];
    int n = 0;
    #define BIND(action, path) do {                                           \
        xrStringToPath(instance, path, &p[n]);                                \
        bindings[n].action = action; bindings[n].binding = p[n]; n++;         \
    } while (0)

    XrActionSuggestedBinding bindings[32];
    BIND(in.aim,        "/user/hand/left/input/aim/pose");
    BIND(in.aim,        "/user/hand/right/input/aim/pose");
    BIND(in.thumbstick, "/user/hand/left/input/thumbstick");
    BIND(in.thumbstick, "/user/hand/right/input/thumbstick");
    BIND(in.trigger,    "/user/hand/left/input/trigger/value");
    BIND(in.trigger,    "/user/hand/right/input/trigger/value");
    BIND(in.grip,       "/user/hand/left/input/squeeze/value");
    BIND(in.grip,       "/user/hand/right/input/squeeze/value");
    BIND(in.aButton,    "/user/hand/right/input/a/click");
    BIND(in.bButton,    "/user/hand/right/input/b/click");
    BIND(in.xButton,    "/user/hand/left/input/x/click");
    BIND(in.yButton,    "/user/hand/left/input/y/click");
    BIND(in.menu,       "/user/hand/left/input/menu/click");
    BIND(in.haptic,     "/user/hand/left/output/haptic");
    BIND(in.haptic,     "/user/hand/right/output/haptic");
    #undef BIND

    XrInteractionProfileSuggestedBinding sb = {
        XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING
    };
    sb.interactionProfile = profile;
    sb.suggestedBindings = bindings;
    sb.countSuggestedBindings = n;
    xrSuggestInteractionProfileBindings(instance, &sb);

    /* Aim pose spaces (per hand) for motion-aim. */
    for (int h = 0; h < VR_HAND_COUNT; h++) {
        XrActionSpaceCreateInfo si = { XR_TYPE_ACTION_SPACE_CREATE_INFO };
        si.action = in.aim;
        si.subactionPath = in.handPath[h];
        si.poseInActionSpace.orientation.w = 1.0f;
        xrCreateActionSpace(session, &si, &in.aimSpace[h]);
    }

    XrSessionActionSetsAttachInfo ai = {
        XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO
    };
    ai.countActionSets = 1;
    ai.actionSets = &in.actionSet;
    xrAttachSessionActionSets(session, &ai);
    return true;
}

static bool getBool(XrAction a) {
    XrActionStateGetInfo gi = { XR_TYPE_ACTION_STATE_GET_INFO };
    gi.action = a;
    XrActionStateBoolean s = { XR_TYPE_ACTION_STATE_BOOLEAN };
    xrGetActionStateBoolean(VR_GetSession(), &gi, &s);
    return s.isActive && s.currentState;
}

static float getFloat(XrAction a, XrPath sub) {
    XrActionStateGetInfo gi = { XR_TYPE_ACTION_STATE_GET_INFO };
    gi.action = a; gi.subactionPath = sub;
    XrActionStateFloat s = { XR_TYPE_ACTION_STATE_FLOAT };
    xrGetActionStateFloat(VR_GetSession(), &gi, &s);
    return s.isActive ? s.currentState : 0.0f;
}

static void getVec2(XrAction a, XrPath sub, float* x, float* y) {
    XrActionStateGetInfo gi = { XR_TYPE_ACTION_STATE_GET_INFO };
    gi.action = a; gi.subactionPath = sub;
    XrActionStateVector2f s = { XR_TYPE_ACTION_STATE_VECTOR2F };
    xrGetActionStateVector2f(VR_GetSession(), &gi, &s);
    *x = s.isActive ? s.currentState.x : 0.0f;
    *y = s.isActive ? s.currentState.y : 0.0f;
}

void VR_InputUpdate(void) {
    XrActiveActionSet active = { in.actionSet, XR_NULL_PATH };
    XrActionsSyncInfo si = { XR_TYPE_ACTIONS_SYNC_INFO };
    si.countActiveActionSets = 1;
    si.activeActionSets = &active;
    if (XR_FAILED(xrSyncActions(VR_GetSession(), &si)))
        return;

    memset(&in.pad, 0, sizeof(in.pad));

    /* Left stick -> analog stick. */
    float lx, ly;
    getVec2(in.thumbstick, in.handPath[VR_HAND_LEFT], &lx, &ly);
    in.pad.stick_x = (int8_t)(lx * 127.0f);
    in.pad.stick_y = (int8_t)(ly * 127.0f);

    /* Right stick -> C-buttons (digital deadzone). */
    float rx, ry;
    getVec2(in.thumbstick, in.handPath[VR_HAND_RIGHT], &rx, &ry);
    const float dz = 0.5f;
    if (rx >  dz) in.pad.button |= VR_BTN_CRIGHT;
    if (rx < -dz) in.pad.button |= VR_BTN_CLEFT;
    if (ry >  dz) in.pad.button |= VR_BTN_CUP;
    if (ry < -dz) in.pad.button |= VR_BTN_CDOWN;

    /* Triggers / grips. */
    if (getFloat(in.trigger, in.handPath[VR_HAND_RIGHT]) > 0.5f) in.pad.button |= VR_BTN_A;
    if (getFloat(in.trigger, in.handPath[VR_HAND_LEFT])  > 0.5f) in.pad.button |= VR_BTN_Z;
    if (getFloat(in.grip,    in.handPath[VR_HAND_RIGHT]) > 0.5f) in.pad.button |= VR_BTN_R;
    if (getFloat(in.grip,    in.handPath[VR_HAND_LEFT])  > 0.5f) in.pad.button |= VR_BTN_L;

    /* Face buttons. */
    if (getBool(in.aButton)) in.pad.button |= VR_BTN_A;
    if (getBool(in.bButton)) in.pad.button |= VR_BTN_B;
    if (getBool(in.xButton)) in.pad.button |= VR_BTN_CUP;   /* item slot */
    if (getBool(in.yButton)) in.pad.button |= VR_BTN_CDOWN; /* item slot */
    if (getBool(in.menu))    in.pad.button |= VR_BTN_START;

    /* Hand poses for motion-aim. */
    for (int h = 0; h < VR_HAND_COUNT; h++) {
        XrSpaceLocation loc = { XR_TYPE_SPACE_LOCATION };
        xrLocateSpace(in.aimSpace[h], VR_GetAppSpace(),
                      VR_GetPredictedDisplayTime(), &loc);
        bool ok = (loc.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT) &&
                  (loc.locationFlags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT);
        in.hand[h].active = ok;
        in.hand[h].position[0] = loc.pose.position.x;
        in.hand[h].position[1] = loc.pose.position.y;
        in.hand[h].position[2] = loc.pose.position.z;
        in.hand[h].orientation[0] = loc.pose.orientation.x;
        in.hand[h].orientation[1] = loc.pose.orientation.y;
        in.hand[h].orientation[2] = loc.pose.orientation.z;
        in.hand[h].orientation[3] = loc.pose.orientation.w;
    }
}

void VR_InputGetPad(VrPadState* out)         { *out = in.pad; }
void VR_InputGetHand(int hand, VrHandPose* o) { *o = in.hand[hand]; }

void VR_InputHaptic(int hand, float amplitude, int durationMs) {
    XrHapticVibration v = { XR_TYPE_HAPTIC_VIBRATION };
    v.amplitude = amplitude;
    v.duration = (XrDuration)durationMs * 1000000LL; /* ms -> ns */
    v.frequency = XR_FREQUENCY_UNSPECIFIED;
    XrHapticActionInfo hi = { XR_TYPE_HAPTIC_ACTION_INFO };
    hi.action = in.haptic;
    hi.subactionPath = in.handPath[hand];
    xrApplyHapticFeedback(VR_GetSession(), &hi,
                          (const XrHapticBaseHeader*)&v);
}

void VR_InputShutdown(void) {
    for (int h = 0; h < VR_HAND_COUNT; h++)
        if (in.aimSpace[h]) xrDestroySpace(in.aimSpace[h]);
    if (in.actionSet) xrDestroyActionSet(in.actionSet);
    memset(&in, 0, sizeof(in));
}

#endif /* OOTVR_ENABLE_OPENXR */
