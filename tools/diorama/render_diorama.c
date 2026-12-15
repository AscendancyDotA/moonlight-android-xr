// Draws the diorama on the desktop with no GL: the same grid, depth curve,
// relief and cut as the app (xr_diorama.c, which the shaders mirror), put
// through a small software rasteriser from a few viewpoints, so a picture and
// its depth map can be looked at as the object the headset shows.
//
//     render_diorama <picture.rgb> <w> <h> <depth.f32> <dw> <dh> <out-prefix>
//                    [grid relief cut curve back box plane flatten boxwidth sharpen]
//     render_diorama ... <out-prefix> blur [same values]
//
// picture.rgb is w*h*3 bytes, top row first; depth.f32 is the model's raw
// inverse depth, dw*dh floats, top row first, normalised here with the app's
// robust range (a depth.f32 of all zeros is a flat map). box is the box's
// opacity 0..1, plane the depth on the screen plane 0..1, flatten 0..1.
// Writes <out-prefix>_<view>.ppm for the left, front and right views and
// prints what each took and how many triangles were cut.
//
// blur: one eye's view of the picture as the headset's display shows it
// (2064 px over a 90 degree view), three ways, each written as a ppm of the
// display's pixels: the flat screen's own quad layer (the picture sampled
// once at the display's pixels), round 6's diorama (the whole view drawn at
// the 1680 px room eye size, then resampled to the display) and round 7's
// (a view tight round the object drawn at the stream's density, capped at
// twice the display's, then resampled), with round 7's sharpening.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "xr_depthmap.h"
#include "xr_depthrange.h"
#include "xr_diorama.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static int OUT_W = 960;
static int OUT_H = 600;
// The sharpening the relief's fragment shader does, 0..1
static float sharpen = 0.0f;

typedef struct {
    float x, y, z, w;   // clip
    float u, v;         // picture uv
    float edge;
} ClipVert;

static float* zbuf;
static unsigned char* rgb;

static void mat4Mul(float* o, const float* a, const float* b) {
    float t[16];
    for (int c = 0; c < 4; c++) {
        for (int r = 0; r < 4; r++) {
            float s = 0.0f;
            for (int k = 0; k < 4; k++) {
                s += a[k * 4 + r] * b[c * 4 + k];
            }
            t[c * 4 + r] = s;
        }
    }
    memcpy(o, t, sizeof(t));
}

static void lookAt(float* m, const float eye[3], const float at[3]) {
    float f[3] = { at[0] - eye[0], at[1] - eye[1], at[2] - eye[2] };
    float fl = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    for (int i = 0; i < 3; i++) f[i] /= fl;
    float up[3] = { 0, 1, 0 };
    float s[3] = { f[1] * up[2] - f[2] * up[1], f[2] * up[0] - f[0] * up[2],
                   f[0] * up[1] - f[1] * up[0] };
    float sl = sqrtf(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
    for (int i = 0; i < 3; i++) s[i] /= sl;
    float u[3] = { s[1] * f[2] - s[2] * f[1], s[2] * f[0] - s[0] * f[2],
                   s[0] * f[1] - s[1] * f[0] };
    float r[16] = { s[0], u[0], -f[0], 0, s[1], u[1], -f[1], 0, s[2], u[2], -f[2], 0,
                    0, 0, 0, 1 };
    r[12] = -(s[0] * eye[0] + s[1] * eye[1] + s[2] * eye[2]);
    r[13] = -(u[0] * eye[0] + u[1] * eye[1] + u[2] * eye[2]);
    r[14] = f[0] * eye[0] + f[1] * eye[1] + f[2] * eye[2];
    memcpy(m, r, sizeof(r));
}

static void perspective(float* m, float fovY, float aspect, float n, float f) {
    float t = 1.0f / tanf(fovY * 0.5f);
    memset(m, 0, 16 * sizeof(float));
    m[0] = t / aspect;
    m[5] = t;
    m[10] = (f + n) / (n - f);
    m[11] = -1.0f;
    m[14] = 2.0f * f * n / (n - f);
}

static void xform(const float* m, const float p[3], float o[4]) {
    for (int i = 0; i < 4; i++) {
        o[i] = m[i] * p[0] + m[4 + i] * p[1] + m[8 + i] * p[2] + m[12 + i];
    }
}

// The picture as the external texture is read: bilinear, clamped, v up
static void samplePicture(const unsigned char* pic, int w, int h, float u, float v, float c[3]) {
    float x = u * w - 0.5f, y = (1.0f - v) * h - 0.5f;
    x = x < 0 ? 0 : x > w - 1 ? w - 1 : x;
    y = y < 0 ? 0 : y > h - 1 ? h - 1 : y;
    int x0 = (int)x, y0 = (int)y;
    int x1 = x0 + 1 < w ? x0 + 1 : x0, y1 = y0 + 1 < h ? y0 + 1 : y0;
    float fx = x - x0, fy = y - y0;
    for (int k = 0; k < 3; k++) {
        float a = pic[((size_t)y0 * w + x0) * 3 + k] * (1 - fx) + pic[((size_t)y0 * w + x1) * 3 + k] * fx;
        float b = pic[((size_t)y1 * w + x0) * 3 + k] * (1 - fx) + pic[((size_t)y1 * w + x1) * 3 + k] * fx;
        c[k] = a * (1 - fy) + b * fy;
    }
}

// The relief's fragment shader: the picture, and the unsharp mask over the
// stream pixel's four neighbours
static void shadePicture(const unsigned char* pic, int w, int h, float u, float v, float c[3]) {
    samplePicture(pic, w, h, u, v, c);
    if (sharpen <= 0.0f) {
        return;
    }
    float n[3] = { 0, 0, 0 }, t[3];
    float du = 1.0f / w, dv = 1.0f / h;
    samplePicture(pic, w, h, u + du, v, t); for (int k = 0; k < 3; k++) n[k] += t[k];
    samplePicture(pic, w, h, u - du, v, t); for (int k = 0; k < 3; k++) n[k] += t[k];
    samplePicture(pic, w, h, u, v + dv, t); for (int k = 0; k < 3; k++) n[k] += t[k];
    samplePicture(pic, w, h, u, v - dv, t); for (int k = 0; k < 3; k++) n[k] += t[k];
    for (int k = 0; k < 3; k++) {
        float x = c[k] + sharpen * (c[k] - 0.25f * n[k]);
        c[k] = x < 0 ? 0 : x > 255 ? 255 : x;
    }
}

// The backdrop's colour, the shader's: a dark copy, or 25 taps of blur
static void backColour(const unsigned char* pic, int w, int h, float u, float v, int back,
                       float c[3]) {
    if (back == DIORAMA_BACK_BLUR) {
        float acc[3] = { 0, 0, 0 };
        for (int j = -2; j <= 2; j++) {
            for (int i = -2; i <= 2; i++) {
                float t[3];
                samplePicture(pic, w, h, u + i * 0.02f, v + j * 0.02f * w / h, t);
                for (int k = 0; k < 3; k++) acc[k] += t[k];
            }
        }
        for (int k = 0; k < 3; k++) c[k] = acc[k] / 25.0f * 0.55f;
        return;
    }
    samplePicture(pic, w, h, u, v, c);
    for (int k = 0; k < 3; k++) c[k] *= 0.35f;
}

typedef struct {
    const unsigned char* pic;
    int w, h;
    float cut;
    int backMode;   // 0 the relief, else a DIORAMA_BACK_ fill
    long fragments;
    long cutFragments;
} Shade;

static void raster(const ClipVert* a, const ClipVert* b, const ClipVert* c, Shade* s) {
    // Behind the eye: dropped whole, the views here never need clipping
    if (a->w <= 0.01f || b->w <= 0.01f || c->w <= 0.01f) {
        return;
    }
    float sx[3], sy[3], sz[3], iw[3];
    const ClipVert* v[3] = { a, b, c };
    for (int i = 0; i < 3; i++) {
        iw[i] = 1.0f / v[i]->w;
        sx[i] = (v[i]->x * iw[i] * 0.5f + 0.5f) * OUT_W;
        sy[i] = (1.0f - (v[i]->y * iw[i] * 0.5f + 0.5f)) * OUT_H;
        sz[i] = v[i]->z * iw[i];
    }
    float area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sy[1] - sy[0]) * (sx[2] - sx[0]);
    if (fabsf(area) < 1e-8f) {
        return;
    }
    int minX = (int)floorf(fminf(sx[0], fminf(sx[1], sx[2])));
    int maxX = (int)ceilf(fmaxf(sx[0], fmaxf(sx[1], sx[2])));
    int minY = (int)floorf(fminf(sy[0], fminf(sy[1], sy[2])));
    int maxY = (int)ceilf(fmaxf(sy[0], fmaxf(sy[1], sy[2])));
    minX = minX < 0 ? 0 : minX;
    minY = minY < 0 ? 0 : minY;
    maxX = maxX > OUT_W - 1 ? OUT_W - 1 : maxX;
    maxY = maxY > OUT_H - 1 ? OUT_H - 1 : maxY;
    for (int y = minY; y <= maxY; y++) {
        for (int x = minX; x <= maxX; x++) {
            float px = x + 0.5f, py = y + 0.5f;
            float w0 = ((sx[1] - px) * (sy[2] - py) - (sy[1] - py) * (sx[2] - px)) / area;
            float w1 = ((sx[2] - px) * (sy[0] - py) - (sy[2] - py) * (sx[0] - px)) / area;
            float w2 = 1.0f - w0 - w1;
            if (w0 < 0 || w1 < 0 || w2 < 0) {
                continue;
            }
            float z = w0 * sz[0] + w1 * sz[1] + w2 * sz[2];
            size_t p = (size_t)y * OUT_W + x;
            if (z >= zbuf[p] || z < -1.0f) {
                continue;
            }
            // Perspective correct, as the GPU interpolates
            float q0 = w0 * iw[0], q1 = w1 * iw[1], q2 = w2 * iw[2];
            float qs = q0 + q1 + q2;
            float u = (q0 * a->u + q1 * b->u + q2 * c->u) / qs;
            float vv = (q0 * a->v + q1 * b->v + q2 * c->v) / qs;
            float edge = (q0 * a->edge + q1 * b->edge + q2 * c->edge) / qs;
            s->fragments++;
            float col[3];
            if (s->backMode) {
                backColour(s->pic, s->w, s->h, u, vv, s->backMode, col);
            }
            else {
                if (dioramaCutAway(edge, s->cut)) {
                    s->cutFragments++;
                    continue;
                }
                shadePicture(s->pic, s->w, s->h, u, vv, col);
            }
            zbuf[p] = z;
            for (int k = 0; k < 3; k++) {
                rgb[p * 3 + k] = (unsigned char)(col[k] < 0 ? 0 : col[k] > 255 ? 255 : col[k]);
            }
        }
    }
}

static float boxAlpha = 1.0f;
static int boxWidth = 2;

static void line3d(const float* mvp, const float a[3], const float b[3]) {
    for (int i = 0; i <= 1600; i++) {
        float t = i / 1600.0f;
        float p[3] = { a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t,
                       a[2] + (b[2] - a[2]) * t };
        float c[4];
        xform(mvp, p, c);
        if (c[3] <= 0.01f) continue;
        int x = (int)((c[0] / c[3] * 0.5f + 0.5f) * OUT_W);
        int y = (int)((1.0f - (c[1] / c[3] * 0.5f + 0.5f)) * OUT_H);
        float z = c[2] / c[3];
        for (int dy = 0; dy < boxWidth; dy++) {
            for (int dx = 0; dx < boxWidth; dx++) {
                int xx = x + dx, yy = y + dy;
                if (xx < 0 || yy < 0 || xx >= OUT_W || yy >= OUT_H) continue;
                size_t q = (size_t)yy * OUT_W + xx;
                if (z - 0.0005f > zbuf[q]) continue;
                // The shader's colour, over what is there by its opacity
                static const float COL[3] = { 0.9f * 255, 0.92f * 255, 0.96f * 255 };
                for (int k = 0; k < 3; k++) {
                    rgb[q * 3 + k] = (unsigned char)(rgb[q * 3 + k] * (1.0f - boxAlpha)
                                                     + COL[k] * boxAlpha + 0.5f);
                }
            }
        }
    }
}

static unsigned char* readAll(const char* path, size_t want) {
    FILE* f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    unsigned char* b = malloc(want);
    if (fread(b, 1, want, f) != want) { fprintf(stderr, "%s: short\n", path); exit(1); }
    fclose(f);
    return b;
}

static double msSince(struct timespec a) {
    struct timespec b;
    clock_gettime(CLOCK_MONOTONIC, &b);
    return (b.tv_sec - a.tv_sec) * 1e3 + (b.tv_nsec - a.tv_nsec) / 1e6;
}

static void writePpm(const char* path, const unsigned char* px, int w, int h) {
    FILE* f = fopen(path, "wb");
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    fwrite(px, 1, (size_t)w * h * 3, f);
    fclose(f);
}

// A projection from a field of view's tangents, as projectionFromFov in the
// app builds it (column major)
static void projectFov(float* m, float l, float r, float d, float u, float n, float f) {
    memset(m, 0, 16 * sizeof(float));
    m[0] = 2.0f / (r - l);
    m[5] = 2.0f / (u - d);
    m[8] = (r + l) / (r - l);
    m[9] = (u + d) / (u - d);
    m[10] = -(f + n) / (f - n);
    m[11] = -1.0f;
    m[14] = -2.0f * f * n / (f - n);
}

typedef struct {
    const unsigned char* pic;
    int w, h;
    const float* local;
    const float* edges;
    const uint32_t* idx;
    size_t nv, ni;
    int cols, rows;
    DioramaSettings set;
    // Round 10: the perspective and anchor the mesh was built with
    DioramaPersp persp;
    ClipVert* cv;
} Scene;

// The whole diorama through mvp into the buffers, over a grey room
static Shade drawScene(const Scene* sc, const float* mvp, int clearGrey) {
    for (int i = 0; i < OUT_W * OUT_H; i++) {
        zbuf[i] = 1.0f;
        int y = i / OUT_W;
        unsigned char g = clearGrey ? (unsigned char)(58 + 40 * (1.0f - (float)y / OUT_H)) : 0;
        rgb[i * 3] = g; rgb[i * 3 + 1] = g; rgb[i * 3 + 2] = (unsigned char)(g + (clearGrey ? 6 : 0));
    }
    for (int r = 0; r < sc->rows; r++) {
        for (int c = 0; c < sc->cols; c++) {
            size_t i = (size_t)r * sc->cols + c;
            float clip[4];
            xform(mvp, &sc->local[i * 3], clip);
            sc->cv[i].x = clip[0]; sc->cv[i].y = clip[1]; sc->cv[i].z = clip[2]; sc->cv[i].w = clip[3];
            sc->cv[i].u = (float)c / (sc->cols - 1);
            sc->cv[i].v = (float)r / (sc->rows - 1);
            sc->cv[i].edge = sc->edges[i];
        }
    }
    Shade s = { sc->pic, sc->w, sc->h, sc->set.cut, 0, 0, 0 };
    for (size_t t = 0; t < sc->ni; t += 3) {
        raster(&sc->cv[sc->idx[t]], &sc->cv[sc->idx[t + 1]], &sc->cv[sc->idx[t + 2]], &s);
    }
    if (sc->set.back != DIORAMA_BACK_OFF) {
        // On the far plane, after the relief as on the GPU, so the depth
        // test leaves it only where the relief was cut or is missing
        float z = dioramaPerspBackZ(&sc->persp, sc->set.relief, sc->set.plane) - DIORAMA_BACK_GAP;
        float hb = 0.5f * dioramaPerspBackScale(&sc->persp);
        float corners[4][3] = { { -hb, -hb, z }, { hb, -hb, z }, { hb, hb, z }, { -hb, hb, z } };
        ClipVert q[4];
        for (int k = 0; k < 4; k++) {
            float clip[4];
            xform(mvp, corners[k], clip);
            q[k].x = clip[0]; q[k].y = clip[1]; q[k].z = clip[2]; q[k].w = clip[3];
            q[k].u = (k == 1 || k == 2) ? 1.0f : 0.0f;
            q[k].v = (k >= 2) ? 1.0f : 0.0f;
            q[k].edge = 0;
        }
        Shade b = { sc->pic, sc->w, sc->h, 0, sc->set.back, 0, 0 };
        raster(&q[0], &q[1], &q[2], &b);
        raster(&q[0], &q[2], &q[3], &b);
    }
    if (sc->set.box > 0.0f) {
        float lines[72];
        // Round 10: a frustum, the box's front as small as the
        // perspective makes the nearest point's (or the camera's) plane
        dioramaFrustumLines(dioramaPerspBackZ(&sc->persp, sc->set.relief, sc->set.plane),
                            dioramaPerspBackScale(&sc->persp),
                            dioramaPerspFrontZ(&sc->persp, sc->set.relief, sc->set.plane),
                            dioramaPerspFrontScale(&sc->persp), lines);
        boxAlpha = sc->set.box;
        boxWidth = sc->set.boxWidth;
        for (int e = 0; e < 12; e++) {
            line3d(mvp, &lines[e * 6], &lines[e * 6 + 3]);
        }
    }
    return s;
}

static void sampleImage(const unsigned char* im, int w, int h, float x, float y, unsigned char* o) {
    x -= 0.5f; y -= 0.5f;
    x = x < 0 ? 0 : x > w - 1 ? w - 1 : x;
    y = y < 0 ? 0 : y > h - 1 ? h - 1 : y;
    int x0 = (int)x, y0 = (int)y;
    int x1 = x0 + 1 < w ? x0 + 1 : x0, y1 = y0 + 1 < h ? y0 + 1 : y0;
    float fx = x - x0, fy = y - y0;
    for (int k = 0; k < 3; k++) {
        float a = im[((size_t)y0 * w + x0) * 3 + k] * (1 - fx) + im[((size_t)y0 * w + x1) * 3 + k] * fx;
        float b = im[((size_t)y1 * w + x0) * 3 + k] * (1 - fx) + im[((size_t)y1 * w + x1) * 3 + k] * fx;
        o[k] = (unsigned char)(a * (1 - fy) + b * fy + 0.5f);
    }
}

// The display's pixels from an eye image drawn over the tangents l..r, d..u:
// what the compositor does with a projection layer, one bilinear read per
// display pixel
static void compose(const unsigned char* im, int iw, int ih, float l, float r, float d, float u,
                    unsigned char* disp, int dw, int dh, float dl, float dr, float dd, float du) {
    for (int y = 0; y < dh; y++) {
        float ty = du - (y + 0.5f) / dh * (du - dd);
        for (int x = 0; x < dw; x++) {
            float tx = dl + (x + 0.5f) / dw * (dr - dl);
            unsigned char* o = &disp[((size_t)y * dw + x) * 3];
            if (tx < l || tx > r || ty < d || ty > u) {
                o[0] = o[1] = o[2] = 0;
                continue;
            }
            sampleImage(im, iw, ih, (tx - l) / (r - l) * iw, (u - ty) / (u - d) * ih, o);
        }
    }
}

int main(int argc, char** argv) {
    if (argc < 8) {
        fprintf(stderr, "usage: render_diorama pic.rgb w h depth.f32 dw dh out [blur] "
                "[grid relief cut curve back box plane flatten boxwidth sharpen]\n");
        return 2;
    }
    int w = atoi(argv[2]), h = atoi(argv[3]), dw = atoi(argv[5]), dh = atoi(argv[6]);
    const char* out = argv[7];
    int blur = argc > 8 && strcmp(argv[8], "blur") == 0;
    int a0 = blur ? 9 : 8;
    DioramaSettings set = { 1, DIORAMA_GRID_DEFAULT, DIORAMA_RELIEF_DEFAULT, DIORAMA_CUT_DEFAULT,
                            DIORAMA_CURVE_DEFAULT, DIORAMA_BACK_BLUR, 0.0f, 2, 0.0f, 0.0f, 1.0f };
    float flatten = 0.0f;
    if (argc > a0) set.gridLong = atoi(argv[a0]);
    if (argc > a0 + 1) set.relief = (float)atof(argv[a0 + 1]);
    if (argc > a0 + 2) set.cut = (float)atof(argv[a0 + 2]);
    if (argc > a0 + 3) set.curve = (float)atof(argv[a0 + 3]);
    if (argc > a0 + 4) set.back = atoi(argv[a0 + 4]);
    if (argc > a0 + 5) set.box = (float)atof(argv[a0 + 5]);
    if (argc > a0 + 6) set.plane = (float)atof(argv[a0 + 6]);
    if (argc > a0 + 7) flatten = (float)atof(argv[a0 + 7]);
    if (argc > a0 + 8) set.boxWidth = atoi(argv[a0 + 8]);
    if (argc > a0 + 9) set.sharpen = (float)atof(argv[a0 + 9]);
    dioramaSettingsClamp(&set);

    unsigned char* pic = readAll(argv[1], (size_t)w * h * 3);
    float* raw = (float*)readAll(argv[4], (size_t)dw * dh * sizeof(float));
    // The app's range, then rows bottom up like the depth texture; a map
    // with no range at all is flat
    float lo, hi;
    robustRange(raw, dw * dh, &lo, &hi);
    int flat = 1;
    for (int i = 0; i < dw * dh; i++) {
        if (raw[i] != raw[0]) { flat = 0; break; }
    }
    // Round 8: a map already mapped to 0..1 by a range mode (render.py
    // --prenorm) is drawn as it is, even when it is all one value
    if (getenv("DIORAMA_PRENORM") != NULL) {
        lo = 0.0f;
        hi = 1.0f;
        flat = 0;
    }
    float* map = malloc((size_t)dw * dh * sizeof(float));
    for (int y = 0; y < dh; y++) {
        for (int x = 0; x < dw; x++) {
            float n = flat ? 0.5f : (raw[(size_t)y * dw + x] - lo) / (hi - lo > 1e-6f ? hi - lo : 1e-6f);
            map[(size_t)(dh - 1 - y) * dw + x] = n < 0 ? 0 : n > 1 ? 1 : n;
        }
    }
    // Round 10: DIORAMA_RANGE="mode,kind" runs the app's range modes
    // (xr_depthrange.c, settled over 30 maps of a still picture) on the raw
    // map instead of the plain robust range, the relief scaled by its share
    // as the app does, and DIORAMA_PERSP="projection,strength,fov,ratio,anchor"
    // the World page's values
    const float objWidth = 1.2f;
    DioramaPersp persp;
    {
        const char* pv = getenv("DIORAMA_PERSP");
        if (pv != NULL) {
            float pr = 0, ps = 1, pf = 60, pq = 6, pa = 0, pz = -1;
            sscanf(pv, "%f,%f,%f,%f,%f,%f", &pr, &ps, &pf, &pq, &pa, &pz);
            set.projection = (int)pr;
            set.persp = ps;
            set.fov = pf;
            set.ratio = pq;
            set.anchor = (int)pa;
            set.size = pz;
            dioramaSettingsClamp(&set);
        }
        const char* rv = getenv("DIORAMA_RANGE");
        if (rv != NULL) {
            int mode = RANGE_MODE_LEARNED, kind = RANGE_SCALE_DISPARITY;
            sscanf(rv, "%d,%d", &mode, &kind);
            RangeParams rp;
            rangeParamsDefault(&rp);
            rp.mode = mode;
            rp.scaleKind = kind;
            static RangeState rs;
            rangeReset(&rs);
            RangeOut o;
            for (int i = 0; i < 30; i++) {
                rangeStep(&rs, &rp, raw, dw * dh, NULL, 0, 0, 0.1f, 0, &o);
            }
            rangeApply(&o, &rp, raw, map, dw, dh);
            float share = rangeRelief(&o, &rp, set.relief * objWidth);
            set.relief *= share;
            float capNear = rangeSoftCap(o.nearM, rp.capM, rp.knee);
            dioramaPerspDistances(mode, kind, o.lo, o.hi, o.shift, capNear, o.capFarM, set.ratio,
                                  &persp);
            printf("range %s: share %.3f, near %.2f m, far %.2f m, shift %.3f, capped far %.2f m\n",
                   rangeModeName(mode), share, o.nearM, o.farM, o.shift, o.capFarM);
        }
        else {
            dioramaPerspDistances(RANGE_MODE_NORMALIZED, 0, 0, 1, 0, 0, 0, set.ratio, &persp);
        }
        dioramaPerspFinish(&persp, set.projection, set.persp, set.fov, set.size, set.anchor,
                           set.plane);
        printf("perspective %.0f%%, fov %.0f, far/near %.2f (cap %.1f), front at %.2f, gap %.2f, "
               "metric %d, box back %.3f front %.3f widths, front scale %.3f, back scale %.3f\n",
               persp.strength * 100, set.fov, persp.farR, persp.capR, persp.frontR, persp.gap,
               persp.metric, dioramaPerspBackZ(&persp, set.relief, set.plane),
               dioramaPerspFrontZ(&persp, set.relief, set.plane), dioramaPerspFrontScale(&persp),
               dioramaPerspBackScale(&persp));
    }
    if (flatten > 0.0f) {
        float coef[6];
        depthFlatten(map, dw, dh, flatten, coef);
        printf("flatten %.0f%%: took out x %.3f y %.3f x2 %.3f xy %.3f y2 %.3f\n", flatten * 100,
               coef[1], coef[2], coef[3], coef[4], coef[5]);
    }

    Scene sc;
    sc.pic = pic; sc.w = w; sc.h = h; sc.set = set; sc.persp = persp;
    dioramaGridFor(set.gridLong, dw, dh, &sc.cols, &sc.rows);
    sc.nv = dioramaVertexCount(sc.cols, sc.rows);
    sc.ni = dioramaIndexCount(sc.cols, sc.rows);
    uint32_t* idx = malloc(sc.ni * sizeof(uint32_t));
    dioramaFillGrid(sc.cols, sc.rows, NULL, idx);
    sc.idx = idx;
    float gamma = dioramaGamma(set.curve);
    float* local = malloc(sc.nv * 3 * sizeof(float));
    float* edges = malloc(sc.nv * sizeof(float));
    struct timespec t0;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    float flatWorst = 0.0f;
    for (int r = 0; r < sc.rows; r++) {
        for (int c = 0; c < sc.cols; c++) {
            size_t i = (size_t)r * sc.cols + c;
            dioramaVertexPersp(map, dw, dh, sc.cols, sc.rows, c, r, gamma, set.relief, set.plane,
                               &persp, &local[i * 3], &edges[i]);
            float z = fabsf(local[i * 3 + 2]);
            flatWorst = z > flatWorst ? z : flatWorst;
        }
    }
    double vertMs = msSince(t0);
    {
        size_t over = 0;
        for (size_t i = 0; i < sc.nv; i++) over += dioramaCutAway(edges[i], set.cut);
        printf("vertices past the cut: %.2f%%\n", 100.0 * over / (double)sc.nv);
    }
    printf("mesh: relief %.3f widths, plane %.2f, largest distance from the screen plane %.4f "
           "widths\n", set.relief, set.plane, flatWorst);
    sc.local = local;
    sc.edges = edges;
    sc.cv = malloc(sc.nv * sizeof(ClipVert));

    if (blur) {
        sharpen = 0.0f;
        // A screen 1.6 tangents wide straight ahead, 1.4 m off: 2.24 m wide
        float width = 2.24f, height = width * h / (float)w;
        XrPosef pose = { { 0, 0, 0, 1 }, { 0.0f, 0.0f, -1.4f } };
        float model[16];
        dioramaModelMatrix(pose, width, height, model);
        XrPosef eye = { { 0, 0, 0, 1 }, { 0.0f, 0.0f, 0.0f } };
        XrFovf view = { atanf(-1.0f), atanf(1.0f), atanf(1.0f), atanf(-1.0f) };
        const int DISP = 2064, REC = 1680;
        float viewMat[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
        unsigned char* disp = malloc((size_t)DISP * DISP * 3);
        float proj[16], vp[16], mvp[16];
        char path[512];

        // The flat screen's quad layer: the picture read once per display
        // pixel, which a relief of 0 drawn straight at the display's pixels is
        DioramaSettings keep = sc.set;
        float* flatLocal = malloc(sc.nv * 3 * sizeof(float));
        for (size_t i = 0; i < sc.nv; i++) {
            flatLocal[i * 3] = local[i * 3];
            flatLocal[i * 3 + 1] = local[i * 3 + 1];
            flatLocal[i * 3 + 2] = 0.0f;
        }
        Scene flatScene = sc;
        flatScene.local = flatLocal;
        flatScene.set.back = DIORAMA_BACK_OFF;
        flatScene.set.box = 0.0f;
        flatScene.set.cut = 0.0f;
        free(zbuf); free(rgb);
        OUT_W = DISP; OUT_H = DISP;
        zbuf = malloc(sizeof(float) * OUT_W * OUT_H);
        rgb = malloc((size_t)OUT_W * OUT_H * 3);
        projectFov(proj, -1, 1, -1, 1, 0.05f, 100.0f);
        mat4Mul(vp, proj, viewMat);
        mat4Mul(mvp, vp, model);
        drawScene(&flatScene, mvp, 0);
        snprintf(path, sizeof(path), "%s_screen.ppm", out);
        writePpm(path, rgb, OUT_W, OUT_H);

        // Round 6: the whole view at the room's eye size, then the compositor
        free(zbuf); free(rgb);
        OUT_W = REC; OUT_H = REC;
        zbuf = malloc(sizeof(float) * OUT_W * OUT_H);
        rgb = malloc((size_t)OUT_W * OUT_H * 3);
        drawScene(&sc, mvp, 0);
        compose(rgb, OUT_W, OUT_H, -1, 1, -1, 1, disp, DISP, DISP, -1, 1, -1, 1);
        snprintf(path, sizeof(path), "%s_round6.ppm", out);
        writePpm(path, disp, DISP, DISP);
        printf("round 6: whole view at %dx%d per eye\n", REC, REC);

        // Round 7: tight round the object at the stream's density, capped at
        // twice the display's, sharpened, then the compositor
        float zBack = dioramaBackZ(set.relief, set.plane) - DIORAMA_BACK_GAP;
        float zFront = dioramaZ(1.0f, set.relief, set.plane);
        XrFovf fov;
        dioramaTightFov(model, eye, view, zBack, zFront, 0.03f, &fov);
        float l = tanf(fov.angleLeft), r = tanf(fov.angleRight);
        float d = tanf(fov.angleDown), u = tanf(fov.angleUp);
        int rw, rh;
        dioramaRenderSize(fov, view, REC, (r - l) / 1.06f, w, keep.density, 2.0f, 2048, 2048,
                          &rw, &rh);
        free(zbuf); free(rgb);
        OUT_W = rw; OUT_H = rh;
        zbuf = malloc(sizeof(float) * OUT_W * OUT_H);
        rgb = malloc((size_t)OUT_W * OUT_H * 3);
        projectFov(proj, l, r, d, u, 0.05f, 100.0f);
        mat4Mul(vp, proj, viewMat);
        mat4Mul(mvp, vp, model);
        sharpen = keep.sharpen;
        drawScene(&sc, mvp, 0);
        compose(rgb, OUT_W, OUT_H, l, r, d, u, disp, DISP, DISP, -1, 1, -1, 1);
        snprintf(path, sizeof(path), "%s_round7.ppm", out);
        writePpm(path, disp, DISP, DISP);
        printf("round 7: tight view %.3f..%.3f x %.3f..%.3f tangents drawn at %dx%d, sharpen %.2f\n",
               l, r, d, u, rw, rh, keep.sharpen);
        return 0;
    }

    // An object 1.2 m wide on a stand, 1.6 m in front of where the head starts
    float width = objWidth, height = width * h / (float)w;
    XrPosef pose = { { 0, 0, 0, 1 }, { 0.0f, 1.3f, -1.6f } };
    float model[16];
    dioramaModelMatrix(pose, width, height, model);
    float centre[3] = { 0.0f, 1.3f, -1.6f };

    static struct { const char* name; float eye[3]; } VIEWS[3] = {
        { "left", { -0.8f, 1.5f, -0.75f } },
        { "front", { 0.0f, 1.38f, -0.45f } },
        { "right", { 0.8f, 1.12f, -0.75f } },
    };
    // Round 8: --side looks along the object from far to the right, so the
    // relief's depth reads off the picture
    if (getenv("DIORAMA_SIDE") != NULL) {
        VIEWS[2].name = "side";
        VIEWS[2].eye[0] = 1.55f;
        VIEWS[2].eye[1] = 1.45f;
        VIEWS[2].eye[2] = -1.35f;
    }
    zbuf = malloc(sizeof(float) * OUT_W * OUT_H);
    rgb = malloc((size_t)OUT_W * OUT_H * 3);
    sharpen = set.sharpen;
    for (int vi = 0; vi < 3; vi++) {
        float view[16], proj[16], vp[16], mvp[16];
        lookAt(view, VIEWS[vi].eye, centre);
        perspective(proj, 62.0f * (float)M_PI / 180.0f, (float)OUT_W / OUT_H, 0.05f, 50.0f);
        mat4Mul(vp, proj, view);
        mat4Mul(mvp, vp, model);
        struct timespec t1;
        clock_gettime(CLOCK_MONOTONIC, &t1);
        Shade s = drawScene(&sc, mvp, 1);
        double ms = msSince(t1);
        char path[512];
        snprintf(path, sizeof(path), "%s_%s.ppm", out, VIEWS[vi].name);
        writePpm(path, rgb, OUT_W, OUT_H);
        printf("%s: grid %dx%d, %zu triangles, vertices %.2f ms, raster %.1f ms (software), "
               "%ld fragments, %.1f%% cut\n", path, sc.cols, sc.rows, sc.ni / 3, vertMs, ms,
               s.fragments, s.fragments ? 100.0 * s.cutFragments / s.fragments : 0.0);
    }
    return 0;
}
