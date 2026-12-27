// The diorama's arithmetic, the same sums as its shaders in xr_shaders.c
#include <math.h>

#include "xr_diorama.h"

int dioramaGridClamp(int longSide) {
    if (longSide <= 0) {
        return DIORAMA_GRID_DEFAULT;
    }
    return longSide < DIORAMA_GRID_MIN ? DIORAMA_GRID_MIN
            : longSide > DIORAMA_GRID_MAX ? DIORAMA_GRID_MAX : longSide;
}

void dioramaGridFor(int longSide, int mapW, int mapH, int* cols, int* rows) {
    int n = dioramaGridClamp(longSide);
    float aspect = mapW > 0 && mapH > 0 ? (float)mapW / (float)mapH : 16.0f / 9.0f;
    int c, r;
    if (aspect >= 1.0f) {
        c = n;
        r = (int)lroundf((float)n / aspect);
    }
    else {
        r = n;
        c = (int)lroundf((float)n * aspect);
    }
    *cols = c < 2 ? 2 : c;
    *rows = r < 2 ? 2 : r;
}

size_t dioramaVertexCount(int cols, int rows) {
    return cols < 2 || rows < 2 ? 0 : (size_t)cols * (size_t)rows;
}

size_t dioramaIndexCount(int cols, int rows) {
    return cols < 2 || rows < 2 ? 0 : (size_t)(cols - 1) * (size_t)(rows - 1) * 6;
}

void dioramaFillGrid(int cols, int rows, float* uv, uint32_t* indices) {
    if (cols < 2 || rows < 2) {
        return;
    }
    if (uv != NULL) {
        for (int r = 0; r < rows; r++) {
            for (int c = 0; c < cols; c++) {
                size_t i = (size_t)r * cols + c;
                uv[i * 2] = (float)c / (float)(cols - 1);
                uv[i * 2 + 1] = (float)r / (float)(rows - 1);
            }
        }
    }
    if (indices != NULL) {
        size_t k = 0;
        for (int r = 0; r + 1 < rows; r++) {
            for (int c = 0; c + 1 < cols; c++) {
                uint32_t a = (uint32_t)(r * cols + c);
                uint32_t b = a + 1;
                uint32_t d = a + (uint32_t)cols;
                uint32_t e = d + 1;
                // Counter clockwise seen from the front, +z toward the viewer
                indices[k++] = a;
                indices[k++] = b;
                indices[k++] = e;
                indices[k++] = a;
                indices[k++] = e;
                indices[k++] = d;
            }
        }
    }
}

float dioramaGamma(float curve) {
    float c = !(curve >= DIORAMA_CURVE_MIN) ? DIORAMA_CURVE_MIN
            : curve > DIORAMA_CURVE_MAX ? DIORAMA_CURVE_MAX : curve;
    return exp2f(1.5f * c);
}

float dioramaCurved(float depth, float gamma) {
    float d = depth < 0.0f ? 0.0f : depth > 1.0f ? 1.0f : depth;
    return powf(d, gamma);
}

float dioramaZ(float curved, float relief, float plane) {
    return (curved - plane) * relief;
}

float dioramaBackZ(float relief, float plane) {
    return -plane * relief;
}

float dioramaEdge(float center, float left, float right, float down, float up) {
    float a = fabsf(left - center);
    float b = fabsf(right - center);
    float c = fabsf(down - center);
    float d = fabsf(up - center);
    float ab = a > b ? a : b;
    float cd = c > d ? c : d;
    return ab > cd ? ab : cd;
}

int dioramaCutAway(float edge, float cut) {
    return cut > 0.0f && edge > cut;
}

float dioramaSampleDepth(const float* map, int w, int h, float u, float v) {
    if (map == NULL || w <= 0 || h <= 0) {
        return 0.0f;
    }
    // Texel centres at (i + 0.5) / w, held to the edge texels outside them
    float x = u * (float)w - 0.5f;
    float y = v * (float)h - 0.5f;
    x = x < 0.0f ? 0.0f : x > (float)(w - 1) ? (float)(w - 1) : x;
    y = y < 0.0f ? 0.0f : y > (float)(h - 1) ? (float)(h - 1) : y;
    int x0 = (int)x;
    int y0 = (int)y;
    int x1 = x0 + 1 < w ? x0 + 1 : x0;
    int y1 = y0 + 1 < h ? y0 + 1 : y0;
    float fx = x - (float)x0;
    float fy = y - (float)y0;
    float top = map[(size_t)y0 * w + x0] * (1.0f - fx) + map[(size_t)y0 * w + x1] * fx;
    float bot = map[(size_t)y1 * w + x0] * (1.0f - fx) + map[(size_t)y1 * w + x1] * fx;
    return top * (1.0f - fy) + bot * fy;
}

void dioramaVertex(const float* map, int w, int h, int cols, int rows, int col, int row,
                   float gamma, float relief, float plane, float out[3], float* edge) {
    float u = (float)col / (float)(cols - 1);
    float v = (float)row / (float)(rows - 1);
    float du = 1.0f / (float)(cols - 1);
    float dv = 1.0f / (float)(rows - 1);
    float d = dioramaCurved(dioramaSampleDepth(map, w, h, u, v), gamma);
    if (edge != NULL) {
        *edge = dioramaEdge(d,
                            dioramaCurved(dioramaSampleDepth(map, w, h, u - du, v), gamma),
                            dioramaCurved(dioramaSampleDepth(map, w, h, u + du, v), gamma),
                            dioramaCurved(dioramaSampleDepth(map, w, h, u, v - dv), gamma),
                            dioramaCurved(dioramaSampleDepth(map, w, h, u, v + dv), gamma));
    }
    out[0] = u - 0.5f;
    out[1] = v - 0.5f;
    out[2] = dioramaZ(d, relief, plane);
}

void dioramaModelMatrix(XrPosef pose, float width, float height, float* m) {
    float x = pose.orientation.x, y = pose.orientation.y;
    float z = pose.orientation.z, w = pose.orientation.w;
    float r00 = 1.0f - 2.0f * (y * y + z * z);
    float r01 = 2.0f * (x * y - w * z);
    float r02 = 2.0f * (x * z + w * y);
    float r10 = 2.0f * (x * y + w * z);
    float r11 = 1.0f - 2.0f * (x * x + z * z);
    float r12 = 2.0f * (y * z - w * x);
    float r20 = 2.0f * (x * z - w * y);
    float r21 = 2.0f * (y * z + w * x);
    float r22 = 1.0f - 2.0f * (x * x + y * y);
    m[0] = r00 * width;  m[1] = r10 * width;  m[2] = r20 * width;  m[3] = 0.0f;
    m[4] = r01 * height; m[5] = r11 * height; m[6] = r21 * height; m[7] = 0.0f;
    m[8] = r02 * width;  m[9] = r12 * width;  m[10] = r22 * width; m[11] = 0.0f;
    m[12] = pose.position.x;
    m[13] = pose.position.y;
    m[14] = pose.position.z;
    m[15] = 1.0f;
}

// q * v * q^-1 for a unit quaternion
static XrVector3f rotate(XrQuaternionf q, XrVector3f v) {
    float tx = 2.0f * (q.y * v.z - q.z * v.y);
    float ty = 2.0f * (q.z * v.x - q.x * v.z);
    float tz = 2.0f * (q.x * v.y - q.y * v.x);
    XrVector3f r = {
        v.x + q.w * tx + (q.y * tz - q.z * ty),
        v.y + q.w * ty + (q.z * tx - q.x * tz),
        v.z + q.w * tz + (q.x * ty - q.y * tx)
    };
    return r;
}

XrPosef dioramaPoseIn(XrPosef frame, XrPosef local) {
    XrPosef out;
    XrQuaternionf a = frame.orientation, b = local.orientation;
    out.orientation.x = a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y;
    out.orientation.y = a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x;
    out.orientation.z = a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w;
    out.orientation.w = a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z;
    XrVector3f p = rotate(a, local.position);
    out.position.x = frame.position.x + p.x;
    out.position.y = frame.position.y + p.y;
    out.position.z = frame.position.z + p.z;
    return out;
}

void dioramaBoxLines(float relief, float plane, float out[72]) {
    // The eight corners, far plane first
    float c[8][3];
    for (int i = 0; i < 8; i++) {
        c[i][0] = (i & 1) ? 0.5f : -0.5f;
        c[i][1] = (i & 2) ? 0.5f : -0.5f;
        c[i][2] = (i & 4) ? dioramaZ(1.0f, relief, plane) : dioramaBackZ(relief, plane);
    }
    static const int EDGES[12][2] = {
        { 0, 1 }, { 2, 3 }, { 0, 2 }, { 1, 3 },
        { 4, 5 }, { 6, 7 }, { 4, 6 }, { 5, 7 },
        { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 }
    };
    for (int e = 0; e < 12; e++) {
        for (int k = 0; k < 2; k++) {
            for (int a = 0; a < 3; a++) {
                out[e * 6 + k * 3 + a] = c[EDGES[e][k]][a];
            }
        }
    }
}

// ---- Round 10: the perspective ----

static float clamp01(float v) {
    return !(v >= 0.0f) ? 0.0f : v > 1.0f ? 1.0f : v;
}

void dioramaPerspNone(DioramaPersp* p) {
    p->mob[0] = 1.0f;
    p->mob[1] = 0.0f;
    p->mob[2] = 1.0f;
    p->mob[3] = 0.0f;
    p->capR = 0.0f;
    p->farR = 1.0f;
    p->frontR = 1.0f;
    p->refR = 1.0f;
    p->tanW = 2.0f * tanf(0.5f * (float)TUNE_FOV_DEF * 3.14159265f / 180.0f);
    p->strength = 0.0f;
    p->gap = 0.0f;
    p->metric = 0;
}

void dioramaPerspDistances(int rangeMode, int scaleKind, float lo, float hi, float shift,
                           float capNearM, float capFarM, float ratio, DioramaPersp* p) {
    dioramaPerspNone(p);
    ratio = !(ratio >= 1.05f) ? 1.05f : ratio > 1000.0f ? 1000.0f : ratio;
    p->capR = ratio;
    float s;
    if (rangeMode == RANGE_MODE_LEARNED && scaleKind != RANGE_SCALE_DISPARITY) {
        // The map is linear in the capped metres, far at 0 and near at 1
        p->metric = 1;
        if (capNearM > 1e-4f && capFarM > capNearM && isfinite(capFarM)) {
            p->mob[0] = capFarM / capNearM;
            p->mob[1] = -(capFarM - capNearM) / capNearM;
        }
        return;
    }
    if (rangeMode == RANGE_MODE_LEARNED) {
        // A shift free disparity over its top: (c + s) / (1 + s)
        s = shift;
        p->metric = 1;
    }
    else if (rangeMode == RANGE_MODE_MAX) {
        // iw3's reading: the raw map a shift free disparity, its bottom
        // where it is
        s = lo > 0.0f && hi > lo ? lo / (hi - lo) : 0.0f;
    }
    else {
        // Normalized and Fixed: no distance at all, so the far end is the
        // ratio given, exactly
        s = 1.0f / (ratio - 1.0f);
        p->capR = 0.0f;
    }
    s = !(s >= 1e-4f) ? 1e-4f : s > 1e6f ? 1e6f : s;
    p->mob[0] = 1.0f + s;
    p->mob[1] = 0.0f;
    p->mob[2] = s;
    p->mob[3] = 1.0f;
}

float dioramaPerspR(const DioramaPersp* p, float curved) {
    float c = clamp01(curved);
    float den = p->mob[2] + p->mob[3] * c;
    float z = den > 1e-6f ? (p->mob[0] + p->mob[1] * c) / den : 1e6f;
    z = !(z >= 1e-3f) ? 1e-3f : z > 1e6f ? 1e6f : z;
    if (p->capR > 1.0f) {
        // rangeSoftCap with a knee of a half, on the distance past the nearest
        float cap = p->capR - 1.0f;
        float a = cap * 0.5f;
        float t = z - 1.0f;
        if (t > a) {
            float room = cap - a;
            t = a + room * (1.0f - expf(-(t - a) / room));
        }
        z = 1.0f + t;
    }
    return z;
}

void dioramaPerspFinish(DioramaPersp* p, int projection, float strength, float fovDeg,
                        float size, int anchor, float plane) {
    p->strength = projection == DIORAMA_PROJ_PERSPECTIVE ? clamp01(strength) : 0.0f;
    float fov = !(fovDeg >= 1.0f) ? (float)TUNE_FOV_DEF : fovDeg > 170.0f ? 170.0f : fovDeg;
    p->tanW = 2.0f * tanf(0.5f * fov * 3.14159265f / 180.0f);
    float far = dioramaPerspR(p, 0.0f);
    p->farR = far > 1.0f ? far : 1.0f;
    int a = p->metric ? anchor : DIORAMA_ANCHOR_BACK;
    p->frontR = a == DIORAMA_ANCHOR_CAMERA ? 0.0f : a == DIORAMA_ANCHOR_MIDDLE ? 0.5f : 1.0f;
    // Auto (below 0): the plane on the screen fills the placed picture, so
    // the screen is the camera's own frame there and the camera sits
    // 1 / (2 tan(fov / 2)) widths in front of it, where a viewer the screen
    // fills that field of view for sees the picture as it was taken
    float ref = !(size >= 0.0f) ? p->farR - clamp01(plane) * (p->farR - p->frontR)
            : p->farR - clamp01(size) * (p->farR - 1.0f);
    p->refR = ref < 1.0f ? 1.0f : ref > p->farR ? p->farR : ref;
    if (p->frontR >= 1.0f) {
        p->gap = 0.0f;
    }
    else {
        float g = p->farR > 1.0001f ? (1.0f - p->frontR) / (p->farR - 1.0f) : DIORAMA_GAP_MAX;
        p->gap = g > DIORAMA_GAP_MAX ? DIORAMA_GAP_MAX : g;
    }
}

// The perspective's widths per unit of zr, and zr on the screen plane
static float perspK(const DioramaPersp* p) {
    return 1.0f / (p->tanW * p->refR);
}

static float perspPlaneR(const DioramaPersp* p, float plane) {
    return p->farR - plane * (p->farR - p->frontR);
}

void dioramaPerspPoint(const DioramaPersp* p, float u, float v, float curved, float relief,
                       float plane, float out[3]) {
    float g1 = 1.0f + p->gap;
    out[0] = u - 0.5f;
    out[1] = v - 0.5f;
    out[2] = (curved - plane * g1) * relief;
    if (!(p->strength > 0.0f)) {
        return;
    }
    float zr = dioramaPerspR(p, curved);
    float lateral = zr / p->refR;
    float s = p->strength;
    out[0] += s * ((u - 0.5f) * lateral - out[0]);
    out[1] += s * ((v - 0.5f) * lateral - out[1]);
    out[2] += s * ((perspPlaneR(p, plane) - zr) * perspK(p) - out[2]);
}

int dioramaRealScreen(const DioramaPersp* p, float relief, float plane, float width,
                      float eyeDist, float ipd, RealScreen* out) {
    float mid[3], near[3], far[3];
    dioramaPerspPoint(p, 1.0f, 0.5f, 0.5f, relief, plane, mid);
    dioramaPerspPoint(p, 1.0f, 0.5f, 1.0f, relief, plane, near);
    dioramaPerspPoint(p, 1.0f, 0.5f, 0.0f, relief, plane, far);
    float dist = eyeDist - mid[2] * width;
    float wide = 2.0f * mid[0] * width;
    if (!(dist > 0.05f) || !(wide > 0.01f)) {
        return 0;
    }
    if (dist < REAL_SCREEN_MIN_M) {
        wide *= REAL_SCREEN_MIN_M / dist;
        dist = REAL_SCREEN_MIN_M;
    }
    // A depth at the eyes would ask for an endless shift
    float zn = eyeDist - near[2] * width;
    zn = zn > 0.1f ? zn : 0.1f;
    float zf = eyeDist - far[2] * width;
    zf = zf > zn ? zf : zn;
    float atNear = dist / zn;
    float atFar = dist / zf;
    float sep = 0.5f * ipd * (atNear - atFar) / wide;
    out->dist = dist;
    out->width = wide;
    out->sep = sep > REAL_SCREEN_SEP_MAX ? REAL_SCREEN_SEP_MAX : sep;
    out->conv = atNear - atFar > 1e-4f ? (1.0f - atFar) / (atNear - atFar) : 0.5f;
    out->conv = out->conv < 0.0f ? 0.0f : out->conv > 1.0f ? 1.0f : out->conv;
    return 1;
}

float dioramaPerspBackZ(const DioramaPersp* p, float relief, float plane) {
    float r = -plane * (1.0f + p->gap) * relief;
    float q = (perspPlaneR(p, plane) - p->farR) * perspK(p);
    return r + p->strength * (q - r);
}

float dioramaPerspFrontZ(const DioramaPersp* p, float relief, float plane) {
    float r = (1.0f - plane * (1.0f + p->gap)) * relief;
    float q = (perspPlaneR(p, plane) - 1.0f) * perspK(p);
    return r + p->strength * (q - r);
}

float dioramaPerspBackScale(const DioramaPersp* p) {
    return 1.0f + p->strength * (p->farR / p->refR - 1.0f);
}

float dioramaPerspFrontScale(const DioramaPersp* p) {
    return 1.0f + p->strength * (1.0f / p->refR - 1.0f);
}

float dioramaPerspEdge(const DioramaPersp* p, float center, float left, float right, float down,
                       float up) {
    float er = dioramaEdge(center, left, right, down, up);
    if (!(p->strength > 0.0f)) {
        return er;
    }
    float c = logf(dioramaPerspR(p, center));
    float ep = dioramaEdge(c, logf(dioramaPerspR(p, left)), logf(dioramaPerspR(p, right)),
                           logf(dioramaPerspR(p, down)), logf(dioramaPerspR(p, up)));
    return er + p->strength * (ep / DIORAMA_PERSP_CUT_SCALE - er);
}

void dioramaVertexPersp(const float* map, int w, int h, int cols, int rows, int col, int row,
                        float gamma, float relief, float plane, const DioramaPersp* p,
                        float out[3], float* edge) {
    float u = (float)col / (float)(cols - 1);
    float v = (float)row / (float)(rows - 1);
    float du = 1.0f / (float)(cols - 1);
    float dv = 1.0f / (float)(rows - 1);
    float d = dioramaCurved(dioramaSampleDepth(map, w, h, u, v), gamma);
    if (edge != NULL) {
        *edge = dioramaPerspEdge(p, d,
                                 dioramaCurved(dioramaSampleDepth(map, w, h, u - du, v), gamma),
                                 dioramaCurved(dioramaSampleDepth(map, w, h, u + du, v), gamma),
                                 dioramaCurved(dioramaSampleDepth(map, w, h, u, v - dv), gamma),
                                 dioramaCurved(dioramaSampleDepth(map, w, h, u, v + dv), gamma));
    }
    dioramaPerspPoint(p, u, v, d, relief, plane, out);
}

float dioramaSampleCell(const float* map, int w, int h, float u, float v, float du, float dv,
                        float spread) {
    if (!(spread > 0.0f)) {
        return dioramaSampleDepth(map, w, h, u, v);
    }
    float acc = 0.0f;
    for (int j = 0; j < DIORAMA_FILTER_TAPS; j++) {
        for (int i = 0; i < DIORAMA_FILTER_TAPS; i++) {
            // Tap centres at -1/3, 0, 1/3 of the spread, so three of them
            // share a cell's width evenly
            float ou = ((float)i - 1.0f) / 3.0f * spread * du;
            float ov = ((float)j - 1.0f) / 3.0f * spread * dv;
            acc += dioramaSampleDepth(map, w, h, clamp01(u + ou), clamp01(v + ov));
        }
    }
    return acc / (float)(DIORAMA_FILTER_TAPS * DIORAMA_FILTER_TAPS);
}

void dioramaVertexPerspF(const float* map, int w, int h, int cols, int rows, int col, int row,
                         float gamma, float relief, float plane, float filter,
                         const DioramaPersp* p, float out[3], float* edge) {
    dioramaVertexPersp(map, w, h, cols, rows, col, row, gamma, relief, plane, p, out, edge);
    if (!(filter > 0.0f)) {
        return;
    }
    float u = (float)col / (float)(cols - 1);
    float v = (float)row / (float)(rows - 1);
    float d = dioramaCurved(dioramaSampleCell(map, w, h, u, v, 1.0f / (float)(cols - 1),
                                              1.0f / (float)(rows - 1), filter), gamma);
    dioramaPerspPoint(p, u, v, d, relief, plane, out);
}

float dioramaPerspAnchorZ(const DioramaPersp* p, float relief, float plane) {
    float g1 = 1.0f + p->gap;
    float r = g1 * (1.0f - plane) * relief;
    float q = (perspPlaneR(p, plane) - p->frontR) * perspK(p);
    return r + p->strength * (q - r);
}

float dioramaTrueWidth(const DioramaPersp* p, float nearM) {
    if (!p->metric || !(nearM > 0.0f) || !isfinite(nearM)) {
        return 0.0f;
    }
    return nearM * p->tanW * p->refR;
}

float dioramaPlaceWidth(float placedW, float trueW, float strength) {
    strength = clamp01(strength);
    if (!(trueW > 1e-4f) || !(placedW > 1e-4f) || !(strength > 0.0f)) {
        return placedW;
    }
    return expf(logf(placedW) + strength * (logf(trueW) - logf(placedW)));
}

float dioramaPlaceOffset(float viewerAlong, float distM, float anchorZ, float width) {
    return (viewerAlong - distM) - anchorZ * width;
}

// One critically damped follow of x toward target, omega its pace
static void follow(float* x, float* v, float target, float dt, float omega) {
    // Small steps, so a long frame cannot make the explicit step ring
    int n = (int)ceilf(dt * 240.0f);
    n = n < 1 ? 1 : n > 240 ? 240 : n;
    float h = dt / (float)n;
    for (int i = 0; i < n; i++) {
        float a = omega * omega * (target - *x) - 2.0f * omega * *v;
        *v += a * h;
        *x += *v * h;
    }
}

void dioramaHoldStep(DioramaHold* h, float targetOff, float targetW, float dtSec, float tauS,
                     int reset) {
    float lw = logf(targetW > 1e-4f ? targetW : 1e-4f);
    if (!isfinite(targetOff)) {
        targetOff = h->valid ? h->off : 0.0f;
    }
    if (reset || !h->valid || !(tauS > 0.0f) || !isfinite(h->off) || !isfinite(h->logW)) {
        h->off = targetOff;
        h->logW = lw;
        h->offV = 0.0f;
        h->logWV = 0.0f;
        h->valid = 1;
        return;
    }
    float dt = dtSec < 0.0f ? 0.0f : dtSec > 0.25f ? 0.25f : dtSec;
    // A critically damped step answer has 1 - (1 + wt) e^-wt: 90 % at
    // wt = 3.89
    float omega = 3.89f / tauS;
    follow(&h->off, &h->offV, targetOff, dt, omega);
    follow(&h->logW, &h->logWV, lw, dt, omega);
}

float dioramaHoldWidth(const DioramaHold* h) {
    return expf(h->logW);
}

void dioramaFrustumLines(float zBack, float backScale, float zFront, float frontScale,
                         float out[72]) {
    float c[8][3];
    for (int i = 0; i < 8; i++) {
        float s = 0.5f * ((i & 4) ? frontScale : backScale);
        c[i][0] = (i & 1) ? s : -s;
        c[i][1] = (i & 2) ? s : -s;
        c[i][2] = (i & 4) ? zFront : zBack;
    }
    static const int EDGES[12][2] = {
        { 0, 1 }, { 2, 3 }, { 0, 2 }, { 1, 3 },
        { 4, 5 }, { 6, 7 }, { 4, 6 }, { 5, 7 },
        { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 }
    };
    for (int e = 0; e < 12; e++) {
        for (int k = 0; k < 2; k++) {
            for (int a = 0; a < 3; a++) {
                out[e * 6 + k * 3 + a] = c[EDGES[e][k]][a];
            }
        }
    }
}

void dioramaSettingsClamp(DioramaSettings* s) {
    s->on = s->on ? 1 : 0;
    s->gridLong = dioramaGridClamp(s->gridLong);
    s->relief = !(s->relief >= DIORAMA_RELIEF_MIN) ? DIORAMA_RELIEF_DEFAULT
            : s->relief > DIORAMA_RELIEF_MAX ? DIORAMA_RELIEF_MAX : s->relief;
    s->cut = !(s->cut >= 0.0f) ? DIORAMA_CUT_DEFAULT
            : s->cut > DIORAMA_CUT_MAX ? DIORAMA_CUT_MAX : s->cut;
    s->curve = !(s->curve >= DIORAMA_CURVE_MIN) ? (isnan(s->curve) ? DIORAMA_CURVE_DEFAULT
                                                                   : DIORAMA_CURVE_MIN)
            : s->curve > DIORAMA_CURVE_MAX ? DIORAMA_CURVE_MAX : s->curve;
    s->back = s->back >= 0 && s->back < DIORAMA_BACK_COUNT ? s->back : DIORAMA_BACK_BLUR;
    s->box = !(s->box >= 0.0f) ? 0.0f : s->box > 1.0f ? 1.0f : s->box;
    s->boxWidth = s->boxWidth < TUNE_BOX_WIDTH_MIN ? TUNE_BOX_WIDTH_MIN
            : s->boxWidth > TUNE_BOX_WIDTH_MAX ? TUNE_BOX_WIDTH_MAX : s->boxWidth;
    s->plane = !(s->plane >= 0.0f) ? 0.0f : s->plane > 1.0f ? 1.0f : s->plane;
    s->sharpen = !(s->sharpen >= 0.0f) ? 0.0f : s->sharpen > 1.0f ? 1.0f : s->sharpen;
    s->density = !(s->density >= 0.0f) ? 1.0f : s->density > 2.0f ? 2.0f : s->density;
    s->projection = s->projection == DIORAMA_PROJ_PERSPECTIVE ? DIORAMA_PROJ_PERSPECTIVE
            : DIORAMA_PROJ_RELIEF;
    s->persp = clamp01(s->persp);
    s->size = !(s->size >= 0.0f) ? -1.0f : s->size > 1.0f ? 1.0f : s->size;
    s->fov = !(s->fov >= (float)TUNE_FOV_MIN) ? (float)TUNE_FOV_DEF
            : s->fov > (float)TUNE_FOV_MAX ? (float)TUNE_FOV_MAX : s->fov;
    s->ratio = !(s->ratio >= TUNE_DEPTH_RATIO_MIN / 10.0f) ? TUNE_DEPTH_RATIO_DEF / 10.0f
            : s->ratio > TUNE_DEPTH_RATIO_MAX / 10.0f ? TUNE_DEPTH_RATIO_MAX / 10.0f : s->ratio;
    s->anchor = s->anchor >= DIORAMA_ANCHOR_BACK && s->anchor <= DIORAMA_ANCHOR_MIDDLE
            ? s->anchor : DIORAMA_ANCHOR_BACK;
    s->filter = !(s->filter >= 0.0f) ? 0.0f : s->filter > 2.0f ? 2.0f : s->filter;
    s->distance = !(s->distance >= 0.0f) ? -1.0f
            : s->distance > TUNE_DISTANCE_MAX / 100.0f ? TUNE_DISTANCE_MAX / 100.0f : s->distance;
    s->trueScale = clamp01(s->trueScale);
    s->follow = !(s->follow >= 0.0f) ? 0.0f
            : s->follow > TUNE_DIST_FOLLOW_MAX / 1000.0f ? TUNE_DIST_FOLLOW_MAX / 1000.0f
            : s->follow;
    s->uiPlace = s->uiPlace >= UI_PLACE_PICTURE && s->uiPlace <= UI_PLACE_HAND ? s->uiPlace
            : UI_PLACE_PICTURE;
    s->pointerDist = !(s->pointerDist >= TUNE_POINTER_DIST_MIN / 100.0f)
            ? TUNE_POINTER_DIST_DEF / 100.0f
            : s->pointerDist > TUNE_POINTER_DIST_MAX / 100.0f ? TUNE_POINTER_DIST_MAX / 100.0f
            : s->pointerDist;
}

void dioramaSettingsFromTune(const int tune[TUNE_COUNT], DioramaSettings* s) {
    s->on = tune[TUNE_VIEW] == VIEW_DIORAMA;
    s->gridLong = tune[TUNE_GRID];
    s->relief = (float)tune[TUNE_RELIEF] / 100.0f;
    s->plane = (float)tune[TUNE_PLANE] / 100.0f;
    s->cut = (float)tune[TUNE_CUT] / 1000.0f;
    s->curve = (float)tune[TUNE_CURVE] / 100.0f;
    s->back = tune[TUNE_BACKDROP];
    s->box = (float)tune[TUNE_BOX] / 100.0f;
    s->boxWidth = tune[TUNE_BOX_WIDTH];
    s->sharpen = (float)tune[TUNE_SHARPEN] / 100.0f;
    s->density = (float)tune[TUNE_RES] / 100.0f;
    s->projection = tune[TUNE_PROJECTION];
    s->persp = (float)tune[TUNE_PERSP] / 100.0f;
    s->fov = (float)tune[TUNE_FOV];
    s->size = (float)tune[TUNE_PERSP_SIZE] / 100.0f;
    s->ratio = (float)tune[TUNE_DEPTH_RATIO] / 10.0f;
    s->anchor = tune[TUNE_ANCHOR];
    s->filter = (float)tune[TUNE_GRID_FILTER] / 100.0f;
    s->distance = tune[TUNE_DISTANCE] < 0 ? -1.0f : (float)tune[TUNE_DISTANCE] / 100.0f;
    s->trueScale = (float)tune[TUNE_TRUE_SCALE] / 100.0f;
    s->follow = (float)tune[TUNE_DIST_FOLLOW] / 1000.0f;
    s->uiPlace = tune[TUNE_UI_PLACE];
    s->pointerDist = (float)tune[TUNE_POINTER_DIST] / 100.0f;
    dioramaSettingsClamp(s);
}

// The inverse of a pose applied to a point: into the pose's own frame
static XrVector3f intoPose(XrPosef pose, XrVector3f p) {
    XrVector3f d = { p.x - pose.position.x, p.y - pose.position.y, p.z - pose.position.z };
    XrQuaternionf inv = { -pose.orientation.x, -pose.orientation.y, -pose.orientation.z,
                          pose.orientation.w };
    return rotate(inv, d);
}

DioramaBox dioramaBoxOf(float zBack, float backScale, float zFront, float frontScale) {
    DioramaBox b = { zBack, zFront, backScale, frontScale };
    return b;
}

XrVector3f dioramaBoxCorner(const float model[16], const DioramaBox* box, int i) {
    // Corners 0..3 on the far plane at its own size, 4..7 on the nearest
    // depth at its own: a frustum when the perspective widens the far end
    float scale = (i & 4) ? box->frontScale : box->backScale;
    float lx = ((i & 1) ? 0.5f : -0.5f) * scale;
    float ly = ((i & 2) ? 0.5f : -0.5f) * scale;
    float lz = (i & 4) ? box->zFront : box->zBack;
    return (XrVector3f){
        model[0] * lx + model[4] * ly + model[8] * lz + model[12],
        model[1] * lx + model[5] * ly + model[9] * lz + model[13],
        model[2] * lx + model[6] * ly + model[10] * lz + model[14]
    };
}

int dioramaTightFov(const float model[16], XrPosef eye, XrFovf view, float zBack,
                    float zFront, float margin, XrFovf* out) {
    DioramaBox box = dioramaBoxOf(zBack, 1.0f, zFront, 1.0f);
    return dioramaTightFovBox(model, eye, view, &box, margin, out);
}

int dioramaTightFovBox(const float model[16], XrPosef eye, XrFovf view, const DioramaBox* box,
                       float margin, XrFovf* out) {
    *out = view;
    float tl = tanf(view.angleLeft), tr = tanf(view.angleRight);
    float td = tanf(view.angleDown), tu = tanf(view.angleUp);
    float minX = INFINITY, maxX = -INFINITY, minY = INFINITY, maxY = -INFINITY;
    for (int i = 0; i < 8; i++) {
        XrVector3f e = intoPose(eye, dioramaBoxCorner(model, box, i));
        // Looking down -z; a corner at or behind the eye has no angle
        if (!(e.z < -1e-3f)) {
            return 0;
        }
        float x = e.x / -e.z, y = e.y / -e.z;
        minX = x < minX ? x : minX;
        maxX = x > maxX ? x : maxX;
        minY = y < minY ? y : minY;
        maxY = y > maxY ? y : maxY;
    }
    float mx = (maxX - minX) * margin, my = (maxY - minY) * margin;
    minX -= mx;
    maxX += mx;
    minY -= my;
    maxY += my;
    minX = minX < tl ? tl : minX;
    maxX = maxX > tr ? tr : maxX;
    minY = minY < td ? td : minY;
    maxY = maxY > tu ? tu : maxY;
    if (!(maxX - minX > 1e-4f) || !(maxY - minY > 1e-4f)) {
        return 0;
    }
    out->angleLeft = atanf(minX);
    out->angleRight = atanf(maxX);
    out->angleDown = atanf(minY);
    out->angleUp = atanf(maxY);
    return 1;
}

int dioramaShowAgain(int64_t sinceNs, int64_t periodNs) {
    if (sinceNs <= 0 || periodNs <= 0) {
        return 0;
    }
    // Whole refreshes, as the predicted display times step
    return (sinceNs + periodNs / 2) / periodNs == 1;
}

// The box's nearest and farthest corner down eye's -z, 0 when one is at or
// behind the eye
static int boxNearFar(const float model[16], XrPosef eye, const DioramaBox* box,
                      float* nearest, float* farthest) {
    *nearest = INFINITY;
    *farthest = 0.0f;
    for (int i = 0; i < 8; i++) {
        float d = -intoPose(eye, dioramaBoxCorner(model, box, i)).z;
        if (!(d > 1e-3f)) {
            return 0;
        }
        *nearest = d < *nearest ? d : *nearest;
        *farthest = d > *farthest ? d : *farthest;
    }
    return 1;
}

float dioramaBoxPlane(const float model[16], XrPosef eye, float zBack, float zFront) {
    DioramaBox box = dioramaBoxOf(zBack, 1.0f, zFront, 1.0f);
    return dioramaBoxPlaneBox(model, eye, &box);
}

float dioramaBoxPlaneBox(const float model[16], XrPosef eye, const DioramaBox* box) {
    float nearest, farthest;
    if (!boxNearFar(model, eye, box, &nearest, &farthest)) {
        return 0.0f;
    }
    return 2.0f * nearest * farthest / (nearest + farthest);
}

float dioramaBoxNearest(const float model[16], XrPosef eye, const DioramaBox* box) {
    float nearest, farthest;
    if (!boxNearFar(model, eye, box, &nearest, &farthest)) {
        return 0.0f;
    }
    return nearest;
}

float dioramaBoxSpread(const float model[16], XrPosef eye, float zBack, float zFront) {
    DioramaBox box = dioramaBoxOf(zBack, 1.0f, zFront, 1.0f);
    return dioramaBoxSpreadBox(model, eye, &box);
}

float dioramaBoxSpreadBox(const float model[16], XrPosef eye, const DioramaBox* box) {
    float nearest, farthest;
    if (!boxNearFar(model, eye, box, &nearest, &farthest)) {
        return 0.0f;
    }
    return 0.5f * (1.0f / nearest - 1.0f / farthest);
}

float dioramaFaceTanW(const float model[16], XrPosef eye, const DioramaBox* box, int front) {
    float minX = INFINITY, maxX = -INFINITY;
    for (int k = 0; k < 4; k++) {
        XrVector3f e = intoPose(eye, dioramaBoxCorner(model, box, k | (front ? 4 : 0)));
        if (!(e.z < -1e-3f)) {
            return 0.0f;
        }
        float x = e.x / -e.z;
        minX = x < minX ? x : minX;
        maxX = x > maxX ? x : maxX;
    }
    return maxX - minX;
}

float dioramaPictureTanW(const float model[16], XrPosef eye, const DioramaBox* box) {
    // The stream's whole width lies across the nearest face (the
    // perspective widens only the far one, with its distance): one stream
    // pixel to a drawn pixel there, the far face as the fallback when the
    // near one reaches behind the eye
    float front = dioramaFaceTanW(model, eye, box, 1);
    return front > 1e-4f ? front : dioramaFaceTanW(model, eye, box, 0);
}

int dioramaQuadClear(XrPosef quadPose, XrVector3f eye, float plane) {
    // How far the eye stands in front of the quad, along the quad's own
    // facing (its +z points back at the eye it was drawn for)
    XrVector3f n = rotate(quadPose.orientation, (XrVector3f){ 0.0f, 0.0f, 1.0f });
    float along = (eye.x - quadPose.position.x) * n.x + (eye.y - quadPose.position.y) * n.y
            + (eye.z - quadPose.position.z) * n.z;
    return plane >= DIORAMA_QUAD_MIN_M && along >= DIORAMA_QUAD_MIN_M
            && along >= DIORAMA_QUAD_CLEAR * plane;
}

int dioramaHeldSizeHolds(int heldW, int heldH, int w, int h) {
    if (heldW <= 0 || heldH <= 0) {
        return 0;
    }
    float dw = fabsf((float)(w - heldW)) / (float)heldW;
    float dh = fabsf((float)(h - heldH)) / (float)heldH;
    return dw <= DIORAMA_SIZE_SLACK && dh <= DIORAMA_SIZE_SLACK;
}

int dioramaPlaneHolds(float held, float now) {
    if (!(held > 0.0f) || !(now > 0.0f)) {
        return 0;
    }
    return fabsf(now - held) <= DIORAMA_PLANE_SLACK * now;
}

float dioramaAgainError(XrVector3f eyeNow, XrVector3f eyeDrawn, float spread,
                        float pixelsPerTan) {
    float dx = eyeNow.x - eyeDrawn.x, dy = eyeNow.y - eyeDrawn.y, dz = eyeNow.z - eyeDrawn.z;
    return sqrtf(dx * dx + dy * dy + dz * dz) * spread * pixelsPerTan;
}

void dioramaQuadFor(XrPosef eye, XrFovf fov, float plane, XrPosef* pose, float* width,
                    float* height) {
    float tl = tanf(fov.angleLeft), tr = tanf(fov.angleRight);
    float td = tanf(fov.angleDown), tu = tanf(fov.angleUp);
    XrVector3f centre = rotate(eye.orientation, (XrVector3f){ 0.5f * (tl + tr) * plane,
                                                             0.5f * (td + tu) * plane, -plane });
    pose->orientation = eye.orientation;
    pose->position = (XrVector3f){ eye.position.x + centre.x, eye.position.y + centre.y,
                                   eye.position.z + centre.z };
    *width = (tr - tl) * plane;
    *height = (tu - td) * plane;
}

static XrVector3f unit(XrVector3f v) {
    float n = sqrtf(v.x * v.x + v.y * v.y + v.z * v.z);
    if (!(n > 1e-9f)) {
        return (XrVector3f){ 0.0f, 0.0f, 0.0f };
    }
    return (XrVector3f){ v.x / n, v.y / n, v.z / n };
}

static XrVector3f crossOf(XrVector3f a, XrVector3f b) {
    return (XrVector3f){ a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}

XrQuaternionf dioramaFacing(XrVector3f eye, XrVector3f centre, XrVector3f up, XrVector3f right) {
    // The frame's own z points back at the eye
    XrVector3f z = unit((XrVector3f){ eye.x - centre.x, eye.y - centre.y, eye.z - centre.z });
    if (z.x == 0.0f && z.y == 0.0f && z.z == 0.0f) {
        z = (XrVector3f){ 0.0f, 0.0f, 1.0f };
    }
    XrVector3f x = crossOf(up, z);
    if (x.x * x.x + x.y * x.y + x.z * x.z < 1e-6f) {
        // Looking along the picture's up: its right is square to that
        x = crossOf(crossOf(z, right), z);
    }
    x = unit(x);
    XrVector3f y = crossOf(z, x);
    // The rotation with these columns, as a quaternion
    float m00 = x.x, m01 = y.x, m02 = z.x;
    float m10 = x.y, m11 = y.y, m12 = z.y;
    float m20 = x.z, m21 = y.z, m22 = z.z;
    float trace = m00 + m11 + m22;
    XrQuaternionf q;
    if (trace > 0.0f) {
        float s = sqrtf(trace + 1.0f) * 2.0f;
        q.w = 0.25f * s;
        q.x = (m21 - m12) / s;
        q.y = (m02 - m20) / s;
        q.z = (m10 - m01) / s;
    }
    else if (m00 > m11 && m00 > m22) {
        float s = sqrtf(1.0f + m00 - m11 - m22) * 2.0f;
        q.w = (m21 - m12) / s;
        q.x = 0.25f * s;
        q.y = (m01 + m10) / s;
        q.z = (m02 + m20) / s;
    }
    else if (m11 > m22) {
        float s = sqrtf(1.0f + m11 - m00 - m22) * 2.0f;
        q.w = (m02 - m20) / s;
        q.x = (m01 + m10) / s;
        q.y = 0.25f * s;
        q.z = (m12 + m21) / s;
    }
    else {
        float s = sqrtf(1.0f + m22 - m00 - m11) * 2.0f;
        q.w = (m10 - m01) / s;
        q.x = (m02 + m20) / s;
        q.y = (m12 + m21) / s;
        q.z = 0.25f * s;
    }
    return q;
}

int dioramaFacingHolds(XrQuaternionf held, XrVector3f eye, XrVector3f centre, float slack) {
    XrVector3f to = unit((XrVector3f){ centre.x - eye.x, centre.y - eye.y, centre.z - eye.z });
    XrVector3f ahead = rotate(held, (XrVector3f){ 0.0f, 0.0f, -1.0f });
    float c = to.x * ahead.x + to.y * ahead.y + to.z * ahead.z;
    return c >= cosf(slack);
}

int dioramaFovHolds(XrFovf held, XrFovf inner, XrFovf outer) {
    return held.angleLeft <= inner.angleLeft && held.angleLeft >= outer.angleLeft
            && held.angleRight >= inner.angleRight && held.angleRight <= outer.angleRight
            && held.angleDown <= inner.angleDown && held.angleDown >= outer.angleDown
            && held.angleUp >= inner.angleUp && held.angleUp <= outer.angleUp;
}

void dioramaRenderSize(XrFovf fov, XrFovf view, int displayW, float objTanW, int streamW,
                       float density, float maxSuper, int maxW, int maxH, int* outW, int* outH) {
    float fw = tanf(fov.angleRight) - tanf(fov.angleLeft);
    float fh = tanf(fov.angleUp) - tanf(fov.angleDown);
    float vw = tanf(view.angleRight) - tanf(view.angleLeft);
    float display = vw > 0.0f ? (float)displayW / vw : 0.0f;
    float wanted = objTanW > 1e-4f ? (float)streamW * density / objTanW : display;
    if (display > 0.0f && wanted > display * maxSuper) {
        wanted = display * maxSuper;
    }
    float w = wanted * fw, h = wanted * fh;
    float shrink = 1.0f;
    if (w > (float)maxW) shrink = (float)maxW / w;
    if (h * shrink > (float)maxH) shrink = (float)maxH / h;
    w *= shrink;
    h *= shrink;
    int iw = (int)ceilf(w), ih = (int)ceilf(h);
    *outW = iw < 16 ? 16 : iw > maxW ? maxW : iw;
    *outH = ih < 16 ? 16 : ih > maxH ? maxH : ih;
}
