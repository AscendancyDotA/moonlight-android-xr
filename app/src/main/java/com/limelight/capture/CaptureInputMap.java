package com.limelight.capture;

/**
 * Where a point on our 3D screen lands on the captured app, for the input
 * passthrough. The capture's virtual display is a fixed size and Android
 * fits the captured content into it, letterboxed or pillarboxed and centred;
 * the content is either the whole display or one app's window, whose origin
 * on its display the accessibility service finds among the windows it sees.
 * The crop on our screen is already undone before a point gets here: u and v
 * are on the virtual display's frame as a whole.
 *
 * Plain arithmetic, so the unit tests reach all of it.
 */
public final class CaptureInputMap {

    // A point this far outside the content still counts, clamped onto its
    // edge, so a click on the very rim is not lost to rounding
    static final float EDGE_SLACK_PX = 2.0f;
    // A window within this many pixels of the content's size is taken for it
    static final int SIZE_SLACK_PX = 3;

    private CaptureInputMap() {
    }

    /**
     * A point on the virtual display's frame, u right and v down in 0..1, to
     * a pixel of the captured content, or null where it is on the bars
     * around the content. A content size of 0 (not reported yet) reads as
     * the whole virtual display.
     */
    public static float[] frameToContent(float u, float v, int vdW, int vdH, int contentW,
                                         int contentH) {
        if (vdW <= 0 || vdH <= 0) {
            return null;
        }
        int cw = contentW > 0 ? contentW : vdW;
        int ch = contentH > 0 ? contentH : vdH;
        float scale = Math.min(vdW / (float)cw, vdH / (float)ch);
        float offX = (vdW - cw * scale) * 0.5f;
        float offY = (vdH - ch * scale) * 0.5f;
        float x = (u * vdW - offX) / scale;
        float y = (v * vdH - offY) / scale;
        float slack = EDGE_SLACK_PX / scale;
        if (x < -slack || y < -slack || x > cw + slack || y > ch + slack) {
            return null;
        }
        return new float[] { clamp(x, 0, cw - 1), clamp(y, 0, ch - 1) };
    }

    /** A content pixel to the display, the window's origin added. */
    public static float[] toDisplay(float[] content, int left, int top) {
        return new float[] { content[0] + left, content[1] + top };
    }

    /**
     * Which of the windows, each { left, top, right, bottom } on the display,
     * is the captured content: the one of its size, the largest such if
     * several are. -1 for none, which is right when the whole display is
     * captured, since then the content starts at the display's origin.
     */
    public static int pickWindow(int[][] bounds, int contentW, int contentH) {
        int best = -1;
        int bestArea = -1;
        for (int i = 0; i < bounds.length; i++) {
            int w = bounds[i][2] - bounds[i][0];
            int h = bounds[i][3] - bounds[i][1];
            if (Math.abs(w - contentW) <= SIZE_SLACK_PX && Math.abs(h - contentH) <= SIZE_SLACK_PX
                    && w * h > bestArea) {
                best = i;
                bestArea = w * h;
            }
        }
        return best;
    }

    /**
     * A scroll of so many wheel clicks as a swipe from the point, the way a
     * finger does it: a wheel turned up shows what is above, which a finger
     * does by dragging down. STEP_SHARE of the height a click, at most
     * MAX_CLICKS of them, kept on the display. Returns { x0, y0, x1, y1 }.
     */
    public static float[] swipeFor(int clicks, float x, float y, int displayH) {
        float travel = Math.min(Math.abs(clicks), MAX_CLICKS) * STEP_SHARE * displayH;
        // Wheel up (clicks > 0) shows what is above, which a finger does by
        // dragging down
        float dir = clicks > 0 ? 1.0f : -1.0f;
        float y1 = clamp(y + dir * travel, 1.0f, displayH - 2.0f);
        return new float[] { x, y, x, y1 };
    }

    static final float STEP_SHARE = 0.08f;
    static final int MAX_CLICKS = 5;

    /** Whether a press that moved this far, in display pixels, is a drag rather than a tap. */
    public static boolean isDrag(float dx, float dy, int displayW) {
        float slop = Math.max(8.0f, displayW * 0.012f);
        return dx * dx + dy * dy > slop * slop;
    }

    /**
     * A character typed into a field's text at its selection, or with c 8 a
     * backspace: what the text becomes, and where the cursor goes, as the
     * accessibility service sets them on the focused field. A selection is
     * replaced; a backspace with none deletes the character before the
     * cursor. A selection of -1 (none reported) is the end of the text.
     */
    public static Edit type(CharSequence text, int selStart, int selEnd, char c) {
        String s = text != null ? text.toString() : "";
        int a = selStart < 0 || selStart > s.length() ? s.length() : selStart;
        int b = selEnd < 0 || selEnd > s.length() ? a : selEnd;
        if (b < a) {
            int t = a;
            a = b;
            b = t;
        }
        if (c == 8) {
            if (a == b) {
                if (a == 0) {
                    return new Edit(s, 0);
                }
                // A surrogate pair goes as one character
                int from = a >= 2 && Character.isSurrogatePair(s.charAt(a - 2), s.charAt(a - 1))
                        ? a - 2 : a - 1;
                return new Edit(s.substring(0, from) + s.substring(a), from);
            }
            return new Edit(s.substring(0, a) + s.substring(b), a);
        }
        return new Edit(s.substring(0, a) + c + s.substring(b), a + 1);
    }

    /** A field's new text and cursor. */
    public static final class Edit {
        public final String text;
        public final int cursor;

        Edit(String text, int cursor) {
            this.text = text;
            this.cursor = cursor;
        }
    }

    private static float clamp(float v, float lo, float hi) {
        return v < lo ? lo : v > hi ? hi : v;
    }
}
