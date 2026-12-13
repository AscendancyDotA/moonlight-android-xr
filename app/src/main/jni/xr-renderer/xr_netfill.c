#include "xr_netfill.h"
#include "xr_shared.h"

#include <stddef.h>

int netFillPadded(int side) {
    if (side <= NET_FILL_MOD) {
        return NET_FILL_MOD;
    }
    return (side + NET_FILL_MOD - 1) / NET_FILL_MOD * NET_FILL_MOD;
}

static float unit(unsigned char v) {
    return (float)v * (1.0f / 255.0f);
}

void netFillPack(const unsigned char* rgba, int w, int h, float* out, int pw, int ph) {
    for (int y = 0; y < ph; y++) {
        int sy = y < h ? y : h - 1;
        const unsigned char* src = rgba + (size_t)(h - 1 - sy) * w * 4;
        float* dst = out + (size_t)y * pw * 4;
        for (int x = 0; x < pw; x++) {
            const unsigned char* p = src + (size_t)(x < w ? x : w - 1) * 4;
            dst[x * 4 + 0] = unit(p[0]);
            dst[x * 4 + 1] = unit(p[1]);
            dst[x * 4 + 2] = unit(p[2]);
            dst[x * 4 + 3] = p[3] >= 128 ? 1.0f : 0.0f;
        }
    }
}

static unsigned char byte(float v) {
    // A NaN fails both compares and lands on 0
    if (!(v > 0.0f)) {
        return 0;
    }
    if (v >= 1.0f) {
        return 255;
    }
    return (unsigned char)(v * 255.0f + 0.5f);
}

void netFillUnpack(const float* in, int pw, int w, int h, unsigned char* rgba) {
    for (int y = 0; y < h; y++) {
        const float* src = in + (size_t)y * pw * 4;
        unsigned char* dst = rgba + (size_t)(h - 1 - y) * w * 4;
        for (int x = 0; x < w * 4; x++) {
            dst[x] = byte(src[x]);
        }
    }
}

int netFillFresh(int64_t now, int64_t madeNs, int64_t staleNs) {
    return madeNs > 0 && now >= madeNs && now - madeNs < staleNs;
}

float netFillU(float u, int eye) {
    return eye == 0 ? 1.0f - u : u;
}
