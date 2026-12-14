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

float dioramaZ(float curved, float relief) {
    return curved * relief;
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
                   float gamma, float relief, float out[3], float* edge) {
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
    out[2] = dioramaZ(d, relief);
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

void dioramaBoxLines(float relief, float out[72]) {
    // The eight corners, back plane first
    float c[8][3];
    for (int i = 0; i < 8; i++) {
        c[i][0] = (i & 1) ? 0.5f : -0.5f;
        c[i][1] = (i & 2) ? 0.5f : -0.5f;
        c[i][2] = (i & 4) ? relief : 0.0f;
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
    s->back = s->back >= 0 && s->back < DIORAMA_BACK_COUNT ? s->back : DIORAMA_BACK_DARK;
    s->box = s->box ? 1 : 0;
}
