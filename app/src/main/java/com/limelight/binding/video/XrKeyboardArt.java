package com.limelight.binding.video;

import com.limelight.binding.input.VrKeyLayout;

import java.util.List;

import static com.limelight.binding.video.XrShared.KB_CODE_ALT;
import static com.limelight.binding.video.XrShared.KB_CODE_ALTGR;
import static com.limelight.binding.video.XrShared.KB_CODE_CTRL;
import static com.limelight.binding.video.XrShared.KB_CODE_NUMPAD;
import static com.limelight.binding.video.XrShared.KB_CODE_SHIFT;
import static com.limelight.binding.video.XrShared.KB_CODE_WIN;
import static com.limelight.binding.video.XrShared.KB_MOD_ALT;
import static com.limelight.binding.video.XrShared.KB_MOD_ALTGR;
import static com.limelight.binding.video.XrShared.KB_MOD_CTRL;
import static com.limelight.binding.video.XrShared.KB_MOD_SHIFT;
import static com.limelight.binding.video.XrShared.KB_MOD_WIN;
import static com.limelight.binding.video.XrShared.KB_TEX_H;
import static com.limelight.binding.video.XrShared.KB_TEX_W;

/**
 * The in world keyboard's art and the rectangles the native side hit tests,
 * both from the one set of numbers so they cannot drift apart. The drawing
 * goes through a {@link Painter}, so the same code draws the sheet on the
 * headset and a picture of it on a desktop.
 * <p>
 * The sheet is laid out for the keyboard with its numpad out. Without it the
 * keys stay where they are and the panel shows only the left part of the
 * sheet, {@link #cropWidth} pixels of it.
 */
public final class XrKeyboardArt {

    /** The few things drawing a sheet needs */
    public interface Painter {
        /** A rounded rectangle filled, then outlined if strokeWidth is over 0 */
        void roundRect(float l, float t, float r, float b, float radius, int fill, int stroke,
                       float strokeWidth);

        /** A closed polygon, x y pairs, with its corners rounded by radius */
        void polygon(float[] xy, float radius, int fill, int stroke, float strokeWidth);

        /**
         * One line of text centred on cy. align -1 puts its left end at x, 0
         * its middle and 1 its right end.
         */
        void text(String s, float x, float cy, float size, int color, int align, boolean bold);

        float textWidth(String s, float size, boolean bold);
    }

    /** One key unit in sheet pixels */
    public static final float UNIT = 86.0f;
    /** The margin round the keys, the same left and right with the numpad out */
    static final float PAD_X = (KB_TEX_W - VrKeyLayout.WIDTH_NUMPAD * UNIT) * 0.5f;
    static final float PAD_Y = (KB_TEX_H - VrKeyLayout.HEIGHT * UNIT) * 0.5f;
    /** The gap between neighbouring caps */
    static final float GAP = 7.0f;
    static final float RADIUS = 10.0f;

    // The look of the other panels: a dark panel and translucent white caps,
    // a lit one white with dark letters. The keys that type nothing sit a
    // shade darker, and AltGr's characters are tinted apart.
    static final int PANEL = 0xF0141416;
    static final int CAP = 0x28FFFFFF;
    static final int CAP_NAMED = 0x1AFFFFFF;
    static final int CAP_EDGE = 0x50FFFFFF;
    static final int LIT = 0xEEFFFFFF;
    static final int LIT_EDGE = 0xFFFFFFFF;
    static final int INK = 0xFFFFFFFF;
    static final int INK_LIT = 0xFF141416;
    static final int INK_ALTGR = 0xFF8FC1FF;

    private XrKeyboardArt() {
    }

    /** How many pixels of the sheet's width the panel shows */
    public static int cropWidth(boolean numpad) {
        int w = Math.round(2.0f * PAD_X + VrKeyLayout.width(numpad) * UNIT);
        return Math.min(w, KB_TEX_W);
    }

    /** A key's cap in sheet pixels, left top right bottom */
    static float[] capBox(VrKeyLayout.Key k) {
        return new float[] {
                PAD_X + k.x * UNIT + GAP * 0.5f,
                PAD_Y + k.y * UNIT + GAP * 0.5f,
                PAD_X + (k.x + k.w) * UNIT - GAP * 0.5f,
                PAD_Y + (k.y + k.h) * UNIT - GAP * 0.5f
        };
    }

    /**
     * Left, top, right and bottom of every key showing as fractions of the
     * panel, in the order {@link VrKeyLayout#keys} gives them, which is the
     * order of {@link #codes}. The gaps between caps are split between the
     * keys either side, so there is nowhere on the keys a press falls through.
     */
    public static float[] keyRects(VrKeyLayout layout, boolean numpad) {
        List<VrKeyLayout.Key> keys = layout.keys(numpad);
        float crop = cropWidth(numpad);
        float[] rects = new float[keys.size() * 4];
        int at = 0;
        for (VrKeyLayout.Key k : keys) {
            rects[at++] = (PAD_X + k.x * UNIT) / crop;
            rects[at++] = (PAD_Y + k.y * UNIT) / KB_TEX_H;
            rects[at++] = (PAD_X + (k.x + k.w) * UNIT) / crop;
            rects[at++] = (PAD_Y + (k.y + k.h) * UNIT) / KB_TEX_H;
        }
        return rects;
    }

    /** The code of every key showing, in the order of {@link #keyRects} */
    public static int[] codes(VrKeyLayout layout, boolean numpad) {
        List<VrKeyLayout.Key> keys = layout.keys(numpad);
        int[] codes = new int[keys.size()];
        for (int i = 0; i < codes.length; i++) {
            codes[i] = keys.get(i).code;
        }
        return codes;
    }

    /** The KB_MOD_ bit a modifier key's code lights, or 0 */
    static int modifierBit(int code) {
        switch (code) {
            case KB_CODE_SHIFT:
                return KB_MOD_SHIFT;
            case KB_CODE_CTRL:
                return KB_MOD_CTRL;
            case KB_CODE_ALT:
                return KB_MOD_ALT;
            case KB_CODE_WIN:
                return KB_MOD_WIN;
            case KB_CODE_ALTGR:
                return KB_MOD_ALTGR;
            default:
                return 0;
        }
    }

    /**
     * One sheet: the panel and every key on it, with the modifiers in mods
     * lit and those in locks marked as locked on, KB_MOD_ bits.
     */
    public static void draw(Painter p, VrKeyLayout layout, boolean numpad, int mods, int locks) {
        float crop = cropWidth(numpad);
        p.roundRect(1.0f, 1.0f, crop - 1.0f, KB_TEX_H - 1.0f, 32.0f, PANEL, 0, 0.0f);

        for (VrKeyLayout.Key k : layout.keys(numpad)) {
            if (k.shape == VrKeyLayout.SHAPE_NONE) {
                continue;
            }
            int bit = modifierBit(k.code);
            boolean lit = (bit != 0 && (mods & bit) != 0) || (k.code == KB_CODE_NUMPAD && numpad);
            boolean locked = bit != 0 && (locks & bit) != 0;
            boolean named = k.name != null;
            int fill = lit ? LIT : named ? CAP_NAMED : CAP;
            int edge = lit ? LIT_EDGE : CAP_EDGE;

            float[] box = capBox(k);
            if (k.shape == VrKeyLayout.SHAPE_ISO_ENTER) {
                // The lip reaches a quarter key further left over the row above
                float lipLeft = box[0] - 0.25f * UNIT;
                float lipBottom = box[1] + UNIT - GAP;
                p.polygon(new float[] { lipLeft, box[1], box[2], box[1], box[2], box[3],
                                        box[0], box[3], box[0], lipBottom, lipLeft, lipBottom },
                          RADIUS, fill, edge, 2.0f);
                drawName(p, k.name, lipLeft, box[1], box[2], lipBottom, lit);
                continue;
            }
            p.roundRect(box[0], box[1], box[2], box[3], RADIUS, fill, edge, 2.0f);

            if (named) {
                drawName(p, k.name, box[0], box[1], box[2], box[3], lit);
            }
            else {
                drawLegends(p, k, box, lit);
            }
            if (locked) {
                // A bar along the bottom says it stays on
                float cx = (box[0] + box[2]) * 0.5f;
                p.roundRect(cx - 14.0f, box[3] - 12.0f, cx + 14.0f, box[3] - 7.0f, 2.5f,
                        INK_LIT, 0, 0.0f);
            }
        }
    }

    // A word in the middle of the cap, as large as fits
    private static void drawName(Painter p, String name, float l, float t, float r, float b,
                                 boolean lit) {
        float size = name.length() <= 1 ? 32.0f : name.length() <= 3 ? 26.0f : 23.0f;
        float room = r - l - 14.0f;
        while (size > 14.0f && p.textWidth(name, size, false) > room) {
            size -= 1.0f;
        }
        p.text(name, (l + r) * 0.5f, (t + b) * 0.5f, size, lit ? INK_LIT : INK, 0, false);
    }

    // A key's characters where a real keyboard prints them: a letter as one
    // capital, otherwise Shift's over the plain one on the left, and AltGr's
    // in the bottom right corner
    private static void drawLegends(Painter p, VrKeyLayout.Key k, float[] box, boolean lit) {
        int ink = lit ? INK_LIT : INK;
        float l = box[0], t = box[1], r = box[2], b = box[3];
        float cx = (l + r) * 0.5f;
        float pad = 12.0f;
        if (k.base == null || k.base.trim().isEmpty()) {
            return;
        }
        if (k.letter) {
            p.text(k.shift, k.altGr != null ? cx - 6.0f : cx, (t + b) * 0.5f, 36.0f, ink, 0,
                   false);
        }
        else if (k.shift == null) {
            p.text(k.base, cx, (t + b) * 0.5f, 34.0f, ink, 0, false);
        }
        else {
            float h = b - t;
            p.text(k.shift, l + pad, t + h * 0.30f, 27.0f, ink, -1, false);
            p.text(k.base, l + pad, t + h * 0.72f, 27.0f, ink, -1, false);
        }
        if (k.altGr != null) {
            float h = b - t;
            p.text(k.altGr, r - pad + 2.0f, t + h * 0.72f, 23.0f, lit ? INK_LIT : INK_ALTGR, 1,
                   false);
        }
    }
}
