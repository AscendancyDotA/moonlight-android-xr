// Round 11: where the controls and the pointer's plane are (xr_uiplace.h)
#include <math.h>
#include <string.h>

#include "xr_uiplace.h"

int uiNearFrame(XrPosef picture, float width, XrVector3f viewer, float dist, XrPosef* outPose,
                float* outWidth) {
    *outPose = picture;
    *outWidth = width;
    float dx = picture.position.x - viewer.x;
    float dy = picture.position.y - viewer.y;
    float dz = picture.position.z - viewer.z;
    float d = sqrtf(dx * dx + dy * dy + dz * dz);
    if (!(d > 1e-3f) || !(dist > 0.0f)) {
        return 0;
    }
    float k = dist / d;
    if (k > 1.0f) {
        k = 1.0f;
    }
    outPose->position.x = viewer.x + dx * k;
    outPose->position.y = viewer.y + dy * k;
    outPose->position.z = viewer.z + dz * k;
    *outWidth = width * k;
    return 1;
}

XrPosef uiHandFrame(XrVector3f hand, XrVector3f eyes, float aspect, float drop,
                    float* outWidth) {
    Vec3 to = { eyes.x - hand.x, eyes.y - hand.y, eyes.z - hand.z };
    float far = sqrtf(vecDot(to, to));
    float width = (far > 0.15f ? far : 0.15f) * UI_HAND_FRAME_PER_M;
    *outWidth = width;
    // Facing the eyes: +z toward them, kept upright (x level)
    Vec3 z = far > 1e-4f ? vecNorm(to) : (Vec3){ 0.0f, 0.0f, 1.0f };
    Vec3 up = { 0.0f, 1.0f, 0.0f };
    Vec3 x = vecCross(up, z);
    if (!(vecDot(x, x) > 1e-6f)) {
        x = (Vec3){ 1.0f, 0.0f, 0.0f };
    }
    x = vecNorm(x);
    Vec3 y = vecNorm(vecCross(z, x));
    XrPosef pose;
    memset(&pose, 0, sizeof(pose));
    pose.orientation = quatFromBasis(x, y, z);
    // The row's middle lift over the hand, the frame's middle half its height
    // and the row's drop above that
    float rise = width * (aspect * 0.5f + drop);
    pose.position.x = hand.x + y.x * rise;
    pose.position.y = hand.y + UI_HAND_LIFT_M + y.y * rise;
    pose.position.z = hand.z + y.z * rise;
    return pose;
}
