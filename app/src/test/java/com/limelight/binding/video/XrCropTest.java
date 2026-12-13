package com.limelight.binding.video;

import org.junit.Test;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

/** The crop modes, their stored values, and the pointer mapped back onto the frame. */
public class XrCropTest {

    @Test
    public void valuesRoundTripAndAnythingElseIsOff() {
        for (int m = 0; m < XrShared.CROP_MODE_COUNT; m++) {
            assertEquals(m, XrCrop.parse(XrCrop.value(m)));
        }
        assertEquals(XrCrop.OFF, XrCrop.parse(null));
        assertEquals(XrCrop.OFF, XrCrop.parse("zoom"));
        assertEquals("4_3", XrCrop.value(XrCrop.FOUR_THREE));
    }

    @Test
    public void offIsTheWholeFrame() {
        assertTrue(XrCrop.isNone(XrCrop.forMode(XrCrop.OFF, 1920, 1080, null, null)));
    }

    @Test
    public void fourThreeIsAPillarboxOn16By9() {
        float[] c = XrCrop.forMode(XrCrop.FOUR_THREE, 1920, 1080, null, null);
        assertArrayEquals(new float[] { 0.125f, 0, 0.125f, 0 }, c, 1e-6f);
        // A 4:3 stream already is
        assertTrue(XrCrop.isNone(XrCrop.forMode(XrCrop.FOUR_THREE, 1440, 1080, null, null)));
    }

    @Test
    public void cinemaIsALetterbox() {
        float[] c = XrCrop.forMode(XrCrop.CINEMA, 1920, 1080, null, null);
        float keep = (1920 / 1080.0f) / XrCrop.CINEMA_ASPECT;
        assertEquals(0.0f, c[0], 1e-6f);
        assertEquals((1 - keep) / 2, c[1], 1e-6f);
        assertEquals((1 - keep) / 2, c[3], 1e-6f);
        // What is left is 2.39:1
        float shown = 1920.0f / (1080.0f * (1 - c[1] - c[3]));
        assertEquals(XrCrop.CINEMA_ASPECT, shown, 1e-3f);
    }

    @Test
    public void customIsPercentHeldInRange() {
        float[] c = XrCrop.forMode(XrCrop.CUSTOM, 1920, 1080, new int[] { 10, 0, 55, -5 }, null);
        assertArrayEquals(new float[] { 0.10f, 0, 0.40f, 0 }, c, 1e-6f);
        assertTrue(XrCrop.isNone(XrCrop.forMode(XrCrop.CUSTOM, 1920, 1080, null, null)));
    }

    @Test
    public void autoIsTheDetectorsFinding() {
        float[] found = { 0.125f, 0, 0.125f, 0 };
        float[] c = XrCrop.forMode(XrCrop.AUTO, 1920, 1080, null, found);
        assertArrayEquals(found, c, 0);
        // A copy, so the detector's own array never changes under the renderer
        c[0] = 0;
        assertEquals(0.125f, found[0], 0);
        assertTrue(XrCrop.isNone(XrCrop.forMode(XrCrop.AUTO, 1920, 1080, null, null)));
    }

    @Test
    public void thePointerLandsOnTheFrameAsStreamed() {
        float[] out = new float[2];
        float[] pillar = { 0.125f, 0, 0.125f, 0 };
        XrCrop.mapPoint(pillar, 0, 0, out);
        assertArrayEquals(new float[] { 0.125f, 0 }, out, 1e-6f);
        XrCrop.mapPoint(pillar, 1, 1, out);
        assertArrayEquals(new float[] { 0.875f, 1 }, out, 1e-6f);
        XrCrop.mapPoint(pillar, 0.5f, 0.5f, out);
        assertArrayEquals(new float[] { 0.5f, 0.5f }, out, 1e-6f);
        float[] letter = { 0, 0.1f, 0, 0.2f };
        XrCrop.mapPoint(letter, 0.5f, 0, out);
        assertEquals(0.1f, out[1], 1e-6f);
        XrCrop.mapPoint(letter, 0.5f, 1, out);
        assertEquals(0.8f, out[1], 1e-6f);
        // No crop changes nothing
        XrCrop.mapPoint(XrCrop.none(), 0.3f, 0.7f, out);
        assertArrayEquals(new float[] { 0.3f, 0.7f }, out, 1e-6f);
        assertFalse(XrCrop.isNone(pillar));
    }
}
