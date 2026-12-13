#include "xr_kbplace.h"

#include <math.h>

XrPosef kbCompose(XrPosef parent, XrPosef local) {
    Vec3 p = { local.position.x, local.position.y, local.position.z };
    Vec3 r = quatRotate(parent.orientation, p);
    XrPosef out;
    out.orientation = quatNorm(quatMul(parent.orientation, local.orientation));
    out.position.x = parent.position.x + r.x;
    out.position.y = parent.position.y + r.y;
    out.position.z = parent.position.z + r.z;
    return out;
}

XrPosef kbRelative(XrPosef parent, XrPosef world) {
    return poseInFrame(parent, world);
}

XrPosef kbFollow(XrPosef grabAim, XrPosef grabPose, XrPosef aimNow) {
    // What was held, in the hand's frame then, carried by the hand now
    return kbCompose(aimNow, kbRelative(grabAim, grabPose));
}

float kbClampScale(float scale) {
    if (!(scale > KB_SCALE_MIN)) {
        return KB_SCALE_MIN;
    }
    return scale > KB_SCALE_MAX ? KB_SCALE_MAX : scale;
}

float kbHandleSide(float height) {
    float side = height * KB_HANDLE_FRAC;
    return side < KB_HANDLE_MIN_M ? KB_HANDLE_MIN_M : side;
}

int kbHandleHit(float u, float v, float width, float height) {
    if (width <= 0.0f || height <= 0.0f) {
        return 0;
    }
    float side = kbHandleSide(height);
    // From the bottom right corner out by a whole side, and a little in
    // over the corner, which no key reaches
    float x = (u - 1.0f) * width;
    float y = (v - 1.0f) * height;
    float in = side * 0.25f;
    return x >= -in && x <= side && y >= -in && y <= side;
}

Vec3 kbHandleLocal(float width, float height) {
    float side = kbHandleSide(height);
    Vec3 c = { width * 0.5f + side * 0.5f, -(height * 0.5f + side * 0.5f), 0.002f };
    return c;
}

float kbResizeScale(float grabScale, float u, float v, float width, float height) {
    // Along the diagonal from the top left corner, measured in metres so a
    // wide keyboard is not dragged more by its width than its height
    float dx = u * width;
    float dy = v * height;
    float len2 = width * width + height * height;
    if (len2 <= 0.0f) {
        return kbClampScale(grabScale);
    }
    float reach = (dx * width + dy * height) / len2;
    return kbClampScale(grabScale * reach);
}

XrPosef kbResizePose(XrPosef grabPose, float grabW, float grabH, float w, float h) {
    // The centre moves by half the growth, right and down in its own frame
    Vec3 shift = { (w - grabW) * 0.5f, -(h - grabH) * 0.5f, 0.0f };
    Vec3 r = quatRotate(grabPose.orientation, shift);
    XrPosef out = grabPose;
    out.position.x += r.x;
    out.position.y += r.y;
    out.position.z += r.z;
    return out;
}
