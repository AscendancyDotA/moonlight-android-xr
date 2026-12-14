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

// How far toward the viewer a curved depth stands, in widths of the object:
// the farthest on the back plane (0), the nearest relief widths out
float dioramaZ(float curved, float relief);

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
                   float gamma, float relief, float out[3], float* edge);

// Column major, for glUniformMatrix4fv: the object's space scaled to metres
// (x by width, y by height, z by width) and put at pose
void dioramaModelMatrix(XrPosef pose, float width, float height, float* m);

// A pose given in a frame (the head, for a screen locked to it) in the space
// the frame is located in
XrPosef dioramaPoseIn(XrPosef frame, XrPosef local);

// The twelve edges of the box round the relief, from the back plane out to
// the relief, as 24 points of three floats in the object's space
void dioramaBoxLines(float relief, float out[72]);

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
    int box;
} DioramaSettings;

void dioramaSettingsClamp(DioramaSettings* s);

#endif
