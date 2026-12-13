package com.limelight.binding.video;

import java.nio.ByteBuffer;

/**
 * Finds black bars around the picture: a 4:3 show pillarboxed in a 16:9
 * stream, a film letterboxed, a window captured with black around it. Reads
 * the renderer's small uncropped sample of the frame, RGBA with the top row
 * first, and gives the bars as fractions of the frame cut off each edge.
 *
 * A row or column is bar when almost all of it is near black: its mean luma
 * under BAR_MEAN and no more than BAR_BRIGHT_SHARE of it brighter than
 * BAR_BRIGHT, so a channel logo in a bar or a bit of noise does not end it.
 * Bars come in pairs, so each axis takes the smaller of its two, which never
 * cuts picture off a frame that is dark down one side only. Bars under
 * MIN_BAR are none, and a frame that is bar end to end (a fade, a black
 * screen) says nothing and changes nothing.
 *
 * Steady across samples, one every two seconds or so: a crop that grows has
 * to be seen GROW_SAMPLES times in a row, within a texel, and the smallest of
 * those is taken, so a dark scene does not eat into the picture; a crop that
 * shrinks, picture where the bar was, goes after SHRINK_SAMPLES, since then
 * picture is being hidden.
 */
public final class BlackBarDetector {

    static final int BAR_MEAN = 24;
    static final int BAR_BRIGHT = 48;
    static final float BAR_BRIGHT_SHARE = 0.03f;
    static final float MIN_BAR = 0.02f;
    static final int GROW_SAMPLES = 3;
    static final int SHRINK_SAMPLES = 2;

    // In the sample's texels, per axis: the applied bars, and the candidate
    // waiting to be applied with how often it has been seen
    private int appliedV;
    private int appliedH;
    private int candV = -1;
    private int candH = -1;
    private int seen;
    private final int width;
    private final int height;

    public BlackBarDetector(int width, int height) {
        this.width = width;
        this.height = height;
    }

    /** Luma of a pixel, 0..255, from the sample's RGBA. */
    static int luma(int r, int g, int b) {
        return (r * 54 + g * 183 + b * 19) >> 8;
    }

    /**
     * The bars this one sample shows, as {vertical, horizontal}: texels off
     * the top and the bottom each, and off the left and the right each. Null
     * when the frame is bar end to end.
     */
    int[] measure(ByteBuffer rgba) {
        int[] rowMean = new int[height];
        int[] colMean = new int[width];
        int[] rowBright = new int[height];
        int[] colBright = new int[width];
        int base = rgba.position();
        for (int y = 0; y < height; y++) {
            for (int x = 0; x < width; x++) {
                int i = base + (y * width + x) * 4;
                int l = luma(rgba.get(i) & 0xFF, rgba.get(i + 1) & 0xFF, rgba.get(i + 2) & 0xFF);
                rowMean[y] += l;
                colMean[x] += l;
                if (l > BAR_BRIGHT) {
                    rowBright[y]++;
                    colBright[x]++;
                }
            }
        }
        boolean[] rowBar = new boolean[height];
        boolean[] colBar = new boolean[width];
        int rowsBar = 0;
        for (int y = 0; y < height; y++) {
            rowBar[y] = rowMean[y] < BAR_MEAN * width && rowBright[y] <= BAR_BRIGHT_SHARE * width;
            rowsBar += rowBar[y] ? 1 : 0;
        }
        for (int x = 0; x < width; x++) {
            colBar[x] = colMean[x] < BAR_MEAN * height
                    && colBright[x] <= BAR_BRIGHT_SHARE * height;
        }
        if (rowsBar == height) {
            return null;
        }
        int top = 0, bottom = 0, left = 0, right = 0;
        while (top < height && rowBar[top]) top++;
        while (bottom < height && rowBar[height - 1 - bottom]) bottom++;
        while (left < width && colBar[left]) left++;
        while (right < width && colBar[width - 1 - right]) right++;
        int v = Math.min(top, bottom);
        int h = Math.min(left, right);
        if (v < MIN_BAR * height) v = 0;
        if (h < MIN_BAR * width) h = 0;
        // Never more than the crop allows, which keeps a tenth of each axis
        v = Math.min(v, (int)(height * 0.45f));
        h = Math.min(h, (int)(width * 0.45f));
        return new int[] { v, h };
    }

    /**
     * One sample. Returns true when the applied bars changed, which bars()
     * then gives.
     */
    public boolean feed(ByteBuffer rgba) {
        int[] m = measure(rgba);
        if (m == null) {
            seen = 0;
            return false;
        }
        int v = m[0], h = m[1];
        boolean shrink = v < appliedV || h < appliedH;
        boolean same = v == appliedV && h == appliedH;
        if (same) {
            seen = 0;
            candV = candH = -1;
            return false;
        }
        boolean close = candV >= 0 && Math.abs(v - candV) <= 1 && Math.abs(h - candH) <= 1;
        if (close) {
            // The smallest bars seen while the candidate held
            candV = Math.min(candV, v);
            candH = Math.min(candH, h);
            seen++;
        }
        else {
            candV = v;
            candH = h;
            seen = 1;
        }
        if (seen < (shrink ? SHRINK_SAMPLES : GROW_SAMPLES)) {
            return false;
        }
        appliedV = candV;
        appliedH = candH;
        candV = candH = -1;
        seen = 0;
        return true;
    }

    /** The applied bars as a crop: left, top, right, bottom, fractions of the frame. */
    public float[] bars() {
        float fv = appliedV / (float)height;
        float fh = appliedH / (float)width;
        return new float[] { fh, fv, fh, fv };
    }

    public void reset() {
        appliedV = appliedH = 0;
        candV = candH = -1;
        seen = 0;
    }
}
