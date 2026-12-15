package com.limelight.binding.video;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotEquals;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

public class TunePresetsTest {

    @Test
    public void builtinsStartFromTheDefaultsAndStayInTheirLanes() {
        int[] current = Tune.defaults();
        current[XrShared.TUNE_VIEW] = 1;
        current[XrShared.TUNE_MEDIAN] = 77;
        assertEquals(XrShared.TUNE_BUILTINS, TunePresets.NAMES.length);
        for (int b = 0; b < XrShared.TUNE_BUILTINS; b++) {
            int[] t = TunePresets.builtin(b, current);
            assertEquals(XrShared.TUNE_COUNT, t.length);
            // Every value in its lane, and a value the set does not name back
            // at its default rather than carried over
            for (int id = 0; id < t.length; id++) {
                assertEquals(Tune.clamp(id, t[id]), t[id]);
            }
            assertEquals(Tune.def(XrShared.TUNE_MEDIAN), t[XrShared.TUNE_MEDIAN]);
        }
        assertEquals(0, TunePresets.builtin(XrShared.TUNE_BUILTIN_CINEMA, current)[XrShared.TUNE_VIEW]);
        assertEquals(1, TunePresets.builtin(XrShared.TUNE_BUILTIN_DIO_SMALL, current)[XrShared.TUNE_VIEW]);
        int[] large = TunePresets.builtin(XrShared.TUNE_BUILTIN_DIO_LARGE, current);
        int[] small = TunePresets.builtin(XrShared.TUNE_BUILTIN_DIO_SMALL, current);
        assertTrue(large[XrShared.TUNE_RELIEF] > small[XrShared.TUNE_RELIEF]);
        assertTrue(large[XrShared.TUNE_GRID] > small[XrShared.TUNE_GRID]);
        // Spar keeps the view in force and costs less
        int[] saver = TunePresets.builtin(XrShared.TUNE_BUILTIN_SAVER, current);
        assertEquals(1, saver[XrShared.TUNE_VIEW]);
        assertTrue(saver[XrShared.TUNE_GRID] < Tune.def(XrShared.TUNE_GRID));
        assertTrue(saver[XrShared.TUNE_RES] < Tune.def(XrShared.TUNE_RES));
        assertEquals(0, saver[XrShared.TUNE_MESH_RAMP]);
        // The steady filter is on in every set that shows depth
        assertNotEquals(0, small[XrShared.TUNE_STEADY]);
    }

    @Test
    public void slotsRoundTripAndOlderSlotsKeepTheDefaults() {
        int[] t = TunePresets.builtin(XrShared.TUNE_BUILTIN_DIO_LARGE, null);
        assertArrayEquals(t, TunePresets.parse(TunePresets.format(t)));
        // A slot saved before round 9 had fewer values
        String old = TunePresets.format(java.util.Arrays.copyOf(t, XrShared.TUNE_STEADY));
        int[] back = TunePresets.parse(old);
        assertEquals(t[XrShared.TUNE_GRID], back[XrShared.TUNE_GRID]);
        assertEquals(Tune.def(XrShared.TUNE_STEADY), back[XrShared.TUNE_STEADY]);
        // Out of lane values come back clamped, nonsense as nothing
        assertEquals(Tune.max(XrShared.TUNE_GRID), TunePresets.parse("0,99999")[XrShared.TUNE_GRID]);
        assertNull(TunePresets.parse("a,b"));
        assertNull(TunePresets.parse(""));
        assertNull(TunePresets.parse(null));
        assertEquals("vr_tune_slot_2", TunePresets.slotKey(2));
        assertEquals("Slot 3 is empty", TunePresets.notice(XrShared.COG_PRESET_ROW_LOAD, 2, false));
        assertEquals("Preset: Bestes (R11)", TunePresets.notice(XrShared.COG_PRESET_ROW_BUILTIN, 0, true));
        assertEquals("Preset: Kino", TunePresets.notice(XrShared.COG_PRESET_ROW_BUILTIN, 1, true));
    }

    @Test
    public void bestIsRoundElevensMeasuredDefaultsAsADiorama() {
        int[] best = TunePresets.builtin(XrShared.TUNE_BUILTIN_BEST, null);
        int[] expected = Tune.defaults();
        expected[XrShared.TUNE_VIEW] = 1;
        assertArrayEquals(expected, best);
        assertEquals(0, XrShared.TUNE_BUILTIN_BEST);
        assertEquals("Bestes", TunePresets.NAMES[0]);
        // The values round 11 measured (tools/round11/ressweep.c, TEST.md
        // Runde 11), pinned so a change of a default shows here
        assertEquals(90, best[XrShared.TUNE_STEADY]);
        assertEquals(20, best[XrShared.TUNE_STEADY_SPEED]);
        assertEquals(100, best[XrShared.TUNE_GRID_FILTER]);
        assertEquals(0, best[XrShared.TUNE_INPUT_HOLD]);
        assertEquals(XrShared.RANGE_MODE_LEARNED, best[XrShared.TUNE_RANGE_MODE]);
        assertEquals(100, best[XrShared.TUNE_DISTANCE]);
        assertEquals(600, best[XrShared.TUNE_DIST_FOLLOW]);
        assertEquals(XrShared.UI_PLACE_PICTURE, best[XrShared.TUNE_UI_PLACE]);
        assertEquals(XrShared.DIORAMA_PROJ_PERSPECTIVE, best[XrShared.TUNE_PROJECTION]);
        assertEquals(100, best[XrShared.TUNE_PERSP]);
        assertEquals(XrShared.TUNE_PERSP_SIZE_MIN, best[XrShared.TUNE_PERSP_SIZE]);
        assertEquals(XrShared.DIORAMA_ANCHOR_BACK, best[XrShared.TUNE_ANCHOR]);
        assertEquals(256, best[XrShared.TUNE_GRID]);
        assertEquals(0, best[XrShared.TUNE_HOLES]);
    }

    @Test
    public void noSetUndoesRoundElevensFilters() {
        // Steady 90/20, the grid prefilter, the input hold off, the learned
        // range, Abstand and its follow and the controls stay at round 11's
        // values in every set, Spar included
        int[] lanes = { XrShared.TUNE_STEADY, XrShared.TUNE_STEADY_SPEED, XrShared.TUNE_GRID_FILTER,
                        XrShared.TUNE_INPUT_HOLD, XrShared.TUNE_RANGE_MODE, XrShared.TUNE_DISTANCE,
                        XrShared.TUNE_DIST_FOLLOW, XrShared.TUNE_TRUE_SCALE, XrShared.TUNE_UI_PLACE,
                        XrShared.TUNE_POINTER_DIST, XrShared.TUNE_MOTION_PASS, XrShared.TUNE_DEADBAND,
                        XrShared.TUNE_ANCHOR, XrShared.TUNE_FOV, XrShared.TUNE_PROJECTION,
                        XrShared.TUNE_PERSP, XrShared.TUNE_HOLES };
        for (int b = 0; b < XrShared.TUNE_BUILTINS; b++) {
            int[] t = TunePresets.builtin(b, null);
            for (int id : lanes) {
                assertEquals(TunePresets.NAMES[b] + " lane " + id, Tune.def(id), t[id]);
            }
        }
    }

    @Test
    public void eachSetKeepsItsPurpose() {
        int[] cinema = TunePresets.builtin(XrShared.TUNE_BUILTIN_CINEMA, null);
        assertEquals(0, cinema[XrShared.TUNE_VIEW]);
        assertEquals(1, cinema[XrShared.TUNE_MERGE]);
        int[] small = TunePresets.builtin(XrShared.TUNE_BUILTIN_DIO_SMALL, null);
        assertEquals(1, small[XrShared.TUNE_VIEW]);
        assertEquals(192, small[XrShared.TUNE_GRID]);
        assertEquals(20, small[XrShared.TUNE_RELIEF]);
        assertEquals(0, small[XrShared.TUNE_PERSP_SIZE]);
        int[] large = TunePresets.builtin(XrShared.TUNE_BUILTIN_DIO_LARGE, null);
        assertEquals(384, large[XrShared.TUNE_GRID]);
        assertEquals(150, large[XrShared.TUNE_RES]);
        assertEquals(100, large[XrShared.TUNE_PLANE]);
        assertEquals(75, large[XrShared.TUNE_MESH_RAMP]);
        int[] saver = TunePresets.builtin(XrShared.TUNE_BUILTIN_SAVER, null);
        assertEquals(128, saver[XrShared.TUNE_GRID]);
        assertEquals(70, saver[XrShared.TUNE_RES]);
        assertEquals(0, saver[XrShared.TUNE_SHARPEN]);
        assertEquals(0, saver[XrShared.TUNE_SCREEN_RAMP]);
    }

    @Test
    public void activeNamesTheSetInForceOrCustom() {
        for (int b = 0; b < XrShared.TUNE_BUILTINS; b++) {
            for (int view = 0; view <= 1; view++) {
                int[] current = Tune.defaults();
                current[XrShared.TUNE_VIEW] = view;
                int[] t = TunePresets.builtin(b, current);
                // Every set is told apart from every other, in either view
                assertEquals(TunePresets.NAMES[b] + " view " + view, b, TunePresets.active(t));
            }
        }
        int[] screen = Tune.defaults();
        screen[XrShared.TUNE_VIEW] = 0;
        assertEquals(TunePresets.ACTIVE_DEFAULTS, TunePresets.active(screen));
        int[] moved = TunePresets.builtin(XrShared.TUNE_BUILTIN_BEST, null);
        moved[XrShared.TUNE_STEADY] = 80;
        assertEquals(TunePresets.ACTIVE_CUSTOM, TunePresets.active(moved));
        assertEquals(TunePresets.ACTIVE_CUSTOM, TunePresets.active(null));
        assertEquals("Active: Bestes (R11)", TunePresets.activeLine(XrShared.TUNE_BUILTIN_BEST));
        assertTrue(TunePresets.activeLine(TunePresets.ACTIVE_CUSTOM).startsWith("Active: custom"));
        assertEquals(XrShared.TUNE_BUILTINS, TunePresets.TITLES.length);
    }
}
