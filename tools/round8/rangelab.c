// Round 8 lab: xr_depthrange.c as a shared library for the desktop scripts
// (tools/round8/*.py through ctypes), so the pictures and numbers come from
// the app's own code. Build:
//   zig cc -shared -O2 -target x86_64-windows-gnu -Wl,--export-all-symbols
//       -I app/src/main/jni/xr-renderer -o xrrange.dll tools/round8/rangelab.c
//       app/src/main/jni/xr-renderer/xr_depthrange.c
#include <string.h>

#include "xr_depthrange.h"

// One still picture through a mode: rangeStep `steps` times (so the one
// second smoothing has settled, as on a still picture in the headset), then
// the map (top row first here, like the model output) and the outcome:
// info = relief share (for reliefDepthM), lo, hi, shift, nearM, farM,
// capFarM, spanM, span, refSpan, flat
int labApply(const float* raw, int w, int h, const unsigned char* guide, int mode,
             int scaleKind, float fgScale, float fixedGain, float reliefCap, float capM,
             float knee, float realCmPerM, float flatStrength, float reliefDepthM, int steps,
             float externalShift, float externalNearM, float* outTopFirst, float* info) {
    RangeParams p;
    rangeParamsDefault(&p);
    p.mode = mode;
    p.scaleKind = scaleKind;
    p.fgScale = fgScale;
    p.fixedGain = fixedGain;
    p.reliefCap = reliefCap;
    p.capM = capM;
    p.knee = knee;
    p.realCmPerM = realCmPerM;
    p.flatStrength = flatStrength;
    p.externalShift = externalShift;
    p.externalNearM = externalNearM;
    static RangeState s;
    rangeReset(&s);
    RangeOut o;
    for (int i = 0; i < (steps < 1 ? 1 : steps); i++) {
        rangeStep(&s, &p, raw, w * h, guide, w, h, 0.1f, 0, &o);
    }
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            float v = rangeValue(&o, &p, raw[(size_t)y * w + x]);
            if (p.fgScale != 0.0f) v = rangeMapper(v, p.fgScale);
            outTopFirst[(size_t)y * w + x] = v;
        }
    }
    info[0] = rangeRelief(&o, &p, reliefDepthM);
    info[1] = o.lo;
    info[2] = o.hi;
    info[3] = o.shift;
    info[4] = o.nearM;
    info[5] = o.farM;
    info[6] = o.capFarM;
    info[7] = o.spanM;
    info[8] = o.span;
    info[9] = o.refSpan;
    info[10] = o.flat;
    return 0;
}

// The learned network straight on features, for the training script's check
// that C and torch agree
void labNet(const float* feat, float logSpan, float* out2) {
    rangeNet(feat, logSpan, &out2[0], &out2[1]);
}
