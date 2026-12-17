
// CPU filtering of the depth model output: the robust range the map is
// normalised against, the low pass that splits it into overall shape and
// local detail, the averages over time, and the scene cut detector on the
// model input. Plain arrays in and out, so it builds anywhere.

#ifndef XR_DEPTHMAP_H
#define XR_DEPTHMAP_H

#include <math.h>

#include "xr_shared.h"

// Bins for the percentile search over the model output
#define DEPTH_HIST_BINS 512

// Only finite values count toward the range, so a NaN or an infinity out of
// the model cannot become it
void robustRange(const float* v, int count, float* outLo, float* outHi);

// The narrowest a range starting at lo may be: 1e-6 near zero, and more at
// larger values, so hi - lo never rounds to nothing and one over it stays
// finite
float depthSpanFloor(float lo);

// A model output value as the map reads it: anything not finite reads as lo,
// the far end of the range, rather than going into the smoothing and staying
static inline float depthRead(float v, float lo) {
    return isfinite(v) ? v : lo;
}

// The stage thread's per texel passes, here rather than beside the GL that
// feeds them so the host tests can check and time them.
//
// A readback, RGBA with the bottom row first as GL gives it, into the model's
// input: RGB floats in 0..1 with the top row first.
void depthUnpackRgba(const unsigned char* rgba, float* rgb, int w, int h);

// The model's map, top row first, into 0..1 against the range, bottom row
// first as the texture wants it. A value not finite reads as lo.
void depthNormalize(const float* raw, float* norm, int w, int h, float lo, float rangeLo,
                    float scale);

// The upload: guide colour from the model input (top row first) in RGB and
// the depth in alpha, both bottom row first. With low, the map split into
// shape and detail and remapped about conv by kg and kl; without, as it is.
void depthPack(const float* guide, const float* norm, const float* low, unsigned char* dst,
               int w, int h, float conv, float kg, float kl);

// The same upload with the guide taken straight from the readback's bytes,
// which are already bottom row first and RGBA: each row copied whole and the
// depth written over its alpha. Measured at about a third of depthPack's time,
// which spends most of its own turning the guide back from floats.
void depthPackBytes(const unsigned char* guideRgba, const float* norm, const float* low,
                    unsigned char* dst, int w, int h, float conv, float kg, float kl);

// A w by h map, rx and ry the box radius across and down
void lowPass(const float* src, float* dst, float* scratch, float* colSums, int w, int h,
             int rx, int ry);

// Whether a depth map of w by h fits: DEPTH_SHORT_MIN up to DEPTH_TEX_W_MAX
// by DEPTH_TEX_H_MAX and DEPTH_PIXELS_MAX texels, both sides multiples of 8
int depthSizeOk(int w, int h);

// A size that keeps the picture's shape, for its height over width: the
// short side as given, clamped to DEPTH_SHORT_MIN..DEPTH_SHORT_MAX and
// rounded to DEPTH_SHORT_STEP, the long one following the picture rounded to
// the same step and capped at DEPTH_ASPECT_MAX times the short one and
// DEPTH_LONG_MAX. Returns the number of mip levels of that size. The same
// rule as DepthInput on the Java side, which the depth model's input follows.
int depthShapedSize(int shortSide, float heightOverWidth, int* outW, int* outH);

// The GPU storage a session's depth staging starts at, one side of it (0
// across, 1 down): the reserved size itself when it is small, else 512x288
// turned the way the reserved size is, which the first maps grow from
int depthInitialEdge(int w, int h, int down);

// iw3's edge dilation (iw3/dilation.py dilate_edge, MIT), on a w by h map in
// place, n passes over both axes. Each pass weights every texel by how far
// its 3x3 neighbourhood's range stands out from the map's mean range
// (standardised, clamped to +-3, then scaled to 0..1 over the map) and moves
// it that far towards the 3x3 maximum of the map's 3x3 gaussian, so the near
// (larger) side of every depth edge grows over it and the warp's gap opens in
// the background rather than tearing the near object. a, b and c are scratch
// maps of w by h.
void depthEdgeDilate(float* d, float* a, float* b, float* c, int w, int h, int n);

// Both averages below step over real time rather than once per map, so they
// settle in the same time whatever rate the model manages. The time since the
// last map counts as at least 1/60 s, so a burst of maps cannot stall them,
// and at most a second, so one map after a pause cannot count for more.
#define DEPTH_TAU_DT_MIN_S (1.0f / 60.0f)
#define DEPTH_TAU_DT_MAX_S 1.0f

// Time constants in milliseconds. The per texel average takes the model's
// flicker off without a lag the eye follows. The range is much slower on
// purpose: it should follow the scene, not the frame. The maxima are only for
// the debug knobs.
#define DEPTH_TAU_DEFAULT_MS 30
#define DEPTH_TAU_MAX_MS 10000
#define DEPTH_RANGE_TAU_DEFAULT_MS 150
#define DEPTH_RANGE_TAU_MAX_MS 10000

// How far a texel moves towards the newest map: 1 - exp(-dt / tau) with dt
// held to the limits above, and 1, no averaging, when tau is 0
float depthTauAlpha(float dtSec, float tauSec);

// Each texel of avg a step of alpha towards v, or v itself on a seed. A value
// that is not finite leaves its texel alone, and a texel that is not finite
// takes the next value that is, so one NaN out of the model cannot stay.
void depthTauBlend(float* avg, const float* v, int count, float alpha, int seed);

// The range the map is normalised against, smoothed the same way. A relative
// depth model re-normalises every frame, so without this the whole scene's
// depth breathes with whatever happens to be nearest and furthest in shot,
// which reads as the picture swelling and shrinking on a pan. A confirmed cut
// starts it again rather than waiting it out.
typedef struct {
    float lo, hi;
    int valid;
} DepthRange;

// A step towards this map's lo and hi, or the two taken as they are when the
// range holds nothing yet or tau is 0
void depthRangeStep(DepthRange* r, float lo, float hi, float dtSec, float tauSec);

// One over the span, held to at least depthSpanFloor(lo): the two ends are
// smoothed apart, and a span that rounds to nothing would make every texel of
// the map NaN
float depthRangeScale(const DepthRange* r);

// Scene cuts, found on the model input before the model runs. Each capture is
// boiled down to a grid of box averaged luma and a coarse luma histogram, and
// compared with the captures before it.
#define DEPTH_CUT_GRID 16
#define DEPTH_CUT_BINS 16

typedef struct {
    float grid[DEPTH_CUT_GRID * DEPTH_CUT_GRID];
    float hist[DEPTH_CUT_BINS];
} DepthThumb;

// From a w by h RGB float image, 0..1. An image smaller than the grid on
// either side gives an empty thumb.
void depthThumbMake(DepthThumb* t, const float* rgb, int w, int h);
// Mean absolute difference of the two grids, 0..1
float depthThumbDiff(const DepthThumb* a, const DepthThumb* b);
// Half the L1 distance of the two histograms, 0 the same, 1 no overlap
float depthThumbHistDiff(const DepthThumb* a, const DepthThumb* b);
// Correlation of the two grids, -1..1, and 0 when either is flat, since a
// flat grid has no layout to keep
float depthThumbCorr(const DepthThumb* a, const DepthThumb* b);

// Set from a Quest 3 log of an 81 s film reel with 31 cuts, each gate in the
// middle of the gap between the cuts and the jumps that were not cuts.
//
// A jump is a grid step over 0.06 or a histogram distance over 0.5. Every cut
// stepped the grid by 0.094 or more, and a jump that is not a cut only costs
// one map without the average, so the gates below do the rejecting.
#define DEPTH_CUT_JUMP_DIFF 0.06f
#define DEPTH_CUT_JUMP_HIST 0.50f
// The capture after a cut stays this close to it. A flash jumps back by as
// much as it jumped, which is further.
#define DEPTH_CUT_SAME_DIFF 0.06f
#define DEPTH_CUT_SAME_HIST 0.20f
// The jumps that were not cuts (an exposure pulse, fireworks, a fast zoom)
// kept the layout, the grid correlating 0.725 or more with the one before
// where no cut passed 0.505. They stood out from the steps either side 2.3
// times at most where cuts did 5 times or more. And they carried on the
// motion before them, landing at least 1.23 times as far from the capture two
// back as from the last one, where a cut stays about as far from both.
#define DEPTH_CUT_CORR_MAX 0.60f
#define DEPTH_CUT_STAND_OUT 3.0f
#define DEPTH_CUT_TWO_BACK 1.12f
// A grid whose cells vary by less than this, as a variance, is flat
#define DEPTH_CUT_FLAT 1e-5f

typedef struct {
    DepthThumb last;
    // The capture before the last one
    DepthThumb older;
    // The capture ahead of a jump that waits on the next one to confirm it
    DepthThumb before;
    int haveLast;
    int haveOlder;
    int lastJumped;
    int pending;
    // The last step's grid difference, the step into the capture ahead of
    // the waiting jump, the jump against the capture two back, and the jump
    float lastDiff;
    float settledDiff;
    float twoBackDiff;
    float jumpDiff;
    float jumpHist;
    // The last confirmed cut's correlation, for the log
    float corr;
} DepthCut;

// A capture far from the last one: the per texel average starts again
#define DEPTH_CUT_JUMP 1
// The capture after a jump stayed with the new picture, and the jump changed
// the layout, stood out from the steps around it and did not carry on the
// motion before it: the range starts again as well
#define DEPTH_CUT_CONFIRMED 2

// Takes the next capture's thumb and says what it was, as the flags above.
// On a confirmed cut diff and hist are the jump's, otherwise this step's.
int depthCutStep(DepthCut* c, const DepthThumb* t, float* diff, float* hist);

// Forgets every capture, so the next one only seeds the detector
static inline void depthCutClear(DepthCut* c) {
    c->haveLast = 0;
    c->haveOlder = 0;
    c->lastJumped = 0;
    c->pending = 0;
}

// What a capture's cut check asks of the map made from it: the per texel
// average and the range started again
#define DEPTH_RESET_TEXEL 1
#define DEPTH_RESET_RANGE 2

// The resets a depthCutStep result asks for: a jump starts the per texel
// average again, and a confirmed cut the range as well
static inline int depthCutResets(int cut) {
    return ((cut & DEPTH_CUT_JUMP) ? DEPTH_RESET_TEXEL : 0)
            | ((cut & DEPTH_CUT_CONFIRMED) ? DEPTH_RESET_RANGE : 0);
}

// The resets waiting on their maps, one set per pair of staging. A capture is
// checked as soon as it is read back, often before the map from the capture
// ahead of it has gone up, so each pair keeps its own until its map does. A
// capture that makes no map hands its resets on to the next map that is made,
// since the picture it saw is the one that carries on.
typedef struct {
    int pair[DEPTH_PAIRS];
    int carry;
} DepthResets;

// What the check on the capture now in this pair found, as the flags above
void depthResetsSet(DepthResets* r, int pair, int flags);
// The resets due at the map made from this pair, handed over and forgotten
int depthResetsTake(DepthResets* r, int pair);
// This pair's capture made no map, so its resets go to the next one made
void depthResetsDrop(DepthResets* r, int pair);


// Round 7. A still picture: the per texel average with each texel's own
// pace, alphaMove where its guide colour moved since the last map by more
// than thresh (summed R+G+B bytes) and alphaStill where it did not, so the
// model's noise on an unchanged picture is averaged out slowly while
// anything that moves follows at once. v and avg top row first, the guides
// RGBA bottom row first as read back; no previous guide counts as moved.
// Returns how many texels moved.
int depthStillBlend(float* avg, const float* v, const unsigned char* guide,
                    const unsigned char* prevGuide, int w, int h, float alphaMove,
                    float alphaStill, int thresh, int seed);
#define DEPTH_STILL_TEXEL_DIFF 24
// A map with no more than this share of its texels moved counts as still,
// so a cursor or a blinking caret does not wake it
#define DEPTH_STILL_SHARE 0.002f
// Still for this long, the map is frozen as it stands until something moves
#define DEPTH_STILL_HOLD_S 1.0f
typedef struct {
    float stillSec;
    int frozen;
} DepthStill;
// Steps the stillness on by one map; returns whether the map is frozen
int depthStillStep(DepthStill* s, int moving, int count, float dtSec, float holdSec);

// The filters on the normalised map (0..1, any row order), each blended in
// by strength 0..1 and a no-op at 0. tmp is a scratch map of w by h.
// A 3x3 median
void depthMedian3(float* d, float* tmp, int w, int h, float strength);
// A 5x5 bilateral weighted by the guide's colour (RGBA bytes in the map's
// row order), so depth is smoothed within a surface and not across a colour
// edge
void depthJointBilateral(float* d, const unsigned char* guide, float* tmp, int w, int h,
                         float strength);
// Stair steps taken out of depth edges: a five tap average along each edge
// (FXAA-like), where the gradient is; the cheap stand in for iw3's depth_aa
void depthEdgeAntiAlias(float* d, float* tmp, int w, int h, float strength);
// The quadric (tilt and bowl) a least squares fit finds in the map taken out
// by strength, its level kept; coef gets the fit (1, x, y, x2, xy, y2 over
// -1..1) when not NULL. Returns 0 when nothing was done.
int depthFlatten(float* d, int w, int h, float strength, float coef[6]);

// Round 11: the input hold (TUNE_INPUT_HOLD). The downscaled capture rgba
// (w by h RGBA) against what the model was last given (held, the same size):
// a texel whose largest channel change is over thresh, or that has such a
// texel within radius, takes the new colour, every other keeps the held one;
// seed takes them all. mask and tmp are w by h bytes of scratch. Returns how
// many texels took the new colour.
// The neighbourhood a moved texel takes with it: a moving edge's soft
// fringe in the box filtered capture is a texel or so wide
#define DEPTH_INPUT_HOLD_RADIUS 1
int depthInputHold(const unsigned char* rgba, unsigned char* held, unsigned char* mask,
                   unsigned char* tmp, int w, int h, int thresh, int radius, int seed);

// Round 11's jitter probe on the input: the mean absolute change per channel
// in 8 bit levels between two captures of the same size, and the share of
// texels whose largest channel change is over thresh
void depthInputChange(const unsigned char* a, const unsigned char* b, int w, int h, int thresh,
                      float* meanLevels, float* overShare);

// The probe on the model: the mean absolute change between two raw maps of
// count texels, as a share of span
float depthRawChange(const float* a, const float* b, int count, float span);

// Round 14: the gauge of the depth model's output. ZipDepth gives an affine
// invariant inverse depth: its map is only defined up to a scale and a shift,
// and both move a little with every run on a picture that has any noise in
// it. That move is the same for every texel, so the whole diorama swells and
// sinks with each map (the screen only gains or loses a fraction of a pixel
// of disparity). It carries no information, so each new map is put on the
// scale and shift of the one before it by a robust fit over all its texels
// (far more exact than the two percentiles the range reads) before anything
// else sees it. Nothing is averaged over time: a texel that really changed
// shows at once, only the meaningless scale and shift are held.
typedef struct {
    // aligned = a * raw + b, the gauge in force
    float a, b;
    // How alike the last map was to the one before it, and whether that was
    // close enough to be the same scene
    float corr;
    int same;
    // What the last fit took out, against the map before: the scale's change
    // and the shift as a share of the map's spread (for the stats)
    float tookScale, tookShift;
    int valid;
} DepthGauge;

// Two maps this alike are one scene and the fit is trusted in full; under
// GAUGE_CORR_NONE not at all (the gauge in force is kept), between eased
#define GAUGE_CORR_SAME 0.97f
#define GAUGE_CORR_NONE 0.85f
// The gauge drifts back to the model's own over about this long, so the raw
// spread the learned range reads stays the model's in the long run
#define GAUGE_LEAK_S 4.0f
// A scale further from the model's own than this is no gauge but a mistake
#define GAUGE_SCALE_MAX 1.5f
// About this many texels are read for the fit
#define GAUGE_SAMPLES 24000
// While two maps are the same scene the range (its ends, the learned shift
// and distance) follows no faster than this, whatever its own time constant
// says: the two percentiles it reads are noisy on every map, and on one
// scene that noise is all a faster range would add
#define GAUGE_RANGE_TAU_S 1.0f

// One map: raw (w x h, the model's output) is fitted to ref (the last map as
// it left here) and rewritten on ref's scale and shift, then kept in ref.
// strength 0..1 is how much of the fit is applied (0 leaves raw alone and
// forgets the gauge), dtSec the time since the last map, reset starts again
// from this map (a scene cut, a new size). Returns whether the two maps
// were the same scene.
int depthGaugeStep(DepthGauge* g, float* raw, float* ref, int w, int h, float strength,
                   float dtSec, int reset);

#endif
