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
        assertEquals("Preset: Kino", TunePresets.notice(XrShared.COG_PRESET_ROW_BUILTIN, 0, true));
    }
}
