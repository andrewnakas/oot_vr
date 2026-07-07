/**
 * vr_openxr.c — OpenXR bring-up for standalone Meta Quest.
 *
 * Real bring-up code: instance (Android + GLES), system, session bound to the
 * libultraship GLES context, a stereo swapchain, and the xrWaitFrame/BeginFrame/
 * LocateViews/EndFrame loop with a single projection layer.
 *
 * ⚠ Scaffolding for a Ship of Harkinian fork. It requires <openxr/openxr.h>,
 * the Khronos OpenXR Android Loader, GLES3, and a GL context created by
 * libultraship. It does NOT build in the OoT decompilation repo. Places that need
 * a value only libultraship can provide are marked `// FORK-TODO`.
 *
 * References:
 *   - Meta OpenXR SDK samples (XrCompositor_NativeActivity)
 *   - OpenXR 1.1 spec, XR_KHR_opengl_es_enable, XR_KHR_android_create_instance
 */

#if defined(OOTVR_ENABLE_OPENXR)

#define XR_USE_PLATFORM_ANDROID
#define XR_USE_GRAPHICS_API_OPENGL_ES

#include <string.h>
#include <stdlib.h>

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <jni.h>

#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#include "ootvr/vr_openxr.h"

#ifndef OOTVR_LOG
#include <android/log.h>
#define OOTVR_LOG(...) __android_log_print(ANDROID_LOG_INFO, "ootvr", __VA_ARGS__)
#define OOTVR_ERR(...) __android_log_print(ANDROID_LOG_ERROR, "ootvr", __VA_ARGS__)
#endif

#define XR_CHECK(x)                                                            \
    do {                                                                       \
        XrResult _r = (x);                                                     \
        if (XR_FAILED(_r)) {                                                   \
            char _s[XR_MAX_RESULT_STRING_SIZE];                                \
            if (g.instance) xrResultToString(g.instance, _r, _s);              \
            else strcpy(_s, "no-instance");                                    \
            OOTVR_ERR("%s failed: %s (%d) @ %s:%d", #x, _s, _r,                \
                      __FILE__, __LINE__);                                     \
            return false;                                                      \
        }                                                                      \
    } while (0)

typedef struct EyeSwapchain {
    XrSwapchain handle;
    int32_t width;
    int32_t height;
    uint32_t imageCount;
    XrSwapchainImageOpenGLESKHR* images; /* GL texture ids live in .image */
    uint32_t acquiredIndex;
} EyeSwapchain;

typedef struct VrState {
    XrInstance instance;
    XrSystemId systemId;
    XrSession session;
    XrSpace appSpace;      /* LOCAL (seated) or STAGE (room-scale) */
    XrSpace viewSpace;     /* VIEW, for recenter/head-forward */

    XrSessionState sessionState;
    bool running;          /* app should keep looping */
    bool sessionRunning;   /* between xrBeginSession/xrEndSession */

    EyeSwapchain eye[VR_EYE_COUNT];
    XrView views[VR_EYE_COUNT];
    XrCompositionLayerProjectionView projViews[VR_EYE_COUNT];

    XrFrameState frameState;
    XrTime predictedDisplayTime;
    bool shouldRender;

    float worldUnitsPerMeter;
} VrState;

static VrState g;

/* --- init helpers ------------------------------------------------------- */

static bool CreateInstance(const VrInitInfo* info) {
    /* Android loader must be initialized before xrCreateInstance. */
    PFN_xrInitializeLoaderKHR xrInitializeLoaderKHR = NULL;
    xrGetInstanceProcAddr(XR_NULL_HANDLE, "xrInitializeLoaderKHR",
                          (PFN_xrVoidFunction*)&xrInitializeLoaderKHR);
    if (xrInitializeLoaderKHR) {
        XrLoaderInitInfoAndroidKHR li = { XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR };
        li.applicationVM = info->androidVm;
        li.applicationContext = info->androidActivity;
        xrInitializeLoaderKHR((const XrLoaderInitInfoBaseHeaderKHR*)&li);
    }

    const char* extensions[] = {
        XR_KHR_OPENGL_ES_ENABLE_EXTENSION_NAME,
        XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME,
    };

    XrInstanceCreateInfoAndroidKHR androidInfo = {
        XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR
    };
    androidInfo.applicationVM = info->androidVm;
    androidInfo.applicationActivity = info->androidActivity;

    XrInstanceCreateInfo ci = { XR_TYPE_INSTANCE_CREATE_INFO };
    ci.next = &androidInfo;
    ci.enabledExtensionCount = sizeof(extensions) / sizeof(extensions[0]);
    ci.enabledExtensionNames = extensions;
    strncpy(ci.applicationInfo.applicationName,
            info->appName ? info->appName : "OoT VR",
            XR_MAX_APPLICATION_NAME_SIZE - 1);
    ci.applicationInfo.apiVersion = XR_CURRENT_API_VERSION;

    XR_CHECK(xrCreateInstance(&ci, &g.instance));
    return true;
}

static bool GetSystem(void) {
    XrSystemGetInfo si = { XR_TYPE_SYSTEM_GET_INFO };
    si.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    XR_CHECK(xrGetSystem(g.instance, &si, &g.systemId));
    return true;
}

static bool CreateSession(void) {
    /* Bind the session to libultraship's already-current EGL/GLES context.
     * The graphics-requirements call is required by the spec before session
     * creation even though we don't create the context ourselves. */
    PFN_xrGetOpenGLESGraphicsRequirementsKHR xrGetGLESReq = NULL;
    xrGetInstanceProcAddr(g.instance, "xrGetOpenGLESGraphicsRequirementsKHR",
                          (PFN_xrVoidFunction*)&xrGetGLESReq);
    XrGraphicsRequirementsOpenGLESKHR req = {
        XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_ES_KHR
    };
    if (xrGetGLESReq) xrGetGLESReq(g.instance, g.systemId, &req);

    XrGraphicsBindingOpenGLESAndroidKHR binding = {
        XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR
    };
    binding.display = eglGetCurrentDisplay();
    binding.config  = NULL; /* not required by Meta runtime */
    binding.context = eglGetCurrentContext();
    /* FORK-TODO: assert eglGetCurrentContext() != EGL_NO_CONTEXT — libultraship
     * must have created + made current the GLES context before VR_Init. */

    XrSessionCreateInfo ci = { XR_TYPE_SESSION_CREATE_INFO };
    ci.next = &binding;
    ci.systemId = g.systemId;
    XR_CHECK(xrCreateSession(g.instance, &ci, &g.session));
    return true;
}

static bool CreateSpaces(void) {
    XrReferenceSpaceCreateInfo app = { XR_TYPE_REFERENCE_SPACE_CREATE_INFO };
    app.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_STAGE; /* room-scale */
    app.poseInReferenceSpace.orientation.w = 1.0f;
    XR_CHECK(xrCreateReferenceSpace(g.session, &app, &g.appSpace));

    XrReferenceSpaceCreateInfo view = { XR_TYPE_REFERENCE_SPACE_CREATE_INFO };
    view.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
    view.poseInReferenceSpace.orientation.w = 1.0f;
    XR_CHECK(xrCreateReferenceSpace(g.session, &view, &g.viewSpace));
    return true;
}

static bool CreateSwapchains(void) {
    uint32_t viewCount = 0;
    XR_CHECK(xrEnumerateViewConfigurationViews(
        g.instance, g.systemId,
        XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0, &viewCount, NULL));
    if (viewCount != VR_EYE_COUNT) {
        OOTVR_ERR("expected %d views, got %u", VR_EYE_COUNT, viewCount);
        return false;
    }
    XrViewConfigurationView vcv[VR_EYE_COUNT];
    for (int i = 0; i < VR_EYE_COUNT; i++) {
        vcv[i].type = XR_TYPE_VIEW_CONFIGURATION_VIEW;
        vcv[i].next = NULL;
    }
    XR_CHECK(xrEnumerateViewConfigurationViews(
        g.instance, g.systemId,
        XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
        VR_EYE_COUNT, &viewCount, vcv));

    for (int i = 0; i < VR_EYE_COUNT; i++) {
        EyeSwapchain* sc = &g.eye[i];
        sc->width  = vcv[i].recommendedImageRectWidth;
        sc->height = vcv[i].recommendedImageRectHeight;

        XrSwapchainCreateInfo ci = { XR_TYPE_SWAPCHAIN_CREATE_INFO };
        ci.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT |
                        XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
        ci.format = GL_SRGB8_ALPHA8; /* compositor expects sRGB color */
        ci.sampleCount = 1;
        ci.width = sc->width;
        ci.height = sc->height;
        ci.faceCount = 1;
        ci.arraySize = 1;
        ci.mipCount = 1;
        XR_CHECK(xrCreateSwapchain(g.session, &ci, &sc->handle));

        XR_CHECK(xrEnumerateSwapchainImages(sc->handle, 0, &sc->imageCount, NULL));
        sc->images = calloc(sc->imageCount, sizeof(*sc->images));
        for (uint32_t j = 0; j < sc->imageCount; j++)
            sc->images[j].type = XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR;
        XR_CHECK(xrEnumerateSwapchainImages(
            sc->handle, sc->imageCount, &sc->imageCount,
            (XrSwapchainImageBaseHeader*)sc->images));

        g.views[i].type = XR_TYPE_VIEW;
    }
    return true;
}

/* --- public API --------------------------------------------------------- */

bool VR_Init(const VrInitInfo* info) {
    memset(&g, 0, sizeof(g));
    g.worldUnitsPerMeter =
        (info && info->worldUnitsPerMeter > 0.0f) ? info->worldUnitsPerMeter
                                                   : 100.0f; /* OoT ~1cm/unit */
    if (!CreateInstance(info)) return false;
    if (!GetSystem())          return false;
    if (!CreateSession())      return false;
    if (!CreateSpaces())       return false;
    if (!CreateSwapchains())   return false;
    g.running = true;
    OOTVR_LOG("VR_Init OK (%dx%d per eye)", g.eye[0].width, g.eye[0].height);
    return true;
}

static void HandleStateChange(const XrEventDataSessionStateChanged* e) {
    g.sessionState = e->state;
    switch (e->state) {
    case XR_SESSION_STATE_READY: {
        XrSessionBeginInfo bi = { XR_TYPE_SESSION_BEGIN_INFO };
        bi.primaryViewConfigurationType =
            XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
        if (XR_SUCCEEDED(xrBeginSession(g.session, &bi)))
            g.sessionRunning = true;
        break;
    }
    case XR_SESSION_STATE_STOPPING:
        xrEndSession(g.session);
        g.sessionRunning = false;
        break;
    case XR_SESSION_STATE_EXITING:
    case XR_SESSION_STATE_LOSS_PENDING:
        g.running = false;
        break;
    default:
        break;
    }
}

void VR_PollEvents(void) {
    XrEventDataBuffer ev = { XR_TYPE_EVENT_DATA_BUFFER };
    while (xrPollEvent(g.instance, &ev) == XR_SUCCESS) {
        if (ev.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED)
            HandleStateChange((const XrEventDataSessionStateChanged*)&ev);
        else if (ev.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING)
            g.running = false;
        ev.type = XR_TYPE_EVENT_DATA_BUFFER;
    }
}

bool VR_IsRunning(void)        { return g.running; }
bool VR_IsSessionRunning(void) { return g.sessionRunning; }

bool VR_BeginFrame(void) {
    if (!g.sessionRunning) return false;

    XrFrameWaitInfo wi = { XR_TYPE_FRAME_WAIT_INFO };
    g.frameState.type = XR_TYPE_FRAME_STATE;
    if (XR_FAILED(xrWaitFrame(g.session, &wi, &g.frameState))) return false;
    g.predictedDisplayTime = g.frameState.predictedDisplayTime;
    g.shouldRender = g.frameState.shouldRender;

    XrFrameBeginInfo bi = { XR_TYPE_FRAME_BEGIN_INFO };
    xrBeginFrame(g.session, &bi);

    if (!g.shouldRender) return false;

    XrViewLocateInfo li = { XR_TYPE_VIEW_LOCATE_INFO };
    li.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    li.displayTime = g.predictedDisplayTime;
    li.space = g.appSpace;
    XrViewState vs = { XR_TYPE_VIEW_STATE };
    uint32_t got = 0;
    xrLocateViews(g.session, &li, &vs, VR_EYE_COUNT, &got, g.views);
    if (!(vs.viewStateFlags & XR_VIEW_STATE_POSITION_VALID_BIT)) return false;
    return true;
}

void VR_GetEyeView(int eye, VrEyeView* out) {
    const XrView* v = &g.views[eye];
    memset(out, 0, sizeof(*out));
    out->posePosition[0] = v->pose.position.x;
    out->posePosition[1] = v->pose.position.y;
    out->posePosition[2] = v->pose.position.z;
    out->poseOrientation[0] = v->pose.orientation.x;
    out->poseOrientation[1] = v->pose.orientation.y;
    out->poseOrientation[2] = v->pose.orientation.z;
    out->poseOrientation[3] = v->pose.orientation.w;
    out->fovAngleLeft  = v->fov.angleLeft;
    out->fovAngleRight = v->fov.angleRight;
    out->fovAngleUp    = v->fov.angleUp;
    out->fovAngleDown  = v->fov.angleDown;
    out->width  = g.eye[eye].width;
    out->height = g.eye[eye].height;
    /* viewMatrix/projMatrix are filled by the engine via vr_camera.c using the
     * game camera anchor + these raw pose/fov values (see VR_ComposeEyeView /
     * VR_BuildProjection). They are left identity here on purpose. */
    out->viewMatrix[0] = out->viewMatrix[5] = out->viewMatrix[10] =
        out->viewMatrix[15] = 1.0f;
    out->projMatrix[0] = out->projMatrix[5] = out->projMatrix[10] =
        out->projMatrix[15] = 1.0f;
}

uint32_t VR_AcquireEyeSwapchainImage(int eye) {
    EyeSwapchain* sc = &g.eye[eye];
    XrSwapchainImageAcquireInfo ai = { XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO };
    if (XR_FAILED(xrAcquireSwapchainImage(sc->handle, &ai, &sc->acquiredIndex)))
        return 0;
    XrSwapchainImageWaitInfo wi = { XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO };
    wi.timeout = XR_INFINITE_DURATION;
    if (XR_FAILED(xrWaitSwapchainImage(sc->handle, &wi)))
        return 0;

    /* Record the projection view so VR_EndFrame can submit it. */
    XrCompositionLayerProjectionView* pv = &g.projViews[eye];
    pv->type = XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW;
    pv->pose = g.views[eye].pose;
    pv->fov  = g.views[eye].fov;
    pv->subImage.swapchain = sc->handle;
    pv->subImage.imageRect.offset.x = 0;
    pv->subImage.imageRect.offset.y = 0;
    pv->subImage.imageRect.extent.width  = sc->width;
    pv->subImage.imageRect.extent.height = sc->height;
    pv->subImage.imageArrayIndex = 0;

    return sc->images[sc->acquiredIndex].image; /* GL texture id */
}

void VR_ReleaseEyeSwapchainImage(int eye) {
    XrSwapchainImageReleaseInfo ri = { XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO };
    xrReleaseSwapchainImage(g.eye[eye].handle, &ri);
}

void VR_EndFrame(void) {
    XrCompositionLayerProjection layer = { XR_TYPE_COMPOSITION_LAYER_PROJECTION };
    layer.space = g.appSpace;
    layer.viewCount = VR_EYE_COUNT;
    layer.views = g.projViews;

    const XrCompositionLayerBaseHeader* layers[] = {
        (const XrCompositionLayerBaseHeader*)&layer
    };

    XrFrameEndInfo ei = { XR_TYPE_FRAME_END_INFO };
    ei.displayTime = g.predictedDisplayTime;
    ei.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    ei.layerCount = g.shouldRender ? 1 : 0;
    ei.layers = g.shouldRender ? layers : NULL;
    xrEndFrame(g.session, &ei);
}

void VR_Recenter(void) {
    /* Rebuild appSpace so the current head yaw/position becomes the origin.
     * FORK-TODO: locate viewSpace in appSpace at predictedDisplayTime, extract
     * yaw + xz translation, and recreate appSpace with that offset applied. */
}

void VR_Shutdown(void) {
    for (int i = 0; i < VR_EYE_COUNT; i++) {
        if (g.eye[i].handle) xrDestroySwapchain(g.eye[i].handle);
        free(g.eye[i].images);
    }
    if (g.viewSpace) xrDestroySpace(g.viewSpace);
    if (g.appSpace)  xrDestroySpace(g.appSpace);
    if (g.session)   xrDestroySession(g.session);
    if (g.instance)  xrDestroyInstance(g.instance);
    memset(&g, 0, sizeof(g));
}

#endif /* OOTVR_ENABLE_OPENXR */
