// The diorama: the picture and its depth map as a relief standing in the room
// rather than a warp on a flat screen. A grid of vertices over the picture,
// each pushed out toward the viewer by its depth, textured with the live
// frame and drawn per eye into a projection layer of its own, so moving the
// head gives real parallax and the object can be walked round a little.
// Triangles across a strong depth step are cut away so a near edge does not
// smear into a rubber sheet over the background.
//
// The arithmetic here is what the vertex and fragment shaders do, written
// out once in C so the host tests and the desktop renderer in tools/diorama
// reach it with no GL and no OpenXR.
#ifndef XR_DIORAMA_H
#define XR_DIORAMA_H

#include <stddef.h>
#include <stdint.h>

#include <openxr/openxr.h>

#include "xr_shared.h"

// The grid for a depth map of mapW x mapH: longSide vertices along its long
// side (clamped to DIORAMA_GRID_MIN..MAX), the short side following the map's
// aspect, at least two each way. A map of no size counts as 16:9.
void dioramaGridFor(int longSide, int mapW, int mapH, int* cols, int* rows);

// A long side in range; anything not a number of vertices reads as default
int dioramaGridClamp(int longSide);

size_t dioramaVertexCount(int cols, int rows);
size_t dioramaIndexCount(int cols, int rows);

// The grid's texture coordinates, two floats a vertex, v up from the bottom
// as the warp's are, and two triangles a cell. uv and indices may be NULL.
void dioramaFillGrid(int cols, int rows, float* uv, uint32_t* indices);

// The depth curve: below 0 spreads the far depths, above 0 the near ones,
// 0 keeps them even. The exponent the shaders raise the map's inverse depth
// (1 near, 0 far) to.
float dioramaGamma(float curve);
float dioramaCurved(float depth, float gamma);

// How far toward the viewer a curved depth stands from the screen plane, in
// widths of the object, along the screen's normal only: the depth at plane
// (0 the farthest, 1 the nearest) on the plane, nearer ones in front of it
// and farther ones behind, relief widths from the farthest to the nearest.
// Plane 0 is round 6's place, the whole relief in front of the screen.
float dioramaZ(float curved, float relief, float plane);
// Where the far plane is, which the backdrop and the box's back stand on
float dioramaBackZ(float relief, float plane);

// The strongest step in curved depth from a vertex to its four neighbours a
// grid cell away, which the fragment shader cuts against
float dioramaEdge(float center, float left, float right, float down, float up);

// Whether a fragment with this interpolated edge is cut away. A cut of 0 is
// off: nothing is cut.
int dioramaCutAway(float edge, float cut);

// The map read the way GL_LINEAR with clamp to edge reads a texture, map
// rows bottom up like the depth texture's, u and v in 0..1
float dioramaSampleDepth(const float* map, int w, int h, float u, float v);

// A grid vertex's place in the object's own space, x and y in -0.5..0.5 of
// width and height and z in widths toward the viewer, and its edge, from the
// map. What the vertex shader works out, for the tests and the renderer.
void dioramaVertex(const float* map, int w, int h, int cols, int rows, int col, int row,
                   float gamma, float relief, float plane, float out[3], float* edge);

// Column major, for glUniformMatrix4fv: the object's space scaled to metres
// (x by width, y by height, z by width) and put at pose
void dioramaModelMatrix(XrPosef pose, float width, float height, float* m);

// A pose given in a frame (the head, for a screen locked to it) in the space
// the frame is located in
XrPosef dioramaPoseIn(XrPosef frame, XrPosef local);

// The twelve edges of the box round the relief, from the far plane out to
// the nearest depth, as 24 points of three floats in the object's space
void dioramaBoxLines(float relief, float plane, float out[72]);

// A field of view for one eye drawn tight round the object, so the layer's
// pixels go on the object rather than on the whole view: the eight corners
// of its box (x and y -0.5..0.5, z from zBack to zFront, in the object's
// space) through model into the space the eye's pose is in, then into the
// eye, their angles' bounds grown by margin of their span each side and kept
// inside the eye's own view. Returns 0 (and the view itself) when a corner
// is behind the eye or the object is out of view.
int dioramaTightFov(const float model[16], XrPosef eye, XrFovf view, float zBack,
                    float zFront, float margin, XrFovf* out);

// Round 17: the box as it is drawn, the far face at zBack backScale wide and
// the nearest depth at zFront frontScale wide (both in the object's own
// widths): a frustum when the perspective is on, a cuboid for the relief.
// Round 15/16 measured a cuboid with the FAR face's width at both ends, so
// with the perspective the nearest face counted backScale times too wide:
// the tight view and with it the picture's pixels followed the far plane,
// and the nearest face (the whole stream width) got 1/backScale of them.
typedef struct {
    float zBack;
    float zFront;
    float backScale;
    float frontScale;
} DioramaBox;
DioramaBox dioramaBoxOf(float zBack, float backScale, float zFront, float frontScale);
// Corner i: bit 0 right, bit 1 up, bit 2 the nearest face (else the far one)
XrVector3f dioramaBoxCorner(const float model[16], const DioramaBox* box, int i);
int dioramaTightFovBox(const float model[16], XrPosef eye, XrFovf view, const DioramaBox* box,
                       float margin, XrFovf* out);
float dioramaBoxPlaneBox(const float model[16], XrPosef eye, const DioramaBox* box);
float dioramaBoxSpreadBox(const float model[16], XrPosef eye, const DioramaBox* box);
// The nearest corner's distance down eye's -z, 0 with one behind the eye
float dioramaBoxNearest(const float model[16], XrPosef eye, const DioramaBox* box);
// The width of one face (front 1: the nearest, 0: the far one) as tangents
// seen from eye, 0 with a corner of it behind the eye
float dioramaFaceTanW(const float model[16], XrPosef eye, const DioramaBox* box, int front);
// The angular width (tangents) the stream's width takes for the pixels: the
// nearest face's, the far face's when the nearest reaches behind the eye
float dioramaPictureTanW(const float model[16], XrPosef eye, const DioramaBox* box);

// A quad an eye only while that eye stands clearly in front of it: at least
// DIORAMA_QUAD_MIN_M and DIORAMA_QUAD_CLEAR of the plane's distance. A box
// whose nearest corner is at the eyes (Abstand 0 with the relief) hangs its
// quad centimetres off the eye it is drawn for, inside what a compositor may
// clip as too near, and a lean puts it behind that eye: the eye shows
// nothing. Such a box goes up as a projection.
#define DIORAMA_QUAD_MIN_M 0.25f
#define DIORAMA_QUAD_CLEAR 0.5f
int dioramaQuadClear(XrPosef quadPose, XrVector3f eye, float plane);
// The held rectangle is kept while the size the settings and the eye want
// now is within DIORAMA_SIZE_SLACK of it (so a sway does not resize it every
// frame), and taken anew at once for a new stream size, resolution or eye
// buffer; the held plane likewise within DIORAMA_PLANE_SLACK of the box's
#define DIORAMA_SIZE_SLACK 0.04f
#define DIORAMA_PLANE_SLACK 0.10f
int dioramaHeldSizeHolds(int heldW, int heldH, int w, int h);
int dioramaPlaneHolds(float held, float now);

// Round 15: the diorama's layer as a quad an eye, in a frame held still.
//
// Until now the layer was a projection: a picture the app draws for a pose
// and a field of view, which the compositor shows through that same pose and
// field of view. On a Quest 3 the compositor shows such a layer about a pixel
// off at one side of the picture whenever it has to show a frame again
// because the next one came late, for as long as it is late, and puts it back
// with the next fresh frame (tools/round15/results.md: the same picture
// handed in again and again still does it, frames made late on purpose do it
// at their own beat, nothing else on show moves, and why is the compositor's
// own business). Frames came late with every run of the depth model, so the
// diorama pulsed with every depth map. A quad does not: the compositor places
// it in the room itself every refresh, as it does the screen's.
//
// So each eye's picture goes up as a quad, hung where the box is
// (dioramaBoxPlane) and sized to fill exactly the field of view the picture
// was drawn with (dioramaQuadFor), which seen from where it was drawn is the
// same picture the projection gave. For the quad to hang still, what
// describes the picture is held from frame to frame wherever it can be: it
// looks from each eye's place at the box's centre (the picture's own up), an
// orientation only taken again when the eyes have moved round the box by more
// than DIORAMA_FACE_SLACK, so a turn of the head changes nothing in it; and
// the field of view round the box and the rectangle for it are kept while the
// box still fits inside with DIORAMA_FOV_MARGIN_IN to spare and is not
// smaller than DIORAMA_FOV_MARGIN_OUT would allow.
#define DIORAMA_FACE_SLACK 0.10f
#define DIORAMA_FOV_MARGIN_IN 0.01f
#define DIORAMA_FOV_MARGIN_FIT 0.03f
#define DIORAMA_FOV_MARGIN_OUT 0.07f
// The widest the held frame looks to each side, as an angle
#define DIORAMA_FACE_HALF_FOV 1.2f

// The orientation looking from eye at centre, up along up (right standing in
// where up runs along the line of sight). Looking is down -z, as a view's is.
XrQuaternionf dioramaFacing(XrVector3f eye, XrVector3f centre, XrVector3f up, XrVector3f right);
// Whether held still looks from eye at centre to within slack radians
int dioramaFacingHolds(XrQuaternionf held, XrVector3f eye, XrVector3f centre, float slack);
// Whether held still does for a box whose tight views with the least and the
// most margin are inner and outer: every side of held outside inner's and
// inside outer's
int dioramaFovHolds(XrFovf held, XrFovf inner, XrFovf outer);

// The distance in front of eye (down its -z) of the plane a flat picture of
// the box is best hung at: the harmonic middle of its nearest and farthest
// corner, where a move of the eye shifts the nearest and the farthest part of
// the box against the flat picture by the same amount, in opposite ways.
// 0 when a corner is at or behind the eye.
float dioramaBoxPlane(const float model[16], XrPosef eye, float zBack, float zFront);
// The quad that shows the picture drawn through eye with fov, hung plane
// metres in front of it: its pose in the space eye's is in and its size
void dioramaQuadFor(XrPosef eye, XrFovf fov, float plane, XrPosef* pose, float* width,
                    float* height);

// Round 16: how often the diorama's picture is drawn. Its layer is a quad
// the compositor places itself every refresh, so a picture need not be drawn
// for every refresh to stand still in the room: only what is seen INSIDE the
// box, the parallax between its near and far parts, waits for the next
// picture. A stream at 60 frames a second on a display with no 60 Hz mode
// runs the display at 120 Hz, and drawing the diorama 120 times a second
// there took the GPU the depth model needs (measured on a Quest 3 in
// passthrough: one model run 381 ms with a picture every refresh, 48 ms with
// none drawn). So the picture of the refresh before is shown once more when
// nothing it was drawn from has changed (no new frame of the stream, no new
// depth map, no setting) and the eyes have moved so little since that no
// point of the box would sit more than DIORAMA_AGAIN_MAX_PX of the picture's
// pixels from where a new picture would put it; never twice running, so at
// least every second refresh has its own picture. A head that moves gets a
// picture every refresh as before, a head that rests leaves the GPU to the
// model.
#define DIORAMA_AGAIN_MAX_PX 0.25f
// Whether the picture drawn sinceNs ago for the display was drawn for the
// refresh before this one, which is the only one that may be shown again
int dioramaShowAgain(int64_t sinceNs, int64_t periodNs);
// How far the box's nearest and farthest corners are from its plane
// (dioramaBoxPlane) as seen from eye, in inverse metres: half of one over the
// nearest less one over the farthest. Times the way an eye has moved it is
// the angle (its tangent) a corner moves against a flat picture hung at the
// plane. 0 with a corner at or behind the eye.
float dioramaBoxSpread(const float model[16], XrPosef eye, float zBack, float zFront);
// The most a point of the box is off, in pixels of a picture drawn at
// pixelsPerTan pixels to a tangent of 1, when the picture drawn from one
// place is shown to an eye at another
float dioramaAgainError(XrVector3f eyeNow, XrVector3f eyeDrawn, float spread,
                        float pixelsPerTan);

// The pixels to draw a field of view at: density pixels per stream pixel
// across the object (objTanW the object's angular width as tangents,
// streamW its stream pixels), at most maxSuper times the display's own
// pixels per tangent (displayW over the eye's view), held to maxW by maxH
// keeping the shape, at least 16 a side
void dioramaRenderSize(XrFovf fov, XrFovf view, int displayW, float objTanW, int streamW,
                       float density, float maxSuper, int maxW, int maxH, int* outW, int* outH);

// The back fill sits this far behind the back plane, in widths, so the
// farthest of the relief never fights it for a pixel
#define DIORAMA_BACK_GAP 0.003f

// Round 10: the scene through the picture's camera. Each grid vertex goes out
// along its own camera ray to its distance, so far things keep their true
// size against near ones and the object is a frustum rather than a relief.
// All distances are over the nearest's (zr, 1 the nearest point), so only
// the learned range's metres make them real; the other modes take the far to
// near ratio as given. The frustum is scaled so the plane at refR fills the
// placed picture's width and height: the far plane (a small world in a box,
// the near things smaller than the picture), the nearest point (a window,
// the far things larger) or between.
//
// zr of a curved map value c (1 near, 0 far) is mob[0..3] as
// (m0 + m1 c) / (m2 + m3 c): a shift free disparity (c + s) / (1 + s) gives
// (1 + s, 0, s, 1), a map linear in metres from far F to near N gives
// (F / N, -(F - N) / N, 1, 0); then soft capped at capR (0 for none).
typedef struct {
    float mob[4];
    float capR;
    // zr of the far plane (c = 0, after the cap), of the box's front for the
    // anchor (1 the nearest point, 0 the camera, DIORAMA_ANCHOR_) and of the
    // plane the placed size fits
    float farR, frontR, refR;
    // 2 tan(fov / 2): the frustum's width over its distance
    float tanW;
    // 0 the relief .. 1 the perspective
    float strength;
    // The relief's own room in front of the nearest point for the anchor,
    // in shares of its depth (0 for the back anchor)
    float gap;
    // Whether the distances are the learned range's (the anchor applies)
    int metric;
} DioramaPersp;

// The perspective's cut: a step of ln(zr) this many times the cut is cut,
// mixed with the relief's step in curved depth by the strength
#define DIORAMA_PERSP_CUT_SCALE 2.0f
// The relief's room in front at most, in its depths
#define DIORAMA_GAP_MAX 3.0f

// The distances a range mode stands for (RANGE_MODE_, RANGE_SCALE_), from
// what it fitted: lo, hi its raw range, shift the learned one, capNearM and
// capFarM the metres after Cap at range's knee; ratio the World page's far
// to near (TUNE_DEPTH_RATIO / 10)
void dioramaPerspDistances(int rangeMode, int scaleKind, float lo, float hi, float shift,
                           float capNearM, float capFarM, float ratio, DioramaPersp* p);

// The rest from the World page: projection (DIORAMA_PROJ_), strength 0..1,
// horizontal field of view in degrees, size 0..1 (0 the far plane fills the
// placed picture, 1 the nearest point, below 0 Auto: the depth on the screen
// plane, plane as dioramaPerspPoint takes it) and the anchor
// (DIORAMA_ANCHOR_, the back one unless the distances are metric)
void dioramaPerspFinish(DioramaPersp* p, int projection, float strength, float fovDeg,
                        float size, int anchor, float plane);

// A relief with no perspective and no room in front: round 9's diorama
void dioramaPerspNone(DioramaPersp* p);

// zr of a curved value, capped
float dioramaPerspR(const DioramaPersp* p, float curved);

// A grid vertex's place (x, y in widths and heights, z in widths toward the
// viewer from the screen plane) for a curved value at u, v: the relief's
// place and the perspective's mixed by strength. The screen plane sits at
// plane of the way from the far plane to the anchor's front. With strength
// 0 and no gap it is dioramaZ's relief exactly.
void dioramaPerspPoint(const DioramaPersp* p, float u, float v, float curved, float relief,
                       float plane, float out[3]);

// The far plane's z and size against the placed picture's (the backdrop and
// the box's back), and the nearest point's (the box's front): the box is the
// scene's own frustum, the anchor's empty room in front of it left open
float dioramaPerspBackZ(const DioramaPersp* p, float relief, float plane);
float dioramaPerspFrontZ(const DioramaPersp* p, float relief, float plane);
float dioramaPerspBackScale(const DioramaPersp* p);
float dioramaPerspFrontScale(const DioramaPersp* p);

// The edge the cut tests: the relief's step in curved depth mixed with the
// perspective's largest |ln| of the ratio of distances to a neighbour over
// DIORAMA_PERSP_CUT_SCALE, so a cut holds the same for near and far steps
float dioramaPerspEdge(const DioramaPersp* p, float center, float left, float right, float down,
                       float up);

// dioramaVertex with the perspective
void dioramaVertexPersp(const float* map, int w, int h, int cols, int rows, int col, int row,
                        float gamma, float relief, float plane, const DioramaPersp* p,
                        float out[3], float* edge);

// Round 11's grid prefilter: the map averaged over 3 x 3 bilinear reads
// spread over spread of a grid cell (du, dv in uv) round u, v; spread 0 is
// dioramaSampleDepth. What the vertex shader's curvedCell does before the
// curve, so a map finer than the grid is averaged down to it.
#define DIORAMA_FILTER_TAPS 3
float dioramaSampleCell(const float* map, int w, int h, float u, float v, float du, float dv,
                        float spread);

// dioramaVertexPersp with the prefilter on the vertex's place (its edge, which
// the cut tests, keeps the plain reads the cut pass makes)
void dioramaVertexPerspF(const float* map, int w, int h, int cols, int rows, int col, int row,
                         float gamma, float relief, float plane, float filter,
                         const DioramaPersp* p, float out[3], float* edge);

// Round 11: Abstand. The z of the anchor's front (zr = frontR: the nearest
// point for Back, the camera for Camera), widths toward the viewer from the
// screen plane, the relief's and the perspective's mixed by the strength
float dioramaPerspAnchorZ(const DioramaPersp* p, float relief, float plane);

// The width the placed picture takes at true size: the plane at refR is
// tanW * refR nearest distances wide, nearM metres each. 0 when the
// distances are not metres.
float dioramaTrueWidth(const DioramaPersp* p, float nearM);

// The width drawn: the placed one moved toward the true one by strength
// 0..1, evenly in log (a half is the geometric mean); placed when the true
// one is unknown
float dioramaPlaceWidth(float placedW, float trueW, float strength);

// How far along the picture's facing (metres toward the viewer) the scene is
// moved so its anchor front stands distM in front of a viewer viewerAlong
// metres in front of the screen plane: anchorZ widths of width metres
float dioramaPlaceOffset(float viewerAlong, float distM, float anchorZ, float width);

// The held offset and width: a critically damped follow of each (the width in
// log), settling to 90 % in tauS, no jump and no overshoot; tauS 0 or a reset
// takes the targets at once
typedef struct {
    float off, offV;
    float logW, logWV;
    int valid;
} DioramaHold;

void dioramaHoldStep(DioramaHold* h, float targetOff, float targetW, float dtSec, float tauS,
                     int reset);
float dioramaHoldWidth(const DioramaHold* h);

// Round 18: the diorama as a flat 3D screen. The one plane that stands for the
// scene is its middle depth: as far and as wide as the diorama draws that
// depth, so the picture takes the same part of the view. Closer than
// REAL_SCREEN_MIN_M it is moved out along the eyes' own rays, which keeps the
// angle. The warp's shift is linear in the map, and so is the shift between two
// eyes in one over the distance: sep (a share of the width, each eye) and conv
// (the map value on the screen) give the nearest and the farthest depth the
// shift the diorama's own distances have for eyes ipd metres apart.
#define REAL_SCREEN_MIN_M 1.0f
#define REAL_SCREEN_SEP_MAX 0.08f
typedef struct {
    // Metres from the eyes, and wide
    float dist, width;
    float sep, conv;
} RealScreen;
// eyeDist: from the eyes to the placed plane the scene is drawn about, width
// the object's. 0 when there is no such screen.
int dioramaRealScreen(const DioramaPersp* p, float relief, float plane, float width,
                      float eyeDist, float ipd, RealScreen* out);

// The box as a frustum: its back ±backScale/2 at zBack, its front
// ±frontScale/2 at zFront, 24 points of three floats
void dioramaFrustumLines(float zBack, float backScale, float zFront, float frontScale,
                         float out[72]);

// The values a session runs with, kept in range
typedef struct {
    int on;
    int gridLong;
    float relief;
    float cut;
    float curve;
    int back;
    // The box's opacity, 0 for none, and its lines' width in pixels
    float box;
    int boxWidth;
    // The depth on the screen plane, 0..1 (dioramaZ)
    float plane;
    // Unsharp mask on the picture, 0..1
    float sharpen;
    // Pixels drawn per stream pixel on the object; 0 is round 6's render,
    // the whole view at the room's eye size
    float density;
    // Round 10: DIORAMA_PROJ_, the perspective's strength 0..1, the
    // camera's horizontal field of view in degrees, the size reference, the
    // far to near ratio and DIORAMA_ANCHOR_
    int projection;
    float persp;
    float fov;
    // 0 the far plane fills the placed picture .. 1 the nearest point, -1
    // Auto (the screen plane's depth)
    float size;
    float ratio;
    int anchor;
    // Round 11: the grid prefilter (share of a cell, 0 off), Abstand in
    // metres (below 0 off), the true size 0..1, the follow time in seconds,
    // UI_PLACE_ and the pointer's near plane in metres
    float filter;
    float distance;
    float trueScale;
    float follow;
    int uiPlace;
    float pointerDist;
} DioramaSettings;

// The settings the Diorama tab's values stand for (xr_tune.h units)
void dioramaSettingsFromTune(const int tune[TUNE_COUNT], DioramaSettings* s);

void dioramaSettingsClamp(DioramaSettings* s);

#endif
