// Round 9's jitter and lag check, second half: the clips
// tools/round9/clip_maps.py made, run through the stage thread's own
// post-process (xr_depthmap.c, xr_steady.c and xr_depthrange.c, the very
// functions nativeUploadDepth calls, in its order) under each filter, at the
// owner's 20 maps a second, with the default range mode (Learned shift).
//
// What it says per filter, the depth as the diorama draws it (a 1.2 m wide
// object at 30 % relief, so the full range is 360 mm times the range mode's
// share) and as the screen does (disparity in pixels of a 1920 wide picture
// at the default separation):
//   still   per texel standard deviation over the maps after the first second
//   pan     per texel RMS of the second difference over time, the frame to
//           frame tremble a steady pan would not have
//   flips   the share of the diorama's grid vertices whose cut flag flips per
//           map (grid 256 along the long side, cut 6 %), still and pan
//   step    maps until the object that appears has 90 % of its depth
//   move    the share of a moving edge's depth change still owed the map it
//           happens (0 follows at once, 1 not at all)
//   share   the relief share's and the range ends' standard deviation
//
//   steady <clip-dir>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "xr_depthmap.h"
#include "xr_depthrange.h"
#include "xr_steady.h"
#include "xr_tune.h"

#define RATE 20.0f
#define DIO_MM (1200.0f * 0.30f)
// The screen: ZipDepth's default separation (MidasDepthSource, 6 tenths of a
// percent of the picture's width) on a 1920 px picture, times the same share
#define SCREEN_SEP 0.006f
#define SCREEN_PX 1920.0f

typedef struct {
    int n, w, h, stepAt, bx0, by0, bx1, by1;
    float* raw;
    unsigned char* guide;
} Clip;

static void* readAll(const char* path, size_t want) {
    FILE* f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    void* b = malloc(want);
    if (fread(b, 1, want, f) != want) { fprintf(stderr, "%s: short\n", path); exit(1); }
    fclose(f);
    return b;
}

static void loadClip(const char* dir, const char* name, Clip* c) {
    char p[1024];
    snprintf(p, sizeof(p), "%s/%s_shape.txt", dir, name);
    FILE* f = fopen(p, "r");
    if (!f) { perror(p); exit(1); }
    if (fscanf(f, "%d %d %d %d %d %d %d %d", &c->n, &c->w, &c->h, &c->stepAt, &c->bx0, &c->by0,
               &c->bx1, &c->by1) != 8) { fprintf(stderr, "bad shape\n"); exit(1); }
    fclose(f);
    size_t count = (size_t)c->w * c->h;
    snprintf(p, sizeof(p), "%s/%s_raw.f32", dir, name);
    c->raw = readAll(p, (size_t)c->n * count * sizeof(float));
    snprintf(p, sizeof(p), "%s/%s_guide.u8", dir, name);
    c->guide = readAll(p, (size_t)c->n * count * 4);
}

typedef struct {
    const char* name;
    int tauMs, still, freeze;
    int steady, speed, deadband, motionPass, lock;
} Post;

// The uploaded map (0..1, bottom row first like the texture) and the relief
// share, per map
typedef struct {
    float* v;
    float* share;
    float* lo;
    float* hi;
} Run;

static void runPost(const Post* p, const Clip* c, Run* r) {
    int n = c->n, w = c->w, h = c->h;
    size_t count = (size_t)w * h;
    float* avg = calloc(count, sizeof(float));
    float* sx = calloc(count, sizeof(float));
    float* sdx = calloc(count, sizeof(float));
    float* sout = calloc(count, sizeof(float));
    float* norm = calloc(count, sizeof(float));
    unsigned char* mask = malloc(count);
    unsigned char* mtmp = malloc(count);
    r->v = malloc((size_t)n * count * sizeof(float));
    r->share = malloc(n * sizeof(float));
    r->lo = malloc(n * sizeof(float));
    r->hi = malloc(n * sizeof(float));
    int tune[TUNE_COUNT];
    for (int i = 0; i < TUNE_COUNT; i++) tune[i] = tuneDefault(i);
    tune[TUNE_STEADY] = p->steady;
    tune[TUNE_STEADY_SPEED] = p->speed;
    tune[TUNE_DEADBAND] = p->deadband;
    tune[TUNE_MOTION_PASS] = p->motionPass;
    SteadyParams sp;
    steadyParamsFromTune(tune, &sp);
    RangeParams rp;
    rangeParamsFromTune(tune, 1.0f, &rp);
    RangeState rs;
    rangeReset(&rs);
    SteadyLock lock = { 0, 0, 0, 0 };
    DepthStill still = { 0, 0 };
    float dt = 1.0f / RATE;
    int haveAvg = 0, haveSteady = 0, haveLast = 0;
    float lastSpan = 0.0f;
    float* lastV = calloc(count, sizeof(float));
    float lastShare = 1.0f, lastLo = 0, lastHi = 1;
    for (int i = 0; i < n; i++) {
        const float* raw = c->raw + (size_t)i * count;
        const unsigned char* g = c->guide + (size_t)i * count * 4;
        const unsigned char* prev = i > 0 ? c->guide + (size_t)(i - 1) * count * 4 : NULL;
        const float* src = raw;
        int frozen = 0;
        if (p->still > 0 || p->freeze) {
            float aMove = p->tauMs > 0 ? depthTauAlpha(dt, p->tauMs / 1000.0f) : 1.0f;
            float aStill = p->still > 0
                    ? depthTauAlpha(dt, p->tauMs / 1000.0f + 5.0f * p->still / 100.0f) : aMove;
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
        if (steadyOn(&sp)) {
            float span = lastSpan;
            if (!(span > 0.0f)) {
                float lo, hi;
                robustRange(src, (int)count, &lo, &hi);
                span = hi - lo;
            }
            steadyBlend(sx, sdx, sout, src, g, prev, mask, mtmp, w, h, dt, span, &sp, !haveSteady);
            haveSteady = 1;
            src = sout;
        }
        if (!(frozen && haveLast)) {
            RangeOut o;
            rangeStep(&rs, &rp, src, (int)count, g, w, h, dt, i == 0, &o);
            steadyLockStep(&lock, &o.lo, &o.hi, &o.relief, p->lock / 100.0f, dt, i == 0);
            rangeApply(&o, &rp, src, norm, w, h);
            for (size_t k = 0; k < count; k++) {
                float v = norm[k] < 0 ? 0 : norm[k] > 1 ? 1 : norm[k];
                lastV[k] = (float)(int)(v * 255.0f + 0.5f) / 255.0f;
            }
            lastShare = o.relief;
            lastLo = o.lo;
            lastHi = o.hi;
            lastSpan = o.hi - o.lo;
            haveLast = 1;
        }
        memcpy(r->v + (size_t)i * count, lastV, count * sizeof(float));
        r->share[i] = lastShare;
        r->lo[i] = lastLo;
        r->hi[i] = lastHi;
    }
    free(avg); free(sx); free(sdx); free(sout); free(norm); free(lastV); free(mask); free(mtmp);
}

static void freeRun(Run* r) {
    free(r->v); free(r->share); free(r->lo); free(r->hi);
}

// The diorama's depth of a texel of map i in mm (plane cancels in every
// difference taken below)
static float mm(const Run* r, size_t count, int i, size_t k) {
    return r->v[(size_t)i * count + k] * DIO_MM * r->share[i];
}

// The same texel as the screen's disparity, px
static float px(const Run* r, size_t count, int i, size_t k) {
    return r->v[(size_t)i * count + k] * SCREEN_SEP * SCREEN_PX * r->share[i];
}

static double stillStd(const Run* r, const Clip* c, int skip, double* pctOut, double* pxOut) {
    size_t count = (size_t)c->w * c->h;
    double acc = 0, accV = 0;
    int used = c->n - skip;
    for (size_t k = 0; k < count; k++) {
        double s = 0, s2 = 0, sv = 0, sv2 = 0;
        for (int i = skip; i < c->n; i++) {
            double z = mm(r, count, i, k);
            double v = px(r, count, i, k);
            s += z; s2 += z * z; sv += v; sv2 += v * v;
        }
        double m = s / used, var = s2 / used - m * m;
        double mv = sv / used, varv = sv2 / used - mv * mv;
        acc += var > 0 ? sqrt(var) : 0;
        accV += varv > 0 ? sqrt(varv) : 0;
    }
    *pxOut = accV / count;
    // As a share of the full range: the screen's px over its whole range
    *pctOut = accV / count / (SCREEN_SEP * SCREEN_PX) * 100.0;
    return acc / count;
}

// RMS of the second difference over time, per texel, mm
static double tremble(const Run* r, const Clip* c, int skip, double* pxOut) {
    size_t count = (size_t)c->w * c->h;
    double acc = 0, accV = 0;
    long cnt = 0;
    for (int i = skip + 1; i < c->n - 1; i++) {
        for (size_t k = 0; k < count; k += 3) {
            double d2 = mm(r, count, i + 1, k) - 2 * mm(r, count, i, k) + mm(r, count, i - 1, k);
            double v2 = px(r, count, i + 1, k) - 2 * px(r, count, i, k) + px(r, count, i - 1, k);
            acc += d2 * d2;
            accV += v2 * v2;
            cnt++;
        }
    }
    *pxOut = sqrt(accV / cnt);
    return sqrt(acc / cnt);
}

// The share of grid vertices whose cut flag flips per map
static double cutFlips(const Run* r, const Clip* c, int skip, float hold) {
    int cols = 256;
    int rows = (int)lroundf(cols * (float)c->h / (float)c->w);
    size_t count = (size_t)c->w * c->h;
    unsigned char* state = calloc((size_t)cols * rows, 1);
    long flips = 0, total = 0;
    float cut = 0.06f;
    float cellX = (float)(c->w - 1) / (cols - 1), cellY = (float)(c->h - 1) / (rows - 1);
    for (int i = 0; i < c->n; i++) {
        const float* v = r->v + (size_t)i * count;
        for (int gy = 1; gy < rows - 1; gy++) {
            for (int gx = 1; gx < cols - 1; gx++) {
                int x = (int)lroundf(gx * cellX), y = (int)lroundf(gy * cellY);
                int xl = (int)lroundf((gx - 1) * cellX), xr = (int)lroundf((gx + 1) * cellX);
                int yb = (int)lroundf((gy - 1) * cellY), yt = (int)lroundf((gy + 1) * cellY);
                float d = v[(size_t)y * c->w + x];
                float e = fmaxf(fmaxf(fabsf(v[(size_t)y * c->w + xl] - d),
                                      fabsf(v[(size_t)y * c->w + xr] - d)),
                                fmaxf(fabsf(v[(size_t)yb * c->w + x] - d),
                                      fabsf(v[(size_t)yt * c->w + x] - d)));
                // The share scales what the mesh draws, not the cut test,
                // which reads the map itself
                unsigned char* s = &state[(size_t)gy * cols + gx];
                int now = steadyCut(i == 0 ? e > cut : *s, e, cut, hold);
                if (i > skip) {
                    flips += now != *s;
                    total++;
                }
                *s = (unsigned char)now;
            }
        }
    }
    free(state);
    return total ? (double)flips / total * 100.0 : 0.0;
}

// Maps after the step until the object region has 90 % of the change the
// unfiltered pipeline makes there
static int stepLag(const Run* r, const Run* ref, const Clip* c) {
    size_t count = (size_t)c->w * c->h;
    int at = c->stepAt;
    for (int i = at; i < c->n; i++) {
        double num = 0, den = 0;
        for (int y = c->by0 + 2; y < c->by1 - 2; y++) {
            // The run's maps are bottom row first
            int row = c->h - 1 - y;
            for (int x = c->bx0 + 2; x < c->bx1 - 2; x++) {
                size_t k = (size_t)row * c->w + x;
                // In map units: the filters' range modes give slightly
                // different shares, which would read as a change never made
                double before = r->v[(size_t)(at - 1) * count + k];
                double target = 0;
                for (int j = at + 3; j < c->n; j++) target += ref->v[(size_t)j * count + k];
                target /= (c->n - at - 3);
                double want = target - before;
                if (fabs(want) < 0.05) continue;
                num += (r->v[(size_t)i * count + k] - before) * (want > 0 ? 1 : -1);
                den += fabs(want);
            }
        }
        if (den > 0 && num / den >= 0.9) {
            return i - at;
        }
    }
    return c->n - at;
}

// How far behind a moving edge is, in maps: where the unfiltered pipeline's
// map moves by more than 8 % of the range, how far the filtered one is from
// it, over how far it moved in that map (0 keeps up, 1 a whole map behind)
static double moveOwedAt(const Run* r, const Run* ref, const Clip* c, int skip, double thr) {
    size_t count = (size_t)c->w * c->h;
    double owed = 0, want = 0;
    for (int i = skip + 1; i < c->n; i++) {
        for (size_t k = 0; k < count; k++) {
            double a = ref->v[(size_t)(i - 1) * count + k], b = ref->v[(size_t)i * count + k];
            double ch = b - a;
            if (fabs(ch) < thr) continue;
            owed += fabs(r->v[(size_t)i * count + k] - b);
            want += fabs(ch);
        }
    }
    return want > 0 ? owed / want : 0;
}

static double moveOwed(const Run* r, const Run* ref, const Clip* c, int skip) {
    return moveOwedAt(r, ref, c, skip, 0.08);
}

static double seriesStd(const float* s, int from, int to) {
    double m = 0, m2 = 0;
    int n = to - from;
    for (int i = from; i < to; i++) { m += s[i]; m2 += (double)s[i] * s[i]; }
    m /= n;
    double v = m2 / n - m * m;
    return v > 0 ? sqrt(v) : 0;
}

int main(int argc, char** argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: steady clip-dir\n");
        return 2;
    }
    Clip still, pan, step, move;
    loadClip(argv[1], "still", &still);
    loadClip(argv[1], "pan", &pan);
    loadClip(argv[1], "step", &step);
    loadClip(argv[1], "move", &move);
    int skip = (int)RATE;

    static const Post POSTS[] = {
        //  name                                        tau  still frz  stdy spd  db  pass lock
        { "raw model (no averaging)",                    0,   0,  0,    0,  0,  0,   0,   0 },
        { "round 8 default (60 ms, still 60%, freeze)",  60, 60,  1,    0,  0,  0,   0,   0 },
        { "round 8, no freeze (60 ms, still 60%)",       60, 60,  0,    0,  0,  0,   0,   0 },
        { "plain average 60 ms",                         60,  0,  0,    0,  0,  0,   0,   0 },
        { "plain average 300 ms",                       300,  0,  0,    0,  0,  0,   0,   0 },
        { "steady 60%, speed 50",                         0,  0,  0,   60, 50,  0,   0,   0 },
        { "steady 80%, speed 30",                         0,  0,  0,   80, 30,  0,   0,   0 },
        { "steady 80%, speed 30, pass 48",                0,  0,  0,   80, 30,  0,  48,   0 },
        { "steady 80%, speed 30, pass 96",                0,  0,  0,   80, 30,  0,  96,   0 },
        { "steady 80%, speed 20, pass 96",                0,  0,  0,   80, 20,  0,  96,   0 },
        { "steady 100%, speed 30, pass 96",               0,  0,  0,  100, 30,  0,  96,   0 },
        { "steady 100%, speed 20, pass 96",               0,  0,  0,  100, 20,  0,  96,   0 },
        { "steady 80%, speed 30, pass 144",               0,  0,  0,   80, 30,  0, 144,   0 },
        { "steady 80%, speed 30, pass 96, db 0.3%",       0,  0,  0,   80, 30,  3,  96,   0 },
        { "steady 80%, speed 30, pass 96, lock 50%",      0,  0,  0,   80, 30,  0,  96,  50 },
        { "steady 100%, speed 20, pass 96, lock 50%",     0,  0,  0,  100, 20,  0,  96,  50 },
        { "steady 80%, speed 30, pass 96, lock 100%",     0,  0,  0,   80, 30,  0,  96, 100 },
        { "lock 50% only",                                0,  0,  0,    0,  0,  0,   0,  50 },
    };


    int posts = (int)(sizeof(POSTS) / sizeof(POSTS[0]));
    Run refStep, refMove, refPan;
    runPost(&POSTS[0], &step, &refStep);
    runPost(&POSTS[0], &move, &refMove);
    runPost(&POSTS[0], &pan, &refPan);
    printf("%dx%d maps at %.0f/s; diorama 1.2 m wide at 30%% relief (360 mm full range times the "
           "share), screen %.1f%% separation on %0.f px\n", still.w, still.h, RATE,
           SCREEN_SEP * 100.0f, SCREEN_PX);
    printf("%-46s | still std: mm  %%rng  px | pan tremble: mm   px | flips%% still pan |"
           " step maps | move owed | pan owed | share std still pan\n", "filter");
    for (int i = 0; i < posts; i++) {
        Run a, b, s3, m4;
        runPost(&POSTS[i], &still, &a);
        runPost(&POSTS[i], &pan, &b);
        runPost(&POSTS[i], &step, &s3);
        runPost(&POSTS[i], &move, &m4);
        double pct, px, px2, dpx;
        double sd = stillStd(&a, &still, skip, &pct, &px);
        double tr = tremble(&b, &pan, skip, &px2);
        double fs = cutFlips(&a, &still, skip, 0.0f), fp = cutFlips(&b, &pan, skip, 0.0f);
        int lag = stepLag(&s3, &refStep, &step);
        double owed = moveOwed(&m4, &refMove, &move, skip);
        double panOwed = moveOwedAt(&b, &refPan, &pan, skip, 0.03);
        if (getenv("STEADY_DEBUG")) {
            size_t cc = (size_t)still.w * still.h;
            fprintf(stderr, "  dbg share %.4f %.4f lo %.4g hi %.4g v[mid] %.4f\n", a.share[30],
                    a.share[59], a.lo[30], a.hi[30], a.v[(size_t)30 * cc + cc / 2]);
        }
        (void)dpx;
        printf("%-46s | %6.2f %5.3f %5.3f | %6.2f %6.3f | %5.2f %5.2f | %2d (%3d ms) | %5.2f |"
               "  %5.2f   | %.4f %.4f\n", POSTS[i].name, sd, pct, px, tr, px2, fs, fp, lag, lag * 50,
               owed, panOwed, seriesStd(a.share, skip, still.n), seriesStd(b.share, skip, pan.n));
        freeRun(&a); freeRun(&b); freeRun(&s3); freeRun(&m4);
    }

    // The cut hold on its own, on the raw pipeline and on the chosen filter
    printf("\ncut flips per map (%% of grid vertices), cut 6%%, by hold:\n");
    static const int HOLDS[] = { 0, 10, 20, 30, 50 };
    for (int pi = 0; pi < 2; pi++) {
        const Post* p = pi == 0 ? &POSTS[0] : &POSTS[14];
        Run a, b;
        runPost(p, &still, &a);
        runPost(p, &pan, &b);
        printf("  %s:\n", p->name);
        for (size_t hI = 0; hI < sizeof(HOLDS) / sizeof(HOLDS[0]); hI++) {
            printf("    hold %2d%%: still %.3f%%, pan %.3f%%\n", HOLDS[hI],
                   cutFlips(&a, &still, skip, HOLDS[hI] / 100.0f),
                   cutFlips(&b, &pan, skip, HOLDS[hI] / 100.0f));
        }
        freeRun(&a); freeRun(&b);
    }

    // The mesh ramp: the pan's per map step of the diorama's depth spread
    // over display frames at 90 Hz, and what it costs in delay
    printf("\nmesh ramp at 20 maps/s on a 90 Hz display (pan, raw pipeline):\n");
    {
        Run b;
        runPost(&POSTS[0], &pan, &b);
        size_t count = (size_t)pan.w * pan.h;
        double maxStep = 0, meanStep = 0;
        long cnt = 0;
        for (int i = skip + 1; i < pan.n; i++) {
            for (size_t k = 0; k < count; k += 3) {
                double d = fabs(mm(&b, count, i, k) - mm(&b, count, i - 1, k));
                meanStep += d;
                if (d > maxStep) maxStep = d;
                cnt++;
            }
        }
        meanStep /= cnt;
        static const int RAMPS[] = { 0, 25, 50, 75, 100 };
        for (size_t ri = 0; ri < sizeof(RAMPS) / sizeof(RAMPS[0]); ri++) {
            float share = RAMPS[ri] / 100.0f;
            // Display frames the change is spread over, and the largest share
            // of it any one display frame shows
            float frames = share * 90.0f / RATE;
            float perFrame = frames <= 1.0f ? 1.0f : 1.0f / frames;
            printf("  ramp %3d%%: a map's change over %.1f display frames, the largest step on one "
                   "frame %.0f%% of it (mean %.2f mm, a texel's largest %.1f mm), %.1f ms later "
                   "on average\n", RAMPS[ri], frames < 1 ? 1.0f : frames, perFrame * 100.0f,
                   meanStep * perFrame, maxStep * perFrame, share * 1000.0f / RATE * 0.5f);
        }
        freeRun(&b);
    }
    freeRun(&refStep);
    freeRun(&refMove);
    freeRun(&refPan);
    return 0;
}
