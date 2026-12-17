package com.limelight.binding.video;

import java.util.Locale;

/**
 * Round 9: named sets of the Diorama tab's values across its pages, and the
 * user's own slots. A built in set starts from every default and moves only
 * what makes it what it is; Spar keeps the view in force. A slot is every
 * value as it stood when it was saved, stored as one comma list. Plain
 * values, so the unit tests reach all of it.
 *
 * Round 11: the defaults are what round 11 measured best (Steady 90 at a
 * follow speed of 20, the grid prefilter at 100 %, the learned range
 * retrained on 288/384/512 maps, Abstand 1 m, the controls on the picture),
 * so Bestes is exactly those defaults with the Diorama on, as a perspective
 * world (Projection Perspective 100 %, Size plane Auto, Anchor Back, 60
 * degrees), and the other sets no longer name a value that round 11 moved
 * (Kino and Dio klein set Steady 80, round 9's value for 288 maps). Each set
 * says its purpose in one line in xr_help_preset_builtin.
 */
public final class TunePresets {

    /** The built in sets' names on the Presets page's cells, TUNE_BUILTIN_ order. */
    static final String[] NAMES = { "Bestes", "Kino", "Dio klein", "Dio gro\u00df", "Spar" };

    /** The same sets' names in notices and the page's Active line. */
    static final String[] TITLES = { "Bestes (R11)", "Kino", "Dio klein", "Dio gro\u00df", "Spar" };

    /**
     * What active() says for values that are every default but in the other
     * view (Screen): Bestes but for the view.
     */
    static final int ACTIVE_DEFAULTS = XrShared.TUNE_BUILTINS;
    /** What active() says for values no built in set matches. */
    static final int ACTIVE_CUSTOM = XrShared.TUNE_BUILTINS + 1;

    /** The stored slots' keys. */
    static String slotKey(int slot) {
        return "vr_tune_slot_" + slot;
    }

    private TunePresets() {
    }

    /**
     * A built in set, from the values in force (only Spar keeps one of
     * them, the view).
     */
    public static int[] builtin(int which, int[] current) {
        int[] t = Tune.defaults();
        switch (which) {
            case XrShared.TUNE_BUILTIN_BEST:
                // Round 11's measured best: every default, as a diorama
                t[XrShared.TUNE_VIEW] = 1;
                break;
            case XrShared.TUNE_BUILTIN_CINEMA:
                // The flat 3D screen with the screen's gaps filled softly;
                // steadied and ranged as the defaults are (round 11)
                t[XrShared.TUNE_VIEW] = 0;
                t[XrShared.TUNE_MERGE] = 1;
                break;
            case XrShared.TUNE_BUILTIN_DIO_SMALL:
                // A tabletop diorama: a modest grid and relief, a small
                // world in a box, the far plane the picture's size so
                // nothing reaches past the frame
                t[XrShared.TUNE_VIEW] = 1;
                t[XrShared.TUNE_GRID] = 192;
                t[XrShared.TUNE_RELIEF] = 20;
                t[XrShared.TUNE_PERSP_SIZE] = 0;
                break;
            case XrShared.TUNE_BUILTIN_DIO_LARGE:
                // A room sized window into the scene: finer grid, deeper
                // relief, sharper, the mesh eased longer and the cut and
                // range held harder; the nearest point on the screen at the
                // picture's size, the rest of the world behind it
                t[XrShared.TUNE_VIEW] = 1;
                t[XrShared.TUNE_GRID] = 384;
                t[XrShared.TUNE_RELIEF] = 40;
                t[XrShared.TUNE_CUT] = 50;
                t[XrShared.TUNE_RES] = 150;
                t[XrShared.TUNE_MESH_RAMP] = 75;
                t[XrShared.TUNE_CUT_HOLD] = 40;
                t[XrShared.TUNE_RANGE_LOCK] = 60;
                t[XrShared.TUNE_PERSP_SIZE] = XrShared.TUNE_PERSP_SIZE_MIN;
                t[XrShared.TUNE_PLANE] = 100;
                break;
            case XrShared.TUNE_BUILTIN_SAVER:
                // Less GPU and CPU per map: coarse grid, lower resolution,
                // the costly filters off, no ramp redraws. The round 11
                // filters stay: the prefilter's nine taps a vertex on a
                // coarse grid cost next to nothing
                t[XrShared.TUNE_VIEW] = current != null ? current[XrShared.TUNE_VIEW] : 0;
                t[XrShared.TUNE_GRID] = 128;
                t[XrShared.TUNE_RES] = 70;
                t[XrShared.TUNE_SHARPEN] = 0;
                t[XrShared.TUNE_BACKDROP] = 1;
                t[XrShared.TUNE_DILATION] = 1;
                t[XrShared.TUNE_MESH_RAMP] = 0;
                t[XrShared.TUNE_SCREEN_RAMP] = 0;
                break;
            default:
                return current != null ? current.clone() : t;
        }
        for (int id = 0; id < t.length; id++) {
            t[id] = Tune.clamp(id, t[id]);
        }
        return t;
    }

    /**
     * Which built in set the values in force are, for the Presets page's
     * Active line: its TUNE_BUILTIN_ index, ACTIVE_DEFAULTS for every
     * default in the Screen view, else ACTIVE_CUSTOM.
     */
    public static int active(int[] current) {
        if (current == null || current.length != XrShared.TUNE_COUNT) {
            return ACTIVE_CUSTOM;
        }
        for (int b = 0; b < XrShared.TUNE_BUILTINS; b++) {
            if (java.util.Arrays.equals(builtin(b, current), current)) {
                return b;
            }
        }
        int[] t = Tune.defaults();
        t[XrShared.TUNE_VIEW] = current[XrShared.TUNE_VIEW];
        return java.util.Arrays.equals(t, current) ? ACTIVE_DEFAULTS : ACTIVE_CUSTOM;
    }

    /** The Presets page's Active line for what active() said. */
    static String activeLine(int active) {
        if (active >= 0 && active < XrShared.TUNE_BUILTINS) {
            return "Active: " + TITLES[active];
        }
        return active == ACTIVE_DEFAULTS ? "Active: the defaults, Screen view (Bestes but the view)"
                : "Active: custom (no built in set matches)";
    }

    /** A slot as stored. */
    public static String format(int[] values) {
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < values.length; i++) {
            if (i > 0) {
                sb.append(',');
            }
            sb.append(values[i]);
        }
        return sb.toString();
    }

    /**
     * A slot back, every value in its lane; an older slot with fewer values
     * keeps the defaults for the rest. null for nothing stored or nonsense.
     */
    public static int[] parse(String stored) {
        if (stored == null || stored.trim().isEmpty()) {
            return null;
        }
        String[] parts = stored.split(",");
        int[] t = Tune.defaults();
        try {
            for (int i = 0; i < parts.length && i < t.length; i++) {
                t[i] = Tune.clamp(i, Integer.parseInt(parts[i].trim()));
            }
        }
        catch (NumberFormatException e) {
            return null;
        }
        // Round 14: a slot never brings a pulse test back
        t[XrShared.TUNE_PULSE_TEST] = XrShared.PULSE_TEST_OFF;
        return t;
    }

    /** The notice a press on the Presets page says. */
    static String notice(int row, int cell, boolean found) {
        if (row == XrShared.COG_PRESET_ROW_BUILTIN) {
            return "Preset: " + TITLES[cell];
        }
        if (row == XrShared.COG_PRESET_ROW_SAVE) {
            return String.format(Locale.ROOT, "Saved to slot %d", cell + 1);
        }
        return found ? String.format(Locale.ROOT, "Slot %d loaded", cell + 1)
                : String.format(Locale.ROOT, "Slot %d is empty", cell + 1);
    }
}
