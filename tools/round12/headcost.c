// Round 12: what the learned range's networks cost per depth map on the CPU
// (desktop; the Quest's A78 cores run plain C like this a few times slower).
//   zig cc -O2 -I app/src/main/jni/xr-renderer tools/round12/headcost.c
//       app/src/main/jni/xr-renderer/xr_depthrange.c -o headcost.exe
#include <math.h>
#include <stdio.h>
#include <time.h>

#include "xr_depthrange.h"

static double now(void) {
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

int main(void) {
    enum { W = 672, H = 384, N = 20000 };
    static float raw[W * H];
    static float embed[RANGE_EMBED];
    for (int i = 0; i < W * H; i++) raw[i] = 0.02f + 0.1f * (float)((i * 7919) % 1000) / 1000.0f;
    for (int i = 0; i < RANGE_EMBED; i++) embed[i] = 0.01f * (float)(i % 13);
    float feat[RANGE_FEATURES], lo, hi, ls, ln, acc = 0.0f;
    double t = now();
    for (int k = 0; k < 50; k++) rangeFeatures(raw, W * H, feat, &lo, &hi);
    double tf = (now() - t) / 50 * 1e3;
    t = now();
    for (int k = 0; k < N; k++) {
        rangeNet(feat, logf(hi - lo) + 1e-7f * k, &ls, &ln);
        acc += ls;
    }
    double t11 = (now() - t) / N * 1e6;
    t = now();
    for (int k = 0; k < N; k++) {
        rangeNet12(feat, logf(hi - lo) + 1e-7f * k, NULL, &ls, &ln);
        acc += ls;
    }
    double t12q = (now() - t) / N * 1e6;
    t = now();
    for (int k = 0; k < N; k++) {
        embed[k % RANGE_EMBED] += 1e-7f;
        rangeNet12(feat, logf(hi - lo), embed, &ls, &ln);
        acc += ls;
    }
    double t12h = (now() - t) / N * 1e6;
    printf("features (histogram + quantiles) of a %dx%d map: %.3f ms\n", W, H, tf);
    printf("R11 net %.2f us, R12 histogram net %.2f us, R12 picture head %.2f us per map (%g)\n", t11, t12q, t12h,
           (double)acc);
    return 0;
}
