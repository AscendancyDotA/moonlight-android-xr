package com.limelight.binding.video;

import com.limelight.binding.input.VrKeyLayout;

import org.junit.Test;

import java.util.ArrayList;
import java.util.List;

import static com.limelight.binding.video.XrShared.KB_STATE_COUNT;
import static com.limelight.binding.video.XrShared.KB_TEX_H;
import static com.limelight.binding.video.XrShared.KB_TEX_W;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

/**
 * The keyboard sheet and the rectangles the native side hit tests: both from
 * the same numbers, inside the sheet, one per key, and the part of the sheet
 * shown without the numpad holding every key that is left.
 */
public class XrKeyboardArtTest {

    // Records what a sheet draws, so it can be checked without a canvas
    private static final class Recorder implements XrKeyboardArt.Painter {
        final List<float[]> boxes = new ArrayList<>();
        final List<Integer> fills = new ArrayList<>();
        final List<String> texts = new ArrayList<>();
        int polygons;

        @Override
        public void roundRect(float l, float t, float r, float b, float radius, int fill,
                              int stroke, float strokeWidth) {
            boxes.add(new float[] { l, t, r, b });
            fills.add(fill);
        }

        @Override
        public void polygon(float[] xy, float radius, int fill, int stroke, float strokeWidth) {
            polygons++;
            for (int i = 0; i < xy.length; i += 2) {
                assertTrue(xy[i] >= 0 && xy[i] <= KB_TEX_W && xy[i + 1] >= 0
                        && xy[i + 1] <= KB_TEX_H);
            }
        }

        @Override
        public void text(String s, float x, float cy, float size, int color, int align,
                         boolean bold) {
            texts.add(s);
            assertTrue(s + " fits", size >= 14.0f);
        }

        @Override
        public float textWidth(String s, float size, boolean bold) {
            return s.length() * size * 0.55f;
        }
    }

    @Test
    public void theRectanglesAreTheKeysAndInsideThePanel() {
        for (int state = 0; state < KB_STATE_COUNT; state++) {
            VrKeyLayout layout = VrKeyLayout.of(state / 2);
            boolean numpad = (state & XrShared.KB_STATE_NUMPAD) != 0;
            float[] rects = XrKeyboardArt.keyRects(layout, numpad);
            int[] codes = XrKeyboardArt.codes(layout, numpad);
            assertEquals(codes.length * 4, rects.length);
            assertTrue("fits the native table", codes.length <= 128);
            for (int i = 0; i < codes.length; i++) {
                float l = rects[i * 4], t = rects[i * 4 + 1], r = rects[i * 4 + 2],
                        b = rects[i * 4 + 3];
                assertTrue(l >= 0 && t >= 0 && r <= 1.0f && b <= 1.0f && l < r && t < b);
                assertEquals(layout.keys(numpad).get(i).code, codes[i]);
            }
        }
    }

    @Test
    public void theNumpadSheetIsTheWholeTextureAndTheOtherIsNarrower() {
        assertTrue(XrKeyboardArt.cropWidth(true) <= KB_TEX_W);
        assertTrue(XrKeyboardArt.cropWidth(true) > KB_TEX_W - 16);
        assertTrue(XrKeyboardArt.cropWidth(false) < XrKeyboardArt.cropWidth(true));
        // Every key left without the numpad lies inside the part shown
        for (VrKeyLayout.Key k : VrKeyLayout.of(VrKeyLayout.DE).keys(false)) {
            assertTrue(k + " shown", XrKeyboardArt.capBox(k)[2] < XrKeyboardArt.cropWidth(false));
        }
        // And the keys are the same size either way, so the panel only narrows
        float[] with = XrKeyboardArt.keyRects(VrKeyLayout.of(VrKeyLayout.DE), true);
        float[] without = XrKeyboardArt.keyRects(VrKeyLayout.of(VrKeyLayout.DE), false);
        float ratio = (float) XrKeyboardArt.cropWidth(true) / XrKeyboardArt.cropWidth(false);
        assertEquals((without[2] - without[0]), (with[2] - with[0]) * ratio, 1e-4f);
    }

    @Test
    public void theKeysAreLargeEnoughToRead() {
        // A plain key is the best part of a hundred pixels on the sheet
        assertTrue(XrKeyboardArt.UNIT >= 80.0f);
        assertTrue(XrKeyboardArt.PAD_X >= 8.0f && XrKeyboardArt.PAD_Y >= 8.0f);
    }

    @Test
    public void aSheetDrawsEveryKeyWithItsLegends() {
        Recorder r = new Recorder();
        VrKeyLayout de = VrKeyLayout.of(VrKeyLayout.DE);
        XrKeyboardArt.draw(r, de, true, 0, 0);
        // The panel, then a cap per key but the ISO Enter, drawn as a polygon
        int caps = 0;
        for (VrKeyLayout.Key k : de.allKeys()) {
            caps += k.shape == VrKeyLayout.SHAPE_RECT ? 1 : 0;
        }
        assertEquals(1 + caps, r.boxes.size());
        assertEquals(1, r.polygons);
        for (String legend : new String[] { "Ü", "Ö", "Ä", "ß", "@", "€", "µ", "|", "{", "}",
                                            "Strg", "Alt Gr", "Entf", "Pos1", "Num", "DE" }) {
            assertTrue(legend + " printed", r.texts.contains(legend));
        }
    }

    @Test
    public void litAndLockedModifiersAreDrawnApart() {
        VrKeyLayout de = VrKeyLayout.of(VrKeyLayout.DE);
        Recorder plain = new Recorder();
        XrKeyboardArt.draw(plain, de, false, 0, 0);
        Recorder lit = new Recorder();
        XrKeyboardArt.draw(lit, de, false, XrShared.KB_MOD_SHIFT, 0);
        Recorder locked = new Recorder();
        XrKeyboardArt.draw(locked, de, false, XrShared.KB_MOD_SHIFT, XrShared.KB_MOD_SHIFT);
        int litCaps = 0;
        for (int fill : lit.fills) {
            litCaps += fill == XrKeyboardArt.LIT ? 1 : 0;
        }
        // Both Shifts light, and a lock adds a bar on each
        assertEquals(2, litCaps);
        assertEquals(plain.boxes.size(), lit.boxes.size());
        assertEquals(lit.boxes.size() + 2, locked.boxes.size());
    }
}
