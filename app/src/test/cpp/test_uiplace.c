// Round 11: where the controls and the pointer's plane are apart from the
// picture (xr_uiplace.c): the picture's near copy and the bar's frame on the
// hand. Pure placement, the layouts the desktop renders draw.
#include <math.h>
#include <string.h>

#include "check.h"
#include "xr_uiplace.h"

static XrPosef at(float x, float y, float z) {
    XrPosef p;
    memset(&p, 0, sizeof(p));
    p.orientation.w = 1.0f;
    p.position.x = x;
    p.position.y = y;
    p.position.z = z;
    return p;
}

static float dist(XrVector3f a, XrVector3f b) {
    float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return sqrtf(dx * dx + dy * dy + dz * dz);
}

static void testNearFrame(void) {
    XrVector3f eyes = { 0.0f, 1.2f, 0.0f };
    // A 3 m picture 3 m ahead: its near copy at 0.6 m is a fifth as wide, so
    // it covers the same angle from the eyes
    XrPosef pic = at(0.0f, 1.2f, -3.0f);
    XrPosef near;
    float w;
    CHECK(uiNearFrame(pic, 3.0f, eyes, 0.6f, &near, &w));
    CHECK_NEAR(w, 0.6f, 1e-5);
    CHECK_NEAR(near.position.z, -0.6f, 1e-5);
    CHECK_NEAR(near.position.y, 1.2f, 1e-5);
    CHECK_NEAR(dist(near.position, eyes), 0.6f, 1e-5);
    CHECK_NEAR(w / dist(near.position, eyes), 3.0f / 3.0f, 1e-5);
    // Its orientation is the picture's
    CHECK_NEAR(near.orientation.w, 1.0f, 1e-6);
    // Off to the side and lower: the eyes, the near centre and the picture's
    // centre stay on one line
    pic = at(1.5f, 0.6f, -2.0f);
    CHECK(uiNearFrame(pic, 2.0f, eyes, 0.5f, &near, &w));
    float k = 0.5f / dist(pic.position, eyes);
    CHECK_NEAR(near.position.x, 1.5f * k, 1e-5);
    CHECK_NEAR(near.position.y, 1.2f + (0.6f - 1.2f) * k, 1e-5);
    CHECK_NEAR(w, 2.0f * k, 1e-5);
    // A picture nearer than the plane stays where it is (never pushed away)
    pic = at(0.0f, 1.2f, -0.4f);
    CHECK(uiNearFrame(pic, 0.5f, eyes, 0.6f, &near, &w));
    CHECK_NEAR(near.position.z, -0.4f, 1e-6);
    CHECK_NEAR(w, 0.5f, 1e-6);
    // The eyes on the picture: no copy, the picture itself
    pic = at(0.0f, 1.2f, 0.0f);
    CHECK(!uiNearFrame(pic, 1.0f, eyes, 0.6f, &near, &w));
    CHECK_NEAR(w, 1.0f, 1e-6);
}

static void testHandFrame(void) {
    XrVector3f eyes = { 0.0f, 1.6f, 0.0f };
    XrVector3f hand = { -0.2f, 1.1f, -0.35f };
    float aspect = 0.5625f, drop = 0.06f;
    float w;
    XrPosef f = uiHandFrame(hand, eyes, aspect, drop, &w);
    // As wide as it is far from the eyes
    CHECK_NEAR(w, dist(hand, eyes) * UI_HAND_FRAME_PER_M, 1e-4);
    // The bar's row (the frame's middle, down half its height and the drop)
    // floats UI_HAND_LIFT_M over the hand
    Vec3 down = quatRotate(f.orientation, (Vec3){ 0.0f, -1.0f, 0.0f });
    float rise = w * (aspect * 0.5f + drop);
    CHECK_NEAR(f.position.x + down.x * rise, hand.x, 1e-4);
    CHECK_NEAR(f.position.y + down.y * rise, hand.y + UI_HAND_LIFT_M, 1e-4);
    CHECK_NEAR(f.position.z + down.z * rise, hand.z, 1e-4);
    // Facing the eyes, kept level
    Vec3 z = quatRotate(f.orientation, (Vec3){ 0.0f, 0.0f, 1.0f });
    Vec3 x = quatRotate(f.orientation, (Vec3){ 1.0f, 0.0f, 0.0f });
    Vec3 to = vecNorm((Vec3){ eyes.x - hand.x, eyes.y - hand.y, eyes.z - hand.z });
    CHECK(vecDot(z, to) > 0.999f);
    CHECK_NEAR(x.y, 0.0f, 1e-5);
    // The hand moves, the frame goes with it the same way
    XrVector3f hand2 = { hand.x + 0.1f, hand.y, hand.z };
    float w2;
    XrPosef f2 = uiHandFrame(hand2, eyes, aspect, drop, &w2);
    CHECK(fabsf(f2.position.x - f.position.x) > 0.05f);
    // A hand at the eyes still gets a usable frame
    float w3;
    uiHandFrame(eyes, eyes, aspect, drop, &w3);
    CHECK(w3 >= 0.15f * UI_HAND_FRAME_PER_M - 1e-6f);
}

int main(void) {
    testNearFrame();
    testHandFrame();
    return checksDone("xr_uiplace");
}
