// The inpaint network's sums: the padded size, the readback packed into its
// input with the rows turned and the edge repeated, its output back into an
// upload, when a cached fill counts as fresh, and the mirrored left eye
#include <stdint.h>
#include <stdlib.h>

#include "check.h"
#include "xr_netfill.h"
#include "xr_shared.h"

static void testPadded(void) {
    CHECK(netFillPadded(1) == NET_FILL_MOD);
    CHECK(netFillPadded(32) == 64);
    CHECK(netFillPadded(64) == 64);
    CHECK(netFillPadded(65) == 128);
    CHECK(netFillPadded(256) == 256);
    // 16:9 at a short side of 256 is 448 x 256, at 288 it is 512 x 288
    CHECK(netFillPadded(448) == 448);
    CHECK(netFillPadded(288) == 320);
    CHECK(netFillPadded(1440) == 1472);
    CHECK(netFillPadded(3840) == 3840);
}

static void testPack(void) {
    // 3 x 2, rows bottom up as glReadPixels gives them: the bottom row is
    // grey with no holes, the top row has a hole in its middle pixel
    const int w = 3, h = 2, pw = 64, ph = 64;
    unsigned char rgba[3 * 2 * 4] = {
        10, 10, 10, 0,   20, 20, 20, 0,   30, 30, 30, 0,
        255, 0, 0, 0,    0, 255, 0, 255,  0, 0, 255, 127,
    };
    float* in = malloc(sizeof(float) * pw * ph * 4);
    netFillPack(rgba, w, h, in, pw, ph);
    // Row 0 of the input is the picture's top
    CHECK_NEAR(in[0], 1.0, 1e-6);
    CHECK_NEAR(in[3], 0.0, 1e-6);
    CHECK_NEAR(in[4 + 1], 1.0, 1e-6);
    CHECK_NEAR(in[4 + 3], 1.0, 1e-6);
    // Alpha under half is no hole
    CHECK_NEAR(in[8 + 3], 0.0, 1e-6);
    // The last column repeats out to the padding
    CHECK_NEAR(in[(pw - 1) * 4 + 2], 1.0, 1e-6);
    // Row 1 is the bottom row, and it repeats down to the padding
    CHECK_NEAR(in[(size_t)1 * pw * 4], 10.0 / 255.0, 1e-6);
    CHECK_NEAR(in[(size_t)(ph - 1) * pw * 4 + 4], 20.0 / 255.0, 1e-6);
    CHECK_NEAR(in[(size_t)(ph - 1) * pw * 4 + (pw - 1) * 4], 30.0 / 255.0, 1e-6);

    // And back: the network's output for the same pixels lands where the
    // readback came from, the padding left out, out of range values held to
    // the ends and a NaN to 0
    unsigned char back[3 * 2 * 4];
    in[3] = 0.25f;
    in[4] = -0.5f;
    in[5] = 7.0f;
    in[6] = NAN;
    netFillUnpack(in, pw, w, h, back);
    CHECK(back[4 * 3 + 0] == 255);
    CHECK(back[4 * 3 + 3] == 64);
    CHECK(back[4 * 4 + 0] == 0);
    CHECK(back[4 * 4 + 1] == 255);
    CHECK(back[4 * 4 + 2] == 0);
    CHECK(back[0] == 10 && back[4] == 20 && back[8] == 30);
    free(in);
}

static void testFresh(void) {
    const int64_t s = 1000000000LL;
    CHECK(!netFillFresh(5 * s, 0, s));
    CHECK(netFillFresh(5 * s, 5 * s - s / 2, s));
    CHECK(!netFillFresh(5 * s, 4 * s, s));
    CHECK(!netFillFresh(5 * s, 6 * s, s));
}

static void testMirror(void) {
    CHECK_NEAR(netFillU(0.25f, 0), 0.75, 1e-6);
    CHECK_NEAR(netFillU(0.25f, 1), 0.25, 1e-6);
    CHECK_NEAR(netFillU(netFillU(0.1f, 0), 0), 0.1, 1e-6);
}

int main(void) {
    testPadded();
    testPack();
    testFresh();
    testMirror();
    return checksDone("netfill");
}
