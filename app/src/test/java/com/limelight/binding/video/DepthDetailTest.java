package com.limelight.binding.video;

import org.junit.Test;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

/** ZipDepth's detail as a short side: Auto's steps, the cells, the stored values. */
public class DepthDetailTest {

    @Test
    public void autosStepsAreRound2sShortSides() {
        assertEquals(224, DepthDetail.side(DepthDetail.LOW));
        assertEquals(288, DepthDetail.side(DepthDetail.MEDIUM));
        assertEquals(352, DepthDetail.side(DepthDetail.HIGH));
        assertEquals(384, DepthDetail.side(DepthDetail.NATIVE));
        // Auto and junk read as where Auto starts
        assertEquals(288, DepthDetail.side(DepthDetail.AUTO));
        assertEquals(288, DepthDetail.side(42));
        for (int d = DepthDetail.LOW; d <= DepthDetail.NATIVE; d++) {
            assertEquals(d, DepthDetail.stepFor(DepthDetail.side(d)));
        }
        assertEquals(-1, DepthDetail.stepFor(448));
        // Nothing Auto reaches is experimental
        assertFalse(DepthInput.experimental(DepthDetail.side(DepthDetail.NATIVE)));
    }

    @Test
    public void theNearestStepAndThePixelRatio() {
        assertEquals(DepthDetail.NATIVE, DepthDetail.nearestStep(512));
        assertEquals(DepthDetail.LOW, DepthDetail.nearestStep(32));
        assertEquals(DepthDetail.HIGH, DepthDetail.nearestStep(352));
        assertEquals((384f / 352f) * (384f / 352f),
                DepthDetail.pixelRatio(DepthDetail.HIGH, DepthDetail.NATIVE), 1e-6f);
    }

    @Test
    public void storedValuesOldAndNewReadBack() {
        assertEquals(DepthDetail.AUTO, DepthDetail.parse("auto"));
        assertEquals(DepthDetail.AUTO, DepthDetail.parse(null));
        assertEquals(DepthDetail.AUTO, DepthDetail.parse("nonsense"));
        assertEquals(DepthDetail.AUTO, DepthDetail.parse("0"));
        // Round 2's step names
        assertEquals(224, DepthDetail.parse("low"));
        assertEquals(288, DepthDetail.parse("medium"));
        assertEquals(352, DepthDetail.parse("high"));
        assertEquals(384, DepthDetail.parse("native"));
        assertEquals(384, DepthDetail.parse("ultra"));
        // Any side, rounded and clamped
        assertEquals(448, DepthDetail.parse("448"));
        assertEquals(416, DepthDetail.parse(" 400 "));
        assertEquals(1440, DepthDetail.parse("9999"));
        assertEquals(32, DepthDetail.parse("1"));
        for (int side : new int[] { 32, 288, 384, 512, 1440 }) {
            assertEquals(side, DepthDetail.parse(DepthDetail.value(side)));
        }
        assertEquals("auto", DepthDetail.value(DepthDetail.AUTO));
        assertEquals(DepthDetail.AUTO, DepthDetail.parse(DepthDetail.value(DepthDetail.AUTO)));
    }

    @Test
    public void theCellsPickAutoPresetsAndSteps() {
        assertEquals(XrShared.DETAIL_CELLS, DepthDetail.cellWords("Auto").length);
        assertEquals("Auto", DepthDetail.cellWords("Auto")[XrShared.DETAIL_CELL_AUTO]);
        assertEquals("512*", DepthDetail.cellWords("Auto")[3]);
        assertEquals(DepthDetail.AUTO, DepthDetail.choiceForCell(XrShared.DETAIL_CELL_AUTO, 384));
        assertEquals(288, DepthDetail.choiceForCell(1, 384));
        assertEquals(384, DepthDetail.choiceForCell(2, 288));
        assertEquals(512, DepthDetail.choiceForCell(3, 288));
        assertEquals(352, DepthDetail.choiceForCell(XrShared.DETAIL_CELL_DOWN, 384));
        assertEquals(416, DepthDetail.choiceForCell(XrShared.DETAIL_CELL_UP, 384));
        // The ends hold
        assertEquals(32, DepthDetail.choiceForCell(XrShared.DETAIL_CELL_DOWN, 32));
        assertEquals(1440, DepthDetail.choiceForCell(XrShared.DETAIL_CELL_UP, 1440));
        assertEquals(-1, DepthDetail.choiceForCell(9, 384));
        // A preset rings its cell, a free side none
        assertEquals(0, DepthDetail.cellFor(DepthDetail.AUTO));
        assertEquals(2, DepthDetail.cellFor(384));
        assertEquals(-1, DepthDetail.cellFor(416));
        assertEquals(-1, DepthDetail.cellFor(224));
    }

    @Test
    public void theOverlaySaysTheInputItsSideAndTheRuntime() {
        assertEquals("Depth input: 512x384 short 384 (auto) gpu",
                DepthDetail.overlayLine(DepthDetail.AUTO, new DepthSize(512, 384), "gpu"));
        assertEquals("Depth input: 800x448 short 448 gpu, experimental",
                DepthDetail.overlayLine(448, new DepthSize(800, 448), "gpu"));
        assertEquals("Depth input: 384x672 short 384 cpu (2 threads)",
                DepthDetail.overlayLine(384, new DepthSize(384, 672), "cpu (2 threads)"));
        assertTrue(DepthDetail.overlayLine(288, new DepthSize(512, 288), null)
                .endsWith("short 288"));
    }

    @Test
    public void aspectNames() {
        assertEquals("4:3", DepthDetail.aspectName(4.0f / 3.0f));
        assertEquals("16:9", DepthDetail.aspectName(16.0f / 9.0f));
        assertEquals("1.90:1", DepthDetail.aspectName(1.9f));
    }
}
