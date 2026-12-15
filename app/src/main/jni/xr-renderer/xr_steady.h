// Round 9: a depth that holds still without lagging. The round 7 average
// (TUNE_TEMPORAL, the still blend) steadies a still picture, but every texel
// follows the newest map at one fixed pace, so whatever is slow enough to
// steady the noise trails behind real motion. What is here instead, each a
// value of its own on the Diorama tab's Steady page:
//
//   Steady filter  a One Euro filter per texel (Casiez et al. 2012): a one
//                  pole whose cutoff rises with how fast the texel is moving,
//                  so a texel that hovers round one value is held at a low
//                  cutoff while one that is really going somewhere is let
//                  through at once; a texel whose guide colour moved passes
//                  straight, and a dead band holds changes too small to see
//   Cut hold       hysteresis on the diorama's cut test, so a triangle across
//                  a depth step near the threshold stops flickering in and out
//   Mesh ramp      the diorama's mesh eased from the last map to the new one
//                  over a share of the map period at the display rate, rather
//                  than stepping at the depth rate (and the same for the
//                  screen's warp, off by default)
//   Range lock     the range's ends and the relief share held while they move
//                  by less than a band, followed at once past it and started
//                  again on a confirmed cut
//
// Pure arithmetic on plain arrays, so the host tests and the desktop
// measurement (tools/round9/steady.c) run exactly this.
#ifndef XR_STEADY_H
#define XR_STEADY_H

#include "xr_shared.h"

typedef struct {
    // The cutoff of a texel at rest, Hz; 0 or less turns the filter off
    float minCutoffHz;
    // How far the cutoff rises per unit of the texel's speed, which is
    // measured in spans of the depth range a second
    float beta;
    // The cutoff of the speed's own smoothing, Hz
    float dCutoffHz;
    // Changes smaller than this share of the span are held, 0 off
    float deadband;
    // A texel whose guide colour moved by more than this (R+G+B bytes) since
    // the last map passes straight through, 0 off
    int guideThresh;
} SteadyParams;

// From the Diorama tab's lanes (TUNE_ ids, whole units)
void steadyParamsFromTune(const int* tune, SteadyParams* p);
// Whether p does anything
int steadyOn(const SteadyParams* p);

// The smoothing factor of a one pole at cutoff fc over dt: 1 / (1 + 1 / (2
// pi fc dt)), 1 for no cutoff
float steadyAlpha(float cutoffHz, float dtSec);

// A texel passes straight through when any guide texel this many texels
// away or nearer moved: the model's depth edge is softer and wider than the
// colour edge it follows, so a mask of the colour alone leaves the edge's
// outer texels behind on a moving object
#define STEADY_PASS_RADIUS 2
// Round 11: that radius was set on 512x288 maps; the model's edge is as wide
// a share of the picture at any size, so on a finer map it reaches as many
// more texels (2 at a short side of 288, 4 at 576)
#define STEADY_PASS_SHORT 288
int steadyPassRadius(int w, int h);

// One map's step over w by h texels. v is the newest map (top row first),
// x the filtered map, dx each texel's smoothed speed and out what is drawn
// (x through the dead band), all w by h and updated in place; guides are
// RGBA bottom row first as read back, prevGuide NULL when there is none, and
// mask and tmp w by h bytes of scratch. span is the depth range the map is
// drawn over (raw units), which sets the scale of the speed and the dead
// band. A seed starts every texel at v. Returns how many texels passed
// straight through on their colour.
int steadyBlend(float* x, float* dx, float* out, const float* v, const unsigned char* guide,
                const unsigned char* prevGuide, unsigned char* mask, unsigned char* tmp, int w,
                int h, float dtSec, float span, const SteadyParams* p, int seed);

// The moved mask (top row first, 1 moved) of two guides, grown by radius in
// both axes; tmp is scratch. Returns how many texels it holds.
int steadyMotionMask(const unsigned char* guide, const unsigned char* prevGuide, int w, int h,
                     int thresh, int radius, unsigned char* mask, unsigned char* tmp);

// The cut test with hysteresis: a vertex that was cut stays cut until its
// step falls under cut * (1 - hold), one that was not is cut only past
// cut * (1 + hold). hold 0 is the plain test, cut 0 cuts nothing.
int steadyCut(int wasCut, float edge, float cut, float hold);

// The mesh ramp: how far from the last map to the newest one to draw, 0..1,
// sinceSec after the newest landed, with maps periodSec apart and the ramp
// taking share of that period (0 a step, 1 the whole period)
float steadyRamp(float sinceSec, float periodSec, float share);

// The range lock: the ends and the share held inside a band, followed past
// it, and taken as they are on a reset
typedef struct {
    float lo, hi, share;
    int valid;
} SteadyLock;

// lock 0..1: the band is lock * STEADY_LOCK_BAND of the span for the ends and
// lock * STEADY_LOCK_BAND of the share for the share. Inside it a held value
// drifts towards the new one over STEADY_LOCK_DRIFT_S; past it it jumps to it.
#define STEADY_LOCK_BAND 0.08f
#define STEADY_LOCK_DRIFT_S 4.0f
void steadyLockStep(SteadyLock* s, float* lo, float* hi, float* share, float lock, float dtSec,
                    int reset);

#endif
