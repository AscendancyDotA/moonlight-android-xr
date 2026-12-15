// Where the settings panel and the stats hang (xr_panelplace.h)
#include "xr_panelplace.h"

#include <math.h>
#include <string.h>

void panelPlaceReset(PanelPlace* p) {
    memset(p, 0, sizeof(*p));
    p->mode = KB_PLACE_TETHERED;
    p->scale = 1.0f;
    p->tetherLocal.orientation.w = 1.0f;
    p->freePose.orientation.w = 1.0f;
}

XrPosef panelPlacePose(const PanelPlace* p, XrPosef furniture, XrPosef defaultLocal,
                       float defaultWidth, float* outWidth) {
    if (p->mode == KB_PLACE_FREE && p->freeValid && p->freeWidth > 0.0f) {
        *outWidth = p->freeWidth;
        return p->freePose;
    }
    float scale = p->scale > 0.0f ? kbClampScale(p->scale) : 1.0f;
    *outWidth = defaultWidth * scale;
    return kbCompose(furniture, p->tetherValid ? p->tetherLocal : defaultLocal);
}

float panelPlaceScale(float width, float defaultWidth) {
    return kbClampScale(width / fmaxf(defaultWidth, 1e-3f));
}

void panelPlaceStore(PanelPlace* p, XrPosef furniture, XrPosef pose, float width,
                     float defaultWidth) {
    if (p->mode == KB_PLACE_FREE) {
        p->freePose = pose;
        p->freeWidth = width;
        p->freeValid = 1;
    }
    else {
        p->tetherLocal = kbRelative(furniture, pose);
        p->tetherValid = 1;
        p->scale = panelPlaceScale(width, defaultWidth);
    }
}

void panelPlaceSetMode(PanelPlace* p, int mode, XrPosef furniture, XrPosef pose, float width,
                       float defaultWidth) {
    if (mode == p->mode) {
        return;
    }
    p->mode = mode;
    panelPlaceStore(p, furniture, pose, width, defaultWidth);
}

static void putPose(const XrPosef* q, float* out) {
    out[0] = q->position.x;
    out[1] = q->position.y;
    out[2] = q->position.z;
    out[3] = q->orientation.x;
    out[4] = q->orientation.y;
    out[5] = q->orientation.z;
    out[6] = q->orientation.w;
}

static int getPose(XrPosef* q, const float* in) {
    for (int i = 0; i < 7; i++) {
        if (!isfinite(in[i])) {
            return 0;
        }
    }
    q->position.x = in[0];
    q->position.y = in[1];
    q->position.z = in[2];
    XrQuaternionf o = { in[3], in[4], in[5], in[6] };
    float n = o.x * o.x + o.y * o.y + o.z * o.z + o.w * o.w;
    if (!(n > 1e-6f)) {
        return 0;
    }
    q->orientation = quatNorm(o);
    return 1;
}

void panelPlacePack(const PanelPlace* p, float* out) {
    out[0] = (float)p->mode;
    out[1] = (float)p->tetherValid;
    putPose(&p->tetherLocal, &out[2]);
    out[9] = p->scale;
    out[10] = (float)p->freeValid;
    putPose(&p->freePose, &out[11]);
    out[18] = p->freeWidth;
}

int panelPlaceUnpack(PanelPlace* p, const float* in) {
    PanelPlace q;
    panelPlaceReset(&q);
    q.mode = in[0] > 0.5f ? KB_PLACE_FREE : KB_PLACE_TETHERED;
    q.tetherValid = in[1] > 0.5f && getPose(&q.tetherLocal, &in[2]);
    q.scale = isfinite(in[9]) && in[9] > 0.0f ? kbClampScale(in[9]) : 1.0f;
    q.freeValid = in[10] > 0.5f && isfinite(in[18]) && in[18] > 0.02f && in[18] < 10.0f
            && getPose(&q.freePose, &in[11]);
    q.freeWidth = q.freeValid ? in[18] : 0.0f;
    if (q.mode == KB_PLACE_FREE && !q.freeValid) {
        q.mode = KB_PLACE_TETHERED;
    }
    *p = q;
    return 1;
}

XrPosef panelDefaultLocal(int panel, float frameW, float frameH, float w, float h) {
    float side = panel == PANEL_STATS ? -1.0f : 1.0f;
    float gap = frameW * PANEL_SIDE_GAP_FRAC;
    // Turned about its inner edge, which stays a gap off the picture's
    // edge, so the outer edge swings towards the viewer
    float turn = PANEL_SIDE_TURN;
    float half = w * 0.5f;
    XrPosef local;
    local.position.x = side * (frameW * 0.5f + gap + half * cosf(turn));
    local.position.y = frameH * 0.5f - h * 0.5f;
    local.position.z = half * sinf(turn) + 0.02f;
    Vec3 up = { 0.0f, 1.0f, 0.0f };
    // A panel right of the picture turns its face left, towards the middle
    local.orientation = axisAngleQuat(up, -side * turn);
    return local;
}

int panelPart(float u, float v, float width, float height) {
    if (u >= 0.0f && u <= 1.0f && v >= 0.0f && v <= 1.0f) {
        return PANEL_PART_BODY;
    }
    if (kbHandleHit(u, v, width, height)) {
        return PANEL_PART_HANDLE;
    }
    if (kbHandleHit(1.0f - u, v, width, height)) {
        return PANEL_PART_PIN;
    }
    return PANEL_PART_NONE;
}

XrPosef helpSheetPose(XrPosef panel, float panelW, float panelH, XrPosef reference, float w,
                      float h, int* outSide) {
    XrQuaternionf inv = quatConj(panel.orientation);
    Vec3 rel = { reference.position.x - panel.position.x,
                 reference.position.y - panel.position.y,
                 reference.position.z - panel.position.z };
    Vec3 refLocal = quatRotate(inv, rel);
    float side = refLocal.x > 0.0f ? 1.0f : -1.0f;
    // The reference's face in the panel's frame, and the turn about the
    // panel's up that brings the panel's face onto it
    Vec3 zAxis = { 0.0f, 0.0f, 1.0f };
    Vec3 refFace = quatRotate(inv, quatRotate(reference.orientation, zAxis));
    float fold = atan2f(refFace.x, refFace.z);
    if (fabsf(fold) > HELP_FOLD_MAX) {
        fold = 0.0f;
    }
    Vec3 up = { 0.0f, 1.0f, 0.0f };
    XrQuaternionf turn = axisAngleQuat(up, fold);
    // Hinge on the side's top corner, a hair in front of the panel
    float gap = panelW * HELP_GAP_FRAC;
    Vec3 hinge = { side * (panelW * 0.5f + gap), panelH * 0.5f, 0.01f };
    Vec3 half = { side * w * 0.5f, -h * 0.5f, 0.0f };
    Vec3 out = quatRotate(turn, half);
    Vec3 local = { hinge.x + out.x, hinge.y + out.y, hinge.z + out.z };
    Vec3 world = quatRotate(panel.orientation, local);
    XrPosef pose;
    pose.position.x = panel.position.x + world.x;
    pose.position.y = panel.position.y + world.y;
    pose.position.z = panel.position.z + world.z;
    pose.orientation = quatNorm(quatMul(panel.orientation, turn));
    if (outSide != NULL) {
        *outSide = (int)side;
    }
    return pose;
}
