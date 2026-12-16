// The depth range modes (xr_depthrange.h)
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "xr_depthrange.h"
#include "xr_rangenet.h"
#include "xr_rangenet12.h"
#include "xr_rangenet12q.h"

static float clampf(float v, float lo, float hi) {
    return v < lo ? lo : v > hi ? hi : v;
}

static float tauAlpha(float dt, float tau) {
    if (!(tau > 0.0f)) {
        return 1.0f;
    }
    dt = clampf(dt, 1.0f / 60.0f, 1.0f);
    return 1.0f - expf(-dt / tau);
}

void rangeParamsDefault(RangeParams* p) {
    memset(p, 0, sizeof(*p));
    p->mode = RANGE_MODE_NORMALIZED;
    p->scaleKind = RANGE_SCALE_DISPARITY;
    p->fgScale = 0.0f;
    p->window = 1;
    p->tauS = 1.0f;
    p->fixedGain = 1.0f;
    p->fixedTauS = (float)TUNE_FIXED_TAU_DEF;
    p->reliefCap = 1.0f;
    p->capM = (float)TUNE_CAP_M_DEF;
    p->knee = (float)TUNE_KNEE_DEF / 100.0f;
    p->realCmPerM = (float)TUNE_REAL_CM_DEF / 10.0f;
    p->flatStrength = 0.0f;
}

void rangeParamsFromTune(const int* tune, float tauS, RangeParams* p) {
    // Every field, the outside fit's included: round 8 left those two as
    // whatever the caller's stack held, and a stray positive pair replaced
    // the network's shift
    memset(p, 0, sizeof(*p));
    p->mode = tune[TUNE_RANGE_MODE];
    // Round 12: both learned networks are the learned range, round 11's for
    // its own mode value
    p->net = p->mode == RANGE_MODE_LEARNED_R11 ? RANGE_NET_R11 : RANGE_NET_R12;
    if (p->mode == RANGE_MODE_LEARNED_R11) {
        p->mode = RANGE_MODE_LEARNED;
    }
    p->scaleKind = tune[TUNE_METRIC_SCALE];
    p->fgScale = (float)tune[TUNE_FG_SCALE] / 10.0f;
    p->window = tune[TUNE_RANGE_WINDOW];
    p->tauS = tauS;
    p->fixedGain = (float)tune[TUNE_FIXED_GAIN] / 100.0f;
    p->fixedTauS = (float)tune[TUNE_FIXED_TAU];
    p->reliefCap = (float)tune[TUNE_RELIEF_CAP] / 100.0f;
    p->capM = (float)tune[TUNE_CAP_M];
    p->knee = (float)tune[TUNE_KNEE] / 100.0f;
    p->realCmPerM = (float)tune[TUNE_REAL_CM] / 10.0f;
    p->flatStrength = (float)tune[TUNE_FLAT] / 100.0f;
}

int rangeIsLegacy(const RangeParams* p) {
    return p->mode == RANGE_MODE_NORMALIZED && p->window <= 1 && p->fgScale == 0.0f
            && !(p->flatStrength > 0.0f);
}

void rangeReset(RangeState* s) {
    memset(s, 0, sizeof(*s));
    s->lastMode = -1;
}

const char* rangeModeName(int mode) {
    switch (mode) {
        case RANGE_MODE_NORMALIZED: return "Normalized";
        case RANGE_MODE_MAX: return "Max";
        case RANGE_MODE_FIXED: return "Fixed scale";
        case RANGE_MODE_LEARNED: return "Learned shift";
        case RANGE_MODE_LEARNED_R11: return "Learned shift (R11)";
        default: return "?";
    }
}

void rangeDescribe(const RangeOut* o, const RangeParams* p, float share, char* buf, int size) {
    char flat[48] = "";
    if (p->flatStrength > 0.0f) {
        snprintf(flat, sizeof(flat), ", flat content %.0f%%", o->flat * 100.0f);
    }
    char fg[32] = "";
    if (p->fgScale != 0.0f) {
        snprintf(fg, sizeof(fg), ", foreground %+.1f", p->fgScale);
    }
    switch (o->mode) {
        case RANGE_MODE_MAX:
            snprintf(buf, size, "Depth range: Max, top %.4g, bottom at %.0f%%, relief %.0f%%%s%s",
                     o->hi, o->hi > 0.0f ? o->lo / o->hi * 100.0f : 0.0f, share * 100.0f, fg, flat);
            break;
        case RANGE_MODE_FIXED:
            snprintf(buf, size,
                     "Depth range: Fixed scale, spread %.4g vs reference %.4g, gain %.0f%%, "
                     "relief %.0f%%%s%s",
                     o->span, o->refSpan, p->fixedGain * 100.0f, share * 100.0f, fg, flat);
            break;
        case RANGE_MODE_LEARNED: {
            char far[24];
            if (o->farM > 0.0f && o->farM < 1e4f) {
                snprintf(far, sizeof(far), "%.1f m", o->farM);
            }
            else {
                snprintf(far, sizeof(far), "infinity");
            }
            const char* kind = o->scaleKind == RANGE_SCALE_CAP ? "cap at range"
                    : o->scaleKind == RANGE_SCALE_REAL ? "real size" : "disparity";
            const char* net = p->net == RANGE_NET_R11 ? "R11"
                    : o->embedUsed ? "R12 picture" : "R12 histogram";
            snprintf(buf, size,
                     "Depth range: Learned shift %s (%s), scene %.2f m to %s, shift %.3f, "
                     "metric span %.1f m, relief %.0f%%%s%s",
                     net, kind, o->nearM, far, o->shift, o->spanM, share * 100.0f, fg, flat);
            break;
        }
        default:
            snprintf(buf, size, "Depth range: Normalized, %.4g..%.4g, window %d, relief %.0f%%%s%s",
                     o->lo, o->hi, p->window, share * 100.0f, fg, flat);
            break;
    }
}

// ---- Features ----

void rangeFeatures(const float* raw, int count, float* feat, float* outLo, float* outHi) {
    float mn = INFINITY, mx = -INFINITY;
    int finite = 0;
    for (int i = 0; i < count; i++) {
        float v = raw[i];
        if (!isfinite(v)) continue;
        if (v < mn) mn = v;
        if (v > mx) mx = v;
        finite++;
    }
    if (finite == 0 || !(mx > mn)) {
        float base = finite ? mn : 0.0f;
        *outLo = base;
        *outHi = base + 1.0f;
        for (int i = 0; i < RANGE_FEATURES; i++) feat[i] = 0.0f;
        return;
    }
    int hist[RANGE_HIST_BINS];
    memset(hist, 0, sizeof(hist));
    float scale = (float)RANGE_HIST_BINS / (mx - mn);
    for (int i = 0; i < count; i++) {
        float v = raw[i];
        if (!isfinite(v)) continue;
        int b = (int)((v - mn) * scale);
        b = b < 0 ? 0 : b >= RANGE_HIST_BINS ? RANGE_HIST_BINS - 1 : b;
        hist[b]++;
    }
    // Quantiles, rising, read off the cumulative counts with a linear step
    // inside the bin each falls in
    float q[RANGE_FEATURES + 2];
    float levels[RANGE_FEATURES + 2];
    levels[0] = 0.02f;
    levels[1] = 0.98f;
    for (int i = 0; i < RANGE_FEATURES; i++) {
        levels[2 + i] = 0.005f + 0.99f * (float)i / (float)(RANGE_FEATURES - 1);
    }
    for (int k = 0; k < RANGE_FEATURES + 2; k++) {
        float target = levels[k] * (float)finite;
        int acc = 0;
        int b = 0;
        for (; b < RANGE_HIST_BINS; b++) {
            if ((float)(acc + hist[b]) >= target) break;
            acc += hist[b];
        }
        if (b >= RANGE_HIST_BINS) b = RANGE_HIST_BINS - 1;
        float frac = hist[b] > 0 ? (target - (float)acc) / (float)hist[b] : 0.5f;
        frac = clampf(frac, 0.0f, 1.0f);
        q[k] = mn + ((float)b + frac) / scale;
    }
    float lo = q[0], hi = q[1];
    float least = fmaxf(fabsf(lo) * 1e-5f, 1e-6f);
    if (!(hi - lo >= least)) hi = lo + least;
    *outLo = lo;
    *outHi = hi;
    float inv = 1.0f / (hi - lo);
    for (int i = 0; i < RANGE_FEATURES; i++) {
        feat[i] = (q[2 + i] - lo) * inv;
    }
}

// ---- The learned shift ----

static float silu(float x) {
    return x / (1.0f + expf(-x));
}

void rangeNet(const float* feat, float logSpan, float* logShift, float* logNear) {
    float in[RANGE_NET_IN];
    for (int i = 0; i < RANGE_NET_IN; i++) {
        float f = i < RANGE_FEATURES ? feat[i] : logSpan;
        in[i] = (f - RANGE_NET_MEAN[i]) / RANGE_NET_STD[i];
    }
    float h1[RANGE_NET_H], h2[RANGE_NET_H];
    for (int j = 0; j < RANGE_NET_H; j++) {
        float a = RANGE_NET_B1[j];
        for (int i = 0; i < RANGE_NET_IN; i++) a += RANGE_NET_W1[j][i] * in[i];
        h1[j] = silu(a);
    }
    for (int j = 0; j < RANGE_NET_H; j++) {
        float a = RANGE_NET_B2[j];
        for (int i = 0; i < RANGE_NET_H; i++) a += RANGE_NET_W2[j][i] * h1[i];
        h2[j] = silu(a);
    }
    float o[2];
    for (int j = 0; j < 2; j++) {
        float a = RANGE_NET_B3[j];
        for (int i = 0; i < RANGE_NET_H; i++) a += RANGE_NET_W3[j][i] * h2[i];
        o[j] = a;
    }
    *logShift = clampf(o[0], RANGE_LOG_SHIFT_MIN, RANGE_LOG_SHIFT_MAX);
    *logNear = clampf(o[1], RANGE_LOG_NEAR_MIN, RANGE_LOG_NEAR_MAX);
}

int rangeModeLearned(int mode) {
    return mode == RANGE_MODE_LEARNED || mode == RANGE_MODE_LEARNED_R11;
}

// Round 12's two networks have the same shape as round 11's: inputs
// standardised, two SiLU layers, two outputs
#define RANGE_MLP(P, in, o)                                                   \
    do {                                                                      \
        float h1_[P##_H], h2_[P##_H];                                         \
        for (int j = 0; j < P##_H; j++) {                                     \
            float a = P##_B1[j];                                              \
            for (int i = 0; i < P##_IN; i++) a += P##_W1[j][i] * (in)[i];     \
            h1_[j] = silu(a);                                                 \
        }                                                                     \
        for (int j = 0; j < P##_H; j++) {                                     \
            float a = P##_B2[j];                                              \
            for (int i = 0; i < P##_H; i++) a += P##_W2[j][i] * h1_[i];       \
            h2_[j] = silu(a);                                                 \
        }                                                                     \
        for (int j = 0; j < 2; j++) {                                         \
            float a = P##_B3[j];                                              \
            for (int i = 0; i < P##_H; i++) a += P##_W3[j][i] * h2_[i];       \
            (o)[j] = a;                                                       \
        }                                                                     \
    } while (0)

void rangeNet12(const float* feat, float logSpan, const float* embed, float* logShift, float* logNear) {
    float o[2];
    if (embed != NULL) {
        float in[RANGE_NET12H_IN];
        for (int i = 0; i < RANGE_NET12H_IN; i++) {
            float f = i < RANGE_FEATURES ? feat[i] : i == RANGE_FEATURES ? logSpan
                    : embed[i - RANGE_FEATURES - 1];
            in[i] = (f - RANGE_NET12H_MEAN[i]) / RANGE_NET12H_STD[i];
        }
        RANGE_MLP(RANGE_NET12H, in, o);
    }
    else {
        float in[RANGE_NET12Q_IN];
        for (int i = 0; i < RANGE_NET12Q_IN; i++) {
            float f = i < RANGE_FEATURES ? feat[i] : logSpan;
            in[i] = (f - RANGE_NET12Q_MEAN[i]) / RANGE_NET12Q_STD[i];
        }
        RANGE_MLP(RANGE_NET12Q, in, o);
    }
    *logShift = clampf(o[0], RANGE_LOG_SHIFT_MIN, RANGE_LOG_SHIFT_MAX);
    *logNear = clampf(o[1], RANGE_LOG_NEAR_MIN, RANGE_LOG_NEAR_MAX);
}

// ---- Flat content ----

static float smoothstep(float e0, float e1, float x) {
    float t = clampf((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

float rangeFlatScore(const unsigned char* rgba, int w, int h) {
    if (rgba == NULL || w < 4 || h < 4) {
        return 0.0f;
    }
    long uniform = 0, edges = 0, total = 0;
    for (int y = 0; y < h - 1; y++) {
        const unsigned char* r0 = rgba + (size_t)y * w * 4;
        const unsigned char* r1 = r0 + (size_t)w * 4;
        for (int x = 0; x < w - 1; x++) {
            const unsigned char* c = r0 + x * 4;
            const unsigned char* rt = c + 4;
            const unsigned char* dn = r1 + x * 4;
            int d = 0;
            for (int k = 0; k < 3; k++) {
                int a = (int)c[k] - (int)rt[k];
                int b = (int)c[k] - (int)dn[k];
                d += (a < 0 ? -a : a) + (b < 0 ? -b : b);
            }
            int luma = (77 * c[0] + 150 * c[1] + 29 * c[2]) >> 8;
            total++;
            // Black bars and night skies are uniform too but say nothing
            if (d <= RANGE_FLAT_UNIFORM_DIFF && luma >= RANGE_FLAT_DARK) {
                uniform++;
            }
            else if (d >= RANGE_FLAT_EDGE_DIFF) {
                edges++;
            }
        }
    }
    float u = (float)uniform / (float)total;
    float e = (float)edges / (float)total;
    return smoothstep(RANGE_FLAT_U0, RANGE_FLAT_U1, u) * smoothstep(RANGE_FLAT_E0, RANGE_FLAT_E1, e);
}

// ---- The step ----

float rangeSoftCap(float z, float capM, float knee) {
    if (!(capM > 0.0f)) {
        return z;
    }
    knee = clampf(knee, 0.0f, 1.0f);
    float a = capM * (1.0f - knee);
    if (!(z > a)) {
        return z;
    }
    float room = capM - a;
    if (!(room > 1e-6f)) {
        return capM;
    }
    if (!isfinite(z)) {
        return capM;
    }
    return a + room * (1.0f - expf(-(z - a) / room));
}

void rangeStep(RangeState* s, const RangeParams* p, const float* raw, int count,
               const unsigned char* guide, int gw, int gh, float dt, int reset,
               RangeOut* out) {
    float feat[RANGE_FEATURES];
    float lo, hi;
    rangeFeatures(raw, count, feat, &lo, &hi);
    if (reset) {
        s->valid = 0;
        s->learnedValid = 0;
        s->flatValid = 0;
        s->wcount = 0;
    }
    if (p->mode != s->lastMode) {
        // Entering Fixed starts its reference again from the prior: the
        // way to recalibrate on demand
        if (p->mode == RANGE_MODE_FIXED) {
            s->refValid = 0;
        }
        s->lastMode = p->mode;
    }

    // The window: the widest of the last N maps
    int window = p->window < 1 ? 1 : p->window > RANGE_WINDOW_MAX ? RANGE_WINDOW_MAX : p->window;
    s->wlo[s->wpos] = lo;
    s->whi[s->wpos] = hi;
    s->wpos = (s->wpos + 1) % RANGE_WINDOW_MAX;
    if (s->wcount < RANGE_WINDOW_MAX) s->wcount++;
    int n = window < s->wcount ? window : s->wcount;
    float wl = lo, wh = hi;
    for (int i = 1; i <= n; i++) {
        int k = (s->wpos - i + RANGE_WINDOW_MAX) % RANGE_WINDOW_MAX;
        if (s->wlo[k] < wl) wl = s->wlo[k];
        if (s->whi[k] > wh) wh = s->whi[k];
    }

    float a = tauAlpha(dt, p->tauS);
    if (!s->valid) {
        s->lo = wl;
        s->hi = wh;
        s->valid = 1;
    }
    else {
        s->lo += a * (wl - s->lo);
        s->hi += a * (wh - s->hi);
    }
    float least = fmaxf(fabsf(s->lo) * 1e-5f, 1e-6f);
    if (!(s->hi - s->lo >= least)) s->hi = s->lo + least;

    memset(out, 0, sizeof(*out));
    out->mode = p->mode;
    out->scaleKind = p->scaleKind;
    out->lo = s->lo;
    out->hi = s->hi;
    out->span = s->hi - s->lo;
    out->relief = 1.0f;
    // Max: iw3's map over its top, the bottom left where it is. The same
    // shape as the range's own map with the share of 0..1 it would use as the
    // relief, so the scene stays round the screen plane instead of iw3's
    // offset pushing a flat one out in front (the plane setting does that)
    if (p->mode == RANGE_MODE_MAX) {
        out->relief = s->hi > 0.0f ? fminf(1.0f, fmaxf(0.0f, (s->hi - s->lo) / s->hi)) : 1.0f;
        out->relief = fminf(out->relief, p->reliefCap);
    }

    // Fixed: the reference only moves while it is in use
    if (p->mode == RANGE_MODE_FIXED) {
        float span = hi - lo;
        if (!s->refValid) {
            s->refSpan = RANGE_FIXED_PRIOR;
            s->refValid = 1;
        }
        float ra = tauAlpha(dt, p->fixedTauS);
        if (isfinite(span) && span > 0.0f) {
            // In logs, so one huge scene does not drag the reference as far
            // as a run of ordinary ones
            s->refSpan = expf(logf(s->refSpan) + ra * (logf(span) - logf(s->refSpan)));
        }
        out->refSpan = s->refSpan;
        out->relief = fminf(p->reliefCap, p->fixedGain * out->span / s->refSpan);
    }

    // Learned: the network on every map, smoothed like the range
    if (p->mode == RANGE_MODE_LEARNED) {
        float ls, ln;
        if (p->externalShift > 0.0f && p->externalNearM > 0.0f) {
            ls = clampf(logf(p->externalShift), RANGE_LOG_SHIFT_MIN, RANGE_LOG_SHIFT_MAX);
            ln = clampf(logf(p->externalNearM), RANGE_LOG_NEAR_MIN, RANGE_LOG_NEAR_MAX);
        }
        else if (p->net == RANGE_NET_R11) {
            rangeNet(feat, logf(fmaxf(hi - lo, 1e-9f)), &ls, &ln);
        }
        else {
            rangeNet12(feat, logf(fmaxf(hi - lo, 1e-9f)), p->embed, &ls, &ln);
        }
        if (!s->learnedValid) {
            s->logShift = ls;
            s->logNear = ln;
            s->learnedValid = 1;
        }
        else {
            s->logShift += a * (ls - s->logShift);
            s->logNear += a * (ln - s->logNear);
        }
        float shift = expf(s->logShift);
        float nearM = expf(s->logNear);
        out->shift = shift;
        out->nearM = nearM;
        out->embedUsed = p->net == RANGE_NET_R12 && p->embed != NULL;
        out->farM = shift > 1e-4f ? nearM * (1.0f + shift) / shift : 0.0f;
        if (p->scaleKind == RANGE_SCALE_DISPARITY) {
            // The shift free disparity over its top runs from
            // shift / (1 + shift) to 1: that share of the relief, the map
            // itself the range's, as for Max
            out->relief = fminf(1.0f / (1.0f + shift), p->reliefCap);
        }
        else {
            float farM = out->farM > 0.0f ? out->farM : INFINITY;
            float capFar = rangeSoftCap(farM, p->capM, p->knee);
            float capNear = rangeSoftCap(nearM, p->capM, p->knee);
            out->capFarM = capFar;
            out->spanM = fmaxf(capFar - capNear, 0.0f);
            out->relief = p->scaleKind == RANGE_SCALE_CAP
                    ? fminf(p->reliefCap, out->spanM / fmaxf(p->capM, 1e-3f))
                    : p->reliefCap;  // Real size: rangeRelief finishes it
        }
    }

    // Flat content, on top of any mode
    if (p->flatStrength > 0.0f && guide != NULL) {
        float f = rangeFlatScore(guide, gw, gh);
        if (!s->flatValid) {
            s->flat = f;
            s->flatValid = 1;
        }
        else {
            s->flat += a * (f - s->flat);
        }
        out->flat = s->flat;
        out->relief *= 1.0f - clampf(p->flatStrength, 0.0f, 1.0f) * s->flat;
    }
}

float rangeRelief(const RangeOut* o, const RangeParams* p, float reliefDepthM) {
    if (o->mode == RANGE_MODE_LEARNED && o->scaleKind == RANGE_SCALE_REAL) {
        float want = p->realCmPerM / 100.0f * o->spanM;
        float r = reliefDepthM > 1e-4f ? want / reliefDepthM : 0.0f;
        r = fminf(r, p->reliefCap);
        float flatKeep = 1.0f - clampf(p->flatStrength, 0.0f, 1.0f) * o->flat;
        return r * flatKeep;
    }
    return o->relief;
}

// ---- Per texel ----

float rangeValue(const RangeOut* o, const RangeParams* p, float raw) {
    if (!isfinite(raw)) {
        return 0.0f;
    }
    float x = (raw - o->lo) / (o->hi - o->lo);
    float v;
    switch (o->mode) {
        case RANGE_MODE_LEARNED:
            if (o->scaleKind == RANGE_SCALE_DISPARITY) {
                v = x;
            }
            else {
                float d = x + o->shift;
                float z = d > 1e-6f ? o->nearM * (1.0f + o->shift) / d : INFINITY;
                float zc = rangeSoftCap(z, p->capM, p->knee);
                float nc = rangeSoftCap(o->nearM, p->capM, p->knee);
                float span = o->capFarM - nc;
                v = span > 1e-6f ? (o->capFarM - zc) / span : 1.0f;
            }
            break;
        default:
            v = x;
            break;
    }
    return clampf(v, 0.0f, 1.0f);
}

// ---- iw3's mapper ----

static float softplus01(float x, float bias, float scale) {
    float mn = log1pf(expf((0.0f - bias) * scale));
    float mx = log1pf(expf((1.0f - bias) * scale));
    float v = log1pf(expf((x - bias) * scale));
    return (v - mn) / (mx - mn);
}

static float invSoftplus01(float x, float bias, float scale) {
    float mn = logf(fmaxf(expm1f((0.0f - bias) * scale), 1e-6f));
    float mx = logf(fmaxf(expm1f((1.0f - bias) * scale), 1e-6f));
    float v = logf(fmaxf(expm1f((x - bias) * scale), 1e-6f));
    return (v - mn) / (mx - mn);
}

static float mapperLevel(float x, int level) {
    switch (level) {
        case -3: return invSoftplus01(x, -0.0001f, 3.4343f);
        case -2: return invSoftplus01(x, -0.0003f, 6.2626f);
        case -1: return invSoftplus01(x, -0.002102f, 7.8788f);
        case 1: return softplus01(x, 0.343f, 12.0f);
        case 2: return softplus01(x, 0.515f, 12.0f);
        case 3: return softplus01(x, 0.687f, 12.0f);
        default: return x;
    }
}

float rangeMapper(float x, float fg) {
    fg = clampf(fg, -3.0f, 3.0f);
    if (fg == 0.0f) {
        return x;
    }
    float m = fabsf(fg);
    float fa = floorf(m), fb = ceilf(m);
    float w = m - fa;
    int a = (int)fa, b = (int)fb;
    if (fg < 0.0f) {
        a = -a;
        b = -b;
    }
    float va = mapperLevel(x, a);
    if (w == 0.0f) {
        return va;
    }
    return va * (1.0f - w) + mapperLevel(x, b) * w;
}

// The curve tabled once per foreground scale and read with a linear step:
// the logs and exponents per texel cost 10 ms a map at 512x288
#define RANGE_CURVE_LUT 1024
static float curveLut[RANGE_CURVE_LUT + 1];
static float curveLutScale = 0.0f;

void rangeApply(const RangeOut* o, const RangeParams* p, const float* raw, float* norm,
                int w, int h) {
    int curve = p->fgScale != 0.0f;
    if (curve && curveLutScale != p->fgScale) {
        for (int i = 0; i <= RANGE_CURVE_LUT; i++) {
            curveLut[i] = clampf(rangeMapper((float)i / RANGE_CURVE_LUT, p->fgScale), 0.0f, 1.0f);
        }
        curveLutScale = p->fgScale;
    }
    for (int y = 0; y < h; y++) {
        const float* src = raw + (size_t)(h - 1 - y) * w;
        float* row = norm + (size_t)y * w;
        for (int x = 0; x < w; x++) {
            float v = rangeValue(o, p, src[x]);
            if (curve) {
                float f = v * RANGE_CURVE_LUT;
                int i = (int)f;
                i = i >= RANGE_CURVE_LUT ? RANGE_CURVE_LUT - 1 : i;
                v = curveLut[i] + (f - (float)i) * (curveLut[i + 1] - curveLut[i]);
            }
            row[x] = v;
        }
    }
}
