package com.limelight.binding.input;

import com.limelight.binding.video.XrShared;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import java.util.Locale;

/**
 * The in world keyboard's keys: where each one sits, in key units from the
 * top left of the keys, what it sends and what is printed on it, for a
 * German ISO and a US ANSI keyboard.
 * <p>
 * Every key that types sends the Windows virtual key code of the key at the
 * same place on a US keyboard, whatever is printed on it. That is how the
 * host protocol carries a key: the host turns the code back into the
 * scancode, and its own layout decides the character, exactly as it does for
 * a USB keyboard. So the German ü key sends VK_OEM_4, the code of the US [
 * key in the same place, and a German host types ü. What is printed here
 * only has to match the host's layout, which is why there is one for each.
 */
public final class VrKeyLayout {

    public static final int DE = XrShared.KB_LAYOUT_DE;
    public static final int US = XrShared.KB_LAYOUT_US;

    /** The rows, top down, as the y of their top edge. The F row stands apart. */
    static final float ROW_F = 0.0f;
    static final float ROW_GAP = 0.4f;
    static final float[] ROW_Y = { ROW_F, 1.0f + ROW_GAP, 2.0f + ROW_GAP, 3.0f + ROW_GAP,
                                   4.0f + ROW_GAP, 5.0f + ROW_GAP };
    /** The whole height in key units */
    public static final float HEIGHT = 6.0f + ROW_GAP;
    /** Where the editing keys and the numpad start, and where each ends */
    static final float NAV_X = 15.0f + ROW_GAP;
    static final float NUM_X = NAV_X + 3.0f + ROW_GAP;
    /** The width in key units, without and with the numpad */
    public static final float WIDTH_MAIN = NAV_X + 3.0f;
    public static final float WIDTH_NUMPAD = NUM_X + 4.0f;

    /** A key drawn as a plain rounded rectangle */
    public static final int SHAPE_RECT = 0;
    /** The tall ISO Enter, drawn with its lip over the row above */
    public static final int SHAPE_ISO_ENTER = 1;
    /** No art of its own: the ISO Enter's lip, which only widens where it is hit */
    public static final int SHAPE_NONE = 2;

    /** One key */
    public static final class Key {
        public final float x, y, w, h;
        /** KB_CODE_VK plus the virtual key, or one of the KB_CODE_ keys */
        public final int code;
        /** What it types alone, with Shift and with AltGr, or null */
        public final String base, shift, altGr;
        /** The word on a key that types no character, or null */
        public final String name;
        /** One capital on the cap, typing the small letter without Shift */
        public final boolean letter;
        /** Part of the numpad, there only while it is out */
        public final boolean numpad;
        public final int shape;

        Key(float x, float y, float w, float h, int code, String base, String shift,
            String altGr, String name, boolean letter, boolean numpad, int shape) {
            this.x = x;
            this.y = y;
            this.w = w;
            this.h = h;
            this.code = code;
            this.base = base;
            this.shift = shift;
            this.altGr = altGr;
            this.name = name;
            this.letter = letter;
            this.numpad = numpad;
            this.shape = shape;
        }

        /** The virtual key it sends, or -1 for the keys that change the keyboard */
        public int vk() {
            return code >= XrShared.KB_CODE_VK ? code - XrShared.KB_CODE_VK : -1;
        }

        @Override
        public String toString() {
            return name != null ? name : base;
        }
    }

    // Virtual keys, as on a US keyboard
    static final int VK_BACK = 0x08, VK_TAB = 0x09, VK_RETURN = 0x0D, VK_PAUSE = 0x13,
            VK_CAPITAL = 0x14, VK_ESCAPE = 0x1B, VK_SPACE = 0x20, VK_PRIOR = 0x21,
            VK_NEXT = 0x22, VK_END = 0x23, VK_HOME = 0x24, VK_LEFT = 0x25, VK_UP = 0x26,
            VK_RIGHT = 0x27, VK_DOWN = 0x28, VK_SNAPSHOT = 0x2C, VK_INSERT = 0x2D,
            VK_DELETE = 0x2E, VK_APPS = 0x5D, VK_NUMPAD0 = 0x60, VK_MULTIPLY = 0x6A,
            VK_ADD = 0x6B, VK_SUBTRACT = 0x6D, VK_DECIMAL = 0x6E, VK_DIVIDE = 0x6F,
            VK_F1 = 0x70, VK_NUMLOCK = 0x90, VK_SCROLL = 0x91, VK_OEM_1 = 0xBA,
            VK_OEM_PLUS = 0xBB, VK_OEM_COMMA = 0xBC, VK_OEM_MINUS = 0xBD,
            VK_OEM_PERIOD = 0xBE, VK_OEM_2 = 0xBF, VK_OEM_3 = 0xC0, VK_OEM_4 = 0xDB,
            VK_OEM_5 = 0xDC, VK_OEM_6 = 0xDD, VK_OEM_7 = 0xDE, VK_OEM_102 = 0xE2;

    // The letters of each letter row by their place, which is what they send
    private static final String ROW_Q = "QWERTYUIOP";
    private static final String ROW_A = "ASDFGHJKL";
    private static final String ROW_Z = "ZXCVBNM";

    private final int layout;
    private final List<Key> keys;

    private VrKeyLayout(int layout, List<Key> keys) {
        this.layout = layout;
        this.keys = Collections.unmodifiableList(keys);
    }

    private static final VrKeyLayout[] LAYOUTS = { build(DE), build(US) };

    /** The layout for a KB_LAYOUT_ value, German for one it does not know */
    public static VrKeyLayout of(int layout) {
        return layout == US ? LAYOUTS[US] : LAYOUTS[DE];
    }

    /** The layout to start with where none has been chosen: German for German speakers */
    public static int defaultFor(Locale locale) {
        return locale != null && "de".equals(locale.getLanguage()) ? DE : US;
    }

    public int layout() {
        return layout;
    }

    /** Every key, numpad included, in the order the native side numbers them */
    public List<Key> allKeys() {
        return keys;
    }

    /** The keys showing, with or without the numpad */
    public List<Key> keys(boolean numpad) {
        if (numpad) {
            return keys;
        }
        List<Key> main = new ArrayList<>();
        for (Key k : keys) {
            if (!k.numpad) {
                main.add(k);
            }
        }
        return main;
    }

    public static float width(boolean numpad) {
        return numpad ? WIDTH_NUMPAD : WIDTH_MAIN;
    }

    /** The first key sending this virtual key, or null */
    public Key keyFor(int vk) {
        for (Key k : keys) {
            if (k.vk() == vk) {
                return k;
            }
        }
        return null;
    }

    /**
     * The key and modifiers, KB_MOD_ bits, that type this character on a host
     * set to this layout, as { virtual key, modifiers }, or null where no key
     * here types it. The main block is searched before the numpad.
     */
    public int[] strokeFor(String c) {
        for (Key k : keys) {
            if (k.vk() < 0) {
                continue;
            }
            if (c.equals(k.base)) {
                return new int[] { k.vk(), 0 };
            }
            if (c.equals(k.shift)) {
                return new int[] { k.vk(), XrShared.KB_MOD_SHIFT };
            }
            if (c.equals(k.altGr)) {
                return new int[] { k.vk(), XrShared.KB_MOD_ALTGR };
            }
        }
        return null;
    }

    /**
     * What a key typed with these modifiers, KB_MOD_ bits, writes on a host
     * set to this layout, for the report sheet, which types here rather than
     * on the host. Backspace, Tab and Enter come back as their control codes.
     * 0 for a key that writes nothing, or with Ctrl, Alt or Win held.
     */
    public char charFor(int code, int mods) {
        if (code < XrShared.KB_CODE_VK) {
            return 0;
        }
        int vk = code - XrShared.KB_CODE_VK;
        switch (vk) {
            case VK_BACK:
                return 8;
            case VK_TAB:
                return 9;
            case VK_RETURN:
                return 13;
            case VK_SPACE:
                return ' ';
            default:
                break;
        }
        boolean altGr = (mods & XrShared.KB_MOD_ALTGR) != 0
                || (mods & (XrShared.KB_MOD_CTRL | XrShared.KB_MOD_ALT))
                        == (XrShared.KB_MOD_CTRL | XrShared.KB_MOD_ALT);
        if (!altGr && (mods & (XrShared.KB_MOD_CTRL | XrShared.KB_MOD_ALT
                | XrShared.KB_MOD_WIN)) != 0) {
            return 0;
        }
        Key k = keyFor(vk);
        if (k == null) {
            return 0;
        }
        String s;
        if (altGr) {
            s = k.altGr;
        }
        else if ((mods & XrShared.KB_MOD_SHIFT) != 0) {
            s = k.shift != null ? k.shift : k.base;
        }
        else {
            s = k.base;
        }
        return s != null && s.length() == 1 ? s.charAt(0) : 0;
    }

    // ---- The two layouts ----

    private static final class Builder {
        final List<Key> keys = new ArrayList<>();
        final boolean de;
        float x;
        float y;
        boolean numpad;

        Builder(boolean de) {
            this.de = de;
        }

        void row(float rowY, float startX) {
            y = rowY;
            x = startX;
        }

        void gap(float w) {
            x += w;
        }

        // A key that types characters
        void chars(float w, int vk, String base, String shift, String altGr) {
            keys.add(new Key(x, y, w, 1.0f, XrShared.KB_CODE_VK + vk, base, shift, altGr,
                    null, false, numpad, SHAPE_RECT));
            x += w;
        }

        // A letter that is not one of A to Z, drawn as its capital like them
        void umlaut(int vk, String base, String shift) {
            keys.add(new Key(x, y, 1.0f, 1.0f, XrShared.KB_CODE_VK + vk, base, shift, null, null,
                    true, numpad, SHAPE_RECT));
            x += 1.0f;
        }

        // A key named by a word, the German or the US one
        void named(float w, int code, String deName, String usName) {
            namedTall(w, 1.0f, code, deName, usName);
        }

        void namedTall(float w, float h, int code, String deName, String usName) {
            keys.add(new Key(x, y, w, h, code, null, null, null, de ? deName : usName, false,
                    numpad, SHAPE_RECT));
            x += w;
        }

        void vkNamed(float w, int vk, String deName, String usName) {
            named(w, XrShared.KB_CODE_VK + vk, deName, usName);
        }

        void add(Key k) {
            keys.add(k);
        }
    }

    private static VrKeyLayout build(int layout) {
        boolean de = layout == DE;
        Builder b = new Builder(de);

        // The F row: Esc, F1 to F12 in threes of four, and over the editing
        // keys the keyboard's own: the layout, the numpad and hide
        b.row(ROW_Y[0], 0.0f);
        b.vkNamed(1.0f, VK_ESCAPE, "Esc", "Esc");
        b.gap(1.0f);
        for (int f = 0; f < 12; f++) {
            b.vkNamed(1.0f, VK_F1 + f, "F" + (f + 1), "F" + (f + 1));
            if (f == 3 || f == 7) {
                b.gap(0.5f);
            }
        }
        b.row(ROW_Y[0], NAV_X);
        b.named(1.0f, XrShared.KB_CODE_LAYOUT, "DE", "US");
        b.named(1.0f, XrShared.KB_CODE_NUMPAD, "123", "123");
        b.named(1.0f, XrShared.KB_CODE_HIDE, "Ausbl.", "Hide");

        // The number row
        b.row(ROW_Y[1], 0.0f);
        if (de) {
            b.chars(1.0f, VK_OEM_3, "^", "°", null);
            String[] shifted = { "!", "\"", "§", "$", "%", "&", "/", "(", ")", "=" };
            String[] altGr = { null, "²", "³", null, null, null, "{", "[", "]", "}" };
            for (int i = 0; i < 10; i++) {
                int digit = (i + 1) % 10;
                b.chars(1.0f, '0' + digit, String.valueOf(digit), shifted[i], altGr[i]);
            }
            b.chars(1.0f, VK_OEM_MINUS, "ß", "?", "\\");
            b.chars(1.0f, VK_OEM_PLUS, "´", "`", null);
        }
        else {
            b.chars(1.0f, VK_OEM_3, "`", "~", null);
            String[] shifted = { "!", "@", "#", "$", "%", "^", "&", "*", "(", ")" };
            for (int i = 0; i < 10; i++) {
                int digit = (i + 1) % 10;
                b.chars(1.0f, '0' + digit, String.valueOf(digit), shifted[i], null);
            }
            b.chars(1.0f, VK_OEM_MINUS, "-", "_", null);
            b.chars(1.0f, VK_OEM_PLUS, "=", "+", null);
        }
        b.vkNamed(2.0f, VK_BACK, "Rücktaste", "Backspace");

        // Tab and the Q row. German swaps Y and Z by name, not by place.
        b.row(ROW_Y[2], 0.0f);
        b.vkNamed(1.5f, VK_TAB, "Tab", "Tab");
        for (int i = 0; i < ROW_Q.length(); i++) {
            char place = ROW_Q.charAt(i);
            char printed = de && place == 'Y' ? 'Z' : place;
            String altGr = de && place == 'Q' ? "@" : de && place == 'E' ? "€" : null;
            letterAt(b, place, printed, altGr);
        }
        if (de) {
            b.umlaut(VK_OEM_4, "ü", "Ü");
            b.chars(1.0f, VK_OEM_6, "+", "*", "~");
            // The tall ISO Enter, the lip over this row and the body down
            // through the next, hit as two keys sending the same
            b.add(new Key(13.5f, ROW_Y[2], 0.25f, 1.0f, XrShared.KB_CODE_VK + VK_RETURN, null,
                    null, null, "Enter", false, false, SHAPE_NONE));
            b.add(new Key(13.75f, ROW_Y[2], 1.25f, 2.0f, XrShared.KB_CODE_VK + VK_RETURN, null,
                    null, null, "Enter", false, false, SHAPE_ISO_ENTER));
        }
        else {
            b.chars(1.0f, VK_OEM_4, "[", "{", null);
            b.chars(1.0f, VK_OEM_6, "]", "}", null);
            b.chars(1.5f, VK_OEM_5, "\\", "|", null);
        }

        // Caps and the A row
        b.row(ROW_Y[3], 0.0f);
        b.vkNamed(1.75f, VK_CAPITAL, "Feststell", "Caps Lock");
        for (int i = 0; i < ROW_A.length(); i++) {
            char place = ROW_A.charAt(i);
            letterAt(b, place, place, null);
        }
        if (de) {
            b.umlaut(VK_OEM_1, "ö", "Ö");
            b.umlaut(VK_OEM_7, "ä", "Ä");
            // The ISO key left of Enter, where US has its backslash's scancode
            b.chars(1.0f, VK_OEM_5, "#", "'", null);
        }
        else {
            b.chars(1.0f, VK_OEM_1, ";", ":", null);
            b.chars(1.0f, VK_OEM_7, "'", "\"", null);
            b.vkNamed(2.25f, VK_RETURN, "Enter", "Enter");
        }

        // Shift and the Z row. ISO has the extra key by the left Shift.
        b.row(ROW_Y[4], 0.0f);
        if (de) {
            b.named(1.25f, XrShared.KB_CODE_SHIFT, "Shift", "Shift");
            b.chars(1.0f, VK_OEM_102, "<", ">", "|");
        }
        else {
            b.named(2.25f, XrShared.KB_CODE_SHIFT, "Shift", "Shift");
        }
        for (int i = 0; i < ROW_Z.length(); i++) {
            char place = ROW_Z.charAt(i);
            char printed = de && place == 'Z' ? 'Y' : place;
            letterAt(b, place, printed, de && place == 'M' ? "µ" : null);
        }
        if (de) {
            b.chars(1.0f, VK_OEM_COMMA, ",", ";", null);
            b.chars(1.0f, VK_OEM_PERIOD, ".", ":", null);
            b.chars(1.0f, VK_OEM_2, "-", "_", null);
        }
        else {
            b.chars(1.0f, VK_OEM_COMMA, ",", "<", null);
            b.chars(1.0f, VK_OEM_PERIOD, ".", ">", null);
            b.chars(1.0f, VK_OEM_2, "/", "?", null);
        }
        b.named(2.75f, XrShared.KB_CODE_SHIFT, "Shift", "Shift");

        // The bottom row. On a US host the right Alt is only Alt, but it is
        // the same key, sent the same way.
        b.row(ROW_Y[5], 0.0f);
        b.named(1.25f, XrShared.KB_CODE_CTRL, "Strg", "Ctrl");
        b.named(1.25f, XrShared.KB_CODE_WIN, "Win", "Win");
        b.named(1.25f, XrShared.KB_CODE_ALT, "Alt", "Alt");
        b.chars(6.25f, VK_SPACE, " ", " ", null);
        b.named(1.25f, XrShared.KB_CODE_ALTGR, "Alt Gr", "Alt");
        b.named(1.25f, XrShared.KB_CODE_WIN, "Win", "Win");
        b.vkNamed(1.25f, VK_APPS, "Menü", "Menu");
        b.named(1.25f, XrShared.KB_CODE_CTRL, "Strg", "Ctrl");

        // The editing keys and the arrows
        b.row(ROW_Y[1], NAV_X);
        b.vkNamed(1.0f, VK_INSERT, "Einfg", "Ins");
        b.vkNamed(1.0f, VK_HOME, "Pos1", "Home");
        b.vkNamed(1.0f, VK_PRIOR, "Bild\u2191", "PgUp");
        b.row(ROW_Y[2], NAV_X);
        b.vkNamed(1.0f, VK_DELETE, "Entf", "Del");
        b.vkNamed(1.0f, VK_END, "Ende", "End");
        b.vkNamed(1.0f, VK_NEXT, "Bild\u2193", "PgDn");
        b.row(ROW_Y[4], NAV_X + 1.0f);
        b.vkNamed(1.0f, VK_UP, "\u2191", "\u2191");
        b.row(ROW_Y[5], NAV_X);
        b.vkNamed(1.0f, VK_LEFT, "\u2190", "\u2190");
        b.vkNamed(1.0f, VK_DOWN, "\u2193", "\u2193");
        b.vkNamed(1.0f, VK_RIGHT, "\u2192", "\u2192");

        // The numpad, with Print, Scroll Lock and Pause over it
        b.numpad = true;
        b.row(ROW_Y[0], NUM_X);
        b.vkNamed(1.0f, VK_SNAPSHOT, "Druck", "PrtSc");
        b.vkNamed(1.0f, VK_SCROLL, "Rollen", "ScrLk");
        b.vkNamed(1.0f, VK_PAUSE, "Pause", "Pause");
        b.row(ROW_Y[1], NUM_X);
        b.vkNamed(1.0f, VK_NUMLOCK, "Num", "Num");
        b.chars(1.0f, VK_DIVIDE, "/", null, null);
        b.chars(1.0f, VK_MULTIPLY, "*", null, null);
        b.chars(1.0f, VK_SUBTRACT, "-", null, null);
        b.row(ROW_Y[2], NUM_X);
        numpadDigits(b, 7);
        b.add(new Key(NUM_X + 3.0f, ROW_Y[2], 1.0f, 2.0f, XrShared.KB_CODE_VK + VK_ADD, "+",
                null, null, null, false, true, SHAPE_RECT));
        b.row(ROW_Y[3], NUM_X);
        numpadDigits(b, 4);
        b.row(ROW_Y[4], NUM_X);
        numpadDigits(b, 1);
        b.namedTall(1.0f, 2.0f, XrShared.KB_CODE_VK + VK_RETURN, "Enter", "Enter");
        b.row(ROW_Y[5], NUM_X);
        b.chars(2.0f, VK_NUMPAD0, "0", null, null);
        b.chars(1.0f, VK_DECIMAL, de ? "," : ".", null, null);

        return new VrKeyLayout(layout, b.keys);
    }

    private static void letterAt(Builder b, char place, char printed, String altGr) {
        b.keys.add(new Key(b.x, b.y, 1.0f, 1.0f, XrShared.KB_CODE_VK + place,
                String.valueOf(Character.toLowerCase(printed)), String.valueOf(printed), altGr,
                null, true, b.numpad, SHAPE_RECT));
        b.x += 1.0f;
    }

    private static void numpadDigits(Builder b, int first) {
        for (int d = first; d < first + 3; d++) {
            b.chars(1.0f, VK_NUMPAD0 + d, String.valueOf(d), null, null);
        }
    }
}
