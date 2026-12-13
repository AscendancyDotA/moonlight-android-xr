package com.limelight.capture;

import org.junit.Test;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

/**
 * The capture's input map: our screen's point to the captured app's pixel
 * through the virtual display's letterbox and the app window's origin.
 */
public class CaptureInputMapTest {

    @Test
    public void aWholeDisplayCaptureMapsStraightThrough() {
        // Same shape as the virtual display: no bars
        float[] p = CaptureInputMap.frameToContent(0.5f, 0.25f, 1920, 1080, 1920, 1080);
        assertArrayEquals(new float[] { 960, 270 }, p, 0.01f);
        // A content size not reported yet is the whole frame
        assertArrayEquals(p, CaptureInputMap.frameToContent(0.5f, 0.25f, 1920, 1080, 0, 0), 0.01f);
    }

    @Test
    public void aPillarboxedPanelMapsThroughItsBars() {
        // A 1280x800 panel fitted into 1920x1080: scale 1.35, 1728 wide, 96 px
        // bars each side
        float u = (96 + 1728 * 0.25f) / 1920f;
        float[] p = CaptureInputMap.frameToContent(u, 0.5f, 1920, 1080, 1280, 800);
        assertArrayEquals(new float[] { 320, 400 }, p, 0.05f);
        // On the bar there is nothing to touch
        assertNull(CaptureInputMap.frameToContent(0.02f, 0.5f, 1920, 1080, 1280, 800));
    }

    @Test
    public void aLetterboxedAppMapsThroughItsBars() {
        // 2560x1080 ultra wide into 1920x1080: scale 0.75, 810 high, 135 px bars
        float[] p = CaptureInputMap.frameToContent(0.5f, (135 + 810 * 0.5f) / 1080f, 1920, 1080,
                2560, 1080);
        assertArrayEquals(new float[] { 1280, 540 }, p, 0.05f);
        assertNull(CaptureInputMap.frameToContent(0.5f, 0.05f, 1920, 1080, 2560, 1080));
    }

    @Test
    public void theRimClampsOntoTheContent() {
        float[] p = CaptureInputMap.frameToContent(1.0f, 1.0f, 1920, 1080, 1920, 1080);
        assertArrayEquals(new float[] { 1919, 1079 }, p, 0.01f);
    }

    @Test
    public void theWindowOfTheContentsSizeGivesTheOrigin() {
        int[][] windows = {
            { 0, 0, 1920, 1080 },
            { 320, 140, 1600, 940 },
            { 10, 10, 200, 100 },
        };
        assertEquals(1, CaptureInputMap.pickWindow(windows, 1280, 800));
        assertEquals(-1, CaptureInputMap.pickWindow(windows, 1000, 700));
        float[] d = CaptureInputMap.toDisplay(new float[] { 320, 400 }, 320, 140);
        assertArrayEquals(new float[] { 640, 540 }, d, 0.01f);
    }

    @Test
    public void aWheelClickIsAShortSwipeTheOtherWay() {
        // Wheel up shows what is above: the finger drags down
        float[] s = CaptureInputMap.swipeFor(1, 500, 500, 1000);
        assertArrayEquals(new float[] { 500, 500, 500, 580 }, s, 0.01f);
        s = CaptureInputMap.swipeFor(-2, 500, 500, 1000);
        assertArrayEquals(new float[] { 500, 500, 500, 340 }, s, 0.01f);
        // Kept on the display
        s = CaptureInputMap.swipeFor(-5, 500, 100, 1000);
        assertEquals(1.0f, s[3], 0.01f);
    }

    @Test
    public void typingGoesInAtTheSelection() {
        CaptureInputMap.Edit e = CaptureInputMap.type("helo", 3, 3, 'l');
        assertEquals("hello", e.text);
        assertEquals(4, e.cursor);
        // No selection reported: the end
        e = CaptureInputMap.type("ab", -1, -1, 'c');
        assertEquals("abc", e.text);
        assertEquals(3, e.cursor);
        // A selection is replaced
        e = CaptureInputMap.type("hello world", 6, 11, 'X');
        assertEquals("hello X", e.text);
        // An empty field
        e = CaptureInputMap.type(null, 0, 0, 'a');
        assertEquals("a", e.text);
    }

    @Test
    public void backspaceDeletesBeforeTheCursorOrTheSelection() {
        CaptureInputMap.Edit e = CaptureInputMap.type("hello", 5, 5, (char)8);
        assertEquals("hell", e.text);
        assertEquals(4, e.cursor);
        e = CaptureInputMap.type("hello", 1, 4, (char)8);
        assertEquals("ho", e.text);
        assertEquals(1, e.cursor);
        e = CaptureInputMap.type("", 0, 0, (char)8);
        assertEquals("", e.text);
        // An emoji is two chars, one character
        e = CaptureInputMap.type("a\uD83D\uDE00", 3, 3, (char)8);
        assertEquals("a", e.text);
    }

    @Test
    public void aPressThatMovesIsADrag() {
        assertFalse(CaptureInputMap.isDrag(5, 5, 1920));
        assertTrue(CaptureInputMap.isDrag(30, 0, 1920));
    }
}
