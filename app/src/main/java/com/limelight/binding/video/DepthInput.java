package com.limelight.binding.video;

import static com.limelight.binding.video.XrShared.*;

/**
 * The depth model's input size for ZipDepth on a Gen 2 headset, the way iw3
 * sizes the input of its depth models: the cropped picture keeps its own
 * shape, a short side is chosen and the long side follows the picture. Both
 * sides are multiples of 32, which ZipDepth's five halvings need, and the
 * long side is at most 4 times the short one and 3840, so a sliver of a crop
 * cannot ask for a strip. One export is resized to whatever this gives, so
 * the short side can be any multiple of 32 from 32 to 1440, sensible or not;
 * the depth rate is apart from the display rate, so a slow map only makes
 * the depth lag.
 *
 * The same rule as depthShapedSize in xr_depthmap.c, which the inpaint layer
 * takes its size by.
 */
public final class DepthInput {

    public static final int SHORT_MIN = DEPTH_SHORT_MIN;
    public static final int SHORT_MAX = DEPTH_SHORT_MAX;
    public static final int STEP = DEPTH_SHORT_STEP;
    public static final int DEFAULT_SHORT = DEPTH_SHORT_DEFAULT;
    /** Short sides from here up are marked experimental: none ran on a headset before. */
    public static final int EXPERIMENTAL = DEPTH_SHORT_EXPERIMENTAL;
    /** A 16:9 picture, which a session starts on before its crop is known. */
    public static final float WIDE = 16.0f / 9.0f;

    private DepthInput() {
    }

    /** A short side as it can run: clamped to 32..1440 and rounded to a multiple of 32. */
    public static int clampShort(int side) {
        int s = Math.max(SHORT_MIN, Math.min(SHORT_MAX, side));
        return (s + STEP / 2) / STEP * STEP;
    }

    /**
     * The input for a short side and the picture's width over height: the
     * short side across the picture's short side, the long one following it.
     * An unknown shape reads as 16:9.
     */
    public static DepthSize forPicture(int shortSide, float widthOverHeight) {
        int s = clampShort(shortSide);
        float a = widthOverHeight > 0.0f && !Float.isInfinite(widthOverHeight)
                ? widthOverHeight : WIDE;
        float ratio = a >= 1.0f ? a : 1.0f / a;
        int lng = (int)(s * ratio / STEP + 0.5f) * STEP;
        int cap = Math.min(s * DEPTH_ASPECT_MAX, DEPTH_LONG_MAX);
        lng = Math.max(s, Math.min(cap, lng));
        return a >= 1.0f ? new DepthSize(lng, s) : new DepthSize(s, lng);
    }

    /**
     * The input to run next: the one running when it is the same short side
     * and only a step of 32 off the picture's shape, so a crop the bar
     * detector moves by a few pixels does not rebuild the model every time,
     * else the picture's own.
     */
    public static DepthSize next(DepthSize running, int shortSide, float widthOverHeight) {
        DepthSize want = forPicture(shortSide, widthOverHeight);
        if (running == null) {
            return want;
        }
        int runShort = Math.min(running.width, running.height);
        boolean sameWay = (running.width >= running.height) == (want.width >= want.height);
        if (runShort == Math.min(want.width, want.height) && sameWay
                && Math.abs(running.pixels() - want.pixels()) <= STEP * Math.min(want.width,
                        want.height)) {
            return running;
        }
        return want;
    }

    /** The short side of a size. */
    public static int shortSide(DepthSize size) {
        return Math.min(size.width, size.height);
    }

    /** Every map the session can ask for fits in this, whichever way round. */
    public static DepthSize reserve() {
        return new DepthSize(DEPTH_LONG_MAX, SHORT_MAX);
    }

    public static boolean experimental(int shortSide) {
        return shortSide >= EXPERIMENTAL;
    }
}
