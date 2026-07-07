/**
 * vr_camera.c — per-eye projection + head-pose compositing.
 *
 * This is the VR analog of View_ApplyPerspective (src/code/z_view.c:299) in the
 * OoT decomp. Pure math (no OpenXR calls), so it can be reasoned about and unit-
 * tested independently of the runtime. Matrices are column-major (GL convention),
 * matching what Fast3D expects on its projection/view stack.
 *
 * Scaffolding for a Ship of Harkinian fork — see vr/README.md.
 */

#include <math.h>
#include <string.h>

#include "ootvr/vr_camera.h"

/* --- small matrix/quat helpers ----------------------------------------- */

static void mat4_identity(float m[16]) {
    memset(m, 0, 16 * sizeof(float));
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}

/* out = a * b (column-major, standard GL multiply) */
static void mat4_mul(const float a[16], const float b[16], float out[16]) {
    float r[16];
    for (int c = 0; c < 4; c++) {
        for (int row = 0; row < 4; row++) {
            r[c * 4 + row] =
                a[0 * 4 + row] * b[c * 4 + 0] +
                a[1 * 4 + row] * b[c * 4 + 1] +
                a[2 * 4 + row] * b[c * 4 + 2] +
                a[3 * 4 + row] * b[c * 4 + 3];
        }
    }
    memcpy(out, r, sizeof(r));
}

/* Rotation matrix from a quaternion (x,y,z,w). */
static void mat4_from_quat(const float q[4], float m[16]) {
    float x = q[0], y = q[1], z = q[2], w = q[3];
    float xx = x * x, yy = y * y, zz = z * z;
    float xy = x * y, xz = x * z, yz = y * z;
    float wx = w * x, wy = w * y, wz = w * z;
    mat4_identity(m);
    m[0]  = 1.0f - 2.0f * (yy + zz);
    m[1]  = 2.0f * (xy + wz);
    m[2]  = 2.0f * (xz - wy);
    m[4]  = 2.0f * (xy - wz);
    m[5]  = 1.0f - 2.0f * (xx + zz);
    m[6]  = 2.0f * (yz + wx);
    m[8]  = 2.0f * (xz + wy);
    m[9]  = 2.0f * (yz - wx);
    m[10] = 1.0f - 2.0f * (xx + yy);
}

static void mat4_translate(float m[16], float x, float y, float z) {
    mat4_identity(m);
    m[12] = x; m[13] = y; m[14] = z;
}

static void mat4_rotate_y(float m[16], float radians) {
    mat4_identity(m);
    float c = cosf(radians), s = sinf(radians);
    m[0] = c;  m[2] = s;
    m[8] = -s; m[10] = c;
}

/* Invert a rigid-body (rotation+translation) transform: view = inverse(worldPose).
 * For an orthonormal upper-left 3x3 R and translation t, inverse is [R^T | -R^T t]. */
static void mat4_rigid_inverse(const float m[16], float out[16]) {
    float inv[16];
    mat4_identity(inv);
    /* transpose rotation */
    inv[0] = m[0]; inv[1] = m[4]; inv[2] = m[8];
    inv[4] = m[1]; inv[5] = m[5]; inv[6] = m[9];
    inv[8] = m[2]; inv[9] = m[6]; inv[10] = m[10];
    /* -R^T * t */
    float tx = m[12], ty = m[13], tz = m[14];
    inv[12] = -(inv[0] * tx + inv[4] * ty + inv[8]  * tz);
    inv[13] = -(inv[1] * tx + inv[5] * ty + inv[9]  * tz);
    inv[14] = -(inv[2] * tx + inv[6] * ty + inv[10] * tz);
    memcpy(out, inv, sizeof(inv));
}

/* --- public: asymmetric projection from OpenXR FOV --------------------- */

/*
 * Column-major GL-style projection from asymmetric FOV half-angles, mirroring
 * XrMatrix4x4f_CreateProjectionFov (GRAPHICS_OPENGL, RH, clip z in [-1,1]).
 */
void VR_BuildProjection(const VrEyeView* eye, float nearZ, float farZ,
                        float outProj[16]) {
    const float tanL = tanf(eye->fovAngleLeft);
    const float tanR = tanf(eye->fovAngleRight);
    const float tanU = tanf(eye->fovAngleUp);
    const float tanD = tanf(eye->fovAngleDown);

    const float w = tanR - tanL;
    const float h = tanU - tanD;

    memset(outProj, 0, 16 * sizeof(float));
    outProj[0]  = 2.0f / w;
    outProj[5]  = 2.0f / h;
    outProj[8]  = (tanR + tanL) / w;
    outProj[9]  = (tanU + tanD) / h;
    outProj[10] = -(farZ + nearZ) / (farZ - nearZ);
    outProj[11] = -1.0f;
    outProj[14] = -(2.0f * farZ * nearZ) / (farZ - nearZ);
}

/* --- public: compose per-eye view matrix ------------------------------- */

/*
 * worldPose = T(anchor) * Ry(recenterYaw) * ( T(hmdPos * scale) * R(hmdOrient) )
 * view      = inverse(worldPose)
 *
 * The game camera anchor is the "neck": its position/yaw come from the auto-camera
 * (src/code/z_camera.c feeds view->eye/at). The HMD pose (meters) is scaled into
 * world units and applied on top, giving true 6DOF within the play space.
 */
void VR_ComposeEyeView(const VrGameCamera* cam, const VrEyeView* eye,
                       float worldUnitsPerMeter, float outView[16]) {
    float anchorT[16], anchorR[16], anchor[16];
    mat4_translate(anchorT, cam->position[0], cam->position[1], cam->position[2]);
    mat4_rotate_y(anchorR, cam->yaw);
    mat4_mul(anchorT, anchorR, anchor);

    float hmdR[16], hmdT[16], hmd[16];
    mat4_from_quat(eye->poseOrientation, hmdR);
    mat4_translate(hmdT,
                   eye->posePosition[0] * worldUnitsPerMeter,
                   eye->posePosition[1] * worldUnitsPerMeter,
                   eye->posePosition[2] * worldUnitsPerMeter);
    mat4_mul(hmdT, hmdR, hmd);

    float worldPose[16];
    mat4_mul(anchor, hmd, worldPose);

    mat4_rigid_inverse(worldPose, outView);
}

/* --- public: fused head forward for motion-aim ------------------------- */

void VR_GetHeadForward(const VrGameCamera* cam, const VrEyeView* centerEye,
                       float outForward[3]) {
    /* Forward in eye space is -Z; rotate by HMD orientation then by anchor yaw. */
    float r[16];
    mat4_from_quat(centerEye->poseOrientation, r);
    float fx = -r[8], fy = -r[9], fz = -r[10]; /* -Z column */

    float c = cosf(cam->yaw), s = sinf(cam->yaw);
    float wx = c * fx + s * fz;
    float wy = fy;
    float wz = -s * fx + c * fz;

    float len = sqrtf(wx * wx + wy * wy + wz * wz);
    if (len < 1e-6f) len = 1.0f;
    outForward[0] = wx / len;
    outForward[1] = wy / len;
    outForward[2] = wz / len;
}
