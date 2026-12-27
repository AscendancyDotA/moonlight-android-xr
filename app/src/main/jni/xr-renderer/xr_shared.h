// Every value the native renderer and the Java side have to agree on: the
// protocol of the per frame input array, the ids of the settings the panel
// reports, and the size and layout of every sheet of art Java draws and this
// side hit tests. The build turns this file into XrShared.java, so a value
// changed here moves both sides together and nothing has to be kept in step
// by hand.
//
// Only plain integer and float constants, and expressions over ones defined
// above them, since that is all the generator reads. No casts, no macros with
// arguments, and nothing that only means something in C.

#ifndef XR_SHARED_H
#define XR_SHARED_H

// Levels of the file log
#define FILE_LOG_OFF 0
#define FILE_LOG_BASIC 1
#define FILE_LOG_VERBOSE 2

// Return codes for waitBeginFrame
#define FRAME_EXIT   -1
#define FRAME_IDLE    0
#define FRAME_RENDER  1

// Where the session stands for the hold a removed headset gets: focused, gone
// to stopping or idle after a first focus, or anything else
#define PRESENCE_OTHER   0
#define PRESENCE_FOCUSED 1
#define PRESENCE_AWAY    2

// Synthetic depth patterns for the stereo test path
#define DEPTH_MODE_OFF   0
#define DEPTH_MODE_FLAT  1
#define DEPTH_MODE_RAMP  2
#define DEPTH_MODE_BLOB  3
// Tints each eye instead of warping, so eye routing can be checked by
// closing one eye rather than by judging depth
#define DEPTH_MODE_EYETEST 4
// Draws a synthetic bar through the warp and reads back where it landed in
// each eye, so the shift direction is measured rather than eyeballed
#define DEPTH_MODE_SHIFTTEST 5
// Real depth from a model, ZipDepth or MiDaS, run in Java on LiteRT
#define DEPTH_MODE_MODEL 6

// The depth map is the size of the model input it is made from. MiDaS and
// the Gen 1 ZipDepth run one square size; ZipDepth on a Gen 2 headset runs
// one export resized at run time, so its input keeps the cropped picture's
// shape the way iw3 feeds its depth models: the short side is chosen, Auto's
// steps, a preset or any multiple of DEPTH_SHORT_STEP from DEPTH_SHORT_MIN to
// DEPTH_SHORT_MAX, and the long side follows the picture rounded to the same
// step, at most DEPTH_ASPECT_MAX times the short side and DEPTH_LONG_MAX. The
// staging is reserved for DEPTH_PIXELS_MAX and only touched as far as a map
// reaches. The default is what a size out of range falls back to.
#define DEPTH_TEX_SIZE_DEFAULT 256
#define DEPTH_SHORT_MIN 32
#define DEPTH_SHORT_MAX 1440
#define DEPTH_SHORT_STEP 32
#define DEPTH_SHORT_DEFAULT 384
#define DEPTH_LONG_MAX 3840
#define DEPTH_ASPECT_MAX 4
#define DEPTH_TEX_W_MAX DEPTH_LONG_MAX
#define DEPTH_TEX_H_MAX DEPTH_LONG_MAX
#define DEPTH_PIXELS_MAX (DEPTH_LONG_MAX * DEPTH_SHORT_MAX)
// Short sides from here up ran no session on a headset before round 3 (the
// 768x448 step ended one on a Quest 3), so the 3D tab marks them experimental
#define DEPTH_SHORT_EXPERIMENTAL 448

// What fills the gaps the warp opens beside a near edge: nothing, the
// background's last row of pixels carried across like iw3's forward fill,
// the background layer the inpaint pass diffuses in under the edges, or
// iw3's light masked inpainting network run on each eye's warp at its own
// size and rate, with the fill carried where its result is missing or stale
#define HOLE_FILL_OFF 0
#define HOLE_FILL_FILL 1
#define HOLE_FILL_INPAINT 2
#define HOLE_FILL_NET 3
#define HOLE_FILL_COUNT 4
// The network's input: a short side like the inpaint layer's, any multiple of
// DEPTH_SHORT_STEP from DEPTH_SHORT_MIN to DEPTH_SHORT_MAX, the picture's
// shape, padded to multiples of NET_FILL_MOD with the edge repeated for the
// network, and its rate in eye pairs a second, 0 for one pair with every
// depth map
#define NET_FILL_SHORT_DEFAULT 256
#define NET_FILL_MOD 64
#define NET_FILL_RATE_DEPTH 0
// Pairs a second, fractions allowed, the depth rate's range
#define NET_FILL_RATE_MIN 0.25f
#define NET_FILL_RATE_MAX 240.0f
// Where the warp's stretch marks a pixel as a hole for the network, the
// same threshold the fills start at
#define NET_FILL_HOLE_STRETCH 1.6f
// The inpaint layer's short side, any multiple of DEPTH_SHORT_STEP from
// DEPTH_SHORT_MIN to DEPTH_SHORT_MAX, and its rate in layers a second, 0 for
// one with every depth map
#define INPAINT_SHORT_DEFAULT 256
#define INPAINT_RATE_DEPTH 0
#define INPAINT_RATE_MAX 90
// iw3's edge dilation of the depth map, iterations
#define EDGE_DILATION_MAX 4
#define EDGE_DILATION_DEFAULT 2

// ZipDepth's detail on a Gen 2 headset: Auto's steps, short sides of 224,
// 288, 352 and 384. Auto starts on Medium and steps between them to hold the
// depth rate the settings ask for; any other short side is a choice of its
// own, from a preset cell, the cells that step it or the 2d settings.
#define DEPTH_DETAIL_AUTO   0
#define DEPTH_DETAIL_LOW    1
#define DEPTH_DETAIL_MEDIUM 2
#define DEPTH_DETAIL_HIGH   3
#define DEPTH_DETAIL_NATIVE 4
#define DEPTH_DETAIL_COUNT  5
// The 3D tab's detail cells: Auto, three short sides and a step down and up
// by DEPTH_SHORT_STEP from whatever runs. The step cells never ring.
#define DETAIL_CELL_AUTO 0
#define DETAIL_CELL_DOWN 4
#define DETAIL_CELL_UP 5
#define DETAIL_CELLS 6

// What of the stream is picture: all of it, what the black bar detector finds,
// a 4:3 picture pillarboxed in the frame, a cinema picture letterboxed in it,
// or the four edges stored in the settings. The order is the cells' and the
// preference's.
#define CROP_MODE_OFF    0
#define CROP_MODE_AUTO   1
#define CROP_MODE_4_3    2
#define CROP_MODE_CINEMA 3
#define CROP_MODE_CUSTOM 4
#define CROP_MODE_COUNT  5

// The bar detector's sample of the uncropped frame
#define BARS_W 160
#define BARS_H 90

// Sets of depth staging a capture travels in: the readback, the model input
// it is turned into and the output the model writes. Two, so one capture can
// be read back and the last map uploaded while the model runs the other.
#define DEPTH_PAIRS 2

// How many depth maps a second the model may make, the setting's range and
// its starting points: 20 is what every third frame of a 60 fps stream gave,
// 12 every sixth of a Gen 1 headset's 72
// Depth maps a second: any number from a map every four seconds to more than
// any display shows, fractions included. Over the display's rate it is one
// map a new frame at most, as fast as the pipeline goes.
#define DEPTH_RATE_MIN 0.25f
// Round 13: how the frame loop and the depth model share the GPU. Off is round
// 12: every context at the default priority and a new map's first frame
// waiting on the GPU for its upload. Model low puts the model's own contexts
// below the frame's and takes a map only once its upload is done; Frame first
// also asks the frame loop's context for high priority, so a frame is never
// queued behind a model run (the diorama's projection layer shows a frame
// that misses the display with its head translation uncorrected).
#define GPU_PRIORITY_OFF 0
#define GPU_PRIORITY_MODEL_LOW 1
#define GPU_PRIORITY_FRAME_FIRST 2
#define GPU_PRIORITY_DEFAULT GPU_PRIORITY_FRAME_FIRST
#define DEPTH_RATE_MAX 240.0f
#define DEPTH_RATE_DEFAULT 20
#define DEPTH_RATE_GEN1 12
// On Auto, the governor's cuts for the frame budget stop here (or at the
// setting, if that is lower) and step the display rate instead: a map every
// few seconds is a choice, not something to drift into. A fixed rate is
// never cut at all.
#define DEPTH_CUT_FLOOR 5.0f

// How the 3D is shown: the warped picture on its screen, or the picture and
// its depth as a relief object standing where the screen is (xr_diorama.c)
#define VIEW_MODE_SCREEN 0
#define VIEW_MODE_DIORAMA 1
// The diorama's grid, vertices along the picture's long side; the short side
// follows the depth map's aspect
#define DIORAMA_GRID_MIN 16
#define DIORAMA_GRID_MAX 1024
#define DIORAMA_GRID_DEFAULT 256
// How far the nearest depth stands out of the back plane, in widths of the
// object
#define DIORAMA_RELIEF_MIN 0.0f
#define DIORAMA_RELIEF_MAX 2.0f
#define DIORAMA_RELIEF_DEFAULT 0.3f
// A step in curved depth (0..1) to a neighbouring vertex past which the
// triangles there are cut away; 0 cuts nothing
#define DIORAMA_CUT_MAX 1.0f
#define DIORAMA_CUT_DEFAULT 0.06f
// The depth curve, -1 spreads the far depths, 1 the near ones
#define DIORAMA_CURVE_MIN -1.0f
#define DIORAMA_CURVE_MAX 1.0f
#define DIORAMA_CURVE_DEFAULT 0.0f
// What shows through a cut: nothing, a dark copy of the picture on the back
// plane, or a blurred one
#define DIORAMA_BACK_OFF 0
#define DIORAMA_BACK_DARK 1
#define DIORAMA_BACK_BLUR 2
#define DIORAMA_BACK_COUNT 3

// The Diorama tab (round 7): every value of the diorama's look and every
// depth map filter, each a track of whole units with its own lane, live in
// both views. Two pages of rows under a page switch, and an A/B button that
// flips the last value moved between where it is and off. A value's id is
// its place in this list; page 0 holds the first TUNE_PAGE0_ROWS, page 1 the
// rest. Java stores each under its own key (Tune.java), the native side keeps
// them in force (xr_tune.c).
#define TUNE_VIEW 0
#define TUNE_GRID 1
#define TUNE_RELIEF 2
#define TUNE_PLANE 3
#define TUNE_CUT 4
#define TUNE_CURVE 5
#define TUNE_BACKDROP 6
#define TUNE_BOX 7
#define TUNE_BOX_WIDTH 8
#define TUNE_SHARPEN 9
#define TUNE_RES 10
#define TUNE_FLATTEN 11
#define TUNE_TEMPORAL 12
#define TUNE_RANGE 13
#define TUNE_STILL 14
#define TUNE_FREEZE 15
#define TUNE_MEDIAN 16
#define TUNE_BILATERAL 17
#define TUNE_DEPTH_AA 18
#define TUNE_DILATION 19
#define TUNE_HOLES 20
#define TUNE_MERGE 21
// Round 8's Range page: how much of the relief a scene gets (xr_depthrange.h)
#define TUNE_RANGE_MODE 22
#define TUNE_FG_SCALE 23
#define TUNE_RANGE_WINDOW 24
#define TUNE_FIXED_GAIN 25
#define TUNE_FIXED_TAU 26
#define TUNE_RELIEF_CAP 27
#define TUNE_METRIC_SCALE 28
#define TUNE_CAP_M 29
#define TUNE_KNEE 30
#define TUNE_REAL_CM 31
#define TUNE_FLAT 32
// Round 9's Steady page: a depth that holds still without lagging
// (xr_steady.h)
#define TUNE_STEADY 33
#define TUNE_STEADY_SPEED 34
#define TUNE_DEADBAND 35
#define TUNE_MOTION_PASS 36
#define TUNE_CUT_HOLD 37
#define TUNE_MESH_RAMP 38
#define TUNE_SCREEN_RAMP 39
#define TUNE_RANGE_LOCK 40
// Round 10's World page: the diorama as a small 3D world seen through the
// picture's camera rather than a relief (xr_diorama.h, DioramaPersp)
#define TUNE_PROJECTION 41
#define TUNE_PERSP 42
#define TUNE_FOV 43
#define TUNE_PERSP_SIZE 44
#define TUNE_DEPTH_RATIO 45
#define TUNE_ANCHOR 46
// Round 11, appended so the stored slots (one comma list in id order) keep
// their meaning: two more rows of the Steady page and five of the World page
// (tunePageRows/tuneIdAt map them there)
#define TUNE_INPUT_HOLD 47
#define TUNE_GRID_FILTER 48
#define TUNE_DISTANCE 49
#define TUNE_TRUE_SCALE 50
#define TUNE_DIST_FOLLOW 51
#define TUNE_UI_PLACE 52
#define TUNE_POINTER_DIST 53
// Round 14, appended again: two more rows of the Steady page, shown ahead
// of round 11's two
#define TUNE_GAUGE 54
#define TUNE_PULSE_TEST 55
#define TUNE_COUNT 56
#define TUNE_STEADY_EXTRA_FIRST TUNE_INPUT_HOLD
#define TUNE_STEADY_EXTRA_ROWS 2
#define TUNE_STEADY_EXTRA2_FIRST TUNE_GAUGE
#define TUNE_STEADY_EXTRA2_ROWS 2
#define TUNE_WORLD_EXTRA_FIRST TUNE_DISTANCE
#define TUNE_WORLD_EXTRA_ROWS 5
#define TUNE_PAGE0_ROWS 12
// Page 1 (Depth filters) ends where the Range page begins, the Range page
// where the Steady page does and the Steady page where the World page does
#define TUNE_PAGE2_FIRST TUNE_RANGE_MODE
#define TUNE_PAGE3_FIRST TUNE_STEADY
#define TUNE_PAGE4_FIRST TUNE_PROJECTION
#define TUNE_PAGES 5
// The tab's pages: the five of values, then Presets, which has rows of
// cells of its own (COG_PRESET_ROW_)
#define TUNE_PAGE_PRESETS 5
#define COG_DIO_PAGES 6
// The most rows a page has
#define TUNE_PAGE_ROWS 12
// The lanes, in whole units: min, max, default, and the units one step of
// the track's buttons moves. The view: 0 screen, 1 diorama.
#define TUNE_VIEW_MIN 0
#define TUNE_VIEW_MAX 2
#define TUNE_VIEW_DEF 0
#define TUNE_VIEW_STEP 1
// Round 18: the third is the flat 3D screen where the diorama puts its scene and
// as large, with the depth its eyes would see (dioramaRealScreen)
#define VIEW_SCREEN 0
#define VIEW_DIORAMA 1
#define VIEW_REAL 2
// Vertices along the long side
#define TUNE_GRID_MIN 16
#define TUNE_GRID_MAX 1024
#define TUNE_GRID_DEF 256
#define TUNE_GRID_STEP 16
// Percent of the object's width from the farthest to the nearest depth
#define TUNE_RELIEF_MIN 0
#define TUNE_RELIEF_MAX 200
#define TUNE_RELIEF_DEF 30
#define TUNE_RELIEF_STEP 1
// Which depth sits on the screen plane, percent from the nearest (0: the
// whole relief in front of the screen, as round 6) to the farthest (100: all
// of it behind)
#define TUNE_PLANE_MIN 0
#define TUNE_PLANE_MAX 100
#define TUNE_PLANE_DEF 50
#define TUNE_PLANE_STEP 5
// Tenths of a percent of the depth range a step between neighbours may be
#define TUNE_CUT_MIN 0
#define TUNE_CUT_MAX 500
#define TUNE_CUT_DEF 60
#define TUNE_CUT_STEP 5
// Percent, -100 spreads the far depths, 100 the near ones
#define TUNE_CURVE_MIN -100
#define TUNE_CURVE_MAX 100
#define TUNE_CURVE_DEF 0
#define TUNE_CURVE_STEP 5
// The backdrop on the far plane, DIORAMA_BACK_ order
#define TUNE_BACKDROP_MIN 0
#define TUNE_BACKDROP_MAX 2
#define TUNE_BACKDROP_DEF 2
#define TUNE_BACKDROP_STEP 1
// The box's opacity in percent, 0 for no box, and its lines' width in pixels
#define TUNE_BOX_MIN 0
#define TUNE_BOX_MAX 100
#define TUNE_BOX_DEF 0
#define TUNE_BOX_STEP 5
#define TUNE_BOX_WIDTH_MIN 1
#define TUNE_BOX_WIDTH_MAX 8
#define TUNE_BOX_WIDTH_DEF 2
#define TUNE_BOX_WIDTH_STEP 1
// Unsharp mask on the picture, percent
#define TUNE_SHARPEN_MIN 0
#define TUNE_SHARPEN_MAX 100
#define TUNE_SHARPEN_DEF 25
#define TUNE_SHARPEN_STEP 5
// Pixels drawn per stream pixel on the object, percent; 0 is round 6's way
// (the whole view at the room's eye size)
#define TUNE_RES_MIN 0
#define TUNE_RES_MAX 200
#define TUNE_RES_DEF 100
#define TUNE_RES_STEP 10
// How much of the bowl or tilt the model puts in a flat picture is taken
// out, percent
#define TUNE_FLATTEN_MIN 0
#define TUNE_FLATTEN_MAX 100
#define TUNE_FLATTEN_DEF 0
#define TUNE_FLATTEN_STEP 10
// The per texel average's time constant, ms, 0 off. Off by default since
// round 9: at any setting that steadies a still picture it trails real
// motion, which the Steady filter (TUNE_STEADY) does not
#define TUNE_TEMPORAL_MIN 0
#define TUNE_TEMPORAL_MAX 2000
#define TUNE_TEMPORAL_DEF 0
#define TUNE_TEMPORAL_STEP 10
// The depth range's time constant, ms, 0 is a range of its own per map
#define TUNE_RANGE_MIN 0
#define TUNE_RANGE_MAX 5000
#define TUNE_RANGE_DEF 1000
#define TUNE_RANGE_STEP 50
// Texels whose colour has not moved are averaged this much more slowly
// (off by default since round 9: a new object took 1.5 s to stand out, its
// colour still after the map it appeared on),
// percent, 0 off
#define TUNE_STILL_MIN 0
#define TUNE_STILL_MAX 100
#define TUNE_STILL_DEF 0
#define TUNE_STILL_STEP 5
// A picture that has not moved keeps its map as it is, 0 off 1 on
#define TUNE_FREEZE_MIN 0
#define TUNE_FREEZE_MAX 1
#define TUNE_FREEZE_DEF 1
#define TUNE_FREEZE_STEP 1
// The 3x3 median and the colour guided bilateral on the map, percent
#define TUNE_MEDIAN_MIN 0
#define TUNE_MEDIAN_MAX 100
#define TUNE_MEDIAN_DEF 0
#define TUNE_MEDIAN_STEP 10
#define TUNE_BILATERAL_MIN 0
#define TUNE_BILATERAL_MAX 100
#define TUNE_BILATERAL_DEF 0
#define TUNE_BILATERAL_STEP 10
// iw3's depth anti-aliasing, the edge-aware stand in (xr_depthmap.c), percent
#define TUNE_DEPTH_AA_MIN 0
#define TUNE_DEPTH_AA_MAX 100
#define TUNE_DEPTH_AA_DEF 0
#define TUNE_DEPTH_AA_STEP 10
// iw3's edge dilation passes, the hole fill (HOLE_FILL_ order) and the soft
// merge, the same values the 3D tab and the 2d settings move
#define TUNE_DILATION_MIN 0
#define TUNE_DILATION_MAX 4
#define TUNE_DILATION_DEF 2
#define TUNE_DILATION_STEP 1
#define TUNE_HOLES_MIN 0
#define TUNE_HOLES_MAX 3
#define TUNE_HOLES_DEF 0
#define TUNE_HOLES_STEP 1
#define TUNE_MERGE_MIN 0
#define TUNE_MERGE_MAX 1
#define TUNE_MERGE_DEF 0
#define TUNE_MERGE_STEP 1
// The range mode, RANGE_MODE_ order. The learned shift is the default: on
// the round 8 lab's held out pictures its map was 0.082 off the metric
// teacher's (mean over the map, 0..1) where Normalized was 0.211; A/B flips
// it to Normalized, round 7's way
#define RANGE_MODE_NORMALIZED 0
#define RANGE_MODE_MAX 1
#define RANGE_MODE_FIXED 2
#define RANGE_MODE_LEARNED 3
// Round 12: the learned range has two networks. RANGE_MODE_LEARNED (the
// default, and what every stored 3 now means) runs round 12's, distilled from
// Depth Anything 3 Metric at a fixed field of view and, with the depth
// model's picture summary, seeing the picture; RANGE_MODE_LEARNED_R11 runs
// round 11's histogram only network for an A/B. Both are the learned range
// everywhere else (rangeModeLearned).
#define RANGE_MODE_LEARNED_R11 4
#define RANGE_MODE_COUNT 5
// The depth model's picture summary (round 12): means of ZipDepth's two
// deepest encoder maps, its second output
#define RANGE_EMBED 576
#define TUNE_RANGE_MODE_MIN 0
#define TUNE_RANGE_MODE_MAX (RANGE_MODE_COUNT - 1)
#define TUNE_RANGE_MODE_DEF RANGE_MODE_LEARNED
#define TUNE_RANGE_MODE_STEP 1
// iw3's foreground scale in tenths, -3..3 (mapper.py's relative mul levels)
#define TUNE_FG_SCALE_MIN -30
#define TUNE_FG_SCALE_MAX 30
#define TUNE_FG_SCALE_DEF 0
#define TUNE_FG_SCALE_STEP 5
// The range is the widest of the last this many maps (iw3's converter
// window), 1 is each map's own
#define TUNE_RANGE_WINDOW_MIN 1
#define TUNE_RANGE_WINDOW_MAX 120
#define TUNE_RANGE_WINDOW_DEF 1
#define TUNE_RANGE_WINDOW_STEP 1
// Fixed scale: relief per reference spread, percent, and the reference's
// time constant in seconds
#define TUNE_FIXED_GAIN_MIN 10
#define TUNE_FIXED_GAIN_MAX 400
#define TUNE_FIXED_GAIN_DEF 100
#define TUNE_FIXED_GAIN_STEP 10
#define TUNE_FIXED_TAU_MIN 10
#define TUNE_FIXED_TAU_MAX 1800
#define TUNE_FIXED_TAU_DEF 300
#define TUNE_FIXED_TAU_STEP 10
// The most relief any mode but Normalized gives, percent of the relief set
#define TUNE_RELIEF_CAP_MIN 5
#define TUNE_RELIEF_CAP_MAX 300
#define TUNE_RELIEF_CAP_DEF 100
#define TUNE_RELIEF_CAP_STEP 5
// What the learned shift's metres are used for, RANGE_SCALE_ order
#define RANGE_SCALE_DISPARITY 0
#define RANGE_SCALE_CAP 1
#define RANGE_SCALE_REAL 2
#define TUNE_METRIC_SCALE_MIN 0
#define TUNE_METRIC_SCALE_MAX 2
#define TUNE_METRIC_SCALE_DEF RANGE_SCALE_DISPARITY
#define TUNE_METRIC_SCALE_STEP 1
// Cap at range: metres full relief stands for, and the soft knee in percent
#define TUNE_CAP_M_MIN 1
#define TUNE_CAP_M_MAX 500
#define TUNE_CAP_M_DEF 20
#define TUNE_CAP_M_STEP 1
#define TUNE_KNEE_MIN 0
#define TUNE_KNEE_MAX 100
#define TUNE_KNEE_DEF 50
#define TUNE_KNEE_STEP 5
// Real size: tenths of a centimetre of relief per metre of the scene
#define TUNE_REAL_CM_MIN 0
#define TUNE_REAL_CM_MAX 500
#define TUNE_REAL_CM_DEF 50
#define TUNE_REAL_CM_STEP 5
// How far flat content (desktop, UI) lowers the relief, percent
#define TUNE_FLAT_MIN 0
#define TUNE_FLAT_MAX 100
#define TUNE_FLAT_DEF 0
#define TUNE_FLAT_STEP 10
// The Steady filter's strength, percent, 0 off: the cutoff of a texel at
// rest, 8 Hz at 1 % down to 0.16 Hz at 100 %
#define TUNE_STEADY_MIN 0
#define TUNE_STEADY_MAX 100
// Round 11: 90 (round 9's 80 was set on 288 maps; on 384..512 maps 90 with a
// follow speed of 20 shook a slow pan 16..18 % less at the same step lag,
// tools/round11/ressweep.c)
#define TUNE_STEADY_DEF 90
#define TUNE_STEADY_STEP 5
// How fast the cutoff rises with a texel's speed, 0..100 as 0..20 Hz for
// every span of the range a second
#define TUNE_STEADY_SPEED_MIN 0
#define TUNE_STEADY_SPEED_MAX 100
#define TUNE_STEADY_SPEED_DEF 20
#define TUNE_STEADY_SPEED_STEP 5
// Changes under this many tenths of a percent of the range are held, 0 off
#define TUNE_DEADBAND_MIN 0
#define TUNE_DEADBAND_MAX 50
#define TUNE_DEADBAND_DEF 0
#define TUNE_DEADBAND_STEP 1
// A texel whose colour moved by more than this (R+G+B bytes) since the last
// map skips the filter, 0 off
#define TUNE_MOTION_PASS_MIN 0
#define TUNE_MOTION_PASS_MAX 240
#define TUNE_MOTION_PASS_DEF 96
#define TUNE_MOTION_PASS_STEP 8
// The diorama's cut test's hysteresis, percent of the cut either side
#define TUNE_CUT_HOLD_MIN 0
#define TUNE_CUT_HOLD_MAX 90
#define TUNE_CUT_HOLD_DEF 30
#define TUNE_CUT_HOLD_STEP 5
// The diorama mesh and the screen's warp eased from the last map to the
// new one over this percent of the map period, 0 a step
#define TUNE_MESH_RAMP_MIN 0
#define TUNE_MESH_RAMP_MAX 100
#define TUNE_MESH_RAMP_DEF 50
#define TUNE_MESH_RAMP_STEP 5
#define TUNE_SCREEN_RAMP_MIN 0
#define TUNE_SCREEN_RAMP_MAX 100
#define TUNE_SCREEN_RAMP_DEF 0
#define TUNE_SCREEN_RAMP_STEP 5
// The range's ends and relief share held inside a band of this percent of
// STEADY_LOCK_BAND, taken at once past it and on a cut
#define TUNE_RANGE_LOCK_MIN 0
#define TUNE_RANGE_LOCK_MAX 100
#define TUNE_RANGE_LOCK_DEF 50
#define TUNE_RANGE_LOCK_STEP 5
// Round 10. How the picture stands in the room, DIORAMA_PROJ_ order: a
// relief (the picture pushed straight back, rounds 6 to 9) or the scene
// through the picture's camera, every point out along its own ray, so far
// things keep their true size against near ones and the object is a frustum
#define DIORAMA_PROJ_RELIEF 0
#define DIORAMA_PROJ_PERSPECTIVE 1
#define TUNE_PROJECTION_MIN 0
#define TUNE_PROJECTION_MAX 1
#define TUNE_PROJECTION_DEF DIORAMA_PROJ_PERSPECTIVE
#define TUNE_PROJECTION_STEP 1
// How far the geometry goes from the relief to the perspective, percent
#define TUNE_PERSP_MIN 0
#define TUNE_PERSP_MAX 100
#define TUNE_PERSP_DEF 100
#define TUNE_PERSP_STEP 5
// The camera's horizontal field of view across the picture, degrees
#define TUNE_FOV_MIN 30
#define TUNE_FOV_MAX 110
#define TUNE_FOV_DEF 60
#define TUNE_FOV_STEP 5
// Which plane of the frustum fills the placed picture, percent of the way
// from the far plane (0: a small world in a box) to the nearest point (100:
// a window, the far scene wider than the frame), or below 0 Auto: the depth
// on the screen plane, so the screen frames the picture as the camera did
#define TUNE_PERSP_SIZE_MIN -5
#define TUNE_PERSP_SIZE_MAX 100
#define TUNE_PERSP_SIZE_DEF -5
#define TUNE_PERSP_SIZE_STEP 5
// The farthest over the nearest distance, tenths: what Normalized, Fixed
// and Max take the scene to span, and the soft cap of the learned range's
// (a sky at infinity would leave the near scene a dot at the frustum's tip)
#define TUNE_DEPTH_RATIO_MIN 15
#define TUNE_DEPTH_RATIO_MAX 500
#define TUNE_DEPTH_RATIO_DEF 60
#define TUNE_DEPTH_RATIO_STEP 5
// Where the box's front is, DIORAMA_ANCHOR_ order: at the nearest point
// (the scene fills the box, as before), at the camera (the box starts at 0 m
// and the real empty space before the nearest point stays) or halfway.
// Needs the learned range's metres.
#define DIORAMA_ANCHOR_BACK 0
#define DIORAMA_ANCHOR_CAMERA 1
#define DIORAMA_ANCHOR_MIDDLE 2
#define TUNE_ANCHOR_MIN 0
#define TUNE_ANCHOR_MAX 2
#define TUNE_ANCHOR_DEF DIORAMA_ANCHOR_BACK
#define TUNE_ANCHOR_STEP 1
// Round 11, Steady page. The input hold: a texel of the model's input whose
// colour moved by no more than this many 8 bit levels in any channel (and
// none of whose neighbours moved by more) keeps the colour it had, so codec
// noise on an unchanged picture never reaches the model, which turns one
// level of input noise into 0.2..1.3 % of its range on photos and 2..6 % on a
// desktop (tools/round11/determinism.py). Off by default: behind the Steady
// filter it took nothing more off a noisy still and shook a slow pan 3..20 %
// more (tools/round11/ressweep.c); with the filter off it halves a still's
#define TUNE_INPUT_HOLD_MIN 0
#define TUNE_INPUT_HOLD_MAX 16
#define TUNE_INPUT_HOLD_DEF 0
#define TUNE_INPUT_HOLD_STEP 1
// The grid prefilter: each diorama vertex reads the depth averaged over this
// share of its grid cell (3 x 3 taps) rather than at one point, so a depth
// map finer than the grid is averaged down to it instead of aliased into it
#define TUNE_GRID_FILTER_MIN 0
#define TUNE_GRID_FILTER_MAX 200
#define TUNE_GRID_FILTER_DEF 100
#define TUNE_GRID_FILTER_STEP 10
// Round 11, World page. Abstand: the distance from the eyes to the scene's
// start (the anchor's front: the nearest point, or the picture's camera,
// 0 m in the scene) held in centimetres along the picture's facing however
// the depth changes; below 0 off (round 10: the scene stands on the placed
// picture). 0 puts the start at the eyes.
#define TUNE_DISTANCE_MIN -10
#define TUNE_DISTANCE_MAX 500
#define TUNE_DISTANCE_DEF 100
#define TUNE_DISTANCE_STEP 10
// True size: how far the scene's size goes from the placed picture's (0) to
// the learned range's metres (100), so a metre in the scene is a metre in
// the room
#define TUNE_TRUE_SCALE_MIN 0
#define TUNE_TRUE_SCALE_MAX 100
#define TUNE_TRUE_SCALE_DEF 0
#define TUNE_TRUE_SCALE_STEP 5
// How long the held distance and size take to settle on a change of the
// depth, ms (a critically damped follow: no jump, no overshoot); 0 at once
#define TUNE_DIST_FOLLOW_MIN 0
#define TUNE_DIST_FOLLOW_MAX 3000
#define TUNE_DIST_FOLLOW_DEF 600
#define TUNE_DIST_FOLLOW_STEP 50
// Bedienung: where the controls and the pointer's plane are, UI_PLACE_
// order: on the picture (as before), fixed in front at arm's length (a
// near copy of the picture to point at, the bar's row under it, the panels
// beside it, set where the head is and not moved by the scene), or the bar's
// row on the left hand with the pointer's plane as fixed
#define UI_PLACE_PICTURE 0
#define UI_PLACE_FIXED 1
#define UI_PLACE_HAND 2
#define TUNE_UI_PLACE_MIN 0
#define TUNE_UI_PLACE_MAX 2
#define TUNE_UI_PLACE_DEF UI_PLACE_PICTURE
#define TUNE_UI_PLACE_STEP 1
// The pointer's near plane: how far in front of the eyes, cm
#define TUNE_POINTER_DIST_MIN 30
#define TUNE_POINTER_DIST_MAX 150
#define TUNE_POINTER_DIST_DEF 60
#define TUNE_POINTER_DIST_STEP 5
// Round 14: how much of each new depth map's own scale and shift is taken
// out against the map before it (xr_depthmap.h, DepthGauge), percent
#define TUNE_GAUGE_MIN 0
#define TUNE_GAUGE_MAX 100
#define TUNE_GAUGE_DEF 100
#define TUNE_GAUGE_STEP 10
// Round 14: the pulse test, which holds parts of what the diorama is drawn
// from while everything else runs on, to find by eye where a pulse with
// every depth map comes from. Never stored: a session starts with it off.
//   hold all      the map and the range drawn stay as they are; captures,
//                 the model and the stage run on
//   model paused  no captures, so no model run and nothing new
//   hold range    new maps are drawn, with the range as it was
//   hold map      the map drawn stays, the range follows the new maps
#define PULSE_TEST_OFF 0
#define PULSE_TEST_HOLD_ALL 1
#define PULSE_TEST_MODEL_PAUSED 2
#define PULSE_TEST_HOLD_RANGE 3
#define PULSE_TEST_HOLD_MAP 4
#define TUNE_PULSE_TEST_MIN 0
#define TUNE_PULSE_TEST_MAX 4
#define TUNE_PULSE_TEST_DEF PULSE_TEST_OFF
#define TUNE_PULSE_TEST_STEP 1
// The bar's 3D button cycles Off, 3D on the screen and the diorama
#define STEREO_BUTTON_OFF 0
#define STEREO_BUTTON_3D 1
#define STEREO_BUTTON_DIO 2
#define STEREO_BUTTON_REAL 3

// Round 9's help sheet beside the settings panel: drawn in Java for the row
// under the ray once it has stayed there HELP_DWELL_NS, a quad of its own
// HELP_WIDTH_FRAC of the panel's width, past the panel's outer side
#define HELP_TEX_W 640
#define HELP_TEX_H 400
#define HELP_WIDTH_FRAC 0.62f

// Round 9: the eye buffers' size (projection layers: the diorama, the rooms,
// the controller models; the screen is a quad layer the compositor samples
// at the panel's own density whatever this says). What the runtime
// recommends, the panel 1:1 (Quest 3 2064x2208, the default there), a
// percent of the panel, the runtime's maximum, or a typed width per eye
#define EYE_RES_RECOMMENDED 0
#define EYE_RES_PANEL 1
#define EYE_RES_PERCENT 2
#define EYE_RES_MAX 3
#define EYE_RES_WIDTH 4

// The stats overlay's texture, room for every line at the normal text size
// with the depth, inpaint, crop, capture and guard lines all up; the panel
// shows only the part its lines take (OverlayLayout), so it grows with them
#define OVERLAY_WIDTH 1280
#define OVERLAY_HEIGHT 1024
// The texture width that spans OVERLAY_SCREEN_SHARE of the screen, which sets
// how big a pixel of the panel is: the text keeps the size it always had
#define OVERLAY_REF_WIDTH 768
#define OVERLAY_SCREEN_SHARE 0.30f

// The sheet the launch splash shows: the logo over the app's name, drawn once
// per number of the logo's wedges open, none to all six, one under the other,
// so ticking the wedges is a different rectangle of the same image rather than
// an upload. The rows sit on nothing. Under the last, clear of it, is a square
// of the ground with its glow, which the quad that covers the view is cut
// from, less an inset all round so filtering never reaches past it, so the
// two fade as one.
#define SPLASH_WEDGES 6
#define SPLASH_ROWS (SPLASH_WEDGES + 1)
#define SPLASH_TEX_W 384
#define SPLASH_ROW_H 256
#define SPLASH_GROUND_PX 256
#define SPLASH_GROUND_INSET 8
#define SPLASH_TEX_H (SPLASH_ROW_H * SPLASH_ROWS + 8 + SPLASH_GROUND_PX)
// Both locked to the head, in metres: the ground wider than any view, and the
// sheet a little in front of it at the size that gives a row 0.3 m
#define SPLASH_GROUND_M 6.0f
#define SPLASH_GROUND_DISTANCE_M 1.5f
#define SPLASH_SHEET_W_M 0.45f
#define SPLASH_SHEET_DISTANCE_M 1.45f

// The toast, a short notice hung off the eyes for a few seconds: one sheet,
// drawn in Java whenever what it says changes. What a notice is about, which
// the native side raises and Java turns into words. The rate's number is its
// Hz, and a message of Java's own is a slot in Java's list of them.
#define TOAST_TEX_W 1024
#define TOAST_TEX_H 160
#define TOAST_RATE 0
#define TOAST_HANDS_LOCKED 1
#define TOAST_HANDS_UNLOCKED 2
#define TOAST_3D_OFF 3
#define TOAST_3D_ON 4
#define TOAST_TEXT 5
#define TOAST_TEXT_SLOTS 4
#define TOAST_HEAD_AIM_OFF 6
#define TOAST_HEAD_AIM_ON 7
#define TOAST_GAMEPAD_MODE 8
#define TOAST_POINTER_MODE 9
// The keyboard's pin: tethered to the picture, or free to set down anywhere
#define TOAST_KB_TETHERED 10
#define TOAST_KB_FREE 11
// Round 11 test 3: the menu button held, everything back by the picture
#define TOAST_ALL_BACK 12

// Slots in the float array handed back to Java each frame
#define IN_HIT      0
#define IN_U        1
#define IN_V        2
#define IN_BUTTONS  3
#define IN_SCROLL   4
#define IN_POINTER  5
#define IN_POSE_DIRTY 6
// Which setting the panel just changed, or -1. Zero is a real id, so this one
// has to be said explicitly rather than left at the memset.
#define IN_SETTING  7
// x y z, then the orientation quaternion, then width, cylinder radius and the
// curvature the panel asked for, POSE_VALUES in all
#define IN_POSE     8
#define POSE_VALUES 10
// The cell just chosen in the environment grid, or -1
#define IN_PICKER_PICK 18
#define IN_SETTING_VALUE 19
// The key the in world keyboard just typed, or -1: a virtual key code over
// KB_CODE_VK, the key at that place on a US keyboard.
#define IN_KEY      20
// Set to 1 the frame the exit prompt is confirmed. Nothing else is meaningful
// here, so a zeroed slot says nothing happened.
#define IN_EXIT     21
// How far the head has turned from the screen, radians, positive to the left.
// 0 with the screen locked to the head. The virtual surround turns its
// speakers by it. Written every frame, carried over when the head is lost.
#define IN_HEAD_YAW 22
// Which room a room's own setting belongs to, as the picker cell showing it,
// or -1 with no room up. Every frame, since each room keeps its own values.
#define IN_SETTING_ROOM 23
// What the strip beside the Room, Picture or Screen tab's tracks says. First
// which of them it is for, one of the READOUT_ values, or -1 while none is up,
// then a value a row. The Room tab's three are the percent drawn beside each:
// brightness and light level as the place along their lanes, the size as the
// share of the room's screen, -1 in a room whose size is fixed. The Picture
// tab's four are its values in their own whole units. The Screen tab's two
// are head aim's pixels a degree and dead zone, only while its rows are live.
// The Diorama tab's are the units of its page's values, one a row after the
// page switch's (READOUT_TUNE plus the page says which).
#define IN_READOUT  24
#define READOUT_VALUES (2 + TUNE_PAGE_ROWS)
#define READOUT_ROOM 0
#define READOUT_PICTURE 1
#define READOUT_SCREEN 2
#define READOUT_TUNE 3
// 1 while the 3D is on, and 0 once the bar or the 3D tab has switched it off
// for the rest of the session, or in a session started without it. Every
// frame, since it says whether the model is to be fed.
#define IN_STEREO   (IN_READOUT + READOUT_VALUES)
// A notice for the toast to say, the frame it goes up: one of the TOAST_
// kinds, or -1 for none, and its number
#define IN_TOAST    (IN_STEREO + 1)
#define IN_TOAST_ARG (IN_TOAST + 1)
// 1 on the frame a press landed on a panel's cell, button, key or track, so
// Java can tick
#define IN_CLICK    (IN_TOAST_ARG + 1)
// The display tab's cell in force on each of its option rows, in row order,
// which Java draws the marks over them from, or -1 first while the tab is not
// up, and -1 for a row greyed where it can do nothing. Every frame. As many as
// COG_OPTION_COUNT below, which the native side checks when it builds.
#define IN_MARKS    (IN_CLICK + 1)
#define MARK_VALUES 12
// 1 while the settings panel is up, fading out included, so Java keeps the
// clock line over it up to the minute
#define IN_COG_OPEN (IN_MARKS + MARK_VALUES)
// The keyboard's modifiers, KB_MOD_ bits: those held down with this frame's
// key, then those lit on the keyboard now, every frame, which Java holds down
// on the host for as long as they stay lit. Last the sheet showing, or -1
// with the keyboard put away, which Java redraws when the lit ones change.
// Then those of the lit ones locked on by a double tap, drawn apart.
#define IN_KEY_MODS (IN_COG_OPEN + 1)
#define IN_KB_MODS  (IN_KEY_MODS + 1)
#define IN_KB_SHEET (IN_KB_MODS + 1)
#define IN_KB_LOCKS (IN_KB_SHEET + 1)
// The report sheet: what a press on it did this frame, one of the REPORT_
// zones or REPORT_OPENED, or -1, and every frame the zone under the ray, or
// -1 while the sheet is down. While it is up the keyboard types into it
// rather than to the host.
#define IN_REPORT   (IN_KB_LOCKS + 1)
#define IN_REPORT_ZONE (IN_REPORT + 1)
// 1 while head aim is on and can act: switched on, with the screen locked to
// the head and no room up. Every frame. Paused for a panel it still reads 1,
// since the controller's pointer stays relative.
#define IN_HEAD_AIM (IN_REPORT_ZONE + 1)
// Whole pixels to move the host's mouse by this frame, right and down
// positive: the head's turn while head aim is on, plus the controller's
// pointer nudging it, since in that mode the ray moves the cursor by how far
// its point moved rather than to it. 0 and 0 for none.
#define IN_MOUSE_DX (IN_HEAD_AIM + 1)
#define IN_MOUSE_DY (IN_MOUSE_DX + 1)
// Gamepad mode's pad: 1 while it is plugged in on the host, which is gamepad
// mode with a controller in either hand, else 0. Then what it reads, every
// frame: PAD_ bits, each trigger 0 to 255 and each stick -32766 to 32766,
// right and up positive, all at rest while a panel is up or the session is
// not focused.
#define IN_PAD      (IN_MOUSE_DY + 1)
#define IN_PAD_BUTTONS (IN_PAD + 1)
#define IN_PAD_LT   (IN_PAD_BUTTONS + 1)
#define IN_PAD_RT   (IN_PAD_LT + 1)
#define IN_PAD_LX   (IN_PAD_RT + 1)
#define IN_PAD_LY   (IN_PAD_LX + 1)
#define IN_PAD_RX   (IN_PAD_LY + 1)
#define IN_PAD_RY   (IN_PAD_RX + 1)
// Set to 1 the frame the hand lock hint is put away with "Don't show this
// again", which Java stores so later sessions skip it. 0 otherwise.
#define IN_HINT     (IN_PAD_RY + 1)
// The keyboard's placement, set to 1 the frame it changes (a grab let go,
// the corner let go, the pin pressed, the numpad in or out), which Java
// stores as it stands and hands back at the next session's start. Then the
// KB_PLACE_VALUES: the mode (0 on the picture, 1 free), whether a tethered
// offset is set, that offset in the picture's frame (x y z, then the
// quaternion), the scale of the width it opens at, whether a free pose is
// set, that pose, and the free keyboard's full width in metres.
#define IN_KB_PLACE_DIRTY (IN_HINT + 1)
#define IN_KB_PLACE (IN_KB_PLACE_DIRTY + 1)
#define KB_PLACE_VALUES 19
// Round 9: the settings panel's and the stats' placement the same way, a bit
// a panel (PANEL_COG 1, PANEL_STATS 2) the frame either changes, then each
// one's KB_PLACE_VALUES in panel order
#define IN_PANEL_PLACE_DIRTY (IN_KB_PLACE + KB_PLACE_VALUES)
#define IN_PANEL_PLACE (IN_PANEL_PLACE_DIRTY + 1)
// Round 9: the hover help, what the ray is on on the settings panel for its
// help sheet: face * HELP_FACE_STRIDE + row, HELP_ROW_BUTTON for the button
// row under the rows (HELP_ROW_BUTTON + 1 its right half), or -1 for nothing
// held long enough. Every frame.
#define IN_HELP (IN_PANEL_PLACE + 2 * KB_PLACE_VALUES)
#define HELP_FACE_STRIDE 64
#define HELP_ROW_BUTTON 40
#define IN_SLOTS    (IN_HELP + 1)

// Gamepad mode's buttons, in the bits Moonlight's controller packet carries
// them in, which are ControllerPacket's flags: the four face buttons, the
// bumpers, the stick clicks and Start, which is everything two controllers
// have for an app. There is no Back, guide button or d-pad.
#define PAD_START   0x0010
#define PAD_LS_CLICK 0x0040
#define PAD_RS_CLICK 0x0080
#define PAD_LB      0x0100
#define PAD_RB      0x0200
#define PAD_A       0x1000
#define PAD_B       0x2000
#define PAD_X       0x4000
#define PAD_Y       0x8000
#define PAD_BUTTONS (PAD_START + PAD_LS_CLICK + PAD_RS_CLICK + PAD_LB + PAD_RB + PAD_A + PAD_B + PAD_X + PAD_Y)

// The shortcut on the controllers that switches between the pointer and the
// pad, in the order the 2D setting lists them: the left menu button held with
// the left grip, both stick clicks, or both triggers with both grips
#define PAD_SHORTCUT_MENU_GRIP 0
#define PAD_SHORTCUT_STICKS 1
#define PAD_SHORTCUT_TRIGGERS_GRIPS 2

// Settings the panel can hand back to Java to be applied and stored
#define SETTING_SHARPEN 0
#define SETTING_STATS   1
#define SETTING_SEPARATION 2
#define SETTING_CONVERGENCE 3
#define SETTING_RESET_3D 4
#define SETTING_AMBILIGHT 5
#define SETTING_AMBI_LEVEL 6
#define SETTING_ROOM_LIGHT 7
#define SETTING_HEAD_LOCK 8
#define SETTING_SUPERSAMPLE 9
// A room's own values, stored under that room's id (IN_SETTING_ROOM)
#define SETTING_ROOM_BRIGHTNESS 10
#define SETTING_ROOM_GLOW 11
#define SETTING_ROOM_LIGHT_LEVEL 12
#define SETTING_ROOM_SCREEN 13
// Whether a still controller's pointer pauses, Off 0 or On 1
#define SETTING_POINTER_SLEEP 14
// Whether a press on the panels ticks, Off 0 or On 1
#define SETTING_CLICK_SOUND 15
// The picture grade's four values in their whole units, one id each in the
// PICTURE_ order, and all four back to the picture as streamed
#define SETTING_PICTURE_BRIGHTNESS 16
#define SETTING_PICTURE_CONTRAST 17
#define SETTING_PICTURE_GAMMA 18
#define SETTING_PICTURE_SATURATION 19
#define SETTING_RESET_PICTURE 20
// Whether the bundled controller model is drawn at each hand, Off 0 or On 1
#define SETTING_CONTROLLER_MODEL 21
// Head aim's pixels a degree and its dead zone in degrees a second, in the
// HEAD_AIM_ lanes below
#define SETTING_HEAD_AIM_SENSITIVITY 22
#define SETTING_HEAD_AIM_DEADZONE 23
// The 3D tab's detail and crop cells, by DEPTH_DETAIL_ and CROP_MODE_ value
#define SETTING_DEPTH_DETAIL 24
#define SETTING_CROP_MODE 25
// The 3D tab's depth rate cell, by DEPTH_RATE_CELL_ index
#define SETTING_DEPTH_RATE 26
// The hole fill row's cell, HOLE_FILL_ order
#define SETTING_HOLE_FILL 27
// The inpaint network row's cell, NET_CELL_ order
#define SETTING_NET_FILL 28
// The 3D tab's view row, DIORAMA_CELL_ order: the mode is live natively, the
// steps are Java's
#define SETTING_DIORAMA 29
// A Diorama tab value: id * TUNE_PACK + units + TUNE_PACK / 2, so negative
// units ride along
#define SETTING_TUNE 30
#define TUNE_PACK 16384
// The bar's 3D button moved to STEREO_BUTTON_ value, for the view to be stored
#define SETTING_STEREO_BUTTON 31
// The A/B button flipped a Diorama tab value, packed as SETTING_TUNE
#define SETTING_TUNE_AB 32
// Round 9: a cell on the Presets page, row * 16 + cell (COG_PRESET_ROW_)
#define SETTING_TUNE_PRESET 33
// Round 9: a page's reset button, the face it is on (cogFace); Java puts
// the page's stored values back and hands them down
#define SETTING_RESET_PAGE 34

// The lanes the Room tab's rows move along, in the units the preferences
// hold. Brightness is the room's own in hundredths of the room as baked, from
// near black to a little over half as bright again. The light off the picture
// is in hundredths of the gain the room's row gives it, and starts three
// quarters of the way along its lane. The size is whole percent of the room's
// screen anchor, from a quarter of it to all of it.
#define ROOM_BRIGHTNESS_MIN 5
#define ROOM_BRIGHTNESS_MAX 165
#define ROOM_LIGHT_MIN 0
#define ROOM_LIGHT_MAX 200
#define ROOM_LIGHT_DEFAULT 150
#define ROOM_SCREEN_MIN 25
#define ROOM_SCREEN_MAX 100

// Where each baked room starts on those rows, which the room table in
// xr_room.c is built from and the preferences take their defaults from, so a
// room is retuned in one place. Glow and resizable are 1 or 0. The light level
// starts at ROOM_LIGHT_DEFAULT in every room.
#define ROOM_THEATER_BRIGHTNESS 37
#define ROOM_THEATER_SCREEN 80
#define ROOM_THEATER_GLOW 1
#define ROOM_THEATER_RESIZABLE 1
#define ROOM_GRAND_CINEMA_BRIGHTNESS 21
#define ROOM_GRAND_CINEMA_SCREEN 100
#define ROOM_GRAND_CINEMA_GLOW 0
#define ROOM_GRAND_CINEMA_RESIZABLE 0
#define ROOM_SYNTHWAVE_BRIGHTNESS 53
#define ROOM_SYNTHWAVE_SCREEN 100
#define ROOM_SYNTHWAVE_GLOW 1
#define ROOM_SYNTHWAVE_RESIZABLE 1

// The picture grade, in the whole units its preferences hold, one set for
// every room and session. Brightness is hundredths of full scale added after
// the contrast, contrast is percent of gain about mid grey, gamma is in
// hundredths, and saturation is percent of the picture's own. Each default is
// the picture as streamed, where the grade does nothing at all.
#define PICTURE_BRIGHTNESS_MIN -50
#define PICTURE_BRIGHTNESS_MAX 50
#define PICTURE_BRIGHTNESS_DEFAULT 0
#define PICTURE_CONTRAST_MIN 50
#define PICTURE_CONTRAST_MAX 150
#define PICTURE_CONTRAST_DEFAULT 100
#define PICTURE_GAMMA_MIN 50
#define PICTURE_GAMMA_MAX 200
#define PICTURE_GAMMA_DEFAULT 100
#define PICTURE_SATURATION_MIN 0
#define PICTURE_SATURATION_MAX 200
#define PICTURE_SATURATION_DEFAULT 100
// The four in the order the Picture tab draws them, which is also the order
// they travel in wherever they go together
#define PICTURE_BRIGHTNESS 0
#define PICTURE_CONTRAST 1
#define PICTURE_GAMMA 2
#define PICTURE_SATURATION 3
#define PICTURE_VALUES 4

// Head aim, in the whole units its preferences hold: how far the mouse moves
// for a degree the head turns, in pixels, and how slowly the head can turn,
// in degrees a second, before nothing is sent, which swallows tracking
// jitter while the head is held still
#define HEAD_AIM_SENSITIVITY_MIN 1
#define HEAD_AIM_SENSITIVITY_MAX 30
#define HEAD_AIM_SENSITIVITY_DEFAULT 8
#define HEAD_AIM_DEADZONE_MIN 0
#define HEAD_AIM_DEADZONE_MAX 20
#define HEAD_AIM_DEADZONE_DEFAULT 2

// Which Environment Res tier the room draws at
#define ENV_RES_LOW 0
#define ENV_RES_STANDARD 1
#define ENV_RES_HIGH 2
#define ENV_RES_ULTRA 3

// Environment picker. A grid of thumbnails drawn in Java and shown as one
// quad, with the hover and selection marks as separate outline quads so
// pointing around the grid never costs an upload. One band: a header strip
// carrying its name, then a row of cells under it.
#define PICKER_COLS 5
#define PICKER_ROWS 1
#define PICKER_CELLS (PICKER_COLS * PICKER_ROWS)
#define PICKER_HEADER_PX 40
#define PICKER_CELL_PX 256
// Follows the cell, so the columns always divide the texture exactly and a
// cell stays square however many of them there are
#define PICKER_TEX_W (PICKER_CELL_PX * PICKER_COLS)
#define PICKER_BAND_PX (PICKER_HEADER_PX + PICKER_CELL_PX)
#define PICKER_TEX_H (PICKER_BAND_PX * PICKER_ROWS)
// The cells of the grid, in the order they are drawn, and how many of them
// there are. A cell is a place in the grid and nothing more: what gets saved
// is the stable id it maps to.
#define ENV_CELL_PASSTHROUGH 0
#define ENV_CELL_VOID 1
#define ENV_CELL_HOME_THEATER 2
#define ENV_CELL_GRAND_CINEMA 3
#define ENV_CELL_SYNTHWAVE 4
#define ENV_CELL_COUNT 5

// The buttons under the bar are all drawn at this size
#define BUTTON_TEX 128

// Settings panel. Same shape as the picker: the art is drawn in Java and shown
// on one quad, the thumbs are separate little quads so dragging one never costs
// an upload.
#define COG_TEX_W 768
#define COG_TEX_H 640

// Where the tabs, rows and tracks sit in the panel texture, as fractions of it
#define COG_TRACK_L 0.42f
#define COG_TRACK_R 0.93f
// A step button at each end of every track, a press on one moving the value
// a step that way. Each is this wide inside the track's ends, its hit zone
// reaching a little further out, and the run the thumb travels stops this far
// in from each end, so a thumb at either end of it clears the button.
#define COG_CHEVRON_W 0.036f
#define COG_CHEVRON_REACH 0.02f
#define COG_RUN_INSET 0.075f
#define COG_RUN_L (COG_TRACK_L + COG_RUN_INSET)
#define COG_RUN_R (COG_TRACK_R - COG_RUN_INSET)
// Anything above this is the tab bar, split evenly between the tabs
#define COG_TAB_BAR_B 0.16f
// Where the rows of the 3D, Picture and Room tabs sit. The screen tab and the
// display tab carry more rows and have spacings of their own below.
#define COG_ROW_V0 0.25f
#define COG_ROW_STEP 0.11f
// Half height of a row's hit band. Under half the pitch, so neighbouring
// bands stay disjoint.
#define COG_ROW_HALF 0.05f
#define COG_RESET_L 0.35f
#define COG_RESET_R 0.65f
// Clear of the last row, which reaches 0.80 plus the half band
#define COG_RESET_T 0.87f
#define COG_RESET_B 0.97f
// Half height of an option cell, so the ring drawn over one matches the art
#define COG_CELL_HALF 0.045f

// One sheet per tab, all kept in memory from the start, so switching is one
// upload into the panel's swapchain
#define COG_TAB_SCREEN  0
#define COG_TAB_DISPLAY 1
#define COG_TAB_3D      2
#define COG_TAB_DIORAMA 3
#define COG_TAB_PICTURE 4
#define COG_TAB_ABOUT   5
#define COG_TAB_COUNT   6
// And the sheets a room shows instead. While one is up the first tab is the
// Room tab, whose size row is live or greyed as the room allows, and the other
// tabs are drawn again with that name over the first slot.
#define COG_ART_ROOM         6
#define COG_ART_ROOM_FIXED   7
#define COG_ART_ROOM_DISPLAY 8
#define COG_ART_ROOM_3D      9
#define COG_ART_ROOM_DIORAMA 10
#define COG_ART_ROOM_PICTURE 11
#define COG_ART_ROOM_ABOUT   12
// And the screen and display tabs for a screen that is not locked to the head,
// where head aim's rows are greyed, since it only acts on one that is
#define COG_ART_SCREEN_WORLD 13
#define COG_ART_DISPLAY_WORLD 14
// The Diorama tab's second page, Depth filters, outside a room and in one
#define COG_ART_DIO_DEPTH    15
#define COG_ART_ROOM_DIO_DEPTH 16
// Its third page, Depth range (round 8), outside a room and in one
#define COG_ART_DIO_RANGE    17
#define COG_ART_ROOM_DIO_RANGE 18
// Round 9: its fourth page, Steady; round 10: its fifth, World; then Presets
#define COG_ART_DIO_STEADY   19
#define COG_ART_ROOM_DIO_STEADY 20
#define COG_ART_DIO_WORLD    21
#define COG_ART_ROOM_DIO_WORLD 22
#define COG_ART_DIO_PRESETS  23
#define COG_ART_ROOM_DIO_PRESETS 24
#define COG_ART_COUNT        25
// The Diorama tab's rows: the page switch, then the page's TUNE_ values in
// their order, each a track, over the A/B button in the reset button's place.
// Thirteen rows, so closer than the other tabs' with shallower cells; the
// last row's band ends at 0.8325, clear of the button.
#define COG_DIO_ROW_PAGE 0
#define COG_DIO_ROW_COUNT (1 + TUNE_PAGE_ROWS)
#define COG_DIO_ROW_V0 0.195f
#define COG_DIO_ROW_STEP 0.051f
#define COG_DIO_ROW_HALF 0.0255f
#define COG_DIO_CELL_HALF 0.021f
// Round 9: the button row under a page's rows split in two, the A/B button
// left and the page's reset right; the Presets page has only the reset,
// which puts every page back
#define COG_AB_L 0.08f
#define COG_AB_R 0.47f
#define COG_PAGE_RESET_L 0.53f
#define COG_PAGE_RESET_R 0.92f
// The Presets page's rows of cells under the page switch: the built in sets,
// the user's slots to load, and the slots to save the values in force to
#define COG_PRESET_ROW_BUILTIN 1
#define COG_PRESET_ROW_LOAD 2
#define COG_PRESET_ROW_SAVE 3
#define COG_PRESET_ROWS 4
// Round 11: Bestes first, round 11's measured defaults as a diorama
#define TUNE_BUILTINS 5
#define TUNE_BUILTIN_BEST 0
#define TUNE_BUILTIN_CINEMA 1
#define TUNE_BUILTIN_DIO_SMALL 2
#define TUNE_BUILTIN_DIO_LARGE 3
#define TUNE_BUILTIN_SAVER 4
#define TUNE_SLOTS 4
// The display tab's own reset, under its thirteenth row, smaller than the
// other tabs' for the rows above it
#define COG_DISPLAY_RESET_T 0.905f
#define COG_DISPLAY_RESET_B 0.975f

// Screen tab rows, in the order they are drawn: the six that place the
// screen, which the reset button under them puts back, then head aim's two,
// live only with the screen locked to the head
#define COG_SLIDER_DISTANCE 0
#define COG_SLIDER_HEIGHT   1
#define COG_SLIDER_TILT     2
#define COG_SLIDER_ROTATE   3
#define COG_SLIDER_CURVE    4
#define COG_SLIDER_SIZE     5
#define COG_SLIDER_COUNT    6
#define COG_SLIDER_AIM_SENSITIVITY 6
#define COG_SLIDER_AIM_DEADZONE 7
#define COG_SCREEN_ROW_COUNT 8
// Eight rows over the reset button, so they start higher and sit closer
// together than the other tabs' with shallower cells. The last row's band
// ends at 0.8575, clear of the reset button.
#define COG_SCREEN_ROW_V0 0.22f
#define COG_SCREEN_ROW_STEP 0.085f
#define COG_SCREEN_ROW_HALF 0.0425f
#define COG_SCREEN_CELL_HALF 0.036f

// Room tab rows, in the order they are drawn: a track, two rows of cells and
// two more tracks, with the screen light's level under its switch. Only in a
// room, in the first tab's place, since a room places and sizes the picture
// itself and none of the screen tab's rows can do anything there.
#define COG_ROOM_ROW_BRIGHTNESS 0
#define COG_ROOM_ROW_GLOW 1
#define COG_ROOM_ROW_LIGHT 2
#define COG_ROOM_ROW_LIGHT_LEVEL 3
#define COG_ROOM_ROW_SIZE 4
#define COG_ROOM_ROW_COUNT 5
#define COG_ROOM_SWITCH_CELLS 2
// The percent beside each of its tracks, and the Picture tab's values beside
// its. Drawn in Java whenever one changes and shown as a strip of its own over
// the panel rather than as part of the sheet, so a drag costs an upload this
// size rather than the whole sheet's. Where the strip sits on the panel, as
// fractions of it.
#define COG_READOUT_TEX_W 96
#define COG_READOUT_TEX_H 448
#define COG_READOUT_L 0.26f
#define COG_READOUT_T 0.19f
// The Diorama tab's twelve tracks would each want a thumb quad of their own,
// past the runtime's layer limit, so Java draws its values and its thumbs
// together on one strip from the values' column across the tracks, at the
// readout's place, redrawn when a value moves
// Round 9: across the whole panel from its left edge, so a row whose value
// waits on another is greyed label and all (tuneLive)
#define COG_TUNE_TEX_W 768
#define COG_TUNE_TEX_H 448
#define COG_TUNE_L 0.0f

// 3D tab rows, in the order they are drawn: a row of preset cells over two
// sliders like the screen tab's, then the switch the bar's 3D button also
// works. Only values that take effect the moment they move belong here: the
// depth source itself is settled when the session starts, so it stays in the
// 2d settings, and the switch only pauses a session that started with 3D.
#define COG_ROW3D_PRESET 0
#define COG_ROW3D_SEPARATION 1
#define COG_ROW3D_CONVERGENCE 2
#define COG_ROW3D_SWITCH 3
// ZipDepth's detail and the picture's crop, rows of cells under the switch.
// The crop row is live with the 3D off too, since it is the picture's.
#define COG_ROW3D_DETAIL 4
#define COG_ROW3D_CROP 5
// The depth model's rate, Auto or a fixed number of maps a second, live
#define COG_ROW3D_RATE 6
// What fills the gaps beside near edges, HOLE_FILL_ order, live
#define COG_ROW3D_HOLES 7
// The inpaint network's short side and rate, stepped live, NET_CELL_ order
#define COG_ROW3D_NET 8
// Screen or diorama, and the diorama's grid, relief, cut and curve stepped
#define COG_ROW3D_VIEW 9
#define COG_ROW3D_COUNT 10
// Ten rows over the reset button, so they sit closer than the other tabs'
// with shallower cells, like the screen tab's. The last row's band ends at
// 0.837, clear of the reset button and the hint above it.
#define COG_3D_ROW_V0 0.196f
#define COG_3D_ROW_STEP 0.0675f
#define COG_3D_ROW_HALF 0.0335f
#define COG_3D_CELL_HALF 0.028f
// The view row's cells: the two modes, then the diorama's values each a step
// round its presets (Diorama.java)
#define DIORAMA_CELL_SCREEN 0
#define DIORAMA_CELL_DIORAMA 1
#define DIORAMA_CELL_GRID 2
#define DIORAMA_CELL_RELIEF 3
#define DIORAMA_CELL_CUT 4
#define DIORAMA_CELL_CURVE 5
#define DIORAMA_CELL_REAL 6
#define DIORAMA_CELLS 7
// The inpaint network row's cells: its short side down and up a step, its
// rate back to one pair with every depth map, and its rate down and up
#define NET_CELL_SIDE_DOWN 0
#define NET_CELL_SIDE_UP 1
#define NET_CELL_RATE_DEPTH 2
#define NET_CELL_RATE_DOWN 3
#define NET_CELL_RATE_UP 4
#define NET_CELLS 5
// The rate row's cells: Auto, a step down and up, and three quick rates
#define DEPTH_RATE_CELLS 6
#define DEPTH_RATE_CELL_AUTO 0
// A step down and up the ladder of rates (DepthRates), then quick rates
#define DEPTH_RATE_CELL_DOWN 1
#define DEPTH_RATE_CELL_UP 2
#define DEPTH_RATE_CELL_PRESET0 3
// Auto's own range, in steps of DEPTH_RATE_CELL_STEP (DepthRateGovernor)
#define DEPTH_RATE_CELL0 10
#define DEPTH_RATE_CELL_STEP 5
#define DEPTH_RATE_AUTO_MAX 30
#define COG_STEREO_CELLS 2
// The presets, in the order their cells are drawn. Each is a separation on the
// depth track: Balanced is the running model's default, and Comfort and Strong
// are this many steps of the track under and over it, kept on the track.
#define COG_PRESET_COMFORT 0
#define COG_PRESET_BALANCED 1
#define COG_PRESET_STRONG 2
#define COG_PRESET_CELLS 3
#define COG_PRESET_STEPS 3
// Right hand end of the separation track, as a fraction of frame width. Three
// times the 0.5 percent that phase 6 measured as the useful maximum: past
// there depth stops growing and only the strain does, so the far end of the
// track is drawn marked rather than left off.
#define COG_SEP_MAX 0.015f
// Steps along that track, so a dragged value lands exactly on one of the
// tenths of a percent the preference is stored in
#define COG_SEP_STEPS 15

// Picture tab rows are the four PICTURE_ values in their order, each a track
// with a tick at the picture as streamed, over the reset button. Live in
// every session and every room, since the grade only changes colours.

// About tab: the app and its version, and no rows, only two buttons: the one
// that opens the Ko-fi sheet with the page's QR code, with a line under it
// saying it is optional, over the one that puts the panel away for the report
// sheet. Where the buttons sit on the panel.
#define COG_KOFI_L 0.25f
#define COG_KOFI_R 0.75f
#define COG_KOFI_T 0.45f
#define COG_KOFI_B 0.57f
#define COG_REPORT_L 0.25f
#define COG_REPORT_R 0.75f
#define COG_REPORT_T 0.69f
#define COG_REPORT_B 0.81f

// Display tab rows. Cells rather than a track, so a press picks one instead of
// dragging a value. The head aim, gamepad and ray rows are the bar's buttons
// for the session, so they are not stored. Head aim's is greyed unless the
// screen is locked to the head outside a room. The gamepad row is Pointer or
// Gamepad, what the controllers are; the controllers row is whether their
// model is drawn.
#define COG_OPTION_SHARPEN 0
#define COG_OPTION_SUPERSAMPLE 1
#define COG_OPTION_STATS   2
#define COG_OPTION_HEAD_LOCK 3
#define COG_OPTION_HEAD_AIM 4
#define COG_OPTION_GAMEPAD 5
#define COG_OPTION_POINTER_SLEEP 6
#define COG_OPTION_RAY 7
#define COG_OPTION_CONTROLLERS 8
#define COG_OPTION_CLICK_SOUND 9
#define COG_OPTION_AMBILIGHT 10
#define COG_OPTION_ROOM_LIGHT 11
#define COG_OPTION_COUNT   12
#define COG_SHARPEN_CELLS 3
#define COG_SUPERSAMPLE_CELLS 3
#define COG_STATS_CELLS   2
#define COG_HEAD_LOCK_CELLS 2
#define COG_HEAD_AIM_CELLS 2
#define COG_GAMEPAD_CELLS 2
#define COG_POINTER_SLEEP_CELLS 2
#define COG_RAY_CELLS 2
#define COG_CONTROLLERS_CELLS 2
#define COG_CLICK_SOUND_CELLS 2
#define COG_AMBI_CELLS    2
#define COG_ROOM_LIGHT_CELLS 2
// The one row on this tab that is a track rather than cells, under the option
// rows, so the glow can be turned down without leaving the tab it lives on.
// This tab has no reset button for it to land on.
#define COG_DISPLAY_SLIDER_ROW 12
// Thirteen rows on this tab, so its rows start a little higher and sit closer
// together than the other tabs', with shallower cells to keep a gap between
// them. The last is centred at 0.917 and its thumb still clears the bottom
// edge, grown or not. The hit band is half the pitch, so neighbouring bands
// meet without overlapping, and the first starts just under the tab bar.
#define COG_DISPLAY_ROW_V0 0.197f
#define COG_DISPLAY_ROW_STEP 0.055f
#define COG_DISPLAY_ROW_HALF 0.0275f
#define COG_DISPLAY_CELL_HALF 0.023f
// The marks on the display tab's cells, which of each row's cells is in
// force, drawn in Java as one strip over the column of cells rather than a
// ring each, so the tab costs one layer for them however many rows it has.
// Redrawn when one changes. Where the strip sits, as fractions of the panel.
#define COG_MARKS_TEX_W 408
#define COG_MARKS_TEX_H 424
#define COG_MARKS_L 0.41f
#define COG_MARKS_T 0.17f
// The time and the battery on a strip just over the panel's top edge, drawn
// in Java when the minute or the battery moves. Half the panel's width.
#define COG_CLOCK_TEX_W 384
#define COG_CLOCK_TEX_H 48

// In world keyboard, a full desktop keyboard: F row, number row, the letter
// rows, both Shifts, Ctrl, Win, Alt, AltGr, the editing and arrow keys, and a
// numpad that can be shown or put away. One sheet of art per state, drawn in
// Java like the other panels, and the layout arrives with it: the native side
// is handed rectangles and codes and knows nothing else about what the keys
// say. A state is a layout (German ISO or US ANSI) and whether the numpad is
// out, layout * 2 + numpad. Without the numpad only the left part of the
// sheet, KB_TEX_W wide at most, is shown, and the panel is that much narrower.
#define KB_TEX_W 2048
#define KB_TEX_H 608
#define KB_STATE_NUMPAD  1
#define KB_LAYOUT_DE     0
#define KB_LAYOUT_US     1
#define KB_LAYOUT_COUNT  2
#define KB_STATE_COUNT   4
// Codes under zero change the keyboard instead of typing, and 0 is a blank
// with no key on it. Every key that types is a Windows virtual key code added
// to KB_CODE_VK, always the code of the key at that place on a US keyboard,
// which is how the host protocol carries a key: the host turns it back into
// the scancode and its own layout decides the character, as with a USB
// keyboard.
#define KB_CODE_SHIFT   -2
#define KB_CODE_NUMPAD  -3
#define KB_CODE_HIDE    -4
#define KB_CODE_LAYOUT  -5
#define KB_CODE_CTRL    -6
#define KB_CODE_ALT     -7
#define KB_CODE_WIN     -8
#define KB_CODE_ALTGR   -9
#define KB_CODE_VK      65536
// The modifier bits, the same as the host protocol's own, and AltGr, which
// goes to the host as the right Alt key
#define KB_MOD_SHIFT 1
#define KB_MOD_CTRL  2
#define KB_MOD_ALT   4
#define KB_MOD_WIN   8
#define KB_MOD_ALTGR 16
// A modifier tapped twice inside this long locks on until it is tapped again
#define KB_DOUBLE_TAP_MS 400
// Backspace, Delete, the arrows and the page keys repeat while held: the
// first repeat after KB_REPEAT_DELAY_MS, then one every KB_REPEAT_EVERY_MS
#define KB_REPEAT_DELAY_MS 450
#define KB_REPEAT_EVERY_MS 60

// Report a problem, the sheet the About tab's button opens over the picture
// with the keyboard under it: a note, an address to answer, a line saying
// what goes, and Cancel and Send. Unlike the other panels it is drawn again
// in Java whenever what it shows changes, the words in its fields above all,
// so it is one sheet. Where its parts sit, as fractions of it.
#define REPORT_TEX_W 1024
#define REPORT_TEX_H 640
#define REPORT_FIELD_L 0.05f
#define REPORT_FIELD_R 0.95f
#define REPORT_NOTE_T 0.175f
#define REPORT_NOTE_B 0.425f
#define REPORT_EMAIL_T 0.50f
#define REPORT_EMAIL_B 0.5875f
#define REPORT_BTN_T 0.8125f
#define REPORT_BTN_B 0.9375f
#define REPORT_CANCEL_L 0.05f
#define REPORT_CANCEL_R 0.47f
#define REPORT_SEND_L 0.53f
#define REPORT_SEND_R 0.95f
// The parts a press can land on, which is also what IN_REPORT says was
// pressed, and the sheet having just come up
#define REPORT_ZONE_NONE 0
#define REPORT_ZONE_NOTE 1
#define REPORT_ZONE_EMAIL 2
#define REPORT_ZONE_CANCEL 3
#define REPORT_ZONE_SEND 4
#define REPORT_OPENED 5

// The button that ends the stream and the prompt it opens. The sheet is drawn
// in Java like the other panels, one per lit button, so hovering one is
// another handle in the layer rather than an upload.
#define EXIT_TEX_W 512
#define EXIT_TEX_H 256
// Which zone of the sheet the ray is on, and the sheet drawn with that zone
// lit, so the two share their numbering
#define EXIT_ZONE_NONE   0
#define EXIT_ZONE_EXIT   1
#define EXIT_ZONE_CANCEL 2
#define EXIT_ART_COUNT   3
// Where the two buttons sit on the sheet, as fractions of it
#define EXIT_BTN_T 0.56f
#define EXIT_BTN_B 0.86f
#define EXIT_EXIT_L 0.08f
#define EXIT_EXIT_R 0.46f
#define EXIT_CANCEL_L 0.54f
#define EXIT_CANCEL_R 0.92f

// The hand lock hint, the sheet that says once a session how the triple pinch
// locks the hands, the first time they point: its words over OK and "Don't
// show this again", in the exit prompt's style. One sheet, drawn in Java at
// the start of a session that may show it, with the ring over the button
// under the ray a quad of its own. Where the buttons sit, as fractions of it.
#define HINT_TEX_W 1024
#define HINT_TEX_H 448
#define HINT_BTN_T 0.70f
#define HINT_BTN_B 0.88f
#define HINT_OK_L 0.06f
#define HINT_OK_R 0.36f
#define HINT_NEVER_L 0.42f
#define HINT_NEVER_R 0.94f
// Which of its buttons a point is on
#define HINT_ZONE_NONE  0
#define HINT_ZONE_OK    1
#define HINT_ZONE_NEVER 2

// The Ko-fi sheet the About tab's button opens, in the exit prompt's style:
// the title, the page's QR code on the left, its address and a line on the
// right, and one Close button. Drawn once in Java at the start of a session,
// with the ring over the button a quad of its own. The code goes on a pixel
// for a pixel, its quiet zone included, with its top left corner where these
// say; the button sits where these say, all as fractions of the sheet.
#define KOFI_TEX_W 1024
#define KOFI_TEX_H 512
#define KOFI_QR_PX 296
#define KOFI_QR_L 0.05f
#define KOFI_QR_T 0.22f
#define KOFI_BTN_T 0.76f
#define KOFI_BTN_B 0.92f
#define KOFI_CLOSE_L 0.64f
#define KOFI_CLOSE_R 0.95f
// Whether a point is on its button
#define KOFI_ZONE_NONE  0
#define KOFI_ZONE_CLOSE 1

#endif
