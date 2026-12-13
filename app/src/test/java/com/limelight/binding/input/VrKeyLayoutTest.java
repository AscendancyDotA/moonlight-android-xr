package com.limelight.binding.input;

import com.limelight.binding.video.XrShared;

import org.junit.Test;

import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

/**
 * The keyboard's two layouts: every character to the key and modifiers that
 * type it on a host set to that layout, every key sending the virtual key of
 * its place on a US keyboard, and the keys laid out without gaps or overlaps.
 */
public class VrKeyLayoutTest {

    private static final int SHIFT = XrShared.KB_MOD_SHIFT;
    private static final int ALTGR = XrShared.KB_MOD_ALTGR;

    private static final VrKeyLayout DE = VrKeyLayout.of(VrKeyLayout.DE);
    private static final VrKeyLayout US = VrKeyLayout.of(VrKeyLayout.US);

    // { character, virtual key, modifiers } on a German keyboard, every
    // character printed on it
    private static final Object[][] GERMAN = {
            { "^", 0xC0, 0 }, { "°", 0xC0, SHIFT },
            { "1", 0x31, 0 }, { "!", 0x31, SHIFT },
            { "2", 0x32, 0 }, { "\"", 0x32, SHIFT }, { "²", 0x32, ALTGR },
            { "3", 0x33, 0 }, { "§", 0x33, SHIFT }, { "³", 0x33, ALTGR },
            { "4", 0x34, 0 }, { "$", 0x34, SHIFT },
            { "5", 0x35, 0 }, { "%", 0x35, SHIFT },
            { "6", 0x36, 0 }, { "&", 0x36, SHIFT },
            { "7", 0x37, 0 }, { "/", 0x37, SHIFT }, { "{", 0x37, ALTGR },
            { "8", 0x38, 0 }, { "(", 0x38, SHIFT }, { "[", 0x38, ALTGR },
            { "9", 0x39, 0 }, { ")", 0x39, SHIFT }, { "]", 0x39, ALTGR },
            { "0", 0x30, 0 }, { "=", 0x30, SHIFT }, { "}", 0x30, ALTGR },
            { "ß", 0xBD, 0 }, { "?", 0xBD, SHIFT }, { "\\", 0xBD, ALTGR },
            { "´", 0xBB, 0 }, { "`", 0xBB, SHIFT },
            { "q", 0x51, 0 }, { "Q", 0x51, SHIFT }, { "@", 0x51, ALTGR },
            { "e", 0x45, 0 }, { "€", 0x45, ALTGR },
            // Z where a US keyboard has Y, and Y where it has Z
            { "z", 0x59, 0 }, { "Z", 0x59, SHIFT },
            { "y", 0x5A, 0 }, { "Y", 0x5A, SHIFT },
            { "ü", 0xDB, 0 }, { "Ü", 0xDB, SHIFT },
            { "+", 0xDD, 0 }, { "*", 0xDD, SHIFT }, { "~", 0xDD, ALTGR },
            { "ö", 0xBA, 0 }, { "Ö", 0xBA, SHIFT },
            { "ä", 0xDE, 0 }, { "Ä", 0xDE, SHIFT },
            { "#", 0xDC, 0 }, { "'", 0xDC, SHIFT },
            { "<", 0xE2, 0 }, { ">", 0xE2, SHIFT }, { "|", 0xE2, ALTGR },
            { "m", 0x4D, 0 }, { "µ", 0x4D, ALTGR },
            { ",", 0xBC, 0 }, { ";", 0xBC, SHIFT },
            { ".", 0xBE, 0 }, { ":", 0xBE, SHIFT },
            { "-", 0xBF, 0 }, { "_", 0xBF, SHIFT },
            { " ", 0x20, 0 },
    };

    private static final Object[][] AMERICAN = {
            { "`", 0xC0, 0 }, { "~", 0xC0, SHIFT },
            { "1", 0x31, 0 }, { "!", 0x31, SHIFT },
            { "2", 0x32, 0 }, { "@", 0x32, SHIFT },
            { "3", 0x33, 0 }, { "#", 0x33, SHIFT },
            { "6", 0x36, 0 }, { "^", 0x36, SHIFT },
            { "8", 0x38, 0 }, { "*", 0x38, SHIFT },
            { "0", 0x30, 0 }, { ")", 0x30, SHIFT },
            { "-", 0xBD, 0 }, { "_", 0xBD, SHIFT },
            { "=", 0xBB, 0 }, { "+", 0xBB, SHIFT },
            { "y", 0x59, 0 }, { "z", 0x5A, 0 }, { "Q", 0x51, SHIFT },
            { "[", 0xDB, 0 }, { "{", 0xDB, SHIFT },
            { "]", 0xDD, 0 }, { "}", 0xDD, SHIFT },
            { "\\", 0xDC, 0 }, { "|", 0xDC, SHIFT },
            { ";", 0xBA, 0 }, { ":", 0xBA, SHIFT },
            { "'", 0xDE, 0 }, { "\"", 0xDE, SHIFT },
            { ",", 0xBC, 0 }, { "<", 0xBC, SHIFT },
            { ".", 0xBE, 0 }, { ">", 0xBE, SHIFT },
            { "/", 0xBF, 0 }, { "?", 0xBF, SHIFT },
    };

    private static void checkStrokes(VrKeyLayout layout, Object[][] table) {
        for (Object[] row : table) {
            String c = (String) row[0];
            int[] stroke = layout.strokeFor(c);
            assertNotNull("no key types " + c, stroke);
            assertArrayEquals("for " + c, new int[] { (Integer) row[1], (Integer) row[2] }, stroke);
            // And back again, the way the report sheet reads a key
            assertEquals("back from " + c, c.charAt(0),
                    layout.charFor(XrShared.KB_CODE_VK + stroke[0], stroke[1]));
        }
    }

    @Test
    public void germanCharactersComeFromTheirKeys() {
        checkStrokes(DE, GERMAN);
        // Every letter is its own place but Y and Z
        for (char c = 'a'; c <= 'z'; c++) {
            int[] stroke = DE.strokeFor(String.valueOf(c));
            int place = c == 'y' ? 'Z' : c == 'z' ? 'Y' : Character.toUpperCase(c);
            assertArrayEquals(String.valueOf(c), new int[] { place, 0 }, stroke);
        }
    }

    @Test
    public void americanCharactersComeFromTheirKeys() {
        checkStrokes(US, AMERICAN);
        for (char c = 'a'; c <= 'z'; c++) {
            assertArrayEquals(new int[] { Character.toUpperCase(c), 0 },
                    US.strokeFor(String.valueOf(c)));
        }
        // Nothing on a US keyboard types an umlaut or the AltGr characters
        assertNull(US.strokeFor("ü"));
        assertNull(US.strokeFor("€"));
    }

    @Test
    public void ctrlAltIsAltGrForTheReportSheet() {
        assertEquals('@', DE.charFor(XrShared.KB_CODE_VK + 'Q',
                XrShared.KB_MOD_CTRL | XrShared.KB_MOD_ALT));
        // Ctrl alone writes nothing
        assertEquals(0, DE.charFor(XrShared.KB_CODE_VK + 'Q', XrShared.KB_MOD_CTRL));
        assertEquals(8, DE.charFor(XrShared.KB_CODE_VK + 0x08, 0));
        assertEquals(13, DE.charFor(XrShared.KB_CODE_VK + 0x0D, SHIFT));
        assertEquals(',', DE.charFor(XrShared.KB_CODE_VK + 0x6E, 0));
        assertEquals('.', US.charFor(XrShared.KB_CODE_VK + 0x6E, 0));
        assertEquals(0, DE.charFor(XrShared.KB_CODE_HIDE, 0));
    }

    @Test
    public void everyKeyHasAWayToBeHit() {
        for (VrKeyLayout layout : new VrKeyLayout[] { DE, US }) {
            Set<Integer> vks = new HashSet<>();
            for (VrKeyLayout.Key k : layout.allKeys()) {
                assertTrue(k + " has a code", k.code != 0);
                assertTrue(k + " has something on it",
                        k.name != null || k.base != null || k.shape == VrKeyLayout.SHAPE_NONE);
                if (k.vk() >= 0) {
                    assertTrue(k.vk() <= 0xFF);
                    vks.add(k.vk());
                }
            }
            // The editing keys, the arrows, the F keys and Esc
            for (int vk : new int[] { 0x1B, 0x2D, 0x2E, 0x24, 0x23, 0x21, 0x22, 0x25, 0x26, 0x27,
                                      0x28, 0x08, 0x09, 0x0D, 0x14, 0x20, 0x5D }) {
                assertTrue(Integer.toHexString(vk), vks.contains(vk));
            }
            for (int f = 0; f < 12; f++) {
                assertTrue(vks.contains(0x70 + f));
            }
            for (int d = 0; d < 10; d++) {
                assertTrue(vks.contains(0x60 + d));
            }
            // Both shifts, both Ctrls and both Wins, Alt, AltGr, numpad, layout, hide
            assertEquals(2, count(layout, XrShared.KB_CODE_SHIFT));
            assertEquals(2, count(layout, XrShared.KB_CODE_CTRL));
            assertEquals(2, count(layout, XrShared.KB_CODE_WIN));
            assertEquals(1, count(layout, XrShared.KB_CODE_ALT));
            assertEquals(1, count(layout, XrShared.KB_CODE_ALTGR));
            assertEquals(1, count(layout, XrShared.KB_CODE_NUMPAD));
            assertEquals(1, count(layout, XrShared.KB_CODE_LAYOUT));
            assertEquals(1, count(layout, XrShared.KB_CODE_HIDE));
        }
        // ISO has the key by the left Shift, ANSI does not
        assertNotNull(DE.keyFor(0xE2));
        assertNull(US.keyFor(0xE2));
    }

    private static int count(VrKeyLayout layout, int code) {
        int n = 0;
        for (VrKeyLayout.Key k : layout.allKeys()) {
            n += k.code == code ? 1 : 0;
        }
        return n;
    }

    @Test
    public void keysNeitherOverlapNorStrayOutside() {
        for (VrKeyLayout layout : new VrKeyLayout[] { DE, US }) {
            for (boolean numpad : new boolean[] { false, true }) {
                List<VrKeyLayout.Key> keys = layout.keys(numpad);
                float width = VrKeyLayout.width(numpad);
                for (int i = 0; i < keys.size(); i++) {
                    VrKeyLayout.Key a = keys.get(i);
                    assertTrue(a + " inside", a.x >= 0 && a.y >= 0
                            && a.x + a.w <= width + 1e-4f && a.y + a.h <= VrKeyLayout.HEIGHT + 1e-4f);
                    for (int j = i + 1; j < keys.size(); j++) {
                        VrKeyLayout.Key b = keys.get(j);
                        boolean apart = a.x + a.w <= b.x + 1e-4f || b.x + b.w <= a.x + 1e-4f
                                || a.y + a.h <= b.y + 1e-4f || b.y + b.h <= a.y + 1e-4f;
                        assertTrue(a + " and " + b + " overlap", apart);
                    }
                }
                if (!numpad) {
                    for (VrKeyLayout.Key k : keys) {
                        assertFalse(k.numpad);
                    }
                }
            }
        }
    }

    @Test
    public void everyRowOfTheMainBlockIsFifteenKeysWide() {
        for (VrKeyLayout layout : new VrKeyLayout[] { DE, US }) {
            for (int row = 1; row <= 5; row++) {
                float y = VrKeyLayout.ROW_Y[row];
                float right = 0;
                float covered = 0;
                for (VrKeyLayout.Key k : layout.keys(false)) {
                    if (k.x < 15.0f && k.y <= y + 1e-4f && k.y + k.h > y + 1e-4f) {
                        right = Math.max(right, k.x + k.w);
                        covered += k.w;
                    }
                }
                assertEquals("row " + row, 15.0f, right, 1e-4f);
                assertEquals("row " + row + " has no holes", 15.0f, covered, 1e-4f);
            }
        }
    }

    @Test
    public void germanSpeakersStartOnTheGermanLayout() {
        assertEquals(VrKeyLayout.DE, VrKeyLayout.defaultFor(Locale.GERMANY));
        assertEquals(VrKeyLayout.DE, VrKeyLayout.defaultFor(Locale.forLanguageTag("de-AT")));
        assertEquals(VrKeyLayout.US, VrKeyLayout.defaultFor(Locale.US));
        assertEquals(VrKeyLayout.US, VrKeyLayout.defaultFor(null));
        assertEquals(VrKeyLayout.DE, VrKeyLayout.of(99).layout());
    }
}
