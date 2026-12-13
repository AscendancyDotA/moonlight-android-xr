package com.limelight.binding.video;

import org.junit.Test;

import java.nio.ByteBuffer;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

/**
 * The black bar detector on drawn samples: pillarbox and letterbox found,
 * dark scenes and logos not taken for bars, a black frame changing nothing,
 * and the crop only growing once it has held and shrinking sooner.
 */
public class BlackBarDetectorTest {

    private static final int W = 160;
    private static final int H = 90;

    // A frame of mid grey picture with black bars: v rows off the top and
    // the bottom each, h columns off the left and the right each
    private static ByteBuffer frame(int v, int h) {
        return frame(v, h, 128);
    }

    private static ByteBuffer frame(int v, int h, int grey) {
        ByteBuffer b = ByteBuffer.allocateDirect(W * H * 4);
        for (int y = 0; y < H; y++) {
            for (int x = 0; x < W; x++) {
                boolean bar = y < v || y >= H - v || x < h || x >= W - h;
                int c = bar ? 4 : grey;
                b.put((byte)c).put((byte)c).put((byte)c).put((byte)255);
            }
        }
        b.rewind();
        return b;
    }

    private static void set(ByteBuffer b, int x, int y, int c) {
        int i = (y * W + x) * 4;
        b.put(i, (byte)c).put(i + 1, (byte)c).put(i + 2, (byte)c);
    }

    @Test
    public void findsAPillarbox() {
        // 4:3 in 16:9: an eighth of the width each side, 20 of 160 columns
        BlackBarDetector d = new BlackBarDetector(W, H);
        assertArrayEquals(new int[] { 0, 20 }, d.measure(frame(0, 20)));
    }

    @Test
    public void findsALetterbox() {
        BlackBarDetector d = new BlackBarDetector(W, H);
        assertArrayEquals(new int[] { 11, 0 }, d.measure(frame(11, 0)));
    }

    @Test
    public void barsUnderTheMinimumAreNone() {
        // One row of 90 is under two percent
        BlackBarDetector d = new BlackBarDetector(W, H);
        assertArrayEquals(new int[] { 0, 0 }, d.measure(frame(1, 2)));
    }

    @Test
    public void aBlackFrameSaysNothing() {
        BlackBarDetector d = new BlackBarDetector(W, H);
        assertNull(d.measure(frame(0, 0, 0)));
        assertFalse(d.feed(frame(0, 0, 0)));
    }

    @Test
    public void aLogoInTheBarDoesNotEndIt() {
        BlackBarDetector d = new BlackBarDetector(W, H);
        ByteBuffer b = frame(0, 20);
        // A small bright channel logo in the left bar, two pixels of a column
        set(b, 5, 80, 250);
        set(b, 5, 81, 250);
        assertArrayEquals(new int[] { 0, 20 }, d.measure(b));
    }

    @Test
    public void aDarkSideIsNotABarWithoutItsPair() {
        // Dark down the left only, a night scene: the pair takes the smaller
        BlackBarDetector d = new BlackBarDetector(W, H);
        ByteBuffer b = frame(0, 0);
        for (int y = 0; y < H; y++) {
            for (int x = 0; x < 30; x++) {
                set(b, x, y, 3);
            }
        }
        assertArrayEquals(new int[] { 0, 0 }, d.measure(b));
    }

    @Test
    public void aGrowingCropWaitsForThreeSamples() {
        BlackBarDetector d = new BlackBarDetector(W, H);
        assertFalse(d.feed(frame(0, 20)));
        assertFalse(d.feed(frame(0, 20)));
        assertTrue(d.feed(frame(0, 20)));
        float[] bars = d.bars();
        assertEquals(0.125f, bars[0], 1e-6f);
        assertEquals(0.0f, bars[1], 1e-6f);
        assertEquals(0.125f, bars[2], 1e-6f);
        // Steady from then on
        assertFalse(d.feed(frame(0, 20)));
    }

    @Test
    public void aWobbleOfATexelTakesTheSmallest() {
        BlackBarDetector d = new BlackBarDetector(W, H);
        d.feed(frame(0, 21));
        d.feed(frame(0, 20));
        assertTrue(d.feed(frame(0, 21)));
        assertEquals(20 / 160.0f, d.bars()[0], 1e-6f);
    }

    @Test
    public void aBriefDarkMomentChangesNothing() {
        BlackBarDetector d = new BlackBarDetector(W, H);
        assertFalse(d.feed(frame(0, 30)));
        assertFalse(d.feed(frame(0, 0)));
        assertFalse(d.feed(frame(0, 30)));
        assertEquals(0.0f, d.bars()[0], 1e-6f);
    }

    @Test
    public void aShrinkingCropGoesAfterTwo() {
        BlackBarDetector d = new BlackBarDetector(W, H);
        for (int i = 0; i < 3; i++) {
            d.feed(frame(0, 20));
        }
        // Back to a full picture
        assertFalse(d.feed(frame(0, 0)));
        assertTrue(d.feed(frame(0, 0)));
        assertArrayEquals(new float[] { 0, 0, 0, 0 }, d.bars(), 1e-6f);
    }

    @Test
    public void aResetStartsFromTheWholeFrame() {
        BlackBarDetector d = new BlackBarDetector(W, H);
        for (int i = 0; i < 3; i++) {
            d.feed(frame(11, 0));
        }
        d.reset();
        assertArrayEquals(new float[] { 0, 0, 0, 0 }, d.bars(), 1e-6f);
    }

    @Test
    public void readsFromTheBuffersPosition() {
        BlackBarDetector d = new BlackBarDetector(W, H);
        ByteBuffer b = frame(0, 20);
        assertArrayEquals(new int[] { 0, 20 }, d.measure(b));
        assertEquals(0, b.position());
    }
}
