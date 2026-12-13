// Where the keyboard hangs and how big it is, as pure pose arithmetic. Two
// ways to hold it: tethered to the picture, where it keeps its offset in the
// picture's own frame and follows the picture wherever that goes, its width a
// scale of the picture's furniture; or free, a pose of its own in the room
// and a width in metres, grabbed and set down anywhere. Both are remembered.
#ifndef XR_KBPLACE_H
#define XR_KBPLACE_H

#include "xr_math.h"

#define KB_PLACE_TETHERED 0
#define KB_PLACE_FREE 1

// How far the corner handle can shrink or grow the keyboard, against the
// width it opens at
#define KB_SCALE_MIN 0.4f
#define KB_SCALE_MAX 2.5f
// The corner handle: a square this share of the keyboard's height, hung
// just past its bottom right corner, out of the way of the keys
#define KB_HANDLE_FRAC 0.16f
#define KB_HANDLE_MIN_M 0.025f

// parent then local: a pose given in the parent's frame, in the world
XrPosef kbCompose(XrPosef parent, XrPosef local);

// A world pose in the parent's frame, the inverse of kbCompose
XrPosef kbRelative(XrPosef parent, XrPosef world);

// Rigid attach: where something held at grabPose when the hand was at
// grabAim goes with the hand at aimNow, turned as the hand turned
XrPosef kbFollow(XrPosef grabAim, XrPosef grabPose, XrPosef aimNow);

// A scale in range
float kbClampScale(float scale);

// The handle's side, in metres, for a keyboard this high
float kbHandleSide(float height);

// Whether a point on the keyboard's plane, u and v across and down its
// width and height (0..1 on the keyboard itself), is on the corner handle
// past its bottom right corner
int kbHandleHit(float u, float v, float width, float height);

// Where the handle's centre sits, in the keyboard's own frame (x right, y up)
Vec3 kbHandleLocal(float width, float height);

// The resize: the scale the drag gives, from the top left corner, which
// stays put, out along the diagonal to the point the ray is at, u and v on
// the keyboard as it was when the grab began (so u = v = 1 is its bottom
// right corner and keeps the size). grabScale is the scale then.
float kbResizeScale(float grabScale, float u, float v, float width, float height);

// The pose that keeps the top left corner of a keyboard grabbed at
// grabPose, grabW by grabH, where it was once it is w by h
XrPosef kbResizePose(XrPosef grabPose, float grabW, float grabH, float w, float h);

#endif
