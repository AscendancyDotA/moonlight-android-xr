// The keyboard's placement: tethered offsets that follow the picture, the
// rigid grab, and the corner handle's resize about the top left corner.
#include "check.h"
#include "xr_kbplace.h"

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
    // q and -q are the same turn
    float dot = a.orientation.x * b.orientation.x + a.orientation.y * b.orientation.y
            + a.orientation.z * b.orientation.z + a.orientation.w * b.orientation.w;
    CHECK_NEAR(fabsf(dot), 1.0, 1e-4);
}

static void testComposeUndoesRelative(void) {
    Vec3 up = { 0, 1, 0 };
    Vec3 tilt = { 1, 0, 0 };
    XrPosef screen = pose(0.3f, 1.2f, -2.0f, up, 0.4f);
    XrPosef kb = pose(0.1f, 0.6f, -1.6f, tilt, -0.5f);
    XrPosef local = kbRelative(screen, kb);
    checkPose(kbCompose(screen, local), kb);
}

static void testTetheredFollowsTheScreen(void) {
    // Hung under a screen straight ahead, then the screen is turned and
    // pulled back: the keyboard keeps its place under it and its distance
    // grows with the screen's
    Vec3 up = { 0, 1, 0 };
    XrPosef screen = pose(0, 0, -2.0f, up, 0.0f);
    XrPosef kb = pose(0, -0.8f, -1.95f, up, 0.0f);
    XrPosef local = kbRelative(screen, kb);
    XrPosef moved = pose(0, 0, -3.0f, up, 0.0f);
    XrPosef after = kbCompose(moved, local);
    CHECK_NEAR(after.position.y, -0.8f, 1e-4);
    CHECK_NEAR(after.position.z, -2.95f, 1e-4);
    // A quarter turn to the left: the keyboard comes round with it
    XrPosef turned = pose(-2.0f, 0, 0, up, (float)M_PI * 0.5f);
    after = kbCompose(turned, local);
    CHECK_NEAR(after.position.x, -1.95f, 1e-4);
    CHECK_NEAR(after.position.y, -0.8f, 1e-4);
    CHECK_NEAR(after.position.z, 0.0f, 1e-4);
}

static void testTheGrabIsRigid(void) {
    Vec3 up = { 0, 1, 0 };
    XrPosef aim = pose(0.2f, 1.0f, -0.3f, up, 0.0f);
    XrPosef kb = pose(0.2f, 0.8f, -1.0f, up, 0.0f);
    // Not moved: stays
    checkPose(kbFollow(aim, kb, aim), kb);
    // Hand moved 10 cm right: so is the keyboard
    XrPosef right = pose(0.3f, 1.0f, -0.3f, up, 0.0f);
    XrPosef after = kbFollow(aim, kb, right);
    CHECK_NEAR(after.position.x, 0.3f, 1e-4);
    CHECK_NEAR(after.position.z, -1.0f, 1e-4);
    // Hand turned half round about itself: the keyboard swings behind,
    // facing the other way (six degrees of freedom)
    XrPosef back = pose(0.2f, 1.0f, -0.3f, up, (float)M_PI);
    after = kbFollow(aim, kb, back);
    CHECK_NEAR(after.position.z, 0.4f, 1e-4);
    CHECK_NEAR(fabsf(after.orientation.y), 1.0f, 1e-4);
}

static void testTheHandleSitsPastTheCorner(void) {
    float w = 0.8f, h = 0.3f;
    // Just past the bottom right corner
    CHECK(kbHandleHit(1.02f, 1.05f, w, h));
    // On the corner itself, a little in
    CHECK(kbHandleHit(0.995f, 0.99f, w, h));
    // The middle of the keyboard and its other corners are not
    CHECK(!kbHandleHit(0.5f, 0.5f, w, h));
    CHECK(!kbHandleHit(0.0f, 1.02f, w, h));
    CHECK(!kbHandleHit(1.02f, 0.0f, w, h));
    // Too far out
    CHECK(!kbHandleHit(1.2f, 1.5f, w, h));
    // A small keyboard still has a handle big enough to hit
    CHECK_NEAR(kbHandleSide(0.05f), KB_HANDLE_MIN_M, 1e-6);
    Vec3 c = kbHandleLocal(w, h);
    CHECK(c.x > w * 0.5f && c.y < -h * 0.5f);
}

static void testTheCornerDragScalesFromTheTopLeft(void) {
    float w = 0.8f, h = 0.3f;
    // Held on the corner: the same size
    CHECK_NEAR(kbResizeScale(1.0f, 1.0f, 1.0f, w, h), 1.0f, 1e-5);
    // Out to half again along the diagonal
    CHECK_NEAR(kbResizeScale(1.0f, 1.5f, 1.5f, w, h), 1.5f, 1e-5);
    // In to half, from a keyboard already grown
    CHECK_NEAR(kbResizeScale(2.0f, 0.5f, 0.5f, w, h), 1.0f, 1e-5);
    // Kept in range
    CHECK_NEAR(kbResizeScale(1.0f, 9.0f, 9.0f, w, h), KB_SCALE_MAX, 1e-5);
    CHECK_NEAR(kbResizeScale(1.0f, -1.0f, -1.0f, w, h), KB_SCALE_MIN, 1e-5);

    // Doubled, the top left corner stays where it was
    Vec3 up = { 0, 1, 0 };
    XrPosef grab = pose(0.0f, 0.5f, -1.0f, up, 0.3f);
    XrPosef after = kbResizePose(grab, w, h, 2.0f * w, 2.0f * h);
    Vec3 tl = { -w * 0.5f, h * 0.5f, 0.0f };
    Vec3 tlAfter = { -w, h, 0.0f };
    Vec3 a = quatRotate(grab.orientation, tl);
    Vec3 b = quatRotate(after.orientation, tlAfter);
    CHECK_NEAR(grab.position.x + a.x, after.position.x + b.x, 1e-4);
    CHECK_NEAR(grab.position.y + a.y, after.position.y + b.y, 1e-4);
    CHECK_NEAR(grab.position.z + a.z, after.position.z + b.z, 1e-4);
}

int main(void) {
    testComposeUndoesRelative();
    testTetheredFollowsTheScreen();
    testTheGrabIsRigid();
    testTheHandleSitsPastTheCorner();
    testTheCornerDragScalesFromTheTopLeft();
    return checksDone("kbplace");
}
