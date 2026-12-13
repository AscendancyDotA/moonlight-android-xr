// The depth stage thread's CPU work for one map, checked on a few pixels and
// then timed at each of ZipDepth's detail steps: the readback unpacked into
// the model input, the scene cut thumbnail, the per texel average, the range,
// the normalise and the pack for the upload, and the low pass the remap adds.
// The times are this machine's, not a headset's, and only say how the passes
// compare with each other and with the model's own time.
#define _POSIX_C_SOURCE 199309L
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "check.h"
#include "xr_depthmap.h"
#include "xr_shared.h"

// xr_renderer.h's, which pulls in GL and OpenXR
#define DEPTH_LOWPASS_RADIUS 11

static double nowMs(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static void testUnpackFlips(void) {
    // 2 by 2, bottom row first: the bottom left pixel is red
    unsigned char rgba[16] = {
        255, 0, 0, 255,   0, 255, 0, 255,
        0, 0, 255, 255,   255, 255, 255, 255,
    };
    float rgb[12];
    depthUnpackRgba(rgba, rgb, 2, 2);
    // Top row first now: blue, white, then red, green
    CHECK_NEAR(rgb[2], 1.0, 1e-6);
    CHECK_NEAR(rgb[3], 1.0, 1e-6);
    CHECK_NEAR(rgb[6], 1.0, 1e-6);
    CHECK_NEAR(rgb[7], 0.0, 1e-6);
    CHECK_NEAR(rgb[10], 1.0, 1e-6);
}

static void testNormalizeAndPack(void) {
    // Top row first in, bottom row first out
    float raw[4] = { 0.0f, 1.0f, NAN, 3.0f };
    float norm[4];
    depthNormalize(raw, norm, 2, 2, 0.0f, 0.0f, 0.5f);
    CHECK_NEAR(norm[0], 0.0, 1e-6);   // NaN reads as lo, the far end
    CHECK_NEAR(norm[1], 1.0, 1e-6);   // 3 * 0.5 clamps to 1
    CHECK_NEAR(norm[2], 0.0, 1e-6);
    CHECK_NEAR(norm[3], 0.5, 1e-6);

    float guide[12] = { 1, 0, 0,  0, 1, 0,  0, 0, 1,  0.5f, 0.5f, 0.5f };
    unsigned char out[16];
    depthPack(guide, norm, NULL, out, 2, 2, 0.5f, 1.0f, 1.0f);
    // Bottom row first: the guide's second row lands first
    CHECK(out[0] == 0 && out[1] == 0 && out[2] == 255);
    CHECK(out[3] == 0);
    CHECK(out[4] == 128 && out[7] == 255);
    CHECK(out[8] == 255 && out[11] == 0);
    CHECK(out[15] == 128);

    // From the readback's own bytes, bottom row first, the same upload
    unsigned char readback[16] = {
        0, 0, 255, 9,   128, 128, 128, 9,
        255, 0, 0, 9,   0, 255, 0, 9,
    };
    unsigned char out2[16];
    depthPackBytes(readback, norm, NULL, out2, 2, 2, 0.5f, 1.0f, 1.0f);
    CHECK(memcmp(out, out2, 16) == 0);
}

typedef struct {
    int w, h;
    const char* name;
} Step;

static void timeStep(Step s) {
    const int w = s.w, h = s.h, count = w * h;
    unsigned char* rgba = malloc((size_t)count * 4);
    float* input = malloc((size_t)count * 3 * sizeof(float));
    float* output = malloc((size_t)count * sizeof(float));
    float* tau = malloc((size_t)count * sizeof(float));
    float* norm = malloc((size_t)count * sizeof(float));
    float* low = malloc((size_t)count * sizeof(float));
    float* scratch = malloc((size_t)count * sizeof(float));
    float* colSums = malloc((size_t)w * sizeof(float));
    unsigned char* upload = malloc((size_t)count * 4);
    uint32_t seed = 12345;
    for (int i = 0; i < count * 4; i++) {
        seed = seed * 1664525u + 1013904223u;
        rgba[i] = (unsigned char)(seed >> 24);
    }
    for (int i = 0; i < count; i++) {
        seed = seed * 1664525u + 1013904223u;
        output[i] = 0.01f + (seed >> 8) * (0.2f / 16777216.0f);
    }

    const int runs = 40;
    double tUnpack = 0, tThumb = 0, tTau = 0, tRange = 0, tNorm = 0, tPack = 0, tLow = 0;
    double tKeep = 0, tPackBytes = 0, tDilate = 0;
    float* dil = malloc((size_t)count * sizeof(float));
    float* dilA = malloc((size_t)count * sizeof(float));
    float* dilB = malloc((size_t)count * sizeof(float));
    float* dilC = malloc((size_t)count * sizeof(float));
    unsigned char* kept = malloc((size_t)count * 4);
    DepthThumb thumb;
    float lo = 0, hi = 1;
    for (int r = 0; r < runs; r++) {
        double t0 = nowMs();
        depthUnpackRgba(rgba, input, w, h);
        double t1 = nowMs();
        depthThumbMake(&thumb, input, w, h);
        double t2 = nowMs();
        depthTauBlend(tau, output, count, 0.4f, r == 0);
        double t3 = nowMs();
        robustRange(tau, count, &lo, &hi);
        double t4 = nowMs();
        depthNormalize(tau, norm, w, h, lo, lo, 1.0f / (hi - lo));
        double t5 = nowMs();
        depthPack(input, norm, NULL, upload, w, h, 0.5f, 1.0f, 1.0f);
        double t6 = nowMs();
        lowPass(norm, low, scratch, colSums, w, h, DEPTH_LOWPASS_RADIUS * w / DEPTH_TEX_SIZE_DEFAULT,
                DEPTH_LOWPASS_RADIUS * h / DEPTH_TEX_SIZE_DEFAULT);
        double t7 = nowMs();
        // The other road: the readback's bytes kept beside the floats, and
        // the upload packed from them
        memcpy(kept, rgba, (size_t)count * 4);
        double t8 = nowMs();
        depthPackBytes(kept, norm, NULL, upload, w, h, 0.5f, 1.0f, 1.0f);
        double t9 = nowMs();
        // iw3's edge dilation at its default two passes
        memcpy(dil, norm, (size_t)count * sizeof(float));
        double t10 = nowMs();
        depthEdgeDilate(dil, dilA, dilB, dilC, w, h, EDGE_DILATION_DEFAULT);
        tDilate += nowMs() - t10;
        tKeep += t8 - t7;
        tPackBytes += t9 - t8;
        tUnpack += t1 - t0;
        tThumb += t2 - t1;
        tTau += t3 - t2;
        tRange += t4 - t3;
        tNorm += t5 - t4;
        tPack += t6 - t5;
        tLow += t7 - t6;
    }
    double per = 1.0 / runs;
    double total = (tUnpack + tThumb + tTau + tRange + tNorm + tPack) * per;
    printf("  %-6s %4dx%-4d unpack %.2f thumb %.2f tau %.2f range %.2f norm %.2f pack %.2f "
           "= %.2f ms a map (low pass, remap only, %.2f)\n", s.name, w, h, tUnpack * per,
           tThumb * per, tTau * per, tRange * per, tNorm * per, tPack * per, total, tLow * per);
    printf("  %-6s           edge dilation x%d %.2f ms\n", s.name, EDGE_DILATION_DEFAULT,
           tDilate * per);
    printf("  %-6s           pack from the readback's bytes %.2f + keeping them %.2f, "
           "against %.2f\n", s.name, tPackBytes * per, tKeep * per, tPack * per);
    CHECK(hi > lo);
    free(kept);
    free(dil);
    free(dilA);
    free(dilB);
    free(dilC);
    free(rgba);
    free(input);
    free(output);
    free(tau);
    free(norm);
    free(low);
    free(scratch);
    free(colSums);
    free(upload);
}

int main(void) {
    testUnpackFlips();
    testNormalizeAndPack();
    printf("stage thread CPU per map, this machine:\n");
    Step steps[] = {
        { 384, 224, "low" }, { 512, 288, "medium" }, { 640, 352, "high" }, { 672, 384, "native" },
        { 512, 384, "4:3" }, { 800, 448, "448" }, { 896, 512, "512" }, { 2560, 1440, "1440" },
    };
    for (int i = 0; i < 8; i++) {
        timeStep(steps[i]);
    }
    return checksDone("stage cost");
}
