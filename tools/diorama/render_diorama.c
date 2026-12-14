// Draws the diorama on the desktop with no GL: the same grid, depth curve,
// relief and cut as the app (xr_diorama.c, which the shaders mirror), put
// through a small software rasteriser from a few viewpoints, so a picture and
// its depth map can be looked at as the object the headset shows.
//
//     render_diorama <picture.rgb> <w> <h> <depth.f32> <dw> <dh> <out-prefix>
//                    [grid relief cut curve back box]
//
// picture.rgb is w*h*3 bytes, top row first; depth.f32 is the model's raw
// inverse depth, dw*dh floats, top row first, normalised here with the app's
// robust range. Writes <out-prefix>_<view>.ppm for the left, front and right
// views and prints what each took and how many triangles were cut.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "xr_depthmap.h"
#include "xr_diorama.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define OUT_W 960
#define OUT_H 600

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

// The back fill's colour, the shader's: a dark copy, or nine taps of blur
static void backColour(const unsigned char* pic, int w, int h, float u, float v, int back,
                       float c[3]) {
    if (back == DIORAMA_BACK_BLUR) {
        float acc[3] = { 0, 0, 0 };
        for (int j = -1; j <= 1; j++) {
            for (int i = -1; i <= 1; i++) {
                float t[3];
                samplePicture(pic, w, h, u + i * 0.03f, v + j * 0.03f * w / h, t);
                for (int k = 0; k < 3; k++) acc[k] += t[k];
            }
        }
        for (int k = 0; k < 3; k++) c[k] = acc[k] / 9.0f * 0.6f;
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
                samplePicture(s->pic, s->w, s->h, u, vv, col);
            }
            zbuf[p] = z;
            for (int k = 0; k < 3; k++) {
                rgb[p * 3 + k] = (unsigned char)(col[k] < 0 ? 0 : col[k] > 255 ? 255 : col[k]);
            }
        }
    }
}

static void line3d(const float* mvp, const float a[3], const float b[3]) {
    for (int i = 0; i <= 400; i++) {
        float t = i / 400.0f;
        float p[3] = { a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t,
                       a[2] + (b[2] - a[2]) * t };
        float c[4];
        xform(mvp, p, c);
        if (c[3] <= 0.01f) continue;
        int x = (int)((c[0] / c[3] * 0.5f + 0.5f) * OUT_W);
        int y = (int)((1.0f - (c[1] / c[3] * 0.5f + 0.5f)) * OUT_H);
        float z = c[2] / c[3];
        for (int dy = 0; dy <= 1; dy++) {
            for (int dx = 0; dx <= 1; dx++) {
                int xx = x + dx, yy = y + dy;
                if (xx < 0 || yy < 0 || xx >= OUT_W || yy >= OUT_H) continue;
                size_t q = (size_t)yy * OUT_W + xx;
                if (z - 0.0005f > zbuf[q]) continue;
                rgb[q * 3] = 230; rgb[q * 3 + 1] = 230; rgb[q * 3 + 2] = 235;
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

int main(int argc, char** argv) {
    if (argc < 8) {
        fprintf(stderr, "usage: render_diorama pic.rgb w h depth.f32 dw dh out [grid relief cut curve back box]\n");
        return 2;
    }
    int w = atoi(argv[2]), h = atoi(argv[3]), dw = atoi(argv[5]), dh = atoi(argv[6]);
    const char* out = argv[7];
    DioramaSettings set = { 1, DIORAMA_GRID_DEFAULT, DIORAMA_RELIEF_DEFAULT, DIORAMA_CUT_DEFAULT,
                            DIORAMA_CURVE_DEFAULT, DIORAMA_BACK_DARK, 1 };
    if (argc > 8) set.gridLong = atoi(argv[8]);
    if (argc > 9) set.relief = (float)atof(argv[9]);
    if (argc > 10) set.cut = (float)atof(argv[10]);
    if (argc > 11) set.curve = (float)atof(argv[11]);
    if (argc > 12) set.back = atoi(argv[12]);
    if (argc > 13) set.box = atoi(argv[13]);
    dioramaSettingsClamp(&set);

    unsigned char* pic = readAll(argv[1], (size_t)w * h * 3);
    float* raw = (float*)readAll(argv[4], (size_t)dw * dh * sizeof(float));
    // The app's range, then rows bottom up like the depth texture
    float lo, hi;
    robustRange(raw, dw * dh, &lo, &hi);
    float* map = malloc((size_t)dw * dh * sizeof(float));
    for (int y = 0; y < dh; y++) {
        for (int x = 0; x < dw; x++) {
            float n = (raw[(size_t)y * dw + x] - lo) / (hi - lo > 1e-6f ? hi - lo : 1e-6f);
            map[(size_t)(dh - 1 - y) * dw + x] = n < 0 ? 0 : n > 1 ? 1 : n;
        }
    }

    int cols, rows;
    dioramaGridFor(set.gridLong, dw, dh, &cols, &rows);
    size_t nv = dioramaVertexCount(cols, rows), ni = dioramaIndexCount(cols, rows);
    uint32_t* idx = malloc(ni * sizeof(uint32_t));
    dioramaFillGrid(cols, rows, NULL, idx);
    float gamma = dioramaGamma(set.curve);
    float* local = malloc(nv * 3 * sizeof(float));
    float* edges = malloc(nv * sizeof(float));
    struct timespec t0;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (int r = 0; r < rows; r++) {
        for (int c = 0; c < cols; c++) {
            size_t i = (size_t)r * cols + c;
            dioramaVertex(map, dw, dh, cols, rows, c, r, gamma, set.relief, &local[i * 3], &edges[i]);
        }
    }
    double vertMs = msSince(t0);

    // An object 1.2 m wide on a stand, 1.6 m in front of where the head starts
    float width = 1.2f, height = width * h / (float)w;
    XrPosef pose = { { 0, 0, 0, 1 }, { 0.0f, 1.3f, -1.6f } };
    float model[16];
    dioramaModelMatrix(pose, width, height, model);
    float centre[3] = { 0.0f, 1.3f, -1.6f + set.relief * width * 0.4f };

    static const struct { const char* name; float eye[3]; } VIEWS[3] = {
        { "left", { -0.8f, 1.5f, -0.75f } },
        { "front", { 0.0f, 1.38f, -0.45f } },
        { "right", { 0.8f, 1.12f, -0.75f } },
    };
    zbuf = malloc(sizeof(float) * OUT_W * OUT_H);
    rgb = malloc((size_t)OUT_W * OUT_H * 3);
    ClipVert* cv = malloc(nv * sizeof(ClipVert));
    for (int vi = 0; vi < 3; vi++) {
        float view[16], proj[16], vp[16], mvp[16];
        lookAt(view, VIEWS[vi].eye, centre);
        perspective(proj, 62.0f * (float)M_PI / 180.0f, (float)OUT_W / OUT_H, 0.05f, 50.0f);
        mat4Mul(vp, proj, view);
        mat4Mul(mvp, vp, model);
        for (int i = 0; i < OUT_W * OUT_H; i++) {
            zbuf[i] = 1.0f;
            int y = i / OUT_W;
            // A grey room, lighter toward the top, standing in for passthrough
            unsigned char g = (unsigned char)(58 + 40 * (1.0f - (float)y / OUT_H));
            rgb[i * 3] = g; rgb[i * 3 + 1] = g; rgb[i * 3 + 2] = (unsigned char)(g + 6);
        }
        struct timespec t1;
        clock_gettime(CLOCK_MONOTONIC, &t1);
        for (int r = 0; r < rows; r++) {
            for (int c = 0; c < cols; c++) {
                size_t i = (size_t)r * cols + c;
                float clip[4];
                xform(mvp, &local[i * 3], clip);
                cv[i].x = clip[0]; cv[i].y = clip[1]; cv[i].z = clip[2]; cv[i].w = clip[3];
                cv[i].u = (float)c / (cols - 1);
                cv[i].v = (float)r / (rows - 1);
                cv[i].edge = edges[i];
            }
        }
        Shade s = { pic, w, h, set.cut, 0, 0, 0 };
        for (size_t t = 0; t < ni; t += 3) {
            raster(&cv[idx[t]], &cv[idx[t + 1]], &cv[idx[t + 2]], &s);
        }
        if (set.back != DIORAMA_BACK_OFF) {
            // The back plane after the relief, as on the GPU, so the depth
            // test leaves it only where the relief was cut or is missing
            float z = -DIORAMA_BACK_GAP;
            float corners[4][3] = { { -0.5f, -0.5f, z }, { 0.5f, -0.5f, z }, { 0.5f, 0.5f, z },
                                    { -0.5f, 0.5f, z } };
            ClipVert q[4];
            for (int k = 0; k < 4; k++) {
                float clip[4];
                xform(mvp, corners[k], clip);
                q[k].x = clip[0]; q[k].y = clip[1]; q[k].z = clip[2]; q[k].w = clip[3];
                q[k].u = corners[k][0] + 0.5f;
                q[k].v = corners[k][1] + 0.5f;
                q[k].edge = 0;
            }
            Shade b = { pic, w, h, 0, set.back, 0, 0 };
            raster(&q[0], &q[1], &q[2], &b);
            raster(&q[0], &q[2], &q[3], &b);
        }
        if (set.box) {
            float lines[72];
            dioramaBoxLines(set.relief, lines);
            for (int e = 0; e < 12; e++) {
                line3d(mvp, &lines[e * 6], &lines[e * 6 + 3]);
            }
        }
        double ms = msSince(t1);
        char path[512];
        snprintf(path, sizeof(path), "%s_%s.ppm", out, VIEWS[vi].name);
        FILE* f = fopen(path, "wb");
        fprintf(f, "P6\n%d %d\n255\n", OUT_W, OUT_H);
        fwrite(rgb, 1, (size_t)OUT_W * OUT_H * 3, f);
        fclose(f);
        printf("%s: grid %dx%d, %zu triangles, vertices %.2f ms, raster %.1f ms (software), "
               "%ld fragments, %.1f%% cut\n", path, cols, rows, ni / 3, vertMs, ms, s.fragments,
               s.fragments ? 100.0 * s.cutFragments / s.fragments : 0.0);
    }
    return 0;
}
