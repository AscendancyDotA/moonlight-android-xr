// Round 8: how much of the relief a scene gets. ZipDepth puts out affine
// invariant inverse depth (its evaluator aligns scale and shift by least
// squares in disparity space), so its numbers carry no distance and every
// map used to be stretched over the whole of 0..1: a desktop with half a
// metre of real depth stood as deep as a landscape. The modes here keep that
// as one choice among others, each switchable on the Range page:
//
//   Normalized  the 2nd..98th percentile range to 0..1, as before (iw3's
//               default minmax, with an optional window like its converter's)
//   Max         iw3's "max" normalisation: the map over its top, the bottom
//               not stretched to 0 (true proportions only for a shift free
//               disparity, which ZipDepth's raw output is not), drawn as the
//               share of the relief it spans so it stays round the plane
//   Fixed       the range as Normalized, but the relief scaled by the scene's
//               raw spread against a long term reference of it
//   Learned     a tiny network on 64 quantiles of the map (iw3's
//               da3mono_disparity idea) gives the shift that makes the map a
//               shift free disparity, and the nearest distance in metres;
//               then max normalised (as the share of the relief it spans),
//               or turned into metres for Cap at range and Real size
//
// and two things on top of any mode: iw3's foreground scale curves (mapper.py)
// and a flat content detector that lowers the relief on desktops and UI.
// Pure arithmetic on plain arrays, so the host tests and the desktop lab
// (through a shared library) run exactly this.
#ifndef XR_DEPTHRANGE_H
#define XR_DEPTHRANGE_H

#include "xr_shared.h"

// The quantiles the learned shift reads, as iw3's DA3 mono disparity does
#define RANGE_FEATURES 64
// Bins of the histogram the quantiles come from
#define RANGE_HIST_BINS 1024
// The windowed range, iw3 converter style: the widest of the last N maps
#define RANGE_WINDOW_MAX 120
// Fixed scale's reference spread before the session has its own: the median
// 2..98 % spread of ZipDepth's raw output over the round 8 lab's frames
#define RANGE_FIXED_PRIOR 0.1233f
// Flat content: a texel whose summed RGB step to its right and lower
// neighbours is at most this is uniform (unless darker than RANGE_FLAT_DARK),
// at least RANGE_FLAT_EDGE_DIFF a hard edge; the score rises with the
// uniform share over U0..U1 and the hard edge share over E0..E1
#define RANGE_FLAT_UNIFORM_DIFF 3
#define RANGE_FLAT_DARK 24
#define RANGE_FLAT_EDGE_DIFF 120
#define RANGE_FLAT_U0 0.30f
#define RANGE_FLAT_U1 0.60f
#define RANGE_FLAT_E0 0.004f
#define RANGE_FLAT_E1 0.020f
// The learned shift's outputs are held to these (logs)
#define RANGE_LOG_SHIFT_MIN -6.9f
#define RANGE_LOG_SHIFT_MAX 6.9f
#define RANGE_LOG_NEAR_MIN -2.3f
#define RANGE_LOG_NEAR_MAX 6.2f

typedef struct {
    int mode;           // RANGE_MODE_
    int scaleKind;      // RANGE_SCALE_
    float fgScale;      // iw3 foreground scale, -3..3
    int window;         // maps the range is the widest of, 1 = this map's own
    float tauS;         // the range's time constant (the Depth filters page)
    float fixedGain;    // Fixed: relief per reference spread, 1 = the reference
    float fixedTauS;    // Fixed: the reference's time constant, seconds
    float reliefCap;    // the most relief any mode but Normalized gives, 1 = full
    float capM;         // Cap at range: the distance full relief stands for
    float knee;         // its soft knee, 0 hard clip .. 1 soft from the start
    float realCmPerM;   // Real size: cm of relief per metre of the scene
    float flatStrength; // how far flat content lowers the relief, 0..1
    // A fit from elsewhere in place of the network (a metric model's map
    // fitted to ZipDepth's, the desktop lab's teachers): used when > 0
    float externalShift, externalNearM;
    // Round 12: which learned network (RANGE_NET_), and the depth model's
    // picture summary for this map (RANGE_EMBED floats) or NULL when the
    // model gives none, where round 12's network falls back to its
    // histogram only version
    int net;
    const float* embed;
} RangeParams;

typedef struct {
    // The windowed range
    float wlo[RANGE_WINDOW_MAX], whi[RANGE_WINDOW_MAX];
    int wcount, wpos;
    // Smoothed range (both ends)
    float lo, hi;
    int valid;
    // Fixed: the long term reference spread
    float refSpan;
    int refValid;
    // Learned: the shift (log) and the nearest distance (log metres)
    float logShift, logNear;
    int learnedValid;
    // Flat content score, smoothed
    float flat;
    int flatValid;
    int lastMode;
} RangeState;

typedef struct {
    // x = (raw - lo) / (hi - lo) is what every mode starts from
    float lo, hi;
    // Learned: x at infinity is -shift
    float shift;
    // Learned: metres at x = 1 (nearest) and x = 0 (farthest, 0 = infinity),
    // and the far end after the cap's knee
    float nearM, farM, capFarM;
    // The share of the relief this map gets, where it does not need the
    // diorama's own size (everything but Real size)
    float relief;
    // Real size: metres of scene the relief spans, after the cap
    float spanM;
    // The raw spread and the Fixed reference, for the stats
    float span, refSpan;
    float flat;
    int mode, scaleKind;
    // Round 12: whether the picture aware head ran on this map
    int embedUsed;
} RangeOut;

void rangeParamsDefault(RangeParams* p);
// From the Diorama tab's lanes (TUNE_ ids, whole units) and the range's
// time constant in seconds
void rangeParamsFromTune(const int* tune, float tauS, RangeParams* p);
// Whether p asks for nothing but round 7's range, so the stage thread can
// take its old path bit for bit
int rangeIsLegacy(const RangeParams* p);
void rangeReset(RangeState* s);

// The 64 features of a map: quantiles of x over its own robust range, from
// 0.5 % to 99.5 %, the 2nd..98th percentiles being 0 and 1 by definition, so
// they can run a little outside. The robust range goes to *lo, *hi.
void rangeFeatures(const float* raw, int count, float* feat, float* lo, float* hi);

// The learned shift network: features and the log of the raw 2..98 % spread
// in (the spread only where the trained network takes it), log shift and log
// nearest metres out
void rangeNet(const float* feat, float logSpan, float* logShift, float* logNear);

// The learned networks (RangeParams.net)
#define RANGE_NET_R12 0
#define RANGE_NET_R11 1

// Round 12's: the picture aware head with the picture summary (embed, NULL
// for none), else its histogram only version, both distilled from Depth
// Anything 3 Metric at a fixed field of view
void rangeNet12(const float* feat, float logSpan, const float* embed, float* logShift, float* logNear);

// Whether a Range mode value is the learned range (either network)
int rangeModeLearned(int mode);

// The flat content score of a guide (RGBA bytes, w by h): 0 a natural
// picture, 1 a desktop or UI (large exactly uniform areas with hard edges)
float rangeFlatScore(const unsigned char* rgba, int w, int h);

// One map's step: the range, reference, shift and flat score moved on by
// dtSec, or started again on reset. guide may be NULL (no flat score).
void rangeStep(RangeState* s, const RangeParams* p, const float* raw, int count,
               const unsigned char* guide, int gw, int gh, float dtSec, int reset,
               RangeOut* out);

// The value a raw texel gets in 0..1 under o and p (before the foreground
// curve), not finite reading as the far end
float rangeValue(const RangeOut* o, const RangeParams* p, float raw);

// The whole map: raw top row first to norm bottom row first, as
// depthNormalize, with the foreground curve
void rangeApply(const RangeOut* o, const RangeParams* p, const float* raw, float* norm,
                int w, int h);

// iw3's foreground scale curves (iw3/mapper.py, MIT): the relative mul
// levels inv_mul_3..mul_3 at -3..3, a fraction blending the two either side
float rangeMapper(float x, float fgScale);

// The share of the relief to draw, for a relief that is reliefDepthM metres
// deep in the room (the diorama's relief times its width): Real size needs
// it, every other mode has it in o->relief already
float rangeRelief(const RangeOut* o, const RangeParams* p, float reliefDepthM);

// The soft cap: z up to capM*(1-knee) as it is, then bending to capM
float rangeSoftCap(float z, float capM, float knee);

const char* rangeModeName(int mode);

// The stats line: the mode, what it fitted (metres of the scene for the
// learned shift) and the share of the relief drawn
void rangeDescribe(const RangeOut* o, const RangeParams* p, float share, char* buf, int size);

#endif
