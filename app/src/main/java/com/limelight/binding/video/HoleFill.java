package com.limelight.binding.video;

import static com.limelight.binding.video.XrShared.*;

import java.util.Locale;

/**
 * The edge work around the warp, after iw3 (nunif, MIT): what fills the gap
 * the warp opens beside a near edge, Off, Fill (the background's edge carried
 * across, iw3's forward fill) or Inpaint (iw3's light masked inpainting done
 * as a background layer the frame diffuses into under near edges, at its own
 * size and rate) or Inpaint (Netz) (iw3's light masked inpainting network
 * itself, run per eye at its own size and rate, see InpaintNet), whether the
 * fill is merged in by a soft per pixel weight
 * the way iw3's multi layer backward warp blends its layers, and iw3's edge
 * dilation of the depth map. Values and words only; the renderer does the
 * work.
 */
public final class HoleFill {

    public static final int OFF = HOLE_FILL_OFF;
    public static final int FILL = HOLE_FILL_FILL;
    public static final int INPAINT = HOLE_FILL_INPAINT;
    public static final int NET = HOLE_FILL_NET;

    private static final String[] VALUES = { "off", "fill", "inpaint", "inpaint_net" };
    private static final String[] NAMES = { "Off", "Fill", "Inpaint", "Inpaint (Netz)" };
    // The 3D tab's cell for the network, short enough for four cells a row
    static final String NET_CELL = "Netz";

    public static final int DILATION_DEFAULT = EDGE_DILATION_DEFAULT;
    public static final int DILATION_MAX = EDGE_DILATION_MAX;
    public static final int INPAINT_SHORT_DEFAULT_SIDE = INPAINT_SHORT_DEFAULT;
    /** The inpaint layer's rate meaning: one with every depth map. */
    public static final int RATE_DEPTH = INPAINT_RATE_DEPTH;
    public static final int RATE_MAX = INPAINT_RATE_MAX;

    private HoleFill() {
    }

    public static int parse(String value) {
        for (int i = 0; i < VALUES.length; i++) {
            if (VALUES[i].equals(value)) {
                return i;
            }
        }
        // Off by default: in the owner's headset tests the plain warp looked
        // best, so a new install and a value this build does not know start there
        return OFF;
    }

    public static String value(int fill) {
        return fill >= 0 && fill < VALUES.length ? VALUES[fill] : VALUES[OFF];
    }

    public static String name(int fill) {
        return fill >= 0 && fill < NAMES.length ? NAMES[fill] : NAMES[OFF];
    }

    /** The 3D tab's words for its hole row, in HOLE_FILL_ order. */
    public static String[] cellWords(String off) {
        return new String[] { off, NAMES[FILL], NAMES[INPAINT], NET_CELL };
    }

    public static int clampDilation(int n) {
        return Math.max(0, Math.min(DILATION_MAX, n));
    }

    /** A rate as stored: 0 for one with every depth map, else 1 to RATE_MAX a second. */
    public static int clampRate(int rate) {
        return rate <= 0 ? RATE_DEPTH : Math.min(RATE_MAX, rate);
    }

    /** A number field's text as a number, or the fallback for empty or not a number. */
    public static int parseNumber(String text, int fallback) {
        if (text == null) {
            return fallback;
        }
        try {
            return Integer.parseInt(text.trim());
        } catch (NumberFormatException e) {
            return fallback;
        }
    }

    public static String rateName(int rate) {
        return rate <= 0 ? "the depth rate" : rate + "/s";
    }

    /**
     * The overlay's line: the dilation and what it took on the last map, the
     * fill, and the inpaint layer's size packed as w * 65536 + h and rate.
     */
    public static String overlayLine(int fill, boolean merge, int dilation, float dilateMs,
                                     int inpaintPacked, int inpaintRate) {
        StringBuilder sb = new StringBuilder("Edges: dilation ").append(dilation);
        if (dilation > 0) {
            sb.append(String.format(Locale.US, " %.1f ms", dilateMs));
        }
        sb.append(", holes ").append(name(fill));
        if (fill != OFF && merge) {
            sb.append(" merged");
        }
        if (fill == INPAINT && inpaintPacked > 0) {
            sb.append(' ').append(inpaintPacked >> 16).append('x').append(inpaintPacked & 0xFFFF)
                    .append(" at ").append(rateName(inpaintRate));
        }
        return sb.toString();
    }
}
