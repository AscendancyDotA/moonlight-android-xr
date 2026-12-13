package com.limelight.binding.video;

import org.junit.Test;

import static org.junit.Assert.assertEquals;

/** The edge work's values and the words the overlay and the panel use. */
public class HoleFillTest {

    @Test
    public void valuesRoundTrip() {
        for (int f = 0; f < XrShared.HOLE_FILL_COUNT; f++) {
            assertEquals(f, HoleFill.parse(HoleFill.value(f)));
        }
        // Inpaint, merged, is what looked cleanest in tools/round3_lab.py
        assertEquals(HoleFill.INPAINT, HoleFill.parse(null));
        assertEquals(HoleFill.INPAINT, HoleFill.parse("junk"));
        assertEquals(XrShared.HOLE_FILL_COUNT, HoleFill.cellWords("Off").length);
        assertEquals("Inpaint", HoleFill.cellWords("Off")[HoleFill.INPAINT]);
        // The network is the fourth, stored as inpaint_net
        assertEquals(3, HoleFill.NET);
        assertEquals(HoleFill.NET, HoleFill.parse("inpaint_net"));
        assertEquals("Inpaint (Netz)", HoleFill.name(HoleFill.NET));
        assertEquals("Netz", HoleFill.cellWords("Off")[HoleFill.NET]);
    }

    @Test
    public void numbersAndRangesHold() {
        assertEquals(0, HoleFill.clampDilation(-1));
        assertEquals(4, HoleFill.clampDilation(9));
        assertEquals(2, HoleFill.clampDilation(2));
        assertEquals(HoleFill.RATE_DEPTH, HoleFill.clampRate(0));
        assertEquals(HoleFill.RATE_DEPTH, HoleFill.clampRate(-3));
        assertEquals(90, HoleFill.clampRate(500));
        assertEquals(15, HoleFill.clampRate(15));
        assertEquals(7, HoleFill.parseNumber(" 7 ", 1));
        assertEquals(1, HoleFill.parseNumber("", 1));
        assertEquals(1, HoleFill.parseNumber(null, 1));
        assertEquals(1, HoleFill.parseNumber("x", 1));
    }

    @Test
    public void theOverlayLine() {
        assertEquals("Edges: dilation 2 0.7 ms, holes Fill merged",
                HoleFill.overlayLine(HoleFill.FILL, true, 2, 0.71f, 0, 0));
        assertEquals("Edges: dilation 0, holes Off",
                HoleFill.overlayLine(HoleFill.OFF, true, 0, 0.0f, 0, 0));
        assertEquals("Edges: dilation 1 0.3 ms, holes Inpaint 448x256 at the depth rate",
                HoleFill.overlayLine(HoleFill.INPAINT, false, 1, 0.3f, 448 * 65536 + 256, 0));
        assertEquals("Edges: dilation 1 0.3 ms, holes Inpaint 448x256 at 10/s",
                HoleFill.overlayLine(HoleFill.INPAINT, false, 1, 0.3f, 448 * 65536 + 256, 10));
    }

    // A number typed into the field wins over the list, empty leaves the list
    @Test
    public void theTypedSideWinsOverTheList() {
        assertEquals(416, com.limelight.preferences.PreferenceConfiguration.depthChoice("auto", "400"));
        assertEquals(DepthDetail.AUTO,
                com.limelight.preferences.PreferenceConfiguration.depthChoice("auto", ""));
        assertEquals(448, com.limelight.preferences.PreferenceConfiguration.depthChoice("448", null));
        assertEquals(1440,
                com.limelight.preferences.PreferenceConfiguration.depthChoice("288", "5000"));
        assertEquals(288, com.limelight.preferences.PreferenceConfiguration.depthChoice("288", "0"));
    }
}
