// The depth range modes (xr_depthrange.c): features, the four modes, the
// cap's knee, iw3's foreground curves, the flat content score, the window
// and the Range page's lanes.
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "check.h"
#include "xr_depthrange.h"
#include "xr_tune.h"

static void testFeatures(void) {
    enum { N = 10000 };
    static float v[N];
    for (int i = 0; i < N; i++) {
        v[i] = 2.0f + 3.0f * (float)i / (float)(N - 1);
    }
    float feat[RANGE_FEATURES], lo, hi;
    rangeFeatures(v, N, feat, &lo, &hi);
    CHECK_NEAR(lo, 2.0 + 3.0 * 0.02, 0.01);
    CHECK_NEAR(hi, 2.0 + 3.0 * 0.98, 0.01);
    // Quantiles of a ramp over its own 2..98 % range
    for (int i = 0; i < RANGE_FEATURES; i++) {
        float q = 0.005f + 0.99f * (float)i / (float)(RANGE_FEATURES - 1);
        CHECK_NEAR(feat[i], (q - 0.02f) / 0.96f, 0.01);
    }
    // The same map scaled and shifted gives the same features: what the
    // network reads is affine invariant, like ZipDepth's output
    static float w[N];
    for (int i = 0; i < N; i++) w[i] = -7.0f + 0.01f * v[i];
    float feat2[RANGE_FEATURES], lo2, hi2;
    rangeFeatures(w, N, feat2, &lo2, &hi2);
    for (int i = 0; i < RANGE_FEATURES; i++) {
        CHECK_NEAR(feat2[i], feat[i], 0.003);
    }
    // Nothing finite, or one value: a span all the same, features zero
    float flat[4] = { 1.0f, 1.0f, NAN, 1.0f };
    rangeFeatures(flat, 4, feat, &lo, &hi);
    CHECK(hi > lo && feat[10] == 0.0f);
}

static void ramp(float* raw, int w, int h, float a, float b) {
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            raw[y * w + x] = a + b * (float)x / (float)(w - 1);
}

static void testNormalizedAndMax(void) {
    enum { W = 64, H = 32 };
    static float raw[W * H], norm[W * H];
    ramp(raw, W, H, 1.0f, 1.0f);
    RangeParams p;
    rangeParamsDefault(&p);
    CHECK(rangeIsLegacy(&p));
    RangeState s;
    rangeReset(&s);
    RangeOut o;
    rangeStep(&s, &p, raw, W * H, NULL, 0, 0, 0.05f, 0, &o);
    CHECK_NEAR(o.relief, 1.0, 1e-6);
    rangeApply(&o, &p, raw, norm, W, H);
    CHECK(norm[0] == 0.0f && norm[W - 1] == 1.0f);
    // Max: the bottom not stretched to 0 (raw 1..2 -> 0.5..1 of the top),
    // drawn as the range's map with that share of the relief
    p.mode = RANGE_MODE_MAX;
    CHECK(!rangeIsLegacy(&p));
    rangeStep(&s, &p, raw, W * H, NULL, 0, 0, 0.05f, 1, &o);
    CHECK_NEAR(o.relief, (o.hi - o.lo) / o.hi, 1e-6);
    CHECK(o.relief > 0.4f && o.relief < 0.5f);
    CHECK_NEAR(rangeValue(&o, &p, o.hi), 1.0, 1e-6);
    CHECK_NEAR(rangeValue(&o, &p, o.lo), 0.0, 1e-6);
    CHECK(rangeValue(&o, &p, NAN) == 0.0f);
}

static void testFixed(void) {
    enum { W = 64, H = 32 };
    static float raw[W * H];
    RangeParams p;
    rangeParamsDefault(&p);
    p.mode = RANGE_MODE_FIXED;
    p.tauS = 0.0f;
    RangeState s;
    rangeReset(&s);
    RangeOut o;
    // A scene whose spread is the prior's gets the whole relief
    ramp(raw, W, H, 5.0f, RANGE_FIXED_PRIOR / 0.96f);
    rangeStep(&s, &p, raw, W * H, NULL, 0, 0, 0.05f, 0, &o);
    CHECK_NEAR(o.relief, 1.0, 0.03);
    // Then a flat one, a tenth the spread: a tenth the relief, not stretched
    ramp(raw, W, H, 5.0f, 0.1f * RANGE_FIXED_PRIOR / 0.96f);
    rangeStep(&s, &p, raw, W * H, NULL, 0, 0, 0.05f, 0, &o);
    CHECK_NEAR(o.relief, 0.1, 0.01);
    // A huge one is held to the cap
    p.reliefCap = 1.5f;
    ramp(raw, W, H, 5.0f, 10.0f * RANGE_FIXED_PRIOR / 0.96f);
    rangeStep(&s, &p, raw, W * H, NULL, 0, 0, 0.05f, 0, &o);
    CHECK_NEAR(o.relief, 1.5, 1e-5);
    // The reference follows a session of small scenes over its time
    // constant, so they come back up
    p.reliefCap = 1.0f;
    p.fixedTauS = 10.0f;
    ramp(raw, W, H, 5.0f, 0.1f * RANGE_FIXED_PRIOR / 0.96f);
    for (int i = 0; i < 200; i++) {
        rangeStep(&s, &p, raw, W * H, NULL, 0, 0, 1.0f, 0, &o);
    }
    CHECK_NEAR(o.relief, 1.0, 0.02);
    // Picking the mode again starts the reference from the prior
    p.mode = RANGE_MODE_NORMALIZED;
    rangeStep(&s, &p, raw, W * H, NULL, 0, 0, 0.05f, 0, &o);
    p.mode = RANGE_MODE_FIXED;
    rangeStep(&s, &p, raw, W * H, NULL, 0, 0, 0.05f, 0, &o);
    CHECK_NEAR(o.relief, 0.1, 0.01);
}

static void testSoftCap(void) {
    // Hard at knee 0, soft above (1 - knee) of the cap with the cap as its
    // limit, continuous and rising
    CHECK_NEAR(rangeSoftCap(5.0f, 10.0f, 0.0f), 5.0, 1e-6);
    CHECK_NEAR(rangeSoftCap(50.0f, 10.0f, 0.0f), 10.0, 1e-6);
    CHECK_NEAR(rangeSoftCap(4.0f, 10.0f, 0.5f), 4.0, 1e-6);
    CHECK_NEAR(rangeSoftCap(5.0001f, 10.0f, 0.5f), 5.0001, 1e-3);
    float last = 0.0f;
    for (float z = 0.1f; z < 200.0f; z *= 1.3f) {
        float c = rangeSoftCap(z, 10.0f, 0.5f);
        CHECK(c >= last && c <= 10.0f);
        last = c;
    }
    CHECK_NEAR(rangeSoftCap(INFINITY, 10.0f, 0.5f), 10.0, 1e-6);
}

static void testLearned(void) {
    enum { W = 64, H = 32 };
    static float raw[W * H], norm[W * H];
    ramp(raw, W, H, 0.02f, 0.08f);
    RangeParams p;
    rangeParamsDefault(&p);
    p.mode = RANGE_MODE_LEARNED;
    RangeState s;
    rangeReset(&s);
    RangeOut o;
    rangeStep(&s, &p, raw, W * H, NULL, 0, 0, 0.05f, 0, &o);
    CHECK(o.shift > 0.0f && o.nearM > 0.0f);
    // Disparity: max normalised with the learned shift spans shift / (1 +
    // shift) .. 1, drawn as that share of the relief over the range's map
    CHECK_NEAR(rangeValue(&o, &p, o.hi), 1.0, 1e-5);
    CHECK_NEAR(rangeValue(&o, &p, o.lo), 0.0, 1e-4);
    CHECK_NEAR(o.relief, 1.0f / (1.0f + o.shift), 1e-6);
    rangeApply(&o, &p, raw, norm, W, H);
    for (int x = 1; x < W; x++) CHECK(norm[x] >= norm[x - 1]);
    // Metres: linear in the capped distance, nearest at 1
    p.scaleKind = RANGE_SCALE_CAP;
    p.capM = 10.0f;
    rangeStep(&s, &p, raw, W * H, NULL, 0, 0, 0.05f, 0, &o);
    CHECK_NEAR(rangeValue(&o, &p, o.hi), 1.0, 1e-4);
    CHECK(o.relief <= 1.0f && o.relief >= 0.0f);
    CHECK_NEAR(o.relief, o.spanM / 10.0f, 1e-5);
    // Real size: 5 cm a metre of a 3 m scene on a relief 30 cm deep is half
    RangeOut fake = o;
    fake.scaleKind = RANGE_SCALE_REAL;
    fake.spanM = 3.0f;
    fake.flat = 0.0f;
    p.scaleKind = RANGE_SCALE_REAL;
    p.realCmPerM = 5.0f;
    p.reliefCap = 3.0f;
    CHECK_NEAR(rangeRelief(&fake, &p, 0.3f), 0.5, 1e-5);
    p.reliefCap = 0.25f;
    CHECK_NEAR(rangeRelief(&fake, &p, 0.3f), 0.25, 1e-5);
}

// Round 12: two learned networks behind one learned range. Round 11's mode
// value runs round 11's network, the default round 12's, which reads the
// depth model's picture summary when there is one and falls back to its
// histogram only version when not; both give the learned range's outputs.
static void testLearnedNets(void) {
    enum { W = 64, H = 32 };
    static float raw[W * H];
    ramp(raw, W, H, 0.02f, 0.08f);
    int t[TUNE_COUNT];
    for (int i = 0; i < TUNE_COUNT; i++) t[i] = tuneDefault(i);
    RangeParams p;
    CHECK(t[TUNE_RANGE_MODE] == RANGE_MODE_LEARNED);
    rangeParamsFromTune(t, 1.0f, &p);
    CHECK(p.mode == RANGE_MODE_LEARNED && p.net == RANGE_NET_R12 && p.embed == NULL);
    t[TUNE_RANGE_MODE] = RANGE_MODE_LEARNED_R11;
    rangeParamsFromTune(t, 1.0f, &p);
    CHECK(p.mode == RANGE_MODE_LEARNED && p.net == RANGE_NET_R11);
    CHECK(rangeModeLearned(RANGE_MODE_LEARNED) && rangeModeLearned(RANGE_MODE_LEARNED_R11));
    CHECK(!rangeModeLearned(RANGE_MODE_FIXED));
    // The A/B lane steps reach both
    CHECK(TUNE_RANGE_MODE_MAX == RANGE_MODE_LEARNED_R11);

    static float embed[RANGE_EMBED];
    for (int i = 0; i < RANGE_EMBED; i++) embed[i] = 0.05f * (float)((i * 37) % 11) - 0.2f;
    float feat[RANGE_FEATURES], lo, hi;
    rangeFeatures(raw, W * H, feat, &lo, &hi);
    float ls1, ln1, ls2, ln2;
    rangeNet12(feat, logf(hi - lo), embed, &ls1, &ln1);
    rangeNet12(feat, logf(hi - lo), NULL, &ls2, &ln2);
    CHECK(isfinite(ls1) && isfinite(ln1) && isfinite(ls2) && isfinite(ln2));
    CHECK(ls1 >= RANGE_LOG_SHIFT_MIN && ls1 <= RANGE_LOG_SHIFT_MAX);
    CHECK(ln1 >= RANGE_LOG_NEAR_MIN && ln1 <= RANGE_LOG_NEAR_MAX);

    // Through the step: the summary used only for round 12's network, and
    // it moves the result (the head reads it)
    RangeState s;
    RangeOut o, o2, o3;
    t[TUNE_RANGE_MODE] = RANGE_MODE_LEARNED;
    rangeParamsFromTune(t, 1.0f, &p);
    p.embed = embed;
    rangeReset(&s);
    rangeStep(&s, &p, raw, W * H, NULL, 0, 0, 0.05f, 0, &o);
    CHECK(o.embedUsed == 1 && o.mode == RANGE_MODE_LEARNED);
    CHECK_NEAR(o.nearM, expf(ln1), 1e-3 * o.nearM);
    p.embed = NULL;
    rangeReset(&s);
    rangeStep(&s, &p, raw, W * H, NULL, 0, 0, 0.05f, 0, &o2);
    CHECK(o2.embedUsed == 0);
    CHECK_NEAR(o2.nearM, expf(ln2), 1e-3 * o2.nearM);
    t[TUNE_RANGE_MODE] = RANGE_MODE_LEARNED_R11;
    rangeParamsFromTune(t, 1.0f, &p);
    p.embed = embed;
    rangeReset(&s);
    rangeStep(&s, &p, raw, W * H, NULL, 0, 0, 0.05f, 0, &o3);
    CHECK(o3.embedUsed == 0 && o3.mode == RANGE_MODE_LEARNED);
    float ls3, ln3;
    rangeNet(feat, logf(hi - lo), &ls3, &ln3);
    CHECK_NEAR(o3.nearM, expf(ln3), 1e-3 * o3.nearM);
    char buf[256];
    rangeDescribe(&o3, &p, 0.5f, buf, sizeof(buf));
    CHECK(strstr(buf, "R11") != NULL);
}

static void testMapper(void) {
    for (int f = -30; f <= 30; f += 5) {
        float fg = (float)f / 10.0f;
        CHECK_NEAR(rangeMapper(0.0f, fg), 0.0, 1e-4);
        CHECK_NEAR(rangeMapper(1.0f, fg), 1.0, 1e-4);
        float last = -1.0f;
        for (int i = 0; i <= 20; i++) {
            float v = rangeMapper((float)i / 20.0f, fg);
            CHECK(v >= last - 1e-5f);
            last = v;
        }
    }
    CHECK(rangeMapper(0.37f, 0.0f) == 0.37f);
    // iw3/mapper.py values, worked in Python
    CHECK_NEAR(rangeMapper(0.5f, 1.0f), 0.25537040, 1e-4);
    CHECK_NEAR(rangeMapper(0.5f, 2.0f), 0.10395711, 1e-4);
    CHECK_NEAR(rangeMapper(0.5f, 1.5f), 0.17966375, 1e-4);
    CHECK_NEAR(rangeMapper(0.5f, -2.0f), 0.74686885, 1e-4);
    CHECK_NEAR(rangeMapper(0.5f, -3.0f), 0.83457513, 1e-4);
    // The map's tabled curve stays on the curve itself
    enum { W = 200, H = 2 };
    static float raw[W * H], norm[W * H];
    ramp(raw, W, H, 0.0f, 1.0f);
    RangeParams p;
    rangeParamsDefault(&p);
    p.fgScale = 2.5f;
    RangeState s;
    rangeReset(&s);
    RangeOut o;
    rangeStep(&s, &p, raw, W * H, NULL, 0, 0, 0.05f, 0, &o);
    rangeApply(&o, &p, raw, norm, W, H);
    float worst = 0.0f;
    for (int x = 0; x < W; x++) {
        float want = rangeMapper(rangeValue(&o, &p, raw[x]), 2.5f);
        worst = fmaxf(worst, fabsf(norm[x] - want));
    }
    CHECK(worst < 2e-3f);
}

static void testFlat(void) {
    enum { W = 128, H = 72 };
    static unsigned char ui[W * H * 4], nat[W * H * 4];
    srand(8);
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            unsigned char* u = ui + (y * W + x) * 4;
            // Windows of flat colour with lines of "text"
            int inWin = x > 20 && x < 100 && y > 10 && y < 60;
            unsigned char c = inWin ? 245 : 90;
            if (inWin && (y % 6 == 0) && (x % 7 < 4)) c = 20;
            u[0] = u[1] = u[2] = c;
            u[3] = 255;
            unsigned char* n = nat + (y * W + x) * 4;
            for (int k = 0; k < 3; k++) n[k] = (unsigned char)(60 + x + (rand() % 24));
            n[3] = 255;
        }
    }
    float fu = rangeFlatScore(ui, W, H);
    float fn = rangeFlatScore(nat, W, H);
    CHECK(fu > 0.8f);
    CHECK(fn < 0.05f);
    // It takes relief away by its strength
    RangeParams p;
    rangeParamsDefault(&p);
    p.flatStrength = 1.0f;
    static float raw[W * H];
    ramp(raw, W, H, 1.0f, 1.0f);
    RangeState s;
    rangeReset(&s);
    RangeOut o;
    rangeStep(&s, &p, raw, W * H, ui, W, H, 0.05f, 0, &o);
    CHECK_NEAR(o.relief, 1.0f - fu, 1e-5);
}

static void testWindow(void) {
    enum { W = 32, H = 8 };
    static float raw[W * H];
    RangeParams p;
    rangeParamsDefault(&p);
    p.window = 3;
    p.tauS = 0.0f;
    RangeState s;
    rangeReset(&s);
    RangeOut o;
    ramp(raw, W, H, 0.0f, 10.0f);
    rangeStep(&s, &p, raw, W * H, NULL, 0, 0, 0.05f, 0, &o);
    float wideHi = o.hi;
    ramp(raw, W, H, 4.0f, 2.0f);
    rangeStep(&s, &p, raw, W * H, NULL, 0, 0, 0.05f, 0, &o);
    CHECK_NEAR(o.hi, wideHi, 1e-5);
    rangeStep(&s, &p, raw, W * H, NULL, 0, 0, 0.05f, 0, &o);
    rangeStep(&s, &p, raw, W * H, NULL, 0, 0, 0.05f, 0, &o);
    // Three maps later the wide one has left the window
    CHECK(o.hi < 6.1f && o.lo > 3.9f);
}

static void testLanes(void) {
    CHECK(tunePageRows(2) == TUNE_PAGE3_FIRST - TUNE_PAGE2_FIRST);
    CHECK(tunePageRows(2) <= TUNE_PAGE_ROWS && tunePageRows(1) <= TUNE_PAGE_ROWS);
    CHECK(tuneIdAt(2, 0) == TUNE_RANGE_MODE && tuneIdAt(1, 0) == TUNE_TEMPORAL);
    CHECK(tuneIdAt(1, tunePageRows(1) - 1) == TUNE_MERGE);
    CHECK(tuneIdAt(2, tunePageRows(2)) == -1);
    int t[TUNE_COUNT];
    for (int id = 0; id < TUNE_COUNT; id++) t[id] = tuneDefault(id);
    RangeParams p;
    rangeParamsFromTune(t, 1.0f, &p);
    // Out of the box the learned shift; Normalized alone is round 7's path
    CHECK(!rangeIsLegacy(&p) && p.mode == RANGE_MODE_LEARNED);
    t[TUNE_RANGE_MODE] = RANGE_MODE_NORMALIZED;
    rangeParamsFromTune(t, 1.0f, &p);
    CHECK(rangeIsLegacy(&p));
    CHECK(tuneFlip(TUNE_RANGE_MODE, RANGE_MODE_LEARNED, &t[0]) == RANGE_MODE_NORMALIZED);
    for (int id = TUNE_PAGE2_FIRST; id < TUNE_COUNT; id++) {
        CHECK(tuneDefault(id) >= tuneMin(id) && tuneDefault(id) <= tuneMax(id));
        int pid, units;
        CHECK(tuneUnpack(tunePack(id, tuneMax(id)), &pid, &units) && pid == id
              && units == tuneMax(id));
        CHECK(tuneUnpack(tunePack(id, tuneMin(id)), &pid, &units) && units == tuneMin(id));
    }
    char buf[256];
    RangeOut o;
    memset(&o, 0, sizeof(o));
    o.mode = RANGE_MODE_LEARNED;
    o.nearM = 1.5f;
    o.farM = 4.0f;
    rangeDescribe(&o, &p, 0.4f, buf, sizeof(buf));
    CHECK(strstr(buf, "Learned shift") != NULL && strstr(buf, "40%") != NULL);
}

// What a map costs on the stage thread at 512x288, per mode (desktop CPU)
static void timeModes(void) {
    enum { W = 512, H = 288 };
    static float raw[W * H], norm[W * H];
    static unsigned char guide[W * H * 4];
    for (int i = 0; i < W * H; i++) {
        raw[i] = 0.02f + 0.1f * (float)((i * 7919) % 1000) / 1000.0f;
        guide[i * 4] = guide[i * 4 + 1] = guide[i * 4 + 2] = (unsigned char)(i % 251);
    }
    const struct { const char* name; int mode, kind; float flat, fg; } RUNS[] = {
        { "normalized", RANGE_MODE_NORMALIZED, 0, 0.0f, 0.0f },
        { "fixed", RANGE_MODE_FIXED, 0, 0.0f, 0.0f },
        { "learned disparity", RANGE_MODE_LEARNED, RANGE_SCALE_DISPARITY, 0.0f, 0.0f },
        { "learned cap", RANGE_MODE_LEARNED, RANGE_SCALE_CAP, 0.0f, 0.0f },
        { "learned cap + flat + foreground", RANGE_MODE_LEARNED, RANGE_SCALE_CAP, 1.0f, 1.5f },
    };
    for (unsigned r = 0; r < sizeof(RUNS) / sizeof(RUNS[0]); r++) {
        RangeParams p;
        rangeParamsDefault(&p);
        p.mode = RUNS[r].mode;
        p.scaleKind = RUNS[r].kind;
        p.flatStrength = RUNS[r].flat;
        p.fgScale = RUNS[r].fg;
        RangeState s;
        rangeReset(&s);
        RangeOut o;
        struct timespec t0, t1;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        for (int k = 0; k < 20; k++) {
            rangeStep(&s, &p, raw, W * H, guide, W, H, 0.05f, 0, &o);
            rangeApply(&o, &p, raw, norm, W, H);
        }
        clock_gettime(CLOCK_MONOTONIC, &t1);
        double ms = ((t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6) / 20.0;
        printf("range mode %s at %dx%d: %.2f ms a map\n", RUNS[r].name, W, H, ms);
        CHECK(ms < 50.0);
    }
}

int main(void) {
    timeModes();
    testFeatures();
    testNormalizedAndMax();
    testFixed();
    testSoftCap();
    testLearned();
    testLearnedNets();
    testMapper();
    testFlat();
    testWindow();
    testLanes();
    return checksDone("xr_depthrange");
}
