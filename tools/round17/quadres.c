// Round 17 lab: how many pixels the diorama's nearest face gets in each
// eye's quad picture, with round 15/16's box (the far face's width at both
// ends) against round 17's frustum, as the far plane moves back.
//
// The owner's settings on 17.12. (shared_prefs of round12-test6): perspective
// 100 %, Far:near (depth ratio) 5.5, anchor Camera, size plane Auto, plane
// 100 %, fov 60, Abstand 0 m, true size 100 % (log: 1.96 m wide), 2560x1440
// stream, Resolution 100 %, eye buffers "Recommended". The Quest 3's own view
// per eye and its recommended width are not in the log: assumed below, they
// only move the 2x display cap, never the ratio between the two boxes.
//
// Build (from the repo root, zig on PATH):
//   zig cc -O2 -Iapp/src/main/jni/xr-renderer -Iapp/src/test/cpp/stubs \
//     tools/round17/quadres.c app/src/main/jni/xr-renderer/xr_diorama.c \
//     app/src/main/jni/xr-renderer/xr_tune.c -o quadres.exe
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "xr_diorama.h"
#include "xr_shared.h"

#define DEG(x) ((x) * 3.14159265f / 180.0f)

// What renderDiorama works out for one eye in its held frame, both ways
typedef struct {
    int ok;
    float fovTanW;
    float faceTanW;
    int rw;
    int rh;
    float facePx;
    float pxPerDeg;
} EyeFit;

static EyeFit fitEye(const float model[16], XrPosef drawPose, const DioramaBox* box, int old,
                     XrFovf view, int display, int streamW, int eyeW, int eyeH) {
    EyeFit f;
    memset(&f, 0, sizeof(f));
    const XrFovf wide = { -DIORAMA_FACE_HALF_FOV, DIORAMA_FACE_HALF_FOV, DIORAMA_FACE_HALF_FOV,
                          -DIORAMA_FACE_HALF_FOV };
    XrFovf fov;
    float objTanW;
    if (old) {
        // Round 15/16: model widened by backScale, a cuboid at zBack..zFront
        float wideModel[16];
        memcpy(wideModel, model, sizeof(wideModel));
        if (box->backScale > 1.0f) {
            for (int k = 0; k < 3; k++) {
                wideModel[k] *= box->backScale;
                wideModel[4 + k] *= box->backScale;
            }
        }
        if (!dioramaTightFov(wideModel, drawPose, wide, box->zBack, box->zFront,
                             DIORAMA_FOV_MARGIN_FIT, &fov)) {
            return f;
        }
        objTanW = (tanf(fov.angleRight) - tanf(fov.angleLeft)) / (1.0f + 2.0f * DIORAMA_FOV_MARGIN_FIT);
    }
    else {
        if (!dioramaTightFovBox(model, drawPose, wide, box, DIORAMA_FOV_MARGIN_FIT, &fov)) {
            return f;
        }
        objTanW = dioramaPictureTanW(model, drawPose, box);
    }
    dioramaRenderSize(fov, view, display, objTanW, streamW, 1.0f, 2.0f, eyeW, eyeH, &f.rw, &f.rh);
    f.ok = 1;
    f.fovTanW = tanf(fov.angleRight) - tanf(fov.angleLeft);
    f.faceTanW = dioramaFaceTanW(model, drawPose, box, 1);
    f.facePx = (float)f.rw * f.faceTanW / f.fovTanW;
    // Near the middle of the picture a degree is about pi/180 of a tangent
    f.pxPerDeg = (float)f.rw / f.fovTanW * DEG(1.0f);
    return f;
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    const float width = 1.96f, height = 1.96f * 1440.0f / 2560.0f;
    const int streamW = 2560, eyeW = 2560, eyeH = 2560;
    // Assumed Quest 3 view per eye and widths for the display cap
    const XrFovf view = { DEG(-52.0f), DEG(44.0f), DEG(46.0f), DEG(-52.0f) };
    const int displays[2] = { 1680, 2064 };
    const float ratios[] = { 1.05f, 1.5f, 2.0f, 3.0f, 4.0f, 5.5f, 8.0f };
    const float dists[] = { 0.0f, 1.0f };
    // The panel's own pixels per degree in the middle, for scale
    float viewTanW = tanf(view.angleRight) - tanf(view.angleLeft);
    for (int di = 0; di < 2; di++) {
        int display = displays[di];
        printf("\neye buffers %d wide: the display itself %.1f px/deg in the middle, the 2x cap %.1f\n",
               display, (float)display / viewTanW * DEG(1.0f),
               2.0f * (float)display / viewTanW * DEG(1.0f));
        for (int pi = 0; pi < 2; pi++) {
            for (int ai = 0; ai < 2; ai++) {
                float dist = dists[ai];
                printf("%s, Abstand %.1f m\n", pi ? "perspective 100%, anchor Camera"
                       : "relief 30%, plane 100%", dist);
                printf("  far:near | old: fov tan  near face px  px/deg | new: fov tan  near face px  px/deg | near face new/old\n");
                for (size_t ri = 0; ri < sizeof(ratios) / sizeof(ratios[0]); ri++) {
                    if (!pi && ri > 0) {
                        break;
                    }
                    DioramaPersp p;
                    dioramaPerspDistances(RANGE_MODE_NORMALIZED, RANGE_SCALE_DISPARITY, 0.0f, 1.0f,
                                          0.0f, 0.0f, 0.0f, ratios[ri], &p);
                    p.metric = 1;
                    float relief = 0.30f, plane = 1.0f;
                    dioramaPerspFinish(&p, pi ? DIORAMA_PROJ_PERSPECTIVE : 0, 1.0f, 60.0f, -0.05f,
                                       DIORAMA_ANCHOR_CAMERA, plane);
                    // The relief's own front stands at the picture plane
                    float zBack = dioramaPerspBackZ(&p, relief, plane) - DIORAMA_BACK_GAP;
                    float zFront = dioramaPerspFrontZ(&p, relief, plane);
                    float anchorZ = pi ? dioramaPerspAnchorZ(&p, relief, plane) : zFront;
                    DioramaBox box = dioramaBoxOf(zBack, dioramaPerspBackScale(&p), zFront,
                                                  dioramaPerspFrontScale(&p));
                    // The eyes at 1.6 m, the anchor dist in front of them
                    XrVector3f mid = { 0.0f, 1.6f, 0.0f };
                    XrPosef pose = { { 0, 0, 0, 1 },
                                     { 0.0f, 1.6f, -dist - anchorZ * width } };
                    if (!pi && dist == 0.0f) {
                        // Relief at 0 m: its front at the eyes, a corner
                        // behind them; a step back of 5 cm for the numbers
                        pose.position.z -= 0.05f;
                    }
                    float model[16];
                    dioramaModelMatrix(pose, width, height, model);
                    (void)mid;
                    // The left eye, looking at the box's middle
                    XrVector3f eyeP = { -0.032f, 1.6f, 0.0f };
                    float zMid = 0.5f * (zBack + zFront);
                    XrVector3f centre = { model[8] * zMid + model[12], model[9] * zMid + model[13],
                                          model[10] * zMid + model[14] };
                    XrQuaternionf q = dioramaFacing(eyeP, centre,
                                                    (XrVector3f){ model[4], model[5], model[6] },
                                                    (XrVector3f){ model[0], model[1], model[2] });
                    XrPosef drawPose = { q, eyeP };
                    EyeFit o = fitEye(model, drawPose, &box, 1, view, display, streamW, eyeW, eyeH);
                    EyeFit n = fitEye(model, drawPose, &box, 0, view, display, streamW, eyeW, eyeH);
                    printf("  %8.2f | %12.2f %13.0f %7.1f | %12.2f %13.0f %7.1f | %.2fx%s\n",
                           pi ? p.farR : 1.0f, o.fovTanW, o.facePx, o.pxPerDeg, n.fovTanW,
                           n.facePx, n.pxPerDeg, o.facePx > 0 ? n.facePx / o.facePx : 0.0f,
                           o.ok && n.ok ? "" : " (a corner behind the eye)");
                }
            }
        }
    }
    return 0;
}
