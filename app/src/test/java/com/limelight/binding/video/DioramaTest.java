package com.limelight.binding.video;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

public class DioramaTest {

    @Test
    public void numbersAreFreeAndKeptInRange() {
        assertEquals(256, Diorama.parseGrid(""));
        assertEquals(300, Diorama.parseGrid("300"));
        assertEquals(XrShared.DIORAMA_GRID_MIN, Diorama.parseGrid("3"));
        assertEquals(XrShared.DIORAMA_GRID_MAX, Diorama.parseGrid("99999"));
        assertEquals(256, Diorama.parseGrid("lots"));
        assertEquals(0.3f, Diorama.parseRelief(null), 1e-6f);
        assertEquals(0.45f, Diorama.parseRelief("45"), 1e-6f);
        assertEquals(0.025f, Diorama.parseRelief("2,5"), 1e-6f);
        assertEquals(XrShared.DIORAMA_RELIEF_MAX, Diorama.parseRelief("900"), 1e-6f);
        assertEquals(0.0f, Diorama.parseRelief("-5"), 1e-6f);
        assertEquals(0.06f, Diorama.parseCut(""), 1e-6f);
        assertEquals(0.0f, Diorama.parseCut("0"), 1e-6f);
        assertEquals(0.12f, Diorama.parseCut("12"), 1e-6f);
        assertEquals(1.0f, Diorama.parseCut("250"), 1e-6f);
        assertEquals(-0.5f, Diorama.parseCurve("-50"), 1e-6f);
        assertEquals(1.0f, Diorama.parseCurve("300"), 1e-6f);
        assertEquals(0.0f, Diorama.parseCurve("x"), 1e-6f);
    }

    @Test
    public void storedValuesRoundTrip() {
        for (int b = 0; b < XrShared.DIORAMA_BACK_COUNT; b++) {
            assertEquals(b, Diorama.parseBack(Diorama.backValue(b)));
        }
        // Round 7: the backdrop starts blurred, not as a sharp dark copy
        assertEquals(XrShared.DIORAMA_BACK_BLUR, Diorama.parseBack(null));
        Diorama.Settings s = new Diorama.Settings();
        for (int v = XrShared.TUNE_VIEW_MIN; v <= XrShared.TUNE_VIEW_MAX; v++) {
            assertEquals(v, Diorama.parseMode(Diorama.modeValue(v)));
            s.setView(v);
            assertEquals(v, s.view());
        }
        assertEquals(XrShared.VIEW_SCREEN, Diorama.parseMode(null));
    }

    @Test
    public void theViewRowStepsRoundItsPresets() {
        Diorama.Settings s = new Diorama.Settings();
        assertFalse(s.on);
        assertTrue(Diorama.applyCell(s, XrShared.DIORAMA_CELL_DIORAMA));
        assertTrue(s.on);
        Diorama.applyCell(s, XrShared.DIORAMA_CELL_GRID);
        assertEquals(384, s.grid);
        Diorama.applyCell(s, XrShared.DIORAMA_CELL_GRID);
        Diorama.applyCell(s, XrShared.DIORAMA_CELL_GRID);
        assertEquals(128, s.grid);
        // A typed value between presets goes to the next one up
        s.grid = 300;
        Diorama.applyCell(s, XrShared.DIORAMA_CELL_GRID);
        assertEquals(384, s.grid);
        s.relief = 0.35f;
        Diorama.applyCell(s, XrShared.DIORAMA_CELL_RELIEF);
        assertEquals(0.5f, s.relief, 1e-6f);
        s.relief = 1.2f;
        Diorama.applyCell(s, XrShared.DIORAMA_CELL_RELIEF);
        assertEquals(0.1f, s.relief, 1e-6f);
        s.cut = 0.25f;
        Diorama.applyCell(s, XrShared.DIORAMA_CELL_CUT);
        assertEquals(0.0f, s.cut, 1e-6f);
        Diorama.applyCell(s, XrShared.DIORAMA_CELL_CUT);
        assertEquals(0.03f, s.cut, 1e-6f);
        Diorama.applyCell(s, XrShared.DIORAMA_CELL_CURVE);
        assertEquals(0.5f, s.curve, 1e-6f);
        Diorama.applyCell(s, XrShared.DIORAMA_CELL_CURVE);
        assertEquals(-0.5f, s.curve, 1e-6f);
        assertTrue(Diorama.applyCell(s, XrShared.DIORAMA_CELL_SCREEN));
        assertFalse(s.on);
        assertFalse(Diorama.applyCell(s, XrShared.DIORAMA_CELLS));
    }

    @Test
    public void theNoticesSayTheValues() {
        Diorama.Settings s = new Diorama.Settings();
        assertEquals("Diorama: grid 256, relief 30%, cut at 6%",
                Diorama.notice(s, XrShared.DIORAMA_CELL_DIORAMA));
        s.cut = 0;
        assertEquals("Diorama cut off", Diorama.notice(s, XrShared.DIORAMA_CELL_CUT));
        assertEquals("Diorama depth curve even", Diorama.notice(s, XrShared.DIORAMA_CELL_CURVE));
        s.curve = 0.5f;
        assertEquals("Diorama depth curve near +50%",
                Diorama.notice(s, XrShared.DIORAMA_CELL_CURVE));
        s.curve = -0.5f;
        assertEquals("Diorama depth curve far -50%",
                Diorama.notice(s, XrShared.DIORAMA_CELL_CURVE));
        assertEquals("3D on the screen", Diorama.notice(s, XrShared.DIORAMA_CELL_SCREEN));
    }

    @Test
    public void theRowHasACellForEach() {
        String[] w = Diorama.cellWords("Screen", "Diorama", "Grid", "Relief", "Cut", "Curve",
                "Real size");
        assertEquals(XrShared.DIORAMA_CELLS, w.length);
        assertArrayEquals(new String[] { "Screen", "Diorama" },
                new String[] { w[XrShared.DIORAMA_CELL_SCREEN], w[XrShared.DIORAMA_CELL_DIORAMA] });
        assertEquals("Curve", w[XrShared.DIORAMA_CELL_CURVE]);
        assertEquals("Real size", w[XrShared.DIORAMA_CELL_REAL]);
    }
}
