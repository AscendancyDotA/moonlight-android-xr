package com.limelight.binding.video;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertTrue;

import java.util.HashMap;
import java.util.Map;

import org.junit.Test;

public class TuneTest {

    @Test
    public void lanesHoldTheirDefaultsAndPagesCoverEveryValue() {
        int[] d = Tune.defaults();
        assertEquals(XrShared.TUNE_COUNT, d.length);
        for (int id = 0; id < d.length; id++) {
            assertTrue(Tune.min(id) <= d[id] && d[id] <= Tune.max(id));
            assertNotNull(Tune.LABELS[id]);
            assertNotNull(Tune.format(id, d[id]));
        }
        assertEquals(XrShared.TUNE_COUNT, Tune.pageRows(0) + Tune.pageRows(1) + Tune.pageRows(2)
                + Tune.pageRows(3) + Tune.pageRows(4));
        // Round 10: the World page
        assertEquals(XrShared.TUNE_PROJECTION, Tune.idAt(4, 0));
        assertEquals(XrShared.TUNE_ANCHOR, Tune.idAt(4,
                XrShared.TUNE_STEADY_EXTRA_FIRST - XrShared.TUNE_PAGE4_FIRST - 1));
        // Round 11: appended ids, shown at the end of the Steady and World pages
        assertEquals(XrShared.TUNE_DISTANCE, Tune.idAt(4,
                XrShared.TUNE_STEADY_EXTRA_FIRST - XrShared.TUNE_PAGE4_FIRST));
        assertEquals(XrShared.TUNE_POINTER_DIST, Tune.idAt(4, Tune.pageRows(4) - 1));
        assertEquals(XrShared.TUNE_GRID_FILTER, Tune.idAt(3, Tune.pageRows(3) - 1));
        assertEquals(XrShared.TUNE_INPUT_HOLD, Tune.idAt(3, Tune.pageRows(3) - 2));
        // Round 14: the gauge lock and the pulse test ahead of those two
        assertEquals(XrShared.TUNE_GAUGE, Tune.idAt(3, Tune.pageRows(3) - 4));
        assertEquals(XrShared.TUNE_PULSE_TEST, Tune.idAt(3, Tune.pageRows(3) - 3));
        assertEquals("Hold all", Tune.format(XrShared.TUNE_PULSE_TEST, 1));
        assertEquals(0, Tune.store(XrShared.TUNE_PULSE_TEST, 2).length);
        assertEquals(100, Tune.defaults()[XrShared.TUNE_GAUGE]);
        assertEquals("Off", Tune.format(XrShared.TUNE_DISTANCE, -10));
        assertEquals("0 m (eyes)", Tune.format(XrShared.TUNE_DISTANCE, 0));
        assertEquals("1 m", Tune.format(XrShared.TUNE_DISTANCE, 100));
        assertEquals("0.5 m", Tune.format(XrShared.TUNE_DISTANCE, 50));
        assertEquals("Fixed in front", Tune.format(XrShared.TUNE_UI_PLACE, XrShared.UI_PLACE_FIXED));
        assertEquals("60 cm", Tune.format(XrShared.TUNE_POINTER_DIST, 60));
        // Every id on exactly one page
        int[] seen = new int[XrShared.TUNE_COUNT];
        for (int page = 0; page < XrShared.TUNE_PAGES; page++) {
            for (int row = 0; row < Tune.pageRows(page); row++) {
                seen[Tune.idAt(page, row)]++;
            }
        }
        for (int id = 0; id < XrShared.TUNE_COUNT; id++) {
            assertEquals(1, seen[id]);
        }
        assertEquals(-1, Tune.idAt(4, Tune.pageRows(4)));
        assertTrue(Tune.pageRows(4) <= XrShared.TUNE_PAGE_ROWS);
        assertEquals("Perspective", Tune.format(XrShared.TUNE_PROJECTION, 1));
        assertEquals("Camera", Tune.format(XrShared.TUNE_ANCHOR, XrShared.DIORAMA_ANCHOR_CAMERA));
        assertEquals("6 : 1", Tune.format(XrShared.TUNE_DEPTH_RATIO, 60));
        assertEquals("Far", Tune.format(XrShared.TUNE_PERSP_SIZE, 0));
        assertEquals(0, Tune.pageRows(XrShared.TUNE_PAGE_PRESETS));
        assertEquals(XrShared.COG_DIO_PAGES, Tune.PAGES.length);
        assertEquals(XrShared.COG_DIO_PAGES, Tune.PAGE_CELLS.length);
        assertEquals(XrShared.TUNE_STEADY, Tune.idAt(3, 0));
        assertEquals(XrShared.TUNE_RANGE_LOCK, Tune.idAt(3,
                XrShared.TUNE_PAGE4_FIRST - XrShared.TUNE_PAGE3_FIRST - 1));
        assertTrue(Tune.pageRows(3) <= XrShared.TUNE_PAGE_ROWS);
        assertTrue(Tune.pageRows(0) <= XrShared.TUNE_PAGE_ROWS);
        assertTrue(Tune.pageRows(1) <= XrShared.TUNE_PAGE_ROWS);
        assertTrue(Tune.pageRows(2) <= XrShared.TUNE_PAGE_ROWS);
        assertEquals(XrShared.TUNE_TEMPORAL, Tune.idAt(1, 0));
        assertEquals(XrShared.TUNE_MERGE, Tune.idAt(1, Tune.pageRows(1) - 1));
        assertEquals(XrShared.TUNE_RANGE_MODE, Tune.idAt(2, 0));
        assertEquals(-1, Tune.idAt(2, Tune.pageRows(2)));
        // The Range page's words
        assertEquals("Learned (R12)", Tune.format(XrShared.TUNE_RANGE_MODE, XrShared.RANGE_MODE_LEARNED));
        assertEquals("Learned (R11)", Tune.format(XrShared.TUNE_RANGE_MODE, XrShared.RANGE_MODE_LEARNED_R11));
        assertEquals("Real size", Tune.format(XrShared.TUNE_METRIC_SCALE, XrShared.RANGE_SCALE_REAL));
        assertEquals("+1.5", Tune.format(XrShared.TUNE_FG_SCALE, 15));
        assertEquals("5 cm/m", Tune.format(XrShared.TUNE_REAL_CM, 50));
        assertEquals("5 min", Tune.format(XrShared.TUNE_FIXED_TAU, 300));
        for (int id = XrShared.TUNE_PAGE2_FIRST; id < XrShared.TUNE_COUNT; id++) {
            // Round 14: all but the pulse test, which is never stored
            if (id != XrShared.TUNE_PULSE_TEST) {
                assertNotNull(Tune.KEYS[id]);
            }
        }
        assertEquals(-1, Tune.idAt(0, Tune.pageRows(0)));
        // The readout strip carries a value a row after the page switch
        assertEquals(2 + XrShared.TUNE_PAGE_ROWS, XrShared.READOUT_VALUES);
    }

    @Test
    public void olderSettingsComeInAndGoBackUnderTheirOwnKeys() {
        Diorama.Settings s = new Diorama.Settings();
        s.on = true;
        s.grid = 384;
        s.relief = 0.45f;
        s.cut = 0.035f;
        s.curve = -0.5f;
        s.back = XrShared.DIORAMA_BACK_OFF;
        s.box = true;
        Map<String, Object> stored = new HashMap<>();
        stored.put("vr_tune_plane", 80);
        stored.put("vr_tune_median", 999);
        int[] t = Tune.fromSettings(s, XrShared.HOLE_FILL_INPAINT, false, 3, stored);
        assertEquals(1, t[XrShared.TUNE_VIEW]);
        assertEquals(384, t[XrShared.TUNE_GRID]);
        assertEquals(45, t[XrShared.TUNE_RELIEF]);
        assertEquals(35, t[XrShared.TUNE_CUT]);
        assertEquals(-50, t[XrShared.TUNE_CURVE]);
        assertEquals(XrShared.DIORAMA_BACK_OFF, t[XrShared.TUNE_BACKDROP]);
        assertEquals(60, t[XrShared.TUNE_BOX]);
        assertEquals(XrShared.HOLE_FILL_INPAINT, t[XrShared.TUNE_HOLES]);
        assertEquals(0, t[XrShared.TUNE_MERGE]);
        assertEquals(3, t[XrShared.TUNE_DILATION]);
        assertEquals(80, t[XrShared.TUNE_PLANE]);
        // Kept in its lane
        assertEquals(XrShared.TUNE_MEDIAN_MAX, t[XrShared.TUNE_MEDIAN]);

        // Written back the way the 2d settings parse them
        assertEquals("edit_vr_diorama_relief", Tune.store(XrShared.TUNE_RELIEF, 45)[0].key);
        assertEquals(0.45f, Diorama.parseRelief((String)Tune.store(XrShared.TUNE_RELIEF, 45)[0].value),
                1e-6f);
        assertEquals(0.035f, Diorama.parseCut((String)Tune.store(XrShared.TUNE_CUT, 35)[0].value),
                1e-6f);
        assertEquals(-0.5f, Diorama.parseCurve((String)Tune.store(XrShared.TUNE_CURVE, -50)[0].value),
                1e-6f);
        assertEquals(XrShared.DIORAMA_BACK_BLUR,
                Diorama.parseBack((String)Tune.store(XrShared.TUNE_BACKDROP, 2)[0].value));
        Tune.Stored[] box = Tune.store(XrShared.TUNE_BOX, 40);
        assertEquals(2, box.length);
        assertEquals(40, box[0].value);
        assertEquals(Boolean.TRUE, box[1].value);
        assertEquals("vr_tune_still", Tune.store(XrShared.TUNE_STILL, 30)[0].key);
        assertEquals(30, Tune.store(XrShared.TUNE_STILL, 30)[0].value);
    }

    @Test
    public void readoutsSayTheValue() {
        assertEquals("Diorama", Tune.format(XrShared.TUNE_VIEW, 1));
        assertEquals("Off", Tune.format(XrShared.TUNE_MEDIAN, 0));
        assertEquals("40%", Tune.format(XrShared.TUNE_MEDIAN, 40));
        assertEquals("120 ms", Tune.format(XrShared.TUNE_TEMPORAL, 120));
        assertEquals("1.5 s", Tune.format(XrShared.TUNE_RANGE, 1500));
        assertEquals("R6", Tune.format(XrShared.TUNE_RES, 0));
        assertEquals("6%", Tune.format(XrShared.TUNE_CUT, 60));
        assertEquals("Blurred", Tune.format(XrShared.TUNE_BACKDROP, 2));
        assertEquals("A/B: Median Off", Tune.abNotice(XrShared.TUNE_MEDIAN, 0));
    }
}
