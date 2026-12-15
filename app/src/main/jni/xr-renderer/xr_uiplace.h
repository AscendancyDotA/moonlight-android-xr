// Round 11: where the controls and the pointer's plane are, apart from the
// picture (TUNE_UI_PLACE). With the diorama's start held near the eyes the
// picture's own plane, which the bar's row, the cog and the pointer's plane
// used to hang on, can sit at the eyes or inside the scene, where nothing on
// it can be pointed at. The places here never move with the scene:
//
//   Fixed   a near copy of the picture: the picture scaled toward the eyes
//           (as measured, XrCtx.viewer) until it is the pointer's distance
//           away, so it covers the same part of the view the picture does and
//           a point on it is the point of the picture behind it. The pointer
//           lands on it, the bar's row hangs under it, the panels beside it.
//   Hand    the pointer's plane and the panels as Fixed, the bar's row over
//           the left hand, facing the eyes, the right hand pointing at it.
//
// Pure arithmetic on poses, so the host tests reach it.
#ifndef XR_UIPLACE_H
#define XR_UIPLACE_H

#include <openxr/openxr.h>

#include "xr_math.h"

// The near copy of a picture centred at picture.position, width wide, for
// eyes at viewer: the picture scaled about the eyes by dist over its
// distance from them, never past the picture itself. Returns 0 (and the
// picture) when the eyes are on the picture.
int uiNearFrame(XrPosef picture, float width, XrVector3f viewer, float dist, XrPosef* outPose,
                float* outWidth);

// The width the bar's frame over the hand takes: as wide as it is far from
// the eyes, which gives the buttons the angle they have on the stand in
// screen (3 m wide at 3 m)
#define UI_HAND_FRAME_PER_M 1.0f
// How far over the hand the middle of the bar's row floats, metres
#define UI_HAND_LIFT_M 0.07f

// The frame the bar's row hangs under when it is on the hand: a picture
// shaped frame (height over width aspect) whose row of buttons (its middle
// drop under the frame's bottom edge, a share of its width) sits lift
// metres over hand, the frame upright and turned to face the eyes. Its width
// in outWidth.
XrPosef uiHandFrame(XrVector3f hand, XrVector3f eyes, float aspect, float drop,
                    float* outWidth);

#endif
