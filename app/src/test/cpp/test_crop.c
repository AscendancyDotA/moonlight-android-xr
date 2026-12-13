// The picture crop: its limits, the texture matrix that samples only the
// crop, the screen's shape after it, and the pointer mapped back onto the
// frame as streamed
#include "check.h"
#include "xr_crop.h"

static const float IDENTITY[16] = {
    1, 0, 0, 0,
    0, 1, 0, 0,
    0, 0, 1, 0,
    0, 0, 0, 1,
};

// m * (s, t, 0, 1), column major, as the shaders apply it
static void apply(const float m[16], float s, float t, float* x, float* y) {
    *x = m[0] * s + m[4] * t + m[12];
    *y = m[1] * s + m[5] * t + m[13];
}

static void testClamp(void) {
    CropRect c;
    cropInit(&c);
    CHECK(cropIsFull(&c));
    CHECK(!cropClamp(&c));

    CropRect wild = { -0.2f, 0.9f, 0.6f, NAN };
    CHECK(cropClamp(&wild));
    CHECK(wild.left == 0.0f);
    CHECK(wild.bottom == 0.0f);
    CHECK(wild.top <= CROP_EDGE_MAX && wild.right <= CROP_EDGE_MAX);
    CHECK(cropKeepW(&wild) >= CROP_KEEP_MIN - 1e-6f);
    CHECK(cropKeepH(&wild) >= CROP_KEEP_MIN - 1e-6f);

    // Both edges at the limit would keep 0.1 exactly, which is allowed
    CropRect most = { CROP_EDGE_MAX, CROP_EDGE_MAX, CROP_EDGE_MAX, CROP_EDGE_MAX };
    cropClamp(&most);
    CHECK_NEAR(cropKeepW(&most), 0.10, 1e-6);
    CHECK_NEAR(most.left, most.right, 1e-6);
}

static void testSame(void) {
    CropRect a = { 0.125f, 0.0f, 0.125f, 0.0f };
    CropRect b = { 0.126f, 0.0f, 0.1245f, 0.0f };
    CropRect c = { 0.135f, 0.0f, 0.125f, 0.0f };
    CHECK(cropSame(&a, &b));
    CHECK(!cropSame(&a, &c));
}

static void testTexMatrix(void) {
    // A 4:3 picture pillarboxed in a 16:9 frame: an eighth off each side
    CropRect pillar = { 0.125f, 0.0f, 0.125f, 0.0f };
    float m[16];
    cropTexMatrix(IDENTITY, &pillar, m);
    float x, y;
    apply(m, 0.0f, 0.0f, &x, &y);
    CHECK_NEAR(x, 0.125, 1e-6);
    CHECK_NEAR(y, 0.0, 1e-6);
    apply(m, 1.0f, 1.0f, &x, &y);
    CHECK_NEAR(x, 0.875, 1e-6);
    CHECK_NEAR(y, 1.0, 1e-6);

    // t counts from the bottom, so a top cut moves only the upper end and a
    // bottom cut is where t = 0 lands
    CropRect letter = { 0.0f, 0.1f, 0.0f, 0.2f };
    cropTexMatrix(IDENTITY, &letter, m);
    apply(m, 0.5f, 0.0f, &x, &y);
    CHECK_NEAR(x, 0.5, 1e-6);
    CHECK_NEAR(y, 0.2, 1e-6);
    apply(m, 0.5f, 1.0f, &x, &y);
    CHECK_NEAR(y, 0.9, 1e-6);

    // SurfaceTexture's usual matrix flips t; the crop goes in ahead of it, so
    // the crop's bottom is still the picture's bottom after the flip
    const float flip[16] = {
        1, 0, 0, 0,
        0, -1, 0, 0,
        0, 0, 1, 0,
        0, 1, 0, 1,
    };
    cropTexMatrix(flip, &letter, m);
    apply(m, 0.5f, 0.0f, &x, &y);
    CHECK_NEAR(y, 0.8, 1e-6);
    apply(m, 0.5f, 1.0f, &x, &y);
    CHECK_NEAR(y, 0.1, 1e-6);

    // No crop leaves the matrix as it was
    CropRect none;
    cropInit(&none);
    cropTexMatrix(flip, &none, m);
    for (int i = 0; i < 16; i++) {
        CHECK_NEAR(m[i], flip[i], 1e-7);
    }
}

static void testAspect(void) {
    CropRect none;
    cropInit(&none);
    CHECK_NEAR(cropAspect(1920, 1080, &none), 1080.0 / 1920.0, 1e-6);
    // 4:3 out of 16:9
    CropRect pillar = { 0.125f, 0.0f, 0.125f, 0.0f };
    CHECK_NEAR(cropAspect(1920, 1080, &pillar), 3.0 / 4.0, 1e-6);
    // 2.39:1 out of 16:9: 1920/2.39 = 803 rows of 1080 kept
    float keep = (1920.0f / 2.39f) / 1080.0f;
    CropRect letter = { 0.0f, (1.0f - keep) * 0.5f, 0.0f, (1.0f - keep) * 0.5f };
    CHECK_NEAR(1.0 / cropAspect(1920, 1080, &letter), 2.39, 1e-3);
    // A size that makes no sense still gives a shape
    CHECK_NEAR(cropAspect(0, 1080, &none), 9.0 / 16.0, 1e-6);
}

static void testMapPoint(void) {
    CropRect pillar = { 0.125f, 0.0f, 0.125f, 0.0f };
    float u, v;
    cropMapPoint(&pillar, 0.0f, 0.0f, &u, &v);
    CHECK_NEAR(u, 0.125, 1e-6);
    CHECK_NEAR(v, 0.0, 1e-6);
    cropMapPoint(&pillar, 1.0f, 1.0f, &u, &v);
    CHECK_NEAR(u, 0.875, 1e-6);
    CHECK_NEAR(v, 1.0, 1e-6);
    // v counts down from the top here, so a top cut is its offset
    CropRect letter = { 0.0f, 0.1f, 0.0f, 0.2f };
    cropMapPoint(&letter, 0.5f, 0.0f, &u, &v);
    CHECK_NEAR(v, 0.1, 1e-6);
    cropMapPoint(&letter, 0.5f, 1.0f, &u, &v);
    CHECK_NEAR(v, 0.8, 1e-6);
}

int main(void) {
    testClamp();
    testSame();
    testTexMatrix();
    testAspect();
    testMapPoint();
    return checksDone("xr_crop");
}
