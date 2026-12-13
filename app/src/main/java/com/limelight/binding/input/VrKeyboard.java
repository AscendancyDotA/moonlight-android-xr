package com.limelight.binding.input;

import com.limelight.binding.video.XrShared;
import com.limelight.nvstream.input.KeyboardPacket;

/**
 * Turns presses on the in world keyboard into host key events, the way a USB
 * keyboard would send them. Every key goes as the virtual key code of its
 * place on a US keyboard, which the host turns back into a scancode, so the
 * host's own layout picks the character: a German host types ü from the ü
 * key, and dead keys and AltGr work as they do there.
 * <p>
 * Shift, Ctrl, Alt, AltGr and Win are held down on the host for as long as
 * they are lit on the keyboard, so a click or a scroll lands with them too,
 * and anything typed meanwhile also carries them in its modifier byte for
 * hosts that read that instead. AltGr goes as the right Alt key, which a
 * Windows host with a layout that has AltGr reads as AltGr, as it does from a
 * real keyboard.
 */
public final class VrKeyboard {

    /** Where the events go: the connection, or a log. */
    public interface Sink {
        void key(short keyCode, byte action, byte modifiers);
    }

    static final short VK_LSHIFT = 0xA0;
    static final short VK_LCONTROL = 0xA2;
    static final short VK_LMENU = 0xA4;
    static final short VK_RMENU = 0xA5;
    static final short VK_LWIN = 0x5B;

    // In the order they go down, and come back up the other way
    private static final int[] MOD_BITS = { XrShared.KB_MOD_CTRL, XrShared.KB_MOD_SHIFT,
                                            XrShared.KB_MOD_ALT, XrShared.KB_MOD_ALTGR,
                                            XrShared.KB_MOD_WIN };
    private static final short[] MOD_KEYS = { VK_LCONTROL, VK_LSHIFT, VK_LMENU, VK_RMENU,
                                              VK_LWIN };

    private final Sink sink;
    // The modifiers the host has been told are down, KB_MOD_ bits
    private int held;

    public VrKeyboard(Sink sink) {
        this.sink = sink;
    }

    /** The modifiers the host has been told are down, KB_MOD_ bits. */
    public synchronized int held() {
        return held;
    }

    /**
     * The host protocol's modifier byte for KB_MOD_ bits. AltGr is the right
     * Alt key, so it reads as Alt.
     */
    static byte modifierByte(int mods) {
        int b = 0;
        if ((mods & XrShared.KB_MOD_SHIFT) != 0) {
            b |= KeyboardPacket.MODIFIER_SHIFT;
        }
        if ((mods & XrShared.KB_MOD_CTRL) != 0) {
            b |= KeyboardPacket.MODIFIER_CTRL;
        }
        if ((mods & (XrShared.KB_MOD_ALT | XrShared.KB_MOD_ALTGR)) != 0) {
            b |= KeyboardPacket.MODIFIER_ALT;
        }
        if ((mods & XrShared.KB_MOD_WIN) != 0) {
            b |= KeyboardPacket.MODIFIER_META;
        }
        return (byte)b;
    }

    /**
     * A key typed on the keyboard, a virtual key code over KB_CODE_VK, with
     * the modifiers lit as it was pressed. They are put down first if the
     * host has not been told yet, and left down: the keyboard says when they
     * go out. Anything else is not a key and sends nothing.
     */
    public synchronized void type(int code, int mods) {
        if (code < XrShared.KB_CODE_VK || code > XrShared.KB_CODE_VK + 0xFF) {
            return;
        }
        hold(held | mods);
        byte modifiers = modifierByte(held);
        short vk = (short)(code - XrShared.KB_CODE_VK);
        sink.key(vk, KeyboardPacket.KEY_DOWN, modifiers);
        sink.key(vk, KeyboardPacket.KEY_UP, modifiers);
    }

    /**
     * The modifiers lit on the keyboard now. Whatever has just lit goes down
     * on the host and whatever has gone out comes back up.
     */
    public synchronized void hold(int mods) {
        for (int i = 0; i < MOD_BITS.length; i++) {
            int bit = MOD_BITS[i];
            if ((mods & bit) != 0 && (held & bit) == 0) {
                held |= bit;
                sink.key(MOD_KEYS[i], KeyboardPacket.KEY_DOWN, modifierByte(held));
            }
        }
        for (int i = MOD_BITS.length - 1; i >= 0; i--) {
            int bit = MOD_BITS[i];
            if ((mods & bit) == 0 && (held & bit) != 0) {
                held &= ~bit;
                sink.key(MOD_KEYS[i], KeyboardPacket.KEY_UP, modifierByte(held));
            }
        }
    }

    /** Lets go of anything still held, as the stream ends. */
    public synchronized void releaseAll() {
        hold(0);
    }
}
