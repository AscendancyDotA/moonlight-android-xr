// The Diorama tab's lanes (xr_tune.h)
#include <math.h>

#include "xr_tune.h"

typedef struct {
    int min, max, def, step, off;
    const char* name;
} Lane;

static const Lane LANES[TUNE_COUNT] = {
    { TUNE_VIEW_MIN, TUNE_VIEW_MAX, TUNE_VIEW_DEF, TUNE_VIEW_STEP, 0, "view" },
    { TUNE_GRID_MIN, TUNE_GRID_MAX, TUNE_GRID_DEF, TUNE_GRID_STEP, TUNE_GRID_DEF, "grid" },
    { TUNE_RELIEF_MIN, TUNE_RELIEF_MAX, TUNE_RELIEF_DEF, TUNE_RELIEF_STEP, 0, "relief" },
    // Off is round 6's place: the whole relief in front of the screen
    { TUNE_PLANE_MIN, TUNE_PLANE_MAX, TUNE_PLANE_DEF, TUNE_PLANE_STEP, 0, "screen plane" },
    { TUNE_CUT_MIN, TUNE_CUT_MAX, TUNE_CUT_DEF, TUNE_CUT_STEP, 0, "cut" },
    { TUNE_CURVE_MIN, TUNE_CURVE_MAX, TUNE_CURVE_DEF, TUNE_CURVE_STEP, 0, "curve" },
    { TUNE_BACKDROP_MIN, TUNE_BACKDROP_MAX, TUNE_BACKDROP_DEF, TUNE_BACKDROP_STEP, 0, "backdrop" },
    { TUNE_BOX_MIN, TUNE_BOX_MAX, TUNE_BOX_DEF, TUNE_BOX_STEP, 0, "box" },
    { TUNE_BOX_WIDTH_MIN, TUNE_BOX_WIDTH_MAX, TUNE_BOX_WIDTH_DEF, TUNE_BOX_WIDTH_STEP, 1,
      "box width" },
    { TUNE_SHARPEN_MIN, TUNE_SHARPEN_MAX, TUNE_SHARPEN_DEF, TUNE_SHARPEN_STEP, 0, "sharpen" },
    // Off is round 6's render: the whole view at the room's eye size
    { TUNE_RES_MIN, TUNE_RES_MAX, TUNE_RES_DEF, TUNE_RES_STEP, 0, "resolution" },
    { TUNE_FLATTEN_MIN, TUNE_FLATTEN_MAX, TUNE_FLATTEN_DEF, TUNE_FLATTEN_STEP, 0, "flatten" },
    { TUNE_TEMPORAL_MIN, TUNE_TEMPORAL_MAX, TUNE_TEMPORAL_DEF, TUNE_TEMPORAL_STEP, 0,
      "temporal" },
    { TUNE_RANGE_MIN, TUNE_RANGE_MAX, TUNE_RANGE_DEF, TUNE_RANGE_STEP, 0, "range" },
    { TUNE_STILL_MIN, TUNE_STILL_MAX, TUNE_STILL_DEF, TUNE_STILL_STEP, 0, "still" },
    { TUNE_FREEZE_MIN, TUNE_FREEZE_MAX, TUNE_FREEZE_DEF, TUNE_FREEZE_STEP, 0, "freeze" },
    { TUNE_MEDIAN_MIN, TUNE_MEDIAN_MAX, TUNE_MEDIAN_DEF, TUNE_MEDIAN_STEP, 0, "median" },
    { TUNE_BILATERAL_MIN, TUNE_BILATERAL_MAX, TUNE_BILATERAL_DEF, TUNE_BILATERAL_STEP, 0,
      "bilateral" },
    { TUNE_DEPTH_AA_MIN, TUNE_DEPTH_AA_MAX, TUNE_DEPTH_AA_DEF, TUNE_DEPTH_AA_STEP, 0,
      "depth aa" },
    { TUNE_DILATION_MIN, TUNE_DILATION_MAX, TUNE_DILATION_DEF, TUNE_DILATION_STEP, 0,
      "dilation" },
    { TUNE_HOLES_MIN, TUNE_HOLES_MAX, TUNE_HOLES_DEF, TUNE_HOLES_STEP, 0, "hole fill" },
    { TUNE_MERGE_MIN, TUNE_MERGE_MAX, TUNE_MERGE_DEF, TUNE_MERGE_STEP, 0, "merge" },
    // Round 8's Range page; off is round 7's way (Normalized, no curve, no
    // window, no flat detector) or, for a value with no off, its default
    { TUNE_RANGE_MODE_MIN, TUNE_RANGE_MODE_MAX, TUNE_RANGE_MODE_DEF, TUNE_RANGE_MODE_STEP,
      RANGE_MODE_NORMALIZED, "range mode" },
    { TUNE_FG_SCALE_MIN, TUNE_FG_SCALE_MAX, TUNE_FG_SCALE_DEF, TUNE_FG_SCALE_STEP, 0,
      "foreground scale" },
    { TUNE_RANGE_WINDOW_MIN, TUNE_RANGE_WINDOW_MAX, TUNE_RANGE_WINDOW_DEF, TUNE_RANGE_WINDOW_STEP,
      1, "range window" },
    { TUNE_FIXED_GAIN_MIN, TUNE_FIXED_GAIN_MAX, TUNE_FIXED_GAIN_DEF, TUNE_FIXED_GAIN_STEP,
      TUNE_FIXED_GAIN_DEF, "fixed gain" },
    { TUNE_FIXED_TAU_MIN, TUNE_FIXED_TAU_MAX, TUNE_FIXED_TAU_DEF, TUNE_FIXED_TAU_STEP,
      TUNE_FIXED_TAU_DEF, "fixed reference time" },
    { TUNE_RELIEF_CAP_MIN, TUNE_RELIEF_CAP_MAX, TUNE_RELIEF_CAP_DEF, TUNE_RELIEF_CAP_STEP,
      TUNE_RELIEF_CAP_DEF, "relief cap" },
    { TUNE_METRIC_SCALE_MIN, TUNE_METRIC_SCALE_MAX, TUNE_METRIC_SCALE_DEF, TUNE_METRIC_SCALE_STEP,
      RANGE_SCALE_DISPARITY, "metric use" },
    { TUNE_CAP_M_MIN, TUNE_CAP_M_MAX, TUNE_CAP_M_DEF, TUNE_CAP_M_STEP, TUNE_CAP_M_DEF, "cap range" },
    { TUNE_KNEE_MIN, TUNE_KNEE_MAX, TUNE_KNEE_DEF, TUNE_KNEE_STEP, 0, "knee" },
    { TUNE_REAL_CM_MIN, TUNE_REAL_CM_MAX, TUNE_REAL_CM_DEF, TUNE_REAL_CM_STEP, TUNE_REAL_CM_DEF,
      "real size" },
    { TUNE_FLAT_MIN, TUNE_FLAT_MAX, TUNE_FLAT_DEF, TUNE_FLAT_STEP, 0, "flat content" },
    // Round 9's Steady page; off is round 8's way
    { TUNE_STEADY_MIN, TUNE_STEADY_MAX, TUNE_STEADY_DEF, TUNE_STEADY_STEP, 0, "steady filter" },
    { TUNE_STEADY_SPEED_MIN, TUNE_STEADY_SPEED_MAX, TUNE_STEADY_SPEED_DEF, TUNE_STEADY_SPEED_STEP,
      0, "steady speed" },
    { TUNE_DEADBAND_MIN, TUNE_DEADBAND_MAX, TUNE_DEADBAND_DEF, TUNE_DEADBAND_STEP, 0,
      "dead band" },
    { TUNE_MOTION_PASS_MIN, TUNE_MOTION_PASS_MAX, TUNE_MOTION_PASS_DEF, TUNE_MOTION_PASS_STEP, 0,
      "motion pass" },
    { TUNE_CUT_HOLD_MIN, TUNE_CUT_HOLD_MAX, TUNE_CUT_HOLD_DEF, TUNE_CUT_HOLD_STEP, 0, "cut hold" },
    { TUNE_MESH_RAMP_MIN, TUNE_MESH_RAMP_MAX, TUNE_MESH_RAMP_DEF, TUNE_MESH_RAMP_STEP, 0,
      "mesh ramp" },
    { TUNE_SCREEN_RAMP_MIN, TUNE_SCREEN_RAMP_MAX, TUNE_SCREEN_RAMP_DEF, TUNE_SCREEN_RAMP_STEP, 0,
      "screen ramp" },
    { TUNE_RANGE_LOCK_MIN, TUNE_RANGE_LOCK_MAX, TUNE_RANGE_LOCK_DEF, TUNE_RANGE_LOCK_STEP, 0,
      "range lock" },
    // Round 10's World page; off is round 9's relief, the box filled
    { TUNE_PROJECTION_MIN, TUNE_PROJECTION_MAX, TUNE_PROJECTION_DEF, TUNE_PROJECTION_STEP,
      DIORAMA_PROJ_RELIEF, "projection" },
    { TUNE_PERSP_MIN, TUNE_PERSP_MAX, TUNE_PERSP_DEF, TUNE_PERSP_STEP, 0, "perspective" },
    { TUNE_FOV_MIN, TUNE_FOV_MAX, TUNE_FOV_DEF, TUNE_FOV_STEP, TUNE_FOV_DEF, "field of view" },
    { TUNE_PERSP_SIZE_MIN, TUNE_PERSP_SIZE_MAX, TUNE_PERSP_SIZE_DEF, TUNE_PERSP_SIZE_STEP,
      TUNE_PERSP_SIZE_DEF, "size plane" },
    { TUNE_DEPTH_RATIO_MIN, TUNE_DEPTH_RATIO_MAX, TUNE_DEPTH_RATIO_DEF, TUNE_DEPTH_RATIO_STEP,
      TUNE_DEPTH_RATIO_DEF, "far to near" },
    { TUNE_ANCHOR_MIN, TUNE_ANCHOR_MAX, TUNE_ANCHOR_DEF, TUNE_ANCHOR_STEP, DIORAMA_ANCHOR_BACK,
      "anchor" },
    // Round 11: off is round 10's way (no hold, the plain grid read, the
    // scene on the placed picture, the controls on it)
    { TUNE_INPUT_HOLD_MIN, TUNE_INPUT_HOLD_MAX, TUNE_INPUT_HOLD_DEF, TUNE_INPUT_HOLD_STEP, 0,
      "input hold" },
    { TUNE_GRID_FILTER_MIN, TUNE_GRID_FILTER_MAX, TUNE_GRID_FILTER_DEF, TUNE_GRID_FILTER_STEP, 0,
      "grid prefilter" },
    { TUNE_DISTANCE_MIN, TUNE_DISTANCE_MAX, TUNE_DISTANCE_DEF, TUNE_DISTANCE_STEP,
      TUNE_DISTANCE_MIN, "distance" },
    { TUNE_TRUE_SCALE_MIN, TUNE_TRUE_SCALE_MAX, TUNE_TRUE_SCALE_DEF, TUNE_TRUE_SCALE_STEP, 0,
      "true size" },
    { TUNE_DIST_FOLLOW_MIN, TUNE_DIST_FOLLOW_MAX, TUNE_DIST_FOLLOW_DEF, TUNE_DIST_FOLLOW_STEP, 0,
      "distance follow" },
    { TUNE_UI_PLACE_MIN, TUNE_UI_PLACE_MAX, TUNE_UI_PLACE_DEF, TUNE_UI_PLACE_STEP,
      UI_PLACE_PICTURE, "controls" },
    { TUNE_POINTER_DIST_MIN, TUNE_POINTER_DIST_MAX, TUNE_POINTER_DIST_DEF, TUNE_POINTER_DIST_STEP,
      TUNE_POINTER_DIST_DEF, "pointer plane" },
    // Round 14: off is round 12's way (every map on its own scale and shift,
    // nothing held)
    { TUNE_GAUGE_MIN, TUNE_GAUGE_MAX, TUNE_GAUGE_DEF, TUNE_GAUGE_STEP, 0, "gauge lock" },
    { TUNE_PULSE_TEST_MIN, TUNE_PULSE_TEST_MAX, TUNE_PULSE_TEST_DEF, TUNE_PULSE_TEST_STEP, 0,
      "pulse test" },
};

static int ok(int id) {
    return id >= 0 && id < TUNE_COUNT;
}

int tuneMin(int id) {
    return ok(id) ? LANES[id].min : 0;
}

int tuneMax(int id) {
    return ok(id) ? LANES[id].max : 0;
}

int tuneDefault(int id) {
    return ok(id) ? LANES[id].def : 0;
}

int tuneStep(int id) {
    return ok(id) ? LANES[id].step : 1;
}

int tuneOff(int id) {
    return ok(id) ? LANES[id].off : 0;
}

const char* tuneName(int id) {
    return ok(id) ? LANES[id].name : "?";
}

int tuneClamp(int id, int units) {
    if (!ok(id)) {
        return 0;
    }
    return units < LANES[id].min ? LANES[id].min : units > LANES[id].max ? LANES[id].max : units;
}

int tuneSteps(int id) {
    if (!ok(id)) {
        return 0;
    }
    return (LANES[id].max - LANES[id].min) / LANES[id].step;
}

float tunePlace(int id, int units) {
    if (!ok(id) || LANES[id].max <= LANES[id].min) {
        return 0.0f;
    }
    return (float)(tuneClamp(id, units) - LANES[id].min)
            / (float)(LANES[id].max - LANES[id].min);
}

int tuneUnitsAt(int id, float t) {
    if (!ok(id)) {
        return 0;
    }
    t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
    int steps = tuneSteps(id);
    int step = (int)lroundf(t * (float)steps);
    return tuneClamp(id, LANES[id].min + step * LANES[id].step);
}

int tunePageRows(int page) {
    if (page == 0) {
        return TUNE_PAGE0_ROWS;
    }
    if (page == 1) {
        return TUNE_PAGE2_FIRST - TUNE_PAGE0_ROWS;
    }
    if (page == 2) {
        return TUNE_PAGE3_FIRST - TUNE_PAGE2_FIRST;
    }
    // Round 11's rows are appended to the ids (the stored slots keep their
    // order) and shown at the end of their pages
    if (page == 3) {
        return TUNE_PAGE4_FIRST - TUNE_PAGE3_FIRST + TUNE_STEADY_EXTRA2_ROWS
                + TUNE_STEADY_EXTRA_ROWS;
    }
    if (page == 4) {
        return TUNE_STEADY_EXTRA_FIRST - TUNE_PAGE4_FIRST + TUNE_WORLD_EXTRA_ROWS;
    }
    return 0;
}

int tuneIdAt(int page, int row) {
    if (row < 0 || row >= tunePageRows(page)) {
        return -1;
    }
    if (page == 3) {
        // Round 14's two rows ahead of round 11's two
        int base = TUNE_PAGE4_FIRST - TUNE_PAGE3_FIRST;
        int base2 = base + TUNE_STEADY_EXTRA2_ROWS;
        return row < base ? TUNE_PAGE3_FIRST + row
                : row < base2 ? TUNE_STEADY_EXTRA2_FIRST + row - base
                : TUNE_STEADY_EXTRA_FIRST + row - base2;
    }
    if (page == 4) {
        int base = TUNE_STEADY_EXTRA_FIRST - TUNE_PAGE4_FIRST;
        return row < base ? TUNE_PAGE4_FIRST + row : TUNE_WORLD_EXTRA_FIRST + row - base;
    }
    return page == 0 ? row : page == 1 ? TUNE_PAGE0_ROWS + row : TUNE_PAGE2_FIRST + row;
}

int tunePageOf(int id) {
    for (int page = 0; page < TUNE_PAGES; page++) {
        for (int row = 0; row < tunePageRows(page); row++) {
            if (tuneIdAt(page, row) == id) {
                return page;
            }
        }
    }
    return -1;
}

int tuneLiveNeeds(int id, const int* tune, int dioramaOn) {
    int learned = tune[TUNE_RANGE_MODE] == RANGE_MODE_LEARNED
            || tune[TUNE_RANGE_MODE] == RANGE_MODE_LEARNED_R11;
    int persp = tune[TUNE_PROJECTION] == DIORAMA_PROJ_PERSPECTIVE && tune[TUNE_PERSP] > 0;
    // Round 18: the real size screen stands where these put the diorama's
    // scene, so they are live with it as well
    if (tune[TUNE_VIEW] == VIEW_REAL
            && (id == TUNE_RELIEF || id == TUNE_PLANE || id == TUNE_PROJECTION || id == TUNE_PERSP
                || id == TUNE_FOV || id == TUNE_PERSP_SIZE || id == TUNE_ANCHOR
                || id == TUNE_DEPTH_RATIO || id == TUNE_DISTANCE || id == TUNE_TRUE_SCALE
                || id == TUNE_DIST_FOLLOW)) {
        dioramaOn = 1;
    }
    switch (id) {
        // Round 10: the relief's depth has no say in a full perspective,
        // whose depth is the camera's (Field of view sets it)
        case TUNE_RELIEF:
            return !dioramaOn ? TUNE_VIEW
                    : persp && tune[TUNE_PERSP] >= TUNE_PERSP_MAX ? TUNE_PERSP : -1;
        // The World page: the perspective's own, and the anchor, which only
        // the learned range's metres give a meaning
        case TUNE_PROJECTION:
            return dioramaOn ? -1 : TUNE_VIEW;
        case TUNE_PERSP:
        case TUNE_FOV:
        case TUNE_PERSP_SIZE:
            return !dioramaOn ? TUNE_VIEW
                    : tune[TUNE_PROJECTION] == DIORAMA_PROJ_PERSPECTIVE ? -1 : TUNE_PROJECTION;
        case TUNE_ANCHOR:
            return !dioramaOn ? TUNE_VIEW : learned ? -1 : TUNE_RANGE_MODE;
        case TUNE_DEPTH_RATIO:
            // The frustum's depth, or the empty space the anchor keeps
            return !dioramaOn ? TUNE_VIEW
                    : persp || (learned && tune[TUNE_ANCHOR] != DIORAMA_ANCHOR_BACK) ? -1
                    : tune[TUNE_PROJECTION] == DIORAMA_PROJ_PERSPECTIVE ? TUNE_PERSP
                    : TUNE_PROJECTION;
        // The diorama's look, only in its view
        case TUNE_GRID:
        case TUNE_PLANE:
        case TUNE_CUT:
        case TUNE_CURVE:
        case TUNE_BACKDROP:
        case TUNE_BOX:
        case TUNE_SHARPEN:
        case TUNE_RES:
        case TUNE_MESH_RAMP:
            return dioramaOn ? -1 : TUNE_VIEW;
        case TUNE_BOX_WIDTH:
            return !dioramaOn ? TUNE_VIEW : tune[TUNE_BOX] > 0 ? -1 : TUNE_BOX;
        case TUNE_CUT_HOLD:
            return !dioramaOn ? TUNE_VIEW : tune[TUNE_CUT] > 0 ? -1 : TUNE_CUT;
        // The screen's gaps, which the diorama has none of
        case TUNE_HOLES:
        case TUNE_MERGE:
        case TUNE_SCREEN_RAMP:
            return dioramaOn ? TUNE_VIEW : -1;
        // Each range mode's own
        case TUNE_FIXED_GAIN:
        case TUNE_FIXED_TAU:
            return tune[TUNE_RANGE_MODE] == RANGE_MODE_FIXED ? -1 : TUNE_RANGE_MODE;
        case TUNE_RELIEF_CAP:
            return tune[TUNE_RANGE_MODE] != RANGE_MODE_NORMALIZED ? -1 : TUNE_RANGE_MODE;
        case TUNE_METRIC_SCALE:
            return learned ? -1 : TUNE_RANGE_MODE;
        case TUNE_CAP_M:
        case TUNE_KNEE:
            return !learned ? TUNE_RANGE_MODE
                    : tune[TUNE_METRIC_SCALE] == RANGE_SCALE_CAP ? -1 : TUNE_METRIC_SCALE;
        case TUNE_REAL_CM:
            return !learned ? TUNE_RANGE_MODE
                    : tune[TUNE_METRIC_SCALE] == RANGE_SCALE_REAL ? -1 : TUNE_METRIC_SCALE;
        // Round 11: the grid's read and where the scene starts are the
        // diorama's; the true size needs the learned range's metres
        case TUNE_GRID_FILTER:
        case TUNE_DISTANCE:
            return dioramaOn ? -1 : TUNE_VIEW;
        case TUNE_TRUE_SCALE:
            return !dioramaOn ? TUNE_VIEW : !learned ? TUNE_RANGE_MODE
                    : tune[TUNE_DISTANCE] >= 0 ? -1 : TUNE_DISTANCE;
        case TUNE_DIST_FOLLOW:
            return !dioramaOn ? TUNE_VIEW : tune[TUNE_DISTANCE] >= 0 ? -1 : TUNE_DISTANCE;
        case TUNE_POINTER_DIST:
            return tune[TUNE_UI_PLACE] != UI_PLACE_PICTURE ? -1 : TUNE_UI_PLACE;
        // The steady filter's own
        case TUNE_STEADY_SPEED:
            return tune[TUNE_STEADY] > 0 ? -1 : TUNE_STEADY;
        case TUNE_MOTION_PASS:
            return tune[TUNE_STEADY] > 0 || tune[TUNE_DEADBAND] > 0 ? -1 : TUNE_STEADY;
        default:
            return -1;
    }
}

int tuneLive(int id, const int* tune, int dioramaOn) {
    return ok(id) && tuneLiveNeeds(id, tune, dioramaOn) < 0;
}

int tuneFlip(int id, int units, int* saved) {
    int off = tuneOff(id);
    if (units != off) {
        *saved = units;
        return off;
    }
    int back = *saved;
    if (back == off || back < tuneMin(id) || back > tuneMax(id)) {
        back = tuneDefault(id) != off ? tuneDefault(id)
                : (off == tuneMax(id) ? tuneMin(id) : tuneMax(id));
    }
    *saved = units;
    return back;
}

float tunePack(int id, int units) {
    return (float)(id * TUNE_PACK + units + TUNE_PACK / 2);
}

int tuneUnpack(float packed, int* id, int* units) {
    int v = (int)lroundf(packed);
    if (v < 0) {
        return 0;
    }
    int i = v / TUNE_PACK;
    if (!ok(i)) {
        return 0;
    }
    *id = i;
    *units = tuneClamp(i, v % TUNE_PACK - TUNE_PACK / 2);
    return 1;
}
