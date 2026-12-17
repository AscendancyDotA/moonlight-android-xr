#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "xr_depthmap.h"
#include "xr_shared.h"

float depthSpanFloor(float lo) {
    // About eighty float steps at lo
    float floor = fabsf(lo) * 1e-5f;
    return floor > 1e-6f ? floor : 1e-6f;
}

// 2nd and 98th percentile of the model output, via a histogram. Using the
// raw min and max lets one stray pixel own the whole mapping: on a measured
// frame the 2..98 span was 638 of an 805 wide min/max range, so a fifth of
// the output range was being spent on a handful of pixels.
void robustRange(const float* v, int count, float* outLo, float* outHi) {
    float lo = INFINITY, hi = -INFINITY;
    int finite = 0;
    for (int i = 0; i < count; i++) {
        float x = v[i];
        if (!isfinite(x)) {
            continue;
        }
        if (x < lo) lo = x;
        if (x > hi) hi = x;
        finite++;
    }
    if (finite == 0) {
        *outLo = 0.0f;
        *outHi = 1.0f;
        return;
    }
    if (hi <= lo) {
        *outLo = lo;
        *outHi = lo + fmaxf(1.0f, depthSpanFloor(lo));
        return;
    }

    int hist[DEPTH_HIST_BINS];
    memset(hist, 0, sizeof(hist));
    float scale = DEPTH_HIST_BINS / (hi - lo);
    for (int i = 0; i < count; i++) {
        if (!isfinite(v[i])) {
            continue;
        }
        int b = (int)((v[i] - lo) * scale);
        if (b < 0) b = 0;
        if (b >= DEPTH_HIST_BINS) b = DEPTH_HIST_BINS - 1;
        hist[b]++;
    }

    int loTarget = (int)(finite * 0.02f);
    int hiTarget = (int)(finite * 0.98f);
    int acc = 0, loBin = 0, hiBin = DEPTH_HIST_BINS - 1;
    for (int b = 0; b < DEPTH_HIST_BINS; b++) {
        acc += hist[b];
        if (acc >= loTarget) {
            loBin = b;
            break;
        }
    }
    acc = 0;
    for (int b = 0; b < DEPTH_HIST_BINS; b++) {
        acc += hist[b];
        if (acc >= hiTarget) {
            hiBin = b;
            break;
        }
    }

    *outLo = lo + loBin / scale;
    *outHi = lo + (hiBin + 1) / scale;
    // Written so a NaN span takes the floor too
    if (!(*outHi - *outLo >= depthSpanFloor(*outLo))) {
        *outHi = *outLo + depthSpanFloor(*outLo);
    }
}

static void boxBlurH(const float* src, float* dst, int w, int h, int r) {
    float inv = 1.0f / (float)(2 * r + 1);
    for (int y = 0; y < h; y++) {
        const float* s = src + (size_t)y * w;
        float* d = dst + (size_t)y * w;
        float sum = 0.0f;
        for (int i = -r; i <= r; i++) {
            int x = i < 0 ? 0 : (i >= w ? w - 1 : i);
            sum += s[x];
        }
        for (int x = 0; x < w; x++) {
            d[x] = sum * inv;
            int add = x + r + 1;
            int sub = x - r;
            sum += s[add >= w ? w - 1 : add] - s[sub < 0 ? 0 : sub];
        }
    }
}

// Column sums carried a row at a time. The obvious version, one column at a
// time, strides a whole row between reads and misses cache on every access,
// which cost 15 ms here rather than 1.
static void boxBlurV(const float* src, float* dst, int w, int h, int r, float* colSums) {
    float inv = 1.0f / (float)(2 * r + 1);
    memset(colSums, 0, (size_t)w * sizeof(float));
    for (int i = -r; i <= r; i++) {
        int y = i < 0 ? 0 : (i >= h ? h - 1 : i);
        const float* s = src + (size_t)y * w;
        for (int x = 0; x < w; x++) {
            colSums[x] += s[x];
        }
    }
    for (int y = 0; y < h; y++) {
        float* d = dst + (size_t)y * w;
        for (int x = 0; x < w; x++) {
            d[x] = colSums[x] * inv;
        }
        int add = y + r + 1;
        int sub = y - r;
        const float* a = src + (size_t)(add >= h ? h - 1 : add) * w;
        const float* b = src + (size_t)(sub < 0 ? 0 : sub) * w;
        for (int x = 0; x < w; x++) {
            colSums[x] += a[x] - b[x];
        }
    }
}

// Three box passes is close enough to a gaussian
void lowPass(const float* src, float* dst, float* scratch, float* colSums, int w, int h,
             int rx, int ry) {
    boxBlurH(src, scratch, w, h, rx);
    boxBlurV(scratch, dst, w, h, ry, colSums);
    boxBlurH(dst, scratch, w, h, rx);
    boxBlurV(scratch, dst, w, h, ry, colSums);
    boxBlurH(dst, scratch, w, h, rx);
    boxBlurV(scratch, dst, w, h, ry, colSums);
}

int depthSizeOk(int w, int h) {
    return w >= DEPTH_SHORT_MIN && h >= DEPTH_SHORT_MIN && w <= DEPTH_TEX_W_MAX
            && h <= DEPTH_TEX_H_MAX && (long)w * h <= (long)DEPTH_PIXELS_MAX
            && w % 8 == 0 && h % 8 == 0;
}

// The inpaint layer's size for a short side and the picture's height over
// width: the short side as given, the long one following the picture, both
// multiples of DEPTH_SHORT_STEP and the long one capped like the depth input's
int depthShapedSize(int shortSide, float heightOverWidth, int* outW, int* outH) {
    int s = shortSide < DEPTH_SHORT_MIN ? DEPTH_SHORT_MIN
            : (shortSide > DEPTH_SHORT_MAX ? DEPTH_SHORT_MAX : shortSide);
    s = (s + DEPTH_SHORT_STEP / 2) / DEPTH_SHORT_STEP * DEPTH_SHORT_STEP;
    float a = heightOverWidth > 0.0f ? heightOverWidth : 9.0f / 16.0f;
    float ratio = a <= 1.0f ? 1.0f / a : a;
    int lng = (int)((float)s * ratio / (float)DEPTH_SHORT_STEP + 0.5f) * DEPTH_SHORT_STEP;
    int cap = s * DEPTH_ASPECT_MAX < DEPTH_LONG_MAX ? s * DEPTH_ASPECT_MAX : DEPTH_LONG_MAX;
    lng = lng < s ? s : (lng > cap ? cap : lng);
    *outW = a <= 1.0f ? lng : s;
    *outH = a <= 1.0f ? s : lng;
    int levels = 1;
    for (int m = *outW > *outH ? *outW : *outH; m > 1; m >>= 1) {
        levels++;
    }
    return levels;
}

int depthInitialEdge(int w, int h, int down) {
    if ((long)w * h <= 512L * 288L) {
        return down ? h : w;
    }
    int across = w >= h ? 512 : 288;
    int up = w >= h ? 288 : 512;
    return down ? up : across;
}

// Plain compares rather than fmaxf and fminf, which carry NaN rules that
// keep the compiler from vectorising these loops; the map has no NaN left
// by the time it is normalised
#define MAX2(p, q) ((p) > (q) ? (p) : (q))
#define MIN2(p, q) ((p) < (q) ? (p) : (q))

// The largest and smallest of each texel and its two neighbours along the
// row, the edges taking only what is inside the map, as max_pool2d does
static void rowMaxMin(const float* s, float* mx, float* mn, int w) {
    if (w == 1) {
        mx[0] = mn[0] = s[0];
        return;
    }
    mx[0] = MAX2(s[0], s[1]);
    mn[0] = MIN2(s[0], s[1]);
    for (int x = 1; x < w - 1; x++) {
        mx[x] = MAX2(MAX2(s[x - 1], s[x]), s[x + 1]);
        mn[x] = MIN2(MIN2(s[x - 1], s[x]), s[x + 1]);
    }
    mx[w - 1] = MAX2(s[w - 2], s[w - 1]);
    mn[w - 1] = MIN2(s[w - 2], s[w - 1]);
}

static void rowMax(const float* s, float* mx, int w) {
    if (w == 1) {
        mx[0] = s[0];
        return;
    }
    mx[0] = MAX2(s[0], s[1]);
    for (int x = 1; x < w - 1; x++) {
        mx[x] = MAX2(MAX2(s[x - 1], s[x]), s[x + 1]);
    }
    mx[w - 1] = MAX2(s[w - 2], s[w - 1]);
}

// iw3's 3x3 gaussian, 21 31 21 / 31 48 31 / 21 31 21 over 256, of one row
// with the rows above and below, the edge column repeated
static float gaussAt(const float* up, const float* mid, const float* dn, int l, int x, int r) {
    return (21.0f * (up[l] + up[r] + dn[l] + dn[r])
            + 31.0f * (up[x] + dn[x] + mid[l] + mid[r]) + 48.0f * mid[x]) * (1.0f / 256.0f);
}

static void rowGauss(const float* up, const float* mid, const float* dn, float* o, int w) {
    o[0] = gaussAt(up, mid, dn, 0, 0, w > 1 ? 1 : 0);
    for (int x = 1; x < w - 1; x++) {
        o[x] = gaussAt(up, mid, dn, x - 1, x, x + 1);
    }
    if (w > 1) {
        o[w - 1] = gaussAt(up, mid, dn, w - 2, w - 1, w - 1);
    }
}

void depthEdgeDilate(float* d, float* a, float* b, float* c, int w, int h, int n) {
    const size_t count = (size_t)w * h;
    for (int pass = 0; pass < n; pass++) {
        // The range of each 3x3 neighbourhood into a, through row maxima in b
        // and minima in c, with its sum and sum of squares on the way
        for (int y = 0; y < h; y++) {
            rowMaxMin(d + (size_t)y * w, b + (size_t)y * w, c + (size_t)y * w, w);
        }
        double sum = 0.0, sq = 0.0;
        float rlo = INFINITY, rhi = -INFINITY;
        for (int y = 0; y < h; y++) {
            size_t u = (size_t)(y > 0 ? y - 1 : y) * w;
            size_t m = (size_t)y * w;
            size_t v = (size_t)(y + 1 < h ? y + 1 : y) * w;
            float rs = 0.0f, rq = 0.0f;
            for (int x = 0; x < w; x++) {
                float r = MAX2(MAX2(b[u + x], b[m + x]), b[v + x])
                          - MIN2(MIN2(c[u + x], c[m + x]), c[v + x]);
                a[m + x] = r;
                rs += r;
                rq += r * r;
                rlo = MIN2(rlo, r);
                rhi = MAX2(rhi, r);
            }
            sum += rs;
            sq += rq;
        }
        float mean = (float)(sum / (double)count);
        double var = sq / (double)count - (double)mean * mean;
        float sd = (float)sqrt(var > 0.0 ? var : 0.0);
        // Standardised and clamped to +-3, then spread over 0..1 by the
        // smallest and largest of that, which are those of the range
        // themselves since the standardising is monotonic
        float inv = 1.0f / (sd + 1e-6f);
        float zlo = MIN2(MAX2((rlo - mean) * inv, -3.0f), 3.0f);
        float zhi = MIN2(MAX2((rhi - mean) * inv, -3.0f), 3.0f);
        float spread = 1.0f / ((zhi - zlo) + 1e-6f);
        // The gaussian into b, then its row maxima into c
        for (int y = 0; y < h; y++) {
            const float* up = d + (size_t)(y > 0 ? y - 1 : y) * w;
            const float* dn = d + (size_t)(y + 1 < h ? y + 1 : y) * w;
            rowGauss(up, d + (size_t)y * w, dn, b + (size_t)y * w, w);
        }
        for (int y = 0; y < h; y++) {
            rowMax(b + (size_t)y * w, c + (size_t)y * w, w);
        }
        // Its 3x3 maximum down the columns of c, and the step towards it
        for (int y = 0; y < h; y++) {
            size_t u = (size_t)(y > 0 ? y - 1 : y) * w;
            size_t m = (size_t)y * w;
            size_t v = (size_t)(y + 1 < h ? y + 1 : y) * w;
            for (int x = 0; x < w; x++) {
                float g = MAX2(MAX2(c[u + x], c[m + x]), c[v + x]);
                float z = MIN2(MAX2((a[m + x] - mean) * inv, -3.0f), 3.0f);
                float wt = (z - zlo) * spread;
                d[m + x] += (g - d[m + x]) * wt;
            }
        }
    }
}

// Averaging over real time rather than per map was prompted by Nightfall
// (github.com/tB0nE/nightfall, GPLv3), which smooths its maps this way; the
// code here is our own.
float depthTauAlpha(float dtSec, float tauSec) {
    if (!(tauSec > 0.0f)) {
        return 1.0f;
    }
    float dt = dtSec < DEPTH_TAU_DT_MIN_S ? DEPTH_TAU_DT_MIN_S
             : dtSec > DEPTH_TAU_DT_MAX_S ? DEPTH_TAU_DT_MAX_S : dtSec;
    return 1.0f - expf(-dt / tauSec);
}

void depthUnpackRgba(const unsigned char* rgba, float* rgb, int w, int h) {
    for (int y = 0; y < h; y++) {
        const unsigned char* src = rgba + (size_t)(h - 1 - y) * w * 4;
        float* dst = rgb + (size_t)y * w * 3;
        for (int x = 0; x < w; x++) {
            dst[x * 3 + 0] = src[x * 4 + 0] * (1.0f / 255.0f);
            dst[x * 3 + 1] = src[x * 4 + 1] * (1.0f / 255.0f);
            dst[x * 3 + 2] = src[x * 4 + 2] * (1.0f / 255.0f);
        }
    }
}

void depthNormalize(const float* raw, float* norm, int w, int h, float lo, float rangeLo,
                    float scale) {
    for (int y = 0; y < h; y++) {
        const float* src = raw + (size_t)(h - 1 - y) * w;
        float* row = norm + (size_t)y * w;
        for (int x = 0; x < w; x++) {
            // A NaN, from the model or from a texel of the average nothing
            // finite has reached yet, would otherwise sail through the clamps
            // below
            float v = (depthRead(src[x], lo) - rangeLo) * scale;
            if (v < 0.0f) v = 0.0f;
            if (v > 1.0f) v = 1.0f;
            row[x] = v;
        }
    }
}

void depthPack(const float* guide, const float* norm, const float* low, unsigned char* dst,
               int w, int h, float conv, float kg, float kl) {
    for (int y = 0; y < h; y++) {
        const float* g = guide + (size_t)(h - 1 - y) * w * 3;
        const float* n = norm + (size_t)y * w;
        const float* l = low != NULL ? low + (size_t)y * w : NULL;
        unsigned char* out = dst + (size_t)y * w * 4;
        for (int x = 0; x < w; x++) {
            float v = l != NULL ? conv + kg * (l[x] - conv) + kl * (n[x] - l[x]) : n[x];
            if (v < 0.0f) v = 0.0f;
            if (v > 1.0f) v = 1.0f;

            out[x * 4 + 0] = (unsigned char)(g[x * 3 + 0] * 255.0f + 0.5f);
            out[x * 4 + 1] = (unsigned char)(g[x * 3 + 1] * 255.0f + 0.5f);
            out[x * 4 + 2] = (unsigned char)(g[x * 3 + 2] * 255.0f + 0.5f);
            out[x * 4 + 3] = (unsigned char)(v * 255.0f + 0.5f);
        }
    }
}

void depthPackBytes(const unsigned char* guideRgba, const float* norm, const float* low,
                    unsigned char* dst, int w, int h, float conv, float kg, float kl) {
    memcpy(dst, guideRgba, (size_t)w * h * 4);
    for (int y = 0; y < h; y++) {
        const float* n = norm + (size_t)y * w;
        const float* l = low != NULL ? low + (size_t)y * w : NULL;
        unsigned char* out = dst + (size_t)y * w * 4 + 3;
        for (int x = 0; x < w; x++) {
            float v = l != NULL ? conv + kg * (l[x] - conv) + kl * (n[x] - l[x]) : n[x];
            if (v < 0.0f) v = 0.0f;
            if (v > 1.0f) v = 1.0f;
            out[x * 4] = (unsigned char)(v * 255.0f + 0.5f);
        }
    }
}

void depthTauBlend(float* avg, const float* v, int count, float alpha, int seed) {
    for (int i = 0; i < count; i++) {
        float x = v[i];
        if (seed) {
            avg[i] = x;
        }
        else if (isfinite(x)) {
            float a = avg[i];
            avg[i] = isfinite(a) ? a + alpha * (x - a) : x;
        }
    }
}

void depthRangeStep(DepthRange* r, float lo, float hi, float dtSec, float tauSec) {
    if (!r->valid || !(tauSec > 0.0f)) {
        r->lo = lo;
        r->hi = hi;
        r->valid = 1;
        return;
    }
    float a = depthTauAlpha(dtSec, tauSec);
    r->lo += a * (lo - r->lo);
    r->hi += a * (hi - r->hi);
}

float depthRangeScale(const DepthRange* r) {
    float span = r->hi - r->lo;
    float least = depthSpanFloor(r->lo);
    return 1.0f / (span >= least ? span : least);
}

// Cell edges come from h * i / 16 and w * i / 16, so a side 16 does not divide
// still has every pixel in a cell. Each band of rows is summed a column at a
// time first, which vectorises, and the luma weights go on once per cell. The
// histogram samples a lattice of about 64 by 64 pixels, plenty for 16 bins,
// into four sets of counts in turn, so a run of pixels in one bin is not a
// chain of increments each waiting on the one before.
void depthThumbMake(DepthThumb* t, const float* rgb, int w, int h) {
    if (w < DEPTH_CUT_GRID || h < DEPTH_CUT_GRID) {
        memset(t, 0, sizeof(*t));
        return;
    }
    float cols[3 * w];
    for (int by = 0; by < DEPTH_CUT_GRID; by++) {
        int y0 = by * h / DEPTH_CUT_GRID;
        int y1 = (by + 1) * h / DEPTH_CUT_GRID;
        memset(cols, 0, sizeof(cols));
        for (int y = y0; y < y1; y++) {
            const float* row = rgb + (size_t)y * w * 3;
            for (int i = 0; i < 3 * w; i++) {
                cols[i] += row[i];
            }
        }
        for (int bx = 0; bx < DEPTH_CUT_GRID; bx++) {
            int x0 = bx * w / DEPTH_CUT_GRID;
            int x1 = (bx + 1) * w / DEPTH_CUT_GRID;
            float r = 0.0f, g = 0.0f, b = 0.0f;
            for (int x = x0; x < x1; x++) {
                r += cols[x * 3 + 0];
                g += cols[x * 3 + 1];
                b += cols[x * 3 + 2];
            }
            int count = (y1 - y0) * (x1 - x0);
            t->grid[by * DEPTH_CUT_GRID + bx] = count > 0
                    ? (0.299f * r + 0.587f * g + 0.114f * b) / (float)count : 0.0f;
        }
    }

    int hist[4][DEPTH_CUT_BINS];
    memset(hist, 0, sizeof(hist));
    int stepX = w / 64 > 1 ? w / 64 : 1;
    int stepY = h / 64 > 1 ? h / 64 : 1;
    int samples = 0;
    for (int y = stepY / 2; y < h; y += stepY) {
        const float* row = rgb + (size_t)y * w * 3;
        for (int x = stepX / 2, i = 0; x < w; x += stepX, i++) {
            const float* q = row + x * 3;
            float l = 0.299f * q[0] + 0.587f * q[1] + 0.114f * q[2];
            int bin = (int)(l * DEPTH_CUT_BINS);
            bin = bin < 0 ? 0 : bin >= DEPTH_CUT_BINS ? DEPTH_CUT_BINS - 1 : bin;
            hist[i & 3][bin]++;
            samples++;
        }
    }
    float inv = samples > 0 ? 1.0f / (float)samples : 0.0f;
    for (int bin = 0; bin < DEPTH_CUT_BINS; bin++) {
        t->hist[bin] = (hist[0][bin] + hist[1][bin] + hist[2][bin] + hist[3][bin]) * inv;
    }
}

float depthThumbDiff(const DepthThumb* a, const DepthThumb* b) {
    float sum = 0.0f;
    for (int i = 0; i < DEPTH_CUT_GRID * DEPTH_CUT_GRID; i++) {
        sum += fabsf(a->grid[i] - b->grid[i]);
    }
    return sum / (DEPTH_CUT_GRID * DEPTH_CUT_GRID);
}

float depthThumbHistDiff(const DepthThumb* a, const DepthThumb* b) {
    float sum = 0.0f;
    for (int i = 0; i < DEPTH_CUT_BINS; i++) {
        sum += fabsf(a->hist[i] - b->hist[i]);
    }
    return 0.5f * sum;
}

float depthThumbCorr(const DepthThumb* a, const DepthThumb* b) {
    const int count = DEPTH_CUT_GRID * DEPTH_CUT_GRID;
    float ma = 0.0f, mb = 0.0f;
    for (int i = 0; i < count; i++) {
        ma += a->grid[i];
        mb += b->grid[i];
    }
    ma /= count;
    mb /= count;
    float ab = 0.0f, aa = 0.0f, bb = 0.0f;
    for (int i = 0; i < count; i++) {
        float x = a->grid[i] - ma;
        float y = b->grid[i] - mb;
        ab += x * y;
        aa += x * x;
        bb += y * y;
    }
    if (aa < DEPTH_CUT_FLAT * count || bb < DEPTH_CUT_FLAT * count) {
        return 0.0f;
    }
    return ab / sqrtf(aa * bb);
}

// A cut is a settled picture, one jump, then a capture that stays with where
// the jump went. A flash jumps there and back and a fast pan is a run of
// jumps, so neither is confirmed, though the per texel average still starts
// again at every jump, which costs one map without it. A fade or an exposure
// change keeps the layout, which the correlation sees, and a pan across a
// skipped capture moves about as far on the steps either side of it and
// further again from the capture two back.
int depthCutStep(DepthCut* c, const DepthThumb* t, float* diff, float* hist) {
    if (!c->haveLast) {
        c->last = *t;
        c->haveLast = 1;
        c->haveOlder = 0;
        c->lastJumped = 0;
        c->pending = 0;
        c->lastDiff = 0.0f;
        *diff = 0.0f;
        *hist = 0.0f;
        return 0;
    }
    float d = depthThumbDiff(t, &c->last);
    float h = depthThumbHistDiff(t, &c->last);
    int jump = d > DEPTH_CUT_JUMP_DIFF || h > DEPTH_CUT_JUMP_HIST;
    int result = jump ? DEPTH_CUT_JUMP : 0;
    *diff = d;
    *hist = h;

    if (c->pending) {
        c->pending = 0;
        int farFromBefore = depthThumbDiff(t, &c->before) > DEPTH_CUT_JUMP_DIFF
                || depthThumbHistDiff(t, &c->before) > DEPTH_CUT_JUMP_HIST;
        int nearLast = d < DEPTH_CUT_SAME_DIFF && h < DEPTH_CUT_SAME_HIST;
        float corr = depthThumbCorr(&c->last, &c->before);
        float around = c->settledDiff > d ? c->settledDiff : d;
        if (farFromBefore && nearLast && corr < DEPTH_CUT_CORR_MAX
                && c->jumpDiff >= DEPTH_CUT_STAND_OUT * around
                && c->twoBackDiff <= DEPTH_CUT_TWO_BACK * c->jumpDiff) {
            result |= DEPTH_CUT_CONFIRMED;
            *diff = c->jumpDiff;
            *hist = c->jumpHist;
            c->corr = corr;
        }
    }
    // Only a jump out of a capture that did not jump waits for confirmation,
    // so this never arms over one already waiting
    if (jump && !c->lastJumped) {
        c->pending = 1;
        c->before = c->last;
        c->settledDiff = c->lastDiff;
        c->twoBackDiff = c->haveOlder ? depthThumbDiff(t, &c->older) : d;
        c->jumpDiff = d;
        c->jumpHist = h;
    }
    c->lastJumped = jump;
    c->lastDiff = d;
    c->older = c->last;
    c->haveOlder = 1;
    c->last = *t;
    return result;
}

void depthResetsSet(DepthResets* r, int pair, int flags) {
    r->pair[pair] = flags;
}

int depthResetsTake(DepthResets* r, int pair) {
    int due = r->pair[pair] | r->carry;
    r->pair[pair] = 0;
    r->carry = 0;
    return due;
}

void depthResetsDrop(DepthResets* r, int pair) {
    r->carry |= r->pair[pair];
    r->pair[pair] = 0;
}


// ---- Round 7: a still picture keeps a still map, and the filters ----

// The texel's colour moved between the two guides by more than this, summed
// over R, G and B in bytes: past what a video encoder's noise moves an
// unchanged screen by
static int guideMoved(const unsigned char* a, const unsigned char* b, int thresh) {
    int d = abs((int)a[0] - (int)b[0]) + abs((int)a[1] - (int)b[1]) + abs((int)a[2] - (int)b[2]);
    return d > thresh;
}

int depthStillBlend(float* avg, const float* v, const unsigned char* guide,
                    const unsigned char* prevGuide, int w, int h, float alphaMove,
                    float alphaStill, int thresh, int seed) {
    int moving = 0;
    for (int y = 0; y < h; y++) {
        // v and avg run top row first, the guides bottom row first
        const unsigned char* g = guide != NULL ? guide + (size_t)(h - 1 - y) * w * 4 : NULL;
        const unsigned char* p = prevGuide != NULL ? prevGuide + (size_t)(h - 1 - y) * w * 4
                                                   : NULL;
        float* a = avg + (size_t)y * w;
        const float* s = v + (size_t)y * w;
        for (int x = 0; x < w; x++) {
            int moved = g == NULL || p == NULL || guideMoved(g + x * 4, p + x * 4, thresh);
            moving += moved;
            float val = s[x];
            if (seed) {
                a[x] = val;
            }
            else if (isfinite(val)) {
                float cur = a[x];
                float k = moved ? alphaMove : alphaStill;
                a[x] = isfinite(cur) ? cur + k * (val - cur) : val;
            }
        }
    }
    return moving;
}

int depthStillStep(DepthStill* s, int moving, int count, float dtSec, float holdSec) {
    float share = count > 0 ? (float)moving / (float)count : 1.0f;
    if (share > DEPTH_STILL_SHARE) {
        s->stillSec = 0.0f;
        s->frozen = 0;
        return 0;
    }
    float dt = dtSec < 0.0f ? 0.0f : dtSec > DEPTH_TAU_DT_MAX_S ? DEPTH_TAU_DT_MAX_S : dtSec;
    s->stillSec += dt;
    if (s->stillSec >= holdSec) {
        s->frozen = 1;
    }
    return s->frozen;
}

static int cmpSwap(float* a, float* b) {
    if (*a > *b) {
        float t = *a;
        *a = *b;
        *b = t;
    }
    return 0;
}

// The median of nine by the 19 exchange network
static float median9(float p[9]) {
    cmpSwap(&p[1], &p[2]); cmpSwap(&p[4], &p[5]); cmpSwap(&p[7], &p[8]);
    cmpSwap(&p[0], &p[1]); cmpSwap(&p[3], &p[4]); cmpSwap(&p[6], &p[7]);
    cmpSwap(&p[1], &p[2]); cmpSwap(&p[4], &p[5]); cmpSwap(&p[7], &p[8]);
    cmpSwap(&p[0], &p[3]); cmpSwap(&p[5], &p[8]); cmpSwap(&p[4], &p[7]);
    cmpSwap(&p[3], &p[6]); cmpSwap(&p[1], &p[4]); cmpSwap(&p[2], &p[5]);
    cmpSwap(&p[4], &p[7]); cmpSwap(&p[4], &p[2]); cmpSwap(&p[6], &p[4]);
    cmpSwap(&p[4], &p[2]);
    return p[4];
}

void depthMedian3(float* d, float* tmp, int w, int h, float strength) {
    if (!(strength > 0.0f) || w < 3 || h < 3) {
        return;
    }
    if (strength > 1.0f) strength = 1.0f;
    memcpy(tmp, d, (size_t)w * h * sizeof(float));
    for (int y = 0; y < h; y++) {
        const float* up = tmp + (size_t)(y > 0 ? y - 1 : 0) * w;
        const float* mid = tmp + (size_t)y * w;
        const float* dn = tmp + (size_t)(y < h - 1 ? y + 1 : h - 1) * w;
        float* o = d + (size_t)y * w;
        for (int x = 0; x < w; x++) {
            int l = x > 0 ? x - 1 : 0, r = x < w - 1 ? x + 1 : w - 1;
            float p[9] = { up[l], up[x], up[r], mid[l], mid[x], mid[r], dn[l], dn[x], dn[r] };
            float m = median9(p);
            o[x] = mid[x] + strength * (m - mid[x]);
        }
    }
}

// exp(-(dc / sigma)^2 / 2) for a colour distance dc of 0..765 summed bytes,
// tabled once per sigma
static void colourWeights(float* table, float sigma) {
    for (int i = 0; i < 766; i++) {
        float t = (float)i / sigma;
        table[i] = expf(-0.5f * t * t);
    }
}

void depthJointBilateral(float* d, const unsigned char* guide, float* tmp, int w, int h,
                         float strength) {
    if (!(strength > 0.0f) || w < 5 || h < 5) {
        return;
    }
    if (strength > 1.0f) strength = 1.0f;
    // Wider in colour the stronger it is: at full strength texels a fifth
    // of the colour range apart still count half
    static float table[766];
    static float tableSigma = -1.0f;
    float sigma = 12.0f + 60.0f * strength;
    if (sigma != tableSigma) {
        colourWeights(table, sigma);
        tableSigma = sigma;
    }
    // 5x5, spatial sigma 1.2 texels
    static const float SPATIAL[3] = { 1.0f, 0.7066483f, 0.2493522f };
    memcpy(tmp, d, (size_t)w * h * sizeof(float));
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const unsigned char* c0 = guide + ((size_t)y * w + x) * 4;
            float sum = 0.0f, wsum = 0.0f;
            for (int j = -2; j <= 2; j++) {
                int yy = y + j < 0 ? 0 : y + j >= h ? h - 1 : y + j;
                const float* row = tmp + (size_t)yy * w;
                const unsigned char* grow = guide + (size_t)yy * w * 4;
                float sj = SPATIAL[j < 0 ? -j : j];
                for (int i = -2; i <= 2; i++) {
                    int xx = x + i < 0 ? 0 : x + i >= w ? w - 1 : x + i;
                    const unsigned char* c = grow + xx * 4;
                    int dc = abs((int)c[0] - (int)c0[0]) + abs((int)c[1] - (int)c0[1])
                            + abs((int)c[2] - (int)c0[2]);
                    float wt = sj * SPATIAL[i < 0 ? -i : i] * table[dc];
                    sum += wt * row[xx];
                    wsum += wt;
                }
            }
            float f = sum / wsum;
            float cur = tmp[(size_t)y * w + x];
            d[(size_t)y * w + x] = cur + strength * (f - cur);
        }
    }
}

static float sampleClamped(const float* m, int w, int h, float x, float y) {
    x = x < 0.0f ? 0.0f : x > (float)(w - 1) ? (float)(w - 1) : x;
    y = y < 0.0f ? 0.0f : y > (float)(h - 1) ? (float)(h - 1) : y;
    int x0 = (int)x, y0 = (int)y;
    int x1 = x0 + 1 < w ? x0 + 1 : x0, y1 = y0 + 1 < h ? y0 + 1 : y0;
    float fx = x - (float)x0, fy = y - (float)y0;
    float a = m[(size_t)y0 * w + x0] + fx * (m[(size_t)y0 * w + x1] - m[(size_t)y0 * w + x0]);
    float b = m[(size_t)y1 * w + x0] + fx * (m[(size_t)y1 * w + x1] - m[(size_t)y1 * w + x0]);
    return a + fy * (b - a);
}

void depthEdgeAntiAlias(float* d, float* tmp, int w, int h, float strength) {
    if (!(strength > 0.0f) || w < 3 || h < 3) {
        return;
    }
    if (strength > 1.0f) strength = 1.0f;
    memcpy(tmp, d, (size_t)w * h * sizeof(float));
    for (int y = 1; y < h - 1; y++) {
        const float* up = tmp + (size_t)(y - 1) * w;
        const float* mid = tmp + (size_t)y * w;
        const float* dn = tmp + (size_t)(y + 1) * w;
        for (int x = 1; x < w - 1; x++) {
            // Sobel, then a five tap average along the edge (across the
            // gradient), which takes the stair steps out of an edge without
            // moving it
            float gx = (up[x + 1] + 2.0f * mid[x + 1] + dn[x + 1])
                    - (up[x - 1] + 2.0f * mid[x - 1] + dn[x - 1]);
            float gy = (dn[x - 1] + 2.0f * dn[x] + dn[x + 1])
                    - (up[x - 1] + 2.0f * up[x] + up[x + 1]);
            float g2 = gx * gx + gy * gy;
            if (g2 < 1e-6f) {
                continue;
            }
            float inv = 1.0f / sqrtf(g2);
            float tx = -gy * inv, ty = gx * inv;
            float s = mid[x] * 0.3f;
            s += 0.225f * (sampleClamped(tmp, w, h, x + tx, y + ty)
                           + sampleClamped(tmp, w, h, x - tx, y - ty));
            s += 0.125f * (sampleClamped(tmp, w, h, x + 2.0f * tx, y + 2.0f * ty)
                           + sampleClamped(tmp, w, h, x - 2.0f * tx, y - 2.0f * ty));
            // Only where there is an edge: weight by the gradient against a
            // tenth of the range per texel
            float e = sqrtf(g2) * 2.5f;
            e = e > 1.0f ? 1.0f : e;
            d[(size_t)y * w + x] = mid[x] + strength * e * (s - mid[x]);
        }
    }
}

int depthFlatten(float* d, int w, int h, float strength, float coef[6]) {
    if (!(strength > 0.0f) || w < 4 || h < 4) {
        return 0;
    }
    if (strength > 1.0f) strength = 1.0f;
    // Least squares of a quadric in x, y in -1..1 over a lattice of texels:
    // 1, x, y, x^2, xy, y^2
    double ata[6][6] = { { 0 } }, atb[6] = { 0 };
    int stepX = w / 64 > 1 ? w / 64 : 1, stepY = h / 64 > 1 ? h / 64 : 1;
    for (int y = 0; y < h; y += stepY) {
        double fy = 2.0 * (y + 0.5) / h - 1.0;
        for (int x = 0; x < w; x += stepX) {
            double fx = 2.0 * (x + 0.5) / w - 1.0;
            double b[6] = { 1.0, fx, fy, fx * fx, fx * fy, fy * fy };
            double v = d[(size_t)y * w + x];
            for (int i = 0; i < 6; i++) {
                atb[i] += b[i] * v;
                for (int j = 0; j < 6; j++) {
                    ata[i][j] += b[i] * b[j];
                }
            }
        }
    }
    // Gauss-Jordan with partial pivoting
    double m[6][7];
    for (int i = 0; i < 6; i++) {
        for (int j = 0; j < 6; j++) m[i][j] = ata[i][j];
        m[i][6] = atb[i];
    }
    for (int c = 0; c < 6; c++) {
        int piv = c;
        for (int r = c + 1; r < 6; r++) {
            if (fabs(m[r][c]) > fabs(m[piv][c])) piv = r;
        }
        if (fabs(m[piv][c]) < 1e-12) {
            return 0;
        }
        if (piv != c) {
            for (int k = 0; k < 7; k++) {
                double t = m[c][k]; m[c][k] = m[piv][k]; m[piv][k] = t;
            }
        }
        for (int r = 0; r < 6; r++) {
            if (r == c) continue;
            double f = m[r][c] / m[c][c];
            for (int k = c; k < 7; k++) m[r][k] -= f * m[c][k];
        }
    }
    float k[6];
    for (int i = 0; i < 6; i++) {
        k[i] = (float)(m[i][6] / m[i][i]);
        if (coef != NULL) coef[i] = k[i];
    }
    // Only the shape goes: the constant stays, so the map keeps its level
    for (int y = 0; y < h; y++) {
        float fy = 2.0f * (y + 0.5f) / h - 1.0f;
        float* row = d + (size_t)y * w;
        for (int x = 0; x < w; x++) {
            float fx = 2.0f * (x + 0.5f) / w - 1.0f;
            float shape = k[1] * fx + k[2] * fy + k[3] * fx * fx + k[4] * fx * fy + k[5] * fy * fy;
            float v = row[x] - strength * shape;
            row[x] = v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
        }
    }
    return 1;
}

int depthInputHold(const unsigned char* rgba, unsigned char* held, unsigned char* mask,
                   unsigned char* tmp, int w, int h, int thresh, int radius, int seed) {
    size_t count = (size_t)w * h;
    if (seed || thresh <= 0) {
        memcpy(held, rgba, count * 4);
        return (int)count;
    }
    for (size_t k = 0; k < count; k++) {
        const unsigned char* a = rgba + k * 4;
        const unsigned char* b = held + k * 4;
        int d0 = abs((int)a[0] - (int)b[0]);
        int d1 = abs((int)a[1] - (int)b[1]);
        int d2 = abs((int)a[2] - (int)b[2]);
        int d = MAX2(d0, MAX2(d1, d2));
        tmp[k] = (unsigned char)(d > thresh);
    }
    // Grown across, then down, by a running count in the window
    if (radius > 0) {
        for (int y = 0; y < h; y++) {
            const unsigned char* src = tmp + (size_t)y * w;
            unsigned char* dst = mask + (size_t)y * w;
            int n = 0;
            for (int x = 0; x <= radius && x < w; x++) n += src[x];
            for (int x = 0; x < w; x++) {
                dst[x] = n > 0;
                int out = x - radius, in = x + radius + 1;
                if (out >= 0) n -= src[out];
                if (in < w) n += src[in];
            }
        }
        for (int x = 0; x < w; x++) {
            int n = 0;
            for (int y = 0; y <= radius && y < h; y++) n += mask[(size_t)y * w + x];
            for (int y = 0; y < h; y++) {
                tmp[(size_t)y * w + x] = n > 0;
                int out = y - radius, in = y + radius + 1;
                if (out >= 0) n -= mask[(size_t)out * w + x];
                if (in < h) n += mask[(size_t)in * w + x];
            }
        }
    }
    int taken = 0;
    for (size_t k = 0; k < count; k++) {
        if (tmp[k]) {
            memcpy(held + k * 4, rgba + k * 4, 4);
            taken++;
        }
    }
    return taken;
}

void depthInputChange(const unsigned char* a, const unsigned char* b, int w, int h, int thresh,
                      float* meanLevels, float* overShare) {
    size_t count = (size_t)w * h;
    double sum = 0.0;
    size_t over = 0;
    for (size_t k = 0; k < count; k++) {
        const unsigned char* p = a + k * 4;
        const unsigned char* q = b + k * 4;
        int d0 = abs((int)p[0] - (int)q[0]);
        int d1 = abs((int)p[1] - (int)q[1]);
        int d2 = abs((int)p[2] - (int)q[2]);
        sum += d0 + d1 + d2;
        over += MAX2(d0, MAX2(d1, d2)) > thresh;
    }
    *meanLevels = count ? (float)(sum / (3.0 * (double)count)) : 0.0f;
    *overShare = count ? (float)over / (float)count : 0.0f;
}

float depthRawChange(const float* a, const float* b, int count, float span) {
    if (count <= 0 || !(span > 0.0f)) {
        return 0.0f;
    }
    double sum = 0.0;
    for (int k = 0; k < count; k++) {
        float d = a[k] - b[k];
        if (isfinite(d)) {
            sum += fabsf(d);
        }
    }
    return (float)(sum / (double)count / (double)span);
}

// Weighted moments of raw (x) against ref (y) on a grid of samples, with a
// Cauchy weight on each sample's residual from the line a x + b (scale 0 =
// every sample alike), and the reduced major axis line through them: the
// slope is the ratio of the spreads, which noise in either map does not
// bias the way a least squares slope is biased low by noise in x
static int gaugeFit(const float* raw, const float* ref, int w, int h, int stride, float a,
                    float b, float scale, float* outA, float* outB, float* outCorr,
                    float* outRms, float* outSpread) {
    double sw = 0.0, sx = 0.0, sy = 0.0, sxx = 0.0, syy = 0.0, sxy = 0.0, srr = 0.0;
    float inv = scale > 0.0f ? 1.0f / (2.0f * scale) : 0.0f;
    for (int y = stride / 2; y < h; y += stride) {
        const float* xr = raw + (size_t)y * w;
        const float* yr = ref + (size_t)y * w;
        for (int x = stride / 2; x < w; x += stride) {
            float xv = xr[x], yv = yr[x];
            if (!isfinite(xv) || !isfinite(yv)) {
                continue;
            }
            float r = a * xv + b - yv;
            float t = r * inv;
            float wt = 1.0f / (1.0f + t * t);
            sw += wt;
            sx += wt * xv;
            sy += wt * yv;
            sxx += (double)wt * xv * xv;
            syy += (double)wt * yv * yv;
            sxy += (double)wt * xv * yv;
            srr += (double)wt * r * r;
        }
    }
    if (!(sw > 16.0)) {
        return 0;
    }
    double mx = sx / sw, my = sy / sw;
    double vx = sxx / sw - mx * mx, vy = syy / sw - my * my, cxy = sxy / sw - mx * my;
    if (!(vx > 1e-18) || !(vy > 1e-18)) {
        return 0;
    }
    double corr = cxy / sqrt(vx * vy);
    double slope = sqrt(vy / vx);
    *outA = (float)slope;
    *outB = (float)(my - slope * mx);
    *outCorr = (float)corr;
    *outRms = (float)sqrt(srr / sw);
    *outSpread = (float)sqrt(vy);
    return isfinite(*outA) && isfinite(*outB) && isfinite(*outCorr);
}

int depthGaugeStep(DepthGauge* g, float* raw, float* ref, int w, int h, float strength,
                   float dtSec, int reset) {
    const size_t count = (size_t)w * h;
    strength = !(strength >= 0.0f) ? 0.0f : strength > 1.0f ? 1.0f : strength;
    if (!(strength > 0.0f)) {
        memset(g, 0, sizeof(*g));
        g->a = 1.0f;
        return 0;
    }
    if (reset || !g->valid) {
        memset(g, 0, sizeof(*g));
        g->a = 1.0f;
        g->valid = 1;
        memcpy(ref, raw, count * sizeof(float));
        return 0;
    }
    int stride = 1;
    while ((count / (size_t)(stride * stride)) > GAUGE_SAMPLES) {
        stride++;
    }
    // The plain fit, then twice more with the texels that really changed
    // (something moved in the picture) weighted down by how far off they are
    float a = 1.0f, b = 0.0f, corr = 0.0f, rms = 0.0f, spread = 0.0f;
    int ok = gaugeFit(raw, ref, w, h, stride, 1.0f, 0.0f, 0.0f, &a, &b, &corr, &rms, &spread);
    for (int pass = 0; ok && pass < 2; pass++) {
        float fa = a, fb = b, plainRms = 0.0f;
        // The residual's size about this line, every sample alike
        float ta, tb, tc, ts;
        if (!gaugeFit(raw, ref, w, h, stride, fa, fb, 0.0f, &ta, &tb, &tc, &plainRms, &ts)) {
            break;
        }
        float fc, fr, fs;
        if (!(plainRms > 0.0f)
                || !gaugeFit(raw, ref, w, h, stride, fa, fb, plainRms, &a, &b, &fc, &fr, &fs)) {
            a = fa;
            b = fb;
            break;
        }
    }
    float pa = g->a, pb = g->b;
    // How far the fit is trusted: in full for the same scene, not at all for
    // another picture, where the gauge in force stays
    float trust = 0.0f;
    if (ok && a > 1.0f / GAUGE_SCALE_MAX && a < GAUGE_SCALE_MAX) {
        float t = (corr - GAUGE_CORR_NONE) / (GAUGE_CORR_SAME - GAUGE_CORR_NONE);
        t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
        trust = t * t * (3.0f - 2.0f * t);
    }
    g->corr = ok ? corr : 0.0f;
    g->same = trust >= 1.0f;
    g->tookScale = trust > 0.0f && pa > 1e-6f ? a / pa - 1.0f : 0.0f;
    g->tookShift = trust > 0.0f && spread > 1e-12f ? (b - pb) / spread : 0.0f;
    float na = pa + trust * (a - pa);
    float nb = pb + trust * (b - pb);
    // Back toward the model's own scale and shift, slowly
    float dt = !(dtSec > 0.0f) ? 0.0f : dtSec > 1.0f ? 1.0f : dtSec;
    float keep = expf(-dt / GAUGE_LEAK_S);
    na = 1.0f + (na - 1.0f) * keep;
    nb *= keep;
    if (!isfinite(na) || !isfinite(nb) || !(na > 1.0f / GAUGE_SCALE_MAX) || !(na < GAUGE_SCALE_MAX)) {
        na = 1.0f;
        nb = 0.0f;
    }
    g->a = na;
    g->b = nb;
    float ua = 1.0f + strength * (na - 1.0f);
    float ub = strength * nb;
    for (size_t i = 0; i < count; i++) {
        raw[i] = ua * raw[i] + ub;
    }
    memcpy(ref, raw, count * sizeof(float));
    return g->same;
}
