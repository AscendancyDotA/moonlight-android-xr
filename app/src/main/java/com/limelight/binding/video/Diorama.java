package com.limelight.binding.video;

import java.util.Locale;

/**
 * The diorama's values as the settings and the 3D tab take them: the grid's
 * long side, the relief, the cut and the curve as free numbers in the 2d
 * settings (relief, cut and curve in percent), and a step round a few presets
 * for each on the 3D tab's view row. The native side keeps them in range as
 * well (xr_diorama.c); this is the parsing, the steps and the words. Plain
 * values, so the unit tests reach all of it.
 */
public final class Diorama {

    /** The back fill, DIORAMA_BACK_ order, as stored. */
    static final String[] BACK_VALUES = { "off", "dark", "blur" };

    /** The view row's steps: each goes to the next preset above the value, round to the first. */
    static final int[] GRID_STEPS = { 128, 192, 256, 384, 512 };
    static final float[] RELIEF_STEPS = { 0.1f, 0.2f, 0.3f, 0.5f, 0.8f, 1.2f };
    static final float[] CUT_STEPS = { 0.0f, 0.03f, 0.06f, 0.1f, 0.15f, 0.25f };
    static final float[] CURVE_STEPS = { -0.5f, 0.0f, 0.5f };

    private Diorama() {
    }

    /** The values one session runs with. */
    public static final class Settings {
        public boolean on;
        /** The flat 3D screen at the size and place of the diorama's scene. */
        public boolean real;

        /** VIEW_, as TUNE_VIEW has it. */
        public int view() {
            return on ? XrShared.VIEW_DIORAMA : real ? XrShared.VIEW_REAL : XrShared.VIEW_SCREEN;
        }

        public void setView(int view) {
            on = view == XrShared.VIEW_DIORAMA;
            real = view == XrShared.VIEW_REAL;
        }

        public int grid = XrShared.DIORAMA_GRID_DEFAULT;
        public float relief = XrShared.DIORAMA_RELIEF_DEFAULT;
        public float cut = XrShared.DIORAMA_CUT_DEFAULT;
        public float curve = XrShared.DIORAMA_CURVE_DEFAULT;
        public int back = XrShared.DIORAMA_BACK_BLUR;
        public boolean box;
    }

    public static int clampGrid(int grid) {
        if (grid <= 0) {
            return XrShared.DIORAMA_GRID_DEFAULT;
        }
        return Math.max(XrShared.DIORAMA_GRID_MIN, Math.min(XrShared.DIORAMA_GRID_MAX, grid));
    }

    public static float clampRelief(float relief) {
        if (Float.isNaN(relief)) {
            return XrShared.DIORAMA_RELIEF_DEFAULT;
        }
        return Math.max(XrShared.DIORAMA_RELIEF_MIN, Math.min(XrShared.DIORAMA_RELIEF_MAX, relief));
    }

    public static float clampCut(float cut) {
        if (Float.isNaN(cut)) {
            return XrShared.DIORAMA_CUT_DEFAULT;
        }
        return Math.max(0.0f, Math.min(XrShared.DIORAMA_CUT_MAX, cut));
    }

    public static float clampCurve(float curve) {
        if (Float.isNaN(curve)) {
            return XrShared.DIORAMA_CURVE_DEFAULT;
        }
        return Math.max(XrShared.DIORAMA_CURVE_MIN, Math.min(XrShared.DIORAMA_CURVE_MAX, curve));
    }

    /** A number field's text, a point or a comma for the fraction; empty or not a number is null. */
    static Float number(String text) {
        if (text == null || text.trim().isEmpty()) {
            return null;
        }
        try {
            float f = Float.parseFloat(text.trim().replace(',', '.'));
            return Float.isNaN(f) || Float.isInfinite(f) ? null : f;
        } catch (NumberFormatException e) {
            return null;
        }
    }

    public static int parseGrid(String text) {
        Float f = number(text);
        return f == null ? XrShared.DIORAMA_GRID_DEFAULT : clampGrid(Math.round(f));
    }

    /** Percent of the object's width, 30 for 0.3. */
    public static float parseRelief(String text) {
        Float f = number(text);
        return f == null ? XrShared.DIORAMA_RELIEF_DEFAULT : clampRelief(f / 100.0f);
    }

    /** Percent of the whole depth range a step between neighbours may be; 0 cuts nothing. */
    public static float parseCut(String text) {
        Float f = number(text);
        return f == null ? XrShared.DIORAMA_CUT_DEFAULT : clampCut(f / 100.0f);
    }

    /** -100 spreads the far depths, 100 the near ones, 0 keeps them even. */
    public static float parseCurve(String text) {
        Float f = number(text);
        return f == null ? XrShared.DIORAMA_CURVE_DEFAULT : clampCurve(f / 100.0f);
    }

    public static int parseBack(String value) {
        for (int i = 0; i < BACK_VALUES.length; i++) {
            if (BACK_VALUES[i].equals(value)) {
                return i;
            }
        }
        return XrShared.DIORAMA_BACK_BLUR;
    }

    public static String backValue(int back) {
        return back >= 0 && back < BACK_VALUES.length ? BACK_VALUES[back]
                : BACK_VALUES[XrShared.DIORAMA_BACK_BLUR];
    }

    /** The view mode as stored. */
    public static int parseMode(String value) {
        return "diorama".equals(value) ? XrShared.VIEW_DIORAMA
                : "real".equals(value) ? XrShared.VIEW_REAL : XrShared.VIEW_SCREEN;
    }

    public static String modeValue(int view) {
        return view == XrShared.VIEW_DIORAMA ? "diorama"
                : view == XrShared.VIEW_REAL ? "real" : "screen";
    }

    /** The next step above a value, round to the first past the last. */
    static float nextStep(float[] steps, float value) {
        for (float s : steps) {
            if (s > value + 1e-4f) {
                return s;
            }
        }
        return steps[0];
    }

    static int nextGrid(int grid) {
        for (int s : GRID_STEPS) {
            if (s > grid) {
                return s;
            }
        }
        return GRID_STEPS[0];
    }

    /**
     * A cell of the 3D tab's view row applied to the settings, in place: the
     * two modes, or the next step of the grid, relief, cut or curve. Returns
     * false for a cell that is none of them.
     */
    public static boolean applyCell(Settings s, int cell) {
        switch (cell) {
            case XrShared.DIORAMA_CELL_SCREEN:
                s.setView(XrShared.VIEW_SCREEN);
                return true;
            case XrShared.DIORAMA_CELL_REAL:
                s.setView(XrShared.VIEW_REAL);
                return true;
            case XrShared.DIORAMA_CELL_DIORAMA:
                s.setView(XrShared.VIEW_DIORAMA);
                return true;
            case XrShared.DIORAMA_CELL_GRID:
                s.grid = nextGrid(s.grid);
                return true;
            case XrShared.DIORAMA_CELL_RELIEF:
                s.relief = nextStep(RELIEF_STEPS, s.relief);
                return true;
            case XrShared.DIORAMA_CELL_CUT:
                s.cut = nextStep(CUT_STEPS, s.cut);
                return true;
            case XrShared.DIORAMA_CELL_CURVE:
                s.curve = nextStep(CURVE_STEPS, s.curve);
                return true;
            default:
                return false;
        }
    }

    /** A fraction as the settings' percent field writes it: 30, 2.5, -50. */
    public static String percent(float fraction) {
        return DepthRates.format(Math.round(fraction * 1000.0f) / 10.0f);
    }

    public static String curveName(float curve) {
        if (Math.abs(curve) < 1e-3f) {
            return "even";
        }
        return (curve > 0 ? "near +" : "far ") + percent(curve) + "%";
    }

    /** What a press of the view row says on the notice. */
    public static String notice(Settings s, int cell) {
        switch (cell) {
            case XrShared.DIORAMA_CELL_SCREEN:
                return "3D on the screen";
            case XrShared.DIORAMA_CELL_REAL:
                return "3D on the screen, size and depth of the diorama";
            case XrShared.DIORAMA_CELL_DIORAMA:
                return String.format(Locale.US, "Diorama: grid %d, relief %s%%, cut %s",
                        s.grid, percent(s.relief), cutName(s.cut));
            case XrShared.DIORAMA_CELL_GRID:
                return "Diorama grid " + s.grid;
            case XrShared.DIORAMA_CELL_RELIEF:
                return "Diorama relief " + percent(s.relief) + "% of its width";
            case XrShared.DIORAMA_CELL_CUT:
                return "Diorama cut " + cutName(s.cut);
            case XrShared.DIORAMA_CELL_CURVE:
                return "Diorama depth curve " + curveName(s.curve);
            default:
                return null;
        }
    }

    static String cutName(float cut) {
        return cut <= 0.0f ? "off" : "at " + percent(cut) + "%";
    }

    /** The view row's words, DIORAMA_CELL_ order. */
    public static String[] cellWords(String screen, String diorama, String grid, String relief,
                                     String cut, String curve, String real) {
        return new String[] { screen, diorama, grid, relief, cut, curve, real };
    }
}
