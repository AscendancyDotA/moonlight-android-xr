package com.limelight.binding.video;

import java.util.Locale;
import java.util.Map;

/**
 * The Diorama tab's values (TUNE_ in xr_shared.h) on this side: the stored
 * units and where they live, the words the tab and its notices use, and the
 * round trip of the values the 2d settings already had (view, grid, relief,
 * cut, curve, backdrop, box, the hole fill, merge and edge dilation), which
 * stay under their own keys so the 2d settings and the tab always agree.
 * Every other value has an int key of its own. Plain values and maps, so the
 * unit tests reach all of it.
 */
public final class Tune {

    /** The new values' keys, by id; null where an older key holds it. */
    static final String[] KEYS = new String[XrShared.TUNE_COUNT];
    /** The words beside each track, by id. */
    static final String[] LABELS = new String[XrShared.TUNE_COUNT];

    static {
        KEYS[XrShared.TUNE_PLANE] = "vr_tune_plane";
        KEYS[XrShared.TUNE_BOX] = "vr_tune_box";
        KEYS[XrShared.TUNE_BOX_WIDTH] = "vr_tune_box_width";
        KEYS[XrShared.TUNE_SHARPEN] = "vr_tune_sharpen";
        KEYS[XrShared.TUNE_RES] = "vr_tune_resolution";
        KEYS[XrShared.TUNE_FLATTEN] = "vr_tune_flatten";
        KEYS[XrShared.TUNE_TEMPORAL] = "vr_tune_temporal";
        KEYS[XrShared.TUNE_RANGE] = "vr_tune_range";
        KEYS[XrShared.TUNE_STILL] = "vr_tune_still";
        KEYS[XrShared.TUNE_FREEZE] = "vr_tune_freeze";
        KEYS[XrShared.TUNE_MEDIAN] = "vr_tune_median";
        KEYS[XrShared.TUNE_BILATERAL] = "vr_tune_bilateral";
        KEYS[XrShared.TUNE_DEPTH_AA] = "vr_tune_edge_aa";
        KEYS[XrShared.TUNE_RANGE_MODE] = "vr_tune_range_mode";
        KEYS[XrShared.TUNE_FG_SCALE] = "vr_tune_fg_scale";
        KEYS[XrShared.TUNE_RANGE_WINDOW] = "vr_tune_range_window";
        KEYS[XrShared.TUNE_FIXED_GAIN] = "vr_tune_fixed_gain";
        KEYS[XrShared.TUNE_FIXED_TAU] = "vr_tune_fixed_tau";
        KEYS[XrShared.TUNE_RELIEF_CAP] = "vr_tune_relief_cap";
        KEYS[XrShared.TUNE_METRIC_SCALE] = "vr_tune_metric_scale";
        KEYS[XrShared.TUNE_CAP_M] = "vr_tune_cap_m";
        KEYS[XrShared.TUNE_KNEE] = "vr_tune_knee";
        KEYS[XrShared.TUNE_REAL_CM] = "vr_tune_real_cm";
        KEYS[XrShared.TUNE_FLAT] = "vr_tune_flat";
        KEYS[XrShared.TUNE_STEADY] = "vr_tune_steady";
        KEYS[XrShared.TUNE_STEADY_SPEED] = "vr_tune_steady_speed";
        KEYS[XrShared.TUNE_DEADBAND] = "vr_tune_deadband";
        KEYS[XrShared.TUNE_MOTION_PASS] = "vr_tune_motion_pass";
        KEYS[XrShared.TUNE_CUT_HOLD] = "vr_tune_cut_hold";
        KEYS[XrShared.TUNE_MESH_RAMP] = "vr_tune_mesh_ramp";
        KEYS[XrShared.TUNE_SCREEN_RAMP] = "vr_tune_screen_ramp";
        KEYS[XrShared.TUNE_RANGE_LOCK] = "vr_tune_range_lock";
        KEYS[XrShared.TUNE_PROJECTION] = "vr_tune_projection";
        KEYS[XrShared.TUNE_PERSP] = "vr_tune_persp";
        KEYS[XrShared.TUNE_FOV] = "vr_tune_fov";
        KEYS[XrShared.TUNE_PERSP_SIZE] = "vr_tune_persp_size";
        KEYS[XrShared.TUNE_DEPTH_RATIO] = "vr_tune_depth_ratio";
        KEYS[XrShared.TUNE_ANCHOR] = "vr_tune_anchor";
        KEYS[XrShared.TUNE_INPUT_HOLD] = "vr_tune_input_hold";
        KEYS[XrShared.TUNE_GRID_FILTER] = "vr_tune_grid_filter";
        KEYS[XrShared.TUNE_DISTANCE] = "vr_tune_distance";
        KEYS[XrShared.TUNE_TRUE_SCALE] = "vr_tune_true_scale";
        KEYS[XrShared.TUNE_DIST_FOLLOW] = "vr_tune_dist_follow";
        KEYS[XrShared.TUNE_UI_PLACE] = "vr_tune_ui_place";
        KEYS[XrShared.TUNE_POINTER_DIST] = "vr_tune_pointer_dist";
        // Round 14; the pulse test has no key, it is never stored
        KEYS[XrShared.TUNE_GAUGE] = "vr_tune_gauge";

        LABELS[XrShared.TUNE_VIEW] = "View";
        LABELS[XrShared.TUNE_GRID] = "Grid";
        LABELS[XrShared.TUNE_RELIEF] = "Relief";
        LABELS[XrShared.TUNE_PLANE] = "Screen plane";
        LABELS[XrShared.TUNE_CUT] = "Cut";
        LABELS[XrShared.TUNE_CURVE] = "Curve";
        LABELS[XrShared.TUNE_BACKDROP] = "Backdrop";
        LABELS[XrShared.TUNE_BOX] = "Box";
        LABELS[XrShared.TUNE_BOX_WIDTH] = "Box lines";
        LABELS[XrShared.TUNE_SHARPEN] = "Sharpen";
        LABELS[XrShared.TUNE_RES] = "Resolution";
        LABELS[XrShared.TUNE_FLATTEN] = "Flatten";
        LABELS[XrShared.TUNE_TEMPORAL] = "Smooth time";
        LABELS[XrShared.TUNE_RANGE] = "Stable range";
        LABELS[XrShared.TUNE_STILL] = "Still calm";
        LABELS[XrShared.TUNE_FREEZE] = "Freeze still";
        LABELS[XrShared.TUNE_MEDIAN] = "Median";
        LABELS[XrShared.TUNE_BILATERAL] = "Bilateral";
        LABELS[XrShared.TUNE_DEPTH_AA] = "Edge AA";
        LABELS[XrShared.TUNE_DILATION] = "Edge dilation";
        LABELS[XrShared.TUNE_HOLES] = "Hole fill";
        LABELS[XrShared.TUNE_MERGE] = "Soft merge";
        LABELS[XrShared.TUNE_RANGE_MODE] = "Range mode";
        LABELS[XrShared.TUNE_FG_SCALE] = "Foreground";
        LABELS[XrShared.TUNE_RANGE_WINDOW] = "Range window";
        LABELS[XrShared.TUNE_FIXED_GAIN] = "Fixed gain";
        LABELS[XrShared.TUNE_FIXED_TAU] = "Fixed memory";
        LABELS[XrShared.TUNE_RELIEF_CAP] = "Relief cap";
        LABELS[XrShared.TUNE_METRIC_SCALE] = "Metres as";
        LABELS[XrShared.TUNE_CAP_M] = "Cap range";
        LABELS[XrShared.TUNE_KNEE] = "Cap knee";
        LABELS[XrShared.TUNE_REAL_CM] = "Real size";
        LABELS[XrShared.TUNE_FLAT] = "Flat content";
        LABELS[XrShared.TUNE_STEADY] = "Steady filter";
        LABELS[XrShared.TUNE_STEADY_SPEED] = "Follow speed";
        LABELS[XrShared.TUNE_DEADBAND] = "Dead band";
        LABELS[XrShared.TUNE_MOTION_PASS] = "Motion pass";
        LABELS[XrShared.TUNE_CUT_HOLD] = "Cut hold";
        LABELS[XrShared.TUNE_MESH_RAMP] = "Mesh ramp";
        LABELS[XrShared.TUNE_SCREEN_RAMP] = "Screen ramp";
        LABELS[XrShared.TUNE_RANGE_LOCK] = "Range lock";
        LABELS[XrShared.TUNE_PROJECTION] = "Projection";
        LABELS[XrShared.TUNE_PERSP] = "Perspective";
        LABELS[XrShared.TUNE_FOV] = "Field of view";
        LABELS[XrShared.TUNE_PERSP_SIZE] = "Size plane";
        LABELS[XrShared.TUNE_DEPTH_RATIO] = "Far : near";
        LABELS[XrShared.TUNE_ANCHOR] = "Anchor";
        LABELS[XrShared.TUNE_INPUT_HOLD] = "Input hold";
        LABELS[XrShared.TUNE_GRID_FILTER] = "Grid prefilter";
        LABELS[XrShared.TUNE_DISTANCE] = "Distance";
        LABELS[XrShared.TUNE_TRUE_SCALE] = "True size";
        LABELS[XrShared.TUNE_DIST_FOLLOW] = "Distance follow";
        LABELS[XrShared.TUNE_UI_PLACE] = "Controls";
        LABELS[XrShared.TUNE_POINTER_DIST] = "Pointer plane";
        LABELS[XrShared.TUNE_GAUGE] = "Gauge lock";
        LABELS[XrShared.TUNE_PULSE_TEST] = "Pulse test";
    }

    /** The pages' names, page order. */
    static final String[] PAGES = { "Diorama look", "Depth filters (both views)",
                                    "Depth range (both views)", "Steady (no lag)",
                                    "World (perspective, anchor)", "Presets" };
    /** The page switch's cells. */
    static final String[] PAGE_CELLS = { "Diorama", "Depth", "Range", "Steady", "World",
                                         "Presets" };
    /** The A/B button's word. */
    static final String AB = "A/B last change";

    private static final int[][] LANES = {
        { XrShared.TUNE_VIEW_MIN, XrShared.TUNE_VIEW_MAX, XrShared.TUNE_VIEW_DEF },
        { XrShared.TUNE_GRID_MIN, XrShared.TUNE_GRID_MAX, XrShared.TUNE_GRID_DEF },
        { XrShared.TUNE_RELIEF_MIN, XrShared.TUNE_RELIEF_MAX, XrShared.TUNE_RELIEF_DEF },
        { XrShared.TUNE_PLANE_MIN, XrShared.TUNE_PLANE_MAX, XrShared.TUNE_PLANE_DEF },
        { XrShared.TUNE_CUT_MIN, XrShared.TUNE_CUT_MAX, XrShared.TUNE_CUT_DEF },
        { XrShared.TUNE_CURVE_MIN, XrShared.TUNE_CURVE_MAX, XrShared.TUNE_CURVE_DEF },
        { XrShared.TUNE_BACKDROP_MIN, XrShared.TUNE_BACKDROP_MAX, XrShared.TUNE_BACKDROP_DEF },
        { XrShared.TUNE_BOX_MIN, XrShared.TUNE_BOX_MAX, XrShared.TUNE_BOX_DEF },
        { XrShared.TUNE_BOX_WIDTH_MIN, XrShared.TUNE_BOX_WIDTH_MAX, XrShared.TUNE_BOX_WIDTH_DEF },
        { XrShared.TUNE_SHARPEN_MIN, XrShared.TUNE_SHARPEN_MAX, XrShared.TUNE_SHARPEN_DEF },
        { XrShared.TUNE_RES_MIN, XrShared.TUNE_RES_MAX, XrShared.TUNE_RES_DEF },
        { XrShared.TUNE_FLATTEN_MIN, XrShared.TUNE_FLATTEN_MAX, XrShared.TUNE_FLATTEN_DEF },
        { XrShared.TUNE_TEMPORAL_MIN, XrShared.TUNE_TEMPORAL_MAX, XrShared.TUNE_TEMPORAL_DEF },
        { XrShared.TUNE_RANGE_MIN, XrShared.TUNE_RANGE_MAX, XrShared.TUNE_RANGE_DEF },
        { XrShared.TUNE_STILL_MIN, XrShared.TUNE_STILL_MAX, XrShared.TUNE_STILL_DEF },
        { XrShared.TUNE_FREEZE_MIN, XrShared.TUNE_FREEZE_MAX, XrShared.TUNE_FREEZE_DEF },
        { XrShared.TUNE_MEDIAN_MIN, XrShared.TUNE_MEDIAN_MAX, XrShared.TUNE_MEDIAN_DEF },
        { XrShared.TUNE_BILATERAL_MIN, XrShared.TUNE_BILATERAL_MAX, XrShared.TUNE_BILATERAL_DEF },
        { XrShared.TUNE_DEPTH_AA_MIN, XrShared.TUNE_DEPTH_AA_MAX, XrShared.TUNE_DEPTH_AA_DEF },
        { XrShared.TUNE_DILATION_MIN, XrShared.TUNE_DILATION_MAX, XrShared.TUNE_DILATION_DEF },
        { XrShared.TUNE_HOLES_MIN, XrShared.TUNE_HOLES_MAX, XrShared.TUNE_HOLES_DEF },
        { XrShared.TUNE_MERGE_MIN, XrShared.TUNE_MERGE_MAX, XrShared.TUNE_MERGE_DEF },
        { XrShared.TUNE_RANGE_MODE_MIN, XrShared.TUNE_RANGE_MODE_MAX, XrShared.TUNE_RANGE_MODE_DEF },
        { XrShared.TUNE_FG_SCALE_MIN, XrShared.TUNE_FG_SCALE_MAX, XrShared.TUNE_FG_SCALE_DEF },
        { XrShared.TUNE_RANGE_WINDOW_MIN, XrShared.TUNE_RANGE_WINDOW_MAX,
          XrShared.TUNE_RANGE_WINDOW_DEF },
        { XrShared.TUNE_FIXED_GAIN_MIN, XrShared.TUNE_FIXED_GAIN_MAX, XrShared.TUNE_FIXED_GAIN_DEF },
        { XrShared.TUNE_FIXED_TAU_MIN, XrShared.TUNE_FIXED_TAU_MAX, XrShared.TUNE_FIXED_TAU_DEF },
        { XrShared.TUNE_RELIEF_CAP_MIN, XrShared.TUNE_RELIEF_CAP_MAX, XrShared.TUNE_RELIEF_CAP_DEF },
        { XrShared.TUNE_METRIC_SCALE_MIN, XrShared.TUNE_METRIC_SCALE_MAX,
          XrShared.TUNE_METRIC_SCALE_DEF },
        { XrShared.TUNE_CAP_M_MIN, XrShared.TUNE_CAP_M_MAX, XrShared.TUNE_CAP_M_DEF },
        { XrShared.TUNE_KNEE_MIN, XrShared.TUNE_KNEE_MAX, XrShared.TUNE_KNEE_DEF },
        { XrShared.TUNE_REAL_CM_MIN, XrShared.TUNE_REAL_CM_MAX, XrShared.TUNE_REAL_CM_DEF },
        { XrShared.TUNE_FLAT_MIN, XrShared.TUNE_FLAT_MAX, XrShared.TUNE_FLAT_DEF },
        { XrShared.TUNE_STEADY_MIN, XrShared.TUNE_STEADY_MAX, XrShared.TUNE_STEADY_DEF },
        { XrShared.TUNE_STEADY_SPEED_MIN, XrShared.TUNE_STEADY_SPEED_MAX,
          XrShared.TUNE_STEADY_SPEED_DEF },
        { XrShared.TUNE_DEADBAND_MIN, XrShared.TUNE_DEADBAND_MAX, XrShared.TUNE_DEADBAND_DEF },
        { XrShared.TUNE_MOTION_PASS_MIN, XrShared.TUNE_MOTION_PASS_MAX,
          XrShared.TUNE_MOTION_PASS_DEF },
        { XrShared.TUNE_CUT_HOLD_MIN, XrShared.TUNE_CUT_HOLD_MAX, XrShared.TUNE_CUT_HOLD_DEF },
        { XrShared.TUNE_MESH_RAMP_MIN, XrShared.TUNE_MESH_RAMP_MAX, XrShared.TUNE_MESH_RAMP_DEF },
        { XrShared.TUNE_SCREEN_RAMP_MIN, XrShared.TUNE_SCREEN_RAMP_MAX,
          XrShared.TUNE_SCREEN_RAMP_DEF },
        { XrShared.TUNE_RANGE_LOCK_MIN, XrShared.TUNE_RANGE_LOCK_MAX, XrShared.TUNE_RANGE_LOCK_DEF },
        { XrShared.TUNE_PROJECTION_MIN, XrShared.TUNE_PROJECTION_MAX,
          XrShared.TUNE_PROJECTION_DEF },
        { XrShared.TUNE_PERSP_MIN, XrShared.TUNE_PERSP_MAX, XrShared.TUNE_PERSP_DEF },
        { XrShared.TUNE_FOV_MIN, XrShared.TUNE_FOV_MAX, XrShared.TUNE_FOV_DEF },
        { XrShared.TUNE_PERSP_SIZE_MIN, XrShared.TUNE_PERSP_SIZE_MAX, XrShared.TUNE_PERSP_SIZE_DEF },
        { XrShared.TUNE_DEPTH_RATIO_MIN, XrShared.TUNE_DEPTH_RATIO_MAX,
          XrShared.TUNE_DEPTH_RATIO_DEF },
        { XrShared.TUNE_ANCHOR_MIN, XrShared.TUNE_ANCHOR_MAX, XrShared.TUNE_ANCHOR_DEF },
        { XrShared.TUNE_INPUT_HOLD_MIN, XrShared.TUNE_INPUT_HOLD_MAX, XrShared.TUNE_INPUT_HOLD_DEF },
        { XrShared.TUNE_GRID_FILTER_MIN, XrShared.TUNE_GRID_FILTER_MAX,
          XrShared.TUNE_GRID_FILTER_DEF },
        { XrShared.TUNE_DISTANCE_MIN, XrShared.TUNE_DISTANCE_MAX, XrShared.TUNE_DISTANCE_DEF },
        { XrShared.TUNE_TRUE_SCALE_MIN, XrShared.TUNE_TRUE_SCALE_MAX, XrShared.TUNE_TRUE_SCALE_DEF },
        { XrShared.TUNE_DIST_FOLLOW_MIN, XrShared.TUNE_DIST_FOLLOW_MAX,
          XrShared.TUNE_DIST_FOLLOW_DEF },
        { XrShared.TUNE_UI_PLACE_MIN, XrShared.TUNE_UI_PLACE_MAX, XrShared.TUNE_UI_PLACE_DEF },
        { XrShared.TUNE_POINTER_DIST_MIN, XrShared.TUNE_POINTER_DIST_MAX,
          XrShared.TUNE_POINTER_DIST_DEF },
        { XrShared.TUNE_GAUGE_MIN, XrShared.TUNE_GAUGE_MAX, XrShared.TUNE_GAUGE_DEF },
        { XrShared.TUNE_PULSE_TEST_MIN, XrShared.TUNE_PULSE_TEST_MAX,
          XrShared.TUNE_PULSE_TEST_DEF },
    };

    private Tune() {
    }

    public static int min(int id) {
        return LANES[id][0];
    }

    public static int max(int id) {
        return LANES[id][1];
    }

    public static int def(int id) {
        return LANES[id][2];
    }

    public static int clamp(int id, int units) {
        return Math.max(min(id), Math.min(max(id), units));
    }

    /** Every value at its default. */
    public static int[] defaults() {
        int[] out = new int[XrShared.TUNE_COUNT];
        for (int id = 0; id < out.length; id++) {
            out[id] = def(id);
        }
        return out;
    }

    /** The rows of a page, and the value a row of it is (-1 past them). */
    public static int pageRows(int page) {
        // Round 11's rows are appended to the ids, so the stored slots keep
        // their order, and shown at the end of the Steady and World pages
        return page == 0 ? XrShared.TUNE_PAGE0_ROWS
                : page == 1 ? XrShared.TUNE_PAGE2_FIRST - XrShared.TUNE_PAGE0_ROWS
                : page == 2 ? XrShared.TUNE_PAGE3_FIRST - XrShared.TUNE_PAGE2_FIRST
                : page == 3 ? XrShared.TUNE_PAGE4_FIRST - XrShared.TUNE_PAGE3_FIRST
                        + XrShared.TUNE_STEADY_EXTRA2_ROWS + XrShared.TUNE_STEADY_EXTRA_ROWS
                : page == 4 ? XrShared.TUNE_STEADY_EXTRA_FIRST - XrShared.TUNE_PAGE4_FIRST
                        + XrShared.TUNE_WORLD_EXTRA_ROWS : 0;
    }

    public static int idAt(int page, int row) {
        if (row < 0 || row >= pageRows(page)) {
            return -1;
        }
        if (page == 3) {
            // Round 14's two rows ahead of round 11's two
            int base = XrShared.TUNE_PAGE4_FIRST - XrShared.TUNE_PAGE3_FIRST;
            int base2 = base + XrShared.TUNE_STEADY_EXTRA2_ROWS;
            return row < base ? XrShared.TUNE_PAGE3_FIRST + row
                    : row < base2 ? XrShared.TUNE_STEADY_EXTRA2_FIRST + row - base
                    : XrShared.TUNE_STEADY_EXTRA_FIRST + row - base2;
        }
        if (page == 4) {
            int base = XrShared.TUNE_STEADY_EXTRA_FIRST - XrShared.TUNE_PAGE4_FIRST;
            return row < base ? XrShared.TUNE_PAGE4_FIRST + row
                    : XrShared.TUNE_WORLD_EXTRA_FIRST + row - base;
        }
        return page == 0 ? row : page == 1 ? XrShared.TUNE_PAGE0_ROWS + row
                : XrShared.TUNE_PAGE2_FIRST + row;
    }

    /**
     * The values from what the settings hold: the older settings' parsed
     * values for the ids they cover, the int keys for the rest, each kept
     * in its lane. stored is the preferences' map (getAll), any value type.
     */
    public static int[] fromSettings(Diorama.Settings d, int holeFill, boolean holeMerge,
                                     int edgeDilation, Map<String, ?> stored) {
        int[] t = defaults();
        t[XrShared.TUNE_VIEW] = d.view();
        t[XrShared.TUNE_GRID] = d.grid;
        t[XrShared.TUNE_RELIEF] = Math.round(d.relief * 100.0f);
        t[XrShared.TUNE_CUT] = Math.round(d.cut * 1000.0f);
        t[XrShared.TUNE_CURVE] = Math.round(d.curve * 100.0f);
        t[XrShared.TUNE_BACKDROP] = d.back;
        t[XrShared.TUNE_HOLES] = holeFill;
        t[XrShared.TUNE_MERGE] = holeMerge ? 1 : 0;
        t[XrShared.TUNE_DILATION] = edgeDilation;
        // Round 6's box was a switch; on, it comes in at 60 % until the tab
        // sets an opacity of its own
        if (d.box) {
            t[XrShared.TUNE_BOX] = 60;
        }
        for (int id = 0; id < XrShared.TUNE_COUNT; id++) {
            String key = KEYS[id];
            Object v = key != null && stored != null ? stored.get(key) : null;
            if (v instanceof Integer) {
                t[id] = (Integer)v;
            }
            else if (v instanceof String) {
                Float f = Diorama.number((String)v);
                if (f != null) {
                    t[id] = Math.round(f);
                }
            }
            t[id] = clamp(id, t[id]);
        }
        return t;
    }

    /** What to write for a value: the key and the value, as a key's type wants it. */
    public static final class Stored {
        public final String key;
        public final Object value;

        Stored(String key, Object value) {
            this.key = key;
            this.value = value;
        }
    }

    /**
     * Where a value is stored and as what. The older settings keep their own
     * keys and forms (percent strings, list values, switches), so the 2d
     * settings show what the tab set. The box writes both its opacity and
     * round 6's switch.
     */
    public static Stored[] store(int id, int units) {
        units = clamp(id, units);
        switch (id) {
            case XrShared.TUNE_VIEW:
                return one("list_vr_view_mode", Diorama.modeValue(units));
            case XrShared.TUNE_GRID:
                return one("edit_vr_diorama_grid", Integer.toString(units));
            case XrShared.TUNE_RELIEF:
                return one("edit_vr_diorama_relief", Integer.toString(units));
            case XrShared.TUNE_CUT:
                return one("edit_vr_diorama_cut", Diorama.percent(units / 1000.0f));
            case XrShared.TUNE_CURVE:
                return one("edit_vr_diorama_curve", Integer.toString(units));
            case XrShared.TUNE_BACKDROP:
                return one("list_vr_diorama_back", Diorama.backValue(units));
            case XrShared.TUNE_BOX:
                return new Stored[] { new Stored(KEYS[id], units),
                                      new Stored("checkbox_vr_diorama_box", units > 0) };
            case XrShared.TUNE_HOLES:
                return one("list_vr_hole_fill", HoleFill.value(units));
            case XrShared.TUNE_MERGE:
                return one("checkbox_vr_hole_merge", units != 0);
            case XrShared.TUNE_DILATION:
                return one("list_vr_edge_dilation", Integer.toString(units));
            case XrShared.TUNE_PULSE_TEST:
                // Round 14: a moment's tool, never stored
                return new Stored[0];
            default:
                return one(KEYS[id], units);
        }
    }

    private static Stored[] one(String key, Object value) {
        return new Stored[] { new Stored(key, value) };
    }

    private static final String[] BACKDROPS = { "Off", "Dark", "Blurred" };
    private static final String[] VIEWS = { "Screen", "Diorama", "Real size" };
    // Round 12: the learned range's default is round 12's network (Depth
    // Anything 3 Metric teacher, picture aware), round 11's is kept beside it
    static final String[] RANGE_MODES = { "Normalized", "Max", "Fixed scale", "Learned (R12)",
            "Learned (R11)" };
    static final String[] METRIC_USES = { "Disparity", "Cap at range", "Real size" };
    static final String[] PROJECTIONS = { "Relief", "Perspective" };
    static final String[] ANCHORS = { "Back", "Camera", "Middle" };
    static final String[] UI_PLACES = { "On picture", "Fixed in front", "On hand" };
    static final String[] PULSE_TESTS = { "Off", "Hold all", "Model paused", "Hold range",
                                          "Hold map" };

    /** The value as the strip beside its track says it. */
    public static String format(int id, int units) {
        switch (id) {
            case XrShared.TUNE_VIEW:
                return VIEWS[clamp(id, units)];
            case XrShared.TUNE_GRID:
                return Integer.toString(units);
            case XrShared.TUNE_CUT:
                return units <= 0 ? "Off" : DepthRates.format(units / 10.0f) + "%";
            case XrShared.TUNE_CURVE:
                return units == 0 ? "Even" : (units > 0 ? "+" : "") + units + "%";
            case XrShared.TUNE_BACKDROP:
                return BACKDROPS[clamp(id, units)];
            case XrShared.TUNE_BOX_WIDTH:
                return units + " px";
            case XrShared.TUNE_RES:
                return units <= 0 ? "R6" : units + "%";
            case XrShared.TUNE_TEMPORAL:
            case XrShared.TUNE_RANGE:
                return units <= 0 ? "Off" : units >= 1000
                        ? DepthRates.format(units / 1000.0f) + " s" : units + " ms";
            case XrShared.TUNE_FREEZE:
            case XrShared.TUNE_MERGE:
                return units != 0 ? "On" : "Off";
            case XrShared.TUNE_DILATION:
                return units <= 0 ? "Off" : Integer.toString(units);
            case XrShared.TUNE_HOLES:
                return HoleFill.name(clamp(id, units));
            case XrShared.TUNE_PLANE:
            case XrShared.TUNE_FIXED_GAIN:
            case XrShared.TUNE_RELIEF_CAP:
                return units + "%";
            case XrShared.TUNE_RANGE_MODE:
                return RANGE_MODES[clamp(id, units)];
            case XrShared.TUNE_METRIC_SCALE:
                return METRIC_USES[clamp(id, units)];
            case XrShared.TUNE_FG_SCALE:
                return units == 0 ? "None" : String.format(Locale.ROOT, "%+.1f", units / 10.0f);
            case XrShared.TUNE_RANGE_WINDOW:
                return units <= 1 ? "Off" : units + " maps";
            case XrShared.TUNE_FIXED_TAU:
                return units >= 120 ? DepthRates.format(units / 60.0f) + " min" : units + " s";
            case XrShared.TUNE_CAP_M:
                return units + " m";
            case XrShared.TUNE_KNEE:
                return units <= 0 ? "Hard" : units + "%";
            case XrShared.TUNE_REAL_CM:
                return DepthRates.format(units / 10.0f) + " cm/m";
            case XrShared.TUNE_DEADBAND:
                return units <= 0 ? "Off" : DepthRates.format(units / 10.0f) + "%";
            case XrShared.TUNE_MOTION_PASS:
                return units <= 0 ? "Off" : "> " + units;
            case XrShared.TUNE_STEADY_SPEED:
                return Integer.toString(units);
            case XrShared.TUNE_PROJECTION:
                return PROJECTIONS[clamp(id, units)];
            case XrShared.TUNE_ANCHOR:
                return ANCHORS[clamp(id, units)];
            case XrShared.TUNE_FOV:
                return units + "\u00b0";
            case XrShared.TUNE_PERSP_SIZE:
                return units < 0 ? "Auto" : units == 0 ? "Far" : units >= 100 ? "Near" : units + "%";
            case XrShared.TUNE_DEPTH_RATIO:
                return DepthRates.format(units / 10.0f) + " : 1";
            case XrShared.TUNE_INPUT_HOLD:
                return units <= 0 ? "Off" : units + (units == 1 ? " level" : " levels");
            case XrShared.TUNE_DISTANCE:
                return units < 0 ? "Off" : units == 0 ? "0 m (eyes)"
                        : DepthRates.format(units / 100.0f) + " m";
            case XrShared.TUNE_DIST_FOLLOW:
                return units <= 0 ? "At once" : units >= 1000
                        ? DepthRates.format(units / 1000.0f) + " s" : units + " ms";
            case XrShared.TUNE_UI_PLACE:
                return UI_PLACES[clamp(id, units)];
            case XrShared.TUNE_POINTER_DIST:
                return units + " cm";
            case XrShared.TUNE_PULSE_TEST:
                return PULSE_TESTS[clamp(id, units)];
            default:
                return units <= 0 ? "Off" : units + "%";
        }
    }

    /** The notice a change from the tab's A/B button says. */
    public static String abNotice(int id, int units) {
        return String.format(Locale.ROOT, "A/B: %s %s", LABELS[id], format(id, units));
    }
}
