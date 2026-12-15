// Round 11: the Diorama's distance and the controls' places as numbers for
// tools/round11/layouts.py to draw, worked out by the app's own functions
// (xr_diorama.c's perspective, anchor and Abstand, xr_uiplace.c's near copy
// and hand frame, xr_panelplace.c's default panel place, xr_layout.h's bar
// drop). The scene is a real one: the first raw ZipDepth map of a clip run
// through the default range mode (Learned), so the nearest metres and the
// shift are what the app would get.
//
// Viewer's eyes at (0, 1.2, 0) looking down -z; the picture placed 2.0 m
// ahead, 2.4 m wide (16:9). Every case prints one line of key=value pairs.
//
//   layouts <clip-dir> > layouts.txt
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "xr_depthrange.h"
#include "xr_diorama.h"
#include "xr_layout.h"
#include "xr_panelplace.h"
#include "xr_tune.h"
#include "xr_uiplace.h"

// xr_renderer.h's COG_WIDTH_FRAC (that header pulls in GL)
#define COG_WIDTH 0.36f

static void pose(const char* name, XrPosef p, float w, float h) {
    printf(" %s=%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f", name, p.position.x, p.position.y,
           p.position.z, p.orientation.x, p.orientation.y, p.orientation.z, p.orientation.w, w, h);
}

int main(int argc, char** argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: layouts clip-dir\n");
        return 2;
    }
    char path[1024];
    int n, w, h;
    snprintf(path, sizeof(path), "%s/still_shape.txt", argv[1]);
    FILE* f = fopen(path, "r");
    if (!f || fscanf(f, "%d %d %d", &n, &w, &h) != 3) { perror(path); return 1; }
    fclose(f);
    size_t count = (size_t)w * h;
    float* raw = malloc(count * sizeof(float));
    unsigned char* guide = malloc(count * 4);
    snprintf(path, sizeof(path), "%s/still_raw.f32", argv[1]);
    f = fopen(path, "rb");
    if (!f || fread(raw, sizeof(float), count, f) != count) { perror(path); return 1; }
    fclose(f);
    snprintf(path, sizeof(path), "%s/still_guide.u8", argv[1]);
    f = fopen(path, "rb");
    if (!f || fread(guide, 4, count, f) != count) { perror(path); return 1; }
    fclose(f);

    int tune[TUNE_COUNT];
    for (int i = 0; i < TUNE_COUNT; i++) tune[i] = tuneDefault(i);
    RangeParams rp;
    rangeParamsFromTune(tune, 1.0f, &rp);
    RangeState rs;
    rangeReset(&rs);
    RangeOut o;
    rangeStep(&rs, &rp, raw, (int)count, guide, w, h, 0.05f, 1, &o);
    float capNear = rangeSoftCap(o.nearM, rp.capM, rp.knee);
    printf("scene near=%.3f far=%.3f shift=%.4f relief=%.3f map=%dx%d\n", o.nearM, o.farM, o.shift,
           o.relief, w, h);

    XrVector3f eyes = { 0.0f, 1.2f, 0.0f };
    XrPosef pic;
    memset(&pic, 0, sizeof(pic));
    pic.orientation.w = 1.0f;
    pic.position.y = 1.2f;
    pic.position.z = -2.0f;
    float picW = 2.4f, aspect = 9.0f / 16.0f;
    float relief = (float)TUNE_RELIEF_DEF / 100.0f * o.relief;
    float plane = (float)TUNE_PLANE_DEF / 100.0f;

    // Distance off, then 2, 1, 0.5 and 0 m; 0 m also at true size from the
    // camera, the owner's "real real"
    static const struct { float dist; int anchor; float trueScale; const char* name; } CASES[] = {
        { -1.0f, DIORAMA_ANCHOR_BACK, 0.0f, "off" },
        { 2.0f, DIORAMA_ANCHOR_BACK, 0.0f, "2m" },
        { 1.0f, DIORAMA_ANCHOR_BACK, 0.0f, "1m" },
        { 0.5f, DIORAMA_ANCHOR_BACK, 0.0f, "0.5m" },
        { 0.0f, DIORAMA_ANCHOR_CAMERA, 1.0f, "0m true size" },
    };
    for (size_t c = 0; c < sizeof(CASES) / sizeof(CASES[0]); c++) {
        DioramaPersp p;
        dioramaPerspDistances(o.mode, o.scaleKind, o.lo, o.hi, o.shift, capNear, o.capFarM,
                              (float)TUNE_DEPTH_RATIO_DEF / 10.0f, &p);
        dioramaPerspFinish(&p, DIORAMA_PROJ_PERSPECTIVE, 1.0f, (float)TUNE_FOV_DEF, -1.0f,
                           CASES[c].anchor, plane);
        float width = picW, off = 0.0f;
        if (CASES[c].dist >= 0.0f) {
            width = dioramaPlaceWidth(picW, dioramaTrueWidth(&p, capNear), CASES[c].trueScale);
            float along = eyes.z - pic.position.z;  // the picture faces +z
            off = dioramaPlaceOffset(along, CASES[c].dist, dioramaPerspAnchorZ(&p, relief, plane),
                                     width);
        }
        float zPlane = pic.position.z + off;
        float zFront = zPlane + dioramaPerspFrontZ(&p, relief, plane) * width;
        float zAnchor = zPlane + dioramaPerspAnchorZ(&p, relief, plane) * width;
        float zBack = zPlane + dioramaPerspBackZ(&p, relief, plane) * width;
        printf("case name=%s dist=%.2f width=%.3f plane=%.3f front=%.3f anchor=%.3f back=%.3f "
               "frontW=%.3f backW=%.3f startFromEyes=%.3f\n", CASES[c].name, CASES[c].dist, width,
               zPlane, zFront, zAnchor, zBack, width * dioramaPerspFrontScale(&p),
               width * dioramaPerspBackScale(&p), eyes.z - zAnchor);
    }

    // The controls: on the picture, its near copy at 60 cm, the hand
    for (int place = UI_PLACE_PICTURE; place <= UI_PLACE_HAND; place++) {
        XrPosef frame = pic;
        float fw = picW;
        if (place != UI_PLACE_PICTURE) {
            uiNearFrame(pic, picW, eyes, (float)TUNE_POINTER_DIST_DEF / 100.0f, &frame, &fw);
        }
        float fh = fw * aspect;
        // The bar's row: under the frame's bottom edge by its drop
        XrPosef bar = frame;
        float barW = fw, barH = fh;
        if (place == UI_PLACE_HAND) {
            XrVector3f hand = { -0.18f, 0.95f, -0.35f };
            bar = uiHandFrame(hand, eyes, aspect, BAR_DROP_FRAC, &barW);
            barH = barW * aspect;
            printf("hand x=%.3f y=%.3f z=%.3f\n", hand.x, hand.y, hand.z);
        }
        Vec3 down = quatRotate(bar.orientation, (Vec3){ 0.0f, -1.0f, 0.0f });
        float drop = barH * 0.5f + BAR_DROP_FRAC * barW;
        XrPosef row = bar;
        row.position.x += down.x * drop;
        row.position.y += down.y * drop;
        row.position.z += down.z * drop;
        // The settings panel at its default place beside the frame
        float cw = fw * COG_WIDTH, ch = cw * 640.0f / 768.0f;
        XrPosef local = panelDefaultLocal(PANEL_COG, fw, fh, cw, ch);
        XrPosef cog = kbCompose(frame, local);
        printf("ui place=%d", place);
        pose("frame", frame, fw, fh);
        // The row's reach: from the leftmost to the rightmost button
        float lo = 1e9f, hi = -1e9f;
        for (int slot = 0; slot < BAR_SLOTS; slot++) {
            Vec3 at;
            float side;
            barSlotPlacement(slot, barW, barH, &at, &side);
            lo = fminf(lo, at.x - side * 0.5f);
            hi = fmaxf(hi, at.x + side * 0.5f);
        }
        pose("row", row, hi - lo, barW * BAR_HEIGHT_FRAC);
        pose("cog", cog, cw, ch);
        printf("\n");
    }
    free(raw);
    free(guide);
    return 0;
}
