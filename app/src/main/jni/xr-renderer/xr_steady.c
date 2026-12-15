// Round 9's steadying of the depth (xr_steady.h)
#include <math.h>
#include <stddef.h>
#include <stdlib.h>

#include "xr_steady.h"

static float clampf(float v, float lo, float hi) {
    return v < lo ? lo : v > hi ? hi : v;
}

// The lane of the Steady filter's strength, 1..100 %, as the cutoff at rest:
// 8 Hz at 1 % (about the depth rate, barely anything) down to 0.16 Hz at
// 100 %, evenly in log so each step is the same share calmer
static float steadyCutoffFor(int units) {
    if (units <= 0) {
        return 0.0f;
    }
    float s = clampf((float)units / 100.0f, 0.0f, 1.0f);
    return 8.0f * powf(0.02f, s);
}

void steadyParamsFromTune(const int* tune, SteadyParams* p) {
    p->minCutoffHz = steadyCutoffFor(tune[TUNE_STEADY]);
    // Speed in spans a second: a lane of 0..100 as 0..20 Hz of cutoff for
    // every span a second the texel moves
    p->beta = (float)tune[TUNE_STEADY_SPEED] * 0.2f;
    p->dCutoffHz = 1.0f;
    // Tenths of a percent of the span
    p->deadband = (float)tune[TUNE_DEADBAND] / 1000.0f;
    p->guideThresh = tune[TUNE_MOTION_PASS];
}

int steadyOn(const SteadyParams* p) {
    return p->minCutoffHz > 0.0f || p->deadband > 0.0f;
}

float steadyAlpha(float cutoffHz, float dtSec) {
    if (!(cutoffHz > 0.0f) || !(dtSec > 0.0f)) {
        return 1.0f;
    }
    float tau = 1.0f / (2.0f * 3.14159265f * cutoffHz);
    return 1.0f / (1.0f + tau / dtSec);
}

static int moved(const unsigned char* a, const unsigned char* b, int thresh) {
    int d = abs((int)a[0] - (int)b[0]) + abs((int)a[1] - (int)b[1]) + abs((int)a[2] - (int)b[2]);
    return d > thresh;
}

int steadyMotionMask(const unsigned char* guide, const unsigned char* prevGuide, int w, int h,
                     int thresh, int radius, unsigned char* mask, unsigned char* tmp) {
    for (int y = 0; y < h; y++) {
        // The mask runs top row first, the guides bottom row first
        const unsigned char* g = guide + (size_t)(h - 1 - y) * w * 4;
        const unsigned char* q = prevGuide + (size_t)(h - 1 - y) * w * 4;
        unsigned char* m = tmp + (size_t)y * w;
        for (int x = 0; x < w; x++) {
            m[x] = (unsigned char)moved(g + x * 4, q + x * 4, thresh);
        }
    }
    // Grown across, then down, a running count of the moved in the window
    for (int y = 0; y < h; y++) {
        const unsigned char* src = tmp + (size_t)y * w;
        unsigned char* dst = mask + (size_t)y * w;
        int count = 0;
        for (int x = 0; x <= radius && x < w; x++) count += src[x];
        for (int x = 0; x < w; x++) {
            dst[x] = count > 0;
            int out = x - radius, in = x + radius + 1;
            if (out >= 0) count -= src[out];
            if (in < w) count += src[in];
        }
    }
    int total = 0;
    for (int x = 0; x < w; x++) {
        int count = 0;
        for (int y = 0; y <= radius && y < h; y++) count += mask[(size_t)y * w + x];
        for (int y = 0; y < h; y++) {
            tmp[(size_t)y * w + x] = count > 0;
            int out = y - radius, in = y + radius + 1;
            if (out >= 0) count -= mask[(size_t)out * w + x];
            if (in < h) count += mask[(size_t)in * w + x];
        }
    }
    for (size_t k = 0; k < (size_t)w * h; k++) {
        mask[k] = tmp[k];
        total += mask[k];
    }
    return total;
}

int steadyPassRadius(int w, int h) {
    int s = w < h ? w : h;
    int r = (int)lroundf((float)STEADY_PASS_RADIUS * (float)s / (float)STEADY_PASS_SHORT);
    return r > STEADY_PASS_RADIUS ? r : STEADY_PASS_RADIUS;
}

int steadyBlend(float* x, float* dx, float* out, const float* v, const unsigned char* guide,
                const unsigned char* prevGuide, unsigned char* mask, unsigned char* tmp, int w,
                int h, float dtSec, float span, const SteadyParams* p, int seed) {
    // As the round 7 averages: at least a 60th, at most a second, so a burst
    // cannot stall it and a map after a pause cannot count for more
    float dt = clampf(dtSec, 1.0f / 60.0f, 1.0f);
    float inv = span > 1e-9f && isfinite(span) ? 1.0f / span : 0.0f;
    float band = p->deadband * span;
    float aD = steadyAlpha(p->dCutoffHz, dt);
    int filtering = p->minCutoffHz > 0.0f;
    int useGuide = p->guideThresh > 0 && guide != NULL && prevGuide != NULL && mask != NULL
            && tmp != NULL && !seed;
    int passed = useGuide ? steadyMotionMask(guide, prevGuide, w, h, p->guideThresh,
                                             steadyPassRadius(w, h), mask, tmp) : 0;
    for (size_t k = 0; k < (size_t)w * h; k++) {
        float val = v[k];
        if (seed || !isfinite(x[k]) || !isfinite(out[k])) {
            if (isfinite(val)) {
                x[k] = val;
                out[k] = val;
                dx[k] = 0.0f;
            }
            continue;
        }
        if (!isfinite(val)) {
            // One NaN out of the model leaves the texel as it was
            continue;
        }
        float rate = (val - x[k]) / dt * inv;
        dx[k] += aD * (rate - dx[k]);
        if (useGuide && mask[k]) {
            x[k] = val;
            out[k] = val;
            continue;
        }
        if (filtering) {
            float cutoff = p->minCutoffHz + p->beta * fabsf(dx[k]);
            x[k] += steadyAlpha(cutoff, dt) * (val - x[k]);
        }
        else {
            x[k] = val;
        }
        // The dead band: the drawn value only moves once the filtered one
        // has left it by more than the band, and then all the way
        float d = x[k] - out[k];
        if (!(band > 0.0f) || d > band || d < -band) {
            out[k] = x[k];
        }
    }
    return passed;
}

int steadyCut(int wasCut, float edge, float cut, float hold) {
    if (!(cut > 0.0f)) {
        return 0;
    }
    hold = clampf(hold, 0.0f, 0.95f);
    return wasCut ? edge > cut * (1.0f - hold) : edge > cut * (1.0f + hold);
}

float steadyRamp(float sinceSec, float periodSec, float share) {
    if (!(share > 0.0f) || !(periodSec > 0.0f)) {
        return 1.0f;
    }
    float len = clampf(share, 0.0f, 1.0f) * periodSec;
    return clampf(sinceSec / len, 0.0f, 1.0f);
}

void steadyLockStep(SteadyLock* s, float* lo, float* hi, float* share, float lock, float dtSec,
                    int reset) {
    lock = clampf(lock, 0.0f, 1.0f);
    if (reset || !s->valid || !(lock > 0.0f)) {
        s->lo = *lo;
        s->hi = *hi;
        s->share = *share;
        s->valid = 1;
        return;
    }
    float span = fmaxf(s->hi - s->lo, 1e-9f);
    float band = lock * STEADY_LOCK_BAND;
    float drift = 1.0f - expf(-clampf(dtSec, 1.0f / 60.0f, 1.0f) / STEADY_LOCK_DRIFT_S);
    // The ends: a move past the band is a new scene's range and is taken at
    // once; inside it they only drift
    float dlo = (*lo - s->lo) / span;
    float dhi = (*hi - s->hi) / span;
    if (fabsf(dlo) > band || fabsf(dhi) > band) {
        s->lo = *lo;
        s->hi = *hi;
    }
    else {
        s->lo += drift * (*lo - s->lo);
        s->hi += drift * (*hi - s->hi);
    }
    float ds = *share - s->share;
    if (fabsf(ds) > band * fmaxf(s->share, 1e-3f)) {
        s->share = *share;
    }
    else {
        s->share += drift * ds;
    }
    *lo = s->lo;
    *hi = s->hi;
    *share = s->share;
}
