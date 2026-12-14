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
} DioramaSettings;

// The settings the Diorama tab's values stand for (xr_tune.h units)
void dioramaSettingsFromTune(const int tune[TUNE_COUNT], DioramaSettings* s);

void dioramaSettingsClamp(DioramaSettings* s);

#endif
