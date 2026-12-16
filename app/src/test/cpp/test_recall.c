// Round 11 test 3: the menu button's short and long press, the picture
// fetched in front of the eyes when it is out of view, and the default places
// everything comes back to
#include <string.h>

#include "check.h"
#include "xr_panelplace.h"
#include "xr_recall.h"

#define MS 1000000LL

static XrPosef headAt(float x, float y, float z, float yaw) {
    Vec3 up = { 0.0f, 1.0f, 0.0f };
    XrPosef p;
    p.orientation = axisAngleQuat(up, yaw);
    p.position.x = x;
    p.position.y = y;
    p.position.z = z;
    return p;
}

static int run(MenuPress* m, int menu, int taken, int64_t from, int64_t to, int64_t step) {
    int got = MENU_NOTHING;
    for (int64_t t = from; t <= to; t += step) {
        int r = menuPressStep(m, menu, taken, t);
        if (r != MENU_NOTHING) {
            CHECK(got == MENU_NOTHING);
            got = r;
        }
    }
    return got;
}

static void testShortPress(void) {
    MenuPress m;
    menuPressReset(&m);
    CHECK(run(&m, 1, 0, 0, 300 * MS, 11 * MS) == MENU_NOTHING);
    CHECK(menuPressStep(&m, 0, 0, 311 * MS) == MENU_SHORT);
    // Nothing more once up
    CHECK(menuPressStep(&m, 0, 0, 322 * MS) == MENU_NOTHING);
    // Just under the long press is still short
    CHECK(run(&m, 1, 0, 1000 * MS, 1000 * MS + MENU_LONG_NS - 12 * MS, 11 * MS) == MENU_NOTHING);
    CHECK(menuPressStep(&m, 0, 0, 1000 * MS + MENU_LONG_NS) == MENU_SHORT);
}

static void testLongPressFiresWhileHeldOnce(void) {
    MenuPress m;
    menuPressReset(&m);
    // At 72 Hz it fires on the first frame at or past 0.8 s, and only once
    int64_t step = 13888889LL;
    int64_t fired = -1;
    for (int64_t t = 0; t < 2000 * MS; t += step) {
        if (menuPressStep(&m, 1, 0, t) == MENU_LONG) {
            CHECK(fired < 0);
            fired = t;
        }
    }
    CHECK(fired >= MENU_LONG_NS && fired < MENU_LONG_NS + step);
    // Its release is no short press
    CHECK(menuPressStep(&m, 0, 0, 2000 * MS) == MENU_NOTHING);
    CHECK_NEAR((double)MENU_LONG_NS / 1e9, 0.8, 1e-9);
}

static void testGripTakesThePress(void) {
    // Menu with the grip is the gamepad switch: neither short nor long
    MenuPress m;
    menuPressReset(&m);
    CHECK(menuPressStep(&m, 1, 0, 0) == MENU_NOTHING);
    CHECK(menuPressStep(&m, 1, 1, 100 * MS) == MENU_NOTHING);
    CHECK(run(&m, 1, 0, 200 * MS, 1500 * MS, 10 * MS) == MENU_NOTHING);
    CHECK(menuPressStep(&m, 0, 0, 1600 * MS) == MENU_NOTHING);
    // Grip closed on the release frame
    CHECK(menuPressStep(&m, 1, 0, 2000 * MS) == MENU_NOTHING);
    CHECK(menuPressStep(&m, 0, 1, 2100 * MS) == MENU_NOTHING);
    // Pressed while taken (gamepad mode) from the start
    CHECK(menuPressStep(&m, 1, 1, 3000 * MS) == MENU_NOTHING);
    CHECK(run(&m, 1, 0, 3010 * MS, 4500 * MS, 10 * MS) == MENU_NOTHING);
    CHECK(menuPressStep(&m, 0, 0, 4600 * MS) == MENU_NOTHING);
    // And the next clean one works again
    CHECK(menuPressStep(&m, 1, 0, 5000 * MS) == MENU_NOTHING);
    CHECK(menuPressStep(&m, 0, 0, 5100 * MS) == MENU_SHORT);
}

static void testInView(void) {
    XrPosef head = headAt(0.0f, 1.6f, 0.0f, 0.0f);
    XrVector3f ahead = { 0.0f, 1.6f, -2.0f };
    XrVector3f side = { 2.0f, 1.6f, 0.0f };
    XrVector3f behind = { 0.0f, 1.6f, 2.0f };
    XrVector3f slight = { 0.5f, 1.4f, -2.0f };
    CHECK(pointInView(head, ahead, RECALL_VIEW_ANGLE));
    CHECK(pointInView(head, slight, RECALL_VIEW_ANGLE));
    CHECK(!pointInView(head, side, RECALL_VIEW_ANGLE));
    CHECK(!pointInView(head, behind, RECALL_VIEW_ANGLE));
    // Turned to the right (negative yaw about +y), the side point is ahead
    XrPosef turned = headAt(0.0f, 1.6f, 0.0f, -(float)M_PI * 0.5f);
    CHECK(pointInView(turned, side, RECALL_VIEW_ANGLE));
    CHECK(!pointInView(turned, ahead, RECALL_VIEW_ANGLE));
}

static void testScreenFetchedInFront(void) {
    // Head turned 90 deg right and walked off: the picture comes 1.5 m
    // straight ahead at eye height, facing the eyes, upright
    XrPosef head = headAt(0.3f, 1.7f, 0.5f, -(float)M_PI * 0.5f);
    XrPosef s = recallScreenPose(head, 1.5f);
    CHECK_NEAR(s.position.x, 1.8f, 1e-4);
    CHECK_NEAR(s.position.y, 1.7f, 1e-4);
    CHECK_NEAR(s.position.z, 0.5f, 1e-4);
    Vec3 z = { 0.0f, 0.0f, 1.0f };
    Vec3 y = { 0.0f, 1.0f, 0.0f };
    Vec3 n = quatRotate(s.orientation, z);
    Vec3 u = quatRotate(s.orientation, y);
    // Its face (+z) points back at the head
    CHECK_NEAR(n.x, -1.0f, 1e-4);
    CHECK_NEAR(n.z, 0.0f, 1e-4);
    CHECK_NEAR(u.y, 1.0f, 1e-4);
    CHECK(pointInView(head, s.position, 0.01f));
    // Looking down a little changes nothing but nothing breaks straight down
    Vec3 xAxis = { 1.0f, 0.0f, 0.0f };
    XrPosef down = head;
    down.orientation = quatMul(head.orientation, axisAngleQuat(xAxis, -(float)M_PI * 0.5f));
    XrPosef d = recallScreenPose(down, 1.5f);
    CHECK(isfinite(d.position.x) && isfinite(d.position.z));
    CHECK_NEAR(d.position.y, 1.7f, 1e-4);
}

static void testDefaultPlacesAroundThePicture(void) {
    // A picture 2 m wide, its panels moved off somewhere and set free: the
    // recall resets them, and they hang at their defaults again, the
    // settings right of the picture, the stats left, both turned towards the
    // middle, the keyboard centred below
    float W = 2.0f, H = 1.125f, w = 0.6f, h = 0.5f;
    XrPosef picture = headAt(0.0f, 1.6f, -2.0f, 0.3f);
    PanelPlace p[PANEL_COUNT];
    for (int i = 0; i < PANEL_COUNT; i++) {
        panelPlaceReset(&p[i]);
        p[i].mode = KB_PLACE_FREE;
        p[i].freeValid = 1;
        p[i].freeWidth = 3.0f;
        p[i].freePose = headAt(40.0f, -9.0f, 40.0f, 2.0f);
        panelPlaceReset(&p[i]);
    }
    Vec3 xAxis = { 1.0f, 0.0f, 0.0f };
    Vec3 zAxis = { 0.0f, 0.0f, 1.0f };
    Vec3 right = quatRotate(picture.orientation, xAxis);
    for (int i = 0; i < PANEL_COUNT; i++) {
        XrPosef local = panelDefaultLocal(i, W, H, w, h);
        float width = 0.0f;
        XrPosef at = panelPlacePose(&p[i], picture, local, w, &width);
        XrPosef want = kbCompose(picture, local);
        CHECK_NEAR(width, w, 1e-5);
        CHECK_NEAR(at.position.x, want.position.x, 1e-4);
        CHECK_NEAR(at.position.y, want.position.y, 1e-4);
        CHECK_NEAR(at.position.z, want.position.z, 1e-4);
        Vec3 off = { at.position.x - picture.position.x, at.position.y - picture.position.y,
                     at.position.z - picture.position.z };
        float side = vecDot(off, right);
        CHECK(i == PANEL_COG ? side > W * 0.5f : side < -W * 0.5f);
        // Turned in: its face leans towards the picture's middle
        Vec3 n = quatRotate(local.orientation, zAxis);
        CHECK(i == PANEL_COG ? n.x < -0.1f : n.x > 0.1f);
    }
    float kbH = 0.35f;
    XrPosef kb = kbDefaultLocal(W, H, kbH, 0.035f);
    CHECK_NEAR(kb.position.x, 0.0f, 1e-6);
    // Top edge the bar's gap under the picture's bottom edge
    CHECK_NEAR(kb.position.y + kbH * 0.5f, -(H * 0.5f + W * 0.035f), 1e-5);
    CHECK(kb.position.z > 0.0f);
    CHECK_NEAR(kb.orientation.w, 1.0f, 1e-6);
}

int main(void) {
    testShortPress();
    testLongPressFiresWhileHeldOnce();
    testGripTakesThePress();
    testInView();
    testScreenFetchedInFront();
    testDefaultPlacesAroundThePicture();
    return checksDone("recall");
}
