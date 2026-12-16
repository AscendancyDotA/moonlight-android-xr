// Round 11 test 3: the controller shortcuts that bring the controls back. The
// left menu button pressed briefly opens or closes the settings panel, held
// for MENU_LONG_NS brings everything back to its default place by the
// picture, first fetching the picture itself in front of the eyes if it has
// gone out of view. Pure, so the timing and the places are host tested.
#ifndef XR_RECALL_H
#define XR_RECALL_H

#include <stdint.h>

#include "xr_math.h"

// How long the menu button is held for everything to come back
#define MENU_LONG_NS 800000000LL

#define MENU_NOTHING 0
#define MENU_SHORT 1
#define MENU_LONG 2

typedef struct {
    int down;
    int64_t since;
    // Held with the grip (the gamepad switch), in gamepad mode, or already
    // fired long: its release says nothing
    int spent;
} MenuPress;

void menuPressReset(MenuPress* m);

// One frame of the button: menu down or not, taken = something else owns the
// press this frame (the grip held with it, gamepad mode). The long press fires
// while still held, the moment it reaches MENU_LONG_NS, so the hand feels it
// work; a short one fires on the release.
int menuPressStep(MenuPress* m, int menu, int taken, int64_t nowNs);

// Whether a point is within maxAngle (radians) of where the head looks, and in
// front of it
#define RECALL_VIEW_ANGLE 0.70f
int pointInView(XrPosef head, XrVector3f point, float maxAngle);

// The picture fetched in front of the eyes: distance metres straight ahead of
// the head's heading, at eye height, upright and facing it
XrPosef recallScreenPose(XrPosef head, float distance);

// The keyboard's default place in the picture's frame (x right, y up, z to the
// viewer): centred under a frameW by frameH picture, its top edge the bar's
// gap below the picture's bottom edge, a little forward, kbH tall
XrPosef kbDefaultLocal(float frameW, float frameH, float kbH, float gapFrac);

#endif
