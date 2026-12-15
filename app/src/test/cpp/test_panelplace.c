// Round 9: the settings panel's and the stats' placement, tethered or free,
// its round trip through the stored floats, the default places beside the
// picture and the handle and pin zones
#include <string.h>

#include "check.h"
#include "xr_panelplace.h"

static XrPosef pose(float x, float y, float z, Vec3 axis, float angle) {
    XrPosef p;
    p.orientation = axisAngleQuat(axis, angle);
    p.position.x = x;
    p.position.y = y;
    p.position.z = z;
    return p;
}

static void checkPose(XrPosef a, XrPosef b) {
    CHECK_NEAR(a.position.x, b.position.x, 1e-4);
    CHECK_NEAR(a.position.y, b.position.y, 1e-4);
    CHECK_NEAR(a.position.z, b.position.z, 1e-4);
    float dot = a.orientation.x * b.orientation.x + a.orientation.y * b.orientation.y
            + a.orientation.z * b.orientation.z + a.orientation.w * b.orientation.w;
    CHECK_NEAR(fabsf(dot), 1.0, 1e-4);
}

static void testDefaultsBesideThePicture(void) {
    // A 2 m picture: the settings panel's inner edge a gap right of its right
    // edge, the stats' a gap left of its left edge, both clear of it
    float W = 2.0f, H = 1.125f, w = 0.6f, h = 0.5f;
    XrPosef cog = panelDefaultLocal(PANEL_COG, W, H, w, h);
    XrPosef st = panelDefaultLocal(PANEL_STATS, W, H, w, h);
    Vec3 left = { -w * 0.5f, 0, 0 };
    Vec3 right = { w * 0.5f, 0, 0 };
    Vec3 cogInner = quatRotate(cog.orientation, left);
    Vec3 stInner = quatRotate(st.orientation, right);
    CHECK_NEAR(cog.position.x + cogInner.x, W * 0.5f + W * PANEL_SIDE_GAP_FRAC, 1e-4);
    CHECK_NEAR(st.position.x + stInner.x, -(W * 0.5f + W * PANEL_SIDE_GAP_FRAC), 1e-4);
    // Inner edges at the picture's depth (plus the small lift), outer ones
    // nearer the viewer
    CHECK(fabsf(cog.position.z + cogInner.z - 0.02f) < 1e-4);
    Vec3 cogOuter = quatRotate(cog.orientation, right);
    CHECK(cog.position.z + cogOuter.z > 0.1f);
    // Faces turned towards the middle: the right panel's normal points left
    Vec3 fwd = { 0, 0, 1 };
    CHECK(quatRotate(cog.orientation, fwd).x < -0.2f);
    CHECK(quatRotate(st.orientation, fwd).x > 0.2f);
    // Top aligned with the picture
    CHECK_NEAR(cog.position.y + h * 0.5f, H * 0.5f, 1e-5);
}

static void testTetheredFollows(void) {
    Vec3 up = { 0, 1, 0 };
    PanelPlace p;
    panelPlaceReset(&p);
    XrPosef screen = pose(0, 1.2f, -2.0f, up, 0.0f);
    XrPosef local = panelDefaultLocal(PANEL_COG, 2.0f, 1.1f, 0.6f, 0.5f);
    float width = 0;
    XrPosef at = panelPlacePose(&p, screen, local, 0.6f, &width);
    CHECK_NEAR(width, 0.6, 1e-6);
    // Grabbed and set down lower and wider: kept as an offset and a scale
    XrPosef moved = at;
    moved.position.y -= 0.3f;
    panelPlaceStore(&p, screen, moved, 0.9f, 0.6f);
    CHECK(p.tetherValid);
    CHECK_NEAR(p.scale, 1.5, 1e-5);
    // The picture turns and moves away: the panel goes with it
    XrPosef screen2 = pose(1.0f, 1.0f, -3.0f, up, 0.6f);
    XrPosef at2 = panelPlacePose(&p, screen2, local, 0.6f, &width);
    CHECK_NEAR(width, 0.9, 1e-5);
    checkPose(kbRelative(screen2, at2), kbRelative(screen, moved));
}

static void testFreeStays(void) {
    Vec3 up = { 0, 1, 0 };
    PanelPlace p;
    panelPlaceReset(&p);
    XrPosef screen = pose(0, 1.2f, -2.0f, up, 0.0f);
    XrPosef local = panelDefaultLocal(PANEL_STATS, 2.0f, 1.1f, 0.5f, 0.4f);
    float width = 0;
    XrPosef at = panelPlacePose(&p, screen, local, 0.5f, &width);
    // Switching to free does not move it
    panelPlaceSetMode(&p, KB_PLACE_FREE, screen, at, width, 0.5f);
    XrPosef free1 = panelPlacePose(&p, screen, local, 0.5f, &width);
    checkPose(free1, at);
    // The picture moves, the free panel does not
    XrPosef screen2 = pose(2.0f, 0.5f, -1.0f, up, 1.0f);
    XrPosef free2 = panelPlacePose(&p, screen2, local, 0.5f, &width);
    checkPose(free2, at);
    CHECK_NEAR(width, 0.5, 1e-6);
    // And back to tethered keeps it where it is, as an offset from the
    // picture now
    panelPlaceSetMode(&p, KB_PLACE_TETHERED, screen2, free2, width, 0.5f);
    XrPosef back = panelPlacePose(&p, screen2, local, 0.5f, &width);
    checkPose(back, at);
}

static void testPackRoundTrip(void) {
    Vec3 tilt = { 1, 0, 0 };
    PanelPlace p, q;
    panelPlaceReset(&p);
    p.mode = KB_PLACE_FREE;
    p.tetherValid = 1;
    p.tetherLocal = pose(0.5f, -0.2f, 0.1f, tilt, 0.3f);
    p.scale = 1.3f;
    p.freeValid = 1;
    p.freePose = pose(-1.0f, 1.4f, -1.5f, tilt, -0.2f);
    p.freeWidth = 0.7f;
    float f[PANEL_PLACE_VALUES];
    panelPlacePack(&p, f);
    CHECK(panelPlaceUnpack(&q, f));
    CHECK(q.mode == KB_PLACE_FREE && q.tetherValid && q.freeValid);
    checkPose(q.tetherLocal, p.tetherLocal);
    checkPose(q.freePose, p.freePose);
    CHECK_NEAR(q.scale, 1.3, 1e-6);
    CHECK_NEAR(q.freeWidth, 0.7, 1e-6);
    // A free mode with no free pose stored comes back tethered, and nonsense
    // in the floats leaves nothing set
    f[10] = 0.0f;
    panelPlaceUnpack(&q, f);
    CHECK(q.mode == KB_PLACE_TETHERED && !q.freeValid);
    float bad[PANEL_PLACE_VALUES];
    for (int i = 0; i < PANEL_PLACE_VALUES; i++) bad[i] = NAN;
    panelPlaceUnpack(&q, bad);
    CHECK(!q.tetherValid && !q.freeValid && q.scale == 1.0f);
}

static void testParts(void) {
    CHECK(panelPart(0.5f, 0.5f, 0.6f, 0.5f) == PANEL_PART_BODY);
    // Just past the bottom right corner: the handle; bottom left: the pin
    CHECK(panelPart(1.05f, 1.05f, 0.6f, 0.5f) == PANEL_PART_HANDLE);
    CHECK(panelPart(-0.05f, 1.05f, 0.6f, 0.5f) == PANEL_PART_PIN);
    CHECK(panelPart(1.5f, 0.5f, 0.6f, 0.5f) == PANEL_PART_NONE);
    CHECK(panelPart(0.5f, -0.2f, 0.6f, 0.5f) == PANEL_PART_NONE);
}

// Round 9 test 2: the help sheet on the panel's side towards the picture,
// folded flat to it, top aligned with the panel, a gap off its inner edge
static void testHelpSheetBesideThePanel(void) {
    float W = 2.0f, H = 1.125f, w = 0.6f, h = 0.5f;
    XrPosef picture;
    memset(&picture, 0, sizeof(picture));
    picture.orientation.w = 1.0f;
    float hw = w * 0.62f, hh = hw * 0.625f;
    for (int panel = 0; panel < PANEL_COUNT; panel++) {
        XrPosef p = panelDefaultLocal(panel, W, H, w, h);
        int side = 0;
        XrPosef help = helpSheetPose(p, w, h, picture, hw, hh, &side);
        // Towards the picture: left of the settings panel, right of the stats
        CHECK(side == (panel == PANEL_COG ? -1 : 1));
        // Parallel to the picture
        checkPose(help, (XrPosef){ picture.orientation, help.position });
        // Its near edge a gap off the panel's inner edge, at its depth plus a
        // hair, and the two top aligned
        Vec3 inner = { side * (w * 0.5f + w * HELP_GAP_FRAC), h * 0.5f, 0.01f };
        Vec3 innerW = quatRotate(p.orientation, inner);
        CHECK_NEAR(help.position.x - side * hw * 0.5f, p.position.x + innerW.x, 1e-4);
        CHECK_NEAR(help.position.y + hh * 0.5f, p.position.y + innerW.y, 1e-4);
        CHECK_NEAR(help.position.z, p.position.z + innerW.z, 1e-4);
        // In front of the picture and over its edge, not out past the panel
        CHECK(help.position.z > 0.0f);
        CHECK(fabsf(help.position.x) < W * 0.5f);
        CHECK_NEAR(help.position.y + hh * 0.5f, H * 0.5f, 1e-4);
    }
    // A free panel turned well away keeps the sheet in its own plane
    Vec3 up = { 0.0f, 1.0f, 0.0f };
    XrPosef away = pose(2.5f, 0.0f, 0.5f, up, 1.4f);
    int side = 0;
    XrPosef help = helpSheetPose(away, w, h, picture, hw, hh, &side);
    checkPose(help, (XrPosef){ away.orientation, help.position });
}

int main(void) {
    testHelpSheetBesideThePanel();
    testDefaultsBesideThePicture();
    testTetheredFollows();
    testFreeStays();
    testPackRoundTrip();
    testParts();
    return checksDone("panelplace");
}
