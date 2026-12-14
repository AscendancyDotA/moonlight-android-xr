// Round 7's jitter check, second half: the maps tools/round7/still_maps.py
// made from one still picture, run through the stage thread's post-process
// (xr_depthmap.c, the very functions nativeUploadDepth calls) the way round 6
// ran it and the way round 7 does, at the depth rate the owner had (20 maps a
// second), and the per pixel standard deviation of what would be uploaded
// (the 8 bit map) over the maps after the first second, as a share of the
// depth range and in millimetres of a 1.2 m wide diorama at 30 % relief.
// Then the time of each filter at this size.
//
//   jitter <raw.f32> <guide.u8> <n> <w> <h> [rate]
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "xr_depthmap.h"

static unsigned char* readAll(const char* path, size_t want) {
    FILE* f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    unsigned char* b = malloc(want);
    if (fread(b, 1, want, f) != want) { fprintf(stderr, "%s: short\n", path); exit(1); }
    fclose(f);
    return b;
}

static double nowMs(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

typedef struct {
    const char* name;
    int tauMs, rangeMs, still, freeze, median, bilateral, aa;
} Post;

// Runs one post-process over every map and returns the mean per pixel std
// of the uploaded 8 bit depth, 0..1, over maps from `skip` on
static double run(const Post* p, const float* raws, const unsigned char* guides, int n, int w,
                  int h, float rate, int skip, int* frozenMaps) {
    size_t count = (size_t)w * h;
    float* avg = calloc(count, sizeof(float));
    float* norm = calloc(count, sizeof(float));
    float* tmp = calloc(count, sizeof(float));
    double* sum = calloc(count, sizeof(double));
    double* sum2 = calloc(count, sizeof(double));
    unsigned char* last = calloc(count, 1);
    DepthRange range = { 0, 0, 0 };
    DepthStill still = { 0, 0 };
    float dt = 1.0f / rate;
    int used = 0, haveAvg = 0, haveLast = 0;
    *frozenMaps = 0;
    for (int i = 0; i < n; i++) {
        const float* raw = raws + (size_t)i * count;
        const unsigned char* g = guides + (size_t)i * count * 4;
        const unsigned char* prev = i > 0 ? guides + (size_t)(i - 1) * count * 4 : NULL;
        int frozen = 0;
        const float* src = raw;
        if (p->still > 0 || p->freeze) {
            float aMove = depthTauAlpha(dt, p->tauMs / 1000.0f);
            float stillTau = p->tauMs / 1000.0f + 5.0f * p->still / 100.0f;
            float aStill = p->still > 0 ? depthTauAlpha(dt, stillTau) : aMove;
            if (p->tauMs <= 0 && p->still <= 0) aMove = aStill = 1.0f;
            int moving = depthStillBlend(avg, raw, g, prev, w, h, aMove, aStill,
                                         DEPTH_STILL_TEXEL_DIFF, !haveAvg);
            haveAvg = 1;
            src = avg;
            if (p->freeze) {
                frozen = depthStillStep(&still, prev ? moving : (int)count, (int)count, dt,
                                        DEPTH_STILL_HOLD_S);
            }
        }
        else if (p->tauMs > 0) {
            depthTauBlend(avg, raw, (int)count, depthTauAlpha(dt, p->tauMs / 1000.0f), !haveAvg);
            haveAvg = 1;
            src = avg;
        }
        if (!(frozen && haveLast)) {
            float lo, hi;
            robustRange(src, (int)count, &lo, &hi);
            depthRangeStep(&range, lo, hi, dt, p->rangeMs / 1000.0f);
            depthNormalize(src, norm, w, h, lo, range.lo, depthRangeScale(&range));
            depthMedian3(norm, tmp, w, h, p->median / 100.0f);
            depthJointBilateral(norm, g, tmp, w, h, p->bilateral / 100.0f);
            depthEdgeAntiAlias(norm, tmp, w, h, p->aa / 100.0f);
            for (size_t k = 0; k < count; k++) {
                float v = norm[k] < 0 ? 0 : norm[k] > 1 ? 1 : norm[k];
                last[k] = (unsigned char)(v * 255.0f + 0.5f);
            }
            haveLast = 1;
        }
        else {
            (*frozenMaps)++;
        }
        if (i >= skip) {
            for (size_t k = 0; k < count; k++) {
                double v = last[k] / 255.0;
                sum[k] += v;
                sum2[k] += v * v;
            }
            used++;
        }
    }
    double acc = 0.0;
    for (size_t k = 0; k < count; k++) {
        double m = sum[k] / used;
        double var = sum2[k] / used - m * m;
        acc += var > 0 ? sqrt(var) : 0.0;
    }
    free(avg); free(norm); free(tmp); free(sum); free(sum2); free(last);
    return acc / count;
}

int main(int argc, char** argv) {
    if (argc < 6) {
        fprintf(stderr, "usage: jitter raw.f32 guide.u8 n w h [rate]\n");
        return 2;
    }
    int n = atoi(argv[3]), w = atoi(argv[4]), h = atoi(argv[5]);
    float rate = argc > 6 ? (float)atof(argv[6]) : 20.0f;
    size_t count = (size_t)w * h;
    float* raws = (float*)readAll(argv[1], (size_t)n * count * sizeof(float));
    unsigned char* guides = readAll(argv[2], (size_t)n * count * 4);
    int skip = (int)rate;  // the first second settles
    if (skip >= n) skip = n / 2;

    static const Post POSTS[] = {
        { "raw model, per map range (no smoothing)", 0, 0, 0, 0, 0, 0, 0 },
        { "round 6 (texel tau 30 ms, range tau 150 ms)", 30, 150, 0, 0, 0, 0, 0 },
        { "stable range only (tau 30, range 1000 ms)", 30, 1000, 0, 0, 0, 0, 0 },
        { "temporal only (tau 60, range 150)", 60, 150, 0, 0, 0, 0, 0 },
        { "still calm only (tau 60, still 60%, range 1000)", 60, 1000, 60, 0, 0, 0, 0 },
        { "round 7 default (tau 60, still 60%, range 1000, freeze)", 60, 1000, 60, 1, 0, 0, 0 },
        { "round 7 default + median 50% + bilateral 50%", 60, 1000, 60, 1, 50, 50, 0 },
        { "no freeze + median 50% + bilateral 50%", 60, 1000, 60, 0, 50, 50, 0 },
    };
    printf("%dx%d, %d maps at %.0f/s, std over maps %d..%d\n", w, h, n, rate, skip, n - 1);
    for (size_t i = 0; i < sizeof(POSTS) / sizeof(POSTS[0]); i++) {
        int frozen = 0;
        double sd = run(&POSTS[i], raws, guides, n, w, h, rate, skip, &frozen);
        printf("  %-62s std %.3f%% of range = %.2f mm on a 1.2 m wide 30%% relief%s\n",
               POSTS[i].name, sd * 100.0, sd * 0.3 * 1200.0,
               frozen ? " (frozen maps)" : "");
    }

    // Cost of each pass at this size, median of 15
    float* norm = malloc(count * sizeof(float));
    float* tmp = malloc(count * sizeof(float));
    float* avg = malloc(count * sizeof(float));
    const char* names[5] = { "still blend", "median 3x3", "joint bilateral 5x5",
                             "edge anti-alias", "flatten (quadric fit)" };
    for (int pass = 0; pass < 5; pass++) {
        double best[15];
        for (int r = 0; r < 15; r++) {
            for (size_t k = 0; k < count; k++) norm[k] = raws[k] * 10.0f;
            memcpy(avg, raws, count * sizeof(float));
            double t0 = nowMs();
            switch (pass) {
                case 0: depthStillBlend(avg, raws + count, guides + count * 4, guides, w, h, 0.3f,
                                        0.01f, DEPTH_STILL_TEXEL_DIFF, 0); break;
                case 1: depthMedian3(norm, tmp, w, h, 0.5f); break;
                case 2: depthJointBilateral(norm, guides, tmp, w, h, 0.5f); break;
                case 3: depthEdgeAntiAlias(norm, tmp, w, h, 0.5f); break;
                case 4: depthFlatten(norm, w, h, 0.5f, NULL); break;
            }
            best[r] = nowMs() - t0;
        }
        for (int a = 0; a < 15; a++)
            for (int b = a + 1; b < 15; b++)
                if (best[b] < best[a]) { double t = best[a]; best[a] = best[b]; best[b] = t; }
        printf("  %-24s %.2f ms (desktop CPU, one thread)\n", names[pass], best[7]);
    }
    return 0;
}
