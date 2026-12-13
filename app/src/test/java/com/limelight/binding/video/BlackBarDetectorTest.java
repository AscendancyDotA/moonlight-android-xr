package com.limelight.binding.video;

import org.junit.Test;

import java.nio.ByteBuffer;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

/**
 * The black bar detector on drawn samples: pillarbox, letterbox and both
 * found, captions in a bar and grey bars too, a one sided letterbox under a
 * page's own chrome, dark scenes and logos not taken for bars, a black frame
 * changing nothing, and the crop only growing once it has held and
 * shrinking sooner. measure gives top, bottom, left, right.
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
        return frame(v, v, h, h, grey, 4);
    }

    private static ByteBuffer frame(int top, int bottom, int left, int right, int grey, int bar) {
        ByteBuffer b = ByteBuffer.allocateDirect(W * H * 4);
        for (int y = 0; y < H; y++) {
            for (int x = 0; x < W; x++) {
                boolean isBar = y < top || y >= H - bottom || x < left || x >= W - right;
                int c = isBar ? bar : grey;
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

    private static void row(ByteBuffer b, int y, int c) {
        for (int x = 0; x < W; x++) {
            set(b, x, y, c);
        }
    }

    // A dim line with some texture, as a scene has, never flat
    private static void dimRow(ByteBuffer b, int y) {
        for (int x = 0; x < W; x++) {
            set(b, x, y, x % 2 == 0 ? 28 : 42);
        }
    }

    @Test
    public void findsAPillarbox() {
        // 4:3 in 16:9: an eighth of the width each side, 20 of 160 columns
        BlackBarDetector d = new BlackBarDetector(W, H);
        assertArrayEquals(new int[] { 0, 0, 20, 20 }, d.measure(frame(0, 20)));
    }

    @Test
    public void findsALetterbox() {
        BlackBarDetector d = new BlackBarDetector(W, H);
        assertArrayEquals(new int[] { 11, 11, 0, 0 }, d.measure(frame(11, 0)));
    }

    @Test
    public void findsBarsOnAllFourSides() {
        // A 4:3 picture letterboxed inside a pillarboxed panel
        BlackBarDetector d = new BlackBarDetector(W, H);
        assertArrayEquals(new int[] { 9, 9, 20, 20 }, d.measure(frame(9, 20)));
    }

    @Test
    public void captionsInTheBottomBarDoNotEndIt() {
        // Scope film, 12 rows each, with two rows of white subtitle text
        // sitting in the bottom bar
        BlackBarDetector d = new BlackBarDetector(W, H);
        ByteBuffer b = frame(12, 0);
        for (int y = H - 7; y < H - 5; y++) {
            for (int x = 40; x < 120; x += 2) {
                set(b, x, y, 240);
            }
        }
        assertArrayEquals(new int[] { 12, 12, 0, 0 }, d.measure(b));
    }

    @Test
    public void greyBarsAreBars() {
        // A player letterboxing in dark grey rather than black
        BlackBarDetector d = new BlackBarDetector(W, H);
        assertArrayEquals(new int[] { 10, 10, 0, 0 }, d.measure(frame(10, 10, 0, 0, 128, 40)));
    }

    @Test
    public void aOneSidedLetterboxEndingOnAHardEdgeIsTaken() {
        // A page with its own bright chrome along the top and the video's
        // letterbox below it: the top has no bar, the bottom one ends on a
        // bright line of picture
        BlackBarDetector d = new BlackBarDetector(W, H);
        ByteBuffer b = frame(0, 14, 0, 0, 160, 4);
        for (int y = 0; y < 6; y++) {
            row(b, y, 230);
        }
        assertArrayEquals(new int[] { 0, 14, 0, 0 }, d.measure(b));
    }

    @Test
    public void barsUnderTheMinimumAreNone() {
        // One row of 90 is under two percent
        BlackBarDetector d = new BlackBarDetector(W, H);
        assertArrayEquals(new int[] { 0, 0, 0, 0 }, d.measure(frame(1, 2)));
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
        assertArrayEquals(new int[] { 0, 0, 20, 20 }, d.measure(b));
    }

    @Test
    public void aDarkSideIsNotABarWithoutItsPair() {
        // Dark down the left only, a night scene fading into the picture:
        // the pair takes the smaller, and the soft edge lets nothing through
        BlackBarDetector d = new BlackBarDetector(W, H);
        ByteBuffer b = frame(0, 0);
        for (int y = 0; y < H; y++) {
            for (int x = 0; x < 30; x++) {
                set(b, x, y, 3);
            }
            for (int x = 30; x < 40; x++) {
                set(b, x, y, 20 + (x - 30) * 3 + (y % 2) * 15);
            }
        }
        assertArrayEquals(new int[] { 0, 0, 0, 0 }, d.measure(b));
    }

    @Test
    public void aDarkTopIsNotALetterboxWithoutItsPair() {
        // A night sky down to a dim horizon, nothing at the bottom
        BlackBarDetector d = new BlackBarDetector(W, H);
        ByteBuffer b = frame(0, 0);
        for (int y = 0; y < 20; y++) {
            row(b, y, 5);
        }
        for (int y = 20; y < 26; y++) {
            dimRow(b, y);
        }
        assertArrayEquals(new int[] { 0, 0, 0, 0 }, d.measure(b));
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
    public void aLetterboxBecomesTheCrop() {
        BlackBarDetector d = new BlackBarDetector(W, H);
        for (int i = 0; i < 2; i++) {
            assertFalse(d.feed(frame(12, 0)));
        }
        assertTrue(d.feed(frame(12, 0)));
        assertArrayEquals(new float[] { 0, 12 / 90.0f, 0, 12 / 90.0f }, d.bars(), 1e-6f);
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
    public void aBarStillBlackIsKeptWhenItsEdgeGoesSoft() {
        // One sided letterbox under chrome, applied; then the picture's
        // bottom goes dark for a while, so the bar no longer ends on a hard
        // edge, but it is still all bar
        BlackBarDetector d = new BlackBarDetector(W, H);
        ByteBuffer hard = frame(0, 14, 0, 0, 160, 4);
        for (int y = 0; y < 6; y++) {
            row(hard, y, 230);
        }
        for (int i = 0; i < 3; i++) {
            d.feed(hard);
        }
        assertEquals(14 / 90.0f, d.bars()[3], 1e-6f);
        ByteBuffer soft = frame(0, 14, 0, 0, 160, 4);
        for (int y = 0; y < 6; y++) {
            row(soft, y, 230);
        }
        for (int y = H - 20; y < H - 14; y++) {
            dimRow(soft, y);
        }
        for (int i = 0; i < 4; i++) {
            assertFalse(d.feed(soft));
        }
        assertEquals(14 / 90.0f, d.bars()[3], 1e-6f);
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
        assertArrayEquals(new int[] { 0, 0, 20, 20 }, d.measure(b));
        assertEquals(0, b.position());
    }
}
