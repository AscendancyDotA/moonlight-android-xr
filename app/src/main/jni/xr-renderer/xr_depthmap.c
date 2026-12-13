#include <math.h>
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
