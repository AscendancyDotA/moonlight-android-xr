// Round 14: round 13's replay with the gauge step (depthGaugeStep) ahead of
// the stage's filters, the range's time constant as an option, and what a
// viewer at the eyes' place sees move with each depth map, in pixels of a
// Quest 3 (25 a degree): all of it, the part the whole picture makes together
// (a shift and a zoom fitted over the vertices) and what is left per vertex.
//   --gauge 0..100   the gauge step's strength (0 = round 13's stage)
//   --range-tau S    the range's time constant, seconds (default 1)
//   --clip           the maps in order as a moving clip, not a still's copies
//
// Round 13's diorama pulse replay: the stage thread's post-process and the
// frame loop's diorama bookkeeping, per display frame, on a still picture,
// with the very functions the app calls (xr_depthmap.c, xr_steady.c,
// xr_depthrange.c, xr_diorama.c) in the order nativeUploadDepth,
// renderVideoFrame and renderDiorama call them, and what the frame loop does
// round them (which slot is drawn, the mesh ramp, the range in force, the
// distance hold) written out here as the frame loop has it.
//
// What it prints per run, the diorama as the defaults place it (1.5 m wide
// picture 1.5 m away, start held 1 m from the eyes, perspective, Learned):
//   wobble   RMS over grid vertices and display frames of each vertex's
//            distance from its own mean place, mm
//   step     RMS of the frame to frame move of the vertices, mm
//   pulse    per depth cycle, how far the vertices stray off the straight
//            way from where the last cycle ended to where this one ends
//            (a move that goes out and comes back), RMS over vertices,
//            mean and max over cycles, mm
//   scale    the drawn width's and the hold offset's spread, mm
// and with --csv a line per display frame for the plot.
//
//   pulse <clip-dir> <name> [--identical] [--filters-off] [--fix none|slot]
//         [--hz 90] [--video 60] [--rate 20] [--latency 45] [--seconds 6]
//         [--csv out.csv]
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "xr_depthmap.h"
#include "xr_depthrange.h"
#include "xr_diorama.h"
#include "xr_steady.h"
#include "xr_tune.h"

typedef struct {
    int n, w, h;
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
    if (fscanf(f, "%d %d %d", &c->n, &c->w, &c->h) != 3) { fprintf(stderr, "bad shape\n"); exit(1); }
    fclose(f);
    size_t count = (size_t)c->w * c->h;
    snprintf(p, sizeof(p), "%s/%s_raw.f32", dir, name);
    c->raw = readAll(p, (size_t)c->n * count * sizeof(float));
    snprintf(p, sizeof(p), "%s/%s_guide.u8", dir, name);
    c->guide = readAll(p, (size_t)c->n * count * 4);
}

// One published map: what the slot holds and the range it was made with
typedef struct {
    float* map;      // 0..1 as uploaded (8 bit), rows as the raw
    RangeOut range;
    double publishS;
    int frozen;      // the stage kept the map up instead (nothing published)
} Staged;

// The stage thread, as nativeUploadDepth: depthTauMap (still blend, freeze),
// steadyMap, the range mode with the range lock, rangeApply, 8 bit pack
typedef struct {
    int w, h;
    size_t count;
    int tune[TUNE_COUNT];
    float *avg, *sx, *sdx, *sout, *norm;
    unsigned char *mask, *mtmp, *prevGuide;
    int haveAvg, haveSteady, havePrev, published;
    SteadyParams sp;
    RangeParams rp;
    RangeState rs;
    SteadyLock lock;
    DepthStill still;
    float lastSpan;
    int rangeValid;
    // Round 14
    DepthGauge gauge;
    float *gaugeRef, *gaugeBuf;
    float gaugeStrength, rangeTau;
    double tookScale2, tookShift2, gaugeClock;
    int tookN, sameN;
} Stage;

static void stageInit(Stage* s, int w, int h, const int* tune) {
    memset(s, 0, sizeof(*s));
    s->w = w; s->h = h; s->count = (size_t)w * h;
    memcpy(s->tune, tune, sizeof(s->tune));
    s->avg = calloc(s->count, sizeof(float));
    s->sx = calloc(s->count, sizeof(float));
    s->sdx = calloc(s->count, sizeof(float));
    s->sout = calloc(s->count, sizeof(float));
    s->norm = calloc(s->count, sizeof(float));
    s->mask = malloc(s->count);
    s->mtmp = malloc(s->count);
    s->prevGuide = malloc(s->count * 4);
    s->gaugeRef = calloc(s->count, sizeof(float));
    s->gaugeBuf = calloc(s->count, sizeof(float));
    steadyParamsFromTune(tune, &s->sp);
    memset(&s->rp, 0, sizeof(s->rp));
    rangeParamsFromTune(tune, 1.0f, &s->rp);
    rangeReset(&s->rs);
}

static int stageRun(Stage* s, const float* raw, const unsigned char* guide, float dt, Staged* out,
                    int first) {
    const float* src = raw;
    int frozen = 0;
    // Round 14: the gauge, as nativeUploadDepth has it, and the range's time
    // constant held at the same scene's
    RangeParams rp = s->rp;
    rp.tauS = s->rangeTau;
    if (s->gaugeStrength > 0.0f) {
        memcpy(s->gaugeBuf, raw, s->count * sizeof(float));
        clock_t c0 = clock();
        int same = depthGaugeStep(&s->gauge, s->gaugeBuf, s->gaugeRef, s->w, s->h,
                                  s->gaugeStrength, dt, first);
        s->gaugeClock += (double)(clock() - c0) / CLOCKS_PER_SEC;
        src = s->gaugeBuf;
        raw = s->gaugeBuf;
        if (same && rp.tauS < GAUGE_RANGE_TAU_S) rp.tauS = GAUGE_RANGE_TAU_S;
        if (!first) {
            s->tookScale2 += (double)s->gauge.tookScale * s->gauge.tookScale;
            s->tookShift2 += (double)s->gauge.tookShift * s->gauge.tookShift;
            s->tookN++;
            s->sameN += same;
        }
    }
    int still = s->tune[TUNE_STILL], freeze = s->tune[TUNE_FREEZE];
    const unsigned char* prev = s->havePrev ? s->prevGuide : NULL;
    if (still > 0 || freeze) {
        float tauS = 0.0f;
        float aMove = tauS > 0 ? depthTauAlpha(dt, tauS) : 1.0f;
        float aStill = still > 0 ? depthTauAlpha(dt, tauS + 5.0f * still / 100.0f) : aMove;
        int moving = depthStillBlend(s->avg, raw, guide, prev, s->w, s->h, aMove, aStill,
                                     DEPTH_STILL_TEXEL_DIFF, !s->haveAvg);
        s->haveAvg = 1;
        src = s->avg;
        if (freeze) {
            frozen = depthStillStep(&s->still, prev ? moving : (int)s->count, (int)s->count, dt,
                                    DEPTH_STILL_HOLD_S);
        }
    }
    if (steadyOn(&s->sp)) {
        float span = s->lastSpan;
        if (!(span > 0.0f)) {
            float lo, hi;
            robustRange(src, (int)s->count, &lo, &hi);
            span = hi - lo;
        }
        steadyBlend(s->sx, s->sdx, s->sout, src, guide, prev, s->mask, s->mtmp, s->w, s->h, dt,
                    span, &s->sp, !s->haveSteady);
        s->haveSteady = 1;
        src = s->sout;
    }
    memcpy(s->prevGuide, guide, s->count * 4);
    s->havePrev = 1;
    if (frozen && s->published) {
        out->frozen = 1;
        return 0;
    }
    RangeOut o;
    rangeStep(&s->rs, &rp, src, (int)s->count, guide, s->w, s->h, dt, first, &o);
    steadyLockStep(&s->lock, &o.lo, &o.hi, &o.relief, s->tune[TUNE_RANGE_LOCK] / 100.0f, dt,
                   first);
    rangeApply(&o, &rp, src, s->norm, s->w, s->h);
    out->map = malloc(s->count * sizeof(float));
    for (size_t k = 0; k < s->count; k++) {
        float v = s->norm[k] < 0 ? 0 : s->norm[k] > 1 ? 1 : s->norm[k];
        out->map[k] = (float)(int)(v * 255.0f + 0.5f) / 255.0f;
    }
    out->range = o;
    out->frozen = 0;
    s->lastSpan = o.hi - o.lo;
    s->published = 1;
    return 1;
}

// The frame loop's diorama numbers for one frame, as renderDiorama works
// them out from the range in force
static void perspNow(const RangeOut* o, int valid, const RangeParams* rp,
                     const DioramaSettings* s, DioramaPersp* p) {
    if (valid) {
        float capNear = rangeSoftCap(o->nearM, rp->capM, rp->knee);
        dioramaPerspDistances(o->mode, o->scaleKind, o->lo, o->hi, o->shift, capNear, o->capFarM,
                              s->ratio, p);
    }
    else {
        dioramaPerspDistances(RANGE_MODE_NORMALIZED, RANGE_SCALE_DISPARITY, 0, 1, 0, 0, 0,
                              s->ratio, p);
    }
    dioramaPerspFinish(p, s->projection, s->persp, s->fov, s->size, s->anchor, s->plane);
}

static float nearNow(const RangeOut* o, int valid, const RangeParams* rp) {
    if (!valid || o->mode != RANGE_MODE_LEARNED) return 0.0f;
    return rangeSoftCap(o->nearM, rp->capM, rp->knee);
}

static float reliefShare(const RangeOut* o, int valid, const RangeParams* rp, float depthM) {
    if (!valid) return 1.0f;
    float r = rangeRelief(o, rp, depthM);
    return isfinite(r) && r >= 0.0f ? r : 1.0f;
}

// A point's distance from the segment a..b
static double segDist(const float* p, const float* a, const float* b) {
    double ab[3], ap[3], l2 = 0, t = 0;
    for (int i = 0; i < 3; i++) { ab[i] = b[i] - a[i]; ap[i] = p[i] - a[i]; l2 += ab[i] * ab[i]; t += ap[i] * ab[i]; }
    t = l2 > 1e-18 ? t / l2 : 0;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    double d2 = 0;
    for (int i = 0; i < 3; i++) { double e = ap[i] - t * ab[i]; d2 += e * e; }
    return sqrt(d2);
}

int main(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: pulse <clip-dir> <name> [--identical] [--filters-off] [--fix none|slot] ...\n");
        return 2;
    }
    const char* dir = argv[1];
    const char* name = argv[2];
    int identical = 0, filtersOff = 0, fix = 0, rampOff = 0, relief = 0, clip = 0;
    double gauge = 0, rangeTau = 1.0;
    double hz = 90, video = 60, rate = 20, latencyMs = 45, seconds = 6;
    const char* csv = NULL;
    for (int i = 3; i < argc; i++) {
        if (!strcmp(argv[i], "--identical")) identical = 1;
        else if (!strcmp(argv[i], "--filters-off")) filtersOff = 1;
        else if (!strcmp(argv[i], "--ramp-off")) rampOff = 1;
        else if (!strcmp(argv[i], "--relief")) relief = 1;
        else if (!strcmp(argv[i], "--fix") && i + 1 < argc) { i++; fix = !strcmp(argv[i], "slot"); }
        else if (!strcmp(argv[i], "--hz") && i + 1 < argc) hz = atof(argv[++i]);
        else if (!strcmp(argv[i], "--video") && i + 1 < argc) video = atof(argv[++i]);
        else if (!strcmp(argv[i], "--rate") && i + 1 < argc) rate = atof(argv[++i]);
        else if (!strcmp(argv[i], "--latency") && i + 1 < argc) latencyMs = atof(argv[++i]);
        else if (!strcmp(argv[i], "--seconds") && i + 1 < argc) seconds = atof(argv[++i]);
        else if (!strcmp(argv[i], "--csv") && i + 1 < argc) csv = argv[++i];
        else if (!strcmp(argv[i], "--gauge") && i + 1 < argc) gauge = atof(argv[++i]);
        else if (!strcmp(argv[i], "--range-tau") && i + 1 < argc) rangeTau = atof(argv[++i]);
        else if (!strcmp(argv[i], "--clip")) clip = 1;
    }
    Clip c;
    loadClip(dir, name, &c);
    int tune[TUNE_COUNT];
    for (int i = 0; i < TUNE_COUNT; i++) tune[i] = tuneDefault(i);
    tune[TUNE_VIEW] = 1;
    if (filtersOff) {
        tune[TUNE_STEADY] = 0; tune[TUNE_DEADBAND] = 0; tune[TUNE_STILL] = 0;
        tune[TUNE_FREEZE] = 0; tune[TUNE_RANGE_LOCK] = 0; tune[TUNE_CUT_HOLD] = 0;
        tune[TUNE_MESH_RAMP] = 0; tune[TUNE_GRID_FILTER] = 0;
    }
    if (rampOff) tune[TUNE_MESH_RAMP] = 0;
    if (relief) tune[TUNE_PROJECTION] = DIORAMA_PROJ_RELIEF;
    DioramaSettings set;
    dioramaSettingsFromTune(tune, &set);
    RangeParams rp;
    memset(&rp, 0, sizeof(rp));
    rangeParamsFromTune(tune, 1.0f, &rp);

    int w = c.w, h = c.h;
    size_t count = (size_t)w * h;
    Stage st;
    stageInit(&st, w, h, tune);
    st.gaugeStrength = (float)gauge / 100.0f;
    st.rangeTau = (float)rangeTau;
    if (clip) {
        // A moving clip plays once, at its own pace
        if (seconds * rate > c.n) seconds = c.n / rate;
    }

    // Captures at the depth rate on video frames, published latency later
    int nMaps = (int)(seconds * rate);
    Staged* maps = calloc(nMaps, sizeof(Staged));
    double nextDue = 0.0;
    int made = 0;
    for (int j = 0; made < nMaps; j++) {
        double t = j / video;
        if (t + 1e-9 < nextDue) continue;
        nextDue += 1.0 / rate;
        // A still picture: the same frame (identical) or the clip's noisy
        // copies of it in a ping-pong
        int k = identical ? 0 : made % (2 * c.n - 2);
        if (!identical && k >= c.n) k = 2 * c.n - 2 - k;
        if (clip) k = made < c.n ? made : c.n - 1;
        stageRun(&st, c.raw + (size_t)k * count, c.guide + (size_t)k * count * 4, 1.0f / (float)rate,
                 &maps[made], made == 0);
        maps[made].publishS = t + latencyMs / 1000.0;
        made++;
    }

    // The grid: every 4th vertex of the 256 long grid
    int cols, rows;
    dioramaGridFor(set.gridLong, w, h, &cols, &rows);
    int step = 4;
    int gc = (cols + step - 1) / step, gr = (rows + step - 1) / step;
    int nv = gc * gr;
    int nFrames = (int)(seconds * hz);
    float* P = malloc((size_t)nFrames * nv * 3 * sizeof(float));
    float* frameW = malloc(nFrames * sizeof(float));
    float* frameOff = malloc(nFrames * sizeof(float));
    int* adoptAt = calloc(nFrames, sizeof(int));
    float* rampAt = calloc(nFrames, sizeof(float));
    float* mapAt = calloc(nFrames, sizeof(float));

    // Frame loop state
    int readIdx = -1, prevIdx = -1, stagedIdx = -1;
    RangeOut rangeOut;
    memset(&rangeOut, 0, sizeof(rangeOut));
    int rangeValid = 0;
    double swapS = 0, periodS = 0;
    float rampT = 1.0f;
    int warpRedraw = 0;
    float* up = calloc(count, sizeof(float));  // the upsample texture
    RangeOut upRange, prevRange;               // the fix: range drawn with the map
    memset(&upRange, 0, sizeof(upRange));
    memset(&prevRange, 0, sizeof(prevRange));
    int upValid = 0;
    int nextPub = 0;
    double lastVideo = -1;
    DioramaHold hold;
    memset(&hold, 0, sizeof(hold));
    double holdTime = -1;
    const float placedW = 1.5f, aspectH = (float)h / (float)w, along = 1.5f;
    const float gamma = dioramaGamma(set.curve);
    float drawn = 0;

    for (int f = 0; f < nFrames; f++) {
        double t = (f + 1) / hz;
        // The stage publishes: range first, then the slot (nativeUploadDepth)
        while (nextPub < made && maps[nextPub].publishS <= t) {
            if (!maps[nextPub].frozen) {
                rangeOut = maps[nextPub].range;
                rangeValid = 1;
                stagedIdx = nextPub;
            }
            nextPub++;
        }
        // A new decoded frame since the last display frame
        int newFrame = floor(t * video) != floor(lastVideo * video);
        lastVideo = t;
        if ((newFrame || warpRedraw) && stagedIdx >= 0) {
            // renderVideoFrame
            if (stagedIdx != readIdx) {
                if (swapS > 0) {
                    double gap = t - swapS;
                    gap = gap < 1.0 / 120 ? 1.0 / 120 : gap > 1 ? 1 : gap;
                    periodS = periodS > 0 ? periodS + 0.3 * (gap - periodS) : gap;
                }
                prevIdx = readIdx;
                swapS = t;
                adoptAt[f] = 1;
            }
            readIdx = stagedIdx;
            warpRedraw = 0;
            rampT = swapS > 0 ? steadyRamp((float)(t - swapS), (float)periodS,
                                           tune[TUNE_MESH_RAMP] / 100.0f) : 1.0f;
            if (rampT < 1.0f) warpRedraw = 1;
            float mix = rampT;
            if (!(mix < 0.999f && prevIdx >= 0 && prevIdx != readIdx)) mix = 1.0f;
            const float* cur = maps[readIdx].map;
            const float* prv = prevIdx >= 0 ? maps[prevIdx].map : cur;
            for (size_t k = 0; k < count; k++) {
                float d = mix < 1.0f ? prv[k] + mix * (cur[k] - prv[k]) : cur[k];
                up[k] = (float)(int)(d * 255.0f + 0.5f) / 255.0f;
            }
            upRange = maps[readIdx].range;
            prevRange = prevIdx >= 0 ? maps[prevIdx].range : upRange;
            upValid = 1;
            drawn = mix;
        }
        rampAt[f] = rampT;
        mapAt[f] = (float)readIdx;
        if (!upValid) {
            // Nothing to draw yet: the frame repeats the first drawn one
            continue;
        }
        // renderDiorama: the range in force is the newest published (before)
        // or the one that came with the drawn map (the fix, blended with the
        // last one as far as the ramp has gone)
        RangeOut ro = rangeOut;
        int rv = rangeValid;
        DioramaPersp persp;
        float nearM;
        if (fix) {
            ro = upRange;
            rv = 1;
            DioramaPersp a, b;
            perspNow(&prevRange, 1, &rp, &set, &a);
            perspNow(&upRange, 1, &rp, &set, &b);
            persp = b;
            (void)a;
            nearM = nearNow(&upRange, 1, &rp);
        }
        else {
            perspNow(&ro, rv, &rp, &set, &persp);
            nearM = nearNow(&ro, rv, &rp);
        }
        int placing = set.distance >= 0.0f;
        float targetW = placing ? dioramaPlaceWidth(placedW, dioramaTrueWidth(&persp, nearM),
                                                    set.trueScale) : placedW;
        float drawW = placing && hold.valid ? dioramaHoldWidth(&hold) : targetW;
        float reliefNow = set.relief * reliefShare(&ro, rv, &rp, set.relief * drawW);
        float width = placedW, off = 0;
        if (placing) {
            float anchorZ = dioramaPerspAnchorZ(&persp, reliefNow, set.plane);
            float targetOff = dioramaPlaceOffset(along, set.distance, anchorZ, targetW);
            float dt = holdTime >= 0 ? (float)(t - holdTime) : 0.0f;
            holdTime = t;
            dioramaHoldStep(&hold, targetOff, targetW, dt, set.follow, 0);
            off = hold.off;
            width = dioramaHoldWidth(&hold);
        }
        float height = width * aspectH;
        frameW[f] = width;
        frameOff[f] = off;
        float* pf = P + (size_t)f * nv * 3;
        int v = 0;
        for (int rr = 0; rr < rows; rr += step) {
            for (int cc = 0; cc < cols; cc += step) {
                float o3[3], edge;
                dioramaVertexPerspF(up, w, h, cols, rows, cc, rr, gamma, reliefNow, set.plane,
                                    set.filter, &persp, o3, &edge);
                pf[v * 3 + 0] = o3[0] * width;
                pf[v * 3 + 1] = o3[1] * height;
                pf[v * 3 + 2] = -along + off + o3[2] * width;
                v++;
            }
        }
    }
    (void)drawn;

    // Skip the first two seconds (filters and the hold settle, freeze engages)
    int from = (int)(2.0 * hz);
    // Fill frames that drew nothing with the last drawn
    double wob = 0, stp = 0;
    int nw = 0, ns = 0;
    for (int vv = 0; vv < nv; vv++) {
        double mean[3] = { 0, 0, 0 };
        for (int f = from; f < nFrames; f++)
            for (int i = 0; i < 3; i++) mean[i] += P[((size_t)f * nv + vv) * 3 + i];
        for (int i = 0; i < 3; i++) mean[i] /= (nFrames - from);
        for (int f = from; f < nFrames; f++) {
            double d2 = 0, s2 = 0;
            for (int i = 0; i < 3; i++) {
                double e = P[((size_t)f * nv + vv) * 3 + i] - mean[i];
                d2 += e * e;
                if (f > from) {
                    double s = P[((size_t)f * nv + vv) * 3 + i] - P[((size_t)(f - 1) * nv + vv) * 3 + i];
                    s2 += s * s;
                }
            }
            wob += d2; nw++;
            if (f > from) { stp += s2; ns++; }
        }
    }
    // Pulse: per cycle (adoption to adoption), the vertices' largest stray
    // off the segment from the last cycle's end to this one's end
    double pulseSum = 0, pulseMax = 0;
    int cycles = 0;
    int start = -1;
    for (int f = from; f < nFrames; f++) {
        if (!adoptAt[f]) continue;
        if (start >= 0) {
            int end = f - 1;   // the cycle's last frame
            double worst = 0;
            for (int g = start; g <= end; g++) {
                double acc = 0;
                for (int vv = 0; vv < nv; vv++) {
                    double d = segDist(P + ((size_t)g * nv + vv) * 3,
                                       P + ((size_t)(start - 1) * nv + vv) * 3,
                                       P + ((size_t)end * nv + vv) * 3);
                    acc += d * d;
                }
                double rms = sqrt(acc / nv);
                if (rms > worst) worst = rms;
            }
            pulseSum += worst;
            if (worst > pulseMax) pulseMax = worst;
            cycles++;
        }
        start = f;
    }
    double wm = 0, w2 = 0, om = 0, o2 = 0;
    for (int f = from; f < nFrames; f++) { wm += frameW[f]; w2 += (double)frameW[f] * frameW[f]; om += frameOff[f]; o2 += (double)frameOff[f] * frameOff[f]; }
    int nf = nFrames - from;
    wm /= nf; om /= nf;
    double wsd = sqrt(fmax(w2 / nf - wm * wm, 0)), osd = sqrt(fmax(o2 / nf - om * om, 0));
    int pubs = 0, froz = 0;
    for (int i = 0; i < made; i++) { if (maps[i].frozen) froz++; else pubs++; }
    printf("%-10s %-9s %-11s fix=%-4s  maps %d published %d frozen | wobble %.3f mm  step %.3f mm  "
           "pulse mean %.3f max %.3f mm (%d cycles)  width sd %.3f mm  offset sd %.3f mm\n",
           name, identical ? "identical" : "noisy", filtersOff ? "filters-off" : "defaults",
           fix ? "slot" : "none", pubs, froz, sqrt(wob / nw) * 1000, sqrt(stp / ns) * 1000,
           cycles ? pulseSum / cycles * 1000 : 0.0, pulseMax * 1000, cycles, wsd * 1000,
           osd * 1000);
    // Round 14: what the viewer sees move with each map. The eyes are at the
    // origin looking down -z; a vertex's place in the picture is its tangent
    // times 25 px a degree. Per depth cycle, from the last frame of one to the
    // last of the next: all of it, the part a shift and a zoom of the whole
    // picture makes, and the rest.
    {
        const double PX = 25.0 * 180.0 / 3.14159265358979;
        double all2 = 0, whole2 = 0, rest2 = 0, worstWhole = 0;
        int n = 0, last = -1;
        double* ix = malloc(sizeof(double) * nv * 4);
        for (int f = from; f < nFrames; f++) {
            int end = (f + 1 < nFrames && adoptAt[f + 1]) || f == nFrames - 1;
            if (!end) continue;
            if (last >= 0) {
                const float* A = P + (size_t)last * nv * 3;
                const float* B = P + (size_t)f * nv * 3;
                double mx = 0, my = 0, mdx = 0, mdy = 0;
                for (int vv = 0; vv < nv; vv++) {
                    double ax = A[vv * 3] / -A[vv * 3 + 2] * PX, ay = A[vv * 3 + 1] / -A[vv * 3 + 2] * PX;
                    double bx = B[vv * 3] / -B[vv * 3 + 2] * PX, by = B[vv * 3 + 1] / -B[vv * 3 + 2] * PX;
                    ix[vv * 4] = ax; ix[vv * 4 + 1] = ay; ix[vv * 4 + 2] = bx - ax; ix[vv * 4 + 3] = by - ay;
                    mx += ax; my += ay; mdx += bx - ax; mdy += by - ay;
                }
                mx /= nv; my /= nv; mdx /= nv; mdy /= nv;
                double num = 0, den = 0;
                for (int vv = 0; vv < nv; vv++) {
                    double rx = ix[vv * 4] - mx, ry = ix[vv * 4 + 1] - my;
                    num += rx * (ix[vv * 4 + 2] - mdx) + ry * (ix[vv * 4 + 3] - mdy);
                    den += rx * rx + ry * ry;
                }
                double zoom = den > 0 ? num / den : 0;
                double a2 = 0, w2 = 0, r2 = 0;
                for (int vv = 0; vv < nv; vv++) {
                    double rx = ix[vv * 4] - mx, ry = ix[vv * 4 + 1] - my;
                    double fx = mdx + zoom * rx, fy = mdy + zoom * ry;
                    double dx = ix[vv * 4 + 2], dy = ix[vv * 4 + 3];
                    a2 += dx * dx + dy * dy;
                    w2 += fx * fx + fy * fy;
                    r2 += (dx - fx) * (dx - fx) + (dy - fy) * (dy - fy);
                }
                all2 += a2 / nv; whole2 += w2 / nv; rest2 += r2 / nv;
                if (sqrt(w2 / nv) > worstWhole) worstWhole = sqrt(w2 / nv);
                n++;
            }
            last = f;
        }
        free(ix);
        printf("    seen per depth map, px: all %.2f  whole picture %.2f (worst %.2f)  per vertex %.2f"
               "  (%d maps)", n ? sqrt(all2 / n) : 0.0, n ? sqrt(whole2 / n) : 0.0, worstWhole,
               n ? sqrt(rest2 / n) : 0.0, n);
        if (st.tookN > 0) {
            printf("  | gauge took scale %.2f%% shift %.2f%% a map, same scene %d of %d, %.2f ms "
                   "a map here", sqrt(st.tookScale2 / st.tookN) * 100,
                   sqrt(st.tookShift2 / st.tookN) * 100, st.sameN, st.tookN,
                   st.gaugeClock / (st.tookN + 1) * 1000);
        }
        printf("\n");
    }
    if (csv) {
        FILE* fo = fopen(csv, "w");
        fprintf(fo, "t,adopt,map,ramp,width_mm,offset_mm,mean_z_mm,dev_mm\n");
        // mean z and the RMS distance of the vertices from their own mean
        // places over the run, per frame
        double* mean = calloc((size_t)nv * 3, sizeof(double));
        for (int f = from; f < nFrames; f++)
            for (int k = 0; k < nv * 3; k++) mean[k] += P[(size_t)f * nv * 3 + k];
        for (int k = 0; k < nv * 3; k++) mean[k] /= (nFrames - from);
        for (int f = from; f < nFrames; f++) {
            double mz = 0, dev = 0;
            for (int vv = 0; vv < nv; vv++) {
                mz += P[((size_t)f * nv + vv) * 3 + 2];
                for (int i = 0; i < 3; i++) {
                    double e = P[((size_t)f * nv + vv) * 3 + i] - mean[vv * 3 + i];
                    dev += e * e;
                }
            }
            mz /= nv;
            fprintf(fo, "%.4f,%d,%d,%.3f,%.4f,%.4f,%.4f,%.4f\n", (f + 1) / hz, adoptAt[f],
                    (int)mapAt[f], rampAt[f], frameW[f] * 1000, frameOff[f] * 1000, mz * 1000,
                    sqrt(dev / nv) * 1000);
        }
        fclose(fo);
        free(mean);
    }
    return 0;
}
