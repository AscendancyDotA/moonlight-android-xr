package com.limelight.binding.video;

import org.junit.Test;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;

/** The depth model's input keeps the picture's shape at the short side chosen, like iw3. */
public class DepthInputTest {

    @Test
    public void shortSidesClampAndRoundTo32() {
        assertEquals(32, DepthInput.clampShort(0));
        assertEquals(32, DepthInput.clampShort(-5));
        assertEquals(1440, DepthInput.clampShort(5000));
        assertEquals(384, DepthInput.clampShort(384));
        assertEquals(416, DepthInput.clampShort(400));
        assertEquals(384, DepthInput.clampShort(399));
        for (int s = 0; s < 2000; s += 7) {
            int c = DepthInput.clampShort(s);
            assertEquals(0, c % 32);
            assertTrue(c >= 32 && c <= 1440);
        }
    }

    @Test
    public void thePictureKeepsItsShape() {
        assertEquals(new DepthSize(672, 384), DepthInput.forPicture(384, 16.0f / 9.0f));
        // 4:3 is no longer stretched into 16:9
        assertEquals(new DepthSize(512, 384), DepthInput.forPicture(384, 4.0f / 3.0f));
        assertEquals(new DepthSize(288, 288), DepthInput.forPicture(288, 1.0f));
        assertEquals(new DepthSize(832, 352), DepthInput.forPicture(352, 2.39f));
        // Portrait turns round
        assertEquals(new DepthSize(384, 672), DepthInput.forPicture(384, 9.0f / 16.0f));
        // 4:1 and 3840 at most
        assertEquals(new DepthSize(1024, 256), DepthInput.forPicture(256, 6.0f));
        assertEquals(new DepthSize(3840, 1440), DepthInput.forPicture(1440, 3.0f));
        assertEquals(new DepthSize(2560, 1440), DepthInput.forPicture(1440, 16.0f / 9.0f));
        // Unknown shapes read as 16:9
        assertEquals(new DepthSize(512, 288), DepthInput.forPicture(288, 0.0f));
        assertEquals(new DepthSize(512, 288), DepthInput.forPicture(288, Float.NaN));
        assertEquals(new DepthSize(512, 288), DepthInput.forPicture(288,
                Float.POSITIVE_INFINITY));
    }

    // The same sizes as depthShapedSize in xr_depthmap.c, which test_depthmap
    // checks for the same pictures
    @Test
    public void everySizeFitsTheNativeStaging() {
        DepthSize reserve = DepthInput.reserve();
        float[] aspects = { 0.25f, 0.5f, 9.0f / 16.0f, 1.0f, 4.0f / 3.0f, 16.0f / 9.0f, 2.39f,
                4.0f, 10.0f };
        for (int s = 0; s <= 1500; s += 16) {
            for (float a : aspects) {
                DepthSize d = DepthInput.forPicture(s, a);
                assertEquals(0, d.width % 32);
                assertEquals(0, d.height % 32);
                assertTrue(d.pixels() <= reserve.pixels());
                assertTrue(Math.max(d.width, d.height) <= XrShared.DEPTH_TEX_W_MAX);
                assertTrue(Math.max(d.width, d.height) <= 4 * Math.min(d.width, d.height));
                assertEquals(DepthInput.clampShort(s), DepthInput.shortSide(d));
            }
        }
        assertEquals(XrShared.DEPTH_PIXELS_MAX, reserve.pixels());
    }

    @Test
    public void aCropMovingALittleKeepsTheInput() {
        DepthSize running = DepthInput.forPicture(384, 16.0f / 9.0f);
        // 1.80 asks for 704, one step off: kept
        assertSame(running, DepthInput.next(running, 384, 1.80f));
        // 4:3 is a real change
        assertEquals(new DepthSize(512, 384), DepthInput.next(running, 384, 4.0f / 3.0f));
        // Another short side always moves
        assertEquals(new DepthSize(512, 288), DepthInput.next(running, 288, 16.0f / 9.0f));
        // Turning round moves
        assertEquals(new DepthSize(384, 672), DepthInput.next(running, 384, 9.0f / 16.0f));
        assertEquals(running, DepthInput.next(null, 384, 16.0f / 9.0f));
    }

    @Test
    public void experimentalFrom448() {
        assertFalse(DepthInput.experimental(384));
        assertFalse(DepthInput.experimental(416));
        assertTrue(DepthInput.experimental(448));
        assertTrue(DepthInput.experimental(512));
    }
}
