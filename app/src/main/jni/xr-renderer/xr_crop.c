#include "xr_crop.h"

#include <math.h>

void cropInit(CropRect* c) {
    c->left = 0.0f;
    c->top = 0.0f;
    c->right = 0.0f;
    c->bottom = 0.0f;
}

static float clampEdge(float v) {
    // A NaN reads as nothing cut
    if (!(v > 0.0f)) {
        return 0.0f;
    }
    return v > CROP_EDGE_MAX ? CROP_EDGE_MAX : v;
}

// Shrinks a pair of opposite edges evenly until the axis keeps enough
static void keepAxis(float* a, float* b) {
    float keep = 1.0f - *a - *b;
    if (keep >= CROP_KEEP_MIN) {
        return;
    }
    float over = CROP_KEEP_MIN - keep;
    float total = *a + *b;
    *a -= over * (*a / total);
    *b -= over * (*b / total);
}

int cropClamp(CropRect* c) {
    CropRect before = *c;
    c->left = clampEdge(c->left);
    c->right = clampEdge(c->right);
    c->top = clampEdge(c->top);
    c->bottom = clampEdge(c->bottom);
    keepAxis(&c->left, &c->right);
    keepAxis(&c->top, &c->bottom);
    return before.left != c->left || before.right != c->right || before.top != c->top
            || before.bottom != c->bottom;
}

int cropIsFull(const CropRect* c) {
    return c->left <= 0.0f && c->right <= 0.0f && c->top <= 0.0f && c->bottom <= 0.0f;
}

int cropSame(const CropRect* a, const CropRect* b) {
    return fabsf(a->left - b->left) < CROP_SAME_EPS && fabsf(a->right - b->right) < CROP_SAME_EPS
            && fabsf(a->top - b->top) < CROP_SAME_EPS
            && fabsf(a->bottom - b->bottom) < CROP_SAME_EPS;
}

float cropKeepW(const CropRect* c) {
    return 1.0f - c->left - c->right;
}

float cropKeepH(const CropRect* c) {
    return 1.0f - c->top - c->bottom;
}

void cropTexMatrix(const float in[16], const CropRect* c, float out[16]) {
    // C, column major: scale s by what is kept across, t by what is kept up,
    // then move to the crop's bottom left corner. t counts from the bottom,
    // so the bottom cut is its offset.
    float cm[16] = {
        cropKeepW(c), 0.0f, 0.0f, 0.0f,
        0.0f, cropKeepH(c), 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        c->left, c->bottom, 0.0f, 1.0f,
    };
    float r[16];
    for (int col = 0; col < 4; col++) {
        for (int row = 0; row < 4; row++) {
            float sum = 0.0f;
            for (int k = 0; k < 4; k++) {
                sum += in[k * 4 + row] * cm[col * 4 + k];
            }
            r[col * 4 + row] = sum;
        }
    }
    for (int i = 0; i < 16; i++) {
        out[i] = r[i];
    }
}

float cropAspect(int w, int h, const CropRect* c) {
    if (w <= 0 || h <= 0) {
        return 9.0f / 16.0f;
    }
    return ((float)h * cropKeepH(c)) / ((float)w * cropKeepW(c));
}

void cropMapPoint(const CropRect* c, float u, float v, float* outU, float* outV) {
    *outU = c->left + u * cropKeepW(c);
    *outV = c->top + v * cropKeepH(c);
}
