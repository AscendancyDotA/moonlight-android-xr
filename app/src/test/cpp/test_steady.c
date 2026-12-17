// Round 9's steadying of the depth (xr_steady.c): the per texel One Euro
// filter that holds a still texel and lets a moving one through, its colour
// pass and dead band, the cut hold, the mesh ramp and the range lock.
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "xr_steady.h"
#include "xr_tune.h"

static SteadyParams defaults(void) {
    int tune[TUNE_COUNT];
    for (int i = 0; i < TUNE_COUNT; i++) {
        tune[i] = tuneDefault(i);
    }
    SteadyParams p;
    steadyParamsFromTune(tune, &p);
    return p;
}

static void testLanes(void) {
    // Every lane of the Steady page steps evenly to its ends, and its default
    // sits on a step
    for (int row = 0; row < tunePageRows(3); row++) {
        int id = tuneIdAt(3, row);
        CHECK(tuneSteps(id) * tuneStep(id) == tuneMax(id) - tuneMin(id));
        CHECK((tuneDefault(id) - tuneMin(id)) % tuneStep(id) == 0);
        CHECK(tunePageOf(id) == 3);
    }
    // Round 11's two rows are appended to the ids and shown at the page's end
    CHECK(tunePageRows(3) == TUNE_PAGE4_FIRST - TUNE_PAGE3_FIRST + TUNE_STEADY_EXTRA2_ROWS
          + TUNE_STEADY_EXTRA_ROWS);
    // Round 14's two rows stand between the page's own and round 11's
    CHECK(tuneIdAt(3, TUNE_PAGE4_FIRST - TUNE_PAGE3_FIRST) == TUNE_GAUGE);
    CHECK(tuneIdAt(3, TUNE_PAGE4_FIRST - TUNE_PAGE3_FIRST + 1) == TUNE_PULSE_TEST);
    CHECK(tuneDefault(TUNE_PULSE_TEST) == PULSE_TEST_OFF);
    CHECK(tuneIdAt(3, 0) == TUNE_STEADY);
    CHECK(tuneIdAt(3, TUNE_PAGE4_FIRST - TUNE_PAGE3_FIRST - 1) == TUNE_RANGE_LOCK);
    CHECK(tuneIdAt(3, tunePageRows(3) - 2) == TUNE_INPUT_HOLD);
    CHECK(tuneIdAt(3, tunePageRows(3) - 1) == TUNE_GRID_FILTER);
    CHECK(tuneIdAt(3, tunePageRows(3)) == -1);
    CHECK(tunePageRows(3) <= TUNE_PAGE_ROWS);
    // The Range page now ends where the Steady page starts
    CHECK(tuneIdAt(2, tunePageRows(2) - 1) == TUNE_FLAT);
}

static void testParams(void) {
    SteadyParams p = defaults();
    // The default strength is 8 Hz times 0.02 to its share
    CHECK_NEAR(p.minCutoffHz, 8.0 * pow(0.02, TUNE_STEADY_DEF / 100.0), 1e-4);
    CHECK_NEAR(p.beta, TUNE_STEADY_SPEED_DEF * 0.2, 1e-6);
    CHECK(p.guideThresh == TUNE_MOTION_PASS_DEF);
    CHECK(steadyOn(&p));
    int tune[TUNE_COUNT];
    for (int i = 0; i < TUNE_COUNT; i++) tune[i] = tuneDefault(i);
    tune[TUNE_STEADY] = 0;
    tune[TUNE_DEADBAND] = 0;
    steadyParamsFromTune(tune, &p);
    CHECK(!steadyOn(&p));
    // Stronger is calmer: the cutoff falls all the way along the lane
    float last = 1e9f;
    for (int u = 5; u <= 100; u += 5) {
        tune[TUNE_STEADY] = u;
        steadyParamsFromTune(tune, &p);
        CHECK(p.minCutoffHz < last);
        last = p.minCutoffHz;
    }
}

static void testAlpha(void) {
    CHECK_NEAR(steadyAlpha(0.0f, 0.05f), 1.0, 1e-6);
    CHECK_NEAR(steadyAlpha(1.0f, 0.0f), 1.0, 1e-6);
    float a = steadyAlpha(1.0f, 0.05f);
    CHECK(a > 0.2f && a < 0.3f);
    CHECK(steadyAlpha(10.0f, 0.05f) > a);
}

// A texel of 1 with noise of 1 % of the span: the filter's spread is a
// small part of the raw one
static void testStillNoise(void) {
    SteadyParams p = defaults();
    p.guideThresh = 0;
    enum { N = 400 };
    float x = 0, dx = 0, out = 0;
    srand(3);
    double s = 0, s2 = 0, r = 0, r2 = 0;
    int used = 0;
    for (int i = 0; i < N; i++) {
        float noise = ((float)rand() / (float)RAND_MAX - 0.5f) * 0.02f * 1.7320508f * 2.0f;
        float v = 1.0f + noise;
        steadyBlend(&x, &dx, &out, &v, NULL, NULL, NULL, NULL, 1, 1, 0.05f, 1.0f, &p, i == 0);
        if (i >= 40) {
            s += out; s2 += (double)out * out;
            r += v; r2 += (double)v * v;
            used++;
        }
    }
    double sd = sqrt(s2 / used - (s / used) * (s / used));
    double rd = sqrt(r2 / used - (r / used) * (r / used));
    CHECK(sd < rd * 0.5);
}

// A real change of half the span: most of it in one map, all of it soon
static void testStepFollows(void) {
    SteadyParams p = defaults();
    p.guideThresh = 0;
    float x = 0, dx = 0, out = 0;
    float v = 0.0f;
    steadyBlend(&x, &dx, &out, &v, NULL, NULL, NULL, NULL, 1, 1, 0.05f, 1.0f, &p, 1);
    for (int i = 0; i < 10; i++) {
        steadyBlend(&x, &dx, &out, &v, NULL, NULL, NULL, NULL, 1, 1, 0.05f, 1.0f, &p, 0);
    }
    v = 0.5f;
    int maps = 0;
    while (out < 0.45f && maps < 50) {
        steadyBlend(&x, &dx, &out, &v, NULL, NULL, NULL, NULL, 1, 1, 0.05f, 1.0f, &p, 0);
        maps++;
    }
    // A plain average slow enough for the same calm would take far longer
    CHECK(maps <= 4);
}

static void testGuidePass(void) {
    SteadyParams p = defaults();
    enum { W = 8, H = 4 };
    float x[W * H], dx[W * H], out[W * H], v[W * H];
    unsigned char g0[W * H * 4], g1[W * H * 4], mask[W * H], tmp[W * H];
    memset(g0, 100, sizeof(g0));
    memcpy(g1, g0, sizeof(g1));
    for (int i = 0; i < W * H; i++) v[i] = 0.2f;
    steadyBlend(x, dx, out, v, g0, NULL, mask, tmp, W, H, 0.05f, 1.0f, &p, 1);
    // One guide texel moves hard: texel (6, 1) bottom row first is row 2 top
    // first; everything within the radius passes, the far corner does not
    unsigned char* t = g1 + ((size_t)1 * W + 6) * 4;
    t[0] = 250; t[1] = 250; t[2] = 250;
    for (int i = 0; i < W * H; i++) v[i] = 0.6f;
    int passed = steadyBlend(x, dx, out, v, g1, g0, mask, tmp, W, H, 0.05f, 1.0f, &p, 0);
    CHECK(passed > 0);
    CHECK_NEAR(out[2 * W + 6], 0.6, 1e-6);
    CHECK_NEAR(out[2 * W + 4], 0.6, 1e-6);
    CHECK(out[0] < 0.6f);
    // The mask grows by the radius both ways and no further
    int n = steadyMotionMask(g1, g0, W, H, p.guideThresh, 1, mask, tmp);
    CHECK(n == 9);
    CHECK(mask[2 * W + 6] && mask[1 * W + 5] && mask[3 * W + 7]);
    CHECK(!mask[2 * W + 4] && !mask[0]);
}

static void testNaN(void) {
    SteadyParams p = defaults();
    float x = 0, dx = 0, out = 0;
    float v = 0.3f;
    steadyBlend(&x, &dx, &out, &v, NULL, NULL, NULL, NULL, 1, 1, 0.05f, 1.0f, &p, 1);
    v = NAN;
    steadyBlend(&x, &dx, &out, &v, NULL, NULL, NULL, NULL, 1, 1, 0.05f, 1.0f, &p, 0);
    CHECK_NEAR(out, 0.3, 1e-6);
    CHECK(isfinite(x) && isfinite(dx));
    // A texel gone bad takes the next good value
    x = NAN;
    v = 0.7f;
    steadyBlend(&x, &dx, &out, &v, NULL, NULL, NULL, NULL, 1, 1, 0.05f, 1.0f, &p, 0);
    CHECK_NEAR(out, 0.7, 1e-6);
}

static void testDeadBand(void) {
    SteadyParams p = { 0.0f, 0.0f, 1.0f, 0.01f, 0 };
    CHECK(steadyOn(&p));
    float x = 0, dx = 0, out = 0;
    float v = 0.5f;
    steadyBlend(&x, &dx, &out, &v, NULL, NULL, NULL, NULL, 1, 1, 0.05f, 1.0f, &p, 1);
    v = 0.505f;
    steadyBlend(&x, &dx, &out, &v, NULL, NULL, NULL, NULL, 1, 1, 0.05f, 1.0f, &p, 0);
    CHECK_NEAR(out, 0.5, 1e-6);
    v = 0.52f;
    steadyBlend(&x, &dx, &out, &v, NULL, NULL, NULL, NULL, 1, 1, 0.05f, 1.0f, &p, 0);
    CHECK_NEAR(out, 0.52, 1e-6);
}

static void testCutHold(void) {
    // Plain without a hold, nothing cut without a cut
    CHECK(steadyCut(0, 0.07f, 0.06f, 0.0f));
    CHECK(!steadyCut(1, 0.05f, 0.06f, 0.0f));
    CHECK(!steadyCut(1, 0.5f, 0.0f, 0.3f));
    // An edge wobbling 10 % round the cut keeps its first side with a 30 %
    // hold, and flips every map without
    int a = 0, b = 0, flipsA = 0, flipsB = 0;
    for (int i = 0; i < 20; i++) {
        float e = 0.06f * (i % 2 ? 1.1f : 0.9f);
        int na = steadyCut(a, e, 0.06f, 0.3f);
        int nb = steadyCut(b, e, 0.06f, 0.0f);
        flipsA += na != a;
        flipsB += nb != b;
        a = na;
        b = nb;
    }
    CHECK(flipsA == 0);
    CHECK(flipsB >= 19);
    // A clear move past the band still goes over at once
    CHECK(steadyCut(0, 0.06f * 1.4f, 0.06f, 0.3f));
    CHECK(!steadyCut(1, 0.06f * 0.6f, 0.06f, 0.3f));
}

static void testRamp(void) {
    CHECK_NEAR(steadyRamp(0.0f, 0.05f, 0.0f), 1.0, 1e-6);
    CHECK_NEAR(steadyRamp(0.0f, 0.05f, 0.5f), 0.0, 1e-6);
    CHECK_NEAR(steadyRamp(0.0125f, 0.05f, 0.5f), 0.5, 1e-5);
    CHECK_NEAR(steadyRamp(0.03f, 0.05f, 0.5f), 1.0, 1e-6);
    CHECK_NEAR(steadyRamp(0.05f, 0.05f, 1.0f), 1.0, 1e-6);
    CHECK_NEAR(steadyRamp(0.01f, 0.0f, 1.0f), 1.0, 1e-6);
}

static void testLock(void) {
    SteadyLock s;
    memset(&s, 0, sizeof(s));
    float lo = 0.0f, hi = 1.0f, share = 0.5f;
    steadyLockStep(&s, &lo, &hi, &share, 0.5f, 0.05f, 0);
    CHECK_NEAR(hi, 1.0, 1e-6);
    // 2 % of the span inside the 4 % band: held, drifting only a little
    lo = 0.0f; hi = 1.02f; share = 0.505f;
    steadyLockStep(&s, &lo, &hi, &share, 0.5f, 0.05f, 0);
    CHECK(hi < 1.001f && hi > 1.0f);
    CHECK(share < 0.5005f);
    // Past it: taken at once
    lo = 0.0f; hi = 1.2f; share = 0.7f;
    steadyLockStep(&s, &lo, &hi, &share, 0.5f, 0.05f, 0);
    CHECK_NEAR(hi, 1.2, 1e-6);
    CHECK_NEAR(share, 0.7, 1e-6);
    // A cut takes what comes
    lo = 0.1f; hi = 1.21f; share = 0.71f;
    steadyLockStep(&s, &lo, &hi, &share, 0.5f, 0.05f, 1);
    CHECK_NEAR(lo, 0.1, 1e-6);
    CHECK_NEAR(share, 0.71, 1e-6);
    // Off passes everything
    lo = 0.11f; hi = 1.22f; share = 0.72f;
    steadyLockStep(&s, &lo, &hi, &share, 0.0f, 0.05f, 0);
    CHECK_NEAR(hi, 1.22, 1e-6);
}

// Round 11: the colour pass's reach grows with the map, from 2 texels on the
// 288 short side it was set on
static void testPassRadius(void) {
    CHECK(steadyPassRadius(512, 288) == 2);
    CHECK(steadyPassRadius(288, 512) == 2);
    CHECK(steadyPassRadius(256, 144) == 2);
    CHECK(steadyPassRadius(672, 384) == 3);
    CHECK(steadyPassRadius(896, 512) == 4);
    CHECK(steadyPassRadius(1024, 576) == 4);
}

int main(void) {
    testLanes();
    testPassRadius();
    testParams();
    testAlpha();
    testStillNoise();
    testStepFollows();
    testGuidePass();
    testNaN();
    testDeadBand();
    testCutHold();
    testRamp();
    testLock();
    return checksDone("xr_steady");
}
