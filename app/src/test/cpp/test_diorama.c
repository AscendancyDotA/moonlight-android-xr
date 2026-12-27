// The diorama's arithmetic: the grid that follows the depth map's aspect, its
// triangles, the depth curve, the cut across depth steps, the placement in the
// room and the time its mesh takes to build at every grid size
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "check.h"
#include "xr_diorama.h"
#include "xr_tune.h"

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
    // Plane 0 (round 6): farthest on the screen plane, nearest relief widths
    // toward the viewer
    CHECK(dioramaZ(0.0f, 0.3f, 0.0f) == 0.0f);
    CHECK_NEAR(dioramaZ(1.0f, 0.3f, 0.0f), 0.3, 1e-6);
    // Centred: half in front, half behind; 1: all of it behind
    CHECK_NEAR(dioramaZ(0.0f, 0.3f, 0.5f), -0.15, 1e-6);
    CHECK_NEAR(dioramaZ(1.0f, 0.3f, 0.5f), 0.15, 1e-6);
    CHECK_NEAR(dioramaZ(0.5f, 0.3f, 0.5f), 0.0, 1e-6);
    CHECK_NEAR(dioramaZ(0.0f, 0.3f, 1.0f), -0.3, 1e-6);
    CHECK(dioramaZ(1.0f, 0.3f, 1.0f) == 0.0f);
    // The far plane follows the farthest depth back
    CHECK(dioramaBackZ(0.3f, 0.0f) == 0.0f);
    CHECK_NEAR(dioramaBackZ(0.3f, 1.0f), -0.3, 1e-6);
    CHECK_NEAR(dioramaBackZ(0.3f, 0.5f), dioramaZ(0.0f, 0.3f, 0.5f), 1e-7);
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
            dioramaVertex(map, w, h, cols, rows, c, r, 1.0f, 0.3f, 0.0f, p, &e);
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
    dioramaVertex(map, w, h, cols, rows, 32, 18, 1.0f, 0.3f, 0.0f, in, NULL);
    dioramaVertex(map, w, h, cols, rows, 4, 4, 1.0f, 0.3f, 0.0f, out, NULL);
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
            dioramaVertex(map, w, h, cols, rows, c, r, 1.0f, 0.3f, 0.0f, p, &e);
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
    dioramaBoxLines(0.25f, 0.0f, lines);
    int front = 0, back = 0;
    for (int i = 0; i < 24; i++) {
        float* p = &lines[i * 3];
        CHECK(fabsf(fabsf(p[0]) - 0.5f) < 1e-6 && fabsf(fabsf(p[1]) - 0.5f) < 1e-6);
        front += p[2] == 0.25f;
        back += p[2] == 0.0f;
    }
    CHECK(front == 12 && back == 12);
    // With the screen plane at the far end the box stands behind the screen
    dioramaBoxLines(0.25f, 1.0f, lines);
    front = back = 0;
    for (int i = 0; i < 24; i++) {
        front += lines[i * 3 + 2] == 0.0f;
        back += fabsf(lines[i * 3 + 2] + 0.25f) < 1e-6f;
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
    DioramaSettings s = { 3, 0, -1.0f, 9.0f, NAN, 7, 5.0f, 0, -2.0f, 3.0f, NAN };
    dioramaSettingsClamp(&s);
    CHECK(s.on == 1 && s.gridLong == DIORAMA_GRID_DEFAULT);
    CHECK(s.relief == DIORAMA_RELIEF_DEFAULT && s.cut == DIORAMA_CUT_MAX);
    CHECK(s.curve == DIORAMA_CURVE_DEFAULT && s.back == DIORAMA_BACK_BLUR && s.box == 1.0f);
    CHECK(s.boxWidth == TUNE_BOX_WIDTH_MIN && s.plane == 0.0f && s.sharpen == 1.0f);
    CHECK(s.density == 1.0f);
    DioramaSettings t = { 0, 4000, 5.0f, 0.0f, -4.0f, DIORAMA_BACK_BLUR, 0.0f, 99, 0.5f, 0.0f,
                          9.0f };
    dioramaSettingsClamp(&t);
    CHECK(t.gridLong == DIORAMA_GRID_MAX && t.relief == DIORAMA_RELIEF_MAX);
    CHECK(t.cut == 0.0f && t.curve == DIORAMA_CURVE_MIN && t.back == DIORAMA_BACK_BLUR);
    CHECK(t.boxWidth == TUNE_BOX_WIDTH_MAX && t.density == 2.0f && t.plane == 0.5f);

    // From the tab's units
    int tune[TUNE_COUNT];
    for (int id = 0; id < TUNE_COUNT; id++) {
        tune[id] = tuneDefault(id);
    }
    DioramaSettings d;
    dioramaSettingsFromTune(tune, &d);
    CHECK(d.on == 0 && d.gridLong == 256);
    CHECK_NEAR(d.relief, 0.30, 1e-6);
    CHECK_NEAR(d.plane, 0.50, 1e-6);
    CHECK_NEAR(d.cut, 0.06, 1e-6);
    CHECK(d.back == DIORAMA_BACK_BLUR && d.box == 0.0f && d.boxWidth == 2);
    CHECK_NEAR(d.sharpen, 0.25, 1e-6);
    CHECK_NEAR(d.density, 1.0, 1e-6);
}

// Owner's round 6 finding: a nearly flat diorama looked like a U-shaped
// screen. The mesh is planar by construction: at relief 0 every vertex lies
// on the screen plane whatever the map, the curve or the screen plane's
// depth, and at a small relief each vertex moves along the normal only, by
// exactly its share of the relief, so any bowl seen comes from the map.
static void testFlatAtReliefZero(void) {
    int w = 64, h = 36;
    float* map = malloc(sizeof(float) * w * h);
    // A bowl and noise, the worst a model hands over for a flat screen
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            float fx = 2.0f * x / (w - 1) - 1.0f, fy = 2.0f * y / (h - 1) - 1.0f;
            map[y * w + x] = 0.5f + 0.4f * (fx * fx + fy * fy) * 0.5f
                    + 0.05f * (float)((x * 7 + y * 13) % 5) / 5.0f;
        }
    }
    int cols = 200, rows = 113;
    float worst = 0.0f, worstXY = 0.0f;
    static const float PLANES[3] = { 0.0f, 0.5f, 1.0f };
    static const float CURVES[3] = { -1.0f, 0.0f, 1.0f };
    for (int pi = 0; pi < 3; pi++) {
        for (int ci = 0; ci < 3; ci++) {
            float gamma = dioramaGamma(CURVES[ci]);
            for (int r = 0; r < rows; r++) {
                for (int c = 0; c < cols; c++) {
                    float p[3];
                    dioramaVertex(map, w, h, cols, rows, c, r, gamma, 0.0f, PLANES[pi], p, NULL);
                    worst = fabsf(p[2]) > worst ? fabsf(p[2]) : worst;
                    float ex = (float)c / (cols - 1) - 0.5f, ey = (float)r / (rows - 1) - 0.5f;
                    float dxy = fabsf(p[0] - ex) + fabsf(p[1] - ey);
                    worstXY = dxy > worstXY ? dxy : worstXY;
                    // A small relief: x and y untouched, z only
                    float q[3];
                    dioramaVertex(map, w, h, cols, rows, c, r, gamma, 0.01f, PLANES[pi], q, NULL);
                    CHECK(q[0] == p[0] && q[1] == p[1]);
                    float d = dioramaCurved(dioramaSampleDepth(map, w, h, (float)c / (cols - 1),
                                                               (float)r / (rows - 1)), gamma);
                    CHECK(fabsf(q[2] - (d - PLANES[pi]) * 0.01f) < 1e-6f);
                }
            }
        }
    }
    printf("diorama at relief 0: worst distance from the screen plane %.2e widths, "
           "worst x/y shift %.2e widths\n", worst, worstXY);
    CHECK(worst < 1e-4f);
    CHECK(worstXY < 1e-6f);
    // Through the model matrix of a tilted screen the plane stays a plane:
    // every vertex at the same distance along the screen's normal
    float s2 = sqrtf(0.5f);
    XrPosef pose = { { 0.2f * s2, 0.3f, 0.0f, 0.93f }, { 0.4f, 1.3f, -1.8f } };
    float qn = sqrtf(pose.orientation.x * pose.orientation.x + pose.orientation.y
                     * pose.orientation.y + pose.orientation.w * pose.orientation.w);
    pose.orientation.x /= qn;
    pose.orientation.y /= qn;
    pose.orientation.w /= qn;
    float m[16];
    dioramaModelMatrix(pose, 1.6f, 0.9f, m);
    float nx = m[8], ny = m[9], nz = m[10];
    float nl = sqrtf(nx * nx + ny * ny + nz * nz);
    float off = 0.0f;
    for (int r = 0; r < rows; r += 7) {
        for (int c = 0; c < cols; c += 7) {
            float p[3], o[3];
            dioramaVertex(map, w, h, cols, rows, c, r, 1.0f, 0.0f, 0.5f, p, NULL);
            apply(m, p, o);
            float dist = ((o[0] - m[12]) * nx + (o[1] - m[13]) * ny + (o[2] - m[14]) * nz) / nl;
            off = fabsf(dist) > off ? fabsf(dist) : off;
        }
    }
    CHECK(off < 1e-4f * 1.6f);
    free(map);
}

// The tight field of view holds the whole object, stays inside the eye's
// view, and the pixels for it follow the stream's density within the caps
static void testTightFov(void) {
    XrPosef pose = { { 0, 0, 0, 1 }, { 0.0f, 1.3f, -1.6f } };
    float m[16];
    dioramaModelMatrix(pose, 1.2f, 0.675f, m);
    XrPosef eye = { { 0, 0, 0, 1 }, { -0.032f, 1.4f, 0.0f } };
    XrFovf view = { -0.9f, 0.8f, 0.8f, -0.9f };
    XrFovf fov;
    CHECK(dioramaTightFov(m, eye, view, -0.15f, 0.15f, 0.03f, &fov));
    CHECK(fov.angleLeft >= view.angleLeft && fov.angleRight <= view.angleRight);
    CHECK(fov.angleDown >= view.angleDown && fov.angleUp <= view.angleUp);
    // Every corner inside
    for (int i = 0; i < 8; i++) {
        float p[3] = { (i & 1) ? 0.5f : -0.5f, (i & 2) ? 0.5f : -0.5f, (i & 4) ? 0.15f : -0.15f };
        float o[3];
        apply(m, p, o);
        float ex = o[0] - eye.position.x, ey = o[1] - eye.position.y, ez = o[2] - eye.position.z;
        float tx = ex / -ez, ty = ey / -ez;
        CHECK(tx >= tanf(fov.angleLeft) - 1e-5f && tx <= tanf(fov.angleRight) + 1e-5f);
        CHECK(ty >= tanf(fov.angleDown) - 1e-5f && ty <= tanf(fov.angleUp) + 1e-5f);
    }
    // Much narrower than the view
    CHECK(fov.angleRight - fov.angleLeft < 0.5f * (view.angleRight - view.angleLeft));
    // An object behind the eye gives the view back
    XrPosef behind = { { 0, 0, 0, 1 }, { 0.0f, 1.3f, 2.0f } };
    dioramaModelMatrix(behind, 1.2f, 0.675f, m);
    CHECK(!dioramaTightFov(m, eye, view, -0.15f, 0.15f, 0.03f, &fov));
    CHECK(fov.angleLeft == view.angleLeft);

    // Pixels: a 2560 stream over an object 2 tangents wide is 1280 px a
    // tangent, under twice a 1680 px display over 1.7 tangents (1976)
    XrFovf obj = { atanf(-0.42f), atanf(0.42f), atanf(0.25f), atanf(-0.25f) };
    XrFovf eyeView = { atanf(-0.85f), atanf(0.85f), atanf(0.85f), atanf(-0.85f) };
    int w, h;
    dioramaRenderSize(obj, eyeView, 1680, 2.0f, 2560, 1.0f, 2.0f, 4096, 4096, &w, &h);
    CHECK(abs(w - 1076) <= 1 && abs(h - 640) <= 1);
    // Half the density, half the pixels
    dioramaRenderSize(obj, eyeView, 1680, 2.0f, 2560, 0.5f, 2.0f, 4096, 4096, &w, &h);
    CHECK(abs(w - 538) <= 1 && abs(h - 320) <= 1);
    // A near object: capped at twice the display's own density
    dioramaRenderSize(obj, eyeView, 1680, 0.8f, 2560, 1.0f, 2.0f, 4096, 4096, &w, &h);
    CHECK(abs(w - 1661) <= 1 && abs(h - 989) <= 1);
    // Held to the swapchain keeping the shape
    dioramaRenderSize(obj, eyeView, 1680, 0.8f, 2560, 1.0f, 2.0f, 1024, 1024, &w, &h);
    CHECK(w == 1024 && abs(h - 610) <= 1);
    printf("diorama tight view: an object 0.84 x 0.5 tangents is drawn at %dx%d (twice the "
           "display's density); round 6 drew it at %dx%d inside a 1680 wide whole view\n",
           1661, 989, (int)(1680 * 0.84f / 1.7f), (int)(1680 * 0.5f / 1.7f));
}

static void testTune(void) {
    // Lanes: steps whole, defaults inside, off inside
    for (int id = 0; id < TUNE_COUNT; id++) {
        CHECK((tuneMax(id) - tuneMin(id)) % tuneStep(id) == 0);
        CHECK(tuneDefault(id) >= tuneMin(id) && tuneDefault(id) <= tuneMax(id));
        CHECK(tuneOff(id) >= tuneMin(id) && tuneOff(id) <= tuneMax(id));
        CHECK(tuneUnitsAt(id, tunePlace(id, tuneDefault(id))) == tuneDefault(id)
              || (tuneDefault(id) - tuneMin(id)) % tuneStep(id) != 0);
        int pid, pu;
        CHECK(tuneUnpack(tunePack(id, tuneMin(id)), &pid, &pu) && pid == id && pu == tuneMin(id));
        CHECK(tuneUnpack(tunePack(id, tuneMax(id)), &pid, &pu) && pid == id && pu == tuneMax(id));
    }
    CHECK(tuneClamp(TUNE_GRID, 5000) == TUNE_GRID_MAX);
    CHECK(tuneUnitsAt(TUNE_CURVE, 0.5f) == 0);
    CHECK(tuneUnitsAt(TUNE_GRID, 1.0f) == 1024);
    // Pages
    CHECK(tunePageRows(0) + tunePageRows(1) + tunePageRows(2) + tunePageRows(3)
          + tunePageRows(4) == TUNE_COUNT);
    CHECK(tunePageRows(0) <= TUNE_PAGE_ROWS && tunePageRows(1) <= TUNE_PAGE_ROWS
          && tunePageRows(2) <= TUNE_PAGE_ROWS);
    CHECK(tuneIdAt(0, 0) == TUNE_VIEW && tuneIdAt(1, 0) == TUNE_TEMPORAL);
    CHECK(tuneIdAt(1, tunePageRows(1)) == -1);
    // A/B: off and back to where it was, and to the default from off
    int saved = 0;
    int v = tuneFlip(TUNE_MEDIAN, 40, &saved);
    CHECK(v == 0 && saved == 40);
    v = tuneFlip(TUNE_MEDIAN, v, &saved);
    CHECK(v == 40);
    saved = 0;
    CHECK(tuneFlip(TUNE_FREEZE, 0, &saved) == 1);
    saved = 0;
    CHECK(tuneFlip(TUNE_RES, 0, &saved) == TUNE_RES_DEF);
    // The packing keeps negative units
    int id, u;
    CHECK(tuneUnpack(tunePack(TUNE_CURVE, -55), &id, &u) && id == TUNE_CURVE && u == -55);
    CHECK(!tuneUnpack(-3.0f, &id, &u));
}

// What the frame loop does on a grid change: the uv and the indices, once.
// The per frame work is all on the GPU.
// ---- Round 10: the perspective and the anchor ----

static int near(float a, float b, float eps) {
    return fabsf(a - b) <= eps;
}

static void testPerspZeroIsTheRelief(void) {
    // Strength 0 and the back anchor: the mesh and its edges are round 9's
    // bit for bit, whatever the range mode handed over
    enum { W = 48, H = 27 };
    float map[W * H];
    srand(7);
    for (int i = 0; i < W * H; i++) map[i] = (float)rand() / (float)RAND_MAX;
    DioramaPersp p;
    dioramaPerspDistances(RANGE_MODE_LEARNED, RANGE_SCALE_DISPARITY, 0, 1, 0.4f, 2, 0, 6.0f, &p);
    dioramaPerspFinish(&p, DIORAMA_PROJ_RELIEF, 1.0f, 60.0f, 0.0f, DIORAMA_ANCHOR_BACK, 0.5f);
    CHECK(p.strength == 0.0f && p.gap == 0.0f);
    float gamma = dioramaGamma(0.3f);
    for (int r = 0; r < 20; r += 3) {
        for (int c = 0; c < 32; c += 5) {
            float a[3], b[3], ea, eb;
            dioramaVertex(map, W, H, 32, 20, c, r, gamma, 0.3f, 0.5f, a, &ea);
            dioramaVertexPersp(map, W, H, 32, 20, c, r, gamma, 0.3f, 0.5f, &p, b, &eb);
            CHECK(a[0] == b[0] && a[1] == b[1] && a[2] == b[2] && ea == eb);
        }
    }
    CHECK(dioramaPerspBackZ(&p, 0.3f, 0.5f) == dioramaBackZ(0.3f, 0.5f));
    CHECK(dioramaPerspFrontZ(&p, 0.3f, 0.5f) == dioramaZ(1.0f, 0.3f, 0.5f));
    CHECK(dioramaPerspBackScale(&p) == 1.0f && dioramaPerspFrontScale(&p) == 1.0f);
}

static void testPerspDistances(void) {
    DioramaPersp p;
    // Normalized: the far plane exactly the ratio given, the nearest 1, a
    // disparity between (no cap, no metres, so the anchor is the back's)
    dioramaPerspDistances(RANGE_MODE_NORMALIZED, 0, 0, 1, 0, 0, 0, 4.0f, &p);
    dioramaPerspFinish(&p, DIORAMA_PROJ_PERSPECTIVE, 1.0f, 60.0f, 0.0f, DIORAMA_ANCHOR_CAMERA, 0.5f);
    CHECK(near(dioramaPerspR(&p, 0.0f), 4.0f, 1e-4f) && near(dioramaPerspR(&p, 1.0f), 1.0f, 1e-6f));
    CHECK(near(p.farR, 4.0f, 1e-4f) && !p.metric && p.frontR == 1.0f && p.gap == 0.0f);
    // 1/zr is linear in the map value: a disparity
    float s = 1.0f / 3.0f;
    CHECK(near(1.0f / dioramaPerspR(&p, 0.5f), (0.5f + s) / (1.0f + s), 1e-5f));
    // Learned, disparity: zr = (1 + s) / (c + s) under the soft cap
    dioramaPerspDistances(RANGE_MODE_LEARNED, RANGE_SCALE_DISPARITY, 0, 1, 0.8f, 2.0f, 0, 50.0f,
                          &p);
    CHECK(p.metric);
    CHECK(near(dioramaPerspR(&p, 0.25f), 1.8f / 1.05f, 1e-5f));
    // Learned, metres: linear from the capped far to the capped near
    dioramaPerspDistances(RANGE_MODE_LEARNED, RANGE_SCALE_CAP, 0, 1, 0.8f, 2.0f, 10.0f, 50.0f, &p);
    CHECK(near(dioramaPerspR(&p, 0.0f), 5.0f, 1e-5f) && near(dioramaPerspR(&p, 0.5f), 3.0f, 1e-5f));
    // A sky at infinity: the cap holds the far plane under the ratio, every
    // value still farther than a nearer one
    dioramaPerspDistances(RANGE_MODE_LEARNED, RANGE_SCALE_DISPARITY, 0, 1, 0.0f, 3.0f, 0, 6.0f, &p);
    dioramaPerspFinish(&p, DIORAMA_PROJ_PERSPECTIVE, 1.0f, 60.0f, 0.0f, DIORAMA_ANCHOR_BACK, 0.5f);
    CHECK(p.farR > 5.5f && p.farR <= 6.0f);
    float last = 1e9f;
    for (int i = 0; i <= 100; i++) {
        float z = dioramaPerspR(&p, i / 100.0f);
        CHECK(z <= last && z >= 1.0f && isfinite(z));
        last = z;
    }
    // The cap leaves a near scene (under half of it) alone
    dioramaPerspDistances(RANGE_MODE_LEARNED, RANGE_SCALE_DISPARITY, 0, 1, 2.0f, 3.0f, 0, 6.0f, &p);
    CHECK(near(dioramaPerspR(&p, 0.0f), 1.5f, 1e-5f));
    // Max: iw3's shift free reading of the raw range
    dioramaPerspDistances(RANGE_MODE_MAX, 0, 1.0f, 3.0f, 0, 0, 0, 50.0f, &p);
    CHECK(near(dioramaPerspR(&p, 0.0f), 3.0f, 1e-4f) && !p.metric);
}

static void testUnprojection(void) {
    // Every point of a column lies on its camera ray: from the camera, the
    // apex, its sideways place over its distance is (u - 0.5) * 2 tan(fov/2)
    DioramaPersp p;
    dioramaPerspDistances(RANGE_MODE_NORMALIZED, 0, 0, 1, 0, 0, 0, 5.0f, &p);
    for (int fi = 0; fi < 3; fi++) {
        float fov = 40.0f + 30.0f * fi;
        for (int si = 0; si < 3; si++) {
            float plane = 0.5f * si;
            dioramaPerspFinish(&p, DIORAMA_PROJ_PERSPECTIVE, 1.0f, fov, 0.5f * si,
                               DIORAMA_ANCHOR_BACK, 0.5f);
            float apexZ = (p.farR - plane * (p.farR - p.frontR)) / (p.tanW * p.refR);
            for (int k = 0; k <= 4; k++) {
                float c = k / 4.0f, out[3];
                dioramaPerspPoint(&p, 0.9f, 0.3f, c, 0.3f, plane, out);
                float dist = apexZ - out[2];
                CHECK(dist > 0.0f);
                float want = 2.0f * tanf(0.5f * fov * 3.14159265f / 180.0f);
                CHECK(near(out[0] / dist, 0.4f * want, 1e-4f));
                CHECK(near(out[1] / dist, -0.2f * want, 1e-4f));
            }
        }
    }
    // True proportions: the far plane fills the placed picture by default,
    // the nearest point is 1 / ratio of it, and the scene is (R - 1) /
    // (R tan) widths deep
    dioramaPerspFinish(&p, DIORAMA_PROJ_PERSPECTIVE, 1.0f, 60.0f, 0.0f, DIORAMA_ANCHOR_BACK, 0.5f);
    float a[3], b[3];
    dioramaPerspPoint(&p, 1.0f, 1.0f, 0.0f, 0.3f, 0.5f, a);
    dioramaPerspPoint(&p, 1.0f, 1.0f, 1.0f, 0.3f, 0.5f, b);
    CHECK(near(a[0], 0.5f, 1e-6f) && near(b[0], 0.1f, 1e-6f));
    CHECK(near(b[2] - a[2], 4.0f / (5.0f * p.tanW), 1e-5f));
    CHECK(near(a[2], dioramaPerspBackZ(&p, 0.3f, 0.5f), 1e-6f));
    CHECK(near(b[2], dioramaPerspFrontZ(&p, 0.3f, 0.5f), 1e-6f));
    CHECK(near(dioramaPerspFrontScale(&p), 0.2f, 1e-6f) && dioramaPerspBackScale(&p) == 1.0f);
    // Size plane at the nearest point: a window, the far plane R times wider
    dioramaPerspFinish(&p, DIORAMA_PROJ_PERSPECTIVE, 1.0f, 60.0f, 1.0f, DIORAMA_ANCHOR_BACK, 0.5f);
    CHECK(near(dioramaPerspFrontScale(&p), 1.0f, 1e-6f) && near(dioramaPerspBackScale(&p), 5.0f, 1e-5f));
    // Auto: the depth on the screen plane fills the placed picture, so the
    // camera sits 1 / (2 tan) widths in front of the screen plane whatever
    // the plane and the scene, and the screen frames the picture exactly
    for (int k = 0; k <= 4; k++) {
        float plane = k / 4.0f;
        dioramaPerspFinish(&p, DIORAMA_PROJ_PERSPECTIVE, 1.0f, 60.0f, -1.0f, DIORAMA_ANCHOR_BACK,
                           plane);
        float zp = p.farR - plane * (p.farR - p.frontR);
        CHECK(near(p.refR, zp, 1e-5f));
        float apexZ = zp / (p.tanW * p.refR);
        CHECK(near(apexZ, 1.0f / p.tanW, 1e-5f));
        // The point on the screen plane at the picture's corner is the
        // placed picture's corner
        float cz = (p.mob[0] - zp * p.mob[2]) / (zp * p.mob[3] - p.mob[1]);
        float o[3];
        dioramaPerspPoint(&p, 1.0f, 0.0f, cz, 0.3f, plane, o);
        CHECK(near(o[0], 0.5f, 1e-4f) && near(o[1], -0.5f, 1e-4f) && near(o[2], 0.0f, 1e-5f));
    }
    // Half way: the mix of the two places
    dioramaPerspFinish(&p, DIORAMA_PROJ_PERSPECTIVE, 0.5f, 60.0f, 0.0f, DIORAMA_ANCHOR_BACK, 0.5f);
    float h[3];
    dioramaPerspPoint(&p, 1.0f, 1.0f, 1.0f, 0.3f, 0.5f, h);
    CHECK(near(h[0], 0.5f * (0.5f + 0.1f), 1e-6f));
    CHECK(near(h[2], 0.5f * (dioramaZ(1.0f, 0.3f, 0.5f) + b[2]), 1e-6f));
}

static void testAnchor(void) {
    DioramaPersp p;
    // Learned metres, a room 2 m to 5 m: the anchor moves the scene, never
    // its depth, and the camera's place is the box's front
    dioramaPerspDistances(RANGE_MODE_LEARNED, RANGE_SCALE_CAP, 0, 1, 0, 2.0f, 5.0f, 50.0f, &p);
    float depth[3];
    for (int a = 0; a < 3; a++) {
        dioramaPerspFinish(&p, DIORAMA_PROJ_PERSPECTIVE, 1.0f, 60.0f, 0.0f, a, 0.5f);
        depth[a] = dioramaPerspFrontZ(&p, 0.3f, 0.5f) - dioramaPerspBackZ(&p, 0.3f, 0.5f);
    }
    CHECK(near(depth[0], depth[1], 1e-6f) && near(depth[0], depth[2], 1e-6f));
    CHECK(near(depth[0], 1.5f / (2.5f * p.tanW), 1e-5f));
    // Back: the screen plane in the middle of the scene; camera: in the
    // middle of camera .. far, so the scene stands farther back
    dioramaPerspFinish(&p, DIORAMA_PROJ_PERSPECTIVE, 1.0f, 60.0f, 0.0f, DIORAMA_ANCHOR_BACK, 0.5f);
    CHECK(near(dioramaPerspFrontZ(&p, 0.3f, 0.5f), -dioramaPerspBackZ(&p, 0.3f, 0.5f), 1e-6f));
    dioramaPerspFinish(&p, DIORAMA_PROJ_PERSPECTIVE, 1.0f, 60.0f, 0.0f, DIORAMA_ANCHOR_CAMERA, 0.5f);
    CHECK(p.frontR == 0.0f && near(p.gap, 2.0f / 3.0f, 1e-5f));
    float k = 1.0f / (p.tanW * p.refR);
    // Plane 1 puts the camera itself on the screen plane: the nearest point
    // its real 2 m (1 zr) behind it, the far one 2.5 zr
    CHECK(near(dioramaPerspFrontZ(&p, 0.3f, 1.0f), -1.0f * k, 1e-6f));
    CHECK(near(dioramaPerspBackZ(&p, 0.3f, 1.0f), -2.5f * k, 1e-6f));
    dioramaPerspFinish(&p, DIORAMA_PROJ_PERSPECTIVE, 1.0f, 60.0f, 0.0f, DIORAMA_ANCHOR_MIDDLE, 0.5f);
    CHECK(p.frontR == 0.5f && near(p.gap, 1.0f / 3.0f, 1e-5f));
    // The relief keeps the same room in front in its own depths
    dioramaPerspFinish(&p, DIORAMA_PROJ_RELIEF, 1.0f, 60.0f, 0.0f, DIORAMA_ANCHOR_CAMERA, 0.5f);
    float out[3];
    dioramaPerspPoint(&p, 0.5f, 0.5f, 1.0f, 0.3f, 1.0f, out);
    CHECK(near(out[2], -0.3f * (2.0f / 3.0f), 1e-6f));
    // Without metres the anchor stays at the back
    dioramaPerspDistances(RANGE_MODE_FIXED, 0, 0, 1, 0, 0, 0, 6.0f, &p);
    dioramaPerspFinish(&p, DIORAMA_PROJ_PERSPECTIVE, 1.0f, 60.0f, 0.0f, DIORAMA_ANCHOR_CAMERA, 0.5f);
    CHECK(p.frontR == 1.0f && p.gap == 0.0f);
    // A flat scene cannot open an endless room
    dioramaPerspDistances(RANGE_MODE_LEARNED, RANGE_SCALE_CAP, 0, 1, 0, 2.0f, 2.0f, 50.0f, &p);
    dioramaPerspFinish(&p, DIORAMA_PROJ_RELIEF, 1.0f, 60.0f, 0.0f, DIORAMA_ANCHOR_CAMERA, 0.5f);
    CHECK(p.gap == DIORAMA_GAP_MAX);
}

static void testPerspCut(void) {
    DioramaPersp p;
    // Metres 1 m .. 11 m: the edge is the log of the ratio of distances, so
    // a 20 % step cuts the same near and far
    dioramaPerspDistances(RANGE_MODE_LEARNED, RANGE_SCALE_CAP, 0, 1, 0, 1.0f, 11.0f, 50.0f, &p);
    dioramaPerspFinish(&p, DIORAMA_PROJ_PERSPECTIVE, 1.0f, 60.0f, 0.0f, DIORAMA_ANCHOR_BACK, 0.5f);
    // zr = 11 - 10 c: c for zr 1.0 / 1.2 and 5.0 / 6.0
    float eNear = dioramaPerspEdge(&p, 1.0f, 0.98f, 1.0f, 1.0f, 1.0f);
    float eFar = dioramaPerspEdge(&p, 0.6f, 0.5f, 0.6f, 0.6f, 0.6f);
    CHECK(near(eNear, logf(1.2f) / DIORAMA_PERSP_CUT_SCALE, 1e-5f));
    CHECK(near(eFar, logf(1.2f) / DIORAMA_PERSP_CUT_SCALE, 1e-5f));
    // While the relief's step in curved depth is five times as large far
    CHECK(near(dioramaEdge(0.6f, 0.5f, 0.6f, 0.6f, 0.6f), 5.0f * dioramaEdge(1.0f, 0.98f, 1, 1, 1),
               1e-5f));
    // The default cut (6 %) takes a 15 % step out and leaves a 10 % one
    float cut = (float)TUNE_CUT_DEF / 1000.0f;
    float c15 = (11.0f - 5.0f * 1.15f) / 10.0f;
    float c10 = (11.0f - 5.0f * 1.10f) / 10.0f;
    CHECK(dioramaCutAway(dioramaPerspEdge(&p, 0.6f, c15, 0.6f, 0.6f, 0.6f), cut));
    CHECK(!dioramaCutAway(dioramaPerspEdge(&p, 0.6f, c10, 0.6f, 0.6f, 0.6f), cut));
    // Half the strength: half of each
    dioramaPerspFinish(&p, DIORAMA_PROJ_PERSPECTIVE, 0.5f, 60.0f, 0.0f, DIORAMA_ANCHOR_BACK, 0.5f);
    float e = dioramaPerspEdge(&p, 0.6f, 0.5f, 0.6f, 0.6f, 0.6f);
    CHECK(near(e, 0.5f * 0.1f + 0.5f * logf(1.2f) / DIORAMA_PERSP_CUT_SCALE, 1e-5f));
}

static void testWorldLanes(void) {
    int t[TUNE_COUNT];
    for (int id = 0; id < TUNE_COUNT; id++) t[id] = tuneDefault(id);
    DioramaSettings s;
    memset(&s, 0, sizeof(s));
    dioramaSettingsFromTune(t, &s);
    CHECK(s.projection == TUNE_PROJECTION_DEF && near(s.persp, TUNE_PERSP_DEF / 100.0f, 1e-6f));
    CHECK(s.fov == (float)TUNE_FOV_DEF && near(s.ratio, TUNE_DEPTH_RATIO_DEF / 10.0f, 1e-6f));
    CHECK(s.anchor == TUNE_ANCHOR_DEF && s.size < 0.0f);
    s.fov = NAN;
    s.ratio = -1.0f;
    s.anchor = 9;
    s.projection = 7;
    s.persp = 3.0f;
    dioramaSettingsClamp(&s);
    CHECK(s.fov == (float)TUNE_FOV_DEF && near(s.ratio, TUNE_DEPTH_RATIO_DEF / 10.0f, 1e-6f));
    CHECK(s.anchor == DIORAMA_ANCHOR_BACK && s.projection == DIORAMA_PROJ_RELIEF && s.persp == 1.0f);
    // Greying: the World page only in the diorama; the anchor only with the
    // learned range; the relief's depth not at full perspective
    t[TUNE_VIEW] = 1;
    CHECK(tuneLive(TUNE_PROJECTION, t, 1) && !tuneLive(TUNE_PROJECTION, t, 0));
    CHECK(tuneLive(TUNE_ANCHOR, t, 1));
    CHECK(!tuneLive(TUNE_RELIEF, t, 1) && tuneLiveNeeds(TUNE_RELIEF, t, 1) == TUNE_PERSP);
    t[TUNE_PERSP] = 50;
    CHECK(tuneLive(TUNE_RELIEF, t, 1));
    t[TUNE_RANGE_MODE] = RANGE_MODE_NORMALIZED;
    CHECK(!tuneLive(TUNE_ANCHOR, t, 1) && tuneLiveNeeds(TUNE_ANCHOR, t, 1) == TUNE_RANGE_MODE);
    t[TUNE_PROJECTION] = DIORAMA_PROJ_RELIEF;
    CHECK(!tuneLive(TUNE_FOV, t, 1) && tuneLiveNeeds(TUNE_FOV, t, 1) == TUNE_PROJECTION);
    CHECK(!tuneLive(TUNE_DEPTH_RATIO, t, 1) && tuneLive(TUNE_RELIEF, t, 1));
    t[TUNE_RANGE_MODE] = RANGE_MODE_LEARNED;
    t[TUNE_ANCHOR] = DIORAMA_ANCHOR_CAMERA;
    CHECK(tuneLive(TUNE_DEPTH_RATIO, t, 1));
    // Their lanes: whole steps, the page in order
    CHECK(tuneIdAt(4, 0) == TUNE_PROJECTION
          && tuneIdAt(4, TUNE_STEADY_EXTRA_FIRST - TUNE_PAGE4_FIRST - 1) == TUNE_ANCHOR);
    // Round 11's five rows after them, appended to the ids
    CHECK(tuneIdAt(4, TUNE_STEADY_EXTRA_FIRST - TUNE_PAGE4_FIRST) == TUNE_DISTANCE);
    CHECK(tuneIdAt(4, tunePageRows(4) - 1) == TUNE_POINTER_DIST);
    CHECK(tuneIdAt(4, tunePageRows(4)) == -1 && tunePageRows(4) <= TUNE_PAGE_ROWS);
    CHECK(tuneOff(TUNE_PROJECTION) == DIORAMA_PROJ_RELIEF && tuneOff(TUNE_ANCHOR) == 0);
    // The box: a frustum, its front the given scale of its back
    float lines[72];
    dioramaFrustumLines(-0.4f, 1.0f, 0.3f, 0.2f, lines);
    for (int i = 0; i < 24; i++) {
        float z = lines[i * 3 + 2], x = fabsf(lines[i * 3]);
        CHECK((z == -0.4f && x == 0.5f) || (z == 0.3f && near(x, 0.1f, 1e-7f)));
    }
}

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

// Round 11: the grid prefilter averages over the cell, and is the plain read
// at 0
static void testSampleCell(void) {
    enum { W = 64, H = 36 };
    static float map[W * H];
    for (int i = 0; i < W * H; i++) {
        map[i] = 0.5f;
    }
    CHECK_NEAR(dioramaSampleCell(map, W, H, 0.3f, 0.6f, 0.05f, 0.08f, 1.0f), 0.5f, 1e-6);
    // Alternating texels (pixel noise): one read sees one of them, the cell
    // average their mean
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            map[y * W + x] = ((x + y) & 1) ? 1.0f : 0.0f;
        }
    }
    float u = (10.0f + 0.5f) / W, v = (7.0f + 0.5f) / H;
    CHECK_NEAR(dioramaSampleCell(map, W, H, u, v, 0.05f, 0.08f, 0.0f),
               dioramaSampleDepth(map, W, H, u, v), 1e-7);
    CHECK(fabsf(dioramaSampleDepth(map, W, H, u, v) - 0.5f) > 0.4f);
    CHECK(fabsf(dioramaSampleCell(map, W, H, u, v, 4.0f / W, 4.0f / H, 1.0f) - 0.5f) < 0.12f);
    // The vertex: same place at filter 0, the averaged depth with it
    DioramaPersp p;
    dioramaPerspNone(&p);
    float a[3], b[3], ea, eb;
    dioramaVertexPersp(map, W, H, 16, 9, 5, 4, 1.0f, 0.3f, 0.5f, &p, a, &ea);
    dioramaVertexPerspF(map, W, H, 16, 9, 5, 4, 1.0f, 0.3f, 0.5f, 0.0f, &p, b, &eb);
    CHECK(a[2] == b[2] && ea == eb);
    dioramaVertexPerspF(map, W, H, 16, 9, 5, 4, 1.0f, 0.3f, 0.5f, 1.0f, &p, b, &eb);
    CHECK(ea == eb);
    CHECK(fabsf(b[2]) < 0.3f * 0.15f);
}

// Round 11: Abstand. The anchor's front, the offset that puts it at the
// distance from the eyes, the true size and the held follow
static void testDistance(void) {
    DioramaPersp p;
    // The relief: Back's front is the nearest point, as dioramaPerspFrontZ
    dioramaPerspNone(&p);
    CHECK_NEAR(dioramaPerspAnchorZ(&p, 0.3f, 0.5f), dioramaPerspFrontZ(&p, 0.3f, 0.5f), 1e-6);
    // The learned range's perspective with the camera anchor: the front is
    // the camera, the frustum's tip, the screen plane's zr times K in front
    dioramaPerspDistances(RANGE_MODE_LEARNED, RANGE_SCALE_DISPARITY, 0.0f, 1.0f, 0.25f, 0.0f, 0.0f,
                          6.0f, &p);
    dioramaPerspFinish(&p, DIORAMA_PROJ_PERSPECTIVE, 1.0f, 60.0f, -1.0f, DIORAMA_ANCHOR_CAMERA,
                       0.5f);
    float planeR = p.farR - 0.5f * (p.farR - p.frontR);
    CHECK_NEAR(p.frontR, 0.0f, 1e-7);
    CHECK_NEAR(dioramaPerspAnchorZ(&p, 0.3f, 0.5f), planeR / (p.tanW * p.refR), 1e-5);
    // Back: the nearest point (zr 1), which is FrontZ
    dioramaPerspFinish(&p, DIORAMA_PROJ_PERSPECTIVE, 1.0f, 60.0f, -1.0f, DIORAMA_ANCHOR_BACK, 0.5f);
    CHECK_NEAR(dioramaPerspAnchorZ(&p, 0.3f, 0.5f), dioramaPerspFrontZ(&p, 0.3f, 0.5f), 1e-6);
    // The offset: eyes 2 m in front of the plane, a front 0.15 widths of a
    // 1.2 m picture out, wanted 1 m from the eyes: 2 - 1 - 0.18 = 0.82
    CHECK_NEAR(dioramaPlaceOffset(2.0f, 1.0f, 0.15f, 1.2f), 0.82f, 1e-6);
    // Then the front stands exactly the distance from the eyes
    float off = dioramaPlaceOffset(2.0f, 1.0f, 0.15f, 1.2f);
    CHECK_NEAR(2.0f - (off + 0.15f * 1.2f), 1.0f, 1e-6);
    // 0 m: the front at the eyes
    off = dioramaPlaceOffset(2.0f, 0.0f, 0.15f, 1.2f);
    CHECK_NEAR(2.0f - (off + 0.15f * 1.2f), 0.0f, 1e-6);
    // True size: the size plane is tanW * refR nearest distances wide
    CHECK_NEAR(dioramaTrueWidth(&p, 2.0f), 2.0f * p.tanW * p.refR, 1e-5);
    DioramaPersp none;
    dioramaPerspNone(&none);
    CHECK(dioramaTrueWidth(&none, 2.0f) == 0.0f);
    CHECK_NEAR(dioramaPlaceWidth(1.0f, 4.0f, 0.5f), 2.0f, 1e-5);
    CHECK_NEAR(dioramaPlaceWidth(1.0f, 4.0f, 0.0f), 1.0f, 1e-6);
    CHECK_NEAR(dioramaPlaceWidth(1.0f, 4.0f, 1.0f), 4.0f, 1e-5);
    CHECK_NEAR(dioramaPlaceWidth(1.0f, 0.0f, 1.0f), 1.0f, 1e-6);
    // The follow: at once on a reset, 90 % after the follow time, never past
    // the target, and a held target stays put
    DioramaHold h;
    memset(&h, 0, sizeof(h));
    dioramaHoldStep(&h, 0.5f, 1.0f, 0.0f, 0.6f, 1);
    CHECK_NEAR(h.off, 0.5f, 1e-7);
    CHECK_NEAR(dioramaHoldWidth(&h), 1.0f, 1e-6);
    float maxOff = 0.5f;
    int at90 = -1;
    for (int i = 0; i < 180; i++) {
        dioramaHoldStep(&h, 1.5f, 2.0f, 1.0f / 90.0f, 0.6f, 0);
        maxOff = h.off > maxOff ? h.off : maxOff;
        if (at90 < 0 && h.off >= 0.5f + 0.9f * 1.0f) {
            at90 = i + 1;
        }
    }
    CHECK(at90 > 0 && fabsf(at90 / 90.0f - 0.6f) < 0.05f);
    CHECK(maxOff <= 1.5f + 1e-4f);
    CHECK_NEAR(h.off, 1.5f, 1e-3);
    CHECK_NEAR(dioramaHoldWidth(&h), 2.0f, 1e-2);
    // No jump: one display frame moves it a little only
    dioramaHoldStep(&h, 3.0f, 2.0f, 1.0f / 90.0f, 0.6f, 0);
    CHECK(h.off - 1.5f < 0.01f);
    // A follow time of 0 is at once; a long frame does not ring
    dioramaHoldStep(&h, -1.0f, 1.0f, 1.0f / 90.0f, 0.0f, 0);
    CHECK_NEAR(h.off, -1.0f, 1e-7);
    dioramaHoldStep(&h, 0.0f, 1.0f, 2.0f, 0.1f, 0);
    CHECK(h.off <= 1e-4f && h.off > -1.0f);
    // The lanes reach the settings
    int tune[TUNE_COUNT];
    for (int i = 0; i < TUNE_COUNT; i++) {
        tune[i] = tuneDefault(i);
    }
    DioramaSettings s;
    tune[TUNE_DISTANCE] = 0;
    tune[TUNE_UI_PLACE] = UI_PLACE_HAND;
    dioramaSettingsFromTune(tune, &s);
    CHECK(s.distance == 0.0f && s.uiPlace == UI_PLACE_HAND);
    CHECK_NEAR(s.pointerDist, TUNE_POINTER_DIST_DEF / 100.0f, 1e-6);
    tune[TUNE_DISTANCE] = -10;
    dioramaSettingsFromTune(tune, &s);
    CHECK(s.distance < 0.0f);
    CHECK(tuneOff(TUNE_DISTANCE) < 0 && tuneOff(TUNE_UI_PLACE) == UI_PLACE_PICTURE);
    // True size waits on the learned range and the distance
    tune[TUNE_RANGE_MODE] = RANGE_MODE_LEARNED;
    CHECK(tuneLiveNeeds(TUNE_TRUE_SCALE, tune, 1) == TUNE_DISTANCE);
    tune[TUNE_DISTANCE] = 100;
    CHECK(tuneLive(TUNE_TRUE_SCALE, tune, 1));
    tune[TUNE_RANGE_MODE] = RANGE_MODE_NORMALIZED;
    CHECK(tuneLiveNeeds(TUNE_TRUE_SCALE, tune, 1) == TUNE_RANGE_MODE);
    CHECK(tuneLive(TUNE_POINTER_DIST, tune, 1));
    tune[TUNE_UI_PLACE] = UI_PLACE_PICTURE;
    CHECK(tuneLiveNeeds(TUNE_POINTER_DIST, tune, 1) == TUNE_UI_PLACE);
}

// Round 15: the layer's frame, held. It looks from the eyes at the box, a
// turn of the head is not in it at all, a small move of the eyes keeps the
// orientation and the field of view, a larger one takes them anew.
static XrVector3f qrot(XrQuaternionf q, XrVector3f v) {
    XrVector3f u = { q.x, q.y, q.z };
    XrVector3f c1 = { u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x };
    XrVector3f c2 = { u.y * c1.z - u.z * c1.y, u.z * c1.x - u.x * c1.z, u.x * c1.y - u.y * c1.x };
    return (XrVector3f){ v.x + 2.0f * (q.w * c1.x + c2.x), v.y + 2.0f * (q.w * c1.y + c2.y),
                         v.z + 2.0f * (q.w * c1.z + c2.z) };
}

static void testHeldFrame(void) {
    XrVector3f eye = { -0.03f, 1.4f, 0.0f };
    XrVector3f centre = { 0.2f, 1.1f, -1.6f };
    XrVector3f up = { 0.0f, 0.675f, 0.0f }, right = { 1.2f, 0.0f, 0.0f };
    XrQuaternionf q = dioramaFacing(eye, centre, up, right);
    CHECK_NEAR(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w, 1.0f, 1e-5);
    // Ahead is the way to the box, the frame's right is level, its up is up
    XrVector3f ahead = qrot(q, (XrVector3f){ 0.0f, 0.0f, -1.0f });
    float dx = centre.x - eye.x, dy = centre.y - eye.y, dz = centre.z - eye.z;
    float len = sqrtf(dx * dx + dy * dy + dz * dz);
    CHECK_NEAR(ahead.x, dx / len, 1e-5);
    CHECK_NEAR(ahead.y, dy / len, 1e-5);
    CHECK_NEAR(ahead.z, dz / len, 1e-5);
    CHECK_NEAR(qrot(q, (XrVector3f){ 1.0f, 0.0f, 0.0f }).y, 0.0f, 1e-5);
    CHECK(qrot(q, (XrVector3f){ 0.0f, 1.0f, 0.0f }).y > 0.9f);
    // Held for the same eyes and for a sway of a centimetre, not for a step
    CHECK(dioramaFacingHolds(q, eye, centre, DIORAMA_FACE_SLACK));
    CHECK(dioramaFacingHolds(q, (XrVector3f){ eye.x + 0.01f, eye.y, eye.z + 0.01f }, centre,
                             DIORAMA_FACE_SLACK));
    CHECK(!dioramaFacingHolds(q, (XrVector3f){ eye.x + 0.4f, eye.y, eye.z }, centre,
                              DIORAMA_FACE_SLACK));
    // Looking straight down the picture's up still gives a rotation
    XrQuaternionf down = dioramaFacing((XrVector3f){ 0.2f, 3.0f, -1.6f }, centre, up, right);
    CHECK_NEAR(down.x * down.x + down.y * down.y + down.z * down.z + down.w * down.w, 1.0f, 1e-5);
    CHECK_NEAR(qrot(down, (XrVector3f){ 0.0f, 0.0f, -1.0f }).y, -1.0f, 1e-5);
    CHECK_NEAR(qrot(down, (XrVector3f){ 1.0f, 0.0f, 0.0f }).x, 1.0f, 1e-5);

    // The field of view in that frame: the fit holds between the least and
    // the most margin, through a sway of two millimetres, and no longer once
    // the eye has moved five centimetres
    XrPosef pose = { { 0, 0, 0, 1 }, { centre.x, centre.y, centre.z } };
    float m[16];
    dioramaModelMatrix(pose, 1.2f, 0.675f, m);
    const XrFovf wide = { -DIORAMA_FACE_HALF_FOV, DIORAMA_FACE_HALF_FOV, DIORAMA_FACE_HALF_FOV,
                          -DIORAMA_FACE_HALF_FOV };
    XrPosef at = { q, eye };
    XrFovf fit, inner, outer;
    CHECK(dioramaTightFov(m, at, wide, -0.15f, 0.15f, DIORAMA_FOV_MARGIN_FIT, &fit));
    CHECK(dioramaTightFov(m, at, wide, -0.15f, 0.15f, DIORAMA_FOV_MARGIN_IN, &inner));
    CHECK(dioramaTightFov(m, at, wide, -0.15f, 0.15f, DIORAMA_FOV_MARGIN_OUT, &outer));
    CHECK(dioramaFovHolds(fit, inner, outer));
    XrPosef sway = { q, { eye.x + 0.002f, eye.y - 0.002f, eye.z + 0.002f } };
    CHECK(dioramaTightFov(m, sway, wide, -0.15f, 0.15f, DIORAMA_FOV_MARGIN_IN, &inner));
    CHECK(dioramaTightFov(m, sway, wide, -0.15f, 0.15f, DIORAMA_FOV_MARGIN_OUT, &outer));
    CHECK(dioramaFovHolds(fit, inner, outer));
    XrPosef moved = { q, { eye.x + 0.05f, eye.y, eye.z } };
    CHECK(dioramaTightFov(m, moved, wide, -0.15f, 0.15f, DIORAMA_FOV_MARGIN_IN, &inner));
    CHECK(dioramaTightFov(m, moved, wide, -0.15f, 0.15f, DIORAMA_FOV_MARGIN_OUT, &outer));
    CHECK(!dioramaFovHolds(fit, inner, outer));
    // The quad for that picture: seen from the eye it fills exactly the
    // field of view it was drawn with, at the plane's distance
    float plane = dioramaBoxPlane(m, at, -0.15f, 0.15f);
    CHECK(plane > 1.4f && plane < 1.9f);
    XrPosef quadPose;
    float quadW, quadH;
    dioramaQuadFor(at, fit, plane, &quadPose, &quadW, &quadH);
    for (int corner = 0; corner < 4; corner++) {
        XrVector3f local = { (corner & 1) ? 0.5f * quadW : -0.5f * quadW,
                             (corner & 2) ? 0.5f * quadH : -0.5f * quadH, 0.0f };
        XrVector3f w = qrot(quadPose.orientation, local);
        XrVector3f d = { w.x + quadPose.position.x - eye.x, w.y + quadPose.position.y - eye.y,
                         w.z + quadPose.position.z - eye.z };
        XrQuaternionf inv = { -q.x, -q.y, -q.z, q.w };
        XrVector3f e = qrot(inv, d);
        CHECK_NEAR(-e.z, plane, 1e-4);
        CHECK_NEAR(e.x / -e.z, tanf((corner & 1) ? fit.angleRight : fit.angleLeft), 1e-4);
        CHECK_NEAR(e.y / -e.z, tanf((corner & 2) ? fit.angleUp : fit.angleDown), 1e-4);
    }
    // The plane is between the nearest and the farthest corner, nearer the
    // nearest, and there is none with a corner behind the eye
    XrPosef inside = { q, { centre.x, centre.y, centre.z } };
    CHECK(dioramaBoxPlane(m, inside, -0.15f, 0.15f) == 0.0f);
    // A field of view too large for the box is let go as well
    XrFovf loose = { fit.angleLeft - 0.2f, fit.angleRight + 0.2f, fit.angleUp + 0.2f,
                     fit.angleDown - 0.2f };
    CHECK(dioramaTightFov(m, at, wide, -0.15f, 0.15f, DIORAMA_FOV_MARGIN_IN, &inner));
    CHECK(dioramaTightFov(m, at, wide, -0.15f, 0.15f, DIORAMA_FOV_MARGIN_OUT, &outer));
    CHECK(!dioramaFovHolds(loose, inner, outer));
}

// Round 16: the last picture once more for a head at rest, never twice
// running
static void testPictureRate(void) {
    const int64_t hz120 = 8333333, hz90 = 11111111, hz72 = 13888888;
    // The picture of the refresh before may be shown again, an older one not
    CHECK(dioramaShowAgain(hz120, hz120) == 1);
    CHECK(dioramaShowAgain(2 * hz120, hz120) == 0);
    CHECK(dioramaShowAgain(3 * hz120, hz120) == 0);
    CHECK(dioramaShowAgain(hz90, hz90) == 1);
    CHECK(dioramaShowAgain(2 * hz90, hz90) == 0);
    CHECK(dioramaShowAgain(hz72, hz72) == 1);
    // A display that calls itself 119.88, a predicted time a little off
    CHECK(dioramaShowAgain(8341675, 8341675) == 1);
    CHECK(dioramaShowAgain(hz120 + 900000, hz120) == 1);
    CHECK(dioramaShowAgain(2 * hz120 - 900000, hz120) == 0);
    // Nothing drawn yet, no period known
    CHECK(dioramaShowAgain(0, hz120) == 0);
    CHECK(dioramaShowAgain(-hz120, hz120) == 0);
    CHECK(dioramaShowAgain(hz120, 0) == 0);
    // Over a run of refreshes with nothing new: every second one draws
    int drawn = 0;
    int64_t since = 0;
    for (int i = 0; i < 120; i++) {
        if (dioramaShowAgain(since, hz120)) {
            since += hz120;
        }
        else {
            drawn++;
            since = hz120;
        }
    }
    CHECK(drawn == 60);
    // 60 frames a second on 90 Hz, a new frame on two refreshes of three:
    // those two draw, the third shows the second's again
    drawn = 0;
    since = 0;
    for (int i = 0; i < 90; i++) {
        int newFrame = i % 3 != 2;
        if (!newFrame && dioramaShowAgain(since, hz90)) {
            since += hz90;
        }
        else {
            drawn++;
            since = hz90;
        }
    }
    CHECK(drawn == 60);

    // Only for eyes at rest: a box 1 m wide and 0.3 m deep, 2 m off. Its
    // corners are 1.85 and 2.15 m down the eye's view.
    float m[16];
    XrPosef pose = { { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, -2.0f } };
    dioramaModelMatrix(pose, 1.0f, 0.5625f, m);
    XrPosef eye = { { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 0.0f } };
    float spread = dioramaBoxSpread(m, eye, -0.15f, 0.15f);
    CHECK_NEAR(spread, 0.5f * (1.0f / 1.85f - 1.0f / 2.15f), 1e-5);
    // The plane is where both ends are that far off, in inverse distance
    float plane = dioramaBoxPlane(m, eye, -0.15f, 0.15f);
    CHECK_NEAR(1.0f / 1.85f - 1.0f / plane, spread, 1e-5);
    CHECK_NEAR(1.0f / plane - 1.0f / 2.15f, spread, 1e-5);
    // An eye moved sideways by 1 mm: the nearest corner's direction against
    // the plane's point behind it, in a picture of 2000 pixels to a tangent
    // of 1, is the error said
    XrVector3f moved = { 0.001f, 0.0f, 0.0f };
    float err = dioramaAgainError(moved, eye.position, spread, 2000.0f);
    CHECK_NEAR(err, 2000.0f * (0.001f / 1.85f - 0.001f / plane), 1e-4);
    // A head at rest (1 cm a second, a refresh of 120 Hz) is far under the
    // limit, a quick move (1 m a second) over it
    XrVector3f rest = { 0.01f / 120.0f, 0.0f, 0.0f }, quick = { 1.0f / 120.0f, 0.0f, 0.0f };
    CHECK(dioramaAgainError(rest, eye.position, spread, 2000.0f) < 0.1f * DIORAMA_AGAIN_MAX_PX);
    CHECK(dioramaAgainError(quick, eye.position, spread, 2000.0f) > DIORAMA_AGAIN_MAX_PX);
    // Inside the box there is no plane and no showing again
    XrPosef inside = { { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, -2.0f } };
    CHECK(dioramaBoxSpread(m, inside, -0.15f, 0.15f) == 0.0f);
}

// Round 17: the box the quads are fitted round is the one drawn. With the
// perspective it is a frustum (the far face backScale wide, the nearest
// frontScale); round 15/16 took the far width at both ends, so the nearest
// face (the whole stream) got 1/backScale of the pixels asked for.
static void testFrustumBox(void) {
    // The camera at the eyes (anchor Camera, Abstand 0): from there every
    // face of the frustum takes the same angle, 60 degrees across
    const float width = 1.96f, height = 1.1025f;
    const float tanW = 2.0f * tanf(30.0f * 3.14159265f / 180.0f);
    XrPosef pose = { { 0, 0, 0, 1 }, { 0.0f, 1.6f, 0.0f } };
    float m[16];
    dioramaModelMatrix(pose, width, height, m);
    const XrFovf wide = { -DIORAMA_FACE_HALF_FOV, DIORAMA_FACE_HALF_FOV, DIORAMA_FACE_HALF_FOV,
                          -DIORAMA_FACE_HALF_FOV };
    const XrFovf view = { -0.9f, 0.77f, 0.8f, -0.9f };
    XrPosef eye = { { 0, 0, 0, 1 }, { 0.0f, 1.6f, 0.0f } };
    int pixelsAt1 = 0;
    for (float back = 1.0f; back <= 8.0f; back += 0.5f) {
        // Nearest at 1/tanW widths, the far face back times as far and wide
        DioramaBox box = dioramaBoxOf(-back / tanW, back, -1.0f / tanW, 1.0f);
        float front = dioramaFaceTanW(m, eye, &box, 1);
        float far = dioramaFaceTanW(m, eye, &box, 0);
        CHECK_NEAR(front, tanW, 1e-3);
        CHECK_NEAR(far, tanW, 1e-3);
        CHECK_NEAR(dioramaPictureTanW(m, eye, &box), tanW, 1e-3);
        XrFovf fov;
        CHECK(dioramaTightFovBox(m, eye, wide, &box, DIORAMA_FOV_MARGIN_FIT, &fov));
        float fovTanW = tanf(fov.angleRight) - tanf(fov.angleLeft);
        CHECK_NEAR(fovTanW, tanW * (1.0f + 2.0f * DIORAMA_FOV_MARGIN_FIT), 1e-3);
        // The pixels the nearest face gets do not depend on the far plane
        int w, h;
        dioramaRenderSize(fov, view, 2064, dioramaPictureTanW(m, eye, &box), 2560, 1.0f, 2.0f,
                          2560, 2560, &w, &h);
        int frontPx = (int)((float)w * front / fovTanW + 0.5f);
        if (back == 1.0f) {
            pixelsAt1 = frontPx;
        }
        CHECK(abs(frontPx - pixelsAt1) <= 2);
        // Round 16's box: the model widened by back, the nearest face too.
        // Its view is back times wider (to the face frame's own limit) and
        // the nearest face's pixels fall with it - the owner's report
        float wideM[16];
        memcpy(wideM, m, sizeof(wideM));
        for (int k = 0; k < 3; k++) {
            wideM[k] *= back;
            wideM[4 + k] *= back;
        }
        XrFovf oldFov;
        CHECK(dioramaTightFov(wideM, eye, wide, box.zBack, box.zFront, DIORAMA_FOV_MARGIN_FIT,
                              &oldFov));
        float oldTanW = tanf(oldFov.angleRight) - tanf(oldFov.angleLeft);
        int ow, oh;
        dioramaRenderSize(oldFov, view, 2064, oldTanW / (1.0f + 2.0f * DIORAMA_FOV_MARGIN_FIT),
                          2560, 1.0f, 2.0f, 2560, 2560, &ow, &oh);
        int oldPx = (int)((float)ow * front / oldTanW + 0.5f);
        if (back >= 3.0f) {
            CHECK(oldPx * 2 < frontPx);
        }
        if (back == 5.5f) {
            printf("diorama frustum: far plane 5.5x the nearest, the nearest face gets %d px of a "
                   "2560 stream (round 16's box: %d)\n", frontPx, oldPx);
        }
    }
    // The relief's cuboid (scales 1) is the box round 16 measured
    XrPosef at = { { 0, 0, 0, 1 }, { -0.03f, 1.5f, 1.8f } };
    DioramaBox cuboid = dioramaBoxOf(-0.3f, 1.0f, 0.0f, 1.0f);
    XrFovf a, b;
    CHECK(dioramaTightFovBox(m, at, wide, &cuboid, 0.03f, &a));
    CHECK(dioramaTightFov(m, at, wide, -0.3f, 0.0f, 0.03f, &b));
    CHECK(memcmp(&a, &b, sizeof(a)) == 0);
    CHECK(dioramaBoxPlaneBox(m, at, &cuboid) == dioramaBoxPlane(m, at, -0.3f, 0.0f));
    CHECK(dioramaBoxSpreadBox(m, at, &cuboid) == dioramaBoxSpread(m, at, -0.3f, 0.0f));
    // Every corner of the frustum inside its tight view, seen from aside
    DioramaBox fr = dioramaBoxOf(-4.0f / tanW, 4.0f, -1.0f / tanW, 1.0f);
    XrPosef aside = { { 0, 0, 0, 1 }, { 0.3f, 1.7f, 0.2f } };
    XrFovf t;
    CHECK(dioramaTightFovBox(m, aside, wide, &fr, 0.0f, &t));
    for (int i = 0; i < 8; i++) {
        XrVector3f c = dioramaBoxCorner(m, &fr, i);
        float ex = c.x - aside.position.x, ey = c.y - aside.position.y, ez = c.z - aside.position.z;
        CHECK(ex / -ez >= tanf(t.angleLeft) - 1e-4f && ex / -ez <= tanf(t.angleRight) + 1e-4f);
        CHECK(ey / -ez >= tanf(t.angleDown) - 1e-4f && ey / -ez <= tanf(t.angleUp) + 1e-4f);
    }
    // A face reaching behind the eye has no width
    DioramaBox atEyes = dioramaBoxOf(-0.3f, 1.0f, 0.0f, 1.0f);
    CHECK(dioramaFaceTanW(m, eye, &atEyes, 1) == 0.0f);
    CHECK(dioramaPictureTanW(m, eye, &atEyes) > 0.0f);
}

// Round 17: a quad only where the eye stands clearly in front of it, and the
// held rectangle and plane follow a real change at once, not a sway
static void testQuadGuards(void) {
    XrPosef eye = { { 0, 0, 0, 1 }, { 0.0f, 1.6f, 0.0f } };
    XrFovf fov = { -0.5f, 0.5f, 0.3f, -0.3f };
    XrPosef quad;
    float w, h;
    dioramaQuadFor(eye, fov, 1.5f, &quad, &w, &h);
    CHECK(dioramaQuadClear(quad, eye.position, 1.5f));
    // An eye that has leant through it, or a quad hung centimetres off the
    // eye (the relief's front at the eyes: nearest 1 cm, farthest 60 cm)
    CHECK(!dioramaQuadClear(quad, (XrVector3f){ 0.0f, 1.6f, -1.4f }, 1.5f));
    float nearPlane = 2.0f * 0.01f * 0.6f / 0.61f;
    dioramaQuadFor(eye, fov, nearPlane, &quad, &w, &h);
    CHECK(!dioramaQuadClear(quad, eye.position, nearPlane));
    // That box: its nearest corner centimetres from the eye
    float m[16];
    XrPosef pose = { { 0, 0, 0, 1 }, { 0.0f, 1.6f, -0.01f } };
    dioramaModelMatrix(pose, 1.96f, 1.1f, m);
    DioramaBox box = dioramaBoxOf(-0.3f, 1.0f, 0.0f, 1.0f);
    CHECK_NEAR(dioramaBoxNearest(m, eye, &box), 0.01f, 1e-4);
    CHECK(dioramaBoxPlaneBox(m, eye, &box) < DIORAMA_QUAD_MIN_M);
    // Size: a sway of 2 % keeps the rectangle, a new stream size (2560 to
    // 1920) or a resolution step of 10 % takes it anew
    CHECK(dioramaHeldSizeHolds(2000, 1200, 2030, 1190));
    CHECK(!dioramaHeldSizeHolds(2000, 1200, 1500, 900));
    CHECK(!dioramaHeldSizeHolds(2000, 1200, 1800, 1080));
    CHECK(!dioramaHeldSizeHolds(0, 0, 2000, 1200));
    // Plane: within 10 % held, a box twice as deep hangs it anew
    CHECK(dioramaPlaneHolds(2.0f, 2.1f));
    CHECK(!dioramaPlaneHolds(2.0f, 3.0f));
    CHECK(!dioramaPlaneHolds(0.0f, 2.0f));
}

// Round 18: the flat screen that stands for the diorama
static void testRealScreen(void) {
    DioramaPersp p;
    dioramaPerspNone(&p);
    RealScreen r;
    // No relief: the placed picture itself, no depth in it
    CHECK(dioramaRealScreen(&p, 0.0f, 0.5f, 3.0f, 2.0f, 0.063f, &r));
    CHECK(near(r.dist, 2.0f, 1e-4f) && near(r.width, 3.0f, 1e-4f) && near(r.sep, 0.0f, 1e-6f));
    // A relief 0.6 m deep about a plane 2 m off: 1.7 to 2.3 m
    CHECK(dioramaRealScreen(&p, 0.2f, 0.5f, 3.0f, 2.0f, 0.063f, &r));
    CHECK(near(r.dist, 2.0f, 1e-3f) && near(r.width, 3.0f, 1e-3f));
    // The warp's shift between the eyes on the screen, in metres, is the one
    // of a point at that distance: ipd (dist / z - 1)
    float shiftNear = 2.0f * r.sep * (1.0f - r.conv) * r.width;
    float shiftFar = 2.0f * r.sep * (0.0f - r.conv) * r.width;
    CHECK(near(shiftNear, 0.063f * (2.0f / 1.7f - 1.0f), 2e-4f));
    CHECK(near(shiftFar, 0.063f * (2.0f / 2.3f - 1.0f), 2e-4f));
    // Too close for a flat screen: moved out, the same angle and the same depth
    RealScreen c;
    CHECK(dioramaRealScreen(&p, 0.2f, 0.5f, 0.75f, 0.5f, 0.063f, &c));
    CHECK(near(c.dist, REAL_SCREEN_MIN_M, 1e-4f) && near(c.width / c.dist, 1.5f, 1e-3f));
    // Nearest at the eyes: a shift with an end; behind them: no screen
    CHECK(dioramaRealScreen(&p, 1.2f, 0.5f, 3.0f, 1.0f, 0.063f, &c));
    CHECK(c.sep <= REAL_SCREEN_SEP_MAX && c.conv >= 0.0f && c.conv <= 1.0f);
    CHECK(!dioramaRealScreen(&p, 0.2f, 0.5f, 3.0f, -1.0f, 0.063f, &c));
}

int main(void) {
    testRealScreen();
    testFrustumBox();
    testQuadGuards();
    testPictureRate();
    testHeldFrame();
    testSampleCell();
    testDistance();
    testGridFollowsTheMap();
    testTrianglesCoverTheGrid();
    testCurveAndRelief();
    testCutOnlyAcrossSteps();
    testSampleLikeGl();
    testPlacement();
    testBox();
    testSettingsClamp();
    testFlatAtReliefZero();
    testTightFov();
    testTune();
    testPerspZeroIsTheRelief();
    testPerspDistances();
    testUnprojection();
    testAnchor();
    testPerspCut();
    testWorldLanes();
    testGridBuildTime();
    return checksDone("xr_diorama");
}
