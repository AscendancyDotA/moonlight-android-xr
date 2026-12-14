package com.limelight.binding.video;

import java.util.Locale;

/**
 * Depth maps a second as the settings and the 3D tab take them: any number
 * from DEPTH_RATE_MIN (a map every four seconds) to DEPTH_RATE_MAX, fractions
 * included. Past the display's rate the model simply makes a map for every
 * new frame, as fast as the pipeline goes; under one a second the maps come
 * seconds apart. Plain values, so the unit tests reach all of it.
 */
public final class DepthRates {

    public static final float MIN = XrShared.DEPTH_RATE_MIN;
    public static final float MAX = XrShared.DEPTH_RATE_MAX;

    /** The 3D tab's − and + steps; a typed rate between them steps to the next. */
    static final float[] LADDER = { 0.25f, 0.5f, 1, 2, 3, 4, 5, 6, 8, 10, 12, 15, 20, 25, 30, 36,
            45, 60, 72, 90, 120, 144, 180, 240 };

    private DepthRates() {
    }

    /** A rate in range; not a number reads as fallback. */
    public static float clamp(float perSecond, float fallback) {
        if (Float.isNaN(perSecond)) {
            return clamp(fallback, XrShared.DEPTH_RATE_DEFAULT);
        }
        return Math.max(MIN, Math.min(MAX, perSecond));
    }

    /**
     * A number field's text as a rate: a point or a comma for the fraction,
     * empty or not a number is fallback, anything else clamped into range.
     */
    public static float parse(String text, float fallback) {
        if (text == null || text.trim().isEmpty()) {
            return fallback;
        }
        try {
            return clamp(Float.parseFloat(text.trim().replace(',', '.')), fallback);
        } catch (NumberFormatException e) {
            return fallback;
        }
    }

    /** A rate as the settings write it and the overlay shows it: 20, 0.25, 2.5. */
    public static String format(float perSecond) {
        if (perSecond == Math.rint(perSecond)) {
            return Integer.toString((int)perSecond);
        }
        String s = String.format(Locale.US, "%.2f", perSecond);
        while (s.endsWith("0")) {
            s = s.substring(0, s.length() - 1);
        }
        return s.endsWith(".") ? s.substring(0, s.length() - 1) : s;
    }

    /** The next step of the ladder above or below a rate, kept in range. */
    public static float step(float perSecond, boolean up) {
        if (up) {
            for (float r : LADDER) {
                if (r > perSecond + 1e-4f) {
                    return r;
                }
            }
            return MAX;
        }
        for (int i = LADDER.length - 1; i >= 0; i--) {
            if (LADDER[i] < perSecond - 1e-4f) {
                return LADDER[i];
            }
        }
        return MIN;
    }

    /**
     * What the model can be asked for at most: one map a new frame, so a
     * rate past the display's (or the stream's, whichever is lower) runs at
     * that. 0 for a rate not known yet leaves the setting as it is.
     */
    public static float reachable(float perSecond, float framesPerSecond) {
        return framesPerSecond > 0.0f ? Math.min(perSecond, framesPerSecond) : perSecond;
    }

    /** The overlay's depth rate line: maps a second as measured, and the governor's target. */
    public static String overlayLine(float mapsPerSecond, float target) {
        return String.format(Locale.US, "Depth %.1f/s (target %s)", mapsPerSecond, format(target));
    }

    /** Below this share of what it may run at, a fixed rate is said to be out of reach. */
    static final float SHORT_SHARE = 0.85f;

    /**
     * The overlay's depth rate line for Auto or a fixed rate. Auto says the
     * target its governors run at; a fixed rate is never moved, so the line
     * says the setting, one map a frame where the display is slower than it,
     * and when the pipeline makes clearly fewer maps than that, so the
     * shortfall is seen without the setting changing. framesPerSecond 0 for
     * not known yet.
     */
    public static String overlayLine(float mapsPerSecond, float target, boolean auto,
                                     float framesPerSecond) {
        if (auto) {
            return String.format(Locale.US, "Depth %.1f/s (auto, target %s)", mapsPerSecond,
                    format(target));
        }
        StringBuilder sb = new StringBuilder(String.format(Locale.US, "Depth %.1f/s (fixed %s",
                mapsPerSecond, format(target)));
        float reach = reachable(target, framesPerSecond);
        if (reach < target) {
            sb.append(String.format(Locale.US, ", one a frame at %d Hz",
                    Math.round(framesPerSecond)));
        }
        if (mapsPerSecond > 0.0f && mapsPerSecond < SHORT_SHARE * reach) {
            sb.append(String.format(Locale.US, ", pipeline reaches %.0f%%",
                    100.0f * mapsPerSecond / reach));
        }
        return sb.append(')').toString();
    }
}
