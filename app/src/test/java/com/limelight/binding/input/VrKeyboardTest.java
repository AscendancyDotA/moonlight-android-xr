package com.limelight.binding.input;

import com.limelight.binding.video.XrShared;
import com.limelight.nvstream.input.KeyboardPacket;

import org.junit.Test;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

import static org.junit.Assert.assertEquals;

/**
 * The host events the in world keyboard sends: every key as the virtual key
 * of its place on a US keyboard, and the modifiers held down for as long as
 * they are lit, AltGr as the right Alt. The frames are replayed the way the
 * renderer hands them over: the modifiers lit, then a key typed with them,
 * then the modifiers lit after it.
 */
public class VrKeyboardTest {

    private static final int SHIFT = XrShared.KB_MOD_SHIFT;
    private static final int CTRL = XrShared.KB_MOD_CTRL;
    private static final int ALT = XrShared.KB_MOD_ALT;
    private static final int WIN = XrShared.KB_MOD_WIN;
    private static final int ALTGR = XrShared.KB_MOD_ALTGR;

    // Every event as "down A2 m2" or "up 43 m2"
    private static final class Recorder implements VrKeyboard.Sink {
        final List<String> events = new ArrayList<>();

        @Override
        public void key(short keyCode, byte action, byte modifiers) {
            String what = action == KeyboardPacket.KEY_DOWN ? "down" : "up";
            events.add(String.format("%s %02X m%d", what, keyCode, modifiers));
        }
    }

    private static int vk(int code) {
        return XrShared.KB_CODE_VK + code;
    }

    // One press as the renderer reports it: lit before, typed with, lit after
    private static void press(VrKeyboard kb, int code, int mods, int litAfter) {
        kb.hold(mods);
        kb.type(code, mods);
        kb.hold(litAfter);
    }

    // A character typed on a layout the way the keyboard would: its modifier
    // lit one shot, then its key
    private static Recorder typeChar(int layout, String c) {
        int[] stroke = VrKeyLayout.of(layout).strokeFor(c);
        Recorder r = new Recorder();
        VrKeyboard kb = new VrKeyboard(r);
        press(kb, vk(stroke[0]), stroke[1], 0);
        return r;
    }

    @Test
    public void ctrlC() {
        Recorder r = new Recorder();
        VrKeyboard kb = new VrKeyboard(r);
        press(kb, vk('C'), CTRL, 0);
        assertEquals(Arrays.asList("down A2 m2", "down 43 m2", "up 43 m2", "up A2 m0"), r.events);
        assertEquals(0, kb.held());
    }

    @Test
    public void altTab() {
        Recorder r = new Recorder();
        press(new VrKeyboard(r), vk(0x09), ALT, 0);
        assertEquals(Arrays.asList("down A4 m4", "down 09 m4", "up 09 m4", "up A4 m0"), r.events);
    }

    @Test
    public void winD() {
        Recorder r = new Recorder();
        press(new VrKeyboard(r), vk('D'), WIN, 0);
        assertEquals(Arrays.asList("down 5B m8", "down 44 m8", "up 44 m8", "up 5B m0"), r.events);
    }

    @Test
    public void winAloneIsATapOfIt() {
        // Lit and put out again with nothing between, which opens Start
        Recorder r = new Recorder();
        VrKeyboard kb = new VrKeyboard(r);
        kb.hold(WIN);
        kb.hold(0);
        assertEquals(Arrays.asList("down 5B m8", "up 5B m0"), r.events);
    }

    @Test
    public void shiftIsARealShift() {
        // A capital is the letter's key with the left Shift held, not text
        Recorder r = typeChar(VrKeyLayout.US, "A");
        assertEquals(Arrays.asList("down A0 m1", "down 41 m1", "up 41 m1", "up A0 m0"), r.events);
    }

    @Test
    public void ctrlAltDelComesUpTheOtherWay() {
        Recorder r = new Recorder();
        press(new VrKeyboard(r), vk(0x2E), CTRL | ALT, 0);
        assertEquals(Arrays.asList("down A2 m2", "down A4 m6", "down 2E m6", "up 2E m6",
                "up A4 m2", "up A2 m0"), r.events);
    }

    @Test
    public void ctrlShiftT() {
        Recorder r = new Recorder();
        press(new VrKeyboard(r), vk('T'), CTRL | SHIFT, 0);
        assertEquals(Arrays.asList("down A2 m2", "down A0 m3", "down 54 m3", "up 54 m3",
                "up A0 m2", "up A2 m0"), r.events);
    }

    @Test
    public void germanAtIsAltGrQ() {
        // AltGr goes as the right Alt, which a German Windows host reads as
        // AltGr, and the Q key with it types @
        Recorder r = typeChar(VrKeyLayout.DE, "@");
        assertEquals(Arrays.asList("down A5 m4", "down 51 m4", "up 51 m4", "up A5 m0"), r.events);
    }

    @Test
    public void germanEuroIsAltGrE() {
        Recorder r = typeChar(VrKeyLayout.DE, "€");
        assertEquals(Arrays.asList("down A5 m4", "down 45 m4", "up 45 m4", "up A5 m0"), r.events);
    }

    @Test
    public void germanBracesAndBackslashAreAltGrOnTheirKeys() {
        assertEquals("down 37 m4", typeChar(VrKeyLayout.DE, "{").events.get(1));
        assertEquals("down 38 m4", typeChar(VrKeyLayout.DE, "[").events.get(1));
        assertEquals("down 39 m4", typeChar(VrKeyLayout.DE, "]").events.get(1));
        assertEquals("down 30 m4", typeChar(VrKeyLayout.DE, "}").events.get(1));
        assertEquals("down BD m4", typeChar(VrKeyLayout.DE, "\\").events.get(1));
        assertEquals("down DD m4", typeChar(VrKeyLayout.DE, "~").events.get(1));
        assertEquals("down E2 m4", typeChar(VrKeyLayout.DE, "|").events.get(1));
    }

    @Test
    public void germanUmlautsGoAsTheKeysInTheirPlace() {
        // Plain keys, no text: the host's German layout makes them umlauts
        assertEquals(Arrays.asList("down DB m0", "up DB m0"), typeChar(VrKeyLayout.DE, "ü").events);
        assertEquals(Arrays.asList("down BA m0", "up BA m0"), typeChar(VrKeyLayout.DE, "ö").events);
        assertEquals(Arrays.asList("down DE m0", "up DE m0"), typeChar(VrKeyLayout.DE, "ä").events);
        assertEquals(Arrays.asList("down BD m0", "up BD m0"), typeChar(VrKeyLayout.DE, "ß").events);
        assertEquals(Arrays.asList("down A0 m1", "down DB m1", "up DB m1", "up A0 m0"),
                typeChar(VrKeyLayout.DE, "Ü").events);
    }

    @Test
    public void numpadKeysGoAsTheNumpads() {
        Recorder r = new Recorder();
        VrKeyboard kb = new VrKeyboard(r);
        VrKeyLayout de = VrKeyLayout.of(VrKeyLayout.DE);
        for (VrKeyLayout.Key k : de.allKeys()) {
            if (k.numpad && k.vk() >= 0) {
                press(kb, k.code, 0, 0);
            }
        }
        // Print, Scroll Lock, Pause, Num, / * -, 7 8 9 +, 4 5 6, 1 2 3 Enter, 0 and the comma
        List<String> downs = new ArrayList<>();
        for (String e : r.events) {
            if (e.startsWith("down")) {
                downs.add(e.substring(5, 7));
            }
        }
        assertEquals(Arrays.asList("2C", "91", "13", "90", "6F", "6A", "6D", "67", "68", "69",
                "6B", "64", "65", "66", "61", "62", "63", "0D", "60", "6E"), downs);
    }

    @Test
    public void aLockedShiftStaysDownOverSeveralKeys() {
        // Shift locked: lit before, with and after every key, so it goes down
        // once and comes up only when the lock goes out
        Recorder r = new Recorder();
        VrKeyboard kb = new VrKeyboard(r);
        press(kb, vk('A'), SHIFT, SHIFT);
        press(kb, vk('B'), SHIFT, SHIFT);
        kb.hold(0);
        assertEquals(Arrays.asList("down A0 m1", "down 41 m1", "up 41 m1", "down 42 m1",
                "up 42 m1", "up A0 m0"), r.events);
    }

    @Test
    public void aOneShotCtrlOverALockedShiftGoesOutAlone() {
        Recorder r = new Recorder();
        VrKeyboard kb = new VrKeyboard(r);
        kb.hold(SHIFT);
        press(kb, vk(0x09), SHIFT | CTRL, SHIFT);
        assertEquals(Arrays.asList("down A0 m1", "down A2 m3", "down 09 m3", "up 09 m3",
                "up A2 m1"), r.events);
        assertEquals(SHIFT, kb.held());
    }

    @Test
    public void aKeyWithModifiersNotYetDownPutsThemDown() {
        // The key's frame can name a modifier the host has not been told of
        Recorder r = new Recorder();
        VrKeyboard kb = new VrKeyboard(r);
        kb.type(vk('V'), CTRL);
        assertEquals(Arrays.asList("down A2 m2", "down 56 m2", "up 56 m2"), r.events);
        assertEquals(CTRL, kb.held());
    }

    @Test
    public void holdingWhatIsHeldSendsNothing() {
        Recorder r = new Recorder();
        VrKeyboard kb = new VrKeyboard(r);
        kb.hold(CTRL | ALTGR);
        int before = r.events.size();
        kb.hold(CTRL | ALTGR);
        assertEquals(before, r.events.size());
        kb.releaseAll();
        assertEquals(Arrays.asList("down A2 m2", "down A5 m6", "up A5 m2", "up A2 m0"), r.events);
    }

    @Test
    public void codesThatAreNotKeysSendNothing() {
        Recorder r = new Recorder();
        VrKeyboard kb = new VrKeyboard(r);
        kb.type('a', 0);
        kb.type(XrShared.KB_CODE_HIDE, 0);
        kb.type(XrShared.KB_CODE_VK + 0x1FF, 0);
        assertEquals(0, r.events.size());
    }
}
