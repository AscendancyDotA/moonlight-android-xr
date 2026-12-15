package com.limelight.binding.video;

import java.util.Locale;

/**
 * Round 9: the eye buffers' size (EYE_RES_ in xr_shared.h), as the 2d
 * setting stores it: "recommended" (what the runtime asks for), "panel" (the
 * headset's own panel 1:1, the default on a Quest 3, whose lenses map close
 * to 1:1 onto it), a percent of the panel ("120%"), "max" (the runtime's
 * largest), or a width per eye in pixels ("2400"). And the panels' sizes by
 * model, read off Build.MODEL rather than hard wired to one headset. Pure,
 * so the unit tests reach it.
 */
public final class EyeRes {

    /** The list's choice, and the typed value that wins over it when set. */
    public static final String PREF = "list_vr_eye_res";
    public static final String PREF_CUSTOM = "edit_vr_eye_res";

    public static boolean isQuest3(String model) {
        return model != null && model.toLowerCase(Locale.ROOT).contains("quest 3");
    }

    /** What the setting asks for. */
    public static final class Choice {
        public final int mode;
        public final int value;

        Choice(int mode, int value) {
            this.mode = mode;
            this.value = value;
        }

        @Override
        public String toString() {
            switch (mode) {
                case XrShared.EYE_RES_PANEL: return "panel 1:1";
                case XrShared.EYE_RES_PERCENT: return value + "% of the panel";
                case XrShared.EYE_RES_MAX: return "the runtime's maximum";
                case XrShared.EYE_RES_WIDTH: return value + " px wide per eye";
                default: return "the runtime's recommendation";
            }
        }
    }

    private EyeRes() {
    }

    /** Per eye width and height of a model's panel, 0 0 when not known. */
    public static int[] panelFor(String model) {
        String m = model == null ? "" : model.toLowerCase(Locale.ROOT);
        if (m.contains("quest 3s")) {
            return new int[] { 1832, 1920 };
        }
        if (m.contains("quest 3")) {
            return new int[] { 2064, 2208 };
        }
        if (m.contains("quest pro")) {
            return new int[] { 1800, 1920 };
        }
        if (m.contains("quest 2")) {
            return new int[] { 1832, 1920 };
        }
        return new int[] { 0, 0 };
    }

    /** What a session starts on with nothing stored: the panel on a Quest 3. */
    public static Choice defaultFor(String model) {
        String m = model == null ? "" : model.toLowerCase(Locale.ROOT);
        return m.contains("quest 3") && !m.contains("quest 3s")
                ? new Choice(XrShared.EYE_RES_PANEL, 100)
                : new Choice(XrShared.EYE_RES_RECOMMENDED, 0);
    }

    /** The setting as stored, anything it cannot read being the default. */
    public static Choice parse(String stored, String model) {
        if (stored == null) {
            return defaultFor(model);
        }
        String s = stored.trim().toLowerCase(Locale.ROOT);
        if (s.isEmpty() || s.equals("default")) {
            return defaultFor(model);
        }
        if (s.startsWith("rec")) {
            return new Choice(XrShared.EYE_RES_RECOMMENDED, 0);
        }
        if (s.startsWith("panel") || s.equals("1:1")) {
            return new Choice(XrShared.EYE_RES_PANEL, 100);
        }
        if (s.startsWith("max")) {
            return new Choice(XrShared.EYE_RES_MAX, 0);
        }
        try {
            if (s.endsWith("%") || s.endsWith("x")) {
                float f = Float.parseFloat(s.substring(0, s.length() - 1).trim());
                int percent = s.endsWith("x") ? Math.round(f * 100.0f) : Math.round(f);
                return percent > 0 ? new Choice(XrShared.EYE_RES_PERCENT, percent)
                        : defaultFor(model);
            }
            int width = Integer.parseInt(s);
            // Never clamped here: the native side holds it to what the
            // runtime allows and the stats say what it got
            return width > 0 ? new Choice(XrShared.EYE_RES_WIDTH, width) : defaultFor(model);
        }
        catch (NumberFormatException e) {
            return defaultFor(model);
        }
    }
}
