// The diorama's arithmetic: the grid that follows the depth map's aspect, its
// triangles, the depth curve, the cut across depth steps, the placement in the
// room and the time its mesh takes to build at every grid size
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "check.h"
#include "xr_diorama.h"

static void testGridFollowsTheMap(void) {
    int c, r;
    dioramaGridFor(256, 512, 288, &c, &r);
    CHECK(c == 256 && r == 144);
    dioramaGridFor(128, 512, 288, &c, &r);
    CHECK(c == 128 && r == 72);
    dioramaGridFor(512, 512, 288, &c, &r);
    CHECK(c == 512 && r == 288);
    // A 4:3 crop and a portrait one: the long side is the number asked for
    dioramaGridFor(256, 384, 288, &c, &r);
    CHECK(c == 256 && r == 192);
    dioramaGridFor(256, 288, 512, &c, &r);
    CHECK(c == 144 && r == 256);
    // Out of range, nothing known, and the thinnest picture still a grid
    dioramaGridFor(5000, 512, 288, &c, &r);
    CHECK(c == DIORAMA_GRID_MAX);
    dioramaGridFor(0, 0, 0, &c, &r);
    CHECK(c == DIORAMA_GRID_DEFAULT && r == 144);
    dioramaGridFor(16, 4000, 10, &c, &r);
    CHECK(c == 16 && r == 2);
    CHECK(dioramaGridClamp(-3) == DIORAMA_GRID_DEFAULT);
    CHECK(dioramaGridClamp(3) == DIORAMA_GRID_MIN);
}

static void testTrianglesCoverTheGrid(void) {
    int cols = 5, rows = 3;
    CHECK(dioramaVertexCount(cols, rows) == 15);
    CHECK(dioramaIndexCount(cols, rows) == 4 * 2 * 6);
    CHECK(dioramaIndexCount(1, 9) == 0);
    float uv[15 * 2];
    uint32_t idx[48];
    dioramaFillGrid(cols, rows, uv, idx);
    CHECK(uv[0] == 0.0f && uv[1] == 0.0f);
    CHECK(uv[14 * 2] == 1.0f && uv[14 * 2 + 1] == 1.0f);
    CHECK_NEAR(uv[7 * 2], 0.5, 1e-6);
    CHECK_NEAR(uv[7 * 2 + 1], 0.5, 1e-6);
    int used[15] = { 0 };
    double area = 0.0;
    for (int t = 0; t < 16; t++) {
        uint32_t a = idx[t * 3], b = idx[t * 3 + 1], e = idx[t * 3 + 2];
        CHECK(a < 15 && b < 15 && e < 15);
        used[a] = used[b] = used[e] = 1;
        // Counter clockwise from the front, every one
        double cross = (uv[b * 2] - uv[a * 2]) * (uv[e * 2 + 1] - uv[a * 2 + 1])
                - (uv[b * 2 + 1] - uv[a * 2 + 1]) * (uv[e * 2] - uv[a * 2]);
        CHECK(cross > 0.0);
        area += cross * 0.5;
    }
    for (int i = 0; i < 15; i++) {
        CHECK(used[i]);
    }
    // The whole picture, once
    CHECK_NEAR(area, 1.0, 1e-5);
}

static void testCurveAndRelief(void) {
    CHECK_NEAR(dioramaGamma(0.0f), 1.0, 1e-6);
    CHECK(dioramaGamma(1.0f) > 1.0f && dioramaGamma(-1.0f) < 1.0f);
    CHECK_NEAR(dioramaGamma(5.0f), dioramaGamma(1.0f), 1e-6);
    // The ends stay where they are whatever the curve
    for (float c = -1.0f; c <= 1.0f; c += 0.5f) {
        float g = dioramaGamma(c);
        CHECK_NEAR(dioramaCurved(0.0f, g), 0.0, 1e-6);
        CHECK_NEAR(dioramaCurved(1.0f, g), 1.0, 1e-6);
    }
    // Near spreads the near depths: a step near the front is larger with it
    float even = dioramaCurved(0.95f, 1.0f) - dioramaCurved(0.85f, 1.0f);
    float near = dioramaCurved(0.95f, dioramaGamma(1.0f)) - dioramaCurved(0.85f, dioramaGamma(1.0f));
    float far = dioramaCurved(0.95f, dioramaGamma(-1.0f)) - dioramaCurved(0.85f, dioramaGamma(-1.0f));
    CHECK(near > even && even > far);
    CHECK(dioramaCurved(-0.5f, 1.0f) == 0.0f && dioramaCurved(3.0f, 1.0f) == 1.0f);
    // Farthest on the back plane, nearest relief widths toward the viewer
    CHECK(dioramaZ(0.0f, 0.3f) == 0.0f);
    CHECK_NEAR(dioramaZ(1.0f, 0.3f), 0.3, 1e-6);
}

static void testCutOnlyAcrossSteps(void) {
    CHECK_NEAR(dioramaEdge(0.5f, 0.5f, 0.9f, 0.4f, 0.5f), 0.4, 1e-6);
    CHECK(!dioramaCutAway(0.5f, 0.0f));
    CHECK(dioramaCutAway(0.5f, 0.1f));
    CHECK(!dioramaCutAway(0.05f, 0.1f));

    // A near square on a far floor: the vertices along its outline are cut,
    // the inside of the square and the floor away from it are not, and a
    // smooth ramp across the whole map is never cut
    int w = 64, h = 36;
    float* map = malloc(sizeof(float) * w * h);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int in = x >= 24 && x < 40 && y >= 10 && y < 26;
            map[y * w + x] = in ? 0.9f : 0.2f;
        }
    }
    int cols = 64, rows = 36;
    int cutInside = 0, cutOutside = 0, cutOutline = 0;
    for (int r = 0; r < rows; r++) {
        for (int c = 0; c < cols; c++) {
            float p[3], e;
            dioramaVertex(map, w, h, cols, rows, c, r, 1.0f, 0.3f, p, &e);
            int cut = dioramaCutAway(e, DIORAMA_CUT_DEFAULT);
            int nearOutline = c >= 22 && c <= 41 && r >= 8 && r <= 27
                    && !(c >= 26 && c <= 37 && r >= 12 && r <= 23);
            if (nearOutline) {
                cutOutline += cut;
            }
            else if (c >= 26 && c <= 37 && r >= 12 && r <= 23) {
                cutInside += cut;
            }
            else {
                cutOutside += cut;
            }
        }
    }
    CHECK(cutInside == 0);
    CHECK(cutOutside == 0);
    CHECK(cutOutline > 4 * 14);
    // The square stands out of the floor by the relief's share of the step
    float in[3], out[3];
    dioramaVertex(map, w, h, cols, rows, 32, 18, 1.0f, 0.3f, in, NULL);
    dioramaVertex(map, w, h, cols, rows, 4, 4, 1.0f, 0.3f, out, NULL);
    CHECK_NEAR(in[2] - out[2], 0.3 * 0.7, 1e-4);
    CHECK_NEAR(in[0], 32.0 / 63.0 - 0.5, 1e-6);

    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            map[y * w + x] = (float)y / (float)(h - 1);
        }
    }
    int ramp = 0;
    for (int r = 0; r < rows; r++) {
        for (int c = 0; c < cols; c++) {
            float p[3], e;
            dioramaVertex(map, w, h, cols, rows, c, r, 1.0f, 0.3f, p, &e);
            ramp += dioramaCutAway(e, DIORAMA_CUT_DEFAULT);
        }
    }
    CHECK(ramp == 0);
    free(map);
}

static void testSampleLikeGl(void) {
    float map[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
    // Texel centres exact, clamped past them, halfway between
    CHECK_NEAR(dioramaSampleDepth(map, 2, 2, 0.25f, 0.5f), 0.0, 1e-6);
    CHECK_NEAR(dioramaSampleDepth(map, 2, 2, 0.75f, 0.5f), 1.0, 1e-6);
    CHECK_NEAR(dioramaSampleDepth(map, 2, 2, 0.0f, 0.0f), 0.0, 1e-6);
    CHECK_NEAR(dioramaSampleDepth(map, 2, 2, 1.0f, 1.0f), 1.0, 1e-6);
    CHECK_NEAR(dioramaSampleDepth(map, 2, 2, 0.5f, 0.5f), 0.5, 1e-6);
    CHECK(dioramaSampleDepth(NULL, 2, 2, 0.5f, 0.5f) == 0.0f);
}

static void apply(const float* m, const float p[3], float out[3]) {
    for (int i = 0; i < 3; i++) {
        out[i] = m[i] * p[0] + m[4 + i] * p[1] + m[8 + i] * p[2] + m[12 + i];
    }
}

static void testPlacement(void) {
    // Straight ahead two metres off, 1.6 wide and 0.9 high
    XrPosef pose = { { 0, 0, 0, 1 }, { 0.0f, 1.2f, -2.0f } };
    float m[16];
    dioramaModelMatrix(pose, 1.6f, 0.9f, m);
    float corner[3] = { 0.5f, 0.5f, 0.3f }, out[3];
    apply(m, corner, out);
    CHECK_NEAR(out[0], 0.8, 1e-6);
    CHECK_NEAR(out[1], 1.2 + 0.45, 1e-6);
    // The relief comes out toward the viewer, by widths
    CHECK_NEAR(out[2], -2.0 + 0.3 * 1.6, 1e-6);

    // Turned a quarter to the left about y: the screen's +x now points to -z
    float s = sqrtf(0.5f);
    XrPosef turned = { { 0, s, 0, s }, { 0, 0, 0 } };
    dioramaModelMatrix(turned, 1.0f, 1.0f, m);
    float x[3] = { 0.5f, 0.0f, 0.0f }, z[3] = { 0.0f, 0.0f, 0.5f };
    apply(m, x, out);
    CHECK_NEAR(out[0], 0.0, 1e-6);
    CHECK_NEAR(out[2], -0.5, 1e-6);
    apply(m, z, out);
    CHECK_NEAR(out[0], 0.5, 1e-6);

    // A pose on the head, put in the room where the head is
    XrPosef head = { { 0, s, 0, s }, { 1.0f, 1.6f, 0.0f } };
    XrPosef local = { { 0, 0, 0, 1 }, { 0.0f, 0.0f, -2.0f } };
    XrPosef world = dioramaPoseIn(head, local);
    CHECK_NEAR(world.position.x, 1.0 - 2.0, 1e-5);
    CHECK_NEAR(world.position.y, 1.6, 1e-5);
    CHECK_NEAR(world.position.z, 0.0, 1e-5);
    CHECK_NEAR(world.orientation.y, s, 1e-6);
    CHECK_NEAR(world.orientation.w, s, 1e-6);
}

static void testBox(void) {
    float lines[72];
    dioramaBoxLines(0.25f, lines);
    int front = 0, back = 0;
    for (int i = 0; i < 24; i++) {
        float* p = &lines[i * 3];
        CHECK(fabsf(fabsf(p[0]) - 0.5f) < 1e-6 && fabsf(fabsf(p[1]) - 0.5f) < 1e-6);
        front += p[2] == 0.25f;
        back += p[2] == 0.0f;
    }
    CHECK(front == 12 && back == 12);
    // Every edge is one axis long
    for (int e = 0; e < 12; e++) {
        float* a = &lines[e * 6];
        float* b = &lines[e * 6 + 3];
        int moved = (a[0] != b[0]) + (a[1] != b[1]) + (a[2] != b[2]);
        CHECK(moved == 1);
    }
}

static void testSettingsClamp(void) {
    DioramaSettings s = { 3, 0, -1.0f, 9.0f, NAN, 7, 5 };
    dioramaSettingsClamp(&s);
    CHECK(s.on == 1 && s.gridLong == DIORAMA_GRID_DEFAULT);
    CHECK(s.relief == DIORAMA_RELIEF_DEFAULT && s.cut == DIORAMA_CUT_MAX);
    CHECK(s.curve == DIORAMA_CURVE_DEFAULT && s.back == DIORAMA_BACK_DARK && s.box == 1);
    DioramaSettings t = { 0, 4000, 5.0f, 0.0f, -4.0f, DIORAMA_BACK_BLUR, 0 };
    dioramaSettingsClamp(&t);
    CHECK(t.gridLong == DIORAMA_GRID_MAX && t.relief == DIORAMA_RELIEF_MAX);
    CHECK(t.cut == 0.0f && t.curve == DIORAMA_CURVE_MIN && t.back == DIORAMA_BACK_BLUR);
}

// What the frame loop does on a grid change: the uv and the indices, once.
// The per frame work is all on the GPU.
static void testGridBuildTime(void) {
    static const int SIZES[] = { 128, 192, 256, 384, 512, 1024 };
    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        int c, r;
        dioramaGridFor(SIZES[i], 512, 288, &c, &r);
        float* uv = malloc(dioramaVertexCount(c, r) * 2 * sizeof(float));
        uint32_t* idx = malloc(dioramaIndexCount(c, r) * sizeof(uint32_t));
        struct timespec a, b;
        clock_gettime(CLOCK_MONOTONIC, &a);
        dioramaFillGrid(c, r, uv, idx);
        clock_gettime(CLOCK_MONOTONIC, &b);
        double ms = (b.tv_sec - a.tv_sec) * 1e3 + (b.tv_nsec - a.tv_nsec) / 1e6;
        printf("diorama grid %dx%d: %zu vertices, %zu triangles, %.2f ms to build, "
               "%.1f MB\n", c, r, dioramaVertexCount(c, r), dioramaIndexCount(c, r) / 3, ms,
               (dioramaVertexCount(c, r) * 8 + dioramaIndexCount(c, r) * 4) / 1e6);
        CHECK(idx[dioramaIndexCount(c, r) - 1] < dioramaVertexCount(c, r));
        free(uv);
        free(idx);
    }
}

int main(void) {
    testGridFollowsTheMap();
    testTrianglesCoverTheGrid();
    testCurveAndRelief();
    testCutOnlyAcrossSteps();
    testSampleLikeGl();
    testPlacement();
    testBox();
    testSettingsClamp();
    testGridBuildTime();
    return checksDone("xr_diorama");
}
