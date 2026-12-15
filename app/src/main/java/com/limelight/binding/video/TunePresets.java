package com.limelight.binding.video;

import java.util.Locale;

/**
 * Round 9: named sets of the Diorama tab's values across its pages, and the
 * user's own slots. A built in set starts from every default and moves only
 * what makes it what it is; Spar keeps the view in force. A slot is every
 * value as it stood when it was saved, stored as one comma list. Plain
 * values, so the unit tests reach all of it.
 */
public final class TunePresets {

    /** The built in sets' names on the Presets page, TUNE_BUILTIN_ order. */
    static final String[] NAMES = { "Kino", "Dio klein", "Dio gro\u00df", "Spar" };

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
            case XrShared.TUNE_BUILTIN_CINEMA:
                // The flat 3D screen, steadied, the screen's gaps filled
                // softly; the range as learned
                t[XrShared.TUNE_VIEW] = 0;
                t[XrShared.TUNE_STEADY] = 80;
                t[XrShared.TUNE_SCREEN_RAMP] = 0;
                t[XrShared.TUNE_MERGE] = 1;
                break;
            case XrShared.TUNE_BUILTIN_DIO_SMALL:
                // A tabletop diorama: a modest grid and relief, steady
                t[XrShared.TUNE_VIEW] = 1;
                t[XrShared.TUNE_GRID] = 192;
                t[XrShared.TUNE_RELIEF] = 20;
                t[XrShared.TUNE_CUT] = 60;
                t[XrShared.TUNE_RES] = 100;
                t[XrShared.TUNE_STEADY] = 80;
                t[XrShared.TUNE_MESH_RAMP] = 50;
                t[XrShared.TUNE_CUT_HOLD] = 30;
                t[XrShared.TUNE_RANGE_LOCK] = 50;
                // Round 10: a small world in a box, the far plane the
                // picture's size so nothing reaches past the frame
                t[XrShared.TUNE_PROJECTION] = XrShared.DIORAMA_PROJ_PERSPECTIVE;
                t[XrShared.TUNE_PERSP] = 100;
                t[XrShared.TUNE_PERSP_SIZE] = 0;
                t[XrShared.TUNE_ANCHOR] = XrShared.DIORAMA_ANCHOR_BACK;
                break;
            case XrShared.TUNE_BUILTIN_DIO_LARGE:
                // A room sized diorama: finer grid, deeper relief, sharper,
                // calmer
                t[XrShared.TUNE_VIEW] = 1;
                t[XrShared.TUNE_GRID] = 384;
                t[XrShared.TUNE_RELIEF] = 40;
                t[XrShared.TUNE_CUT] = 50;
                t[XrShared.TUNE_RES] = 150;
                t[XrShared.TUNE_STEADY] = 90;
                t[XrShared.TUNE_MESH_RAMP] = 75;
                t[XrShared.TUNE_CUT_HOLD] = 40;
                t[XrShared.TUNE_RANGE_LOCK] = 60;
                // Round 10: a window into the scene: the nearest point on
                // the screen at the picture's size (Size plane Auto follows
                // the plane), the rest of the world behind it
                t[XrShared.TUNE_PROJECTION] = XrShared.DIORAMA_PROJ_PERSPECTIVE;
                t[XrShared.TUNE_PERSP] = 100;
                t[XrShared.TUNE_PERSP_SIZE] = XrShared.TUNE_PERSP_SIZE_MIN;
                t[XrShared.TUNE_PLANE] = 100;
                break;
            case XrShared.TUNE_BUILTIN_SAVER:
                // Less GPU and CPU per map: coarse grid, lower resolution,
                // the costly filters off, no ramp redraws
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
        return t;
    }

    /** The notice a press on the Presets page says. */
    static String notice(int row, int cell, boolean found) {
        if (row == XrShared.COG_PRESET_ROW_BUILTIN) {
            return "Preset: " + NAMES[cell];
        }
        if (row == XrShared.COG_PRESET_ROW_SAVE) {
            return String.format(Locale.ROOT, "Saved to slot %d", cell + 1);
        }
        return found ? String.format(Locale.ROOT, "Slot %d loaded", cell + 1)
                : String.format(Locale.ROOT, "Slot %d is empty", cell + 1);
    }
}
