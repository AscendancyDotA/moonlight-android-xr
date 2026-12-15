// Round 9: where the settings panel and the stats hang, the keyboard's way
// (xr_kbplace.h) for any panel. Tethered, a panel keeps its offset and turn
// in the picture's frame and follows it, its width a scale of the width it
// opens at; free, it has a pose of its own in the room and a width in
// metres. Both are remembered, and switching between them never moves it.
// Until either is set the panel hangs at its default place, beside the
// picture rather than over it.
#ifndef XR_PANELPLACE_H
#define XR_PANELPLACE_H

#include "xr_kbplace.h"

// The panels placed this way
#define PANEL_COG 0
#define PANEL_STATS 1
#define PANEL_COUNT 2

// The values a placement is stored as, the keyboard's KB_PLACE_VALUES
// layout: mode, tethered set, offset (x y z, quaternion), scale, free set,
// free pose (x y z, quaternion), free width
#define PANEL_PLACE_VALUES 19

typedef struct {
    int mode;
    int tetherValid;
    XrPosef tetherLocal;
    float scale;
    int freeValid;
    XrPosef freePose;
    float freeWidth;
} PanelPlace;

void panelPlaceReset(PanelPlace* p);

// Where the panel hangs and how wide: free at its own pose, tethered at its
// offset from the furniture, else at defaultLocal in the furniture's frame,
// defaultWidth wide times the scale
XrPosef panelPlacePose(const PanelPlace* p, XrPosef furniture, XrPosef defaultLocal,
                       float defaultWidth, float* outWidth);

// Keeps where it hangs now as its placement in the mode it is in
void panelPlaceStore(PanelPlace* p, XrPosef furniture, XrPosef pose, float width,
                     float defaultWidth);

// Switches mode from where it hangs now, so it does not move
void panelPlaceSetMode(PanelPlace* p, int mode, XrPosef furniture, XrPosef pose, float width,
                       float defaultWidth);

// The scale a resize leaves, held to the keyboard's range
float panelPlaceScale(float width, float defaultWidth);

// Out to and back from the stored floats; unpack returns 0 on a bad set
void panelPlacePack(const PanelPlace* p, float* out);
int panelPlaceUnpack(PanelPlace* p, const float* in);

// The default places, in the picture's frame (x right, y up, z towards the
// viewer), for a picture frameW by frameH and a panel w by h: the settings
// panel right of the picture, the stats left of it, both top aligned with
// it, a gap out and turned PANEL_SIDE_TURN towards the middle, so they read
// from the seat and leave the picture clear
#define PANEL_SIDE_GAP_FRAC 0.04f
#define PANEL_SIDE_TURN 0.35f
XrPosef panelDefaultLocal(int panel, float frameW, float frameH, float w, float h);

// The grab handle and the pin, as the keyboard has them: the handle past the
// bottom right corner (resize), the pin past the bottom left (tethered or
// free). Which of them a point on the panel's plane is on, PANEL_PART_.
#define PANEL_PART_NONE 0
#define PANEL_PART_BODY 1
#define PANEL_PART_HANDLE 2
#define PANEL_PART_PIN 3
int panelPart(float u, float v, float width, float height);

// Round 9 test 2: where the help sheet hangs beside the settings panel, a
// w by h sheet, on the panel's side towards the picture (reference is the
// picture's pose, or whatever the panel is placed by): hinged at that side's
// top corner and folded about the panel's up by the angle between the two
// faces, so with the panel at its default place it lies parallel to the
// picture, just in front of its edge, rather than past the panel's far side
// where round 9's first test put it, out of view. A fold over HELP_FOLD_MAX
// (a free panel turned well away) keeps it in the panel's own plane.
// outSide gets -1 for left of the panel, 1 for right.
#define HELP_FOLD_MAX 0.8f
#define HELP_GAP_FRAC 0.02f
XrPosef helpSheetPose(XrPosef panel, float panelW, float panelH, XrPosef reference, float w,
                      float h, int* outSide);

#endif
